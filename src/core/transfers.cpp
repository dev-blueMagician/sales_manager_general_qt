#include "transfers.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "currencies.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "expenses.h"
#include "money.h"
#include "moneyaccounts.h"
#include "texts.h"

#include <QSqlQuery>

namespace sm {

namespace {

const char *const kTransferColumns =
    "t.id, t.number, t.kind, t.transfer_date, coalesce(t.from_account_id, 0), coalesce(f.name, ''), "
    "coalesce(f.currency_code, ''), coalesce(t.from_amount, 0), coalesce(t.from_rate, 0), coalesce(t.to_account_id, 0), "
    "coalesce(o.name, ''), coalesce(o.currency_code, ''), coalesce(t.to_amount, 0), coalesce(t.to_rate, 0), "
    "t.reference, t.note, t.status = 'reversed', t.reverse_reason, coalesce(u.username, ''), t.created_at "
    "FROM transfers t LEFT JOIN money_accounts f ON f.id = t.from_account_id LEFT JOIN money_accounts o ON "
    "o.id = t.to_account_id LEFT JOIN users u ON u.id = t.created_by";

} // namespace

QString transferKindCode(TransferKind kind)
{
    switch (kind) {
    case TransferKind::OwnerIn:
        return QStringLiteral("ownerIn");
    case TransferKind::OwnerOut:
        return QStringLiteral("ownerOut");
    case TransferKind::Transfer:
        break;
    }
    return QStringLiteral("transfer");
}

TransferKind transferKindFromCode(const QString &code)
{
    if (code == QLatin1String("ownerIn"))
        return TransferKind::OwnerIn;
    if (code == QLatin1String("ownerOut"))
        return TransferKind::OwnerOut;
    return TransferKind::Transfer;
}

TransferService::TransferService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                                 MoneyService &money, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_currencies(currencies)
    , m_money(money)
    , m_clock(clock)
{
}

Transfer TransferService::work(const TransferInput &input) const
{
    m_accounts.requireAdmin();
    Transfer t;
    t.kind = input.kind;
    const QDate today = m_clock.today();
    t.date = input.date.isValid() ? input.date : today;
    if (t.date > today)
        throw Error(T("dates.notFuture"), QStringLiteral("date"));
    const Currency home = m_currencies.home();
    const bool hasFrom = input.kind != TransferKind::OwnerIn;
    const bool hasTo = input.kind != TransferKind::OwnerOut;
    // The owner's money has one account box and one amount box.
    const bool owner = input.kind != TransferKind::Transfer;
    const QString fromAccountField = owner ? QStringLiteral("account") : QStringLiteral("fromAccount");
    const QString toAccountField = owner ? QStringLiteral("account") : QStringLiteral("toAccount");
    const QString fromAmountField = owner ? QStringLiteral("amount") : QStringLiteral("fromAmount");
    const QString toAmountField = owner ? QStringLiteral("amount") : QStringLiteral("toAmount");
    if (hasFrom) {
        if (input.fromAccountId == 0)
            throw Error(owner ? T("transfers.accountMissing") : T("transfers.fromMissing"), fromAccountField);
        const MoneyAccount a = m_money.account(input.fromAccountId);
        if (!a.active)
            throw Error(T("paymentMethods.accountInactive").arg(a.name), fromAccountField);
        t.fromAccountId = a.id;
        t.fromAccountName = a.name;
        t.fromCurrency = a.currency;
        if (input.fromAmount <= 0)
            throw Error(T("transfers.amountMissing"), fromAmountField);
        t.fromAmount = input.fromAmount;
        t.fromRate = m_currencies.rateFor(t.fromCurrency, t.date);
    }
    if (hasTo) {
        if (input.toAccountId == 0)
            throw Error(owner ? T("transfers.accountMissing") : T("transfers.toMissing"), toAccountField);
        if (hasFrom && input.toAccountId == input.fromAccountId)
            throw Error(T("transfers.sameAccount"), toAccountField);
        const MoneyAccount a = m_money.account(input.toAccountId);
        if (!a.active)
            throw Error(T("paymentMethods.accountInactive").arg(a.name), toAccountField);
        t.toAccountId = a.id;
        t.toAccountName = a.name;
        t.toCurrency = a.currency;
        t.toRate = m_currencies.rateFor(t.toCurrency, t.date);
        if (hasFrom && t.toCurrency == t.fromCurrency) {
            t.toAmount = t.fromAmount;
        } else {
            // What arrived is typed when the currencies differ (FR-F3), and for money put in.
            if (input.toAmount <= 0)
                throw Error(T("transfers.amountMissing"), toAmountField);
            t.toAmount = input.toAmount;
        }
    }
    t.homeAmount = hasFrom ? toHome(t.fromAmount, m_currencies.currency(t.fromCurrency).decimals, t.fromRate, home.decimals)
                           : toHome(t.toAmount, m_currencies.currency(t.toCurrency).decimals, t.toRate, home.decimals);
    t.reference = input.reference.trimmed();
    t.note = input.note.trimmed();
    if (hasFrom)
        t.warning = drawerWarning(m_money, m_currencies, t.fromAccountId, t.fromAmount);
    return t;
}

Transfer TransferService::preview(const TransferInput &input) const
{
    return work(input);
}

qint64 TransferService::record(const TransferInput &input)
{
    const Transfer t = work(input);
    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("TR"), t.date.year());
    const QString kind = transferKindCode(t.kind);
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO transfers (number, kind, transfer_date, from_account_id, from_amount, from_rate, "
                       "to_account_id, to_amount, to_rate, reference, note, created_at, created_by) "
                       "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, kind, toStoredDate(t.date), t.fromAccountId == 0 ? QVariant() : QVariant(t.fromAccountId),
         t.fromAccountId == 0 ? QVariant() : QVariant(t.fromAmount),
         t.fromAccountId == 0 ? QVariant() : QVariant(t.fromRate),
         t.toAccountId == 0 ? QVariant() : QVariant(t.toAccountId), t.toAccountId == 0 ? QVariant() : QVariant(t.toAmount),
         t.toAccountId == 0 ? QVariant() : QVariant(t.toRate), t.reference, t.note, toStoredTime(m_clock.nowUtc()),
         m_accounts.currentUser().id});
    NewAccountEntry e;
    e.date = t.date;
    e.kind = kind;
    e.documentType = QStringLiteral("transfer");
    e.documentId = id;
    e.note = t.note;
    if (t.fromAccountId != 0) {
        e.accountId = t.fromAccountId;
        e.amount = -t.fromAmount;
        const qint64 entry = m_money.addEntry(e);
        m_db.exec(QStringLiteral("UPDATE transfers SET from_entry_id = ? WHERE id = ?"), {entry, id});
    }
    if (t.toAccountId != 0) {
        e.accountId = t.toAccountId;
        e.amount = t.toAmount;
        const qint64 entry = m_money.addEntry(e);
        m_db.exec(QStringLiteral("UPDATE transfers SET to_entry_id = ? WHERE id = ?"), {entry, id});
    }
    const QString from = t.fromAccountId == 0 ? T("transfers.owner") : t.fromAccountName;
    const QString to = t.toAccountId == 0 ? T("transfers.owner") : t.toAccountName;
    const QString amount = t.fromAccountId != 0 ? formatMoneyCode(t.fromAmount, m_currencies.currency(t.fromCurrency))
                                                : formatMoneyCode(t.toAmount, m_currencies.currency(t.toCurrency));
    m_audit.record(QStringLiteral("transferRecorded"), T("auditDetails.moneyTransfer").arg(number, amount, from, to));
    tx.commit();
    return id;
}

void TransferService::reverse(qint64 id, const QString &reason)
{
    m_accounts.requireAdmin();
    const Transfer t = transfer(id);
    if (t.reversed)
        throw Error(T("transfers.alreadyReversed").arg(t.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("transfers.reasonMissing"), QStringLiteral("reason"));
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT coalesce(from_entry_id, 0), coalesce(to_entry_id, 0) FROM transfers "
                                           "WHERE id = ?"),
                            {id});
    q.next();
    const qint64 fromEntry = q.value(0).toLongLong();
    const qint64 toEntry = q.value(1).toLongLong();
    if (fromEntry != 0)
        m_money.reverseEntry(fromEntry, today, reason.trimmed());
    if (toEntry != 0)
        m_money.reverseEntry(toEntry, today, reason.trimmed());
    m_db.exec(QStringLiteral("UPDATE transfers SET status = 'reversed', reversed_at = ?, reversed_by = ?, "
                             "reverse_reason = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, reason.trimmed(), id});
    m_audit.record(QStringLiteral("transferReversed"), QStringLiteral("%1: %2").arg(t.number, reason.trimmed()));
    tx.commit();
}

QList<Transfer> TransferService::transfers(const QDate &from, const QDate &to, const ListOrder &order) const
{
    QString sql = QStringLiteral("SELECT %1 WHERE 1 = 1").arg(QLatin1String(kTransferColumns));
    QVariantList binds;
    if (from.isValid()) {
        sql += QStringLiteral(" AND t.transfer_date >= ?");
        binds << toStoredDate(from);
    }
    if (to.isValid()) {
        sql += QStringLiteral(" AND t.transfer_date <= ?");
        binds << toStoredDate(to);
    }
    // Amounts sort by currency, then size: the list holds transfers in several currencies.
    static const OrderColumns columns = {
        {QStringLiteral("number"), QStringLiteral("t.number")},
        {QStringLiteral("date"), QStringLiteral("t.transfer_date")},
        {QStringLiteral("what"), QStringLiteral("CASE WHEN t.status = 'reversed' THEN 'reversed' ELSE t.kind END")},
        {QStringLiteral("from"), QStringLiteral("f.name")},
        {QStringLiteral("to"), QStringLiteral("o.name")},
        {QStringLiteral("amount"),
         QStringLiteral("CASE WHEN t.from_account_id IS NOT NULL THEN f.currency_code || ' ' || "
                        "printf('%020d', t.from_amount) ELSE o.currency_code || ' ' || printf('%020d', t.to_amount) END")}};
    sql += orderBy(order, columns, QStringLiteral("t.transfer_date DESC, t.id DESC")) + QStringLiteral(" LIMIT 2000");
    QList<Transfer> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        list.append(readTransfer(q));
    return list;
}

Transfer TransferService::transfer(qint64 id) const
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT %1 WHERE t.id = ?").arg(QLatin1String(kTransferColumns)), {id});
    if (!q.next())
        throw Error(T("transfers.notFound"));
    return readTransfer(q);
}

Transfer TransferService::readTransfer(const QSqlQuery &q) const
{
    Transfer t;
    t.id = q.value(0).toLongLong();
    t.number = q.value(1).toString();
    t.kind = transferKindFromCode(q.value(2).toString());
    t.date = fromStoredDate(q.value(3).toString());
    t.fromAccountId = q.value(4).toLongLong();
    t.fromAccountName = q.value(5).toString();
    t.fromCurrency = q.value(6).toString();
    t.fromAmount = q.value(7).toLongLong();
    t.fromRate = q.value(8).toLongLong();
    t.toAccountId = q.value(9).toLongLong();
    t.toAccountName = q.value(10).toString();
    t.toCurrency = q.value(11).toString();
    t.toAmount = q.value(12).toLongLong();
    t.toRate = q.value(13).toLongLong();
    t.reference = q.value(14).toString();
    t.note = q.value(15).toString();
    t.reversed = q.value(16).toInt() == 1;
    t.reverseReason = q.value(17).toString();
    t.clerk = q.value(18).toString();
    t.createdAt = fromStoredTime(q.value(19).toString());
    const int homeDecimals = m_currencies.home().decimals;
    t.homeAmount = t.fromAccountId != 0
                       ? toHome(t.fromAmount, m_currencies.currency(t.fromCurrency).decimals, t.fromRate, homeDecimals)
                       : toHome(t.toAmount, m_currencies.currency(t.toCurrency).decimals, t.toRate, homeDecimals);
    return t;
}

} // namespace sm

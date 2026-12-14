#include "payables.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "currencies.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "moneyaccounts.h"
#include "texts.h"

#include <QHash>
#include <QSqlQuery>

#include <algorithm>

namespace sm {

namespace {

const char kOutstanding[] =
    "(p.total - coalesce((SELECT sum(a.amount) FROM supplier_allocations a WHERE a.purchase_id = p.id), 0))";

QDate localDate(const QVariant &storedTime)
{
    return fromStoredTime(storedTime.toString()).toLocalTime().date();
}

} // namespace

PayablesService::PayablesService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                                 MoneyService &money, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_currencies(currencies)
    , m_money(money)
    , m_clock(clock)
{
}

qint64 PayablesService::outstanding(qint64 purchaseId) const
{
    return m_db.scalarInt(QStringLiteral("SELECT CASE WHEN p.status = 'posted' THEN %1 ELSE 0 END FROM purchases p "
                                         "WHERE p.id = ?")
                              .arg(QLatin1String(kOutstanding)),
                          {purchaseId});
}

qint64 PayablesService::unused(const QString &sourceType, qint64 sourceId) const
{
    qint64 amount = 0;
    if (sourceType == QLatin1String("payment"))
        amount = m_db.scalarInt(QStringLiteral("SELECT amount FROM supplier_payments WHERE id = ? AND status = 'posted'"),
                                {sourceId});
    else
        amount = m_db.scalarInt(QStringLiteral("SELECT credit FROM supplier_returns WHERE id = ? AND status = 'posted'"),
                                {sourceId});
    const qint64 used = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(amount), 0) FROM supplier_allocations "
                                                      "WHERE source_type = ? AND source_id = ?"),
                                       {sourceType, sourceId});
    return amount - used;
}

QList<OpenPurchase> PayablesService::openPurchases(qint64 supplierId, const QString &currency) const
{
    QString sql = QStringLiteral("SELECT p.id, p.number, p.supplier_id, s.name, p.invoice_number, p.invoice_date, "
                                 "p.due_date, p.currency_code, p.total, %1 AS owed FROM purchases p "
                                 "JOIN suppliers s ON s.id = p.supplier_id WHERE p.status = 'posted'")
                      .arg(QLatin1String(kOutstanding));
    QVariantList binds;
    if (supplierId != 0) {
        sql += QStringLiteral(" AND p.supplier_id = ?");
        binds << supplierId;
    }
    if (!currency.isEmpty()) {
        sql += QStringLiteral(" AND p.currency_code = ?");
        binds << currency;
    }
    sql += QStringLiteral(" AND owed > 0 ORDER BY p.due_date, p.id");
    QList<OpenPurchase> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next()) {
        OpenPurchase o;
        o.purchaseId = q.value(0).toLongLong();
        o.number = q.value(1).toString();
        o.supplierId = q.value(2).toLongLong();
        o.supplierName = q.value(3).toString();
        o.invoiceNumber = q.value(4).toString();
        o.invoiceDate = fromStoredDate(q.value(5).toString());
        o.dueDate = fromStoredDate(q.value(6).toString());
        o.currency = q.value(7).toString();
        o.total = q.value(8).toLongLong();
        o.outstanding = q.value(9).toLongLong();
        list.append(o);
    }
    return list;
}

QList<SupplierBalance> PayablesService::balances(qint64 supplierId) const
{
    QHash<QString, SupplierBalance> byCurrency;
    QStringList order;
    auto entry = [&](const QString &currency) -> SupplierBalance & {
        if (!byCurrency.contains(currency)) {
            SupplierBalance b;
            b.currency = currency;
            byCurrency.insert(currency, b);
            order << currency;
        }
        return byCurrency[currency];
    };
    for (const OpenPurchase &o : openPurchases(supplierId))
        entry(o.currency).owed += o.outstanding;
    QSqlQuery q = m_db.exec(
        QStringLiteral("SELECT currency_code, sum(unused) FROM ("
                       "SELECT p.currency_code, p.amount - coalesce((SELECT sum(a.amount) FROM supplier_allocations a "
                       "WHERE a.source_type = 'payment' AND a.source_id = p.id), 0) AS unused FROM supplier_payments p "
                       "WHERE p.supplier_id = ? AND p.status = 'posted' UNION ALL "
                       "SELECT r.currency_code, r.credit - coalesce((SELECT sum(a.amount) FROM supplier_allocations a "
                       "WHERE a.source_type = 'return' AND a.source_id = r.id), 0) FROM supplier_returns r "
                       "WHERE r.supplier_id = ? AND r.status = 'posted') GROUP BY currency_code"),
        {supplierId, supplierId});
    while (q.next()) {
        const qint64 credit = q.value(1).toLongLong();
        if (credit != 0)
            entry(q.value(0).toString()).credit += credit;
    }
    QList<SupplierBalance> list;
    for (const QString &c : order)
        list.append(byCurrency.value(c));
    return list;
}

void PayablesService::allocate(const QString &sourceType, qint64 sourceId, qint64 purchaseId, qint64 amount,
                               const QDate &date)
{
    Q_ASSERT(m_db.transactionDepth() > 0);
    if (amount == 0)
        return;
    const qint64 userId = m_accounts.currentUser().id;
    m_db.exec(QStringLiteral("INSERT INTO supplier_allocations (source_type, source_id, purchase_id, amount, "
                             "allocation_date, created_at, created_by) VALUES (?, ?, ?, ?, ?, ?, ?)"),
              {sourceType, sourceId, purchaseId == 0 ? QVariant() : QVariant(purchaseId), amount, toStoredDate(date),
               toStoredTime(m_clock.nowUtc()), userId == 0 ? QVariant() : QVariant(userId)});
}

void PayablesService::applyCredit(qint64 supplierId, const QString &currency, const QDate &date)
{
    struct Source
    {
        QString type;
        qint64 id;
        qint64 unused;
    };
    QList<Source> sources;
    QSqlQuery q = m_db.exec(
        QStringLiteral("SELECT 'payment', p.id, p.payment_date AS d, p.amount - coalesce((SELECT sum(a.amount) FROM "
                       "supplier_allocations a WHERE a.source_type = 'payment' AND a.source_id = p.id), 0) "
                       "FROM supplier_payments p WHERE p.supplier_id = ? AND p.currency_code = ? AND p.status = 'posted' "
                       "UNION ALL SELECT 'return', r.id, r.return_date AS d, r.credit - coalesce((SELECT sum(a.amount) "
                       "FROM supplier_allocations a WHERE a.source_type = 'return' AND a.source_id = r.id), 0) "
                       "FROM supplier_returns r WHERE r.supplier_id = ? AND r.currency_code = ? AND r.status = 'posted' "
                       "ORDER BY 3, 2"),
        {supplierId, currency, supplierId, currency});
    while (q.next()) {
        const qint64 left = q.value(3).toLongLong();
        if (left > 0)
            sources.append({q.value(0).toString(), q.value(1).toLongLong(), left});
    }
    if (sources.isEmpty())
        return;
    QList<OpenPurchase> open = openPurchases(supplierId, currency);
    int s = 0;
    for (OpenPurchase &o : open) {
        while (o.outstanding > 0 && s < sources.size()) {
            const qint64 take = qMin(o.outstanding, sources[s].unused);
            allocate(sources[s].type, sources[s].id, o.purchaseId, take, date);
            o.outstanding -= take;
            sources[s].unused -= take;
            if (sources[s].unused == 0)
                ++s;
        }
        if (s >= sources.size())
            break;
    }
}

void PayablesService::unallocatePurchase(qint64 purchaseId, const QDate &date)
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT source_type, source_id, sum(amount) FROM supplier_allocations "
                                           "WHERE purchase_id = ? GROUP BY source_type, source_id HAVING sum(amount) <> 0"),
                            {purchaseId});
    QList<QVariantList> rows;
    while (q.next())
        rows.append({q.value(0), q.value(1), q.value(2)});
    for (const QVariantList &r : rows)
        allocate(r.at(0).toString(), r.at(1).toLongLong(), purchaseId, -r.at(2).toLongLong(), date);
}

void PayablesService::unallocateSource(const QString &sourceType, qint64 sourceId, const QDate &date)
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT coalesce(purchase_id, 0), sum(amount) FROM supplier_allocations "
                                           "WHERE source_type = ? AND source_id = ? GROUP BY purchase_id "
                                           "HAVING sum(amount) <> 0"),
                            {sourceType, sourceId});
    QList<QPair<qint64, qint64>> rows;
    while (q.next())
        rows.append(qMakePair(q.value(0).toLongLong(), q.value(1).toLongLong()));
    for (const auto &r : rows)
        allocate(sourceType, sourceId, r.first, -r.second, date);
}

void PayablesService::computeAmounts(const SupplierPaymentInput &input, qint64 *amount, qint64 *rate,
                                     qint64 *homeAmount) const
{
    const MoneyAccount account = m_money.account(input.accountId);
    const Currency accountCurrency = m_currencies.currency(account.currency);
    const Currency currency = m_currencies.currency(input.currency);
    const Currency home = m_currencies.home();
    if (input.accountAmount <= 0)
        throw Error(T("payables.amountMissing"), QStringLiteral("accountAmount"));
    if (account.currency == input.currency) {
        *amount = input.accountAmount;
        *rate = input.rate > 0 ? input.rate : m_currencies.rateFor(input.currency, input.date);
        *homeAmount = toHome(*amount, currency.decimals, *rate, home.decimals);
        return;
    }
    // Paid from an account in another currency: keep both amounts (FR-P9).
    qint64 accountRate = 0;
    const bool haveAccountRate = m_currencies.rateOn(account.currency, input.date, &accountRate);
    if (haveAccountRate)
        *homeAmount = toHome(input.accountAmount, accountCurrency.decimals, accountRate, home.decimals);
    else if (input.currency == home.code && input.agreedAmount > 0)
        *homeAmount = input.agreedAmount;
    else
        throw Error(T("rates.missing").arg(account.currency, toStoredDate(input.date)), QStringLiteral("accountAmount"));
    if (input.agreedAmount > 0) {
        *amount = input.agreedAmount;
    } else {
        qint64 currencyRate = 0;
        if (!m_currencies.rateOn(input.currency, input.date, &currencyRate))
            throw Error(T("payables.typeWhatItPays").arg(input.currency), QStringLiteral("agreedAmount"));
        *amount = fromHome(*homeAmount, home.decimals, currencyRate, currency.decimals);
    }
    if (*amount <= 0)
        throw Error(T("payables.amountMissing"), QStringLiteral("agreedAmount"));
    *rate = impliedRate(*amount, currency.decimals, *homeAmount, home.decimals);
}

void PayablesService::preview(const SupplierPaymentInput &input, qint64 *amount, qint64 *rate, qint64 *homeAmount) const
{
    computeAmounts(input, amount, rate, homeAmount);
}

qint64 PayablesService::pay(const SupplierPaymentInput &input)
{
    m_accounts.requireAdmin();
    const QString supplierName =
        m_db.scalar(QStringLiteral("SELECT name FROM suppliers WHERE id = ?"), {input.supplierId}).toString();
    if (supplierName.isEmpty())
        throw Error(T("suppliers.unknown"), QStringLiteral("supplier"));
    if (!input.date.isValid())
        throw Error(T("stock.dateMissing"), QStringLiteral("date"));
    if (input.date > m_clock.today())
        throw Error(T("dates.notFuture"), QStringLiteral("date"));
    const MoneyAccount account = m_money.account(input.accountId);
    if (!account.active)
        throw Error(T("paymentMethods.accountInactive").arg(account.name), QStringLiteral("account"));
    qint64 amount = 0;
    qint64 rate = 0;
    qint64 homeAmount = 0;
    computeAmounts(input, &amount, &rate, &homeAmount);

    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("SP"), input.date.year());
    const qint64 userId = m_accounts.currentUser().id;
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO supplier_payments (number, supplier_id, payment_date, account_id, account_amount, "
                       "currency_code, amount, rate, home_amount, reference, note, created_at, created_by) "
                       "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, input.supplierId, toStoredDate(input.date), input.accountId, input.accountAmount, input.currency, amount,
         rate, homeAmount, input.reference.trimmed(), input.note.trimmed(), toStoredTime(m_clock.nowUtc()), userId});
    NewAccountEntry e;
    e.accountId = input.accountId;
    e.date = input.date;
    e.amount = -input.accountAmount;
    e.kind = QStringLiteral("supplierPayment");
    e.documentType = QStringLiteral("supplierPayment");
    e.documentId = id;
    e.note = supplierName;
    const qint64 entry = m_money.addEntry(e);
    m_db.exec(QStringLiteral("UPDATE supplier_payments SET entry_id = ? WHERE id = ?"), {entry, id});

    // The chosen purchases first, then the oldest due (FR-P9).
    qint64 left = amount;
    QList<OpenPurchase> open = openPurchases(input.supplierId, input.currency);
    QList<OpenPurchase> ordered;
    for (qint64 chosen : input.purchaseIds) {
        for (const OpenPurchase &o : open) {
            if (o.purchaseId == chosen)
                ordered.append(o);
        }
    }
    for (const OpenPurchase &o : open) {
        if (!input.purchaseIds.contains(o.purchaseId))
            ordered.append(o);
    }
    for (const OpenPurchase &o : ordered) {
        if (left == 0)
            break;
        const qint64 take = qMin(left, o.outstanding);
        allocate(QStringLiteral("payment"), id, o.purchaseId, take, input.date);
        left -= take;
    }
    const Currency currency = m_currencies.currency(input.currency);
    const Currency accountCurrency = m_currencies.currency(account.currency);
    QString details = T("auditDetails.supplierPayment")
                          .arg(number, supplierName, formatMoneyCode(amount, currency), account.name);
    if (account.currency != input.currency)
        details += QStringLiteral(" (%1)").arg(formatMoneyCode(input.accountAmount, accountCurrency));
    m_audit.record(QStringLiteral("supplierPaid"), details);
    tx.commit();
    return id;
}

void PayablesService::voidPayment(qint64 paymentId, const QString &reason)
{
    m_accounts.requireAdmin();
    const SupplierPayment p = payment(paymentId);
    if (p.voided)
        throw Error(T("payables.alreadyVoided").arg(p.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("payables.voidReasonMissing"), QStringLiteral("reason"));
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    unallocateSource(QStringLiteral("payment"), paymentId, today);
    const qint64 entry = m_db.scalarInt(QStringLiteral("SELECT entry_id FROM supplier_payments WHERE id = ?"), {paymentId});
    m_money.reverseEntry(entry, today, reason.trimmed());
    m_db.exec(QStringLiteral("UPDATE supplier_payments SET status = 'voided', voided_at = ?, voided_by = ?, "
                             "void_reason = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, reason.trimmed(), paymentId});
    // Other credit with the supplier may now go to the purchases this one no longer pays.
    applyCredit(p.supplierId, p.currency, today);
    m_audit.record(QStringLiteral("supplierPaymentVoided"), QStringLiteral("%1: %2").arg(p.number, reason.trimmed()));
    tx.commit();
}

QList<SupplierPayment> PayablesService::payments(qint64 supplierId, int limit, const ListOrder &order) const
{
    QString sql = QStringLiteral(
        "SELECT p.id, p.number, p.supplier_id, s.name, p.payment_date, p.account_id, a.name, p.account_amount, "
        "a.currency_code, p.currency_code, p.amount, p.rate, p.home_amount, "
        "CASE WHEN p.status = 'posted' THEN p.amount - coalesce((SELECT sum(x.amount) FROM supplier_allocations x "
        "WHERE x.source_type = 'payment' AND x.source_id = p.id), 0) ELSE 0 END, p.reference, p.note, "
        "p.status = 'voided', p.void_reason FROM supplier_payments p JOIN suppliers s ON s.id = p.supplier_id "
        "JOIN money_accounts a ON a.id = p.account_id");
    QVariantList binds;
    if (supplierId > 0) {
        sql += QStringLiteral(" WHERE p.supplier_id = ?");
        binds << supplierId;
    } else if (supplierId < 0) {
        sql += QStringLiteral(" WHERE p.id = ?");
        binds << -supplierId;
    }
    static const OrderColumns columns = {
        {QStringLiteral("number"), QStringLiteral("p.number")},
        {QStringLiteral("date"), QStringLiteral("p.payment_date")},
        {QStringLiteral("supplier"), QStringLiteral("s.name")},
        {QStringLiteral("account"), QStringLiteral("a.name")},
        {QStringLiteral("paid"), QStringLiteral("p.home_amount")},
        {QStringLiteral("paysOff"), QStringLiteral("CASE WHEN p.status = 'posted' THEN p.home_amount END")},
        {QStringLiteral("unused"),
         QStringLiteral("CASE WHEN p.status = 'posted' THEN nullif(p.amount - coalesce((SELECT sum(x.amount) FROM "
                        "supplier_allocations x WHERE x.source_type = 'payment' AND x.source_id = p.id), 0), 0) END")}};
    sql += orderBy(order, columns, QStringLiteral("p.payment_date DESC, p.id DESC")) + QStringLiteral(" LIMIT %1").arg(limit);
    QList<SupplierPayment> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next()) {
        SupplierPayment p;
        p.id = q.value(0).toLongLong();
        p.number = q.value(1).toString();
        p.supplierId = q.value(2).toLongLong();
        p.supplierName = q.value(3).toString();
        p.date = fromStoredDate(q.value(4).toString());
        p.accountId = q.value(5).toLongLong();
        p.accountName = q.value(6).toString();
        p.accountAmount = q.value(7).toLongLong();
        p.accountCurrency = q.value(8).toString();
        p.currency = q.value(9).toString();
        p.amount = q.value(10).toLongLong();
        p.rate = q.value(11).toLongLong();
        p.homeAmount = q.value(12).toLongLong();
        p.unused = q.value(13).toLongLong();
        p.reference = q.value(14).toString();
        p.note = q.value(15).toString();
        p.voided = q.value(16).toInt() == 1;
        p.voidReason = q.value(17).toString();
        list.append(p);
    }
    return list;
}

SupplierPayment PayablesService::payment(qint64 id) const
{
    // A negative "supplier" picks one payment by id (see payments()).
    const QList<SupplierPayment> list = payments(-id, 1);
    if (list.isEmpty())
        throw Error(T("payables.unknownPayment"));
    return list.first();
}

QList<SupplierStatement> PayablesService::statement(qint64 supplierId, const QDate &from, const QDate &to) const
{
    struct Event
    {
        QString currency;
        QDate date;
        int order;
        QString document;
        QString description;
        qint64 amount;
    };
    QList<Event> events;
    int order = 0;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT number, invoice_number, invoice_date, currency_code, total, status, "
                                           "reversed_at, reverse_reason FROM purchases WHERE supplier_id = ? ORDER BY id"),
                            {supplierId});
    while (q.next()) {
        const QString number = q.value(0).toString();
        const QString currency = q.value(3).toString();
        const qint64 total = q.value(4).toLongLong();
        events.append({currency, fromStoredDate(q.value(2).toString()), order++, number,
                       T("statement.purchase").arg(q.value(1).toString()), total});
        if (q.value(5).toString() == QLatin1String("reversed"))
            events.append({currency, localDate(q.value(6)), order++, number,
                           T("statement.reversed").arg(q.value(7).toString()), -total});
    }
    q = m_db.exec(QStringLiteral("SELECT r.number, r.return_date, r.currency_code, r.credit, r.settlement, r.status, "
                                 "r.reversed_at, r.reverse_reason, coalesce(a.name, '') FROM supplier_returns r "
                                 "LEFT JOIN money_accounts a ON a.id = r.refund_account_id WHERE r.supplier_id = ? "
                                 "ORDER BY r.id"),
                  {supplierId});
    while (q.next()) {
        const QString number = q.value(0).toString();
        const QDate date = fromStoredDate(q.value(1).toString());
        const QString currency = q.value(2).toString();
        const qint64 credit = q.value(3).toLongLong();
        const bool refund = q.value(4).toString() == QLatin1String("refund");
        events.append({currency, date, order++, number, T("statement.return"), -credit});
        if (refund)
            events.append({currency, date, order++, number, T("statement.refund").arg(q.value(8).toString()), credit});
        if (q.value(5).toString() == QLatin1String("reversed")) {
            const QDate when = localDate(q.value(6));
            events.append({currency, when, order++, number, T("statement.reversed").arg(q.value(7).toString()), credit});
            if (refund)
                events.append({currency, when, order++, number, T("statement.refundReversed"), -credit});
        }
    }
    q = m_db.exec(QStringLiteral("SELECT p.number, p.payment_date, p.currency_code, p.amount, p.status, p.voided_at, "
                                 "p.void_reason, a.name, p.reference FROM supplier_payments p JOIN money_accounts a ON "
                                 "a.id = p.account_id WHERE p.supplier_id = ? ORDER BY p.id"),
                  {supplierId});
    while (q.next()) {
        const QString number = q.value(0).toString();
        const QString currency = q.value(2).toString();
        const qint64 amount = q.value(3).toLongLong();
        QString description = T("statement.payment").arg(q.value(7).toString());
        if (!q.value(8).toString().isEmpty())
            description += QStringLiteral(", ") + q.value(8).toString();
        events.append({currency, fromStoredDate(q.value(1).toString()), order++, number, description, -amount});
        if (q.value(4).toString() == QLatin1String("voided"))
            events.append({currency, localDate(q.value(5)), order++, number,
                           T("statement.voided").arg(q.value(6).toString()), amount});
    }
    std::stable_sort(events.begin(), events.end(), [](const Event &a, const Event &b) {
        if (a.date != b.date)
            return a.date < b.date;
        return a.order < b.order;
    });
    QList<SupplierStatement> statements;
    QStringList currencies;
    for (const Event &e : events) {
        if (!currencies.contains(e.currency))
            currencies << e.currency;
    }
    for (const QString &currency : currencies) {
        SupplierStatement s;
        s.currency = currency;
        qint64 balance = 0;
        for (const Event &e : events) {
            if (e.currency != currency || e.date > to)
                continue;
            if (from.isValid() && e.date < from) {
                s.opening += e.amount;
                balance += e.amount;
                continue;
            }
            balance += e.amount;
            StatementRow row;
            row.date = e.date;
            row.document = e.document;
            row.description = e.description;
            row.amount = e.amount;
            row.balance = balance;
            s.rows.append(row);
        }
        s.closing = balance;
        statements.append(s);
    }
    return statements;
}

} // namespace sm

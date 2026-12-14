#include "moneyaccounts.h"

#include "accounts.h"
#include "audit.h"
#include "bookslock.h"
#include "clock.h"
#include "currencies.h"
#include "db/database.h"
#include "error.h"
#include "texts.h"

#include <QSqlQuery>

namespace sm {

namespace {

// The tables of the documents that write account entries, by their document type.
struct EntryDocument
{
    const char *type;
    const char *table;
};
const EntryDocument kEntryDocuments[] = {
    {"sales", "sales"},
    {"customer_returns", "customer_returns"},
    {"customerPayment", "customer_payments"},
    {"supplierPayment", "supplier_payments"},
    {"supplierReturn", "supplier_returns"},
    {"expense", "expenses"},
    {"transfer", "transfers"},
    {"eshopPayment", "eshop_payments"},
    {"consignorPayout", "consignor_payouts"},
    {"handover", "handovers"},
    {"courierPayment", "courier_payments"},
    {"customerPayback", "customer_paybacks"},
};

QString entryDocumentNumberSql()
{
    QString sql = QStringLiteral("CASE e.document_type");
    for (const EntryDocument &d : kEntryDocuments)
        sql += QStringLiteral(" WHEN '%1' THEN (SELECT number FROM %2 WHERE id = e.document_id)")
                   .arg(QLatin1String(d.type), QLatin1String(d.table));
    sql += QStringLiteral(" ELSE '' END");
    return sql;
}

const char *const kAccountKinds[] = {"cash", "card", "bank", "ewallet", "other"};
const char *const kAccountKindNames[] = {SM_TEXT_KEY("accountKinds.cash"), SM_TEXT_KEY("accountKinds.card"),
                                         SM_TEXT_KEY("accountKinds.bank"), SM_TEXT_KEY("accountKinds.ewallet"),
                                         SM_TEXT_KEY("accountKinds.other")};
const char *const kMethodTypes[] = {"cash", "card", "bank", "ewallet", "cheque", "other"};
const char *const kMethodTypeNames[] = {SM_TEXT_KEY("methodTypes.cash"),    SM_TEXT_KEY("methodTypes.card"),
                                        SM_TEXT_KEY("methodTypes.bank"),    SM_TEXT_KEY("methodTypes.ewallet"),
                                        SM_TEXT_KEY("methodTypes.cheque"),  SM_TEXT_KEY("methodTypes.other")};

const char kAccountColumns[] =
    "SELECT a.id, a.name, a.kind, a.currency_code, a.opening_balance, a.opening_date, a.balance, a.active, "
    "EXISTS (SELECT 1 FROM account_entries e WHERE e.account_id = a.id) FROM money_accounts a";

MoneyAccount accountFromRow(QSqlQuery &q)
{
    MoneyAccount a;
    a.id = q.value(0).toLongLong();
    a.name = q.value(1).toString();
    a.kind = accountKindFromCode(q.value(2).toString());
    a.currency = q.value(3).toString();
    a.openingBalance = q.value(4).toLongLong();
    a.openingDate = fromStoredDate(q.value(5).toString());
    a.balance = q.value(6).toLongLong();
    a.active = q.value(7).toInt() == 1;
    a.used = q.value(8).toInt() == 1;
    return a;
}

const char kMethodColumns[] = "SELECT m.id, m.name, m.type, m.currency_code, m.account_id, m.fee, m.active, "
                              "m.sort_order, a.name FROM payment_methods m LEFT JOIN money_accounts a ON "
                              "a.id = m.account_id";

PaymentMethod methodFromRow(QSqlQuery &q)
{
    PaymentMethod m;
    m.id = q.value(0).toLongLong();
    m.name = q.value(1).toString();
    m.type = methodTypeFromCode(q.value(2).toString());
    m.currency = q.value(3).toString();
    m.accountId = q.value(4).toLongLong();
    m.fee = q.value(5).toLongLong();
    m.active = q.value(6).toInt() == 1;
    m.sortOrder = q.value(7).toInt();
    m.accountName = q.value(8).toString();
    return m;
}

} // namespace

QString accountKindCode(AccountKind kind)
{
    return QString::fromLatin1(kAccountKinds[int(kind)]);
}

AccountKind accountKindFromCode(const QString &code)
{
    for (int i = 0; i < 5; ++i) {
        if (code == QLatin1String(kAccountKinds[i]))
            return AccountKind(i);
    }
    return AccountKind::Other;
}

QString accountKindName(AccountKind kind)
{
    return T(kAccountKindNames[int(kind)]);
}

QString methodTypeCode(MethodType type)
{
    return QString::fromLatin1(kMethodTypes[int(type)]);
}

MethodType methodTypeFromCode(const QString &code)
{
    for (int i = 0; i < 6; ++i) {
        if (code == QLatin1String(kMethodTypes[i]))
            return MethodType(i);
    }
    return MethodType::Other;
}

QString methodTypeName(MethodType type)
{
    return T(kMethodTypeNames[int(type)]);
}

QString entryKindName(const QString &kind)
{
    const QString key = QStringLiteral(SM_TEXT_PREFIX("entryKinds.")) + kind;
    return Texts::contains(key) ? T(key) : kind;
}

MoneyService::MoneyService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                           const BooksLock &books, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_currencies(currencies)
    , m_books(books)
    , m_clock(clock)
{
}

QList<MoneyAccount> MoneyService::accounts(bool activeOnly) const
{
    QList<MoneyAccount> list;
    QSqlQuery q = m_db.exec(QString::fromLatin1(kAccountColumns)
                            + (activeOnly ? QStringLiteral(" WHERE a.active = 1") : QString())
                            + QStringLiteral(" ORDER BY a.kind <> 'cash', a.sort_order, a.name"));
    while (q.next())
        list.append(accountFromRow(q));
    return list;
}

MoneyAccount MoneyService::account(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kAccountColumns) + QStringLiteral(" WHERE a.id = ?"), {id});
    if (!q.next())
        throw Error(T("moneyAccounts.unknown"));
    return accountFromRow(q);
}

qint64 MoneyService::addAccount(MoneyAccount a)
{
    m_accounts.requireAdmin();
    a.name = a.name.trimmed();
    if (a.name.isEmpty())
        throw Error(T("moneyAccounts.nameMissing"), QStringLiteral("name"));
    if (a.kind == AccountKind::Cash)
        throw Error(T("moneyAccounts.drawersByCurrency"), QStringLiteral("kind"));
    if (!m_currencies.exists(a.currency) || !m_currencies.isActive(a.currency))
        throw Error(T("moneyAccounts.currencyMissing"), QStringLiteral("currency"));
    if (!a.openingDate.isValid())
        a.openingDate = m_clock.today();
    if (m_db.scalar(QStringLiteral("SELECT 1 FROM money_accounts WHERE name = ?"), {a.name}).isValid())
        throw Error(T("moneyAccounts.nameTaken").arg(a.name), QStringLiteral("name"));
    Transaction tx(m_db);
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO money_accounts (name, kind, currency_code, opening_balance, opening_date, "
                       "sort_order, created_at) VALUES (?, ?, ?, ?, ?, (SELECT coalesce(max(sort_order), 0) + 1 FROM "
                       "money_accounts), ?)"),
        {a.name, accountKindCode(a.kind), a.currency, a.openingBalance, toStoredDate(a.openingDate),
         toStoredTime(m_clock.nowUtc())});
    m_audit.record(QStringLiteral("moneyAccountAdded"), QStringLiteral("%1 (%2)").arg(a.name, a.currency));
    tx.commit();
    return id;
}

void MoneyService::updateAccount(const MoneyAccount &changed)
{
    m_accounts.requireAdmin();
    const MoneyAccount old = account(changed.id);
    MoneyAccount a = changed;
    a.name = a.name.trimmed();
    if (a.name.isEmpty())
        throw Error(T("moneyAccounts.nameMissing"), QStringLiteral("name"));
    if ((old.kind == AccountKind::Cash) != (a.kind == AccountKind::Cash))
        throw Error(T("moneyAccounts.drawersByCurrency"), QStringLiteral("kind"));
    if (a.currency != old.currency) {
        if (old.used || old.kind == AccountKind::Cash)
            throw Error(T("moneyAccounts.currencyKept"), QStringLiteral("currency"));
        if (!m_currencies.exists(a.currency))
            throw Error(T("moneyAccounts.currencyMissing"), QStringLiteral("currency"));
        if (m_db.scalar(QStringLiteral("SELECT 1 FROM payment_methods WHERE account_id = ?"), {a.id}).isValid())
            throw Error(T("moneyAccounts.currencyKeptForMethods"), QStringLiteral("currency"));
    }
    if (!a.openingDate.isValid())
        throw Error(T("moneyAccounts.openingDateMissing"), QStringLiteral("openingDate"));
    const qint64 other = m_db.scalarInt(QStringLiteral("SELECT id FROM money_accounts WHERE name = ?"), {a.name});
    if (other != 0 && other != a.id)
        throw Error(T("moneyAccounts.nameTaken").arg(a.name), QStringLiteral("name"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE money_accounts SET name = ?, kind = ?, currency_code = ?, opening_balance = ?, "
                             "opening_date = ? WHERE id = ?"),
              {a.name, accountKindCode(a.kind), a.currency, a.openingBalance, toStoredDate(a.openingDate), a.id});
    QString details = a.name;
    if (old.openingBalance != a.openingBalance || old.openingDate != a.openingDate)
        details += QStringLiteral(": ") + T("auditDetails.openingBalance")
                                              .arg(formatAmount(a.openingBalance, m_currencies.currency(a.currency).decimals),
                                                   toStoredDate(a.openingDate));
    m_audit.record(QStringLiteral("moneyAccountChanged"), details);
    tx.commit();
}

void MoneyService::setAccountActive(qint64 id, bool active)
{
    m_accounts.requireAdmin();
    const MoneyAccount a = account(id);
    if (!active && a.kind == AccountKind::Cash && m_currencies.takesCash(a.currency))
        throw Error(T("moneyAccounts.drawerInUse"));
    if (!active && m_db.scalar(QStringLiteral("SELECT 1 FROM payment_methods WHERE account_id = ? AND active = 1"),
                               {id})
                       .isValid())
        throw Error(T("moneyAccounts.methodsUseIt"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE money_accounts SET active = ? WHERE id = ?"), {active ? 1 : 0, id});
    m_audit.record(active ? QStringLiteral("moneyAccountActivated") : QStringLiteral("moneyAccountDeactivated"), a.name);
    tx.commit();
}

qint64 MoneyService::cashDrawer(const QString &currency) const
{
    return m_db.scalarInt(QStringLiteral("SELECT id FROM money_accounts WHERE kind = 'cash' AND currency_code = ?"),
                          {currency});
}

qint64 MoneyService::ensureCashDrawer(const QString &currency)
{
    const qint64 existing = cashDrawer(currency);
    if (existing != 0) {
        m_db.exec(QStringLiteral("UPDATE money_accounts SET active = 1 WHERE id = ?"), {existing});
        return existing;
    }
    QString name = T("seed.cashDrawer").arg(currency);
    // A name someone already gave another account gets the code twice rather than failing.
    if (m_db.scalar(QStringLiteral("SELECT 1 FROM money_accounts WHERE name = ?"), {name}).isValid())
        name += QLatin1Char(' ') + currency;
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO money_accounts (name, kind, currency_code, opening_balance, opening_date, "
                       "sort_order, created_at) VALUES (?, 'cash', ?, 0, ?, 0, ?)"),
        {name, currency, toStoredDate(m_clock.today()), toStoredTime(m_clock.nowUtc())});
    m_audit.record(QStringLiteral("moneyAccountAdded"), QStringLiteral("%1 (%2)").arg(name, currency));
    return id;
}

QList<PaymentMethod> MoneyService::methods(bool activeOnly) const
{
    QList<PaymentMethod> list;
    QSqlQuery q = m_db.exec(QString::fromLatin1(kMethodColumns)
                            + (activeOnly ? QStringLiteral(" WHERE m.active = 1") : QString())
                            + QStringLiteral(" ORDER BY m.sort_order, m.name"));
    while (q.next())
        list.append(methodFromRow(q));
    return list;
}

PaymentMethod MoneyService::method(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kMethodColumns) + QStringLiteral(" WHERE m.id = ?"), {id});
    if (!q.next())
        throw Error(T("paymentMethods.unknown"));
    return methodFromRow(q);
}

void MoneyService::checkMethod(PaymentMethod *m) const
{
    m->name = m->name.trimmed();
    if (m->name.isEmpty())
        throw Error(T("paymentMethods.nameMissing"), QStringLiteral("name"));
    if (m->fee < 0 || m->fee > kPercentAll)
        throw Error(T("paymentMethods.feeInvalid"), QStringLiteral("fee"));
    if (m->type == MethodType::Cash) {
        m->currency.clear();
        m->accountId = 0;
        return;
    }
    if (m->currency.isEmpty() || !m_currencies.exists(m->currency))
        throw Error(T("paymentMethods.currencyMissing"), QStringLiteral("currency"));
    if (m->accountId == 0)
        throw Error(T("paymentMethods.accountMissing"), QStringLiteral("account"));
    const MoneyAccount a = account(m->accountId);
    if (a.kind == AccountKind::Cash)
        throw Error(T("paymentMethods.notIntoDrawer"), QStringLiteral("account"));
    if (a.currency != m->currency)
        throw Error(T("paymentMethods.accountCurrency").arg(a.name, a.currency), QStringLiteral("account"));
    if (!a.active)
        throw Error(T("paymentMethods.accountInactive").arg(a.name), QStringLiteral("account"));
}

qint64 MoneyService::addMethod(PaymentMethod m)
{
    m_accounts.requireAdmin();
    checkMethod(&m);
    if (m_db.scalar(QStringLiteral("SELECT 1 FROM payment_methods WHERE name = ?"), {m.name}).isValid())
        throw Error(T("paymentMethods.nameTaken").arg(m.name), QStringLiteral("name"));
    Transaction tx(m_db);
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO payment_methods (name, type, currency_code, account_id, fee, sort_order, created_at) "
                       "VALUES (?, ?, ?, ?, ?, (SELECT coalesce(max(sort_order), 0) + 1 FROM payment_methods), ?)"),
        {m.name, methodTypeCode(m.type), m.currency.isEmpty() ? QVariant() : QVariant(m.currency),
         m.accountId == 0 ? QVariant() : QVariant(m.accountId), m.fee, toStoredTime(m_clock.nowUtc())});
    m_audit.record(QStringLiteral("paymentMethodAdded"), m.name);
    tx.commit();
    return id;
}

void MoneyService::updateMethod(const PaymentMethod &changed)
{
    m_accounts.requireAdmin();
    const PaymentMethod old = method(changed.id);
    PaymentMethod m = changed;
    checkMethod(&m);
    if ((old.type == MethodType::Cash) != (m.type == MethodType::Cash))
        throw Error(T("paymentMethods.cashStaysCash"), QStringLiteral("type"));
    const qint64 other = m_db.scalarInt(QStringLiteral("SELECT id FROM payment_methods WHERE name = ?"), {m.name});
    if (other != 0 && other != m.id)
        throw Error(T("paymentMethods.nameTaken").arg(m.name), QStringLiteral("name"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE payment_methods SET name = ?, type = ?, currency_code = ?, account_id = ?, fee = ? "
                             "WHERE id = ?"),
              {m.name, methodTypeCode(m.type), m.currency.isEmpty() ? QVariant() : QVariant(m.currency),
               m.accountId == 0 ? QVariant() : QVariant(m.accountId), m.fee, m.id});
    QString details = m.name;
    if (old.fee != m.fee)
        details += QStringLiteral(": ") + T("auditDetails.fee").arg(formatPercent(old.fee), formatPercent(m.fee));
    m_audit.record(QStringLiteral("paymentMethodChanged"), details);
    tx.commit();
}

void MoneyService::setMethodActive(qint64 id, bool active)
{
    m_accounts.requireAdmin();
    const PaymentMethod m = method(id);
    if (active && m.accountId != 0 && !account(m.accountId).active)
        throw Error(T("paymentMethods.accountInactive").arg(m.accountName));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE payment_methods SET active = ? WHERE id = ?"), {active ? 1 : 0, id});
    m_audit.record(active ? QStringLiteral("paymentMethodActivated") : QStringLiteral("paymentMethodDeactivated"),
                   m.name);
    tx.commit();
}

void MoneyService::moveMethod(qint64 id, int delta)
{
    m_accounts.requireAdmin();
    QList<qint64> ids;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id FROM payment_methods ORDER BY sort_order, name"));
    while (q.next())
        ids.append(q.value(0).toLongLong());
    const int from = ids.indexOf(id);
    const int to = from + delta;
    if (from < 0 || to < 0 || to >= ids.size())
        return;
    ids.move(from, to);
    Transaction tx(m_db);
    for (int i = 0; i < ids.size(); ++i)
        m_db.exec(QStringLiteral("UPDATE payment_methods SET sort_order = ? WHERE id = ?"), {i + 1, ids.at(i)});
    tx.commit();
}

qint64 MoneyService::accountFor(qint64 methodId, const QString &currency) const
{
    const PaymentMethod m = method(methodId);
    if (!m.active)
        throw Error(T("paymentMethods.inactive").arg(m.name));
    if (m.type == MethodType::Cash) {
        if (!m_currencies.takesCash(currency))
            throw Error(T("paymentMethods.noCashIn").arg(currency));
        const qint64 drawer = cashDrawer(currency);
        if (drawer == 0)
            throw Error(T("paymentMethods.noCashIn").arg(currency));
        return drawer;
    }
    if (m.currency != currency)
        throw Error(T("paymentMethods.onlyCurrency").arg(m.name, m.currency));
    return m.accountId;
}

qint64 MoneyService::inAccount(qint64 accountId, qint64 homeAmount, const QDate &date, qint64 typed, qint64 *rate,
                               const QString &field) const
{
    const MoneyAccount a = account(accountId);
    const Currency home = m_currencies.home();
    if (a.currency == home.code) {
        *rate = kRateOne;
        return homeAmount;
    }
    const Currency c = m_currencies.currency(a.currency);
    qint64 amount = typed;
    if (amount <= 0) {
        qint64 dayRate = 0;
        if (!m_currencies.rateOn(a.currency, date, &dayRate))
            throw Error(T("money.typeAccountAmount").arg(a.currency, toStoredDate(date)), field);
        amount = fromHome(homeAmount, home.decimals, dayRate, c.decimals);
        if (amount <= 0)
            throw Error(T("money.tooSmallFor").arg(a.currency), field);
    }
    *rate = impliedRate(amount, c.decimals, homeAmount, home.decimals);
    return amount;
}

qint64 MoneyService::addEntry(const NewAccountEntry &e)
{
    Q_ASSERT(m_db.transactionDepth() > 0);
    if (e.accountId == 0 || !e.date.isValid() || e.kind.isEmpty())
        throw Error(T("moneyAccounts.entryIncomplete"));
    m_books.check(e.date);
    const qint64 userId = m_accounts.currentUser().id;
    return m_db.insert(
        QStringLiteral("INSERT INTO account_entries (account_id, entry_date, amount, kind, document_type, document_id, "
                       "note, reverses_id, created_at, created_by) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {e.accountId, toStoredDate(e.date), e.amount, e.kind, e.documentType,
         e.documentId == 0 ? QVariant() : QVariant(e.documentId), e.note,
         e.reversesId == 0 ? QVariant() : QVariant(e.reversesId), toStoredTime(m_clock.nowUtc()),
         userId == 0 ? QVariant() : QVariant(userId)});
}

qint64 MoneyService::reverseEntry(qint64 entryId, const QDate &date, const QString &note)
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT account_id, amount, kind, document_type, document_id, entry_date FROM "
                                           "account_entries WHERE id = ?"),
                            {entryId});
    if (!q.next())
        throw Error(T("moneyAccounts.entryIncomplete"));
    m_books.check(fromStoredDate(q.value(5).toString()));
    NewAccountEntry e;
    e.accountId = q.value(0).toLongLong();
    e.amount = -q.value(1).toLongLong();
    e.kind = q.value(2).toString();
    e.documentType = q.value(3).toString();
    e.documentId = q.value(4).toLongLong();
    e.date = date;
    e.note = note;
    e.reversesId = entryId;
    return addEntry(e);
}

QList<AccountEntry> MoneyService::entries(qint64 accountId, const QDate &from, const QDate &to) const
{
    const MoneyAccount a = account(accountId);
    // Before the first entry shown: everything up to the day before `from`, opening balance included.
    qint64 running = from.isValid() ? balanceAt(accountId, from.addDays(-1)) : 0;
    QString sql = QStringLiteral("SELECT e.id, e.entry_date, e.amount, e.kind, e.document_type, e.document_id, e.note, "
                                 "e.reverses_id, e.created_at, coalesce(u.username, ''), %1 FROM account_entries e "
                                 "LEFT JOIN users u ON u.id = e.created_by WHERE e.account_id = ?")
                      .arg(entryDocumentNumberSql());
    QVariantList binds{accountId};
    if (from.isValid()) {
        sql += QStringLiteral(" AND e.entry_date >= ?");
        binds << toStoredDate(from);
    }
    if (to.isValid()) {
        sql += QStringLiteral(" AND e.entry_date <= ?");
        binds << toStoredDate(to);
    }
    sql += QStringLiteral(" ORDER BY e.entry_date, e.id");
    QList<AccountEntry> list;
    bool openingAdded = from.isValid() && a.openingDate < from;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next()) {
        AccountEntry e;
        e.id = q.value(0).toLongLong();
        e.accountId = accountId;
        e.date = fromStoredDate(q.value(1).toString());
        if (!openingAdded && a.openingDate <= e.date) {
            running += a.openingBalance;
            openingAdded = true;
        }
        e.amount = q.value(2).toLongLong();
        e.kind = q.value(3).toString();
        e.documentType = q.value(4).toString();
        e.documentId = q.value(5).toLongLong();
        e.note = q.value(6).toString();
        e.reversesId = q.value(7).toLongLong();
        e.createdAt = fromStoredTime(q.value(8).toString());
        e.username = q.value(9).toString();
        e.documentNumber = q.value(10).toString();
        running += e.amount;
        e.balanceAfter = running;
        list.append(e);
    }
    return list;
}

qint64 MoneyService::balanceAt(qint64 accountId, const QDate &date) const
{
    const MoneyAccount a = account(accountId);
    qint64 balance = (a.openingDate.isValid() && a.openingDate <= date) ? a.openingBalance : 0;
    balance += m_db.scalarInt(
        QStringLiteral("SELECT coalesce(sum(amount), 0) FROM account_entries WHERE account_id = ? AND entry_date <= ?"),
        {accountId, toStoredDate(date)});
    return balance;
}

void MoneyService::seedDefaults(const Currency &home)
{
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE currencies SET cash = 1 WHERE code = ?"), {home.code});
    ensureCashDrawer(home.code);
    const QString today = toStoredDate(m_clock.today());
    const QString now = toStoredTime(m_clock.nowUtc());
    struct SeedAccount
    {
        const char *name;
        const char *kind;
    };
    const SeedAccount seedAccounts[] = {{SM_TEXT_KEY("seed.cardTerminal"), "card"},
                                        {SM_TEXT_KEY("seed.bankAccount"), "bank"},
                                        {SM_TEXT_KEY("seed.eWallet"), "ewallet"}};
    QList<qint64> ids;
    int order = 1;
    for (const SeedAccount &s : seedAccounts) {
        ids.append(m_db.insert(QStringLiteral("INSERT INTO money_accounts (name, kind, currency_code, opening_balance, "
                                              "opening_date, sort_order, created_at) VALUES (?, ?, ?, 0, ?, ?, ?)"),
                               {T(s.name), QString::fromLatin1(s.kind), home.code, today, order++, now}));
    }
    struct SeedMethod
    {
        const char *name;
        const char *type;
        int account; // index into ids, or -1 for cash
    };
    const SeedMethod seedMethods[] = {{SM_TEXT_KEY("seed.cash"), "cash", -1},
                                      {SM_TEXT_KEY("seed.card"), "card", 0},
                                      {SM_TEXT_KEY("seed.bankTransfer"), "bank", 1},
                                      {SM_TEXT_KEY("seed.eWalletMethod"), "ewallet", 2}};
    order = 1;
    for (const SeedMethod &s : seedMethods) {
        const bool cash = s.account < 0;
        m_db.insert(QStringLiteral("INSERT INTO payment_methods (name, type, currency_code, account_id, fee, sort_order, "
                                   "created_at) VALUES (?, ?, ?, ?, 0, ?, ?)"),
                    {T(s.name), QString::fromLatin1(s.type), cash ? QVariant() : QVariant(home.code),
                     cash ? QVariant() : QVariant(ids.at(s.account)), order++, now});
    }
    tx.commit();
}

} // namespace sm

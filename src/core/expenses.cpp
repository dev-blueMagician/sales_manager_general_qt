#include "expenses.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "currencies.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "lists.h"
#include "money.h"
#include "moneyaccounts.h"
#include "settings.h"
#include "texts.h"

#include <QSqlQuery>

namespace sm {

namespace {

const char *const kExpenseColumns =
    "e.id, e.number, e.expense_date, e.category_id, c.name, e.description, e.account_id, a.name, e.currency_code, "
    "e.amount, e.rate, e.home_amount, coalesce(e.supplier_id, 0), coalesce(s.name, ''), e.reference, "
    "e.status = 'voided', e.void_reason, coalesce(u.username, ''), coalesce(e.created_by, 0), e.created_at "
    "FROM expenses e JOIN list_items c ON c.id = e.category_id JOIN money_accounts a ON a.id = e.account_id "
    "LEFT JOIN suppliers s ON s.id = e.supplier_id LEFT JOIN users u ON u.id = e.created_by";

Expense readExpense(const QSqlQuery &q)
{
    Expense e;
    e.id = q.value(0).toLongLong();
    e.number = q.value(1).toString();
    e.date = fromStoredDate(q.value(2).toString());
    e.categoryId = q.value(3).toLongLong();
    e.categoryName = q.value(4).toString();
    e.description = q.value(5).toString();
    e.accountId = q.value(6).toLongLong();
    e.accountName = q.value(7).toString();
    e.currency = q.value(8).toString();
    e.amount = q.value(9).toLongLong();
    e.rate = q.value(10).toLongLong();
    e.homeAmount = q.value(11).toLongLong();
    e.supplierId = q.value(12).toLongLong();
    e.supplierName = q.value(13).toString();
    e.reference = q.value(14).toString();
    e.voided = q.value(15).toInt() == 1;
    e.voidReason = q.value(16).toString();
    e.clerk = q.value(17).toString();
    e.clerkId = q.value(18).toLongLong();
    e.createdAt = fromStoredTime(q.value(19).toString());
    return e;
}

} // namespace

QString drawerWarning(MoneyService &money, CurrencyService &currencies, qint64 accountId, qint64 amountOut)
{
    const MoneyAccount a = money.account(accountId);
    if (a.kind != AccountKind::Cash || a.balance - amountOut >= 0)
        return QString();
    return T("moneyAccounts.drawerBelowZero").arg(a.name, formatMoneyCode(a.balance - amountOut, currencies.currency(a.currency)));
}

ExpenseService::ExpenseService(Database &db, AuditLog &audit, AccountService &accounts, SettingsService &settings,
                               CurrencyService &currencies, ListService &lists, MoneyService &money, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_settings(settings)
    , m_currencies(currencies)
    , m_lists(lists)
    , m_money(money)
    , m_clock(clock)
{
}

bool ExpenseService::clerksMayRecord() const
{
    return m_settings.boolValue(setting::kClerkExpenses, false);
}

void ExpenseService::setClerksMayRecord(bool may)
{
    m_accounts.requireAdmin();
    if (may == clerksMayRecord())
        return;
    Transaction tx(m_db);
    m_settings.setBool(setting::kClerkExpenses, may);
    m_audit.record(QStringLiteral("settingsChanged"), T("settings.clerkExpenses"));
    tx.commit();
}

Expense ExpenseService::work(const ExpenseInput &input) const
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    const bool admin = m_accounts.isAdmin();
    if (!admin && !clerksMayRecord())
        throw Error(T("expenses.clerksNotAllowed"));
    Expense e;
    const QDate today = m_clock.today();
    e.date = input.date.isValid() ? input.date : today;
    if (e.date > today)
        throw Error(T("dates.notFuture"), QStringLiteral("date"));
    if (!admin && e.date != today)
        throw Error(T("expenses.todayOnly"), QStringLiteral("date"));
    if (input.categoryId == 0 || !m_lists.itemIsOfKind(input.categoryId, ListKind::ExpenseCategory))
        throw Error(T("expenses.categoryMissing"), QStringLiteral("category"));
    e.categoryId = input.categoryId;
    e.categoryName = m_lists.itemName(input.categoryId);
    e.description = input.description.trimmed();
    if (input.accountId == 0)
        throw Error(T("expenses.accountMissing"), QStringLiteral("account"));
    const MoneyAccount account = m_money.account(input.accountId);
    if (!account.active)
        throw Error(T("paymentMethods.accountInactive").arg(account.name), QStringLiteral("account"));
    const Currency home = m_currencies.home();
    if (!admin && input.accountId != m_money.cashDrawer(home.code))
        throw Error(T("expenses.clerkDrawerOnly"), QStringLiteral("account"));
    e.accountId = account.id;
    e.accountName = account.name;
    e.currency = account.currency;
    if (input.amount <= 0)
        throw Error(T("expenses.amountMissing"), QStringLiteral("amount"));
    e.amount = input.amount;
    if (input.rate > 0 && e.currency != home.code) {
        if (!admin)
            throw Error(T("customerPayments.rateAdminOnly"), QStringLiteral("rate"));
        e.rate = input.rate;
    } else {
        e.rate = m_currencies.rateFor(e.currency, e.date);
    }
    e.homeAmount = toHome(e.amount, m_currencies.currency(e.currency).decimals, e.rate, home.decimals);
    if (input.supplierId != 0) {
        e.supplierName = m_db.scalar(QStringLiteral("SELECT name FROM suppliers WHERE id = ?"), {input.supplierId}).toString();
        if (e.supplierName.isEmpty())
            throw Error(T("suppliers.unknown"), QStringLiteral("supplier"));
        e.supplierId = input.supplierId;
    }
    e.reference = input.reference.trimmed();
    e.warning = drawerWarning(m_money, m_currencies, e.accountId, e.amount);
    return e;
}

Expense ExpenseService::preview(const ExpenseInput &input) const
{
    return work(input);
}

qint64 ExpenseService::record(const ExpenseInput &input)
{
    const Expense e = work(input);
    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("EX"), e.date.year());
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO expenses (number, expense_date, category_id, description, account_id, currency_code, "
                       "amount, rate, home_amount, supplier_id, reference, created_at, created_by) "
                       "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, toStoredDate(e.date), e.categoryId, e.description, e.accountId, e.currency, e.amount, e.rate,
         e.homeAmount, e.supplierId == 0 ? QVariant() : QVariant(e.supplierId), e.reference,
         toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
    NewAccountEntry entry;
    entry.accountId = e.accountId;
    entry.date = e.date;
    entry.amount = -e.amount;
    entry.kind = QStringLiteral("expense");
    entry.documentType = QStringLiteral("expense");
    entry.documentId = id;
    entry.note = e.description.isEmpty() ? e.categoryName : e.description;
    const qint64 entryId = m_money.addEntry(entry);
    m_db.exec(QStringLiteral("UPDATE expenses SET entry_id = ? WHERE id = ?"), {entryId, id});
    m_audit.record(QStringLiteral("expenseRecorded"),
                   T("auditDetails.expense").arg(number, e.categoryName,
                                                 formatMoneyCode(e.amount, m_currencies.currency(e.currency)), e.accountName));
    tx.commit();
    return id;
}

void ExpenseService::voidExpense(qint64 id, const QString &reason)
{
    m_accounts.requireAdmin();
    const Expense e = expense(id);
    if (e.voided)
        throw Error(T("expenses.alreadyVoided").arg(e.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("expenses.voidReasonMissing"), QStringLiteral("reason"));
    Transaction tx(m_db);
    const qint64 entry = m_db.scalarInt(QStringLiteral("SELECT entry_id FROM expenses WHERE id = ?"), {id});
    m_money.reverseEntry(entry, m_clock.today(), reason.trimmed());
    m_db.exec(QStringLiteral("UPDATE expenses SET status = 'voided', voided_at = ?, voided_by = ?, void_reason = ? "
                             "WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, reason.trimmed(), id});
    m_audit.record(QStringLiteral("expenseVoided"), QStringLiteral("%1: %2").arg(e.number, reason.trimmed()));
    tx.commit();
}

QList<Expense> ExpenseService::expenses(ExpenseFilter f) const
{
    QString sql = QStringLiteral("SELECT %1 WHERE 1 = 1").arg(QLatin1String(kExpenseColumns));
    QVariantList binds;
    if (!m_accounts.isAdmin()) {
        // A clerk sees only their own of the day.
        f.from = m_clock.today();
        f.to = f.from;
        sql += QStringLiteral(" AND e.created_by = ?");
        binds << m_accounts.currentUser().id;
    }
    if (f.from.isValid()) {
        sql += QStringLiteral(" AND e.expense_date >= ?");
        binds << toStoredDate(f.from);
    }
    if (f.to.isValid()) {
        sql += QStringLiteral(" AND e.expense_date <= ?");
        binds << toStoredDate(f.to);
    }
    if (f.categoryId != 0) {
        sql += QStringLiteral(" AND e.category_id = ?");
        binds << f.categoryId;
    }
    if (f.accountId != 0) {
        sql += QStringLiteral(" AND e.account_id = ?");
        binds << f.accountId;
    }
    if (f.status == 0)
        sql += QStringLiteral(" AND e.status = 'posted'");
    else if (f.status == 1)
        sql += QStringLiteral(" AND e.status = 'voided'");
    static const OrderColumns columns = {
        {QStringLiteral("number"), QStringLiteral("e.number")},
        {QStringLiteral("date"), QStringLiteral("e.expense_date")},
        {QStringLiteral("category"), QStringLiteral("c.name")},
        {QStringLiteral("description"), QStringLiteral("e.description")},
        {QStringLiteral("account"), QStringLiteral("a.name")},
        {QStringLiteral("amount"), QStringLiteral("e.home_amount")},
        {QStringLiteral("by"), QStringLiteral("u.username")}};
    sql += orderBy(f.order, columns, QStringLiteral("e.expense_date DESC, e.id DESC")) + QStringLiteral(" LIMIT 2000");
    QList<Expense> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        list.append(readExpense(q));
    return list;
}

Expense ExpenseService::expense(qint64 id) const
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT %1 WHERE e.id = ?").arg(QLatin1String(kExpenseColumns)), {id});
    if (!q.next())
        throw Error(T("expenses.notFound"));
    return readExpense(q);
}

} // namespace sm

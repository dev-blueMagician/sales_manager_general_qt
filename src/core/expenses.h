#ifndef SM_EXPENSES_H
#define SM_EXPENSES_H

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>

#include "listorder.h"

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class CurrencyService;
class Database;
class ListService;
class MoneyService;
class SettingsService;

// FR-F1: money paid out for running the shop.
struct ExpenseInput
{
    QDate date;
    qint64 categoryId = 0;
    QString description;
    qint64 accountId = 0;  // paid from
    qint64 amount = 0;     // in the account's currency
    qint64 rate = 0;       // 0 for the day's rate; an admin may type the one used
    qint64 supplierId = 0; // optional
    QString reference;
};

struct Expense
{
    qint64 id = 0;
    QString number;
    QDate date;
    qint64 categoryId = 0;
    QString categoryName;
    QString description;
    qint64 accountId = 0;
    QString accountName;
    QString currency;
    qint64 amount = 0;
    qint64 rate = 0;
    qint64 homeAmount = 0;
    qint64 supplierId = 0;
    QString supplierName;
    QString reference;
    bool voided = false;
    QString voidReason;
    QString clerk;
    qint64 clerkId = 0;
    QDateTime createdAt;
    QString warning; // from preview(): a cash drawer would go below zero (warned, not blocked)
};

struct ExpenseFilter
{
    QDate from;
    QDate to;
    qint64 categoryId = 0;
    qint64 accountId = 0;
    int status = -1; // -1 all, 0 standing, 1 voided
    ListOrder order; // keys: number, date, category, description, account, amount, by (NFR-12)
};

// Expenses (section 11). An admin records any; a clerk only when allowed, from the home cash drawer, for today,
// and sees only their own of the day. Voiding, by an admin with a reason, puts the money back.
class ExpenseService
{
public:
    ExpenseService(Database &db, AuditLog &audit, AccountService &accounts, SettingsService &settings,
                   CurrencyService &currencies, ListService &lists, MoneyService &money, const Clock &clock);

    // Whether clerks may record expenses (off unless set).
    bool clerksMayRecord() const;
    void setClerksMayRecord(bool may);

    // The rate, home amount and any warning, without saving. Throws Error.
    Expense preview(const ExpenseInput &input) const;
    qint64 record(const ExpenseInput &input);
    void voidExpense(qint64 id, const QString &reason);

    // Newest first.
    QList<Expense> expenses(ExpenseFilter filter) const;
    Expense expense(qint64 id) const;

private:
    Expense work(const ExpenseInput &input) const;

    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    SettingsService &m_settings;
    CurrencyService &m_currencies;
    ListService &m_lists;
    MoneyService &m_money;
    const Clock &m_clock;
};

// A warning when taking an amount out of a cash drawer would leave it below zero (FR-C7), or empty.
QString drawerWarning(MoneyService &money, CurrencyService &currencies, qint64 accountId, qint64 amountOut);

} // namespace sm

#endif

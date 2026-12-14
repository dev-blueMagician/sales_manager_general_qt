#ifndef SM_DAYCLOSE_H
#define SM_DAYCLOSE_H

#include "approvals.h"

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>

namespace sm {

class AccountService;
class AuditLog;
class BooksLock;
class Clock;
class CurrencyService;
class Database;
class MoneyService;
class SettingsService;

// One cash drawer at a day close (FR-C9).
struct DrawerCount
{
    qint64 accountId = 0;
    QString accountName;
    QString currency;
    qint64 expected = 0;        // the drawer's balance at the end of the day
    qint64 counted = -1;        // -1 when it wasn't counted
    qint64 difference = 0;      // counted less expected
    qint64 rate = 0;            // 0 when the currency had no rate
    qint64 homeDifference = 0;
    bool isCounted() const { return counted >= 0; }
};

// The day's takings by payment method and currency: sales less change, customer payments, less refunds.
struct Taking
{
    QString methodName;
    QString currency;
    qint64 amount = 0;
    qint64 homeAmount = 0;
};

struct DrawerCountInput
{
    qint64 accountId = 0;
    qint64 counted = 0;
};

struct DayCloseInput
{
    QDate date; // today unless an admin closes another day
    QList<DrawerCountInput> counts;
    QString note;
    QList<qint64> approvalIds;
};

struct DayClose
{
    qint64 id = 0;
    QDate date;
    QString note;
    QString clerk;
    QDateTime createdAt;
    QString approvedBy;
    QList<DrawerCount> drawers;
    QList<Taking> takings;
    qint64 takingsTotal = 0;    // home currency
    qint64 differenceTotal = 0; // the drawers' differences in the home currency, those with a rate
    QList<ApprovalNeed> needs;  // from preview(): what a clerk needs approved
};

// The day close (FR-C9). Each close is kept; the day can be closed again later, which books only what changed.
class DayCloseService
{
public:
    DayCloseService(Database &db, AuditLog &audit, AccountService &accounts, SettingsService &settings,
                    ApprovalService &approvals, CurrencyService &currencies, MoneyService &money,
                    const BooksLock &books, const Clock &clock);

    // The difference a clerk may leave without approval, in home minor units (10 home units unless set).
    qint64 differenceLimit() const;
    void setDifferenceLimit(qint64 homeMinor);

    // The drawers with what they should hold, the counts typed so far and the day's takings. Throws Error.
    DayClose preview(const DayCloseInput &input) const;
    // Books each difference to its drawer. Throws ApprovalNeeded for a clerk over the limit, or Error.
    qint64 close(const DayCloseInput &input);

    // Newest first.
    QList<DayClose> closes(const QDate &from, const QDate &to) const;
    DayClose dayClose(qint64 id) const;

private:
    DayClose work(const DayCloseInput &input) const;
    QList<Taking> takingsOn(const QDate &date) const;
    void loadDetails(DayClose *close) const;

    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    SettingsService &m_settings;
    ApprovalService &m_approvals;
    CurrencyService &m_currencies;
    MoneyService &m_money;
    const BooksLock &m_books;
    const Clock &m_clock;
};

} // namespace sm

#endif

#ifndef SM_TRANSFERS_H
#define SM_TRANSFERS_H

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>

#include "listorder.h"

class QSqlQuery;

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class CurrencyService;
class Database;
class MoneyService;

// FR-F3 and FR-F4: money moved between accounts, or put in or taken out by the owner (kept apart from expenses).
enum class TransferKind { Transfer, OwnerIn, OwnerOut };
QString transferKindCode(TransferKind kind);
TransferKind transferKindFromCode(const QString &code);

struct TransferInput
{
    TransferKind kind = TransferKind::Transfer;
    QDate date;
    qint64 fromAccountId = 0; // not for money put in
    qint64 fromAmount = 0;    // what left, in the account's currency
    qint64 toAccountId = 0;   // not for money taken out
    qint64 toAmount = 0;      // what arrived, when the currencies differ; otherwise what left
    QString reference;
    QString note;
};

struct Transfer
{
    qint64 id = 0;
    QString number;
    TransferKind kind = TransferKind::Transfer;
    QDate date;
    qint64 fromAccountId = 0;
    QString fromAccountName;
    QString fromCurrency;
    qint64 fromAmount = 0;
    qint64 fromRate = 0;
    qint64 toAccountId = 0;
    QString toAccountName;
    QString toCurrency;
    qint64 toAmount = 0;
    qint64 toRate = 0;
    qint64 homeAmount = 0; // what left in the home currency (what arrived, for money put in)
    QString reference;
    QString note;
    bool reversed = false;
    QString reverseReason;
    QString clerk;
    QDateTime createdAt;
    QString warning; // from preview(): a cash drawer would go below zero
};

// Transfers and the owner's money (section 11), admins only. A transfer is reversed with a reason.
class TransferService
{
public:
    TransferService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                    MoneyService &money, const Clock &clock);

    Transfer preview(const TransferInput &input) const;
    qint64 record(const TransferInput &input);
    void reverse(qint64 id, const QString &reason);
    // Newest first unless ordered otherwise (keys: number, date, what, from, to, amount); at most 2,000.
    QList<Transfer> transfers(const QDate &from = QDate(), const QDate &to = QDate(),
                              const ListOrder &order = ListOrder()) const;
    Transfer transfer(qint64 id) const;

private:
    Transfer work(const TransferInput &input) const;
    Transfer readTransfer(const QSqlQuery &q) const;

    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    CurrencyService &m_currencies;
    MoneyService &m_money;
    const Clock &m_clock;
};

} // namespace sm

#endif

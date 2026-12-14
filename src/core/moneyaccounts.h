#ifndef SM_MONEYACCOUNTS_H
#define SM_MONEYACCOUNTS_H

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
struct Currency;

// Money accounts (FR-C7): where money is. Cash drawers are made by the currency service, one per cash currency.
enum class AccountKind { Cash, Card, Bank, EWallet, Other };
QString accountKindCode(AccountKind kind);
AccountKind accountKindFromCode(const QString &code);
QString accountKindName(AccountKind kind);

// Payment methods (FR-C6): how customers pay.
enum class MethodType { Cash, Card, Bank, EWallet, Cheque, Other };
QString methodTypeCode(MethodType type);
MethodType methodTypeFromCode(const QString &code);
QString methodTypeName(MethodType type);

// What an account entry's kind is called (FR-F5): sale, change, refund, expense, transfer, ...
QString entryKindName(const QString &kind);

struct MoneyAccount
{
    qint64 id = 0;
    QString name;
    AccountKind kind = AccountKind::Bank;
    QString currency;
    qint64 openingBalance = 0; // in the account's currency
    QDate openingDate;
    qint64 balance = 0;        // read only: the opening balance plus every entry
    bool active = true;
    bool used = false;         // read only: it has entries
};

struct PaymentMethod
{
    qint64 id = 0;
    QString name;
    MethodType type = MethodType::Card;
    QString currency;    // empty for cash, which takes any cash currency
    qint64 accountId = 0; // 0 for cash, which goes into the drawer of its currency
    qint64 fee = 0;      // merchant fee, hundredths of a percent
    bool active = true;
    int sortOrder = 0;
    QString accountName; // read only
};

// An amount into (positive) or out of (negative) an account, written by the service that records the document.
struct NewAccountEntry
{
    qint64 accountId = 0;
    QDate date;
    qint64 amount = 0;
    QString kind;         // sale, change, refund, supplierPayment, customerPayment, expense, transfer, owner, ...
    QString documentType; // the table the document is in
    qint64 documentId = 0;
    QString note;
    qint64 reversesId = 0;
};

struct AccountEntry
{
    qint64 id = 0;
    qint64 accountId = 0;
    QDate date;
    qint64 amount = 0;
    QString kind;
    QString documentType;
    qint64 documentId = 0;
    QString note;
    qint64 reversesId = 0;
    QString documentNumber; // the number of the document it came from, if it has one
    QDateTime createdAt;
    QString username;
    qint64 balanceAfter = 0; // the balance after this entry, in date order
};

class MoneyService
{
public:
    MoneyService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                 const BooksLock &books, const Clock &clock);

    QList<MoneyAccount> accounts(bool activeOnly = false) const;
    MoneyAccount account(qint64 id) const;
    // Admins only. Cash drawers aren't added by hand: they come with each cash currency. Throw Error.
    qint64 addAccount(MoneyAccount account);
    void updateAccount(const MoneyAccount &account);
    void setAccountActive(qint64 id, bool active);
    // The drawer of a currency, or 0.
    qint64 cashDrawer(const QString &currency) const;
    // Makes the drawer of a cash currency if it doesn't exist yet (called inside the currency service's change).
    qint64 ensureCashDrawer(const QString &currency);

    QList<PaymentMethod> methods(bool activeOnly = false) const;
    PaymentMethod method(qint64 id) const;
    qint64 addMethod(PaymentMethod method);
    void updateMethod(const PaymentMethod &method);
    void setMethodActive(qint64 id, bool active);
    void moveMethod(qint64 id, int delta);
    // The account a payment by this method, in this currency, goes into. Throws Error if the method can't take that
    // currency.
    qint64 accountFor(qint64 methodId, const QString &currency) const;
    // FR-C10: what an amount owed in the home currency comes to in an account: the same in a home-currency account;
    // otherwise `typed` when the two sides agreed it (above 0), or its value at the day's rate for the account's
    // currency. Gives the rate the two amounts imply (home units for one of the account's). Throws Error, naming
    // `field`, when there is no rate to work it out with.
    qint64 inAccount(qint64 accountId, qint64 homeAmount, const QDate &date, qint64 typed, qint64 *rate,
                     const QString &field = QStringLiteral("accountAmount")) const;

    // Writes one entry. Call inside the transaction that records the document; the account's balance follows by
    // trigger.
    qint64 addEntry(const NewAccountEntry &entry);
    // Writes the exact opposite of an entry, dated `date`.
    qint64 reverseEntry(qint64 entryId, const QDate &date, const QString &note);
    // Entries in date order, with the balance after each; from and to may be invalid for no limit.
    QList<AccountEntry> entries(qint64 accountId, const QDate &from = QDate(), const QDate &to = QDate()) const;
    // The balance at the end of a day: the opening balance (from its date) plus every entry up to that day.
    qint64 balanceAt(qint64 accountId, const QDate &date) const;

    // The starting accounts and methods (FR-C6, FR-C7), at first run.
    void seedDefaults(const Currency &home);

private:
    void checkMethod(PaymentMethod *method) const;

    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    CurrencyService &m_currencies;
    const BooksLock &m_books;
    const Clock &m_clock;
};

} // namespace sm

#endif

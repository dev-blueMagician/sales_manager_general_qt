#ifndef SM_CUSTOMERS_H
#define SM_CUSTOMERS_H

#include <QDate>
#include <QList>
#include <QString>

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class Database;
class ReceivablesService;
class SettingsService;

// A customer (FR-K1). Only a name or a phone number is needed.
struct Customer
{
    qint64 id = 0;
    QString name;
    QString phone;
    QString email;
    QString address;
    QString taxNumber;
    int paymentTerms = -1;   // days; -1 for the shop's default
    qint64 creditLimit = -1; // home minor units; -1 for none
    QString notes;
    bool active = true;
    bool erased = false;     // read only: an admin erased the personal details (FR-K7)
    // The name, or the phone number when there is no name.
    QString displayName() const;
};

// A row of the customers list, with what the customer owes less their credit (FR-K8).
struct CustomerRow
{
    Customer customer;
    qint64 balance = 0;  // above 0: what they owe; below 0: their store credit
    QDate owingSince;    // the date of the oldest sale still owing, when they owe
    qint64 overdue = 0;  // what is past its due date
    QDate lastVisit;
};

// Which customers the list shows by their balance (FR-K8).
enum class BalanceFilter
{
    Any,
    Owes,
    Overdue,
    HasCredit
};

// One entry of a customer's history (FR-K2).
struct CustomerHistoryRow
{
    QDate date;
    QString kind; // sale, return, payment, payback (store credit paid back), or delivery (cash collected on
                  // delivery; documentId is the sale's)
    qint64 documentId = 0;
    QString number;
    qint64 amount = 0;
    qint64 outstanding = 0; // for a sale: what it still owes
    bool voided = false;
};

struct CustomerHistory
{
    qint64 totalSpent = 0; // sales less returns, voided ones left out
    QDate lastVisit;
    qint64 owed = 0;
    qint64 credit = 0;
    QDate owingSince;   // the date of the oldest sale still owing
    qint64 overdue = 0; // what is past its due date
    QList<CustomerHistoryRow> rows; // newest first
    qint64 balance() const { return owed - credit; }
};

// Customers (section 8). Anyone adds and edits them; erasing is for admins (FR-K7).
class CustomerService
{
public:
    CustomerService(Database &db, AuditLog &audit, AccountService &accounts, SettingsService &settings,
                    ReceivablesService &receivables, const Clock &clock);

    // Searched by name or phone, as typed; inactive ones only when asked. By balance: those who owe, those with some
    // of it overdue, or those in credit.
    QList<CustomerRow> customers(const QString &search = QString(), bool includeInactive = false,
                                 BalanceFilter balance = BalanceFilter::Any) const;
    // For the sale screen: active customers whose name or phone contains the text, best matches first.
    QList<Customer> find(const QString &text, int limit = 20) const;
    Customer customer(qint64 id) const;
    // Adds or changes a customer; returns the id. The audit log names the fields that changed, never their values.
    // Throws Error.
    qint64 save(Customer customer);
    void setActive(qint64 id, bool active);
    // FR-K7: admins only. Refused while the customer owes money or has credit.
    void erase(qint64 id);
    CustomerHistory history(qint64 id) const;

    // The days a sale on credit is due after, for customers without their own (30 unless set; FR-K3).
    int defaultPaymentTerms() const;
    void setDefaultPaymentTerms(int days);
    // The days a customer gets to pay: their own or the shop's.
    int paymentTerms(const Customer &customer) const;

private:
    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    SettingsService &m_settings;
    ReceivablesService &m_receivables;
    const Clock &m_clock;
};

// A sale that still owes something (FR-K3).
struct OpenSale
{
    qint64 saleId = 0;
    QString number;
    qint64 customerId = 0;
    QString customerName;
    QDate date;
    QDate dueDate;
    qint64 total = 0;
    qint64 outstanding = 0;
};

struct CustomerBalance
{
    qint64 owed = 0;
    qint64 credit = 0;
    // Filled by ReceivablesService::account() only.
    QDate owingSince;   // the date of the oldest sale still owing
    qint64 overdue = 0; // what is past its due date (the sale date plus the customer's terms) as of today
    qint64 balance() const { return owed - credit; }
};

// What customers owe (FR-K3), in the home currency. Sales are paid at the counter, then by "sources": the credit of
// a return and (from build step 6) customer payments. Allocations say how much of a source went to which sale, or
// was paid out (no sale); what a source hasn't been used for is the customer's credit. Allocations are insert-only:
// undoing one is an opposite row.
class ReceivablesService
{
public:
    ReceivablesService(Database &db, AccountService &accounts, const Clock &clock);

    qint64 outstanding(qint64 saleId) const;
    qint64 unused(const QString &sourceType, qint64 sourceId) const;
    CustomerBalance balance(qint64 customerId) const;
    // FR-K8: the balance with since when the customer owes and how much of it is overdue today.
    CustomerBalance account(qint64 customerId) const;
    // Oldest due first; every customer's when customerId is 0.
    QList<OpenSale> openSales(qint64 customerId = 0) const;

    // --- For the sale and return services, inside their transactions ---
    // saleId 0 records an amount paid out of the source (a refund, or with paybackId, store credit paid back).
    void allocate(const QString &sourceType, qint64 sourceId, qint64 saleId, qint64 amount, const QDate &date,
                  qint64 paybackId = 0);
    // FR-K5: pays back exactly `amount` of the customer's unused credit, oldest first, for a payback.
    void payBackCredit(qint64 customerId, qint64 paybackId, qint64 amount, const QDate &date);
    // Gives the credit a payback paid back to the sources it came from, when the payback is voided.
    void undoPayback(qint64 paybackId, const QDate &date);
    // The number of a standing payback that paid back some of this source's credit, or an empty string. A source
    // with credit paid back can't be voided until the payback is.
    QString paidBackBy(const QString &sourceType, qint64 sourceId) const;
    // Uses the customer's unused credit, oldest first: on firstSale (if given) first, then on the sales due first.
    // Returns how much was used.
    qint64 applyCredit(qint64 customerId, const QDate &date, qint64 firstSale = 0);
    // Uses exactly `amount` of the customer's unused credit, oldest first, on one sale.
    void useCredit(qint64 customerId, qint64 saleId, qint64 amount, const QDate &date);
    // Undoes every allocation to a sale (the sources get the amounts back).
    void unallocateSale(qint64 saleId, const QDate &date);
    // Undoes every allocation from a source.
    void unallocateSource(const QString &sourceType, qint64 sourceId, const QDate &date);

private:
    struct Source
    {
        QString type;
        qint64 id = 0;
        qint64 unused = 0;
    };
    // The customer's sources with something unused, oldest first.
    QList<Source> sourcesWithCredit(qint64 customerId) const;

    Database &m_db;
    AccountService &m_accounts;
    const Clock &m_clock;
};

} // namespace sm

#endif

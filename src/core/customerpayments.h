#ifndef SM_CUSTOMERPAYMENTS_H
#define SM_CUSTOMERPAYMENTS_H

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
class CustomerService;
class Database;
class MoneyService;
class ReceivablesService;

// A payment from a customer toward what they owe (FR-K4).
struct CustomerPaymentInput
{
    qint64 customerId = 0;
    QDate date;           // today unless an admin chooses another day
    qint64 methodId = 0;
    QString currency;     // empty: the method's currency, or the home currency for cash
    qint64 amount = 0;    // in that currency
    qint64 rate = 0;      // 0 for the day's rate; an admin may type the one used
    QString reference;
    QString note;
    QList<qint64> saleIds; // the sales to pay first; the rest goes to the oldest due
};

// How much of a payment went to a sale.
struct PaymentAllocation
{
    qint64 saleId = 0;
    QString saleNumber;
    qint64 amount = 0;
};

struct CustomerPayment
{
    qint64 id = 0;
    QString number;
    qint64 customerId = 0;
    QString customerName;
    QDate date;
    qint64 methodId = 0;
    QString methodName;
    qint64 accountId = 0;
    QString accountName;
    QString currency;
    qint64 amount = 0;
    qint64 rate = 0;
    qint64 homeAmount = 0;
    qint64 fee = 0;     // the method's fee then, hundredths of a percent
    qint64 unused = 0;  // the credit it leaves, in the home currency
    QString reference;
    QString note;
    bool voided = false;
    QString voidReason;
    QString clerk;
    QDateTime createdAt;
    QList<PaymentAllocation> allocations; // what it pays, as it stands
    qint64 balanceAfter = 0;              // from preview(): the customer's balance once it is saved
};

// Store credit paid back to a customer (FR-K5): out of the method's account, in any currency (FR-C10).
struct PaybackInput
{
    qint64 customerId = 0;
    QDate date;        // today unless an admin chooses another day
    qint64 methodId = 0;
    QString currency;  // empty: the method's currency, or the home currency for cash
    qint64 amount = 0; // in that currency
    qint64 rate = 0;   // 0 for the day's rate; an admin may type the one used
    QString reference;
    QString note;
};

struct CustomerPayback
{
    qint64 id = 0;
    QString number;    // numbered with the customer payments (CP-)
    qint64 customerId = 0;
    QString customerName;
    QDate date;
    qint64 methodId = 0;
    QString methodName;
    qint64 accountId = 0;
    QString accountName;
    QString currency;
    qint64 amount = 0;
    qint64 rate = 0;
    qint64 homeAmount = 0; // the credit it pays back
    QString reference;
    QString note;
    bool voided = false;
    QString voidReason;
    QString clerk;
    QDateTime createdAt;
    qint64 creditAfter = 0; // from previewPayback(): the customer's credit once it is saved
};

// One row of a customer statement (FR-K6): what it adds to what the customer owes (negative takes off).
struct CustomerStatementRow
{
    QDate date;
    QString document;
    QString description;
    qint64 amount = 0;
    qint64 balance = 0; // after this row
};

struct CustomerStatement
{
    qint64 opening = 0;
    QList<CustomerStatementRow> rows;
    qint64 closing = 0;
};

// Customer payments and statements (section 8), in the home currency. A payment goes into its method's account and
// pays the chosen sales first, then the oldest due; what is left is the customer's credit, used on their next sales.
class CustomerPaymentService
{
public:
    CustomerPaymentService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                           MoneyService &money, CustomerService &customers, ReceivablesService &receivables,
                           const Clock &clock);

    // Works out the payment's rate, home amount and what it would pay, without saving. Throws Error.
    CustomerPayment preview(const CustomerPaymentInput &input) const;
    // Anyone signed in; a clerk only for today, at the day's rate. Returns the payment's id. Throws Error.
    qint64 pay(const CustomerPaymentInput &input);
    // Admins only, with a reason: what it paid is owed again.
    void voidPayment(qint64 id, const QString &reason);

    // Newest first unless ordered otherwise (keys: number, date, method, amount, unused); every customer's when
    // customerId is 0; at most 2,000.
    QList<CustomerPayment> payments(qint64 customerId = 0, const QDate &from = QDate(), const QDate &to = QDate(),
                                    const ListOrder &order = ListOrder()) const;
    CustomerPayment payment(qint64 id) const;

    // FR-K5: store credit paid back, never more than the customer's credit, the oldest credit first. Anyone signed
    // in; a clerk only for today, from a cash drawer, at the day's rate (D16). Throw Error.
    CustomerPayback previewPayback(const PaybackInput &input) const;
    qint64 payBack(const PaybackInput &input);
    // Admins only, with a reason: the credit comes back.
    void voidPayback(qint64 id, const QString &reason);
    // Newest first; every customer's when customerId is 0; at most 2,000.
    QList<CustomerPayback> paybacks(qint64 customerId = 0, const QDate &from = QDate(), const QDate &to = QDate()) const;
    CustomerPayback payback(qint64 id) const;

    // FR-K6, admins only: what was owed before the period, then each sale, return, payment and store credit paid
    // back, voids on the day they were voided.
    CustomerStatement statement(qint64 customerId, const QDate &from, const QDate &to) const;

private:
    CustomerPayment work(const CustomerPaymentInput &input) const;
    CustomerPayback workPayback(const PaybackInput &input) const;

    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    CurrencyService &m_currencies;
    MoneyService &m_money;
    CustomerService &m_customers;
    ReceivablesService &m_receivables;
    const Clock &m_clock;
};

} // namespace sm

#endif

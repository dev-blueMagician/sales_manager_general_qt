#ifndef SM_PAYABLES_H
#define SM_PAYABLES_H

#include <QDate>
#include <QList>
#include <QString>

#include "listorder.h"

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class CurrencyService;
class Database;
class MoneyService;

// What a purchase still owes (FR-P8).
struct OpenPurchase
{
    qint64 purchaseId = 0;
    QString number;
    qint64 supplierId = 0;
    QString supplierName;
    QString invoiceNumber;
    QDate invoiceDate;
    QDate dueDate;
    QString currency;
    qint64 total = 0;
    qint64 outstanding = 0;
};

// A supplier's balance in one currency: what is owed less the credit with them.
struct SupplierBalance
{
    QString currency;
    qint64 owed = 0;
    qint64 credit = 0;
    qint64 balance() const { return owed - credit; }
};

// A payment to a supplier (FR-P9).
struct SupplierPaymentInput
{
    qint64 supplierId = 0;
    QDate date;
    qint64 accountId = 0;
    qint64 accountAmount = 0; // what leaves the account, in its currency
    QString currency;         // what it pays off: the purchases' currency
    qint64 agreedAmount = 0;  // what it pays off when the currencies differ and the supplier agreed an amount; 0 to
                              // work it out at the day's rates
    qint64 rate = 0;          // the rate for the paid currency when it is the account's; 0 for the day's (admins)
    QString reference;
    QString note;
    QList<qint64> purchaseIds; // the purchases to pay first; the rest goes to the oldest due
};

struct SupplierPayment
{
    qint64 id = 0;
    QString number;
    qint64 supplierId = 0;
    QString supplierName;
    QDate date;
    qint64 accountId = 0;
    QString accountName;
    qint64 accountAmount = 0;
    QString accountCurrency;
    QString currency;
    qint64 amount = 0;
    qint64 rate = 0;
    qint64 homeAmount = 0;
    qint64 unused = 0; // credit left
    QString reference;
    QString note;
    bool voided = false;
    QString voidReason;
};

// One row of a supplier statement (FR-P11).
struct StatementRow
{
    QDate date;
    QString document;
    QString description;
    qint64 amount = 0;  // what it adds to what is owed (negative takes off)
    qint64 balance = 0; // after this row
};

struct SupplierStatement
{
    QString currency;
    qint64 opening = 0;
    QList<StatementRow> rows;
    qint64 closing = 0;
};

// Payables (section 7): what purchases owe, the credit with suppliers, payments and what they pay. Payments and
// return credits are "sources"; allocations say how much of a source went to which purchase (or, for a return,
// was refunded). Allocations are insert-only: undoing one is an opposite row.
class PayablesService
{
public:
    PayablesService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                    MoneyService &money, const Clock &clock);

    qint64 outstanding(qint64 purchaseId) const;
    // What a payment or a return's credit hasn't been used for yet.
    qint64 unused(const QString &sourceType, qint64 sourceId) const;
    QList<OpenPurchase> openPurchases(qint64 supplierId = 0, const QString &currency = QString()) const;
    QList<SupplierBalance> balances(qint64 supplierId) const;

    // FR-P9: admins only. Returns the payment's id. Throws Error.
    qint64 pay(const SupplierPaymentInput &input);
    // Works out what a payment pays off and its rate, without saving: the form shows it as it is typed.
    void preview(const SupplierPaymentInput &input, qint64 *amount, qint64 *rate, qint64 *homeAmount) const;
    void voidPayment(qint64 paymentId, const QString &reason);
    // Newest first unless ordered otherwise (keys: number, date, supplier, account, paid, paysOff, unused).
    QList<SupplierPayment> payments(qint64 supplierId = 0, int limit = 500, const ListOrder &order = ListOrder()) const;
    SupplierPayment payment(qint64 id) const;

    // --- For the purchase and return services, inside their transactions ---
    void allocate(const QString &sourceType, qint64 sourceId, qint64 purchaseId, qint64 amount, const QDate &date);
    // Uses the supplier's unused credit in a currency on its open purchases: the oldest credit first, on the
    // purchase due first.
    void applyCredit(qint64 supplierId, const QString &currency, const QDate &date);
    // Undoes every allocation to a purchase (they become credit again).
    void unallocatePurchase(qint64 purchaseId, const QDate &date);
    // Undoes every allocation from a source.
    void unallocateSource(const QString &sourceType, qint64 sourceId, const QDate &date);

    // FR-P11: purchases (by invoice date), returns and payments in a period, one statement per currency.
    QList<SupplierStatement> statement(qint64 supplierId, const QDate &from, const QDate &to) const;

private:
    void computeAmounts(const SupplierPaymentInput &input, qint64 *amount, qint64 *rate, qint64 *homeAmount) const;

    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    CurrencyService &m_currencies;
    MoneyService &m_money;
    const Clock &m_clock;
};

} // namespace sm

#endif

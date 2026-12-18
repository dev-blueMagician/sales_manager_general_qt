#ifndef SM_SALES_H
#define SM_SALES_H

#include "approvals.h"
#include "eshops.h"
#include "listorder.h"

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace sm {

class AccountService;
class ApprovalService;
class AuditLog;
class Clock;
class CurrencyService;
class ConsignmentService;
class CustomerService;
class Database;
class DamageService;
class ListService;
class MoneyService;
class ProductService;
class ReceivablesService;
class SettingsService;
class StockService;

// A delivery sale's details (FR-D2). Stock leaves when the sale is saved; what isn't paid at the counter is collected
// by the courier on delivery, or goes on the customer's account (FR-D6). A walk-in's delivery types its address.
struct DeliveryInput
{
    bool wanted = false;
    qint64 courierId = 0;   // 0 until one is chosen
    QString address;        // empty for the customer's
    QString phone;          // empty for the customer's
    qint64 fee = 0;         // charged to the customer: part of the sale's total, not goods; in feeCurrency
    QString feeCurrency;    // the currency the fee is typed in; empty for the home currency (FR-D7)
    qint64 courierFee = -1; // what the shop pays the courier, in courierFeeCurrency; -1 for the courier's usual fee
    QString courierFeeCurrency; // empty for the home currency
    bool shopPays = false;  // a free delivery: no fee on the bill, the shop bears the courier's fee (FR-D7)
    bool onAccount = false; // what isn't paid at the counter goes on the customer's account, not to the courier (FR-D6)
    QString note;
};

// A line as the sale screen has it (FR-S1, FR-S2).
struct SaleLineInput
{
    qint64 productId = 0;
    qint64 damageReportId = 0; // sold as damaged, from this report and at its price (FR-G9)
    qint64 quantity = 0;       // thousandths
    qint64 price = -1;         // of one unit; -1 for the selling price (or the damaged price)
    qint64 discount = 0;       // an amount off the line,
    qint64 discountPercent = 0; // or a percentage of it (hundredths of a percent) when no amount is given
};

// One part of a split payment (FR-C8).
struct SalePaymentInput
{
    qint64 methodId = 0;
    QString currency; // empty for the method's own (home cash for cash)
    qint64 amount = 0; // in that currency
};

struct SaleInput
{
    QDate date; // invalid for today
    qint64 customerId = 0;
    QList<SaleLineInput> lines;
    qint64 saleDiscount = 0;
    qint64 saleDiscountPercent = 0;
    QList<SalePaymentInput> payments;
    QString changeCurrency; // empty for home
    QString note;
    QList<qint64> approvalIds;
    QString belowZeroReason;         // an admin's reason for selling more than is on hand (FR-G8)
    bool overLimitConfirmed = false; // an admin saw the credit limit warning (FR-K3)
    qint64 exchangeCredit = 0;       // what a return pays toward this sale, in an exchange (FR-S12)
    qint64 eshopId = 0;              // an e-shop's order (FR-E3)
    QString eshopOrder;              // the e-shop's own order number
    DeliveryInput delivery;
};

struct SaleLine
{
    qint64 id = 0;
    qint64 productId = 0;
    QString productCode;
    QString productName;
    QString unitSymbol;
    int unitDecimals = 0;
    qint64 locationId = 0;
    qint64 damageReportId = 0;
    qint64 listPrice = 0;
    qint64 price = 0;
    qint64 quantity = 0;
    qint64 lineTotal = 0;
    qint64 lineDiscount = 0;
    qint64 saleDiscountShare = 0;
    qint64 netTotal = 0; // what was really paid for the line
    qint64 cost = 0;
    qint64 returnedQuantity = 0; // by returns that stand
    qint64 returnedValue = 0;
    // A consigned line (FR-N2): what its consignor gets, which is also its cost.
    qint64 consignorId = 0;
    QString consignorName;
    qint64 payout = 0;
    // An e-shop order's line (FR-E4): the rule its commission came from, and the commission.
    AppliedCommission appliedCommission;
    qint64 commission = 0;
    bool damaged() const { return damageReportId != 0; }
};

// What the sales list and receipt show of a delivery.
struct SaleDelivery
{
    qint64 id = 0;
    QString status; // the code: waiting, out, delivered, failed or cancelled
    QString courierName;
    QString address;
    QString phone;
    qint64 courierFee = 0;  // home minor units
    QString note;
    bool shopPays = false;  // a free delivery (FR-D7)
    bool onAccount = false; // what the sale left unpaid is on the customer's account, not collected (FR-D6)
    // The fees as typed (FR-D7): the currency is empty, and the amount 0, when typed in the home currency.
    QString feeCurrency;
    qint64 feeAmount = 0;
    QString courierFeeCurrency;
    qint64 courierFeeAmount = 0;
};

struct SalePayment
{
    qint64 id = 0;
    bool change = false;
    qint64 methodId = 0;
    QString methodName;
    bool cash = false;
    qint64 accountId = 0;
    QString currency;
    qint64 amount = 0;
    qint64 rate = 0;
    qint64 homeAmount = 0;
    qint64 fee = 0;
};

struct Sale
{
    qint64 id = 0;
    QString number;
    QDate date;
    qint64 customerId = 0;
    QString customerName;
    qint64 goodsTotal = 0;
    qint64 lineDiscounts = 0;
    qint64 saleDiscount = 0;
    qint64 total = 0;
    qint64 creditUsed = 0;     // the customer's credit used on it
    qint64 exchangeCredit = 0; // what a return paid toward it
    qint64 due = 0;            // what the counter takes: the total less credit
    qint64 paid = 0;           // at the counter, less change
    qint64 change = 0;         // home value of the change given
    qint64 changeAmount = 0;
    QString changeCurrency;
    qint64 rounding = 0;       // currency rounding the shop took (+) or kept (−) (FR-C8)
    qint64 deliveryFee = 0;    // part of the total (FR-D2)
    SaleDelivery delivery;     // id 0 when the sale isn't delivered
    qint64 eshopId = 0;
    QString eshopName;
    QString eshopOrder;
    qint64 eshopOrderFee = 0;            // the e-shop's fee for the order
    qint64 eshopDeliveryCommission = 0;  // its commission on the delivery fee
    qint64 commission = 0;               // all the order owes the e-shop: the lines', the fee and the above
    qint64 outstanding = 0;    // what the customer still owes
    QDate dueDate;
    QString note;
    bool voided = false;
    QString voidReason;
    QString clerk;
    qint64 clerkId = 0;
    QDateTime createdAt;
    QList<SaleLine> lines;
    QList<SalePayment> payments; // the change, if any, last
    QStringList returnNumbers;

    // From preview(): what the sale needs before it can be saved.
    qint64 remaining = 0;        // still to pay at the counter (negative: more than due, with no change given)
    QList<ApprovalNeed> needs;   // a clerk's approvals
    bool needsBelowZeroReason = false;
    bool overCreditLimit = false; // an admin is warned
    QString warning;              // what the admin is warned of
};

struct SaleFilter
{
    QDate from;
    QDate to;
    qint64 customerId = 0;
    qint64 clerkId = 0;
    int status = -1; // -1 all, 0 standing, 1 voided
    QString number;  // part of the number
    int limit = 1000;
    ListOrder order; // keys: number, date, customer, total, owed, status (NFR-12)
};

// Sales (section 9.1). Saving a sale is one transaction: the sale, its lines with their cost, the stock movements,
// the payments and change with their account entries, what the customer owes, and the audit entry.
class SaleService
{
public:
    SaleService(Database &db, AuditLog &audit, AccountService &accounts, ApprovalService &approvals,
                SettingsService &settings, CurrencyService &currencies, ListService &lists, ProductService &products,
                StockService &stock, DamageService &damage, MoneyService &money, CustomerService &customers,
                ReceivablesService &receivables, EshopService &eshops, ConsignmentService &consignment,
                const Clock &clock);

    // Clerk limits (section 13): the discount limit (10% unless set) and whether selling more than is on hand needs
    // asking (it does unless set).
    qint64 clerkDiscountLimit() const;
    void setClerkDiscountLimit(qint64 hundredths);
    bool belowZeroFreely() const;
    void setBelowZeroFreely(bool freely);

    // Works the sale out without saving: prices, discounts, totals, payments, change, rounding, what is still owed,
    // and what needs approval. Throws Error for what can't be sold at all.
    Sale preview(const SaleInput &input) const;
    // Saves a sale. Returns its id. Throws ApprovalNeeded for a clerk, or Error.
    qint64 post(const SaleInput &input);
    // For the return service's exchange, inside its transaction: checks and saves a sale. Returns its id.
    qint64 postInTransaction(const SaleInput &input);

    // FR-S8: the same day, by an admin or with approval; refused once goods have come back.
    void voidSale(qint64 id, const QString &reason, const QList<qint64> &approvalIds = QList<qint64>());
    // For the return service, when it voids an exchange: voids the sale inside its transaction, without the checks.
    void voidInTransaction(qint64 id, const QString &reason);

    // A clerk sees only their own sales of the day (FR-S9).
    QList<Sale> sales(SaleFilter filter) const;
    Sale sale(qint64 id) const;
    // Any sale, whoever is signed in: a clerk takes returns against every sale (FR-S10, FR-S13).
    Sale saleForReturn(qint64 id) const;
    // The sale with this number, or 0.
    qint64 findByNumber(const QString &number) const;

    // What an amount in the home currency comes to in another, at the date's rate, for the "pay the rest" buttons.
    qint64 inCurrency(qint64 homeAmount, const QString &currency, const QDate &date) const;

private:
    qint64 save(const Sale &s, const SaleInput &input, qint64 approvalId);

    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    ApprovalService &m_approvals;
    SettingsService &m_settings;
    CurrencyService &m_currencies;
    ListService &m_lists;
    ProductService &m_products;
    StockService &m_stock;
    DamageService &m_damage;
    MoneyService &m_money;
    CustomerService &m_customers;
    ReceivablesService &m_receivables;
    EshopService &m_eshops;
    ConsignmentService &m_consignment;
    const Clock &m_clock;
};

} // namespace sm

#endif

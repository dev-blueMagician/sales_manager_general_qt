#ifndef SM_CUSTOMERRETURNS_H
#define SM_CUSTOMERRETURNS_H

#include "approvals.h"
#include "sales.h"
#include "listorder.h"

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>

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
class EshopService;
class ListService;
class MoneyService;
class ProductService;
class ReceivablesService;
class SaleService;
class SettingsService;
class StockService;

// One line coming back (FR-S10).
struct ReturnLineInput
{
    qint64 saleLineId = 0; // the sale's line; 0 for a return without the sale
    qint64 productId = 0;  // without the sale
    qint64 quantity = 0;
    qint64 value = -1;     // without the sale: the price paid for them, typed
    bool damaged = false;  // to Damaged rather than back on the shelf
};

struct ReturnInput
{
    qint64 saleId = 0;     // 0 for a return without the sale (FR-S13)
    qint64 customerId = 0; // without the sale, or to keep the refund as credit
    QList<ReturnLineInput> lines;
    qint64 reasonId = 0;
    QString note;
    bool keepAsCredit = false; // the refund stays on the customer's account (FR-K5)
    qint64 refundMethodId = 0; // 0 for the sale's first method, else cash
    QString refundCurrency;    // empty for the method's own (home for cash, or the sale's)
    QList<qint64> approvalIds;
    // FR-D3: a failed or cancelled delivery brings back everything, with its fee, and needs no reason or approval.
    qint64 deliveryId = 0;
};

struct ReturnLine
{
    qint64 id = 0;
    qint64 saleLineId = 0;
    qint64 productId = 0;
    QString productCode;
    QString productName;
    QString unitSymbol;
    qint64 quantity = 0;
    qint64 value = 0; // what is refunded for them
    qint64 cost = 0;  // the stock value they come back at
    bool damaged = false;
    qint64 damageReportId = 0;
};

struct CustomerReturn
{
    qint64 id = 0;
    QString number;
    QDate date;
    qint64 saleId = 0;
    QString saleNumber;
    qint64 customerId = 0;
    QString customerName;
    qint64 reasonId = 0;
    QString reasonName;
    QString note;
    qint64 value = 0;        // what the returned goods were paid, with a failed delivery's fee
    qint64 deliveryFee = 0;  // a failed or cancelled delivery's fee, given back with the goods
    qint64 deliveryId = 0;   // the delivery that failed or was cancelled
    qint64 reducesOwed = 0;  // taken off what the sale still owed
    qint64 toExchange = 0;   // paid toward the exchange's new sale
    qint64 refunded = 0;     // paid out
    qint64 credited = 0;     // kept on the customer's account
    QString refundMethod;
    QString refundCurrency;
    qint64 refundAmount = 0; // in the refund currency
    qint64 exchangeSaleId = 0;
    QString exchangeSaleNumber;
    bool voided = false;
    QString voidReason;
    QString clerk;
    QDateTime createdAt;
    QList<ReturnLine> lines;
    QList<ApprovalNeed> needs; // from preview(): a clerk's approvals
};

// What can still come back from a sale's line.
struct SaleReturnableLine
{
    SaleLine line;
    qint64 quantityLeft = 0;
    qint64 valueLeft = 0;
};

// Customer returns and exchanges (section 9.2).
class ReturnService
{
public:
    ReturnService(Database &db, AuditLog &audit, AccountService &accounts, ApprovalService &approvals,
                  SettingsService &settings, CurrencyService &currencies, ListService &lists, ProductService &products,
                  StockService &stock, DamageService &damage, MoneyService &money, CustomerService &customers,
                  ReceivablesService &receivables, SaleService &sales, EshopService &eshops,
                  ConsignmentService &consignment, const Clock &clock);

    // FR-S13: the days after a sale that a clerk takes returns without approval (14 unless set).
    int returnDays() const;
    void setReturnDays(int days);

    // Sales to return against, found by a sale number, a product's code or barcode, or a customer's name or phone.
    QList<Sale> findSales(const QString &text) const;
    QList<SaleReturnableLine> returnable(qint64 saleId) const;

    // Works out the return without saving: each line's value and cost, how it is settled, and what needs approval.
    CustomerReturn preview(const ReturnInput &input) const;
    // Saves a return and refunds it. Returns its id. Throws ApprovalNeeded for a clerk, or Error.
    qint64 post(const ReturnInput &input);
    // FR-S12: a return and a new sale in one step. What comes back pays for the new sale; the difference is paid or
    // refunded. Returns the return's id; the new sale's goes in *saleId.
    qint64 exchange(const ReturnInput &input, SaleInput sale, qint64 *saleId = nullptr);
    // FR-S14: an admin, the same day. The goods leave stock again and the refund is taken back; an exchange's new
    // sale is voided with it. A failed delivery's return can't be voided.
    void voidReturn(qint64 id, const QString &reason);

    QList<CustomerReturn> returns(const QDate &from, const QDate &to, int limit = 500,
                                  const ListOrder &order = ListOrder()) const; // keys: number, date, sale, customer, value, status
    CustomerReturn customerReturn(qint64 id) const;

private:
    qint64 save(const CustomerReturn &r, const ReturnInput &input, qint64 exchangeSaleId, qint64 exchangeCredit);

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
    SaleService &m_sales;
    EshopService &m_eshops;
    ConsignmentService &m_consignment;
    const Clock &m_clock;
};

} // namespace sm

#endif

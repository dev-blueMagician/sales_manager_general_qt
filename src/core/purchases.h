#ifndef SM_PURCHASES_H
#define SM_PURCHASES_H

#include "listorder.h"
#include "payables.h"

#include <QDate>
#include <QList>
#include <QString>

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class CurrencyService;
class Database;
class ListService;
class ProductService;
class SettingsService;
class StockService;
class SupplierService;

// A line of goods, on an order or a purchase: a number of packs of a size, at a price per pack. A product bought
// by the unit has packs of one unit (packSize 1000).
struct GoodsLineInput
{
    qint64 productId = 0;
    qint64 packSize = 1000; // thousandths of the product's unit
    qint64 packs = 0;       // thousandths of a pack
    qint64 packPrice = 0;   // minor units of the document's currency
    qint64 orderLineId = 0; // for a purchase received against an order
};

struct OrderInput
{
    qint64 supplierId = 0;
    QDate orderDate;
    QDate expectedDate;
    QString currency;
    QString note;
    QList<GoodsLineInput> lines;
};

enum class OrderStatus { Draft, Sent, Partial, Received, Cancelled };
QString orderStatusName(OrderStatus status);

struct OrderLine
{
    qint64 id = 0;
    qint64 productId = 0;
    QString productCode;
    QString productName;
    QString unitSymbol;
    qint64 packSize = 1000;
    qint64 packs = 0;
    qint64 packPrice = 0;
    qint64 quantity = 0;
    qint64 received = 0;
    qint64 outstanding() const { return qMax<qint64>(0, quantity - received); }
};

struct PurchaseOrder
{
    qint64 id = 0;
    QString number;
    qint64 supplierId = 0;
    QString supplierName;
    QDate orderDate;
    QDate expectedDate;
    QString currency;
    OrderStatus status = OrderStatus::Draft;
    QString note;
    qint64 total = 0;
    QList<OrderLine> lines;
};

struct PurchaseInput
{
    qint64 supplierId = 0;
    qint64 orderId = 0;
    QDate receivedDate;
    QString invoiceNumber;
    QDate invoiceDate;   // the received date when not given
    QString currency;    // the supplier's when not given
    qint64 rate = 0;     // 0 for the rate of the invoice date
    qint64 locationId = 0; // the Shop when not given
    qint64 discount = 0;
    qint64 charges = 0;
    QString note;
    QList<GoodsLineInput> lines;
    // Payments made now (FR-P2): each from a money account, in its currency.
    QList<SupplierPaymentInput> payments;
};

// A purchase line as worked out from the input.
struct PurchaseLine
{
    qint64 id = 0;
    qint64 productId = 0;
    QString productCode;
    QString productName;
    QString unitSymbol;
    qint64 orderLineId = 0;
    qint64 packSize = 1000;
    qint64 packs = 0;
    qint64 packPrice = 0;
    qint64 quantity = 0;
    qint64 lineTotal = 0;     // packs times price, in the purchase's currency
    qint64 discountShare = 0;
    qint64 chargesShare = 0;
    qint64 netTotal = 0;      // what the line really cost, in the purchase's currency
    qint64 homeValue = 0;     // its cost in the home currency: the value of the stock it adds
    bool hasPriceChange = false;
    qint64 priceChange = 0;   // hundredths of a percent against the supplier's previous price
    qint64 returned = 0;      // quantity returned to the supplier since
};

struct Purchase
{
    qint64 id = 0;
    QString number;
    qint64 supplierId = 0;
    QString supplierName;
    qint64 orderId = 0;
    QString orderNumber;
    QDate receivedDate;
    QString invoiceNumber;
    QDate invoiceDate;
    QDate dueDate;
    QString currency;
    qint64 rate = 0;
    qint64 locationId = 0;
    qint64 goodsTotal = 0;
    qint64 discount = 0;
    qint64 charges = 0;
    qint64 total = 0;
    qint64 homeTotal = 0;
    qint64 outstanding = 0;
    QString note;
    bool reversed = false;
    QString reverseReason;
    QList<PurchaseLine> lines;
};

struct PurchaseFilter
{
    qint64 supplierId = 0;
    QDate from;
    QDate to;
    bool openOnly = false;
    int limit = 500;
    ListOrder order; // keys: number, date, supplier, invoice, total, owed, status (NFR-12)
};

// A price change found on a purchase (FR-P5).
struct PriceChangeAlert
{
    QDate date;
    QString purchaseNumber;
    QString supplierName;
    QString productName;
    qint64 change = 0; // hundredths of a percent
};

// Purchase orders and purchases (section 7). Admins only; each change is one transaction with its audit entry.
class PurchaseService
{
public:
    PurchaseService(Database &db, AuditLog &audit, AccountService &accounts, SettingsService &settings,
                    CurrencyService &currencies, ListService &lists, ProductService &products, StockService &stock,
                    SupplierService &suppliers, PayablesService &payables, const Clock &clock);

    // --- Purchase orders (FR-P3) ---
    qint64 createOrder(const OrderInput &input);
    void updateOrder(qint64 id, const OrderInput &input); // drafts only
    void deleteOrder(qint64 id);                          // drafts only
    void sendOrder(qint64 id);
    void cancelOrder(qint64 id);
    QList<PurchaseOrder> orders(qint64 supplierId = 0, bool openOnly = false) const;
    PurchaseOrder order(qint64 id) const;
    // One draft order to each default supplier of the low-stock products, in whole packs of its item where it has
    // one (FR-G13). Returns the new orders' ids.
    QList<qint64> ordersFromLowStock();

    // --- Purchases (FR-P4) ---
    // Works out the lines, discount and charges shares, home values and price changes without saving.
    Purchase preview(const PurchaseInput &input) const;
    qint64 post(const PurchaseInput &input);
    void reverse(qint64 id, const QString &reason);
    QList<Purchase> purchases(const PurchaseFilter &filter = PurchaseFilter()) const;
    Purchase purchase(qint64 id) const;
    QList<PriceChangeAlert> priceChanges(const QDate &from, int limit = 50) const;
    // The threshold for a price change alert: 5% (500) unless set.
    qint64 priceAlertThreshold() const;
    void setPriceAlertThreshold(qint64 hundredths);

private:
    void checkLines(const QList<GoodsLineInput> &lines) const;
    void refreshOrderStatus(qint64 orderId);
    void restoreLastPrices(qint64 supplierId, const QList<PurchaseLine> &lines);

    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    SettingsService &m_settings;
    CurrencyService &m_currencies;
    ListService &m_lists;
    ProductService &m_products;
    StockService &m_stock;
    SupplierService &m_suppliers;
    PayablesService &m_payables;
    const Clock &m_clock;
};

} // namespace sm

#endif

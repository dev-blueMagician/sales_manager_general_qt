#ifndef SM_ESHOPS_H
#define SM_ESHOPS_H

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
class MoneyService;
class ProductService;
class StockService;
struct Currency;

// A commission is a percentage of the price after discounts, or a fixed amount for each unit sold (FR-E2).
enum class CommissionKind { Percent, Fixed };
QString commissionKindCode(CommissionKind kind);
CommissionKind commissionKindFromCode(const QString &code);

struct Commission
{
    CommissionKind kind = CommissionKind::Percent;
    qint64 amount = 0; // hundredths of a percent, or home minor units for each unit
};
// "8%" or "US$ 0.50 each".
QString commissionText(const Commission &c, const Currency &home);
// What a commission comes to on goods sold for netTotal, quantity in thousandths.
qint64 commissionOn(const Commission &c, qint64 netTotal, qint64 quantity);

// An e-shop that passes on orders for the shop's goods and is paid a commission (FR-E1).
struct Eshop
{
    qint64 id = 0;
    QString name;
    QString contact;
    QString phone;
    QString website;
    Commission commission;     // the default
    qint64 orderFee = 0;       // home minor units for each order
    bool onDeliveryFee = false; // a percentage commission is also taken on the delivery fee
    qint64 returnKeep = 0;     // hundredths of a percent of the commission it keeps when goods come back
    QString notes;
    bool active = true;
    qint64 owed = 0;           // read only: what the shop owes it
};

// Where a product's commission on an e-shop comes from: the most specific rule wins (FR-E2).
enum class RuleSource { Product, Category, ParentCategory, Eshop };

struct AppliedCommission
{
    RuleSource source = RuleSource::Eshop;
    QString categoryPath; // for a category's rule
    Commission commission;
};
// "8%, the product's own" and so on.
QString appliedCommissionText(const AppliedCommission &a, const Currency &home);

struct CommissionRule
{
    qint64 id = 0;
    qint64 eshopId = 0;
    QString eshopName;
    qint64 productId = 0;  // a product's rule,
    QString productCode;
    QString productName;
    qint64 categoryId = 0; // or a category's
    QString categoryPath;
    Commission commission;
};

// A product listed on an e-shop, with its price there (FR-E6).
struct EshopListing
{
    qint64 eshopId = 0;
    QString eshopName;
    qint64 productId = 0;
    QString productCode;
    QString productName;
    QString unitSymbol;
    qint64 storePrice = 0;
    qint64 price = -1; // -1: the store price
    QDate listedSince;
    qint64 onHand = 0;
    qint64 effectivePrice() const { return price >= 0 ? price : storePrice; }
};

// One e-shop order and what is still owed on it, the payments covering the oldest first (FR-E5).
struct EshopOrderOwed
{
    qint64 saleId = 0;
    QString number;
    QString eshopOrder;
    QDate date;
    qint64 commission = 0; // what the order adds, after its returns
    qint64 owed = 0;
};

struct EshopPaymentInput
{
    qint64 eshopId = 0;
    QDate date;           // invalid for today
    qint64 accountId = 0; // 0 when a difference alone settles a small balance
    qint64 amount = 0;    // in the account's currency
    qint64 rate = 0;      // 0 for the day's
    qint64 difference = 0; // home minor units, either way: what the payment settles beyond what it pays
    QString differenceReason;
    QString reference;
};

struct EshopPayment
{
    qint64 id = 0;
    QString number;
    qint64 eshopId = 0;
    QString eshopName;
    QDate date;
    qint64 accountId = 0;
    QString accountName;
    QString currency;
    qint64 amount = 0;
    qint64 rate = 0;
    qint64 homeAmount = 0;
    qint64 difference = 0;
    QString differenceReason;
    QString reference;
    bool reversed = false;
    QString reverseReason;
    QString clerk;
    qint64 settles() const { return homeAmount + difference; }
};

struct EshopStatementRow
{
    QDate date;
    QString document;
    QString what;
    qint64 amount = 0; // + adds to what the shop owes
    qint64 balance = 0;
};

// FR-E6: orders, returns, commission, payments and what is owed, for a period.
struct EshopStatement
{
    qint64 opening = 0;
    QList<EshopStatementRow> rows;
    qint64 closing = 0;
    qint64 orders = 0;    // what orders added
    qint64 returns = 0;   // what returns, failed deliveries and voids took off (negative)
    qint64 payments = 0;  // what payments and differences settled (negative)
};

// E-shops (section 10.3): their commission rules and listings, what the shop owes each in an insert-only ledger in the
// home currency, and paying them. Sales and returns call the record...() functions inside their transactions.
class EshopService
{
public:
    EshopService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                 MoneyService &money, ListService &lists, ProductService &products, StockService &stock,
                 const Clock &clock);

    QList<Eshop> eshops(bool activeOnly = false) const;
    Eshop eshop(qint64 id) const;
    qint64 save(Eshop eshop);
    void setActive(qint64 id, bool active);

    // Commission rules (FR-E2), admins only.
    QList<CommissionRule> rules(qint64 eshopId) const;
    void setProductRule(qint64 eshopId, qint64 productId, const Commission &c);
    void setCategoryRule(qint64 eshopId, qint64 categoryId, const Commission &c);
    void removeRule(qint64 ruleId);
    AppliedCommission commissionFor(qint64 eshopId, qint64 productId) const;
    // The product's own rule on an e-shop, if it has one.
    bool productRule(qint64 eshopId, qint64 productId, Commission *c) const;

    // Listings (FR-E6), admins only. A price of -1 sells at the store price.
    QList<EshopListing> listings(qint64 eshopId) const;
    QList<EshopListing> listingsForProduct(qint64 productId) const;
    void list(qint64 eshopId, qint64 productId, qint64 price);
    void unlist(qint64 eshopId, qint64 productId);
    // The product's price on the e-shop, or -1 when it isn't listed with one of its own.
    qint64 listedPrice(qint64 eshopId, qint64 productId) const;

    // Inside a sale's or return's transaction (FR-E4).
    void recordOrder(qint64 saleId, const QDate &date);
    void recordVoid(qint64 saleId, const QDate &date);
    void recordReturn(qint64 returnId, const QDate &date);
    void recordReturnVoid(qint64 returnId, const QDate &date);

    qint64 owed(qint64 eshopId) const;
    QList<EshopOrderOwed> openOrders(qint64 eshopId) const;
    // FR-E5, admins only. Returns the payment's id.
    qint64 pay(const EshopPaymentInput &input);
    void reversePayment(qint64 id, const QString &reason);
    QList<EshopPayment> payments(qint64 eshopId) const;
    EshopPayment payment(qint64 id) const;
    EshopStatement statement(qint64 eshopId, const QDate &from, const QDate &to) const;

private:
    void addEntry(qint64 eshopId, const QDate &date, const QString &kind, qint64 amount, qint64 saleId,
                  const QString &documentType, qint64 documentId, const QString &note = QString());
    void checkCommission(const Commission &c, const QString &field) const;

    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    CurrencyService &m_currencies;
    MoneyService &m_money;
    ListService &m_lists;
    ProductService &m_products;
    StockService &m_stock;
    const Clock &m_clock;
};

} // namespace sm

#endif

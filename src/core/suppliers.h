#ifndef SM_SUPPLIERS_H
#define SM_SUPPLIERS_H

#include "payout.h"
#include <QDate>
#include <QList>
#include <QString>

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class CurrencyService;
class Database;
class ProductService;

// A supplier (FR-P1). One that consigns goods to the shop is a consignor too (section 10.2).
struct Supplier
{
    qint64 id = 0;
    QString name;
    QString contact;
    QString phone;
    QString email;
    QString address;
    QString taxNumber;
    QString currency;
    int paymentTerms = 0; // days
    bool sells = true;
    bool consigns = false;
    PayoutRule payoutRule; // a consignor's usual rule (FR-N1)
    QString notes;
    bool active = true;
};

// What a supplier sells (FR-P2): a product in a pack of some size, with its last price per pack.
struct SupplierItem
{
    qint64 id = 0;
    qint64 supplierId = 0;
    QString supplierName;
    qint64 productId = 0;
    QString productCode;
    QString productName;
    QString unitSymbol;
    int unitDecimals = 0;
    QString supplierCode;
    QString supplierItemName;
    QString packName;
    qint64 packSize = 1000; // thousandths of the product's unit in one pack
    qint64 lastPrice = -1;  // per pack; -1 for none yet
    QString priceCurrency;
    QDate priceDate;
    bool active = true;
};

// One line of a price comparison: a supplier's price for a product, per unit in the home currency.
struct PriceComparison
{
    SupplierItem item;
    qint64 homeUnitPrice = -1; // -1 when there is no price or no rate for its date
};

class SupplierService
{
public:
    SupplierService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                    ProductService &products, const Clock &clock);

    QList<Supplier> suppliers(bool activeOnly = false) const;
    Supplier supplier(qint64 id) const;
    // Admins only. Throws Error. Returns the id.
    qint64 save(Supplier supplier);
    void setActive(qint64 id, bool active);

    QList<SupplierItem> items(qint64 supplierId) const;
    QList<SupplierItem> itemsForProduct(qint64 productId) const;
    SupplierItem item(qint64 id) const;
    qint64 saveItem(SupplierItem item);
    void setItemActive(qint64 id, bool active);
    // The supplier's item for a product and pack size, or an id of 0.
    qint64 findItem(qint64 supplierId, qint64 productId, qint64 packSize) const;
    // Cheapest first; prices without a rate last.
    QList<PriceComparison> priceComparison(qint64 productId) const;

private:
    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    CurrencyService &m_currencies;
    ProductService &m_products;
    const Clock &m_clock;
};

} // namespace sm

#endif

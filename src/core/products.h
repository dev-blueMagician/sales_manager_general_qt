#ifndef SM_PRODUCTS_H
#define SM_PRODUCTS_H

#include "payout.h"
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class CurrencyService;
class Database;
class ListService;
class SettingsService;

// A product (FR-G1): one stock item, sold in its unit.
struct Product
{
    qint64 id = 0;
    QString code;
    QString name;
    qint64 categoryId = 0;
    qint64 brandId = 0;
    qint64 unitId = 0;
    qint64 sellingPrice = 0;    // home currency, per unit
    qint64 costPrice = 0;       // expected cost, home currency, per unit
    qint64 reorderLevel = -1;   // thousandths of the unit; -1 for none
    qint64 reorderQuantity = -1;
    QString shelf;
    QString notes;
    bool active = true;
    qint64 supplierId = 0;      // the default supplier; 0 for none

    // Consigned goods (FR-N1), read only here: ConsignmentService sets them.
    qint64 consignorId = 0;     // 0 for the shop's own goods
    QString consignorName;
    PayoutRule payoutRule;      // the product's own rule, set by its latest receipt
    qint64 minPrice = -1;       // the lowest price agreed with the consignor; -1 for none

    // Filled in when read.
    QString supplierName;
    QStringList barcodes;
    QString categoryPath;
    QString brandName;
    QString unitName;
    QString unitSymbol;
    int unitDecimals = 0;
};

struct ProductFilter
{
    QString text;            // in the code, the name or a barcode
    qint64 categoryId = 0;   // with its children; 0 for all
    bool includeInactive = false;
    int limit = 0;           // 0 for no limit
};

struct PriceChange
{
    QDateTime at;
    QString kind; // "selling" or "cost"
    qint64 oldPrice = 0;
    qint64 newPrice = 0;
    QString username;
};

// Products, barcodes and prices (section 6). Changes are for admins only and throw Error.
class ProductService
{
public:
    ProductService(Database &db, AuditLog &audit, SettingsService &settings, AccountService &accounts,
                   CurrencyService &currencies, ListService &lists, const Clock &clock);

    // The next free number for a new product's code.
    QString nextCode() const;
    QList<Product> products(const ProductFilter &filter = ProductFilter()) const;
    Product product(qint64 id) const;
    // A product by code (ignoring capitals), or 0.
    qint64 idForCode(const QString &code) const;
    // The product a barcode belongs to, or 0.
    qint64 idForBarcode(const QString &barcode) const;
    // Products for a picker: an exact barcode or code first, then names and codes containing the text.
    QList<Product> search(const QString &text, int limit = 30, bool includeInactive = false) const;
    // True if another product has this name (a warning, not a rule).
    bool nameTaken(const QString &name, qint64 exceptId) const;

    // Adds the product (id 0) or saves its changes, keeping the price history. Returns its id.
    qint64 save(Product product);
    void setActive(qint64 id, bool active);
    // Only a product nothing refers to, not even a price change, can be deleted; others are deactivated.
    void remove(qint64 id);

    void addBarcode(qint64 productId, const QString &barcode);
    void removeBarcode(const QString &barcode);
    // Gives the product a new in-store EAN-13 (FR-G3) and returns it.
    QString addInStoreBarcode(qint64 productId);
    // Whether new products get an in-store barcode at once (a setting, on by default).
    bool autoInStoreBarcode() const;
    void setAutoInStoreBarcode(bool on);

    QList<PriceChange> priceHistory(qint64 productId) const;
    // Whether the product has stock history, which fixes its unit (build step 3 fills this in).
    bool hasMovements(qint64 productId) const;

private:
    QString makeInStoreBarcode();

    Database &m_db;
    AuditLog &m_audit;
    SettingsService &m_settings;
    AccountService &m_accounts;
    CurrencyService &m_currencies;
    ListService &m_lists;
    const Clock &m_clock;
};

} // namespace sm

#endif

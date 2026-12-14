#include "products.h"

#include "accounts.h"
#include "audit.h"
#include "barcodes.h"
#include "clock.h"
#include "currencies.h"
#include "db/database.h"
#include "error.h"
#include "lists.h"
#include "quantity.h"
#include "settings.h"
#include "texts.h"

#include <QSqlQuery>

namespace sm {

namespace {

const char kColumns[] =
    "SELECT p.id, p.code, p.name, coalesce(p.category_id, 0), coalesce(p.brand_id, 0), p.unit_id, p.selling_price, "
    "p.cost_price, coalesce(p.reorder_level, -1), coalesce(p.reorder_quantity, -1), p.shelf, p.notes, p.active, "
    "c.name, pc.name, coalesce(b.name, ''), u.name, u.symbol, u.decimals, "
    "(SELECT group_concat(barcode, ' ') FROM product_barcodes pb WHERE pb.product_id = p.id), "
    "coalesce(p.supplier_id, 0), coalesce(sp.name, ''), coalesce(p.consignor_id, 0), coalesce(cs.name, ''), "
    "coalesce(p.payout_kind, ''), p.payout_amount, coalesce(p.min_price, -1) "
    "FROM products p JOIN units u ON u.id = p.unit_id "
    "LEFT JOIN categories c ON c.id = p.category_id LEFT JOIN categories pc ON pc.id = c.parent_id "
    "LEFT JOIN list_items b ON b.id = p.brand_id LEFT JOIN suppliers sp ON sp.id = p.supplier_id "
    "LEFT JOIN suppliers cs ON cs.id = p.consignor_id";

Product fromRow(QSqlQuery &q)
{
    Product p;
    p.id = q.value(0).toLongLong();
    p.code = q.value(1).toString();
    p.name = q.value(2).toString();
    p.categoryId = q.value(3).toLongLong();
    p.brandId = q.value(4).toLongLong();
    p.unitId = q.value(5).toLongLong();
    p.sellingPrice = q.value(6).toLongLong();
    p.costPrice = q.value(7).toLongLong();
    p.reorderLevel = q.value(8).toLongLong();
    p.reorderQuantity = q.value(9).toLongLong();
    p.shelf = q.value(10).toString();
    p.notes = q.value(11).toString();
    p.active = q.value(12).toInt() == 1;
    const QString category = q.value(13).toString();
    const QString parent = q.value(14).toString();
    p.categoryPath = parent.isEmpty() ? category : parent + QStringLiteral(" > ") + category;
    p.brandName = q.value(15).toString();
    p.unitName = q.value(16).toString();
    p.unitSymbol = q.value(17).toString();
    p.unitDecimals = q.value(18).toInt();
    p.barcodes = q.value(19).toString().split(QLatin1Char(' '), QString::SkipEmptyParts);
    p.supplierId = q.value(20).toLongLong();
    p.supplierName = q.value(21).toString();
    p.consignorId = q.value(22).toLongLong();
    p.consignorName = q.value(23).toString();
    p.payoutRule.set = payoutKindFromCode(q.value(24).toString(), &p.payoutRule.kind);
    p.payoutRule.amount = p.payoutRule.set ? q.value(25).toLongLong() : 0;
    p.minPrice = q.value(26).toLongLong();
    return p;
}

QString likePattern(const QString &text)
{
    QString t = text;
    t.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
    t.replace(QLatin1Char('%'), QLatin1String("\\%"));
    t.replace(QLatin1Char('_'), QLatin1String("\\_"));
    return QLatin1Char('%') + t + QLatin1Char('%');
}

} // namespace

ProductService::ProductService(Database &db, AuditLog &audit, SettingsService &settings, AccountService &accounts,
                               CurrencyService &currencies, ListService &lists, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_settings(settings)
    , m_accounts(accounts)
    , m_currencies(currencies)
    , m_lists(lists)
    , m_clock(clock)
{
}

QString ProductService::nextCode() const
{
    const qint64 highest = m_db.scalarInt(QStringLiteral(
        "SELECT coalesce(max(CAST(code AS INTEGER)), 0) FROM products WHERE code NOT GLOB '*[^0-9]*' AND length(code) < 16"));
    return QString::number(qMax<qint64>(highest + 1, 1001));
}

QList<Product> ProductService::products(const ProductFilter &filter) const
{
    QString sql = QString::fromLatin1(kColumns) + QStringLiteral(" WHERE 1 = 1");
    QVariantList binds;
    if (!filter.includeInactive)
        sql += QStringLiteral(" AND p.active = 1");
    const QString text = filter.text.trimmed();
    if (!text.isEmpty()) {
        const QString like = likePattern(text);
        sql += QStringLiteral(" AND (p.code LIKE ? ESCAPE '\\' OR p.name LIKE ? ESCAPE '\\' OR EXISTS (SELECT 1 FROM "
                              "product_barcodes x WHERE x.product_id = p.id AND x.barcode LIKE ? ESCAPE '\\'))");
        binds << like << like << like;
    }
    if (filter.categoryId != 0) {
        QStringList ids;
        for (qint64 id : m_lists.categoryAndChildren(filter.categoryId))
            ids << QString::number(id);
        sql += QStringLiteral(" AND p.category_id IN (%1)").arg(ids.join(QLatin1Char(',')));
    }
    sql += QStringLiteral(" ORDER BY p.name COLLATE NOCASE, p.code");
    if (filter.limit > 0)
        sql += QStringLiteral(" LIMIT %1").arg(filter.limit);
    QList<Product> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        list.append(fromRow(q));
    return list;
}

Product ProductService::product(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kColumns) + QStringLiteral(" WHERE p.id = ?"), {id});
    if (!q.next())
        throw Error(T("products.unknown"));
    return fromRow(q);
}

qint64 ProductService::idForCode(const QString &code) const
{
    return m_db.scalarInt(QStringLiteral("SELECT id FROM products WHERE code = ?"), {code.trimmed()});
}

qint64 ProductService::idForBarcode(const QString &barcode) const
{
    return m_db.scalarInt(QStringLiteral("SELECT product_id FROM product_barcodes WHERE barcode = ?"), {barcode.trimmed()});
}

QList<Product> ProductService::search(const QString &text, int limit, bool includeInactive) const
{
    QList<Product> list;
    const QString t = text.trimmed();
    if (t.isEmpty())
        return list;
    qint64 exact = idForBarcode(t);
    if (exact == 0)
        exact = idForCode(t);
    if (exact != 0) {
        const Product p = product(exact);
        if (p.active || includeInactive)
            list.append(p);
    }
    ProductFilter f;
    f.text = t;
    f.includeInactive = includeInactive;
    f.limit = limit;
    for (const Product &p : products(f)) {
        if (p.id != exact && list.size() < limit)
            list.append(p);
    }
    return list;
}

bool ProductService::nameTaken(const QString &name, qint64 exceptId) const
{
    return m_db.scalar(QStringLiteral("SELECT 1 FROM products WHERE name = ? COLLATE NOCASE AND id <> ?"),
                       {name.simplified(), exceptId})
        .isValid();
}

bool ProductService::hasMovements(qint64 productId) const
{
    return m_db.scalar(QStringLiteral("SELECT 1 FROM stock_movements WHERE product_id = ? LIMIT 1"), {productId})
        .isValid();
}

qint64 ProductService::save(Product p)
{
    m_accounts.requireAdmin();
    p.code = p.code.trimmed();
    p.name = p.name.simplified();
    p.shelf = p.shelf.trimmed();
    p.notes = p.notes.trimmed();
    if (p.code.isEmpty())
        throw Error(T("products.codeMissing"), QStringLiteral("code"));
    const qint64 sameCode = idForCode(p.code);
    if (sameCode != 0 && sameCode != p.id)
        throw Error(T("products.codeTaken").arg(p.code), QStringLiteral("code"));
    if (p.name.isEmpty())
        throw Error(T("products.nameMissing"), QStringLiteral("name"));
    if (p.unitId == 0)
        throw Error(T("products.unitMissing"), QStringLiteral("unit"));
    const Unit unit = m_lists.unit(p.unitId);
    if (p.categoryId != 0)
        m_lists.category(p.categoryId);
    if (p.brandId != 0 && !m_lists.itemIsOfKind(p.brandId, ListKind::Brand))
        throw Error(T("products.brandUnknown"), QStringLiteral("brand"));
    if (p.sellingPrice < 0 || p.costPrice < 0)
        throw Error(T("products.priceNegative"), QStringLiteral("sellingPrice"));
    if (p.reorderLevel < -1)
        p.reorderLevel = -1;
    if (p.reorderQuantity <= 0)
        p.reorderQuantity = -1;
    if ((p.reorderLevel > 0 && !fitsDecimals(p.reorderLevel, unit.decimals))
        || (p.reorderQuantity > 0 && !fitsDecimals(p.reorderQuantity, unit.decimals)))
        throw Error(T("products.quantityDecimals").arg(unit.name), QStringLiteral("reorderLevel"));

    const Currency home = m_currencies.home();
    const QString now = toStoredTime(m_clock.nowUtc());
    const qint64 userId = m_accounts.currentUser().id;
    const QVariant level = p.reorderLevel >= 0 ? QVariant(p.reorderLevel) : QVariant();
    const QVariant quantity = p.reorderQuantity > 0 ? QVariant(p.reorderQuantity) : QVariant();
    const QVariant category = p.categoryId != 0 ? QVariant(p.categoryId) : QVariant();
    const QVariant brand = p.brandId != 0 ? QVariant(p.brandId) : QVariant();
    if (p.supplierId != 0
        && !m_db.scalar(QStringLiteral("SELECT 1 FROM suppliers WHERE id = ?"), {p.supplierId}).isValid())
        throw Error(T("suppliers.unknown"), QStringLiteral("supplier"));
    const QVariant supplier = p.supplierId != 0 ? QVariant(p.supplierId) : QVariant();

    Transaction tx(m_db);
    const bool isNew = p.id == 0;
    QStringList details;
    qint64 oldSelling = 0;
    qint64 oldCost = 0;
    if (isNew) {
        if (!unit.active)
            throw Error(T("products.unitInactive").arg(unit.name), QStringLiteral("unit"));
        p.id = m_db.insert(
            QStringLiteral("INSERT INTO products (code, name, category_id, brand_id, unit_id, selling_price, cost_price, "
                           "reorder_level, reorder_quantity, shelf, notes, supplier_id, created_at, created_by) "
                           "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
            {p.code, p.name, category, brand, p.unitId, p.sellingPrice, p.costPrice, level, quantity, p.shelf, p.notes,
             supplier, now, userId == 0 ? QVariant() : QVariant(userId)});
        if (autoInStoreBarcode() && p.barcodes.isEmpty()) {
            const QString code = makeInStoreBarcode();
            m_db.exec(QStringLiteral("INSERT INTO product_barcodes (barcode, product_id, in_store, created_at) "
                                     "VALUES (?, ?, 1, ?)"),
                      {code, p.id, now});
        }
        for (const QString &b : p.barcodes) {
            QString clean;
            const char *problem = nullptr;
            if (!barcode::clean(b, &clean, &problem))
                throw Error(T(problem), QStringLiteral("barcode"));
            const qint64 owner = idForBarcode(clean);
            if (owner != 0)
                throw Error(T("products.barcodeTaken").arg(clean, product(owner).code), QStringLiteral("barcode"));
            m_db.exec(QStringLiteral("INSERT INTO product_barcodes (barcode, product_id, in_store, created_at) "
                                     "VALUES (?, ?, 0, ?)"),
                      {clean, p.id, now});
        }
    } else {
        const Product old = product(p.id);
        if (old.unitId != p.unitId && hasMovements(p.id))
            throw Error(T("products.unitFixed"), QStringLiteral("unit"));
        oldSelling = old.sellingPrice;
        oldCost = old.costPrice;
        m_db.exec(QStringLiteral("UPDATE products SET code = ?, name = ?, category_id = ?, brand_id = ?, unit_id = ?, "
                                 "selling_price = ?, cost_price = ?, reorder_level = ?, reorder_quantity = ?, shelf = ?, "
                                 "notes = ?, supplier_id = ? WHERE id = ?"),
                  {p.code, p.name, category, brand, p.unitId, p.sellingPrice, p.costPrice, level, quantity, p.shelf,
                   p.notes, supplier, p.id});
    }
    details << QStringLiteral("%1 %2").arg(p.code, p.name);
    if (p.sellingPrice != oldSelling) {
        m_db.exec(QStringLiteral("INSERT INTO price_history (product_id, kind, old_price, new_price, changed_at, "
                                 "changed_by) VALUES (?, 'selling', ?, ?, ?, ?)"),
                  {p.id, oldSelling, p.sellingPrice, now, userId == 0 ? QVariant() : QVariant(userId)});
        details << T("auditDetails.sellingPrice")
                       .arg(formatAmount(oldSelling, home.decimals), formatAmount(p.sellingPrice, home.decimals));
    }
    if (p.costPrice != oldCost) {
        m_db.exec(QStringLiteral("INSERT INTO price_history (product_id, kind, old_price, new_price, changed_at, "
                                 "changed_by) VALUES (?, 'cost', ?, ?, ?, ?)"),
                  {p.id, oldCost, p.costPrice, now, userId == 0 ? QVariant() : QVariant(userId)});
        details << T("auditDetails.costPrice")
                       .arg(formatAmount(oldCost, home.decimals), formatAmount(p.costPrice, home.decimals));
    }
    m_audit.record(isNew ? QStringLiteral("productAdded") : QStringLiteral("productChanged"),
                   details.join(QStringLiteral("; ")));
    tx.commit();
    return p.id;
}

void ProductService::setActive(qint64 id, bool active)
{
    m_accounts.requireAdmin();
    const Product p = product(id);
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE products SET active = ? WHERE id = ?"), {active ? 1 : 0, id});
    m_audit.record(active ? QStringLiteral("productActivated") : QStringLiteral("productDeactivated"),
                   QStringLiteral("%1 %2").arg(p.code, p.name));
    tx.commit();
}

void ProductService::remove(qint64 id)
{
    m_accounts.requireAdmin();
    const Product p = product(id);
    try {
        Transaction tx(m_db);
        m_db.exec(QStringLiteral("DELETE FROM product_barcodes WHERE product_id = ?"), {id});
        m_db.exec(QStringLiteral("DELETE FROM products WHERE id = ?"), {id});
        m_audit.record(QStringLiteral("productDeleted"), QStringLiteral("%1 %2").arg(p.code, p.name));
        tx.commit();
    } catch (const Error &) {
        throw Error(T("products.inUse"));
    }
}

QString ProductService::makeInStoreBarcode()
{
    qint64 n = qMax<qint64>(1, m_settings.intValue(setting::kNextInStoreBarcode, 1));
    QString code = barcode::inStoreEan13(n);
    while (idForBarcode(code) != 0)
        code = barcode::inStoreEan13(++n);
    m_settings.setInt(setting::kNextInStoreBarcode, n + 1);
    return code;
}

void ProductService::addBarcode(qint64 productId, const QString &typed)
{
    m_accounts.requireAdmin();
    const Product p = product(productId);
    QString code;
    const char *problem = nullptr;
    if (!barcode::clean(typed, &code, &problem))
        throw Error(T(problem), QStringLiteral("barcode"));
    const qint64 owner = idForBarcode(code);
    if (owner != 0)
        throw Error(T("products.barcodeTaken").arg(code, product(owner).code), QStringLiteral("barcode"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("INSERT INTO product_barcodes (barcode, product_id, in_store, created_at) VALUES (?, ?, 0, ?)"),
              {code, productId, toStoredTime(m_clock.nowUtc())});
    m_audit.record(QStringLiteral("barcodeAdded"), QStringLiteral("%1: %2").arg(p.code, code));
    tx.commit();
}

void ProductService::removeBarcode(const QString &code)
{
    m_accounts.requireAdmin();
    const qint64 owner = idForBarcode(code);
    if (owner == 0)
        return;
    const Product p = product(owner);
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("DELETE FROM product_barcodes WHERE barcode = ?"), {code});
    m_audit.record(QStringLiteral("barcodeRemoved"), QStringLiteral("%1: %2").arg(p.code, code));
    tx.commit();
}

QString ProductService::addInStoreBarcode(qint64 productId)
{
    m_accounts.requireAdmin();
    const Product p = product(productId);
    Transaction tx(m_db);
    const QString code = makeInStoreBarcode();
    m_db.exec(QStringLiteral("INSERT INTO product_barcodes (barcode, product_id, in_store, created_at) VALUES (?, ?, 1, ?)"),
              {code, productId, toStoredTime(m_clock.nowUtc())});
    m_audit.record(QStringLiteral("barcodeAdded"), QStringLiteral("%1: %2").arg(p.code, code));
    tx.commit();
    return code;
}

bool ProductService::autoInStoreBarcode() const
{
    return m_settings.boolValue(setting::kAutoInStoreBarcode, true);
}

void ProductService::setAutoInStoreBarcode(bool on)
{
    m_accounts.requireAdmin();
    Transaction tx(m_db);
    m_settings.setBool(setting::kAutoInStoreBarcode, on);
    m_audit.record(QStringLiteral("settingsChanged"), T("settings.autoBarcode"));
    tx.commit();
}

QList<PriceChange> ProductService::priceHistory(qint64 productId) const
{
    QList<PriceChange> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT h.changed_at, h.kind, h.old_price, h.new_price, coalesce(u.username, '') "
                                           "FROM price_history h LEFT JOIN users u ON u.id = h.changed_by "
                                           "WHERE h.product_id = ? ORDER BY h.changed_at DESC, h.id DESC"),
                            {productId});
    while (q.next()) {
        PriceChange c;
        c.at = fromStoredTime(q.value(0).toString());
        c.kind = q.value(1).toString();
        c.oldPrice = q.value(2).toLongLong();
        c.newPrice = q.value(3).toLongLong();
        c.username = q.value(4).toString();
        list.append(c);
    }
    return list;
}

} // namespace sm

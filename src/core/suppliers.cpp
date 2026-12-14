#include "suppliers.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "currencies.h"
#include "db/database.h"
#include "error.h"
#include "products.h"
#include "quantity.h"
#include "texts.h"

#include <QSqlQuery>

#include <algorithm>

namespace sm {

namespace {

const char kSupplierColumns[] = "SELECT id, name, contact, phone, email, address, tax_number, currency_code, "
                                "payment_terms, sells, consigns, notes, active, coalesce(payout_kind, ''), payout_amount FROM suppliers";

Supplier supplierFromRow(QSqlQuery &q)
{
    Supplier s;
    s.id = q.value(0).toLongLong();
    s.name = q.value(1).toString();
    s.contact = q.value(2).toString();
    s.phone = q.value(3).toString();
    s.email = q.value(4).toString();
    s.address = q.value(5).toString();
    s.taxNumber = q.value(6).toString();
    s.currency = q.value(7).toString();
    s.paymentTerms = q.value(8).toInt();
    s.sells = q.value(9).toInt() == 1;
    s.consigns = q.value(10).toInt() == 1;
    s.notes = q.value(11).toString();
    s.active = q.value(12).toInt() == 1;
    s.payoutRule.set = payoutKindFromCode(q.value(13).toString(), &s.payoutRule.kind);
    s.payoutRule.amount = s.payoutRule.set ? q.value(14).toLongLong() : 0;
    return s;
}

const char kItemColumns[] =
    "SELECT i.id, i.supplier_id, s.name, i.product_id, p.code, p.name, u.symbol, u.decimals, i.supplier_code, "
    "i.supplier_name, i.pack_name, i.pack_size, coalesce(i.last_price, -1), coalesce(i.price_currency, ''), "
    "coalesce(i.price_date, ''), i.active FROM supplier_items i JOIN suppliers s ON s.id = i.supplier_id "
    "JOIN products p ON p.id = i.product_id JOIN units u ON u.id = p.unit_id";

SupplierItem itemFromRow(QSqlQuery &q)
{
    SupplierItem i;
    i.id = q.value(0).toLongLong();
    i.supplierId = q.value(1).toLongLong();
    i.supplierName = q.value(2).toString();
    i.productId = q.value(3).toLongLong();
    i.productCode = q.value(4).toString();
    i.productName = q.value(5).toString();
    i.unitSymbol = q.value(6).toString();
    i.unitDecimals = q.value(7).toInt();
    i.supplierCode = q.value(8).toString();
    i.supplierItemName = q.value(9).toString();
    i.packName = q.value(10).toString();
    i.packSize = q.value(11).toLongLong();
    i.lastPrice = q.value(12).toLongLong();
    i.priceCurrency = q.value(13).toString();
    i.priceDate = fromStoredDate(q.value(14).toString());
    i.active = q.value(15).toInt() == 1;
    return i;
}

} // namespace

SupplierService::SupplierService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                                 ProductService &products, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_currencies(currencies)
    , m_products(products)
    , m_clock(clock)
{
}

QList<Supplier> SupplierService::suppliers(bool activeOnly) const
{
    QList<Supplier> list;
    QSqlQuery q = m_db.exec(QString::fromLatin1(kSupplierColumns)
                            + (activeOnly ? QStringLiteral(" WHERE active = 1") : QString())
                            + QStringLiteral(" ORDER BY active DESC, name COLLATE NOCASE"));
    while (q.next())
        list.append(supplierFromRow(q));
    return list;
}

Supplier SupplierService::supplier(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kSupplierColumns) + QStringLiteral(" WHERE id = ?"), {id});
    if (!q.next())
        throw Error(T("suppliers.unknown"));
    return supplierFromRow(q);
}

qint64 SupplierService::save(Supplier s)
{
    m_accounts.requireAdmin();
    s.name = s.name.simplified();
    s.contact = s.contact.trimmed();
    s.phone = s.phone.trimmed();
    s.email = s.email.trimmed();
    s.address = s.address.trimmed();
    s.taxNumber = s.taxNumber.trimmed();
    s.notes = s.notes.trimmed();
    if (s.name.isEmpty())
        throw Error(T("suppliers.nameMissing"), QStringLiteral("name"));
    const qint64 other = m_db.scalarInt(QStringLiteral("SELECT id FROM suppliers WHERE name = ?"), {s.name});
    if (other != 0 && other != s.id)
        throw Error(T("suppliers.nameTaken").arg(s.name), QStringLiteral("name"));
    if (s.currency.isEmpty())
        s.currency = m_currencies.homeCode();
    if (!m_currencies.exists(s.currency))
        throw Error(T("moneyAccounts.currencyMissing"), QStringLiteral("currency"));
    if (s.paymentTerms < 0 || s.paymentTerms > 3650)
        throw Error(T("suppliers.termsInvalid"), QStringLiteral("paymentTerms"));
    if (!s.sells && !s.consigns)
        throw Error(T("suppliers.sellsOrConsigns"), QStringLiteral("sells"));
    if (!s.consigns)
        s.payoutRule = PayoutRule();
    checkPayoutRule(s.payoutRule, QStringLiteral("payoutAmount"));
    const QVariant payoutKind = s.payoutRule.set ? QVariant(payoutKindCode(s.payoutRule.kind)) : QVariant();
    const qint64 payoutAmount = s.payoutRule.set ? s.payoutRule.amount : 0;
    Transaction tx(m_db);
    if (s.id == 0) {
        s.id = m_db.insert(QStringLiteral("INSERT INTO suppliers (name, contact, phone, email, address, tax_number, "
                                          "currency_code, payment_terms, sells, consigns, notes, payout_kind, "
                                          "payout_amount, created_at, created_by) "
                                          "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                           {s.name, s.contact, s.phone, s.email, s.address, s.taxNumber, s.currency, s.paymentTerms,
                            s.sells ? 1 : 0, s.consigns ? 1 : 0, s.notes, payoutKind, payoutAmount,
                            toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
        m_audit.record(QStringLiteral("supplierAdded"), s.name);
    } else {
        supplier(s.id);
        m_db.exec(QStringLiteral("UPDATE suppliers SET name = ?, contact = ?, phone = ?, email = ?, address = ?, "
                                 "tax_number = ?, currency_code = ?, payment_terms = ?, sells = ?, consigns = ?, "
                                 "notes = ?, payout_kind = ?, payout_amount = ? WHERE id = ?"),
                  {s.name, s.contact, s.phone, s.email, s.address, s.taxNumber, s.currency, s.paymentTerms,
                   s.sells ? 1 : 0, s.consigns ? 1 : 0, s.notes, payoutKind, payoutAmount, s.id});
        m_audit.record(QStringLiteral("supplierChanged"), s.name);
    }
    tx.commit();
    return s.id;
}

void SupplierService::setActive(qint64 id, bool active)
{
    m_accounts.requireAdmin();
    const Supplier s = supplier(id);
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE suppliers SET active = ? WHERE id = ?"), {active ? 1 : 0, id});
    m_audit.record(active ? QStringLiteral("supplierActivated") : QStringLiteral("supplierDeactivated"), s.name);
    tx.commit();
}

QList<SupplierItem> SupplierService::items(qint64 supplierId) const
{
    QList<SupplierItem> list;
    QSqlQuery q = m_db.exec(QString::fromLatin1(kItemColumns)
                                + QStringLiteral(" WHERE i.supplier_id = ? ORDER BY i.active DESC, p.name COLLATE NOCASE"),
                            {supplierId});
    while (q.next())
        list.append(itemFromRow(q));
    return list;
}

QList<SupplierItem> SupplierService::itemsForProduct(qint64 productId) const
{
    QList<SupplierItem> list;
    QSqlQuery q = m_db.exec(QString::fromLatin1(kItemColumns)
                                + QStringLiteral(" WHERE i.product_id = ? ORDER BY s.name COLLATE NOCASE, i.pack_size"),
                            {productId});
    while (q.next())
        list.append(itemFromRow(q));
    return list;
}

SupplierItem SupplierService::item(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kItemColumns) + QStringLiteral(" WHERE i.id = ?"), {id});
    if (!q.next())
        throw Error(T("suppliers.unknownItem"));
    return itemFromRow(q);
}

qint64 SupplierService::findItem(qint64 supplierId, qint64 productId, qint64 packSize) const
{
    return m_db.scalarInt(QStringLiteral("SELECT id FROM supplier_items WHERE supplier_id = ? AND product_id = ? AND "
                                         "pack_size = ?"),
                          {supplierId, productId, packSize});
}

qint64 SupplierService::saveItem(SupplierItem i)
{
    m_accounts.requireAdmin();
    supplier(i.supplierId);
    const Product p = m_products.product(i.productId);
    if (i.packSize <= 0 || !fitsDecimals(i.packSize, p.unitDecimals))
        throw Error(T("suppliers.packSizeInvalid").arg(p.unitName), QStringLiteral("packSize"));
    if (i.lastPrice >= 0 && i.priceCurrency.isEmpty())
        i.priceCurrency = supplier(i.supplierId).currency;
    if (!i.priceDate.isValid() && i.lastPrice >= 0)
        i.priceDate = m_clock.today();
    const qint64 same = findItem(i.supplierId, i.productId, i.packSize);
    if (same != 0 && same != i.id)
        throw Error(T("suppliers.itemTaken"), QStringLiteral("packSize"));
    const QVariant price = i.lastPrice >= 0 ? QVariant(i.lastPrice) : QVariant();
    const QVariant currency = i.lastPrice >= 0 ? QVariant(i.priceCurrency) : QVariant();
    const QVariant date = i.lastPrice >= 0 ? QVariant(toStoredDate(i.priceDate)) : QVariant();
    Transaction tx(m_db);
    if (i.id == 0) {
        i.id = m_db.insert(QStringLiteral("INSERT INTO supplier_items (supplier_id, product_id, supplier_code, "
                                          "supplier_name, pack_name, pack_size, last_price, price_currency, price_date) "
                                          "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                           {i.supplierId, i.productId, i.supplierCode.trimmed(), i.supplierItemName.trimmed(),
                            i.packName.trimmed(), i.packSize, price, currency, date});
    } else {
        m_db.exec(QStringLiteral("UPDATE supplier_items SET supplier_code = ?, supplier_name = ?, pack_name = ?, "
                                 "pack_size = ?, last_price = ?, price_currency = ?, price_date = ? WHERE id = ?"),
                  {i.supplierCode.trimmed(), i.supplierItemName.trimmed(), i.packName.trimmed(), i.packSize, price,
                   currency, date, i.id});
    }
    m_audit.record(QStringLiteral("supplierItemSaved"),
                   QStringLiteral("%1: %2 %3").arg(supplier(i.supplierId).name, p.code, p.name));
    tx.commit();
    return i.id;
}

void SupplierService::setItemActive(qint64 id, bool active)
{
    m_accounts.requireAdmin();
    item(id);
    m_db.exec(QStringLiteral("UPDATE supplier_items SET active = ? WHERE id = ?"), {active ? 1 : 0, id});
}

QList<PriceComparison> SupplierService::priceComparison(qint64 productId) const
{
    QList<PriceComparison> list;
    const Currency home = m_currencies.home();
    for (const SupplierItem &i : itemsForProduct(productId)) {
        if (!i.active)
            continue;
        PriceComparison c;
        c.item = i;
        if (i.lastPrice >= 0) {
            qint64 rate = 0;
            if (m_currencies.rateOn(i.priceCurrency, i.priceDate, &rate)) {
                // The price of one unit: the pack's price over its size, in the home currency.
                const Currency cur = m_currencies.currency(i.priceCurrency);
                const qint64 packHome = toHome(i.lastPrice, cur.decimals, rate, home.decimals);
                c.homeUnitPrice = mulDiv(packHome, kQuantityOne, i.packSize);
            }
        }
        list.append(c);
    }
    std::stable_sort(list.begin(), list.end(), [](const PriceComparison &a, const PriceComparison &b) {
        if ((a.homeUnitPrice < 0) != (b.homeUnitPrice < 0))
            return b.homeUnitPrice < 0;
        return a.homeUnitPrice < b.homeUnitPrice;
    });
    return list;
}

} // namespace sm

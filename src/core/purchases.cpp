#include "purchases.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "currencies.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "lists.h"
#include "money.h"
#include "products.h"
#include "quantity.h"
#include "settings.h"
#include "stock.h"
#include "suppliers.h"
#include "texts.h"

#include <QHash>
#include <QSqlQuery>

namespace sm {

namespace {

const char *const kOrderStatusCodes[] = {"draft", "sent", "partial", "received", "cancelled"};
const char *const kOrderStatusNames[] = {SM_TEXT_KEY("orderStatus.draft"), SM_TEXT_KEY("orderStatus.sent"),
                                         SM_TEXT_KEY("orderStatus.partial"), SM_TEXT_KEY("orderStatus.received"),
                                         SM_TEXT_KEY("orderStatus.cancelled")};

OrderStatus orderStatusFromCode(const QString &code)
{
    for (int i = 0; i < 5; ++i) {
        if (code == QLatin1String(kOrderStatusCodes[i]))
            return OrderStatus(i);
    }
    return OrderStatus::Draft;
}

QString orderStatusCode(OrderStatus status)
{
    return QString::fromLatin1(kOrderStatusCodes[int(status)]);
}

qint64 lineQuantity(const GoodsLineInput &l)
{
    return l.packs * l.packSize / kQuantityOne;
}

qint64 lineTotal(const GoodsLineInput &l)
{
    return mulDiv(l.packs, l.packPrice, kQuantityOne);
}

} // namespace

QString orderStatusName(OrderStatus status)
{
    return T(kOrderStatusNames[int(status)]);
}

PurchaseService::PurchaseService(Database &db, AuditLog &audit, AccountService &accounts, SettingsService &settings,
                                 CurrencyService &currencies, ListService &lists, ProductService &products,
                                 StockService &stock, SupplierService &suppliers, PayablesService &payables,
                                 const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_settings(settings)
    , m_currencies(currencies)
    , m_lists(lists)
    , m_products(products)
    , m_stock(stock)
    , m_suppliers(suppliers)
    , m_payables(payables)
    , m_clock(clock)
{
}

void PurchaseService::checkLines(const QList<GoodsLineInput> &lines) const
{
    if (lines.isEmpty())
        throw Error(T("purchases.noLines"), QStringLiteral("lines"));
    for (const GoodsLineInput &l : lines) {
        const Product p = m_products.product(l.productId);
        // Consigned goods come in on a consignment receipt and aren't bought (FR-N1).
        if (p.consignorId != 0)
            throw Error(T("purchases.consigned").arg(p.name, p.consignorName), QStringLiteral("lines"));
        if (l.packSize <= 0 || l.packs <= 0)
            throw Error(T("purchases.quantityMissing").arg(p.name), QStringLiteral("lines"));
        if (l.packPrice < 0)
            throw Error(T("products.priceNegative"), QStringLiteral("lines"));
        // The number of packs times the pack's size must be a quantity the unit allows.
        if ((l.packs * l.packSize) % kQuantityOne != 0 || !fitsDecimals(lineQuantity(l), p.unitDecimals))
            throw Error(T("purchases.packFraction").arg(p.name, p.unitName), QStringLiteral("lines"));
    }
}

// --- Purchase orders -------------------------------------------------------------------------------------------

qint64 PurchaseService::createOrder(const OrderInput &input)
{
    m_accounts.requireAdmin();
    const Supplier s = m_suppliers.supplier(input.supplierId);
    if (!input.orderDate.isValid())
        throw Error(T("stock.dateMissing"), QStringLiteral("orderDate"));
    checkLines(input.lines);
    const QString currency = input.currency.isEmpty() ? s.currency : input.currency;
    m_currencies.currency(currency);
    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("PO"), input.orderDate.year());
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO purchase_orders (number, supplier_id, order_date, expected_date, currency_code, note, "
                       "created_at, created_by) VALUES (?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, input.supplierId, toStoredDate(input.orderDate),
         input.expectedDate.isValid() ? QVariant(toStoredDate(input.expectedDate)) : QVariant(), currency,
         input.note.trimmed(), toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
    int n = 1;
    for (const GoodsLineInput &l : input.lines)
        m_db.exec(QStringLiteral("INSERT INTO purchase_order_lines (order_id, line_no, product_id, pack_size, packs, "
                                 "pack_price, quantity) VALUES (?, ?, ?, ?, ?, ?, ?)"),
                  {id, n++, l.productId, l.packSize, l.packs, l.packPrice, lineQuantity(l)});
    m_audit.record(QStringLiteral("orderCreated"), QStringLiteral("%1: %2").arg(number, s.name));
    tx.commit();
    return id;
}

void PurchaseService::updateOrder(qint64 id, const OrderInput &input)
{
    m_accounts.requireAdmin();
    const PurchaseOrder o = order(id);
    if (o.status != OrderStatus::Draft)
        throw Error(T("purchases.orderNotDraft").arg(o.number));
    const Supplier s = m_suppliers.supplier(input.supplierId);
    checkLines(input.lines);
    const QString currency = input.currency.isEmpty() ? s.currency : input.currency;
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE purchase_orders SET supplier_id = ?, order_date = ?, expected_date = ?, "
                             "currency_code = ?, note = ? WHERE id = ?"),
              {input.supplierId, toStoredDate(input.orderDate),
               input.expectedDate.isValid() ? QVariant(toStoredDate(input.expectedDate)) : QVariant(), currency,
               input.note.trimmed(), id});
    m_db.exec(QStringLiteral("DELETE FROM purchase_order_lines WHERE order_id = ?"), {id});
    int n = 1;
    for (const GoodsLineInput &l : input.lines)
        m_db.exec(QStringLiteral("INSERT INTO purchase_order_lines (order_id, line_no, product_id, pack_size, packs, "
                                 "pack_price, quantity) VALUES (?, ?, ?, ?, ?, ?, ?)"),
                  {id, n++, l.productId, l.packSize, l.packs, l.packPrice, lineQuantity(l)});
    m_audit.record(QStringLiteral("orderChanged"), o.number);
    tx.commit();
}

void PurchaseService::deleteOrder(qint64 id)
{
    m_accounts.requireAdmin();
    const PurchaseOrder o = order(id);
    if (o.status != OrderStatus::Draft)
        throw Error(T("purchases.orderNotDraft").arg(o.number));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("DELETE FROM purchase_order_lines WHERE order_id = ?"), {id});
    m_db.exec(QStringLiteral("DELETE FROM purchase_orders WHERE id = ?"), {id});
    m_audit.record(QStringLiteral("orderDeleted"), o.number);
    tx.commit();
}

void PurchaseService::sendOrder(qint64 id)
{
    m_accounts.requireAdmin();
    const PurchaseOrder o = order(id);
    if (o.status != OrderStatus::Draft)
        throw Error(T("purchases.orderNotDraft").arg(o.number));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE purchase_orders SET status = 'sent' WHERE id = ?"), {id});
    m_audit.record(QStringLiteral("orderSent"), o.number);
    tx.commit();
}

void PurchaseService::cancelOrder(qint64 id)
{
    m_accounts.requireAdmin();
    const PurchaseOrder o = order(id);
    if (o.status == OrderStatus::Received || o.status == OrderStatus::Cancelled)
        throw Error(T("purchases.orderClosed").arg(o.number, orderStatusName(o.status)));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE purchase_orders SET status = 'cancelled' WHERE id = ?"), {id});
    m_audit.record(QStringLiteral("orderCancelled"), o.number);
    tx.commit();
}

QList<PurchaseOrder> PurchaseService::orders(qint64 supplierId, bool openOnly) const
{
    QString sql = QStringLiteral("SELECT id FROM purchase_orders WHERE 1 = 1");
    QVariantList binds;
    if (supplierId != 0) {
        sql += QStringLiteral(" AND supplier_id = ?");
        binds << supplierId;
    }
    if (openOnly)
        sql += QStringLiteral(" AND status IN ('draft', 'sent', 'partial')");
    sql += QStringLiteral(" ORDER BY id DESC");
    QList<qint64> ids;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        ids.append(q.value(0).toLongLong());
    QList<PurchaseOrder> list;
    for (qint64 id : ids)
        list.append(order(id));
    return list;
}

PurchaseOrder PurchaseService::order(qint64 id) const
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT o.id, o.number, o.supplier_id, s.name, o.order_date, "
                                           "coalesce(o.expected_date, ''), o.currency_code, o.status, o.note FROM "
                                           "purchase_orders o JOIN suppliers s ON s.id = o.supplier_id WHERE o.id = ?"),
                            {id});
    if (!q.next())
        throw Error(T("purchases.unknownOrder"));
    PurchaseOrder o;
    o.id = q.value(0).toLongLong();
    o.number = q.value(1).toString();
    o.supplierId = q.value(2).toLongLong();
    o.supplierName = q.value(3).toString();
    o.orderDate = fromStoredDate(q.value(4).toString());
    o.expectedDate = fromStoredDate(q.value(5).toString());
    o.currency = q.value(6).toString();
    o.status = orderStatusFromCode(q.value(7).toString());
    o.note = q.value(8).toString();
    QSqlQuery l = m_db.exec(QStringLiteral("SELECT l.id, l.product_id, p.code, p.name, u.symbol, l.pack_size, l.packs, "
                                           "l.pack_price, l.quantity, l.received FROM purchase_order_lines l JOIN "
                                           "products p ON p.id = l.product_id JOIN units u ON u.id = p.unit_id "
                                           "WHERE l.order_id = ? ORDER BY l.line_no"),
                            {id});
    while (l.next()) {
        OrderLine line;
        line.id = l.value(0).toLongLong();
        line.productId = l.value(1).toLongLong();
        line.productCode = l.value(2).toString();
        line.productName = l.value(3).toString();
        line.unitSymbol = l.value(4).toString();
        line.packSize = l.value(5).toLongLong();
        line.packs = l.value(6).toLongLong();
        line.packPrice = l.value(7).toLongLong();
        line.quantity = l.value(8).toLongLong();
        line.received = l.value(9).toLongLong();
        o.total += mulDiv(line.packs, line.packPrice, kQuantityOne);
        o.lines.append(line);
    }
    return o;
}

QList<qint64> PurchaseService::ordersFromLowStock()
{
    m_accounts.requireAdmin();
    QHash<qint64, QList<GoodsLineInput>> bySupplier;
    QList<qint64> supplierOrder;
    for (const LowStockLine &l : m_stock.lowStock()) {
        if (l.supplierId == 0 || l.suggested <= 0)
            continue;
        const Supplier s = m_suppliers.supplier(l.supplierId);
        if (!s.active)
            continue;
        GoodsLineInput line;
        line.productId = l.productId;
        // The supplier's own pack if it has one, in whole packs.
        qint64 itemId = 0;
        for (const SupplierItem &i : m_suppliers.itemsForProduct(l.productId)) {
            if (i.supplierId == l.supplierId && i.active && (itemId == 0 || i.lastPrice >= 0))
                itemId = i.id;
        }
        if (itemId != 0) {
            const SupplierItem item = m_suppliers.item(itemId);
            line.packSize = item.packSize;
            line.packs = ((l.suggested + item.packSize - 1) / item.packSize) * kQuantityOne;
            line.packPrice = (item.lastPrice >= 0 && item.priceCurrency == s.currency) ? item.lastPrice : 0;
        } else {
            line.packSize = kQuantityOne;
            line.packs = l.suggested;
            line.packPrice = s.currency == m_currencies.homeCode() ? m_products.product(l.productId).costPrice : 0;
        }
        if (!bySupplier.contains(l.supplierId))
            supplierOrder.append(l.supplierId);
        bySupplier[l.supplierId].append(line);
    }
    QList<qint64> ids;
    Transaction tx(m_db);
    for (qint64 supplierId : supplierOrder) {
        OrderInput input;
        input.supplierId = supplierId;
        input.orderDate = m_clock.today();
        input.note = T("purchases.fromLowStock");
        input.lines = bySupplier.value(supplierId);
        ids.append(createOrder(input));
    }
    tx.commit();
    return ids;
}

// --- Purchases -------------------------------------------------------------------------------------------------

qint64 PurchaseService::priceAlertThreshold() const
{
    return m_settings.intValue(setting::kPriceAlert, 500);
}

void PurchaseService::setPriceAlertThreshold(qint64 hundredths)
{
    m_accounts.requireAdmin();
    if (hundredths < 0 || hundredths > kPercentAll)
        throw Error(T("paymentMethods.feeInvalid"), QStringLiteral("priceAlert"));
    Transaction tx(m_db);
    m_settings.setInt(setting::kPriceAlert, hundredths);
    m_audit.record(QStringLiteral("settingsChanged"), T("settings.priceAlert"));
    tx.commit();
}

Purchase PurchaseService::preview(const PurchaseInput &input) const
{
    const Supplier s = m_suppliers.supplier(input.supplierId);
    checkLines(input.lines);
    Purchase p;
    p.supplierId = s.id;
    p.supplierName = s.name;
    p.orderId = input.orderId;
    p.receivedDate = input.receivedDate.isValid() ? input.receivedDate : m_clock.today();
    p.invoiceNumber = input.invoiceNumber.trimmed();
    p.invoiceDate = input.invoiceDate.isValid() ? input.invoiceDate : p.receivedDate;
    p.dueDate = p.invoiceDate.addDays(s.paymentTerms);
    p.currency = input.currency.isEmpty() ? s.currency : input.currency;
    const Currency currency = m_currencies.currency(p.currency);
    const Currency home = m_currencies.home();
    p.rate = input.rate > 0 ? input.rate : m_currencies.rateFor(p.currency, p.invoiceDate);
    p.locationId = input.locationId != 0 ? input.locationId : m_lists.shopLocation();
    p.note = input.note.trimmed();

    QList<qint64> totals;
    for (const GoodsLineInput &l : input.lines) {
        PurchaseLine line;
        const Product product = m_products.product(l.productId);
        line.productId = l.productId;
        line.productCode = product.code;
        line.productName = product.name;
        line.unitSymbol = product.unitSymbol;
        line.orderLineId = l.orderLineId;
        line.packSize = l.packSize;
        line.packs = l.packs;
        line.packPrice = l.packPrice;
        line.quantity = lineQuantity(l);
        line.lineTotal = lineTotal(l);
        p.goodsTotal += line.lineTotal;
        totals << line.lineTotal;
        p.lines.append(line);
    }
    if (input.discount < 0 || input.charges < 0)
        throw Error(T("products.priceNegative"), QStringLiteral("discount"));
    if (input.discount > p.goodsTotal)
        throw Error(T("purchases.discountTooBig"), QStringLiteral("discount"));
    p.discount = input.discount;
    p.charges = input.charges;
    p.total = p.goodsTotal - p.discount + p.charges;
    // The discount and extra charges are spread over the lines by value, so they become part of each line's cost;
    // the home total is split over the lines so that they add up to it exactly (FR-P4).
    const QList<qint64> discounts = splitByWeights(p.discount, totals);
    const QList<qint64> charges = splitByWeights(p.charges, totals);
    QList<qint64> nets;
    for (int i = 0; i < p.lines.size(); ++i) {
        PurchaseLine &line = p.lines[i];
        line.discountShare = discounts.at(i);
        line.chargesShare = charges.at(i);
        line.netTotal = line.lineTotal - line.discountShare + line.chargesShare;
        nets << line.netTotal;
    }
    p.homeTotal = toHome(p.total, currency.decimals, p.rate, home.decimals);
    const QList<qint64> homeValues = splitByWeights(p.homeTotal, nets);
    const qint64 threshold = priceAlertThreshold();
    for (int i = 0; i < p.lines.size(); ++i) {
        PurchaseLine &line = p.lines[i];
        line.homeValue = homeValues.at(i);
        // The supplier's previous price for the product, before discount and charges (FR-P5).
        QSqlQuery q = m_db.exec(QStringLiteral("SELECT l.pack_price, l.pack_size, p.currency_code, p.rate FROM "
                                               "purchase_lines l JOIN purchases p ON p.id = l.purchase_id WHERE "
                                               "p.supplier_id = ? AND l.product_id = ? AND p.status = 'posted' "
                                               "ORDER BY p.received_date DESC, p.id DESC LIMIT 1"),
                                {p.supplierId, line.productId});
        if (q.next() && line.packPrice > 0) {
            qint64 oldPrice = q.value(0).toLongLong();
            const qint64 oldSize = q.value(1).toLongLong();
            qint64 newPrice = line.packPrice;
            if (q.value(2).toString() != p.currency) {
                const Currency oldCurrency = m_currencies.currency(q.value(2).toString());
                oldPrice = toHome(oldPrice, oldCurrency.decimals, q.value(3).toLongLong(), home.decimals);
                newPrice = toHome(newPrice, currency.decimals, p.rate, home.decimals);
            }
            if (oldPrice > 0) {
                // Per unit: price over pack size, compared as (new*oldSize - old*newSize) / (old*newSize).
                const __int128 newer = static_cast<__int128>(newPrice) * oldSize;
                const __int128 older = static_cast<__int128>(oldPrice) * line.packSize;
                line.priceChange = roundDiv((newer - older) * kPercentAll, older);
                line.hasPriceChange = qAbs(line.priceChange) > threshold;
            }
        }
    }
    p.outstanding = p.total;
    return p;
}

qint64 PurchaseService::post(const PurchaseInput &input)
{
    m_accounts.requireAdmin();
    const Supplier s = m_suppliers.supplier(input.supplierId);
    if (!s.active)
        throw Error(T("suppliers.inactive").arg(s.name), QStringLiteral("supplier"));
    m_stock.checkDate(input.receivedDate.isValid() ? input.receivedDate : m_clock.today());
    if (input.invoiceDate.isValid() && input.invoiceDate > m_clock.today())
        throw Error(T("dates.notFuture"), QStringLiteral("invoiceDate"));
    if (input.orderId != 0) {
        const PurchaseOrder o = order(input.orderId);
        if (o.supplierId != input.supplierId)
            throw Error(T("purchases.orderOtherSupplier").arg(o.number), QStringLiteral("order"));
        if (o.status != OrderStatus::Sent && o.status != OrderStatus::Partial)
            throw Error(T("purchases.orderNotOpen").arg(o.number, orderStatusName(o.status)), QStringLiteral("order"));
        for (const GoodsLineInput &l : input.lines) {
            if (l.orderLineId == 0)
                continue;
            bool found = false;
            for (const OrderLine &ol : o.lines)
                found = found || (ol.id == l.orderLineId && ol.productId == l.productId);
            if (!found)
                throw Error(T("purchases.lineNotOnOrder"), QStringLiteral("lines"));
        }
    }
    const Purchase p = preview(input);
    const Location location = m_lists.location(p.locationId);
    if (!location.active)
        throw Error(T("stock.locationInactive").arg(location.name), QStringLiteral("location"));

    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("P"), p.receivedDate.year());
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO purchases (number, supplier_id, order_id, received_date, invoice_number, invoice_date, "
                       "due_date, currency_code, rate, location_id, goods_total, discount, charges, total, home_total, "
                       "note, created_at, created_by) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, p.supplierId, p.orderId == 0 ? QVariant() : QVariant(p.orderId), toStoredDate(p.receivedDate),
         p.invoiceNumber, toStoredDate(p.invoiceDate), toStoredDate(p.dueDate), p.currency, p.rate, p.locationId,
         p.goodsTotal, p.discount, p.charges, p.total, p.homeTotal, p.note, toStoredTime(m_clock.nowUtc()),
         m_accounts.currentUser().id});
    int n = 1;
    for (const PurchaseLine &l : p.lines) {
        const qint64 movement = m_stock.receive(l.productId, p.locationId, p.receivedDate, MovementKind::Purchase,
                                                l.quantity, l.homeValue, QStringLiteral("purchase"), id);
        m_db.exec(QStringLiteral("INSERT INTO purchase_lines (purchase_id, line_no, product_id, order_line_id, pack_size, "
                                 "packs, pack_price, quantity, line_total, discount_share, charges_share, net_total, "
                                 "home_value, price_change, movement_id) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                  {id, n++, l.productId, l.orderLineId == 0 ? QVariant() : QVariant(l.orderLineId), l.packSize, l.packs,
                   l.packPrice, l.quantity, l.lineTotal, l.discountShare, l.chargesShare, l.netTotal, l.homeValue,
                   l.priceChange != 0 || l.hasPriceChange ? QVariant(l.priceChange) : QVariant(), movement});
        if (l.orderLineId != 0)
            m_db.exec(QStringLiteral("UPDATE purchase_order_lines SET received = received + ? WHERE id = ?"),
                      {l.quantity, l.orderLineId});
        // The supplier's last price for the product in this pack size (FR-P2).
        const qint64 item = m_suppliers.findItem(p.supplierId, l.productId, l.packSize);
        if (item != 0)
            m_db.exec(QStringLiteral("UPDATE supplier_items SET last_price = ?, price_currency = ?, price_date = ? "
                                     "WHERE id = ?"),
                      {l.packPrice, p.currency, toStoredDate(p.invoiceDate), item});
        else
            m_db.exec(QStringLiteral("INSERT INTO supplier_items (supplier_id, product_id, pack_size, last_price, "
                                     "price_currency, price_date) VALUES (?, ?, ?, ?, ?, ?)"),
                      {p.supplierId, l.productId, l.packSize, l.packPrice, p.currency, toStoredDate(p.invoiceDate)});
    }
    if (p.orderId != 0)
        refreshOrderStatus(p.orderId);
    // Credit with the supplier is used at once (FR-P9), then the payments made now.
    m_payables.applyCredit(p.supplierId, p.currency, p.receivedDate);
    for (SupplierPaymentInput pay : input.payments) {
        pay.supplierId = p.supplierId;
        pay.currency = p.currency;
        if (!pay.date.isValid())
            pay.date = p.receivedDate;
        pay.purchaseIds = {id};
        m_payables.pay(pay);
    }
    m_audit.record(QStringLiteral("purchasePosted"), T("auditDetails.purchase")
                                                         .arg(number, s.name, formatMoneyCode(p.total, m_currencies.currency(p.currency)))
                                                         .arg(p.lines.size()));
    tx.commit();
    return id;
}

void PurchaseService::refreshOrderStatus(qint64 orderId)
{
    const PurchaseOrder o = order(orderId);
    if (o.status == OrderStatus::Cancelled || o.status == OrderStatus::Draft)
        return;
    bool all = true;
    bool any = false;
    for (const OrderLine &l : o.lines) {
        all = all && l.received >= l.quantity;
        any = any || l.received > 0;
    }
    const OrderStatus status = all ? OrderStatus::Received : any ? OrderStatus::Partial : OrderStatus::Sent;
    m_db.exec(QStringLiteral("UPDATE purchase_orders SET status = ? WHERE id = ?"), {orderStatusCode(status), orderId});
}

void PurchaseService::restoreLastPrices(qint64 supplierId, const QList<PurchaseLine> &lines)
{
    for (const PurchaseLine &l : lines) {
        const qint64 item = m_suppliers.findItem(supplierId, l.productId, l.packSize);
        if (item == 0)
            continue;
        QSqlQuery q = m_db.exec(QStringLiteral("SELECT l.pack_price, p.currency_code, p.invoice_date FROM purchase_lines l "
                                               "JOIN purchases p ON p.id = l.purchase_id WHERE p.supplier_id = ? AND "
                                               "l.product_id = ? AND l.pack_size = ? AND p.status = 'posted' "
                                               "ORDER BY p.received_date DESC, p.id DESC LIMIT 1"),
                                {supplierId, l.productId, l.packSize});
        if (q.next())
            m_db.exec(QStringLiteral("UPDATE supplier_items SET last_price = ?, price_currency = ?, price_date = ? "
                                     "WHERE id = ?"),
                      {q.value(0), q.value(1), q.value(2), item});
        else
            m_db.exec(QStringLiteral("UPDATE supplier_items SET last_price = NULL, price_currency = NULL, "
                                     "price_date = NULL WHERE id = ?"),
                      {item});
    }
}

void PurchaseService::reverse(qint64 id, const QString &reason)
{
    m_accounts.requireAdmin();
    const Purchase p = purchase(id);
    if (p.reversed)
        throw Error(T("purchases.alreadyReversed").arg(p.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("stock.reverseReasonMissing"), QStringLiteral("reason"));
    if (m_db.scalar(QStringLiteral("SELECT 1 FROM supplier_returns WHERE purchase_id = ? AND status = 'posted'"), {id})
            .isValid())
        throw Error(T("purchases.returnsStand").arg(p.number));
    // Strictly: once any of its products has gone out since, a return to the supplier corrects it (FR-P7). What
    // went out and was put back by a reversal (or went out as a reversal itself) doesn't count.
    for (const PurchaseLine &l : p.lines) {
        const qint64 movement =
            m_db.scalarInt(QStringLiteral("SELECT movement_id FROM purchase_lines WHERE id = ?"), {l.id});
        if (m_db.scalar(QStringLiteral("SELECT 1 FROM stock_movements m WHERE m.product_id = ? AND m.id > ? AND "
                                       "m.quantity < 0 AND m.reverses_id IS NULL AND NOT EXISTS (SELECT 1 FROM "
                                       "stock_movements r WHERE r.reverses_id = m.id) LIMIT 1"),
                        {l.productId, movement})
                .isValid())
            throw Error(T("purchases.stockUsed").arg(p.number, l.productName));
    }
    const QDate today = m_clock.today();
    const QString note = reason.trimmed();
    Transaction tx(m_db);
    QList<qint64> movements;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id FROM stock_movements WHERE document_type = 'purchase' AND "
                                           "document_id = ? AND reverses_id IS NULL ORDER BY id DESC"),
                            {id});
    while (q.next())
        movements.append(q.value(0).toLongLong());
    for (qint64 m : movements)
        m_stock.reverse(m, today, note);
    m_payables.unallocatePurchase(id, today);
    for (const PurchaseLine &l : p.lines) {
        if (l.orderLineId != 0)
            m_db.exec(QStringLiteral("UPDATE purchase_order_lines SET received = max(0, received - ?) WHERE id = ?"),
                      {l.quantity, l.orderLineId});
    }
    m_db.exec(QStringLiteral("UPDATE purchases SET status = 'reversed', reversed_at = ?, reversed_by = ?, "
                             "reverse_reason = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, note, id});
    if (p.orderId != 0)
        refreshOrderStatus(p.orderId);
    restoreLastPrices(p.supplierId, p.lines);
    // What payments had paid on it is credit again, and goes to other open purchases.
    m_payables.applyCredit(p.supplierId, p.currency, today);
    m_audit.record(QStringLiteral("purchaseReversed"), QStringLiteral("%1: %2").arg(p.number, note));
    tx.commit();
}

QList<Purchase> PurchaseService::purchases(const PurchaseFilter &f) const
{
    // What is still owed, as PayablesService works it out.
    const QString owed = QStringLiteral(
        "(p.total - coalesce((SELECT sum(a.amount) FROM supplier_allocations a WHERE a.purchase_id = p.id), 0))");
    QString sql = QStringLiteral("SELECT p.id FROM purchases p JOIN suppliers s ON s.id = p.supplier_id WHERE 1 = 1");
    QVariantList binds;
    if (f.supplierId != 0) {
        sql += QStringLiteral(" AND p.supplier_id = ?");
        binds << f.supplierId;
    }
    if (f.from.isValid()) {
        sql += QStringLiteral(" AND p.received_date >= ?");
        binds << toStoredDate(f.from);
    }
    if (f.to.isValid()) {
        sql += QStringLiteral(" AND p.received_date <= ?");
        binds << toStoredDate(f.to);
    }
    if (f.openOnly)
        sql += QStringLiteral(" AND p.status = 'posted' AND %1 > 0").arg(owed);
    // The status codes sort as their names do: overdue, owing, paid, reversed.
    const OrderColumns columns = {
        {QStringLiteral("number"), QStringLiteral("p.number")},
        {QStringLiteral("date"), QStringLiteral("p.received_date")},
        {QStringLiteral("supplier"), QStringLiteral("s.name")},
        {QStringLiteral("invoice"), QStringLiteral("p.invoice_number")},
        {QStringLiteral("total"), QStringLiteral("p.home_total")},
        {QStringLiteral("owed"), QStringLiteral("CASE WHEN p.status = 'posted' THEN %1 END").arg(owed)},
        {QStringLiteral("status"),
         QStringLiteral("CASE WHEN p.status = 'reversed' THEN 'reversed' WHEN %1 = 0 THEN 'paid' WHEN p.due_date < '%2' "
                        "THEN 'overdue' ELSE 'owing' END")
             .arg(owed, toStoredDate(m_clock.today()))}};
    sql += orderBy(f.order, columns, QStringLiteral("p.received_date DESC, p.id DESC")) +
           QStringLiteral(" LIMIT %1").arg(f.limit);
    QList<qint64> ids;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        ids.append(q.value(0).toLongLong());
    QList<Purchase> list;
    for (qint64 id : ids) {
        Purchase p = purchase(id);
        if (!f.openOnly || p.outstanding > 0)
            list.append(p);
    }
    return list;
}

Purchase PurchaseService::purchase(qint64 id) const
{
    QSqlQuery q = m_db.exec(
        QStringLiteral("SELECT p.id, p.number, p.supplier_id, s.name, coalesce(p.order_id, 0), coalesce(o.number, ''), "
                       "p.received_date, p.invoice_number, p.invoice_date, p.due_date, p.currency_code, p.rate, "
                       "p.location_id, p.goods_total, p.discount, p.charges, p.total, p.home_total, p.note, "
                       "p.status = 'reversed', p.reverse_reason FROM purchases p JOIN suppliers s ON s.id = p.supplier_id "
                       "LEFT JOIN purchase_orders o ON o.id = p.order_id WHERE p.id = ?"),
        {id});
    if (!q.next())
        throw Error(T("purchases.unknown"));
    Purchase p;
    p.id = q.value(0).toLongLong();
    p.number = q.value(1).toString();
    p.supplierId = q.value(2).toLongLong();
    p.supplierName = q.value(3).toString();
    p.orderId = q.value(4).toLongLong();
    p.orderNumber = q.value(5).toString();
    p.receivedDate = fromStoredDate(q.value(6).toString());
    p.invoiceNumber = q.value(7).toString();
    p.invoiceDate = fromStoredDate(q.value(8).toString());
    p.dueDate = fromStoredDate(q.value(9).toString());
    p.currency = q.value(10).toString();
    p.rate = q.value(11).toLongLong();
    p.locationId = q.value(12).toLongLong();
    p.goodsTotal = q.value(13).toLongLong();
    p.discount = q.value(14).toLongLong();
    p.charges = q.value(15).toLongLong();
    p.total = q.value(16).toLongLong();
    p.homeTotal = q.value(17).toLongLong();
    p.note = q.value(18).toString();
    p.reversed = q.value(19).toInt() == 1;
    p.reverseReason = q.value(20).toString();
    p.outstanding = m_payables.outstanding(id);
    const qint64 threshold = priceAlertThreshold();
    QSqlQuery l = m_db.exec(
        QStringLiteral("SELECT l.id, l.product_id, pr.code, pr.name, u.symbol, coalesce(l.order_line_id, 0), l.pack_size, "
                       "l.packs, l.pack_price, l.quantity, l.line_total, l.discount_share, l.charges_share, l.net_total, "
                       "l.home_value, l.price_change, coalesce((SELECT sum(x.quantity) FROM supplier_return_lines x "
                       "JOIN supplier_returns r ON r.id = x.return_id WHERE x.purchase_line_id = l.id AND "
                       "r.status = 'posted'), 0) FROM purchase_lines l JOIN products pr ON pr.id = l.product_id "
                       "JOIN units u ON u.id = pr.unit_id WHERE l.purchase_id = ? ORDER BY l.line_no"),
        {id});
    while (l.next()) {
        PurchaseLine line;
        line.id = l.value(0).toLongLong();
        line.productId = l.value(1).toLongLong();
        line.productCode = l.value(2).toString();
        line.productName = l.value(3).toString();
        line.unitSymbol = l.value(4).toString();
        line.orderLineId = l.value(5).toLongLong();
        line.packSize = l.value(6).toLongLong();
        line.packs = l.value(7).toLongLong();
        line.packPrice = l.value(8).toLongLong();
        line.quantity = l.value(9).toLongLong();
        line.lineTotal = l.value(10).toLongLong();
        line.discountShare = l.value(11).toLongLong();
        line.chargesShare = l.value(12).toLongLong();
        line.netTotal = l.value(13).toLongLong();
        line.homeValue = l.value(14).toLongLong();
        line.priceChange = l.value(15).toLongLong();
        line.hasPriceChange = !l.value(15).isNull() && qAbs(line.priceChange) > threshold;
        line.returned = l.value(16).toLongLong();
        p.lines.append(line);
    }
    return p;
}

QList<PriceChangeAlert> PurchaseService::priceChanges(const QDate &from, int limit) const
{
    QList<PriceChangeAlert> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT p.received_date, p.number, s.name, pr.name, l.price_change FROM "
                                           "purchase_lines l JOIN purchases p ON p.id = l.purchase_id JOIN suppliers s "
                                           "ON s.id = p.supplier_id JOIN products pr ON pr.id = l.product_id WHERE "
                                           "p.status = 'posted' AND p.received_date >= ? AND abs(l.price_change) > ? "
                                           "ORDER BY p.received_date DESC, l.id DESC LIMIT %1")
                                .arg(limit),
                            {toStoredDate(from), priceAlertThreshold()});
    while (q.next()) {
        PriceChangeAlert a;
        a.date = fromStoredDate(q.value(0).toString());
        a.purchaseNumber = q.value(1).toString();
        a.supplierName = q.value(2).toString();
        a.productName = q.value(3).toString();
        a.change = q.value(4).toLongLong();
        list.append(a);
    }
    return list;
}

} // namespace sm

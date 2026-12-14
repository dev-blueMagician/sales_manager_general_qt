#include "eshops.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "currencies.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "lists.h"
#include "money.h"
#include "moneyaccounts.h"
#include "products.h"
#include "quantity.h"
#include "stock.h"
#include "texts.h"

#include <QSqlQuery>

namespace sm {

namespace {

const char kEshopColumns[] =
    "SELECT e.id, e.name, e.contact, e.phone, e.website, e.commission_kind, e.commission, e.order_fee, "
    "e.on_delivery_fee, e.return_keep, e.notes, e.active, "
    "(SELECT coalesce(sum(x.amount), 0) FROM eshop_entries x WHERE x.eshop_id = e.id) FROM eshops e";

Eshop eshopFromRow(const QSqlQuery &q)
{
    Eshop e;
    e.id = q.value(0).toLongLong();
    e.name = q.value(1).toString();
    e.contact = q.value(2).toString();
    e.phone = q.value(3).toString();
    e.website = q.value(4).toString();
    e.commission.kind = commissionKindFromCode(q.value(5).toString());
    e.commission.amount = q.value(6).toLongLong();
    e.orderFee = q.value(7).toLongLong();
    e.onDeliveryFee = q.value(8).toInt() == 1;
    e.returnKeep = q.value(9).toLongLong();
    e.notes = q.value(10).toString();
    e.active = q.value(11).toInt() == 1;
    e.owed = q.value(12).toLongLong();
    return e;
}

const char kPaymentColumns[] =
    "SELECT p.id, p.number, p.eshop_id, e.name, p.payment_date, coalesce(p.account_id, 0), coalesce(a.name, ''), "
    "coalesce(p.currency_code, ''), p.amount, coalesce(p.rate, 0), p.home_amount, p.difference, p.difference_reason, "
    "p.reference, p.status = 'reversed', p.reverse_reason, coalesce(u.username, '') FROM eshop_payments p "
    "JOIN eshops e ON e.id = p.eshop_id LEFT JOIN money_accounts a ON a.id = p.account_id "
    "LEFT JOIN users u ON u.id = p.created_by";

EshopPayment paymentFromRow(const QSqlQuery &q)
{
    EshopPayment p;
    p.id = q.value(0).toLongLong();
    p.number = q.value(1).toString();
    p.eshopId = q.value(2).toLongLong();
    p.eshopName = q.value(3).toString();
    p.date = fromStoredDate(q.value(4).toString());
    p.accountId = q.value(5).toLongLong();
    p.accountName = q.value(6).toString();
    p.currency = q.value(7).toString();
    p.amount = q.value(8).toLongLong();
    p.rate = q.value(9).toLongLong();
    p.homeAmount = q.value(10).toLongLong();
    p.difference = q.value(11).toLongLong();
    p.differenceReason = q.value(12).toString();
    p.reference = q.value(13).toString();
    p.reversed = q.value(14).toInt() == 1;
    p.reverseReason = q.value(15).toString();
    p.clerk = q.value(16).toString();
    return p;
}

// The document an e-shop entry came from, for statements.
const char kEntryDocumentSql[] =
    "CASE x.document_type WHEN 'sales' THEN (SELECT number FROM sales WHERE id = x.document_id) "
    "WHEN 'customer_returns' THEN (SELECT number FROM customer_returns WHERE id = x.document_id) "
    "WHEN 'eshop_payments' THEN (SELECT number FROM eshop_payments WHERE id = x.document_id) ELSE '' END";

} // namespace

QString commissionKindCode(CommissionKind kind)
{
    return kind == CommissionKind::Fixed ? QStringLiteral("fixed") : QStringLiteral("percent");
}

CommissionKind commissionKindFromCode(const QString &code)
{
    return code == QLatin1String("fixed") ? CommissionKind::Fixed : CommissionKind::Percent;
}

QString commissionText(const Commission &c, const Currency &home)
{
    if (c.kind == CommissionKind::Percent)
        return formatPercent(c.amount);
    return T("eshops.fixedEach").arg(formatMoney(c.amount, home));
}

qint64 commissionOn(const Commission &c, qint64 netTotal, qint64 quantity)
{
    if (c.kind == CommissionKind::Percent)
        return percentOf(netTotal, c.amount);
    return mulDiv(c.amount, quantity, kQuantityOne);
}

QString appliedCommissionText(const AppliedCommission &a, const Currency &home)
{
    const QString amount = commissionText(a.commission, home);
    switch (a.source) {
    case RuleSource::Product:
        return T("eshops.ruleProduct").arg(amount);
    case RuleSource::Category:
    case RuleSource::ParentCategory:
        return T("eshops.ruleCategory").arg(amount, a.categoryPath);
    case RuleSource::Eshop:
        break;
    }
    return T("eshops.ruleEshop").arg(amount);
}

EshopService::EshopService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                           MoneyService &money, ListService &lists, ProductService &products, StockService &stock,
                           const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_currencies(currencies)
    , m_money(money)
    , m_lists(lists)
    , m_products(products)
    , m_stock(stock)
    , m_clock(clock)
{
}

QList<Eshop> EshopService::eshops(bool activeOnly) const
{
    QList<Eshop> list;
    QSqlQuery q = m_db.exec(QString::fromLatin1(kEshopColumns)
                            + (activeOnly ? QStringLiteral(" WHERE e.active = 1") : QString())
                            + QStringLiteral(" ORDER BY e.active DESC, e.name COLLATE NOCASE"));
    while (q.next())
        list.append(eshopFromRow(q));
    return list;
}

Eshop EshopService::eshop(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kEshopColumns) + QStringLiteral(" WHERE e.id = ?"), {id});
    if (!q.next())
        throw Error(T("eshops.unknown"));
    return eshopFromRow(q);
}

void EshopService::checkCommission(const Commission &c, const QString &field) const
{
    if (c.amount < 0 || (c.kind == CommissionKind::Percent && c.amount > kPercentAll))
        throw Error(T("eshops.commissionInvalid"), field);
}

qint64 EshopService::save(Eshop e)
{
    m_accounts.requireAdmin();
    e.name = e.name.simplified();
    if (e.name.isEmpty())
        throw Error(T("eshops.nameMissing"), QStringLiteral("name"));
    const qint64 other = m_db.scalarInt(QStringLiteral("SELECT id FROM eshops WHERE name = ?"), {e.name});
    if (other != 0 && other != e.id)
        throw Error(T("eshops.nameTaken").arg(e.name), QStringLiteral("name"));
    checkCommission(e.commission, QStringLiteral("commission"));
    if (e.orderFee < 0)
        throw Error(T("eshops.feeInvalid"), QStringLiteral("orderFee"));
    if (e.returnKeep < 0 || e.returnKeep > kPercentAll)
        throw Error(T("eshops.keepInvalid"), QStringLiteral("returnKeep"));
    const QVariantList values{e.name, e.contact.trimmed(), e.phone.trimmed(), e.website.trimmed(),
                              commissionKindCode(e.commission.kind), e.commission.amount, e.orderFee,
                              e.onDeliveryFee ? 1 : 0, e.returnKeep, e.notes.trimmed()};
    Transaction tx(m_db);
    if (e.id == 0) {
        QVariantList binds = values;
        binds << toStoredTime(m_clock.nowUtc()) << m_accounts.currentUser().id;
        e.id = m_db.insert(QStringLiteral("INSERT INTO eshops (name, contact, phone, website, commission_kind, commission, "
                                          "order_fee, on_delivery_fee, return_keep, notes, created_at, created_by) VALUES "
                                          "(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                           binds);
        m_audit.record(QStringLiteral("eshopAdded"), e.name);
    } else {
        eshop(e.id);
        QVariantList binds = values;
        binds << e.id;
        m_db.exec(QStringLiteral("UPDATE eshops SET name = ?, contact = ?, phone = ?, website = ?, commission_kind = ?, "
                                 "commission = ?, order_fee = ?, on_delivery_fee = ?, return_keep = ?, notes = ? WHERE id = ?"),
                  binds);
        m_audit.record(QStringLiteral("eshopChanged"), e.name);
    }
    tx.commit();
    return e.id;
}

void EshopService::setActive(qint64 id, bool active)
{
    m_accounts.requireAdmin();
    const Eshop e = eshop(id);
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE eshops SET active = ? WHERE id = ?"), {active ? 1 : 0, id});
    m_audit.record(active ? QStringLiteral("eshopActivated") : QStringLiteral("eshopDeactivated"), e.name);
    tx.commit();
}

QList<CommissionRule> EshopService::rules(qint64 eshopId) const
{
    QList<CommissionRule> list;
    QSqlQuery q = m_db.exec(
        QStringLiteral("SELECT r.id, r.eshop_id, e.name, coalesce(r.product_id, 0), coalesce(p.code, ''), "
                       "coalesce(p.name, ''), coalesce(r.category_id, 0), coalesce(c.name, ''), coalesce(pc.name, ''), "
                       "r.kind, r.amount FROM commission_rules r JOIN eshops e ON e.id = r.eshop_id "
                       "LEFT JOIN products p ON p.id = r.product_id LEFT JOIN categories c ON c.id = r.category_id "
                       "LEFT JOIN categories pc ON pc.id = c.parent_id WHERE r.eshop_id = ? "
                       "ORDER BY r.product_id IS NOT NULL, coalesce(pc.name, c.name, p.name) COLLATE NOCASE, "
                       "c.parent_id IS NOT NULL, c.name COLLATE NOCASE"),
        {eshopId});
    while (q.next()) {
        CommissionRule r;
        r.id = q.value(0).toLongLong();
        r.eshopId = q.value(1).toLongLong();
        r.eshopName = q.value(2).toString();
        r.productId = q.value(3).toLongLong();
        r.productCode = q.value(4).toString();
        r.productName = q.value(5).toString();
        r.categoryId = q.value(6).toLongLong();
        const QString category = q.value(7).toString();
        const QString parent = q.value(8).toString();
        r.categoryPath = parent.isEmpty() ? category : parent + QStringLiteral(" > ") + category;
        r.commission.kind = commissionKindFromCode(q.value(9).toString());
        r.commission.amount = q.value(10).toLongLong();
        list.append(r);
    }
    return list;
}

void EshopService::setProductRule(qint64 eshopId, qint64 productId, const Commission &c)
{
    m_accounts.requireAdmin();
    const Eshop e = eshop(eshopId);
    const Product p = m_products.product(productId);
    checkCommission(c, QStringLiteral("ruleAmount"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("DELETE FROM commission_rules WHERE eshop_id = ? AND product_id = ?"), {eshopId, productId});
    m_db.exec(QStringLiteral("INSERT INTO commission_rules (eshop_id, product_id, kind, amount) VALUES (?, ?, ?, ?)"),
              {eshopId, productId, commissionKindCode(c.kind), c.amount});
    m_audit.record(QStringLiteral("commissionRuleSet"),
                   T("auditDetails.commissionRule").arg(e.name, p.name, commissionText(c, m_currencies.home())));
    tx.commit();
}

void EshopService::setCategoryRule(qint64 eshopId, qint64 categoryId, const Commission &c)
{
    m_accounts.requireAdmin();
    const Eshop e = eshop(eshopId);
    const Category category = m_lists.category(categoryId);
    checkCommission(c, QStringLiteral("ruleAmount"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("DELETE FROM commission_rules WHERE eshop_id = ? AND category_id = ?"), {eshopId, categoryId});
    m_db.exec(QStringLiteral("INSERT INTO commission_rules (eshop_id, category_id, kind, amount) VALUES (?, ?, ?, ?)"),
              {eshopId, categoryId, commissionKindCode(c.kind), c.amount});
    m_audit.record(QStringLiteral("commissionRuleSet"),
                   T("auditDetails.commissionRule").arg(e.name, category.path, commissionText(c, m_currencies.home())));
    tx.commit();
}

void EshopService::removeRule(qint64 ruleId)
{
    m_accounts.requireAdmin();
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT e.name FROM commission_rules r JOIN eshops e ON e.id = r.eshop_id WHERE "
                                           "r.id = ?"),
                            {ruleId});
    if (!q.next())
        throw Error(T("eshops.ruleUnknown"));
    const QString name = q.value(0).toString();
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("DELETE FROM commission_rules WHERE id = ?"), {ruleId});
    m_audit.record(QStringLiteral("commissionRuleRemoved"), name);
    tx.commit();
}

bool EshopService::productRule(qint64 eshopId, qint64 productId, Commission *c) const
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT kind, amount FROM commission_rules WHERE eshop_id = ? AND product_id = ?"),
                            {eshopId, productId});
    if (!q.next())
        return false;
    c->kind = commissionKindFromCode(q.value(0).toString());
    c->amount = q.value(1).toLongLong();
    return true;
}

AppliedCommission EshopService::commissionFor(qint64 eshopId, qint64 productId) const
{
    AppliedCommission a;
    if (productRule(eshopId, productId, &a.commission)) {
        a.source = RuleSource::Product;
        return a;
    }
    const Product p = m_products.product(productId);
    qint64 categoryId = p.categoryId;
    RuleSource source = RuleSource::Category;
    while (categoryId != 0) {
        const Category category = m_lists.category(categoryId);
        QSqlQuery q = m_db.exec(QStringLiteral("SELECT kind, amount FROM commission_rules WHERE eshop_id = ? AND "
                                               "category_id = ?"),
                                {eshopId, categoryId});
        if (q.next()) {
            a.source = source;
            a.categoryPath = category.path;
            a.commission.kind = commissionKindFromCode(q.value(0).toString());
            a.commission.amount = q.value(1).toLongLong();
            return a;
        }
        categoryId = category.parentId;
        source = RuleSource::ParentCategory;
    }
    a.source = RuleSource::Eshop;
    a.commission = eshop(eshopId).commission;
    return a;
}

QList<EshopListing> EshopService::listings(qint64 eshopId) const
{
    QList<EshopListing> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT l.eshop_id, e.name, l.product_id, p.code, p.name, u.symbol, p.selling_price, "
                                           "coalesce(l.price, -1), l.listed_since FROM eshop_listings l JOIN eshops e ON "
                                           "e.id = l.eshop_id JOIN products p ON p.id = l.product_id JOIN units u ON "
                                           "u.id = p.unit_id WHERE l.eshop_id = ? ORDER BY p.name COLLATE NOCASE"),
                            {eshopId});
    while (q.next()) {
        EshopListing l;
        l.eshopId = q.value(0).toLongLong();
        l.eshopName = q.value(1).toString();
        l.productId = q.value(2).toLongLong();
        l.productCode = q.value(3).toString();
        l.productName = q.value(4).toString();
        l.unitSymbol = q.value(5).toString();
        l.storePrice = q.value(6).toLongLong();
        l.price = q.value(7).toLongLong();
        l.listedSince = fromStoredDate(q.value(8).toString());
        l.onHand = m_stock.onHandForSale(l.productId);
        list.append(l);
    }
    return list;
}

QList<EshopListing> EshopService::listingsForProduct(qint64 productId) const
{
    QList<EshopListing> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT l.eshop_id, e.name, coalesce(l.price, -1), l.listed_since FROM eshop_listings l "
                                           "JOIN eshops e ON e.id = l.eshop_id WHERE l.product_id = ? ORDER BY e.name "
                                           "COLLATE NOCASE"),
                            {productId});
    const Product p = m_products.product(productId);
    while (q.next()) {
        EshopListing l;
        l.eshopId = q.value(0).toLongLong();
        l.eshopName = q.value(1).toString();
        l.productId = p.id;
        l.productCode = p.code;
        l.productName = p.name;
        l.unitSymbol = p.unitSymbol;
        l.storePrice = p.sellingPrice;
        l.price = q.value(2).toLongLong();
        l.listedSince = fromStoredDate(q.value(3).toString());
        list.append(l);
    }
    return list;
}

void EshopService::list(qint64 eshopId, qint64 productId, qint64 price)
{
    m_accounts.requireAdmin();
    const Eshop e = eshop(eshopId);
    const Product p = m_products.product(productId);
    if (price < -1)
        throw Error(T("products.priceNegative"), QStringLiteral("listingPrice"));
    const QVariant stored = price >= 0 ? QVariant(price) : QVariant();
    Transaction tx(m_db);
    const bool listed = m_db.scalarInt(QStringLiteral("SELECT count(*) FROM eshop_listings WHERE eshop_id = ? AND product_id = ?"),
                                       {eshopId, productId})
                        > 0;
    if (listed) {
        const qint64 before = listedPrice(eshopId, productId);
        m_db.exec(QStringLiteral("UPDATE eshop_listings SET price = ? WHERE eshop_id = ? AND product_id = ?"),
                  {stored, eshopId, productId});
        if (before != price)
            m_audit.record(QStringLiteral("eshopPriceChanged"),
                           T("auditDetails.eshopPrice").arg(p.name, e.name,
                                                            before >= 0 ? formatMoney(before, m_currencies.home()) : T("eshops.storePrice"),
                                                            price >= 0 ? formatMoney(price, m_currencies.home()) : T("eshops.storePrice")));
    } else {
        m_db.exec(QStringLiteral("INSERT INTO eshop_listings (eshop_id, product_id, price, listed_since) VALUES (?, ?, ?, ?)"),
                  {eshopId, productId, stored, toStoredDate(m_clock.today())});
        m_audit.record(QStringLiteral("eshopListed"), T("auditDetails.eshopListing").arg(p.name, e.name));
    }
    tx.commit();
}

void EshopService::unlist(qint64 eshopId, qint64 productId)
{
    m_accounts.requireAdmin();
    const Eshop e = eshop(eshopId);
    const Product p = m_products.product(productId);
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("DELETE FROM eshop_listings WHERE eshop_id = ? AND product_id = ?"), {eshopId, productId});
    m_audit.record(QStringLiteral("eshopUnlisted"), T("auditDetails.eshopListing").arg(p.name, e.name));
    tx.commit();
}

qint64 EshopService::listedPrice(qint64 eshopId, qint64 productId) const
{
    return m_db.scalarInt(QStringLiteral("SELECT coalesce(max(price), -1) FROM eshop_listings WHERE eshop_id = ? AND "
                                         "product_id = ?"),
                          {eshopId, productId});
}

void EshopService::addEntry(qint64 eshopId, const QDate &date, const QString &kind, qint64 amount, qint64 saleId,
                            const QString &documentType, qint64 documentId, const QString &note)
{
    Q_ASSERT(m_db.transactionDepth() > 0);
    if (amount == 0)
        return;
    m_db.exec(QStringLiteral("INSERT INTO eshop_entries (eshop_id, entry_date, kind, amount, sale_id, document_type, "
                             "document_id, note, created_at, created_by) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
              {eshopId, toStoredDate(date), kind, amount, saleId == 0 ? QVariant() : QVariant(saleId), documentType,
               documentId == 0 ? QVariant() : QVariant(documentId), note, toStoredTime(m_clock.nowUtc()),
               m_accounts.currentUser().id});
}

void EshopService::recordOrder(qint64 saleId, const QDate &date)
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT coalesce(s.eshop_id, 0), s.eshop_order_fee + s.eshop_delivery_commission + "
                                           "(SELECT coalesce(sum(commission), 0) FROM sale_lines l WHERE l.sale_id = s.id) "
                                           "FROM sales s WHERE s.id = ?"),
                            {saleId});
    if (!q.next() || q.value(0).toLongLong() == 0)
        return;
    addEntry(q.value(0).toLongLong(), date, QStringLiteral("order"), q.value(1).toLongLong(), saleId,
             QStringLiteral("sales"), saleId);
}

void EshopService::recordVoid(qint64 saleId, const QDate &date)
{
    // A void cancels everything the order added (FR-E4).
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT eshop_id, sum(amount) FROM eshop_entries WHERE sale_id = ? AND kind IN "
                                           "('order', 'return', 'returnVoid') GROUP BY eshop_id"),
                            {saleId});
    if (q.next())
        addEntry(q.value(0).toLongLong(), date, QStringLiteral("void"), -q.value(1).toLongLong(), saleId,
                 QStringLiteral("sales"), saleId);
}

void EshopService::recordReturn(qint64 returnId, const QDate &date)
{
    QSqlQuery r = m_db.exec(QStringLiteral("SELECT coalesce(s.eshop_id, 0), s.id, e.return_keep, r.delivery_fee, "
                                           "s.eshop_delivery_commission FROM customer_returns r JOIN sales s ON "
                                           "s.id = r.sale_id JOIN eshops e ON e.id = s.eshop_id WHERE r.id = ?"),
                            {returnId});
    if (!r.next() || r.value(0).toLongLong() == 0)
        return;
    const qint64 eshopId = r.value(0).toLongLong();
    const qint64 saleId = r.value(1).toLongLong();
    const qint64 keep = r.value(2).toLongLong();
    // Each line's commission on the goods that came back, the part the e-shop keeps taken out (FR-E5).
    QSqlQuery l = m_db.exec(QStringLiteral("SELECT sl.commission, sl.quantity, rl.quantity, "
                                           "coalesce((SELECT sum(o.quantity) FROM customer_return_lines o JOIN customer_returns "
                                           "orr ON orr.id = o.return_id WHERE o.sale_line_id = sl.id AND orr.status = 'posted' "
                                           "AND o.return_id <> rl.return_id), 0) "
                                           "FROM customer_return_lines rl JOIN sale_lines sl ON sl.id = rl.sale_line_id "
                                           "WHERE rl.return_id = ? AND sl.commission > 0"),
                            {returnId});
    qint64 back = 0;
    while (l.next()) {
        const qint64 commission = l.value(0).toLongLong();
        const qint64 quantity = l.value(1).toLongLong();
        const qint64 now = l.value(2).toLongLong();
        const qint64 before = l.value(3).toLongLong();
        const qint64 share = mulDiv(commission, before + now, quantity) - mulDiv(commission, before, quantity);
        back += share - percentOf(share, keep);
    }
    // A failed delivery brings the delivery fee back too, and the commission on it with it.
    if (r.value(3).toLongLong() > 0)
        back += r.value(4).toLongLong();
    addEntry(eshopId, date, QStringLiteral("return"), -back, saleId, QStringLiteral("customer_returns"), returnId);
}

void EshopService::recordReturnVoid(qint64 returnId, const QDate &date)
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT eshop_id, max(sale_id), sum(amount) FROM eshop_entries WHERE "
                                           "document_type = 'customer_returns' AND document_id = ? GROUP BY eshop_id"),
                            {returnId});
    if (q.next())
        addEntry(q.value(0).toLongLong(), date, QStringLiteral("returnVoid"), -q.value(2).toLongLong(),
                 q.value(1).toLongLong(), QStringLiteral("customer_returns"), returnId);
}

qint64 EshopService::owed(qint64 eshopId) const
{
    return m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(amount), 0) FROM eshop_entries WHERE eshop_id = ?"), {eshopId});
}

QList<EshopOrderOwed> EshopService::openOrders(qint64 eshopId) const
{
    QList<EshopOrderOwed> orders;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT s.id, s.number, s.eshop_order, s.sale_date, sum(x.amount) FROM eshop_entries x "
                                           "JOIN sales s ON s.id = x.sale_id WHERE x.eshop_id = ? AND x.kind IN ('order', "
                                           "'return', 'void', 'returnVoid') GROUP BY s.id ORDER BY s.sale_date, s.id"),
                            {eshopId});
    while (q.next()) {
        EshopOrderOwed o;
        o.saleId = q.value(0).toLongLong();
        o.number = q.value(1).toString();
        o.eshopOrder = q.value(2).toString();
        o.date = fromStoredDate(q.value(3).toString());
        o.commission = q.value(4).toLongLong();
        o.owed = o.commission;
        orders.append(o);
    }
    // The payments cover the oldest orders first; nothing is allocated by hand.
    qint64 paid = -m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(amount), 0) FROM eshop_entries WHERE eshop_id = ? AND "
                                                 "kind IN ('payment', 'difference', 'paymentReversal')"),
                                  {eshopId});
    QList<EshopOrderOwed> open;
    for (EshopOrderOwed &o : orders) {
        const qint64 covered = qMax<qint64>(0, qMin(paid, o.owed));
        o.owed -= covered;
        paid -= covered;
        if (o.owed > 0)
            open.append(o);
    }
    return open;
}

qint64 EshopService::pay(const EshopPaymentInput &input)
{
    m_accounts.requireAdmin();
    const Eshop e = eshop(input.eshopId);
    const QDate date = input.date.isValid() ? input.date : m_clock.today();
    const Currency home = m_currencies.home();
    EshopPayment p;
    p.date = date;
    if (input.amount < 0)
        throw Error(T("eshops.paymentInvalid"), QStringLiteral("amount"));
    if (input.amount > 0) {
        if (input.accountId == 0)
            throw Error(T("eshops.accountMissing"), QStringLiteral("account"));
        const MoneyAccount account = m_money.account(input.accountId);
        if (!account.active)
            throw Error(T("moneyAccounts.inactive").arg(account.name), QStringLiteral("account"));
        p.accountId = account.id;
        p.currency = account.currency;
        p.amount = input.amount;
        const Currency c = m_currencies.currency(account.currency);
        if (input.rate < 0)
            throw Error(T("rates.rateInvalid"), QStringLiteral("rate"));
        p.rate = account.currency == home.code ? kRateOne
                 : input.rate > 0               ? input.rate
                                                : m_currencies.rateFor(account.currency, date);
        p.homeAmount = toHome(p.amount, c.decimals, p.rate, home.decimals);
    }
    p.difference = input.difference;
    p.differenceReason = input.differenceReason.trimmed();
    if (p.difference != 0 && p.differenceReason.isEmpty())
        throw Error(T("eshops.differenceReason"), QStringLiteral("differenceReason"));
    if (p.amount == 0 && p.difference == 0)
        throw Error(T("eshops.paymentInvalid"), QStringLiteral("amount"));
    const qint64 owedNow = owed(e.id);
    if (p.settles() > owedNow)
        throw Error(T("eshops.payMoreThanOwed").arg(formatMoney(p.settles(), home), formatMoney(owedNow, home)),
                    QStringLiteral("amount"));
    if (p.settles() <= 0)
        throw Error(T("eshops.paymentInvalid"), QStringLiteral("amount"));
    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("EP"), date.year());
    p.id = m_db.insert(QStringLiteral("INSERT INTO eshop_payments (number, eshop_id, payment_date, account_id, currency_code, "
                                      "amount, rate, home_amount, difference, difference_reason, reference, created_at, "
                                      "created_by) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                       {number, e.id, toStoredDate(date), p.accountId == 0 ? QVariant() : QVariant(p.accountId),
                        p.currency.isEmpty() ? QVariant() : QVariant(p.currency), p.amount,
                        p.rate == 0 ? QVariant() : QVariant(p.rate), p.homeAmount, p.difference, p.differenceReason,
                        input.reference.trimmed(), toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
    if (p.amount > 0) {
        NewAccountEntry entry;
        entry.accountId = p.accountId;
        entry.date = date;
        entry.amount = -p.amount;
        entry.kind = QStringLiteral("eshopPayment");
        entry.documentType = QStringLiteral("eshopPayment");
        entry.documentId = p.id;
        entry.note = e.name;
        const qint64 entryId = m_money.addEntry(entry);
        m_db.exec(QStringLiteral("UPDATE eshop_payments SET entry_id = ? WHERE id = ?"), {entryId, p.id});
    }
    addEntry(e.id, date, QStringLiteral("payment"), -p.homeAmount, 0, QStringLiteral("eshop_payments"), p.id);
    addEntry(e.id, date, QStringLiteral("difference"), -p.difference, 0, QStringLiteral("eshop_payments"), p.id,
             p.differenceReason);
    m_audit.record(QStringLiteral("eshopPaid"),
                   T("auditDetails.eshopPayment").arg(number, e.name, formatMoney(p.settles(), home)));
    tx.commit();
    return p.id;
}

void EshopService::reversePayment(qint64 id, const QString &reason)
{
    m_accounts.requireAdmin();
    const EshopPayment p = payment(id);
    if (p.reversed)
        throw Error(T("eshops.paymentReversed").arg(p.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("eshops.reasonMissing"), QStringLiteral("reason"));
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    const qint64 entry = m_db.scalarInt(QStringLiteral("SELECT coalesce(entry_id, 0) FROM eshop_payments WHERE id = ?"), {id});
    if (entry != 0)
        m_money.reverseEntry(entry, today, T("eshops.reversedNote").arg(p.number));
    addEntry(p.eshopId, today, QStringLiteral("paymentReversal"), p.settles(), 0, QStringLiteral("eshop_payments"), id,
             reason.trimmed());
    m_db.exec(QStringLiteral("UPDATE eshop_payments SET status = 'reversed', reversed_at = ?, reversed_by = ?, "
                             "reverse_reason = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, reason.trimmed(), id});
    m_audit.record(QStringLiteral("eshopPaymentReversed"), QStringLiteral("%1: %2").arg(p.number, reason.trimmed()));
    tx.commit();
}

QList<EshopPayment> EshopService::payments(qint64 eshopId) const
{
    QList<EshopPayment> list;
    QSqlQuery q = m_db.exec(QString::fromLatin1(kPaymentColumns)
                                + QStringLiteral(" WHERE p.eshop_id = ? ORDER BY p.payment_date DESC, p.id DESC"),
                            {eshopId});
    while (q.next())
        list.append(paymentFromRow(q));
    return list;
}

EshopPayment EshopService::payment(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kPaymentColumns) + QStringLiteral(" WHERE p.id = ?"), {id});
    if (!q.next())
        throw Error(T("eshops.paymentUnknown"));
    return paymentFromRow(q);
}

EshopStatement EshopService::statement(qint64 eshopId, const QDate &from, const QDate &to) const
{
    m_accounts.requireAdmin();
    eshop(eshopId);
    EshopStatement s;
    s.opening = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(amount), 0) FROM eshop_entries WHERE eshop_id = ? AND "
                                              "entry_date < ?"),
                               {eshopId, toStoredDate(from)});
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT x.entry_date, %1, x.kind, x.amount, x.note FROM eshop_entries x WHERE "
                                           "x.eshop_id = ? AND x.entry_date BETWEEN ? AND ? ORDER BY x.entry_date, x.id")
                                .arg(QLatin1String(kEntryDocumentSql)),
                            {eshopId, toStoredDate(from), toStoredDate(to)});
    qint64 balance = s.opening;
    while (q.next()) {
        EshopStatementRow r;
        r.date = fromStoredDate(q.value(0).toString());
        r.document = q.value(1).toString();
        const QString kind = q.value(2).toString();
        r.what = T(QStringLiteral(SM_TEXT_PREFIX("eshopEntryKinds.")) + kind);
        const QString note = q.value(4).toString();
        if (!note.isEmpty())
            r.what += QStringLiteral(": ") + note;
        r.amount = q.value(3).toLongLong();
        balance += r.amount;
        r.balance = balance;
        if (kind == QLatin1String("order"))
            s.orders += r.amount;
        else if (kind == QLatin1String("payment") || kind == QLatin1String("difference")
                 || kind == QLatin1String("paymentReversal"))
            s.payments += r.amount;
        else
            s.returns += r.amount;
        s.rows.append(r);
    }
    s.closing = balance;
    return s;
}

} // namespace sm

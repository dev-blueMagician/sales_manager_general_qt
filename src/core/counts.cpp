#include "counts.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "lists.h"
#include "money.h"
#include "products.h"
#include "quantity.h"
#include "stock.h"
#include "texts.h"

#include <QSqlQuery>
#include <QStringList>

namespace sm {

namespace {

const char kCountColumns[] =
    "SELECT c.id, c.number, c.count_date, c.location_id, l.name, coalesce(c.category_id, 0), coalesce(c.brand_id, 0), "
    "c.status = 'posted', c.zero_uncounted, c.note, "
    "(SELECT count(*) FROM stock_count_lines x WHERE x.count_id = c.id), "
    "(SELECT count(*) FROM stock_count_lines x WHERE x.count_id = c.id AND x.counted IS NOT NULL) "
    "FROM stock_counts c JOIN locations l ON l.id = c.location_id";

StockCount fromRow(QSqlQuery &q)
{
    StockCount c;
    c.id = q.value(0).toLongLong();
    c.number = q.value(1).toString();
    c.date = fromStoredDate(q.value(2).toString());
    c.locationId = q.value(3).toLongLong();
    c.locationName = q.value(4).toString();
    c.categoryId = q.value(5).toLongLong();
    c.brandId = q.value(6).toLongLong();
    c.posted = q.value(7).toInt() == 1;
    c.zeroUncounted = q.value(8).toInt() == 1;
    c.note = q.value(9).toString();
    c.lines = q.value(10).toInt();
    c.counted = q.value(11).toInt();
    return c;
}

} // namespace

CountService::CountService(Database &db, AuditLog &audit, AccountService &accounts, ListService &lists,
                           ProductService &products, StockService &stock, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_lists(lists)
    , m_products(products)
    , m_stock(stock)
    , m_clock(clock)
{
}

qint64 CountService::start(qint64 locationId, qint64 categoryId, qint64 brandId, const QDate &date,
                           const QString &note)
{
    m_accounts.requireAdmin();
    m_stock.checkDate(date);
    const Location location = m_lists.location(locationId);
    QString filter = QStringLiteral("1 = 1");
    if (categoryId != 0) {
        QStringList ids;
        for (qint64 id : m_lists.categoryAndChildren(categoryId))
            ids << QString::number(id);
        filter += QStringLiteral(" AND p.category_id IN (%1)").arg(ids.join(QLatin1Char(',')));
    }
    if (brandId != 0)
        filter += QStringLiteral(" AND p.brand_id = %1").arg(brandId);
    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("SC"), date.year());
    const qint64 userId = m_accounts.currentUser().id;
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO stock_counts (number, count_date, location_id, category_id, brand_id, note, "
                       "created_at, created_by) VALUES (?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, toStoredDate(date), locationId, categoryId == 0 ? QVariant() : QVariant(categoryId),
         brandId == 0 ? QVariant() : QVariant(brandId), note.trimmed(), toStoredTime(m_clock.nowUtc()), userId});
    // Every product of the category or brand that is active, or inactive but still has stock in the location.
    m_db.exec(QStringLiteral("INSERT INTO stock_count_lines (count_id, product_id) SELECT ?, p.id FROM products p "
                             "WHERE (%1) AND (p.active = 1 OR p.id IN (SELECT product_id FROM stock_levels "
                             "WHERE location_id = ? AND quantity <> 0))")
                  .arg(filter),
              {id, locationId});
    m_audit.record(QStringLiteral("countStarted"), QStringLiteral("%1 (%2)").arg(number, location.name));
    tx.commit();
    return id;
}

QList<StockCount> CountService::counts() const
{
    QList<StockCount> list;
    QSqlQuery q = m_db.exec(QString::fromLatin1(kCountColumns) + QStringLiteral(" ORDER BY c.id DESC"));
    while (q.next())
        list.append(fromRow(q));
    return list;
}

StockCount CountService::count(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kCountColumns) + QStringLiteral(" WHERE c.id = ?"), {id});
    if (!q.next())
        throw Error(T("counts.unknown"));
    return fromRow(q);
}

QList<CountLine> CountService::lines(qint64 countId) const
{
    const StockCount c = count(countId);
    QList<CountLine> list;
    QSqlQuery q = m_db.exec(QStringLiteral(
                                "SELECT x.product_id, p.code, p.name, u.symbol, u.decimals, coalesce(x.counted, -1), "
                                "x.expected, x.difference, x.value, coalesce(s.quantity, 0) FROM stock_count_lines x "
                                "JOIN products p ON p.id = x.product_id JOIN units u ON u.id = p.unit_id "
                                "LEFT JOIN stock_levels s ON s.product_id = x.product_id AND s.location_id = ? "
                                "WHERE x.count_id = ? ORDER BY p.name COLLATE NOCASE, p.code"),
                            {c.locationId, countId});
    while (q.next()) {
        CountLine l;
        l.productId = q.value(0).toLongLong();
        l.code = q.value(1).toString();
        l.name = q.value(2).toString();
        l.unitSymbol = q.value(3).toString();
        l.unitDecimals = q.value(4).toInt();
        l.counted = q.value(5).toLongLong();
        if (c.posted) {
            l.expected = q.value(6).toLongLong();
            l.difference = q.value(7).toLongLong();
            l.value = q.value(8).toLongLong();
        } else {
            l.expected = q.value(9).toLongLong();
            const qint64 counted = l.counted >= 0 ? l.counted : (c.zeroUncounted ? 0 : -1);
            if (counted >= 0) {
                l.difference = counted - l.expected;
                if (l.difference > 0)
                    l.value = mulDiv(l.difference, m_stock.unitCost(l.productId), kQuantityOne);
                else if (l.difference < 0)
                    l.value = -m_stock.valueOut(l.productId, -l.difference);
            }
        }
        list.append(l);
    }
    return list;
}

void CountService::setCounted(qint64 countId, qint64 productId, qint64 quantity)
{
    m_accounts.requireAdmin();
    if (count(countId).posted)
        throw Error(T("counts.posted"));
    if (quantity >= 0) {
        const Product p = m_products.product(productId);
        if (!fitsDecimals(quantity, p.unitDecimals))
            throw Error(T("products.quantityDecimals").arg(p.unitName), QStringLiteral("counted"));
    }
    m_db.exec(QStringLiteral("INSERT OR IGNORE INTO stock_count_lines (count_id, product_id) VALUES (?, ?)"),
              {countId, productId});
    m_db.exec(QStringLiteral("UPDATE stock_count_lines SET counted = ? WHERE count_id = ? AND product_id = ?"),
              {quantity >= 0 ? QVariant(quantity) : QVariant(), countId, productId});
}

qint64 CountService::scan(qint64 countId, const QString &barcode)
{
    m_accounts.requireAdmin();
    if (count(countId).posted)
        throw Error(T("counts.posted"));
    qint64 productId = m_products.idForBarcode(barcode);
    if (productId == 0)
        productId = m_products.idForCode(barcode);
    if (productId == 0)
        throw Error(T("counts.unknownBarcode").arg(barcode.trimmed()), QStringLiteral("scan"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("INSERT OR IGNORE INTO stock_count_lines (count_id, product_id) VALUES (?, ?)"),
              {countId, productId});
    m_db.exec(QStringLiteral("UPDATE stock_count_lines SET counted = coalesce(counted, 0) + ? WHERE count_id = ? AND "
                             "product_id = ?"),
              {kQuantityOne, countId, productId});
    tx.commit();
    return productId;
}

void CountService::setZeroUncounted(qint64 countId, bool zero)
{
    m_accounts.requireAdmin();
    if (count(countId).posted)
        throw Error(T("counts.posted"));
    m_db.exec(QStringLiteral("UPDATE stock_counts SET zero_uncounted = ? WHERE id = ?"), {zero ? 1 : 0, countId});
}

void CountService::post(qint64 countId)
{
    m_accounts.requireAdmin();
    const StockCount c = count(countId);
    if (c.posted)
        throw Error(T("counts.posted"));
    if (c.counted == 0 && !c.zeroUncounted)
        throw Error(T("counts.nothingCounted"));
    Transaction tx(m_db);
    int changed = 0;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT product_id, counted FROM stock_count_lines WHERE count_id = ?"),
                            {countId});
    QList<QPair<qint64, QVariant>> rows;
    while (q.next())
        rows.append(qMakePair(q.value(0).toLongLong(), q.value(1)));
    for (const auto &row : rows) {
        const qint64 productId = row.first;
        if (row.second.isNull() && !c.zeroUncounted)
            continue; // left as it is (FR-G12)
        const qint64 counted = row.second.isNull() ? 0 : row.second.toLongLong();
        // The difference is taken from what is on hand now, when the count is posted (D9).
        const qint64 expected = m_stock.onHand(productId, c.locationId);
        const qint64 difference = counted - expected;
        qint64 value = 0;
        if (difference > 0) {
            value = mulDiv(difference, m_stock.unitCost(productId), kQuantityOne);
            m_stock.receive(productId, c.locationId, c.date, MovementKind::CountGain, difference, value,
                            QStringLiteral("count"), countId);
            ++changed;
        } else if (difference < 0) {
            m_stock.issue(productId, c.locationId, c.date, MovementKind::CountLoss, -difference,
                          QStringLiteral("count"), countId, true, &value);
            value = -value;
            ++changed;
        }
        m_db.exec(QStringLiteral("UPDATE stock_count_lines SET counted = ?, expected = ?, difference = ?, value = ? "
                                 "WHERE count_id = ? AND product_id = ?"),
                  {counted, expected, difference, value, countId, productId});
    }
    m_db.exec(QStringLiteral("UPDATE stock_counts SET status = 'posted', posted_at = ?, posted_by = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, countId});
    m_audit.record(QStringLiteral("countPosted"), T("auditDetails.count").arg(c.number, c.locationName).arg(changed));
    tx.commit();
}

void CountService::cancel(qint64 countId)
{
    m_accounts.requireAdmin();
    const StockCount c = count(countId);
    if (c.posted)
        throw Error(T("counts.posted"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("DELETE FROM stock_count_lines WHERE count_id = ?"), {countId});
    m_db.exec(QStringLiteral("DELETE FROM stock_counts WHERE id = ?"), {countId});
    m_audit.record(QStringLiteral("countCancelled"), c.number);
    tx.commit();
}

} // namespace sm

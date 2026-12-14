// The stock and buying reports (section 12): R10 to R15.

#include "reports.h"

#include "clock.h"
#include "currencies.h"
#include "db/database.h"
#include "lists.h"
#include "payables.h"
#include "quantity.h"
#include "stock.h"
#include "texts.h"

#include <QMap>
#include <QSet>
#include <QSqlQuery>
#include <algorithm>

namespace sm {

namespace {

QVariantList dates(const ReportPeriod &p)
{
    return {toStoredDate(p.from), toStoredDate(p.to)};
}

const int kMovementRows = 5000; // R11 lists at most this many movements

// A product's names, group and stock, for R10 to R13.
struct ProductInfo
{
    QString code;
    QString name;
    QString unit;
    qint64 categoryId = 0;
    QString category;
    QString brand;
    qint64 quantity = 0;
    qint64 value = 0;
    bool consigned = false;
};

QMap<qint64, ProductInfo> productInfo(Database &db, const QString &noCategory, const QString &noBrand)
{
    QMap<qint64, ProductInfo> map;
    QSqlQuery q = db.exec(QStringLiteral("SELECT p.id, p.code, p.name, u.symbol, coalesce(p.category_id, 0), "
                                         "coalesce(pc.name || ' / ' || c.name, c.name, ''), coalesce(b.name, ''), "
                                         "coalesce(sv.quantity, 0), coalesce(sv.value, 0), p.consignor_id IS NOT NULL "
                                         "FROM products p JOIN units u ON u.id = p.unit_id LEFT JOIN categories c ON "
                                         "c.id = p.category_id LEFT JOIN categories pc ON pc.id = c.parent_id LEFT JOIN "
                                         "list_items b ON b.id = p.brand_id LEFT JOIN stock_values sv ON "
                                         "sv.product_id = p.id"));
    while (q.next()) {
        ProductInfo p;
        p.code = q.value(1).toString();
        p.name = q.value(2).toString();
        p.unit = q.value(3).toString();
        p.categoryId = q.value(4).toLongLong();
        p.category = q.value(5).toString().isEmpty() ? noCategory : q.value(5).toString();
        p.brand = q.value(6).toString().isEmpty() ? noBrand : q.value(6).toString();
        p.quantity = q.value(7).toLongLong();
        p.value = q.value(8).toLongLong();
        p.consigned = q.value(9).toBool();
        map.insert(q.value(0).toLongLong(), p);
    }
    return map;
}

} // namespace

// --- R10 Stock on hand and value ---------------------------------------------------------------------------------

Report ReportService::stockOnHand(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    r.title = T("reportTitles.stockOnHand") + QStringLiteral(" (") + stockByName(o.stockBy) + QLatin1Char(')');
    const QMap<qint64, ProductInfo> products = productInfo(m_db, T("report.noCategory"), T("report.noBrand"));
    QMap<qint64, QString> locations;
    for (const Location &l : m_lists.locations())
        locations.insert(l.id, l.name);

    struct Line
    {
        qint64 productId = 0;
        QString group;
        qint64 quantity = 0;
        qint64 value = 0;
    };
    QList<Line> lines;
    if (o.stockBy == StockBy::Location) {
        // A location's share of a product's value goes by its share of the quantity.
        QSqlQuery q = m_db.exec(QStringLiteral("SELECT product_id, location_id, quantity FROM stock_levels WHERE "
                                               "quantity <> 0"));
        while (q.next()) {
            const ProductInfo p = products.value(q.value(0).toLongLong());
            Line l;
            l.productId = q.value(0).toLongLong();
            l.group = locations.value(q.value(1).toLongLong());
            l.quantity = q.value(2).toLongLong();
            l.value = p.quantity > 0 ? mulDiv(l.quantity, p.value, p.quantity) : 0;
            lines.append(l);
        }
    } else {
        for (auto it = products.begin(); it != products.end(); ++it) {
            if (it->quantity == 0)
                continue;
            Line l;
            l.productId = it.key();
            l.group = o.stockBy == StockBy::Category ? it->category : it->brand;
            l.quantity = it->quantity;
            l.value = it->value;
            lines.append(l);
        }
    }
    std::stable_sort(lines.begin(), lines.end(), [&products](const Line &a, const Line &b) {
        if (a.group != b.group)
            return a.group.localeAwareCompare(b.group) < 0;
        return products.value(a.productId).name.localeAwareCompare(products.value(b.productId).name) < 0;
    });

    struct Group
    {
        int products = 0;
        qint64 value = 0;
    };
    QMap<QString, Group> groups;
    qint64 total = 0;
    for (const Line &l : lines) {
        Group &g = groups[l.group];
        ++g.products;
        g.value += l.value;
        total += l.value;
    }
    ReportTable summary;
    summary.columns << stockByName(o.stockBy) << T("report.products") << T("report.stockValue") << T("report.share");
    QList<QPair<QString, Group>> sorted;
    for (auto it = groups.begin(); it != groups.end(); ++it)
        sorted.append(qMakePair(it.key(), it.value()));
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const QPair<QString, Group> &a, const QPair<QString, Group> &b) {
                         return a.second.value > b.second.value;
                     });
    r.chart.kind = ReportChart::Bars;
    r.chart.title = T("report.valueBy").arg(stockByName(o.stockBy));
    r.chart.decimals = h.decimals;
    r.chart.seriesNames << T("report.stockValue");
    QList<qint64> values;
    int count = 0;
    for (const QPair<QString, Group> &g : sorted) {
        summary.addRow({textCell(g.first), countCell(g.second.products), moneyCell(g.second.value, h),
                        shareCell(g.second.value, total)});
        count += g.second.products;
        if (r.chart.labels.size() < 10) {
            r.chart.labels << g.first;
            values << g.second.value;
        }
    }
    summary.addRow({textCell(T("report.total")), countCell(count), moneyCell(total, h), blankCell(ReportCell::Percent)},
                   true);
    r.chart.series << values;
    r.tables << summary;

    // Low stock, damaged goods and consigned goods (FR-G13, FR-G9, FR-N1).
    const qint64 damaged = m_lists.damagedLocation();
    qint64 damagedValue = 0;
    int damagedProducts = 0;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT product_id, quantity FROM stock_levels WHERE location_id = ? AND "
                                           "quantity > 0"),
                            {damaged});
    while (q.next()) {
        const ProductInfo p = products.value(q.value(0).toLongLong());
        ++damagedProducts;
        damagedValue += p.quantity > 0 ? mulDiv(q.value(1).toLongLong(), p.value, p.quantity) : 0;
    }
    int consigned = 0;
    for (const ProductInfo &p : products) {
        if (p.consigned && p.quantity > 0)
            ++consigned;
    }
    ReportTable alerts;
    alerts.title = T("report.toWatch");
    alerts.columns << T("report.figure") << T("report.value");
    alerts.addRow({textCell(T("report.lowStock")), countCell(m_stock.lowStock().size())});
    alerts.addRow({textCell(T("report.damagedProducts")), countCell(damagedProducts)});
    alerts.addRow({textCell(T("report.damagedValue")), moneyCell(damagedValue, h)});
    alerts.addRow({textCell(T("report.consignedInStock")), countCell(consigned)});
    r.tables << alerts;

    ReportTable detail;
    detail.title = T("report.products");
    detail.columns << stockByName(o.stockBy) << T("report.code") << T("report.product") << T("report.onHand")
                   << T("report.unitCost") << T("report.stockValue");
    for (const Line &l : lines) {
        const ProductInfo p = products.value(l.productId);
        detail.addRow({textCell(l.group), textCell(p.code), textCell(p.name), quantityCell(l.quantity, p.unit),
                       p.quantity > 0 ? moneyCell(mulDiv(p.value, kQuantityOne, p.quantity), h)
                                      : blankCell(ReportCell::Money),
                       moneyCell(l.value, h)});
    }
    detail.addRow({textCell(T("report.total")), blankCell(), blankCell(), blankCell(ReportCell::Quantity),
                   blankCell(ReportCell::Money), moneyCell(total, h)},
                  true);
    r.tables << detail;
    r.notes << T("report.stockNote");
    return r;
}

// --- R11 Stock movements -----------------------------------------------------------------------------------------

Report ReportService::movements(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    // Which movements count: the product, location and category chosen. The summary takes every kind, so that
    // opening + in - out = closing; the list below takes the kind chosen.
    QStringList where;
    QVariantList binds;
    if (o.productId != 0) {
        where << QStringLiteral("m.product_id = ?");
        binds << o.productId;
    }
    if (o.locationId != 0) {
        where << QStringLiteral("m.location_id = ?");
        binds << o.locationId;
    }
    if (o.categoryId != 0)
        where << categoryCondition(o.categoryId,
                                   QStringLiteral("(SELECT p.category_id FROM products p WHERE p.id = m.product_id)"));
    const QString filter = where.isEmpty() ? QStringLiteral("1") : where.join(QStringLiteral(" AND "));
    const bool oneProduct = o.productId != 0;
    QString unit;
    if (oneProduct)
        unit = m_db.scalar(QStringLiteral("SELECT u.symbol FROM products p JOIN units u ON u.id = p.unit_id WHERE "
                                          "p.id = ?"),
                           {o.productId})
                   .toString();

    qint64 openingQuantity = 0;
    qint64 openingValue = 0;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT coalesce(sum(m.quantity), 0), coalesce(sum(m.value), 0) FROM "
                                           "stock_movements m WHERE m.movement_date < ? AND %1")
                                .arg(filter),
                            QVariantList{toStoredDate(o.period.from)} + binds);
    if (q.next()) {
        openingQuantity = q.value(0).toLongLong();
        openingValue = q.value(1).toLongLong();
    }
    struct Day
    {
        qint64 quantityIn = 0;
        qint64 quantityOut = 0;
        qint64 valueIn = 0;
        qint64 valueOut = 0;
    };
    QMap<QDate, Day> days;
    q = m_db.exec(QStringLiteral("SELECT m.movement_date, sum(CASE WHEN m.quantity > 0 THEN m.quantity ELSE 0 END), "
                                 "sum(CASE WHEN m.quantity < 0 THEN m.quantity ELSE 0 END), sum(CASE WHEN m.value > 0 "
                                 "THEN m.value ELSE 0 END), sum(CASE WHEN m.value < 0 THEN m.value ELSE 0 END) FROM "
                                 "stock_movements m WHERE m.movement_date BETWEEN ? AND ? AND %1 GROUP BY "
                                 "m.movement_date")
                      .arg(filter),
                  dates(o.period) + binds);
    while (q.next()) {
        Day &d = days[fromStoredDate(q.value(0).toString())];
        d.quantityIn = q.value(1).toLongLong();
        d.quantityOut = q.value(2).toLongLong();
        d.valueIn = q.value(3).toLongLong();
        d.valueOut = q.value(4).toLongLong();
    }

    ReportTable summary;
    summary.title = T("report.byGroup").arg(groupingName(o.grouping));
    summary.columns << groupingName(o.grouping);
    if (oneProduct)
        summary.columns << T("report.openingQuantity") << T("report.quantityIn") << T("report.quantityOut")
                        << T("report.closingQuantity");
    summary.columns << T("report.openingValue") << T("report.valueIn") << T("report.valueOut")
                    << T("report.closingValue");
    r.chart.kind = ReportChart::Lines;
    r.chart.title = T("report.closingValueBy").arg(groupingName(o.grouping));
    r.chart.decimals = h.decimals;
    r.chart.seriesNames << T("report.closingValue");
    QList<qint64> values;
    qint64 quantity = openingQuantity;
    qint64 value = openingValue;
    Day total;
    for (const ReportPeriod &g : groupPeriods(o.period, o.grouping)) {
        Day sum;
        for (auto it = days.lowerBound(g.from); it != days.end() && it.key() <= g.to; ++it) {
            sum.quantityIn += it->quantityIn;
            sum.quantityOut += it->quantityOut;
            sum.valueIn += it->valueIn;
            sum.valueOut += it->valueOut;
        }
        const QString label = groupLabel(groupStart(g.from, o.grouping), o.grouping);
        QList<ReportCell> row{textCell(label)};
        if (oneProduct)
            row << quantityCell(quantity, unit) << quantityCell(sum.quantityIn, unit)
                << quantityCell(-sum.quantityOut, unit) << quantityCell(quantity + sum.quantityIn + sum.quantityOut, unit);
        row << moneyCell(value, h) << moneyCell(sum.valueIn, h) << moneyCell(-sum.valueOut, h)
            << moneyCell(value + sum.valueIn + sum.valueOut, h);
        summary.addRow(row);
        quantity += sum.quantityIn + sum.quantityOut;
        value += sum.valueIn + sum.valueOut;
        total.quantityIn += sum.quantityIn;
        total.quantityOut += sum.quantityOut;
        total.valueIn += sum.valueIn;
        total.valueOut += sum.valueOut;
        r.chart.labels << label;
        values << value;
    }
    QList<ReportCell> totalRow{textCell(T("report.total"))};
    if (oneProduct)
        totalRow << quantityCell(openingQuantity, unit) << quantityCell(total.quantityIn, unit)
                 << quantityCell(-total.quantityOut, unit) << quantityCell(quantity, unit);
    totalRow << moneyCell(openingValue, h) << moneyCell(total.valueIn, h) << moneyCell(-total.valueOut, h)
             << moneyCell(value, h);
    summary.addRow(totalRow, true);
    r.chart.series << values;
    r.tables << summary;

    // The movements themselves, newest last.
    MovementFilter f;
    f.productId = o.productId;
    f.locationId = o.locationId;
    f.from = o.period.from;
    f.to = o.period.to;
    if (!o.movementKind.isEmpty())
        f.kinds << movementKindFromCode(o.movementKind);
    QSet<qint64> categories;
    if (o.categoryId != 0) {
        for (qint64 c : m_lists.categoryAndChildren(o.categoryId))
            categories.insert(c);
    }
    QMap<qint64, qint64> productCategory;
    if (o.categoryId != 0) {
        q = m_db.exec(QStringLiteral("SELECT id, coalesce(category_id, 0) FROM products"));
        while (q.next())
            productCategory.insert(q.value(0).toLongLong(), q.value(1).toLongLong());
    }
    QList<Movement> list = m_stock.movements(f);
    std::reverse(list.begin(), list.end());
    ReportTable detail;
    detail.title = o.movementKind.isEmpty()
                       ? T("report.movementList")
                       : T("report.movementListOf").arg(movementKindName(movementKindFromCode(o.movementKind)));
    detail.columns << T("report.date") << T("report.document") << T("report.kind") << T("report.code")
                   << T("report.product") << T("report.location") << T("report.quantity") << T("report.value")
                   << T("report.reason");
    int shown = 0;
    int left = 0;
    for (const Movement &m : list) {
        if (o.categoryId != 0 && !categories.contains(productCategory.value(m.productId)))
            continue;
        if (shown >= kMovementRows) {
            ++left;
            continue;
        }
        detail.addRow({dateCell(m.date), textCell(m.documentNumber), textCell(movementKindName(m.kind)),
                       textCell(m.productCode), textCell(m.productName), textCell(m.locationName),
                       quantityCell(m.quantity, m.unitSymbol), moneyCell(m.value, h),
                       textCell(m.reasonName.isEmpty() ? m.note : m.reasonName)});
        ++shown;
    }
    r.tables << detail;
    if (left > 0)
        r.notes << T("report.moreMovements", left);
    if (!o.movementKind.isEmpty())
        r.notes << T("report.summaryAllKinds");
    return r;
}

// --- R12 Slow movers and sell-through ----------------------------------------------------------------------------

Report ReportService::slowMovers(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    const int days = o.days > 0 ? o.days : slowMoverDays();
    const QDate today = m_clock.today();
    const QDate cutoff = today.addDays(-days);
    const QMap<qint64, ProductInfo> products = productInfo(m_db, T("report.noCategory"), T("report.noBrand"));
    QSet<qint64> categories;
    if (o.categoryId != 0) {
        for (qint64 c : m_lists.categoryAndChildren(o.categoryId))
            categories.insert(c);
    }
    auto wanted = [&](qint64 productId) {
        return o.categoryId == 0 || categories.contains(products.value(productId).categoryId);
    };

    // Products in stock that haven't sold for the days chosen, or never.
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT sv.product_id, (SELECT max(s.sale_date) FROM sale_lines l JOIN sales s "
                                           "ON s.id = l.sale_id WHERE l.product_id = sv.product_id AND s.status = "
                                           "'posted'), (SELECT max(m.movement_date) FROM stock_movements m WHERE "
                                           "m.product_id = sv.product_id AND m.kind IN ('opening', 'purchase', "
                                           "'consignmentIn')) FROM stock_values sv WHERE sv.quantity > 0"));
    struct Slow
    {
        qint64 productId = 0;
        QDate lastSold;
        QDate lastIn;
    };
    QList<Slow> slow;
    while (q.next()) {
        Slow s;
        s.productId = q.value(0).toLongLong();
        s.lastSold = fromStoredDate(q.value(1).toString());
        s.lastIn = fromStoredDate(q.value(2).toString());
        if (!wanted(s.productId))
            continue;
        if (!s.lastSold.isValid() || s.lastSold < cutoff)
            slow.append(s);
    }
    std::stable_sort(slow.begin(), slow.end(), [&products](const Slow &a, const Slow &b) {
        return products.value(a.productId).value > products.value(b.productId).value;
    });
    ReportTable slowTable;
    slowTable.title = T("report.notSoldFor", days);
    slowTable.columns << T("report.code") << T("report.product") << T("report.onHand") << T("report.stockValue")
                      << T("report.lastSold") << T("report.daysSinceSold") << T("report.lastReceived");
    qint64 slowValue = 0;
    for (const Slow &s : slow) {
        const ProductInfo p = products.value(s.productId);
        slowTable.addRow({textCell(p.code), textCell(p.name), quantityCell(p.quantity, p.unit), moneyCell(p.value, h),
                          s.lastSold.isValid() ? dateCell(s.lastSold) : textCell(T("report.never")),
                          s.lastSold.isValid() ? countCell(s.lastSold.daysTo(today)) : blankCell(ReportCell::Count),
                          dateCell(s.lastIn)});
        slowValue += p.value;
    }
    slowTable.addRow({textCell(T("report.total")), countCell(slow.size()), blankCell(ReportCell::Quantity),
                      moneyCell(slowValue, h), blankCell(), blankCell(ReportCell::Count), blankCell()},
                     true);
    r.tables << slowTable;

    // Sell-through for the period: what sold of what there was to sell (stock at the start and what came in).
    struct Through
    {
        qint64 start = 0;
        qint64 in = 0;
        qint64 sold = 0;
    };
    QMap<qint64, Through> through;
    q = m_db.exec(QStringLiteral("SELECT product_id, sum(CASE WHEN movement_date < ? THEN quantity ELSE 0 END), "
                                 "sum(CASE WHEN movement_date BETWEEN ? AND ? AND kind IN ('opening', 'purchase', "
                                 "'consignmentIn', 'supplierReturn', 'consignorReturn') THEN quantity ELSE 0 END) FROM "
                                 "stock_movements WHERE movement_date <= ? GROUP BY product_id"),
                  {toStoredDate(o.period.from), toStoredDate(o.period.from), toStoredDate(o.period.to),
                   toStoredDate(o.period.to)});
    while (q.next()) {
        Through &t = through[q.value(0).toLongLong()];
        t.start = q.value(1).toLongLong();
        t.in = q.value(2).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT l.product_id, sum(l.quantity) FROM sale_lines l JOIN sales s ON s.id = l.sale_id "
                                 "WHERE s.status = 'posted' AND s.sale_date BETWEEN ? AND ? GROUP BY l.product_id"),
                  dates(o.period));
    while (q.next())
        through[q.value(0).toLongLong()].sold += q.value(1).toLongLong();
    q = m_db.exec(QStringLiteral("SELECT l.product_id, sum(l.quantity) FROM customer_return_lines l JOIN customer_returns "
                                 "r ON r.id = l.return_id WHERE r.status = 'posted' AND r.return_date BETWEEN ? AND ? "
                                 "GROUP BY l.product_id"),
                  dates(o.period));
    while (q.next())
        through[q.value(0).toLongLong()].sold -= q.value(1).toLongLong();
    struct ThroughRow
    {
        qint64 productId = 0;
        Through t;
        qint64 share = 0;
    };
    QList<ThroughRow> rows;
    for (auto it = through.begin(); it != through.end(); ++it) {
        const qint64 available = qMax<qint64>(0, it->start) + it->in;
        if (available <= 0 || !wanted(it.key()))
            continue;
        ThroughRow row;
        row.productId = it.key();
        row.t = it.value();
        row.share = mulDiv(it->sold, kPercentAll, available);
        rows.append(row);
    }
    std::stable_sort(rows.begin(), rows.end(), [](const ThroughRow &a, const ThroughRow &b) { return a.share < b.share; });
    ReportTable sellThrough;
    sellThrough.title = T("report.sellThrough");
    sellThrough.columns << T("report.code") << T("report.product") << T("report.atStart") << T("report.cameIn")
                        << T("report.sold") << T("report.sellThroughShare") << T("report.onHand");
    for (const ThroughRow &row : rows) {
        const ProductInfo p = products.value(row.productId);
        sellThrough.addRow({textCell(p.code), textCell(p.name), quantityCell(qMax<qint64>(0, row.t.start), p.unit),
                            quantityCell(row.t.in, p.unit), quantityCell(row.t.sold, p.unit), percentCell(row.share),
                            quantityCell(p.quantity, p.unit)});
    }
    r.tables << sellThrough;
    r.notes << T("report.slowNote");
    return r;
}

// --- R13 Stock losses --------------------------------------------------------------------------------------------

Report ReportService::losses(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    const qint64 damaged = m_lists.damagedLocation();
    const QMap<qint64, ProductInfo> products = productInfo(m_db, T("report.noCategory"), T("report.noBrand"));
    QMap<QString, qint64> byReason;
    struct ProductLoss
    {
        qint64 writtenOff = 0;
        qint64 damaged = 0;
        qint64 counted = 0;
        qint64 value = 0;
    };
    QMap<qint64, ProductLoss> byProduct;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT m.product_id, m.kind, m.location_id, coalesce(li.name, ''), m.quantity, "
                                           "m.value FROM stock_movements m LEFT JOIN list_items li ON li.id = m.reason_id "
                                           "WHERE m.movement_date BETWEEN ? AND ? AND m.kind IN ('writeOff', 'countGain', "
                                           "'countLoss')"),
                            dates(o.period));
    while (q.next()) {
        const qint64 productId = q.value(0).toLongLong();
        const QString kind = q.value(1).toString();
        const QString reason = q.value(3).toString().isEmpty() ? T("report.noReason") : q.value(3).toString();
        const qint64 quantity = -q.value(4).toLongLong();
        const qint64 loss = -q.value(5).toLongLong();
        ProductLoss &p = byProduct[productId];
        p.value += loss;
        if (kind == QLatin1String("writeOff")) {
            if (q.value(2).toLongLong() == damaged) {
                byReason[T("report.damagedReason").arg(reason)] += loss;
                p.damaged += quantity;
            } else {
                byReason[T("report.writeOffReason").arg(reason)] += loss;
                p.writtenOff += quantity;
            }
        } else {
            byReason[T("report.countDifferences")] += loss;
            p.counted += quantity;
        }
    }
    q = m_db.exec(QStringLiteral("SELECT product_id, quantity, amount FROM consignor_entries WHERE kind = 'damaged' AND "
                                 "entry_date BETWEEN ? AND ?"),
                  dates(o.period));
    while (q.next()) {
        byReason[T("report.consignedDamaged")] += q.value(2).toLongLong();
        ProductLoss &p = byProduct[q.value(0).toLongLong()];
        p.value += q.value(2).toLongLong();
    }

    QList<QPair<QString, qint64>> reasons;
    qint64 total = 0;
    for (auto it = byReason.begin(); it != byReason.end(); ++it) {
        reasons.append(qMakePair(it.key(), it.value()));
        total += it.value();
    }
    std::stable_sort(reasons.begin(), reasons.end(),
                     [](const QPair<QString, qint64> &a, const QPair<QString, qint64> &b) { return a.second > b.second; });
    ReportTable reasonTable;
    reasonTable.title = T("report.byReason");
    reasonTable.columns << T("report.reason") << T("report.lost") << T("report.share");
    r.chart.kind = ReportChart::Bars;
    r.chart.title = T("report.byReason");
    r.chart.decimals = h.decimals;
    r.chart.seriesNames << T("report.lost");
    QList<qint64> values;
    for (const QPair<QString, qint64> &reason : reasons) {
        reasonTable.addRow({textCell(reason.first), moneyCell(reason.second, h), shareCell(reason.second, total)});
        r.chart.labels << reason.first;
        values << reason.second;
    }
    reasonTable.addRow({textCell(T("report.total")), moneyCell(total, h), blankCell(ReportCell::Percent)}, true);
    r.chart.series << values;
    r.tables << reasonTable;

    QList<qint64> ids = byProduct.keys();
    std::stable_sort(ids.begin(), ids.end(),
                     [&byProduct](qint64 a, qint64 b) { return byProduct.value(a).value > byProduct.value(b).value; });
    ReportTable productTable;
    productTable.title = T("report.byProductLoss");
    productTable.columns << T("report.code") << T("report.product") << T("report.writtenOff")
                         << T("report.damagedWrittenOff") << T("report.countedShort") << T("report.lost");
    for (qint64 id : ids) {
        const ProductInfo p = products.value(id);
        const ProductLoss l = byProduct.value(id);
        productTable.addRow({textCell(p.code), textCell(p.name), quantityCell(l.writtenOff, p.unit),
                             quantityCell(l.damaged, p.unit), quantityCell(l.counted, p.unit), moneyCell(l.value, h)});
    }
    productTable.addRow({textCell(T("report.total")), blankCell(), blankCell(ReportCell::Quantity),
                         blankCell(ReportCell::Quantity), blankCell(ReportCell::Quantity), moneyCell(total, h)},
                        true);
    r.tables << productTable;
    r.notes << T("report.lossesNote");
    return r;
}

// --- R14 Supplier ranking ----------------------------------------------------------------------------------------

Report ReportService::supplierRanking(const ReportOptions &o) const
{
    const Currency h = home();
    const QDate today = m_clock.today();
    Report r;
    struct Row
    {
        qint64 id = 0;
        QString name;
        int purchases = 0;
        int products = 0;
        qint64 bought = 0;
        qint64 returned = 0;
        int priceRises = 0;
        int onTime = 0;
        int withDate = 0;
        qint64 owed = 0;
        qint64 net() const { return bought - returned; }
    };
    QMap<qint64, Row> rows;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT supplier_id, count(*), sum(home_total) FROM purchases WHERE status = "
                                           "'posted' AND invoice_date BETWEEN ? AND ? GROUP BY supplier_id"),
                            dates(o.period));
    while (q.next()) {
        Row &row = rows[q.value(0).toLongLong()];
        row.purchases = q.value(1).toInt();
        row.bought = q.value(2).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT p.supplier_id, count(DISTINCT l.product_id), sum(CASE WHEN l.price_change > 0 "
                                 "THEN 1 ELSE 0 END) FROM purchase_lines l JOIN purchases p ON p.id = l.purchase_id WHERE "
                                 "p.status = 'posted' AND p.invoice_date BETWEEN ? AND ? GROUP BY p.supplier_id"),
                  dates(o.period));
    while (q.next()) {
        Row &row = rows[q.value(0).toLongLong()];
        row.products = q.value(1).toInt();
        row.priceRises = q.value(2).toInt();
    }
    q = m_db.exec(QStringLiteral("SELECT supplier_id, sum(home_credit) FROM supplier_returns WHERE status = 'posted' AND "
                                 "return_date BETWEEN ? AND ? GROUP BY supplier_id"),
                  dates(o.period));
    while (q.next())
        rows[q.value(0).toLongLong()].returned = q.value(1).toLongLong();
    q = m_db.exec(QStringLiteral("SELECT p.supplier_id, sum(CASE WHEN p.received_date <= o.expected_date THEN 1 ELSE 0 "
                                 "END), count(*) FROM purchases p JOIN purchase_orders o ON o.id = p.order_id WHERE "
                                 "p.status = 'posted' AND p.invoice_date BETWEEN ? AND ? AND o.expected_date IS NOT NULL "
                                 "GROUP BY p.supplier_id"),
                  dates(o.period));
    while (q.next()) {
        Row &row = rows[q.value(0).toLongLong()];
        row.onTime = q.value(1).toInt();
        row.withDate = q.value(2).toInt();
    }
    q = m_db.exec(QStringLiteral("SELECT id, name FROM suppliers WHERE sells = 1 OR id IN (SELECT supplier_id FROM "
                                 "purchases)"));
    QStringList missing;
    while (q.next()) {
        const qint64 id = q.value(0).toLongLong();
        qint64 owed = 0;
        for (const SupplierBalance &b : m_payables.balances(id))
            owed += toHomeAt(b.balance(), b.currency, today, &missing);
        if (!rows.contains(id) && owed == 0)
            continue;
        Row &row = rows[id];
        row.id = id;
        row.name = q.value(1).toString();
        row.owed = owed;
    }
    QList<Row> list = rows.values();
    std::stable_sort(list.begin(), list.end(), [](const Row &a, const Row &b) { return a.net() > b.net(); });
    qint64 total = 0;
    for (const Row &row : list)
        total += row.net();
    ReportTable t;
    t.columns << T("report.supplier") << T("report.purchases") << T("report.products") << T("report.netPurchases")
              << T("report.share") << T("report.averagePurchase") << T("report.returnsShare") << T("report.priceRises")
              << T("report.onTime") << T("report.owedNow");
    r.chart.kind = ReportChart::Bars;
    r.chart.title = T("report.topSuppliers");
    r.chart.decimals = h.decimals;
    r.chart.seriesNames << T("report.netPurchases");
    QList<qint64> values;
    Row sum;
    for (const Row &row : list) {
        t.addRow({textCell(row.name), countCell(row.purchases), countCell(row.products), moneyCell(row.net(), h),
                  shareCell(row.net(), total),
                  row.purchases > 0 ? moneyCell(roundDiv(row.bought, row.purchases), h) : blankCell(ReportCell::Money),
                  shareCell(row.returned, row.bought), countCell(row.priceRises), shareCell(row.onTime, row.withDate),
                  moneyCell(row.owed, h)});
        sum.purchases += row.purchases;
        sum.bought += row.bought;
        sum.returned += row.returned;
        sum.priceRises += row.priceRises;
        sum.onTime += row.onTime;
        sum.withDate += row.withDate;
        sum.owed += row.owed;
        if (r.chart.labels.size() < 10 && row.net() != 0) {
            r.chart.labels << row.name;
            values << row.net();
        }
    }
    t.addRow({textCell(T("report.total")), countCell(sum.purchases), blankCell(ReportCell::Count), moneyCell(total, h),
              blankCell(ReportCell::Percent),
              sum.purchases > 0 ? moneyCell(roundDiv(sum.bought, sum.purchases), h) : blankCell(ReportCell::Money),
              shareCell(sum.returned, sum.bought), countCell(sum.priceRises), shareCell(sum.onTime, sum.withDate),
              moneyCell(sum.owed, h)},
             true);
    r.chart.series << values;
    r.tables << t;
    r.notes << T("report.rankingNote");
    if (!missing.isEmpty())
        r.notes << T("report.missingRates").arg(missing.join(QStringLiteral(", ")));
    return r;
}

// --- R15 Purchase prices -----------------------------------------------------------------------------------------

Report ReportService::purchasePrices(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    QStringList where{QStringLiteral("p.status = 'posted'"), QStringLiteral("p.received_date BETWEEN ? AND ?")};
    QVariantList binds = dates(o.period);
    if (o.productId != 0) {
        where << QStringLiteral("l.product_id = ?");
        binds << o.productId;
    }
    if (o.supplierId != 0) {
        where << QStringLiteral("p.supplier_id = ?");
        binds << o.supplierId;
    }
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT p.received_date, p.number, s.name, pr.code, pr.name, u.symbol, "
                                           "l.pack_size, l.pack_price, p.currency_code, p.rate, l.price_change FROM "
                                           "purchase_lines l JOIN purchases p ON p.id = l.purchase_id JOIN suppliers s ON "
                                           "s.id = p.supplier_id JOIN products pr ON pr.id = l.product_id JOIN units u ON "
                                           "u.id = pr.unit_id WHERE %1 ORDER BY pr.name, s.name, p.received_date, l.id")
                                .arg(where.join(QStringLiteral(" AND "))),
                            binds);
    ReportTable history;
    history.title = T("report.priceHistory");
    history.columns << T("report.date") << T("report.purchase") << T("report.product") << T("report.supplier")
                    << T("report.unitPrice") << T("report.unitPriceHome") << T("report.change");
    ReportTable changes;
    changes.title = T("report.priceChanges");
    changes.columns << T("report.date") << T("report.product") << T("report.supplier") << T("report.unitPriceHome")
                    << T("report.change");
    QMap<QString, Currency> currencies;
    // For the chart: each supplier's price in the home currency on each date (one product only).
    QMap<QString, QMap<QDate, qint64>> bySupplier;
    QSet<QDate> chartDates;
    while (q.next()) {
        const QDate date = fromStoredDate(q.value(0).toString());
        const QString code = q.value(8).toString();
        if (!currencies.contains(code))
            currencies.insert(code, m_currencies.currency(code));
        const Currency c = currencies.value(code);
        const qint64 unitPrice = mulDiv(q.value(7).toLongLong(), kQuantityOne, q.value(6).toLongLong());
        const qint64 unitHome = code == h.code ? unitPrice : toHome(unitPrice, c.decimals, q.value(9).toLongLong(), h.decimals);
        const QString product = productLine(q.value(3).toString(), q.value(4).toString());
        const bool changed = !q.value(10).isNull() && q.value(10).toLongLong() != 0;
        history.addRow({dateCell(date), textCell(q.value(1).toString()), textCell(product), textCell(q.value(2).toString()),
                        moneyCell(unitPrice, c, code == h.code), moneyCell(unitHome, h),
                        changed ? percentCell(q.value(10).toLongLong()) : blankCell(ReportCell::Percent)});
        if (changed)
            changes.addRow({dateCell(date), textCell(product), textCell(q.value(2).toString()), moneyCell(unitHome, h),
                            percentCell(q.value(10).toLongLong())});
        bySupplier[q.value(2).toString()][date] = unitHome;
        chartDates.insert(date);
    }
    r.tables << history << changes;
    if (o.productId != 0 && !chartDates.isEmpty()) {
        QList<QDate> sortedDates = chartDates.values();
        std::sort(sortedDates.begin(), sortedDates.end());
        r.chart.kind = ReportChart::Lines;
        r.chart.title = T("report.priceChart");
        r.chart.decimals = h.decimals;
        for (const QDate &d : sortedDates)
            r.chart.labels << toStoredDate(d);
        for (auto it = bySupplier.begin(); it != bySupplier.end(); ++it) {
            r.chart.seriesNames << it.key();
            QList<qint64> values;
            for (const QDate &d : sortedDates)
                values << (it->contains(d) ? it->value(d) : ReportChart::kNoValue);
            r.chart.series << values;
        }
    }
    r.notes << T("report.pricesNote");
    return r;
}

} // namespace sm

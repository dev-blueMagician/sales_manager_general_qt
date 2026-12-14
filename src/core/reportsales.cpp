// The sales and profit reports (section 12): R1 to R8, sales by clerk, hour and weekday, and the couriers' and
// consignors' figures. Voided sales and returns are left out of every figure; sales, returns and stock movements
// count on their own dates.

#include "reports.h"

#include "clock.h"
#include "consignment.h"
#include "currencies.h"
#include "db/database.h"
#include "deliveries.h"
#include "lists.h"
#include "quantity.h"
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

// The binds for a query that names the period n times.
QVariantList datesTimes(const ReportPeriod &p, int n)
{
    QVariantList list;
    for (int i = 0; i < n; ++i)
        list << toStoredDate(p.from) << toStoredDate(p.to);
    return list;
}

const char *const kWeekdayKeys[] = {SM_TEXT_KEY("weekdays.monday"), SM_TEXT_KEY("weekdays.tuesday"),
                                    SM_TEXT_KEY("weekdays.wednesday"), SM_TEXT_KEY("weekdays.thursday"),
                                    SM_TEXT_KEY("weekdays.friday"), SM_TEXT_KEY("weekdays.saturday"),
                                    SM_TEXT_KEY("weekdays.sunday")};

// The figures of one product for R3 to R5.
struct ProductFigures
{
    qint64 productId = 0;
    QString code;
    QString name;
    QString unit;
    qint64 categoryId = 0;
    QString category;
    qint64 brandId = 0;
    QString brand;
    qint64 sold = 0;
    qint64 net = 0;
    qint64 cost = 0;
    qint64 returnedQuantity = 0;
    qint64 returned = 0;
    qint64 stock = 0;
    qint64 stockValue = 0;
    qint64 profit() const { return net - cost; }
};

// Rows of a report table sorted on a value, biggest first, ties by the first column.
template <typename T, typename F>
void sortBiggestFirst(QList<T> *list, F value)
{
    std::stable_sort(list->begin(), list->end(), [&value](const T &a, const T &b) { return value(a) > value(b); });
}

} // namespace

// --- What sales add up to ----------------------------------------------------------------------------------------

ReportService::SalesTotals ReportService::salesTotals(const ReportPeriod &period) const
{
    SalesTotals t;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT count(*), coalesce(sum(delivery_fee), 0) FROM sales WHERE "
                                           "status = 'posted' AND sale_date BETWEEN ? AND ?"),
                            dates(period));
    if (q.next()) {
        t.sales = q.value(0).toInt();
        t.deliveryFees = q.value(1).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT coalesce(sum(l.quantity), 0), coalesce(sum(l.line_total), 0), "
                                 "coalesce(sum(l.line_discount + l.sale_discount_share), 0), coalesce(sum(l.net_total), 0) "
                                 "FROM sale_lines l JOIN sales s ON s.id = l.sale_id WHERE s.status = 'posted' AND "
                                 "s.sale_date BETWEEN ? AND ?"),
                  dates(period));
    if (q.next()) {
        t.items = q.value(0).toLongLong();
        t.gross = q.value(1).toLongLong();
        t.discounts = q.value(2).toLongLong();
        t.goods = q.value(3).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT count(DISTINCT r.id), coalesce(sum(l.value), 0) FROM customer_return_lines l "
                                 "JOIN customer_returns r ON r.id = l.return_id WHERE r.status = 'posted' AND "
                                 "r.return_date BETWEEN ? AND ?"),
                  dates(period));
    if (q.next()) {
        t.returnCount = q.value(0).toInt();
        t.returns = q.value(1).toLongLong();
    }
    t.deliveryFees -= m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(delivery_fee), 0) FROM customer_returns WHERE "
                                                    "status = 'posted' AND return_date BETWEEN ? AND ?"),
                                     dates(period));
    q = m_db.exec(QStringLiteral("SELECT count(*), coalesce(sum(total), 0) FROM sales WHERE status = 'voided' AND "
                                 "sale_date BETWEEN ? AND ?"),
                  dates(period));
    if (q.next()) {
        t.voids = q.value(0).toInt();
        t.voidValue = q.value(1).toLongLong();
    }
    return t;
}

ReportService::Profit ReportService::profit(const ReportPeriod &period) const
{
    Profit f;
    const Currency h = home();
    const SalesTotals t = salesTotals(period);
    f.grossSales = t.gross;
    f.discounts = t.discounts;
    f.returns = t.returns;
    f.netSales = t.netSales();

    // The cost of the goods sold, less what came back, with the cost adjustments of goods sold short (FR-G7). A
    // consigned line's cost is its consignor's share (FR-N2).
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT coalesce(sum(CASE WHEN l.consignor_id IS NULL THEN l.cost ELSE 0 END), 0), "
                                           "coalesce(sum(CASE WHEN l.consignor_id IS NULL THEN 0 ELSE l.cost END), 0) "
                                           "FROM sale_lines l JOIN sales s ON s.id = l.sale_id WHERE s.status = 'posted' "
                                           "AND s.sale_date BETWEEN ? AND ?"),
                            dates(period));
    if (q.next()) {
        f.costOfGoods = q.value(0).toLongLong();
        f.consignorsShare = q.value(1).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT coalesce(sum(CASE WHEN sl.consignor_id IS NULL THEN rl.cost ELSE 0 END), 0), "
                                 "coalesce(sum(CASE WHEN sl.consignor_id IS NULL THEN 0 ELSE rl.cost END), 0) "
                                 "FROM customer_return_lines rl JOIN customer_returns r ON r.id = rl.return_id "
                                 "LEFT JOIN sale_lines sl ON sl.id = rl.sale_line_id WHERE r.status = 'posted' AND "
                                 "r.return_date BETWEEN ? AND ?"),
                  dates(period));
    if (q.next()) {
        f.costOfGoods -= q.value(0).toLongLong();
        f.consignorsShare -= q.value(1).toLongLong();
    }
    f.costOfGoods -= m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(value), 0) FROM stock_movements WHERE "
                                                   "kind = 'costAdjustment' AND movement_date BETWEEN ? AND ?"),
                                    dates(period));

    // Card merchant fees (FR-C6): each payment keeps the fee it cost, and a refund by card gives its fee back.
    q = m_db.exec(QStringLiteral("SELECT p.home_amount, p.fee FROM sale_payments p JOIN sales s ON s.id = p.sale_id "
                                 "WHERE s.status = 'posted' AND s.sale_date BETWEEN ? AND ? AND p.kind = 'payment' AND "
                                 "p.fee > 0"),
                  dates(period));
    while (q.next())
        f.cardFees += percentOf(q.value(0).toLongLong(), q.value(1).toLongLong());
    q = m_db.exec(QStringLiteral("SELECT home_amount, fee FROM customer_payments WHERE status = 'posted' AND "
                                 "payment_date BETWEEN ? AND ? AND fee > 0"),
                  dates(period));
    while (q.next())
        f.cardFees += percentOf(q.value(0).toLongLong(), q.value(1).toLongLong());
    q = m_db.exec(QStringLiteral("SELECT f.home_amount, f.fee FROM customer_refunds f JOIN customer_returns r ON "
                                 "r.id = f.return_id WHERE r.status = 'posted' AND r.return_date BETWEEN ? AND ? AND "
                                 "f.fee > 0"),
                  dates(period));
    while (q.next())
        f.cardFees -= percentOf(q.value(0).toLongLong(), q.value(1).toLongLong());
    f.grossProfit = f.netSales - f.costOfGoods - f.consignorsShare - f.cardFees;

    // E-shop commissions (FR-E4): on the sales, less what returns gave back, less what payments settled beyond
    // the money paid.
    f.eshopCommission = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(l.commission), 0) FROM sale_lines l JOIN "
                                                      "sales s ON s.id = l.sale_id WHERE s.status = 'posted' AND "
                                                      "s.sale_date BETWEEN ? AND ?"),
                                       dates(period))
                        + m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(eshop_order_fee + eshop_delivery_commission), "
                                                        "0) FROM sales WHERE status = 'posted' AND sale_date BETWEEN ? "
                                                        "AND ?"),
                                         dates(period))
                        + m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(e.amount), 0) FROM eshop_entries e JOIN "
                                                        "customer_returns r ON e.document_type = 'customer_returns' AND "
                                                        "e.document_id = r.id WHERE e.kind = 'return' AND r.status = "
                                                        "'posted' AND r.return_date BETWEEN ? AND ?"),
                                         dates(period))
                        - m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(difference), 0) FROM eshop_payments WHERE "
                                                        "status = 'posted' AND payment_date BETWEEN ? AND ?"),
                                         dates(period));

    // Delivery fees charged, less the couriers' fees (FR-D5): those of deliveries delivered or failed in the period,
    // whether kept from cash or paid. D15: before build step 10 a fee counted when it was kept from a handover, and
    // one paid otherwise was an expense.
    f.deliveryFees = t.deliveryFees;
    f.courierFees = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(courier_fee), 0) FROM deliveries WHERE fee_owed = 1 "
                                                  "AND status IN ('delivered', 'failed') AND finished_date BETWEEN ? AND ?"),
                                   dates(period))
                    + m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(fee_taken), 0) FROM handovers WHERE status = "
                                                    "'posted' AND fee_settles = 0 AND handover_date BETWEEN ? AND ?"),
                                     dates(period));
    f.expenses = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(home_amount), 0) FROM expenses WHERE status = "
                                               "'posted' AND expense_date BETWEEN ? AND ?"),
                                dates(period));

    // Stock losses (R13): write-offs, damaged goods written off, count differences (gains count against losses),
    // consigned goods paid for when damaged, and goods returned to suppliers for less than they cost.
    const qint64 damaged = m_lists.damagedLocation();
    q = m_db.exec(QStringLiteral("SELECT coalesce(sum(CASE WHEN kind = 'writeOff' AND location_id <> ? THEN value END), 0), "
                                 "coalesce(sum(CASE WHEN kind = 'writeOff' AND location_id = ? THEN value END), 0), "
                                 "coalesce(sum(CASE WHEN kind IN ('countGain', 'countLoss') THEN value END), 0) "
                                 "FROM stock_movements WHERE movement_date BETWEEN ? AND ?"),
                  {damaged, damaged, toStoredDate(period.from), toStoredDate(period.to)});
    if (q.next()) {
        f.writeOffs = -q.value(0).toLongLong();
        f.damagedWrittenOff = -q.value(1).toLongLong();
        f.countDifferences = -q.value(2).toLongLong();
    }
    f.consignedDamaged = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(amount), 0) FROM consignor_entries WHERE "
                                                       "kind = 'damaged' AND entry_date BETWEEN ? AND ?"),
                                        dates(period));
    f.supplierReturns = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum((SELECT coalesce(sum(x.stock_value), 0) FROM "
                                                      "supplier_return_lines x WHERE x.return_id = r.id) - r.home_credit), "
                                                      "0) FROM supplier_returns r WHERE r.status = 'posted' AND "
                                                      "r.return_date BETWEEN ? AND ?"),
                                       dates(period));

    // Cash counted over or under what was expected, and the rounding of payments in other currencies.
    f.cashDifferences = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(coalesce(c.home_difference, c.difference)), 0) "
                                                      "FROM cash_counts c JOIN day_closes d ON d.id = c.day_close_id "
                                                      "WHERE d.close_date BETWEEN ? AND ?"),
                                       dates(period));
    f.rounding = -m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(rounding), 0) FROM sales WHERE status = 'posted' "
                                                "AND sale_date BETWEEN ? AND ?"),
                                 dates(period));

    // FR-P10: each part of a foreign-currency bill that a payment or a return's credit pays, at the bill's rate less
    // at the payment's, on the day it was paid.
    q = m_db.exec(QStringLiteral("SELECT a.amount, p.currency_code, p.rate, CASE a.source_type WHEN 'payment' THEN "
                                 "sp.rate ELSE sr.rate END FROM supplier_allocations a JOIN purchases p ON "
                                 "p.id = a.purchase_id LEFT JOIN supplier_payments sp ON a.source_type = 'payment' AND "
                                 "sp.id = a.source_id LEFT JOIN supplier_returns sr ON a.source_type = 'return' AND "
                                 "sr.id = a.source_id WHERE a.allocation_date BETWEEN ? AND ? AND p.currency_code <> ?"),
                  {toStoredDate(period.from), toStoredDate(period.to), h.code});
    QMap<QString, int> decimals;
    while (q.next()) {
        const QString code = q.value(1).toString();
        if (!decimals.contains(code))
            decimals.insert(code, m_currencies.currency(code).decimals);
        const qint64 amount = q.value(0).toLongLong();
        const qint64 paidRate = q.value(3).toLongLong();
        if (paidRate <= 0)
            continue;
        f.exchange += toHome(amount, decimals.value(code), q.value(2).toLongLong(), h.decimals)
                      - toHome(amount, decimals.value(code), paidRate, h.decimals);
    }

    f.netProfit = f.grossProfit - f.eshopCommission + f.deliveryFees - f.courierFees - f.expenses - f.writeOffs
                  - f.damagedWrittenOff - f.countDifferences - f.consignedDamaged - f.supplierReturns
                  + f.cashDifferences + f.rounding + f.exchange;
    return f;
}

// --- R1 Sales summary --------------------------------------------------------------------------------------------

Report ReportService::salesSummary(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    const bool comparing = o.compare != Compare::None;
    const ReportPeriod beforePeriod = comparedPeriod(o.period, o.compare);
    const SalesTotals now = salesTotals(o.period);
    const SalesTotals before = comparing ? salesTotals(beforePeriod) : SalesTotals();

    ReportTable summary;
    summary.columns << T("report.figure") << T("report.thisPeriod");
    if (comparing)
        summary.columns << periodText(beforePeriod) << T("report.change");
    auto add = [&](const QString &label, const ReportCell &n, const ReportCell &b, bool total) {
        QList<ReportCell> row{textCell(label), n};
        if (comparing)
            row << b << changeCell(n.value, b.value);
        summary.addRow(row, total);
    };
    const qint64 averageNow = now.sales > 0 ? roundDiv(now.goods, now.sales) : 0;
    const qint64 averageBefore = before.sales > 0 ? roundDiv(before.goods, before.sales) : 0;
    add(T("report.salesCount"), countCell(now.sales), countCell(before.sales), false);
    add(T("report.itemsSold"), quantityCell(now.items), quantityCell(before.items), false);
    add(T("report.grossSales"), moneyCell(now.gross, h), moneyCell(before.gross, h), false);
    add(T("report.discounts"), moneyCell(-now.discounts, h), moneyCell(-before.discounts, h), false);
    add(T("report.returns"), moneyCell(-now.returns, h), moneyCell(-before.returns, h), false);
    add(T("report.netSales"), moneyCell(now.netSales(), h), moneyCell(before.netSales(), h), true);
    add(T("report.averageSale"), moneyCell(averageNow, h), moneyCell(averageBefore, h), false);
    add(T("report.returnCount"), countCell(now.returnCount), countCell(before.returnCount), false);
    add(T("report.voids"), countCell(now.voids), countCell(before.voids), false);
    add(T("report.voidValue"), moneyCell(now.voidValue, h), moneyCell(before.voidValue, h), false);
    add(T("report.deliveryFeesCharged"), moneyCell(now.deliveryFees, h), moneyCell(before.deliveryFees, h), false);
    r.tables << summary;

    // The trend, one row per day, week, month, quarter or year.
    ReportTable trend;
    trend.title = T("report.byGroup").arg(groupingName(o.grouping));
    trend.columns << groupingName(o.grouping) << T("report.salesCount") << T("report.grossSales")
                  << T("report.discounts") << T("report.returns") << T("report.netSales") << T("report.averageSale");
    const QList<ReportPeriod> groups = groupPeriods(o.period, o.grouping);
    const QList<ReportPeriod> beforeGroups = comparing ? groupPeriods(beforePeriod, o.grouping) : QList<ReportPeriod>();
    r.chart.kind = ReportChart::Bars;
    r.chart.title = T("report.netSalesBy").arg(groupingName(o.grouping));
    r.chart.decimals = h.decimals;
    r.chart.seriesNames << periodText(o.period);
    QList<qint64> values;
    QList<qint64> beforeValues;
    for (int i = 0; i < groups.size(); ++i) {
        const SalesTotals g = salesTotals(groups.at(i));
        trend.addRow({textCell(groupLabel(groupStart(groups.at(i).from, o.grouping), o.grouping)), countCell(g.sales),
                      moneyCell(g.gross, h), moneyCell(-g.discounts, h), moneyCell(-g.returns, h),
                      moneyCell(g.netSales(), h),
                      g.sales > 0 ? moneyCell(roundDiv(g.goods, g.sales), h) : blankCell(ReportCell::Money)});
        r.chart.labels << groupLabel(groupStart(groups.at(i).from, o.grouping), o.grouping);
        values << g.netSales();
        if (comparing)
            beforeValues << (i < beforeGroups.size() ? salesTotals(beforeGroups.at(i)).netSales() : ReportChart::kNoValue);
    }
    trend.addRow({textCell(T("report.total")), countCell(now.sales), moneyCell(now.gross, h),
                  moneyCell(-now.discounts, h), moneyCell(-now.returns, h), moneyCell(now.netSales(), h),
                  moneyCell(averageNow, h)},
                 true);
    r.tables << trend;
    r.chart.series << values;
    if (comparing) {
        r.chart.seriesNames << periodText(beforePeriod);
        r.chart.series << beforeValues;
    }
    r.notes << T("report.salesNote");
    return r;
}

// --- R2 Profit ---------------------------------------------------------------------------------------------------

Report ReportService::profitReport(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    const bool comparing = o.compare != Compare::None;
    const ReportPeriod beforePeriod = comparedPeriod(o.period, o.compare);
    const Profit now = profit(o.period);
    const Profit before = comparing ? profit(beforePeriod) : Profit();

    ReportTable t;
    t.columns << T("report.figure") << T("report.thisPeriod");
    if (comparing)
        t.columns << periodText(beforePeriod) << T("report.change");
    // Each line as it adds to the profit: costs and losses negative.
    auto add = [&](const QString &label, qint64 n, qint64 b, bool total) {
        QList<ReportCell> row{textCell(label), moneyCell(n, h)};
        if (comparing)
            row << moneyCell(b, h) << changeCell(n, b);
        t.addRow(row, total);
    };
    auto addIf = [&](const QString &label, qint64 n, qint64 b) {
        if (n != 0 || b != 0)
            add(label, n, b, false);
    };
    auto addMargin = [&](const QString &label, qint64 n, qint64 nBase, qint64 b, qint64 bBase) {
        QList<ReportCell> row{textCell(label), shareCell(n, nBase)};
        if (comparing)
            row << shareCell(b, bBase) << blankCell(ReportCell::Percent);
        t.addRow(row);
    };
    add(T("report.grossSales"), now.grossSales, before.grossSales, false);
    add(T("report.discounts"), -now.discounts, -before.discounts, false);
    add(T("report.returns"), -now.returns, -before.returns, false);
    add(T("report.netSales"), now.netSales, before.netSales, true);
    add(T("report.costOfGoods"), -now.costOfGoods, -before.costOfGoods, false);
    addIf(T("report.consignorsShare"), -now.consignorsShare, -before.consignorsShare);
    addIf(T("report.cardFees"), -now.cardFees, -before.cardFees);
    add(T("report.grossProfit"), now.grossProfit, before.grossProfit, true);
    addMargin(T("report.grossMargin"), now.grossProfit, now.netSales, before.grossProfit, before.netSales);
    addIf(T("report.eshopCommission"), -now.eshopCommission, -before.eshopCommission);
    addIf(T("report.deliveryFeesCharged"), now.deliveryFees, before.deliveryFees);
    addIf(T("report.courierFees"), -now.courierFees, -before.courierFees);
    add(T("report.expenses"), -now.expenses, -before.expenses, false);
    addIf(T("report.writeOffs"), -now.writeOffs, -before.writeOffs);
    addIf(T("report.damagedWrittenOff"), -now.damagedWrittenOff, -before.damagedWrittenOff);
    addIf(T("report.countDifferences"), -now.countDifferences, -before.countDifferences);
    addIf(T("report.consignedDamaged"), -now.consignedDamaged, -before.consignedDamaged);
    addIf(T("report.supplierReturnLosses"), -now.supplierReturns, -before.supplierReturns);
    addIf(T("report.cashDifferences"), now.cashDifferences, before.cashDifferences);
    addIf(T("report.rounding"), now.rounding, before.rounding);
    addIf(T("report.exchange"), now.exchange, before.exchange);
    add(T("report.netProfit"), now.netProfit, before.netProfit, true);
    addMargin(T("report.netMargin"), now.netProfit, now.netSales, before.netProfit, before.netSales);
    r.tables << t;

    if (o.grouping != Grouping::Day || o.period.days() <= 62) {
        ReportTable trend;
        trend.title = T("report.byGroup").arg(groupingName(o.grouping));
        trend.columns << groupingName(o.grouping) << T("report.netSales") << T("report.grossProfit")
                      << T("report.expenses") << T("report.netProfit") << T("report.netMargin");
        r.chart.kind = ReportChart::Lines;
        r.chart.title = T("report.profitBy").arg(groupingName(o.grouping));
        r.chart.decimals = h.decimals;
        r.chart.seriesNames << T("report.netSales") << T("report.grossProfit") << T("report.netProfit");
        QList<qint64> sales;
        QList<qint64> gross;
        QList<qint64> net;
        for (const ReportPeriod &g : groupPeriods(o.period, o.grouping)) {
            const Profit p = profit(g);
            const QString label = groupLabel(groupStart(g.from, o.grouping), o.grouping);
            trend.addRow({textCell(label), moneyCell(p.netSales, h), moneyCell(p.grossProfit, h),
                          moneyCell(-p.expenses, h), moneyCell(p.netProfit, h), shareCell(p.netProfit, p.netSales)});
            r.chart.labels << label;
            sales << p.netSales;
            gross << p.grossProfit;
            net << p.netProfit;
        }
        trend.addRow({textCell(T("report.total")), moneyCell(now.netSales, h), moneyCell(now.grossProfit, h),
                      moneyCell(-now.expenses, h), moneyCell(now.netProfit, h),
                      shareCell(now.netProfit, now.netSales)},
                     true);
        r.tables << trend;
        r.chart.series << sales << gross << net;
    } else {
        r.notes << T("report.tooManyDays");
    }
    r.notes << T("report.profitNote");
    return r;
}

// --- R3 to R5: by product, category and brand --------------------------------------------------------------------

Report ReportService::byProduct(const ReportOptions &o, ReportId id) const
{
    const Currency h = home();
    Report r;
    QMap<qint64, ProductFigures> figures;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT l.product_id, sum(l.quantity), sum(l.net_total), sum(l.cost) FROM "
                                           "sale_lines l JOIN sales s ON s.id = l.sale_id WHERE s.status = 'posted' AND "
                                           "s.sale_date BETWEEN ? AND ? GROUP BY l.product_id"),
                            dates(o.period));
    while (q.next()) {
        ProductFigures &f = figures[q.value(0).toLongLong()];
        f.sold += q.value(1).toLongLong();
        f.net += q.value(2).toLongLong();
        f.cost += q.value(3).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT l.product_id, sum(l.quantity), sum(l.value), sum(l.cost) FROM "
                                 "customer_return_lines l JOIN customer_returns r ON r.id = l.return_id WHERE "
                                 "r.status = 'posted' AND r.return_date BETWEEN ? AND ? GROUP BY l.product_id"),
                  dates(o.period));
    while (q.next()) {
        ProductFigures &f = figures[q.value(0).toLongLong()];
        f.returnedQuantity += q.value(1).toLongLong();
        f.returned += q.value(2).toLongLong();
        f.net -= q.value(2).toLongLong();
        f.cost -= q.value(3).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT product_id, sum(value) FROM stock_movements WHERE kind = 'costAdjustment' AND "
                                 "movement_date BETWEEN ? AND ? GROUP BY product_id"),
                  dates(o.period));
    while (q.next())
        figures[q.value(0).toLongLong()].cost -= q.value(1).toLongLong();

    // Each product's names and stock now.
    q = m_db.exec(QStringLiteral("SELECT p.id, p.code, p.name, u.symbol, coalesce(p.category_id, 0), "
                                 "coalesce(pc.name || ' / ' || c.name, c.name, ''), coalesce(p.brand_id, 0), "
                                 "coalesce(b.name, ''), coalesce(sv.quantity, 0), coalesce(sv.value, 0) FROM products p "
                                 "JOIN units u ON u.id = p.unit_id LEFT JOIN categories c ON c.id = p.category_id "
                                 "LEFT JOIN categories pc ON pc.id = c.parent_id LEFT JOIN list_items b ON b.id = "
                                 "p.brand_id LEFT JOIN stock_values sv ON sv.product_id = p.id"));
    QMap<qint64, ProductFigures> details;
    while (q.next()) {
        ProductFigures f;
        f.productId = q.value(0).toLongLong();
        f.code = q.value(1).toString();
        f.name = q.value(2).toString();
        f.unit = q.value(3).toString();
        f.categoryId = q.value(4).toLongLong();
        f.category = q.value(5).toString().isEmpty() ? T("report.noCategory") : q.value(5).toString();
        f.brandId = q.value(6).toLongLong();
        f.brand = q.value(7).toString().isEmpty() ? T("report.noBrand") : q.value(7).toString();
        f.stock = q.value(8).toLongLong();
        f.stockValue = q.value(9).toLongLong();
        details.insert(f.productId, f);
    }
    QSet<qint64> categories;
    if (o.categoryId != 0) {
        for (qint64 c : m_lists.categoryAndChildren(o.categoryId))
            categories.insert(c);
    }
    QList<ProductFigures> list;
    for (auto it = figures.begin(); it != figures.end(); ++it) {
        ProductFigures f = details.value(it.key());
        if (id == ReportId::ByProduct && ((o.categoryId != 0 && !categories.contains(f.categoryId))
                                          || (o.brandId != 0 && f.brandId != o.brandId)))
            continue;
        f.sold = it->sold;
        f.net = it->net;
        f.cost = it->cost;
        f.returnedQuantity = it->returnedQuantity;
        f.returned = it->returned;
        list.append(f);
    }

    qint64 net = 0;
    qint64 cost = 0;
    qint64 returned = 0;
    for (const ProductFigures &f : list) {
        net += f.net;
        cost += f.cost;
        returned += f.returned;
    }
    r.chart.kind = ReportChart::Bars;
    r.chart.decimals = h.decimals;
    r.chart.seriesNames << T("report.netSales");
    QList<qint64> values;
    ReportTable t;
    if (id == ReportId::ByProduct) {
        sortBiggestFirst(&list, [](const ProductFigures &f) { return f.net; });
        t.columns << T("report.code") << T("report.product") << T("report.sold") << T("report.netSales")
                  << T("report.cost") << T("report.profit") << T("report.margin") << T("report.returned")
                  << T("report.stockNow");
        for (const ProductFigures &f : list) {
            t.addRow({textCell(f.code), textCell(f.name), quantityCell(f.sold, f.unit), moneyCell(f.net, h),
                      moneyCell(f.cost, h), moneyCell(f.profit(), h), shareCell(f.profit(), f.net),
                      quantityCell(f.returnedQuantity, f.unit), quantityCell(f.stock, f.unit)});
            if (r.chart.labels.size() < 10) {
                r.chart.labels << f.name;
                values << f.net;
            }
        }
        t.addRow({textCell(T("report.total")), blankCell(), blankCell(ReportCell::Quantity), moneyCell(net, h),
                  moneyCell(cost, h), moneyCell(net - cost, h), shareCell(net - cost, net),
                  blankCell(ReportCell::Quantity), blankCell(ReportCell::Quantity)},
                 true);
        r.chart.title = T("report.topProducts");
    } else {
        // The products' figures added up by category or brand, with the stock each holds now at cost.
        const bool byCategory = id == ReportId::ByCategory;
        struct Group
        {
            QString name;
            int products = 0;
            qint64 net = 0;
            qint64 cost = 0;
            qint64 returned = 0;
            qint64 stockValue = 0;
        };
        QMap<QString, Group> groups;
        for (const ProductFigures &f : list) {
            Group &g = groups[byCategory ? f.category : f.brand];
            g.name = byCategory ? f.category : f.brand;
            ++g.products;
            g.net += f.net;
            g.cost += f.cost;
            g.returned += f.returned;
        }
        qint64 stockValue = 0;
        for (const ProductFigures &f : details) {
            const QString name = byCategory ? f.category : f.brand;
            if (groups.contains(name))
                groups[name].stockValue += f.stockValue;
            stockValue += groups.contains(name) ? f.stockValue : 0;
        }
        QList<Group> rows = groups.values();
        sortBiggestFirst(&rows, [](const Group &g) { return g.net; });
        t.columns << (byCategory ? T("report.category") : T("report.brand")) << T("report.productsSold")
                  << T("report.netSales") << T("report.cost") << T("report.profit") << T("report.margin")
                  << T("report.returns") << T("report.stockValue");
        int products = 0;
        for (const Group &g : rows) {
            t.addRow({textCell(g.name), countCell(g.products), moneyCell(g.net, h), moneyCell(g.cost, h),
                      moneyCell(g.net - g.cost, h), shareCell(g.net - g.cost, g.net), moneyCell(g.returned, h),
                      moneyCell(g.stockValue, h)});
            products += g.products;
            if (r.chart.labels.size() < 10) {
                r.chart.labels << g.name;
                values << g.net;
            }
        }
        t.addRow({textCell(T("report.total")), countCell(products), moneyCell(net, h), moneyCell(cost, h),
                  moneyCell(net - cost, h), shareCell(net - cost, net), moneyCell(returned, h),
                  moneyCell(stockValue, h)},
                 true);
        r.chart.title = byCategory ? T("report.topCategories") : T("report.topBrands");
    }
    r.chart.series << values;
    r.tables << t;
    r.notes << T("report.byProductNote");
    return r;
}

// --- R6 By customer ----------------------------------------------------------------------------------------------

Report ReportService::byCustomer(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    struct Row
    {
        qint64 id = 0;
        QString name;
        int sales = 0;
        qint64 net = 0;
        qint64 cost = 0;
        QDate last;
        QDate first; // their first sale ever
    };
    QMap<qint64, Row> rows;
    int walkInSales = 0;
    qint64 walkInNet = 0;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT coalesce(s.customer_id, 0), count(DISTINCT s.id), sum(l.net_total), "
                                           "sum(l.cost), max(s.sale_date) FROM sale_lines l JOIN sales s ON s.id = "
                                           "l.sale_id WHERE s.status = 'posted' AND s.sale_date BETWEEN ? AND ? GROUP BY "
                                           "coalesce(s.customer_id, 0)"),
                            dates(o.period));
    while (q.next()) {
        const qint64 id = q.value(0).toLongLong();
        if (id == 0) {
            walkInSales = q.value(1).toInt();
            walkInNet = q.value(2).toLongLong();
            continue;
        }
        Row &row = rows[id];
        row.id = id;
        row.sales = q.value(1).toInt();
        row.net = q.value(2).toLongLong();
        row.cost = q.value(3).toLongLong();
        row.last = fromStoredDate(q.value(4).toString());
    }
    q = m_db.exec(QStringLiteral("SELECT coalesce(r.customer_id, 0), sum(l.value), sum(l.cost) FROM customer_return_lines "
                                 "l JOIN customer_returns r ON r.id = l.return_id WHERE r.status = 'posted' AND "
                                 "r.return_date BETWEEN ? AND ? GROUP BY coalesce(r.customer_id, 0)"),
                  dates(o.period));
    while (q.next()) {
        const qint64 id = q.value(0).toLongLong();
        if (id == 0) {
            walkInNet -= q.value(1).toLongLong();
            continue;
        }
        Row &row = rows[id];
        row.id = id;
        row.net -= q.value(1).toLongLong();
        row.cost -= q.value(2).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT c.id, c.name, c.phone, c.erased_at IS NOT NULL, (SELECT min(s.sale_date) FROM "
                                 "sales s WHERE s.customer_id = c.id AND s.status = 'posted') FROM customers c"));
    while (q.next()) {
        const qint64 id = q.value(0).toLongLong();
        if (!rows.contains(id))
            continue;
        Row &row = rows[id];
        row.name = q.value(3).toBool() ? T("report.erasedCustomer")
                   : q.value(1).toString().trimmed().isEmpty() ? q.value(2).toString()
                                                               : q.value(1).toString();
        row.first = fromStoredDate(q.value(4).toString());
    }

    int buying = 0;
    int newOnes = 0;
    qint64 customersNet = 0;
    for (const Row &row : rows) {
        customersNet += row.net;
        if (row.sales == 0)
            continue;
        ++buying;
        if (o.period.contains(row.first))
            ++newOnes;
    }
    ReportTable summary;
    summary.columns << T("report.figure") << T("report.value");
    summary.addRow({textCell(T("report.customersBuying")), countCell(buying)});
    summary.addRow({textCell(T("report.newCustomers")), countCell(newOnes)});
    summary.addRow({textCell(T("report.returningCustomers")), countCell(buying - newOnes)});
    summary.addRow({textCell(T("report.customersNet")), moneyCell(customersNet, h)});
    summary.addRow({textCell(T("report.walkInSales")), countCell(walkInSales)});
    summary.addRow({textCell(T("report.walkInNet")), moneyCell(walkInNet, h)});
    summary.addRow({textCell(T("report.customersShare")), shareCell(customersNet, customersNet + walkInNet)});
    r.tables << summary;

    QList<Row> list = rows.values();
    sortBiggestFirst(&list, [](const Row &row) { return row.net; });
    ReportTable top;
    top.title = T("report.topCustomers");
    top.columns << T("report.customer") << T("report.salesCount") << T("report.netSales") << T("report.profit")
                << T("report.lastSale") << T("report.firstSale");
    r.chart.kind = ReportChart::Bars;
    r.chart.title = T("report.topCustomersChart");
    r.chart.decimals = h.decimals;
    r.chart.seriesNames << T("report.netSales");
    QList<qint64> values;
    for (int i = 0; i < list.size() && i < 50; ++i) {
        const Row &row = list.at(i);
        top.addRow({textCell(row.name), countCell(row.sales), moneyCell(row.net, h), moneyCell(row.net - row.cost, h),
                    dateCell(row.last), dateCell(row.first)});
        if (i < 10) {
            r.chart.labels << row.name;
            values << row.net;
        }
    }
    r.chart.series << values;
    r.tables << top;
    return r;
}

// --- R7 By clerk -------------------------------------------------------------------------------------------------

Report ReportService::byClerk(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    struct Row
    {
        QString name;
        int sales = 0;
        qint64 net = 0;
        qint64 discounts = 0;
        int voids = 0;
        qint64 voidValue = 0;
        int returns = 0;
        qint64 returned = 0;
    };
    QMap<qint64, Row> rows;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT coalesce(s.created_by, 0), count(DISTINCT s.id), sum(l.net_total), "
                                           "sum(l.line_discount + l.sale_discount_share) FROM sale_lines l JOIN sales s "
                                           "ON s.id = l.sale_id WHERE s.status = 'posted' AND s.sale_date BETWEEN ? AND ? "
                                           "GROUP BY coalesce(s.created_by, 0)"),
                            dates(o.period));
    while (q.next()) {
        Row &row = rows[q.value(0).toLongLong()];
        row.sales = q.value(1).toInt();
        row.net = q.value(2).toLongLong();
        row.discounts = q.value(3).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT coalesce(created_by, 0), count(*), sum(total) FROM sales WHERE status = 'voided' "
                                 "AND sale_date BETWEEN ? AND ? GROUP BY coalesce(created_by, 0)"),
                  dates(o.period));
    while (q.next()) {
        Row &row = rows[q.value(0).toLongLong()];
        row.voids = q.value(1).toInt();
        row.voidValue = q.value(2).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT coalesce(created_by, 0), count(*), sum(value) FROM customer_returns WHERE "
                                 "status = 'posted' AND return_date BETWEEN ? AND ? GROUP BY coalesce(created_by, 0)"),
                  dates(o.period));
    while (q.next()) {
        Row &row = rows[q.value(0).toLongLong()];
        row.returns = q.value(1).toInt();
        row.returned = q.value(2).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT id, username FROM users"));
    while (q.next()) {
        if (rows.contains(q.value(0).toLongLong()))
            rows[q.value(0).toLongLong()].name = q.value(1).toString();
    }
    ReportTable t;
    t.columns << T("report.clerk") << T("report.salesCount") << T("report.netGoods") << T("report.discounts")
              << T("report.voids") << T("report.voidValue") << T("report.returnCount") << T("report.returns");
    QList<Row> list = rows.values();
    sortBiggestFirst(&list, [](const Row &row) { return row.net; });
    Row total;
    r.chart.kind = ReportChart::Bars;
    r.chart.title = T("report.salesByClerk");
    r.chart.decimals = h.decimals;
    r.chart.seriesNames << T("report.netGoods");
    QList<qint64> values;
    for (const Row &row : list) {
        const QString name = row.name.isEmpty() ? T("report.unknownUser") : row.name;
        t.addRow({textCell(name), countCell(row.sales), moneyCell(row.net, h), moneyCell(row.discounts, h),
                  countCell(row.voids), moneyCell(row.voidValue, h), countCell(row.returns), moneyCell(row.returned, h)});
        total.sales += row.sales;
        total.net += row.net;
        total.discounts += row.discounts;
        total.voids += row.voids;
        total.voidValue += row.voidValue;
        total.returns += row.returns;
        total.returned += row.returned;
        r.chart.labels << name;
        values << row.net;
    }
    t.addRow({textCell(T("report.total")), countCell(total.sales), moneyCell(total.net, h),
              moneyCell(total.discounts, h), countCell(total.voids), moneyCell(total.voidValue, h),
              countCell(total.returns), moneyCell(total.returned, h)},
             true);
    r.chart.series << values;
    r.tables << t;
    r.notes << T("report.byClerkNote");
    return r;
}

// --- Sales by hour and weekday -----------------------------------------------------------------------------------

Report ReportService::hoursAndDays(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    int hourSales[24] = {};
    qint64 hourNet[24] = {};
    int daySales[7] = {};
    qint64 dayNet[7] = {};
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT s.sale_date, s.created_at, (SELECT coalesce(sum(l.net_total), 0) FROM "
                                           "sale_lines l WHERE l.sale_id = s.id) FROM sales s WHERE s.status = 'posted' "
                                           "AND s.sale_date BETWEEN ? AND ?"),
                            dates(o.period));
    while (q.next()) {
        const int hour = fromStoredTime(q.value(1).toString()).toLocalTime().time().hour();
        const int day = fromStoredDate(q.value(0).toString()).dayOfWeek() - 1;
        const qint64 net = q.value(2).toLongLong();
        if (hour >= 0 && hour < 24) {
            ++hourSales[hour];
            hourNet[hour] += net;
        }
        if (day >= 0 && day < 7) {
            ++daySales[day];
            dayNet[day] += net;
        }
    }
    int firstHour = 24;
    int lastHour = -1;
    for (int i = 0; i < 24; ++i) {
        if (hourSales[i] > 0) {
            firstHour = qMin(firstHour, i);
            lastHour = qMax(lastHour, i);
        }
    }
    ReportTable hours;
    hours.title = T("report.byHour");
    hours.columns << T("report.hour") << T("report.salesCount") << T("report.netGoods") << T("report.averageSale");
    r.chart.kind = ReportChart::Bars;
    r.chart.title = T("report.byHour");
    r.chart.decimals = h.decimals;
    r.chart.seriesNames << T("report.netGoods");
    QList<qint64> values;
    for (int i = firstHour; i <= lastHour; ++i) {
        const QString label = T("report.hourRange").arg(i, 2, 10, QLatin1Char('0')).arg(i + 1, 2, 10, QLatin1Char('0'));
        hours.addRow({textCell(label), countCell(hourSales[i]), moneyCell(hourNet[i], h),
                      hourSales[i] > 0 ? moneyCell(roundDiv(hourNet[i], hourSales[i]), h) : blankCell(ReportCell::Money)});
        r.chart.labels << QString::number(i);
        values << hourNet[i];
    }
    r.chart.series << values;
    r.tables << hours;

    // How many of each weekday the period has, for the average day.
    int dayCount[7] = {};
    for (QDate d = o.period.from; d <= o.period.to; d = d.addDays(1))
        ++dayCount[d.dayOfWeek() - 1];
    ReportTable days;
    days.title = T("report.byWeekday");
    days.columns << T("report.weekday") << T("report.salesCount") << T("report.netGoods") << T("report.averageSale")
                 << T("report.averageDay");
    for (int i = 0; i < 7; ++i) {
        days.addRow({textCell(T(kWeekdayKeys[i])), countCell(daySales[i]), moneyCell(dayNet[i], h),
                     daySales[i] > 0 ? moneyCell(roundDiv(dayNet[i], daySales[i]), h) : blankCell(ReportCell::Money),
                     dayCount[i] > 0 ? moneyCell(roundDiv(dayNet[i], dayCount[i]), h) : blankCell(ReportCell::Money)});
    }
    r.tables << days;
    r.notes << T("report.hoursNote");
    return r;
}

// --- Couriers (10.1) ---------------------------------------------------------------------------------------------

Report ReportService::couriers(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    struct Row
    {
        QString name;
        int deliveries = 0;
        int delivered = 0;
        int failed = 0;
        qint64 fees = 0;
        qint64 collected = 0;
        qint64 days = 0;
        qint64 feesKept = 0;
        qint64 feesPaid = 0;
        qint64 feesOwed = 0;
        qint64 held = 0;
    };
    QMap<qint64, Row> rows;
    QSqlQuery q = m_db.exec(
        QStringLiteral("SELECT coalesce(d.courier_id, 0), "
                       "sum(CASE WHEN s.sale_date BETWEEN ? AND ? THEN 1 ELSE 0 END), "
                       "sum(CASE WHEN d.status = 'delivered' AND d.finished_date BETWEEN ? AND ? THEN 1 ELSE 0 END), "
                       "sum(CASE WHEN d.status = 'failed' AND d.finished_date BETWEEN ? AND ? THEN 1 ELSE 0 END), "
                       "sum(CASE WHEN d.status IN ('delivered', 'failed') AND d.finished_date BETWEEN ? AND ? THEN d.courier_fee ELSE 0 END), "
                       "sum(CASE WHEN d.status = 'delivered' AND d.finished_date BETWEEN ? AND ? THEN d.collected ELSE 0 END), "
                       "sum(CASE WHEN d.status = 'delivered' AND d.finished_date BETWEEN ? AND ? THEN "
                       "CAST(julianday(d.finished_date) - julianday(s.sale_date) AS INTEGER) ELSE 0 END) "
                       "FROM deliveries d JOIN sales s ON s.id = d.sale_id GROUP BY coalesce(d.courier_id, 0)"),
        datesTimes(o.period, 6));
    while (q.next()) {
        Row &row = rows[q.value(0).toLongLong()];
        row.deliveries = q.value(1).toInt();
        row.delivered = q.value(2).toInt();
        row.failed = q.value(3).toInt();
        row.fees = q.value(4).toLongLong();
        row.collected = q.value(5).toLongLong();
        row.days = q.value(6).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT courier_id, sum(fee_taken) FROM handovers WHERE status = 'posted' AND "
                                 "handover_date BETWEEN ? AND ? GROUP BY courier_id"),
                  dates(o.period));
    while (q.next())
        rows[q.value(0).toLongLong()].feesKept = q.value(1).toLongLong();
    q = m_db.exec(QStringLiteral("SELECT courier_id, sum(amount) FROM courier_payments WHERE status = 'posted' AND "
                                 "payment_date BETWEEN ? AND ? GROUP BY courier_id"),
                  dates(o.period));
    while (q.next())
        rows[q.value(0).toLongLong()].feesPaid = q.value(1).toLongLong();
    for (const CourierCash &c : m_deliveries.cashHeld())
        rows[c.courierId].held = c.held;
    for (const Courier &c : m_deliveries.couriers()) {
        if (c.feesOwed != 0)
            rows[c.id].feesOwed = c.feesOwed;
        if (rows.contains(c.id))
            rows[c.id].name = c.name;
    }
    ReportTable t;
    t.columns << T("report.courier") << T("report.deliveries") << T("report.delivered") << T("report.failed")
              << T("report.courierFeesOwed") << T("report.feesKept") << T("report.paidOut") << T("report.owedNow")
              << T("report.collected") << T("report.heldNow")
              << T("report.daysToDeliver");
    Row total;
    for (auto it = rows.begin(); it != rows.end(); ++it) {
        const Row &row = it.value();
        if (row.deliveries == 0 && row.delivered == 0 && row.failed == 0 && row.held == 0 && row.feesKept == 0
            && row.feesPaid == 0 && row.feesOwed == 0)
            continue;
        t.addRow({textCell(it.key() == 0 ? T("report.noCourier") : row.name), countCell(row.deliveries),
                  countCell(row.delivered), countCell(row.failed), moneyCell(row.fees, h), moneyCell(row.feesKept, h),
                  moneyCell(row.feesPaid, h), moneyCell(row.feesOwed, h),
                  moneyCell(row.collected, h), moneyCell(row.held, h),
                  row.delivered > 0 ? daysCell(mulDiv(row.days, 1000, row.delivered)) : blankCell(ReportCell::Days)});
        total.deliveries += row.deliveries;
        total.delivered += row.delivered;
        total.failed += row.failed;
        total.fees += row.fees;
        total.feesKept += row.feesKept;
        total.feesPaid += row.feesPaid;
        total.feesOwed += row.feesOwed;
        total.collected += row.collected;
        total.held += row.held;
        total.days += row.days;
    }
    t.addRow({textCell(T("report.total")), countCell(total.deliveries), countCell(total.delivered),
              countCell(total.failed), moneyCell(total.fees, h), moneyCell(total.feesKept, h),
              moneyCell(total.feesPaid, h), moneyCell(total.feesOwed, h),
              moneyCell(total.collected, h), moneyCell(total.held, h),
              total.delivered > 0 ? daysCell(mulDiv(total.days, 1000, total.delivered)) : blankCell(ReportCell::Days)},
             true);
    r.tables << t;
    r.notes << T("report.couriersNote");
    return r;
}

// --- Consignors (10.2) -------------------------------------------------------------------------------------------

Report ReportService::consignors(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    struct Row
    {
        QString name;
        qint64 sold = 0;
        qint64 share = 0;
        qint64 paid = 0;
        qint64 owed = 0;
        int products = 0;
        qint64 stockAtPrice = 0;
    };
    QMap<qint64, Row> rows;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT l.consignor_id, sum(l.net_total), sum(l.cost) FROM sale_lines l JOIN "
                                           "sales s ON s.id = l.sale_id WHERE s.status = 'posted' AND s.sale_date BETWEEN "
                                           "? AND ? AND l.consignor_id IS NOT NULL GROUP BY l.consignor_id"),
                            dates(o.period));
    while (q.next()) {
        Row &row = rows[q.value(0).toLongLong()];
        row.sold += q.value(1).toLongLong();
        row.share += q.value(2).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT sl.consignor_id, sum(rl.value), sum(rl.cost) FROM customer_return_lines rl JOIN "
                                 "customer_returns r ON r.id = rl.return_id JOIN sale_lines sl ON sl.id = rl.sale_line_id "
                                 "WHERE r.status = 'posted' AND r.return_date BETWEEN ? AND ? AND sl.consignor_id IS NOT "
                                 "NULL GROUP BY sl.consignor_id"),
                  dates(o.period));
    while (q.next()) {
        Row &row = rows[q.value(0).toLongLong()];
        row.sold -= q.value(1).toLongLong();
        row.share -= q.value(2).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT consignor_id, sum(amount) FROM consignor_payouts WHERE status = 'posted' AND "
                                 "payout_date BETWEEN ? AND ? GROUP BY consignor_id"),
                  dates(o.period));
    while (q.next())
        rows[q.value(0).toLongLong()].paid = q.value(1).toLongLong();
    for (const ConsignorOwed &owed : m_consignment.owedToAll())
        rows[owed.consignorId].owed = owed.owed;
    q = m_db.exec(QStringLiteral("SELECT p.consignor_id, sv.quantity, p.selling_price FROM products p JOIN stock_values sv "
                                 "ON sv.product_id = p.id WHERE p.consignor_id IS NOT NULL AND sv.quantity > 0"));
    while (q.next()) {
        Row &row = rows[q.value(0).toLongLong()];
        ++row.products;
        row.stockAtPrice += mulDiv(q.value(1).toLongLong(), q.value(2).toLongLong(), kQuantityOne);
    }
    q = m_db.exec(QStringLiteral("SELECT id, name FROM suppliers"));
    while (q.next()) {
        if (rows.contains(q.value(0).toLongLong()))
            rows[q.value(0).toLongLong()].name = q.value(1).toString();
    }
    ReportTable t;
    t.columns << T("report.consignor") << T("report.sold") << T("report.theirShare") << T("report.shopShare")
              << T("report.paidOut") << T("report.owedNow") << T("report.productsInStock") << T("report.stockAtPrice");
    Row total;
    for (const Row &row : rows) {
        t.addRow({textCell(row.name), moneyCell(row.sold, h), moneyCell(row.share, h), moneyCell(row.sold - row.share, h),
                  moneyCell(row.paid, h), moneyCell(row.owed, h), countCell(row.products), moneyCell(row.stockAtPrice, h)});
        total.sold += row.sold;
        total.share += row.share;
        total.paid += row.paid;
        total.owed += row.owed;
        total.products += row.products;
        total.stockAtPrice += row.stockAtPrice;
    }
    t.addRow({textCell(T("report.total")), moneyCell(total.sold, h), moneyCell(total.share, h),
              moneyCell(total.sold - total.share, h), moneyCell(total.paid, h), moneyCell(total.owed, h),
              countCell(total.products), moneyCell(total.stockAtPrice, h)},
             true);
    r.tables << t;
    return r;
}

// --- R8 By e-shop (10.3) -----------------------------------------------------------------------------------------

Report ReportService::eshopsReport(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    struct Row
    {
        QString name;
        int orders = 0;
        qint64 sales = 0;
        qint64 commission = 0;
        qint64 paid = 0;
        qint64 owed = 0;
    };
    QMap<qint64, Row> rows;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT s.eshop_id, count(*), sum(s.eshop_order_fee + "
                                           "s.eshop_delivery_commission), sum((SELECT coalesce(sum(l.net_total), 0) FROM "
                                           "sale_lines l WHERE l.sale_id = s.id)), sum((SELECT coalesce(sum(l.commission), "
                                           "0) FROM sale_lines l WHERE l.sale_id = s.id)) FROM sales s WHERE s.status = "
                                           "'posted' AND s.sale_date BETWEEN ? AND ? AND s.eshop_id IS NOT NULL GROUP BY "
                                           "s.eshop_id"),
                            dates(o.period));
    while (q.next()) {
        Row &row = rows[q.value(0).toLongLong()];
        row.orders = q.value(1).toInt();
        row.commission += q.value(2).toLongLong() + q.value(4).toLongLong();
        row.sales += q.value(3).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT s.eshop_id, sum(l.value) FROM customer_return_lines l JOIN customer_returns r ON "
                                 "r.id = l.return_id JOIN sales s ON s.id = r.sale_id WHERE r.status = 'posted' AND "
                                 "r.return_date BETWEEN ? AND ? AND s.eshop_id IS NOT NULL GROUP BY s.eshop_id"),
                  dates(o.period));
    while (q.next())
        rows[q.value(0).toLongLong()].sales -= q.value(1).toLongLong();
    q = m_db.exec(QStringLiteral("SELECT e.eshop_id, sum(e.amount) FROM eshop_entries e JOIN customer_returns r ON "
                                 "e.document_type = 'customer_returns' AND e.document_id = r.id WHERE e.kind = 'return' "
                                 "AND r.status = 'posted' AND r.return_date BETWEEN ? AND ? GROUP BY e.eshop_id"),
                  dates(o.period));
    while (q.next())
        rows[q.value(0).toLongLong()].commission += q.value(1).toLongLong();
    q = m_db.exec(QStringLiteral("SELECT eshop_id, sum(home_amount), sum(difference) FROM eshop_payments WHERE status = "
                                 "'posted' AND payment_date BETWEEN ? AND ? GROUP BY eshop_id"),
                  dates(o.period));
    while (q.next()) {
        Row &row = rows[q.value(0).toLongLong()];
        row.paid = q.value(1).toLongLong();
        row.commission -= q.value(2).toLongLong();
    }
    q = m_db.exec(QStringLiteral("SELECT e.id, e.name, coalesce((SELECT sum(x.amount) FROM eshop_entries x WHERE "
                                 "x.eshop_id = e.id), 0) FROM eshops e ORDER BY e.name"));
    ReportTable t;
    t.columns << T("report.eshop") << T("report.orders") << T("report.netSales") << T("report.commission")
              << T("report.commissionShare") << T("report.paid") << T("report.owedNow");
    Row total;
    while (q.next()) {
        Row row = rows.value(q.value(0).toLongLong());
        row.owed = q.value(2).toLongLong();
        if (row.orders == 0 && row.sales == 0 && row.commission == 0 && row.paid == 0 && row.owed == 0)
            continue;
        t.addRow({textCell(q.value(1).toString()), countCell(row.orders), moneyCell(row.sales, h),
                  moneyCell(row.commission, h), shareCell(row.commission, row.sales), moneyCell(row.paid, h),
                  moneyCell(row.owed, h)});
        total.orders += row.orders;
        total.sales += row.sales;
        total.commission += row.commission;
        total.paid += row.paid;
        total.owed += row.owed;
    }
    t.addRow({textCell(T("report.total")), countCell(total.orders), moneyCell(total.sales, h),
              moneyCell(total.commission, h), shareCell(total.commission, total.sales), moneyCell(total.paid, h),
              moneyCell(total.owed, h)},
             true);
    r.tables << t;
    return r;
}

} // namespace sm

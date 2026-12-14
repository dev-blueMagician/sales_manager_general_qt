// Reports (build step 8): periods and groups, the figures of the sales, profit, stock, takings and receivables
// reports against a day of known trading, statements, the purchase order, the dashboard, CSV rows, and every report
// built with every grouping. Every scenario that moves stock or money ends by checking the invariants.

#include "error.h"
#include "testsupport.h"
#include "texts.h"

#include <QtTest>

using namespace sm;

namespace {

const qint64 kOne = 1000;
const QDate kDay(2026, 3, 10); // a Tuesday

qint64 addProduct(test::Env &env, const QString &name, qint64 price, qint64 units, qint64 unitCost)
{
    Services &s = env.services();
    Product p;
    p.code = s.products.nextCode();
    p.name = name;
    p.unitId = s.lists.units().first().id;
    p.sellingPrice = price;
    p.costPrice = unitCost;
    const qint64 id = s.products.save(p);
    if (units > 0)
        s.stock.addOpeningStock(id, s.lists.shopLocation(), units * kOne, unitCost, env.clock.today());
    return id;
}

qint64 addCustomer(test::Env &env, const QString &name)
{
    Customer c;
    c.name = name;
    return env.services().customers.save(c);
}

qint64 addSupplier(test::Env &env, const QString &name, bool consigns = false)
{
    Supplier s;
    s.name = name;
    s.currency = QStringLiteral("USD");
    s.paymentTerms = 30;
    s.consigns = consigns;
    return env.services().suppliers.save(s);
}

qint64 methodOf(test::Env &env, MethodType type)
{
    for (const PaymentMethod &m : env.services().money.methods(true)) {
        if (m.type == type)
            return m.id;
    }
    return 0;
}

SaleLineInput line(qint64 product, qint64 units)
{
    SaleLineInput l;
    l.productId = product;
    l.quantity = units * kOne;
    return l;
}

SaleInput saleOf(const QList<SaleLineInput> &lines, qint64 method, qint64 amount, qint64 customer = 0)
{
    SaleInput s;
    s.lines = lines;
    if (method != 0) {
        SalePaymentInput p;
        p.methodId = method;
        p.amount = amount;
        s.payments << p;
    }
    s.customerId = customer;
    return s;
}

GoodsLineInput units(qint64 product, qint64 quantity, qint64 unitPrice)
{
    GoodsLineInput l;
    l.productId = product;
    l.packSize = kOne;
    l.packs = quantity * kOne;
    l.packPrice = unitPrice;
    return l;
}

ReportPeriod periodOf(const QDate &from, const QDate &to)
{
    ReportPeriod p;
    p.from = from;
    p.to = to;
    return p;
}

// The row of a table whose first cell reads `label` (or its index), or an empty row (-1).
int rowIndex(const ReportTable &table, const QString &label)
{
    for (int i = 0; i < table.rows.size(); ++i) {
        if (!table.rows.at(i).isEmpty() && table.rows.at(i).first().text == label)
            return i;
    }
    return -1;
}

QList<ReportCell> rowOf(const ReportTable &table, const QString &label)
{
    const int i = rowIndex(table, label);
    return i >= 0 ? table.rows.at(i) : QList<ReportCell>();
}

const qint64 kMissing = -999999999;

qint64 valueOf(const ReportTable &table, const QString &label, int column = 1)
{
    const QList<ReportCell> row = rowOf(table, label);
    return column < row.size() ? row.at(column).value : kMissing;
}

// A day of trading on kDay, after opening stock on the 1st:
// - 10 hammers at 6.00 (selling 10.00) and 20 tubes of glue at 1.00 (selling 3.00)
// - two hammers sold for cash, one of them brought back and refunded
// - three tubes of glue sold with 1.00 off the line
// - a hammer sold and voided
// - a 5.00 expense from the drawer, and a tube of glue written off.
struct TradingDay
{
    qint64 hammer = 0;
    qint64 glue = 0;
};

TradingDay tradeOneDay(test::Env &env)
{
    Services &s = env.services();
    TradingDay d;
    env.clock.setLocal(QDate(2026, 3, 1));
    d.hammer = addProduct(env, QStringLiteral("Hammer"), 1000, 10, 600);
    d.glue = addProduct(env, QStringLiteral("Glue"), 300, 20, 100);
    env.clock.setLocal(kDay);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 first = s.sales.post(saleOf({line(d.hammer, 2)}, cash, 2000));
    SaleLineInput glue = line(d.glue, 3);
    glue.discount = 100;
    s.sales.post(saleOf({glue}, cash, 800));
    const qint64 voided = s.sales.post(saleOf({line(d.hammer, 1)}, cash, 1000));
    s.sales.voidSale(voided, QStringLiteral("Rang up twice"));
    ReturnInput back;
    back.saleId = first;
    ReturnLineInput l;
    l.saleLineId = s.sales.saleForReturn(first).lines.first().id;
    l.quantity = kOne;
    back.lines << l;
    back.reasonId = s.lists.items(ListKind::ReturnReason).first().id;
    s.returns.post(back);
    ExpenseInput e;
    e.date = kDay;
    e.categoryId = s.lists.items(ListKind::ExpenseCategory).first().id;
    e.description = QStringLiteral("Tea");
    e.accountId = s.money.cashDrawer(QStringLiteral("USD"));
    e.amount = 500;
    s.expenses.record(e);
    s.stock.writeOff(d.glue, s.lists.shopLocation(), kOne, s.lists.items(ListKind::WriteOffReason).first().id, kDay);
    return d;
}

} // namespace

class TstReports : public QObject
{
    Q_OBJECT

private slots:
    void periodsAndGroups();
    void cellsAndCsv();
    void salesAndProfit();
    void stockReports();
    void takingsAndDashboard();
    void receivablesAndStatement();
    void purchaseOrderDocument();
    void everyReportBuilds();
    void adminsOnly();
};

void TstReports::periodsAndGroups()
{
    // Presets from a Wednesday in the middle of a quarter.
    const QDate today(2026, 5, 13);
    ReportPeriod p = presetPeriod(PeriodPreset::ThisWeek, today);
    QCOMPARE(p.from, QDate(2026, 5, 11));
    QCOMPARE(p.to, QDate(2026, 5, 17));
    p = presetPeriod(PeriodPreset::ThisMonth, today);
    QCOMPARE(p.from, QDate(2026, 5, 1));
    QCOMPARE(p.to, QDate(2026, 5, 31));
    p = presetPeriod(PeriodPreset::LastMonth, today);
    QCOMPARE(p.from, QDate(2026, 4, 1));
    QCOMPARE(p.to, QDate(2026, 4, 30));
    p = presetPeriod(PeriodPreset::ThisQuarter, today);
    QCOMPARE(p.from, QDate(2026, 4, 1));
    QCOMPARE(p.to, QDate(2026, 6, 30));
    p = presetPeriod(PeriodPreset::ThisYear, today);
    QCOMPARE(p.from, QDate(2026, 1, 1));
    QCOMPARE(p.to, QDate(2026, 12, 31));
    QCOMPARE(presetPeriod(PeriodPreset::Today, today).days(), qint64(1));

    // The period before: whole months go back by months, anything else by its number of days.
    p = previousPeriod(periodOf(QDate(2026, 3, 1), QDate(2026, 3, 31)));
    QCOMPARE(p.from, QDate(2026, 2, 1));
    QCOMPARE(p.to, QDate(2026, 2, 28));
    p = previousPeriod(periodOf(QDate(2026, 4, 1), QDate(2026, 6, 30)));
    QCOMPARE(p.from, QDate(2026, 1, 1));
    QCOMPARE(p.to, QDate(2026, 3, 31));
    p = previousPeriod(periodOf(QDate(2026, 3, 10), QDate(2026, 3, 16)));
    QCOMPARE(p.from, QDate(2026, 3, 3));
    QCOMPARE(p.to, QDate(2026, 3, 9));
    p = sameLastYear(periodOf(QDate(2028, 2, 1), QDate(2028, 2, 29)));
    QCOMPARE(p.from, QDate(2027, 2, 1));
    QCOMPARE(p.to, QDate(2027, 2, 28));
    QVERIFY(!comparedPeriod(periodOf(kDay, kDay), Compare::None).isValid());

    // Groups cover the period exactly, the first and last cut to it.
    QList<ReportPeriod> groups = groupPeriods(periodOf(QDate(2026, 3, 10), QDate(2026, 3, 25)), Grouping::Week);
    QCOMPARE(groups.size(), 3);
    QCOMPARE(groups.first().from, QDate(2026, 3, 10));
    QCOMPARE(groups.first().to, QDate(2026, 3, 15));
    QCOMPARE(groups.at(1).from, QDate(2026, 3, 16));
    QCOMPARE(groups.last().to, QDate(2026, 3, 25));
    groups = groupPeriods(periodOf(QDate(2026, 2, 15), QDate(2026, 8, 3)), Grouping::Quarter);
    QCOMPARE(groups.size(), 3);
    QCOMPARE(groups.at(1).from, QDate(2026, 4, 1));
    QCOMPARE(groups.at(1).to, QDate(2026, 6, 30));
    QCOMPARE(groupPeriods(periodOf(QDate(2026, 1, 1), QDate(2026, 12, 31)), Grouping::Day).size(), 365);
    QCOMPARE(groupPeriods(periodOf(QDate(2025, 6, 1), QDate(2026, 5, 31)), Grouping::Year).size(), 2);
    QCOMPARE(groupLabel(QDate(2026, 4, 1), Grouping::Month), QStringLiteral("2026-04"));
    QCOMPARE(groupLabel(QDate(2026, 4, 1), Grouping::Year), QStringLiteral("2026"));
    QVERIFY(groupLabel(QDate(2026, 4, 1), Grouping::Quarter).contains(QLatin1Char('2')));
    QCOMPARE(groupStart(QDate(2026, 3, 15), Grouping::Week), QDate(2026, 3, 9));
    QCOMPARE(periodText(periodOf(kDay, kDay)), QStringLiteral("2026-03-10"));
}

void TstReports::cellsAndCsv()
{
    Currency usd;
    usd.code = QStringLiteral("USD");
    usd.decimals = 2;
    Currency eur;
    eur.code = QStringLiteral("EUR");
    eur.decimals = 2;
    QCOMPARE(cellCsv(moneyCell(-123456, usd)), QStringLiteral("-1234.56"));
    QCOMPARE(cellCsv(moneyCell(5, usd)), QStringLiteral("0.05"));
    QCOMPARE(cellText(moneyCell(150, eur, false)), formatAmount(150, 2) + QStringLiteral(" EUR"));
    QCOMPARE(cellCsv(quantityCell(2500, QStringLiteral("kg"))), QStringLiteral("2.5"));
    QCOMPARE(cellCsv(quantityCell(3000)), QStringLiteral("3"));
    QCOMPARE(cellCsv(percentCell(1234)), QStringLiteral("12.3"));
    QCOMPARE(cellCsv(countCell(7)), QStringLiteral("7"));
    QCOMPARE(cellCsv(blankCell(ReportCell::Money)), QString());
    QVERIFY(blankCell(ReportCell::Money).isNumber());
    QVERIFY(!textCell(QStringLiteral("x")).isNumber());
    // Shares and changes are blank when there is nothing to compare with.
    QCOMPARE(shareCell(1, 4).value, qint64(2500));
    QVERIFY(shareCell(1, 0).blank);
    QCOMPARE(changeCell(150, 100).value, qint64(5000));
    QCOMPARE(changeCell(50, -100).value, qint64(15000));
    QVERIFY(changeCell(5, 0).blank);

    Report r;
    r.title = QStringLiteral("Title");
    r.subtitle = QStringLiteral("Period");
    r.header << QStringLiteral("Line");
    ReportTable t;
    t.title = QStringLiteral("Table");
    t.columns << QStringLiteral("A") << QStringLiteral("B");
    t.addRow({textCell(QStringLiteral("x")), moneyCell(100, usd)});
    t.addRow({textCell(QStringLiteral("Total")), moneyCell(100, usd)}, true);
    r.tables << t;
    r.notes << QStringLiteral("Note");
    QVERIFY(t.isTotal(1));
    QVERIFY(!t.isTotal(0));
    QVERIFY(t.isNumberColumn(1));
    QVERIFY(!t.isNumberColumn(0));
    const QList<QStringList> rows = reportCsvRows(r);
    QCOMPARE(rows.size(), 10);
    QCOMPARE(rows.at(0), QStringList{QStringLiteral("Title")});
    QCOMPARE(rows.at(1), QStringList{QStringLiteral("Period")});
    QCOMPARE(rows.at(2), QStringList{QStringLiteral("Line")});
    QVERIFY(rows.at(3).isEmpty());
    QCOMPARE(rows.at(4), QStringList{QStringLiteral("Table")});
    QCOMPARE(rows.at(5), (QStringList{QStringLiteral("A"), QStringLiteral("B")}));
    QCOMPARE(rows.at(6), (QStringList{QStringLiteral("x"), QStringLiteral("1.00")}));
    QCOMPARE(rows.at(9), QStringList{QStringLiteral("Note")});
}

void TstReports::salesAndProfit()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const TradingDay d = tradeOneDay(env);
    QVERIFY(test::invariantProblems(env.db).isEmpty());

    // Profit: 29.00 sold, 1.00 off, 10.00 back: 18.00 net; the goods cost 12.00 + 3.00 - 6.00 back; 5.00 of
    // expenses and a 1.00 tube written off. The voided sale counts nowhere.
    const ReportService::Profit p = s.reports.profit(periodOf(kDay, kDay));
    QCOMPARE(p.grossSales, qint64(2900));
    QCOMPARE(p.discounts, qint64(100));
    QCOMPARE(p.returns, qint64(1000));
    QCOMPARE(p.netSales, qint64(1800));
    QCOMPARE(p.costOfGoods, qint64(900));
    QCOMPARE(p.consignorsShare, qint64(0));
    QCOMPARE(p.cardFees, qint64(0));
    QCOMPARE(p.grossProfit, qint64(900));
    QCOMPARE(p.expenses, qint64(500));
    QCOMPARE(p.writeOffs, qint64(100));
    QCOMPARE(p.damagedWrittenOff, qint64(0));
    QCOMPARE(p.netProfit, qint64(300));
    // Nothing the day before.
    QCOMPARE(s.reports.profit(periodOf(kDay.addDays(-1), kDay.addDays(-1))).netProfit, qint64(0));

    ReportOptions o;
    o.period = periodOf(kDay, kDay);
    Report r = s.reports.build(ReportId::Profit, o);
    QCOMPARE(valueOf(r.tables.first(), T("report.netSales")), qint64(1800));
    QCOMPARE(valueOf(r.tables.first(), T("report.costOfGoods")), qint64(-900));
    QCOMPARE(valueOf(r.tables.first(), T("report.grossMargin")), qint64(5000));
    QCOMPARE(valueOf(r.tables.first(), T("report.writeOffs")), qint64(-100));
    QCOMPARE(valueOf(r.tables.first(), T("report.netProfit")), qint64(300));
    QVERIFY(rowOf(r.tables.first(), T("report.cardFees")).isEmpty()); // lines that are nothing are left out
    QCOMPARE(r.chart.kind, ReportChart::Lines);
    QCOMPARE(r.chart.series.size(), 3);

    // R1, compared with the day before.
    o.compare = Compare::PreviousPeriod;
    r = s.reports.build(ReportId::SalesSummary, o);
    const ReportTable &summary = r.tables.first();
    QCOMPARE(summary.columns.size(), 4);
    QCOMPARE(valueOf(summary, T("report.salesCount")), qint64(2));
    QCOMPARE(valueOf(summary, T("report.itemsSold")), qint64(5 * kOne));
    QCOMPARE(valueOf(summary, T("report.grossSales")), qint64(2900));
    QCOMPARE(valueOf(summary, T("report.discounts")), qint64(-100));
    QCOMPARE(valueOf(summary, T("report.returns")), qint64(-1000));
    QCOMPARE(valueOf(summary, T("report.netSales")), qint64(1800));
    QCOMPARE(valueOf(summary, T("report.averageSale")), qint64(1400));
    QCOMPARE(valueOf(summary, T("report.returnCount")), qint64(1));
    QCOMPARE(valueOf(summary, T("report.voids")), qint64(1));
    QCOMPARE(valueOf(summary, T("report.voidValue")), qint64(1000));
    QCOMPARE(valueOf(summary, T("report.netSales"), 2), qint64(0));
    QVERIFY(rowOf(summary, T("report.netSales")).at(3).blank); // no change from nothing
    QVERIFY(summary.isTotal(rowIndex(summary, T("report.netSales"))));
    QCOMPARE(r.tables.at(1).rows.size(), 2); // the day and the total
    QCOMPARE(r.chart.labels.size(), 1);
    QCOMPARE(r.chart.series.size(), 2);
    QCOMPARE(r.chart.series.first().first(), qint64(1800));
    // A month in weeks: one row a week, the total the same.
    o.period = presetPeriod(PeriodPreset::ThisMonth, kDay);
    o.grouping = Grouping::Week;
    o.compare = Compare::None;
    r = s.reports.build(ReportId::SalesSummary, o);
    QCOMPARE(r.tables.first().columns.size(), 2);
    QCOMPARE(r.tables.at(1).rows.size(), 6 + 1);
    QCOMPARE(valueOf(r.tables.at(1), T("report.total"), 5), qint64(1800));

    // R3: the hammer made 10.00 on 6.00 of cost, the glue 8.00 on 3.00.
    o.period = periodOf(kDay, kDay);
    r = s.reports.build(ReportId::ByProduct, o);
    const ReportTable &products = r.tables.first();
    QCOMPARE(products.rows.size(), 3);
    QCOMPARE(products.rows.at(0).at(1).text, QStringLiteral("Hammer"));
    QCOMPARE(products.rows.at(0).at(2).value, 2 * kOne);
    QCOMPARE(products.rows.at(0).at(3).value, qint64(1000));
    QCOMPARE(products.rows.at(0).at(4).value, qint64(600));
    QCOMPARE(products.rows.at(0).at(5).value, qint64(400));
    QCOMPARE(products.rows.at(0).at(7).value, kOne);
    QCOMPARE(products.rows.at(0).at(8).value, 9 * kOne);
    QCOMPARE(products.rows.at(1).at(1).text, QStringLiteral("Glue"));
    QCOMPARE(products.rows.at(1).at(3).value, qint64(800));
    QCOMPARE(products.rows.at(1).at(4).value, qint64(300));
    QVERIFY(products.isTotal(2));
    QCOMPARE(products.rows.at(2).at(3).value, qint64(1800));
    QCOMPARE(products.rows.at(2).at(4).value, qint64(900));
    QCOMPARE(r.chart.labels, (QStringList{QStringLiteral("Hammer"), QStringLiteral("Glue")}));
    // By category: both are in none.
    r = s.reports.build(ReportId::ByCategory, o);
    QCOMPARE(r.tables.first().rows.size(), 2);
    QCOMPARE(valueOf(r.tables.first(), T("report.noCategory"), 2), qint64(1800));

    // The CSV has plain numbers.
    o.compare = Compare::None;
    r = s.reports.build(ReportId::SalesSummary, o);
    bool found = false;
    for (const QStringList &row : reportCsvRows(r)) {
        if (row.size() == 2 && row.first() == T("report.netSales")) {
            QCOMPARE(row.at(1), QStringLiteral("18.00"));
            found = true;
        }
    }
    QVERIFY(found);
    Q_UNUSED(d);
}

void TstReports::stockReports()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const TradingDay d = tradeOneDay(env);

    // 9 hammers at 6.00 and 16 tubes at 1.00 are left.
    const qint64 ledger = env.db.scalarInt(QStringLiteral("SELECT coalesce(sum(value), 0) FROM stock_values"));
    QCOMPARE(ledger, qint64(7000));
    ReportOptions o;
    o.stockBy = StockBy::Category;
    Report r = s.reports.build(ReportId::StockOnHand, o);
    QCOMPARE(valueOf(r.tables.first(), T("report.total"), 2), ledger);
    QCOMPARE(valueOf(r.tables.first(), T("report.total"), 1), qint64(2));
    QCOMPARE(valueOf(r.tables.last(), T("report.total"), 5), ledger);
    o.stockBy = StockBy::Location;
    r = s.reports.build(ReportId::StockOnHand, o);
    QCOMPARE(valueOf(r.tables.first(), T("report.total"), 2), ledger);

    // R11 over the day: 80.00 at the start, 70.00 at the end.
    o.period = periodOf(kDay, kDay);
    r = s.reports.build(ReportId::Movements, o);
    const ReportTable &summary = r.tables.first();
    QCOMPARE(summary.rows.first().at(1).value, qint64(8000));
    QCOMPARE(summary.rows.first().at(4).value, qint64(7000));
    QCOMPARE(summary.rows.first().at(1).value + summary.rows.first().at(2).value - qAbs(summary.rows.first().at(3).value),
             qint64(7000));
    // One product: its quantities too.
    o.productId = d.hammer;
    r = s.reports.build(ReportId::Movements, o);
    QCOMPARE(r.tables.first().columns.size(), 9);
    QCOMPARE(r.tables.first().rows.first().at(1).value, 10 * kOne);
    QCOMPARE(r.tables.first().rows.first().at(4).value, 9 * kOne);
    // Only the write-offs.
    o.productId = 0;
    o.movementKind = movementKindCode(MovementKind::WriteOff);
    r = s.reports.build(ReportId::Movements, o);
    QCOMPARE(r.tables.last().rows.size(), 1);

    // R13: the tube of glue.
    r = s.reports.build(ReportId::Losses, ReportOptions(o));
    QCOMPARE(valueOf(r.tables.first(), T("report.total")), qint64(100));

    // R12: nothing has sold in 0 days... and the glue and hammer sold today, so neither is slow over 30 days.
    o.days = 30;
    o.period = presetPeriod(PeriodPreset::ThisMonth, kDay);
    r = s.reports.build(ReportId::SlowMovers, o);
    QCOMPARE(r.tables.first().rows.size(), 1); // only the total
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstReports::takingsAndDashboard()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    tradeOneDay(env);

    // R16: 20.00 and 8.00 taken in cash, 10.00 paid back.
    ReportOptions o;
    o.period = periodOf(kDay, kDay);
    Report r = s.reports.build(ReportId::Takings, o);
    const ReportTable &methods = r.tables.first();
    QCOMPARE(methods.rows.size(), 2);
    QCOMPARE(methods.rows.first().at(3).value, qint64(1800));
    QCOMPARE(valueOf(methods, T("report.total"), 3), qint64(1800));
    // R17: the tea.
    r = s.reports.build(ReportId::Expenses, o);
    QCOMPARE(valueOf(r.tables.first(), T("report.total"), 2), qint64(500));

    // The dashboard: today against yesterday, the month, and the last 30 days.
    const Dashboard d = s.reports.dashboard();
    QCOMPARE(d.today.now, qint64(1800));
    QCOMPARE(d.today.before, qint64(0));
    QCOMPARE(d.today.sales, 2);
    QCOMPARE(d.month.now, qint64(1800));
    QCOMPARE(d.week.now, qint64(1800));
    QCOMPARE(d.grossProfitMonth, qint64(900));
    QCOMPARE(d.lastDays.labels.size(), 30);
    QCOMPARE(d.lastDays.series.first().last(), qint64(1800));
    QCOMPARE(d.lowStock, 0);
    QCOMPARE(d.receivablesOverdue, 0);
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstReports::receivablesAndStatement()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    env.clock.setLocal(kDay.addDays(-45));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"), 1000, 10, 600);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann"));
    // 20.00 on account 45 days ago (due 15 days ago), 10.00 five days ago (not due yet), 5.00 paid today.
    s.sales.post(saleOf({line(hammer, 2)}, 0, 0, ann));
    env.clock.setLocal(kDay.addDays(-5));
    s.sales.post(saleOf({line(hammer, 1)}, 0, 0, ann));
    env.clock.setLocal(kDay);
    CustomerPaymentInput pay;
    pay.customerId = ann;
    pay.methodId = methodOf(env, MethodType::Cash);
    pay.amount = 500;
    s.customerPayments.pay(pay);
    QVERIFY(test::invariantProblems(env.db).isEmpty());

    ReportOptions o;
    o.period = presetPeriod(PeriodPreset::ThisMonth, kDay);
    Report r = s.reports.build(ReportId::Receivables, o);
    const ReportTable &t = r.tables.first();
    QCOMPARE(valueOf(t, QStringLiteral("Ann"), 1), qint64(1000)); // sold this month
    QCOMPARE(valueOf(t, QStringLiteral("Ann"), 2), qint64(500));  // paid this month
    QCOMPARE(valueOf(t, QStringLiteral("Ann"), 3), qint64(2500));
    QCOMPARE(valueOf(t, QStringLiteral("Ann"), 4), qint64(0));
    QCOMPARE(valueOf(t, QStringLiteral("Ann"), 5), qint64(2500));
    QVERIFY(rowOf(t, QStringLiteral("Ann")).at(6).text.isEmpty()); // no credit limit
    QCOMPARE(rowOf(t, QStringLiteral("Ann")).at(7).text, toStoredDate(kDay.addDays(-45)));
    QCOMPARE(valueOf(t, QStringLiteral("Ann"), 8), qint64(1000)); // not due yet
    QCOMPARE(valueOf(t, QStringLiteral("Ann"), 9), qint64(1500)); // 1 to 30 days late
    QCOMPARE(valueOf(t, T("report.total"), 5), qint64(2500));
    QCOMPARE(r.chart.series.first(), (QList<qint64>{1000, 1500, 0, 0, 0}));

    // Her statement ends where her balance is.
    o.customerId = ann;
    o.period = periodOf(kDay.addDays(-60), kDay);
    r = s.reports.build(ReportId::CustomerStatement, o);
    QVERIFY(r.title.contains(QStringLiteral("Ann")));
    const ReportTable &st = r.tables.first();
    QCOMPARE(st.rows.first().at(4).value, qint64(0));
    QCOMPARE(st.rows.last().at(4).value, s.receivables.balance(ann).balance());
    QCOMPARE(st.rows.last().at(4).value, qint64(2500));
    QCOMPARE(st.rows.size(), 2 + 3);
    // From after the first sale, it opens with what she owed then.
    o.period = periodOf(kDay.addDays(-10), kDay);
    r = s.reports.build(ReportId::CustomerStatement, o);
    QCOMPARE(r.tables.first().rows.first().at(4).value, qint64(2000));
}

void TstReports::purchaseOrderDocument()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme Tools"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"), 1000, 0, 600);
    const qint64 nails = addProduct(env, QStringLiteral("Nails"), 50, 0, 20);
    OrderInput o;
    o.supplierId = acme;
    o.orderDate = env.clock.today();
    o.expectedDate = env.clock.today().addDays(7);
    o.note = QStringLiteral("Deliver to the back door");
    GoodsLineInput boxes;
    boxes.productId = nails;
    boxes.packSize = 12 * kOne;
    boxes.packs = 2 * kOne;
    boxes.packPrice = 9000;
    o.lines << units(hammer, 10, 800) << boxes;
    const qint64 id = s.purchases.createOrder(o);
    const PurchaseOrder order = s.purchases.order(id);

    const Report r = s.reports.purchaseOrder(id);
    QVERIFY(r.title.contains(order.number));
    QCOMPARE(r.header.first(), T("report.orderTo").arg(QStringLiteral("Acme Tools")));
    QCOMPARE(r.header.last(), T("report.expectedBy").arg(toStoredDate(o.expectedDate)));
    QCOMPARE(r.notes, QStringList{o.note});
    const ReportTable &t = r.tables.first();
    QCOMPARE(t.rows.size(), 3);
    QVERIFY(t.rows.at(0).at(2).text.contains(QStringLiteral("Hammer")));
    QCOMPARE(t.rows.at(0).at(7).value, qint64(8000));
    QCOMPARE(t.rows.at(1).at(6).value, 24 * kOne);
    QCOMPARE(t.rows.at(1).at(7).value, qint64(18000));
    QVERIFY(t.isTotal(2));
    QCOMPARE(t.rows.at(2).at(7).value, qint64(26000));
    QCOMPARE(t.rows.at(2).at(7).value, order.total);
    QVERIFY_EXCEPTION_THROWN(s.reports.purchaseOrder(id + 100), Error);
}

void TstReports::everyReportBuilds()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const TradingDay d = tradeOneDay(env);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann"));
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 mary = addSupplier(env, QStringLiteral("Mary's Pottery"), true);
    Eshop shop;
    shop.name = QStringLiteral("Marketplace");
    const qint64 eshop = s.eshops.save(shop);
    Courier courier;
    courier.name = QStringLiteral("Sam");
    const qint64 sam = s.deliveries.saveCourier(courier);
    const qint64 drawer = s.money.cashDrawer(QStringLiteral("USD"));

    QStringList problems;
    for (const ReportInfo &info : reportList()) {
        QVERIFY(!info.title.isEmpty());
        QVERIFY(!info.about.isEmpty());
        // Without what it needs, a statement says which box to fill.
        if (info.required != NoFilter) {
            ReportOptions empty;
            empty.period = periodOf(kDay, kDay);
            try {
                s.reports.build(info.id, empty);
                problems << info.title + QStringLiteral(": built without its choice");
            } catch (const Error &e) {
                if (e.field().isEmpty())
                    problems << info.title + QStringLiteral(": no field");
            }
        }
        for (int g = 0; g < kGroupingCount; ++g) {
            for (int c = 0; c < 3; ++c) {
                if ((!info.usesGrouping && g > 0) || (!info.usesCompare && c > 0))
                    continue;
                ReportOptions o;
                o.period = presetPeriod(PeriodPreset::ThisYear, kDay);
                o.grouping = Grouping(g);
                o.compare = Compare(c);
                o.customerId = ann;
                o.supplierId = info.filters & FilterConsignor ? mary : acme;
                if (info.id == ReportId::PurchasePrices)
                    o.productId = d.hammer;
                o.eshopId = eshop;
                o.courierId = sam;
                o.accountId = drawer;
                Report r;
                try {
                    r = s.reports.build(info.id, o);
                } catch (const Error &e) {
                    problems << QStringLiteral("%1 (%2, %3): %4").arg(info.title).arg(g).arg(c).arg(e.message());
                    continue;
                }
                if (r.title.isEmpty())
                    problems << info.title + QStringLiteral(": no title");
                for (const ReportTable &t : r.tables) {
                    for (const QList<ReportCell> &row : t.rows) {
                        if (row.size() != t.columns.size())
                            problems << QStringLiteral("%1 > %2: a row of %3 cells under %4 columns")
                                            .arg(info.title, t.title)
                                            .arg(row.size())
                                            .arg(t.columns.size());
                    }
                    for (int i : t.totalRows) {
                        if (i < 0 || i >= t.rows.size())
                            problems << info.title + QStringLiteral(": a total row out of the table");
                    }
                }
                if (r.chart.kind != ReportChart::None) {
                    if (r.chart.series.size() != r.chart.seriesNames.size())
                        problems << info.title + QStringLiteral(": series without names");
                    for (const QList<qint64> &series : r.chart.series) {
                        if (series.size() != r.chart.labels.size())
                            problems << info.title + QStringLiteral(": a series not as long as its labels");
                    }
                }
                if (reportCsvRows(r).isEmpty())
                    problems << info.title + QStringLiteral(": no CSV");
            }
        }
    }
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QStringLiteral("\n"))));

    // A period backwards, or too long, is refused at the From box.
    ReportOptions wrong;
    wrong.period = periodOf(kDay, kDay.addDays(-1));
    try {
        s.reports.build(ReportId::SalesSummary, wrong);
        QFAIL("a backwards period was taken");
    } catch (const Error &e) {
        QCOMPARE(e.field(), QStringLiteral("from"));
    }
    // The slow movers' days are kept.
    s.reports.setSlowMoverDays(45);
    QCOMPARE(s.reports.slowMoverDays(), 45);
}

void TstReports::adminsOnly()
{
    test::Env env;
    env.setUpShop();
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    ReportOptions o;
    o.period = periodOf(kDay, kDay);
    QVERIFY_EXCEPTION_THROWN(env.services().reports.build(ReportId::SalesSummary, o), Error);
    QVERIFY_EXCEPTION_THROWN(env.services().reports.dashboard(), Error);
}

QTEST_GUILESS_MAIN(TstReports)
#include "tst_reports.moc"

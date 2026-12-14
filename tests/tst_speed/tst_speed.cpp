// Speed (NFR-8, NFR-10): every report over three years of generated trading opens within 2 seconds; product search
// and barcode lookup answer within 0.3 seconds with 50,000 products; a sale saves within 1 second.

#include "clock.h"
#include "demodata.h"
#include "error.h"
#include "quantity.h"
#include "testsupport.h"
#include "texts.h"

#include <QElapsedTimer>
#include <QtTest>

using namespace sm;

namespace {

const qint64 kReportLimitMs = 2000;
const qint64 kSearchLimitMs = 300;
const qint64 kSaleLimitMs = 1000;

qint64 idOf(Database &db, const QString &sql)
{
    return db.scalarInt(sql);
}

} // namespace

class TstSpeed : public QObject
{
    Q_OBJECT

private slots:
    void reportsOverThreeYears();
    void searchAmongManyProducts();
};

void TstSpeed::reportsOverThreeYears()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    QElapsedTimer timer;
    timer.start();
    DemoData::loadDays(s, 3 * 365);
    const qint64 sales = env.db.scalarInt(QStringLiteral("SELECT count(*) FROM sales"));
    qInfo() << "Three years:" << sales << "sales,"
            << env.db.scalarInt(QStringLiteral("SELECT count(*) FROM stock_movements")) << "stock movements,"
            << env.db.scalarInt(QStringLiteral("SELECT count(*) FROM account_entries")) << "account entries, made in"
            << timer.elapsed() << "ms";
    QVERIFY(sales > 5000);
    QVERIFY(test::invariantProblems(env.db).isEmpty());

    Database &db = env.db;
    ReportOptions o;
    o.period.from = env.clock.today().addDays(-3 * 365);
    o.period.to = env.clock.today();
    o.grouping = Grouping::Month;
    o.customerId = idOf(db, QStringLiteral("SELECT min(customer_id) FROM sales WHERE customer_id IS NOT NULL"));
    o.courierId = idOf(db, QStringLiteral("SELECT min(id) FROM couriers"));
    o.eshopId = idOf(db, QStringLiteral("SELECT min(id) FROM eshops"));
    o.accountId = idOf(db, QStringLiteral("SELECT min(id) FROM money_accounts"));
    const qint64 supplier = idOf(db, QStringLiteral("SELECT min(id) FROM suppliers WHERE sells = 1"));
    const qint64 consignor = idOf(db, QStringLiteral("SELECT min(id) FROM suppliers WHERE consigns = 1"));
    const qint64 product = idOf(db, QStringLiteral("SELECT min(id) FROM products"));

    QStringList slow;
    qint64 slowest = 0;
    QString slowestTitle;
    for (const ReportInfo &info : reportList()) {
        o.supplierId = info.filters & FilterConsignor ? consignor : supplier;
        o.productId = info.id == ReportId::PurchasePrices ? product : 0;
        for (int c = 0; c < (info.usesCompare ? 2 : 1); ++c) {
            o.compare = Compare(c);
            timer.restart();
            Report r;
            try {
                r = s.reports.build(info.id, o);
            } catch (const Error &e) {
                slow << info.title + QStringLiteral(": ") + e.message();
                continue;
            }
            const qint64 ms = timer.elapsed();
            if (ms > slowest) {
                slowest = ms;
                slowestTitle = info.title;
            }
            if (ms > kReportLimitMs)
                slow << QStringLiteral("%1 took %2 ms").arg(info.title).arg(ms);
        }
    }
    timer.restart();
    s.reports.dashboard();
    const qint64 dashboard = timer.elapsed();
    if (dashboard > kReportLimitMs)
        slow << QStringLiteral("The dashboard took %1 ms").arg(dashboard);
    qInfo() << "Slowest report:" << slowestTitle << slowest << "ms; the dashboard" << dashboard << "ms";
    QVERIFY2(slow.isEmpty(), qPrintable(slow.join(QStringLiteral("; "))));
}

void TstSpeed::searchAmongManyProducts()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 unit = s.lists.units().first().id;
    const QString now = toStoredTime(env.clock.nowUtc());
    const char *const words[] = {"Hammer", "Screw", "Nail", "Rope", "Glue", "Brush", "Paint", "Tape", "Bolt", "Hinge"};
    QElapsedTimer timer;
    timer.start();
    {
        Transaction tx(env.db);
        for (int i = 1; i <= 50000; ++i) {
            const qint64 id = env.db.insert(
                QStringLiteral("INSERT INTO products (code, name, unit_id, selling_price, cost_price, created_at) "
                               "VALUES (?, ?, ?, ?, ?, ?)"),
                {QStringLiteral("P%1").arg(i, 6, 10, QLatin1Char('0')),
                 QStringLiteral("%1 %2 size %3").arg(QString::fromLatin1(words[i % 10])).arg(i).arg(i % 37),
                 unit, 100 + i % 900, 50 + i % 400, now});
            env.db.exec(QStringLiteral("INSERT INTO product_barcodes (barcode, product_id, created_at) VALUES (?, ?, ?)"),
                        {QStringLiteral("590%1").arg(i, 10, 10, QLatin1Char('0')), id, now});
        }
        tx.commit();
    }
    qInfo() << "50,000 products made in" << timer.elapsed() << "ms";

    // A name, a code and a barcode, each a few times.
    const QStringList searches = {QStringLiteral("hinge 4999"), QStringLiteral("P049999"), QStringLiteral("5900000049999"),
                                  QStringLiteral("glue"), QStringLiteral("size 12")};
    for (const QString &text : searches) {
        timer.restart();
        const QList<Product> found = s.products.search(text);
        const qint64 ms = timer.elapsed();
        QVERIFY2(!found.isEmpty(), qPrintable(text));
        QVERIFY2(ms <= kSearchLimitMs, qPrintable(QStringLiteral("Searching \"%1\" took %2 ms").arg(text).arg(ms)));
    }
    timer.restart();
    const QList<Product> byBarcode = s.products.search(QStringLiteral("5900000012345"));
    QVERIFY(timer.elapsed() <= kSearchLimitMs);
    QCOMPARE(byBarcode.size(), 1);
    QCOMPARE(byBarcode.first().code, QStringLiteral("P012345"));

    // A sale of two of them, for cash.
    const qint64 product = byBarcode.first().id;
    s.stock.addOpeningStock(product, s.lists.shopLocation(), 10 * kQuantityOne, 50, env.clock.today());
    qint64 cash = 0;
    for (const PaymentMethod &m : s.money.methods(true)) {
        if (m.type == MethodType::Cash)
            cash = m.id;
    }
    SaleInput in;
    SaleLineInput l;
    l.productId = product;
    l.quantity = 2 * kQuantityOne;
    in.lines << l;
    SalePaymentInput p;
    p.methodId = cash;
    p.amount = 100000;
    in.payments << p;
    timer.restart();
    s.sales.post(in);
    const qint64 ms = timer.elapsed();
    QVERIFY2(ms <= kSaleLimitMs, qPrintable(QStringLiteral("Saving a sale took %1 ms").arg(ms)));
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

QTEST_GUILESS_MAIN(TstSpeed)
#include "tst_speed.moc"

// The stock ledger and its valuation, transfers, write-offs, damaged goods, stock counts, low stock and importing
// (build step 3). Every scenario ends by checking the invariants.

#include "csv.h"
#include "error.h"
#include "testsupport.h"
#include "texts.h"

#include <QFile>
#include <QTextStream>
#include <QtTest>

using namespace sm;

namespace {

const qint64 kOne = 1000; // one unit, in thousandths

qint64 unitId(test::Env &env, const char *symbol)
{
    for (const Unit &u : env.services().lists.units()) {
        if (u.symbol == QLatin1String(symbol))
            return u.id;
    }
    return 0;
}

qint64 addProduct(test::Env &env, const QString &name, qint64 costPrice = 1000, const char *unit = "pcs")
{
    Product p;
    p.code = env.services().products.nextCode();
    p.name = name;
    p.unitId = unitId(env, unit);
    p.sellingPrice = 2000;
    p.costPrice = costPrice;
    return env.services().products.save(p);
}

// Stock in or out through the building blocks, as a purchase or a sale would.
void receive(test::Env &env, qint64 product, qint64 quantity, qint64 value)
{
    Transaction tx(env.db);
    env.services().stock.receive(product, env.services().lists.shopLocation(), env.clock.today(),
                                 MovementKind::Purchase, quantity, value, QStringLiteral("test"), 0);
    tx.commit();
}

qint64 sell(test::Env &env, qint64 product, qint64 quantity, bool allowNegative = true)
{
    qint64 value = 0;
    Transaction tx(env.db);
    env.services().stock.issue(product, env.services().lists.shopLocation(), env.clock.today(), MovementKind::Sale,
                               quantity, QStringLiteral("test"), 0, allowNegative, &value);
    tx.commit();
    return value;
}

void checkInvariants(test::Env &env)
{
    const QStringList problems = test::invariantProblems(env.db);
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QStringLiteral("; "))));
}

qint64 writeOffReason(test::Env &env)
{
    return env.services().lists.items(ListKind::WriteOffReason).first().id;
}

qint64 damageReason(test::Env &env)
{
    return env.services().lists.items(ListKind::DamageReason).first().id;
}

} // namespace

class TstStock : public QObject
{
    Q_OBJECT

private slots:
    void weightedAverageCost();
    void takingEverythingLeavesNoValue();
    void sellingShortThenReceiving();
    void sellingShortWithoutHistoryUsesCostPrice();
    void stillShortAfterAReceipt();
    void cantTakeMoreThanOnHand();
    void openingStockAndItsReversal();
    void writeOffsAndReversal();
    void transfers();
    void ledgerIsInsertOnly();
    void unitFixedOnceStockMoves();
    void damagedGoods();
    void stockCounts();
    void countingByScanning();
    void zeroUncounted();
    void lowStock();
    void movementHistory();
    void importsProducts();
    void importRefusesBadFiles();
    void clerksOnlyReportDamage();
    void datesForEntries();
};

void TstStock::weightedAverageCost()
{
    test::Env env;
    env.setUpShop();
    const qint64 shirt = addProduct(env, QStringLiteral("Shirt"));
    receive(env, shirt, 10 * kOne, 100000); // 10 at 100.00
    receive(env, shirt, 10 * kOne, 120000); // 10 at 120.00
    QCOMPARE(env.services().stock.unitCost(shirt), qint64(11000)); // 110.00
    QCOMPARE(sell(env, shirt, 5 * kOne), qint64(55000));
    const StockPosition p = env.services().stock.position(shirt);
    QCOMPARE(p.quantity, 15 * kOne);
    QCOMPARE(p.value, qint64(165000));
    checkInvariants(env);
}

void TstStock::takingEverythingLeavesNoValue()
{
    test::Env env;
    env.setUpShop();
    const qint64 nails = addProduct(env, QStringLiteral("Nails"), 100, "kg");
    receive(env, nails, 3 * kOne, 1000); // 3 kg for 10.00: 3.333... a kg
    QCOMPARE(sell(env, nails, kOne), qint64(333));
    QCOMPARE(sell(env, nails, kOne), qint64(334)); // 667 / 2 = 333.5, rounded up
    QCOMPARE(sell(env, nails, kOne), qint64(333)); // all that is left, exactly
    QCOMPARE(env.services().stock.position(nails).value, qint64(0));
    // Fractions of a kg
    receive(env, nails, 2500, 1000); // 2.5 kg for 10.00
    QCOMPARE(sell(env, nails, 1250), qint64(500));
    checkInvariants(env);
}

void TstStock::sellingShortThenReceiving()
{
    test::Env env;
    env.setUpShop();
    const qint64 p = addProduct(env, QStringLiteral("Glue"));
    receive(env, p, 2 * kOne, 2000); // 2 at 10.00
    // Selling 5: the 2 there take their 20.00, the 3 short go at the last average, 10.00.
    QCOMPARE(sell(env, p, 5 * kOne), qint64(5000));
    StockPosition pos = env.services().stock.position(p);
    QCOMPARE(pos.quantity, -3 * kOne);
    QCOMPARE(pos.value, qint64(-3000));
    QCOMPARE(env.services().stock.productsBelowZero(), QList<qint64>{p});
    // 5 arrive at 12.00: the 3 sold short really cost 12.00, so 6.00 more goes to the cost of goods sold.
    receive(env, p, 5 * kOne, 6000);
    pos = env.services().stock.position(p);
    QCOMPARE(pos.quantity, 2 * kOne);
    QCOMPARE(pos.value, qint64(2400));
    MovementFilter f;
    f.productId = p;
    f.kinds << MovementKind::CostAdjustment;
    const QList<Movement> adjustments = env.services().stock.movements(f);
    QCOMPARE(adjustments.size(), 1);
    QCOMPARE(adjustments.first().value, qint64(-600));
    QVERIFY(env.services().stock.productsBelowZero().isEmpty());
    checkInvariants(env);
}

void TstStock::sellingShortWithoutHistoryUsesCostPrice()
{
    test::Env env;
    env.setUpShop();
    const qint64 p = addProduct(env, QStringLiteral("Tape"), 750); // expected cost 7.50
    QCOMPARE(env.services().stock.unitCost(p), qint64(750));
    QCOMPARE(sell(env, p, 2 * kOne), qint64(1500));
    // Two arrive at 8.00: back to zero, exactly nothing left in value.
    receive(env, p, 2 * kOne, 1600);
    QCOMPARE(env.services().stock.position(p).quantity, qint64(0));
    QCOMPARE(env.services().stock.position(p).value, qint64(0));
    checkInvariants(env);
}

void TstStock::stillShortAfterAReceipt()
{
    test::Env env;
    env.setUpShop();
    const qint64 p = addProduct(env, QStringLiteral("Paint"), 1000);
    sell(env, p, 10 * kOne); // -10 at 10.00
    receive(env, p, 4 * kOne, 4800); // 4 at 12.00: still 6 short, now valued at 12.00
    const StockPosition pos = env.services().stock.position(p);
    QCOMPARE(pos.quantity, -6 * kOne);
    QCOMPARE(pos.value, qint64(-7200));
    receive(env, p, 6 * kOne, 7200);
    QCOMPARE(env.services().stock.position(p).value, qint64(0));
    checkInvariants(env);
}

void TstStock::cantTakeMoreThanOnHand()
{
    test::Env env;
    env.setUpShop();
    const qint64 p = addProduct(env, QStringLiteral("Saw"));
    receive(env, p, kOne, 1000);
    QVERIFY_EXCEPTION_THROWN(sell(env, p, 2 * kOne, false), Error);
    QCOMPARE(env.services().stock.position(p).quantity, kOne); // nothing written
    checkInvariants(env);
}

void TstStock::openingStockAndItsReversal()
{
    test::Env env;
    env.setUpShop();
    StockService &s = env.services().stock;
    const qint64 shop = env.services().lists.shopLocation();
    const qint64 p = addProduct(env, QStringLiteral("Hammer"));
    QVERIFY_EXCEPTION_THROWN(s.addOpeningStock(p, shop, 1500, 800, env.clock.today()), Error); // 1.5 pieces
    const qint64 first = s.addOpeningStock(p, shop, 10 * kOne, 800, env.clock.today());
    QCOMPARE(s.position(p).value, qint64(8000));
    s.reverseEntry(first, QStringLiteral("typed twice"));
    QCOMPARE(s.position(p).quantity, qint64(0));
    QVERIFY_EXCEPTION_THROWN(s.reverseEntry(first, QStringLiteral("again")), Error);
    const qint64 second = s.addOpeningStock(p, shop, 10 * kOne, 800, env.clock.today());
    sell(env, p, kOne);
    // Once some has gone out, a count corrects it instead.
    QVERIFY_EXCEPTION_THROWN(s.reverseEntry(second, QStringLiteral("wrong")), Error);
    QVERIFY_EXCEPTION_THROWN(s.reverseEntry(second, QString()), Error); // a reason is needed
    checkInvariants(env);
}

void TstStock::writeOffsAndReversal()
{
    test::Env env;
    env.setUpShop();
    StockService &s = env.services().stock;
    const qint64 shop = env.services().lists.shopLocation();
    const qint64 p = addProduct(env, QStringLiteral("Bulb"));
    receive(env, p, 10 * kOne, 5000);
    QVERIFY_EXCEPTION_THROWN(s.writeOff(p, shop, kOne, 0, env.clock.today()), Error);           // no reason
    QVERIFY_EXCEPTION_THROWN(s.writeOff(p, shop, kOne, damageReason(env), env.clock.today()), Error); // wrong list
    QVERIFY_EXCEPTION_THROWN(s.writeOff(p, shop, 11 * kOne, writeOffReason(env), env.clock.today()), Error);
    const qint64 id = s.writeOff(p, shop, 2 * kOne, writeOffReason(env), env.clock.today(), QStringLiteral("broken"));
    QCOMPARE(s.position(p).quantity, 8 * kOne);
    QCOMPARE(s.position(p).value, qint64(4000));
    s.reverseEntry(id, QStringLiteral("found them"));
    QCOMPARE(s.position(p).quantity, 10 * kOne);
    QCOMPARE(s.position(p).value, qint64(5000));
    checkInvariants(env);
}

void TstStock::transfers()
{
    test::Env env;
    env.setUpShop();
    StockService &s = env.services().stock;
    ListService &l = env.services().lists;
    const qint64 shop = l.shopLocation();
    const qint64 back = l.addLocation(QStringLiteral("Back room"));
    const qint64 p = addProduct(env, QStringLiteral("Rope"), 100, "m");
    receive(env, p, 50 * kOne, 25000);
    QVERIFY_EXCEPTION_THROWN(s.transfer(p, shop, shop, kOne, env.clock.today()), Error);
    QVERIFY_EXCEPTION_THROWN(s.transfer(p, shop, back, 51 * kOne, env.clock.today()), Error);
    const QString number = s.transfer(p, shop, back, 12500, env.clock.today(), QStringLiteral("for later"));
    QVERIFY(number.startsWith(QStringLiteral("ST-")));
    QCOMPARE(s.onHand(p, shop), qint64(37500));
    QCOMPARE(s.onHand(p, back), qint64(12500));
    QCOMPARE(s.onHandForSale(p), 50 * kOne);
    QCOMPARE(s.position(p).value, qint64(25000)); // a move doesn't change the value
    QCOMPARE(s.levels(p).size(), 2);
    MovementFilter f;
    f.productId = p;
    f.kinds << MovementKind::TransferIn;
    const Movement in = s.movements(f).first();
    QCOMPARE(in.documentNumber, number);
    s.reverseEntry(in.id, QStringLiteral("not needed"));
    QCOMPARE(s.onHand(p, back), qint64(0));
    QCOMPARE(s.onHand(p, shop), 50 * kOne);
    QVERIFY(s.transfers().first().reversed);
    checkInvariants(env);
}

void TstStock::ledgerIsInsertOnly()
{
    test::Env env;
    env.setUpShop();
    const qint64 p = addProduct(env, QStringLiteral("Bolt"));
    receive(env, p, kOne, 100);
    QVERIFY_EXCEPTION_THROWN(env.db.exec(QStringLiteral("UPDATE stock_movements SET quantity = 5")), Error);
    QVERIFY_EXCEPTION_THROWN(env.db.exec(QStringLiteral("DELETE FROM stock_movements")), Error);
    // A movement other than a cost adjustment always has a quantity.
    QVERIFY_EXCEPTION_THROWN(env.db.exec(QStringLiteral("INSERT INTO stock_movements (product_id, location_id, "
                                                        "movement_date, kind, quantity, value, created_at) VALUES "
                                                        "(?, ?, '2026-12-07', 'sale', 0, 5, 'x')"),
                                         {p, env.services().lists.shopLocation()}),
                             Error);
    checkInvariants(env);
}

void TstStock::unitFixedOnceStockMoves()
{
    test::Env env;
    env.setUpShop();
    const qint64 p = addProduct(env, QStringLiteral("Wire"), 100, "m");
    Product product = env.services().products.product(p);
    product.unitId = unitId(env, "kg");
    env.services().products.save(product); // no stock yet: fine
    receive(env, p, kOne, 100);
    product = env.services().products.product(p);
    product.unitId = unitId(env, "m");
    QVERIFY_EXCEPTION_THROWN(env.services().products.save(product), Error);
    QVERIFY(env.services().products.hasMovements(p));
}

void TstStock::damagedGoods()
{
    test::Env env;
    env.setUpShop();
    DamageService &d = env.services().damage;
    StockService &s = env.services().stock;
    ListService &l = env.services().lists;
    const qint64 p = addProduct(env, QStringLiteral("Vase"));
    receive(env, p, 10 * kOne, 10000);
    QVERIFY_EXCEPTION_THROWN(d.report(p, l.shopLocation(), kOne, writeOffReason(env), QString()), Error);
    QVERIFY_EXCEPTION_THROWN(d.report(p, l.damagedLocation(), kOne, damageReason(env), QString()), Error);
    const QString first = d.report(p, l.shopLocation(), 2 * kOne, damageReason(env), QStringLiteral("chipped"));
    QVERIFY(first.startsWith(QStringLiteral("DM-")));
    QCOMPARE(s.onHand(p, l.damagedLocation()), 2 * kOne);
    QCOMPARE(s.onHandForSale(p), 8 * kOne);
    QCOMPARE(d.reports(true).size(), 1);
    const qint64 firstId = d.reports().first().id;
    d.writeOff(firstId);
    QCOMPARE(s.onHand(p, l.damagedLocation()), qint64(0));
    QCOMPARE(s.position(p).value, qint64(8000));
    QVERIFY_EXCEPTION_THROWN(d.writeOff(firstId), Error); // already decided

    d.report(p, l.shopLocation(), 3 * kOne, damageReason(env), QString());
    const qint64 second = d.reports().first().id;
    d.putOnSale(second, 500);
    QCOMPARE(d.onSale(p).size(), 1);
    {
        Transaction tx(env.db);
        d.take(second, 2 * kOne, DamageStatus::Sold);
        tx.commit();
    }
    QCOMPARE(d.damageReport(second).quantityLeft, kOne);
    QCOMPARE(d.damageReport(second).status, DamageStatus::ForSale);
    d.backToShop(second); // the last one was repaired after all
    QCOMPARE(d.damageReport(second).status, DamageStatus::BackToShop);
    QCOMPARE(s.onHand(p, l.damagedLocation()), 2 * kOne); // the 2 "sold" weren't really taken out here
    d.report(p, l.shopLocation(), kOne, damageReason(env), QString());
    const qint64 third = d.reports().first().id;
    d.markForReturn(third);
    QCOMPARE(d.damageReport(third).status, DamageStatus::ToReturn);
    QCOMPARE(d.reports(true).size(), 1);
    checkInvariants(env);
}

void TstStock::stockCounts()
{
    test::Env env;
    env.setUpShop();
    CountService &c = env.services().counts;
    StockService &s = env.services().stock;
    const qint64 shop = env.services().lists.shopLocation();
    const qint64 a = addProduct(env, QStringLiteral("A"));
    const qint64 b = addProduct(env, QStringLiteral("B"));
    const qint64 untouched = addProduct(env, QStringLiteral("C"));
    receive(env, a, 10 * kOne, 10000);
    receive(env, b, 5 * kOne, 5000);
    receive(env, untouched, 4 * kOne, 4000);
    const qint64 id = c.start(shop, 0, 0, env.clock.today(), QString());
    QCOMPARE(c.lines(id).size(), 3);
    QVERIFY_EXCEPTION_THROWN(c.post(id), Error); // nothing counted
    c.setCounted(id, a, 8 * kOne); // 2 lost
    c.setCounted(id, b, 6 * kOne); // 1 found
    QVERIFY_EXCEPTION_THROWN(c.setCounted(id, a, 7500), Error); // half a piece
    const QList<CountLine> lines = c.lines(id);
    QCOMPARE(lines.at(0).difference, -2 * kOne);
    QCOMPARE(lines.at(0).value, qint64(-2000));
    QCOMPARE(lines.at(1).difference, kOne);
    QCOMPARE(lines.at(2).counted, qint64(-1));
    // A sale after counting but before posting: the difference is taken from what is on hand at posting (D9).
    sell(env, a, kOne);
    c.post(id);
    QCOMPARE(s.onHand(a, shop), 8 * kOne);
    QCOMPARE(s.onHand(b, shop), 6 * kOne);
    QCOMPARE(s.onHand(untouched, shop), 4 * kOne); // left as it was
    const QList<CountLine> posted = c.lines(id);
    QCOMPARE(posted.at(0).expected, 9 * kOne);
    QCOMPARE(posted.at(0).difference, -kOne);
    QVERIFY(c.count(id).posted);
    QVERIFY_EXCEPTION_THROWN(c.setCounted(id, a, kOne), Error);
    QVERIFY_EXCEPTION_THROWN(c.cancel(id), Error);
    QVERIFY_EXCEPTION_THROWN(env.db.exec(QStringLiteral("UPDATE stock_count_lines SET counted = 1")), Error);
    MovementFilter f;
    f.kinds << MovementKind::CountLoss << MovementKind::CountGain;
    QCOMPARE(s.movements(f).size(), 2);
    QCOMPARE(s.movements(f).first().documentNumber, c.count(id).number);
    checkInvariants(env);
}

void TstStock::countingByScanning()
{
    test::Env env;
    env.setUpShop();
    CountService &c = env.services().counts;
    const qint64 p = addProduct(env, QStringLiteral("Scanned"));
    const QString barcode = env.services().products.product(p).barcodes.first();
    const qint64 id = c.start(env.services().lists.shopLocation(), 0, 0, env.clock.today(), QString());
    QCOMPARE(c.scan(id, barcode), p);
    c.scan(id, barcode);
    c.scan(id, env.services().products.product(p).code);
    QCOMPARE(c.lines(id).first().counted, 3 * kOne);
    QVERIFY_EXCEPTION_THROWN(c.scan(id, QStringLiteral("nothing")), Error);
    c.cancel(id);
    QVERIFY(c.counts().isEmpty());
}

void TstStock::zeroUncounted()
{
    test::Env env;
    env.setUpShop();
    CountService &c = env.services().counts;
    const qint64 tools = env.services().lists.addCategory(QStringLiteral("Tools"), 0);
    const qint64 a = addProduct(env, QStringLiteral("In the category"));
    Product product = env.services().products.product(a);
    product.categoryId = tools;
    env.services().products.save(product);
    const qint64 other = addProduct(env, QStringLiteral("Elsewhere"));
    receive(env, a, 3 * kOne, 3000);
    receive(env, other, 3 * kOne, 3000);
    const qint64 id = c.start(env.services().lists.shopLocation(), tools, 0, env.clock.today(), QString());
    QCOMPARE(c.lines(id).size(), 1); // only the category's products
    c.setZeroUncounted(id, true);
    c.post(id);
    QCOMPARE(env.services().stock.onHand(a, env.services().lists.shopLocation()), qint64(0));
    QCOMPARE(env.services().stock.position(a).value, qint64(0));
    QCOMPARE(env.services().stock.onHand(other, env.services().lists.shopLocation()), 3 * kOne);
    checkInvariants(env);
}

void TstStock::lowStock()
{
    test::Env env;
    env.setUpShop();
    ProductService &ps = env.services().products;
    const qint64 a = addProduct(env, QStringLiteral("Low"));
    const qint64 b = addProduct(env, QStringLiteral("Fine"));
    const qint64 rope = addProduct(env, QStringLiteral("Rope"), 100, "m");
    Product p = ps.product(a);
    p.reorderLevel = 5 * kOne;
    ps.save(p);
    p = ps.product(b);
    p.reorderLevel = 2 * kOne;
    p.reorderQuantity = 10 * kOne;
    ps.save(p);
    p = ps.product(rope);
    p.reorderLevel = 10 * kOne;
    p.reorderQuantity = 25 * kOne;
    ps.save(p);
    receive(env, a, 3 * kOne, 3000);
    receive(env, b, 3 * kOne, 3000);
    receive(env, rope, 7500, 750);
    const QList<LowStockLine> low = env.services().stock.lowStock();
    QCOMPARE(low.size(), 2);
    QCOMPARE(low.at(0).name, QStringLiteral("Low"));
    QCOMPARE(low.at(0).suggested, 7 * kOne); // twice the level, less what is there
    QCOMPARE(low.at(1).suggested, 25 * kOne); // the reorder quantity
    // Damaged goods don't count as stock to sell.
    env.services().damage.report(b, env.services().lists.shopLocation(), 2 * kOne, damageReason(env), QString());
    QCOMPARE(env.services().stock.lowStock().size(), 3);
}

void TstStock::movementHistory()
{
    test::Env env;
    env.setUpShop();
    StockService &s = env.services().stock;
    const qint64 p = addProduct(env, QStringLiteral("Tracked"));
    const qint64 other = addProduct(env, QStringLiteral("Other"));
    s.addOpeningStock(p, env.services().lists.shopLocation(), 5 * kOne, 1000, env.clock.today());
    s.addOpeningStock(other, env.services().lists.shopLocation(), 5 * kOne, 1000, env.clock.today());
    env.clock.advanceDays(1);
    s.writeOff(p, env.services().lists.shopLocation(), kOne, writeOffReason(env), env.clock.today(),
               QStringLiteral("expired"));
    MovementFilter f;
    f.productId = p;
    QList<Movement> list = s.movements(f);
    QCOMPARE(list.size(), 2);
    QCOMPARE(list.first().kind, MovementKind::WriteOff); // newest first
    QCOMPARE(list.first().reasonName, env.services().lists.itemName(writeOffReason(env)));
    QCOMPARE(list.first().username, QStringLiteral("admin"));
    QCOMPARE(list.first().note, QStringLiteral("expired"));
    f = MovementFilter();
    f.from = env.clock.today();
    QCOMPARE(s.movements(f).size(), 1);
    f = MovementFilter();
    f.kinds << MovementKind::Opening;
    QCOMPARE(s.movements(f).size(), 2);
    f.limit = 1;
    QCOMPARE(s.movements(f).size(), 1);
}

void TstStock::importsProducts()
{
    test::Env env;
    env.setUpShop();
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("products.csv"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    // Semicolons, with decimal commas, as Excel saves in many countries; columns in any order.
    file.write("\xEF\xBB\xBFName;Unit;Selling price;Cost price;Category;Brand;Barcode;Opening quantity;Code\r\n"
               "Claw hammer;pcs;12,50;8;Tools > Hand tools;Acme;4006381333931;10;\r\n"
               "Rope;metre;1,20;0,5;Tools > Ropes;;;25,5;R-1\r\n"
               "Sand;bag;3;1,5;Garden;;;;\r\n");
    file.close();
    const ImportResult checked = env.services().productImport.check(path);
    QVERIFY2(checked.ok(), qPrintable(checked.problems.join(QLatin1Char('\n'))));
    QCOMPARE(checked.products, 3);
    QCOMPARE(checked.withStock, 2);
    QVERIFY(env.services().products.products().isEmpty()); // checking changes nothing
    const ImportResult done = env.services().productImport.import(path);
    QVERIFY(done.ok());
    const QList<Product> products = env.services().products.products();
    QCOMPARE(products.size(), 3);
    const qint64 rope = env.services().products.idForCode(QStringLiteral("R-1"));
    QVERIFY(rope != 0);
    QCOMPARE(env.services().products.product(rope).unitSymbol, QStringLiteral("m"));
    QCOMPARE(env.services().stock.onHand(rope, env.services().lists.shopLocation()), qint64(25500));
    QCOMPARE(env.services().stock.position(rope).value, qint64(1275)); // 25.5 m at 0.50
    const qint64 hammer = env.services().products.idForBarcode(QStringLiteral("4006381333931"));
    QCOMPARE(env.services().products.product(hammer).categoryPath, QStringLiteral("Tools > Hand tools"));
    QCOMPARE(env.services().products.product(hammer).brandName, QStringLiteral("Acme"));
    QCOMPARE(env.services().products.product(hammer).sellingPrice, qint64(1250));
    QCOMPARE(env.services().lists.categories().size(), 4); // Tools, Hand tools, Ropes, Garden
    const qint64 sand = env.services().products.products().at(2).id;
    QCOMPARE(env.services().products.product(sand).unitSymbol, QStringLiteral("bag")); // a new unit
    // Importing the same file again: the codes and the barcode are taken now.
    QVERIFY(!env.services().productImport.check(path).ok());
    checkInvariants(env);
}

void TstStock::importRefusesBadFiles()
{
    test::Env env;
    env.setUpShop();
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("bad.csv"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("name,unit,selling price,barcode,opening quantity\n"
               "Good one,pcs,2.50,,1\n"
               ",pcs,1,,\n"                       // no name
               "Bad price,pcs,abc,,\n"
               "Half a piece,pcs,1,,1.5\n"
               "Bad barcode,pcs,1,4006381333932,\n"
               "Twin barcode,pcs,1,4006381333931,\n"
               "Twin again,pcs,1,4006381333931,\n");
    file.close();
    const ImportResult r = env.services().productImport.import(path);
    QCOMPARE(r.problems.size(), 5);
    QVERIFY(r.problems.first().startsWith(QStringLiteral("Line 3")));
    QVERIFY(env.services().products.products().isEmpty()); // nothing at all was saved
    // A file without the needed columns
    QFile other(dir.filePath(QStringLiteral("other.csv")));
    QVERIFY(other.open(QIODevice::WriteOnly));
    other.write("something,else\n1,2\n");
    other.close();
    QCOMPARE(env.services().productImport.check(other.fileName()).problems.size(), 1);
    // The template reads back as a file with nothing in it.
    const QString templatePath = dir.filePath(QStringLiteral("template.csv"));
    env.services().productImport.writeTemplate(templatePath);
    QCOMPARE(env.services().productImport.check(templatePath).problems.first(), T("import.noRows"));
}

void TstStock::clerksOnlyReportDamage()
{
    test::Env env;
    env.setUpShop();
    const qint64 p = addProduct(env, QStringLiteral("Cup"));
    receive(env, p, 5 * kOne, 5000);
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    Services &s = env.services();
    const qint64 shop = s.lists.shopLocation();
    s.damage.report(p, shop, kOne, damageReason(env), QStringLiteral("dropped"));
    QVERIFY_EXCEPTION_THROWN(s.damage.writeOff(s.damage.reports().first().id), Error);
    QVERIFY_EXCEPTION_THROWN(s.stock.addOpeningStock(p, shop, kOne, 100, env.clock.today()), Error);
    QVERIFY_EXCEPTION_THROWN(s.stock.writeOff(p, shop, kOne, writeOffReason(env), env.clock.today()), Error);
    QVERIFY_EXCEPTION_THROWN(s.counts.start(shop, 0, 0, env.clock.today(), QString()), Error);
    QVERIFY_EXCEPTION_THROWN(s.productImport.import(QStringLiteral("x.csv")), Error);
    checkInvariants(env);
}

void TstStock::datesForEntries()
{
    test::Env env;
    env.setUpShop();
    StockService &s = env.services().stock;
    const qint64 p = addProduct(env, QStringLiteral("Dated"));
    const qint64 shop = env.services().lists.shopLocation();
    QVERIFY_EXCEPTION_THROWN(s.addOpeningStock(p, shop, kOne, 100, env.clock.today().addDays(1)), Error);
    s.addOpeningStock(p, shop, kOne, 100, env.clock.today().addDays(-30)); // admins can date earlier
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QVERIFY_EXCEPTION_THROWN(s.checkDate(env.clock.today().addDays(-1)), Error);
    s.checkDate(env.clock.today());
}

QTEST_GUILESS_MAIN(TstStock)
#include "tst_stock.moc"

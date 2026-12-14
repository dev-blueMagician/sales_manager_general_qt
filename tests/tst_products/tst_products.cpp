// Products, barcodes and prices (section 6, build step 2).

#include "audit.h"
#include "barcodes.h"
#include "error.h"
#include "lists.h"
#include "products.h"
#include "quantity.h"
#include "testsupport.h"

#include <QtTest>

using namespace sm;

namespace {

qint64 unitId(test::Env &env, const char *symbol)
{
    for (const Unit &u : env.services().lists.units()) {
        if (u.symbol == QLatin1String(symbol))
            return u.id;
    }
    return 0;
}

Product hammer(test::Env &env)
{
    Product p;
    p.code = env.services().products.nextCode();
    p.name = QStringLiteral("Claw hammer");
    p.unitId = unitId(env, "pcs");
    p.sellingPrice = 1250;
    p.costPrice = 800;
    return p;
}

} // namespace

class TstProducts : public QObject
{
    Q_OBJECT

private slots:
    void checkDigits();
    void cleansBarcodes();
    void inStoreBarcodes();
    void barcodeBars();
    void addsAProduct();
    void checksItsInput();
    void keepsThePriceHistory();
    void barcodesAreUnique();
    void searches();
    void filtersByCategory();
    void deactivatesOrDeletes();
    void decimalUnits();
    void clerksOnlyRead();
};

void TstProducts::checkDigits()
{
    // Well-known codes: EAN-13 4006381333931, UPC-A 036000291452, EAN-8 96385074.
    QCOMPARE(barcode::checkDigit(QStringLiteral("400638133393")), QChar('1'));
    QCOMPARE(barcode::checkDigit(QStringLiteral("03600029145")), QChar('2'));
    QCOMPARE(barcode::checkDigit(QStringLiteral("9638507")), QChar('4'));
}

void TstProducts::cleansBarcodes()
{
    QString code;
    const char *problem = nullptr;
    QVERIFY(barcode::clean(QStringLiteral(" 4006381333931 "), &code));
    QCOMPARE(code, QStringLiteral("4006381333931"));
    QVERIFY(!barcode::clean(QStringLiteral("4006381333932"), &code, &problem));
    QCOMPARE(QString::fromLatin1(problem), QStringLiteral("barcodes.wrongCheckDigit"));
    QVERIFY(barcode::clean(QStringLiteral("ABC-123"), &code)); // Code 128 text, no check digit
    QVERIFY(barcode::clean(QStringLiteral("12345"), &code));   // not a GS1 length
    QVERIFY(!barcode::clean(QStringLiteral("AB C"), &code));
    QVERIFY(!barcode::clean(QString(), &code));
    QVERIFY(!barcode::clean(QString(49, QLatin1Char('1')), &code));
}

void TstProducts::inStoreBarcodes()
{
    const QString code = barcode::inStoreEan13(42);
    QCOMPARE(code.size(), 13);
    QVERIFY(code.startsWith(QStringLiteral("200000000042")));
    QString clean;
    QVERIFY(barcode::clean(code, &clean)); // its check digit is right
}

void TstProducts::barcodeBars()
{
    // EAN-13 4006381333931: the first digit 4 makes the left half L G L L G G; the right half uses R.
    const QString ean = QStringLiteral("101"
                                       "0001101" "0100111" "0101111" "0111101" "0001001" "0110011"
                                       "01010"
                                       "1000010" "1000010" "1000010" "1110100" "1000010" "1100110"
                                       "101");
    QCOMPARE(barcode::ean13Modules(QStringLiteral("4006381333931")), ean);
    QVERIFY(barcode::ean13Modules(QStringLiteral("4006381333932")).isEmpty());
    QVERIFY(barcode::ean13Modules(QStringLiteral("400638133393")).isEmpty());

    // Code 128 of a space: start B, the space (0), the check symbol ((104 + 0) mod 103 = 1), stop.
    QCOMPARE(barcode::code128Modules(QStringLiteral(" ")),
             QStringLiteral("11010010000" "11011001100" "11001101100" "1100011101011"));
    // An even number of digits uses code set C, two digits a symbol.
    const QString digits = barcode::code128Modules(QStringLiteral("123456"));
    QVERIFY(digits.startsWith(QLatin1String("11010011100")));
    QCOMPARE(digits.size(), 11 * 5 + 13);
    const QString text = barcode::code128Modules(QStringLiteral("S-2026-000014"));
    QVERIFY(text.startsWith(QLatin1String("11010010000")));
    QVERIFY(text.endsWith(QLatin1String("1100011101011")));
    QCOMPARE(text.size(), 11 * 15 + 13);
    QVERIFY(barcode::code128Modules(QString()).isEmpty());
    QVERIFY(barcode::code128Modules(QStringLiteral("caf") + QChar(0xE9)).isEmpty());

    bool isEan = false;
    QCOMPARE(barcode::modulesFor(QStringLiteral("036000291452"), &isEan).size(), 95); // UPC-A
    QVERIFY(isEan);
    QVERIFY(!barcode::modulesFor(QStringLiteral("ABC-123"), &isEan).isEmpty());
    QVERIFY(!isEan);
}

void TstProducts::addsAProduct()
{
    test::Env env;
    env.setUpShop();
    ProductService &ps = env.services().products;
    QCOMPARE(ps.nextCode(), QStringLiteral("1001"));
    Product p = hammer(env);
    p.barcodes << QStringLiteral("4006381333931");
    const qint64 id = ps.save(p);
    const Product saved = ps.product(id);
    QCOMPARE(saved.code, QStringLiteral("1001"));
    QCOMPARE(saved.unitSymbol, QStringLiteral("pcs"));
    QCOMPARE(saved.sellingPrice, qint64(1250));
    QCOMPARE(saved.reorderLevel, qint64(-1));
    // Given a barcode of its own, it gets no in-store one.
    QCOMPARE(saved.barcodes, QStringList{QStringLiteral("4006381333931")});
    QCOMPARE(ps.nextCode(), QStringLiteral("1002"));
    // Without one, it gets an in-store EAN-13 at once.
    Product second = hammer(env);
    second.name = QStringLiteral("Mallet");
    const qint64 id2 = ps.save(second);
    QCOMPARE(ps.product(id2).barcodes.size(), 1);
    QVERIFY(ps.product(id2).barcodes.first().startsWith(QStringLiteral("200")));
    AuditLog::Filter f;
    f.action = QStringLiteral("productAdded");
    QCOMPARE(env.services().audit.entries(f).size(), 2);
}

void TstProducts::checksItsInput()
{
    test::Env env;
    env.setUpShop();
    ProductService &ps = env.services().products;
    Product p = hammer(env);
    p.code = QStringLiteral("  ");
    QVERIFY_EXCEPTION_THROWN(ps.save(p), Error);
    p = hammer(env);
    p.name = QString();
    QVERIFY_EXCEPTION_THROWN(ps.save(p), Error);
    p = hammer(env);
    p.unitId = 0;
    QVERIFY_EXCEPTION_THROWN(ps.save(p), Error);
    p = hammer(env);
    p.sellingPrice = -1;
    QVERIFY_EXCEPTION_THROWN(ps.save(p), Error);
    p = hammer(env);
    p.reorderLevel = 1500; // 1.5 pieces
    QVERIFY_EXCEPTION_THROWN(ps.save(p), Error);
    p = hammer(env);
    p.brandId = env.services().lists.items(ListKind::DamageReason).first().id; // not a brand
    QVERIFY_EXCEPTION_THROWN(ps.save(p), Error);
    p = hammer(env);
    ps.save(p);
    p = hammer(env);
    p.code = QStringLiteral("1001"); // taken
    try {
        ps.save(p);
        QFAIL("should throw");
    } catch (const Error &e) {
        QCOMPARE(e.field(), QStringLiteral("code"));
    }
    // A name another product has is only a warning.
    QVERIFY(ps.nameTaken(QStringLiteral("claw  HAMMER"), 0));
    p.code = QStringLiteral("1002");
    ps.save(p);
}

void TstProducts::keepsThePriceHistory()
{
    test::Env env;
    env.setUpShop();
    ProductService &ps = env.services().products;
    const qint64 id = ps.save(hammer(env));
    Product p = ps.product(id);
    p.sellingPrice = 1400;
    ps.save(p);
    p.name = QStringLiteral("Claw hammer 16 oz"); // no price change
    ps.save(p);
    p.costPrice = 850;
    ps.save(p);
    const QList<PriceChange> history = ps.priceHistory(id);
    QCOMPARE(history.size(), 4); // first selling and cost, then one of each
    QCOMPARE(history.first().kind, QStringLiteral("cost"));
    QCOMPARE(history.first().oldPrice, qint64(800));
    QCOMPARE(history.first().newPrice, qint64(850));
    QCOMPARE(history.at(1).newPrice, qint64(1400));
    QCOMPARE(history.at(1).username, QStringLiteral("admin"));
    QVERIFY_EXCEPTION_THROWN(env.db.exec(QStringLiteral("DELETE FROM price_history")), Error);
}

void TstProducts::barcodesAreUnique()
{
    test::Env env;
    env.setUpShop();
    ProductService &ps = env.services().products;
    const qint64 a = ps.save(hammer(env));
    Product other = hammer(env);
    other.name = QStringLiteral("Saw");
    const qint64 b = ps.save(other);
    ps.addBarcode(a, QStringLiteral("4006381333931"));
    QVERIFY_EXCEPTION_THROWN(ps.addBarcode(b, QStringLiteral("4006381333931")), Error);
    QVERIFY_EXCEPTION_THROWN(ps.addBarcode(b, QStringLiteral("4006381333932")), Error); // check digit
    QCOMPARE(ps.idForBarcode(QStringLiteral("4006381333931")), a);
    const QString inStore = ps.addInStoreBarcode(b);
    QCOMPARE(ps.idForBarcode(inStore), b);
    QCOMPARE(ps.product(b).barcodes.size(), 2);
    // Numbers are never reused, even after a code is removed.
    ps.removeBarcode(inStore);
    QVERIFY(ps.addInStoreBarcode(b) != inStore);
    QCOMPARE(ps.idForBarcode(inStore), qint64(0));
}

void TstProducts::searches()
{
    test::Env env;
    env.setUpShop();
    ProductService &ps = env.services().products;
    Product p = hammer(env);
    p.barcodes << QStringLiteral("4006381333931");
    const qint64 hammerId = ps.save(p);
    Product saw = hammer(env);
    saw.code = QStringLiteral("SAW-1");
    saw.name = QStringLiteral("Hand saw 100%");
    const qint64 sawId = ps.save(saw);
    QCOMPARE(ps.search(QStringLiteral("4006381333931")).first().id, hammerId); // barcode
    QCOMPARE(ps.search(QStringLiteral("saw-1")).first().id, sawId);           // code, any capitals
    QCOMPARE(ps.search(QStringLiteral("HAMM")).size(), 1);
    QCOMPARE(ps.search(QStringLiteral("100%")).size(), 1); // % is a character, not a wildcard
    QCOMPARE(ps.search(QStringLiteral("_")).size(), 0);
    ProductFilter f;
    f.text = QStringLiteral("333");
    QCOMPARE(ps.products(f).size(), 1); // part of a barcode
    ps.setActive(sawId, false);
    QCOMPARE(ps.search(QStringLiteral("saw")).size(), 0);
    QCOMPARE(ps.search(QStringLiteral("saw"), 30, true).size(), 1);
}

void TstProducts::filtersByCategory()
{
    test::Env env;
    env.setUpShop();
    ListService &l = env.services().lists;
    ProductService &ps = env.services().products;
    const qint64 tools = l.addCategory(QStringLiteral("Tools"), 0);
    const qint64 hand = l.addCategory(QStringLiteral("Hand tools"), tools);
    const qint64 paint = l.addCategory(QStringLiteral("Paint"), 0);
    Product p = hammer(env);
    p.categoryId = hand;
    ps.save(p);
    p = hammer(env);
    p.name = QStringLiteral("Red paint");
    p.categoryId = paint;
    ps.save(p);
    ProductFilter f;
    f.categoryId = tools;
    QCOMPARE(ps.products(f).size(), 1);
    QCOMPARE(ps.products(f).first().categoryPath, QStringLiteral("Tools > Hand tools"));
    f.categoryId = paint;
    QCOMPARE(ps.products(f).first().name, QStringLiteral("Red paint"));
    // A category products use can't be deleted.
    QVERIFY_EXCEPTION_THROWN(l.removeCategory(paint), Error);
}

void TstProducts::deactivatesOrDeletes()
{
    test::Env env;
    env.setUpShop();
    ProductService &ps = env.services().products;
    Product p = hammer(env);
    p.sellingPrice = 0;
    p.costPrice = 0;
    const qint64 bare = ps.save(p); // no prices, so no price history
    ps.remove(bare);
    QVERIFY_EXCEPTION_THROWN(ps.product(bare), Error);
    const qint64 priced = ps.save(hammer(env));
    QVERIFY_EXCEPTION_THROWN(ps.remove(priced), Error);
    ps.setActive(priced, false);
    QVERIFY(ps.products().isEmpty());
    ProductFilter f;
    f.includeInactive = true;
    QCOMPARE(ps.products(f).size(), 1);
}

void TstProducts::decimalUnits()
{
    test::Env env;
    env.setUpShop();
    ProductService &ps = env.services().products;
    Product rope = hammer(env);
    rope.name = QStringLiteral("Rope");
    rope.unitId = unitId(env, "m");
    rope.reorderLevel = 12500;     // 12.5 m
    rope.reorderQuantity = 50000;  // 50 m
    const qint64 id = ps.save(rope);
    QCOMPARE(ps.product(id).unitDecimals, 2);
    QCOMPARE(formatQuantity(ps.product(id).reorderLevel), QStringLiteral("12.5"));
    rope = ps.product(id);
    rope.reorderLevel = 12505; // 12.505 m: too many decimals for metres
    QVERIFY_EXCEPTION_THROWN(ps.save(rope), Error);
}

void TstProducts::clerksOnlyRead()
{
    test::Env env;
    env.setUpShop();
    const qint64 id = env.services().products.save(hammer(env));
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    ProductService &ps = env.services().products;
    QCOMPARE(ps.products().size(), 1);
    Product p = ps.product(id);
    p.sellingPrice = 1;
    QVERIFY_EXCEPTION_THROWN(ps.save(p), Error);
    QVERIFY_EXCEPTION_THROWN(ps.addInStoreBarcode(id), Error);
    QVERIFY_EXCEPTION_THROWN(ps.setActive(id, false), Error);
}

QTEST_GUILESS_MAIN(TstProducts)
#include "tst_products.moc"

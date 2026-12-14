// Buying (build step 4): suppliers, purchase orders, purchases, payables, supplier payments, returns to suppliers
// and statements. Every scenario ends by checking the invariants.

#include "error.h"
#include "testsupport.h"

#include <QtTest>

using namespace sm;

namespace {

const qint64 kOne = 1000;

qint64 rate(const char *text)
{
    qint64 r = 0;
    parseRate(QString::fromLatin1(text), &r);
    return r;
}

qint64 addSupplier(test::Env &env, const QString &name, const QString &currency = QStringLiteral("USD"), int terms = 30)
{
    Supplier s;
    s.name = name;
    s.currency = currency;
    s.paymentTerms = terms;
    return env.services().suppliers.save(s);
}

qint64 addProduct(test::Env &env, const QString &name, const char *unit = "pcs")
{
    Product p;
    p.code = env.services().products.nextCode();
    p.name = name;
    for (const Unit &u : env.services().lists.units()) {
        if (u.symbol == QLatin1String(unit))
            p.unitId = u.id;
    }
    p.sellingPrice = 2000;
    p.costPrice = 800;
    return env.services().products.save(p);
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

PurchaseInput purchaseOf(qint64 supplier, const QList<GoodsLineInput> &lines, const QDate &date = QDate())
{
    PurchaseInput p;
    p.supplierId = supplier;
    p.receivedDate = date;
    p.invoiceDate = date;
    p.lines = lines;
    return p;
}

qint64 bank(test::Env &env)
{
    for (const MoneyAccount &a : env.services().money.accounts()) {
        if (a.kind == AccountKind::Bank)
            return a.id;
    }
    return 0;
}

qint64 pay(test::Env &env, qint64 supplier, qint64 account, qint64 amount, const QString &currency = QStringLiteral("USD"),
           const QList<qint64> &chosen = QList<qint64>())
{
    SupplierPaymentInput p;
    p.supplierId = supplier;
    p.date = env.clock.today();
    p.accountId = account;
    p.accountAmount = amount;
    p.currency = currency;
    p.purchaseIds = chosen;
    return env.services().payables.pay(p);
}

void sell(test::Env &env, qint64 product, qint64 quantity)
{
    Transaction tx(env.db);
    env.services().stock.issue(product, env.services().lists.shopLocation(), env.clock.today(), MovementKind::Sale,
                               quantity, QStringLiteral("test"), 0, true);
    tx.commit();
}

qint64 returnReason(test::Env &env)
{
    return env.services().lists.items(ListKind::SupplierReturnReason).first().id;
}

// A supplier's balance in the home currency: what is owed less its credit (an empty list is nothing either way).
SupplierBalance balanceOf(test::Env &env, qint64 supplier, const QString &currency = QStringLiteral("USD"))
{
    for (const SupplierBalance &b : env.services().payables.balances(supplier)) {
        if (b.currency == currency)
            return b;
    }
    return SupplierBalance();
}

void checkInvariants(test::Env &env)
{
    const QStringList problems = test::invariantProblems(env.db);
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QStringLiteral("; "))));
}

} // namespace

class TstBuying : public QObject
{
    Q_OBJECT

private slots:
    void suppliersAndItems();
    void priceComparison();
    void purchaseAddsStockAndOwes();
    void discountAndChargesAreSpread();
    void foreignCurrencyAddsUpExactly();
    void buyingInPacks();
    void priceChangeAlerts();
    void paymentsPayTheOldestFirst();
    void paymentsPayChosenPurchasesFirst();
    void paymentsFromOtherCurrencies();
    void paymentsMadeWithThePurchase();
    void voidingAPayment();
    void reversingAPurchase();
    void returnsMakeCreditNotes();
    void returnOfAPaidPurchaseBecomesCredit();
    void refunds();
    void returningDamagedGoods();
    void reversingAReturn();
    void purchaseOrders();
    void ordersFromLowStock();
    void statements();
    void clerksDontBuy();
};

void TstBuying::suppliersAndItems()
{
    test::Env env;
    env.setUpShop();
    SupplierService &s = env.services().suppliers;
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    QVERIFY_EXCEPTION_THROWN(addSupplier(env, QStringLiteral("ACME")), Error);
    Supplier bad;
    bad.name = QStringLiteral("Nobody");
    bad.sells = false;
    QVERIFY_EXCEPTION_THROWN(s.save(bad), Error);
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    SupplierItem box;
    box.supplierId = acme;
    box.productId = hammer;
    box.packName = QStringLiteral("Box of 12");
    box.packSize = 12 * kOne;
    box.lastPrice = 2400;
    const qint64 item = s.saveItem(box);
    QCOMPARE(s.item(item).priceCurrency, QStringLiteral("USD"));
    QVERIFY_EXCEPTION_THROWN(s.saveItem(box), Error); // the same pack again
    box.packSize = 1500;                              // 1.5 pieces
    QVERIFY_EXCEPTION_THROWN(s.saveItem(box), Error);
    QCOMPARE(s.items(acme).size(), 1);
    Product p = env.services().products.product(hammer);
    p.supplierId = acme;
    env.services().products.save(p);
    QCOMPARE(env.services().products.product(hammer).supplierName, QStringLiteral("Acme"));
}

void TstBuying::priceComparison()
{
    test::Env env;
    env.setUpShop();
    env.services().currencies.addCurrency(commonCurrency(QStringLiteral("EUR")), false);
    env.services().currencies.setRate(QStringLiteral("EUR"), env.clock.today(), rate("1.10"));
    const qint64 a = addSupplier(env, QStringLiteral("A"));
    const qint64 b = addSupplier(env, QStringLiteral("B"), QStringLiteral("EUR"));
    const qint64 rope = addProduct(env, QStringLiteral("Rope"), "m");
    SupplierItem i;
    i.supplierId = a;
    i.productId = rope;
    i.packSize = 50 * kOne; // a 50 m reel for 60.00: 1.20 a metre
    i.lastPrice = 6000;
    env.services().suppliers.saveItem(i);
    i.supplierId = b;
    i.packSize = kOne; // €1.00 a metre: 1.10
    i.lastPrice = 100;
    env.services().suppliers.saveItem(i);
    const QList<PriceComparison> c = env.services().suppliers.priceComparison(rope);
    QCOMPARE(c.size(), 2);
    QCOMPARE(c.at(0).item.supplierName, QStringLiteral("B"));
    QCOMPARE(c.at(0).homeUnitPrice, qint64(110));
    QCOMPARE(c.at(1).homeUnitPrice, qint64(120));
}

void TstBuying::purchaseAddsStockAndOwes()
{
    test::Env env;
    env.setUpShop();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    PurchaseInput in = purchaseOf(acme, {units(hammer, 10, 800)});
    in.invoiceNumber = QStringLiteral("INV-7");
    const qint64 id = env.services().purchases.post(in);
    const Purchase p = env.services().purchases.purchase(id);
    QVERIFY(p.number.startsWith(QStringLiteral("P-2026-")));
    QCOMPARE(p.total, qint64(8000));
    QCOMPARE(p.outstanding, qint64(8000));
    QCOMPARE(p.dueDate, env.clock.today().addDays(30));
    QCOMPARE(env.services().stock.position(hammer).quantity, 10 * kOne);
    QCOMPARE(env.services().stock.position(hammer).value, qint64(8000));
    // The supplier's item and its last price
    const qint64 item = env.services().suppliers.findItem(acme, hammer, kOne);
    QVERIFY(item != 0);
    QCOMPARE(env.services().suppliers.item(item).lastPrice, qint64(800));
    // What is owed
    QCOMPARE(env.services().payables.openPurchases().size(), 1);
    QCOMPARE(balanceOf(env, acme).balance(), qint64(8000));
    MovementFilter f;
    f.productId = hammer;
    QCOMPARE(env.services().stock.movements(f).first().documentNumber, p.number);
    QVERIFY_EXCEPTION_THROWN(env.db.exec(QStringLiteral("UPDATE purchase_lines SET quantity = 1")), Error);
    checkInvariants(env);
}

void TstBuying::discountAndChargesAreSpread()
{
    test::Env env;
    env.setUpShop();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 a = addProduct(env, QStringLiteral("A"));
    const qint64 b = addProduct(env, QStringLiteral("B"));
    PurchaseInput in = purchaseOf(acme, {units(a, 10, 1000), units(b, 5, 1000)});
    in.discount = 1500;
    in.charges = 600;
    const Purchase preview = env.services().purchases.preview(in);
    QCOMPARE(preview.goodsTotal, qint64(15000));
    QCOMPARE(preview.total, qint64(14100));
    QCOMPARE(preview.lines.at(0).discountShare, qint64(1000));
    QCOMPARE(preview.lines.at(1).discountShare, qint64(500));
    QCOMPARE(preview.lines.at(0).chargesShare, qint64(400));
    QCOMPARE(preview.lines.at(0).netTotal, qint64(9400));
    QCOMPARE(preview.lines.at(1).netTotal, qint64(4700));
    env.services().purchases.post(in);
    QCOMPARE(env.services().stock.position(a).value, qint64(9400)); // 9.40 each, the discount and charges in
    QCOMPARE(env.services().stock.unitCost(a), qint64(940));
    in.discount = 20000;
    QVERIFY_EXCEPTION_THROWN(env.services().purchases.preview(in), Error);
    checkInvariants(env);
}

void TstBuying::foreignCurrencyAddsUpExactly()
{
    test::Env env;
    env.setUpShop();
    env.services().currencies.addCurrency(commonCurrency(QStringLiteral("EUR")), false);
    const qint64 euro = addSupplier(env, QStringLiteral("Euro Co"), QStringLiteral("EUR"));
    const qint64 a = addProduct(env, QStringLiteral("A"));
    const qint64 b = addProduct(env, QStringLiteral("B"));
    const qint64 c = addProduct(env, QStringLiteral("C"));
    PurchaseInput in = purchaseOf(euro, {units(a, 1, 1000), units(b, 1, 1000), units(c, 1, 1000)});
    QVERIFY_EXCEPTION_THROWN(env.services().purchases.post(in), Error); // no rate yet
    env.services().currencies.setRate(QStringLiteral("EUR"), env.clock.today(), rate("1.1111"));
    const Purchase p = env.services().purchases.purchase(env.services().purchases.post(in));
    QCOMPARE(p.homeTotal, qint64(3333)); // €30.00 at 1.1111 = 33.333
    QCOMPARE(p.lines.at(0).homeValue + p.lines.at(1).homeValue + p.lines.at(2).homeValue, qint64(3333));
    // A rate typed for this purchase (the bank's) wins.
    in.rate = rate("1.2");
    QCOMPARE(env.services().purchases.preview(in).homeTotal, qint64(3600));
    checkInvariants(env);
}

void TstBuying::buyingInPacks()
{
    test::Env env;
    env.setUpShop();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 screws = addProduct(env, QStringLiteral("Screws"));
    GoodsLineInput l;
    l.productId = screws;
    l.packSize = 12 * kOne; // a box of 12
    l.packs = 2500;         // 2.5 boxes
    l.packPrice = 2400;     // 24.00 a box
    const qint64 id = env.services().purchases.post(purchaseOf(acme, {l}));
    const Purchase p = env.services().purchases.purchase(id);
    QCOMPARE(p.lines.first().quantity, 30 * kOne);
    QCOMPARE(p.total, qint64(6000));
    QCOMPARE(env.services().stock.unitCost(screws), qint64(200));
    l.packSize = 3 * kOne;
    l.packs = 1500; // 4.5 screws
    QVERIFY_EXCEPTION_THROWN(env.services().purchases.preview(purchaseOf(acme, {l})), Error);
    checkInvariants(env);
}

void TstBuying::priceChangeAlerts()
{
    test::Env env;
    env.setUpShop();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    env.services().purchases.post(purchaseOf(acme, {units(hammer, 1, 800)}));
    const Purchase up = env.services().purchases.preview(purchaseOf(acme, {units(hammer, 1, 880)}));
    QCOMPARE(up.lines.first().priceChange, qint64(1000)); // +10%
    QVERIFY(up.lines.first().hasPriceChange);
    env.services().purchases.post(purchaseOf(acme, {units(hammer, 1, 880)}));
    const Purchase small = env.services().purchases.preview(purchaseOf(acme, {units(hammer, 1, 900)}));
    QVERIFY(!small.lines.first().hasPriceChange); // 2.3%
    QCOMPARE(env.services().purchases.priceChanges(env.clock.today()).size(), 1);
    env.services().purchases.setPriceAlertThreshold(100); // 1%
    QCOMPARE(env.services().purchases.preview(purchaseOf(acme, {units(hammer, 1, 900)})).lines.first().hasPriceChange,
             true);
}

void TstBuying::paymentsPayTheOldestFirst()
{
    test::Env env;
    env.setUpShop();
    PayablesService &pay_ = env.services().payables;
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    const qint64 a = env.services().purchases.post(purchaseOf(acme, {units(hammer, 10, 1000)}, env.clock.today().addDays(-10)));
    const qint64 b = env.services().purchases.post(purchaseOf(acme, {units(hammer, 5, 1000)}, env.clock.today().addDays(-5)));
    pay(env, acme, bank(env), 12000);
    QCOMPARE(pay_.outstanding(a), qint64(0));
    QCOMPARE(pay_.outstanding(b), qint64(3000));
    pay(env, acme, bank(env), 5000); // 20.00 more than is owed
    QCOMPARE(pay_.outstanding(b), qint64(0));
    QCOMPARE(balanceOf(env, acme).credit, qint64(2000));
    // The credit is used at once on the next purchase.
    const qint64 c = env.services().purchases.post(purchaseOf(acme, {units(hammer, 1, 1500)}));
    QCOMPARE(pay_.outstanding(c), qint64(0));
    QCOMPARE(balanceOf(env, acme).credit, qint64(500));
    QCOMPARE(balanceOf(env, acme).balance(), qint64(-500));
    QCOMPARE(env.services().money.account(bank(env)).balance, qint64(-17000));
    QVERIFY(pay_.payments(acme).first().number.startsWith(QStringLiteral("SP-")));
    checkInvariants(env);
}

void TstBuying::paymentsPayChosenPurchasesFirst()
{
    test::Env env;
    env.setUpShop();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    const qint64 a = env.services().purchases.post(purchaseOf(acme, {units(hammer, 10, 1000)}, env.clock.today().addDays(-10)));
    const qint64 b = env.services().purchases.post(purchaseOf(acme, {units(hammer, 5, 1000)}));
    pay(env, acme, bank(env), 3000, QStringLiteral("USD"), {b});
    QCOMPARE(env.services().payables.outstanding(a), qint64(10000));
    QCOMPARE(env.services().payables.outstanding(b), qint64(2000));
    checkInvariants(env);
}

void TstBuying::paymentsFromOtherCurrencies()
{
    // The worked example of FR-P3: home USD, 1 EUR = 1.10 USD, a purchase of €100.00.
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    s.currencies.addCurrency(commonCurrency(QStringLiteral("EUR")), true);
    s.currencies.setRate(QStringLiteral("EUR"), env.clock.today(), rate("1.10"));
    const qint64 euroCo = addSupplier(env, QStringLiteral("Euro Co"), QStringLiteral("EUR"));
    const qint64 p = addProduct(env, QStringLiteral("Lamp"));
    const qint64 id = s.purchases.post(purchaseOf(euroCo, {units(p, 10, 1000)}));
    QCOMPARE(s.purchases.purchase(id).homeTotal, qint64(11000));
    // $55.00 from the dollar drawer pays off €50.00 at the rates.
    const qint64 usdDrawer = s.money.cashDrawer(QStringLiteral("USD"));
    const qint64 first = pay(env, euroCo, usdDrawer, 5500, QStringLiteral("EUR"));
    QCOMPARE(s.payables.payment(first).amount, qint64(5000));
    QCOMPARE(s.payables.payment(first).rate, rate("1.10"));
    // €20.00 from the euro drawer
    pay(env, euroCo, s.money.cashDrawer(QStringLiteral("EUR")), 2000, QStringLiteral("EUR"));
    // $30.00 from the bank, which the supplier agrees pays off €25.00: 1 EUR = 1.20 USD for that payment.
    SupplierPaymentInput third;
    third.supplierId = euroCo;
    third.date = env.clock.today();
    third.accountId = bank(env);
    third.accountAmount = 3000;
    third.currency = QStringLiteral("EUR");
    third.agreedAmount = 2500;
    qint64 amount = 0;
    qint64 r = 0;
    qint64 home = 0;
    s.payables.preview(third, &amount, &r, &home);
    QCOMPARE(amount, qint64(2500));
    QCOMPARE(r, rate("1.2"));
    QCOMPARE(home, qint64(3000));
    s.payables.pay(third);
    QCOMPARE(s.payables.outstanding(id), qint64(500)); // €5.00 still owed
    QCOMPARE(s.money.account(usdDrawer).balance, qint64(-5500));
    QCOMPARE(s.money.account(s.money.cashDrawer(QStringLiteral("EUR"))).balance, qint64(-2000));
    // With no rate for the account's currency on a day, the payment can't be worked out.
    third.date = env.clock.today().addDays(-30);
    third.accountId = s.money.cashDrawer(QStringLiteral("EUR"));
    third.currency = QStringLiteral("USD");
    third.agreedAmount = 0;
    QVERIFY_EXCEPTION_THROWN(s.payables.preview(third, &amount, &r, &home), Error);
    checkInvariants(env);
}

void TstBuying::paymentsMadeWithThePurchase()
{
    test::Env env;
    env.setUpShop();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    PurchaseInput in = purchaseOf(acme, {units(hammer, 10, 1000)});
    SupplierPaymentInput cash;
    cash.accountId = env.services().money.cashDrawer(QStringLiteral("USD"));
    cash.accountAmount = 3000;
    SupplierPaymentInput transfer;
    transfer.accountId = bank(env);
    transfer.accountAmount = 5000;
    in.payments << cash << transfer;
    const qint64 id = env.services().purchases.post(in);
    QCOMPARE(env.services().payables.outstanding(id), qint64(2000));
    QCOMPARE(env.services().payables.payments(acme).size(), 2);
    checkInvariants(env);
}

void TstBuying::voidingAPayment()
{
    test::Env env;
    env.setUpShop();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    const qint64 a = env.services().purchases.post(purchaseOf(acme, {units(hammer, 10, 1000)}, env.clock.today().addDays(-3)));
    const qint64 b = env.services().purchases.post(purchaseOf(acme, {units(hammer, 5, 1000)}));
    const qint64 payment = pay(env, acme, bank(env), 12000);
    QVERIFY_EXCEPTION_THROWN(env.services().payables.voidPayment(payment, QString()), Error);
    env.services().payables.voidPayment(payment, QStringLiteral("typed twice"));
    QCOMPARE(env.services().payables.outstanding(a), qint64(10000));
    QCOMPARE(env.services().payables.outstanding(b), qint64(5000));
    QCOMPARE(env.services().money.account(bank(env)).balance, qint64(0));
    QVERIFY(env.services().payables.payment(payment).voided);
    QVERIFY_EXCEPTION_THROWN(env.services().payables.voidPayment(payment, QStringLiteral("again")), Error);
    checkInvariants(env);
}

void TstBuying::reversingAPurchase()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    const qint64 saw = addProduct(env, QStringLiteral("Saw"));
    // Once some of its stock has gone out, a purchase can't be reversed.
    const qint64 other = addSupplier(env, QStringLiteral("Other"));
    const qint64 used = s.purchases.post(purchaseOf(other, {units(hammer, 10, 1000)}));
    sell(env, hammer, kOne);
    QVERIFY_EXCEPTION_THROWN(s.purchases.reverse(used, QStringLiteral("wrong")), Error);
    // An open purchase, then a paid one, which is reversed: its payment becomes credit and pays the open one.
    const qint64 open = s.purchases.post(purchaseOf(acme, {units(saw, 3, 1000)}));
    PurchaseInput paid = purchaseOf(acme, {units(saw, 5, 1000)});
    SupplierPaymentInput transfer;
    transfer.accountId = bank(env);
    transfer.accountAmount = 5000;
    paid.payments << transfer;
    const qint64 wrong = s.purchases.post(paid);
    QCOMPARE(s.payables.outstanding(wrong), qint64(0));
    QVERIFY_EXCEPTION_THROWN(s.purchases.reverse(wrong, QString()), Error);
    s.purchases.reverse(wrong, QStringLiteral("typed the wrong supplier"));
    QVERIFY(s.purchases.purchase(wrong).reversed);
    QCOMPARE(s.stock.position(saw).quantity, 3 * kOne);
    QCOMPARE(s.stock.position(saw).value, qint64(3000));
    QCOMPARE(s.payables.outstanding(open), qint64(0));
    QCOMPARE(balanceOf(env, acme).credit, qint64(2000));
    QVERIFY_EXCEPTION_THROWN(s.purchases.reverse(wrong, QStringLiteral("again")), Error);
    // With a return standing, it can't be reversed either.
    const qint64 returned = s.purchases.post(purchaseOf(acme, {units(saw, 2, 1000)}));
    SupplierReturnInput r;
    r.supplierId = acme;
    r.purchaseId = returned;
    r.reasonId = returnReason(env);
    SupplierReturnLineInput line;
    line.purchaseLineId = s.purchases.purchase(returned).lines.first().id;
    line.quantity = kOne;
    r.lines << line;
    const qint64 returnId = s.supplierReturns.post(r);
    QVERIFY_EXCEPTION_THROWN(s.purchases.reverse(returned, QStringLiteral("wrong")), Error);
    // Once the return is reversed, what it took out is back: the purchase can be reversed.
    s.supplierReturns.reverse(returnId, QStringLiteral("typed wrong"));
    s.purchases.reverse(returned, QStringLiteral("wrong"));
    QCOMPARE(s.stock.position(saw).quantity, 3 * kOne);
    checkInvariants(env);
}

void TstBuying::returnsMakeCreditNotes()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    const qint64 id = s.purchases.post(purchaseOf(acme, {units(hammer, 10, 800)}));
    const qint64 lineId = s.purchases.purchase(id).lines.first().id;
    QCOMPARE(s.supplierReturns.defaultCredit(lineId, 2 * kOne), qint64(1600));
    SupplierReturnInput r;
    r.supplierId = acme;
    r.purchaseId = id;
    r.reasonId = returnReason(env);
    SupplierReturnLineInput line;
    line.purchaseLineId = lineId;
    line.quantity = 2 * kOne;
    r.lines << line;
    const qint64 first = s.supplierReturns.post(r);
    QVERIFY(s.supplierReturns.supplierReturn(first).number.startsWith(QStringLiteral("RS-")));
    QCOMPARE(s.payables.outstanding(id), qint64(6400));
    QCOMPARE(s.stock.position(hammer).quantity, 8 * kOne);
    QCOMPARE(s.stock.position(hammer).value, qint64(6400));
    QCOMPARE(s.purchases.purchase(id).lines.first().returned, 2 * kOne);
    // More than is left is refused; the rest takes exactly what is left of the line's cost.
    r.lines.first().quantity = 9 * kOne;
    QVERIFY_EXCEPTION_THROWN(s.supplierReturns.post(r), Error);
    r.lines.first().quantity = 8 * kOne;
    s.supplierReturns.post(r);
    QCOMPARE(s.payables.outstanding(id), qint64(0));
    QCOMPARE(s.stock.position(hammer).value, qint64(0));
    // Without a reason, nothing.
    r.reasonId = 0;
    QVERIFY_EXCEPTION_THROWN(s.supplierReturns.post(r), Error);
    checkInvariants(env);
}

void TstBuying::returnOfAPaidPurchaseBecomesCredit()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    const qint64 id = s.purchases.post(purchaseOf(acme, {units(hammer, 10, 800)}));
    pay(env, acme, bank(env), 8000);
    SupplierReturnInput r;
    r.supplierId = acme;
    r.purchaseId = id;
    r.reasonId = returnReason(env);
    SupplierReturnLineInput line;
    line.purchaseLineId = s.purchases.purchase(id).lines.first().id;
    line.quantity = 2 * kOne;
    r.lines << line;
    s.supplierReturns.post(r);
    QCOMPARE(balanceOf(env, acme).credit, qint64(1600));
    const qint64 next = s.purchases.post(purchaseOf(acme, {units(hammer, 1, 1000)}));
    QCOMPARE(s.payables.outstanding(next), qint64(0));
    QCOMPARE(balanceOf(env, acme).credit, qint64(600));
    checkInvariants(env);
}

void TstBuying::refunds()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    const qint64 id = s.purchases.post(purchaseOf(acme, {units(hammer, 10, 800)}));
    SupplierReturnInput r;
    r.supplierId = acme;
    r.purchaseId = id;
    r.reasonId = returnReason(env);
    r.settlement = ReturnSettlement::Refund;
    r.refundAccountId = bank(env);
    SupplierReturnLineInput line;
    line.purchaseLineId = s.purchases.purchase(id).lines.first().id;
    line.quantity = 2 * kOne;
    r.lines << line;
    QVERIFY_EXCEPTION_THROWN(s.supplierReturns.post(r), Error); // the purchase still owes: a credit note instead
    pay(env, acme, bank(env), 8000);
    const qint64 refund = s.supplierReturns.post(r);
    QCOMPARE(s.money.account(bank(env)).balance, qint64(-8000 + 1600));
    QCOMPARE(balanceOf(env, acme).balance(), qint64(0)); // no credit left behind
    s.supplierReturns.reverse(refund, QStringLiteral("they kept them after all"));
    QCOMPARE(s.money.account(bank(env)).balance, qint64(-8000));
    QCOMPARE(s.stock.position(hammer).quantity, 10 * kOne);
    checkInvariants(env);
}

void TstBuying::returningDamagedGoods()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    const qint64 id = s.purchases.post(purchaseOf(acme, {units(hammer, 10, 800)}));
    s.damage.report(hammer, s.lists.shopLocation(), 2 * kOne, s.lists.items(ListKind::DamageReason).first().id,
                    QStringLiteral("cracked handles"));
    const qint64 report = s.damage.reports().first().id;
    s.damage.markForReturn(report);
    SupplierReturnInput r;
    r.supplierId = acme;
    r.purchaseId = id;
    r.reasonId = returnReason(env);
    SupplierReturnLineInput line;
    line.purchaseLineId = s.purchases.purchase(id).lines.first().id;
    line.quantity = 2 * kOne;
    line.damageReportId = report;
    r.lines << line;
    const qint64 returnId = s.supplierReturns.post(r);
    QCOMPARE(s.damage.damageReport(report).status, DamageStatus::Returned);
    QCOMPARE(s.stock.onHand(hammer, s.lists.damagedLocation()), qint64(0));
    QCOMPARE(s.stock.onHand(hammer, s.lists.shopLocation()), 8 * kOne);
    // Reversing brings the goods back to Damaged, waiting to go back again.
    s.supplierReturns.reverse(returnId, QStringLiteral("supplier refused them"));
    QCOMPARE(s.stock.onHand(hammer, s.lists.damagedLocation()), 2 * kOne);
    QCOMPARE(s.damage.damageReport(report).status, DamageStatus::ToReturn);
    checkInvariants(env);
}

void TstBuying::reversingAReturn()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    const qint64 id = s.purchases.post(purchaseOf(acme, {units(hammer, 10, 800)}));
    SupplierReturnInput r;
    r.supplierId = acme;
    r.purchaseId = id;
    r.reasonId = returnReason(env);
    SupplierReturnLineInput line;
    line.purchaseLineId = s.purchases.purchase(id).lines.first().id;
    line.quantity = 2 * kOne;
    r.lines << line;
    const qint64 returnId = s.supplierReturns.post(r);
    s.supplierReturns.reverse(returnId, QStringLiteral("mistake"));
    QCOMPARE(s.payables.outstanding(id), qint64(8000));
    QCOMPARE(s.stock.position(hammer).quantity, 10 * kOne);
    QCOMPARE(s.stock.position(hammer).value, qint64(8000));
    QVERIFY(s.supplierReturns.supplierReturn(returnId).reversed);
    QVERIFY_EXCEPTION_THROWN(s.supplierReturns.reverse(returnId, QStringLiteral("again")), Error);
    // Goods returned without their purchase need their credit typed.
    SupplierReturnInput loose;
    loose.supplierId = acme;
    loose.reasonId = returnReason(env);
    SupplierReturnLineInput looseLine;
    looseLine.productId = hammer;
    looseLine.quantity = kOne;
    loose.lines << looseLine;
    QVERIFY_EXCEPTION_THROWN(s.supplierReturns.post(loose), Error);
    loose.lines.first().credit = 750;
    s.supplierReturns.post(loose);
    QCOMPARE(s.payables.outstanding(id), qint64(8000 - 750)); // the credit goes to the open purchase
    checkInvariants(env);
}

void TstBuying::purchaseOrders()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    const qint64 rope = addProduct(env, QStringLiteral("Rope"), "m");
    OrderInput o;
    o.supplierId = acme;
    o.orderDate = env.clock.today();
    o.expectedDate = env.clock.today().addDays(7);
    o.lines << units(hammer, 10, 800) << units(rope, 20, 150);
    const qint64 id = s.purchases.createOrder(o);
    PurchaseOrder order = s.purchases.order(id);
    QVERIFY(order.number.startsWith(QStringLiteral("PO-")));
    QCOMPARE(order.total, qint64(8000 + 3000));
    // A draft can change; goods can't be received against it.
    o.lines.first() = units(hammer, 12, 800);
    s.purchases.updateOrder(id, o);
    order = s.purchases.order(id);
    PurchaseInput in = purchaseOf(acme, {units(hammer, 12, 800)});
    in.orderId = id;
    in.lines.first().orderLineId = order.lines.at(0).id;
    QVERIFY_EXCEPTION_THROWN(s.purchases.post(in), Error);
    s.purchases.sendOrder(id);
    QVERIFY_EXCEPTION_THROWN(s.purchases.updateOrder(id, o), Error);
    QVERIFY_EXCEPTION_THROWN(s.purchases.deleteOrder(id), Error);
    // Part of it arrives...
    GoodsLineInput ropePart = units(rope, 5, 150);
    ropePart.orderLineId = order.lines.at(1).id;
    in.lines << ropePart;
    s.purchases.post(in);
    QCOMPARE(s.purchases.order(id).status, OrderStatus::Partial);
    QCOMPARE(s.purchases.order(id).lines.at(1).outstanding(), 15 * kOne);
    // ...then the rest.
    PurchaseInput rest = purchaseOf(acme, {units(rope, 15, 150)});
    rest.orderId = id;
    rest.lines.first().orderLineId = order.lines.at(1).id;
    const qint64 second = s.purchases.post(rest);
    QCOMPARE(s.purchases.order(id).status, OrderStatus::Received);
    // Reversing the second delivery opens the order again.
    s.purchases.reverse(second, QStringLiteral("wrong reel"));
    QCOMPARE(s.purchases.order(id).status, OrderStatus::Partial);
    s.purchases.cancelOrder(id);
    QCOMPARE(s.purchases.order(id).status, OrderStatus::Cancelled);
    QVERIFY_EXCEPTION_THROWN(s.purchases.post(rest), Error);
    QVERIFY_EXCEPTION_THROWN(s.purchases.cancelOrder(id), Error);
    // A draft can be deleted.
    const qint64 draft = s.purchases.createOrder(o);
    s.purchases.deleteOrder(draft);
    QCOMPARE(s.purchases.orders().size(), 1);
    checkInvariants(env);
}

void TstBuying::ordersFromLowStock()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    const qint64 orphan = addProduct(env, QStringLiteral("No supplier"));
    Product p = s.products.product(hammer);
    p.supplierId = acme;
    p.reorderLevel = 5 * kOne;
    s.products.save(p);
    p = s.products.product(orphan);
    p.reorderLevel = 5 * kOne;
    s.products.save(p);
    SupplierItem box;
    box.supplierId = acme;
    box.productId = hammer;
    box.packSize = 12 * kOne;
    box.lastPrice = 9000;
    s.suppliers.saveItem(box);
    const QList<qint64> orders = s.purchases.ordersFromLowStock();
    QCOMPARE(orders.size(), 1); // the product without a supplier is left out
    const PurchaseOrder o = s.purchases.order(orders.first());
    QCOMPARE(o.lines.size(), 1);
    QCOMPARE(o.lines.first().packSize, 12 * kOne);
    QCOMPARE(o.lines.first().packs, kOne);          // 10 needed: one whole box of 12
    QCOMPARE(o.lines.first().quantity, 12 * kOne);
    QCOMPARE(o.lines.first().packPrice, qint64(9000));
    QCOMPARE(s.stock.lowStock().first().supplierName, QStringLiteral("Acme"));
}

void TstBuying::statements()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    const QDate today = env.clock.today();
    PurchaseInput first = purchaseOf(acme, {units(hammer, 10, 1000)}, today.addDays(-20));
    first.invoiceNumber = QStringLiteral("A-1");
    const qint64 a = s.purchases.post(first);
    SupplierPaymentInput p;
    p.supplierId = acme;
    p.date = today.addDays(-15);
    p.accountId = bank(env);
    p.accountAmount = 6000;
    p.currency = QStringLiteral("USD");
    s.payables.pay(p);
    s.purchases.post(purchaseOf(acme, {units(hammer, 5, 1000)}, today.addDays(-5)));
    SupplierReturnInput r;
    r.supplierId = acme;
    r.purchaseId = a;
    r.date = today.addDays(-3);
    r.reasonId = returnReason(env);
    SupplierReturnLineInput line;
    line.purchaseLineId = s.purchases.purchase(a).lines.first().id;
    line.quantity = kOne;
    r.lines << line;
    s.supplierReturns.post(r);
    const QList<SupplierStatement> st = s.payables.statement(acme, today.addDays(-10), today);
    QCOMPARE(st.size(), 1);
    QCOMPARE(st.first().opening, qint64(4000)); // 100.00 less 60.00 paid
    QCOMPARE(st.first().rows.size(), 2);
    QCOMPARE(st.first().rows.at(0).amount, qint64(5000));
    QCOMPARE(st.first().rows.at(1).amount, qint64(-1000));
    QCOMPARE(st.first().closing, qint64(8000));
    QCOMPARE(st.first().closing, balanceOf(env, acme).balance());
    // A purchase reversed today shows twice: itself, and its reversal.
    const qint64 c = s.purchases.post(purchaseOf(acme, {units(hammer, 1, 1000)}));
    s.purchases.reverse(c, QStringLiteral("duplicate"));
    const SupplierStatement after = s.payables.statement(acme, today, today).first();
    QCOMPARE(after.rows.size(), 2);
    QCOMPARE(after.rows.at(0).amount + after.rows.at(1).amount, qint64(0));
    QCOMPARE(after.closing, balanceOf(env, acme).balance());
    checkInvariants(env);
}

void TstBuying::clerksDontBuy()
{
    test::Env env;
    env.setUpShop();
    const qint64 acme = addSupplier(env, QStringLiteral("Acme"));
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"));
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QVERIFY_EXCEPTION_THROWN(env.services().purchases.post(purchaseOf(acme, {units(hammer, 1, 100)})), Error);
    QVERIFY_EXCEPTION_THROWN(pay(env, acme, bank(env), 100), Error);
    Supplier s;
    s.name = QStringLiteral("Other");
    QVERIFY_EXCEPTION_THROWN(env.services().suppliers.save(s), Error);
}

QTEST_GUILESS_MAIN(TstBuying)
#include "tst_buying.moc"

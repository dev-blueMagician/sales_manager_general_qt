// The options (build step 7): deliveries and couriers, consignment in, and e-shop commissions; and build step 10's
// courier fees, handovers and payouts in any currency. Every scenario ends by checking the invariants.

#include "db/database.h"
#include "db/migrations.h"
#include "error.h"
#include "testsupport.h"
#include "texts.h"

#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

using namespace sm;

namespace {

const qint64 kOne = 1000;
const QString kNone = QStringLiteral("(no error)");
const QString kNoField = QStringLiteral("(no field)");

qint64 addProduct(test::Env &env, const QString &name, qint64 price, qint64 units = 0, qint64 unitCost = 0,
                  qint64 categoryId = 0)
{
    Services &s = env.services();
    Product p;
    p.code = s.products.nextCode();
    p.name = name;
    for (const Unit &u : s.lists.units()) {
        if (u.symbol == QLatin1String("pcs"))
            p.unitId = u.id;
    }
    p.sellingPrice = price;
    p.costPrice = unitCost;
    p.categoryId = categoryId;
    const qint64 id = s.products.save(p);
    if (units > 0)
        s.stock.addOpeningStock(id, s.lists.shopLocation(), units * kOne, unitCost, env.clock.today());
    return id;
}

qint64 addCustomer(test::Env &env, const QString &name, const QString &address = QString())
{
    Customer c;
    c.name = name;
    c.address = address;
    return env.services().customers.save(c);
}

qint64 addCourier(test::Env &env, const QString &name, qint64 fee)
{
    Courier c;
    c.name = name;
    c.defaultFee = fee;
    return env.services().deliveries.saveCourier(c);
}

qint64 cashMethod(test::Env &env)
{
    for (const PaymentMethod &m : env.services().money.methods(true)) {
        if (m.type == MethodType::Cash)
            return m.id;
    }
    return 0;
}

SaleLineInput line(qint64 product, qint64 units, qint64 price = -1)
{
    SaleLineInput l;
    l.productId = product;
    l.quantity = units * kOne;
    l.price = price;
    return l;
}

SalePaymentInput cash(test::Env &env, qint64 amount)
{
    SalePaymentInput p;
    p.methodId = cashMethod(env);
    p.amount = amount;
    return p;
}

SaleInput deliverySale(qint64 customer, const QList<SaleLineInput> &lines, qint64 courier, qint64 fee)
{
    SaleInput s;
    s.customerId = customer;
    s.lines = lines;
    s.delivery.wanted = true;
    s.delivery.courierId = courier;
    s.delivery.fee = fee;
    return s;
}

qint64 drawer(test::Env &env)
{
    Services &s = env.services();
    return s.money.account(s.money.cashDrawer(QStringLiteral("USD"))).balance;
}

qint64 drawerId(test::Env &env)
{
    return env.services().money.cashDrawer(QStringLiteral("USD"));
}

qint64 shopStock(test::Env &env, qint64 product)
{
    return env.services().stock.onHand(product, env.services().lists.shopLocation());
}

qint64 returnReason(test::Env &env)
{
    return env.services().lists.items(ListKind::ReturnReason).first().id;
}

ReturnInput returnOf(test::Env &env, qint64 sale, qint64 saleLine, qint64 units)
{
    ReturnInput r;
    r.saleId = sale;
    ReturnLineInput l;
    l.saleLineId = saleLine;
    l.quantity = units * kOne;
    r.lines << l;
    r.reasonId = returnReason(env);
    return r;
}

DeliveryEndInput endWith(const QString &reason, bool keepAsCredit = false)
{
    DeliveryEndInput e;
    e.reason = reason;
    e.keepAsCredit = keepAsCredit;
    return e;
}

PayoutRule rule(PayoutKind kind, qint64 amount)
{
    PayoutRule r;
    r.set = true;
    r.kind = kind;
    r.amount = amount;
    return r;
}

qint64 addConsignor(test::Env &env, const QString &name, const PayoutRule &usual)
{
    Supplier s;
    s.name = name;
    s.sells = false;
    s.consigns = true;
    s.payoutRule = usual;
    return env.services().suppliers.save(s);
}

ConsignmentLineInput consigned(qint64 product, qint64 units, qint64 price = -1, qint64 minPrice = -2)
{
    ConsignmentLineInput l;
    l.productId = product;
    l.quantity = units * kOne;
    l.price = price;
    l.minPrice = minPrice;
    return l;
}

qint64 receiveConsigned(test::Env &env, qint64 consignor, const QList<ConsignmentLineInput> &lines)
{
    ConsignmentReceiptInput in;
    in.consignorId = consignor;
    in.lines = lines;
    return env.services().consignment.receive(in);
}

Commission percent(qint64 hundredths)
{
    Commission c;
    c.kind = CommissionKind::Percent;
    c.amount = hundredths;
    return c;
}

Commission fixedEach(qint64 amount)
{
    Commission c;
    c.kind = CommissionKind::Fixed;
    c.amount = amount;
    return c;
}

bool needsKey(const Sale &s, const QString &prefix)
{
    for (const ApprovalNeed &n : s.needs) {
        if (n.key.startsWith(prefix))
            return true;
    }
    return false;
}

template <typename F>
QString errorField(F f)
{
    try {
        f();
    } catch (const Error &e) {
        return e.field().isEmpty() ? kNoField : e.field();
    }
    return kNone;
}

void checkInvariants(test::Env &env)
{
    const QStringList problems = test::invariantProblems(env.db);
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QStringLiteral("; "))));
}

qint64 rate(const char *text)
{
    qint64 r = 0;
    parseRate(QString::fromLatin1(text), &r);
    return r;
}

// A second currency with no decimals and a cash drawer, at 0.33 today.
void addTestCurrency(test::Env &env)
{
    Services &s = env.services();
    Currency xts;
    xts.code = QStringLiteral("XTS");
    xts.name = QStringLiteral("Test money");
    xts.symbol = QStringLiteral("T");
    xts.decimals = 0;
    s.currencies.addCurrency(xts, true);
    s.currencies.setRate(QStringLiteral("XTS"), env.clock.today(), rate("0.33"));
}

qint64 balanceOf(test::Env &env, qint64 account)
{
    return env.services().money.account(account).balance;
}

qint64 bankAccount(test::Env &env)
{
    for (const MoneyAccount &a : env.services().money.accounts(true)) {
        if (a.kind == AccountKind::Bank)
            return a.id;
    }
    return 0;
}

QList<ReportCell> rowOf(const ReportTable &table, const QString &label)
{
    for (const QList<ReportCell> &row : table.rows) {
        if (!row.isEmpty() && row.first().text == label)
            return row;
    }
    return QList<ReportCell>();
}

} // namespace

class TstOptions : public QObject
{
    Q_OBJECT

private slots:
    void schemaChecksChanged();
    void couriers();
    void cashOnDelivery();
    void deliveryStatuses();
    void failedAndCancelledDeliveries();
    void consignmentReceipts();
    void sellingConsignedGoods();
    void payingConsignors();
    void consignedGoodsBackAndDamaged();
    void consignorStatementAndAgeing();
    void commissionRules();
    void eshopOrdersAndReturns();
    void payingEshops();
    void eshopDeliveryFails();
    // Build step 10 (FR-C10, FR-D4, FR-D5, FR-N3, D15, D16).
    void courierFeesAndPayments();
    void clerksPayCouriers();
    void handoverIntoAnyDrawer();
    void payingConsignorsInAnyCurrency();
    void upgradeLeavesOldFeesSettled();
    // Build step 11 (FR-D2, FR-D6, FR-D7, D18, D19).
    void walkInDeliveries();
    void deliveriesOnAccount();
    void shopPaysAndFeesInAnyCurrency();
    void upgradeKeepsOldDeliveries();
};

void TstOptions::schemaChecksChanged()
{
    test::Env env;
    env.setUpShop();
    // Migration 7 changed two CHECK constraints in place: the database is still sound and they hold.
    QCOMPARE(env.db.scalar(QStringLiteral("PRAGMA integrity_check")).toString(), QStringLiteral("ok"));
    QVERIFY(env.db.scalar(QStringLiteral("SELECT sql FROM sqlite_master WHERE name = 'sales'"))
                .toString()
                .contains(QStringLiteral("+ delivery_fee")));
    QVERIFY(env.db.scalar(QStringLiteral("SELECT sql FROM sqlite_master WHERE name = 'customer_allocations'"))
                .toString()
                .contains(QStringLiteral("'delivery'")));
    QVERIFY(errorField([&] {
                env.db.exec(QStringLiteral("INSERT INTO customer_allocations (source_type, source_id, amount, "
                                           "allocation_date, created_at) VALUES ('gift', 1, 1, '2026-12-07', "
                                           "'2026-12-07T10:00:00.000Z')"));
            })
            != kNone);
}

void TstOptions::couriers()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 fast = addCourier(env, QStringLiteral("Fast Bikes"), 300);
    QCOMPARE(s.deliveries.courier(fast).defaultFee, qint64(300));
    QCOMPARE(errorField([&] { addCourier(env, QStringLiteral("fast bikes"), 0); }), QStringLiteral("name"));
    QCOMPARE(errorField([&] { addCourier(env, QStringLiteral("  "), 0); }), QStringLiteral("name"));
    QCOMPARE(errorField([&] { addCourier(env, QStringLiteral("Slow"), -1); }), QStringLiteral("defaultFee"));

    // An inactive courier isn't chosen for a delivery.
    s.deliveries.setCourierActive(fast, false);
    QCOMPARE(s.deliveries.couriers(true).size(), 0);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann"), QStringLiteral("1 High St"));
    const qint64 kettle = addProduct(env, QStringLiteral("Kettle"), 3000, 5, 1000);
    QCOMPARE(errorField([&] { s.sales.post(deliverySale(ann, {line(kettle, 1)}, fast, 500)); }), QStringLiteral("courier"));
    s.deliveries.setCourierActive(fast, true);

    // Clerks don't change the list.
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QCOMPARE(errorField([&] { addCourier(env, QStringLiteral("Other"), 0); }), kNoField);
    checkInvariants(env);
}

void TstOptions::cashOnDelivery()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 fast = addCourier(env, QStringLiteral("Fast Bikes"), 300);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann"), QStringLiteral("1 High St"));
    const qint64 nowhere = addCustomer(env, QStringLiteral("Ben"));
    const qint64 kettle = addProduct(env, QStringLiteral("Kettle"), 3000, 5, 1000);

    // A delivery goes to the customer's address unless another is typed; a walk-in's address is typed (FR-D2, since
    // build step 11).
    SaleInput noCustomer = deliverySale(0, {line(kettle, 1)}, fast, 500);
    QCOMPARE(errorField([&] { s.sales.preview(noCustomer); }), QStringLiteral("deliveryAddress"));
    QCOMPARE(errorField([&] { s.sales.preview(deliverySale(nowhere, {line(kettle, 1)}, fast, 500)); }),
             QStringLiteral("deliveryAddress"));

    // Nothing is paid at the counter: the courier collects the whole total, the fee included.
    const qint64 saleId = s.sales.post(deliverySale(ann, {line(kettle, 2)}, fast, 500));
    const Sale sale = s.sales.sale(saleId);
    QCOMPARE(sale.total, qint64(6500));
    QCOMPARE(sale.deliveryFee, qint64(500));
    QCOMPARE(sale.outstanding, qint64(6500));
    QCOMPARE(sale.delivery.address, QStringLiteral("1 High St"));
    QCOMPARE(sale.delivery.courierFee, qint64(300));
    QCOMPARE(shopStock(env, kettle), 3 * kOne);
    const qint64 id = s.deliveries.deliveryForSale(saleId);
    QVERIFY(id != 0);
    QCOMPARE(s.deliveries.deliveries().size(), 1);
    QCOMPARE(s.deliveries.delivery(id).toCollect, qint64(6500));

    // Goods on their way don't come back by a return.
    QCOMPARE(errorField([&] { s.returns.post(returnOf(env, saleId, sale.lines.first().id, 1)); }), QStringLiteral("sale"));

    s.deliveries.sendOut(id);
    s.deliveries.markDelivered(id);
    Delivery d = s.deliveries.delivery(id);
    QCOMPARE(d.status, DeliveryStatus::Delivered);
    QCOMPARE(d.collected, qint64(6500));
    QCOMPARE(d.held(), qint64(6500));
    QCOMPARE(s.sales.sale(saleId).outstanding, qint64(0));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(0));
    bool collected = false;
    for (const CustomerHistoryRow &row : s.customers.history(ann).rows)
        collected = collected || (row.kind == QLatin1String("delivery") && row.amount == -6500);
    QVERIFY(collected);
    QCOMPARE(s.customers.history(ann).totalSpent, qint64(6500));
    // The courier holds the cash until the handover; the drawer hasn't got it.
    const QList<CourierCash> held = s.deliveries.cashHeld();
    QCOMPARE(held.size(), 1);
    QCOMPARE(held.first().held, qint64(6500));
    QCOMPARE(held.first().since, env.clock.today());
    QCOMPARE(s.deliveries.courier(fast).held, qint64(6500));

    // The handover puts the cash into the drawer, less the courier's fee kept out of it.
    const qint64 before = drawer(env);
    HandoverInput h;
    h.courierId = fast;
    const qint64 handover = s.deliveries.handOver(h);
    QVERIFY(s.deliveries.handover(handover).number.startsWith(QStringLiteral("HO-2026-")));
    QCOMPARE(s.deliveries.handover(handover).feeTaken, qint64(300));
    QCOMPARE(s.deliveries.handover(handover).lines.size(), 1);
    QCOMPARE(drawer(env), before + 6200);
    const QList<AccountEntry> entries = s.money.entries(drawerId(env));
    QCOMPARE(entries.at(entries.size() - 2).kind, QStringLiteral("handover"));
    QCOMPARE(entries.last().kind, QStringLiteral("courierFee"));
    QCOMPARE(entries.last().documentNumber, s.deliveries.handover(handover).number);
    QVERIFY(s.deliveries.cashHeld().isEmpty());
    QCOMPARE(s.deliveries.delivery(id).handedOver, qint64(6500));
    QCOMPARE(errorField([&] { s.deliveries.handOver(h); }), QStringLiteral("deliveries"));

    // A handover made by mistake is reversed: the courier holds the cash again.
    QCOMPARE(errorField([&] { s.deliveries.reverseHandover(handover, QString()); }), QStringLiteral("reason"));
    s.deliveries.reverseHandover(handover, QStringLiteral("Counted wrong"));
    QCOMPARE(drawer(env), before);
    QCOMPARE(s.deliveries.courier(fast).held, qint64(6500));
    h.feeTaken = 7000;
    QCOMPARE(errorField([&] { s.deliveries.handOver(h); }), QStringLiteral("feeTaken"));
    h.feeTaken = 0;
    s.deliveries.handOver(h);
    QCOMPARE(drawer(env), before + 6500);

    // A delivered sale takes returns like any other; the delivery fee stays.
    const CustomerReturn r = s.returns.preview(returnOf(env, saleId, sale.lines.first().id, 1));
    QCOMPARE(r.value, qint64(3000));
    QCOMPARE(r.deliveryFee, qint64(0));

    // Part paid at the counter: the courier collects the rest.
    SaleInput part = deliverySale(ann, {line(kettle, 1)}, fast, 500);
    part.payments << cash(env, 1000);
    const qint64 partId = s.sales.post(part);
    const qint64 partDelivery = s.deliveries.deliveryForSale(partId);
    QCOMPARE(s.deliveries.delivery(partDelivery).toCollect, qint64(2500));
    s.deliveries.sendOut(partDelivery);
    s.deliveries.markDelivered(partDelivery);
    QCOMPARE(s.deliveries.delivery(partDelivery).collected, qint64(2500));
    checkInvariants(env);
}

void TstOptions::deliveryStatuses()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 fast = addCourier(env, QStringLiteral("Fast Bikes"), 300);
    const qint64 slow = addCourier(env, QStringLiteral("Slow Vans"), 200);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann"), QStringLiteral("1 High St"));
    const qint64 kettle = addProduct(env, QStringLiteral("Kettle"), 3000, 5, 1000);

    // Waiting without a courier; one is chosen when it goes out, with their usual fee.
    const qint64 saleId = s.sales.post(deliverySale(ann, {line(kettle, 1)}, 0, 500));
    const qint64 id = s.deliveries.deliveryForSale(saleId);
    QCOMPARE(s.deliveries.delivery(id).courierFee, qint64(0));
    QCOMPARE(errorField([&] { s.deliveries.sendOut(id); }), QStringLiteral("courier"));
    QCOMPARE(errorField([&] { s.deliveries.markDelivered(id); }), kNoField);
    s.deliveries.sendOut(id, slow);
    Delivery d = s.deliveries.delivery(id);
    QCOMPARE(d.status, DeliveryStatus::Out);
    QCOMPARE(d.courierName, QStringLiteral("Slow Vans"));
    QCOMPARE(d.courierFee, qint64(200));
    QCOMPARE(d.outDate, env.clock.today());

    // Changed while open: a courier is needed once it is out.
    DeliveryChange c;
    c.courierId = 0;
    c.address = QStringLiteral("2 Low St");
    c.courierFee = 250;
    QCOMPARE(errorField([&] { s.deliveries.change(id, c); }), QStringLiteral("courier"));
    c.courierId = fast;
    c.address = QStringLiteral("  ");
    QCOMPARE(errorField([&] { s.deliveries.change(id, c); }), QStringLiteral("deliveryAddress"));
    c.address = QStringLiteral("2 Low St");
    s.deliveries.change(id, c);
    QCOMPARE(s.deliveries.delivery(id).address, QStringLiteral("2 Low St"));
    QCOMPARE(s.deliveries.delivery(id).courierId, fast);

    // Back from the courier to waiting; then the sale can still be voided, which cancels the delivery.
    s.deliveries.backToWaiting(id);
    QCOMPARE(s.deliveries.delivery(id).status, DeliveryStatus::Waiting);
    QVERIFY(!s.deliveries.delivery(id).outDate.isValid());
    s.deliveries.sendOut(id);
    QCOMPARE(errorField([&] { s.sales.voidSale(saleId, QStringLiteral("Wrong")); }), kNoField);
    s.deliveries.backToWaiting(id);
    s.sales.voidSale(saleId, QStringLiteral("Wrong"));
    QCOMPARE(s.deliveries.delivery(id).status, DeliveryStatus::Cancelled);
    QCOMPARE(shopStock(env, kettle), 5 * kOne);
    QCOMPARE(errorField([&] { s.deliveries.change(id, c); }), kNoField);

    // Clerks run deliveries.
    const qint64 other = s.sales.post(deliverySale(ann, {line(kettle, 1)}, fast, 500));
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    const qint64 otherDelivery = s.deliveries.deliveryForSale(other);
    s.deliveries.sendOut(otherDelivery);
    s.deliveries.markDelivered(otherDelivery);
    HandoverInput h;
    h.courierId = fast;
    const qint64 handover = s.deliveries.handOver(h);
    QCOMPARE(errorField([&] { s.deliveries.reverseHandover(handover, QStringLiteral("No")); }), kNoField);
    DeliveryFilter all;
    all.status = DeliveryFilter::All;
    QCOMPARE(s.deliveries.deliveries(all).size(), 2);
    QCOMPARE(s.deliveries.deliveries().size(), 0);
    checkInvariants(env);
}

void TstOptions::failedAndCancelledDeliveries()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 fast = addCourier(env, QStringLiteral("Fast Bikes"), 300);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann"), QStringLiteral("1 High St"));
    const qint64 kettle = addProduct(env, QStringLiteral("Kettle"), 3000, 5, 1000);
    const qint64 before = drawer(env);

    // Paid at the counter, then it fails: the goods come back and everything paid is refunded, the fee too.
    SaleInput paid = deliverySale(ann, {line(kettle, 2)}, fast, 500);
    paid.payments << cash(env, 6500);
    const qint64 saleId = s.sales.post(paid);
    QCOMPARE(drawer(env), before + 6500);
    const qint64 id = s.deliveries.deliveryForSale(saleId);
    QCOMPARE(errorField([&] { s.deliveries.fail(id, endWith(QStringLiteral("Not home"))); }), kNoField);
    s.deliveries.sendOut(id);
    QCOMPARE(errorField([&] { s.deliveries.cancel(id, endWith(QStringLiteral("Changed mind"))); }), kNoField);
    QCOMPARE(errorField([&] { s.deliveries.fail(id, endWith(QStringLiteral(" "))); }), QStringLiteral("reason"));
    const qint64 returnId = s.deliveries.fail(id, endWith(QStringLiteral("Not home")));
    const CustomerReturn r = s.returns.customerReturn(returnId);
    QCOMPARE(r.value, qint64(6500));
    QCOMPARE(r.deliveryFee, qint64(500));
    QCOMPARE(r.deliveryId, id);
    QCOMPARE(r.refunded, qint64(6500));
    QCOMPARE(r.note, QStringLiteral("Not home"));
    QCOMPARE(drawer(env), before);
    QCOMPARE(shopStock(env, kettle), 5 * kOne);
    const Delivery d = s.deliveries.delivery(id);
    QCOMPARE(d.status, DeliveryStatus::Failed);
    QCOMPARE(d.returnId, returnId);
    QCOMPARE(d.reason, QStringLiteral("Not home"));
    QCOMPARE(errorField([&] { s.deliveries.backToWaiting(id); }), kNoField);
    // That return stays.
    QCOMPARE(errorField([&] { s.returns.voidReturn(returnId, QStringLiteral("Oops")); }), kNoField);

    // Cash on delivery, cancelled before it goes: what was owed is cancelled and nothing is refunded.
    const qint64 cod = s.sales.post(deliverySale(ann, {line(kettle, 1)}, fast, 500));
    const qint64 codDelivery = s.deliveries.deliveryForSale(cod);
    const CustomerReturn codReturn = s.returns.customerReturn(s.deliveries.cancel(codDelivery, endWith(QStringLiteral("Changed mind"))));
    QCOMPARE(codReturn.value, qint64(3500));
    QCOMPARE(codReturn.reducesOwed, qint64(3500));
    QCOMPARE(codReturn.refunded, qint64(0));
    QCOMPARE(s.sales.sale(cod).outstanding, qint64(0));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(0));
    QCOMPARE(s.deliveries.delivery(codDelivery).status, DeliveryStatus::Cancelled);

    // What was paid can stay on the customer's account.
    SaleInput prepaid = deliverySale(ann, {line(kettle, 1)}, fast, 500);
    prepaid.payments << cash(env, 3500);
    const qint64 kept = s.sales.post(prepaid);
    s.deliveries.cancel(s.deliveries.deliveryForSale(kept), endWith(QStringLiteral("Out of area"), true));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(3500));
    QCOMPARE(drawer(env), before + 3500);
    checkInvariants(env);
}

void TstOptions::consignmentReceipts()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 maker = addConsignor(env, QStringLiteral("Clay Studio"), rule(PayoutKind::ConsignorPercent, 6000));
    Supplier plain;
    plain.name = QStringLiteral("Wholesale Ltd");
    const qint64 wholesale = s.suppliers.save(plain);
    const qint64 vase = addProduct(env, QStringLiteral("Vase"), 5000);
    const qint64 own = addProduct(env, QStringLiteral("Mug"), 800, 10, 300);

    QCOMPARE(errorField([&] { receiveConsigned(env, wholesale, {consigned(vase, 3)}); }), QStringLiteral("consignor"));
    QCOMPARE(errorField([&] { receiveConsigned(env, maker, {consigned(own, 3)}); }), QStringLiteral("lines"));
    QCOMPARE(errorField([&] { receiveConsigned(env, maker, {consigned(vase, 3), consigned(vase, 1)}); }),
             QStringLiteral("lines"));

    // The goods come in at no value, at the price and lowest price agreed, by the consignor's usual rule.
    const qint64 receipt = receiveConsigned(env, maker, {consigned(vase, 3, 4000, 3500)});
    const ConsignmentReceipt r = s.consignment.receipt(receipt);
    QVERIFY(r.number.startsWith(QStringLiteral("CI-2026-")));
    QCOMPARE(r.lines.first().rule.kind, PayoutKind::ConsignorPercent);
    const Product p = s.products.product(vase);
    QCOMPARE(p.consignorId, maker);
    QCOMPARE(p.sellingPrice, qint64(4000));
    QCOMPARE(p.minPrice, qint64(3500));
    QCOMPARE(p.costPrice, qint64(0));
    QCOMPARE(shopStock(env, vase), 3 * kOne);
    QCOMPARE(s.stock.position(vase).value, qint64(0));
    QCOMPARE(s.consignment.owed(maker), qint64(0));
    QCOMPARE(s.consignment.goods(maker).first().onHand, 3 * kOne);

    // Another consignor's goods aren't received for this one; consigned goods aren't bought.
    const qint64 other = addConsignor(env, QStringLiteral("Glass Works"), rule(PayoutKind::ShopPercent, 3000));
    QCOMPARE(errorField([&] { receiveConsigned(env, other, {consigned(vase, 1)}); }), QStringLiteral("lines"));
    PurchaseInput buy;
    buy.supplierId = wholesale;
    GoodsLineInput g;
    g.productId = vase;
    g.packs = 2 * kOne;
    g.packPrice = 1000;
    buy.lines << g;
    QCOMPARE(errorField([&] { s.purchases.post(buy); }), QStringLiteral("lines"));

    // Reversed while all the goods are on hand.
    QCOMPARE(errorField([&] { s.consignment.reverseReceipt(receipt, QString()); }), QStringLiteral("reason"));
    s.consignment.reverseReceipt(receipt, QStringLiteral("Wrong consignor"));
    QCOMPARE(shopStock(env, vase), qint64(0));
    QVERIFY(s.consignment.receipt(receipt).reversed);

    // Clerks don't receive consigned goods.
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QCOMPARE(errorField([&] { receiveConsigned(env, maker, {consigned(vase, 1)}); }), kNoField);
    checkInvariants(env);
}

void TstOptions::sellingConsignedGoods()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 maker = addConsignor(env, QStringLiteral("Clay Studio"), rule(PayoutKind::ConsignorPercent, 6000));
    const qint64 vase = addProduct(env, QStringLiteral("Vase"), 5000);
    receiveConsigned(env, maker, {consigned(vase, 5, 4000, 3500)});

    // The consignor's share of the price after discount is the line's cost, and is owed at once.
    SaleInput in;
    in.lines << line(vase, 1);
    in.payments << cash(env, 4000);
    const qint64 saleId = s.sales.post(in);
    const Sale sale = s.sales.sale(saleId);
    QCOMPARE(sale.lines.first().payout, qint64(2400));
    QCOMPARE(sale.lines.first().cost, qint64(2400));
    QCOMPARE(sale.lines.first().consignorId, maker);
    QCOMPARE(s.consignment.owed(maker), qint64(2400));
    QCOMPARE(s.consignment.unpaid(maker).size(), 1);
    QCOMPARE(s.stock.position(vase).value, qint64(0));

    // A return takes it off, and a void of the return puts it back.
    const qint64 back = s.returns.post(returnOf(env, saleId, sale.lines.first().id, 1));
    QCOMPARE(s.consignment.owed(maker), qint64(0));
    QCOMPARE(s.returns.customerReturn(back).lines.first().cost, qint64(0));
    s.returns.voidReturn(back, QStringLiteral("Mistake"));
    QCOMPARE(s.consignment.owed(maker), qint64(2400));
    // A void of the sale cancels it.
    s.sales.voidSale(saleId, QStringLiteral("Mistake"));
    QCOMPARE(s.consignment.owed(maker), qint64(0));

    // A product's own terms: the consignor gets a fixed amount.
    s.consignment.setProductTerms(vase, rule(PayoutKind::ConsignorFixed, 4500), 4500);
    QCOMPARE(s.consignment.ruleFor(s.products.product(vase)).kind, PayoutKind::ConsignorFixed);

    // A clerk selling below the lowest price, or so the shop gets less than nothing, needs an admin.
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    SaleInput clerkSale;
    clerkSale.lines << line(vase, 1);
    clerkSale.payments << cash(env, 4000);
    const Sale p = s.sales.preview(clerkSale);
    QVERIFY(needsKey(p, QStringLiteral("belowMinimum:")));
    QVERIFY(needsKey(p, QStringLiteral("consignedLoss:")));
    QCOMPARE(p.lines.first().payout, qint64(4500));
    env.signInAs(QStringLiteral("admin"), QString::fromLatin1(test::Env::kAdminPassword));
    QVERIFY(s.sales.preview(clerkSale).needs.isEmpty());

    // Without any rule, consigned goods can't be sold.
    s.consignment.setProductTerms(vase, PayoutRule(), -1);
    Supplier m = s.suppliers.supplier(maker);
    m.payoutRule = PayoutRule();
    s.suppliers.save(m);
    QCOMPARE(errorField([&] { s.sales.preview(clerkSale); }), QStringLiteral("lines"));

    // Shop-kept rules: a percentage, and a fixed amount that never pays the consignor less than nothing.
    QCOMPARE(consignorShare(rule(PayoutKind::ShopPercent, 2500), 4000, kOne), qint64(3000));
    QCOMPARE(consignorShare(rule(PayoutKind::ShopFixed, 1000), 4000, 2 * kOne), qint64(2000));
    QCOMPARE(consignorShare(rule(PayoutKind::ShopFixed, 5000), 4000, kOne), qint64(0));
    checkInvariants(env);
}

void TstOptions::payingConsignors()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 maker = addConsignor(env, QStringLiteral("Clay Studio"), rule(PayoutKind::ConsignorPercent, 6000));
    const qint64 vase = addProduct(env, QStringLiteral("Vase"), 4000);
    const qint64 bowl = addProduct(env, QStringLiteral("Bowl"), 2000);
    receiveConsigned(env, maker, {consigned(vase, 5), consigned(bowl, 5)});
    SaleInput in;
    in.lines << line(vase, 2) << line(bowl, 1);
    in.payments << cash(env, 10000);
    const qint64 saleId = s.sales.post(in);
    const Sale sale = s.sales.sale(saleId);
    QCOMPARE(s.consignment.owed(maker), qint64(4800 + 1200));
    const QList<ConsignorItem> items = s.consignment.unpaid(maker);
    QCOMPARE(items.size(), 2);

    // Paid for the items picked, from a home-currency account.
    const qint64 before = drawer(env);
    PayoutInput pay;
    pay.consignorId = maker;
    QCOMPARE(errorField([&] { s.consignment.pay(pay); }), QStringLiteral("account"));
    pay.accountId = drawerId(env);
    pay.items << items.first().item;
    QCOMPARE(s.consignment.payoutAmount(maker, pay.items), qint64(4800));
    const qint64 payout = s.consignment.pay(pay);
    QVERIFY(s.consignment.payout(payout).number.startsWith(QStringLiteral("CO-2026-")));
    QCOMPARE(drawer(env), before - 4800);
    QCOMPARE(s.consignment.owed(maker), qint64(1200));
    QCOMPARE(errorField([&] { s.consignment.pay(pay); }), QStringLiteral("items"));

    // A paid vase comes back: what was paid for it is taken off the next payout.
    s.returns.post(returnOf(env, saleId, sale.lines.first().id, 1));
    QCOMPARE(s.consignment.owed(maker), qint64(1200 - 2400));
    pay.items.clear();
    QCOMPARE(errorField([&] { s.consignment.pay(pay); }), QStringLiteral("items"));
    SaleInput more;
    more.lines << line(vase, 1) << line(bowl, 2);
    more.payments << cash(env, 8000);
    s.sales.post(more);
    QCOMPARE(s.consignment.owed(maker), qint64(1200 - 2400 + 2400 + 2400));
    const qint64 second = s.consignment.pay(pay);
    QCOMPARE(s.consignment.payout(second).amount, qint64(3600));
    QCOMPARE(s.consignment.owed(maker), qint64(0));
    QVERIFY(s.consignment.unpaid(maker).isEmpty());

    // A payout made by mistake is reversed: the money comes back and it is owed again.
    s.consignment.reversePayout(second, QStringLiteral("Paid twice"));
    QCOMPARE(s.consignment.owed(maker), qint64(3600));
    QCOMPARE(drawer(env), before - 4800 - 4000 + 8000);
    QCOMPARE(s.consignment.owedToAll().size(), 1);
    checkInvariants(env);
}

void TstOptions::consignedGoodsBackAndDamaged()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 maker = addConsignor(env, QStringLiteral("Clay Studio"), rule(PayoutKind::ConsignorPercent, 6000));
    const qint64 vase = addProduct(env, QStringLiteral("Vase"), 4000);
    receiveConsigned(env, maker, {consigned(vase, 6)});

    // Unsold goods go back to the consignor; no money moves. Reversible.
    GiveBackInput back;
    back.consignorId = maker;
    GiveBackLineInput l;
    l.productId = vase;
    l.quantity = 2 * kOne;
    back.lines << l;
    const qint64 given = s.consignment.giveBack(back);
    QCOMPARE(shopStock(env, vase), 4 * kOne);
    QVERIFY(s.consignment.givenBack(maker).first().number.startsWith(QStringLiteral("CB-2026-")));
    s.consignment.reverseGiveBack(given, QStringLiteral("They left them"));
    QCOMPARE(shopStock(env, vase), 6 * kOne);
    back.lines.first().quantity = 7 * kOne;
    QCOMPARE(errorField([&] { s.consignment.giveBack(back); }), QStringLiteral("lines"));

    // Damaged consigned goods aren't simply written off: the consignor is paid for them first.
    const qint64 reason = s.lists.items(ListKind::DamageReason).first().id;
    s.damage.report(vase, s.lists.shopLocation(), kOne, reason, QStringLiteral("Cracked"));
    const qint64 report = s.damage.reports().first().id;
    QCOMPARE(errorField([&] { s.damage.writeOff(report); }), kNoField);
    QCOMPARE(s.consignment.damagedPayout(report), qint64(2400));
    s.consignment.payForDamaged(report);
    QCOMPARE(s.consignment.owed(maker), qint64(2400));
    QCOMPARE(s.damage.damageReport(report).status, DamageStatus::WrittenOff);
    QCOMPARE(s.stock.onHand(vase, s.lists.damagedLocation()), qint64(0));

    // Or given back from Damaged, under their report.
    s.damage.report(vase, s.lists.shopLocation(), kOne, reason, QStringLiteral("Chipped"));
    const qint64 chipped = s.damage.reports().first().id;
    GiveBackInput damaged;
    damaged.consignorId = maker;
    GiveBackLineInput dl;
    dl.productId = vase;
    dl.quantity = kOne;
    dl.locationId = s.lists.damagedLocation();
    damaged.lines << dl;
    QCOMPARE(errorField([&] { s.consignment.giveBack(damaged); }), QStringLiteral("lines"));
    damaged.lines.first().damageReportId = chipped;
    const qint64 damagedBack = s.consignment.giveBack(damaged);
    QCOMPARE(s.damage.damageReport(chipped).status, DamageStatus::Returned);
    s.consignment.reverseGiveBack(damagedBack, QStringLiteral("Not yet"));
    QCOMPARE(s.damage.damageReport(chipped).quantityLeft, kOne);
    QCOMPARE(s.consignment.goods(maker).first().damaged, kOne);
    checkInvariants(env);
}

void TstOptions::consignorStatementAndAgeing()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 maker = addConsignor(env, QStringLiteral("Clay Studio"), rule(PayoutKind::ConsignorPercent, 5000));
    const qint64 vase = addProduct(env, QStringLiteral("Vase"), 4000);
    const QDate start = env.clock.today();
    ConsignmentReceiptInput in;
    in.consignorId = maker;
    in.agreementEnd = start.addDays(60);
    in.lines << consigned(vase, 4);
    s.consignment.receive(in);

    SaleInput sale;
    sale.lines << line(vase, 2);
    sale.payments << cash(env, 8000);
    s.sales.post(sale);
    PayoutInput pay;
    pay.consignorId = maker;
    pay.accountId = drawerId(env);
    s.consignment.pay(pay);

    const ConsignorStatement st = s.consignment.statement(maker, start, start);
    QCOMPARE(st.opening, qint64(0));
    QCOMPARE(st.rows.size(), 2);
    QCOMPARE(st.paid, qint64(4000));
    QCOMPARE(st.closing, qint64(0));
    QCOMPARE(st.goods.size(), 1);
    QCOMPARE(st.goods.first().received, 4 * kOne);
    QCOMPARE(st.goods.first().sold, 2 * kOne);
    QCOMPARE(st.goods.first().inStock, 2 * kOne);

    // Ageing: past the agreement's end, or longer than the setting.
    QCOMPARE(s.consignment.ageDays(), 90);
    QVERIFY(s.consignment.goods(maker, true).isEmpty());
    env.clock.advanceDays(61);
    QCOMPARE(s.consignment.goods(maker, true).size(), 1);
    QCOMPARE(s.consignment.goods(maker, true).first().age, 61);
    QCOMPARE(errorField([&] { s.consignment.setAgeDays(0); }), QStringLiteral("ageDays"));
    s.consignment.setAgeDays(30);
    QCOMPARE(s.consignment.ageDays(), 30);
    checkInvariants(env);
}

void TstOptions::commissionRules()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    Eshop e;
    e.name = QStringLiteral("ShopNow");
    e.commission = percent(1000);
    const qint64 shopNow = s.eshops.save(e);
    QCOMPARE(errorField([&] { s.eshops.save(e); }), QStringLiteral("name"));
    Eshop bad;
    bad.name = QStringLiteral("Bad");
    bad.commission = percent(10001);
    QCOMPARE(errorField([&] { s.eshops.save(bad); }), QStringLiteral("commission"));

    const qint64 kitchen = s.lists.addCategory(QStringLiteral("Kitchen"), 0);
    const qint64 pots = s.lists.addCategory(QStringLiteral("Pots"), kitchen);
    const qint64 pan = addProduct(env, QStringLiteral("Pan"), 3000, 10, 1000, pots);
    const qint64 cup = addProduct(env, QStringLiteral("Cup"), 500, 10, 100, kitchen);
    const qint64 lamp = addProduct(env, QStringLiteral("Lamp"), 1000, 10, 400);

    // The most specific rule wins: the product's own, its category's, the parent's, then the e-shop's.
    QCOMPARE(s.eshops.commissionFor(shopNow, pan).source, RuleSource::Eshop);
    s.eshops.setCategoryRule(shopNow, kitchen, percent(800));
    AppliedCommission a = s.eshops.commissionFor(shopNow, pan);
    QCOMPARE(a.source, RuleSource::ParentCategory);
    QCOMPARE(a.categoryPath, QStringLiteral("Kitchen"));
    QCOMPARE(a.commission.amount, qint64(800));
    QCOMPARE(s.eshops.commissionFor(shopNow, cup).source, RuleSource::Category);
    s.eshops.setCategoryRule(shopNow, pots, percent(500));
    a = s.eshops.commissionFor(shopNow, pan);
    QCOMPARE(a.source, RuleSource::Category);
    QCOMPARE(a.categoryPath, QStringLiteral("Kitchen > Pots"));
    s.eshops.setProductRule(shopNow, lamp, fixedEach(150));
    a = s.eshops.commissionFor(shopNow, lamp);
    QCOMPARE(a.source, RuleSource::Product);
    QCOMPARE(commissionOn(a.commission, 2000, 2 * kOne), qint64(300));
    QCOMPARE(s.eshops.rules(shopNow).size(), 3);
    // Setting a rule again changes it; removing it falls back.
    s.eshops.setCategoryRule(shopNow, pots, percent(600));
    QCOMPARE(s.eshops.rules(shopNow).size(), 3);
    QCOMPARE(s.eshops.commissionFor(shopNow, pan).commission.amount, qint64(600));
    for (const CommissionRule &r : s.eshops.rules(shopNow)) {
        if (r.categoryId == pots)
            s.eshops.removeRule(r.id);
    }
    QCOMPARE(s.eshops.commissionFor(shopNow, pan).source, RuleSource::ParentCategory);

    // Listings: a price of its own on the e-shop.
    s.eshops.list(shopNow, pan, 2500);
    s.eshops.list(shopNow, cup, -1);
    QCOMPARE(s.eshops.listedPrice(shopNow, pan), qint64(2500));
    QCOMPARE(s.eshops.listedPrice(shopNow, cup), qint64(-1));
    QCOMPARE(s.eshops.listings(shopNow).size(), 2);
    QCOMPARE(s.eshops.listingsForProduct(pan).first().effectivePrice(), qint64(2500));
    s.eshops.unlist(shopNow, cup);
    QCOMPARE(s.eshops.listings(shopNow).size(), 1);

    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QCOMPARE(errorField([&] { s.eshops.setProductRule(shopNow, pan, percent(100)); }), kNoField);
    checkInvariants(env);
}

void TstOptions::eshopOrdersAndReturns()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    Eshop e;
    e.name = QStringLiteral("ShopNow");
    e.commission = percent(1000);
    e.orderFee = 100;
    e.returnKeep = 2000;
    const qint64 shopNow = s.eshops.save(e);
    const qint64 pan = addProduct(env, QStringLiteral("Pan"), 3000, 10, 1000);
    const qint64 lamp = addProduct(env, QStringLiteral("Lamp"), 1000, 10, 400);
    s.eshops.list(shopNow, pan, 2500);
    s.eshops.setProductRule(shopNow, lamp, fixedEach(150));

    // An order: the e-shop's price, each line's commission, and the fee for the order.
    SaleInput order;
    order.eshopId = shopNow;
    order.eshopOrder = QStringLiteral("SN-1001");
    order.lines << line(pan, 2) << line(lamp, 1);
    order.payments << cash(env, 6000);
    const qint64 saleId = s.sales.post(order);
    const Sale sale = s.sales.sale(saleId);
    QCOMPARE(sale.total, qint64(6000));
    QCOMPARE(sale.lines.at(0).price, qint64(2500));
    QCOMPARE(sale.lines.at(0).commission, qint64(500));
    QCOMPARE(sale.lines.at(1).commission, qint64(150));
    QCOMPARE(sale.eshopOrderFee, qint64(100));
    QCOMPARE(sale.commission, qint64(750));
    QCOMPARE(sale.eshopOrder, QStringLiteral("SN-1001"));
    QCOMPARE(s.eshops.owed(shopNow), qint64(750));
    QCOMPARE(s.eshops.openOrders(shopNow).size(), 1);

    // A pan comes back: its commission, less the 20% the e-shop keeps, is taken off; voiding the return restores it.
    const qint64 back = s.returns.post(returnOf(env, saleId, sale.lines.first().id, 1));
    QCOMPARE(s.eshops.owed(shopNow), qint64(750 - 200));
    s.returns.voidReturn(back, QStringLiteral("Mistake"));
    QCOMPARE(s.eshops.owed(shopNow), qint64(750));

    // A voided order owes nothing.
    const qint64 other = s.sales.post(order);
    QCOMPARE(s.eshops.owed(shopNow), qint64(1500));
    s.sales.voidSale(other, QStringLiteral("Duplicate"));
    QCOMPARE(s.eshops.owed(shopNow), qint64(750));

    // An inactive e-shop takes no orders.
    s.eshops.setActive(shopNow, false);
    QCOMPARE(errorField([&] { s.sales.preview(order); }), QStringLiteral("channel"));
    checkInvariants(env);
}

void TstOptions::payingEshops()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    Eshop e;
    e.name = QStringLiteral("ShopNow");
    e.commission = percent(1000);
    const qint64 shopNow = s.eshops.save(e);
    const qint64 pan = addProduct(env, QStringLiteral("Pan"), 3000, 10, 1000);
    SaleInput order;
    order.eshopId = shopNow;
    order.lines << line(pan, 1);
    order.payments << cash(env, 3000);
    s.sales.post(order);
    env.clock.advanceDays(1);
    s.sales.post(order);
    QCOMPARE(s.eshops.owed(shopNow), qint64(600));

    // Payments cover the oldest orders first.
    const qint64 before = drawer(env);
    EshopPaymentInput pay;
    pay.eshopId = shopNow;
    pay.accountId = drawerId(env);
    pay.amount = 700;
    QCOMPARE(errorField([&] { s.eshops.pay(pay); }), QStringLiteral("amount"));
    pay.amount = 400;
    const qint64 first = s.eshops.pay(pay);
    QVERIFY(s.eshops.payment(first).number.startsWith(QStringLiteral("EP-2026-")));
    QCOMPARE(drawer(env), before - 400);
    QCOMPARE(s.eshops.owed(shopNow), qint64(200));
    const QList<EshopOrderOwed> open = s.eshops.openOrders(shopNow);
    QCOMPARE(open.size(), 1);
    QCOMPARE(open.first().owed, qint64(200));
    QCOMPARE(open.first().date, env.clock.today());

    // A difference, such as bank charges, settles the rest with a reason.
    pay.amount = 150;
    pay.difference = 50;
    QCOMPARE(errorField([&] { s.eshops.pay(pay); }), QStringLiteral("differenceReason"));
    pay.differenceReason = QStringLiteral("Bank charges");
    const qint64 second = s.eshops.pay(pay);
    QCOMPARE(s.eshops.payment(second).settles(), qint64(200));
    QCOMPARE(s.eshops.owed(shopNow), qint64(0));
    QVERIFY(s.eshops.openOrders(shopNow).isEmpty());

    // A payment made by mistake is reversed.
    s.eshops.reversePayment(first, QStringLiteral("Wrong e-shop"));
    QCOMPARE(s.eshops.owed(shopNow), qint64(400));
    QCOMPARE(drawer(env), before - 150);

    // The statement: orders, payments and what is owed.
    const EshopStatement st = s.eshops.statement(shopNow, env.clock.today().addDays(-1), env.clock.today());
    QCOMPARE(st.opening, qint64(0));
    QCOMPARE(st.orders, qint64(600));
    QCOMPARE(st.closing, qint64(400));
    QCOMPARE(st.rows.last().balance, qint64(400));

    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QCOMPARE(errorField([&] { s.eshops.pay(pay); }), kNoField);
    checkInvariants(env);
}

void TstOptions::eshopDeliveryFails()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    Eshop e;
    e.name = QStringLiteral("ShopNow");
    e.commission = percent(1000);
    e.onDeliveryFee = true;
    const qint64 shopNow = s.eshops.save(e);
    const qint64 fast = addCourier(env, QStringLiteral("Fast Bikes"), 300);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann"), QStringLiteral("1 High St"));
    const qint64 maker = addConsignor(env, QStringLiteral("Clay Studio"), rule(PayoutKind::ConsignorPercent, 6000));
    const qint64 vase = addProduct(env, QStringLiteral("Vase"), 4000);
    receiveConsigned(env, maker, {consigned(vase, 2)});

    // An e-shop order of consigned goods, delivered cash on delivery: commission on the delivery fee too.
    SaleInput order = deliverySale(ann, {line(vase, 1)}, fast, 500);
    order.eshopId = shopNow;
    const qint64 saleId = s.sales.post(order);
    const Sale sale = s.sales.sale(saleId);
    QCOMPARE(sale.total, qint64(4500));
    QCOMPARE(sale.eshopDeliveryCommission, qint64(50));
    QCOMPARE(s.eshops.owed(shopNow), qint64(450));
    QCOMPARE(s.consignment.owed(maker), qint64(2400));

    // It fails: the goods come back, nothing is owed to anyone, and the customer owes nothing.
    const qint64 id = s.deliveries.deliveryForSale(saleId);
    s.deliveries.sendOut(id);
    s.deliveries.fail(id, endWith(QStringLiteral("Refused")));
    QCOMPARE(s.eshops.owed(shopNow), qint64(0));
    QCOMPARE(s.consignment.owed(maker), qint64(0));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(0));
    QCOMPARE(shopStock(env, vase), 2 * kOne);
    QCOMPARE(s.stock.position(vase).value, qint64(0));
    checkInvariants(env);
}

void TstOptions::courierFeesAndPayments()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 fast = addCourier(env, QStringLiteral("Fast Bikes"), 300);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann"), QStringLiteral("1 High St"));
    const qint64 kettle = addProduct(env, QStringLiteral("Kettle"), 3000, 10, 1000);

    // What the shop owes a courier: the fees of their delivered and failed deliveries (FR-D5).
    const qint64 first = s.deliveries.deliveryForSale(s.sales.post(deliverySale(ann, {line(kettle, 1)}, fast, 500)));
    const qint64 second = s.deliveries.deliveryForSale(s.sales.post(deliverySale(ann, {line(kettle, 1)}, fast, 500)));
    SaleInput prepaid = deliverySale(ann, {line(kettle, 1)}, fast, 500);
    prepaid.payments << cash(env, 3500);
    const qint64 third = s.deliveries.deliveryForSale(s.sales.post(prepaid));
    for (qint64 d : {first, second, third})
        s.deliveries.sendOut(d);
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(0));
    s.deliveries.markDelivered(first);
    s.deliveries.markDelivered(second);
    s.deliveries.fail(third, endWith(QStringLiteral("Not home")));
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(900));
    QCOMPARE(s.deliveries.courier(fast).feesOwed, qint64(900));

    // By default a handover keeps what is owed, as far as the cash goes.
    const qint64 before = drawer(env);
    HandoverInput h;
    h.courierId = fast;
    h.deliveryIds << first;
    const qint64 kept = s.deliveries.handOver(h);
    QCOMPARE(s.deliveries.handover(kept).feeTaken, qint64(900));
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(0));
    QCOMPARE(drawer(env), before + 3500 - 900);
    // Reversed, it is owed again; handed over keeping nothing, it stays owed.
    s.deliveries.reverseHandover(kept, QStringLiteral("Wrong"));
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(900));
    h.deliveryIds.clear();
    h.feeTaken = 0;
    s.deliveries.handOver(h);
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(900));
    QCOMPARE(drawer(env), before + 7000);

    // Paid from an account: never more than is owed, nor without an account.
    CourierPaymentInput pay;
    pay.courierId = fast;
    pay.amount = 1000;
    pay.accountId = drawerId(env);
    QCOMPARE(errorField([&] { s.deliveries.payCourier(pay); }), QStringLiteral("amount"));
    pay.amount = 0;
    QCOMPARE(errorField([&] { s.deliveries.payCourier(pay); }), QStringLiteral("amount"));
    pay.amount = 600;
    pay.accountId = 0;
    QCOMPARE(errorField([&] { s.deliveries.payCourier(pay); }), QStringLiteral("account"));
    pay.accountId = drawerId(env);
    const qint64 paid = s.deliveries.payCourier(pay);
    const CourierPayment p = s.deliveries.courierPayment(paid);
    QVERIFY(p.number.startsWith(QStringLiteral("KP-2026-")));
    QCOMPARE(p.amount, qint64(600));
    QCOMPARE(p.accountAmount, qint64(600));
    QCOMPARE(p.rate, kRateOne);
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(300));
    QCOMPARE(drawer(env), before + 7000 - 600);
    const QList<AccountEntry> entries = s.money.entries(drawerId(env));
    QCOMPARE(entries.last().kind, QStringLiteral("courierPayment"));
    QCOMPARE(entries.last().documentNumber, p.number);
    QCOMPARE(s.deliveries.courierPayments(fast).size(), 1);

    // The profit counts the fees of the deliveries that ended, however they are settled; R7 and R21 show the rest.
    const ReportPeriod today = presetPeriod(PeriodPreset::Today, env.clock.today());
    QCOMPARE(s.reports.profit(today).courierFees, qint64(900));
    ReportOptions o;
    o.period = today;
    const QList<ReportCell> row = rowOf(s.reports.build(ReportId::Couriers, o).tables.first(), QStringLiteral("Fast Bikes"));
    QCOMPARE(row.size(), 11);
    QCOMPARE(row.at(4).value, qint64(900)); // their fees
    QCOMPARE(row.at(5).value, qint64(0));   // kept from cash (the handover that kept them was reversed)
    QCOMPARE(row.at(6).value, qint64(600)); // paid
    QCOMPARE(row.at(7).value, qint64(300)); // still owed
    const Report assets = s.reports.build(ReportId::Assets, o);
    QCOMPARE(rowOf(assets.tables.first(), T("report.owedToCouriers")).at(1).value, qint64(-300));
    ReportOptions c = o;
    c.courierId = fast;
    const Report statement = s.reports.build(ReportId::CourierStatement, c);
    QCOMPARE(statement.tables.size(), 3);
    QCOMPARE(statement.tables.at(2).rows.size(), 1);
    QVERIFY(statement.notes.contains(T("report.feesOwedNote").arg(formatMoney(300, s.currencies.home()))));
    checkInvariants(env);
}

void TstOptions::clerksPayCouriers()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 fast = addCourier(env, QStringLiteral("Fast Bikes"), 300);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann"), QStringLiteral("1 High St"));
    const qint64 kettle = addProduct(env, QStringLiteral("Kettle"), 3000, 10, 1000);
    SaleInput prepaid = deliverySale(ann, {line(kettle, 1)}, fast, 500);
    prepaid.payments << cash(env, 3500);
    const qint64 d = s.deliveries.deliveryForSale(s.sales.post(prepaid));
    s.deliveries.sendOut(d);
    s.deliveries.markDelivered(d);
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(300));

    // A clerk pays today, from a cash drawer (D16); only an admin reverses a payment.
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    CourierPaymentInput pay;
    pay.courierId = fast;
    pay.amount = 300;
    pay.accountId = bankAccount(env);
    QVERIFY(pay.accountId != 0);
    QCOMPARE(errorField([&] { s.deliveries.payCourier(pay); }), QStringLiteral("account"));
    pay.accountId = drawerId(env);
    pay.date = env.clock.today().addDays(-3);
    const qint64 id = s.deliveries.payCourier(pay);
    QCOMPARE(s.deliveries.courierPayment(id).date, env.clock.today());
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(0));
    QCOMPARE(errorField([&] { s.deliveries.reverseCourierPayment(id, QStringLiteral("Mistake")); }), kNoField);
    env.signInAs(QStringLiteral("admin"), QString::fromLatin1(test::Env::kAdminPassword));
    QCOMPARE(errorField([&] { s.deliveries.reverseCourierPayment(id, QString()); }), QStringLiteral("reason"));
    const qint64 before = drawer(env);
    s.deliveries.reverseCourierPayment(id, QStringLiteral("Mistake"));
    QVERIFY(s.deliveries.courierPayment(id).reversed);
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(300));
    QCOMPARE(drawer(env), before + 300);
    QCOMPARE(errorField([&] { s.deliveries.reverseCourierPayment(id, QStringLiteral("Again")); }), kNoField);
    checkInvariants(env);
}

void TstOptions::handoverIntoAnyDrawer()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    addTestCurrency(env);
    const QString x = QStringLiteral("XTS");
    const qint64 xDrawer = s.money.cashDrawer(x);
    QVERIFY(xDrawer != 0);
    Currency xba;
    xba.code = QStringLiteral("XBA");
    xba.name = QStringLiteral("No rate");
    xba.symbol = QStringLiteral("B");
    xba.decimals = 0;
    s.currencies.addCurrency(xba, true);
    const qint64 fast = addCourier(env, QStringLiteral("Fast Bikes"), 300);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann"), QStringLiteral("1 High St"));
    const qint64 kettle = addProduct(env, QStringLiteral("Kettle"), 3000, 10, 1000);
    const qint64 d = s.deliveries.deliveryForSale(s.sales.post(deliverySale(ann, {line(kettle, 2)}, fast, 500)));
    s.deliveries.sendOut(d);
    s.deliveries.markDelivered(d);

    // Into a cash drawer only; without a rate for its currency, what was handed over is typed.
    HandoverInput h;
    h.courierId = fast;
    h.accountId = bankAccount(env);
    QCOMPARE(errorField([&] { s.deliveries.handOver(h); }), QStringLiteral("account"));
    h.accountId = s.money.cashDrawer(xba.code);
    QCOMPARE(errorField([&] { s.deliveries.handOver(h); }), QStringLiteral("accountAmount"));

    // Into the XTS drawer: 65.00 less the 3.00 fee is 62.00, 188 XTS at 0.33; what it settles stays in USD.
    h.accountId = xDrawer;
    const qint64 usdBefore = drawer(env);
    const qint64 first = s.deliveries.handOver(h);
    Handover ho = s.deliveries.handover(first);
    QCOMPARE(ho.feeTaken, qint64(300));
    QCOMPARE(ho.handedIn(), qint64(6200));
    QCOMPARE(ho.accountCurrency, x);
    QCOMPARE(ho.accountAmount, qint64(188));
    QCOMPARE(balanceOf(env, xDrawer), qint64(188));
    QCOMPARE(drawer(env), usdBefore);
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(0));
    QVERIFY(s.deliveries.cashHeld().isEmpty());

    // The takings show it in the drawer's currency, at what it settled.
    ReportOptions o;
    o.period = presetPeriod(PeriodPreset::Today, env.clock.today());
    const ReportTable methods = s.reports.build(ReportId::Takings, o).tables.first();
    const QList<ReportCell> row = rowOf(methods, T("report.fromCouriers"));
    QCOMPARE(row.at(1).text, x);
    QCOMPARE(row.at(2).value, qint64(188));
    QCOMPARE(row.at(3).value, qint64(6200));

    // Reversed, the drawer gives it back; handed over again for the amount agreed.
    s.deliveries.reverseHandover(first, QStringLiteral("Wrong drawer"));
    QCOMPARE(balanceOf(env, xDrawer), qint64(0));
    h.accountAmount = 190;
    ho = s.deliveries.handover(s.deliveries.handOver(h));
    QCOMPARE(ho.accountAmount, qint64(190));
    QVERIFY(ho.rate > 0);
    QCOMPARE(balanceOf(env, xDrawer), qint64(190));
    checkInvariants(env);
}

void TstOptions::payingConsignorsInAnyCurrency()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    addTestCurrency(env);
    const qint64 xDrawer = s.money.cashDrawer(QStringLiteral("XTS"));
    const qint64 maker = addConsignor(env, QStringLiteral("Clay Studio"), rule(PayoutKind::ConsignorPercent, 6000));
    const qint64 vase = addProduct(env, QStringLiteral("Vase"), 4000);
    receiveConsigned(env, maker, {consigned(vase, 5)});
    SaleInput in;
    in.lines << line(vase, 2);
    in.payments << cash(env, 8000);
    s.sales.post(in);
    QCOMPARE(s.consignment.owed(maker), qint64(4800));

    // From the XTS drawer: 48.00 is 145 XTS at 0.33 (FR-N3, FR-C10); what it settles stays in USD.
    PayoutInput pay;
    pay.consignorId = maker;
    pay.accountId = xDrawer;
    qint64 r = 0;
    QCOMPARE(s.consignment.payoutAccountAmount(pay, &r), qint64(145));
    const qint64 first = s.consignment.pay(pay);
    ConsignorPayout p = s.consignment.payout(first);
    QCOMPARE(p.amount, qint64(4800));
    QCOMPARE(p.accountCurrency, QStringLiteral("XTS"));
    QCOMPARE(p.accountAmount, qint64(145));
    QCOMPARE(balanceOf(env, xDrawer), qint64(-145));
    QCOMPARE(s.consignment.owed(maker), qint64(0));

    // Reversed, and paid again for the amount agreed.
    s.consignment.reversePayout(first, QStringLiteral("Wrong amount"));
    QCOMPARE(balanceOf(env, xDrawer), qint64(0));
    pay.accountAmount = 150;
    p = s.consignment.payout(s.consignment.pay(pay));
    QCOMPARE(p.accountAmount, qint64(150));
    QCOMPARE(balanceOf(env, xDrawer), qint64(-150));
    checkInvariants(env);
}

void TstOptions::upgradeLeavesOldFeesSettled()
{
    // D15: in a database from before build step 10, couriers' fees count as settled, except for deliveries still
    // on their way or whose cash the courier still holds; and fees kept at its handovers don't settle new ones.
    QTemporaryDir dir;
    Database db;
    db.open(dir.filePath(QStringLiteral("old.db")));
    migrate(db, 7);
    QCOMPARE(schemaVersion(db), 7);
    const QString at = QStringLiteral("2026-12-01T10:00:00.000Z");
    db.exec(QStringLiteral("PRAGMA foreign_keys = OFF"));
    db.exec(QStringLiteral("INSERT INTO couriers (id, name, default_fee, created_at) VALUES (1, 'Fast Bikes', 300, ?)"),
            {at});
    // Handed over; delivered, the cash still held; failed; still out; delivered with nothing to collect.
    const char *const statuses[] = {"delivered", "delivered", "failed", "out", "delivered"};
    const int collected[] = {1000, 1000, 0, 0, 0};
    for (int i = 1; i <= 5; ++i) {
        db.exec(QStringLiteral("INSERT INTO sales (id, number, sale_date, goods_total, total, created_at) VALUES (?, ?, "
                               "'2026-12-01', 1000, 1000, ?)"),
                {i, QStringLiteral("S-%1").arg(i), at});
        db.exec(QStringLiteral("INSERT INTO deliveries (id, sale_id, address, courier_id, courier_fee, status, collected, "
                               "created_at) VALUES (?, ?, '1 High St', 1, 300, ?, ?, ?)"),
                {i, i, QString::fromLatin1(statuses[i - 1]), collected[i - 1], at});
    }
    db.exec(QStringLiteral("INSERT INTO handovers (id, number, courier_id, handover_date, collected, fee_taken, account_id, "
                           "created_at) VALUES (1, 'HO-2026-000001', 1, '2026-12-02', 1000, 300, 1, ?)"),
            {at});
    db.exec(QStringLiteral("INSERT INTO handover_deliveries (handover_id, delivery_id, amount) VALUES (1, 1, 1000)"));
    db.exec(QStringLiteral("PRAGMA foreign_keys = ON"));

    migrate(db);
    QCOMPARE(schemaVersion(db), latestSchemaVersion());
    QSqlQuery q = db.exec(QStringLiteral("SELECT fee_owed FROM deliveries ORDER BY id"));
    QList<int> owed;
    while (q.next())
        owed << q.value(0).toInt();
    QCOMPARE(owed, (QList<int>{0, 1, 0, 1, 0}));
    QCOMPARE(db.scalarInt(QStringLiteral("SELECT fee_settles FROM handovers WHERE id = 1")), qint64(0));
    // So the courier is owed the fee of the delivery whose cash they hold now, and later that of the one still out.
    QCOMPARE(db.scalarInt(QStringLiteral("SELECT sum(courier_fee) FROM deliveries WHERE fee_owed = 1 AND status IN "
                                         "('delivered', 'failed')")),
             qint64(300));
}

void TstOptions::walkInDeliveries()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 fast = addCourier(env, QStringLiteral("Fast Bikes"), 300);
    const qint64 kettle = addProduct(env, QStringLiteral("Kettle"), 3000, 5, 1000);

    // A walk-in's delivery (FR-D2): the address is typed, and nothing can go on an account (FR-D6).
    SaleInput in = deliverySale(0, {line(kettle, 1)}, fast, 500);
    in.delivery.address = QStringLiteral("5 Low Road");
    SaleInput onAccount = in;
    onAccount.delivery.onAccount = true;
    QCOMPARE(errorField([&] { s.sales.preview(onAccount); }), QStringLiteral("customer"));
    // Taken away, a walk-in still pays in full (FR-S4).
    SaleInput takenAway = in;
    takenAway.delivery = DeliveryInput();
    QCOMPARE(errorField([&] { s.sales.post(takenAway); }), QStringLiteral("customer"));

    // Nothing is paid at the counter: the courier collects it all and hands it over, less their fee.
    const qint64 saleId = s.sales.post(in);
    const Sale sale = s.sales.sale(saleId);
    QCOMPARE(sale.customerId, qint64(0));
    QCOMPARE(sale.total, qint64(3500));
    QCOMPARE(sale.outstanding, qint64(3500));
    QVERIFY(!sale.dueDate.isValid());
    QCOMPARE(sale.delivery.address, QStringLiteral("5 Low Road"));
    QVERIFY(!sale.delivery.onAccount);
    QVERIFY(!sale.delivery.shopPays);
    const qint64 id = s.deliveries.deliveryForSale(saleId);
    QCOMPARE(s.deliveries.delivery(id).toCollect, qint64(3500));
    QVERIFY(s.deliveries.delivery(id).customerName.isEmpty());
    s.deliveries.sendOut(id);
    s.deliveries.markDelivered(id);
    QCOMPARE(s.deliveries.delivery(id).collected, qint64(3500));
    QCOMPARE(s.sales.sale(saleId).outstanding, qint64(0));
    const qint64 before = drawer(env);
    HandoverInput h;
    h.courierId = fast;
    s.deliveries.handOver(h);
    QCOMPARE(drawer(env), before + 3200);
    checkInvariants(env);

    // Part paid, then the delivery fails: the goods come back, what was still owed is cancelled and what was paid
    // is refunded; a walk-in has no account to keep it on.
    SaleInput part = in;
    part.payments << cash(env, 1000);
    const qint64 partId = s.sales.post(part);
    QCOMPARE(s.sales.sale(partId).outstanding, qint64(2500));
    const qint64 partDelivery = s.deliveries.deliveryForSale(partId);
    QCOMPARE(s.deliveries.delivery(partDelivery).toCollect, qint64(2500));
    s.deliveries.sendOut(partDelivery);
    QCOMPARE(errorField([&] { s.deliveries.fail(partDelivery, endWith(QStringLiteral("Nobody home"), true)); }),
             QStringLiteral("customer"));
    const qint64 drawerBefore = drawer(env);
    const qint64 stockBefore = shopStock(env, kettle);
    const CustomerReturn r =
        s.returns.customerReturn(s.deliveries.fail(partDelivery, endWith(QStringLiteral("Nobody home"))));
    QCOMPARE(r.value, qint64(3500));
    QCOMPARE(r.reducesOwed, qint64(2500));
    QCOMPARE(r.refunded, qint64(1000));
    QCOMPARE(s.deliveries.delivery(partDelivery).status, DeliveryStatus::Failed);
    QCOMPARE(shopStock(env, kettle), stockBefore + kOne);
    QCOMPARE(drawer(env), drawerBefore - 1000);
    QCOMPARE(s.sales.sale(partId).outstanding, qint64(0));
    checkInvariants(env);
}

void TstOptions::deliveriesOnAccount()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 fast = addCourier(env, QStringLiteral("Fast Bikes"), 300);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann"), QStringLiteral("1 High St"));
    const qint64 kettle = addProduct(env, QStringLiteral("Kettle"), 3000, 5, 1000);

    // FR-D6: what isn't paid goes on Ann's account, due by her terms; the courier collects nothing.
    SaleInput in = deliverySale(ann, {line(kettle, 1)}, fast, 500);
    in.delivery.onAccount = true;
    in.payments << cash(env, 1000);
    const qint64 saleId = s.sales.post(in);
    Sale sale = s.sales.sale(saleId);
    QVERIFY(sale.delivery.onAccount);
    QCOMPARE(sale.outstanding, qint64(2500));
    QCOMPARE(sale.dueDate, sale.date.addDays(s.customers.paymentTerms(s.customers.customer(ann))));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(2500));
    const qint64 id = s.deliveries.deliveryForSale(saleId);
    Delivery d = s.deliveries.delivery(id);
    QVERIFY(d.onAccount);
    QCOMPARE(d.toCollect, qint64(0));
    s.deliveries.sendOut(id);
    s.deliveries.markDelivered(id);
    d = s.deliveries.delivery(id);
    QCOMPARE(d.status, DeliveryStatus::Delivered);
    QCOMPARE(d.collected, qint64(0));
    // The courier holds no cash for it, but is owed their fee (FR-D5).
    QVERIFY(s.deliveries.cashHeld().isEmpty());
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(300));
    QCOMPARE(s.sales.sale(saleId).outstanding, qint64(2500));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(2500));

    // She pays it later, like any sale on her account.
    CustomerPaymentInput pay;
    pay.customerId = ann;
    pay.methodId = cashMethod(env);
    pay.amount = 2500;
    s.customerPayments.pay(pay);
    QCOMPARE(s.sales.sale(saleId).outstanding, qint64(0));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(0));
    checkInvariants(env);

    // Her credit limit applies to it, as to any sale on account; to what the courier collects, it doesn't.
    Customer limited = s.customers.customer(ann);
    limited.creditLimit = 1000;
    s.customers.save(limited);
    SaleInput over = deliverySale(ann, {line(kettle, 1)}, fast, 500);
    over.delivery.onAccount = true;
    QVERIFY(s.sales.preview(over).overCreditLimit);
    QCOMPARE(errorField([&] { s.sales.post(over); }), QStringLiteral("customer"));
    over.delivery.onAccount = false;
    QVERIFY(!s.sales.preview(over).overCreditLimit);
    QCOMPARE(s.sales.preview(over).dueDate, env.clock.today());

    // On account and cancelled before it goes: what she owed is cancelled.
    SaleInput cancelled = deliverySale(ann, {line(kettle, 1)}, fast, 500);
    cancelled.delivery.onAccount = true;
    cancelled.overLimitConfirmed = true;
    const qint64 cancelledId = s.sales.post(cancelled);
    QCOMPARE(s.receivables.balance(ann).owed, qint64(3500));
    s.deliveries.cancel(s.deliveries.deliveryForSale(cancelledId), endWith(QStringLiteral("Changed mind")));
    QCOMPARE(s.sales.sale(cancelledId).outstanding, qint64(0));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(0));
    checkInvariants(env);
}

void TstOptions::shopPaysAndFeesInAnyCurrency()
{
    test::Env env;
    env.setUpShop();
    addTestCurrency(env);
    Services &s = env.services();
    const qint64 fast = addCourier(env, QStringLiteral("Fast Bikes"), 300);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann"), QStringLiteral("1 High St"));
    const qint64 kettle = addProduct(env, QStringLiteral("Kettle"), 3000, 5, 1000);

    // FR-D7: the shop pays a free delivery; the bill has no delivery fee, and the courier is still owed theirs.
    SaleInput shopPaid = deliverySale(ann, {line(kettle, 1)}, fast, 500);
    shopPaid.delivery.shopPays = true;
    QCOMPARE(errorField([&] { s.sales.preview(shopPaid); }), QStringLiteral("deliveryFee"));
    shopPaid.delivery.fee = 0;
    shopPaid.payments << cash(env, 3000);
    const qint64 freeId = s.sales.post(shopPaid);
    Sale sale = s.sales.sale(freeId);
    QVERIFY(sale.delivery.shopPays);
    QCOMPARE(sale.deliveryFee, qint64(0));
    QCOMPARE(sale.total, qint64(3000));
    QCOMPARE(sale.delivery.courierFee, qint64(300));
    const qint64 freeDelivery = s.deliveries.deliveryForSale(freeId);
    QVERIFY(s.deliveries.delivery(freeDelivery).shopPays);
    s.deliveries.sendOut(freeDelivery);
    s.deliveries.markDelivered(freeDelivery);
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(300));
    // It is saved as paid by the shop, which the ledger rules check (datachecks.cpp).
    QCOMPARE(env.db.scalarInt(QStringLiteral("SELECT count(*) FROM deliveries WHERE shop_pays = 1")), qint64(1));
    checkInvariants(env);

    // Both fees typed in another currency, at the sale date's rate; the typed amounts are kept.
    SaleInput foreign = deliverySale(ann, {line(kettle, 1)}, fast, 20);
    foreign.delivery.feeCurrency = QStringLiteral("XTS");
    foreign.delivery.courierFee = 10;
    foreign.delivery.courierFeeCurrency = QStringLiteral("XTS");
    const qint64 fee = toHome(20, 0, rate("0.33"), s.currencies.home().decimals);
    const qint64 courierFee = toHome(10, 0, rate("0.33"), s.currencies.home().decimals);
    const Sale preview = s.sales.preview(foreign);
    QCOMPARE(preview.deliveryFee, fee);
    QCOMPARE(preview.total, 3000 + fee);
    QCOMPARE(preview.delivery.courierFee, courierFee);
    const qint64 foreignId = s.sales.post(foreign);
    sale = s.sales.sale(foreignId);
    QCOMPARE(sale.deliveryFee, fee);
    QCOMPARE(sale.delivery.feeCurrency, QStringLiteral("XTS"));
    QCOMPARE(sale.delivery.feeAmount, qint64(20));
    QCOMPARE(sale.delivery.courierFee, courierFee);
    QCOMPARE(sale.delivery.courierFeeCurrency, QStringLiteral("XTS"));
    QCOMPARE(sale.delivery.courierFeeAmount, qint64(10));
    const Delivery d = s.deliveries.delivery(s.deliveries.deliveryForSale(foreignId));
    QCOMPARE(d.deliveryFee, fee);
    QCOMPARE(d.feeCurrency, QStringLiteral("XTS"));
    QCOMPARE(d.feeAmount, qint64(20));
    QCOMPARE(d.courierFee, courierFee);
    // A home-currency fee keeps no typed currency (D18), and neither does a courier fee changed later.
    const Sale home = s.sales.sale(s.sales.post(deliverySale(ann, {line(kettle, 1)}, fast, 500)));
    QVERIFY(home.delivery.feeCurrency.isEmpty());
    QVERIFY(home.delivery.courierFeeCurrency.isEmpty());
    DeliveryChange change;
    change.courierId = fast;
    change.address = d.address;
    change.courierFee = 250;
    s.deliveries.change(d.id, change);
    QCOMPARE(s.deliveries.delivery(d.id).courierFee, qint64(250));
    QVERIFY(s.deliveries.delivery(d.id).courierFeeCurrency.isEmpty());

    // An inactive currency, or one with no rate that day, is refused.
    SaleInput noSuch = deliverySale(ann, {line(kettle, 1)}, fast, 20);
    noSuch.delivery.feeCurrency = QStringLiteral("XBA");
    QCOMPARE(errorField([&] { s.sales.preview(noSuch); }), QStringLiteral("deliveryFee"));
    SaleInput noRate = foreign;
    noRate.date = env.clock.today().addDays(-30);
    QVERIFY(errorField([&] { s.sales.preview(noRate); }) != kNone);
    checkInvariants(env);
}

void TstOptions::upgradeKeepsOldDeliveries()
{
    // D19: deliveries saved before build step 11 are paid by the customer and collected on delivery, with their
    // fees in the home currency.
    QTemporaryDir dir;
    Database db;
    db.open(dir.filePath(QStringLiteral("old.db")));
    migrate(db, 8);
    QCOMPARE(schemaVersion(db), 8);
    const QString at = QStringLiteral("2026-12-01T10:00:00.000Z");
    db.exec(QStringLiteral("PRAGMA foreign_keys = OFF"));
    db.exec(QStringLiteral("INSERT INTO couriers (id, name, default_fee, created_at) VALUES (1, 'Fast Bikes', 300, ?)"),
            {at});
    db.exec(QStringLiteral("INSERT INTO sales (id, number, sale_date, goods_total, delivery_fee, total, created_at) "
                           "VALUES (1, 'S-1', '2026-12-01', 1000, 200, 1200, ?)"),
            {at});
    db.exec(QStringLiteral("INSERT INTO deliveries (id, sale_id, address, courier_id, courier_fee, status, collected, "
                           "created_at) VALUES (1, 1, '1 High St', 1, 300, 'waiting', 0, ?)"),
            {at});
    db.exec(QStringLiteral("PRAGMA foreign_keys = ON"));
    migrate(db);
    QCOMPARE(schemaVersion(db), latestSchemaVersion());
    QCOMPARE(db.scalarInt(QStringLiteral("SELECT on_account + shop_pays FROM deliveries WHERE id = 1")), qint64(0));
    QCOMPARE(db.scalarInt(QStringLiteral("SELECT count(*) FROM deliveries WHERE fee_currency IS NULL AND fee_amount "
                                         "IS NULL AND courier_fee_currency IS NULL AND courier_fee_amount IS NULL")),
             qint64(1));
}

QTEST_GUILESS_MAIN(TstOptions)
#include "tst_options.moc"

// Selling (build step 5): customers, sales with discounts, split payments in any currency, credit, approvals, voids,
// returns and exchanges. Every scenario ends by checking the invariants.

#include "error.h"
#include "testsupport.h"

#include <QSharedPointer>
#include <QtTest>

using namespace sm;

namespace {

const qint64 kOne = 1000;
const QString kNone = QStringLiteral("(no error)");
const QString kNoField = QStringLiteral("(no field)");

qint64 rate(const char *text)
{
    qint64 r = 0;
    parseRate(QString::fromLatin1(text), &r);
    return r;
}

// A product with a selling price and, if asked, stock on the shop floor at a unit cost.
qint64 addProduct(test::Env &env, const QString &name, qint64 price, qint64 units = 0, qint64 unitCost = 0,
                  const char *unit = "pcs")
{
    Services &s = env.services();
    Product p;
    p.code = s.products.nextCode();
    p.name = name;
    for (const Unit &u : s.lists.units()) {
        if (u.symbol == QLatin1String(unit))
            p.unitId = u.id;
    }
    p.sellingPrice = price;
    p.costPrice = unitCost;
    const qint64 id = s.products.save(p);
    if (units > 0)
        s.stock.addOpeningStock(id, s.lists.shopLocation(), units * kOne, unitCost, env.clock.today());
    return id;
}

qint64 addCustomer(test::Env &env, const QString &name, const QString &phone = QString(), qint64 creditLimit = -1)
{
    Customer c;
    c.name = name;
    c.phone = phone;
    c.creditLimit = creditLimit;
    return env.services().customers.save(c);
}

qint64 methodOf(test::Env &env, MethodType type)
{
    for (const PaymentMethod &m : env.services().money.methods(true)) {
        if (m.type == type)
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

SalePaymentInput part(qint64 method, qint64 amount, const QString &currency = QString())
{
    SalePaymentInput p;
    p.methodId = method;
    p.amount = amount;
    p.currency = currency;
    return p;
}

SaleInput saleOf(const QList<SaleLineInput> &lines, const QList<SalePaymentInput> &payments = QList<SalePaymentInput>(),
                 qint64 customer = 0)
{
    SaleInput s;
    s.lines = lines;
    s.payments = payments;
    s.customerId = customer;
    return s;
}

ReturnLineInput back(qint64 saleLineId, qint64 units, bool damaged = false)
{
    ReturnLineInput l;
    l.saleLineId = saleLineId;
    l.quantity = units * kOne;
    l.damaged = damaged;
    return l;
}

qint64 returnReason(test::Env &env)
{
    return env.services().lists.items(ListKind::ReturnReason).first().id;
}

ReturnInput returnOf(test::Env &env, qint64 sale, const QList<ReturnLineInput> &lines)
{
    ReturnInput r;
    r.saleId = sale;
    r.lines = lines;
    r.reasonId = returnReason(env);
    return r;
}

qint64 firstLine(test::Env &env, qint64 sale)
{
    return env.services().sales.saleForReturn(sale).lines.first().id;
}

qint64 drawer(test::Env &env, const QString &currency = QStringLiteral("USD"))
{
    Services &s = env.services();
    return s.money.account(s.money.cashDrawer(currency)).balance;
}

qint64 shopStock(test::Env &env, qint64 product)
{
    return env.services().stock.onHand(product, env.services().lists.shopLocation());
}

qint64 damagedStock(test::Env &env, qint64 product)
{
    return env.services().stock.onHand(product, env.services().lists.damagedLocation());
}

qint64 adminId(test::Env &env)
{
    return env.services().approvals.approvers().first().id;
}

// The field of the Error the call throws, kNoField for one without, or kNone when it throws nothing.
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

// The approval the call asks for, or null when it asks for none.
template <typename F>
QSharedPointer<ApprovalNeeded> approvalAsked(F f)
{
    try {
        f();
    } catch (const ApprovalNeeded &e) {
        return QSharedPointer<ApprovalNeeded>(new ApprovalNeeded(e));
    } catch (const Error &e) {
        qWarning("not an approval: %s", e.what());
    }
    return QSharedPointer<ApprovalNeeded>();
}

void checkInvariants(test::Env &env)
{
    const QStringList problems = test::invariantProblems(env.db);
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QStringLiteral("; "))));
}

} // namespace

class TstSelling : public QObject
{
    Q_OBJECT

private slots:
    void customers();
    void cashSale();
    void discountsAreShared();
    void foreignCash();
    void cardPaysOnlyWhatIsDue();
    void creditSales();
    void creditLimit();
    void customerAccounts();
    void clerkApprovals();
    void pinLockout();
    void sellingBelowZero();
    void damagedGoods();
    void voidingASale();
    void returnsRefundExactly();
    void returnsReduceWhatIsOwedFirst();
    void storeCredit();
    void exchanges();
    void returnPeriodAndReturnsWithoutTheSale();
    void voidingAReturn();
    void clerkSeesOwnSalesOfTheDay();
    void erasingACustomer();
    void printSettings();
};

void TstSelling::customers()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"), QStringLiteral("+1 (555) 010-0100"));
    const qint64 phoneOnly = addCustomer(env, QString(), QStringLiteral("555-0101"));
    QCOMPARE(s.customers.customer(phoneOnly).displayName(), QStringLiteral("555-0101"));

    QCOMPARE(errorField([&] { addCustomer(env, QStringLiteral("  ")); }), QStringLiteral("name"));
    QCOMPARE(errorField([&] { addCustomer(env, QStringLiteral("Other"), QStringLiteral("+1 (555) 010-0100")); }),
             QStringLiteral("phone"));

    // Found by part of the name, or by the digits of the phone number however it was typed.
    QCOMPARE(s.customers.find(QStringLiteral("ann")).size(), 1);
    QVERIFY(s.customers.find(QStringLiteral("zed")).isEmpty());
    QCOMPARE(s.customers.find(QStringLiteral("0100100")).first().id, ann);
    QCOMPARE(s.customers.customers(QStringLiteral("0101")).size(), 1);

    s.customers.setActive(phoneOnly, false);
    QCOMPARE(s.customers.customers().size(), 1);
    QCOMPARE(s.customers.customers(QString(), true).size(), 2);
    QVERIFY(s.customers.find(QStringLiteral("0101")).isEmpty());

    // Payment terms: the shop's, unless the customer has their own.
    QCOMPARE(s.customers.defaultPaymentTerms(), 30);
    s.customers.setDefaultPaymentTerms(14);
    QCOMPARE(s.customers.paymentTerms(s.customers.customer(ann)), 14);
    Customer c = s.customers.customer(ann);
    c.paymentTerms = 7;
    c.creditLimit = 50000;
    s.customers.save(c);
    QCOMPARE(s.customers.paymentTerms(s.customers.customer(ann)), 7);
    QCOMPARE(s.customers.customer(ann).creditLimit, qint64(50000));
    c.paymentTerms = 400;
    QCOMPARE(errorField([&] { s.customers.save(c); }), QStringLiteral("paymentTerms"));

    // A clerk adds and edits customers too.
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QVERIFY(addCustomer(env, QStringLiteral("Ben Okafor")) > 0);
    QCOMPARE(errorField([&] { s.customers.setDefaultPaymentTerms(10); }), kNoField);
    checkInvariants(env);
}

void TstSelling::cashSale()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 hammer = addProduct(env, QStringLiteral("Hammer"), 2000, 10, 800);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 before = drawer(env);

    QCOMPARE(errorField([&] { s.sales.post(saleOf({})); }), QStringLiteral("lines"));

    const SaleInput in = saleOf({line(hammer, 2)}, {part(cash, 5000)});
    const Sale p = s.sales.preview(in);
    QCOMPARE(p.total, qint64(4000));
    QCOMPARE(p.due, qint64(4000));
    QCOMPARE(p.change, qint64(1000));
    QCOMPARE(p.changeAmount, qint64(1000));
    QCOMPARE(p.changeCurrency, QStringLiteral("USD"));
    QCOMPARE(p.paid, qint64(4000));
    QCOMPARE(p.remaining, qint64(0));
    QCOMPARE(p.rounding, qint64(0));
    QVERIFY(p.needs.isEmpty());
    QCOMPARE(p.payments.size(), 2);
    QVERIFY(p.payments.last().change);

    const qint64 id = s.sales.post(in);
    const Sale sale = s.sales.sale(id);
    QCOMPARE(sale.number, QStringLiteral("S-2026-000001"));
    QCOMPARE(sale.lines.size(), 1);
    QCOMPARE(sale.lines.first().cost, qint64(1600));
    QCOMPARE(sale.lines.first().netTotal, qint64(4000));
    QCOMPARE(sale.outstanding, qint64(0));
    QCOMPARE(sale.change, qint64(1000));
    QCOMPARE(sale.payments.size(), 2);
    QCOMPARE(sale.clerk, QStringLiteral("admin"));
    QCOMPARE(shopStock(env, hammer), 8 * kOne);
    QCOMPARE(drawer(env) - before, qint64(4000));
    QCOMPARE(s.sales.findByNumber(sale.number), id);

    // Paying less with no customer: someone has to owe the rest.
    QCOMPARE(errorField([&] { s.sales.post(saleOf({line(hammer, 1)}, {part(cash, 1000)})); }), QStringLiteral("customer"));
    checkInvariants(env);
}

void TstSelling::discountsAreShared()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 glue = addProduct(env, QStringLiteral("Glue"), 1000, 5, 300);
    const qint64 paint = addProduct(env, QStringLiteral("Paint"), 2000, 5, 900);
    const qint64 rice = addProduct(env, QStringLiteral("Rice"), 400, 10, 150, "kg");
    const qint64 cash = methodOf(env, MethodType::Cash);

    SaleLineInput a = line(glue, 1);
    a.discount = 100;
    SaleLineInput b = line(paint, 1);
    b.discountPercent = 1000; // 10%
    SaleLineInput c;
    c.productId = rice;
    c.quantity = 1250; // 1.250 kg at 4.00 is 5.00
    SaleInput in = saleOf({a, b, c});
    in.saleDiscount = 100;
    Sale p = s.sales.preview(in);
    QCOMPARE(p.goodsTotal, qint64(3500));
    QCOMPARE(p.lineDiscounts, qint64(300));
    QCOMPARE(p.saleDiscount, qint64(100));
    QCOMPARE(p.total, qint64(3100));
    // The sale's 1.00 is shared over 9.00, 18.00 and 5.00 by value, to the cent.
    QCOMPARE(p.lines.at(0).saleDiscountShare, qint64(28));
    QCOMPARE(p.lines.at(1).saleDiscountShare, qint64(56));
    QCOMPARE(p.lines.at(2).saleDiscountShare, qint64(16));
    qint64 nets = 0;
    for (const SaleLine &l : p.lines)
        nets += l.netTotal;
    QCOMPARE(nets, p.total);

    in.saleDiscount = 0;
    in.saleDiscountPercent = 500; // 5% of 32.00
    p = s.sales.preview(in);
    QCOMPARE(p.saleDiscount, qint64(160));
    QCOMPARE(p.total, qint64(3040));
    in.payments << part(cash, 3040);
    const Sale sale = s.sales.sale(s.sales.post(in));
    QCOMPARE(sale.total, qint64(3040));
    QCOMPARE(sale.lines.at(2).quantity, qint64(1250));
    QCOMPARE(shopStock(env, rice), qint64(8750));

    SaleLineInput tooMuch = line(glue, 1);
    tooMuch.discount = 1100;
    QCOMPARE(errorField([&] { s.sales.preview(saleOf({tooMuch})); }), QStringLiteral("lines"));
    SaleInput bigSaleDiscount = saleOf({line(glue, 1)});
    bigSaleDiscount.saleDiscount = 1001;
    QCOMPARE(errorField([&] { s.sales.preview(bigSaleDiscount); }), QStringLiteral("saleDiscount"));
    SaleLineInput half;
    half.productId = glue;
    half.quantity = 500; // half a piece
    QCOMPARE(errorField([&] { s.sales.preview(saleOf({half})); }), QStringLiteral("lines"));
    checkInvariants(env);
}

void TstSelling::foreignCash()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    Currency xts;
    xts.code = QStringLiteral("XTS");
    xts.name = QStringLiteral("Test money");
    xts.symbol = QStringLiteral("T");
    xts.decimals = 0;
    s.currencies.addCurrency(xts, true);
    s.currencies.setRate(QStringLiteral("XTS"), env.clock.today(), rate("0.33"));
    Currency xtt = xts;
    xtt.code = QStringLiteral("XTT");
    s.currencies.addCurrency(xtt, false);
    const qint64 lamp = addProduct(env, QStringLiteral("Lamp"), 1000, 20, 400);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const QString x = QStringLiteral("XTS");

    // 30 XTS is 9.90: the 0.10 short is less than one XTS, so it settles the sale and the shop takes the rounding.
    Sale p = s.sales.preview(saleOf({line(lamp, 1)}, {part(cash, 30, x)}));
    QCOMPARE(p.paid, qint64(990));
    QCOMPARE(p.rounding, qint64(10));
    QCOMPARE(p.remaining, qint64(0));
    // 31 XTS is 10.23: the 0.23 over is less than one XTS, so no change.
    p = s.sales.preview(saleOf({line(lamp, 1)}, {part(cash, 31, x)}));
    QCOMPARE(p.rounding, qint64(-23));
    QCOMPARE(p.change, qint64(0));
    QCOMPARE(p.payments.size(), 1);
    QCOMPARE(p.remaining, qint64(0));
    // 40 XTS is 13.20: 3.20 change in dollars,
    p = s.sales.preview(saleOf({line(lamp, 1)}, {part(cash, 40, x)}));
    QCOMPARE(p.change, qint64(320));
    QCOMPARE(p.changeCurrency, QStringLiteral("USD"));
    QCOMPARE(p.paid, qint64(1000));
    QCOMPARE(p.rounding, qint64(0));
    // or 10 XTS (3.30) in their own money.
    SaleInput in = saleOf({line(lamp, 1)}, {part(cash, 40, x)});
    in.changeCurrency = x;
    p = s.sales.preview(in);
    QCOMPARE(p.changeAmount, qint64(10));
    QCOMPARE(p.change, qint64(330));
    QCOMPARE(p.rounding, qint64(10));
    QCOMPARE(p.paid, qint64(990));
    QCOMPARE(p.remaining, qint64(0));
    const qint64 usd = drawer(env);
    s.sales.post(in);
    QCOMPARE(drawer(env, x), qint64(30));
    QCOMPARE(drawer(env), usd);
    QVERIFY(s.currencies.isUsed(x));

    // Split: 5.00 and 15 XTS (4.95). The last part is in XTS, so the 0.05 short is rounding.
    const qint64 split = s.sales.post(saleOf({line(lamp, 1)}, {part(cash, 500), part(cash, 15, x)}));
    QCOMPARE(s.sales.sale(split).rounding, qint64(5));
    QCOMPARE(s.sales.sale(split).outstanding, qint64(0));
    QCOMPARE(drawer(env, x), qint64(45));
    QCOMPARE(drawer(env) - usd, qint64(500));

    // In dollars, a cent short is still owed.
    QCOMPARE(s.sales.preview(saleOf({line(lamp, 1)}, {part(cash, 999)})).remaining, qint64(1));
    // No change in a currency the shop doesn't take as cash.
    in.changeCurrency = QStringLiteral("XTT");
    QCOMPARE(errorField([&] { s.sales.preview(in); }), QStringLiteral("changeCurrency"));
    // The "pay the rest" buttons: 10.00 is 30 XTS.
    QCOMPARE(s.sales.inCurrency(1000, x, env.clock.today()), qint64(30));
    checkInvariants(env);
}

void TstSelling::cardPaysOnlyWhatIsDue()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 kettle = addProduct(env, QStringLiteral("Kettle"), 2000, 5, 1000);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 card = methodOf(env, MethodType::Card);
    QCOMPARE(errorField([&] { s.sales.preview(saleOf({line(kettle, 1)}, {part(card, 2500)})); }),
             QStringLiteral("payAmount"));
    QCOMPARE(errorField([&] { s.sales.preview(saleOf({line(kettle, 1)}, {part(card, 0)})); }), QStringLiteral("payAmount"));

    const qint64 cardAccount = s.money.accountFor(card, QStringLiteral("USD"));
    const qint64 cardBefore = s.money.account(cardAccount).balance;
    const qint64 cashBefore = drawer(env);
    const SaleInput in = saleOf({line(kettle, 1)}, {part(card, 1500), part(cash, 1000)});
    QCOMPARE(s.sales.preview(in).change, qint64(500));
    s.sales.post(in);
    QCOMPARE(s.money.account(cardAccount).balance - cardBefore, qint64(1500));
    QCOMPARE(drawer(env) - cashBefore, qint64(500));
    checkInvariants(env);
}

void TstSelling::creditSales()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 drill = addProduct(env, QStringLiteral("Drill"), 5000, 10, 2500);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"));
    const QDate today = env.clock.today();

    const SaleInput in = saleOf({line(drill, 1)}, {part(cash, 1000)}, ann);
    const Sale p = s.sales.preview(in);
    QCOMPARE(p.outstanding, qint64(4000));
    QCOMPARE(p.dueDate, today.addDays(30));
    const qint64 first = s.sales.post(in);
    QCOMPARE(s.receivables.balance(ann).owed, qint64(4000));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(0));

    Customer c = s.customers.customer(ann);
    c.paymentTerms = 7;
    s.customers.save(c);
    const qint64 second = s.sales.post(saleOf({line(drill, 1)}, {}, ann));
    QCOMPARE(s.sales.sale(second).dueDate, today.addDays(7));
    QCOMPARE(s.sales.sale(second).outstanding, qint64(5000));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(9000));

    // Due first comes first.
    const QList<OpenSale> open = s.receivables.openSales(ann);
    QCOMPARE(open.size(), 2);
    QCOMPARE(open.at(0).saleId, second);
    QCOMPARE(open.at(1).saleId, first);
    QCOMPARE(s.receivables.openSales().size(), 2);

    const CustomerHistory h = s.customers.history(ann);
    QCOMPARE(h.totalSpent, qint64(10000));
    QCOMPARE(h.owed, qint64(9000));
    QCOMPARE(h.lastVisit, today);
    QCOMPARE(h.rows.size(), 2);
    QCOMPARE(s.customers.customers().first().balance, qint64(9000));
    QCOMPARE(s.customers.customers().first().lastVisit, today);
    checkInvariants(env);
}

void TstSelling::customerAccounts()
{
    // FR-K8: one balance either way, since when it is owed and what of it is overdue, and the list's balance filter.
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 drill = addProduct(env, QStringLiteral("Drill"), 5000, 20, 2500);
    const qint64 cap = addProduct(env, QStringLiteral("Cap"), 1000, 20, 300);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"));
    const qint64 ben = addCustomer(env, QStringLiteral("Ben Okafor"));
    const qint64 cy = addCustomer(env, QStringLiteral("Cy Mendes"));
    addCustomer(env, QStringLiteral("Dee Park"));
    const QDate start = env.clock.today();

    Customer c = s.customers.customer(ann);
    c.paymentTerms = 7;
    s.customers.save(c);
    s.sales.post(saleOf({line(drill, 1)}, {part(cash, 1000)}, ann)); // 40.00 owed, due in a week
    env.clock.advanceDays(3);
    s.sales.post(saleOf({line(drill, 1)}, {}, ann)); // 50.00, due on day 10
    s.sales.post(saleOf({line(drill, 1)}, {}, ben)); // 50.00, due in 30 days
    // Cy exchanges a drill for a cap, and keeps what is left as credit (FR-S12).
    const qint64 cySale = s.sales.post(saleOf({line(drill, 1)}, {part(cash, 5000)}, cy));
    const qint64 start2 = drawer(env);
    ReturnInput swap = returnOf(env, cySale, {back(firstLine(env, cySale), 1)});
    swap.keepAsCredit = true;
    qint64 capSale = 0;
    const qint64 r = s.returns.exchange(swap, saleOf({line(cap, 1)}), &capSale);
    QCOMPARE(s.returns.customerReturn(r).toExchange, qint64(1000));
    QCOMPARE(s.returns.customerReturn(r).credited, qint64(4000));
    QCOMPARE(s.returns.customerReturn(r).refunded, qint64(0));
    QCOMPARE(s.sales.sale(capSale).customerId, cy);
    QCOMPARE(drawer(env), start2);

    CustomerBalance a = s.receivables.account(ann);
    QCOMPARE(a.balance(), qint64(9000));
    QCOMPARE(a.owingSince, start);
    QCOMPARE(a.overdue, qint64(0));
    const CustomerBalance cyAccount = s.receivables.account(cy);
    QCOMPARE(cyAccount.balance(), qint64(-4000));
    QVERIFY(!cyAccount.owingSince.isValid());
    QCOMPARE(cyAccount.overdue, qint64(0));

    // Eight days on, the first sale is past its due date; the second isn't yet.
    env.clock.advanceDays(5);
    a = s.receivables.account(ann);
    QCOMPARE(a.overdue, qint64(4000));
    const CustomerHistory h = s.customers.history(ann);
    QCOMPARE(h.owingSince, start);
    QCOMPARE(h.overdue, qint64(4000));

    const auto names = [&](BalanceFilter filter) {
        QStringList list;
        for (const CustomerRow &row : s.customers.customers(QString(), false, filter))
            list << row.customer.name;
        return list;
    };
    QCOMPARE(names(BalanceFilter::Any).size(), 4);
    QCOMPARE(names(BalanceFilter::Owes), QStringList({QStringLiteral("Ann Lee"), QStringLiteral("Ben Okafor")}));
    QCOMPARE(names(BalanceFilter::Overdue), QStringList({QStringLiteral("Ann Lee")}));
    QCOMPARE(names(BalanceFilter::HasCredit), QStringList({QStringLiteral("Cy Mendes")}));
    const CustomerRow annRow = s.customers.customers(QStringLiteral("Ann")).first();
    QCOMPARE(annRow.balance, qint64(9000));
    QCOMPARE(annRow.owingSince, start);
    QCOMPARE(annRow.overdue, qint64(4000));
    // Search and the balance filter go together.
    QVERIFY(s.customers.customers(QStringLiteral("Ben"), false, BalanceFilter::Overdue).isEmpty());

    // A payment goes to what is due first: the overdue sale is paid, and Ann owes since the second sale.
    CustomerPaymentInput pay;
    pay.customerId = ann;
    pay.methodId = cash;
    pay.amount = 4000;
    s.customerPayments.pay(pay);
    a = s.receivables.account(ann);
    QCOMPARE(a.balance(), qint64(5000));
    QCOMPARE(a.overdue, qint64(0));
    QCOMPARE(a.owingSince, start.addDays(3));
    QCOMPARE(names(BalanceFilter::Overdue), QStringList());
    checkInvariants(env);
}

void TstSelling::creditLimit()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 drill = addProduct(env, QStringLiteral("Drill"), 5000, 10, 2500);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"), QString(), 3000);
    const qint64 admin = adminId(env);
    env.addClerk();

    // An admin is warned and confirms.
    SaleInput in = saleOf({line(drill, 1)}, {}, ann);
    const Sale p = s.sales.preview(in);
    QVERIFY(p.overCreditLimit);
    QVERIFY(!p.warning.isEmpty());
    QVERIFY(p.needs.isEmpty());
    QCOMPARE(errorField([&] { s.sales.post(in); }), QStringLiteral("customer"));
    in.overLimitConfirmed = true;
    s.sales.post(in);
    QCOMPARE(s.receivables.balance(ann).owed, qint64(5000));

    // A clerk needs an admin's approval.
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    SaleInput more = saleOf({line(drill, 1)}, {part(cash, 1000)}, ann);
    const QSharedPointer<ApprovalNeeded> asked = approvalAsked([&] { s.sales.post(more); });
    QVERIFY(asked);
    QCOMPARE(asked->action(), QStringLiteral("sale"));
    QCOMPARE(asked->needs().size(), 1);
    QVERIFY(asked->needs().first().key.startsWith(QLatin1String("creditLimit:")));
    more.approvalIds << s.approvals.approve(*asked, admin, QString::fromLatin1(test::Env::kAdminPassword),
                                            QStringLiteral("Known customer"));
    s.sales.post(more);
    QCOMPARE(s.receivables.balance(ann).owed, qint64(9000));

    // Paid in full, nothing is asked.
    s.sales.post(saleOf({line(drill, 1)}, {part(cash, 5000)}, ann));
    env.signInAs(QStringLiteral("admin"), QString::fromLatin1(test::Env::kAdminPassword));
    checkInvariants(env);
}

void TstSelling::clerkApprovals()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 tape = addProduct(env, QStringLiteral("Tape"), 1000, 50, 400);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 admin = adminId(env);
    const QString adminPassword = QString::fromLatin1(test::Env::kAdminPassword);

    QCOMPARE(errorField([&] { s.accounts.setOwnPin(QStringLiteral("12"), QStringLiteral("12"), adminPassword); }),
             QStringLiteral("pin"));
    QCOMPARE(errorField([&] { s.accounts.setOwnPin(QStringLiteral("1234"), QStringLiteral("1235"), adminPassword); }),
             QStringLiteral("pinAgain"));
    QCOMPARE(errorField([&] { s.accounts.setOwnPin(QStringLiteral("1234"), QStringLiteral("1234"), QStringLiteral("wrong")); }),
             QStringLiteral("pinPassword"));
    s.accounts.setOwnPin(QStringLiteral("1234"), QStringLiteral("1234"), adminPassword);
    QVERIFY(s.approvals.approvers().first().hasPin);
    // An admin's own discounts and prices need nothing.
    SaleLineInput big = line(tape, 1, 800);
    big.discountPercent = 5000;
    QVERIFY(s.sales.preview(saleOf({big})).needs.isEmpty());

    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    // Within the clerk's limit of 10%: nothing to ask.
    SaleLineInput ten = line(tape, 1);
    ten.discountPercent = 1000;
    s.sales.post(saleOf({ten}, {part(cash, 900)}));

    // Over it: approval, by the admin's PIN.
    SaleLineInput twenty = line(tape, 1);
    twenty.discountPercent = 2000;
    SaleInput in = saleOf({twenty}, {part(cash, 800)});
    const QSharedPointer<ApprovalNeeded> asked = approvalAsked([&] { s.sales.post(in); });
    QVERIFY(asked);
    QCOMPARE(asked->needs().size(), 1);
    QVERIFY(asked->needs().first().key.startsWith(QLatin1String("discount:")));
    QCOMPARE(errorField([&] { s.approvals.approve(*asked, admin, QStringLiteral("9999"), QString()); }),
             QStringLiteral("secret"));
    in.approvalIds << s.approvals.approve(*asked, admin, QStringLiteral("1234"), QStringLiteral("Regular customer"));
    const qint64 sale = s.sales.post(in);
    // An approval is for one sale.
    QVERIFY(approvalAsked([&] { s.sales.post(in); }));

    // A sale discount counts on each line, with the line's own.
    SaleInput shared = saleOf({ten}, {part(cash, 800)});
    shared.saleDiscount = 100;
    QVERIFY(approvalAsked([&] { s.sales.post(shared); }));

    // A price change, and a discount, on one approval.
    SaleLineInput cheaper = line(tape, 1, 900);
    cheaper.discountPercent = 2000;
    SaleInput both = saleOf({cheaper}, {part(cash, 720)});
    const QSharedPointer<ApprovalNeeded> two = approvalAsked([&] { s.sales.post(both); });
    QVERIFY(two);
    QCOMPARE(two->needs().size(), 2);
    QVERIFY(two->needs().first().key.startsWith(QLatin1String("price:")));
    // An approval for something else doesn't do.
    both.approvalIds = in.approvalIds;
    QVERIFY(approvalAsked([&] { s.sales.post(both); }));
    both.approvalIds << s.approvals.approve(*two, admin, adminPassword, QString());
    const Sale priced = s.sales.sale(s.sales.post(both));
    QCOMPARE(priced.lines.first().price, qint64(900));
    QCOMPARE(priced.lines.first().listPrice, qint64(1000));
    QCOMPARE(priced.total, qint64(720));

    // The admin raises the limit.
    env.signInAs(QStringLiteral("admin"), adminPassword);
    const QList<Approval> approvals = s.approvals.approvals(env.clock.today(), env.clock.today());
    QCOMPARE(approvals.size(), 2);
    QCOMPARE(approvals.last().documentId, sale);
    QVERIFY(approvals.last().used);
    QVERIFY(approvals.last().byPin);
    QCOMPARE(approvals.last().askedBy, QStringLiteral("clerk"));
    QCOMPARE(approvals.last().note, QStringLiteral("Regular customer"));
    QVERIFY(!approvals.first().byPin);
    s.sales.setClerkDiscountLimit(2500);
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    in.approvalIds.clear();
    s.sales.post(in);
    env.signInAs(QStringLiteral("admin"), adminPassword);
    checkInvariants(env);
}

void TstSelling::pinLockout()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 tape = addProduct(env, QStringLiteral("Tape"), 1000, 5, 400);
    const qint64 admin = adminId(env);
    const QString adminPassword = QString::fromLatin1(test::Env::kAdminPassword);
    s.accounts.setOwnPin(QStringLiteral("4321"), QStringLiteral("4321"), adminPassword);
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    const qint64 cash = methodOf(env, MethodType::Cash);
    const QSharedPointer<ApprovalNeeded> asked =
        approvalAsked([&] { s.sales.post(saleOf({line(tape, 1, 500)}, {part(cash, 500)})); });
    QVERIFY(asked);
    for (int i = 0; i < ApprovalService::kPinTries; ++i)
        QCOMPARE(errorField([&] { s.approvals.approve(*asked, admin, QStringLiteral("0000"), QString()); }),
                 QStringLiteral("secret"));
    // Stopped for a while, even with the right PIN; the password still works.
    QCOMPARE(errorField([&] { s.approvals.approve(*asked, admin, QStringLiteral("4321"), QString()); }),
             QStringLiteral("secret"));
    QVERIFY(s.approvals.approve(*asked, admin, adminPassword, QString()) > 0);
    env.clock.advanceSeconds((ApprovalService::kPinWindowMinutes + 1) * 60);
    QVERIFY(s.approvals.approve(*asked, admin, QStringLiteral("4321"), QString()) > 0);

    // Without a PIN, only the password.
    env.signInAs(QStringLiteral("admin"), adminPassword);
    s.accounts.setOwnPin(QString(), QString(), adminPassword);
    QVERIFY(!s.approvals.approvers().first().hasPin);
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QCOMPARE(errorField([&] { s.approvals.approve(*asked, admin, QStringLiteral("4321"), QString()); }),
             QStringLiteral("secret"));
    checkInvariants(env);
}

void TstSelling::sellingBelowZero()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 saw = addProduct(env, QStringLiteral("Saw"), 1000, 1, 500);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 admin = adminId(env);
    const QString adminPassword = QString::fromLatin1(test::Env::kAdminPassword);
    env.addClerk();

    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    SaleInput in = saleOf({line(saw, 1), line(saw, 1)}, {part(cash, 2000)});
    const QSharedPointer<ApprovalNeeded> asked = approvalAsked([&] { s.sales.post(in); });
    QVERIFY(asked);
    QCOMPARE(asked->needs().size(), 1);
    QCOMPARE(asked->needs().first().key, QStringLiteral("belowZero:%1:2000").arg(saw));
    in.approvalIds << s.approvals.approve(*asked, admin, adminPassword, QString());
    s.sales.post(in);
    QCOMPARE(shopStock(env, saw), -kOne);

    env.signInAs(QStringLiteral("admin"), adminPassword);
    SaleInput more = saleOf({line(saw, 1)}, {part(cash, 1000)});
    QVERIFY(s.sales.preview(more).needsBelowZeroReason);
    QCOMPARE(errorField([&] { s.sales.post(more); }), QStringLiteral("belowZeroReason"));
    more.belowZeroReason = QStringLiteral("More arrive tomorrow");
    s.sales.post(more);
    QCOMPARE(shopStock(env, saw), -2 * kOne);

    s.sales.setBelowZeroFreely(true);
    QVERIFY(!s.sales.preview(more).needsBelowZeroReason);
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    s.sales.post(saleOf({line(saw, 1)}, {part(cash, 1000)}));
    QCOMPARE(shopStock(env, saw), -3 * kOne);
    env.signInAs(QStringLiteral("admin"), adminPassword);
    checkInvariants(env);
}

void TstSelling::damagedGoods()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 vase = addProduct(env, QStringLiteral("Vase"), 2000, 5, 1000);
    const qint64 cash = methodOf(env, MethodType::Cash);
    s.damage.report(vase, s.lists.shopLocation(), 2 * kOne, s.lists.items(ListKind::DamageReason).first().id,
                    QStringLiteral("Chipped"));
    const qint64 report = s.damage.reports().first().id;
    s.damage.putOnSale(report, 500);
    QCOMPARE(s.damage.onSale(vase).size(), 1);

    SaleLineInput chipped = line(vase, 1);
    chipped.damageReportId = report;
    const Sale p = s.sales.preview(saleOf({chipped}, {part(cash, 500)}));
    QCOMPARE(p.total, qint64(500));
    QCOMPARE(p.lines.first().locationId, s.lists.damagedLocation());
    s.sales.post(saleOf({chipped}, {part(cash, 500)}));
    QCOMPARE(s.damage.damageReport(report).quantityLeft, kOne);
    QVERIFY(s.damage.damageReport(report).status == DamageStatus::ForSale);
    QCOMPARE(damagedStock(env, vase), kOne);
    QCOMPARE(shopStock(env, vase), 3 * kOne);

    SaleLineInput two = chipped;
    two.quantity = 2 * kOne;
    QCOMPARE(errorField([&] { s.sales.preview(saleOf({two})); }), QStringLiteral("lines"));
    const qint64 last = s.sales.post(saleOf({chipped}, {part(cash, 500)}));
    QVERIFY(s.damage.damageReport(report).status == DamageStatus::Sold);
    QVERIFY(s.damage.onSale(vase).isEmpty());
    QCOMPARE(errorField([&] { s.sales.preview(saleOf({chipped})); }), QStringLiteral("lines"));

    // A void puts it back on sale.
    s.sales.voidSale(last, QStringLiteral("Wrong item"));
    QVERIFY(s.damage.damageReport(report).status == DamageStatus::ForSale);
    QCOMPARE(s.damage.damageReport(report).quantityLeft, kOne);
    QCOMPARE(damagedStock(env, vase), kOne);
    checkInvariants(env);
}

void TstSelling::voidingASale()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 nails = addProduct(env, QStringLiteral("Nails"), 1000, 10, 400);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"));
    const qint64 admin = adminId(env);
    const QString adminPassword = QString::fromLatin1(test::Env::kAdminPassword);
    const qint64 before = drawer(env);

    const qint64 id = s.sales.post(saleOf({line(nails, 3)}, {part(cash, 2000)}, ann));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(1000));
    QCOMPARE(errorField([&] { s.sales.voidSale(id, QStringLiteral("  ")); }), QStringLiteral("reason"));
    s.sales.voidSale(id, QStringLiteral("Rang up wrong"));
    const Sale v = s.sales.sale(id);
    QVERIFY(v.voided);
    QCOMPARE(v.voidReason, QStringLiteral("Rang up wrong"));
    QCOMPARE(v.outstanding, qint64(0));
    QCOMPARE(shopStock(env, nails), 10 * kOne);
    QCOMPARE(drawer(env), before);
    QCOMPARE(s.receivables.balance(ann).owed, qint64(0));
    QVERIFY(s.receivables.openSales(ann).isEmpty());
    QCOMPARE(errorField([&] { s.sales.voidSale(id, QStringLiteral("Again")); }), kNoField);
    SaleFilter voided;
    voided.status = 1;
    QCOMPARE(s.sales.sales(voided).size(), 1);
    SaleFilter standing;
    standing.status = 0;
    QCOMPARE(s.sales.sales(standing).size(), 0);
    QCOMPARE(s.customers.history(ann).totalSpent, qint64(0));

    // Only on the same day.
    const qint64 yesterday = s.sales.post(saleOf({line(nails, 1)}, {part(cash, 1000)}));
    env.clock.advanceDays(1);
    QCOMPARE(errorField([&] { s.sales.voidSale(yesterday, QStringLiteral("Late")); }), kNoField);

    // A clerk needs approval.
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    const qint64 clerks = s.sales.post(saleOf({line(nails, 1)}, {part(cash, 1000)}));
    const QSharedPointer<ApprovalNeeded> asked = approvalAsked([&] { s.sales.voidSale(clerks, QStringLiteral("Mistake")); });
    QVERIFY(asked);
    QCOMPARE(asked->action(), QStringLiteral("voidSale"));
    const qint64 ok = s.approvals.approve(*asked, admin, adminPassword, QString());
    s.sales.voidSale(clerks, QStringLiteral("Mistake"), {ok});
    QVERIFY(s.sales.sale(clerks).voided);

    // Not once goods have come back.
    env.signInAs(QStringLiteral("admin"), adminPassword);
    const qint64 returned = s.sales.post(saleOf({line(nails, 2)}, {part(cash, 2000)}));
    s.returns.post(returnOf(env, returned, {back(firstLine(env, returned), 1)}));
    QCOMPARE(errorField([&] { s.sales.voidSale(returned, QStringLiteral("Mistake")); }), kNoField);
    QVERIFY(!s.sales.sale(returned).voided);
    checkInvariants(env);
}

void TstSelling::returnsRefundExactly()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 bulb = addProduct(env, QStringLiteral("Bulb"), 1000, 10, 333);
    const qint64 cash = methodOf(env, MethodType::Cash);

    SaleInput in = saleOf({line(bulb, 3)}, {part(cash, 2900)});
    in.saleDiscount = 100;
    const qint64 id = s.sales.post(in);
    const SaleLine sold = s.sales.sale(id).lines.first();
    QCOMPARE(sold.netTotal, qint64(2900));
    QCOMPARE(sold.cost, qint64(999));
    const qint64 before = drawer(env);

    // 29.00 for three, one at a time: 9.67, 9.66 and 9.67, exactly 29.00 in all.
    const qint64 values[] = {967, 966, 967};
    for (qint64 value : values) {
        const CustomerReturn preview = s.returns.preview(returnOf(env, id, {back(sold.id, 1)}));
        QCOMPARE(preview.value, value);
        const CustomerReturn r = s.returns.customerReturn(s.returns.post(returnOf(env, id, {back(sold.id, 1)})));
        QCOMPARE(r.value, value);
        QCOMPARE(r.refunded, value);
        QCOMPARE(r.refundAmount, value);
        QCOMPARE(r.lines.first().cost, qint64(333));
        QCOMPARE(r.saleNumber, s.sales.sale(id).number);
    }
    QCOMPARE(before - drawer(env), qint64(2900));
    QCOMPARE(shopStock(env, bulb), 10 * kOne);
    const SaleReturnableLine left = s.returns.returnable(id).first();
    QCOMPARE(left.quantityLeft, qint64(0));
    QCOMPARE(left.valueLeft, qint64(0));
    QCOMPARE(s.sales.sale(id).returnNumbers.size(), 3);
    QCOMPARE(errorField([&] { s.returns.post(returnOf(env, id, {back(sold.id, 1)})); }), QStringLiteral("lines"));
    // The movements name the sale and the returns.
    MovementFilter mf;
    mf.productId = bulb;
    mf.kinds = {MovementKind::Sale};
    QCOMPARE(s.stock.movements(mf).first().documentNumber, s.sales.sale(id).number);
    mf.kinds = {MovementKind::CustomerReturn};
    QCOMPARE(s.stock.movements(mf).first().documentNumber, s.sales.sale(id).returnNumbers.last());

    // Damaged goods go to Damaged, with a report for an admin to decide on.
    const qint64 second = s.sales.post(saleOf({line(bulb, 1)}, {part(cash, 1000)}));
    ReturnInput noReason = returnOf(env, second, {back(firstLine(env, second), 1, true)});
    noReason.reasonId = 0;
    QCOMPARE(errorField([&] { s.returns.post(noReason); }), QStringLiteral("reason"));
    const CustomerReturn damaged =
        s.returns.customerReturn(s.returns.post(returnOf(env, second, {back(firstLine(env, second), 1, true)})));
    QVERIFY(damaged.lines.first().damaged);
    QCOMPARE(damagedStock(env, bulb), kOne);
    const DamageReport report = s.damage.damageReport(damaged.lines.first().damageReportId);
    QVERIFY(report.status == DamageStatus::Open);
    QCOMPARE(report.quantityLeft, kOne);
    QCOMPARE(s.damage.reports(true).size(), 1);

    // A voided sale can't be returned.
    const qint64 third = s.sales.post(saleOf({line(bulb, 1)}, {part(cash, 1000)}));
    s.sales.voidSale(third, QStringLiteral("Mistake"));
    QCOMPARE(errorField([&] { s.returns.post(returnOf(env, third, {back(firstLine(env, third), 1)})); }),
             QStringLiteral("sale"));
    checkInvariants(env);
}

void TstSelling::returnsReduceWhatIsOwedFirst()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 rope = addProduct(env, QStringLiteral("Rope"), 1000, 10, 400);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"));
    const qint64 id = s.sales.post(saleOf({line(rope, 3)}, {part(cash, 1000)}, ann));
    const qint64 l = firstLine(env, id);
    const qint64 before = drawer(env);

    CustomerReturn r = s.returns.customerReturn(s.returns.post(returnOf(env, id, {back(l, 1)})));
    QCOMPARE(r.reducesOwed, qint64(1000));
    QCOMPARE(r.refunded, qint64(0));
    QCOMPARE(s.sales.sale(id).outstanding, qint64(1000));
    r = s.returns.customerReturn(s.returns.post(returnOf(env, id, {back(l, 1)})));
    QCOMPARE(r.reducesOwed, qint64(1000));
    QCOMPARE(s.sales.sale(id).outstanding, qint64(0));
    QCOMPARE(drawer(env), before);
    r = s.returns.customerReturn(s.returns.post(returnOf(env, id, {back(l, 1)})));
    QCOMPARE(r.reducesOwed, qint64(0));
    QCOMPARE(r.refunded, qint64(1000));
    QCOMPARE(before - drawer(env), qint64(1000));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(0));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(0));
    QCOMPARE(s.customers.history(ann).totalSpent, qint64(0));
    QCOMPARE(s.customers.history(ann).rows.size(), 4);
    checkInvariants(env);
}

void TstSelling::storeCredit()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 mug = addProduct(env, QStringLiteral("Mug"), 1000, 20, 400);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"));
    const qint64 before = drawer(env);

    const qint64 first = s.sales.post(saleOf({line(mug, 2)}, {part(cash, 2000)}, ann));
    ReturnInput keep = returnOf(env, first, {back(firstLine(env, first), 1)});
    keep.keepAsCredit = true;
    const CustomerReturn kept = s.returns.customerReturn(s.returns.post(keep));
    QCOMPARE(kept.credited, qint64(1000));
    QCOMPARE(kept.refunded, qint64(0));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(1000));
    QCOMPARE(drawer(env) - before, qint64(2000));

    // No customer, no credit.
    const qint64 anonymous = s.sales.post(saleOf({line(mug, 1)}, {part(cash, 1000)}));
    ReturnInput nobody = returnOf(env, anonymous, {back(firstLine(env, anonymous), 1)});
    nobody.keepAsCredit = true;
    QCOMPARE(errorField([&] { s.returns.post(nobody); }), QStringLiteral("customer"));

    // The next sale uses the credit.
    const SaleInput next = saleOf({line(mug, 2)}, {part(cash, 1000)}, ann);
    const Sale p = s.sales.preview(next);
    QCOMPARE(p.creditUsed, qint64(1000));
    QCOMPARE(p.due, qint64(1000));
    const qint64 second = s.sales.post(next);
    QCOMPARE(s.sales.sale(second).creditUsed, qint64(1000));
    QCOMPARE(s.sales.sale(second).outstanding, qint64(0));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(0));

    // Credit kept pays what the customer owes first.
    const qint64 owing = s.sales.post(saleOf({line(mug, 1)}, {}, ann));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(1000));
    ReturnInput both = returnOf(env, second, {back(firstLine(env, second), 2)});
    both.keepAsCredit = true;
    s.returns.post(both);
    QCOMPARE(s.sales.sale(owing).outstanding, qint64(0));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(0));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(1000));

    // A void gives the credit used on the sale back.
    s.sales.voidSale(owing, QStringLiteral("Mistake"));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(2000));
    QCOMPARE(s.customers.history(ann).credit, qint64(2000));
    checkInvariants(env);
}

void TstSelling::exchanges()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 shirt = addProduct(env, QStringLiteral("Shirt"), 2500, 5, 1000);
    const qint64 jacket = addProduct(env, QStringLiteral("Jacket"), 3000, 5, 1500);
    const qint64 cap = addProduct(env, QStringLiteral("Cap"), 1000, 5, 300);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 first = s.sales.post(saleOf({line(shirt, 1)}, {part(cash, 2500)}));
    const qint64 start = drawer(env);

    // Dearer: the shirt pays 25.00 of the jacket, 5.00 more is paid.
    qint64 jacketSale = 0;
    const qint64 r1 = s.returns.exchange(returnOf(env, first, {back(firstLine(env, first), 1)}),
                                         saleOf({line(jacket, 1)}, {part(cash, 500)}), &jacketSale);
    const CustomerReturn up = s.returns.customerReturn(r1);
    QCOMPARE(up.toExchange, qint64(2500));
    QCOMPARE(up.refunded, qint64(0));
    QCOMPARE(up.exchangeSaleId, jacketSale);
    const Sale js = s.sales.sale(jacketSale);
    QCOMPARE(js.total, qint64(3000));
    QCOMPARE(js.exchangeCredit, qint64(2500));
    QCOMPARE(js.due, qint64(500));
    QCOMPARE(js.outstanding, qint64(0));
    QCOMPARE(drawer(env) - start, qint64(500));
    QCOMPARE(shopStock(env, shirt), 5 * kOne);
    QCOMPARE(shopStock(env, jacket), 4 * kOne);
    // The new sale goes only with its return.
    QCOMPARE(errorField([&] { s.sales.voidSale(jacketSale, QStringLiteral("Mistake")); }), kNoField);

    // Cheaper: the jacket pays for the cap and 20.00 comes back.
    qint64 capSale = 0;
    const qint64 r2 = s.returns.exchange(returnOf(env, jacketSale, {back(firstLine(env, jacketSale), 1)}),
                                         saleOf({line(cap, 1)}), &capSale);
    const CustomerReturn down = s.returns.customerReturn(r2);
    QCOMPARE(down.value, qint64(3000));
    QCOMPARE(down.toExchange, qint64(1000));
    QCOMPARE(down.refunded, qint64(2000));
    QCOMPARE(s.sales.sale(capSale).due, qint64(0));
    QCOMPARE(s.sales.sale(capSale).outstanding, qint64(0));
    QCOMPARE(drawer(env) - start, qint64(-1500));

    // Voiding the exchange voids its new sale and takes the refund back.
    s.returns.voidReturn(r2, QStringLiteral("Changed their mind"));
    QVERIFY(s.sales.sale(capSale).voided);
    QCOMPARE(shopStock(env, cap), 5 * kOne);
    QCOMPARE(shopStock(env, jacket), 4 * kOne);
    QCOMPARE(drawer(env) - start, qint64(500));
    QCOMPARE(s.returns.returnable(jacketSale).first().quantityLeft, kOne);
    // With that return void, the first exchange can be voided too.
    s.returns.voidReturn(r1, QStringLiteral("Changed their mind"));
    QVERIFY(s.sales.sale(jacketSale).voided);
    QCOMPARE(shopStock(env, shirt), 4 * kOne);
    QCOMPARE(shopStock(env, jacket), 5 * kOne);
    QCOMPARE(drawer(env), start);
    checkInvariants(env);
}

void TstSelling::returnPeriodAndReturnsWithoutTheSale()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 pan = addProduct(env, QStringLiteral("Pan"), 1000, 10, 600);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 admin = adminId(env);
    const QString adminPassword = QString::fromLatin1(test::Env::kAdminPassword);
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    const qint64 id = s.sales.post(saleOf({line(pan, 3)}, {part(cash, 3000)}));
    const QString number = s.sales.sale(id).number;
    const qint64 l = firstLine(env, id);

    // Within the 14 days, a clerk takes it back from any sale.
    env.clock.advanceDays(14);
    QCOMPARE(s.returns.findSales(number).size(), 1);
    QCOMPARE(errorField([&] { s.sales.sale(id); }), kNoField);
    s.returns.post(returnOf(env, id, {back(l, 1)}));
    // After them, with approval.
    env.clock.advanceDays(1);
    ReturnInput late = returnOf(env, id, {back(l, 1)});
    const QSharedPointer<ApprovalNeeded> asked = approvalAsked([&] { s.returns.post(late); });
    QVERIFY(asked);
    QCOMPARE(asked->needs().first().key, QStringLiteral("lateReturn:%1").arg(id));
    late.approvalIds << s.approvals.approve(*asked, admin, adminPassword, QString());
    s.returns.post(late);

    // Without the sale: the price paid is typed, and the goods come back at the average cost.
    ReturnLineInput w;
    w.productId = pan;
    w.quantity = kOne;
    ReturnInput without;
    without.reasonId = returnReason(env);
    without.lines << w;
    QCOMPARE(errorField([&] { s.returns.preview(without); }), QStringLiteral("lines"));
    without.lines.first().value = 900;
    const QSharedPointer<ApprovalNeeded> noSale = approvalAsked([&] { s.returns.post(without); });
    QVERIFY(noSale);
    QVERIFY(noSale->needs().first().key.startsWith(QLatin1String("returnWithoutSale:")));
    without.approvalIds << s.approvals.approve(*noSale, admin, adminPassword, QString());
    const qint64 before = drawer(env);
    const CustomerReturn r = s.returns.customerReturn(s.returns.post(without));
    QCOMPARE(r.refunded, qint64(900));
    QCOMPARE(r.lines.first().cost, qint64(600));
    QCOMPARE(before - drawer(env), qint64(900));
    QCOMPARE(shopStock(env, pan), 10 * kOne);

    // The admin sets a longer period.
    env.signInAs(QStringLiteral("admin"), adminPassword);
    s.returns.setReturnDays(30);
    QCOMPARE(s.returns.returnDays(), 30);
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    s.returns.post(returnOf(env, id, {back(l, 1)}));
    env.signInAs(QStringLiteral("admin"), adminPassword);
    checkInvariants(env);
}

void TstSelling::voidingAReturn()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 jug = addProduct(env, QStringLiteral("Jug"), 1500, 10, 700);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 id = s.sales.post(saleOf({line(jug, 2)}, {part(cash, 3000)}));
    const qint64 l = firstLine(env, id);
    const qint64 before = drawer(env);

    const qint64 r = s.returns.post(returnOf(env, id, {back(l, 1)}));
    QCOMPARE(errorField([&] { s.returns.voidReturn(r, QString()); }), QStringLiteral("reason"));
    s.returns.voidReturn(r, QStringLiteral("Entered by mistake"));
    QVERIFY(s.returns.customerReturn(r).voided);
    QCOMPARE(drawer(env), before);
    QCOMPARE(shopStock(env, jug), 8 * kOne);
    QCOMPARE(s.returns.returnable(id).first().quantityLeft, 2 * kOne);
    QVERIFY(s.sales.sale(id).returnNumbers.isEmpty());
    QCOMPARE(errorField([&] { s.returns.voidReturn(r, QStringLiteral("Again")); }), kNoField);

    // A damaged return goes back while its report is undecided, not after.
    const qint64 d1 = s.returns.post(returnOf(env, id, {back(l, 1, true)}));
    const qint64 report1 = s.returns.customerReturn(d1).lines.first().damageReportId;
    s.returns.voidReturn(d1, QStringLiteral("Mistake"));
    QVERIFY(s.damage.reports(true).isEmpty());
    QCOMPARE(damagedStock(env, jug), qint64(0));
    Q_UNUSED(report1)
    const qint64 d2 = s.returns.post(returnOf(env, id, {back(l, 1, true)}));
    s.damage.writeOff(s.returns.customerReturn(d2).lines.first().damageReportId);
    QCOMPARE(errorField([&] { s.returns.voidReturn(d2, QStringLiteral("Mistake")); }), kNoField);
    QVERIFY(!s.returns.customerReturn(d2).voided);

    // Only the same day, and only by an admin.
    const qint64 d3 = s.returns.post(returnOf(env, id, {back(l, 1)}));
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QCOMPARE(errorField([&] { s.returns.voidReturn(d3, QStringLiteral("Mistake")); }), kNoField);
    env.signInAs(QStringLiteral("admin"), QString::fromLatin1(test::Env::kAdminPassword));
    env.clock.advanceDays(1);
    QCOMPARE(errorField([&] { s.returns.voidReturn(d3, QStringLiteral("Mistake")); }), kNoField);
    QVERIFY(!s.returns.customerReturn(d3).voided);
    checkInvariants(env);
}

void TstSelling::clerkSeesOwnSalesOfTheDay()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 cup = addProduct(env, QStringLiteral("Cup"), 500, 20, 200);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 admins = s.sales.post(saleOf({line(cup, 1)}, {part(cash, 500)}));
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    const qint64 mine = s.sales.post(saleOf({line(cup, 1)}, {part(cash, 500)}));
    const qint64 r = s.returns.post(returnOf(env, mine, {back(firstLine(env, mine), 1)}));
    const QList<Sale> list = s.sales.sales(SaleFilter());
    QCOMPARE(list.size(), 1);
    QCOMPARE(list.first().id, mine);
    QCOMPARE(errorField([&] { s.sales.sale(admins); }), kNoField);
    QCOMPARE(s.returns.returns(QDate(), QDate()).size(), 1);
    QCOMPARE(s.returns.returns(QDate(), QDate()).first().id, r);

    env.clock.advanceDays(1);
    QVERIFY(s.sales.sales(SaleFilter()).isEmpty());
    QVERIFY(s.returns.returns(QDate(), QDate()).isEmpty());
    QCOMPARE(errorField([&] { s.sales.sale(mine); }), kNoField);

    env.signInAs(QStringLiteral("admin"), QString::fromLatin1(test::Env::kAdminPassword));
    QCOMPARE(s.sales.sales(SaleFilter()).size(), 2);
    SaleFilter byNumber;
    byNumber.number = QStringLiteral("000002");
    QCOMPARE(s.sales.sales(byNumber).size(), 1);
    checkInvariants(env);
}

void TstSelling::erasingACustomer()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 pot = addProduct(env, QStringLiteral("Pot"), 1000, 10, 400);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"), QStringLiteral("555 0100"));
    const qint64 id = s.sales.post(saleOf({line(pot, 2)}, {}, ann));
    QCOMPARE(errorField([&] { s.customers.erase(ann); }), kNoField);
    // A return clears what is owed, and one more leaves credit.
    s.returns.post(returnOf(env, id, {back(firstLine(env, id), 2)}));
    const qint64 second = s.sales.post(saleOf({line(pot, 1)}, {part(cash, 1000)}, ann));
    ReturnInput keep = returnOf(env, second, {back(firstLine(env, second), 1)});
    keep.keepAsCredit = true;
    const qint64 credit = s.returns.post(keep);
    QCOMPARE(errorField([&] { s.customers.erase(ann); }), kNoField);
    s.returns.voidReturn(credit, QStringLiteral("Mistake"));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(0));

    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QCOMPARE(errorField([&] { s.customers.erase(ann); }), kNoField);
    env.signInAs(QStringLiteral("admin"), QString::fromLatin1(test::Env::kAdminPassword));
    s.customers.erase(ann);
    const Customer gone = s.customers.customer(ann);
    QVERIFY(gone.erased);
    QVERIFY(gone.name.isEmpty());
    QVERIFY(gone.phone.isEmpty());
    QVERIFY(s.customers.customers(QString(), true).isEmpty());
    QVERIFY(s.customers.find(QStringLiteral("0100")).isEmpty());
    // Its sales stay.
    QCOMPARE(s.sales.sale(id).customerId, ann);
    QCOMPARE(errorField([&] { s.sales.preview(saleOf({line(pot, 1)}, {}, ann)); }), QStringLiteral("customer"));
    // The number can be used by someone else.
    QVERIFY(addCustomer(env, QStringLiteral("Ben"), QStringLiteral("555 0100")) > 0);
    checkInvariants(env);
}

void TstSelling::printSettings()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    ReceiptSettings r = s.printSettings.receipt();
    QVERIFY(r.paper == ReceiptPaper::Roll80);
    QVERIFY(!r.printAfterSale);
    r.paper = ReceiptPaper::A5;
    r.header = QStringLiteral("  Open every day  ");
    r.returnPolicy = QStringLiteral("Returns within 14 days with the receipt.");
    r.printAfterSale = true;
    r.logo = QByteArray("not really a png");
    s.printSettings.saveReceipt(r);
    r = s.printSettings.receipt();
    QVERIFY(r.paper == ReceiptPaper::A5);
    QCOMPARE(r.header, QStringLiteral("Open every day"));
    QVERIFY(r.printAfterSale);
    QCOMPARE(r.logo, QByteArray("not really a png"));
    r.logo = QByteArray(PrintSettings::kMaxLogoBytes + 1, 'x');
    QCOMPARE(errorField([&] { s.printSettings.saveReceipt(r); }), QStringLiteral("logo"));

    // Labels: a 3 by 8 A4 sheet unless set.
    LabelLayout l = s.printSettings.labels();
    QVERIFY(l.sheet);
    QCOMPARE(l.perSheet(), 24);
    QVERIFY(qAbs(l.labelSizeMm().width() - 63.67) < 0.01);
    QVERIFY(qAbs(l.labelSizeMm().height() - 34.5) < 0.01);
    l.columns = 4;
    l.rows = 10;
    l.marginTop = 130;
    s.printSettings.saveLabels(l);
    QCOMPARE(s.printSettings.labels().perSheet(), 40);
    QCOMPARE(s.printSettings.labels().marginTop, 130);
    l.columns = 11;
    QCOMPARE(errorField([&] { s.printSettings.saveLabels(l); }), QStringLiteral("labelColumns"));
    l.columns = 10;
    l.marginLeft = 400; // 10 columns in 130 mm: narrower than 15 mm
    QCOMPARE(errorField([&] { s.printSettings.saveLabels(l); }), QStringLiteral("labelColumns"));
    LabelLayout printer;
    printer.sheet = false;
    printer.labelWidth = 500;
    printer.labelHeight = 50;
    QCOMPARE(errorField([&] { s.printSettings.saveLabels(printer); }), QStringLiteral("labelHeight"));
    printer.labelHeight = 250;
    s.printSettings.saveLabels(printer);
    QVERIFY(!s.printSettings.labels().sheet);
    QCOMPARE(s.printSettings.labels().perSheet(), 1);
    QCOMPARE(s.printSettings.labels().labelSizeMm(), QSizeF(50, 25));

    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QCOMPARE(errorField([&] { s.printSettings.saveLabels(printer); }), kNoField);
    QCOMPARE(s.printSettings.labels().labelSizeMm(), QSizeF(50, 25));
}

QTEST_GUILESS_MAIN(TstSelling)
#include "tst_selling.moc"

// Money (build step 6): customer payments and statements, expenses, transfers and the owner's money, the day close
// and the lock date; and store credit paid back (build step 10). Every scenario ends by checking the invariants.

#include "error.h"
#include "testsupport.h"
#include "texts.h"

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

qint64 addProduct(test::Env &env, const QString &name, qint64 price, qint64 units)
{
    Services &s = env.services();
    Product p;
    p.code = s.products.nextCode();
    p.name = name;
    p.unitId = s.lists.units().first().id;
    p.sellingPrice = price;
    p.costPrice = price / 2;
    const qint64 id = s.products.save(p);
    s.stock.addOpeningStock(id, s.lists.shopLocation(), units * kOne, price / 2, env.clock.today());
    return id;
}

qint64 addCustomer(test::Env &env, const QString &name)
{
    Customer c;
    c.name = name;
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

qint64 accountOf(test::Env &env, AccountKind kind)
{
    for (const MoneyAccount &a : env.services().money.accounts(true)) {
        if (a.kind == kind)
            return a.id;
    }
    return 0;
}

// A sale of one unit of the product, paid with the given amount by the method (none for a sale on account).
qint64 sell(test::Env &env, qint64 product, qint64 method, qint64 amount, qint64 customer = 0)
{
    SaleInput in;
    SaleLineInput l;
    l.productId = product;
    l.quantity = kOne;
    in.lines << l;
    if (method != 0) {
        SalePaymentInput p;
        p.methodId = method;
        p.amount = amount;
        in.payments << p;
    }
    in.customerId = customer;
    return env.services().sales.post(in);
}

qint64 cashDrawer(test::Env &env, const QString &currency = QStringLiteral("USD"))
{
    return env.services().money.cashDrawer(currency);
}

qint64 balance(test::Env &env, qint64 account)
{
    return env.services().money.account(account).balance;
}

qint64 adminId(test::Env &env)
{
    return env.services().approvals.approvers().first().id;
}

void addTestCurrency(test::Env &env, bool withRate)
{
    Services &s = env.services();
    Currency xts;
    xts.code = QStringLiteral("XTS");
    xts.name = QStringLiteral("Test money");
    xts.symbol = QStringLiteral("T");
    xts.decimals = 0;
    s.currencies.addCurrency(xts, true);
    if (withRate)
        s.currencies.setRate(QStringLiteral("XTS"), env.clock.today(), rate("0.33"));
}

CustomerPaymentInput paymentOf(qint64 customer, qint64 method, qint64 amount)
{
    CustomerPaymentInput in;
    in.customerId = customer;
    in.methodId = method;
    in.amount = amount;
    return in;
}

ExpenseInput expenseOf(test::Env &env, qint64 account, qint64 amount)
{
    ExpenseInput in;
    in.categoryId = env.services().lists.items(ListKind::ExpenseCategory).first().id;
    in.accountId = account;
    in.amount = amount;
    return in;
}

TransferInput transferOf(TransferKind kind, qint64 from, qint64 fromAmount, qint64 to, qint64 toAmount = 0)
{
    TransferInput in;
    in.kind = kind;
    in.fromAccountId = from;
    in.fromAmount = fromAmount;
    in.toAccountId = to;
    in.toAmount = toAmount;
    return in;
}

DayCloseInput countOf(qint64 drawer, qint64 counted)
{
    DayCloseInput in;
    DrawerCountInput c;
    c.accountId = drawer;
    c.counted = counted;
    in.counts << c;
    return in;
}

void signInAsClerk(test::Env &env)
{
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
}

void signInAsAdmin(test::Env &env)
{
    env.signInAs(QStringLiteral("admin"), QString::fromLatin1(test::Env::kAdminPassword));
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

class TstFinance : public QObject
{
    Q_OBJECT

private slots:
    void customerPayments();
    void paymentMistakes();
    void voidingAPayment();
    void foreignPaymentsAndClerks();
    void customerStatement();
    void expenses();
    void clerksAndExpenses();
    void transfers();
    void ownersMoney();
    void dayClose();
    void clerkDayClose();
    void lockDate();
    // Build step 10 (FR-K5, FR-C10, D16).
    void storeCreditPaidBack();
    void paybacksInOtherCurrenciesAndByClerks();
};

void TstFinance::customerPayments()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 drill = addProduct(env, QStringLiteral("Drill"), 5000, 10);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"));
    const qint64 first = sell(env, drill, cash, 1000, ann); // 40.00 owed, due in 30 days
    Customer c = s.customers.customer(ann);
    c.paymentTerms = 7;
    s.customers.save(c);
    const qint64 second = sell(env, drill, 0, 0, ann); // 50.00 owed, due in 7 days
    const qint64 before = balance(env, cashDrawer(env));

    // The oldest due first,
    CustomerPaymentInput in = paymentOf(ann, cash, 6000);
    CustomerPayment p = s.customerPayments.preview(in);
    QCOMPARE(p.homeAmount, qint64(6000));
    QCOMPARE(p.allocations.size(), 2);
    QCOMPARE(p.allocations.at(0).saleId, second);
    QCOMPARE(p.allocations.at(0).amount, qint64(5000));
    QCOMPARE(p.allocations.at(1).saleId, first);
    QCOMPARE(p.allocations.at(1).amount, qint64(1000));
    QCOMPARE(p.unused, qint64(0));
    QCOMPARE(p.balanceAfter, qint64(3000));
    // unless the customer says which.
    in.saleIds << first;
    p = s.customerPayments.preview(in);
    QCOMPARE(p.allocations.at(0).saleId, first);
    QCOMPARE(p.allocations.at(0).amount, qint64(4000));
    QCOMPARE(p.allocations.at(1).amount, qint64(2000));

    const qint64 id = s.customerPayments.pay(in);
    const CustomerPayment saved = s.customerPayments.payment(id);
    QCOMPARE(saved.number, QStringLiteral("CP-2026-000001"));
    QCOMPARE(saved.allocations.size(), 2);
    QCOMPARE(saved.accountId, cashDrawer(env));
    QCOMPARE(saved.clerk, QStringLiteral("admin"));
    QCOMPARE(s.receivables.outstanding(first), qint64(0));
    QCOMPARE(s.receivables.outstanding(second), qint64(3000));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(3000));
    QCOMPARE(balance(env, cashDrawer(env)) - before, qint64(6000));
    const QList<AccountEntry> entries = s.money.entries(cashDrawer(env));
    QCOMPARE(entries.last().kind, QStringLiteral("customerPayment"));
    QCOMPARE(entries.last().amount, qint64(6000));

    // Paying more than is owed leaves credit, used on the customer's next sale.
    const qint64 more = s.customerPayments.pay(paymentOf(ann, cash, 4000));
    QCOMPARE(s.receivables.outstanding(second), qint64(0));
    QCOMPARE(s.customerPayments.payment(more).unused, qint64(1000));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(0));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(1000));
    const qint64 third = sell(env, drill, cash, 4000, ann);
    QCOMPARE(s.sales.sale(third).creditUsed, qint64(1000));
    QCOMPARE(s.customerPayments.payment(more).unused, qint64(0));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(0));

    // Newest first, in the customer's history too.
    const QList<CustomerPayment> list = s.customerPayments.payments(ann);
    QCOMPARE(list.size(), 2);
    QCOMPARE(list.first().id, more);
    QCOMPARE(s.customerPayments.payments().size(), 2);
    int paymentRows = 0;
    for (const CustomerHistoryRow &r : s.customers.history(ann).rows)
        paymentRows += r.kind == QLatin1String("payment") ? 1 : 0;
    QCOMPARE(paymentRows, 2);
    checkInvariants(env);
}

void TstFinance::paymentMistakes()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"));
    const CustomerPaymentInput good = paymentOf(ann, cash, 1000);

    CustomerPaymentInput in = good;
    in.customerId = 0;
    QCOMPARE(errorField([&] { s.customerPayments.preview(in); }), QStringLiteral("customer"));
    in = good;
    in.methodId = 0;
    QCOMPARE(errorField([&] { s.customerPayments.preview(in); }), QStringLiteral("method"));
    in = good;
    in.amount = 0;
    QCOMPARE(errorField([&] { s.customerPayments.preview(in); }), QStringLiteral("amount"));
    in = good;
    in.date = env.clock.today().addDays(1);
    QCOMPARE(errorField([&] { s.customerPayments.preview(in); }), QStringLiteral("date"));

    // Paid when nothing is owed: all of it is credit.
    const qint64 id = s.customerPayments.pay(good);
    QCOMPARE(s.customerPayments.payment(id).unused, qint64(1000));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(1000));
    QCOMPARE(errorField([&] { s.customerPayments.payment(999); }), kNoField);
    checkInvariants(env);
}

void TstFinance::voidingAPayment()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    env.addClerk();
    const qint64 drill = addProduct(env, QStringLiteral("Drill"), 5000, 10);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"));
    const qint64 sale = sell(env, drill, 0, 0, ann);
    const qint64 before = balance(env, cashDrawer(env));
    const qint64 first = s.customerPayments.pay(paymentOf(ann, cash, 3000));
    const qint64 second = s.customerPayments.pay(paymentOf(ann, cash, 4000)); // 20.00 to the sale, 20.00 credit
    QCOMPARE(s.receivables.outstanding(sale), qint64(0));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(2000));

    signInAsClerk(env);
    QCOMPARE(errorField([&] { s.customerPayments.voidPayment(first, QStringLiteral("Bounced")); }), kNoField);
    signInAsAdmin(env);
    QCOMPARE(errorField([&] { s.customerPayments.voidPayment(first, QStringLiteral("  ")); }), QStringLiteral("reason"));

    // What the voided payment paid is owed again, and the other payment's credit goes to it at once.
    s.customerPayments.voidPayment(first, QStringLiteral("Cheque bounced"));
    const CustomerPayment voided = s.customerPayments.payment(first);
    QVERIFY(voided.voided);
    QCOMPARE(voided.voidReason, QStringLiteral("Cheque bounced"));
    QVERIFY(voided.allocations.isEmpty());
    QCOMPARE(s.receivables.outstanding(sale), qint64(1000));
    QCOMPARE(s.receivables.balance(ann).owed, qint64(1000));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(0));
    QCOMPARE(s.customerPayments.payment(second).unused, qint64(0));
    QCOMPARE(balance(env, cashDrawer(env)) - before, qint64(4000));
    QCOMPARE(errorField([&] { s.customerPayments.voidPayment(first, QStringLiteral("Again")); }), kNoField);
    checkInvariants(env);
}

void TstFinance::foreignPaymentsAndClerks()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    env.addClerk();
    addTestCurrency(env, true);
    const qint64 drill = addProduct(env, QStringLiteral("Drill"), 5000, 10);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"));
    const qint64 sale = sell(env, drill, 0, 0, ann);
    const QString x = QStringLiteral("XTS");

    // 100 XTS at 0.33 is 33.00, into the XTS drawer.
    CustomerPaymentInput in = paymentOf(ann, cash, 100);
    in.currency = x;
    const qint64 id = s.customerPayments.pay(in);
    const CustomerPayment p = s.customerPayments.payment(id);
    QCOMPARE(p.homeAmount, qint64(3300));
    QCOMPARE(p.rate, rate("0.33"));
    QCOMPARE(p.accountId, cashDrawer(env, x));
    QCOMPARE(balance(env, cashDrawer(env, x)), qint64(100));
    QCOMPARE(s.receivables.outstanding(sale), qint64(1700));

    // An admin may type the rate used; a clerk may not, nor pay on another day.
    in.amount = 10;
    in.rate = rate("0.30");
    QCOMPARE(s.customerPayments.preview(in).homeAmount, qint64(300));
    signInAsClerk(env);
    QCOMPARE(errorField([&] { s.customerPayments.preview(in); }), QStringLiteral("rate"));
    in.rate = 0;
    in.date = env.clock.today().addDays(-1);
    QCOMPARE(errorField([&] { s.customerPayments.preview(in); }), QStringLiteral("date"));
    in.date = QDate();
    QCOMPARE(s.customerPayments.preview(in).homeAmount, qint64(330));
    s.customerPayments.pay(in);
    QCOMPARE(s.receivables.outstanding(sale), qint64(1370));
    // Statements are for admins.
    QCOMPARE(errorField([&] { s.customerPayments.statement(ann, QDate(), QDate()); }), kNoField);
    checkInvariants(env);
}

void TstFinance::customerStatement()
{
    test::Env env;
    env.clock.setLocal(QDate(2026, 12, 1));
    env.setUpShop();
    Services &s = env.services();
    const qint64 drill = addProduct(env, QStringLiteral("Drill"), 5000, 10);
    const qint64 glue = addProduct(env, QStringLiteral("Glue"), 2000, 10);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"));

    const qint64 saleA = sell(env, drill, cash, 1000, ann); // 1 Dec: 40.00 on account
    env.clock.setLocal(QDate(2026, 12, 3));
    const qint64 payment = s.customerPayments.pay(paymentOf(ann, cash, 1500));
    env.clock.setLocal(QDate(2026, 12, 5));
    const qint64 saleB = sell(env, glue, 0, 0, ann); // 20.00 on account
    env.clock.setLocal(QDate(2026, 12, 6));
    s.customerPayments.voidPayment(payment, QStringLiteral("Bounced"));
    env.clock.setLocal(QDate(2026, 12, 7));

    const CustomerStatement st = s.customerPayments.statement(ann, QDate(2026, 12, 3), QDate(2026, 12, 7));
    QCOMPARE(st.opening, qint64(4000));
    QCOMPARE(st.rows.size(), 3);
    QCOMPARE(st.rows.at(0).date, QDate(2026, 12, 3));
    QCOMPARE(st.rows.at(0).document, s.customerPayments.payment(payment).number);
    QCOMPARE(st.rows.at(0).amount, qint64(-1500));
    QCOMPARE(st.rows.at(0).balance, qint64(2500));
    QCOMPARE(st.rows.at(1).document, s.sales.sale(saleB).number);
    QCOMPARE(st.rows.at(1).amount, qint64(2000));
    QCOMPARE(st.rows.at(2).date, QDate(2026, 12, 6));
    QCOMPARE(st.rows.at(2).amount, qint64(1500));
    QCOMPARE(st.closing, qint64(6000));
    QCOMPARE(st.closing, s.receivables.balance(ann).balance());

    // The whole of it, from the first sale.
    const CustomerStatement all = s.customerPayments.statement(ann, QDate(), QDate());
    QCOMPARE(all.opening, qint64(0));
    QCOMPARE(all.rows.size(), 4);
    QCOMPARE(all.rows.first().document, s.sales.sale(saleA).number);
    QCOMPARE(all.closing, qint64(6000));
    checkInvariants(env);
}

void TstFinance::expenses()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 bank = accountOf(env, AccountKind::Bank);
    const qint64 drawer = cashDrawer(env);

    ExpenseInput in = expenseOf(env, bank, 50000);
    in.description = QStringLiteral("December rent");
    Expense p = s.expenses.preview(in);
    QCOMPARE(p.homeAmount, qint64(50000));
    QVERIFY(p.warning.isEmpty()); // only cash drawers are warned about
    const qint64 rent = s.expenses.record(in);
    const Expense saved = s.expenses.expense(rent);
    QCOMPARE(saved.number, QStringLiteral("EX-2026-000001"));
    QCOMPARE(saved.description, QStringLiteral("December rent"));
    QCOMPARE(balance(env, bank), qint64(-50000));
    QCOMPARE(s.money.entries(bank).last().kind, QStringLiteral("expense"));

    ExpenseInput bad = in;
    bad.categoryId = 0;
    QCOMPARE(errorField([&] { s.expenses.preview(bad); }), QStringLiteral("category"));
    bad = in;
    bad.accountId = 0;
    QCOMPARE(errorField([&] { s.expenses.preview(bad); }), QStringLiteral("account"));
    bad = in;
    bad.amount = 0;
    QCOMPARE(errorField([&] { s.expenses.preview(bad); }), QStringLiteral("amount"));
    bad = in;
    bad.date = env.clock.today().addDays(1);
    QCOMPARE(errorField([&] { s.expenses.preview(bad); }), QStringLiteral("date"));

    // Paying out of an empty drawer is warned about, not stopped.
    p = s.expenses.preview(expenseOf(env, drawer, 1000));
    QVERIFY(!p.warning.isEmpty());
    const qint64 small = s.expenses.record(expenseOf(env, drawer, 1000));
    QCOMPARE(balance(env, drawer), qint64(-1000));

    ExpenseFilter f;
    QCOMPARE(s.expenses.expenses(f).size(), 2);
    f.accountId = bank;
    QCOMPARE(s.expenses.expenses(f).size(), 1);

    QCOMPARE(errorField([&] { s.expenses.voidExpense(small, QString()); }), QStringLiteral("reason"));
    s.expenses.voidExpense(small, QStringLiteral("Typed twice"));
    QVERIFY(s.expenses.expense(small).voided);
    QCOMPARE(balance(env, drawer), qint64(0));
    QCOMPARE(errorField([&] { s.expenses.voidExpense(small, QStringLiteral("Again")); }), kNoField);
    f = ExpenseFilter();
    f.status = 0;
    QCOMPARE(s.expenses.expenses(f).size(), 1);
    f.status = 1;
    QCOMPARE(s.expenses.expenses(f).size(), 1);
    checkInvariants(env);
}

void TstFinance::clerksAndExpenses()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    env.addClerk();
    const qint64 bank = accountOf(env, AccountKind::Bank);
    const qint64 drawer = cashDrawer(env);
    s.expenses.record(expenseOf(env, bank, 2000)); // the admin's

    signInAsClerk(env);
    QCOMPARE(errorField([&] { s.expenses.record(expenseOf(env, drawer, 500)); }), kNoField);
    QCOMPARE(errorField([&] { s.expenses.setClerksMayRecord(true); }), kNoField);
    signInAsAdmin(env);
    QVERIFY(!s.expenses.clerksMayRecord());
    s.expenses.setClerksMayRecord(true);
    QVERIFY(s.expenses.clerksMayRecord());

    signInAsClerk(env);
    QCOMPARE(errorField([&] { s.expenses.preview(expenseOf(env, bank, 500)); }), QStringLiteral("account"));
    ExpenseInput in = expenseOf(env, drawer, 500);
    in.date = env.clock.today().addDays(-1);
    QCOMPARE(errorField([&] { s.expenses.preview(in); }), QStringLiteral("date"));
    in.date = QDate();
    in.rate = rate("2");
    const qint64 mine = s.expenses.record(in); // the rate is ignored in the home currency
    QCOMPARE(s.expenses.expense(mine).homeAmount, qint64(500));
    // A clerk sees only their own, and can't void.
    QCOMPARE(s.expenses.expenses(ExpenseFilter()).size(), 1);
    QCOMPARE(errorField([&] { s.expenses.voidExpense(mine, QStringLiteral("Oops")); }), kNoField);
    signInAsAdmin(env);
    QCOMPARE(s.expenses.expenses(ExpenseFilter()).size(), 2);
    QCOMPARE(s.expenses.expense(mine).clerk, QStringLiteral("clerk"));
    checkInvariants(env);
}

void TstFinance::transfers()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    env.addClerk();
    addTestCurrency(env, true);
    const qint64 lamp = addProduct(env, QStringLiteral("Lamp"), 10000, 10);
    sell(env, lamp, methodOf(env, MethodType::Cash), 10000);
    const qint64 bank = accountOf(env, AccountKind::Bank);
    const qint64 drawer = cashDrawer(env);
    const qint64 xDrawer = cashDrawer(env, QStringLiteral("XTS"));

    TransferInput in = transferOf(TransferKind::Transfer, drawer, 6000, bank);
    Transfer p = s.transfers.preview(in);
    QCOMPARE(p.toAmount, qint64(6000));
    QCOMPARE(p.homeAmount, qint64(6000));
    QVERIFY(p.warning.isEmpty());
    const qint64 id = s.transfers.record(in);
    QCOMPARE(s.transfers.transfer(id).number, QStringLiteral("TR-2026-000001"));
    QCOMPARE(balance(env, drawer), qint64(4000));
    QCOMPARE(balance(env, bank), qint64(6000));
    QCOMPARE(s.money.entries(bank).last().kind, QStringLiteral("transfer"));

    TransferInput bad = in;
    bad.toAccountId = drawer;
    QCOMPARE(errorField([&] { s.transfers.preview(bad); }), QStringLiteral("toAccount"));
    bad = in;
    bad.fromAccountId = 0;
    QCOMPARE(errorField([&] { s.transfers.preview(bad); }), QStringLiteral("fromAccount"));
    bad = in;
    bad.fromAmount = 0;
    QCOMPARE(errorField([&] { s.transfers.preview(bad); }), QStringLiteral("fromAmount"));
    // Taking out more than the drawer holds is warned about.
    bad = in;
    bad.fromAmount = 5000;
    QVERIFY(!s.transfers.preview(bad).warning.isEmpty());

    // Between currencies, what arrived is typed.
    in = transferOf(TransferKind::Transfer, xDrawer, 0, bank);
    s.currencies.setRate(QStringLiteral("XTS"), env.clock.today(), rate("0.33"));
    s.transfers.record(transferOf(TransferKind::OwnerIn, 0, 0, xDrawer, 200));
    in.fromAmount = 100;
    QCOMPARE(errorField([&] { s.transfers.preview(in); }), QStringLiteral("toAmount"));
    in.toAmount = 3250;
    p = s.transfers.preview(in);
    QCOMPARE(p.homeAmount, qint64(3300));
    s.transfers.record(in);
    QCOMPARE(balance(env, xDrawer), qint64(100));
    QCOMPARE(balance(env, bank), qint64(9250));

    // Reversing puts it all back, once, with a reason.
    QCOMPARE(errorField([&] { s.transfers.reverse(id, QString()); }), QStringLiteral("reason"));
    s.transfers.reverse(id, QStringLiteral("Wrong account"));
    QVERIFY(s.transfers.transfer(id).reversed);
    QCOMPARE(balance(env, drawer), qint64(10000));
    QCOMPARE(balance(env, bank), qint64(3250));
    QCOMPARE(errorField([&] { s.transfers.reverse(id, QStringLiteral("Again")); }), kNoField);
    QCOMPARE(s.transfers.transfers().size(), 3);

    signInAsClerk(env);
    QCOMPARE(errorField([&] { s.transfers.preview(transferOf(TransferKind::Transfer, drawer, 100, bank)); }), kNoField);
    checkInvariants(env);
}

void TstFinance::ownersMoney()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 drawer = cashDrawer(env);
    const qint64 bank = accountOf(env, AccountKind::Bank);

    QCOMPARE(errorField([&] { s.transfers.preview(transferOf(TransferKind::OwnerIn, 0, 0, 0, 5000)); }),
             QStringLiteral("account"));
    QCOMPARE(errorField([&] { s.transfers.preview(transferOf(TransferKind::OwnerIn, 0, 0, drawer, 0)); }),
             QStringLiteral("amount"));
    const qint64 in = s.transfers.record(transferOf(TransferKind::OwnerIn, 0, 0, drawer, 20000));
    QCOMPARE(balance(env, drawer), qint64(20000));
    QCOMPARE(s.transfers.transfer(in).kind, TransferKind::OwnerIn);
    QCOMPARE(s.transfers.transfer(in).homeAmount, qint64(20000));
    QCOMPARE(s.money.entries(drawer).last().kind, QStringLiteral("ownerIn"));

    QCOMPARE(errorField([&] { s.transfers.preview(transferOf(TransferKind::OwnerOut, 0, 100, 0)); }),
             QStringLiteral("account"));
    QCOMPARE(errorField([&] { s.transfers.preview(transferOf(TransferKind::OwnerOut, bank, 0, 0)); }),
             QStringLiteral("amount"));
    const qint64 out = s.transfers.record(transferOf(TransferKind::OwnerOut, drawer, 5000, 0));
    QCOMPARE(balance(env, drawer), qint64(15000));
    QCOMPARE(s.transfers.transfer(out).toAccountId, qint64(0));
    QVERIFY(!s.transfers.preview(transferOf(TransferKind::OwnerOut, drawer, 20000, 0)).warning.isEmpty());

    // Kept apart from expenses.
    QVERIFY(s.expenses.expenses(ExpenseFilter()).isEmpty());
    checkInvariants(env);
}

void TstFinance::dayClose()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 drill = addProduct(env, QStringLiteral("Drill"), 4000, 10);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 card = methodOf(env, MethodType::Card);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"));
    sell(env, drill, cash, 5000);         // 50.00 in, 10.00 change
    sell(env, drill, card, 4000);         // by card
    sell(env, drill, 0, 0, ann);          // on account: no takings
    s.customerPayments.pay(paymentOf(ann, cash, 1000));
    const qint64 drawer = cashDrawer(env);
    QCOMPARE(balance(env, drawer), qint64(5000));

    DayCloseInput in = countOf(drawer, 4950);
    DayClose p = s.dayCloses.preview(in);
    QCOMPARE(p.date, env.clock.today());
    QCOMPARE(p.drawers.size(), 1);
    QCOMPARE(p.drawers.first().expected, qint64(5000));
    QCOMPARE(p.drawers.first().difference, qint64(-50));
    QCOMPARE(p.drawers.first().homeDifference, qint64(-50));
    QCOMPARE(p.differenceTotal, qint64(-50));
    QCOMPARE(p.takings.size(), 2);
    QCOMPARE(p.takingsTotal, qint64(9000));
    qint64 byCash = 0;
    for (const Taking &t : p.takings) {
        if (t.methodName == s.money.method(cash).name)
            byCash = t.amount;
    }
    QCOMPARE(byCash, qint64(5000));
    QVERIFY(p.needs.isEmpty());

    QCOMPARE(errorField([&] { s.dayCloses.close(DayCloseInput()); }), kNoField);
    QCOMPARE(errorField([&] { s.dayCloses.preview(countOf(drawer, -1)); }),
             QStringLiteral("count%1").arg(drawer));
    QCOMPARE(errorField([&] { s.dayCloses.preview(countOf(accountOf(env, AccountKind::Bank), 0)); }), kNoField);

    const qint64 id = s.dayCloses.close(in);
    QCOMPARE(balance(env, drawer), qint64(4950));
    QCOMPARE(s.money.entries(drawer).last().kind, QStringLiteral("countDifference"));
    const DayClose saved = s.dayCloses.dayClose(id);
    QCOMPARE(saved.drawers.size(), 1);
    QCOMPARE(saved.drawers.first().counted, qint64(4950));
    QCOMPARE(saved.takingsTotal, qint64(9000));
    QCOMPARE(saved.clerk, QStringLiteral("admin"));
    QVERIFY(saved.approvedBy.isEmpty());

    // Closed again later: only what changed is booked.
    sell(env, drill, cash, 4000);
    const qint64 again = s.dayCloses.close(countOf(drawer, 8950));
    QCOMPARE(s.dayCloses.dayClose(again).drawers.first().difference, qint64(0));
    QCOMPARE(s.money.entries(drawer).last().kind, QStringLiteral("sale"));
    QCOMPARE(s.dayCloses.closes(env.clock.today(), env.clock.today()).size(), 2);
    QCOMPARE(s.dayCloses.closes(env.clock.today(), env.clock.today()).first().id, again);

    // A drawer in a currency with no rate: the difference is booked, with no home amount.
    addTestCurrency(env, false);
    const qint64 xDrawer = cashDrawer(env, QStringLiteral("XTS"));
    in = countOf(xDrawer, 20);
    p = s.dayCloses.preview(in);
    QCOMPARE(p.drawers.size(), 2);
    s.dayCloses.close(in);
    QCOMPARE(balance(env, xDrawer), qint64(20));

    // An admin may close an earlier day, not a later one.
    in = countOf(drawer, 0);
    in.date = env.clock.today().addDays(-1);
    QCOMPARE(s.dayCloses.preview(in).drawers.first().expected, qint64(0));
    in.date = env.clock.today().addDays(1);
    QCOMPARE(errorField([&] { s.dayCloses.preview(in); }), QStringLiteral("date"));

    QCOMPARE(s.dayCloses.differenceLimit(), qint64(1000));
    QCOMPARE(errorField([&] { s.dayCloses.setDifferenceLimit(-1); }), QStringLiteral("differenceLimit"));
    s.dayCloses.setDifferenceLimit(500);
    QCOMPARE(s.dayCloses.differenceLimit(), qint64(500));
    checkInvariants(env);
}

void TstFinance::clerkDayClose()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    env.addClerk();
    const qint64 drill = addProduct(env, QStringLiteral("Drill"), 4000, 10);
    const qint64 cash = methodOf(env, MethodType::Cash);
    sell(env, drill, cash, 4000);
    const qint64 drawer = cashDrawer(env);

    signInAsClerk(env);
    DayCloseInput in = countOf(drawer, 3950);
    in.date = env.clock.today().addDays(-1);
    QCOMPARE(errorField([&] { s.dayCloses.preview(in); }), QStringLiteral("date"));
    QCOMPARE(errorField([&] { s.dayCloses.setDifferenceLimit(0); }), kNoField);
    // Within the limit, the clerk closes alone;
    in.date = QDate();
    QVERIFY(s.dayCloses.preview(in).needs.isEmpty());
    s.dayCloses.close(in);
    QCOMPARE(balance(env, drawer), qint64(3950));

    // over it, an admin approves.
    in = countOf(drawer, 2000);
    QCOMPARE(s.dayCloses.preview(in).needs.size(), 1);
    const QSharedPointer<ApprovalNeeded> asked = approvalAsked([&] { s.dayCloses.close(in); });
    QVERIFY(asked);
    QCOMPARE(asked->action(), QStringLiteral("dayClose"));
    in.approvalIds << s.approvals.approve(*asked, adminId(env), QString::fromLatin1(test::Env::kAdminPassword), QString());
    const qint64 id = s.dayCloses.close(in);
    QCOMPARE(s.dayCloses.dayClose(id).approvedBy, QStringLiteral("admin"));
    QCOMPARE(balance(env, drawer), qint64(2000));
    // The approval is used up.
    QVERIFY(approvalAsked([&] { s.dayCloses.close(countOf(drawer, 0)); }));

    // A difference in a currency with no rate always needs an admin.
    signInAsAdmin(env);
    addTestCurrency(env, false);
    signInAsClerk(env);
    QCOMPARE(s.dayCloses.preview(countOf(cashDrawer(env, QStringLiteral("XTS")), 1)).needs.size(), 1);
    QCOMPARE(s.dayCloses.closes(QDate(), QDate()).size(), 2);
    checkInvariants(env);
}

void TstFinance::lockDate()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    env.addClerk();
    const QDate today = env.clock.today();
    const qint64 drawer = cashDrawer(env);
    const qint64 bank = accountOf(env, AccountKind::Bank);
    ExpenseInput old = expenseOf(env, bank, 1000);
    old.date = today.addDays(-2);
    const qint64 oldExpense = s.expenses.record(old);
    TransferInput t = transferOf(TransferKind::OwnerIn, 0, 0, drawer, 5000);
    t.date = today.addDays(-2);
    const qint64 oldTransfer = s.transfers.record(t);
    const qint64 lamp = addProduct(env, QStringLiteral("Lamp"), 1000, 5);

    QVERIFY(!s.books.lockedUpTo().isValid());
    signInAsClerk(env);
    QCOMPARE(errorField([&] { s.books.setLockedUpTo(today.addDays(-1)); }), kNoField);
    signInAsAdmin(env);
    s.books.setLockedUpTo(today.addDays(-1));
    QCOMPARE(s.books.lockedUpTo(), today.addDays(-1));

    // Nothing on or before the lock date can be entered,
    old.date = today.addDays(-1);
    QCOMPARE(errorField([&] { s.expenses.record(old); }), QStringLiteral("date"));
    t.date = today.addDays(-1);
    QCOMPARE(errorField([&] { s.transfers.record(t); }), QStringLiteral("date"));
    CustomerPaymentInput pay = paymentOf(addCustomer(env, QStringLiteral("Ann Lee")), methodOf(env, MethodType::Cash), 100);
    pay.date = today.addDays(-1);
    QCOMPARE(errorField([&] { s.customerPayments.pay(pay); }), QStringLiteral("date"));
    DayCloseInput close = countOf(drawer, 0);
    close.date = today.addDays(-1);
    QCOMPARE(errorField([&] { s.dayCloses.preview(close); }), QStringLiteral("date"));
    QCOMPARE(errorField([&] {
                 s.stock.addOpeningStock(lamp, s.lists.shopLocation(), kOne, 500, today.addDays(-1));
             }),
             QStringLiteral("date"));
    // voided or reversed,
    QCOMPARE(errorField([&] { s.expenses.voidExpense(oldExpense, QStringLiteral("Late")); }), QStringLiteral("date"));
    QCOMPARE(errorField([&] { s.transfers.reverse(oldTransfer, QStringLiteral("Late")); }), QStringLiteral("date"));
    QVERIFY(!s.expenses.expense(oldExpense).voided);
    // and the database itself refuses.
    QVERIFY_EXCEPTION_THROWN(
        env.db.exec(QStringLiteral("INSERT INTO account_entries (account_id, entry_date, amount, kind, created_at) "
                                   "VALUES (?, ?, 1, 'x', '2026')"),
                    {drawer, toStoredDate(today.addDays(-1))}),
        Error);
    // Today is open.
    old.date = today;
    s.expenses.record(old);

    s.books.setLockedUpTo(QDate());
    QVERIFY(!s.books.lockedUpTo().isValid());
    s.expenses.voidExpense(oldExpense, QStringLiteral("Typed twice"));
    QVERIFY(s.expenses.expense(oldExpense).voided);
    checkInvariants(env);
}

void TstFinance::storeCreditPaidBack()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"));
    const qint64 drawer = cashDrawer(env);

    // 50.00 paid in advance is store credit (FR-K5).
    const qint64 advance = s.customerPayments.pay(paymentOf(ann, cash, 5000));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(5000));
    const qint64 before = balance(env, drawer);

    // Paid back, never more than the credit, out of the method's account.
    PaybackInput in;
    in.customerId = ann;
    in.methodId = cash;
    in.amount = 6000;
    QCOMPARE(errorField([&] { s.customerPayments.previewPayback(in); }), QStringLiteral("amount"));
    in.amount = 0;
    QCOMPARE(errorField([&] { s.customerPayments.previewPayback(in); }), QStringLiteral("amount"));
    in.amount = 2000;
    QCOMPARE(s.customerPayments.previewPayback(in).creditAfter, qint64(3000));
    const qint64 id = s.customerPayments.payBack(in);
    const CustomerPayback b = s.customerPayments.payback(id);
    QVERIFY(b.number.startsWith(QStringLiteral("CP-2026-")));
    QVERIFY(b.number > s.customerPayments.payment(advance).number); // numbered with the payments
    QCOMPARE(b.homeAmount, qint64(2000));
    QCOMPARE(b.accountId, drawer);
    QCOMPARE(s.receivables.balance(ann).credit, qint64(3000));
    QCOMPARE(balance(env, drawer), before - 2000);
    const QList<AccountEntry> entries = s.money.entries(drawer);
    QCOMPARE(entries.last().kind, QStringLiteral("customerPayback"));
    QCOMPARE(entries.last().documentNumber, b.number);
    QCOMPARE(s.customerPayments.paybacks(ann).size(), 1);

    // In the customer's history and statement, and in the reports.
    bool inHistory = false;
    for (const CustomerHistoryRow &row : s.customers.history(ann).rows)
        inHistory = inHistory || (row.kind == QLatin1String("payback") && row.amount == 2000);
    QVERIFY(inHistory);
    const CustomerStatement st = s.customerPayments.statement(ann, env.clock.today(), env.clock.today());
    QCOMPARE(st.rows.last().document, b.number);
    QCOMPARE(st.rows.last().amount, qint64(2000));
    QCOMPARE(st.closing, qint64(-3000));
    ReportOptions o;
    o.period = presetPeriod(PeriodPreset::Today, env.clock.today());
    const ReportTable r18 = s.reports.build(ReportId::Receivables, o).tables.first();
    bool annRow = false;
    for (const QList<ReportCell> &row : r18.rows) {
        if (row.first().text == QLatin1String("Ann Lee")) {
            annRow = true;
            QCOMPARE(row.at(4).value, qint64(3000)); // store credit
            QCOMPARE(row.at(5).value, qint64(-3000));
        }
    }
    QVERIFY(annRow);
    const ReportTable r21 = s.reports.build(ReportId::Assets, o).tables.first();
    for (const QList<ReportCell> &row : r21.rows) {
        if (row.first().text == T("report.storeCredit"))
            QCOMPARE(row.at(1).value, qint64(-3000));
    }
    QCOMPARE(s.reports.dashboard().storeCredit, qint64(3000));

    // The payment it came from isn't voided while the payback stands; an admin voids the payback first.
    QCOMPARE(errorField([&] { s.customerPayments.voidPayment(advance, QStringLiteral("Oops")); }), kNoField);
    QCOMPARE(errorField([&] { s.customerPayments.voidPayback(id, QString()); }), QStringLiteral("reason"));
    s.customerPayments.voidPayback(id, QStringLiteral("Paid by mistake"));
    QVERIFY(s.customerPayments.payback(id).voided);
    QCOMPARE(s.receivables.balance(ann).credit, qint64(5000));
    QCOMPARE(balance(env, drawer), before);
    QCOMPARE(errorField([&] { s.customerPayments.voidPayback(id, QStringLiteral("Again")); }), kNoField);
    s.customerPayments.voidPayment(advance, QStringLiteral("Oops"));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(0));

    // Credit from a refund kept on the account: its return isn't voided while it is paid back.
    const qint64 drill = addProduct(env, QStringLiteral("Drill"), 5000, 10);
    const qint64 sale = sell(env, drill, cash, 5000, ann);
    ReturnInput back;
    back.saleId = sale;
    ReturnLineInput l;
    l.saleLineId = s.sales.sale(sale).lines.first().id;
    l.quantity = kOne;
    back.lines << l;
    back.reasonId = s.lists.items(ListKind::ReturnReason).first().id;
    back.keepAsCredit = true;
    const qint64 returned = s.returns.post(back);
    QCOMPARE(s.receivables.balance(ann).credit, qint64(5000));
    in.amount = 5000;
    const qint64 all = s.customerPayments.payBack(in);
    QCOMPARE(s.receivables.balance(ann).credit, qint64(0));
    QCOMPARE(errorField([&] { s.returns.voidReturn(returned, QStringLiteral("Oops")); }), kNoField);
    s.customerPayments.voidPayback(all, QStringLiteral("Kept for later"));
    QCOMPARE(s.receivables.balance(ann).credit, qint64(5000));
    checkInvariants(env);
}

void TstFinance::paybacksInOtherCurrenciesAndByClerks()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    env.addClerk();
    addTestCurrency(env, true);
    const qint64 cash = methodOf(env, MethodType::Cash);
    const qint64 card = methodOf(env, MethodType::Card);
    const qint64 ann = addCustomer(env, QStringLiteral("Ann Lee"));
    s.customerPayments.pay(paymentOf(ann, cash, 5000));

    // All of it in XTS: 50.00 at 0.33 takes 152 (151 is 49.83), which pays back exactly the credit (FR-C10).
    PaybackInput in;
    in.customerId = ann;
    in.methodId = cash;
    in.currency = QStringLiteral("XTS");
    in.amount = 153;
    QCOMPARE(errorField([&] { s.customerPayments.previewPayback(in); }), QStringLiteral("amount"));
    in.amount = 152;
    const CustomerPayback all = s.customerPayments.previewPayback(in);
    QCOMPARE(all.homeAmount, qint64(5000));
    QCOMPARE(all.creditAfter, qint64(0));
    QCOMPARE(all.accountId, cashDrawer(env, QStringLiteral("XTS")));
    s.customerPayments.payBack(in);
    QCOMPARE(s.receivables.balance(ann).credit, qint64(0));
    QCOMPARE(balance(env, cashDrawer(env, QStringLiteral("XTS"))), qint64(-152));

    // A clerk pays back today, in cash (D16); voiding is for admins.
    s.customerPayments.pay(paymentOf(ann, cash, 1000));
    signInAsClerk(env);
    PaybackInput clerk;
    clerk.customerId = ann;
    clerk.methodId = card;
    clerk.amount = 1000;
    QVERIFY(card != 0);
    QCOMPARE(errorField([&] { s.customerPayments.previewPayback(clerk); }), QStringLiteral("method"));
    clerk.methodId = cash;
    clerk.date = env.clock.today().addDays(-1);
    QCOMPARE(errorField([&] { s.customerPayments.previewPayback(clerk); }), QStringLiteral("date"));
    clerk.date = QDate();
    const qint64 id = s.customerPayments.payBack(clerk);
    QCOMPARE(s.receivables.balance(ann).credit, qint64(0));
    QCOMPARE(errorField([&] { s.customerPayments.voidPayback(id, QStringLiteral("Oops")); }), kNoField);
    signInAsAdmin(env);
    checkInvariants(env);
}

QTEST_GUILESS_MAIN(TstFinance)
#include "tst_finance.moc"

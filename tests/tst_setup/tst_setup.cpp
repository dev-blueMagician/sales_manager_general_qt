// Setting up (build step 2): currencies and rates, money accounts and their ledger, payment methods, the lists and
// what first run puts in them.

#include "currencies.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "lists.h"
#include "moneyaccounts.h"
#include "testsupport.h"

#include <QtTest>

using namespace sm;

namespace {

Currency eur()
{
    return commonCurrency(QStringLiteral("EUR"));
}

qint64 rate(const char *text)
{
    qint64 r = 0;
    parseRate(QString::fromLatin1(text), &r);
    return r;
}

// The balance of every account equals its opening balance plus its entries (NFR-4).
bool balancesMatchLedger(test::Env &env)
{
    return env.db.scalarInt(QStringLiteral(
               "SELECT count(*) FROM money_accounts a WHERE a.balance <> a.opening_balance + "
               "(SELECT coalesce(sum(amount), 0) FROM account_entries e WHERE e.account_id = a.id)"))
           == 0;
}

} // namespace

class TstSetup : public QObject
{
    Q_OBJECT

private slots:
    void firstRunSeedsTheLists();
    void addsCurrencies();
    void decimalsFixedOnceUsed();
    void correctsHomeCurrencyWhileUnused();
    void ratesByDate();
    void cashCurrenciesGetDrawers();
    void moneyAccounts();
    void ledgerIsInsertOnly();
    void paymentMethods();
    void accountForPayments();
    void listsAndCategories();
    void unitsAndLocations();
    void documentNumbers();
    void clerksCantChangeSettings();
};

void TstSetup::firstRunSeedsTheLists()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    QVERIFY(s.currencies.takesCash(QStringLiteral("USD")));
    QVERIFY(s.money.cashDrawer(QStringLiteral("USD")) != 0);
    QCOMPARE(s.money.accounts().size(), 4); // drawer, card terminal, bank, e-wallet
    QCOMPARE(s.money.methods().size(), 4);
    QCOMPARE(s.money.methods().first().type, MethodType::Cash);
    QCOMPARE(s.lists.units().size(), 7);
    QCOMPARE(s.lists.locations().size(), 2);
    QVERIFY(s.lists.shopLocation() != 0);
    QVERIFY(s.lists.damagedLocation() != 0);
    QCOMPARE(s.lists.items(ListKind::ExpenseCategory).size(), 11);
    QCOMPARE(s.lists.items(ListKind::DamageReason).first().name, QStringLiteral("Broken"));
    QVERIFY(s.lists.items(ListKind::Brand).isEmpty());
    QVERIFY(balancesMatchLedger(env));
}

void TstSetup::addsCurrencies()
{
    test::Env env;
    env.setUpShop();
    CurrencyService &c = env.services().currencies;
    c.addCurrency(eur(), false);
    QVERIFY_EXCEPTION_THROWN(c.addCurrency(eur(), false), Error);
    Currency bad;
    bad.code = QStringLiteral("E1");
    bad.name = QStringLiteral("Bad");
    QVERIFY_EXCEPTION_THROWN(c.addCurrency(bad, false), Error);
    QCOMPARE(c.currencies().size(), 2);
    QCOMPARE(c.currencies().first().code, QStringLiteral("USD")); // home first
    c.updateCurrency(QStringLiteral("EUR"), QStringLiteral("Euro (EU)"), QStringLiteral("EUR"), 2);
    QCOMPARE(c.currency(QStringLiteral("EUR")).name, QStringLiteral("Euro (EU)"));
    c.setActive(QStringLiteral("EUR"), false);
    QCOMPARE(c.currencies(true).size(), 1);
    QVERIFY_EXCEPTION_THROWN(c.setActive(QStringLiteral("USD"), false), Error);
    QVERIFY_EXCEPTION_THROWN(c.setCash(QStringLiteral("USD"), false), Error);
}

void TstSetup::decimalsFixedOnceUsed()
{
    test::Env env;
    env.setUpShop();
    CurrencyService &c = env.services().currencies;
    c.addCurrency(eur(), false);
    QVERIFY(!c.isUsed(QStringLiteral("EUR")));
    QVERIFY(!c.isUsed(QStringLiteral("USD")));
    c.updateCurrency(QStringLiteral("EUR"), QStringLiteral("Euro"), QStringLiteral("€"), 3);
    c.setRate(QStringLiteral("EUR"), QDate(2026, 12, 1), rate("1.1"));
    QVERIFY(c.isUsed(QStringLiteral("EUR")));
    QVERIFY(c.isUsed(QStringLiteral("USD"))); // any rate fixes the home currency
    QVERIFY_EXCEPTION_THROWN(c.updateCurrency(QStringLiteral("EUR"), QStringLiteral("Euro"), QStringLiteral("e"), 2),
                             Error);
    // The name and symbol can still change.
    c.updateCurrency(QStringLiteral("EUR"), QStringLiteral("Euro"), QStringLiteral("e"), 3);
    QCOMPARE(c.currency(QStringLiteral("EUR")).symbol, QStringLiteral("e"));
}

void TstSetup::correctsHomeCurrencyWhileUnused()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    Currency gbp = commonCurrency(QStringLiteral("GBP"));
    s.currencies.correctHome(gbp);
    QCOMPARE(s.currencies.homeCode(), QStringLiteral("GBP"));
    QVERIFY(!s.currencies.exists(QStringLiteral("USD")));
    QVERIFY(s.money.cashDrawer(QStringLiteral("GBP")) != 0);
    for (const MoneyAccount &a : s.money.accounts())
        QCOMPARE(a.currency, QStringLiteral("GBP"));
    for (const PaymentMethod &m : s.money.methods()) {
        if (m.type != MethodType::Cash)
            QCOMPARE(m.currency, QStringLiteral("GBP"));
    }
    // Once money is recorded, it can't change.
    MoneyAccount bank = s.money.accounts().at(2);
    bank.openingBalance = 10000;
    s.money.updateAccount(bank);
    QVERIFY_EXCEPTION_THROWN(s.currencies.correctHome(commonCurrency(QStringLiteral("EUR"))), Error);
}

void TstSetup::ratesByDate()
{
    test::Env env;
    env.setUpShop();
    CurrencyService &c = env.services().currencies;
    c.addCurrency(eur(), false);
    QVERIFY_EXCEPTION_THROWN(c.setRate(QStringLiteral("USD"), QDate(2026, 12, 1), rate("1")), Error);
    QVERIFY_EXCEPTION_THROWN(c.setRate(QStringLiteral("EUR"), QDate(2026, 12, 1), 0), Error);
    c.setRate(QStringLiteral("EUR"), QDate(2026, 12, 1), rate("1.10"));
    c.setRate(QStringLiteral("EUR"), QDate(2026, 12, 5), rate("1.12"));
    c.setRate(QStringLiteral("EUR"), QDate(2026, 12, 5), rate("1.13")); // replaces
    QCOMPARE(c.rates(QStringLiteral("EUR")).size(), 2);
    qint64 r = 0;
    QDate d;
    QVERIFY(!c.rateOn(QStringLiteral("EUR"), QDate(2026, 11, 30), &r));
    QVERIFY(c.rateOn(QStringLiteral("EUR"), QDate(2026, 12, 3), &r, &d));
    QCOMPARE(r, rate("1.10"));
    QCOMPARE(d, QDate(2026, 12, 1));
    QVERIFY(c.rateOn(QStringLiteral("EUR"), QDate(2026, 12, 25), &r, &d));
    QCOMPARE(r, rate("1.13"));
    QVERIFY(c.rateOn(QStringLiteral("USD"), QDate(2000, 1, 1), &r));
    QCOMPARE(r, kRateOne);
    QVERIFY_EXCEPTION_THROWN(c.rateFor(QStringLiteral("EUR"), QDate(2026, 11, 1)), Error);
    c.deleteRate(QStringLiteral("EUR"), QDate(2026, 12, 5));
    QCOMPARE(c.rateFor(QStringLiteral("EUR"), QDate(2026, 12, 25)), rate("1.10"));
    const QList<CurrencyRow> rows = c.rows();
    QCOMPARE(rows.at(1).latestRateDate, QDate(2026, 12, 1));
}

void TstSetup::cashCurrenciesGetDrawers()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    s.currencies.addCurrency(eur(), true);
    QVERIFY(s.money.cashDrawer(QStringLiteral("EUR")) != 0);
    QCOMPARE(s.currencies.cashCurrencies().size(), 2);
    s.currencies.addCurrency(commonCurrency(QStringLiteral("GBP")), false);
    QCOMPARE(s.money.cashDrawer(QStringLiteral("GBP")), qint64(0));
    s.currencies.setCash(QStringLiteral("GBP"), true);
    const qint64 drawer = s.money.cashDrawer(QStringLiteral("GBP"));
    QVERIFY(drawer != 0);
    // A drawer can't be deactivated while its currency is taken in cash...
    QVERIFY_EXCEPTION_THROWN(s.money.setAccountActive(drawer, false), Error);
    s.currencies.setCash(QStringLiteral("GBP"), false);
    s.money.setAccountActive(drawer, false);
    // ...and taking cash again brings it back.
    s.currencies.setCash(QStringLiteral("GBP"), true);
    QCOMPARE(s.money.cashDrawer(QStringLiteral("GBP")), drawer);
    QVERIFY(s.money.account(drawer).active);
}

void TstSetup::moneyAccounts()
{
    test::Env env;
    env.setUpShop();
    MoneyService &m = env.services().money;
    MoneyAccount a;
    a.name = QStringLiteral("Second bank");
    a.kind = AccountKind::Bank;
    a.currency = QStringLiteral("USD");
    a.openingBalance = 50000;
    a.openingDate = QDate(2026, 12, 1);
    const qint64 id = m.addAccount(a);
    QCOMPARE(m.account(id).balance, qint64(50000));
    QVERIFY_EXCEPTION_THROWN(m.addAccount(a), Error); // same name
    MoneyAccount drawer = a;
    drawer.name = QStringLiteral("Another drawer");
    drawer.kind = AccountKind::Cash;
    QVERIFY_EXCEPTION_THROWN(m.addAccount(drawer), Error);
    // The opening balance can be corrected; the balance follows.
    MoneyAccount changed = m.account(id);
    changed.openingBalance = 60000;
    m.updateAccount(changed);
    QCOMPARE(m.account(id).balance, qint64(60000));
    {
        Transaction tx(env.db);
        NewAccountEntry e;
        e.accountId = id;
        e.date = QDate(2026, 12, 3);
        e.amount = -2500;
        e.kind = QStringLiteral("test");
        m.addEntry(e);
        e.date = QDate(2026, 12, 5);
        e.amount = 1000;
        m.addEntry(e);
        tx.commit();
    }
    QCOMPARE(m.account(id).balance, qint64(58500));
    QCOMPARE(m.balanceAt(id, QDate(2026, 11, 30)), qint64(0));
    QCOMPARE(m.balanceAt(id, QDate(2026, 12, 1)), qint64(60000));
    QCOMPARE(m.balanceAt(id, QDate(2026, 12, 4)), qint64(57500));
    const QList<AccountEntry> all = m.entries(id);
    QCOMPARE(all.size(), 2);
    QCOMPARE(all.at(0).balanceAfter, qint64(57500));
    QCOMPARE(all.at(1).balanceAfter, qint64(58500));
    QCOMPARE(all.at(0).username, QStringLiteral("admin"));
    const QList<AccountEntry> later = m.entries(id, QDate(2026, 12, 4), QDate(2026, 12, 31));
    QCOMPARE(later.size(), 1);
    QCOMPARE(later.at(0).balanceAfter, qint64(58500));
    // A used account keeps its currency.
    env.services().currencies.addCurrency(eur(), false);
    changed = m.account(id);
    changed.currency = QStringLiteral("EUR");
    QVERIFY_EXCEPTION_THROWN(m.updateAccount(changed), Error);
    QVERIFY(balancesMatchLedger(env));
}

void TstSetup::ledgerIsInsertOnly()
{
    test::Env env;
    env.setUpShop();
    MoneyService &m = env.services().money;
    const qint64 drawer = m.cashDrawer(QStringLiteral("USD"));
    qint64 entry = 0;
    {
        Transaction tx(env.db);
        NewAccountEntry e;
        e.accountId = drawer;
        e.date = QDate(2026, 12, 7);
        e.amount = 1234;
        e.kind = QStringLiteral("test");
        entry = m.addEntry(e);
        tx.commit();
    }
    QVERIFY_EXCEPTION_THROWN(env.db.exec(QStringLiteral("UPDATE account_entries SET amount = 1")), Error);
    QVERIFY_EXCEPTION_THROWN(env.db.exec(QStringLiteral("DELETE FROM account_entries")), Error);
    {
        Transaction tx(env.db);
        m.reverseEntry(entry, QDate(2026, 12, 8), QStringLiteral("mistake"));
        tx.commit();
    }
    QCOMPARE(m.account(drawer).balance, qint64(0));
    QCOMPARE(m.entries(drawer).last().reversesId, entry);
    QVERIFY(balancesMatchLedger(env));
}

void TstSetup::paymentMethods()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    s.currencies.addCurrency(eur(), false);
    MoneyAccount euroBank;
    euroBank.name = QStringLiteral("Euro bank");
    euroBank.kind = AccountKind::Bank;
    euroBank.currency = QStringLiteral("EUR");
    const qint64 euroId = s.money.addAccount(euroBank);
    PaymentMethod m;
    m.name = QStringLiteral("SEPA transfer");
    m.type = MethodType::Bank;
    m.currency = QStringLiteral("EUR");
    m.accountId = s.money.cashDrawer(QStringLiteral("USD"));
    QVERIFY_EXCEPTION_THROWN(s.money.addMethod(m), Error); // not into a drawer
    m.accountId = s.money.accounts().at(2).id;           // a USD bank account
    QVERIFY_EXCEPTION_THROWN(s.money.addMethod(m), Error); // wrong currency
    m.accountId = euroId;
    m.fee = 150;
    const qint64 id = s.money.addMethod(m);
    QCOMPARE(s.money.method(id).accountName, QStringLiteral("Euro bank"));
    QCOMPARE(s.money.methods().last().id, id);
    s.money.moveMethod(id, -1);
    QCOMPARE(s.money.methods().at(3).id, id);
    PaymentMethod cash = s.money.methods().first();
    cash.type = MethodType::Card;
    cash.currency = QStringLiteral("USD");
    cash.accountId = s.money.accounts().at(1).id;
    QVERIFY_EXCEPTION_THROWN(s.money.updateMethod(cash), Error); // cash stays cash
    m = s.money.method(id);
    m.fee = 10001;
    QVERIFY_EXCEPTION_THROWN(s.money.updateMethod(m), Error);
    // An account that active methods pay into can't be deactivated.
    QVERIFY_EXCEPTION_THROWN(s.money.setAccountActive(euroId, false), Error);
    s.money.setMethodActive(id, false);
    s.money.setAccountActive(euroId, false);
    QVERIFY_EXCEPTION_THROWN(s.money.setMethodActive(id, true), Error);
}

void TstSetup::accountForPayments()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 cash = s.money.methods().at(0).id;
    const qint64 card = s.money.methods().at(1).id;
    QCOMPARE(s.money.accountFor(cash, QStringLiteral("USD")), s.money.cashDrawer(QStringLiteral("USD")));
    QCOMPARE(s.money.accountFor(card, QStringLiteral("USD")), s.money.method(card).accountId);
    s.currencies.addCurrency(eur(), false);
    QVERIFY_EXCEPTION_THROWN(s.money.accountFor(cash, QStringLiteral("EUR")), Error); // no euro cash
    QVERIFY_EXCEPTION_THROWN(s.money.accountFor(card, QStringLiteral("EUR")), Error); // card is in USD
    s.currencies.setCash(QStringLiteral("EUR"), true);
    QCOMPARE(s.money.accountFor(cash, QStringLiteral("EUR")), s.money.cashDrawer(QStringLiteral("EUR")));
}

void TstSetup::listsAndCategories()
{
    test::Env env;
    env.setUpShop();
    ListService &l = env.services().lists;
    const qint64 acme = l.addItem(ListKind::Brand, QStringLiteral("  Acme   Tools "));
    QCOMPARE(l.itemName(acme), QStringLiteral("Acme Tools"));
    QVERIFY_EXCEPTION_THROWN(l.addItem(ListKind::Brand, QStringLiteral("acme tools")), Error);
    l.addItem(ListKind::Brand, QStringLiteral("Bolt"));
    l.moveItem(acme, 1);
    QCOMPARE(l.items(ListKind::Brand).first().name, QStringLiteral("Bolt"));
    l.renameItem(acme, QStringLiteral("Acme"));
    l.setItemActive(acme, false);
    QCOMPARE(l.items(ListKind::Brand, true).size(), 1);
    l.removeItem(acme);
    QCOMPARE(l.items(ListKind::Brand).size(), 1);

    const qint64 tools = l.addCategory(QStringLiteral("Tools"), 0);
    const qint64 hand = l.addCategory(QStringLiteral("Hand tools"), tools);
    const qint64 power = l.addCategory(QStringLiteral("Power tools"), tools);
    const qint64 paint = l.addCategory(QStringLiteral("Paint"), 0);
    QVERIFY_EXCEPTION_THROWN(l.addCategory(QStringLiteral("Hammers"), hand), Error); // two levels only
    QVERIFY_EXCEPTION_THROWN(l.addCategory(QStringLiteral("hand tools"), tools), Error);
    l.addCategory(QStringLiteral("Hand tools"), paint); // the same name under another parent is fine
    const QList<Category> all = l.categories();
    QCOMPARE(all.at(0).id, tools);
    QCOMPARE(all.at(1).path, QStringLiteral("Tools > Hand tools"));
    QCOMPARE(all.at(2).id, power);
    QCOMPARE(all.at(3).id, paint);
    QCOMPARE(l.categoryAndChildren(tools).size(), 3);
    l.moveCategory(power, -1);
    QCOMPARE(l.categories().at(1).id, power);
    QVERIFY_EXCEPTION_THROWN(l.removeCategory(tools), Error); // it has children
    l.removeCategory(hand);
}

void TstSetup::unitsAndLocations()
{
    test::Env env;
    env.setUpShop();
    ListService &l = env.services().lists;
    const qint64 roll = l.addUnit(QStringLiteral("Roll"), QStringLiteral("roll"), 0);
    QVERIFY_EXCEPTION_THROWN(l.addUnit(QStringLiteral("Bad"), QStringLiteral("b"), 4), Error);
    QVERIFY_EXCEPTION_THROWN(l.addUnit(QStringLiteral("piece"), QStringLiteral("p"), 0), Error);
    l.updateUnit(roll, QStringLiteral("Roll"), QStringLiteral("rl"), 1);
    QCOMPARE(l.unit(roll).decimals, 1);
    // Once a product uses the unit, its decimals are fixed.
    Product p;
    p.code = QStringLiteral("R1");
    p.name = QStringLiteral("Tape");
    p.unitId = roll;
    env.services().products.save(p);
    QVERIFY_EXCEPTION_THROWN(l.updateUnit(roll, QStringLiteral("Roll"), QStringLiteral("rl"), 2), Error);
    QVERIFY_EXCEPTION_THROWN(l.removeUnit(roll), Error);

    const qint64 store = l.addLocation(QStringLiteral("Back room"));
    QCOMPARE(l.locations().size(), 3);
    QCOMPARE(l.locations().first().kind, LocationKind::Shop);
    QVERIFY_EXCEPTION_THROWN(l.setLocationActive(l.shopLocation(), false), Error);
    QVERIFY_EXCEPTION_THROWN(l.removeLocation(l.damagedLocation()), Error);
    l.setLocationActive(store, false);
    QCOMPARE(l.locations(true).size(), 2);
    l.removeLocation(store);
    QCOMPARE(l.locations().size(), 2);
}

void TstSetup::documentNumbers()
{
    test::Env env;
    Transaction tx(env.db);
    QCOMPARE(nextDocumentNumber(env.db, QStringLiteral("S"), 2026), QStringLiteral("S-2026-000001"));
    QCOMPARE(nextDocumentNumber(env.db, QStringLiteral("S"), 2026), QStringLiteral("S-2026-000002"));
    QCOMPARE(nextDocumentNumber(env.db, QStringLiteral("P"), 2026), QStringLiteral("P-2026-000001"));
    QCOMPARE(nextDocumentNumber(env.db, QStringLiteral("S"), 2027), QStringLiteral("S-2027-000001"));
    tx.commit();
}

void TstSetup::clerksCantChangeSettings()
{
    test::Env env;
    env.setUpShop();
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    Services &s = env.services();
    QVERIFY_EXCEPTION_THROWN(s.currencies.addCurrency(eur(), false), Error);
    QVERIFY_EXCEPTION_THROWN(s.currencies.setRate(QStringLiteral("USD"), QDate(2026, 12, 1), kRateOne), Error);
    QVERIFY_EXCEPTION_THROWN(s.lists.addItem(ListKind::Brand, QStringLiteral("X")), Error);
    QVERIFY_EXCEPTION_THROWN(s.lists.addCategory(QStringLiteral("X"), 0), Error);
    MoneyAccount a;
    a.name = QStringLiteral("X");
    a.currency = QStringLiteral("USD");
    QVERIFY_EXCEPTION_THROWN(s.money.addAccount(a), Error);
    // Reading is fine.
    QVERIFY(!s.money.methods(true).isEmpty());
    QVERIFY(!s.lists.units(true).isEmpty());
}

QTEST_GUILESS_MAIN(TstSetup)
#include "tst_setup.moc"

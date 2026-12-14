// First run, users, signing in, passwords and reset codes (section 3), and the shop's settings.

#include "audit.h"
#include "currencies.h"
#include "error.h"
#include "licence/licence.h"
#include "settings.h"
#include "testsupport.h"

#include <QtTest>

using namespace sm;

namespace {

QString pw(const char *text)
{
    return QString::fromLatin1(text);
}

bool hasAudit(test::Env &env, const QString &action)
{
    AuditLog::Filter f;
    f.action = action;
    return !env.services().audit.entries(f).isEmpty();
}

} // namespace

class TstAccount : public QObject
{
    Q_OBJECT

private slots:
    void firstRunChecksItsInput();
    void firstRunSetsUpTheShop();
    void firstRunOnlyOnce();
    void signsIn();
    void wrongPasswordsMakeUsersWait();
    void waitSurvivesRestart();
    void unknownAndInactiveUsers();
    void checksPasswordForLockScreen();
    void changesOwnPasswordAndUsername();
    void onlyAdminsManageUsers();
    void keepsAnActiveAdmin();
    void resetsWithAVendorCode();
    void newRequestStopsOldCode();
    void savesShopDetails();
    void signOutIsAudited();
};

void TstAccount::firstRunChecksItsInput()
{
    test::Env env;
    AccountService &a = env.services().accounts;
    const Currency usd = commonCurrency(QStringLiteral("USD"));
    QVERIFY_EXCEPTION_THROWN(a.firstRun(QString(), usd, pw("boss"), pw("12345678"), pw("12345678")), Error);
    QVERIFY_EXCEPTION_THROWN(a.firstRun(pw("Shop"), usd, QString(), pw("12345678"), pw("12345678")), Error);
    QVERIFY_EXCEPTION_THROWN(a.firstRun(pw("Shop"), usd, pw("boss"), pw("1234567"), pw("1234567")), Error);
    QVERIFY_EXCEPTION_THROWN(a.firstRun(pw("Shop"), usd, pw("bossbossA"), pw("BOSSBOSSa"), pw("BOSSBOSSa")), Error);
    QVERIFY_EXCEPTION_THROWN(a.firstRun(pw("Shop"), usd, pw("boss"), pw("12345678"), pw("12345679")), Error);
    Currency bad;
    bad.code = QStringLiteral("XX");
    bad.name = QStringLiteral("Bad");
    QVERIFY_EXCEPTION_THROWN(a.firstRun(pw("Shop"), bad, pw("boss"), pw("12345678"), pw("12345678")), Error);
    QVERIFY(!a.hasUsers());
    QVERIFY(!env.services().currencies.home().isValid());
    try {
        a.firstRun(pw("Shop"), usd, pw("boss"), pw("1234567"), pw("1234567"));
    } catch (const Error &e) {
        QCOMPARE(e.field(), QStringLiteral("password"));
    }
}

void TstAccount::firstRunSetsUpTheShop()
{
    test::Env env;
    Currency byHand;
    byHand.code = QStringLiteral("xau");
    byHand.name = QStringLiteral("Gold ounce");
    byHand.symbol = QStringLiteral("oz");
    byHand.decimals = 3;
    env.services().accounts.firstRun(pw(" Corner Shop "), byHand, pw(" boss "), pw("password 1"), pw("password 1"));
    QVERIFY(env.services().accounts.hasUsers());
    QCOMPARE(env.services().shopName(), QStringLiteral("Corner Shop"));
    const Currency home = env.services().currencies.home();
    QCOMPARE(home.code, QStringLiteral("XAU"));
    QCOMPARE(home.decimals, 3);
    QVERIFY(hasAudit(env, QStringLiteral("firstRun")));
    // Not signed in yet.
    QVERIFY(!env.services().accounts.isSignedIn());
    const User u = env.services().accounts.signIn(pw("BOSS"), pw("password 1"));
    QCOMPARE(u.username, QStringLiteral("boss"));
    QVERIFY(u.isAdmin());
}

void TstAccount::firstRunOnlyOnce()
{
    test::Env env;
    env.setUpShop();
    QVERIFY_EXCEPTION_THROWN(env.services().accounts.firstRun(pw("Again"), commonCurrency(QStringLiteral("EUR")),
                                                              pw("other"), pw("password 2"), pw("password 2")),
                             Error);
    QCOMPARE(env.services().currencies.homeCode(), QStringLiteral("USD"));
}

void TstAccount::signsIn()
{
    test::Env env;
    env.setUpShop();
    AccountService &a = env.services().accounts;
    QVERIFY(a.isSignedIn());
    QVERIFY(a.isAdmin());
    QCOMPARE(a.currentUser().username, QStringLiteral("admin"));
    QVERIFY(a.currentUser().lastSignIn.isValid());
    QVERIFY(hasAudit(env, QStringLiteral("signIn")));
    AuditLog::Filter f;
    f.action = QStringLiteral("signIn");
    QCOMPARE(env.services().audit.entries(f).first().username, QStringLiteral("admin"));
}

void TstAccount::wrongPasswordsMakeUsersWait()
{
    test::Env env;
    env.setUpShop();
    AccountService &a = env.services().accounts;
    a.signOut();
    for (int i = 0; i < 4; ++i) {
        QVERIFY_EXCEPTION_THROWN(a.signIn(pw("admin"), pw("wrong one")), Error);
        QCOMPARE(a.secondsToWait(pw("admin")), 0);
    }
    QVERIFY_EXCEPTION_THROWN(a.signIn(pw("admin"), pw("wrong one")), Error); // the fifth
    QCOMPARE(a.secondsToWait(pw("admin")), 30);
    // Even the right password waits.
    try {
        a.signIn(pw("admin"), QString::fromLatin1(test::Env::kAdminPassword));
        QFAIL("should wait");
    } catch (const Error &e) {
        QVERIFY(e.message().contains(QStringLiteral("30")));
    }
    env.clock.advanceSeconds(31);
    QVERIFY_EXCEPTION_THROWN(a.signIn(pw("admin"), pw("wrong one")), Error); // the sixth
    QCOMPARE(a.secondsToWait(pw("admin")), 60);
    env.clock.advanceSeconds(61);
    QVERIFY_EXCEPTION_THROWN(a.signIn(pw("admin"), pw("wrong one")), Error); // the seventh
    QCOMPARE(a.secondsToWait(pw("admin")), 120);
    // Up to 15 minutes.
    for (int i = 0; i < 6; ++i) {
        env.clock.advanceSeconds(1000);
        QVERIFY_EXCEPTION_THROWN(a.signIn(pw("admin"), pw("wrong one")), Error);
    }
    QCOMPARE(a.secondsToWait(pw("admin")), 900);
    env.clock.advanceSeconds(901);
    a.signIn(pw("admin"), QString::fromLatin1(test::Env::kAdminPassword));
    QVERIFY(a.isSignedIn());
    // The count starts again after a good sign-in.
    a.signOut();
    QVERIFY_EXCEPTION_THROWN(a.signIn(pw("admin"), pw("wrong one")), Error);
    QCOMPARE(a.secondsToWait(pw("admin")), 0);
}

void TstAccount::waitSurvivesRestart()
{
    test::Env env;
    env.setUpShop();
    env.services().accounts.signOut();
    for (int i = 0; i < 5; ++i)
        QVERIFY_EXCEPTION_THROWN(env.services().accounts.signIn(pw("admin"), pw("wrong one")), Error);
    // A fresh service over the same database, as after restarting the program.
    AccountService again(env.db, env.services().audit, env.services().settings, env.services().currencies, env.clock);
    QCOMPARE(again.secondsToWait(pw("admin")), 30);
}

void TstAccount::unknownAndInactiveUsers()
{
    test::Env env;
    env.setUpShop();
    AccountService &a = env.services().accounts;
    const qint64 clerk = env.addClerk();
    QVERIFY_EXCEPTION_THROWN(a.signIn(pw("nobody"), pw("whatever 1")), Error);
    a.setActive(clerk, false);
    a.signOut();
    QVERIFY_EXCEPTION_THROWN(a.signIn(pw("clerk"), QString::fromLatin1(test::Env::kClerkPassword)), Error);
    QVERIFY(!a.isSignedIn());
}

void TstAccount::checksPasswordForLockScreen()
{
    test::Env env;
    env.setUpShop();
    AccountService &a = env.services().accounts;
    QVERIFY(a.checkPassword(QString::fromLatin1(test::Env::kAdminPassword)));
    QVERIFY(!a.checkPassword(pw("wrong")));
    for (int i = 0; i < 4; ++i)
        a.checkPassword(pw("wrong"));
    // Five wrong in a row: wait.
    QVERIFY_EXCEPTION_THROWN(a.checkPassword(QString::fromLatin1(test::Env::kAdminPassword)), Error);
    env.clock.advanceSeconds(31);
    QVERIFY(a.checkPassword(QString::fromLatin1(test::Env::kAdminPassword)));
}

void TstAccount::changesOwnPasswordAndUsername()
{
    test::Env env;
    env.setUpShop();
    AccountService &a = env.services().accounts;
    QVERIFY_EXCEPTION_THROWN(a.changeOwnPassword(pw("not it"), pw("new password"), pw("new password")), Error);
    QVERIFY_EXCEPTION_THROWN(a.changeOwnPassword(QString::fromLatin1(test::Env::kAdminPassword), pw("short"),
                                                 pw("short")),
                             Error);
    a.changeOwnPassword(QString::fromLatin1(test::Env::kAdminPassword), pw("new password"), pw("new password"));
    QVERIFY(hasAudit(env, QStringLiteral("passwordChanged")));
    env.addClerk();
    QVERIFY_EXCEPTION_THROWN(a.changeOwnUsername(pw("CLERK"), pw("new password")), Error);
    a.changeOwnUsername(pw("owner"), pw("new password"));
    QCOMPARE(a.currentUser().username, QStringLiteral("owner"));
    a.signOut();
    a.signIn(pw("owner"), pw("new password"));
    QVERIFY(a.isSignedIn());
    AuditLog::Filter f;
    f.action = QStringLiteral("signIn");
    QCOMPARE(env.services().audit.entries(f).first().username, QStringLiteral("owner"));
}

void TstAccount::onlyAdminsManageUsers()
{
    test::Env env;
    env.setUpShop();
    AccountService &a = env.services().accounts;
    const qint64 clerk = env.addClerk();
    QVERIFY_EXCEPTION_THROWN(env.addClerk(), Error); // same name
    QVERIFY_EXCEPTION_THROWN(a.addUser(pw("Clerk"), Role::Clerk, pw("password 9"), pw("password 9")), Error);
    QCOMPARE(a.users().size(), 2);
    env.signInAs(pw("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QVERIFY(!a.isAdmin());
    QVERIFY_EXCEPTION_THROWN(a.addUser(pw("another"), Role::Clerk, pw("password 9"), pw("password 9")), Error);
    QVERIFY_EXCEPTION_THROWN(a.setRole(clerk, Role::Admin), Error);
    QVERIFY_EXCEPTION_THROWN(a.setPassword(clerk, pw("password 9"), pw("password 9")), Error);
    QVERIFY_EXCEPTION_THROWN(a.setActive(clerk, false), Error);
    QVERIFY_EXCEPTION_THROWN(a.requireAdmin(), Error);
    // An admin sets the clerk's password and makes them an admin.
    env.signInAs(pw("admin"), QString::fromLatin1(test::Env::kAdminPassword));
    a.setPassword(clerk, pw("password 9"), pw("password 9"));
    a.setRole(clerk, Role::Admin);
    QVERIFY(a.user(clerk).isAdmin());
    QVERIFY(hasAudit(env, QStringLiteral("userAdded")));
    QVERIFY(hasAudit(env, QStringLiteral("userPasswordSet")));
    QVERIFY(hasAudit(env, QStringLiteral("userRoleChanged")));
    env.signInAs(pw("clerk"), pw("password 9"));
    QVERIFY(a.isAdmin());
}

void TstAccount::keepsAnActiveAdmin()
{
    test::Env env;
    env.setUpShop();
    AccountService &a = env.services().accounts;
    const qint64 admin = a.currentUser().id;
    QVERIFY_EXCEPTION_THROWN(a.setRole(admin, Role::Clerk), Error);
    QVERIFY_EXCEPTION_THROWN(a.setActive(admin, false), Error);
    const qint64 second = a.addUser(pw("second"), Role::Admin, pw("password 2"), pw("password 2"));
    // Still can't deactivate oneself, but can step down to clerk now there is another admin.
    QVERIFY_EXCEPTION_THROWN(a.setActive(admin, false), Error);
    a.setRole(admin, Role::Clerk);
    QVERIFY(!a.isAdmin());
    env.signInAs(pw("second"), pw("password 2"));
    QVERIFY_EXCEPTION_THROWN(a.setActive(second, false), Error);
    a.setActive(admin, false);
    QVERIFY(!a.user(admin).active);
}

void TstAccount::resetsWithAVendorCode()
{
    test::Env env;
    env.setUpShop();
    AccountService &a = env.services().accounts;
    a.signOut();
    const QString machine = test::testMachineCode();
    QCOMPARE(a.pendingResetRequest(machine), QString());
    const QString request = a.newResetRequest(machine);
    QCOMPARE(a.pendingResetRequest(machine), request);
    const QString code = licence::issueResetCode(request, test::testSecretKey());
    const qint64 adminId = a.admins().first().id;
    QVERIFY_EXCEPTION_THROWN(a.resetWithCode(pw("nonsense"), machine, test::testPublicKey(), adminId,
                                             pw("brand new 1"), pw("brand new 1")),
                             Error);
    QVERIFY_EXCEPTION_THROWN(a.resetWithCode(code, machine, test::testPublicKey(), adminId, pw("short"), pw("short")),
                             Error);
    a.resetWithCode(code, machine, test::testPublicKey(), adminId, pw("brand new 1"), pw("brand new 1"));
    QVERIFY(hasAudit(env, QStringLiteral("passwordReset")));
    a.signIn(pw("admin"), pw("brand new 1"));
    QVERIFY(a.isSignedIn());
    // Used once only.
    QCOMPARE(a.pendingResetRequest(machine), QString());
    QVERIFY_EXCEPTION_THROWN(a.resetWithCode(code, machine, test::testPublicKey(), adminId, pw("brand new 2"),
                                             pw("brand new 2")),
                             Error);
    // A reset code made with another vendor key doesn't work.
    const QString request2 = a.newResetRequest(machine);
    QVERIFY_EXCEPTION_THROWN(a.resetWithCode(licence::issueResetCode(request2, test::testSecretKey()), machine,
                                             licence::builtInPublicKey(), adminId, pw("brand new 2"), pw("brand new 2")),
                             Error);
    // Nor for a clerk.
    const qint64 clerk = env.addClerk();
    QVERIFY_EXCEPTION_THROWN(a.resetWithCode(licence::issueResetCode(request2, test::testSecretKey()), machine,
                                             test::testPublicKey(), clerk, pw("brand new 2"), pw("brand new 2")),
                             Error);
}

void TstAccount::newRequestStopsOldCode()
{
    test::Env env;
    env.setUpShop();
    AccountService &a = env.services().accounts;
    const QString machine = test::testMachineCode();
    const QString first = a.newResetRequest(machine);
    const QString code = licence::issueResetCode(first, test::testSecretKey());
    a.newResetRequest(machine);
    QVERIFY_EXCEPTION_THROWN(a.resetWithCode(code, machine, test::testPublicKey(), a.admins().first().id,
                                             pw("brand new 1"), pw("brand new 1")),
                             Error);
}

void TstAccount::savesShopDetails()
{
    test::Env env;
    env.setUpShop();
    ShopService &shop = env.services().shop;
    ShopDetails d = shop.details();
    QCOMPARE(d.name, QStringLiteral("Test shop"));
    QCOMPARE(d.idleLockMinutes, 10);
    d.address = QStringLiteral("1 High Street");
    d.idleLockMinutes = 61;
    QVERIFY_EXCEPTION_THROWN(shop.save(d), Error);
    d.idleLockMinutes = 5;
    d.name = QStringLiteral("  ");
    QVERIFY_EXCEPTION_THROWN(shop.save(d), Error);
    d.name = QStringLiteral("Test shop 2");
    shop.save(d);
    QCOMPARE(shop.details().address, QStringLiteral("1 High Street"));
    QCOMPARE(env.services().settings.idleLockMinutes(), 5);
    QVERIFY(hasAudit(env, QStringLiteral("settingsChanged")));
    env.addClerk();
    env.signInAs(pw("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QVERIFY_EXCEPTION_THROWN(shop.save(d), Error);
}

void TstAccount::signOutIsAudited()
{
    test::Env env;
    env.setUpShop();
    env.services().accounts.signOut();
    QVERIFY(!env.services().accounts.isSignedIn());
    QVERIFY(hasAudit(env, QStringLiteral("signOut")));
    // Entries after signing out name nobody.
    env.services().audit.record(QStringLiteral("test"));
    AuditLog::Filter f;
    f.action = QStringLiteral("test");
    QCOMPARE(env.services().audit.entries(f).first().username, QString());
}

QTEST_GUILESS_MAIN(TstAccount)
#include "tst_account.moc"

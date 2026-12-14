// Backups and demo data (build step 9): the daily backup and how many are kept, a failed one, copies to a folder and
// the reminder, the checks before a restore, staging and putting a backup in place, the backup before an upgrade,
// and two months of demo data that keep every rule.

#include "datachecks.h"
#include "datadir.h"
#include "db/migrations.h"
#include "demodata.h"
#include "error.h"
#include "quantity.h"
#include "testsupport.h"
#include "texts.h"

#include <QtTest>

using namespace sm;

namespace {

qint64 addProduct(test::Env &env, const QString &name)
{
    Services &s = env.services();
    Product p;
    p.code = s.products.nextCode();
    p.name = name;
    p.unitId = s.lists.units().first().id;
    p.sellingPrice = 1000;
    const qint64 id = s.products.save(p);
    s.stock.addOpeningStock(id, s.lists.shopLocation(), 10 * kQuantityOne, 400, env.clock.today());
    return id;
}

QString errorOf(const std::function<void()> &f, QString *field = nullptr)
{
    try {
        f();
    } catch (const Error &e) {
        if (field)
            *field = e.field();
        return e.message();
    }
    return QString();
}

qint64 countIn(const QString &path, const QString &table)
{
    Database db;
    db.open(path);
    return db.scalarInt(QStringLiteral("SELECT count(*) FROM %1").arg(table));
}

} // namespace

class TstBackup : public QObject
{
    Q_OBJECT

private slots:
    void dailyBackups();
    void failedBackup();
    void copyToFolder();
    void checks();
    void restore();
    void upgradeBackup();
    void demoData();
};

void TstBackup::dailyBackups()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    addProduct(env, QStringLiteral("Kettle"));
    const QDate today = env.clock.today();

    QVERIFY(s.backups.makeDailyBackup());
    const QString first = QDir(s.backups.folder()).filePath(
        QStringLiteral("sales-%1.db").arg(today.toString(QStringLiteral("yyyy-MM-dd"))));
    QVERIFY(QFile::exists(first));
    QVERIFY(!QFile::exists(first + QStringLiteral(".part")));
    QCOMPARE(countIn(first, QStringLiteral("products")), qint64(1));
    // Once a day.
    QVERIFY(!s.backups.makeDailyBackup());
    QCOMPARE(s.backups.status().lastDaily, today);
    QVERIFY(s.backups.status().failure.isEmpty());

    // Old ones beyond the last 30 go; other backups stay.
    for (int back = 1; back <= 40; ++back) {
        QFile f(QDir(s.backups.folder()).filePath(
            QStringLiteral("sales-%1.db").arg(today.addDays(-back).toString(QStringLiteral("yyyy-MM-dd")))));
        QVERIFY(f.open(QIODevice::WriteOnly));
    }
    QFile upgrade(QDir(s.backups.folder()).filePath(QStringLiteral("sales-before-upgrade-2020-01-01-schema1.db")));
    QVERIFY(upgrade.open(QIODevice::WriteOnly));
    upgrade.close();
    env.clock.advanceDays(1);
    QVERIFY(s.backups.makeDailyBackup());
    const QList<BackupFile> files = s.backups.backups();
    int daily = 0;
    for (const BackupFile &f : files)
        daily += f.kind == BackupFile::Daily ? 1 : 0;
    QCOMPARE(daily, BackupService::kDailyKept);
    QVERIFY(QFile::exists(upgrade.fileName()));
    QVERIFY(QFile::exists(first));
    QVERIFY(!QFile::exists(QDir(s.backups.folder()).filePath(
        QStringLiteral("sales-%1.db").arg(today.addDays(-29).toString(QStringLiteral("yyyy-MM-dd"))))));
    QCOMPARE(s.backups.status().lastDaily, today.addDays(1));
}

void TstBackup::failedBackup()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    // A file where the folder should be.
    QFile blocker(s.backups.folder());
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.close();
    QVERIFY(!s.backups.makeDailyBackup());
    QVERIFY(!s.backups.status().failure.isEmpty());
    QVERIFY(!s.backups.status().lastDaily.isValid());
    // The next check tries again.
    QVERIFY(QFile::remove(s.backups.folder()));
    QVERIFY(s.backups.makeDailyBackup());
    QVERIFY(s.backups.status().failure.isEmpty());
}

void TstBackup::copyToFolder()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    addProduct(env, QStringLiteral("Kettle"));
    QTemporaryDir usb;

    // No reminder in the first week.
    QVERIFY(!s.backups.status().copyDue);
    QVERIFY(!s.backups.status().lastCopy.isValid());
    env.clock.advanceDays(8);
    QVERIFY(s.backups.status().copyDue);

    QString field;
    QVERIFY(!errorOf([&] { s.backups.backupTo(QString()); }).isEmpty());
    QVERIFY(!errorOf([&] { s.backups.backupTo(usb.filePath(QStringLiteral("missing"))); }).isEmpty());
    const QString path = s.backups.backupTo(usb.path());
    QVERIFY(QFileInfo(path).fileName().startsWith(QStringLiteral("sales-copy-")));
    QCOMPARE(countIn(path, QStringLiteral("products")), qint64(1));
    QCOMPARE(s.backups.status().lastCopy, env.clock.nowUtc());
    QVERIFY(!s.backups.status().copyDue);
    QCOMPARE(s.audit.entries(AuditLog::Filter()).first().action, QStringLiteral("backupCopied"));
    env.clock.advanceDays(BackupService::kCopyReminderDays + 1);
    QVERIFY(s.backups.status().copyDue);

    // Admins only.
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QCOMPARE(errorOf([&] { s.backups.backupTo(usb.path()); }), T("users.adminOnly"));
}

void TstBackup::checks()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    addProduct(env, QStringLiteral("Kettle"));
    addProduct(env, QStringLiteral("Lamp"));
    Customer c;
    c.name = QStringLiteral("Ann");
    s.customers.save(c);
    QTemporaryDir dir;
    const QString good = s.backups.backupTo(dir.path());

    BackupContents k = BackupService::check(good);
    QVERIFY2(k.ok, qPrintable(k.problems.join(QLatin1Char(' '))));
    QCOMPARE(k.schemaVersion, latestSchemaVersion());
    QCOMPARE(k.shopName, QStringLiteral("Test shop"));
    QCOMPARE(k.products, qint64(2));
    QCOMPARE(k.customers, qint64(1));
    QCOMPARE(k.sales, qint64(0));
    QCOMPARE(k.lastChange, env.clock.nowUtc());
    // Checking changes nothing in the file.
    const QByteArray before = [&] {
        QFile f(good);
        f.open(QIODevice::ReadOnly);
        return f.readAll();
    }();
    BackupService::check(good);
    QFile after(good);
    QVERIFY(after.open(QIODevice::ReadOnly));
    QCOMPARE(after.readAll(), before);
    after.close();

    // Not a database, or not ours.
    const QString text = dir.filePath(QStringLiteral("notes.db"));
    QFile notes(text);
    QVERIFY(notes.open(QIODevice::WriteOnly));
    notes.write("These are not the data you are looking for.");
    notes.close();
    k = BackupService::check(text);
    QVERIFY(!k.ok);
    QCOMPARE(k.problems, QStringList() << T("backup.notOurs"));
    const QString other = dir.filePath(QStringLiteral("other.db"));
    {
        Database db;
        db.open(other);
        db.exec(QStringLiteral("CREATE TABLE things (id INTEGER PRIMARY KEY)"));
    }
    QCOMPARE(BackupService::check(other).problems, QStringList() << T("backup.notOurs"));
    QCOMPARE(BackupService::check(dir.filePath(QStringLiteral("none.db"))).problems.size(), 1);

    // Written by a newer version.
    const QString newer = dir.filePath(QStringLiteral("newer.db"));
    QVERIFY(QFile::copy(good, newer));
    {
        Database db;
        db.open(newer);
        db.exec(QStringLiteral("PRAGMA user_version = %1").arg(latestSchemaVersion() + 1));
    }
    QCOMPARE(BackupService::check(newer).problems, QStringList() << T("db.tooNew"));

    // Balances that don't add up, and no admin to sign in with.
    const QString broken = dir.filePath(QStringLiteral("broken.db"));
    QVERIFY(QFile::copy(good, broken));
    {
        Database db;
        db.open(broken);
        db.exec(QStringLiteral("UPDATE money_accounts SET balance = balance + 1"));
        db.exec(QStringLiteral("DROP TRIGGER users_keep_an_admin"));
        db.exec(QStringLiteral("UPDATE users SET active = 0"));
    }
    k = BackupService::check(broken);
    QVERIFY(!k.ok);
    QVERIFY(k.problems.contains(T("dataChecks.accountBalances")));
    QVERIFY(k.problems.contains(T("backup.noAdmin")));

    // A damaged file.
    const QString damaged = dir.filePath(QStringLiteral("damaged.db"));
    QVERIFY(QFile::copy(good, damaged));
    QFile::setPermissions(damaged, QFile::ReadOwner | QFile::WriteOwner);
    {
        QFile f(damaged);
        QVERIFY(f.open(QIODevice::ReadWrite));
        const qint64 size = f.size();
        f.seek(size / 2);
        f.write(QByteArray(int(size / 4), '\x5a'));
    }
    QVERIFY(!BackupService::check(damaged).ok);
}

void TstBackup::restore()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    addProduct(env, QStringLiteral("Kettle"));
    QTemporaryDir dir;
    const QString backup = s.backups.backupTo(dir.path());
    addProduct(env, QStringLiteral("Lamp"));
    addProduct(env, QStringLiteral("Mug"));

    // The admin's password first; a wrong one counts as a failed try.
    QString field;
    QCOMPARE(errorOf([&] { s.backups.stageRestore(backup, QStringLiteral("wrong")); }, &field),
             T("backup.wrongPassword"));
    QCOMPARE(field, QStringLiteral("password"));
    QCOMPARE(env.db.scalarInt(QStringLiteral("SELECT failed_attempts FROM users WHERE username = 'admin'")), qint64(1));
    QVERIFY(!s.backups.hasStagedRestore());
    // A file that fails the checks isn't staged.
    const QString broken = dir.filePath(QStringLiteral("broken.db"));
    QVERIFY(QFile::copy(backup, broken));
    {
        Database db;
        db.open(broken);
        db.exec(QStringLiteral("UPDATE money_accounts SET balance = balance + 1"));
    }
    QCOMPARE(errorOf([&] { s.backups.stageRestore(broken, QString::fromLatin1(test::Env::kAdminPassword)); }),
             T("dataChecks.accountBalances"));
    QVERIFY(!s.backups.hasStagedRestore());

    s.backups.stageRestore(backup, QString::fromLatin1(test::Env::kAdminPassword));
    QVERIFY(s.backups.hasStagedRestore());
    QCOMPARE(s.audit.entries(AuditLog::Filter()).first().action, QStringLiteral("restoreStaged"));
    s.backups.cancelStagedRestore();
    QVERIFY(!s.backups.hasStagedRestore());
    s.backups.stageRestore(backup, QString::fromLatin1(test::Env::kAdminPassword));

    // At the next start: checked again and put in place, the data as it was kept.
    env.db.close();
    const QDateTime now(QDate(2026, 12, 8), QTime(9, 30, 15));
    RestoreOutcome outcome = BackupService::applyStagedRestore(env.dataDir(), now);
    QCOMPARE(outcome.result, RestoreOutcome::Restored);
    QCOMPARE(outcome.shopName, QStringLiteral("Test shop"));
    QCOMPARE(outcome.source, QDir::toNativeSeparators(backup));
    QCOMPARE(outcome.stagedBy, QStringLiteral("admin"));
    QVERIFY(!QFile::exists(stagedRestoreNotePath(env.dataDir())));
    QCOMPARE(QFileInfo(outcome.keptAs).fileName(), QStringLiteral("sales-before-restore-2026-12-08-093015.db"));
    QCOMPARE(countIn(outcome.keptAs, QStringLiteral("products")), qint64(3));
    QVERIFY(!QFile::exists(stagedRestorePath(env.dataDir())));
    env.db.open(databasePath(env.dataDir()));
    migrate(env.db);
    QCOMPARE(env.db.scalarInt(QStringLiteral("SELECT count(*) FROM products")), qint64(1));
    QVERIFY(ledgerProblems(env.db).isEmpty());
    // Nothing staged: nothing happens.
    env.db.close();
    QCOMPARE(BackupService::applyStagedRestore(env.dataDir(), now).result, RestoreOutcome::Nothing);

    // A staged file spoilt since is refused and removed, and the data stays.
    QFile spoilt(stagedRestorePath(env.dataDir()));
    QVERIFY(spoilt.open(QIODevice::WriteOnly));
    spoilt.write("nothing useful");
    spoilt.close();
    outcome = BackupService::applyStagedRestore(env.dataDir(), now.addSecs(60));
    QCOMPARE(outcome.result, RestoreOutcome::Refused);
    QCOMPARE(outcome.problems, QStringList() << T("backup.notOurs"));
    QVERIFY(!QFile::exists(stagedRestorePath(env.dataDir())));
    QCOMPARE(countIn(databasePath(env.dataDir()), QStringLiteral("products")), qint64(1));
    env.db.open(databasePath(env.dataDir()));
}

void TstBackup::upgradeBackup()
{
    QTemporaryDir dir;
    const QString path = databasePath(dir.path());
    const int older = latestSchemaVersion() - 1;
    {
        Database db;
        db.open(path);
        migrate(db, older);
        const QString copy = BackupService::makeUpgradeBackup(db, dir.path(), QDate(2026, 12, 7));
        QCOMPARE(QFileInfo(copy).fileName(),
                 QStringLiteral("sales-before-upgrade-2026-12-07-schema%1.db").arg(older));
        QCOMPARE(QFileInfo(copy).dir().dirName(), QStringLiteral("backups"));
        Database kept;
        kept.open(copy);
        QCOMPARE(schemaVersion(kept), older);
    }
    // An older backup is brought up to date by the check; this one has no admin yet.
    const BackupContents k = BackupService::check(path);
    QCOMPARE(k.schemaVersion, older);
    QCOMPARE(k.problems, QStringList() << T("backup.noAdmin"));
}

void TstBackup::demoData()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    QVERIFY(DemoData::canLoad(s));
    QElapsedTimer timer;
    timer.start();
    DemoData::load(s);
    qInfo() << "Demo data loaded in" << timer.elapsed() << "ms";
    QVERIFY(!DemoData::canLoad(s));
    QCOMPARE(errorOf([&] { DemoData::load(s); }), T("demo.notEmpty"));
    const QStringList problems = test::invariantProblems(env.db);
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1Char(' '))));

    Database &db = env.db;
    QCOMPARE(db.scalarInt(QStringLiteral("SELECT count(*) FROM products")), qint64(18));
    QCOMPARE(db.scalarInt(QStringLiteral("SELECT count(*) FROM customers")), qint64(5));
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM sales")) > 200);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM purchases")) >= 6);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM customer_returns")) >= 5);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM customer_payments")) >= 3);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM supplier_payments")) >= 3);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM expenses")) >= 8);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM transfers")) >= 8);
    QCOMPARE(db.scalarInt(QStringLiteral("SELECT count(*) FROM stock_counts WHERE status = 'posted'")), qint64(1));
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM deliveries WHERE status = 'delivered'")) >= 10);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM deliveries WHERE status IN ('waiting', 'out')")) >= 1);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM handovers")) >= 4);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM consignor_payouts")) == 1);
    // Build step 10: courier payments, a handover and a payout in the other currency, and store credit paid back.
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM courier_payments")) >= 2);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM handovers h JOIN money_accounts a ON a.id = h.account_id "
                                        "WHERE a.currency_code = 'EUR'")) == 1);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM consignor_payouts p JOIN money_accounts a ON a.id = "
                                        "p.account_id WHERE a.currency_code = 'EUR'")) == 1);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM customer_paybacks")) == 1);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM eshop_payments")) >= 1);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM sales WHERE eshop_id IS NOT NULL")) >= 3);
    QCOMPARE(db.scalarInt(QStringLiteral("SELECT count(*) FROM purchase_orders WHERE status = 'sent'")), qint64(1));
    // Two months, up to today; cash in both currencies; sales on account; the clerk's sales.
    QCOMPARE(db.scalar(QStringLiteral("SELECT min(sale_date) FROM sales")).toString(),
             toStoredDate(env.clock.today().addDays(-60)));
    QVERIFY(db.scalar(QStringLiteral("SELECT max(sale_date) FROM sales")).toString() <= toStoredDate(env.clock.today()));
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(DISTINCT currency_code) FROM sale_payments")) == 2);
    QVERIFY(s.receivables.openSales().size() >= 1);
    const qint64 clerk = db.scalarInt(QStringLiteral("SELECT id FROM users WHERE username = 'clerk'"));
    QVERIFY(clerk > 0);
    QVERIFY(db.scalarInt(QStringLiteral("SELECT count(*) FROM sales WHERE created_by = ?"), {clerk}) > 20);
    // Rates for today, so the dashboard has nothing to say about them.
    qint64 rate = 0;
    QDate rateDate;
    QVERIFY(s.currencies.rateOn(QStringLiteral("EUR"), env.clock.today(), &rate, &rateDate));
    QCOMPARE(rateDate, env.clock.today());
    QCOMPARE(s.audit.entries(AuditLog::Filter()).first().action, QStringLiteral("demoLoaded"));

    // The reports have something to show, and the clerk signs in with the documented password.
    ReportOptions o;
    o.period = presetPeriod(PeriodPreset::ThisMonth, env.clock.today());
    QVERIFY(!s.reports.build(ReportId::SalesSummary, o).tables.isEmpty());
    QVERIFY(s.reports.dashboard().month.now > 0);
    env.signInAs(QString::fromLatin1(DemoData::kClerkName), QString::fromLatin1(DemoData::kClerkPassword));
    QVERIFY(!s.accounts.isAdmin());
    QCOMPARE(errorOf([&] { DemoData::load(s); }), T("users.adminOnly"));
}

QTEST_GUILESS_MAIN(TstBackup)
#include "tst_backup.moc"

// The database layer, the migrations and the rules kept by the database itself (NFR-4, FR-B7).

#include "audit.h"
#include "db/database.h"
#include "db/migrations.h"
#include "error.h"
#include "testsupport.h"

#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

using namespace sm;

class TstDatabase : public QObject
{
    Q_OBJECT

private slots:
    void migratesANewFile();
    void reopensWithoutChanges();
    void refusesAnotherProgramsFile();
    void refusesANewerVersion();
    void foreignKeysAreOn();
    void transactionsNestAndRollBack();
    void scriptsKeepTriggerBodies();
    void auditLogCantChange();
    void alwaysOneActiveAdmin();
    void signedInUsersArentDeleted();
    void noStrictTables();
};

void TstDatabase::migratesANewFile()
{
    QTemporaryDir dir;
    Database db;
    db.open(dir.filePath(QStringLiteral("sales.db")));
    QCOMPARE(schemaVersion(db), 0);
    QVERIFY(isSalesManagerDatabase(db));
    migrate(db);
    QCOMPARE(schemaVersion(db), latestSchemaVersion());
    QCOMPARE(db.scalarInt(QStringLiteral("PRAGMA application_id")), qint64(kApplicationId));
    QCOMPARE(db.scalar(QStringLiteral("PRAGMA journal_mode")).toString(), QStringLiteral("wal"));
}

void TstDatabase::reopensWithoutChanges()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("sales.db"));
    {
        Database db;
        db.open(path);
        migrate(db);
        db.exec(QStringLiteral("INSERT INTO settings (key, value) VALUES ('x', 'y')"));
    }
    Database db;
    db.open(path);
    migrate(db);
    QCOMPARE(db.scalar(QStringLiteral("SELECT value FROM settings WHERE key = 'x'")).toString(), QStringLiteral("y"));
}

void TstDatabase::refusesAnotherProgramsFile()
{
    QTemporaryDir dir;
    Database db;
    db.open(dir.filePath(QStringLiteral("other.db")));
    db.exec(QStringLiteral("CREATE TABLE something (x)"));
    QVERIFY(!isSalesManagerDatabase(db));
    QVERIFY_EXCEPTION_THROWN(migrate(db), Error);
    Database db2;
    db2.open(dir.filePath(QStringLiteral("other2.db")));
    db2.exec(QStringLiteral("PRAGMA application_id = 1234"));
    QVERIFY_EXCEPTION_THROWN(migrate(db2), Error);
}

void TstDatabase::refusesANewerVersion()
{
    QTemporaryDir dir;
    Database db;
    db.open(dir.filePath(QStringLiteral("sales.db")));
    migrate(db);
    db.exec(QStringLiteral("PRAGMA user_version = %1").arg(latestSchemaVersion() + 1));
    QVERIFY_EXCEPTION_THROWN(migrate(db), Error);
}

void TstDatabase::foreignKeysAreOn()
{
    Database db;
    db.openInMemory();
    QCOMPARE(db.scalarInt(QStringLiteral("PRAGMA foreign_keys")), qint64(1));
    migrate(db);
    QVERIFY_EXCEPTION_THROWN(
        db.exec(QStringLiteral("INSERT INTO audit_log (at, user_id, action) VALUES ('2026', 999, 'x')")), Error);
}

void TstDatabase::transactionsNestAndRollBack()
{
    Database db;
    db.openInMemory();
    db.exec(QStringLiteral("CREATE TABLE t (x INTEGER)"));
    {
        Transaction outer(db);
        db.exec(QStringLiteral("INSERT INTO t VALUES (1)"));
        {
            Transaction inner(db);
            db.exec(QStringLiteral("INSERT INTO t VALUES (2)"));
            // not committed: rolled back to the savepoint
        }
        QCOMPARE(db.transactionDepth(), 1);
        {
            Transaction inner(db);
            db.exec(QStringLiteral("INSERT INTO t VALUES (3)"));
            inner.commit();
        }
        outer.commit();
    }
    QCOMPARE(db.transactionDepth(), 0);
    QCOMPARE(db.scalar(QStringLiteral("SELECT group_concat(x) FROM t")).toString(), QStringLiteral("1,3"));
    {
        Transaction tx(db);
        db.exec(QStringLiteral("INSERT INTO t VALUES (4)"));
    }
    QCOMPARE(db.scalarInt(QStringLiteral("SELECT count(*) FROM t")), qint64(2));
    // A failing statement inside a transaction leaves nothing behind once it is rolled back.
    try {
        Transaction tx(db);
        db.exec(QStringLiteral("INSERT INTO t VALUES (5)"));
        db.exec(QStringLiteral("INSERT INTO nowhere VALUES (6)"));
        tx.commit();
        QFAIL("should have thrown");
    } catch (const Error &) {
    }
    QCOMPARE(db.scalarInt(QStringLiteral("SELECT count(*) FROM t")), qint64(2));
}

void TstDatabase::scriptsKeepTriggerBodies()
{
    Database db;
    db.openInMemory();
    db.execScript(QStringLiteral("CREATE TABLE a (x)\n;\n"
                                 "CREATE TRIGGER a_no BEFORE DELETE ON a BEGIN SELECT RAISE(ABORT, 'no'); END\n;\n"
                                 "INSERT INTO a VALUES (1)"));
    QCOMPARE(db.scalarInt(QStringLiteral("SELECT count(*) FROM a")), qint64(1));
    try {
        db.exec(QStringLiteral("DELETE FROM a"));
        QFAIL("should have thrown");
    } catch (const Error &e) {
        QCOMPARE(e.message(), QStringLiteral("no"));
    }
}

void TstDatabase::auditLogCantChange()
{
    test::Env env;
    env.services().audit.record(QStringLiteral("test"), QStringLiteral("details"));
    QVERIFY_EXCEPTION_THROWN(env.db.exec(QStringLiteral("UPDATE audit_log SET details = 'x'")), Error);
    QVERIFY_EXCEPTION_THROWN(env.db.exec(QStringLiteral("DELETE FROM audit_log")), Error);
    QCOMPARE(env.db.scalarInt(QStringLiteral("SELECT count(*) FROM audit_log")), qint64(1));
}

void TstDatabase::alwaysOneActiveAdmin()
{
    test::Env env;
    env.setUpShop();
    QVERIFY_EXCEPTION_THROWN(env.db.exec(QStringLiteral("UPDATE users SET active = 0 WHERE username = 'admin'")), Error);
    QVERIFY_EXCEPTION_THROWN(env.db.exec(QStringLiteral("UPDATE users SET role = 'clerk' WHERE username = 'admin'")),
                             Error);
}

void TstDatabase::signedInUsersArentDeleted()
{
    test::Env env;
    env.setUpShop();
    const qint64 clerk = env.addClerk();
    // A user who never signed in and is referred to by nothing can go...
    env.db.exec(QStringLiteral("DELETE FROM users WHERE id = ?"), {clerk});
    // ...but one who has signed in can't.
    QVERIFY_EXCEPTION_THROWN(env.db.exec(QStringLiteral("DELETE FROM users WHERE username = 'admin'")), Error);
}

void TstDatabase::noStrictTables()
{
    test::Env env;
    QSqlQuery q = env.db.exec(QStringLiteral("SELECT sql FROM sqlite_master WHERE type = 'table'"));
    while (q.next())
        QVERIFY2(!q.value(0).toString().contains(QStringLiteral("STRICT"), Qt::CaseInsensitive),
                 qPrintable(q.value(0).toString()));
}

QTEST_GUILESS_MAIN(TstDatabase)
#include "tst_database.moc"

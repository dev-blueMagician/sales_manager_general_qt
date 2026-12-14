#include "database.h"

#include "error.h"
#include "texts.h"

#include <QAtomicInt>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlRecord>
#include <QtDebug>

namespace sm {

namespace {

QAtomicInt g_counter;

// SQLite reports a trigger's RAISE() message as the database text; that is the most useful part to show.
QString describe(const QSqlError &error)
{
    QString text = error.databaseText().trimmed();
    if (text.isEmpty())
        text = error.text().trimmed();
    return text;
}

} // namespace

Database::Database()
    : m_connection(QStringLiteral("sm-%1").arg(g_counter.fetchAndAddRelaxed(1)))
{
}

Database::~Database()
{
    close();
}

void Database::open(const QString &path)
{
    close();
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
        db.setDatabaseName(path);
        if (!db.open()) {
            const QString why = describe(db.lastError());
            db = QSqlDatabase();
            QSqlDatabase::removeDatabase(m_connection);
            throw Error(T("db.cantOpen").arg(QFileInfo(path).fileName(), why));
        }
    }
    m_path = path;
    configure();
    exec(QStringLiteral("PRAGMA journal_mode = WAL"));
    exec(QStringLiteral("PRAGMA synchronous = FULL"));
}

void Database::openInMemory()
{
    close();
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
        db.setDatabaseName(QStringLiteral(":memory:"));
        if (!db.open())
            throw Error(T("db.cantOpen").arg(QStringLiteral(":memory:"), describe(db.lastError())));
    }
    m_path = QStringLiteral(":memory:");
    configure();
}

void Database::configure()
{
    exec(QStringLiteral("PRAGMA foreign_keys = ON"));
    exec(QStringLiteral("PRAGMA busy_timeout = 5000"));
}

void Database::close()
{
    if (!QSqlDatabase::contains(m_connection))
        return;
    {
        QSqlDatabase db = QSqlDatabase::database(m_connection, false);
        if (db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(m_connection);
    m_path.clear();
    m_depth = 0;
}

bool Database::isOpen() const
{
    return QSqlDatabase::contains(m_connection) && QSqlDatabase::database(m_connection, false).isOpen();
}

QSqlQuery Database::exec(const QString &sql, const QVariantList &binds)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.setForwardOnly(true);
    if (!query.prepare(sql))
        throw Error(describe(query.lastError()));
    for (int i = 0; i < binds.size(); ++i) {
        const QVariant &v = binds.at(i);
        // A null QString is still text: bind it as ''. NULL is bound by passing an invalid QVariant().
        if (v.type() == QVariant::String && v.isNull())
            query.bindValue(i, QStringLiteral(""));
        else
            query.bindValue(i, v);
    }
    if (!query.exec()) {
        const QString why = describe(query.lastError());
        qWarning().noquote() << "SQL failed:" << why << "\n" << sql;
        throw Error(why);
    }
    return query;
}

QVariant Database::scalar(const QString &sql, const QVariantList &binds)
{
    QSqlQuery query = exec(sql, binds);
    if (query.next())
        return query.value(0);
    return QVariant();
}

qint64 Database::scalarInt(const QString &sql, const QVariantList &binds)
{
    return scalar(sql, binds).toLongLong();
}

qint64 Database::insert(const QString &sql, const QVariantList &binds)
{
    QSqlQuery query = exec(sql, binds);
    return query.lastInsertId().toLongLong();
}

void Database::execScript(const QString &script)
{
    // Statements are separated by lines that hold only ";". Trigger bodies contain semicolons of their own, so
    // a plain split on ";" would cut them apart.
    const QStringList statements =
        script.split(QRegularExpression(QStringLiteral("\\n\\s*;\\s*\\n")), QString::SkipEmptyParts);
    for (const QString &statement : statements) {
        const QString trimmed = statement.trimmed();
        if (trimmed.isEmpty() || trimmed == QLatin1String(";"))
            continue;
        exec(trimmed);
    }
}

void Database::begin()
{
    if (m_depth == 0)
        exec(QStringLiteral("BEGIN IMMEDIATE"));
    else
        exec(QStringLiteral("SAVEPOINT sp%1").arg(m_depth));
    ++m_depth;
}

void Database::commit()
{
    Q_ASSERT(m_depth > 0);
    --m_depth;
    try {
        if (m_depth == 0)
            exec(QStringLiteral("COMMIT"));
        else
            exec(QStringLiteral("RELEASE sp%1").arg(m_depth));
    } catch (...) {
        ++m_depth;
        throw;
    }
}

void Database::rollback()
{
    Q_ASSERT(m_depth > 0);
    --m_depth;
    if (m_depth == 0) {
        exec(QStringLiteral("ROLLBACK"));
    } else {
        exec(QStringLiteral("ROLLBACK TO sp%1").arg(m_depth));
        exec(QStringLiteral("RELEASE sp%1").arg(m_depth));
    }
}

Transaction::Transaction(Database &db)
    : m_db(db)
{
    m_db.begin();
}

Transaction::~Transaction()
{
    if (!m_done) {
        try {
            m_db.rollback();
        } catch (const std::exception &e) {
            qWarning() << "Rollback failed:" << e.what();
        }
    }
}

void Transaction::commit()
{
    m_db.commit();
    m_done = true;
}

} // namespace sm

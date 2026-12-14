#ifndef SM_DATABASE_H
#define SM_DATABASE_H

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>
#include <QVariant>
#include <QVariantList>

namespace sm {

// One connection to the SQLite file (section 16, Layers). Every statement goes through exec(), which throws Error
// when SQLite refuses it, so a failed rule undoes the whole transaction around it.
class Database
{
public:
    Database();
    ~Database();

    // Opens (or creates) the file and turns on foreign keys and write-ahead logging. Throws Error.
    void open(const QString &path);
    // A private database in memory, for tests.
    void openInMemory();
    void close();
    bool isOpen() const;
    QString path() const { return m_path; }

    // Runs a statement with ? placeholders bound in order. A null QString is bound as empty text; pass an invalid
    // QVariant() to bind NULL. Throws Error.
    QSqlQuery exec(const QString &sql, const QVariantList &binds = QVariantList());
    // The first column of the first row, or an invalid QVariant if there is no row.
    QVariant scalar(const QString &sql, const QVariantList &binds = QVariantList());
    qint64 scalarInt(const QString &sql, const QVariantList &binds = QVariantList());
    // Runs an INSERT and returns the new row's id.
    qint64 insert(const QString &sql, const QVariantList &binds = QVariantList());
    // Runs several statements separated by semicolons, without bindings (for migrations).
    void execScript(const QString &script);

    // Transactions nest: the outermost is BEGIN IMMEDIATE, inner ones are savepoints. Use Transaction.
    void begin();
    void commit();
    void rollback();
    int transactionDepth() const { return m_depth; }

private:
    void configure();

    QString m_connection;
    QString m_path;
    int m_depth = 0;

    Q_DISABLE_COPY(Database)
};

// Begins a transaction and rolls it back when it goes out of scope, unless commit() was called. Every change of
// more than one step is done inside one (NFR-4).
class Transaction
{
public:
    explicit Transaction(Database &db);
    ~Transaction();
    void commit();

private:
    Database &m_db;
    bool m_done = false;

    Q_DISABLE_COPY(Transaction)
};

} // namespace sm

#endif

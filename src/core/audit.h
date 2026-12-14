#ifndef SM_AUDIT_H
#define SM_AUDIT_H

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include "listorder.h"

namespace sm {

class Clock;
class Database;

// The audit log (FR-A9). Each entry has an action code, shown through the text file as "auditActions.<code>",
// and details written in plain words. It never holds passwords, PINs, keys or codes, nor customers' personal
// details. The table refuses changes and deletes.
class AuditLog
{
public:
    struct Entry
    {
        qint64 id = 0;
        QDateTime at;
        QString username;
        QString action;
        QString details;
    };

    struct Filter
    {
        QDate from;           // invalid: no limit
        QDate to;
        QString action;       // empty: all
        QString username;     // empty: all
        QString words;        // found anywhere in the details
        int limit = 2000;     // newest first
        ListOrder order;      // keys: when, user, action, details (NFR-12)
    };

    AuditLog(Database &db, const Clock &clock);

    // Who is signed in; entries name them. Cleared at sign-out.
    void setUser(qint64 id, const QString &username);
    void clearUser();

    void record(const QString &action, const QString &details = QString());

    QList<Entry> entries(const Filter &filter) const;
    // The action codes that appear in the log, for the filter.
    QStringList actions() const;
    // The newest entry's time, or an invalid time for an empty log.
    QDateTime lastEntryTime() const;

    // The text for an action code.
    static QString actionName(const QString &action);

private:
    Database &m_db;
    const Clock &m_clock;
    qint64 m_userId = 0;
    QString m_username;
};

} // namespace sm

#endif

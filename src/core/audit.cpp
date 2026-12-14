#include "audit.h"

#include "clock.h"
#include "db/database.h"
#include "texts.h"

#include <QSqlQuery>

namespace sm {

AuditLog::AuditLog(Database &db, const Clock &clock)
    : m_db(db)
    , m_clock(clock)
{
}

void AuditLog::setUser(qint64 id, const QString &username)
{
    m_userId = id;
    m_username = username;
}

void AuditLog::clearUser()
{
    m_userId = 0;
    m_username.clear();
}

void AuditLog::record(const QString &action, const QString &details)
{
    m_db.exec(QStringLiteral("INSERT INTO audit_log (at, user_id, username, action, details) VALUES (?, ?, ?, ?, ?)"),
              {toStoredTime(m_clock.nowUtc()), m_userId > 0 ? QVariant(m_userId) : QVariant(), m_username, action,
               details});
}

QList<AuditLog::Entry> AuditLog::entries(const Filter &filter) const
{
    QString sql = QStringLiteral("SELECT id, at, username, action, details FROM audit_log WHERE 1 = 1");
    QVariantList binds;
    if (filter.from.isValid()) {
        sql += QStringLiteral(" AND at >= ?");
        binds << toStoredTime(QDateTime(filter.from, QTime(0, 0), Qt::LocalTime));
    }
    if (filter.to.isValid()) {
        sql += QStringLiteral(" AND at < ?");
        binds << toStoredTime(QDateTime(filter.to.addDays(1), QTime(0, 0), Qt::LocalTime));
    }
    if (!filter.action.isEmpty()) {
        sql += QStringLiteral(" AND action = ?");
        binds << filter.action;
    }
    if (!filter.username.isEmpty()) {
        sql += QStringLiteral(" AND username = ? COLLATE NOCASE");
        binds << filter.username;
    }
    if (!filter.words.trimmed().isEmpty()) {
        sql += QStringLiteral(" AND instr(lower(details), lower(?)) > 0");
        binds << filter.words.trimmed();
    }
    static const OrderColumns columns = {{QStringLiteral("when"), QStringLiteral("at")},
                                         {QStringLiteral("user"), QStringLiteral("username")},
                                         {QStringLiteral("action"), QStringLiteral("action")},
                                         {QStringLiteral("details"), QStringLiteral("details")}};
    sql += orderBy(filter.order, columns, QStringLiteral("id DESC")) +
           QStringLiteral(" LIMIT %1").arg(filter.limit > 0 ? filter.limit : -1);

    QList<Entry> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next()) {
        Entry e;
        e.id = q.value(0).toLongLong();
        e.at = fromStoredTime(q.value(1).toString());
        e.username = q.value(2).toString();
        e.action = q.value(3).toString();
        e.details = q.value(4).toString();
        list.append(e);
    }
    return list;
}

QStringList AuditLog::actions() const
{
    QStringList list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT DISTINCT action FROM audit_log ORDER BY action"));
    while (q.next())
        list.append(q.value(0).toString());
    return list;
}

QDateTime AuditLog::lastEntryTime() const
{
    const QVariant v = m_db.scalar(QStringLiteral("SELECT max(at) FROM audit_log"));
    if (!v.isValid() || v.isNull())
        return QDateTime();
    return fromStoredTime(v.toString());
}

QString AuditLog::actionName(const QString &action)
{
    const QString key = QStringLiteral(SM_TEXT_PREFIX("auditActions.")) + action;
    return Texts::contains(key) ? T(key) : action;
}

} // namespace sm

#include "clock.h"

namespace sm {

QDateTime Clock::nowUtc() const
{
    return QDateTime::currentDateTimeUtc();
}

FixedClock::FixedClock(const QDateTime &nowUtc)
    : m_now(nowUtc.toUTC())
{
}

void FixedClock::set(const QDateTime &nowUtc)
{
    m_now = nowUtc.toUTC();
}

void FixedClock::setLocal(const QDate &date, const QTime &time)
{
    m_now = QDateTime(date, time, Qt::LocalTime).toUTC();
}

QString toStoredTime(const QDateTime &utc)
{
    return utc.toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ"));
}

QDateTime fromStoredTime(const QString &text)
{
    QDateTime t = QDateTime::fromString(text, QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ"));
    if (!t.isValid())
        t = QDateTime::fromString(text, Qt::ISODate);
    t.setTimeSpec(Qt::UTC);
    return t;
}

QString toStoredDate(const QDate &date)
{
    return date.toString(QStringLiteral("yyyy-MM-dd"));
}

QDate fromStoredDate(const QString &text)
{
    return QDate::fromString(text, QStringLiteral("yyyy-MM-dd"));
}

} // namespace sm

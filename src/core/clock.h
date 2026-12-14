#ifndef SM_CLOCK_H
#define SM_CLOCK_H

#include <QDate>
#include <QDateTime>

namespace sm {

// The time, from one place, so tests and the demo data can set it.
class Clock
{
public:
    virtual ~Clock() {}
    virtual QDateTime nowUtc() const;
    // The local calendar date: business dates are local (section 16).
    QDate today() const { return nowUtc().toLocalTime().date(); }
};

// A clock that shows a time it is given, and moves only when told to.
class FixedClock : public Clock
{
public:
    explicit FixedClock(const QDateTime &nowUtc);
    QDateTime nowUtc() const override { return m_now; }
    void set(const QDateTime &nowUtc);
    // Moves to the given local date, at the given local time of day.
    void setLocal(const QDate &date, const QTime &time = QTime(12, 0));
    void advanceSeconds(qint64 seconds) { m_now = m_now.addSecs(seconds); }
    void advanceDays(int days) { m_now = m_now.addDays(days); }

private:
    QDateTime m_now;
};

// "2026-12-06T09:15:02.123Z": how times are stored.
QString toStoredTime(const QDateTime &utc);
QDateTime fromStoredTime(const QString &text);
// "2026-12-06": how dates are stored.
QString toStoredDate(const QDate &date);
QDate fromStoredDate(const QString &text);

} // namespace sm

#endif

#include "settings.h"

#include "db/database.h"

namespace sm {

SettingsService::SettingsService(Database &db)
    : m_db(db)
{
}

QString SettingsService::value(const char *key, const QString &fallback) const
{
    const QVariant v =
        m_db.scalar(QStringLiteral("SELECT value FROM settings WHERE key = ?"), {QString::fromLatin1(key)});
    return v.isValid() ? v.toString() : fallback;
}

qint64 SettingsService::intValue(const char *key, qint64 fallback) const
{
    bool ok = false;
    const qint64 v = value(key).toLongLong(&ok);
    return ok ? v : fallback;
}

bool SettingsService::boolValue(const char *key, bool fallback) const
{
    const QString v = value(key);
    if (v.isEmpty())
        return fallback;
    return v == QLatin1String("1");
}

bool SettingsService::contains(const char *key) const
{
    return m_db.scalar(QStringLiteral("SELECT 1 FROM settings WHERE key = ?"), {QString::fromLatin1(key)}).isValid();
}

void SettingsService::setValue(const char *key, const QString &value)
{
    m_db.exec(QStringLiteral("INSERT INTO settings (key, value) VALUES (?, ?) "
                             "ON CONFLICT (key) DO UPDATE SET value = excluded.value"),
              {QString::fromLatin1(key), value});
}

void SettingsService::setInt(const char *key, qint64 value)
{
    setValue(key, QString::number(value));
}

void SettingsService::setBool(const char *key, bool value)
{
    setValue(key, value ? QStringLiteral("1") : QStringLiteral("0"));
}

void SettingsService::remove(const char *key)
{
    m_db.exec(QStringLiteral("DELETE FROM settings WHERE key = ?"), {QString::fromLatin1(key)});
}

int SettingsService::idleLockMinutes() const
{
    return int(qBound<qint64>(1, intValue(setting::kIdleLockMinutes, 10), 60));
}

} // namespace sm

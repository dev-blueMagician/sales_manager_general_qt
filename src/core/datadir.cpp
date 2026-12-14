#include "datadir.h"

#include <QDir>
#include <QStandardPaths>

namespace sm {

QString dataDirectory()
{
    const QString fromEnvironment = QString::fromLocal8Bit(qgetenv("SALES_MANAGER_DATA_DIR")).trimmed();
    if (!fromEnvironment.isEmpty())
        return QDir::cleanPath(QDir::fromNativeSeparators(fromEnvironment));
    QString appData = QString::fromLocal8Bit(qgetenv("APPDATA")).trimmed();
    if (appData.isEmpty())
        appData = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return QDir::cleanPath(QDir::fromNativeSeparators(appData) + QStringLiteral("/SalesManager"));
}

QString databasePath(const QString &dataDir)
{
    return QDir(dataDir).filePath(QStringLiteral("sales.db"));
}

QString licencePath(const QString &dataDir)
{
    return QDir(dataDir).filePath(QStringLiteral("licence.key"));
}

QString backupDirectory(const QString &dataDir)
{
    return QDir(dataDir).filePath(QStringLiteral("backups"));
}

QString stagedRestorePath(const QString &dataDir)
{
    return QDir(dataDir).filePath(QStringLiteral("restore-pending.db"));
}

QString stagedRestoreNotePath(const QString &dataDir)
{
    return QDir(dataDir).filePath(QStringLiteral("restore-pending.txt"));
}

QString lockPath(const QString &dataDir)
{
    return QDir(dataDir).filePath(QStringLiteral("sales.lock"));
}

QString logPath(const QString &dataDir)
{
    return QDir(dataDir).filePath(QStringLiteral("sales.log"));
}

QString windowStatePath(const QString &dataDir)
{
    return QDir(dataDir).filePath(QStringLiteral("windows.ini"));
}

} // namespace sm

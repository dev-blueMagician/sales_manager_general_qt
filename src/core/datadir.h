#ifndef SM_DATADIR_H
#define SM_DATADIR_H

#include <QString>

namespace sm {

// The data folder (section 16, Files on disk): SALES_MANAGER_DATA_DIR if it is set, otherwise
// %APPDATA%\SalesManager. The folder isn't created here.
QString dataDirectory();

// The files in it.
QString databasePath(const QString &dataDir);
QString licencePath(const QString &dataDir);
QString backupDirectory(const QString &dataDir);
// A checked backup waiting to be put in place at the next start (FR-B3), and a note of where it came from.
QString stagedRestorePath(const QString &dataDir);
QString stagedRestoreNotePath(const QString &dataDir);
QString lockPath(const QString &dataDir);
QString logPath(const QString &dataDir);
QString windowStatePath(const QString &dataDir);

} // namespace sm

#endif

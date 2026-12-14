#ifndef SM_APPLICATION_H
#define SM_APPLICATION_H

#include <QString>

namespace sm {

class Database;

// SalesManager.exe from start to finish (section 16, Key flows): the single-copy lock, the database and its
// migrations, the licence, first run, sign in and the main window, again after each sign-out, and from the start
// after a restore.
int runApplication(int &argc, char **argv);

// Opens the data file and brings it up to date, copying older data to the backups folder first (FR-B4). Throws
// Error.
void openDatabase(Database &db, const QString &dataDir);

// Writes qDebug(), qWarning() and the rest to sales.log in the data folder, keeping one older file.
void installLog(const QString &dataDir);

} // namespace sm

#endif

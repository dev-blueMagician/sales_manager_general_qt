#ifndef SM_BACKUP_H
#define SM_BACKUP_H

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class Database;
class SettingsService;

// A file in the backup folder.
struct BackupFile
{
    enum Kind { Daily, BeforeRestore, BeforeUpgrade, Other };

    QString path;
    QString name;
    Kind kind = Other;
    QDateTime modified; // local time
    qint64 size = 0;    // bytes
};

// What a backup holds, and whether it may be restored (FR-B3).
struct BackupContents
{
    bool ok = false;
    QStringList problems; // why it can't be restored
    int schemaVersion = 0;
    QString shopName;
    QDateTime lastChange; // the newest audit entry, UTC; invalid if none
    qint64 products = 0;
    qint64 sales = 0;
    qint64 customers = 0;
    qint64 purchases = 0;
};

// What happened to a staged restore at start.
struct RestoreOutcome
{
    enum Result { Nothing, Restored, Refused };

    Result result = Nothing;
    QString keptAs;       // the data as it was, in the backup folder
    QString shopName;     // the restored shop
    QString source;       // the backup chosen, and who chose it
    QString stagedBy;
    QStringList problems; // why it was refused
};

// The backup state for the admin's dashboard (FR-B1, FR-B2).
struct BackupStatus
{
    QDate lastDaily;      // the newest daily backup; invalid if none
    QString failure;      // why the last daily backup failed, or empty
    QDateTime lastCopy;   // the last copy to a folder, UTC; invalid if never
    bool copyDue = false; // the last copy (or the first use, if none) is more than kCopyReminderDays old
};

// Backups and restore (section 14). Every copy is made with SQLite's VACUUM INTO, so it is consistent while the app is
// in use, and is written under a temporary name first, so an interrupted copy never looks like a backup.
class BackupService
{
public:
    static const int kDailyKept = 30;
    static const int kCopyReminderDays = 7;

    BackupService(Database &db, const Clock &clock, const QString &dataDir, SettingsService &settings,
                  AuditLog &audit, AccountService &accounts);

    QString folder() const;
    // The files in the backup folder, newest first.
    QList<BackupFile> backups() const;

    // FR-B1: makes today's backup unless it is there, then keeps the last kDailyKept. Never throws: a failure is
    // logged and kept for the dashboard, and the next call tries again. True if a backup was made.
    bool makeDailyBackup();
    BackupStatus status() const;

    // FR-B2: a copy into the folder, named after the date and time; returns its path. Admins only. Throws Error.
    QString backupTo(const QString &folder);

    // FR-B3: the backup is checked again, after the signed-in admin's password (a wrong one counts as a failed
    // try), and copied into the data folder for the next start. Throws Error.
    void stageRestore(const QString &path, const QString &password);
    bool hasStagedRestore() const;
    void cancelStagedRestore();

    // Checks a backup thoroughly on a copy, bringing it up to date first, and says what it holds. Never throws.
    static BackupContents check(const QString &path);
    // At start, before the database is opened: puts a staged backup in place if it passes the checks again, keeping
    // the data as it was as backups\sales-before-restore-<date-time>.db. A refused one is removed.
    static RestoreOutcome applyStagedRestore(const QString &dataDir, const QDateTime &nowLocal);
    // FR-B4: before older data is brought up to date, backups\sales-before-upgrade-<date>-schema<N>.db. Throws Error.
    static QString makeUpgradeBackup(Database &db, const QString &dataDir, const QDate &today);

    // Writes a consistent copy of the open database to the path, replacing a file there. Throws Error.
    static void copyDatabase(Database &db, const QString &path);

private:
    void removeOldDailyBackups();

    Database &m_db;
    const Clock &m_clock;
    const QString m_dataDir;
    SettingsService &m_settings;
    AuditLog &m_audit;
    AccountService &m_accounts;
    QDate m_lastDaily;
    QString m_failure;
};

} // namespace sm

#endif

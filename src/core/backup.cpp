#include "backup.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "datachecks.h"
#include "datadir.h"
#include "db/database.h"
#include "db/migrations.h"
#include "error.h"
#include "settings.h"
#include "texts.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtDebug>

#include <algorithm>

namespace sm {

namespace {

const QRegularExpression &dailyPattern()
{
    static const QRegularExpression re(QStringLiteral("^sales-\\d{4}-\\d{2}-\\d{2}\\.db$"));
    return re;
}

QString dailyName(const QDate &date)
{
    return QStringLiteral("sales-%1.db").arg(date.toString(QStringLiteral("yyyy-MM-dd")));
}

QString partPath(const QString &path)
{
    return path + QStringLiteral(".part");
}

// Removes a database file with its write-ahead log and shared memory, if any. False if one stays.
bool removeDatabaseFiles(const QString &path)
{
    bool ok = true;
    for (const QString &suffix : {QString(), QStringLiteral("-wal"), QStringLiteral("-shm")}) {
        if (QFile::exists(path + suffix) && !QFile::remove(path + suffix))
            ok = false;
    }
    return ok;
}

// Copies a file to a new place by way of a temporary name. False if it couldn't.
bool copyFile(const QString &from, const QString &to)
{
    const QString part = partPath(to);
    QFile::remove(part);
    if (!QFile::copy(from, part))
        return false;
    // A copy of a read-only file (from a CD, say) is read-only too.
    QFile::setPermissions(part, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser);
    if (QFile::exists(to) && !QFile::remove(to)) {
        QFile::remove(part);
        return false;
    }
    if (!QFile::rename(part, to)) {
        QFile::remove(part);
        return false;
    }
    return true;
}

} // namespace

const int BackupService::kDailyKept;
const int BackupService::kCopyReminderDays;

BackupService::BackupService(Database &db, const Clock &clock, const QString &dataDir, SettingsService &settings,
                             AuditLog &audit, AccountService &accounts)
    : m_db(db)
    , m_clock(clock)
    , m_dataDir(dataDir)
    , m_settings(settings)
    , m_audit(audit)
    , m_accounts(accounts)
{
}

QString BackupService::folder() const
{
    return backupDirectory(m_dataDir);
}

QList<BackupFile> BackupService::backups() const
{
    QList<BackupFile> list;
    const QFileInfoList files =
        QDir(folder()).entryInfoList(QStringList() << QStringLiteral("*.db"), QDir::Files, QDir::Name);
    for (const QFileInfo &info : files) {
        BackupFile f;
        f.path = info.absoluteFilePath();
        f.name = info.fileName();
        if (dailyPattern().match(f.name).hasMatch())
            f.kind = BackupFile::Daily;
        else if (f.name.startsWith(QLatin1String("sales-before-restore-")))
            f.kind = BackupFile::BeforeRestore;
        else if (f.name.startsWith(QLatin1String("sales-before-upgrade-")))
            f.kind = BackupFile::BeforeUpgrade;
        f.modified = info.lastModified();
        f.size = info.size();
        list << f;
    }
    std::stable_sort(list.begin(), list.end(), [](const BackupFile &a, const BackupFile &b) {
        return a.modified != b.modified ? a.modified > b.modified : a.name > b.name;
    });
    return list;
}

void BackupService::copyDatabase(Database &db, const QString &path)
{
    if (db.transactionDepth() > 0)
        throw Error(T("backup.busy"));
    const QString part = partPath(path);
    QFile::remove(part);
    try {
        db.exec(QStringLiteral("VACUUM INTO ?"), {QDir::toNativeSeparators(part)});
    } catch (const Error &e) {
        QFile::remove(part);
        throw Error(T("backup.cantWrite").arg(QDir::toNativeSeparators(path), e.message()));
    }
    if ((QFile::exists(path) && !QFile::remove(path)) || !QFile::rename(part, path)) {
        QFile::remove(part);
        throw Error(T("backup.cantWrite").arg(QDir::toNativeSeparators(path), T("backup.cantReplace")));
    }
}

bool BackupService::makeDailyBackup()
{
    const QDate today = m_clock.today();
    if (m_lastDaily == today)
        return false;
    const QString path = QDir(folder()).filePath(dailyName(today));
    if (QFile::exists(path)) {
        m_lastDaily = today;
        m_failure.clear();
        return false;
    }
    // Inside a change (a dialog waiting on a question, say), the next check makes it.
    if (m_db.transactionDepth() > 0)
        return false;
    try {
        if (!QDir().mkpath(folder()))
            throw Error(T("backup.cantMakeFolder").arg(QDir::toNativeSeparators(folder())));
        copyDatabase(m_db, path);
    } catch (const Error &e) {
        m_failure = e.message();
        qWarning() << "The daily backup failed:" << e.message();
        return false;
    }
    m_lastDaily = today;
    m_failure.clear();
    qInfo() << "Daily backup made:" << path;
    removeOldDailyBackups();
    return true;
}

void BackupService::removeOldDailyBackups()
{
    QStringList daily;
    for (const QString &name : QDir(folder()).entryList(QStringList() << QStringLiteral("sales-*.db"), QDir::Files)) {
        if (dailyPattern().match(name).hasMatch())
            daily << name;
    }
    std::sort(daily.begin(), daily.end(), std::greater<QString>());
    for (int i = kDailyKept; i < daily.size(); ++i) {
        if (!QFile::remove(QDir(folder()).filePath(daily.at(i))))
            qWarning() << "Couldn't remove the old backup" << daily.at(i);
    }
}

BackupStatus BackupService::status() const
{
    BackupStatus s;
    for (const BackupFile &f : backups()) {
        if (f.kind != BackupFile::Daily)
            continue;
        const QDate date = QDate::fromString(f.name.mid(6, 10), QStringLiteral("yyyy-MM-dd"));
        if (date.isValid() && (!s.lastDaily.isValid() || date > s.lastDaily))
            s.lastDaily = date;
    }
    s.failure = m_failure;
    s.lastCopy = fromStoredTime(m_settings.value(setting::kLastBackupCopy));
    QDateTime since = s.lastCopy;
    if (!since.isValid())
        since = fromStoredTime(
            m_db.scalar(QStringLiteral("SELECT at FROM audit_log ORDER BY id LIMIT 1")).toString());
    s.copyDue = since.isValid() && since.addDays(kCopyReminderDays) < m_clock.nowUtc();
    return s;
}

QString BackupService::backupTo(const QString &folderPath)
{
    m_accounts.requireAdmin();
    if (folderPath.trimmed().isEmpty() || !QFileInfo(folderPath).isDir())
        throw Error(T("backup.noFolder"));
    const QDateTime now = m_clock.nowUtc();
    const QString path = QDir(folderPath).filePath(
        QStringLiteral("sales-copy-%1.db").arg(now.toLocalTime().toString(QStringLiteral("yyyy-MM-dd-HHmmss"))));
    copyDatabase(m_db, path);
    m_settings.setValue(setting::kLastBackupCopy, toStoredTime(now));
    m_audit.record(QStringLiteral("backupCopied"), QDir::toNativeSeparators(path));
    return path;
}

void BackupService::stageRestore(const QString &path, const QString &password)
{
    m_accounts.requireAdmin();
    if (!m_accounts.checkPassword(password))
        throw Error(T("backup.wrongPassword"), QStringLiteral("password"));
    const BackupContents contents = check(path);
    if (!contents.ok)
        throw Error(contents.problems.first());
    if (!copyFile(path, stagedRestorePath(m_dataDir)))
        throw Error(T("backup.cantStage").arg(QDir::toNativeSeparators(m_dataDir)));
    QFile note(stagedRestoreNotePath(m_dataDir));
    if (note.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        note.write(QDir::toNativeSeparators(path).toUtf8() + '\n');
        note.write(m_accounts.currentUser().username.toUtf8() + '\n');
    }
    m_audit.record(QStringLiteral("restoreStaged"),
                   T("auditDetails.restoreStaged").arg(QDir::toNativeSeparators(path), contents.shopName));
}

bool BackupService::hasStagedRestore() const
{
    return QFile::exists(stagedRestorePath(m_dataDir));
}

void BackupService::cancelStagedRestore()
{
    QFile::remove(stagedRestorePath(m_dataDir));
    QFile::remove(stagedRestoreNotePath(m_dataDir));
}

BackupContents BackupService::check(const QString &path)
{
    BackupContents c;
    QTemporaryDir dir;
    const QString copy = dir.filePath(QStringLiteral("check.db"));
    if (!QFileInfo(path).isFile()) {
        c.problems << T("backup.noFile").arg(QDir::toNativeSeparators(path));
        return c;
    }
    if (!dir.isValid() || !copyFile(path, copy)) {
        c.problems << T("backup.cantRead").arg(QDir::toNativeSeparators(path));
        return c;
    }
    {
        Database db;
        try {
            db.open(copy);
            if (!isSalesManagerDatabase(db) || schemaVersion(db) == 0)
                c.problems << T("backup.notOurs");
            else
                c.schemaVersion = schemaVersion(db);
        } catch (const Error &) {
            c.problems << T("backup.notOurs");
        }
        if (!c.problems.isEmpty())
            return c;
        if (c.schemaVersion > latestSchemaVersion()) {
            c.problems << T("db.tooNew");
            return c;
        }
        try {
            QSqlQuery q = db.exec(QStringLiteral("PRAGMA integrity_check"));
            if (!q.next() || q.value(0).toString() != QLatin1String("ok")) {
                c.problems << T("backup.damaged");
                return c;
            }
            migrate(db);
            QSqlQuery keys = db.exec(QStringLiteral("PRAGMA foreign_key_check"));
            if (keys.next())
                c.problems << T("backup.brokenLinks");
            c.problems << ledgerProblems(db);
            if (db.scalarInt(QStringLiteral("SELECT count(*) FROM users WHERE role = 'admin' AND active = 1")) == 0)
                c.problems << T("backup.noAdmin");
            c.shopName = db.scalar(QStringLiteral("SELECT value FROM settings WHERE key = ?"),
                                   {QString::fromLatin1(setting::kShopName)}).toString();
            c.lastChange = fromStoredTime(db.scalar(QStringLiteral("SELECT max(at) FROM audit_log")).toString());
            c.products = db.scalarInt(QStringLiteral("SELECT count(*) FROM products"));
            c.sales = db.scalarInt(QStringLiteral("SELECT count(*) FROM sales"));
            c.customers = db.scalarInt(QStringLiteral("SELECT count(*) FROM customers"));
            c.purchases = db.scalarInt(QStringLiteral("SELECT count(*) FROM purchases"));
        } catch (const Error &e) {
            c.problems << T("backup.checkFailed").arg(e.message());
        }
    }
    c.ok = c.problems.isEmpty();
    return c;
}

RestoreOutcome BackupService::applyStagedRestore(const QString &dataDir, const QDateTime &nowLocal)
{
    RestoreOutcome outcome;
    const QString staged = stagedRestorePath(dataDir);
    if (!QFile::exists(staged))
        return outcome;
    QFile note(stagedRestoreNotePath(dataDir));
    if (note.open(QIODevice::ReadOnly | QIODevice::Text)) {
        outcome.source = QString::fromUtf8(note.readLine()).trimmed();
        outcome.stagedBy = QString::fromUtf8(note.readLine()).trimmed();
        note.close();
    }
    QFile::remove(stagedRestoreNotePath(dataDir));
    const BackupContents contents = check(staged);
    if (!contents.ok) {
        outcome.result = RestoreOutcome::Refused;
        outcome.problems = contents.problems;
        QFile::remove(staged);
        return outcome;
    }
    const QString live = databasePath(dataDir);
    if (QFile::exists(live)) {
        const QString backups = backupDirectory(dataDir);
        const QString kept = QDir(backups).filePath(QStringLiteral("sales-before-restore-%1.db")
                                                        .arg(nowLocal.toString(QStringLiteral("yyyy-MM-dd-HHmmss"))));
        bool keptOk = QDir().mkpath(backups);
        if (keptOk) {
            try {
                Database db;
                db.open(live);
                copyDatabase(db, kept);
            } catch (const Error &e) {
                // Data that can't be opened is kept as it is.
                qWarning() << "Copying the data before the restore:" << e.message();
                keptOk = copyFile(live, kept);
            }
        }
        if (!keptOk) {
            outcome.result = RestoreOutcome::Refused;
            outcome.problems << T("backup.cantKeep").arg(QDir::toNativeSeparators(backups));
            return outcome;
        }
        outcome.keptAs = kept;
        if (!removeDatabaseFiles(live)) {
            outcome.result = RestoreOutcome::Refused;
            outcome.problems << T("backup.cantReplaceData");
            return outcome;
        }
    }
    if (!QFile::rename(staged, live) && !copyFile(staged, live)) {
        outcome.result = RestoreOutcome::Refused;
        outcome.problems << T("backup.cantReplaceData");
        return outcome;
    }
    QFile::remove(staged);
    outcome.result = RestoreOutcome::Restored;
    outcome.shopName = contents.shopName;
    return outcome;
}

QString BackupService::makeUpgradeBackup(Database &db, const QString &dataDir, const QDate &today)
{
    const QString backups = backupDirectory(dataDir);
    if (!QDir().mkpath(backups))
        throw Error(T("backup.cantMakeFolder").arg(QDir::toNativeSeparators(backups)));
    const QString path = QDir(backups).filePath(QStringLiteral("sales-before-upgrade-%1-schema%2.db")
                                                    .arg(today.toString(QStringLiteral("yyyy-MM-dd")))
                                                    .arg(schemaVersion(db)));
    if (!QFile::exists(path))
        copyDatabase(db, path);
    return path;
}

} // namespace sm

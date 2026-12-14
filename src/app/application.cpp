#include "application.h"

#include "backup.h"
#include "clock.h"
#include "datadir.h"
#include "db/database.h"
#include "db/migrations.h"
#include "error.h"
#include "inputhelper.h"
#include "mainwindow.h"
#include "services.h"
#include "startupdialogs.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QMutex>
#include <QMutexLocker>
#include <QTextStream>

namespace sm {

namespace {

QString g_logPath;
QMutex g_logMutex;

void writeLog(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    QMutexLocker lock(&g_logMutex);
    if (g_logPath.isEmpty())
        return;
    QFileInfo info(g_logPath);
    if (info.exists() && info.size() > 1024 * 1024) {
        QFile::remove(g_logPath + QStringLiteral(".1"));
        QFile::rename(g_logPath, g_logPath + QStringLiteral(".1"));
    }
    QFile file(g_logPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        return;
    const char *kind = "debug";
    switch (type) {
    case QtInfoMsg:
        kind = "info";
        break;
    case QtWarningMsg:
        kind = "warning";
        break;
    case QtCriticalMsg:
        kind = "critical";
        break;
    case QtFatalMsg:
        kind = "fatal";
        break;
    default:
        break;
    }
    QTextStream out(&file);
    out.setCodec("UTF-8");
    out << QDateTime::currentDateTime().toString(Qt::ISODate) << ' ' << kind << ": " << message << '\n';
}

} // namespace

void installLog(const QString &dataDir)
{
    {
        QMutexLocker lock(&g_logMutex);
        g_logPath = logPath(dataDir);
    }
    qInstallMessageHandler(writeLog);
}

void openDatabase(Database &db, const QString &dataDir)
{
    db.open(databasePath(dataDir));
    // Older data is copied before it is brought up to date (FR-B4).
    if (isSalesManagerDatabase(db)) {
        const int version = schemaVersion(db);
        if (version > 0 && version < latestSchemaVersion()) {
            try {
                BackupService::makeUpgradeBackup(db, dataDir, QDate::currentDate());
            } catch (const Error &e) {
                throw Error(T("startup.upgradeBackupFailed").arg(e.message()));
            }
        }
    }
    migrate(db);
}

int runApplication(int &argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Sales Manager"));
    QApplication::setApplicationVersion(QStringLiteral(SM_VERSION));
    Texts::load();
    ui::loadTheme();
    ui::InputHelper helper;
    app.installEventFilter(&helper);

    const QString dataDir = dataDirectory();
    if (!QDir().mkpath(dataDir)) {
        ui::inform(nullptr, T("startup.cantMakeDataFolder").arg(QDir::toNativeSeparators(dataDir)));
        return 1;
    }
    installLog(dataDir);
    qInfo() << "Sales Manager" << SM_VERSION << "starting, data folder" << dataDir;

    QLockFile lock(lockPath(dataDir));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(200)) {
        ui::inform(nullptr, T("startup.alreadyRunning"));
        return 1;
    }

    Clock clock;
    for (;;) {
        // A backup chosen for restore is checked again and put in place before the data is opened (FR-B3).
        const RestoreOutcome restored = BackupService::applyStagedRestore(dataDir, QDateTime::currentDateTime());
        if (restored.result == RestoreOutcome::Refused) {
            qWarning() << "The staged restore was refused:" << restored.problems;
            ui::inform(nullptr, T("startup.restoreRefused").arg(restored.problems.join(QLatin1Char(' '))));
        }
        Database db;
        try {
            openDatabase(db, dataDir);
        } catch (const Error &e) {
            ui::inform(nullptr, e.message());
            return 1;
        }
        Services services(db, clock, dataDir);
        if (restored.result == RestoreOutcome::Restored) {
            qInfo() << "Backup restored; the data as it was is kept as" << restored.keptAs;
            services.audit.record(QStringLiteral("restored"),
                                  T("auditDetails.restored")
                                      .arg(restored.source, restored.stagedBy, QDir::toNativeSeparators(restored.keptAs)));
            ui::inform(nullptr, T("startup.restored").arg(restored.shopName, QDir::toNativeSeparators(restored.keptAs)));
        }

        if (!services.licence.isValid()) {
            ActivationDialog activation(services);
            if (activation.exec() != QDialog::Accepted)
                return 0;
        }
        if (!services.accounts.hasUsers()) {
            FirstRunDialog firstRun(services);
            if (firstRun.exec() != QDialog::Accepted)
                return 0;
        }

        // The day's backup, once there is something to back up (FR-B1).
        services.backups.makeDailyBackup();

        int code = 0;
        for (;;) {
            SignInDialog signIn(services);
            if (signIn.exec() != QDialog::Accepted)
                return 0;
            MainWindow window(services);
            window.show();
            code = app.exec();
            if (code != MainWindow::kSignOutExitCode)
                break;
        }
        services.accounts.signOut();
        if (code != MainWindow::kRestartExitCode)
            return code;
    }
}

} // namespace sm

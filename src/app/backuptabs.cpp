#include "backuptabs.h"

#include "clock.h"
#include "csv.h"
#include "datadir.h"
#include "db/migrations.h"
#include "demodata.h"
#include "error.h"
#include "mainwindow.h"
#include "services.h"
#include "stocktabs.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QApplication>
#include <QComboBox>
#include <QDateEdit>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace sm {

namespace ui {

namespace {
QString g_folderForTests;
QString g_fileForTests;
} // namespace

QString askBackupFolder(QWidget *parent)
{
    if (!g_folderForTests.isEmpty())
        return g_folderForTests;
    return QFileDialog::getExistingDirectory(parent, T("backupTab.chooseFolder"),
                                             QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
}

QString askBackupFile(QWidget *parent, const QString &startFolder)
{
    if (!g_fileForTests.isEmpty())
        return g_fileForTests;
    return QFileDialog::getOpenFileName(parent, T("backupTab.chooseFile"), startFolder, T("backupTab.fileFilter"));
}

void setBackupPathsForTests(const QString &folder, const QString &file)
{
    g_folderForTests = folder;
    g_fileForTests = file;
}

} // namespace ui

namespace {

QString timeText(const QDateTime &time)
{
    return time.isValid() ? time.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : T("backupTab.never");
}

QString sizeText(qint64 bytes)
{
    if (bytes >= 1024 * 1024)
        return T("backupTab.sizeMb").arg(formatAmount(mulDiv(bytes, 10, 1024 * 1024), 1));
    return T("backupTab.sizeKb").arg(formatAmount(qMax<qint64>(1, (bytes + 1023) / 1024), 0));
}

QString kindText(BackupFile::Kind kind)
{
    switch (kind) {
    case BackupFile::Daily:
        return T("backupTab.kindDaily");
    case BackupFile::BeforeRestore:
        return T("backupTab.kindBeforeRestore");
    case BackupFile::BeforeUpgrade:
        return T("backupTab.kindBeforeUpgrade");
    case BackupFile::Other:
        break;
    }
    return T("backupTab.kindOther");
}

// A boxed part of the tab: a title, a hint, then what is added.
QGroupBox *section(const QString &title, const QString &hint, QWidget *parent, QVBoxLayout **layout)
{
    auto *box = new QGroupBox(title, parent);
    *layout = new QVBoxLayout(box);
    auto *label = ui::hintLabel(hint, box);
    label->setWordWrap(true);
    (*layout)->addWidget(label);
    return box;
}

} // namespace

// --- Restore ---------------------------------------------------------------------------------------------------

RestoreDialog::RestoreDialog(Services &services, const QString &path, const BackupContents &contents, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
    , m_path(path)
{
    setObjectName(QStringLiteral("restoreDialog"));
    setWindowTitle(T("backupTab.restoreTitle"));
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(ui::titleLabel(T("backupTab.restoreTitle"), this));
    auto *file = ui::plainLabel(QDir::toNativeSeparators(path), this);
    file->setObjectName(QStringLiteral("backupFile"));
    file->setWordWrap(true);
    layout->addWidget(file);

    auto *form = new QFormLayout;
    auto addRow = [&](const QString &label, const QString &value, const char *name) {
        auto *v = ui::plainLabel(value, this);
        v->setObjectName(QString::fromLatin1(name));
        form->addRow(ui::plainLabel(label, this), v);
    };
    if (contents.schemaVersion > 0 && contents.problems.isEmpty()) {
        addRow(T("backupTab.shop"), contents.shopName, "backupShop");
        addRow(T("backupTab.lastChange"), timeText(contents.lastChange), "backupLastChange");
        addRow(T("backupTab.products"), QString::number(contents.products), "backupProducts");
        addRow(T("backupTab.sales"), QString::number(contents.sales), "backupSales");
        addRow(T("backupTab.customers"), QString::number(contents.customers), "backupCustomers");
        addRow(T("backupTab.purchases"), QString::number(contents.purchases), "backupPurchases");
        if (contents.schemaVersion < latestSchemaVersion())
            form->addRow(QString(), ui::hintLabel(T("backupTab.olderVersion"), this));
    }
    layout->addLayout(form);

    m_message = new ui::MessageLine(this);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    if (!contents.ok) {
        m_message->showError(T("backupTab.cantRestore").arg(contents.problems.join(QLatin1Char(' '))));
        m_message->setWordWrap(true);
        layout->addWidget(m_message);
        auto *close = ui::button(T("common.close"), QStringLiteral("closeDialog"), this);
        buttons->addWidget(close);
        connect(close, &QPushButton::clicked, this, &QDialog::reject);
    } else {
        auto *warning = ui::plainLabel(T("backupTab.restoreWarning"), this);
        warning->setWordWrap(true);
        ui::setStyleProperty(warning, "kind", QStringLiteral("warning"));
        layout->addWidget(warning);
        m_password = new QLineEdit(this);
        m_password->setObjectName(QStringLiteral("password"));
        m_password->setEchoMode(QLineEdit::Password);
        auto *passwordForm = new QFormLayout;
        passwordForm->addRow(ui::plainLabel(T("backupTab.yourPassword"), this), m_password);
        layout->addLayout(passwordForm);
        layout->addWidget(m_message);
        auto *cancel = ui::button(T("common.cancel"), QStringLiteral("closeDialog"), this);
        auto *restore = ui::button(T("backupTab.restoreNow"), QStringLiteral("confirmRestore"), this);
        restore->setDefault(true);
        buttons->addWidget(cancel);
        buttons->addWidget(restore);
        connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
        connect(restore, &QPushButton::clicked, this, &RestoreDialog::restore);
        connect(m_password, &QLineEdit::returnPressed, this, &RestoreDialog::restore);
        m_password->setFocus();
    }
    layout->addLayout(buttons);
    setMinimumWidth(520);
}

void RestoreDialog::restore()
{
    try {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        m_services.backups.stageRestore(m_path, m_password->text());
        QApplication::restoreOverrideCursor();
        accept();
    } catch (const Error &e) {
        QApplication::restoreOverrideCursor();
        m_password->clear();
        m_message->showError(e, this);
    }
}

// --- Backup ----------------------------------------------------------------------------------------------------

BackupTab::BackupTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    // Left: the daily backups.
    QVBoxLayout *dailyLayout = nullptr;
    QGroupBox *daily = section(T("backupTab.dailyTitle"),
                               T("backupTab.dailyHint").arg(BackupService::kDailyKept)
                                   .arg(QDir::toNativeSeparators(services.backups.folder())),
                               this, &dailyLayout);
    m_dailyState = ui::plainLabel(QString(), daily);
    m_dailyState->setObjectName(QStringLiteral("dailyState"));
    m_dailyState->setWordWrap(true);
    dailyLayout->addWidget(m_dailyState);
    m_table = new QTableWidget(daily);
    m_table->setObjectName(QStringLiteral("backups"));
    ui::setUpTable(m_table, {T("backupTab.file"), T("backupTab.kind"), T("backupTab.made"), T("backupTab.size")});
    ui::stretchColumn(m_table, 0);
    dailyLayout->addWidget(m_table, 1);
    auto *open = ui::button(T("backupTab.openFolder"), QStringLiteral("openFolder"), daily);
    dailyLayout->addWidget(open, 0, Qt::AlignLeft);

    // Right: a copy to a folder, restore, and the demo data.
    QVBoxLayout *copyLayout = nullptr;
    QGroupBox *copy = section(T("backupTab.copyTitle"), T("backupTab.copyHint").arg(BackupService::kCopyReminderDays),
                              this, &copyLayout);
    m_copyState = ui::plainLabel(QString(), copy);
    m_copyState->setObjectName(QStringLiteral("copyState"));
    copyLayout->addWidget(m_copyState);
    auto *backUp = ui::button(T("backupTab.backUpTo"), QStringLiteral("backUpTo"), copy);
    copyLayout->addWidget(backUp, 0, Qt::AlignLeft);

    QVBoxLayout *restoreLayout = nullptr;
    QGroupBox *restore = section(T("backupTab.restoreTitle"), T("backupTab.restoreHint"), this, &restoreLayout);
    m_staged = new QWidget(restore);
    auto *stagedLayout = new QHBoxLayout(m_staged);
    stagedLayout->setContentsMargins(0, 0, 0, 0);
    auto *stagedText = ui::plainLabel(T("backupTab.staged"), m_staged);
    stagedText->setWordWrap(true);
    ui::setStyleProperty(stagedText, "kind", QStringLiteral("warning"));
    auto *cancelStaged = ui::button(T("backupTab.cancelRestore"), QStringLiteral("cancelRestore"), m_staged);
    stagedLayout->addWidget(stagedText, 1);
    stagedLayout->addWidget(cancelStaged);
    restoreLayout->addWidget(m_staged);
    auto *restoreButton = ui::button(T("backupTab.restoreButton"), QStringLiteral("restoreBackup"), restore);
    restoreLayout->addWidget(restoreButton, 0, Qt::AlignLeft);

    QVBoxLayout *demoLayout = nullptr;
    QGroupBox *demo = section(T("backupTab.demoTitle"),
                              T("backupTab.demoHint").arg(QString::fromLatin1(DemoData::kClerkName),
                                                          QString::fromLatin1(DemoData::kClerkPassword)),
                              this, &demoLayout);
    m_demoState = ui::hintLabel(T("backupTab.demoNotEmpty"), demo);
    m_demoState->setObjectName(QStringLiteral("demoState"));
    m_demoState->setWordWrap(true);
    demoLayout->addWidget(m_demoState);
    m_loadDemo = ui::button(T("backupTab.loadDemo"), QStringLiteral("loadDemo"), demo);
    demoLayout->addWidget(m_loadDemo, 0, Qt::AlignLeft);

    auto *right = new QVBoxLayout;
    right->addWidget(copy);
    right->addWidget(restore);
    right->addWidget(demo);
    right->addStretch();
    auto *columns = new QHBoxLayout;
    columns->addWidget(daily, 3);
    columns->addLayout(right, 2);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(open, &QPushButton::clicked, this, &BackupTab::openFolder);
    connect(backUp, &QPushButton::clicked, this, &BackupTab::backUpTo);
    connect(restoreButton, &QPushButton::clicked, this, &BackupTab::restoreBackup);
    connect(cancelStaged, &QPushButton::clicked, this, &BackupTab::cancelRestore);
    connect(m_loadDemo, &QPushButton::clicked, this, &BackupTab::loadDemo);
    refresh();
}

void BackupTab::refresh()
{
    const BackupStatus status = m_services.backups.status();
    if (!status.failure.isEmpty()) {
        m_dailyState->setText(T("backupTab.dailyFailed").arg(status.failure));
        ui::setStyleProperty(m_dailyState, "kind", QStringLiteral("danger"));
    } else {
        m_dailyState->setText(status.lastDaily.isValid() ? T("backupTab.lastDaily").arg(toStoredDate(status.lastDaily))
                                                         : T("backupTab.noDaily"));
        ui::setStyleProperty(m_dailyState, "kind", QString());
    }
    const QList<BackupFile> files = m_services.backups.backups();
    m_table->setRowCount(files.size());
    for (int i = 0; i < files.size(); ++i) {
        const BackupFile &f = files.at(i);
        ui::setCell(m_table, i, 0, f.name);
        m_table->item(i, 0)->setData(Qt::UserRole, f.path);
        ui::setCell(m_table, i, 1, kindText(f.kind));
        ui::setCell(m_table, i, 2, timeText(f.modified));
        ui::setCell(m_table, i, 3, sizeText(f.size), true);
    }
    m_table->resizeColumnsToContents();
    m_copyState->setText(T("backupTab.lastCopy").arg(timeText(status.lastCopy)));
    ui::setStyleProperty(m_copyState, "kind", status.copyDue ? QStringLiteral("warning") : QString());
    m_staged->setVisible(m_services.backups.hasStagedRestore());
    const bool canLoad = DemoData::canLoad(m_services);
    m_loadDemo->setEnabled(canLoad);
    m_demoState->setVisible(!canLoad);
}

void BackupTab::openFolder()
{
    QDir().mkpath(m_services.backups.folder());
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_services.backups.folder()));
}

void BackupTab::backUpTo()
{
    const QString folder = ui::askBackupFolder(this);
    if (folder.isEmpty())
        return;
    try {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const QString path = m_services.backups.backupTo(folder);
        QApplication::restoreOverrideCursor();
        refresh();
        m_message->showOk(T("backupTab.copied").arg(QDir::toNativeSeparators(path)));
    } catch (const Error &e) {
        QApplication::restoreOverrideCursor();
        m_message->showError(e.message());
    }
}

void BackupTab::restoreBackup()
{
    QString start = m_services.backups.folder();
    const int row = m_table->currentRow();
    if (row >= 0 && m_table->item(row, 0))
        start = m_table->item(row, 0)->data(Qt::UserRole).toString();
    const QString path = ui::askBackupFile(this, start);
    if (path.isEmpty())
        return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const BackupContents contents = BackupService::check(path);
    QApplication::restoreOverrideCursor();
    RestoreDialog dialog(m_services, path, contents, this);
    if (dialog.exec() != QDialog::Accepted) {
        refresh();
        return;
    }
    refresh();
    ui::inform(this, T("backupTab.restartNow"));
    if (auto *window = qobject_cast<MainWindow *>(this->window()))
        QMetaObject::invokeMethod(window, "restart", Qt::QueuedConnection);
}

void BackupTab::cancelRestore()
{
    m_services.backups.cancelStagedRestore();
    refresh();
    m_message->showOk(T("backupTab.restoreCancelled"));
}

void BackupTab::loadDemo()
{
    if (!ui::confirm(this, T("backupTab.demoConfirm")))
        return;
    try {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        DemoData::load(m_services);
        QApplication::restoreOverrideCursor();
        refresh();
        m_message->showOk(T("backupTab.demoLoaded").arg(QString::fromLatin1(DemoData::kClerkName),
                                                        QString::fromLatin1(DemoData::kClerkPassword)));
    } catch (const Error &e) {
        QApplication::restoreOverrideCursor();
        m_message->showError(e.message());
    }
}

// --- Audit log -------------------------------------------------------------------------------------------------

AuditTab::AuditTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const QDate today = services.clock.today();
    m_from = ui::dateEdit(QStringLiteral("from"), today.addDays(-30), this);
    m_to = ui::dateEdit(QStringLiteral("to"), today, this);
    m_user = new QComboBox(this);
    m_user->setObjectName(QStringLiteral("userFilter"));
    ui::limitComboWidth(m_user, 12);
    m_action = new QComboBox(this);
    m_action->setObjectName(QStringLiteral("actionFilter"));
    ui::limitComboWidth(m_action, 18);
    m_words = new QLineEdit(this);
    m_words->setObjectName(QStringLiteral("search"));
    m_words->setPlaceholderText(T("auditTab.words"));
    auto *show = ui::button(T("auditTab.show"), QStringLiteral("showAudit"), this);
    auto *csvButton = ui::button(T("csv.save"), QStringLiteral("saveCsv"), this);
    auto *filters = new QHBoxLayout;
    filters->addWidget(m_from);
    filters->addWidget(ui::plainLabel(T("movements.to"), this));
    filters->addWidget(m_to);
    filters->addWidget(m_user);
    filters->addWidget(m_action);
    filters->addWidget(m_words, 1);
    filters->addWidget(show);
    filters->addWidget(csvButton);

    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("auditLog"));
    ui::setUpTable(m_table, {T("auditTab.when"), T("auditTab.user"), T("auditTab.action"), T("auditTab.details")});
    ui::stretchColumn(m_table, 3);
    ui::setSortReload(m_table, [this]() { showEntries(); });
    m_count = ui::hintLabel(QString(), this);
    m_count->setObjectName(QStringLiteral("auditCount"));
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(filters);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_count);
    layout->addWidget(m_message);

    connect(show, &QPushButton::clicked, this, &AuditTab::showEntries);
    connect(m_words, &QLineEdit::returnPressed, this, &AuditTab::showEntries);
    connect(m_user, QOverload<int>::of(&QComboBox::activated), this, &AuditTab::showEntries);
    connect(m_action, QOverload<int>::of(&QComboBox::activated), this, &AuditTab::showEntries);
    connect(csvButton, &QPushButton::clicked, this, &AuditTab::saveCsv);
    refresh();
}

void AuditTab::refresh()
{
    const QString user = m_user->currentData().toString();
    m_user->clear();
    m_user->addItem(T("auditTab.allUsers"), QString());
    for (const User &u : m_services.accounts.users())
        m_user->addItem(u.username, u.username);
    m_user->setCurrentIndex(qMax(0, m_user->findData(user)));
    const QString action = m_action->currentData().toString();
    m_action->clear();
    m_action->addItem(T("auditTab.allActions"), QString());
    QList<QPair<QString, QString>> actions;
    for (const QString &code : m_services.audit.actions())
        actions << qMakePair(AuditLog::actionName(code), code);
    std::sort(actions.begin(), actions.end());
    for (const auto &a : actions)
        m_action->addItem(a.first, a.second);
    m_action->setCurrentIndex(qMax(0, m_action->findData(action)));
    showEntries();
}

void AuditTab::showEntries()
{
    AuditLog::Filter f;
    f.from = m_from->date();
    f.to = m_to->date();
    f.username = m_user->currentData().toString();
    f.action = m_action->currentData().toString();
    f.words = m_words->text();
    f.order = ui::listOrder(m_table, {QStringLiteral("when"), QStringLiteral("user"), QStringLiteral("action"),
                                      QStringLiteral("details")});
    const QList<AuditLog::Entry> entries = m_services.audit.entries(f);
    m_table->setRowCount(entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        const AuditLog::Entry &e = entries.at(i);
        ui::setCell(m_table, i, 0, e.at.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
        ui::setCell(m_table, i, 1, e.username);
        ui::setCell(m_table, i, 2, AuditLog::actionName(e.action));
        ui::setCell(m_table, i, 3, e.details);
    }
    ui::setCutShort(m_table, entries.size() >= f.limit);
    m_table->resizeColumnsToContents();
    m_count->setText(entries.size() >= f.limit ? T("auditTab.newest").arg(f.limit) : T("auditTab.count", entries.size()));
    m_message->clearMessage();
}

void AuditTab::saveCsv()
{
    const QString path = askCsvPath(this, QStringLiteral("audit-log.csv"));
    if (path.isEmpty())
        return;
    QList<QStringList> rows;
    QStringList header;
    for (int c = 0; c < m_table->columnCount(); ++c)
        header << m_table->horizontalHeaderItem(c)->text();
    rows << header;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        QStringList row;
        for (int c = 0; c < m_table->columnCount(); ++c)
            row << (m_table->item(r, c) ? m_table->item(r, c)->text() : QString());
        rows << row;
    }
    try {
        csv::writeFile(path, rows);
        m_message->showOk(T("csv.saved").arg(QDir::toNativeSeparators(path)));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

} // namespace sm

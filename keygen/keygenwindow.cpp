#include "keygenwindow.h"

#include "error.h"
#include "licence/issuelog.h"
#include "licence/licence.h"
#include "licence/machinecode.h"
#include "licence/vendorkey.h"
#include "texts.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QScopedPointer>
#include <QStandardPaths>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

const char kKeyFileName[] = "vendor_private.smkey";

QString logPathFor(const QString &keyFile)
{
    return QFileInfo(keyFile).absoluteDir().filePath(QStringLiteral("issued_keys.csv"));
}

} // namespace

QString KeygenWindow::defaultFolder()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(QStringLiteral("SalesKeygen"));
}

KeygenWindow::KeygenWindow(QWidget *parent)
    : QWidget(parent)
{
    setWindowTitle(T("keygen.title"));

    auto *keyBox = new QGroupBox(T("keygen.keyFile"), this);
    m_keyFileLabel = new QLabel(T("keygen.noKeyFile"), keyBox);
    m_keyFileLabel->setTextFormat(Qt::PlainText);
    m_keyFileLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_publicKeyLabel = new QLabel(keyBox);
    m_publicKeyLabel->setTextFormat(Qt::PlainText);
    m_publicKeyLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_publicKeyLabel->setWordWrap(true);
    auto *openButton = new QPushButton(T("keygen.openKeyFile"), keyBox);
    openButton->setObjectName(QStringLiteral("openKeyFile"));
    auto *createButton = new QPushButton(T("keygen.createKeyPair"), keyBox);
    createButton->setObjectName(QStringLiteral("createKeyPair"));
    auto *keyButtons = new QHBoxLayout;
    keyButtons->addWidget(openButton);
    keyButtons->addWidget(createButton);
    keyButtons->addStretch();
    auto *keyLayout = new QVBoxLayout(keyBox);
    keyLayout->addWidget(m_keyFileLabel);
    keyLayout->addWidget(m_publicKeyLabel);
    keyLayout->addLayout(keyButtons);

    auto *issueBox = new QGroupBox(T("keygen.issue"), this);
    m_licenceKind = new QRadioButton(T("keygen.licenceKind"), issueBox);
    m_resetKind = new QRadioButton(T("keygen.resetKind"), issueBox);
    m_licenceKind->setChecked(true);
    m_code = new QLineEdit(issueBox);
    m_code->setObjectName(QStringLiteral("code"));
    m_note = new QLineEdit(issueBox);
    m_note->setObjectName(QStringLiteral("note"));
    m_note->setPlaceholderText(T("keygen.notePlaceholder"));
    m_confirmed = new QCheckBox(T("keygen.confirmed"), issueBox);
    m_issue = new QPushButton(T("keygen.issueButton"), issueBox);
    m_issue->setObjectName(QStringLiteral("issue"));
    m_issue->setDefault(true);
    auto *form = new QFormLayout;
    form->addRow(T("keygen.kind"), m_licenceKind);
    form->addRow(QString(), m_resetKind);
    form->addRow(T("keygen.code"), m_code);
    form->addRow(T("keygen.note"), m_note);
    form->addRow(QString(), m_confirmed);
    auto *issueLayout = new QVBoxLayout(issueBox);
    issueLayout->addLayout(form);
    auto *issueButtons = new QHBoxLayout;
    issueButtons->addStretch();
    issueButtons->addWidget(m_issue);
    issueLayout->addLayout(issueButtons);

    auto *resultBox = new QGroupBox(T("keygen.result"), this);
    m_result = new QPlainTextEdit(resultBox);
    m_result->setReadOnly(true);
    m_result->setObjectName(QStringLiteral("result"));
    m_result->setMaximumHeight(90);
    m_copy = new QPushButton(T("keygen.copy"), resultBox);
    m_copy->setObjectName(QStringLiteral("copy"));
    m_save = new QPushButton(T("keygen.saveAs"), resultBox);
    m_save->setObjectName(QStringLiteral("saveAs"));
    auto *resultButtons = new QHBoxLayout;
    resultButtons->addWidget(m_copy);
    resultButtons->addWidget(m_save);
    resultButtons->addStretch();
    auto *resultLayout = new QVBoxLayout(resultBox);
    resultLayout->addWidget(m_result);
    resultLayout->addLayout(resultButtons);

    m_message = new QLabel(this);
    m_message->setTextFormat(Qt::PlainText);
    m_message->setWordWrap(true);

    auto *logBox = new QGroupBox(T("keygen.log"), this);
    m_log = new QTableWidget(0, 4, logBox);
    m_log->setHorizontalHeaderLabels(
        {T("keygen.logWhen"), T("keygen.logKind"), T("keygen.logMachineCode"), T("keygen.logNote")});
    m_log->horizontalHeader()->setStretchLastSection(true);
    m_log->verticalHeader()->hide();
    m_log->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_log->setSelectionBehavior(QAbstractItemView::SelectRows);
    auto *logLayout = new QVBoxLayout(logBox);
    logLayout->addWidget(m_log);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(keyBox);
    layout->addWidget(issueBox);
    layout->addWidget(resultBox);
    layout->addWidget(m_message);
    layout->addWidget(logBox, 1);

    connect(openButton, &QPushButton::clicked, this, &KeygenWindow::openKeyFile);
    connect(createButton, &QPushButton::clicked, this, &KeygenWindow::createKeyPair);
    connect(m_issue, &QPushButton::clicked, this, &KeygenWindow::issue);
    connect(m_copy, &QPushButton::clicked, this, &KeygenWindow::copyResult);
    connect(m_save, &QPushButton::clicked, this, &KeygenWindow::saveResult);
    connect(m_licenceKind, &QRadioButton::toggled, this, &KeygenWindow::kindChanged);
    connect(m_code, &QLineEdit::returnPressed, this, &KeygenWindow::issue);

    const QString defaultKey = QDir(defaultFolder()).filePath(QString::fromLatin1(kKeyFileName));
    if (QFileInfo::exists(defaultKey))
        setKeyFile(defaultKey);
    else
        setKeyFile(QString());
    kindChanged();
    resize(760, 680);
}

void KeygenWindow::setKeyFile(const QString &path)
{
    m_keyFile = path;
    if (path.isEmpty()) {
        m_keyFileLabel->setText(T("keygen.noKeyFile"));
        m_publicKeyLabel->clear();
    } else {
        m_keyFileLabel->setText(QDir::toNativeSeparators(path));
        try {
            m_publicKeyLabel->setText(
                T("keygen.publicKeyLine").arg(licence::vendorkey::publicKeyLine(licence::vendorkey::readPublicKey(path))));
        } catch (const Error &e) {
            m_publicKeyLabel->setText(e.message());
        }
    }
    m_issue->setEnabled(!path.isEmpty());
    showLog();
}

void KeygenWindow::showLog()
{
    m_log->setRowCount(0);
    if (m_keyFile.isEmpty())
        return;
    QList<licence::IssueLog::Entry> entries;
    try {
        entries = licence::IssueLog(logPathFor(m_keyFile)).entries();
    } catch (const Error &e) {
        showMessage(e.message(), true);
        return;
    }
    m_log->setRowCount(entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        const licence::IssueLog::Entry &e = entries.at(entries.size() - 1 - i); // newest first
        const QString kind = e.kind == QLatin1String("reset") ? T("keygen.resetShort") : T("keygen.licenceShort");
        const QStringList cells = {e.issuedUtc.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")), kind,
                                   e.machineCode, e.note};
        for (int c = 0; c < cells.size(); ++c)
            m_log->setItem(i, c, new QTableWidgetItem(cells.at(c)));
    }
    m_log->resizeColumnsToContents();
}

void KeygenWindow::showMessage(const QString &text, bool problem)
{
    m_message->setText(text);
    m_message->setStyleSheet(problem ? QStringLiteral("color: #C92A2A;") : QStringLiteral("color: #2B8A3E;"));
}

QString KeygenWindow::askPassphrase()
{
    bool ok = false;
    const QString passphrase = QInputDialog::getText(this, T("keygen.passphraseTitle"), T("keygen.passphrasePrompt"),
                                                     QLineEdit::Password, QString(), &ok);
    return ok ? passphrase : QString();
}

void KeygenWindow::openKeyFile()
{
    const QString start = m_keyFile.isEmpty() ? defaultFolder() : QFileInfo(m_keyFile).absolutePath();
    const QString path =
        QFileDialog::getOpenFileName(this, T("keygen.openKeyFile"), start, T("keygen.keyFileFilter"));
    if (path.isEmpty())
        return;
    try {
        licence::vendorkey::readPublicKey(path);
        setKeyFile(path);
        showMessage(T("keygen.opened"), false);
    } catch (const Error &e) {
        showMessage(e.message(), true);
    }
}

void KeygenWindow::createKeyPair()
{
    QDialog dialog(this);
    dialog.setWindowTitle(T("keygen.createKeyPair"));
    auto *folder = new QLineEdit(QDir::toNativeSeparators(defaultFolder()), &dialog);
    auto *browse = new QPushButton(T("keygen.browse"), &dialog);
    auto *pass = new QLineEdit(&dialog);
    pass->setEchoMode(QLineEdit::Password);
    auto *again = new QLineEdit(&dialog);
    again->setEchoMode(QLineEdit::Password);
    auto *hint = new QLabel(T("keygen.createHint").arg(licence::kMinPassphraseLength), &dialog);
    hint->setWordWrap(true);
    hint->setTextFormat(Qt::PlainText);
    auto *folderRow = new QHBoxLayout;
    folderRow->addWidget(folder, 1);
    folderRow->addWidget(browse);
    auto *form = new QFormLayout;
    form->addRow(T("keygen.folder"), folderRow);
    form->addRow(T("keygen.passphrase"), pass);
    form->addRow(T("keygen.passphraseAgain"), again);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(hint);
    layout->addLayout(form);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(browse, &QPushButton::clicked, &dialog, [&]() {
        const QString chosen = QFileDialog::getExistingDirectory(&dialog, T("keygen.folder"), folder->text());
        if (!chosen.isEmpty())
            folder->setText(QDir::toNativeSeparators(chosen));
    });
    dialog.resize(560, dialog.sizeHint().height());
    if (dialog.exec() != QDialog::Accepted)
        return;
    if (pass->text() != again->text()) {
        showMessage(T("keygen.passphraseMismatch"), true);
        return;
    }
    const QString dir = QDir::fromNativeSeparators(folder->text().trimmed());
    if (!QDir().mkpath(dir)) {
        showMessage(T("keygen.cantMakeFolder").arg(folder->text()), true);
        return;
    }
    const QString path = QDir(dir).filePath(QString::fromLatin1(kKeyFileName));
    QApplication::setOverrideCursor(Qt::WaitCursor);
    try {
        const QByteArray publicKey = licence::vendorkey::create(path, pass->text());
        QApplication::restoreOverrideCursor();
        setKeyFile(path);
        m_issued.clear();
        m_result->setPlainText(licence::vendorkey::publicKeyLine(publicKey));
        showMessage(T("keygen.created"), false);
    } catch (const Error &e) {
        QApplication::restoreOverrideCursor();
        showMessage(e.message(), true);
    }
}

void KeygenWindow::kindChanged()
{
    const bool reset = m_resetKind->isChecked();
    m_code->setPlaceholderText(reset ? T("keygen.resetPlaceholder") : T("keygen.licencePlaceholder"));
    m_confirmed->setVisible(reset);
}

void KeygenWindow::issue()
{
    if (m_keyFile.isEmpty()) {
        showMessage(T("keygen.openFirst"), true);
        return;
    }
    const bool reset = m_resetKind->isChecked();
    QString message;
    QString codeForLog;
    QString request;
    QString machineCode;
    if (reset) {
        QString body;
        if (!licence::parseResetRequest(m_code->text(), &request, &body)) {
            showMessage(T("keygen.requestInvalid"), true);
            m_code->setFocus();
            return;
        }
        if (!m_confirmed->isChecked()) {
            showMessage(T("keygen.confirmFirst"), true);
            m_confirmed->setFocus();
            return;
        }
        codeForLog = groupCode(body, 5);
    } else {
        machineCode = machinecode::parse(m_code->text());
        if (machineCode.isEmpty()) {
            showMessage(T("keygen.machineCodeInvalid"), true);
            m_code->setFocus();
            return;
        }
        codeForLog = machinecode::format(machineCode);
    }
    const QString passphrase = askPassphrase();
    if (passphrase.isEmpty())
        return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    try {
        QScopedPointer<licence::VendorKey> key(licence::vendorkey::open(m_keyFile, passphrase));
        const QString issued = reset ? licence::issueResetCode(request, key->secretKey())
                                     : licence::issueLicenceKey(machineCode, key->secretKey());
        licence::IssueLog::Entry entry;
        entry.issuedUtc = QDateTime::currentDateTimeUtc();
        entry.kind = reset ? QStringLiteral("reset") : QStringLiteral("licence");
        entry.machineCode = codeForLog;
        entry.note = m_note->text().trimmed();
        entry.issued = issued;
        licence::IssueLog(logPathFor(m_keyFile)).append(entry);
        QApplication::restoreOverrideCursor();
        m_issued = issued;
        m_result->setPlainText(licence::formatSignature(issued));
        showMessage(reset ? T("keygen.resetIssued") : T("keygen.licenceIssued"), false);
        m_confirmed->setChecked(false);
        showLog();
    } catch (const Error &e) {
        QApplication::restoreOverrideCursor();
        showMessage(e.message(), true);
    }
}

void KeygenWindow::copyResult()
{
    const QString text = m_issued.isEmpty() ? m_result->toPlainText() : m_issued;
    if (text.isEmpty())
        return;
    QApplication::clipboard()->setText(text);
    showMessage(T("keygen.copied"), false);
}

void KeygenWindow::saveResult()
{
    if (m_issued.isEmpty())
        return;
    const QString path = QFileDialog::getSaveFileName(this, T("keygen.saveAs"),
                                                      QDir(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation))
                                                          .filePath(QStringLiteral("licence.key")),
                                                      T("keygen.licenceFileFilter"));
    if (path.isEmpty())
        return;
    try {
        licence::writeKeyFile(path, m_issued);
        showMessage(T("keygen.saved").arg(QDir::toNativeSeparators(path)), false);
    } catch (const Error &e) {
        showMessage(e.message(), true);
    }
}

} // namespace sm

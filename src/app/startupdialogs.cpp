#include "startupdialogs.h"

#include "currencies.h"
#include "error.h"
#include "licence/licence.h"
#include "licence/machinecode.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace sm {

namespace {

const char kOtherCurrency[] = "*other*";

QVBoxLayout *dialogLayout(QDialog *dialog, const QString &subtitle)
{
    auto *outer = new QVBoxLayout(dialog);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    outer->addWidget(ui::banner(subtitle, dialog));
    auto *body = new QWidget(dialog);
    body->setObjectName(QStringLiteral("pageBody"));
    outer->addWidget(body, 1);
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(22, 18, 22, 18);
    layout->setSpacing(10);
    return layout;
}

QLineEdit *passwordBox(const QString &name, QWidget *parent)
{
    auto *edit = new QLineEdit(parent);
    edit->setObjectName(name);
    edit->setEchoMode(QLineEdit::Password);
    return edit;
}

QPushButton *button(const QString &text, const QString &name, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setObjectName(name);
    return b;
}

} // namespace

// --- Activation ----------------------------------------------------------------------------------------------

ActivationDialog::ActivationDialog(Services &services, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
{
    setWindowTitle(T("activation.title"));
    QVBoxLayout *layout = dialogLayout(this, T("activation.title"));

    layout->addWidget(ui::hintLabel(T("activation.explain"), this));
    layout->addWidget(ui::titleLabel(T("activation.machineCode"), this));
    auto *codeLabel = new QLabel(this);
    codeLabel->setObjectName(QStringLiteral("machineCode"));
    codeLabel->setTextFormat(Qt::PlainText);
    codeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    codeLabel->setProperty("role", QStringLiteral("code"));
    codeLabel->setFont(ui::themeFont(ui::FontStyle::Heading, ui::FontSize::Large));
    auto *copy = button(T("activation.copy"), QStringLiteral("copyCode"), this);
    copy->setIcon(ui::themeIcon(QStringLiteral("copy")));
    auto *codeRow = new QHBoxLayout;
    codeRow->addWidget(codeLabel, 1);
    codeRow->addWidget(copy);
    layout->addLayout(codeRow);

    layout->addWidget(ui::titleLabel(T("activation.key"), this));
    m_key = new QPlainTextEdit(this);
    m_key->setObjectName(QStringLiteral("key"));
    m_key->setPlaceholderText(T("activation.keyPlaceholder"));
    m_key->setTabChangesFocus(true);
    m_key->setFixedHeight(80);
    layout->addWidget(m_key);

    m_message = new ui::MessageLine(this);
    layout->addWidget(m_message);
    layout->addStretch();

    auto *load = button(T("activation.loadFile"), QStringLiteral("loadKey"), this);
    m_activate = button(T("activation.activate"), QStringLiteral("activate"), this);
    m_activate->setDefault(true);
    auto *quit = button(T("common.quit"), QStringLiteral("quit"), this);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(load);
    buttons->addStretch();
    buttons->addWidget(quit);
    buttons->addWidget(m_activate);
    layout->addLayout(buttons);

    connect(copy, &QPushButton::clicked, this, &ActivationDialog::copyCode);
    connect(load, &QPushButton::clicked, this, &ActivationDialog::loadKey);
    connect(m_activate, &QPushButton::clicked, this, &ActivationDialog::activate);
    connect(quit, &QPushButton::clicked, this, &QDialog::reject);

    try {
        m_machineCode = m_services.licence.machineCode();
        codeLabel->setText(machinecode::format(m_machineCode));
    } catch (const Error &e) {
        codeLabel->setText(QStringLiteral("-"));
        copy->setEnabled(false);
        m_activate->setEnabled(false);
        m_message->showError(e.message());
    }
    if (m_services.licence.publicKey().isEmpty()) {
        m_activate->setEnabled(false);
        m_message->showError(T("licence.noVendorKey"));
    }
    resize(620, 470);
}

void ActivationDialog::copyCode()
{
    QApplication::clipboard()->setText(machinecode::format(m_machineCode));
    m_message->showOk(T("activation.copied"));
}

void ActivationDialog::loadKey()
{
    const QString path = QFileDialog::getOpenFileName(
        this, T("activation.loadFile"), QStandardPaths::writableLocation(QStandardPaths::DesktopLocation),
        T("activation.keyFileFilter"));
    if (path.isEmpty())
        return;
    try {
        m_key->setPlainText(LicenceService::readKeyFrom(path));
        activate();
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void ActivationDialog::activate()
{
    try {
        m_services.licence.activate(m_key->toPlainText());
        accept();
    } catch (const Error &e) {
        m_message->showError(e.message());
        m_key->setFocus();
    }
}

// --- First run -----------------------------------------------------------------------------------------------

FirstRunDialog::FirstRunDialog(Services &services, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
{
    setWindowTitle(T("firstRun.title"));
    QVBoxLayout *layout = dialogLayout(this, T("firstRun.title"));
    layout->addWidget(ui::hintLabel(T("firstRun.explain"), this));

    m_shopName = new QLineEdit(this);
    m_shopName->setObjectName(QStringLiteral("shopName"));
    m_currency = new QComboBox(this);
    m_currency->setObjectName(QStringLiteral("currency"));
    for (const Currency &c : commonCurrencies())
        m_currency->addItem(QStringLiteral("%1 - %2 (%3)").arg(c.code, c.name, c.symbol), c.code);
    m_currency->addItem(T("firstRun.otherCurrency"), QString::fromLatin1(kOtherCurrency));
    m_currency->setCurrentIndex(m_currency->findData(QStringLiteral("USD")));

    m_byHand = new QWidget(this);
    m_code = new QLineEdit(m_byHand);
    m_code->setObjectName(QStringLiteral("code"));
    m_code->setMaxLength(3);
    m_currencyName = new QLineEdit(m_byHand);
    m_currencyName->setObjectName(QStringLiteral("name"));
    m_symbol = new QLineEdit(m_byHand);
    m_symbol->setObjectName(QStringLiteral("symbol"));
    m_decimals = new QSpinBox(m_byHand);
    m_decimals->setObjectName(QStringLiteral("decimals"));
    m_decimals->setRange(0, 3);
    m_decimals->setValue(2);
    auto *byHandForm = new QFormLayout(m_byHand);
    byHandForm->setContentsMargins(0, 0, 0, 0);
    byHandForm->addRow(T("currencies.code"), m_code);
    byHandForm->addRow(T("currencies.name"), m_currencyName);
    byHandForm->addRow(T("currencies.symbol"), m_symbol);
    byHandForm->addRow(T("currencies.decimals"), m_decimals);

    m_username = new QLineEdit(this);
    m_username->setObjectName(QStringLiteral("username"));
    m_password = passwordBox(QStringLiteral("password"), this);
    m_again = passwordBox(QStringLiteral("again"), this);

    auto *form = new QFormLayout;
    form->addRow(T("firstRun.shopName"), m_shopName);
    form->addRow(T("firstRun.homeCurrency"), m_currency);
    form->addRow(QString(), m_byHand);
    form->addRow(T("firstRun.username"), m_username);
    form->addRow(T("firstRun.password"), m_password);
    form->addRow(T("firstRun.again"), m_again);
    layout->addLayout(form);
    layout->addWidget(ui::hintLabel(T("firstRun.passwordHint"), this));

    m_message = new ui::MessageLine(this);
    layout->addWidget(m_message);
    layout->addStretch();

    auto *setUpButton = button(T("firstRun.setUp"), QStringLiteral("setUp"), this);
    setUpButton->setDefault(true);
    auto *quit = button(T("common.quit"), QStringLiteral("quit"), this);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(quit);
    buttons->addWidget(setUpButton);
    layout->addLayout(buttons);

    connect(m_currency, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &FirstRunDialog::currencyChanged);
    connect(setUpButton, &QPushButton::clicked, this, &FirstRunDialog::setUp);
    connect(quit, &QPushButton::clicked, this, &QDialog::reject);
    currencyChanged();
    resize(560, 560);
}

void FirstRunDialog::currencyChanged()
{
    m_byHand->setVisible(m_currency->currentData().toString() == QLatin1String(kOtherCurrency));
}

void FirstRunDialog::setUp()
{
    Currency currency;
    const QString code = m_currency->currentData().toString();
    if (code == QLatin1String(kOtherCurrency)) {
        currency.code = m_code->text();
        currency.name = m_currencyName->text();
        currency.symbol = m_symbol->text();
        currency.decimals = m_decimals->value();
    } else {
        currency = commonCurrency(code);
    }
    try {
        m_services.firstRun(m_shopName->text(), currency, m_username->text(), m_password->text(), m_again->text());
        accept();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Sign in -------------------------------------------------------------------------------------------------

SignInDialog::SignInDialog(Services &services, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
{
    setWindowTitle(T("signIn.title"));
    const QString shop = m_services.shopName();
    QVBoxLayout *layout = dialogLayout(this, shop.isEmpty() ? T("signIn.title") : shop);

    m_username = new QLineEdit(this);
    m_username->setObjectName(QStringLiteral("username"));
    m_password = passwordBox(QStringLiteral("password"), this);
    auto *form = new QFormLayout;
    form->addRow(T("signIn.username"), m_username);
    form->addRow(T("signIn.password"), m_password);
    layout->addLayout(form);

    m_message = new ui::MessageLine(this);
    layout->addWidget(m_message);
    layout->addStretch();

    auto *forgot = button(T("signIn.forgot"), QStringLiteral("forgotPassword"), this);
    ui::setStyleProperty(forgot, "variant", QStringLiteral("link"));
    forgot->setAutoDefault(false);
    auto *signInButton = button(T("signIn.signIn"), QStringLiteral("signIn"), this);
    signInButton->setDefault(true);
    auto *quit = button(T("common.quit"), QStringLiteral("quit"), this);
    quit->setAutoDefault(false);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(forgot);
    buttons->addStretch();
    buttons->addWidget(quit);
    buttons->addWidget(signInButton);
    layout->addLayout(buttons);

    connect(signInButton, &QPushButton::clicked, this, &SignInDialog::signIn);
    connect(forgot, &QPushButton::clicked, this, &SignInDialog::forgotPassword);
    connect(quit, &QPushButton::clicked, this, &QDialog::reject);
    m_username->setFocus();
    resize(460, 330);
}

void SignInDialog::signIn()
{
    try {
        m_services.accounts.signIn(m_username->text(), m_password->text());
        accept();
    } catch (const Error &e) {
        m_message->showError(e.message());
        m_password->clear();
        m_password->setFocus();
    }
}

void SignInDialog::forgotPassword()
{
    ResetPasswordDialog dialog(m_services, this);
    if (dialog.exec() == QDialog::Accepted) {
        m_message->showOk(T("reset.done"));
        m_password->setFocus();
    }
}

// --- Forgotten password --------------------------------------------------------------------------------------

ResetPasswordDialog::ResetPasswordDialog(Services &services, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
{
    setWindowTitle(T("reset.title"));
    QVBoxLayout *layout = dialogLayout(this, T("reset.title"));
    layout->addWidget(ui::hintLabel(T("reset.explain"), this));

    layout->addWidget(ui::titleLabel(T("reset.request"), this));
    m_request = new QLabel(this);
    m_request->setObjectName(QStringLiteral("request"));
    m_request->setTextFormat(Qt::PlainText);
    m_request->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_request->setProperty("role", QStringLiteral("code"));
    m_request->setFont(ui::themeFont(ui::FontStyle::Heading, ui::FontSize::Normal));
    auto *copy = button(T("activation.copy"), QStringLiteral("copyRequest"), this);
    copy->setIcon(ui::themeIcon(QStringLiteral("copy")));
    auto *renew = button(T("reset.newRequest"), QStringLiteral("newRequest"), this);
    auto *requestRow = new QHBoxLayout;
    requestRow->addWidget(m_request, 1);
    requestRow->addWidget(copy);
    requestRow->addWidget(renew);
    layout->addLayout(requestRow);

    m_admin = new QComboBox(this);
    m_admin->setObjectName(QStringLiteral("admin"));
    for (const User &u : m_services.accounts.admins())
        m_admin->addItem(u.username, u.id);
    m_code = new QPlainTextEdit(this);
    m_code->setObjectName(QStringLiteral("code"));
    m_code->setTabChangesFocus(true);
    m_code->setFixedHeight(70);
    m_code->setPlaceholderText(T("reset.codePlaceholder"));
    m_password = passwordBox(QStringLiteral("password"), this);
    m_again = passwordBox(QStringLiteral("again"), this);
    auto *form = new QFormLayout;
    form->addRow(T("reset.admin"), m_admin);
    form->addRow(T("reset.code"), m_code);
    form->addRow(T("reset.newPassword"), m_password);
    form->addRow(T("firstRun.again"), m_again);
    layout->addLayout(form);

    m_message = new ui::MessageLine(this);
    layout->addWidget(m_message);
    layout->addStretch();

    auto *save = button(T("reset.setPassword"), QStringLiteral("savePassword"), this);
    save->setDefault(true);
    auto *close = button(T("common.close"), QStringLiteral("close"), this);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(close);
    buttons->addWidget(save);
    layout->addLayout(buttons);

    connect(copy, &QPushButton::clicked, this, &ResetPasswordDialog::copyRequest);
    connect(renew, &QPushButton::clicked, this, &ResetPasswordDialog::newRequest);
    connect(save, &QPushButton::clicked, this, &ResetPasswordDialog::savePassword);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);

    try {
        m_machineCode = m_services.licence.machineCode();
        const QString pending = m_services.accounts.pendingResetRequest(m_machineCode);
        showRequest(pending.isEmpty() ? m_services.accounts.newResetRequest(m_machineCode) : pending);
    } catch (const Error &e) {
        m_message->showError(e.message());
        save->setEnabled(false);
    }
    resize(640, 560);
}

void ResetPasswordDialog::showRequest(const QString &request)
{
    m_request->setText(groupCode(request, 5));
}

void ResetPasswordDialog::newRequest()
{
    if (!ui::confirm(this, T("reset.newRequestConfirm")))
        return;
    try {
        showRequest(m_services.accounts.newResetRequest(m_machineCode));
        m_message->showOk(T("reset.newRequestMade"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void ResetPasswordDialog::copyRequest()
{
    QApplication::clipboard()->setText(m_request->text());
    m_message->showOk(T("activation.copied"));
}

void ResetPasswordDialog::savePassword()
{
    try {
        m_services.accounts.resetWithCode(m_code->toPlainText(), m_machineCode, m_services.licence.publicKey(),
                                          m_admin->currentData().toLongLong(), m_password->text(), m_again->text());
        accept();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

} // namespace sm

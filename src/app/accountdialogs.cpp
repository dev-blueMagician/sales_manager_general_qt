#include "accountdialogs.h"

#include "error.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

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

QHBoxLayout *buttonRow(QPushButton *main, QPushButton *close)
{
    auto *row = new QHBoxLayout;
    row->addStretch();
    row->addWidget(close);
    row->addWidget(main);
    return row;
}

} // namespace

OwnAccountDialog::OwnAccountDialog(Services &services, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
{
    setWindowTitle(T("ownAccount.title"));
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(ui::titleLabel(T("ownAccount.signedInAs").arg(m_services.accounts.currentUser().username), this));
    auto *tabs = new QTabWidget(this);
    layout->addWidget(tabs, 1);

    auto *passwordTab = new QWidget(tabs);
    m_current = passwordBox(QStringLiteral("current"), passwordTab);
    m_new = passwordBox(QStringLiteral("password"), passwordTab);
    m_again = passwordBox(QStringLiteral("again"), passwordTab);
    auto *passwordForm = new QFormLayout;
    passwordForm->addRow(T("ownAccount.current"), m_current);
    passwordForm->addRow(T("ownAccount.newPassword"), m_new);
    passwordForm->addRow(T("firstRun.again"), m_again);
    auto *savePasswordButton = button(T("ownAccount.savePassword"), QStringLiteral("savePassword"), passwordTab);
    auto *passwordLayout = new QVBoxLayout(passwordTab);
    passwordLayout->addLayout(passwordForm);
    passwordLayout->addWidget(ui::hintLabel(T("firstRun.passwordHint"), passwordTab));
    passwordLayout->addStretch();
    auto *pr = new QHBoxLayout;
    pr->addStretch();
    pr->addWidget(savePasswordButton);
    passwordLayout->addLayout(pr);
    tabs->addTab(passwordTab, T("ownAccount.passwordTab"));

    auto *usernameTab = new QWidget(tabs);
    m_username = new QLineEdit(m_services.accounts.currentUser().username, usernameTab);
    m_username->setObjectName(QStringLiteral("username"));
    m_usernamePassword = passwordBox(QStringLiteral("usernamePassword"), usernameTab);
    auto *usernameForm = new QFormLayout;
    usernameForm->addRow(T("ownAccount.newUsername"), m_username);
    usernameForm->addRow(T("ownAccount.current"), m_usernamePassword);
    auto *saveUsernameButton = button(T("ownAccount.saveUsername"), QStringLiteral("saveUsername"), usernameTab);
    auto *usernameLayout = new QVBoxLayout(usernameTab);
    usernameLayout->addLayout(usernameForm);
    usernameLayout->addStretch();
    auto *ur = new QHBoxLayout;
    ur->addStretch();
    ur->addWidget(saveUsernameButton);
    usernameLayout->addLayout(ur);
    tabs->addTab(usernameTab, T("ownAccount.usernameTab"));

    // FR-A8: an admin's PIN approves what a clerk may not do alone, at the clerk's till.
    QPushButton *savePinButton = nullptr;
    QPushButton *removePinButton = nullptr;
    if (m_services.accounts.isAdmin()) {
        m_pinTab = new QWidget(tabs);
        m_pin = passwordBox(QStringLiteral("pin"), m_pinTab);
        m_pinAgain = passwordBox(QStringLiteral("pinAgain"), m_pinTab);
        m_pinPassword = passwordBox(QStringLiteral("pinPassword"), m_pinTab);
        auto *pinForm = new QFormLayout;
        pinForm->addRow(T("ownAccount.pin"), m_pin);
        pinForm->addRow(T("ownAccount.pinAgain"), m_pinAgain);
        pinForm->addRow(T("ownAccount.current"), m_pinPassword);
        m_pinState = ui::hintLabel(QString(), m_pinTab);
        savePinButton = button(T("ownAccount.savePin"), QStringLiteral("savePin"), m_pinTab);
        removePinButton = button(T("ownAccount.removePin"), QStringLiteral("removePin"), m_pinTab);
        auto *pinLayout = new QVBoxLayout(m_pinTab);
        pinLayout->addLayout(pinForm);
        pinLayout->addWidget(m_pinState);
        pinLayout->addStretch();
        auto *pinButtons = new QHBoxLayout;
        pinButtons->addWidget(removePinButton);
        pinButtons->addStretch();
        pinButtons->addWidget(savePinButton);
        pinLayout->addLayout(pinButtons);
        tabs->addTab(m_pinTab, T("ownAccount.pinTab"));
        showPinState();
    }

    m_message = new ui::MessageLine(this);
    layout->addWidget(m_message);
    auto *close = button(T("common.close"), QStringLiteral("close"), this);
    auto *row = new QHBoxLayout;
    row->addStretch();
    row->addWidget(close);
    layout->addLayout(row);

    connect(savePasswordButton, &QPushButton::clicked, this, &OwnAccountDialog::savePassword);
    connect(saveUsernameButton, &QPushButton::clicked, this, &OwnAccountDialog::saveUsername);
    if (savePinButton) {
        connect(savePinButton, &QPushButton::clicked, this, &OwnAccountDialog::savePin);
        connect(removePinButton, &QPushButton::clicked, this, &OwnAccountDialog::removePin);
    }
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    resize(480, 330);
}

void OwnAccountDialog::savePassword()
{
    try {
        m_services.accounts.changeOwnPassword(m_current->text(), m_new->text(), m_again->text());
        m_current->clear();
        m_new->clear();
        m_again->clear();
        m_message->showOk(T("ownAccount.passwordSaved"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void OwnAccountDialog::saveUsername()
{
    try {
        m_services.accounts.changeOwnUsername(m_username->text(), m_usernamePassword->text());
        m_usernamePassword->clear();
        m_message->showOk(T("ownAccount.usernameSaved"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void OwnAccountDialog::showPinState()
{
    m_pinState->setText(m_services.accounts.currentUser().hasPin ? T("ownAccount.hasPin") : T("ownAccount.noPin"));
}

void OwnAccountDialog::savePin()
{
    if (m_pin->text().trimmed().isEmpty()) {
        m_message->showError(T("pin.invalid"));
        m_pin->setFocus();
        return;
    }
    try {
        m_services.accounts.setOwnPin(m_pin->text(), m_pinAgain->text(), m_pinPassword->text());
        m_pin->clear();
        m_pinAgain->clear();
        m_pinPassword->clear();
        showPinState();
        m_message->showOk(T("ownAccount.pinSaved"));
    } catch (const Error &e) {
        m_message->showError(e, m_pinTab);
    }
}

void OwnAccountDialog::removePin()
{
    try {
        m_services.accounts.setOwnPin(QString(), QString(), m_pinPassword->text());
        m_pin->clear();
        m_pinAgain->clear();
        m_pinPassword->clear();
        showPinState();
        m_message->showOk(T("ownAccount.pinRemoved"));
    } catch (const Error &e) {
        m_message->showError(e, m_pinTab);
    }
}

AddUserDialog::AddUserDialog(Services &services, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
{
    setWindowTitle(T("users.addTitle"));
    auto *layout = new QVBoxLayout(this);
    m_username = new QLineEdit(this);
    m_username->setObjectName(QStringLiteral("username"));
    m_role = new QComboBox(this);
    m_role->setObjectName(QStringLiteral("role"));
    m_role->addItem(roleName(Role::Clerk), roleCode(Role::Clerk));
    m_role->addItem(roleName(Role::Admin), roleCode(Role::Admin));
    m_password = passwordBox(QStringLiteral("password"), this);
    m_again = passwordBox(QStringLiteral("again"), this);
    auto *form = new QFormLayout;
    form->addRow(T("users.username"), m_username);
    form->addRow(T("users.role"), m_role);
    form->addRow(T("firstRun.password"), m_password);
    form->addRow(T("firstRun.again"), m_again);
    layout->addLayout(form);
    layout->addWidget(ui::hintLabel(T("users.roleHint"), this));
    m_message = new ui::MessageLine(this);
    layout->addWidget(m_message);
    layout->addStretch();
    auto *add = button(T("users.add"), QStringLiteral("addUser"), this);
    add->setDefault(true);
    auto *close = button(T("common.cancel"), QStringLiteral("close"), this);
    layout->addLayout(buttonRow(add, close));
    connect(add, &QPushButton::clicked, this, &AddUserDialog::addUser);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    resize(440, 300);
}

void AddUserDialog::addUser()
{
    try {
        m_userId = m_services.accounts.addUser(m_username->text(), roleFromCode(m_role->currentData().toString()),
                                               m_password->text(), m_again->text());
        accept();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

SetPasswordDialog::SetPasswordDialog(Services &services, const User &user, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
    , m_userId(user.id)
{
    setWindowTitle(T("users.setPasswordTitle"));
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(ui::titleLabel(T("users.setPasswordFor").arg(user.username), this));
    m_password = passwordBox(QStringLiteral("password"), this);
    m_again = passwordBox(QStringLiteral("again"), this);
    auto *form = new QFormLayout;
    form->addRow(T("ownAccount.newPassword"), m_password);
    form->addRow(T("firstRun.again"), m_again);
    layout->addLayout(form);
    m_message = new ui::MessageLine(this);
    layout->addWidget(m_message);
    layout->addStretch();
    auto *save = button(T("users.savePassword"), QStringLiteral("savePassword"), this);
    save->setDefault(true);
    auto *close = button(T("common.cancel"), QStringLiteral("close"), this);
    layout->addLayout(buttonRow(save, close));
    connect(save, &QPushButton::clicked, this, &SetPasswordDialog::savePassword);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    resize(420, 220);
}

void SetPasswordDialog::savePassword()
{
    try {
        m_services.accounts.setPassword(m_userId, m_password->text(), m_again->text());
        accept();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

} // namespace sm

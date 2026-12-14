#include "moneytab.h"

#include "error.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QComboBox>
#include <QDateEdit>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

QHBoxLayout *dialogButtons(QDialog *dialog, QPushButton **save)
{
    *save = ui::button(T("common.save"), QStringLiteral("save"), dialog);
    (*save)->setDefault(true);
    auto *close = ui::button(T("common.cancel"), QStringLiteral("close"), dialog);
    QObject::connect(close, &QPushButton::clicked, dialog, &QDialog::reject);
    auto *row = new QHBoxLayout;
    row->addStretch();
    row->addWidget(close);
    row->addWidget(*save);
    return row;
}

void fillCurrencies(QComboBox *combo, Services &services, const QString &current)
{
    for (const Currency &c : services.currencies.currencies(true))
        combo->addItem(QStringLiteral("%1 - %2").arg(c.code, c.name), c.code);
    if (!current.isEmpty() && ui::indexOfData(combo, current) < 0)
        combo->addItem(current, current);
    const int index = ui::indexOfData(combo, current.isEmpty() ? services.currencies.homeCode() : current);
    combo->setCurrentIndex(qMax(0, index));
}

} // namespace

// --- Money account dialog --------------------------------------------------------------------------------------

MoneyAccountDialog::MoneyAccountDialog(Services &services, qint64 id, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
    , m_id(id)
{
    setWindowTitle(id == 0 ? T("moneyAccounts.addTitle") : T("moneyAccounts.editTitle"));
    MoneyAccount a;
    a.openingDate = m_services.clock.today();
    if (id != 0)
        a = m_services.money.account(id);

    auto *layout = new QVBoxLayout(this);
    m_name = new QLineEdit(a.name, this);
    m_name->setObjectName(QStringLiteral("name"));
    m_kind = new QComboBox(this);
    m_kind->setObjectName(QStringLiteral("kind"));
    if (a.kind == AccountKind::Cash) {
        m_kind->addItem(accountKindName(AccountKind::Cash), int(AccountKind::Cash));
        m_kind->setEnabled(false);
    } else {
        for (AccountKind k : {AccountKind::Bank, AccountKind::Card, AccountKind::EWallet, AccountKind::Other})
            m_kind->addItem(accountKindName(k), int(k));
        m_kind->setCurrentIndex(qMax(0, ui::indexOfData(m_kind, int(a.kind))));
    }
    m_currency = new QComboBox(this);
    m_currency->setObjectName(QStringLiteral("currency"));
    fillCurrencies(m_currency, m_services, a.currency);
    m_currency->setEnabled(!a.used && a.kind != AccountKind::Cash);
    m_opening = new ui::NumberEdit(2, this);
    m_opening->setObjectName(QStringLiteral("openingBalance"));
    m_opening->setAllowNegative(true);
    m_openingDate = ui::dateEdit(QStringLiteral("openingDate"), a.openingDate, this);
    auto *form = new QFormLayout;
    form->addRow(T("moneyAccounts.name"), m_name);
    form->addRow(T("moneyAccounts.kind"), m_kind);
    form->addRow(T("moneyAccounts.currency"), m_currency);
    form->addRow(T("moneyAccounts.openingBalance"), ui::withSuffix(m_opening, &m_openingSuffix, this));
    form->addRow(T("moneyAccounts.openingDate"), m_openingDate);
    layout->addLayout(form);
    layout->addWidget(ui::hintLabel(T("moneyAccounts.openingHint"), this));
    m_message = new ui::MessageLine(this);
    layout->addWidget(m_message);
    layout->addStretch();
    QPushButton *save = nullptr;
    layout->addLayout(dialogButtons(this, &save));
    connect(save, &QPushButton::clicked, this, &MoneyAccountDialog::save);
    connect(m_currency, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MoneyAccountDialog::currencyChanged);
    currencyChanged();
    m_opening->setValue(a.openingBalance);
    resize(460, 300);
}

void MoneyAccountDialog::currencyChanged()
{
    const QString code = m_currency->currentData().toString();
    if (code.isEmpty())
        return;
    const Currency c = m_services.currencies.currency(code);
    m_opening->setDecimals(c.decimals);
    m_openingSuffix->setText(c.code);
}

void MoneyAccountDialog::save()
{
    MoneyAccount a;
    if (m_id != 0)
        a = m_services.money.account(m_id);
    a.name = m_name->text();
    a.kind = AccountKind(m_kind->currentData().toInt());
    a.currency = m_currency->currentData().toString();
    if (!m_opening->value(&a.openingBalance)) {
        m_message->showError(T("moneyAccounts.amountInvalid"));
        ui::focusField(this, QStringLiteral("openingBalance"));
        return;
    }
    a.openingDate = m_openingDate->date();
    try {
        if (m_id == 0)
            m_id = m_services.money.addAccount(a);
        else
            m_services.money.updateAccount(a);
        accept();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Payment method dialog -------------------------------------------------------------------------------------

PaymentMethodDialog::PaymentMethodDialog(Services &services, qint64 id, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
    , m_id(id)
{
    setWindowTitle(id == 0 ? T("paymentMethods.addTitle") : T("paymentMethods.editTitle"));
    PaymentMethod m;
    m.type = MethodType::Card;
    if (id != 0)
        m = m_services.money.method(id);

    auto *layout = new QVBoxLayout(this);
    m_name = new QLineEdit(m.name, this);
    m_name->setObjectName(QStringLiteral("name"));
    m_type = new QComboBox(this);
    m_type->setObjectName(QStringLiteral("type"));
    for (MethodType t : {MethodType::Cash, MethodType::Card, MethodType::Bank, MethodType::EWallet, MethodType::Cheque,
                         MethodType::Other}) {
        // Cash stays cash and the others stay non-cash (the service checks this too).
        if (id != 0 && ((t == MethodType::Cash) != (m.type == MethodType::Cash)))
            continue;
        m_type->addItem(methodTypeName(t), int(t));
    }
    m_type->setCurrentIndex(qMax(0, ui::indexOfData(m_type, int(m.type))));
    m_currency = new QComboBox(this);
    m_currency->setObjectName(QStringLiteral("currency"));
    fillCurrencies(m_currency, m_services, m.currency);
    m_account = new QComboBox(this);
    m_account->setObjectName(QStringLiteral("account"));
    m_fee = new QLineEdit(m.fee == 0 ? QString() : formatPercent(m.fee), this);
    m_fee->setObjectName(QStringLiteral("fee"));
    m_fee->setPlaceholderText(QStringLiteral("0%"));
    m_currencyRow = m_currency;
    m_accountRow = m_account;
    auto *form = new QFormLayout;
    form->addRow(T("paymentMethods.name"), m_name);
    form->addRow(T("paymentMethods.type"), m_type);
    form->addRow(T("paymentMethods.currency"), m_currency);
    form->addRow(T("paymentMethods.account"), m_account);
    form->addRow(T("paymentMethods.fee"), m_fee);
    layout->addLayout(form);
    auto *hint = ui::hintLabel(T("paymentMethods.hint"), this);
    layout->addWidget(hint);
    m_message = new ui::MessageLine(this);
    layout->addWidget(m_message);
    layout->addStretch();
    QPushButton *save = nullptr;
    layout->addLayout(dialogButtons(this, &save));
    connect(save, &QPushButton::clicked, this, &PaymentMethodDialog::save);
    connect(m_type, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PaymentMethodDialog::typeChanged);
    connect(m_currency, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PaymentMethodDialog::currencyChanged);
    currencyChanged();
    if (m.accountId != 0)
        m_account->setCurrentIndex(qMax(0, ui::indexOfData(m_account, m.accountId)));
    typeChanged();
    resize(460, 320);
}

void PaymentMethodDialog::typeChanged()
{
    const bool cash = MethodType(m_type->currentData().toInt()) == MethodType::Cash;
    m_currency->setEnabled(!cash);
    m_account->setEnabled(!cash);
}

void PaymentMethodDialog::currencyChanged()
{
    const QString code = m_currency->currentData().toString();
    const qint64 keep = m_account->currentData().toLongLong();
    m_account->clear();
    for (const MoneyAccount &a : m_services.money.accounts(true)) {
        if (a.kind != AccountKind::Cash && a.currency == code)
            m_account->addItem(a.name, a.id);
    }
    const int index = ui::indexOfData(m_account, keep);
    if (index >= 0)
        m_account->setCurrentIndex(index);
}

void PaymentMethodDialog::save()
{
    PaymentMethod m;
    if (m_id != 0)
        m = m_services.money.method(m_id);
    m.name = m_name->text();
    m.type = MethodType(m_type->currentData().toInt());
    m.currency = m.type == MethodType::Cash ? QString() : m_currency->currentData().toString();
    m.accountId = m.type == MethodType::Cash ? 0 : m_account->currentData().toLongLong();
    m.fee = 0;
    if (!m_fee->text().trimmed().isEmpty() && !parsePercent(m_fee->text(), &m.fee)) {
        m_message->showError(T("paymentMethods.feeInvalid"));
        ui::focusField(this, QStringLiteral("fee"));
        return;
    }
    try {
        if (m_id == 0)
            m_id = m_services.money.addMethod(m);
        else
            m_services.money.updateMethod(m);
        accept();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- The tab ---------------------------------------------------------------------------------------------------

MoneyTab::MoneyTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    auto *accountsBox = new QGroupBox(T("moneyAccounts.title"), this);
    m_accounts = new QTableWidget(accountsBox);
    m_accounts->setObjectName(QStringLiteral("accounts"));
    ui::setUpTable(m_accounts, {T("moneyAccounts.name"), T("moneyAccounts.kind"), T("moneyAccounts.currency"),
                                T("moneyAccounts.openingBalance"), T("moneyAccounts.openingDate"),
                                T("moneyAccounts.balance"), T("currencies.status")});
    auto *newAccountButton = ui::button(T("moneyAccounts.add"), QStringLiteral("newAccount"), accountsBox);
    m_editAccount = ui::button(T("common.edit"), QStringLiteral("editAccount"), accountsBox);
    m_toggleAccount = ui::button(T("common.deactivate"), QStringLiteral("deactivateAccount"), accountsBox);
    auto *accountButtons = new QHBoxLayout;
    accountButtons->addWidget(newAccountButton);
    accountButtons->addWidget(m_editAccount);
    accountButtons->addWidget(m_toggleAccount);
    accountButtons->addStretch();
    auto *accountsLayout = new QVBoxLayout(accountsBox);
    accountsLayout->addWidget(m_accounts, 1);
    accountsLayout->addLayout(accountButtons);

    auto *methodsBox = new QGroupBox(T("paymentMethods.title"), this);
    m_methods = new QTableWidget(methodsBox);
    m_methods->setObjectName(QStringLiteral("methods"));
    ui::setUpTable(m_methods, {T("paymentMethods.name"), T("paymentMethods.type"), T("paymentMethods.currency"),
                               T("paymentMethods.account"), T("paymentMethods.fee"), T("currencies.status")});
    ui::keepOrder(m_methods);
    auto *newMethodButton = ui::button(T("paymentMethods.add"), QStringLiteral("newMethod"), methodsBox);
    m_editMethod = ui::button(T("common.edit"), QStringLiteral("editMethod"), methodsBox);
    m_up = ui::button(T("common.moveUp"), QStringLiteral("moveUp"), methodsBox);
    m_down = ui::button(T("common.moveDown"), QStringLiteral("moveDown"), methodsBox);
    m_toggleMethod = ui::button(T("common.deactivate"), QStringLiteral("deactivateMethod"), methodsBox);
    auto *methodButtons = new QHBoxLayout;
    methodButtons->addWidget(newMethodButton);
    methodButtons->addWidget(m_editMethod);
    methodButtons->addWidget(m_up);
    methodButtons->addWidget(m_down);
    methodButtons->addWidget(m_toggleMethod);
    methodButtons->addStretch();
    auto *methodsLayout = new QVBoxLayout(methodsBox);
    methodsLayout->addWidget(m_methods, 1);
    methodsLayout->addLayout(methodButtons);

    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(accountsBox, 1);
    layout->addWidget(methodsBox, 1);
    layout->addWidget(m_message);

    connect(newAccountButton, &QPushButton::clicked, this, &MoneyTab::newAccount);
    connect(m_editAccount, &QPushButton::clicked, this, &MoneyTab::editAccount);
    connect(m_toggleAccount, &QPushButton::clicked, this, &MoneyTab::toggleAccount);
    connect(newMethodButton, &QPushButton::clicked, this, &MoneyTab::newMethod);
    connect(m_editMethod, &QPushButton::clicked, this, &MoneyTab::editMethod);
    connect(m_up, &QPushButton::clicked, this, &MoneyTab::moveMethodUp);
    connect(m_down, &QPushButton::clicked, this, &MoneyTab::moveMethodDown);
    connect(m_toggleMethod, &QPushButton::clicked, this, &MoneyTab::toggleMethod);
    connect(m_accounts, &QTableWidget::itemSelectionChanged, this, &MoneyTab::selectionChanged);
    connect(m_methods, &QTableWidget::itemSelectionChanged, this, &MoneyTab::selectionChanged);
    connect(m_accounts, &QTableWidget::cellDoubleClicked, this, &MoneyTab::editAccount);
    connect(m_methods, &QTableWidget::cellDoubleClicked, this, &MoneyTab::editMethod);
    refresh();
}

void MoneyTab::refresh()
{
    const qint64 keepAccount = ui::selectedRowId(m_accounts);
    const qint64 keepMethod = ui::selectedRowId(m_methods);
    const QList<MoneyAccount> accounts = m_services.money.accounts();
    m_accounts->setRowCount(accounts.size());
    for (int i = 0; i < accounts.size(); ++i) {
        const MoneyAccount &a = accounts.at(i);
        const Currency c = m_services.currencies.currency(a.currency);
        ui::setCell(m_accounts, i, 0, a.name);
        ui::setRowId(m_accounts, i, a.id);
        ui::setCell(m_accounts, i, 1, accountKindName(a.kind));
        ui::setCell(m_accounts, i, 2, a.currency);
        ui::setCell(m_accounts, i, 3, formatAmount(a.openingBalance, c.decimals), true);
        ui::setCell(m_accounts, i, 4, toStoredDate(a.openingDate));
        ui::setCell(m_accounts, i, 5, formatMoney(a.balance, c), true);
        ui::setCell(m_accounts, i, 6, a.active ? T("common.active") : T("common.inactive"));
        if (!a.active)
            ui::greyRow(m_accounts, i);
    }
    m_accounts->resizeColumnsToContents();
    ui::selectRowById(m_accounts, keepAccount);

    const QList<PaymentMethod> methods = m_services.money.methods();
    m_methods->setRowCount(methods.size());
    for (int i = 0; i < methods.size(); ++i) {
        const PaymentMethod &m = methods.at(i);
        ui::setCell(m_methods, i, 0, m.name);
        ui::setRowId(m_methods, i, m.id);
        ui::setCell(m_methods, i, 1, methodTypeName(m.type));
        ui::setCell(m_methods, i, 2, m.type == MethodType::Cash ? T("paymentMethods.anyCashCurrency") : m.currency);
        ui::setCell(m_methods, i, 3, m.type == MethodType::Cash ? T("paymentMethods.itsDrawer") : m.accountName);
        ui::setCell(m_methods, i, 4, formatPercent(m.fee), true);
        ui::setCell(m_methods, i, 5, m.active ? T("common.active") : T("common.inactive"));
        if (!m.active)
            ui::greyRow(m_methods, i);
    }
    m_methods->resizeColumnsToContents();
    ui::selectRowById(m_methods, keepMethod);
    selectionChanged();
}

void MoneyTab::selectionChanged()
{
    const qint64 account = ui::selectedRowId(m_accounts);
    m_editAccount->setEnabled(account != 0);
    m_toggleAccount->setEnabled(account != 0);
    if (account != 0) {
        const bool active = m_services.money.account(account).active;
        m_toggleAccount->setText(active ? T("common.deactivate") : T("common.activate"));
        m_toggleAccount->setObjectName(active ? QStringLiteral("deactivateAccount") : QStringLiteral("activateAccount"));
        ui::applyButtonVariant(m_toggleAccount);
    }
    const qint64 method = ui::selectedRowId(m_methods);
    m_editMethod->setEnabled(method != 0);
    m_up->setEnabled(method != 0);
    m_down->setEnabled(method != 0);
    m_toggleMethod->setEnabled(method != 0);
    if (method != 0) {
        const bool active = m_services.money.method(method).active;
        m_toggleMethod->setText(active ? T("common.deactivate") : T("common.activate"));
        m_toggleMethod->setObjectName(active ? QStringLiteral("deactivateMethod") : QStringLiteral("activateMethod"));
        ui::applyButtonVariant(m_toggleMethod);
    }
}

void MoneyTab::newAccount()
{
    MoneyAccountDialog dialog(m_services, 0, this);
    if (dialog.exec() == QDialog::Accepted) {
        refresh();
        m_message->showOk(T("moneyAccounts.added"));
    }
}

void MoneyTab::editAccount()
{
    const qint64 id = ui::selectedRowId(m_accounts);
    if (id == 0)
        return;
    MoneyAccountDialog dialog(m_services, id, this);
    if (dialog.exec() == QDialog::Accepted) {
        refresh();
        m_message->showOk(T("common.saved"));
    }
}

void MoneyTab::toggleAccount()
{
    const qint64 id = ui::selectedRowId(m_accounts);
    try {
        m_services.money.setAccountActive(id, !m_services.money.account(id).active);
        refresh();
        m_message->showOk(T("common.saved"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void MoneyTab::newMethod()
{
    PaymentMethodDialog dialog(m_services, 0, this);
    if (dialog.exec() == QDialog::Accepted) {
        refresh();
        m_message->showOk(T("paymentMethods.added"));
    }
}

void MoneyTab::editMethod()
{
    const qint64 id = ui::selectedRowId(m_methods);
    if (id == 0)
        return;
    PaymentMethodDialog dialog(m_services, id, this);
    if (dialog.exec() == QDialog::Accepted) {
        refresh();
        m_message->showOk(T("common.saved"));
    }
}

void MoneyTab::moveMethodUp()
{
    try {
        m_services.money.moveMethod(ui::selectedRowId(m_methods), -1);
        refresh();
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void MoneyTab::moveMethodDown()
{
    try {
        m_services.money.moveMethod(ui::selectedRowId(m_methods), 1);
        refresh();
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void MoneyTab::toggleMethod()
{
    const qint64 id = ui::selectedRowId(m_methods);
    try {
        m_services.money.setMethodActive(id, !m_services.money.method(id).active);
        refresh();
        m_message->showOk(T("common.saved"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

} // namespace sm

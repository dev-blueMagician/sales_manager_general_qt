#include "settingspage.h"

#include "accountdialogs.h"
#include "backuptabs.h"
#include "currenciestab.h"
#include "deliverytabs.h"
#include "error.h"
#include "liststab.h"
#include "moneytab.h"
#include "sellingtab.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QCheckBox>
#include <QDateEdit>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

// --- General -------------------------------------------------------------------------------------------------

GeneralTab::GeneralTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    auto *box = new QGroupBox(T("settings.shop"), this);
    m_shopName = new QLineEdit(box);
    m_shopName->setObjectName(QStringLiteral("shopName"));
    m_address = new QPlainTextEdit(box);
    m_address->setObjectName(QStringLiteral("address"));
    m_address->setTabChangesFocus(true);
    m_address->setFixedHeight(64);
    m_phone = new QLineEdit(box);
    m_phone->setObjectName(QStringLiteral("phone"));
    m_taxNumber = new QLineEdit(box);
    m_taxNumber->setObjectName(QStringLiteral("taxNumber"));
    auto *shopForm = new QFormLayout(box);
    shopForm->addRow(T("settings.shopName"), m_shopName);
    shopForm->addRow(T("settings.address"), m_address);
    shopForm->addRow(T("settings.phone"), m_phone);
    shopForm->addRow(T("settings.taxNumber"), m_taxNumber);

    auto *securityBox = new QGroupBox(T("settings.security"), this);
    m_idleLock = new QSpinBox(securityBox);
    m_idleLock->setObjectName(QStringLiteral("idleLock"));
    m_idleLock->setRange(1, 60);
    m_idleLock->setSuffix(T("settings.minutesSuffix"));
    auto *securityForm = new QFormLayout(securityBox);
    securityForm->addRow(T("settings.idleLock"), m_idleLock);

    auto *productsBox = new QGroupBox(T("settings.productsBox"), this);
    m_autoBarcode = new QCheckBox(T("settings.autoBarcode"), productsBox);
    m_autoBarcode->setObjectName(QStringLiteral("autoBarcode"));
    auto *productsLayout = new QVBoxLayout(productsBox);
    productsLayout->addWidget(m_autoBarcode);
    productsLayout->addWidget(ui::hintLabel(T("settings.autoBarcodeHint"), productsBox));

    auto *buyingBox = new QGroupBox(T("settings.buyingBox"), this);
    m_priceAlert = new ui::NumberEdit(2, buyingBox);
    m_priceAlert->setObjectName(QStringLiteral("priceAlert"));
    m_priceAlert->setMaximumWidth(90);
    QLabel *percent = nullptr;
    QWidget *alertRow = ui::withSuffix(m_priceAlert, &percent, buyingBox);
    percent->setText(T("settings.percentSuffix"));
    auto *buyingForm = new QFormLayout(buyingBox);
    buyingForm->addRow(T("settings.priceAlert"), alertRow);
    buyingForm->addRow(ui::hintLabel(T("settings.priceAlertHint"), buyingBox));

    // FR-F6: nothing on or before the lock date can be entered, voided or reversed.
    auto *booksBox = new QGroupBox(T("settings.booksBox"), this);
    m_lockBooks = new QCheckBox(T("settings.lockBooks"), booksBox);
    m_lockBooks->setObjectName(QStringLiteral("lockBooks"));
    m_lockDate = ui::dateEdit(QStringLiteral("lockDate"), services.clock.today().addDays(-1), booksBox);
    auto *lockRow = new QHBoxLayout;
    lockRow->addWidget(m_lockBooks);
    lockRow->addWidget(m_lockDate);
    lockRow->addStretch();
    auto *booksLayout = new QVBoxLayout(booksBox);
    booksLayout->addLayout(lockRow);
    booksLayout->addWidget(ui::hintLabel(T("settings.lockHint"), booksBox));
    connect(m_lockBooks, &QCheckBox::toggled, m_lockDate, &QWidget::setEnabled);

    m_message = new ui::MessageLine(this);
    auto *save = new QPushButton(T("common.save"), this);
    save->setObjectName(QStringLiteral("save"));
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(save);

    auto *layout = new QVBoxLayout(this);
    auto *columns = new QHBoxLayout;
    auto *leftColumn = new QVBoxLayout;
    leftColumn->addWidget(box);
    leftColumn->addWidget(booksBox);
    leftColumn->addStretch();
    columns->addLayout(leftColumn, 3);
    auto *rightColumn = new QVBoxLayout;
    rightColumn->addWidget(securityBox);
    rightColumn->addWidget(productsBox);
    rightColumn->addWidget(buyingBox);
    rightColumn->addStretch();
    columns->addLayout(rightColumn, 2);
    layout->addLayout(columns);
    layout->addWidget(m_message);
    layout->addLayout(buttons);
    layout->addStretch();

    connect(save, &QPushButton::clicked, this, &GeneralTab::save);
    refresh();
}

void GeneralTab::refresh()
{
    const ShopDetails d = m_services.shop.details();
    m_shopName->setText(d.name);
    m_address->setPlainText(d.address);
    m_phone->setText(d.phone);
    m_taxNumber->setText(d.taxNumber);
    m_idleLock->setValue(d.idleLockMinutes);
    m_autoBarcode->setChecked(m_services.products.autoInStoreBarcode());
    m_priceAlert->setValue(m_services.purchases.priceAlertThreshold());
    const QDate locked = m_services.books.lockedUpTo();
    m_lockBooks->setChecked(locked.isValid());
    m_lockDate->setEnabled(locked.isValid());
    m_lockDate->setMaximumDate(m_services.clock.today());
    m_lockDate->setDate(locked.isValid() ? locked : m_services.clock.today().addDays(-1));
}

void GeneralTab::save()
{
    ShopDetails d;
    d.name = m_shopName->text();
    d.address = m_address->toPlainText();
    d.phone = m_phone->text();
    d.taxNumber = m_taxNumber->text();
    d.idleLockMinutes = m_idleLock->value();
    qint64 alert = 0;
    if (!m_priceAlert->value(&alert, false)) {
        m_message->showError(T("settings.priceAlertInvalid"));
        ui::focusField(this, QStringLiteral("priceAlert"));
        return;
    }
    try {
        m_services.shop.save(d);
        if (m_autoBarcode->isChecked() != m_services.products.autoInStoreBarcode())
            m_services.products.setAutoInStoreBarcode(m_autoBarcode->isChecked());
        if (alert != m_services.purchases.priceAlertThreshold())
            m_services.purchases.setPriceAlertThreshold(alert);
        const QDate lock = m_lockBooks->isChecked() ? m_lockDate->date() : QDate();
        if (lock != m_services.books.lockedUpTo())
            m_services.books.setLockedUpTo(lock);
        m_message->showOk(T("common.saved"));
        refresh();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Users ---------------------------------------------------------------------------------------------------

UsersTab::UsersTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("users"));
    ui::setUpTable(m_table, {T("users.username"), T("users.role"), T("users.status"), T("users.lastSignIn")});

    auto *add = new QPushButton(T("users.addButton"), this);
    add->setObjectName(QStringLiteral("newUser"));
    m_role = new QPushButton(T("users.makeAdmin"), this);
    m_role->setObjectName(QStringLiteral("changeRole"));
    m_password = new QPushButton(T("users.setPasswordButton"), this);
    m_password->setObjectName(QStringLiteral("setPassword"));
    m_active = new QPushButton(T("users.deactivate"), this);
    m_active->setObjectName(QStringLiteral("deactivateUser"));
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(add);
    buttons->addWidget(m_role);
    buttons->addWidget(m_password);
    buttons->addWidget(m_active);
    buttons->addStretch();

    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_table, 1);
    layout->addLayout(buttons);
    layout->addWidget(ui::hintLabel(T("users.roleHint"), this));
    layout->addWidget(m_message);

    connect(add, &QPushButton::clicked, this, &UsersTab::addUser);
    connect(m_role, &QPushButton::clicked, this, &UsersTab::changeRole);
    connect(m_password, &QPushButton::clicked, this, &UsersTab::setPassword);
    connect(m_active, &QPushButton::clicked, this, &UsersTab::toggleActive);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &UsersTab::selectionChanged);
    refresh();
}

void UsersTab::refresh()
{
    const qint64 keep = selectedId();
    const QList<User> users = m_services.accounts.users();
    m_table->setRowCount(users.size());
    int selectRow = -1;
    for (int i = 0; i < users.size(); ++i) {
        const User &u = users.at(i);
        ui::setCell(m_table, i, 0, u.username);
        m_table->item(i, 0)->setData(Qt::UserRole, u.id);
        ui::setCell(m_table, i, 1, roleName(u.role));
        ui::setCell(m_table, i, 2, u.active ? T("common.active") : T("common.inactive"));
        ui::setCell(m_table, i, 3,
                    u.lastSignIn.isValid() ? u.lastSignIn.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"))
                                           : T("users.never"));
        if (u.id == keep)
            selectRow = i;
    }
    m_table->resizeColumnsToContents();
    if (selectRow >= 0)
        m_table->selectRow(selectRow);
    selectionChanged();
}

qint64 UsersTab::selectedId() const
{
    const QList<QTableWidgetItem *> items = m_table->selectedItems();
    if (items.isEmpty())
        return 0;
    const QTableWidgetItem *first = m_table->item(items.first()->row(), 0);
    return first ? first->data(Qt::UserRole).toLongLong() : 0;
}

void UsersTab::selectionChanged()
{
    const qint64 id = selectedId();
    m_role->setEnabled(id != 0);
    m_password->setEnabled(id != 0);
    m_active->setEnabled(id != 0);
    if (id == 0)
        return;
    try {
        const User u = m_services.accounts.user(id);
        m_role->setText(u.isAdmin() ? T("users.makeClerk") : T("users.makeAdmin"));
        m_active->setText(u.active ? T("users.deactivate") : T("users.activate"));
        m_active->setObjectName(u.active ? QStringLiteral("deactivateUser") : QStringLiteral("activateUser"));
        ui::applyButtonVariant(m_active);
    } catch (const Error &) {
    }
}

void UsersTab::addUser()
{
    AddUserDialog dialog(m_services, this);
    if (dialog.exec() == QDialog::Accepted) {
        refresh();
        m_message->showOk(T("users.added"));
    }
}

void UsersTab::changeRole()
{
    const qint64 id = selectedId();
    if (id == 0)
        return;
    try {
        const User u = m_services.accounts.user(id);
        m_services.accounts.setRole(id, u.isAdmin() ? Role::Clerk : Role::Admin);
        refresh();
        m_message->showOk(T("users.roleChanged"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void UsersTab::setPassword()
{
    const qint64 id = selectedId();
    if (id == 0)
        return;
    try {
        SetPasswordDialog dialog(m_services, m_services.accounts.user(id), this);
        if (dialog.exec() == QDialog::Accepted)
            m_message->showOk(T("users.passwordSet"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void UsersTab::toggleActive()
{
    const qint64 id = selectedId();
    if (id == 0)
        return;
    try {
        const User u = m_services.accounts.user(id);
        if (u.active && !ui::confirm(this, T("users.deactivateConfirm").arg(u.username)))
            return;
        m_services.accounts.setActive(id, !u.active);
        refresh();
        m_message->showOk(u.active ? T("users.deactivated") : T("users.activated"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

// --- The page ------------------------------------------------------------------------------------------------

SettingsPage::SettingsPage(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    setObjectName(QStringLiteral("settingsPage"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 12, 22, 10);
    layout->addWidget(ui::headingLabel(T("pages.settings"), this));
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("settingsTabs"));
    m_tabs->addTab(new GeneralTab(services, m_tabs), T("settings.generalTab"));
    m_tabs->addTab(new UsersTab(services, m_tabs), T("settings.usersTab"));
    m_tabs->addTab(new CurrenciesTab(services, m_tabs), T("settings.currenciesTab"));
    m_tabs->addTab(new MoneyTab(services, m_tabs), T("settings.moneyTab"));
    m_tabs->addTab(new ListsTab(services, m_tabs), T("settings.listsTab"));
    m_tabs->addTab(new SellingTab(services, m_tabs), T("settings.sellingTab"));
    m_tabs->addTab(new CouriersTab(services, m_tabs), T("settings.couriersTab"));
    m_tabs->addTab(new BackupTab(services, m_tabs), T("settings.backupTab"));
    m_tabs->addTab(new AuditTab(services, m_tabs), T("settings.auditTab"));
    layout->addWidget(m_tabs, 1);
    connect(m_tabs, &QTabWidget::currentChanged, this, &SettingsPage::refresh);
}

void SettingsPage::refresh()
{
    if (QWidget *tab = m_tabs->currentWidget())
        QMetaObject::invokeMethod(tab, "refresh");
}

} // namespace sm

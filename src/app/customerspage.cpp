#include "customerspage.h"

#include "customermoneytabs.h"
#include "error.h"
#include "money.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

QString customerBalanceText(Services &services, qint64 balance, qint64 overdue)
{
    const int decimals = services.currencies.home().decimals;
    if (balance > 0)
        return (overdue > 0 ? T("customerPage.owesOverdue") : T("customerPage.owes")).arg(formatAmount(balance, decimals));
    if (balance < 0)
        return T("customerPage.inCredit").arg(formatAmount(-balance, decimals));
    return QString();
}

// --- The form ----------------------------------------------------------------------------------------------------

CustomerForm::CustomerForm(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const auto box = [this](const char *name) {
        auto *edit = new QLineEdit(this);
        edit->setObjectName(QString::fromLatin1(name));
        return edit;
    };
    m_name = box("name");
    m_phone = box("phone");
    m_email = box("email");
    m_address = box("address");
    m_taxNumber = box("taxNumber");
    m_terms = box("paymentTerms");
    m_terms->setMaximumWidth(90);
    m_limit = new ui::NumberEdit(services.currencies.home().decimals, this);
    m_limit->setObjectName(QStringLiteral("creditLimit"));
    m_limit->setMaximumWidth(120);
    m_limit->setPlaceholderText(T("customerPage.noLimit"));
    m_notes = box("notes");
    auto *contactRow = new QHBoxLayout;
    contactRow->addWidget(m_phone, 1);
    contactRow->addWidget(ui::plainLabel(T("customers.email"), this));
    contactRow->addWidget(m_email, 2);
    auto *creditRow = new QHBoxLayout;
    creditRow->addWidget(m_terms);
    creditRow->addWidget(ui::plainLabel(T("customerPage.days"), this));
    creditRow->addSpacing(16);
    creditRow->addWidget(ui::plainLabel(T("customers.creditLimit"), this));
    QLabel *limitCurrency = nullptr;
    creditRow->addWidget(ui::withSuffix(m_limit, &limitCurrency, this));
    limitCurrency->setText(services.currencies.homeCode());
    creditRow->addStretch();
    auto *form = new QFormLayout(this);
    form->setContentsMargins(0, 0, 0, 0);
    form->addRow(T("customers.name"), m_name);
    form->addRow(T("customers.phone"), contactRow);
    form->addRow(T("customers.address"), m_address);
    form->addRow(T("customers.taxNumber"), m_taxNumber);
    form->addRow(T("customers.paymentTerms"), creditRow);
    form->addRow(T("customers.notes"), m_notes);
    clear();
}

void CustomerForm::clear()
{
    for (QLineEdit *e : {m_name, m_phone, m_email, m_address, m_taxNumber, m_terms, m_notes})
        e->clear();
    m_limit->clear();
    m_terms->setPlaceholderText(T("customerPage.shopTerms").arg(m_services.customers.defaultPaymentTerms()));
    for (QWidget *w : findChildren<QWidget *>())
        ui::markField(w, false);
}

void CustomerForm::setCustomer(const Customer &c)
{
    clear();
    m_name->setText(c.name);
    m_phone->setText(c.phone);
    m_email->setText(c.email);
    m_address->setText(c.address);
    m_taxNumber->setText(c.taxNumber);
    if (c.paymentTerms >= 0)
        m_terms->setText(QString::number(c.paymentTerms));
    if (c.creditLimit >= 0)
        m_limit->setValue(c.creditLimit);
    m_notes->setText(c.notes);
}

Customer CustomerForm::customer(const Customer &base) const
{
    Customer c = base;
    c.name = m_name->text();
    c.phone = m_phone->text();
    c.email = m_email->text();
    c.address = m_address->text();
    c.taxNumber = m_taxNumber->text();
    c.notes = m_notes->text();
    c.paymentTerms = -1;
    const QString terms = m_terms->text().trimmed();
    if (!terms.isEmpty()) {
        bool ok = false;
        c.paymentTerms = terms.toInt(&ok);
        if (!ok)
            throw Error(T("customers.termsInvalid"), QStringLiteral("paymentTerms"));
    }
    c.creditLimit = -1;
    if (!m_limit->text().trimmed().isEmpty() && (!m_limit->value(&c.creditLimit, false) || c.creditLimit < 0))
        throw Error(T("customers.limitInvalid"), QStringLiteral("creditLimit"));
    return c;
}

// --- The dialog --------------------------------------------------------------------------------------------------

CustomerDialog::CustomerDialog(Services &services, const QString &typed, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
{
    setWindowTitle(T("customerPage.newTitle"));
    m_form = new CustomerForm(services, this);
    Customer start;
    const QString text = typed.trimmed();
    int digits = 0;
    for (const QChar c : text)
        digits += c.isDigit() ? 1 : 0;
    if (digits * 2 > text.size())
        start.phone = text;
    else
        start.name = text;
    m_form->setCustomer(start);
    m_message = new ui::MessageLine(this);
    auto *cancel = ui::button(T("common.cancel"), QStringLiteral("close"), this);
    auto *saveButton = ui::button(T("customerPage.add"), QStringLiteral("saveCustomer"), this);
    saveButton->setDefault(true);
    auto *row = new QHBoxLayout;
    row->addStretch();
    row->addWidget(cancel);
    row->addWidget(saveButton);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(ui::titleLabel(T("customerPage.newTitle"), this));
    layout->addWidget(m_form);
    layout->addWidget(ui::hintLabel(T("customerPage.hint"), this));
    layout->addWidget(m_message);
    layout->addLayout(row);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(saveButton, &QPushButton::clicked, this, &CustomerDialog::save);
    resize(560, sizeHint().height());
}

void CustomerDialog::save()
{
    try {
        m_id = m_services.customers.save(m_form->customer(Customer()));
        accept();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- The page ----------------------------------------------------------------------------------------------------

CustomersPage::CustomersPage(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    setObjectName(QStringLiteral("customersPage"));
    m_search = new QLineEdit(this);
    m_search->setObjectName(QStringLiteral("customerFilter"));
    m_search->setPlaceholderText(T("customerPage.searchPlaceholder"));
    m_search->setClearButtonEnabled(true);
    m_showInactive = new QCheckBox(T("customerPage.showInactive"), this);
    m_showInactive->setObjectName(QStringLiteral("showInactive"));
    m_balanceFilter = new QComboBox(this);
    m_balanceFilter->setObjectName(QStringLiteral("balanceFilter"));
    m_balanceFilter->addItem(T("customerPage.anyBalance"), int(BalanceFilter::Any));
    m_balanceFilter->addItem(T("customerPage.filterOwes"), int(BalanceFilter::Owes));
    m_balanceFilter->addItem(T("customerPage.filterOverdue"), int(BalanceFilter::Overdue));
    m_balanceFilter->addItem(T("customerPage.filterCredit"), int(BalanceFilter::HasCredit));
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("customers"));
    ui::setUpTable(m_table, {T("customers.name"), T("customers.phone"), T("customerPage.balance")});
    ui::stretchColumn(m_table, 0);
    auto *newButton = ui::button(T("customerPage.new"), QStringLiteral("newCustomer"), this);
    auto *filters = new QHBoxLayout;
    filters->addWidget(m_showInactive);
    filters->addStretch();
    filters->addWidget(m_balanceFilter);
    auto *left = new QVBoxLayout;
    left->setContentsMargins(0, 0, 0, 0);
    left->addWidget(m_search);
    left->addLayout(filters);
    left->addWidget(m_table, 1);
    left->addWidget(newButton, 0, Qt::AlignLeft);
    auto *leftPanel = new QWidget(this);
    leftPanel->setLayout(left);
    leftPanel->setFixedWidth(330);

    m_message = new ui::MessageLine(this);
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("customerTabs"));
    auto *details = new QWidget(m_tabs);
    m_form = new CustomerForm(services, details);
    auto *saveButton = ui::button(T("common.save"), QStringLiteral("save"), details);
    m_toggle = ui::button(T("common.deactivate"), QStringLiteral("deactivateCustomer"), details);
    m_erase = ui::button(T("customerPage.erase"), QStringLiteral("eraseCustomer"), details);
    m_erase->setVisible(services.accounts.isAdmin());
    auto *detailButtons = new QHBoxLayout;
    detailButtons->addWidget(saveButton);
    detailButtons->addStretch();
    detailButtons->addWidget(m_toggle);
    detailButtons->addWidget(m_erase);
    auto *detailsLayout = new QVBoxLayout(details);
    detailsLayout->addWidget(m_form);
    detailsLayout->addWidget(ui::hintLabel(T("customerPage.hint"), details));
    detailsLayout->addStretch();
    detailsLayout->addLayout(detailButtons);
    m_tabs->addTab(details, T("customerPage.detailsTab"));

    auto *history = new QWidget(m_tabs);
    m_summary = ui::plainLabel(QString(), history);
    m_summary->setObjectName(QStringLiteral("summary"));
    m_summary->setWordWrap(true);
    m_account = ui::plainLabel(QString(), history);
    m_account->setObjectName(QStringLiteral("account"));
    m_account->setWordWrap(true);
    m_history = new QTableWidget(history);
    m_history->setObjectName(QStringLiteral("history"));
    ui::setUpTable(m_history, {T("customerPage.date"), T("customerPage.what"), T("customerPage.number"),
                               T("customerPage.amount"), T("customerPage.stillOwed")});
    auto *historyLayout = new QVBoxLayout(history);
    historyLayout->addWidget(m_account);
    historyLayout->addWidget(m_summary);
    historyLayout->addWidget(m_history, 1);
    m_tabs->addTab(history, T("customerPage.historyTab"));
    m_payments = new CustomerPaymentsTab(services, m_message, m_tabs);
    m_payments->setObjectName(QStringLiteral("customerPayments"));
    m_tabs->addTab(m_payments, T("customerPage.paymentsTab"));
    m_credit = new CustomerCreditTab(services, m_message, m_tabs);
    m_credit->setObjectName(QStringLiteral("customerCredit"));
    m_tabs->addTab(m_credit, T("customerPage.creditTab"));
    if (services.accounts.isAdmin()) {
        m_statement = new CustomerStatementTab(services, m_message, m_tabs);
        m_statement->setObjectName(QStringLiteral("customerStatement"));
        m_tabs->addTab(m_statement, T("customerPage.statementTab"));
    }

    auto *right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->addWidget(m_tabs, 1);
    right->addWidget(m_message);
    auto *columns = new QHBoxLayout;
    columns->addWidget(leftPanel);
    columns->addLayout(right, 1);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 12, 22, 10);
    layout->addWidget(ui::headingLabel(T("pages.customers"), this));
    layout->addLayout(columns, 1);

    connect(m_search, &QLineEdit::textChanged, this, &CustomersPage::filterChanged);
    connect(m_showInactive, &QCheckBox::toggled, this, &CustomersPage::filterChanged);
    connect(m_balanceFilter, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this,
            &CustomersPage::filterChanged);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &CustomersPage::customerChosen);
    connect(newButton, &QPushButton::clicked, this, &CustomersPage::newCustomer);
    connect(saveButton, &QPushButton::clicked, this, &CustomersPage::save);
    connect(m_toggle, &QPushButton::clicked, this, &CustomersPage::toggleActive);
    connect(m_erase, &QPushButton::clicked, this, &CustomersPage::erase);
    connect(m_payments, &CustomerPaymentsTab::paymentsChanged, this, [this]() {
        filterChanged();
        showHistory();
    });
    connect(m_credit, &CustomerCreditTab::creditChanged, this, [this]() {
        filterChanged();
        showHistory();
    });

    filterChanged();
    if (m_table->rowCount() > 0)
        showCustomer(ui::rowId(m_table, 0));
    else
        newCustomer();
}

void CustomersPage::refresh()
{
    filterChanged();
    m_payments->refresh();
    m_credit->refresh();
    if (m_id != 0)
        showCustomer(m_id);
}

void CustomersPage::filterChanged()
{
    const QList<CustomerRow> rows = m_services.customers.customers(
        m_search->text(), m_showInactive->isChecked(), BalanceFilter(m_balanceFilter->currentData().toInt()));
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        const CustomerRow &r = rows.at(i);
        ui::setCell(m_table, i, 0, r.customer.name);
        ui::setRowId(m_table, i, r.customer.id);
        ui::setCell(m_table, i, 1, r.customer.phone);
        ui::setCell(m_table, i, 2, customerBalanceText(m_services, r.balance, r.overdue), true);
        // Sorted by the balance: credit below what is owed, and no balance last either way (NFR-12).
        if (r.balance != 0)
            ui::setSortValue(m_table, i, 2, r.balance);
        if (r.overdue > 0)
            m_table->item(i, 2)->setForeground(ui::themeColor(QStringLiteral("danger")));
        else if (r.balance < 0)
            m_table->item(i, 2)->setForeground(ui::themeColor(QStringLiteral("success")));
        if (!r.customer.active)
            ui::greyRow(m_table, i);
    }
    ui::selectRowById(m_table, m_id);
    m_table->blockSignals(blocked);
}

void CustomersPage::customerChosen()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id != 0 && id != m_id)
        showCustomer(id);
}

void CustomersPage::showCustomer(qint64 id)
{
    Customer c;
    try {
        c = m_services.customers.customer(id);
    } catch (const Error &e) {
        m_message->showError(e.message());
        return;
    }
    m_id = id;
    m_form->setCustomer(c);
    m_toggle->setText(c.active ? T("common.deactivate") : T("common.activate"));
    m_toggle->setObjectName(c.active ? QStringLiteral("deactivateCustomer") : QStringLiteral("activateCustomer"));
    ui::applyButtonVariant(m_toggle);
    m_toggle->setEnabled(true);
    m_erase->setEnabled(true);
    for (int i = 1; i < m_tabs->count(); ++i)
        m_tabs->setTabEnabled(i, true);
    ui::selectRowById(m_table, id);
    showHistory();
    m_payments->setCustomer(id);
    m_credit->setCustomer(id);
    if (m_statement)
        m_statement->setCustomer(id);
}

void CustomersPage::showHistory()
{
    const CustomerHistory h = m_services.customers.history(m_id);
    const Currency home = m_services.currencies.home();
    m_summary->setText(T("customerPage.summary")
                           .arg(formatMoney(h.totalSpent, home),
                                h.lastVisit.isValid() ? toStoredDate(h.lastVisit) : T("customerPage.never")));

    // FR-K8: the balance either way, since when they owe and what is overdue, and the credit limit.
    QStringList account;
    const qint64 balance = h.balance();
    if (balance > 0) {
        account << T("customerPage.accountOwes").arg(formatMoney(balance, home), toStoredDate(h.owingSince));
        account << (h.overdue > 0 ? T("customerPage.accountOverdue").arg(formatMoney(h.overdue, home))
                                  : T("customerPage.accountNotOverdue"));
    } else if (balance < 0) {
        account << T("customerPage.accountCredit").arg(formatMoney(-balance, home));
    } else {
        account << T("customerPage.accountClear");
    }
    Customer c;
    try {
        c = m_services.customers.customer(m_id);
    } catch (const Error &) {
    }
    account << (c.creditLimit >= 0 ? T("customerPage.accountLimit").arg(formatMoney(c.creditLimit, home))
                                   : T("customerPage.accountNoLimit"));
    account << T("customerPage.accountTerms", m_services.customers.paymentTerms(c));
    m_account->setText(account.join(QLatin1Char(' ')));
    ui::setStyleProperty(m_account, "kind", h.overdue > 0 ? QStringLiteral("danger") : QString());
    m_history->setRowCount(h.rows.size());
    for (int i = 0; i < h.rows.size(); ++i) {
        const CustomerHistoryRow &r = h.rows.at(i);
        ui::setCell(m_history, i, 0, toStoredDate(r.date));
        ui::setRowId(m_history, i, r.documentId);
        QString what = T("customerPage.return");
        if (r.kind == QLatin1String("sale"))
            what = T("customerPage.sale");
        else if (r.kind == QLatin1String("payment"))
            what = T("customerPage.payment");
        else if (r.kind == QLatin1String("delivery"))
            what = T("customerPage.collected");
        else if (r.kind == QLatin1String("payback"))
            what = T("customerPage.paidBack");
        ui::setCell(m_history, i, 1, what);
        ui::setCell(m_history, i, 2, r.number);
        ui::setCell(m_history, i, 3, formatAmount(r.amount, home.decimals), true);
        ui::setCell(m_history, i, 4, r.outstanding > 0 ? formatAmount(r.outstanding, home.decimals) : QString(), true);
        if (r.voided)
            ui::greyRow(m_history, i);
    }
    m_history->resizeColumnsToContents();
}

void CustomersPage::newCustomer()
{
    m_id = 0;
    m_table->clearSelection();
    m_form->clear();
    m_toggle->setEnabled(false);
    m_erase->setEnabled(false);
    m_tabs->setCurrentIndex(0);
    for (int i = 1; i < m_tabs->count(); ++i)
        m_tabs->setTabEnabled(i, false);
    m_payments->setCustomer(0);
    m_credit->setCustomer(0);
    if (m_statement)
        m_statement->setCustomer(0);
    m_summary->clear();
    m_account->clear();
    m_history->setRowCount(0);
    m_message->clearMessage();
    if (QWidget *name = m_form->findChild<QWidget *>(QStringLiteral("name")))
        name->setFocus();
}

void CustomersPage::save()
{
    try {
        Customer base;
        if (m_id != 0)
            base = m_services.customers.customer(m_id);
        const bool adding = m_id == 0;
        const qint64 id = m_services.customers.save(m_form->customer(base));
        m_id = id;
        filterChanged();
        showCustomer(id);
        m_message->showOk(adding ? T("customerPage.added") : T("common.saved"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void CustomersPage::toggleActive()
{
    if (m_id == 0)
        return;
    try {
        const Customer c = m_services.customers.customer(m_id);
        m_services.customers.setActive(m_id, !c.active);
        filterChanged();
        showCustomer(m_id);
        m_message->showOk(c.active ? T("customerPage.deactivated") : T("customerPage.activated"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void CustomersPage::erase()
{
    if (m_id == 0)
        return;
    try {
        const Customer c = m_services.customers.customer(m_id);
        if (!ui::confirm(this, T("customerPage.eraseConfirm").arg(c.displayName())))
            return;
        m_services.customers.erase(m_id);
        m_message->showOk(T("customerPage.erased"));
        filterChanged();
        newCustomer();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

} // namespace sm

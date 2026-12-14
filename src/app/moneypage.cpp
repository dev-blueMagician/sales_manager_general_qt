#include "moneypage.h"

#include "csv.h"
#include "error.h"
#include "money.h"
#include "reportview.h"
#include "services.h"
#include "stocktabs.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QComboBox>
#include <QDateEdit>
#include <QDir>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

QString accountTitle(const MoneyAccount &a)
{
    return a.name.contains(a.currency) ? a.name : QStringLiteral("%1 (%2)").arg(a.name, a.currency);
}

// Fills a list with the active money accounts, keeping the one chosen; only `onlyId` when it isn't 0.
void fillAccounts(QComboBox *combo, Services &services, qint64 onlyId = 0)
{
    ui::limitComboWidth(combo);
    const qint64 keep = combo->currentData().toLongLong();
    const bool blocked = combo->blockSignals(true);
    combo->clear();
    for (const MoneyAccount &a : services.money.accounts(true)) {
        if (onlyId == 0 || a.id == onlyId)
            combo->addItem(accountTitle(a), a.id);
    }
    combo->setCurrentIndex(qMax(0, ui::indexOfData(combo, keep)));
    combo->blockSignals(blocked);
}

QDate monthsBack(const QDate &today, int months)
{
    return QDate(today.year(), today.month(), 1).addMonths(-months);
}

} // namespace

// --- Accounts ----------------------------------------------------------------------------------------------------

AccountsTab::AccountsTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    m_accounts = new QTableWidget(this);
    m_accounts->setObjectName(QStringLiteral("accounts"));
    ui::setUpTable(m_accounts, {T("accountsTab.account"), T("accountsTab.balance")});
    ui::stretchColumn(m_accounts, 0);
    auto *left = new QVBoxLayout;
    left->setContentsMargins(0, 0, 0, 0);
    left->addWidget(m_accounts, 1);
    left->addWidget(ui::hintLabel(T("accountsTab.hint"), this));
    auto *leftPanel = new QWidget(this);
    leftPanel->setLayout(left);
    leftPanel->setFixedWidth(300);

    m_title = ui::titleLabel(QString(), this);
    m_title->setObjectName(QStringLiteral("accountTitle"));
    const QDate today = services.clock.today();
    m_from = ui::dateEdit(QStringLiteral("from"), monthsBack(today, 1), this);
    m_to = ui::dateEdit(QStringLiteral("to"), today, this);
    auto *show = ui::button(T("accountsTab.show"), QStringLiteral("showEntries"), this);
    auto *csvButton = ui::button(T("csv.save"), QStringLiteral("saveCsv"), this);
    auto *filters = new QHBoxLayout;
    filters->addWidget(ui::plainLabel(T("movements.from"), this));
    filters->addWidget(m_from);
    filters->addWidget(ui::plainLabel(T("movements.to"), this));
    filters->addWidget(m_to);
    filters->addWidget(show);
    filters->addStretch();
    filters->addWidget(csvButton);
    m_message = new ui::MessageLine(this);
    ui::addPrintButtons(filters, this, QStringLiteral("History"), services, m_message, [this]() {
        ReportOptions o;
        o.accountId = m_id;
        o.period.from = m_from->date();
        o.period.to = m_to->date();
        return m_services.reports.build(ReportId::AccountHistory, o);
    });
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("entries"));
    ui::setUpTable(m_table, {T("accountsTab.date"), T("accountsTab.what"), T("accountsTab.document"),
                             T("accountsTab.note"), T("accountsTab.in"), T("accountsTab.out"),
                             T("accountsTab.balanceAfter"), T("accountsTab.by")});
    ui::keepOrder(m_table);
    auto *right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->addWidget(m_title);
    right->addLayout(filters);
    right->addWidget(m_table, 1);
    right->addWidget(m_message);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addWidget(leftPanel);
    layout->addLayout(right, 1);

    connect(m_accounts, &QTableWidget::itemSelectionChanged, this, &AccountsTab::accountChosen);
    connect(show, &QPushButton::clicked, this, &AccountsTab::showEntries);
    connect(csvButton, &QPushButton::clicked, this, &AccountsTab::saveCsv);
    refresh();
}

void AccountsTab::refresh()
{
    const QList<MoneyAccount> list = m_services.money.accounts();
    const bool blocked = m_accounts->blockSignals(true);
    m_accounts->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const MoneyAccount &a = list.at(i);
        ui::setCell(m_accounts, i, 0, accountTitle(a));
        ui::setRowId(m_accounts, i, a.id);
        ui::setCell(m_accounts, i, 1, formatAmount(a.balance, m_services.currencies.currency(a.currency).decimals), true);
        if (a.balance < 0)
            m_accounts->item(i, 1)->setForeground(ui::themeColor(QStringLiteral("danger")));
        if (!a.active)
            ui::greyRow(m_accounts, i);
    }
    if (m_id == 0 && !list.isEmpty())
        m_id = list.first().id;
    ui::selectRowById(m_accounts, m_id);
    m_accounts->blockSignals(blocked);
    showEntries();
}

void AccountsTab::accountChosen()
{
    const qint64 id = ui::selectedRowId(m_accounts);
    if (id != 0 && id != m_id) {
        m_id = id;
        showEntries();
    }
}

void AccountsTab::showEntries()
{
    if (m_id == 0)
        return;
    if (m_from->date() > m_to->date()) {
        m_message->showError(T("supplierPage.datesBackwards"));
        ui::focusField(this, QStringLiteral("from"));
        return;
    }
    const MoneyAccount a = m_services.money.account(m_id);
    const Currency c = m_services.currencies.currency(a.currency);
    m_title->setText(T("accountsTab.title").arg(accountTitle(a), formatMoneyCode(a.balance, c)));
    m_entries = m_services.money.entries(m_id, m_from->date(), m_to->date());
    const qint64 opening = m_services.money.balanceAt(m_id, m_from->date().addDays(-1));
    m_table->setRowCount(m_entries.size() + 1);
    ui::setCell(m_table, 0, 0, toStoredDate(m_from->date()));
    ui::setCell(m_table, 0, 1, T("accountsTab.broughtForward"));
    for (int col = 2; col < 6; ++col)
        ui::setCell(m_table, 0, col, QString());
    ui::setCell(m_table, 0, 6, formatAmount(opening, c.decimals), true);
    ui::setCell(m_table, 0, 7, QString());
    for (int i = 0; i < m_entries.size(); ++i) {
        const AccountEntry &e = m_entries.at(i);
        const int row = i + 1;
        ui::setCell(m_table, row, 0, toStoredDate(e.date));
        ui::setRowId(m_table, row, e.id);
        QString what = entryKindName(e.kind);
        if (e.reversesId != 0)
            what = T("accountsTab.reversal").arg(what);
        ui::setCell(m_table, row, 1, what);
        ui::setCell(m_table, row, 2, e.documentNumber);
        ui::setCell(m_table, row, 3, e.note);
        ui::setCell(m_table, row, 4, e.amount > 0 ? formatAmount(e.amount, c.decimals) : QString(), true);
        ui::setCell(m_table, row, 5, e.amount < 0 ? formatAmount(-e.amount, c.decimals) : QString(), true);
        ui::setCell(m_table, row, 6, formatAmount(e.balanceAfter, c.decimals), true);
        ui::setCell(m_table, row, 7, e.username);
    }
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_message->clearMessage();
}

void AccountsTab::saveCsv()
{
    if (m_id == 0)
        return;
    showEntries();
    const MoneyAccount a = m_services.money.account(m_id);
    const Currency c = m_services.currencies.currency(a.currency);
    const QString path = askCsvPath(this, QStringLiteral("account-%1.csv").arg(toStoredDate(m_to->date())));
    if (path.isEmpty())
        return;
    QList<QStringList> rows;
    rows << QStringList{T("accountsTab.date"), T("accountsTab.what"), T("accountsTab.document"), T("accountsTab.note"),
                        T("accountsTab.in"), T("accountsTab.out"), T("accountsTab.balanceAfter"), T("accountsTab.by")};
    rows << QStringList{toStoredDate(m_from->date()), T("accountsTab.broughtForward"), QString(), accountTitle(a),
                        QString(), QString(),
                        formatAmount(m_services.money.balanceAt(m_id, m_from->date().addDays(-1)), c.decimals), QString()};
    for (const AccountEntry &e : m_entries) {
        QString what = entryKindName(e.kind);
        if (e.reversesId != 0)
            what = T("accountsTab.reversal").arg(what);
        rows << QStringList{toStoredDate(e.date), what, e.documentNumber, e.note,
                            e.amount > 0 ? formatAmount(e.amount, c.decimals) : QString(),
                            e.amount < 0 ? formatAmount(-e.amount, c.decimals) : QString(),
                            formatAmount(e.balanceAfter, c.decimals), e.username};
    }
    try {
        csv::writeFile(path, rows);
        m_message->showOk(T("csv.saved").arg(QDir::toNativeSeparators(path)));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

// --- Expenses ----------------------------------------------------------------------------------------------------

ExpensesTab::ExpensesTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const bool admin = services.accounts.isAdmin();
    auto *formBox = new QGroupBox(T("expensesTab.newTitle"), this);
    m_date = ui::dateEdit(QStringLiteral("date"), services.clock.today(), formBox);
    m_category = new QComboBox(formBox);
    m_category->setObjectName(QStringLiteral("category"));
    ui::limitComboWidth(m_category);
    m_description = new QLineEdit(formBox);
    m_description->setObjectName(QStringLiteral("description"));
    m_account = new QComboBox(formBox);
    m_account->setObjectName(QStringLiteral("account"));
    m_amount = new ui::NumberEdit(2, formBox);
    m_amount->setObjectName(QStringLiteral("amount"));
    m_rate = new QLineEdit(formBox);
    m_rate->setObjectName(QStringLiteral("rate"));
    m_rate->setPlaceholderText(T("customerPayments.dayRate"));
    m_rateLabel = ui::plainLabel(T("expensesTab.rate"), formBox);
    m_supplier = new QComboBox(formBox);
    m_supplier->setObjectName(QStringLiteral("supplier"));
    ui::limitComboWidth(m_supplier);
    m_reference = new QLineEdit(formBox);
    m_reference->setObjectName(QStringLiteral("reference"));
    m_preview = ui::hintLabel(QString(), formBox);
    m_preview->setObjectName(QStringLiteral("expensePreview"));
    m_preview->setWordWrap(true);
    auto *record = ui::button(T("expensesTab.record"), QStringLiteral("recordExpense"), formBox);
    auto *form = new QFormLayout;
    auto *dateLabel = ui::plainLabel(T("expensesTab.date"), formBox);
    form->addRow(dateLabel, m_date);
    form->addRow(T("expensesTab.category"), m_category);
    form->addRow(T("expensesTab.description"), m_description);
    form->addRow(T("expensesTab.paidFrom"), m_account);
    form->addRow(T("expensesTab.amount"), ui::withSuffix(m_amount, &m_amountCurrency, formBox));
    form->addRow(m_rateLabel, m_rate);
    auto *supplierLabel = ui::plainLabel(T("expensesTab.supplier"), formBox);
    form->addRow(supplierLabel, m_supplier);
    form->addRow(T("expensesTab.reference"), m_reference);
    auto *formLayout = new QVBoxLayout(formBox);
    formLayout->addLayout(form);
    formLayout->addWidget(m_preview);
    formLayout->addStretch();
    formLayout->addWidget(record, 0, Qt::AlignRight);
    formBox->setFixedWidth(370);
    dateLabel->setVisible(admin);
    m_date->setVisible(admin);
    supplierLabel->setVisible(admin);
    m_supplier->setVisible(admin);

    auto *listBox = new QGroupBox(admin ? T("expensesTab.listTitle") : T("expensesTab.ownTitle"), this);
    const QDate today = services.clock.today();
    m_from = ui::dateEdit(QStringLiteral("from"), monthsBack(today, 0), listBox);
    m_to = ui::dateEdit(QStringLiteral("to"), today, listBox);
    m_categoryFilter = new QComboBox(listBox);
    m_categoryFilter->setObjectName(QStringLiteral("categoryFilter"));
    ui::limitComboWidth(m_categoryFilter, 12);
    m_status = new QComboBox(listBox);
    m_status->setObjectName(QStringLiteral("statusFilter"));
    m_status->setProperty("plainList", true);
    m_status->addItem(T("expensesTab.standing"), 0);
    m_status->addItem(T("expensesTab.voided"), 1);
    m_status->addItem(T("expensesTab.all"), -1);
    auto *filters = new QHBoxLayout;
    filters->addWidget(m_from);
    filters->addWidget(ui::plainLabel(T("movements.to"), listBox));
    filters->addWidget(m_to);
    filters->addWidget(m_categoryFilter, 1);
    filters->addWidget(m_status);
    m_table = new QTableWidget(listBox);
    m_table->setObjectName(QStringLiteral("expenses"));
    ui::setUpTable(m_table, {T("expensesTab.number"), T("expensesTab.date"), T("expensesTab.category"),
                             T("expensesTab.description"), T("expensesTab.paidFrom"), T("expensesTab.amount"),
                             T("expensesTab.by")});
    ui::setSortReload(m_table, [this]() { showList(); });
    m_voidReason = new QLineEdit(listBox);
    m_voidReason->setObjectName(QStringLiteral("reason"));
    m_voidReason->setPlaceholderText(T("expensesTab.voidPlaceholder"));
    auto *voidButton = ui::button(T("expensesTab.void"), QStringLiteral("voidExpense"), listBox);
    auto *voidRow = new QHBoxLayout;
    voidRow->addWidget(m_voidReason, 1);
    voidRow->addWidget(voidButton);
    auto *listLayout = new QVBoxLayout(listBox);
    if (admin)
        listLayout->addLayout(filters);
    listLayout->addWidget(m_table, 1);
    if (admin)
        listLayout->addLayout(voidRow);
    for (QWidget *w : {static_cast<QWidget *>(m_from), static_cast<QWidget *>(m_to),
                       static_cast<QWidget *>(m_categoryFilter), static_cast<QWidget *>(m_status),
                       static_cast<QWidget *>(m_voidReason), static_cast<QWidget *>(voidButton)})
        w->setVisible(admin);

    m_message = new ui::MessageLine(this);
    auto *columns = new QHBoxLayout;
    columns->addWidget(formBox);
    columns->addWidget(listBox, 1);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_account, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ExpensesTab::accountChanged);
    connect(m_amount, &ui::NumberEdit::valueEdited, this, &ExpensesTab::updatePreview);
    connect(m_rate, &QLineEdit::textChanged, this, &ExpensesTab::updatePreview);
    connect(m_date, &QDateEdit::dateChanged, this, &ExpensesTab::updatePreview);
    connect(m_category, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ExpensesTab::updatePreview);
    connect(record, &QPushButton::clicked, this, &ExpensesTab::recordExpense);
    connect(m_from, &QDateEdit::dateChanged, this, &ExpensesTab::showList);
    connect(m_to, &QDateEdit::dateChanged, this, &ExpensesTab::showList);
    connect(m_categoryFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ExpensesTab::showList);
    connect(m_status, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ExpensesTab::showList);
    connect(voidButton, &QPushButton::clicked, this, &ExpensesTab::voidExpense);
    refresh();
}

void ExpensesTab::refresh()
{
    const bool admin = m_services.accounts.isAdmin();
    const QList<ListItem> categories = m_services.lists.items(ListKind::ExpenseCategory, true);
    const qint64 keepCategory = m_category->currentData().toLongLong();
    const qint64 keepFilter = m_categoryFilter->currentData().toLongLong();
    m_category->blockSignals(true);
    m_categoryFilter->blockSignals(true);
    m_category->clear();
    m_categoryFilter->clear();
    m_categoryFilter->addItem(T("expensesTab.allCategories"), qint64(0));
    for (const ListItem &c : categories) {
        m_category->addItem(c.name, c.id);
        m_categoryFilter->addItem(c.name, c.id);
    }
    m_category->setCurrentIndex(qMax(0, ui::indexOfData(m_category, keepCategory)));
    m_categoryFilter->setCurrentIndex(qMax(0, ui::indexOfData(m_categoryFilter, keepFilter)));
    m_category->blockSignals(false);
    m_categoryFilter->blockSignals(false);
    // A clerk pays from the home cash drawer only.
    fillAccounts(m_account, m_services, admin ? 0 : m_services.money.cashDrawer(m_services.currencies.homeCode()));
    if (admin) {
        const qint64 keep = m_supplier->currentData().toLongLong();
        m_supplier->blockSignals(true);
        m_supplier->clear();
        m_supplier->addItem(T("expensesTab.noSupplier"), qint64(0));
        for (const Supplier &s : m_services.suppliers.suppliers(true))
            m_supplier->addItem(s.name, s.id);
        m_supplier->setCurrentIndex(qMax(0, ui::indexOfData(m_supplier, keep)));
        m_supplier->blockSignals(false);
    }
    m_to->setMaximumDate(m_services.clock.today());
    accountChanged();
    showList();
}

void ExpensesTab::accountChanged()
{
    const qint64 id = m_account->currentData().toLongLong();
    if (id != 0) {
        const Currency c = m_services.currencies.currency(m_services.money.account(id).currency);
        m_amount->setDecimals(c.decimals);
        m_amountCurrency->setText(c.code);
        const bool foreign = c.code != m_services.currencies.homeCode() && m_services.accounts.isAdmin();
        m_rateLabel->setVisible(foreign);
        m_rate->setVisible(foreign);
        if (!foreign)
            m_rate->clear();
    }
    updatePreview();
}

bool ExpensesTab::readInput(ExpenseInput *in, bool quiet) const
{
    if (!m_date->isHidden())
        in->date = m_date->date();
    in->categoryId = m_category->currentData().toLongLong();
    in->description = m_description->text();
    in->accountId = m_account->currentData().toLongLong();
    in->supplierId = !m_supplier->isHidden() ? m_supplier->currentData().toLongLong() : 0;
    in->reference = m_reference->text();
    if (!m_amount->value(&in->amount, false) || in->amount <= 0) {
        if (!quiet) {
            m_message->showError(T("expenses.amountMissing"));
            ui::focusField(const_cast<ExpensesTab *>(this), QStringLiteral("amount"));
        }
        return false;
    }
    if (!m_rate->isHidden() && !m_rate->text().trimmed().isEmpty()
        && (!parseRate(m_rate->text(), &in->rate) || in->rate <= 0)) {
        if (!quiet) {
            m_message->showError(T("rates.rateInvalid"));
            ui::focusField(const_cast<ExpensesTab *>(this), QStringLiteral("rate"));
        }
        return false;
    }
    return true;
}

void ExpensesTab::updatePreview()
{
    ExpenseInput in;
    if (!readInput(&in, true)) {
        m_preview->clear();
        ui::setStyleProperty(m_preview, "kind", QString());
        return;
    }
    try {
        const Expense e = m_services.expenses.preview(in);
        const Currency home = m_services.currencies.home();
        QStringList parts;
        if (e.currency != home.code)
            parts << T("expensesTab.inHome").arg(formatMoney(e.homeAmount, home), formatRate(e.rate));
        if (!e.warning.isEmpty())
            parts << e.warning;
        m_preview->setText(parts.join(QLatin1Char(' ')));
        ui::setStyleProperty(m_preview, "kind", e.warning.isEmpty() ? QString() : QStringLiteral("warning"));
    } catch (const Error &e) {
        m_preview->setText(e.message());
        ui::setStyleProperty(m_preview, "kind", QStringLiteral("danger"));
    }
}

void ExpensesTab::recordExpense()
{
    ExpenseInput in;
    if (!readInput(&in, false))
        return;
    try {
        const Expense preview = m_services.expenses.preview(in);
        if (!preview.warning.isEmpty() && !ui::confirm(this, preview.warning + QLatin1Char('\n') + T("expensesTab.recordAnyway")))
            return;
        const qint64 id = m_services.expenses.record(in);
        const Expense e = m_services.expenses.expense(id);
        m_amount->clear();
        m_rate->clear();
        m_description->clear();
        m_reference->clear();
        for (QWidget *w : findChildren<QWidget *>())
            ui::markField(w, false);
        updatePreview();
        showList();
        ui::selectRowById(m_table, id);
        m_message->showOk(T("expensesTab.recorded").arg(e.number, formatMoneyCode(e.amount, m_services.currencies.currency(e.currency))));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void ExpensesTab::showList()
{
    ExpenseFilter f;
    f.from = m_from->date();
    f.to = m_to->date();
    f.categoryId = m_categoryFilter->currentData().toLongLong();
    f.status = m_status->currentData().toInt();
    if (!m_services.accounts.isAdmin())
        f.status = -1;
    f.order = ui::listOrder(m_table, {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("category"),
                                      QStringLiteral("description"), QStringLiteral("account"),
                                      QStringLiteral("amount"), QStringLiteral("by")});
    const qint64 keep = ui::selectedRowId(m_table);
    const QList<Expense> list = m_services.expenses.expenses(f);
    m_table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const Expense &e = list.at(i);
        const Currency c = m_services.currencies.currency(e.currency);
        ui::setCell(m_table, i, 0, e.number);
        ui::setRowId(m_table, i, e.id);
        ui::setCell(m_table, i, 1, toStoredDate(e.date));
        ui::setCell(m_table, i, 2, e.categoryName);
        ui::setCell(m_table, i, 3, e.voided ? T("expensesTab.voidedBecause").arg(e.voidReason) : e.description);
        ui::setCell(m_table, i, 4, e.accountName);
        ui::setCell(m_table, i, 5, formatMoneyCode(e.amount, c), true);
        ui::setSortValue(m_table, i, 5, e.homeAmount);
        ui::setCell(m_table, i, 6, e.clerk);
        if (e.voided)
            ui::greyRow(m_table, i);
    }
    ui::setCutShort(m_table, list.size() >= 2000);
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setStretchLastSection(true);
    ui::selectRowById(m_table, keep);
}

void ExpensesTab::voidExpense()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id == 0) {
        m_message->showError(T("expensesTab.chooseExpense"));
        return;
    }
    if (m_voidReason->text().trimmed().isEmpty()) {
        m_message->showError(T("expenses.voidReasonMissing"));
        ui::focusField(this, QStringLiteral("reason"));
        return;
    }
    try {
        const Expense e = m_services.expenses.expense(id);
        if (!ui::confirm(this, T("expensesTab.voidConfirm").arg(e.number)))
            return;
        m_services.expenses.voidExpense(id, m_voidReason->text());
        m_voidReason->clear();
        showList();
        updatePreview();
        m_message->showOk(T("expensesTab.voidDone").arg(e.number));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Transfers ---------------------------------------------------------------------------------------------------

TransfersTab::TransfersTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    auto *formBox = new QGroupBox(T("transfersTab.newTitle"), this);
    m_kind = new QComboBox(formBox);
    m_kind->setObjectName(QStringLiteral("kind"));
    m_kind->setProperty("plainList", true);
    m_kind->addItem(T("transfersTab.between"), int(TransferKind::Transfer));
    m_kind->addItem(T("transfersTab.ownerIn"), int(TransferKind::OwnerIn));
    m_kind->addItem(T("transfersTab.ownerOut"), int(TransferKind::OwnerOut));
    m_date = ui::dateEdit(QStringLiteral("date"), services.clock.today(), formBox);
    m_from = new QComboBox(formBox);
    m_from->setObjectName(QStringLiteral("fromAccount"));
    m_fromAmount = new ui::NumberEdit(2, formBox);
    m_fromAmount->setObjectName(QStringLiteral("fromAmount"));
    m_to = new QComboBox(formBox);
    m_to->setObjectName(QStringLiteral("toAccount"));
    m_toAmount = new ui::NumberEdit(2, formBox);
    m_toAmount->setObjectName(QStringLiteral("toAmount"));
    m_ownerAccount = new QComboBox(formBox);
    m_ownerAccount->setObjectName(QStringLiteral("account"));
    m_ownerAmount = new ui::NumberEdit(2, formBox);
    m_ownerAmount->setObjectName(QStringLiteral("amount"));
    m_reference = new QLineEdit(formBox);
    m_reference->setObjectName(QStringLiteral("reference"));
    m_note = new QLineEdit(formBox);
    m_note->setObjectName(QStringLiteral("note"));
    m_preview = ui::hintLabel(QString(), formBox);
    m_preview->setObjectName(QStringLiteral("transferPreview"));
    m_preview->setWordWrap(true);
    auto *record = ui::button(T("transfersTab.record"), QStringLiteral("recordTransfer"), formBox);

    auto *form = new QFormLayout;
    form->addRow(T("transfersTab.what"), m_kind);
    form->addRow(T("transfersTab.date"), m_date);
    const auto addRow = [form, formBox](const QString &label, QWidget *field, QList<QWidget *> *rows) {
        QLabel *l = ui::plainLabel(label, formBox);
        form->addRow(l, field);
        *rows << l << field;
        return l;
    };
    addRow(T("transfersTab.from"), m_from, &m_betweenRows);
    addRow(T("transfersTab.amountLeft"), ui::withSuffix(m_fromAmount, &m_fromCurrency, formBox), &m_betweenRows);
    addRow(T("transfersTab.to"), m_to, &m_betweenRows);
    m_toAmountRow = ui::withSuffix(m_toAmount, &m_toCurrency, formBox);
    m_toAmountLabel = addRow(T("transfersTab.amountArrived"), m_toAmountRow, &m_betweenRows);
    addRow(T("transfersTab.account"), m_ownerAccount, &m_ownerRows);
    addRow(T("transfersTab.amount"), ui::withSuffix(m_ownerAmount, &m_ownerCurrency, formBox), &m_ownerRows);
    form->addRow(T("transfersTab.reference"), m_reference);
    form->addRow(T("transfersTab.note"), m_note);
    auto *formLayout = new QVBoxLayout(formBox);
    formLayout->addLayout(form);
    formLayout->addWidget(m_preview);
    formLayout->addStretch();
    formLayout->addWidget(ui::hintLabel(T("transfersTab.hint"), formBox));
    formLayout->addWidget(record, 0, Qt::AlignRight);
    formBox->setFixedWidth(370);

    auto *listBox = new QGroupBox(T("transfersTab.listTitle"), this);
    const QDate today = services.clock.today();
    m_listFrom = ui::dateEdit(QStringLiteral("from"), monthsBack(today, 2), listBox);
    m_listTo = ui::dateEdit(QStringLiteral("to"), today, listBox);
    auto *filters = new QHBoxLayout;
    filters->addWidget(ui::plainLabel(T("movements.from"), listBox));
    filters->addWidget(m_listFrom);
    filters->addWidget(ui::plainLabel(T("movements.to"), listBox));
    filters->addWidget(m_listTo);
    filters->addStretch();
    m_table = new QTableWidget(listBox);
    m_table->setObjectName(QStringLiteral("transfers"));
    ui::setUpTable(m_table, {T("transfersTab.number"), T("transfersTab.date"), T("transfersTab.what"),
                             T("transfersTab.from"), T("transfersTab.to"), T("transfersTab.amount")});
    ui::setSortReload(m_table, [this]() { showList(); });
    m_reason = new QLineEdit(listBox);
    m_reason->setObjectName(QStringLiteral("reason"));
    m_reason->setPlaceholderText(T("transfersTab.reversePlaceholder"));
    auto *reverse = ui::button(T("transfersTab.reverse"), QStringLiteral("reverseTransfer"), listBox);
    auto *reverseRow = new QHBoxLayout;
    reverseRow->addWidget(m_reason, 1);
    reverseRow->addWidget(reverse);
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addLayout(filters);
    listLayout->addWidget(m_table, 1);
    listLayout->addLayout(reverseRow);

    m_message = new ui::MessageLine(this);
    auto *columns = new QHBoxLayout;
    columns->addWidget(formBox);
    columns->addWidget(listBox, 1);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_kind, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &TransfersTab::kindChanged);
    for (QComboBox *c : {m_from, m_to, m_ownerAccount})
        connect(c, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &TransfersTab::kindChanged);
    for (ui::NumberEdit *e : {m_fromAmount, m_toAmount, m_ownerAmount})
        connect(e, &ui::NumberEdit::valueEdited, this, &TransfersTab::updatePreview);
    connect(m_date, &QDateEdit::dateChanged, this, &TransfersTab::updatePreview);
    connect(record, &QPushButton::clicked, this, &TransfersTab::recordTransfer);
    connect(m_listFrom, &QDateEdit::dateChanged, this, &TransfersTab::showList);
    connect(m_listTo, &QDateEdit::dateChanged, this, &TransfersTab::showList);
    connect(reverse, &QPushButton::clicked, this, &TransfersTab::reverseTransfer);
    refresh();
}

void TransfersTab::refresh()
{
    fillAccounts(m_from, m_services);
    fillAccounts(m_to, m_services);
    fillAccounts(m_ownerAccount, m_services);
    // Start with the next account as the one money goes to, so the two differ.
    if (m_to->currentIndex() == m_from->currentIndex() && m_to->count() > 1) {
        m_to->blockSignals(true);
        m_to->setCurrentIndex((m_from->currentIndex() + 1) % m_to->count());
        m_to->blockSignals(false);
    }
    kindChanged();
    showList();
}

bool TransfersTab::currenciesDiffer() const
{
    const qint64 from = m_from->currentData().toLongLong();
    const qint64 to = m_to->currentData().toLongLong();
    if (from == 0 || to == 0)
        return false;
    return m_services.money.account(from).currency != m_services.money.account(to).currency;
}

void TransfersTab::kindChanged()
{
    const TransferKind kind = TransferKind(m_kind->currentData().toInt());
    const bool between = kind == TransferKind::Transfer;
    for (QWidget *w : m_betweenRows)
        w->setVisible(between);
    for (QWidget *w : m_ownerRows)
        w->setVisible(!between);
    const auto currencyOf = [this](QComboBox *combo) {
        const qint64 id = combo->currentData().toLongLong();
        return id == 0 ? m_services.currencies.home() : m_services.currencies.currency(m_services.money.account(id).currency);
    };
    const Currency from = currencyOf(m_from);
    const Currency to = currencyOf(m_to);
    const Currency owner = currencyOf(m_ownerAccount);
    m_fromAmount->setDecimals(from.decimals);
    m_fromCurrency->setText(from.code);
    m_toAmount->setDecimals(to.decimals);
    m_toCurrency->setText(to.code);
    m_ownerAmount->setDecimals(owner.decimals);
    m_ownerCurrency->setText(owner.code);
    const bool differ = between && currenciesDiffer();
    m_toAmountLabel->setVisible(differ);
    m_toAmountRow->setVisible(differ);
    updatePreview();
}

bool TransfersTab::readInput(TransferInput *in, bool quiet) const
{
    in->kind = TransferKind(m_kind->currentData().toInt());
    in->date = m_date->date();
    in->reference = m_reference->text();
    in->note = m_note->text();
    ui::NumberEdit *amountBox = m_ownerAmount;
    qint64 amount = 0;
    if (in->kind == TransferKind::Transfer) {
        in->fromAccountId = m_from->currentData().toLongLong();
        in->toAccountId = m_to->currentData().toLongLong();
        amountBox = m_fromAmount;
    } else if (in->kind == TransferKind::OwnerIn) {
        in->toAccountId = m_ownerAccount->currentData().toLongLong();
    } else {
        in->fromAccountId = m_ownerAccount->currentData().toLongLong();
    }
    if (!amountBox->value(&amount, false) || amount <= 0) {
        if (!quiet) {
            m_message->showError(T("transfers.amountMissing"));
            ui::focusField(const_cast<TransfersTab *>(this), amountBox->objectName());
        }
        return false;
    }
    if (in->kind == TransferKind::OwnerIn)
        in->toAmount = amount;
    else
        in->fromAmount = amount;
    if (in->kind == TransferKind::Transfer && !m_toAmountRow->isHidden()
        && (!m_toAmount->value(&in->toAmount, true) || in->toAmount < 0)) {
        if (!quiet) {
            m_message->showError(T("transfers.amountMissing"));
            ui::focusField(const_cast<TransfersTab *>(this), QStringLiteral("toAmount"));
        }
        return false;
    }
    return true;
}

void TransfersTab::updatePreview()
{
    TransferInput in;
    if (!readInput(&in, true)) {
        m_preview->clear();
        ui::setStyleProperty(m_preview, "kind", QString());
        return;
    }
    try {
        const Transfer t = m_services.transfers.preview(in);
        const Currency home = m_services.currencies.home();
        QStringList parts;
        if ((t.fromAccountId != 0 && t.fromCurrency != home.code) || (t.toAccountId != 0 && t.toCurrency != home.code))
            parts << T("transfersTab.inHome").arg(formatMoney(t.homeAmount, home));
        if (!t.warning.isEmpty())
            parts << t.warning;
        m_preview->setText(parts.join(QLatin1Char(' ')));
        ui::setStyleProperty(m_preview, "kind", t.warning.isEmpty() ? QString() : QStringLiteral("warning"));
    } catch (const Error &e) {
        // Until both amounts are typed, say nothing rather than complain.
        m_preview->setText(e.field() == QLatin1String("toAmount") ? QString() : e.message());
        ui::setStyleProperty(m_preview, "kind", QStringLiteral("danger"));
    }
}

void TransfersTab::recordTransfer()
{
    TransferInput in;
    if (!readInput(&in, false))
        return;
    try {
        const Transfer preview = m_services.transfers.preview(in);
        if (!preview.warning.isEmpty() && !ui::confirm(this, preview.warning + QLatin1Char('\n') + T("expensesTab.recordAnyway")))
            return;
        const qint64 id = m_services.transfers.record(in);
        const Transfer t = m_services.transfers.transfer(id);
        for (ui::NumberEdit *e : {m_fromAmount, m_toAmount, m_ownerAmount})
            e->clear();
        m_reference->clear();
        m_note->clear();
        for (QWidget *w : findChildren<QWidget *>())
            ui::markField(w, false);
        updatePreview();
        showList();
        ui::selectRowById(m_table, id);
        m_message->showOk(T("transfersTab.recorded").arg(t.number));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void TransfersTab::showList()
{
    const qint64 keep = ui::selectedRowId(m_table);
    const QList<Transfer> list = m_services.transfers.transfers(
        m_listFrom->date(), m_listTo->date(),
        ui::listOrder(m_table, {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("what"),
                                QStringLiteral("from"), QStringLiteral("to"), QStringLiteral("amount")}));
    m_table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const Transfer &t = list.at(i);
        ui::setCell(m_table, i, 0, t.number);
        ui::setRowId(m_table, i, t.id);
        ui::setCell(m_table, i, 1, toStoredDate(t.date));
        QString what = T("transfersTab.between");
        if (t.kind == TransferKind::OwnerIn)
            what = T("transfersTab.ownerIn");
        else if (t.kind == TransferKind::OwnerOut)
            what = T("transfersTab.ownerOut");
        if (t.reversed)
            what = T("transfersTab.reversedBecause").arg(t.reverseReason);
        ui::setCell(m_table, i, 2, what);
        ui::setCell(m_table, i, 3, t.fromAccountId == 0 ? T("transfers.owner") : t.fromAccountName);
        ui::setCell(m_table, i, 4, t.toAccountId == 0 ? T("transfers.owner") : t.toAccountName);
        QString amount;
        if (t.fromAccountId != 0)
            amount = formatMoneyCode(t.fromAmount, m_services.currencies.currency(t.fromCurrency));
        if (t.toAccountId != 0 && (t.fromAccountId == 0 || t.toCurrency != t.fromCurrency)) {
            const QString arrived = formatMoneyCode(t.toAmount, m_services.currencies.currency(t.toCurrency));
            amount = amount.isEmpty() ? arrived : QStringLiteral("%1 | %2").arg(amount, arrived);
        }
        ui::setCell(m_table, i, 5, amount, true);
        // By currency, then size, as the service sorts it.
        ui::setSortValue(m_table, i, 5,
                         t.fromAccountId != 0
                             ? QStringLiteral("%1 %2").arg(t.fromCurrency).arg(t.fromAmount, 20, 10, QLatin1Char('0'))
                             : QStringLiteral("%1 %2").arg(t.toCurrency).arg(t.toAmount, 20, 10, QLatin1Char('0')));
        if (t.reversed)
            ui::greyRow(m_table, i);
    }
    ui::setCutShort(m_table, list.size() >= 2000);
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setStretchLastSection(true);
    ui::selectRowById(m_table, keep);
}

void TransfersTab::reverseTransfer()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id == 0) {
        m_message->showError(T("transfersTab.chooseTransfer"));
        return;
    }
    if (m_reason->text().trimmed().isEmpty()) {
        m_message->showError(T("transfers.reasonMissing"));
        ui::focusField(this, QStringLiteral("reason"));
        return;
    }
    try {
        const Transfer t = m_services.transfers.transfer(id);
        if (!ui::confirm(this, T("transfersTab.reverseConfirm").arg(t.number)))
            return;
        m_services.transfers.reverse(id, m_reason->text());
        m_reason->clear();
        showList();
        updatePreview();
        m_message->showOk(T("transfersTab.reverseDone").arg(t.number));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- The page ----------------------------------------------------------------------------------------------------

MoneyPage::MoneyPage(Services &services, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("moneyPage"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 12, 22, 10);
    layout->addWidget(ui::headingLabel(T("pages.money"), this));
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("moneyTabs"));
    m_dayClose = new DayCloseTab(services, m_tabs);
    if (services.accounts.isAdmin()) {
        m_tabs->addTab(new AccountsTab(services, m_tabs), T("moneyPage.accountsTab"));
        m_tabs->addTab(new ExpensesTab(services, m_tabs), T("moneyPage.expensesTab"));
        m_tabs->addTab(new TransfersTab(services, m_tabs), T("moneyPage.transfersTab"));
        m_tabs->addTab(m_dayClose, T("moneyPage.dayCloseTab"));
    } else {
        m_tabs->addTab(m_dayClose, T("moneyPage.dayCloseTab"));
        if (services.expenses.clerksMayRecord())
            m_tabs->addTab(new ExpensesTab(services, m_tabs), T("moneyPage.expensesTab"));
    }
    layout->addWidget(m_tabs, 1);
    connect(m_tabs, &QTabWidget::currentChanged, this, &MoneyPage::refresh);
}

void MoneyPage::refresh()
{
    if (QWidget *tab = m_tabs->currentWidget())
        QMetaObject::invokeMethod(tab, "refresh");
}

void MoneyPage::showDayClose()
{
    m_tabs->setCurrentWidget(m_dayClose);
    m_dayClose->refresh();
}

} // namespace sm

#include "supplierspage.h"

#include "csv.h"
#include "error.h"
#include "productpicker.h"
#include "quantity.h"
#include "reportview.h"
#include "ruleedits.h"
#include "services.h"
#include "stocktabs.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDir>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

// "EUR 1,200.00; USD 5.00 credit"
QString balanceText(Services &services, const QList<SupplierBalance> &balances)
{
    QStringList parts;
    for (const SupplierBalance &b : balances) {
        if (b.balance() == 0)
            continue;
        const Currency c = services.currencies.currency(b.currency);
        parts << (b.balance() > 0 ? formatMoneyCode(b.balance(), c)
                                  : T("supplierPage.creditOf").arg(formatMoneyCode(-b.balance(), c)));
    }
    return parts.join(QStringLiteral("; "));
}

} // namespace

SuppliersPage::SuppliersPage(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    setObjectName(QStringLiteral("suppliersPage"));
    m_message = new ui::MessageLine(this);

    // The list
    m_search = new QLineEdit(this);
    m_search->setObjectName(QStringLiteral("supplierFilter"));
    m_search->setPlaceholderText(T("supplierPage.searchPlaceholder"));
    m_search->setClearButtonEnabled(true);
    m_showInactive = new QCheckBox(T("supplierPage.showInactive"), this);
    m_showInactive->setObjectName(QStringLiteral("showInactive"));
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("suppliers"));
    ui::setUpTable(m_table, {T("supplierPage.name"), T("supplierPage.currency"), T("supplierPage.balance")});
    ui::stretchColumn(m_table, 0);
    auto *newButton = ui::button(T("supplierPage.new"), QStringLiteral("newSupplier"), this);
    auto *left = new QVBoxLayout;
    left->addWidget(m_search);
    left->addWidget(m_showInactive);
    left->addWidget(m_table, 1);
    left->addWidget(newButton, 0, Qt::AlignLeft);
    auto *leftPanel = new QWidget(this);
    leftPanel->setLayout(left);
    leftPanel->setFixedWidth(300);
    left->setContentsMargins(0, 0, 0, 0);

    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("supplierTabs"));

    // Details
    auto *details = new QWidget(m_tabs);
    m_name = new QLineEdit(details);
    m_name->setObjectName(QStringLiteral("name"));
    m_contact = new QLineEdit(details);
    m_contact->setObjectName(QStringLiteral("contact"));
    m_phone = new QLineEdit(details);
    m_phone->setObjectName(QStringLiteral("phone"));
    m_email = new QLineEdit(details);
    m_email->setObjectName(QStringLiteral("email"));
    m_address = new QLineEdit(details);
    m_address->setObjectName(QStringLiteral("address"));
    m_taxNumber = new QLineEdit(details);
    m_taxNumber->setObjectName(QStringLiteral("taxNumber"));
    m_currency = new QComboBox(details);
    m_currency->setObjectName(QStringLiteral("currency"));
    m_terms = new QSpinBox(details);
    m_terms->setObjectName(QStringLiteral("paymentTerms"));
    m_terms->setRange(0, 3650);
    m_terms->setSuffix(T("supplierPage.daysSuffix"));
    m_sells = new QCheckBox(T("supplierPage.sells"), details);
    m_sells->setObjectName(QStringLiteral("sells"));
    m_consigns = new QCheckBox(T("supplierPage.consigns"), details);
    m_consigns->setObjectName(QStringLiteral("consigns"));
    m_notes = new QLineEdit(details);
    m_notes->setObjectName(QStringLiteral("notes"));
    // A consignor's usual payout rule (FR-N1).
    m_payoutRow = new QWidget(details);
    m_payoutRule = new PayoutRuleEdit(services.currencies.home(), T("payoutKinds.none"), QStringLiteral("payoutKind"),
                                      QStringLiteral("payoutAmount"), m_payoutRow);
    auto *payoutLayout = new QHBoxLayout(m_payoutRow);
    payoutLayout->setContentsMargins(0, 0, 0, 0);
    payoutLayout->addWidget(ui::plainLabel(T("supplierPage.usualPayout"), m_payoutRow));
    payoutLayout->addWidget(m_payoutRule, 1);
    m_payoutRow->hide();
    auto *contactRow = new QHBoxLayout;
    contactRow->addWidget(m_phone, 1);
    contactRow->addWidget(ui::plainLabel(T("supplierPage.email"), details));
    contactRow->addWidget(m_email, 2);
    auto *moneyRow = new QHBoxLayout;
    moneyRow->addWidget(m_currency, 1);
    moneyRow->addWidget(ui::plainLabel(T("supplierPage.terms"), details));
    moneyRow->addWidget(m_terms);
    auto *kindRow = new QHBoxLayout;
    kindRow->addWidget(m_sells);
    kindRow->addWidget(m_consigns);
    kindRow->addStretch();
    auto *form = new QFormLayout;
    form->addRow(T("supplierPage.name"), m_name);
    form->addRow(T("supplierPage.contact"), m_contact);
    form->addRow(T("supplierPage.phone"), contactRow);
    form->addRow(T("supplierPage.address"), m_address);
    form->addRow(T("supplierPage.taxNumber"), m_taxNumber);
    form->addRow(T("supplierPage.currency"), moneyRow);
    form->addRow(QString(), kindRow);
    form->addRow(QString(), m_payoutRow);
    form->addRow(T("supplierPage.notes"), m_notes);
    auto *saveButton = ui::button(T("common.save"), QStringLiteral("save"), details);
    m_toggle = ui::button(T("common.deactivate"), QStringLiteral("deactivateSupplier"), details);
    auto *detailButtons = new QHBoxLayout;
    detailButtons->addWidget(saveButton);
    detailButtons->addStretch();
    detailButtons->addWidget(m_toggle);
    auto *detailsLayout = new QVBoxLayout(details);
    detailsLayout->addLayout(form);
    detailsLayout->addWidget(ui::hintLabel(T("supplierPage.termsHint"), details));
    detailsLayout->addStretch();
    detailsLayout->addLayout(detailButtons);
    m_tabs->addTab(details, T("supplierPage.detailsTab"));

    // Items
    auto *items = new QWidget(m_tabs);
    m_items = new QTableWidget(items);
    m_items->setObjectName(QStringLiteral("items"));
    ui::setUpTable(m_items, {T("supplierPage.product"), T("supplierPage.theirCode"), T("supplierPage.pack"),
                             T("supplierPage.lastPrice"), T("supplierPage.priceDate")});
    m_items->setMinimumHeight(110);
    m_itemProduct = new ui::ProductPicker(services, items);
    m_itemProduct->setObjectName(QStringLiteral("product"));
    m_itemCode = new QLineEdit(items);
    m_itemCode->setObjectName(QStringLiteral("supplierCode"));
    m_itemName = new QLineEdit(items);
    m_itemName->setObjectName(QStringLiteral("supplierItemName"));
    m_packName = new QLineEdit(items);
    m_packName->setObjectName(QStringLiteral("packName"));
    m_packName->setPlaceholderText(T("supplierPage.packNamePlaceholder"));
    m_packSize = new ui::QuantityEdit(3, items);
    m_packSize->setObjectName(QStringLiteral("packSize"));
    m_itemPrice = new ui::NumberEdit(2, items);
    m_itemPrice->setObjectName(QStringLiteral("lastPrice"));
    auto *itemForm = new QGridLayout;
    itemForm->addWidget(ui::plainLabel(T("supplierPage.product"), items), 0, 0);
    itemForm->addWidget(m_itemProduct, 0, 1, 1, 3);
    itemForm->addWidget(ui::plainLabel(T("supplierPage.theirCode"), items), 1, 0);
    itemForm->addWidget(m_itemCode, 1, 1);
    itemForm->addWidget(ui::plainLabel(T("supplierPage.theirName"), items), 1, 2);
    itemForm->addWidget(m_itemName, 1, 3);
    itemForm->addWidget(ui::plainLabel(T("supplierPage.pack"), items), 2, 0);
    itemForm->addWidget(m_packName, 2, 1);
    itemForm->addWidget(ui::plainLabel(T("supplierPage.packHolds"), items), 2, 2);
    itemForm->addWidget(ui::withSuffix(m_packSize, &m_packUnit, items), 2, 3);
    itemForm->addWidget(ui::plainLabel(T("supplierPage.packPrice"), items), 3, 0);
    itemForm->addWidget(ui::withSuffix(m_itemPrice, &m_itemCurrency, items), 3, 1);
    itemForm->setColumnStretch(1, 1);
    itemForm->setColumnStretch(3, 1);
    auto *newItemButton = ui::button(T("supplierPage.newItem"), QStringLiteral("newItem"), items);
    auto *saveItemButton = ui::button(T("supplierPage.saveItem"), QStringLiteral("saveItem"), items);
    m_toggleItem = ui::button(T("common.deactivate"), QStringLiteral("deactivateItem"), items);
    auto *itemButtons = new QHBoxLayout;
    itemButtons->addWidget(newItemButton);
    itemButtons->addWidget(saveItemButton);
    itemButtons->addStretch();
    itemButtons->addWidget(m_toggleItem);
    m_comparisonTitle = ui::titleLabel(T("supplierPage.comparison"), items);
    m_comparison = new QTableWidget(items);
    m_comparison->setObjectName(QStringLiteral("comparison"));
    ui::setUpTable(m_comparison, {T("supplierPage.supplier"), T("supplierPage.pack"), T("supplierPage.lastPrice"),
                                  T("supplierPage.perUnit")});
    m_comparison->setMinimumHeight(90);
    auto *itemsLeft = new QVBoxLayout;
    itemsLeft->addLayout(itemForm);
    itemsLeft->addLayout(itemButtons);
    itemsLeft->addStretch();
    auto *itemsRight = new QVBoxLayout;
    itemsRight->addWidget(m_comparisonTitle);
    itemsRight->addWidget(m_comparison, 1);
    auto *itemsBottom = new QHBoxLayout;
    itemsBottom->addLayout(itemsLeft, 3);
    itemsBottom->addLayout(itemsRight, 2);
    auto *itemsLayout = new QVBoxLayout(items);
    itemsLayout->addWidget(m_items, 1);
    itemsLayout->addLayout(itemsBottom);
    itemsLayout->addWidget(ui::hintLabel(T("supplierPage.itemsHint"), items));
    m_tabs->addTab(items, T("supplierPage.itemsTab"));

    // Owed
    auto *owed = new QWidget(m_tabs);
    m_balances = new QTableWidget(owed);
    m_balances->setObjectName(QStringLiteral("balances"));
    ui::setUpTable(m_balances, {T("supplierPage.currency"), T("supplierPage.owed"), T("supplierPage.credit"),
                                T("supplierPage.balance")});
    m_balances->setMinimumHeight(70);
    m_balances->setMaximumHeight(100);
    m_open = new QTableWidget(owed);
    m_open->setObjectName(QStringLiteral("openPurchases"));
    ui::setUpTable(m_open, {T("purchaseList.number"), T("purchaseList.invoice"), T("purchaseList.invoiceDate"),
                            T("purchaseList.due"), T("purchaseList.total"), T("purchaseList.owed")});
    auto *owedLayout = new QVBoxLayout(owed);
    owedLayout->addWidget(m_balances);
    owedLayout->addWidget(ui::titleLabel(T("supplierPage.openPurchases"), owed));
    owedLayout->addWidget(m_open, 1);
    owedLayout->addWidget(ui::hintLabel(T("supplierPage.owedHint"), owed));
    m_tabs->addTab(owed, T("supplierPage.owedTab"));

    // Statement
    auto *statement = new QWidget(m_tabs);
    const QDate today = services.clock.today();
    m_from = ui::dateEdit(QStringLiteral("from"), QDate(today.year(), today.month(), 1).addMonths(-2), statement);
    m_to = ui::dateEdit(QStringLiteral("to"), today, statement);
    m_statementCurrency = new QComboBox(statement);
    m_statementCurrency->setObjectName(QStringLiteral("statementCurrency"));
    m_statementCurrency->setProperty("plainList", true);
    auto *show = ui::button(T("supplierPage.showStatement"), QStringLiteral("showStatement"), statement);
    auto *csvButton = ui::button(T("csv.save"), QStringLiteral("saveCsv"), statement);
    auto *filters = new QHBoxLayout;
    filters->addWidget(ui::plainLabel(T("movements.from"), statement));
    filters->addWidget(m_from);
    filters->addWidget(ui::plainLabel(T("movements.to"), statement));
    filters->addWidget(m_to);
    filters->addWidget(m_statementCurrency);
    filters->addWidget(show);
    filters->addStretch();
    auto *output = new QHBoxLayout;
    output->addStretch();
    output->addWidget(csvButton);
    ui::addPrintButtons(output, statement, QStringLiteral("Statement"), services, m_message, [this]() {
        ReportOptions o;
        o.supplierId = m_id;
        o.period.from = m_from->date();
        o.period.to = m_to->date();
        return m_services.reports.build(ReportId::SupplierStatement, o);
    });
    m_opening = ui::plainLabel(QString(), statement);
    m_opening->setObjectName(QStringLiteral("opening"));
    m_statement = new QTableWidget(statement);
    m_statement->setObjectName(QStringLiteral("statement"));
    ui::setUpTable(m_statement, {T("supplierPage.date"), T("supplierPage.document"), T("supplierPage.what"),
                                 T("supplierPage.amount"), T("supplierPage.balance")});
    ui::keepOrder(m_statement);
    m_closing = ui::plainLabel(QString(), statement);
    m_closing->setObjectName(QStringLiteral("closing"));
    auto *statementLayout = new QVBoxLayout(statement);
    statementLayout->addLayout(filters);
    statementLayout->addWidget(m_opening);
    statementLayout->addWidget(m_statement, 1);
    output->insertWidget(0, m_closing);
    statementLayout->addLayout(output);
    m_tabs->addTab(statement, T("supplierPage.statementTab"));

    auto *right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->addWidget(m_tabs, 1);
    right->addWidget(m_message);
    auto *columns = new QHBoxLayout;
    columns->addWidget(leftPanel);
    columns->addLayout(right, 1);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 12, 22, 10);
    layout->addWidget(ui::headingLabel(T("pages.suppliers"), this));
    layout->addLayout(columns, 1);

    connect(m_search, &QLineEdit::textChanged, this, &SuppliersPage::filterChanged);
    connect(m_showInactive, &QCheckBox::toggled, this, &SuppliersPage::filterChanged);
    connect(m_consigns, &QCheckBox::toggled, m_payoutRow, &QWidget::setVisible);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &SuppliersPage::supplierChosen);
    connect(newButton, &QPushButton::clicked, this, &SuppliersPage::newSupplier);
    connect(saveButton, &QPushButton::clicked, this, &SuppliersPage::save);
    connect(m_toggle, &QPushButton::clicked, this, &SuppliersPage::toggleActive);
    connect(m_items, &QTableWidget::itemSelectionChanged, this, &SuppliersPage::itemChosen);
    connect(m_itemProduct, &ui::ProductPicker::productChosen, this, &SuppliersPage::itemProductChosen);
    connect(newItemButton, &QPushButton::clicked, this, &SuppliersPage::newItem);
    connect(saveItemButton, &QPushButton::clicked, this, &SuppliersPage::saveItem);
    connect(m_toggleItem, &QPushButton::clicked, this, &SuppliersPage::toggleItem);
    connect(show, &QPushButton::clicked, this, &SuppliersPage::showStatement);
    connect(m_statementCurrency, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &SuppliersPage::statementCurrencyChanged);
    connect(csvButton, &QPushButton::clicked, this, &SuppliersPage::saveCsv);

    fillCurrencies();
    filterChanged();
    if (m_table->rowCount() > 0)
        showSupplier(ui::rowId(m_table, 0));
    else
        newSupplier();
}

void SuppliersPage::fillCurrencies()
{
    const QString keep = m_currency->currentData().toString();
    m_currency->clear();
    for (const Currency &c : m_services.currencies.currencies(true))
        m_currency->addItem(QStringLiteral("%1  %2").arg(c.code, c.name), c.code);
    const int index = ui::indexOfData(m_currency, keep.isEmpty() ? m_services.currencies.homeCode() : keep);
    m_currency->setCurrentIndex(qMax(0, index));
}

void SuppliersPage::refresh()
{
    fillCurrencies();
    filterChanged();
    if (m_id != 0)
        showSupplier(m_id);
}

void SuppliersPage::filterChanged()
{
    const QString text = m_search->text().trimmed();
    QList<Supplier> shown;
    for (const Supplier &s : m_services.suppliers.suppliers(!m_showInactive->isChecked())) {
        if (text.isEmpty() || s.name.contains(text, Qt::CaseInsensitive) || s.contact.contains(text, Qt::CaseInsensitive)
            || s.phone.contains(text, Qt::CaseInsensitive))
            shown.append(s);
    }
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(shown.size());
    for (int i = 0; i < shown.size(); ++i) {
        const Supplier &s = shown.at(i);
        ui::setCell(m_table, i, 0, s.name);
        ui::setRowId(m_table, i, s.id);
        ui::setCell(m_table, i, 1, s.currency);
        ui::setCell(m_table, i, 2, balanceText(m_services, m_services.payables.balances(s.id)), true);
        if (!s.active)
            ui::greyRow(m_table, i);
    }
    ui::selectRowById(m_table, m_id);
    m_table->blockSignals(blocked);
}

void SuppliersPage::supplierChosen()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id != 0 && id != m_id)
        showSupplier(id);
}

void SuppliersPage::enableSupplierParts(bool enabled)
{
    m_toggle->setEnabled(enabled);
    for (int i = 1; i < m_tabs->count(); ++i)
        m_tabs->setTabEnabled(i, enabled);
}

void SuppliersPage::showSupplier(qint64 id)
{
    Supplier s;
    try {
        s = m_services.suppliers.supplier(id);
    } catch (const Error &e) {
        m_message->showError(e.message());
        return;
    }
    m_id = id;
    m_name->setText(s.name);
    m_contact->setText(s.contact);
    m_phone->setText(s.phone);
    m_email->setText(s.email);
    m_address->setText(s.address);
    m_taxNumber->setText(s.taxNumber);
    if (ui::indexOfData(m_currency, s.currency) < 0)
        m_currency->addItem(s.currency, s.currency);
    m_currency->setCurrentIndex(ui::indexOfData(m_currency, s.currency));
    m_terms->setValue(s.paymentTerms);
    m_sells->setChecked(s.sells);
    m_consigns->setChecked(s.consigns);
    m_payoutRule->setRule(s.payoutRule);
    m_notes->setText(s.notes);
    m_toggle->setText(s.active ? T("common.deactivate") : T("common.activate"));
    m_toggle->setObjectName(s.active ? QStringLiteral("deactivateSupplier") : QStringLiteral("activateSupplier"));
    ui::applyButtonVariant(m_toggle);
    enableSupplierParts(true);
    for (QWidget *w : findChildren<QWidget *>())
        ui::markField(w, false);
    ui::selectRowById(m_table, id);
    newItem();
    showItems();
    showOwed();
    m_statements.clear();
    m_statementCurrency->clear();
    m_statement->setRowCount(0);
    m_opening->clear();
    m_closing->clear();
}

void SuppliersPage::newSupplier()
{
    m_id = 0;
    m_table->clearSelection();
    for (QLineEdit *e : {m_name, m_contact, m_phone, m_email, m_address, m_taxNumber, m_notes})
        e->clear();
    m_currency->setCurrentIndex(qMax(0, ui::indexOfData(m_currency, m_services.currencies.homeCode())));
    m_terms->setValue(30);
    m_sells->setChecked(true);
    m_consigns->setChecked(false);
    m_payoutRule->clear();
    enableSupplierParts(false);
    m_items->setRowCount(0);
    m_balances->setRowCount(0);
    m_open->setRowCount(0);
    m_statement->setRowCount(0);
    m_tabs->setCurrentIndex(0);
    m_message->clearMessage();
    m_name->setFocus();
}

void SuppliersPage::save()
{
    Supplier s;
    s.id = m_id;
    if (m_id != 0)
        s.active = m_services.suppliers.supplier(m_id).active;
    s.name = m_name->text();
    s.contact = m_contact->text();
    s.phone = m_phone->text();
    s.email = m_email->text();
    s.address = m_address->text();
    s.taxNumber = m_taxNumber->text();
    s.currency = m_currency->currentData().toString();
    s.paymentTerms = m_terms->value();
    s.sells = m_sells->isChecked();
    s.consigns = m_consigns->isChecked();
    if (s.consigns && !m_payoutRule->rule(&s.payoutRule)) {
        m_message->showError(T("consignment.ruleInvalid"));
        ui::focusField(this, QStringLiteral("payoutAmount"));
        return;
    }
    s.notes = m_notes->text();
    try {
        const bool isNew = m_id == 0;
        const qint64 id = m_services.suppliers.save(s);
        filterChanged();
        showSupplier(id);
        m_message->showOk(isNew ? T("supplierPage.added").arg(s.name.trimmed()) : T("common.saved"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void SuppliersPage::toggleActive()
{
    if (m_id == 0)
        return;
    try {
        const Supplier s = m_services.suppliers.supplier(m_id);
        m_services.suppliers.setActive(m_id, !s.active);
        filterChanged();
        showSupplier(m_id);
        m_message->showOk(s.active ? T("supplierPage.deactivated").arg(s.name)
                                   : T("supplierPage.activated").arg(s.name));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

// --- Items ------------------------------------------------------------------------------------------------------

void SuppliersPage::showItems()
{
    const QList<SupplierItem> list = m_services.suppliers.items(m_id);
    const bool blocked = m_items->blockSignals(true);
    m_items->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const SupplierItem &it = list.at(i);
        ui::setCell(m_items, i, 0, QStringLiteral("%1 %2").arg(it.productCode, it.productName));
        ui::setRowId(m_items, i, it.id);
        ui::setCell(m_items, i, 1, it.supplierItemName.isEmpty()
                                       ? it.supplierCode
                                       : QStringLiteral("%1 %2").arg(it.supplierCode, it.supplierItemName).trimmed());
        const QString size = QStringLiteral("%1 %2").arg(formatQuantity(it.packSize), it.unitSymbol);
        ui::setCell(m_items, i, 2, it.packName.isEmpty() ? size : QStringLiteral("%1 (%2)").arg(it.packName, size));
        ui::setCell(m_items, i, 3, it.lastPrice < 0
                                       ? QString()
                                       : formatMoneyCode(it.lastPrice, m_services.currencies.currency(it.priceCurrency)),
                    true);
        ui::setCell(m_items, i, 4, it.priceDate.isValid() ? toStoredDate(it.priceDate) : QString());
        if (!it.active)
            ui::greyRow(m_items, i);
    }
    m_items->resizeColumnsToContents();
    m_items->horizontalHeader()->setStretchLastSection(true);
    ui::selectRowById(m_items, m_itemId);
    m_items->blockSignals(blocked);
}

void SuppliersPage::itemChosen()
{
    const qint64 id = ui::selectedRowId(m_items);
    if (id == 0 || id == m_itemId)
        return;
    const SupplierItem it = m_services.suppliers.item(id);
    m_itemId = id;
    m_itemProduct->setProductId(it.productId);
    m_itemProduct->setEnabled(false);
    m_itemCode->setText(it.supplierCode);
    m_itemName->setText(it.supplierItemName);
    m_packName->setText(it.packName);
    m_packSize->setDecimals(3);
    m_packSize->setQuantity(it.packSize);
    m_packUnit->setText(it.unitSymbol);
    // A price stays in the currency it was given in.
    const QString currency = it.priceCurrency.isEmpty() ? m_services.suppliers.supplier(m_id).currency : it.priceCurrency;
    m_itemCurrency->setText(currency);
    m_itemPrice->setDecimals(m_services.currencies.currency(currency).decimals);
    if (it.lastPrice >= 0)
        m_itemPrice->setValue(it.lastPrice);
    else
        m_itemPrice->clear();
    m_toggleItem->setText(it.active ? T("common.deactivate") : T("common.activate"));
    m_toggleItem->setObjectName(it.active ? QStringLiteral("deactivateItem") : QStringLiteral("activateItem"));
    ui::applyButtonVariant(m_toggleItem);
    m_toggleItem->setEnabled(true);
    showComparison(it.productId);
}

void SuppliersPage::itemProductChosen(qint64 id)
{
    if (id == 0)
        return;
    const Product p = m_services.products.product(id);
    m_packUnit->setText(p.unitSymbol);
    if (m_packSize->text().isEmpty())
        m_packSize->setQuantity(kQuantityOne);
    showComparison(id);
    m_itemCode->setFocus();
}

void SuppliersPage::newItem()
{
    m_itemId = 0;
    m_items->clearSelection();
    m_itemProduct->clearProduct();
    m_itemProduct->setEnabled(true);
    m_itemCode->clear();
    m_itemName->clear();
    m_packName->clear();
    m_packSize->clear();
    m_packUnit->clear();
    m_itemPrice->clear();
    if (m_id != 0) {
        const QString currency = m_services.suppliers.supplier(m_id).currency;
        m_itemCurrency->setText(currency);
        m_itemPrice->setDecimals(m_services.currencies.currency(currency).decimals);
    }
    m_toggleItem->setEnabled(false);
    m_comparison->setRowCount(0);
    m_comparisonTitle->setText(T("supplierPage.comparison"));
}

void SuppliersPage::saveItem()
{
    if (m_id == 0)
        return;
    SupplierItem it;
    if (m_itemId != 0)
        it = m_services.suppliers.item(m_itemId);
    it.supplierId = m_id;
    if (m_itemId == 0) {
        if (m_itemProduct->productId() == 0 && !m_itemProduct->pickTyped()) {
            m_message->showError(T("stockEntries.chooseProduct"));
            ui::focusField(this, QStringLiteral("product"));
            return;
        }
        it.productId = m_itemProduct->productId();
    }
    it.supplierCode = m_itemCode->text();
    it.supplierItemName = m_itemName->text();
    it.packName = m_packName->text();
    qint64 size = 0;
    if (!m_packSize->quantity(&size)) {
        m_message->showError(T("products.quantityInvalid"));
        ui::focusField(this, QStringLiteral("packSize"));
        return;
    }
    it.packSize = size;
    qint64 price = -1;
    if (!m_itemPrice->text().trimmed().isEmpty() && !m_itemPrice->value(&price)) {
        m_message->showError(T("products.priceInvalid"));
        ui::focusField(this, QStringLiteral("lastPrice"));
        return;
    }
    if (price != it.lastPrice) {
        it.lastPrice = price;
        it.priceCurrency = m_itemCurrency->text();
        it.priceDate = m_services.clock.today();
    }
    try {
        const bool isNew = m_itemId == 0;
        m_itemId = m_services.suppliers.saveItem(it);
        showItems();
        const qint64 id = m_itemId;
        m_itemId = 0;
        ui::selectRowById(m_items, id);
        itemChosen();
        m_message->showOk(isNew ? T("supplierPage.itemAdded") : T("common.saved"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void SuppliersPage::toggleItem()
{
    if (m_itemId == 0)
        return;
    try {
        const SupplierItem it = m_services.suppliers.item(m_itemId);
        m_services.suppliers.setItemActive(m_itemId, !it.active);
        const qint64 id = m_itemId;
        showItems();
        m_itemId = 0;
        ui::selectRowById(m_items, id);
        itemChosen();
        m_message->showOk(T("common.saved"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void SuppliersPage::showComparison(qint64 productId)
{
    const QList<PriceComparison> list = m_services.suppliers.priceComparison(productId);
    const Currency home = m_services.currencies.home();
    const Product p = m_services.products.product(productId);
    m_comparisonTitle->setText(T("supplierPage.comparisonFor").arg(p.name));
    m_comparison->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const PriceComparison &c = list.at(i);
        ui::setCell(m_comparison, i, 0, c.item.supplierName);
        ui::setCell(m_comparison, i, 1, QStringLiteral("%1 %2").arg(formatQuantity(c.item.packSize), c.item.unitSymbol),
                    true);
        ui::setCell(m_comparison, i, 2, c.item.lastPrice < 0
                                            ? QString()
                                            : formatMoneyCode(c.item.lastPrice,
                                                              m_services.currencies.currency(c.item.priceCurrency)),
                    true);
        ui::setCell(m_comparison, i, 3, c.homeUnitPrice < 0 ? T("supplierPage.noPrice")
                                                            : formatMoneyCode(c.homeUnitPrice, home),
                    true);
    }
    m_comparison->resizeColumnsToContents();
    m_comparison->horizontalHeader()->setStretchLastSection(true);
}

// --- Owed -------------------------------------------------------------------------------------------------------

void SuppliersPage::showOwed()
{
    const QList<SupplierBalance> balances = m_services.payables.balances(m_id);
    m_balances->setRowCount(balances.size());
    for (int i = 0; i < balances.size(); ++i) {
        const SupplierBalance &b = balances.at(i);
        const Currency c = m_services.currencies.currency(b.currency);
        ui::setCell(m_balances, i, 0, b.currency);
        ui::setCell(m_balances, i, 1, formatAmount(b.owed, c.decimals), true);
        ui::setCell(m_balances, i, 2, formatAmount(b.credit, c.decimals), true);
        ui::setCell(m_balances, i, 3, formatAmount(b.balance(), c.decimals), true);
    }
    m_balances->resizeColumnsToContents();
    const QList<OpenPurchase> open = m_services.payables.openPurchases(m_id);
    const QDate today = m_services.clock.today();
    m_open->setRowCount(open.size());
    for (int i = 0; i < open.size(); ++i) {
        const OpenPurchase &o = open.at(i);
        const Currency c = m_services.currencies.currency(o.currency);
        ui::setCell(m_open, i, 0, o.number);
        ui::setRowId(m_open, i, o.purchaseId);
        ui::setCell(m_open, i, 1, o.invoiceNumber);
        ui::setCell(m_open, i, 2, toStoredDate(o.invoiceDate));
        ui::setCell(m_open, i, 3, toStoredDate(o.dueDate));
        ui::setCell(m_open, i, 4, formatMoneyCode(o.total, c), true);
        ui::setCell(m_open, i, 5, formatMoneyCode(o.outstanding, c), true);
        if (o.dueDate < today)
            m_open->item(i, 3)->setForeground(ui::themeColor(QStringLiteral("danger")));
    }
    m_open->resizeColumnsToContents();
    m_open->horizontalHeader()->setStretchLastSection(true);
}

// --- Statement --------------------------------------------------------------------------------------------------

void SuppliersPage::showStatement()
{
    if (m_id == 0)
        return;
    if (m_from->date() > m_to->date()) {
        m_message->showError(T("supplierPage.datesBackwards"));
        ui::focusField(this, QStringLiteral("from"));
        return;
    }
    m_statements = m_services.payables.statement(m_id, m_from->date(), m_to->date());
    const QString keep = m_statementCurrency->currentText();
    m_statementCurrency->blockSignals(true);
    m_statementCurrency->clear();
    for (const SupplierStatement &s : m_statements)
        m_statementCurrency->addItem(s.currency);
    m_statementCurrency->setCurrentIndex(qMax(0, m_statementCurrency->findText(keep)));
    m_statementCurrency->setVisible(m_statements.size() > 1);
    m_statementCurrency->blockSignals(false);
    statementCurrencyChanged();
    if (m_statements.isEmpty())
        m_message->showOk(T("supplierPage.nothingInPeriod"));
    else
        m_message->clearMessage();
}

void SuppliersPage::statementCurrencyChanged()
{
    const int index = m_statementCurrency->currentIndex();
    if (index < 0 || index >= m_statements.size()) {
        m_statement->setRowCount(0);
        m_opening->clear();
        m_closing->clear();
        return;
    }
    const SupplierStatement &s = m_statements.at(index);
    const Currency c = m_services.currencies.currency(s.currency);
    m_opening->setText(T("supplierPage.openingBalance").arg(toStoredDate(m_from->date()), formatMoneyCode(s.opening, c)));
    m_closing->setText(T("supplierPage.closingBalance").arg(toStoredDate(m_to->date()), formatMoneyCode(s.closing, c)));
    m_statement->setRowCount(s.rows.size());
    for (int i = 0; i < s.rows.size(); ++i) {
        const StatementRow &r = s.rows.at(i);
        ui::setCell(m_statement, i, 0, toStoredDate(r.date));
        ui::setCell(m_statement, i, 1, r.document);
        ui::setCell(m_statement, i, 2, r.description);
        ui::setCell(m_statement, i, 3, formatAmount(r.amount, c.decimals), true);
        ui::setCell(m_statement, i, 4, formatAmount(r.balance, c.decimals), true);
    }
    m_statement->resizeColumnsToContents();
    m_statement->horizontalHeader()->setStretchLastSection(true);
}

void SuppliersPage::saveCsv()
{
    if (m_id == 0)
        return;
    if (m_statements.isEmpty())
        showStatement();
    if (m_statements.isEmpty())
        return;
    const Supplier s = m_services.suppliers.supplier(m_id);
    const QString path = askCsvPath(this, QStringLiteral("statement-%1.csv").arg(toStoredDate(m_to->date())));
    if (path.isEmpty())
        return;
    QList<QStringList> rows;
    rows << QStringList{T("supplierPage.date"), T("supplierPage.document"), T("supplierPage.what"),
                        T("supplierPage.currency"), T("supplierPage.amount"), T("supplierPage.balance")};
    for (const SupplierStatement &st : m_statements) {
        const Currency c = m_services.currencies.currency(st.currency);
        rows << QStringList{toStoredDate(m_from->date()), QString(), T("supplierPage.opening").arg(s.name), st.currency,
                            QString(), formatAmount(st.opening, c.decimals)};
        for (const StatementRow &r : st.rows)
            rows << QStringList{toStoredDate(r.date), r.document, r.description, st.currency,
                                formatAmount(r.amount, c.decimals), formatAmount(r.balance, c.decimals)};
        rows << QStringList{toStoredDate(m_to->date()), QString(), T("supplierPage.closing"), st.currency, QString(),
                            formatAmount(st.closing, c.decimals)};
    }
    try {
        csv::writeFile(path, rows);
        m_message->showOk(T("csv.saved").arg(QDir::toNativeSeparators(path)));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

} // namespace sm

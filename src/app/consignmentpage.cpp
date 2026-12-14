#include "consignmentpage.h"

#include "accountchooser.h"
#include "csv.h"
#include "error.h"
#include "money.h"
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
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

QString dateText(const QDate &date)
{
    return date.isValid() ? toStoredDate(date) : QString();
}

// The places goods can be received into or given back from: not Damaged, which has its own tab.
void fillPlaces(QComboBox *combo, Services &services)
{
    const qint64 keep = combo->currentData().toLongLong();
    combo->clear();
    for (const Location &l : services.lists.locations(true)) {
        if (l.kind != LocationKind::Damaged)
            combo->addItem(l.name, l.id);
    }
    int index = ui::indexOfData(combo, keep != 0 ? keep : services.lists.shopLocation());
    combo->setCurrentIndex(qMax(0, index));
}

QString minPriceText(qint64 minPrice, const Currency &home)
{
    return minPrice >= 0 ? formatAmount(minPrice, home.decimals) : QString();
}

} // namespace

void fillConsignorCombo(QComboBox *combo, Services &services, bool allOption)
{
    ui::limitComboWidth(combo);
    const qint64 keep = combo->currentData().toLongLong();
    const bool blocked = combo->blockSignals(true);
    combo->clear();
    if (allOption)
        combo->addItem(T("consignmentPage.allConsignors"), qint64(0));
    for (const Supplier &s : services.suppliers.suppliers(true)) {
        if (s.consigns)
            combo->addItem(s.name, s.id);
    }
    combo->setCurrentIndex(qMax(0, ui::indexOfData(combo, keep)));
    combo->blockSignals(blocked);
}

// --- Receive goods -------------------------------------------------------------------------------------------------

ConsignmentReceiveTab::ConsignmentReceiveTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const Currency home = services.currencies.home();
    const QDate today = services.clock.today();
    auto *formBox = new QGroupBox(T("consignmentPage.receiveTitle"), this);
    m_consignor = new QComboBox(formBox);
    m_consignor->setObjectName(QStringLiteral("consignor"));
    m_date = ui::dateEdit(QStringLiteral("date"), today, formBox);
    m_date->setMaximumDate(today);
    m_hasEnd = new QCheckBox(T("consignmentPage.agreementEnds"), formBox);
    m_hasEnd->setObjectName(QStringLiteral("hasAgreementEnd"));
    m_end = ui::dateEdit(QStringLiteral("agreementEnd"), today.addMonths(3), formBox);
    m_end->setEnabled(false);
    m_location = new QComboBox(formBox);
    m_location->setObjectName(QStringLiteral("location"));
    m_location->setProperty("plainList", true);
    m_note = new QLineEdit(formBox);
    m_note->setObjectName(QStringLiteral("note"));
    auto *head = new QGridLayout;
    head->addWidget(ui::plainLabel(T("consignmentPage.consignor"), formBox), 0, 0);
    head->addWidget(m_consignor, 0, 1);
    head->addWidget(ui::plainLabel(T("consignmentPage.date"), formBox), 0, 2);
    head->addWidget(m_date, 0, 3);
    head->addWidget(m_hasEnd, 1, 0);
    head->addWidget(m_end, 1, 1);
    head->addWidget(ui::plainLabel(T("consignmentPage.goodsTo"), formBox), 1, 2);
    head->addWidget(m_location, 1, 3);
    head->addWidget(ui::plainLabel(T("consignmentPage.note"), formBox), 2, 0);
    head->addWidget(m_note, 2, 1, 1, 3);
    head->setColumnStretch(1, 1);

    m_product = new ui::ProductPicker(services, formBox);
    m_product->setObjectName(QStringLiteral("lineProduct"));
    m_quantity = new ui::QuantityEdit(3, formBox);
    m_quantity->setObjectName(QStringLiteral("lineQuantity"));
    m_quantity->setPlaceholderText(T("consignmentPage.quantity"));
    m_quantity->setMaximumWidth(80);
    m_price = new ui::NumberEdit(home.decimals, formBox);
    m_price->setObjectName(QStringLiteral("linePrice"));
    m_price->setPlaceholderText(T("consignmentPage.price"));
    m_price->setMaximumWidth(90);
    m_minPrice = new ui::NumberEdit(home.decimals, formBox);
    m_minPrice->setObjectName(QStringLiteral("lineMinPrice"));
    m_minPrice->setPlaceholderText(T("consignmentPage.lowest"));
    m_minPrice->setMaximumWidth(120);
    m_rule = new PayoutRuleEdit(home, T("consignmentPage.usualRule"), QStringLiteral("linePayoutKind"),
                                QStringLiteral("linePayoutAmount"), formBox);
    auto *addButton = ui::button(T("consignmentPage.addLine"), QStringLiteral("addLine"), formBox);
    auto *removeButton = ui::button(T("consignmentPage.removeLine"), QStringLiteral("removeLine"), formBox);
    auto *entry = new QHBoxLayout;
    entry->addWidget(m_product, 1);
    entry->addWidget(ui::withSuffix(m_quantity, &m_unit, formBox));
    entry->addWidget(m_price);
    entry->addWidget(m_minPrice);
    auto *ruleRow = new QHBoxLayout;
    ruleRow->addWidget(ui::plainLabel(T("consignmentPage.rule"), formBox));
    ruleRow->addWidget(m_rule, 1);
    ruleRow->addWidget(addButton);
    ruleRow->addWidget(removeButton);
    m_lines = new QTableWidget(formBox);
    m_lines->setObjectName(QStringLiteral("lines"));
    ui::setUpTable(m_lines, {T("consignmentPage.product"), T("consignmentPage.quantity"), T("consignmentPage.price"),
                             T("consignmentPage.lowest"), T("consignmentPage.rule")});
    ui::keepOrder(m_lines);
    ui::stretchColumn(m_lines, 0);
    m_ruleHint = ui::hintLabel(QString(), formBox);
    m_ruleHint->setObjectName(QStringLiteral("ruleHint"));
    auto *saveButton = ui::button(T("consignmentPage.saveReceipt"), QStringLiteral("saveReceipt"), formBox);
    auto *saveRow = new QHBoxLayout;
    saveRow->addWidget(m_ruleHint, 1);
    saveRow->addWidget(saveButton);
    auto *formLayout = new QVBoxLayout(formBox);
    formLayout->addLayout(head);
    formLayout->addLayout(entry);
    formLayout->addLayout(ruleRow);
    formLayout->addWidget(m_lines, 1);
    formLayout->addLayout(saveRow);

    auto *listBox = new QGroupBox(T("consignmentPage.receiptsTitle"), this);
    m_receipts = new QTableWidget(listBox);
    m_receipts->setObjectName(QStringLiteral("receipts"));
    ui::setUpTable(m_receipts, {T("consignmentPage.number"), T("consignmentPage.date"),
                                T("consignmentPage.consignor")});
    ui::stretchColumn(m_receipts, 2);
    ui::setSortReload(m_receipts, [this]() { showReceipts(); });
    m_details = ui::plainLabel(QString(), listBox);
    m_details->setObjectName(QStringLiteral("receiptDetails"));
    m_details->setWordWrap(true);
    m_reason = new QLineEdit(listBox);
    m_reason->setObjectName(QStringLiteral("reason"));
    m_reason->setPlaceholderText(T("consignmentPage.reversePlaceholder"));
    auto *reverseButton = ui::button(T("consignmentPage.reverse"), QStringLiteral("reverseReceipt"), listBox);
    auto *reverseRow = new QHBoxLayout;
    reverseRow->addWidget(m_reason, 1);
    reverseRow->addWidget(reverseButton);
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addWidget(m_receipts, 1);
    listLayout->addWidget(m_details);
    listLayout->addLayout(reverseRow);
    listBox->setFixedWidth(320);

    m_message = new ui::MessageLine(this);
    auto *columns = new QHBoxLayout;
    columns->addWidget(formBox, 1);
    columns->addWidget(listBox);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_consignor, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &ConsignmentReceiveTab::consignorChanged);
    connect(m_hasEnd, &QCheckBox::toggled, m_end, &QWidget::setEnabled);
    connect(m_product, &ui::ProductPicker::productChosen, this, &ConsignmentReceiveTab::productChosen);
    connect(addButton, &QPushButton::clicked, this, &ConsignmentReceiveTab::addLine);
    connect(m_minPrice, &QLineEdit::returnPressed, this, &ConsignmentReceiveTab::addLine);
    connect(removeButton, &QPushButton::clicked, this, &ConsignmentReceiveTab::removeLine);
    connect(saveButton, &QPushButton::clicked, this, &ConsignmentReceiveTab::saveReceipt);
    connect(m_receipts, &QTableWidget::itemSelectionChanged, this, &ConsignmentReceiveTab::receiptChosen);
    connect(reverseButton, &QPushButton::clicked, this, &ConsignmentReceiveTab::reverseReceipt);
    refresh();
}

void ConsignmentReceiveTab::refresh()
{
    fillConsignorCombo(m_consignor, m_services, false);
    fillPlaces(m_location, m_services);
    m_date->setMaximumDate(m_services.clock.today());
    consignorChanged();
    showReceipts();
}

void ConsignmentReceiveTab::consignorChanged()
{
    const qint64 id = m_consignor->currentData().toLongLong();
    if (id == 0) {
        m_ruleHint->setText(T("consignmentPage.noConsignors"));
        return;
    }
    const Supplier s = m_services.suppliers.supplier(id);
    m_ruleHint->setText(s.payoutRule.set
                            ? T("consignmentPage.usualRuleIs").arg(payoutRuleText(s.payoutRule,
                                                                                  m_services.currencies.home()))
                            : T("consignmentPage.noUsualRule"));
}

void ConsignmentReceiveTab::productChosen(qint64 id)
{
    if (id == 0)
        return;
    const Product p = m_services.products.product(id);
    m_quantity->setDecimals(p.unitDecimals);
    m_unit->setText(p.unitSymbol);
    m_price->setValue(p.sellingPrice);
    if (p.minPrice >= 0)
        m_minPrice->setValue(p.minPrice);
    else
        m_minPrice->clear();
    m_rule->setRule(p.payoutRule);
    m_quantity->setFocus();
    m_quantity->selectAll();
}

void ConsignmentReceiveTab::addLine()
{
    if (m_product->productId() == 0 && !m_product->pickTyped()) {
        m_message->showError(T("consignmentPage.chooseProduct"));
        ui::focusField(this, QStringLiteral("lineProduct"));
        return;
    }
    Row row;
    row.line.productId = m_product->productId();
    if (!m_quantity->quantity(&row.line.quantity) || row.line.quantity <= 0) {
        m_message->showError(T("consignmentPage.quantityInvalid"));
        ui::focusField(this, QStringLiteral("lineQuantity"));
        return;
    }
    qint64 price = 0;
    if (!m_price->value(&price, false)) {
        if (!m_price->text().trimmed().isEmpty()) {
            m_message->showError(T("consignmentPage.priceInvalid"));
            ui::focusField(this, QStringLiteral("linePrice"));
            return;
        }
        price = -1;
    }
    row.line.price = price;
    qint64 minPrice = -1;
    if (!m_minPrice->text().trimmed().isEmpty() && !m_minPrice->value(&minPrice, false)) {
        m_message->showError(T("consignmentPage.priceInvalid"));
        ui::focusField(this, QStringLiteral("lineMinPrice"));
        return;
    }
    row.line.minPrice = minPrice;
    if (!m_rule->rule(&row.line.rule)) {
        m_message->showError(T("consignment.ruleInvalid"));
        ui::focusField(this, QStringLiteral("linePayoutAmount"));
        return;
    }
    for (const Row &r : m_rows) {
        if (r.line.productId == row.line.productId) {
            m_message->showError(T("consignment.productTwice").arg(r.name));
            return;
        }
    }
    const Product p = m_services.products.product(row.line.productId);
    row.name = p.name;
    row.unit = p.unitSymbol;
    row.decimals = p.unitDecimals;
    if (row.line.price < 0)
        row.line.price = p.sellingPrice;
    m_rows << row;
    showLines();
    m_product->clearProduct();
    m_quantity->clear();
    m_price->clear();
    m_minPrice->clear();
    m_rule->clear();
    m_unit->clear();
    m_message->clearMessage();
    m_product->setFocus();
}

void ConsignmentReceiveTab::removeLine()
{
    const int row = m_lines->currentRow();
    if (row < 0 || row >= m_rows.size()) {
        m_message->showError(T("consignmentPage.chooseLine"));
        return;
    }
    m_rows.removeAt(row);
    showLines();
}

void ConsignmentReceiveTab::showLines()
{
    const Currency home = m_services.currencies.home();
    m_lines->setRowCount(m_rows.size());
    for (int i = 0; i < m_rows.size(); ++i) {
        const Row &r = m_rows.at(i);
        ui::setCell(m_lines, i, 0, r.name);
        ui::setCell(m_lines, i, 1, formatQuantity(r.line.quantity) + QLatin1Char(' ') + r.unit, true);
        ui::setCell(m_lines, i, 2, formatAmount(r.line.price, home.decimals), true);
        ui::setCell(m_lines, i, 3, minPriceText(r.line.minPrice, home), true);
        ui::setCell(m_lines, i, 4, r.line.rule.set ? payoutRuleText(r.line.rule, home) : T("consignmentPage.usualRule"));
    }
}

void ConsignmentReceiveTab::clearReceipt()
{
    m_rows.clear();
    showLines();
    m_note->clear();
    m_hasEnd->setChecked(false);
    m_date->setDate(m_services.clock.today());
}

void ConsignmentReceiveTab::saveReceipt()
{
    ConsignmentReceiptInput in;
    in.consignorId = m_consignor->currentData().toLongLong();
    in.date = m_date->date();
    if (m_hasEnd->isChecked())
        in.agreementEnd = m_end->date();
    in.locationId = m_location->currentData().toLongLong();
    in.note = m_note->text();
    for (const Row &r : m_rows)
        in.lines << r.line;
    try {
        const qint64 id = m_services.consignment.receive(in);
        const ConsignmentReceipt r = m_services.consignment.receipt(id);
        clearReceipt();
        showReceipts();
        ui::selectRowById(m_receipts, id);
        m_message->showOk(T("consignmentPage.received").arg(r.number, r.consignorName));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void ConsignmentReceiveTab::showReceipts()
{
    const qint64 keep = ui::selectedRowId(m_receipts);
    const QList<ConsignmentReceipt> list = m_services.consignment.receipts(
        0, ui::listOrder(m_receipts, {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("consignor")}));
    const bool blocked = m_receipts->blockSignals(true);
    m_receipts->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const ConsignmentReceipt &r = list.at(i);
        ui::setCell(m_receipts, i, 0, r.number);
        ui::setCell(m_receipts, i, 1, toStoredDate(r.date));
        ui::setCell(m_receipts, i, 2, r.reversed ? T("consignmentPage.reversedName").arg(r.consignorName)
                                                 : r.consignorName);
        ui::setRowId(m_receipts, i, r.id);
        if (r.reversed)
            ui::greyRow(m_receipts, i);
    }
    ui::setCutShort(m_receipts, list.size() >= 500);
    ui::selectRowById(m_receipts, keep);
    m_receipts->blockSignals(blocked);
    receiptChosen();
}

void ConsignmentReceiveTab::receiptChosen()
{
    const qint64 id = ui::selectedRowId(m_receipts);
    if (id == 0) {
        m_details->clear();
        return;
    }
    const Currency home = m_services.currencies.home();
    const ConsignmentReceipt r = m_services.consignment.receipt(id);
    QStringList lines;
    lines << T("consignmentPage.receiptHead").arg(r.number, r.consignorName, r.locationName);
    if (r.agreementEnd.isValid())
        lines << T("consignmentPage.agreementEndsOn").arg(toStoredDate(r.agreementEnd));
    for (const ConsignmentReceiptLine &l : r.lines)
        lines << T("consignmentPage.receiptLine").arg(formatQuantity(l.quantity), l.unitSymbol, l.productName,
                                                      formatMoney(l.price, home));
    if (!r.note.isEmpty())
        lines << r.note;
    if (r.reversed)
        lines << T("consignmentPage.reversedBecause").arg(r.reverseReason);
    m_details->setText(lines.join(QLatin1Char('\n')));
}

void ConsignmentReceiveTab::reverseReceipt()
{
    const qint64 id = ui::selectedRowId(m_receipts);
    if (id == 0) {
        m_message->showError(T("consignmentPage.chooseReceipt"));
        return;
    }
    try {
        const ConsignmentReceipt r = m_services.consignment.receipt(id);
        if (!m_reason->text().trimmed().isEmpty()
            && !ui::confirm(this, T("consignmentPage.reverseReceiptConfirm").arg(r.number, r.consignorName)))
            return;
        m_services.consignment.reverseReceipt(id, m_reason->text());
        m_reason->clear();
        showReceipts();
        m_message->showOk(T("consignmentPage.receiptReversed").arg(r.number));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Goods ---------------------------------------------------------------------------------------------------------

ConsignedGoodsTab::ConsignedGoodsTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const Currency home = services.currencies.home();
    m_consignor = new QComboBox(this);
    m_consignor->setObjectName(QStringLiteral("consignorFilter"));
    m_agedOnly = new QCheckBox(T("consignmentPage.agedOnly"), this);
    m_agedOnly->setObjectName(QStringLiteral("agedOnly"));
    m_ageDays = new QSpinBox(this);
    m_ageDays->setObjectName(QStringLiteral("ageDays"));
    m_ageDays->setRange(1, 3650);
    m_ageDays->setSuffix(T("consignmentPage.daysSuffix"));
    auto *saveAgeButton = ui::button(T("common.save"), QStringLiteral("saveAgeDays"), this);
    auto *filters = new QHBoxLayout;
    filters->addWidget(ui::plainLabel(T("consignmentPage.consignor"), this));
    filters->addWidget(m_consignor);
    filters->addWidget(m_agedOnly);
    filters->addStretch();
    filters->addWidget(ui::plainLabel(T("consignmentPage.agedAfter"), this));
    filters->addWidget(m_ageDays);
    filters->addWidget(saveAgeButton);

    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("goods"));
    ui::setUpTable(m_table, {T("consignmentPage.product"), T("consignmentPage.consignor"), T("consignmentPage.price"),
                             T("consignmentPage.lowest"), T("consignmentPage.rule"), T("consignmentPage.onHand"),
                             T("consignmentPage.damaged"), T("consignmentPage.since"),
                             T("consignmentPage.agreementEnd")});
    ui::stretchColumn(m_table, 0);

    m_title = ui::titleLabel(T("consignmentPage.chooseGoods"), this);
    m_title->setObjectName(QStringLiteral("goodsTitle"));
    auto *termsBox = new QGroupBox(T("consignmentPage.termsTitle"), this);
    m_rule = new PayoutRuleEdit(home, T("consignmentPage.usualRule"), QStringLiteral("payoutKind"),
                                QStringLiteral("payoutAmount"), termsBox);
    m_minPrice = new ui::NumberEdit(home.decimals, termsBox);
    m_minPrice->setObjectName(QStringLiteral("minPrice"));
    m_minPrice->setPlaceholderText(T("consignment.noMinimum"));
    m_minPrice->setMaximumWidth(110);
    auto *saveTermsButton = ui::button(T("consignmentPage.saveTerms"), QStringLiteral("saveTerms"), termsBox);
    auto *termsForm = new QFormLayout;
    termsForm->addRow(T("consignmentPage.rule"), m_rule);
    termsForm->addRow(T("consignmentPage.lowest"), m_minPrice);
    auto *termsLayout = new QVBoxLayout(termsBox);
    termsLayout->addLayout(termsForm);
    termsLayout->addWidget(saveTermsButton, 0, Qt::AlignRight);

    auto *backBox = new QGroupBox(T("consignmentPage.giveBackTitle"), this);
    m_location = new QComboBox(backBox);
    m_location->setObjectName(QStringLiteral("location"));
    m_location->setProperty("plainList", true);
    m_quantity = new ui::QuantityEdit(3, backBox);
    m_quantity->setObjectName(QStringLiteral("giveBackQuantity"));
    m_quantity->setMaximumWidth(90);
    m_note = new QLineEdit(backBox);
    m_note->setObjectName(QStringLiteral("giveBackNote"));
    auto *giveBackButton = ui::button(T("consignmentPage.giveBack"), QStringLiteral("giveBack"), backBox);
    auto *quantityRow = new QHBoxLayout;
    quantityRow->addWidget(m_location, 1);
    quantityRow->addWidget(ui::withSuffix(m_quantity, &m_unit, backBox));
    auto *backForm = new QFormLayout;
    backForm->addRow(T("consignmentPage.from"), quantityRow);
    backForm->addRow(T("consignmentPage.note"), m_note);
    auto *backLayout = new QVBoxLayout(backBox);
    backLayout->addLayout(backForm);
    backLayout->addWidget(giveBackButton, 0, Qt::AlignRight);

    auto *boxes = new QHBoxLayout;
    boxes->addWidget(termsBox, 1);
    boxes->addWidget(backBox, 1);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(filters);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_title);
    layout->addLayout(boxes);
    layout->addWidget(ui::hintLabel(T("consignmentPage.goodsHint"), this));
    layout->addWidget(m_message);

    connect(m_consignor, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ConsignedGoodsTab::refresh);
    connect(m_agedOnly, &QCheckBox::toggled, this, &ConsignedGoodsTab::refresh);
    connect(saveAgeButton, &QPushButton::clicked, this, &ConsignedGoodsTab::saveAgeDays);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &ConsignedGoodsTab::goodsChosen);
    connect(saveTermsButton, &QPushButton::clicked, this, &ConsignedGoodsTab::saveTerms);
    connect(giveBackButton, &QPushButton::clicked, this, &ConsignedGoodsTab::giveBack);
    refresh();
}

void ConsignedGoodsTab::refresh()
{
    fillConsignorCombo(m_consignor, m_services, true);
    fillPlaces(m_location, m_services);
    m_ageDays->setValue(m_services.consignment.ageDays());
    const Currency home = m_services.currencies.home();
    const qint64 keep = ui::selectedRowId(m_table);
    m_goods = m_services.consignment.goods(m_consignor->currentData().toLongLong(), m_agedOnly->isChecked());
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(m_goods.size());
    for (int i = 0; i < m_goods.size(); ++i) {
        const ConsignedGoods &g = m_goods.at(i);
        ui::setCell(m_table, i, 0, g.productName);
        ui::setCell(m_table, i, 1, g.consignorName);
        ui::setCell(m_table, i, 2, formatAmount(g.price, home.decimals), true);
        ui::setCell(m_table, i, 3, minPriceText(g.minPrice, home), true);
        ui::setCell(m_table, i, 4, g.rule.set ? payoutRuleText(g.rule, home) : T("consignmentPage.noRule"));
        ui::setCell(m_table, i, 5, formatQuantity(g.onHand) + QLatin1Char(' ') + g.unitSymbol, true);
        ui::setCell(m_table, i, 6, g.damaged > 0 ? formatQuantity(g.damaged) : QString(), true);
        ui::setCell(m_table, i, 7, g.oldestOnHand.isValid()
                                       ? T("consignmentPage.sinceDays").arg(toStoredDate(g.oldestOnHand)).arg(g.age)
                                       : QString());
        ui::setCell(m_table, i, 8, dateText(g.agreementEnd));
        ui::setRowId(m_table, i, g.productId);
        if (g.aged) {
            m_table->item(i, 7)->setForeground(ui::themeColor(QStringLiteral("danger")));
            m_table->item(i, 8)->setForeground(ui::themeColor(QStringLiteral("danger")));
        }
    }
    ui::selectRowById(m_table, keep);
    m_table->blockSignals(blocked);
    goodsChosen();
}

void ConsignedGoodsTab::goodsChosen()
{
    const qint64 id = ui::selectedRowId(m_table);
    for (const ConsignedGoods &g : m_goods) {
        if (g.productId != id)
            continue;
        const Product p = m_services.products.product(id);
        m_title->setText(T("consignmentPage.goodsOf").arg(g.productName, g.consignorName));
        m_rule->setRule(p.payoutRule);
        if (g.minPrice >= 0)
            m_minPrice->setValue(g.minPrice);
        else
            m_minPrice->clear();
        m_quantity->setDecimals(p.unitDecimals);
        m_quantity->setQuantity(g.onHand > 0 ? g.onHand : -1);
        m_unit->setText(g.unitSymbol);
        return;
    }
    m_title->setText(T("consignmentPage.chooseGoods"));
    m_rule->clear();
    m_minPrice->clear();
    m_quantity->clear();
    m_unit->clear();
}

void ConsignedGoodsTab::saveTerms()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id == 0) {
        m_message->showError(T("consignmentPage.chooseGoods"));
        return;
    }
    PayoutRule rule;
    if (!m_rule->rule(&rule)) {
        m_message->showError(T("consignment.ruleInvalid"));
        ui::focusField(this, QStringLiteral("payoutAmount"));
        return;
    }
    qint64 minPrice = -1;
    if (!m_minPrice->text().trimmed().isEmpty() && !m_minPrice->value(&minPrice, false)) {
        m_message->showError(T("consignmentPage.priceInvalid"));
        ui::focusField(this, QStringLiteral("minPrice"));
        return;
    }
    try {
        m_services.consignment.setProductTerms(id, rule, minPrice);
        refresh();
        m_message->showOk(T("common.saved"));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void ConsignedGoodsTab::giveBack()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id == 0) {
        m_message->showError(T("consignmentPage.chooseGoods"));
        return;
    }
    const Product p = m_services.products.product(id);
    GiveBackLineInput line;
    line.productId = id;
    line.locationId = m_location->currentData().toLongLong();
    if (!m_quantity->quantity(&line.quantity) || line.quantity <= 0) {
        m_message->showError(T("consignmentPage.quantityInvalid"));
        ui::focusField(this, QStringLiteral("giveBackQuantity"));
        return;
    }
    if (!ui::confirm(this, T("consignmentPage.giveBackConfirm")
                               .arg(formatQuantity(line.quantity), p.unitSymbol, p.name, p.consignorName)))
        return;
    GiveBackInput in;
    in.consignorId = p.consignorId;
    in.note = m_note->text();
    in.lines << line;
    try {
        const qint64 backId = m_services.consignment.giveBack(in);
        QString number;
        for (const GivenBack &g : m_services.consignment.givenBack(p.consignorId)) {
            if (g.id == backId)
                number = g.number;
        }
        m_note->clear();
        refresh();
        m_message->showOk(T("consignmentPage.givenBack").arg(number, p.consignorName));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void ConsignedGoodsTab::saveAgeDays()
{
    try {
        m_services.consignment.setAgeDays(m_ageDays->value());
        refresh();
        m_message->showOk(T("common.saved"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Damaged -------------------------------------------------------------------------------------------------------

ConsignedDamagedTab::ConsignedDamagedTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const Currency home = services.currencies.home();
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("damagedReports"));
    ui::setUpTable(m_table, {T("consignmentPage.report"), T("consignmentPage.date"), T("consignmentPage.product"),
                             T("consignmentPage.consignor"), T("consignmentPage.quantity"),
                             T("consignmentPage.payout")});
    ui::stretchColumn(m_table, 2);
    m_details = ui::plainLabel(T("consignmentPage.chooseReport"), this);
    m_details->setObjectName(QStringLiteral("damagedDetails"));
    m_details->setWordWrap(true);
    m_amount = new ui::NumberEdit(home.decimals, this);
    m_amount->setObjectName(QStringLiteral("damagedAmount"));
    m_amount->setPlaceholderText(T("consignmentPage.rulePays"));
    m_amount->setMaximumWidth(140);
    QLabel *currency = nullptr;
    QWidget *amountRow = ui::withSuffix(m_amount, &currency, this);
    currency->setText(home.code);
    m_note = new QLineEdit(this);
    m_note->setObjectName(QStringLiteral("damagedNote"));
    auto *payButton = ui::button(T("consignmentPage.payDamaged"), QStringLiteral("payDamaged"), this);
    auto *backButton = ui::button(T("consignmentPage.giveBackDamaged"), QStringLiteral("giveBackDamaged"), this);
    auto *form = new QGridLayout;
    form->addWidget(ui::plainLabel(T("consignmentPage.agreedAmount"), this), 0, 0);
    form->addWidget(amountRow, 0, 1);
    form->addWidget(ui::plainLabel(T("consignmentPage.note"), this), 0, 2);
    form->addWidget(m_note, 0, 3);
    form->setColumnStretch(3, 1);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(backButton);
    buttons->addStretch();
    buttons->addWidget(payButton);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addWidget(ui::titleLabel(T("consignmentPage.damagedTitle"), this));
    layout->addWidget(m_table, 1);
    layout->addWidget(m_details);
    layout->addLayout(form);
    layout->addLayout(buttons);
    layout->addWidget(ui::hintLabel(T("consignmentPage.damagedHint"), this));
    layout->addWidget(m_message);

    connect(m_table, &QTableWidget::itemSelectionChanged, this, &ConsignedDamagedTab::reportChosen);
    connect(payButton, &QPushButton::clicked, this, &ConsignedDamagedTab::payDamaged);
    connect(backButton, &QPushButton::clicked, this, &ConsignedDamagedTab::giveBackDamaged);
    refresh();
}

void ConsignedDamagedTab::refresh()
{
    const Currency home = m_services.currencies.home();
    const qint64 keep = ui::selectedRowId(m_table);
    m_reports.clear();
    QHash<qint64, QString> consignors;
    for (const DamageReport &r : m_services.damage.reports(true)) {
        if (r.quantityLeft <= 0)
            continue;
        const Product p = m_services.products.product(r.productId);
        if (p.consignorId == 0)
            continue;
        m_reports << r;
        consignors.insert(r.id, p.consignorName);
    }
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(m_reports.size());
    for (int i = 0; i < m_reports.size(); ++i) {
        const DamageReport &r = m_reports.at(i);
        ui::setCell(m_table, i, 0, r.number);
        ui::setCell(m_table, i, 1, toStoredDate(r.date));
        ui::setCell(m_table, i, 2, r.productName);
        ui::setCell(m_table, i, 3, consignors.value(r.id));
        ui::setCell(m_table, i, 4, formatQuantity(r.quantityLeft) + QLatin1Char(' ') + r.unitSymbol, true);
        ui::setCell(m_table, i, 5, formatAmount(m_services.consignment.damagedPayout(r.id), home.decimals), true);
        ui::setRowId(m_table, i, r.id);
    }
    ui::selectRowById(m_table, keep);
    m_table->blockSignals(blocked);
    reportChosen();
}

void ConsignedDamagedTab::reportChosen()
{
    const qint64 id = ui::selectedRowId(m_table);
    for (const DamageReport &r : m_reports) {
        if (r.id != id)
            continue;
        QString text = T("consignmentPage.reportDetails")
                           .arg(r.number, r.reasonName, damageStatusName(r.status), r.reportedBy);
        if (!r.note.isEmpty())
            text += QLatin1Char('\n') + r.note;
        m_details->setText(text);
        return;
    }
    m_details->setText(T("consignmentPage.chooseReport"));
}

void ConsignedDamagedTab::payDamaged()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id == 0) {
        m_message->showError(T("consignmentPage.chooseReport"));
        return;
    }
    qint64 amount = -1;
    if (!m_amount->text().trimmed().isEmpty() && !m_amount->value(&amount, false)) {
        m_message->showError(T("consignment.amountInvalid"));
        ui::focusField(this, QStringLiteral("damagedAmount"));
        return;
    }
    try {
        const DamageReport r = m_services.damage.damageReport(id);
        const qint64 pays = amount >= 0 ? amount : m_services.consignment.damagedPayout(id);
        const Currency home = m_services.currencies.home();
        if (!ui::confirm(this, T("consignmentPage.payDamagedConfirm").arg(r.number, formatMoney(pays, home))))
            return;
        m_services.consignment.payForDamaged(id, amount, m_note->text());
        m_amount->clear();
        m_note->clear();
        refresh();
        m_message->showOk(T("consignmentPage.damagedPaid").arg(r.number, formatMoney(pays, home)));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void ConsignedDamagedTab::giveBackDamaged()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id == 0) {
        m_message->showError(T("consignmentPage.chooseReport"));
        return;
    }
    try {
        const DamageReport r = m_services.damage.damageReport(id);
        const Product p = m_services.products.product(r.productId);
        if (!ui::confirm(this, T("consignmentPage.giveBackConfirm")
                                   .arg(formatQuantity(r.quantityLeft), r.unitSymbol, r.productName, p.consignorName)))
            return;
        GiveBackInput in;
        in.consignorId = p.consignorId;
        in.note = m_note->text();
        GiveBackLineInput line;
        line.productId = r.productId;
        line.locationId = m_services.lists.damagedLocation();
        line.quantity = r.quantityLeft;
        line.damageReportId = r.id;
        in.lines << line;
        m_services.consignment.giveBack(in);
        m_note->clear();
        refresh();
        m_message->showOk(T("consignmentPage.damagedGivenBack").arg(r.number, p.consignorName));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Given back ----------------------------------------------------------------------------------------------------

GivenBackTab::GivenBackTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    m_consignor = new QComboBox(this);
    m_consignor->setObjectName(QStringLiteral("consignorFilter"));
    auto *filters = new QHBoxLayout;
    filters->addWidget(ui::plainLabel(T("consignmentPage.consignor"), this));
    filters->addWidget(m_consignor);
    filters->addStretch();
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("givenBack"));
    ui::setUpTable(m_table, {T("consignmentPage.number"), T("consignmentPage.date"), T("consignmentPage.consignor"),
                             T("consignmentPage.goods"), T("consignmentPage.clerk")});
    ui::stretchColumn(m_table, 3);
    ui::setSortReload(m_table, [this]() { refresh(); });
    m_details = ui::plainLabel(QString(), this);
    m_details->setObjectName(QStringLiteral("givenBackDetails"));
    m_details->setWordWrap(true);
    m_reason = new QLineEdit(this);
    m_reason->setObjectName(QStringLiteral("reason"));
    m_reason->setPlaceholderText(T("consignmentPage.reversePlaceholder"));
    auto *reverseButton = ui::button(T("consignmentPage.reverse"), QStringLiteral("reverseGiveBack"), this);
    auto *reverseRow = new QHBoxLayout;
    reverseRow->addWidget(m_reason, 1);
    reverseRow->addWidget(reverseButton);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(filters);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_details);
    layout->addLayout(reverseRow);
    layout->addWidget(ui::hintLabel(T("consignmentPage.givenBackHint"), this));
    layout->addWidget(m_message);

    connect(m_consignor, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &GivenBackTab::refresh);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &GivenBackTab::recordChosen);
    connect(reverseButton, &QPushButton::clicked, this, &GivenBackTab::reverseGiveBack);
    refresh();
}

void GivenBackTab::refresh()
{
    fillConsignorCombo(m_consignor, m_services, true);
    const qint64 keep = ui::selectedRowId(m_table);
    m_list = m_services.consignment.givenBack(
        m_consignor->currentData().toLongLong(),
        ui::listOrder(m_table, {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("consignor"), QString(),
                                QStringLiteral("by")}));
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(m_list.size());
    for (int i = 0; i < m_list.size(); ++i) {
        const GivenBack &g = m_list.at(i);
        QStringList goods;
        for (const GivenBackLine &l : g.lines)
            goods << T("consignmentPage.goodsLine").arg(formatQuantity(l.quantity), l.unitSymbol, l.productName);
        ui::setCell(m_table, i, 0, g.number);
        ui::setCell(m_table, i, 1, toStoredDate(g.date));
        ui::setCell(m_table, i, 2, g.reversed ? T("consignmentPage.reversedName").arg(g.consignorName)
                                              : g.consignorName);
        ui::setCell(m_table, i, 3, goods.join(QStringLiteral(", ")));
        ui::setCell(m_table, i, 4, g.clerk);
        ui::setRowId(m_table, i, g.id);
        if (g.reversed)
            ui::greyRow(m_table, i);
    }
    ui::setCutShort(m_table, m_list.size() >= 500);
    ui::selectRowById(m_table, keep);
    m_table->blockSignals(blocked);
    recordChosen();
}

void GivenBackTab::recordChosen()
{
    const qint64 id = ui::selectedRowId(m_table);
    for (const GivenBack &g : m_list) {
        if (g.id != id)
            continue;
        QStringList lines;
        for (const GivenBackLine &l : g.lines)
            lines << T("consignmentPage.givenBackLine").arg(formatQuantity(l.quantity), l.unitSymbol, l.productName,
                                                            l.locationName);
        if (!g.note.isEmpty())
            lines << g.note;
        if (g.reversed)
            lines << T("consignmentPage.reversedBecause").arg(g.reverseReason);
        m_details->setText(lines.join(QLatin1Char('\n')));
        return;
    }
    m_details->clear();
}

void GivenBackTab::reverseGiveBack()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id == 0) {
        m_message->showError(T("consignmentPage.chooseGivenBack"));
        return;
    }
    for (const GivenBack &g : m_list) {
        if (g.id != id)
            continue;
        try {
            if (!m_reason->text().trimmed().isEmpty()
                && !ui::confirm(this, T("consignmentPage.reverseGivenBackConfirm").arg(g.number, g.consignorName)))
                return;
            m_services.consignment.reverseGiveBack(id, m_reason->text());
            m_reason->clear();
            refresh();
            m_message->showOk(T("consignmentPage.givenBackReversed").arg(g.number));
            emit changed();
        } catch (const Error &e) {
            m_message->showError(e, this);
        }
        return;
    }
}

// --- Payouts -------------------------------------------------------------------------------------------------------

ConsignorPayoutsTab::ConsignorPayoutsTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const QDate today = services.clock.today();
    auto *owedBox = new QGroupBox(T("consignmentPage.owedTitle"), this);
    m_owed = new QTableWidget(owedBox);
    m_owed->setObjectName(QStringLiteral("owed"));
    ui::setUpTable(m_owed, {T("consignmentPage.consignor"), T("consignmentPage.owed"), T("consignmentPage.since")});
    ui::stretchColumn(m_owed, 0);
    auto *owedLayout = new QVBoxLayout(owedBox);
    owedLayout->addWidget(m_owed);

    auto *payBox = new QGroupBox(this);
    m_itemsTitle = ui::titleLabel(T("consignmentPage.chooseConsignor"), payBox);
    m_itemsTable = new QTableWidget(payBox);
    m_itemsTable->setObjectName(QStringLiteral("items"));
    ui::setUpTable(m_itemsTable, {T("consignmentPage.date"), T("consignmentPage.document"),
                                  T("consignmentPage.product"), T("consignmentPage.quantity"),
                                  T("consignmentPage.amount")});
    ui::keepOrder(m_itemsTable);
    ui::stretchColumn(m_itemsTable, 2);
    m_date = ui::dateEdit(QStringLiteral("date"), today, payBox);
    m_date->setMaximumDate(today);
    // Paid from any account, in any currency (FR-N3, FR-C10).
    m_account = new AccountChooser(services, payBox);
    m_reference = new QLineEdit(payBox);
    m_reference->setObjectName(QStringLiteral("reference"));
    m_note = new QLineEdit(payBox);
    m_note->setObjectName(QStringLiteral("note"));
    m_preview = ui::plainLabel(QString(), payBox);
    m_preview->setObjectName(QStringLiteral("payoutPreview"));
    auto *payButton = ui::button(T("consignmentPage.pay"), QStringLiteral("savePayout"), payBox);
    auto *form = new QGridLayout;
    form->addWidget(ui::plainLabel(T("consignmentPage.date"), payBox), 0, 0);
    form->addWidget(m_date, 0, 1);
    form->addWidget(ui::plainLabel(T("consignmentPage.account"), payBox), 0, 2);
    form->addWidget(m_account->combo(), 0, 3);
    form->addWidget(m_account->amountLabel(), 0, 4);
    form->addWidget(m_account->amountRow(), 0, 5);
    form->addWidget(ui::plainLabel(T("consignmentPage.reference"), payBox), 1, 0);
    form->addWidget(m_reference, 1, 1);
    form->addWidget(ui::plainLabel(T("consignmentPage.note"), payBox), 1, 2);
    form->addWidget(m_note, 1, 3, 1, 3);
    form->setColumnStretch(3, 1);
    auto *payRow = new QHBoxLayout;
    payRow->addWidget(m_preview, 1);
    payRow->addWidget(payButton);
    auto *payLayout = new QVBoxLayout(payBox);
    payLayout->addWidget(m_itemsTitle);
    payLayout->addWidget(m_itemsTable, 1);
    payLayout->addLayout(form);
    payLayout->addLayout(payRow);

    auto *historyBox = new QGroupBox(T("consignmentPage.payoutsTitle"), this);
    m_payoutsTable = new QTableWidget(historyBox);
    m_payoutsTable->setObjectName(QStringLiteral("payouts"));
    ui::setUpTable(m_payoutsTable, {T("consignmentPage.number"), T("consignmentPage.date"),
                                    T("consignmentPage.consignor"), T("consignmentPage.amount")});
    ui::stretchColumn(m_payoutsTable, 2);
    ui::setSortReload(m_payoutsTable, [this]() { showPayouts(); });
    m_reason = new QLineEdit(historyBox);
    m_reason->setObjectName(QStringLiteral("reason"));
    m_reason->setPlaceholderText(T("consignmentPage.reversePlaceholder"));
    auto *reverseButton = ui::button(T("consignmentPage.reverse"), QStringLiteral("reversePayout"), historyBox);
    auto *reverseRow = new QHBoxLayout;
    reverseRow->addWidget(m_reason, 1);
    reverseRow->addWidget(reverseButton);
    auto *historyLayout = new QVBoxLayout(historyBox);
    historyLayout->addWidget(m_payoutsTable, 1);
    historyLayout->addLayout(reverseRow);

    // What is owed and the payouts made on the left; paying the chosen consignor on the right.
    auto *left = new QVBoxLayout;
    left->addWidget(owedBox, 1);
    left->addWidget(historyBox, 1);
    auto *leftPanel = new QWidget(this);
    leftPanel->setLayout(left);
    left->setContentsMargins(0, 0, 0, 0);
    leftPanel->setFixedWidth(400);
    auto *columns = new QHBoxLayout;
    columns->addWidget(leftPanel);
    columns->addWidget(payBox, 1);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_owed, &QTableWidget::itemSelectionChanged, this, &ConsignorPayoutsTab::consignorChosen);
    connect(m_itemsTable, &QTableWidget::itemChanged, this, &ConsignorPayoutsTab::updatePreview);
    connect(m_account, &AccountChooser::changed, this, &ConsignorPayoutsTab::updatePreview);
    connect(m_date, &QDateEdit::dateChanged, this, &ConsignorPayoutsTab::updatePreview);
    connect(payButton, &QPushButton::clicked, this, &ConsignorPayoutsTab::pay);
    connect(m_payoutsTable, &QTableWidget::itemSelectionChanged, this, &ConsignorPayoutsTab::payoutChosen);
    connect(reverseButton, &QPushButton::clicked, this, &ConsignorPayoutsTab::reversePayout);
    refresh();
}

void ConsignorPayoutsTab::refresh()
{
    const Currency home = m_services.currencies.home();
    m_account->fill(false, m_services.money.cashDrawer(home.code));
    m_date->setMaximumDate(m_services.clock.today());
    const qint64 keep = ui::selectedRowId(m_owed);
    const QList<ConsignorOwed> owed = m_services.consignment.owedToAll();
    const bool blocked = m_owed->blockSignals(true);
    m_owed->setRowCount(owed.size());
    for (int i = 0; i < owed.size(); ++i) {
        const ConsignorOwed &o = owed.at(i);
        ui::setCell(m_owed, i, 0, o.consignorName);
        ui::setCell(m_owed, i, 1, formatAmount(o.owed, home.decimals), true);
        ui::setCell(m_owed, i, 2, dateText(o.since));
        ui::setRowId(m_owed, i, o.consignorId);
    }
    if (!ui::selectRowById(m_owed, keep) && !owed.isEmpty())
        m_owed->selectRow(0);
    m_owed->blockSignals(blocked);
    consignorChosen();
    showPayouts();
}

void ConsignorPayoutsTab::consignorChosen()
{
    const Currency home = m_services.currencies.home();
    const qint64 consignor = ui::selectedRowId(m_owed);
    m_items = consignor != 0 ? m_services.consignment.unpaid(consignor) : QList<ConsignorItem>();
    m_itemsTitle->setText(consignor == 0 ? T("consignmentPage.nothingOwed")
                                         : T("consignmentPage.itemsOf")
                                               .arg(m_services.suppliers.supplier(consignor).name));
    const bool blocked = m_itemsTable->blockSignals(true);
    m_itemsTable->setRowCount(m_items.size());
    for (int i = 0; i < m_items.size(); ++i) {
        const ConsignorItem &it = m_items.at(i);
        ui::setCell(m_itemsTable, i, 0, toStoredDate(it.date));
        ui::setCell(m_itemsTable, i, 1, it.document);
        ui::setCell(m_itemsTable, i, 2, it.productName);
        ui::setCell(m_itemsTable, i, 3, it.quantity != 0 ? formatQuantity(it.quantity) + QLatin1Char(' ') + it.unitSymbol
                                                         : QString(),
                    true);
        ui::setCell(m_itemsTable, i, 4, formatAmount(it.amount, home.decimals), true);
        QTableWidgetItem *first = m_itemsTable->item(i, 0);
        if (it.takenOff()) {
            // What came back is always taken off: it can't be left out.
            first->setFlags(first->flags() & ~Qt::ItemIsUserCheckable);
            first->setToolTip(T("consignmentPage.takenOffTip"));
            ui::greyRow(m_itemsTable, i);
        } else {
            first->setFlags(first->flags() | Qt::ItemIsUserCheckable);
            first->setCheckState(Qt::Checked);
        }
    }
    m_itemsTable->blockSignals(blocked);
    updatePreview();
}

QStringList ConsignorPayoutsTab::pickedItems() const
{
    QStringList items;
    for (int i = 0; i < m_items.size() && i < m_itemsTable->rowCount(); ++i) {
        if (!m_items.at(i).takenOff() && m_itemsTable->item(i, 0)->checkState() == Qt::Checked)
            items << m_items.at(i).item;
    }
    return items;
}

void ConsignorPayoutsTab::updatePreview()
{
    const qint64 consignor = ui::selectedRowId(m_owed);
    const QStringList items = pickedItems();
    if (consignor == 0 || items.isEmpty()) {
        m_preview->setText(consignor == 0 ? QString() : T("consignmentPage.pickItems"));
        return;
    }
    const Currency home = m_services.currencies.home();
    const qint64 amount = m_services.consignment.payoutAmount(consignor, items);
    QString text = T("consignmentPage.payoutPreview").arg(items.size()).arg(formatMoney(amount, home));
    const QString from = m_account->preview(amount, m_date->date());
    if (!from.isEmpty())
        text += QLatin1Char(' ') + from;
    m_preview->setText(text);
}

void ConsignorPayoutsTab::pay()
{
    const qint64 consignor = ui::selectedRowId(m_owed);
    if (consignor == 0) {
        m_message->showError(T("consignmentPage.chooseConsignor"));
        return;
    }
    PayoutInput in;
    in.consignorId = consignor;
    in.date = m_date->date();
    in.accountId = m_account->accountId();
    if (!m_account->typedAmount(&in.accountAmount)) {
        m_message->showError(T("accountChooser.amountInvalid"));
        ui::focusField(this, QStringLiteral("accountAmount"));
        return;
    }
    in.items = pickedItems();
    in.reference = m_reference->text();
    in.note = m_note->text();
    if (in.items.isEmpty()) {
        m_message->showError(T("consignmentPage.pickItems"));
        return;
    }
    try {
        const Currency home = m_services.currencies.home();
        const qint64 amount = m_services.consignment.payoutAmount(consignor, in.items);
        const QString name = m_services.suppliers.supplier(consignor).name;
        if (!ui::confirm(this, T("consignmentPage.payConfirm").arg(formatMoney(amount, home), name,
                                                                   m_account->combo()->currentText())))
            return;
        const qint64 id = m_services.consignment.pay(in);
        const ConsignorPayout p = m_services.consignment.payout(id);
        m_reference->clear();
        m_note->clear();
        m_account->clearAmount();
        refresh();
        m_message->showOk(T("consignmentPage.paid").arg(p.number, formatMoney(p.amount, home), name));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void ConsignorPayoutsTab::showPayouts()
{
    const Currency home = m_services.currencies.home();
    const qint64 keep = ui::selectedRowId(m_payoutsTable);
    m_payouts = m_services.consignment.payouts(
        0, ui::listOrder(m_payoutsTable, {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("consignor"),
                                          QStringLiteral("amount")}));
    const bool blocked = m_payoutsTable->blockSignals(true);
    m_payoutsTable->setRowCount(m_payouts.size());
    for (int i = 0; i < m_payouts.size(); ++i) {
        const ConsignorPayout &p = m_payouts.at(i);
        ui::setCell(m_payoutsTable, i, 0, p.number);
        ui::setCell(m_payoutsTable, i, 1, toStoredDate(p.date));
        ui::setCell(m_payoutsTable, i, 2, p.reversed ? T("consignmentPage.reversedName").arg(p.consignorName)
                                                     : p.consignorName);
        ui::setCell(m_payoutsTable, i, 3, formatAmount(p.amount, home.decimals), true);
        ui::setRowId(m_payoutsTable, i, p.id);
        // The account, reference and why it was reversed show when the pointer rests on the row.
        QStringList tip;
        if (!p.accountCurrency.isEmpty() && p.accountCurrency != home.code)
            tip << T("consignmentPage.paidFromIn")
                       .arg(p.accountName,
                            formatMoneyCode(p.accountAmount, m_services.currencies.currency(p.accountCurrency)));
        else
            tip << T("consignmentPage.paidFrom").arg(p.accountName);
        if (!p.reference.isEmpty())
            tip << p.reference;
        if (p.reversed)
            tip << T("consignmentPage.reversedBecause").arg(p.reverseReason);
        for (int c = 0; c < m_payoutsTable->columnCount(); ++c)
            m_payoutsTable->item(i, c)->setToolTip(tip.join(QLatin1Char('\n')));
        if (p.reversed)
            ui::greyRow(m_payoutsTable, i);
    }
    ui::setCutShort(m_payoutsTable, m_payouts.size() >= 500);
    ui::selectRowById(m_payoutsTable, keep);
    m_payoutsTable->blockSignals(blocked);
}

void ConsignorPayoutsTab::payoutChosen()
{
    m_message->clearMessage();
}

void ConsignorPayoutsTab::reversePayout()
{
    const qint64 id = ui::selectedRowId(m_payoutsTable);
    if (id == 0) {
        m_message->showError(T("consignmentPage.choosePayout"));
        return;
    }
    try {
        const ConsignorPayout p = m_services.consignment.payout(id);
        const Currency home = m_services.currencies.home();
        if (!m_reason->text().trimmed().isEmpty()
            && !ui::confirm(this, T("consignmentPage.reversePayoutConfirm")
                                      .arg(p.number, formatMoney(p.amount, home), p.consignorName)))
            return;
        m_services.consignment.reversePayout(id, m_reason->text());
        m_reason->clear();
        refresh();
        m_message->showOk(T("consignmentPage.payoutReversed").arg(p.number));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Statement -----------------------------------------------------------------------------------------------------

ConsignorStatementTab::ConsignorStatementTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const QDate today = services.clock.today();
    m_consignor = new QComboBox(this);
    m_consignor->setObjectName(QStringLiteral("consignor"));
    m_from = ui::dateEdit(QStringLiteral("from"), QDate(today.year(), today.month(), 1).addMonths(-2), this);
    m_to = ui::dateEdit(QStringLiteral("to"), today, this);
    auto *show = ui::button(T("consignmentPage.show"), QStringLiteral("showStatement"), this);
    auto *csvButton = ui::button(T("csv.save"), QStringLiteral("saveCsv"), this);
    auto *filters = new QHBoxLayout;
    filters->addWidget(ui::plainLabel(T("consignmentPage.consignor"), this));
    filters->addWidget(m_consignor);
    filters->addWidget(ui::plainLabel(T("movements.from"), this));
    filters->addWidget(m_from);
    filters->addWidget(ui::plainLabel(T("movements.to"), this));
    filters->addWidget(m_to);
    filters->addWidget(show);
    filters->addStretch();
    filters->addWidget(csvButton);
    m_message = new ui::MessageLine(this);
    ui::addPrintButtons(filters, this, QStringLiteral("Statement"), services, m_message, [this]() {
        ReportOptions o;
        o.supplierId = m_consignor->currentData().toLongLong();
        o.period.from = m_from->date();
        o.period.to = m_to->date();
        return m_services.reports.build(ReportId::ConsignorStatement, o);
    });
    m_opening = ui::plainLabel(QString(), this);
    m_opening->setObjectName(QStringLiteral("opening"));
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("statement"));
    ui::setUpTable(m_table, {T("consignmentPage.date"), T("consignmentPage.document"), T("consignmentPage.what"),
                             T("consignmentPage.product"), T("consignmentPage.quantity"), T("consignmentPage.amount"),
                             T("consignmentPage.balance")});
    ui::keepOrder(m_table);
    ui::stretchColumn(m_table, 3);
    m_closing = ui::plainLabel(QString(), this);
    m_closing->setObjectName(QStringLiteral("closing"));
    m_goods = new QTableWidget(this);
    m_goods->setObjectName(QStringLiteral("statementGoods"));
    ui::setUpTable(m_goods, {T("consignmentPage.product"), T("consignmentPage.receivedColumn"), T("consignmentPage.sold"),
                             T("consignmentPage.givenBackColumn"), T("consignmentPage.writtenOff"),
                             T("consignmentPage.inStock")});
    ui::stretchColumn(m_goods, 0);
    m_goods->setMaximumHeight(130);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(filters);
    layout->addWidget(m_opening);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_closing);
    layout->addWidget(ui::titleLabel(T("consignmentPage.goodsTitle"), this));
    layout->addWidget(m_goods);
    layout->addWidget(m_message);

    connect(show, &QPushButton::clicked, this, &ConsignorStatementTab::showStatement);
    connect(m_consignor, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &ConsignorStatementTab::showStatement);
    connect(csvButton, &QPushButton::clicked, this, &ConsignorStatementTab::saveCsv);
}

void ConsignorStatementTab::refresh()
{
    fillConsignorCombo(m_consignor, m_services, false);
    showStatement();
}

void ConsignorStatementTab::showStatement()
{
    const qint64 consignor = m_consignor->currentData().toLongLong();
    if (consignor == 0) {
        m_statement = ConsignorStatement();
        m_table->setRowCount(0);
        m_goods->setRowCount(0);
        m_opening->setText(T("consignmentPage.noConsignors"));
        m_closing->clear();
        return;
    }
    if (m_from->date() > m_to->date()) {
        m_message->showError(T("supplierPage.datesBackwards"));
        ui::focusField(this, QStringLiteral("from"));
        return;
    }
    try {
        m_statement = m_services.consignment.statement(consignor, m_from->date(), m_to->date());
    } catch (const Error &e) {
        m_message->showError(e.message());
        return;
    }
    const Currency home = m_services.currencies.home();
    m_opening->setText(T("consignmentPage.openingOwed").arg(toStoredDate(m_from->date()),
                                                            formatMoney(m_statement.opening, home)));
    m_closing->setText(T("consignmentPage.closingOwed").arg(toStoredDate(m_to->date()),
                                                            formatMoney(m_statement.closing, home),
                                                            formatMoney(m_statement.paid, home)));
    m_table->setRowCount(m_statement.rows.size());
    for (int i = 0; i < m_statement.rows.size(); ++i) {
        const ConsignorStatementRow &r = m_statement.rows.at(i);
        ui::setCell(m_table, i, 0, toStoredDate(r.date));
        ui::setCell(m_table, i, 1, r.document);
        ui::setCell(m_table, i, 2, r.what);
        ui::setCell(m_table, i, 3, r.productName);
        ui::setCell(m_table, i, 4, r.quantity != 0 ? formatQuantity(r.quantity) + QLatin1Char(' ') + r.unitSymbol
                                                   : QString(),
                    true);
        ui::setCell(m_table, i, 5, formatAmount(r.amount, home.decimals), true);
        ui::setCell(m_table, i, 6, formatAmount(r.balance, home.decimals), true);
    }
    m_goods->setRowCount(m_statement.goods.size());
    for (int i = 0; i < m_statement.goods.size(); ++i) {
        const ConsignorGoodsLine &g = m_statement.goods.at(i);
        ui::setCell(m_goods, i, 0, g.productName);
        ui::setCell(m_goods, i, 1, formatQuantity(g.received), true);
        ui::setCell(m_goods, i, 2, formatQuantity(g.sold), true);
        ui::setCell(m_goods, i, 3, formatQuantity(g.givenBack), true);
        ui::setCell(m_goods, i, 4, formatQuantity(g.writtenOff), true);
        ui::setCell(m_goods, i, 5, formatQuantity(g.inStock) + QLatin1Char(' ') + g.unitSymbol, true);
    }
    m_message->clearMessage();
}

void ConsignorStatementTab::saveCsv()
{
    const qint64 consignor = m_consignor->currentData().toLongLong();
    if (consignor == 0)
        return;
    showStatement();
    const Currency home = m_services.currencies.home();
    const QString name = m_consignor->currentText();
    const QString path = askCsvPath(this, QStringLiteral("consignor-%1.csv").arg(toStoredDate(m_to->date())));
    if (path.isEmpty())
        return;
    QList<QStringList> rows;
    rows << QStringList{T("consignmentPage.date"), T("consignmentPage.document"), T("consignmentPage.what"),
                        T("consignmentPage.product"), T("consignmentPage.quantity"), T("consignmentPage.amount"),
                        T("consignmentPage.balance")};
    rows << QStringList{toStoredDate(m_from->date()), QString(), T("consignmentPage.openingRow").arg(name), QString(),
                        QString(), QString(), formatAmount(m_statement.opening, home.decimals)};
    for (const ConsignorStatementRow &r : m_statement.rows)
        rows << QStringList{toStoredDate(r.date), r.document, r.what, r.productName,
                            r.quantity != 0 ? formatQuantity(r.quantity) : QString(),
                            formatAmount(r.amount, home.decimals), formatAmount(r.balance, home.decimals)};
    rows << QStringList{toStoredDate(m_to->date()), QString(), T("consignmentPage.closingRow"), QString(), QString(),
                        QString(), formatAmount(m_statement.closing, home.decimals)};
    rows << QStringList();
    rows << QStringList{T("consignmentPage.product"), T("consignmentPage.receivedColumn"), T("consignmentPage.sold"),
                        T("consignmentPage.givenBackColumn"), T("consignmentPage.writtenOff"),
                        T("consignmentPage.inStock")};
    for (const ConsignorGoodsLine &g : m_statement.goods)
        rows << QStringList{g.productName, formatQuantity(g.received), formatQuantity(g.sold),
                            formatQuantity(g.givenBack), formatQuantity(g.writtenOff), formatQuantity(g.inStock)};
    try {
        csv::writeFile(path, rows);
        m_message->showOk(T("csv.saved").arg(QDir::toNativeSeparators(path)));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

// --- The page ------------------------------------------------------------------------------------------------------

ConsignmentPage::ConsignmentPage(Services &services, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("consignmentPage"));
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("consignmentTabs"));
    auto *receive = new ConsignmentReceiveTab(services, m_tabs);
    auto *goods = new ConsignedGoodsTab(services, m_tabs);
    auto *damaged = new ConsignedDamagedTab(services, m_tabs);
    auto *givenBack = new GivenBackTab(services, m_tabs);
    auto *payouts = new ConsignorPayoutsTab(services, m_tabs);
    auto *statement = new ConsignorStatementTab(services, m_tabs);
    m_tabs->addTab(receive, T("consignmentPage.receiveTab"));
    m_tabs->addTab(goods, T("consignmentPage.goodsTab"));
    m_tabs->addTab(damaged, T("consignmentPage.damagedTab"));
    m_tabs->addTab(givenBack, T("consignmentPage.givenBackTab"));
    m_tabs->addTab(payouts, T("consignmentPage.payoutsTab"));
    m_tabs->addTab(statement, T("consignmentPage.statementTab"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 12, 22, 10);
    layout->addWidget(ui::headingLabel(T("pages.consignment"), this));
    layout->addWidget(m_tabs, 1);
    connect(m_tabs, &QTabWidget::currentChanged, this, &ConsignmentPage::refresh);
}

void ConsignmentPage::refresh()
{
    if (QWidget *tab = m_tabs->currentWidget())
        QMetaObject::invokeMethod(tab, "refresh");
}

} // namespace sm

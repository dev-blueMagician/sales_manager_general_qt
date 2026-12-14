#include "eshopspage.h"

#include "csv.h"
#include "error.h"
#include "goodslines.h"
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
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

QString dateText(const QDate &date)
{
    return date.isValid() ? toStoredDate(date) : QString();
}

const int kRuleForProduct = 0;
const int kRuleForCategory = 1;

} // namespace

void fillEshopCombo(QComboBox *combo, Services &services, bool activeOnly)
{
    ui::limitComboWidth(combo);
    const qint64 keep = combo->currentData().toLongLong();
    const bool blocked = combo->blockSignals(true);
    combo->clear();
    for (const Eshop &e : services.eshops.eshops(activeOnly))
        combo->addItem(e.active ? e.name : T("eshopsPage.inactiveName").arg(e.name), e.id);
    combo->setCurrentIndex(qMax(0, ui::indexOfData(combo, keep)));
    combo->blockSignals(blocked);
}

// --- E-shops -------------------------------------------------------------------------------------------------------

EshopsTab::EshopsTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const Currency home = services.currencies.home();
    auto *listBox = new QGroupBox(T("eshopsPage.listTitle"), this);
    m_table = new QTableWidget(listBox);
    m_table->setObjectName(QStringLiteral("eshops"));
    ui::setUpTable(m_table, {T("eshopsPage.name"), T("eshopsPage.commission"), T("eshopsPage.orderFee"),
                             T("eshopsPage.owed"), T("eshopsPage.status")});
    ui::stretchColumn(m_table, 0);
    auto *newButton = ui::button(T("eshopsPage.new"), QStringLiteral("newEshop"), listBox);
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addWidget(m_table, 1);
    listLayout->addWidget(newButton, 0, Qt::AlignLeft);

    auto *formBox = new QGroupBox(this);
    m_formTitle = ui::titleLabel(QString(), formBox);
    m_name = new QLineEdit(formBox);
    m_name->setObjectName(QStringLiteral("name"));
    m_contact = new QLineEdit(formBox);
    m_contact->setObjectName(QStringLiteral("contact"));
    m_phone = new QLineEdit(formBox);
    m_phone->setObjectName(QStringLiteral("phone"));
    m_website = new QLineEdit(formBox);
    m_website->setObjectName(QStringLiteral("website"));
    m_commission = new CommissionEdit(home, QStringLiteral("commissionKind"), QStringLiteral("commission"), formBox);
    m_orderFee = new ui::NumberEdit(home.decimals, formBox);
    m_orderFee->setObjectName(QStringLiteral("orderFee"));
    m_orderFee->setMaximumWidth(110);
    QLabel *feeCurrency = nullptr;
    QWidget *feeRow = ui::withSuffix(m_orderFee, &feeCurrency, formBox);
    feeCurrency->setText(home.code);
    m_onDeliveryFee = new QCheckBox(T("eshopsPage.onDeliveryFee"), formBox);
    m_onDeliveryFee->setObjectName(QStringLiteral("onDeliveryFee"));
    m_returnKeep = new ui::NumberEdit(2, formBox);
    m_returnKeep->setObjectName(QStringLiteral("returnKeep"));
    m_returnKeep->setMaximumWidth(80);
    QLabel *percent = nullptr;
    QWidget *keepRow = ui::withSuffix(m_returnKeep, &percent, formBox);
    percent->setText(T("settings.percentSuffix"));
    m_notes = new QLineEdit(formBox);
    m_notes->setObjectName(QStringLiteral("notes"));
    auto *form = new QFormLayout;
    form->addRow(T("eshopsPage.name"), m_name);
    form->addRow(T("eshopsPage.contact"), m_contact);
    form->addRow(T("eshopsPage.phone"), m_phone);
    form->addRow(T("eshopsPage.website"), m_website);
    form->addRow(T("eshopsPage.usualCommission"), m_commission);
    form->addRow(QString(), m_onDeliveryFee);
    form->addRow(T("eshopsPage.orderFee"), feeRow);
    form->addRow(T("eshopsPage.returnKeep"), keepRow);
    form->addRow(T("eshopsPage.notes"), m_notes);
    auto *saveButton = ui::button(T("common.save"), QStringLiteral("save"), formBox);
    m_toggle = ui::button(T("common.deactivate"), QStringLiteral("toggleActive"), formBox);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_toggle);
    buttons->addStretch();
    buttons->addWidget(saveButton);
    auto *formLayout = new QVBoxLayout(formBox);
    formLayout->addWidget(m_formTitle);
    formLayout->addLayout(form);
    formLayout->addWidget(ui::hintLabel(T("eshopsPage.hint"), formBox));
    formLayout->addStretch();
    formLayout->addLayout(buttons);
    formBox->setFixedWidth(430);

    m_message = new ui::MessageLine(this);
    auto *columns = new QHBoxLayout;
    columns->addWidget(listBox, 1);
    columns->addWidget(formBox);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_table, &QTableWidget::itemSelectionChanged, this, &EshopsTab::eshopChosen);
    connect(newButton, &QPushButton::clicked, this, &EshopsTab::newEshop);
    connect(saveButton, &QPushButton::clicked, this, &EshopsTab::save);
    connect(m_toggle, &QPushButton::clicked, this, &EshopsTab::toggleActive);
    refresh();
    newEshop();
}

void EshopsTab::refresh()
{
    const Currency home = m_services.currencies.home();
    const QList<Eshop> list = m_services.eshops.eshops();
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const Eshop &e = list.at(i);
        ui::setCell(m_table, i, 0, e.name);
        ui::setCell(m_table, i, 1, commissionText(e.commission, home));
        ui::setCell(m_table, i, 2, e.orderFee > 0 ? formatAmount(e.orderFee, home.decimals) : QString(), true);
        ui::setCell(m_table, i, 3, formatAmount(e.owed, home.decimals), true);
        ui::setCell(m_table, i, 4, e.active ? T("common.active") : T("common.inactive"));
        ui::setRowId(m_table, i, e.id);
        if (!e.active)
            ui::greyRow(m_table, i);
    }
    if (m_id != 0)
        ui::selectRowById(m_table, m_id);
    m_table->blockSignals(blocked);
}

void EshopsTab::newEshop()
{
    m_id = 0;
    m_table->clearSelection();
    m_formTitle->setText(T("eshopsPage.newTitle"));
    for (QLineEdit *e : {m_name, m_contact, m_phone, m_website, m_notes})
        e->clear();
    m_commission->clear();
    m_orderFee->setValue(0);
    m_onDeliveryFee->setChecked(false);
    m_returnKeep->setValue(0);
    m_toggle->hide();
    m_name->setFocus();
}

void EshopsTab::eshopChosen()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id == 0)
        return;
    try {
        const Eshop e = m_services.eshops.eshop(id);
        m_id = e.id;
        m_formTitle->setText(e.name);
        m_name->setText(e.name);
        m_contact->setText(e.contact);
        m_phone->setText(e.phone);
        m_website->setText(e.website);
        m_commission->setCommission(e.commission);
        m_orderFee->setValue(e.orderFee);
        m_onDeliveryFee->setChecked(e.onDeliveryFee);
        m_returnKeep->setValue(e.returnKeep);
        m_notes->setText(e.notes);
        m_toggle->setText(e.active ? T("common.deactivate") : T("common.activate"));
        m_toggle->show();
        for (QWidget *w : findChildren<QWidget *>())
            ui::markField(w, false);
        m_message->clearMessage();
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void EshopsTab::save()
{
    Eshop e;
    e.id = m_id;
    if (m_id != 0)
        e.active = m_services.eshops.eshop(m_id).active;
    e.name = m_name->text();
    e.contact = m_contact->text();
    e.phone = m_phone->text();
    e.website = m_website->text();
    e.notes = m_notes->text();
    e.onDeliveryFee = m_onDeliveryFee->isChecked();
    if (!m_commission->commission(&e.commission)) {
        m_message->showError(T("eshops.commissionInvalid"));
        ui::focusField(this, QStringLiteral("commission"));
        return;
    }
    if (!m_orderFee->value(&e.orderFee)) {
        m_message->showError(T("eshops.feeInvalid"));
        ui::focusField(this, QStringLiteral("orderFee"));
        return;
    }
    if (!m_returnKeep->value(&e.returnKeep)) {
        m_message->showError(T("eshops.keepInvalid"));
        ui::focusField(this, QStringLiteral("returnKeep"));
        return;
    }
    try {
        const bool added = m_id == 0;
        m_id = m_services.eshops.save(e);
        refresh();
        eshopChosen();
        m_message->showOk(added ? T("eshopsPage.added").arg(e.name.trimmed()) : T("common.saved"));
        emit changed();
    } catch (const Error &error) {
        m_message->showError(error, this);
    }
}

void EshopsTab::toggleActive()
{
    if (m_id == 0)
        return;
    try {
        const bool active = m_services.eshops.eshop(m_id).active;
        m_services.eshops.setActive(m_id, !active);
        refresh();
        eshopChosen();
        m_message->showOk(active ? T("eshopsPage.deactivated") : T("eshopsPage.activated"));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

// --- Rules and listings ----------------------------------------------------------------------------------------------

EshopRulesTab::EshopRulesTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const Currency home = services.currencies.home();
    m_eshop = new QComboBox(this);
    m_eshop->setObjectName(QStringLiteral("eshop"));
    m_usual = ui::plainLabel(QString(), this);
    m_usual->setObjectName(QStringLiteral("usualCommission"));
    auto *top = new QHBoxLayout;
    top->addWidget(ui::plainLabel(T("eshopsPage.eshop"), this));
    top->addWidget(m_eshop);
    top->addWidget(m_usual, 1);

    auto *rulesBox = new QGroupBox(T("eshopsPage.rulesTitle"), this);
    m_rulesTable = new QTableWidget(rulesBox);
    m_rulesTable->setObjectName(QStringLiteral("rules"));
    ui::setUpTable(m_rulesTable, {T("eshopsPage.ruleFor"), T("eshopsPage.commission")});
    ui::stretchColumn(m_rulesTable, 0);
    m_ruleFor = new QComboBox(rulesBox);
    m_ruleFor->setObjectName(QStringLiteral("ruleFor"));
    m_ruleFor->setProperty("plainList", true);
    m_ruleFor->addItem(T("eshopsPage.forProduct"), kRuleForProduct);
    m_ruleFor->addItem(T("eshopsPage.forCategory"), kRuleForCategory);
    m_ruleProduct = new ui::ProductPicker(services, rulesBox);
    m_ruleProduct->setObjectName(QStringLiteral("ruleProduct"));
    m_ruleCategory = new QComboBox(rulesBox);
    m_ruleCategory->setObjectName(QStringLiteral("ruleCategory"));
    ui::limitComboWidth(m_ruleCategory, 20);
    m_ruleCommission = new CommissionEdit(home, QStringLiteral("ruleKind"), QStringLiteral("ruleAmount"), rulesBox);
    auto *saveRuleButton = ui::button(T("eshopsPage.saveRule"), QStringLiteral("saveRule"), rulesBox);
    auto *removeRuleButton = ui::button(T("eshopsPage.removeRule"), QStringLiteral("removeRule"), rulesBox);
    auto *forRow = new QHBoxLayout;
    forRow->addWidget(m_ruleFor);
    forRow->addWidget(m_ruleProduct, 1);
    forRow->addWidget(m_ruleCategory, 1);
    auto *ruleButtons = new QHBoxLayout;
    ruleButtons->addWidget(removeRuleButton);
    ruleButtons->addStretch();
    ruleButtons->addWidget(saveRuleButton);
    auto *rulesLayout = new QVBoxLayout(rulesBox);
    rulesLayout->addWidget(m_rulesTable, 1);
    rulesLayout->addLayout(forRow);
    rulesLayout->addWidget(m_ruleCommission);
    rulesLayout->addLayout(ruleButtons);
    rulesLayout->addWidget(ui::hintLabel(T("eshopsPage.rulesHint"), rulesBox));

    auto *listingsBox = new QGroupBox(T("eshopsPage.listingsTitle"), this);
    m_listingsTable = new QTableWidget(listingsBox);
    m_listingsTable->setObjectName(QStringLiteral("listings"));
    ui::setUpTable(m_listingsTable, {T("eshopsPage.product"), T("eshopsPage.storePrice"), T("eshopsPage.eshopPrice"),
                                     T("eshopsPage.since"), T("eshopsPage.onHand")});
    ui::stretchColumn(m_listingsTable, 0);
    m_listingProduct = new ui::ProductPicker(services, listingsBox);
    m_listingProduct->setObjectName(QStringLiteral("listingProduct"));
    m_listingPrice = new ui::NumberEdit(home.decimals, listingsBox);
    m_listingPrice->setObjectName(QStringLiteral("listingPrice"));
    m_listingPrice->setPlaceholderText(T("eshops.storePrice"));
    m_listingPrice->setMaximumWidth(120);
    auto *saveListingButton = ui::button(T("eshopsPage.saveListing"), QStringLiteral("saveListing"), listingsBox);
    auto *unlistButton = ui::button(T("eshopsPage.unlist"), QStringLiteral("unlist"), listingsBox);
    auto *listingRow = new QHBoxLayout;
    listingRow->addWidget(m_listingProduct, 1);
    listingRow->addWidget(m_listingPrice);
    auto *listingButtons = new QHBoxLayout;
    listingButtons->addWidget(unlistButton);
    listingButtons->addStretch();
    listingButtons->addWidget(saveListingButton);
    auto *listingsLayout = new QVBoxLayout(listingsBox);
    listingsLayout->addWidget(m_listingsTable, 1);
    listingsLayout->addLayout(listingRow);
    listingsLayout->addLayout(listingButtons);
    listingsLayout->addWidget(ui::hintLabel(T("eshopsPage.listingsHint"), listingsBox));

    auto *columns = new QHBoxLayout;
    columns->addWidget(rulesBox, 1);
    columns->addWidget(listingsBox, 1);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(top);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_eshop, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &EshopRulesTab::eshopChanged);
    connect(m_ruleFor, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &EshopRulesTab::ruleForChanged);
    connect(saveRuleButton, &QPushButton::clicked, this, &EshopRulesTab::saveRule);
    connect(removeRuleButton, &QPushButton::clicked, this, &EshopRulesTab::removeRule);
    connect(m_rulesTable, &QTableWidget::itemSelectionChanged, this, &EshopRulesTab::ruleChosen);
    connect(m_listingsTable, &QTableWidget::itemSelectionChanged, this, &EshopRulesTab::listingChosen);
    connect(saveListingButton, &QPushButton::clicked, this, &EshopRulesTab::saveListing);
    connect(m_listingPrice, &QLineEdit::returnPressed, this, &EshopRulesTab::saveListing);
    connect(unlistButton, &QPushButton::clicked, this, &EshopRulesTab::unlist);
    ruleForChanged();
    refresh();
}

void EshopRulesTab::refresh()
{
    fillEshopCombo(m_eshop, m_services, false);
    const qint64 keep = m_ruleCategory->currentData().toLongLong();
    m_ruleCategory->clear();
    for (const Category &c : m_services.lists.categories(true))
        m_ruleCategory->addItem(c.path, c.id);
    m_ruleCategory->setCurrentIndex(qMax(0, ui::indexOfData(m_ruleCategory, keep)));
    eshopChanged();
}

void EshopRulesTab::eshopChanged()
{
    const qint64 id = m_eshop->currentData().toLongLong();
    if (id == 0) {
        m_usual->setText(T("eshopsPage.noEshops"));
    } else {
        const Eshop e = m_services.eshops.eshop(id);
        m_usual->setText(T("eshopsPage.usualIs").arg(commissionText(e.commission, m_services.currencies.home())));
    }
    showRules();
    showListings();
}

void EshopRulesTab::ruleForChanged()
{
    const bool product = m_ruleFor->currentData().toInt() == kRuleForProduct;
    m_ruleProduct->setVisible(product);
    m_ruleCategory->setVisible(!product);
}

void EshopRulesTab::showRules()
{
    const Currency home = m_services.currencies.home();
    const qint64 id = m_eshop->currentData().toLongLong();
    m_rules = id != 0 ? m_services.eshops.rules(id) : QList<CommissionRule>();
    const bool blocked = m_rulesTable->blockSignals(true);
    m_rulesTable->setRowCount(m_rules.size());
    for (int i = 0; i < m_rules.size(); ++i) {
        const CommissionRule &r = m_rules.at(i);
        ui::setCell(m_rulesTable, i, 0, r.productId != 0 ? r.productName
                                                         : T("eshopsPage.categoryRule").arg(r.categoryPath));
        ui::setCell(m_rulesTable, i, 1, commissionText(r.commission, home));
        ui::setRowId(m_rulesTable, i, r.id);
    }
    m_rulesTable->blockSignals(blocked);
}

void EshopRulesTab::ruleChosen()
{
    const qint64 id = ui::selectedRowId(m_rulesTable);
    for (const CommissionRule &r : m_rules) {
        if (r.id != id)
            continue;
        m_ruleFor->setCurrentIndex(ui::indexOfData(m_ruleFor, r.productId != 0 ? kRuleForProduct : kRuleForCategory));
        if (r.productId != 0)
            m_ruleProduct->setProductId(r.productId);
        else
            m_ruleCategory->setCurrentIndex(qMax(0, ui::indexOfData(m_ruleCategory, r.categoryId)));
        m_ruleCommission->setCommission(r.commission);
        return;
    }
}

void EshopRulesTab::saveRule()
{
    const qint64 eshop = m_eshop->currentData().toLongLong();
    if (eshop == 0) {
        m_message->showError(T("eshopsPage.noEshops"));
        return;
    }
    Commission c;
    if (!m_ruleCommission->commission(&c)) {
        m_message->showError(T("eshops.commissionInvalid"));
        ui::focusField(this, QStringLiteral("ruleAmount"));
        return;
    }
    try {
        if (m_ruleFor->currentData().toInt() == kRuleForProduct) {
            if (m_ruleProduct->productId() == 0 && !m_ruleProduct->pickTyped()) {
                m_message->showError(T("eshopsPage.chooseProduct"));
                ui::focusField(this, QStringLiteral("ruleProduct"));
                return;
            }
            m_services.eshops.setProductRule(eshop, m_ruleProduct->productId(), c);
        } else {
            const qint64 category = m_ruleCategory->currentData().toLongLong();
            if (category == 0) {
                m_message->showError(T("eshopsPage.chooseCategory"));
                ui::focusField(this, QStringLiteral("ruleCategory"));
                return;
            }
            m_services.eshops.setCategoryRule(eshop, category, c);
        }
        showRules();
        m_ruleProduct->clearProduct();
        m_ruleCommission->clear();
        m_message->showOk(T("eshopsPage.ruleSaved"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void EshopRulesTab::removeRule()
{
    const qint64 id = ui::selectedRowId(m_rulesTable);
    if (id == 0) {
        m_message->showError(T("eshopsPage.chooseRule"));
        return;
    }
    try {
        m_services.eshops.removeRule(id);
        showRules();
        m_message->showOk(T("eshopsPage.ruleRemoved"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void EshopRulesTab::showListings()
{
    const Currency home = m_services.currencies.home();
    const qint64 id = m_eshop->currentData().toLongLong();
    const qint64 keep = ui::selectedRowId(m_listingsTable);
    m_listings = id != 0 ? m_services.eshops.listings(id) : QList<EshopListing>();
    const bool blocked = m_listingsTable->blockSignals(true);
    m_listingsTable->setRowCount(m_listings.size());
    for (int i = 0; i < m_listings.size(); ++i) {
        const EshopListing &l = m_listings.at(i);
        ui::setCell(m_listingsTable, i, 0, l.productName);
        ui::setCell(m_listingsTable, i, 1, formatAmount(l.storePrice, home.decimals), true);
        ui::setCell(m_listingsTable, i, 2, l.price >= 0 ? formatAmount(l.price, home.decimals) : QString(), true);
        ui::setCell(m_listingsTable, i, 3, dateText(l.listedSince));
        ui::setCell(m_listingsTable, i, 4, formatQuantity(l.onHand) + QLatin1Char(' ') + l.unitSymbol, true);
        ui::setRowId(m_listingsTable, i, l.productId);
    }
    ui::selectRowById(m_listingsTable, keep);
    m_listingsTable->blockSignals(blocked);
}

void EshopRulesTab::listingChosen()
{
    const qint64 id = ui::selectedRowId(m_listingsTable);
    for (const EshopListing &l : m_listings) {
        if (l.productId != id)
            continue;
        m_listingProduct->setProductId(l.productId);
        if (l.price >= 0)
            m_listingPrice->setValue(l.price);
        else
            m_listingPrice->clear();
        return;
    }
}

void EshopRulesTab::saveListing()
{
    const qint64 eshop = m_eshop->currentData().toLongLong();
    if (eshop == 0) {
        m_message->showError(T("eshopsPage.noEshops"));
        return;
    }
    if (m_listingProduct->productId() == 0 && !m_listingProduct->pickTyped()) {
        m_message->showError(T("eshopsPage.chooseProduct"));
        ui::focusField(this, QStringLiteral("listingProduct"));
        return;
    }
    qint64 price = -1;
    if (!m_listingPrice->text().trimmed().isEmpty() && !m_listingPrice->value(&price, false)) {
        m_message->showError(T("consignmentPage.priceInvalid"));
        ui::focusField(this, QStringLiteral("listingPrice"));
        return;
    }
    try {
        const qint64 product = m_listingProduct->productId();
        m_services.eshops.list(eshop, product, price);
        showListings();
        ui::selectRowById(m_listingsTable, product);
        m_listingProduct->clearProduct();
        m_listingPrice->clear();
        m_message->showOk(T("eshopsPage.listed").arg(m_services.products.product(product).name, m_eshop->currentText()));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void EshopRulesTab::unlist()
{
    const qint64 eshop = m_eshop->currentData().toLongLong();
    const qint64 product = ui::selectedRowId(m_listingsTable);
    if (eshop == 0 || product == 0) {
        m_message->showError(T("eshopsPage.chooseListing"));
        return;
    }
    try {
        m_services.eshops.unlist(eshop, product);
        showListings();
        m_listingProduct->clearProduct();
        m_listingPrice->clear();
        m_message->showOk(T("eshopsPage.unlisted").arg(m_services.products.product(product).name, m_eshop->currentText()));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

// --- Payments ------------------------------------------------------------------------------------------------------

EshopPaymentsTab::EshopPaymentsTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const Currency home = services.currencies.home();
    const QDate today = services.clock.today();
    m_eshop = new QComboBox(this);
    m_eshop->setObjectName(QStringLiteral("eshop"));
    m_owed = ui::figureLabel(QString(), this);
    m_owed->setObjectName(QStringLiteral("owed"));
    auto *top = new QHBoxLayout;
    top->addWidget(ui::plainLabel(T("eshopsPage.eshop"), this));
    top->addWidget(m_eshop);
    top->addSpacing(16);
    top->addWidget(m_owed, 1);

    auto *ordersBox = new QGroupBox(T("eshopsPage.openOrdersTitle"), this);
    m_orders = new QTableWidget(ordersBox);
    m_orders->setObjectName(QStringLiteral("openOrders"));
    ui::setUpTable(m_orders, {T("eshopsPage.sale"), T("eshopsPage.order"), T("eshopsPage.date"),
                              T("eshopsPage.commission"), T("eshopsPage.owed")});
    ui::stretchColumn(m_orders, 1);
    auto *ordersLayout = new QVBoxLayout(ordersBox);
    ordersLayout->addWidget(m_orders);

    auto *formBox = new QGroupBox(T("eshopsPage.payTitle"), this);
    m_date = ui::dateEdit(QStringLiteral("date"), today, formBox);
    m_date->setMaximumDate(today);
    m_account = new QComboBox(formBox);
    m_account->setObjectName(QStringLiteral("account"));
    m_amount = new ui::NumberEdit(home.decimals, formBox);
    m_amount->setObjectName(QStringLiteral("amount"));
    m_amount->setMaximumWidth(130);
    QWidget *amountRow = ui::withSuffix(m_amount, &m_amountCurrency, formBox);
    m_rateRow = new QWidget(formBox);
    m_rate = new QLineEdit(m_rateRow);
    m_rate->setObjectName(QStringLiteral("rate"));
    m_rate->setPlaceholderText(T("customerPayments.dayRate"));
    m_rate->setMaximumWidth(130);
    auto *rateLayout = new QHBoxLayout(m_rateRow);
    rateLayout->setContentsMargins(0, 0, 0, 0);
    rateLayout->addWidget(ui::plainLabel(T("eshopsPage.rate"), m_rateRow));
    rateLayout->addWidget(m_rate);
    rateLayout->addStretch();
    auto *amountLine = new QHBoxLayout;
    amountLine->addWidget(amountRow);
    amountLine->addWidget(m_rateRow, 1);
    m_difference = new ui::NumberEdit(home.decimals, formBox);
    m_difference->setObjectName(QStringLiteral("difference"));
    m_difference->setAllowNegative(true);
    m_difference->setMaximumWidth(130);
    QLabel *differenceCurrency = nullptr;
    QWidget *differenceRow = ui::withSuffix(m_difference, &differenceCurrency, formBox);
    differenceCurrency->setText(home.code);
    m_differenceReason = new QLineEdit(formBox);
    m_differenceReason->setObjectName(QStringLiteral("differenceReason"));
    m_differenceReason->setPlaceholderText(T("eshopsPage.differencePlaceholder"));
    auto *differenceLine = new QHBoxLayout;
    differenceLine->addWidget(differenceRow);
    differenceLine->addWidget(m_differenceReason, 1);
    m_reference = new QLineEdit(formBox);
    m_reference->setObjectName(QStringLiteral("reference"));
    m_preview = ui::plainLabel(QString(), formBox);
    m_preview->setObjectName(QStringLiteral("paymentPreview"));
    m_preview->setWordWrap(true);
    auto *payButton = ui::button(T("eshopsPage.pay"), QStringLiteral("savePayment"), formBox);
    auto *form = new QFormLayout;
    form->addRow(T("eshopsPage.date"), m_date);
    form->addRow(T("eshopsPage.account"), m_account);
    form->addRow(T("eshopsPage.amount"), amountLine);
    form->addRow(T("eshopsPage.difference"), differenceLine);
    form->addRow(T("eshopsPage.reference"), m_reference);
    auto *formLayout = new QVBoxLayout(formBox);
    formLayout->addLayout(form);
    formLayout->addWidget(m_preview);
    formLayout->addStretch();
    formLayout->addWidget(payButton, 0, Qt::AlignRight);
    formBox->setFixedWidth(470);

    auto *historyBox = new QGroupBox(T("eshopsPage.paymentsTitle"), this);
    m_payments = new QTableWidget(historyBox);
    m_payments->setObjectName(QStringLiteral("payments"));
    ui::setUpTable(m_payments, {T("eshopsPage.number"), T("eshopsPage.date"), T("eshopsPage.account"),
                                T("eshopsPage.amount"), T("eshopsPage.settles"), T("eshopsPage.reference")});
    ui::stretchColumn(m_payments, 5);
    m_reason = new QLineEdit(historyBox);
    m_reason->setObjectName(QStringLiteral("reason"));
    m_reason->setPlaceholderText(T("consignmentPage.reversePlaceholder"));
    auto *reverseButton = ui::button(T("consignmentPage.reverse"), QStringLiteral("reversePayment"), historyBox);
    auto *reverseRow = new QHBoxLayout;
    reverseRow->addWidget(m_reason, 1);
    reverseRow->addWidget(reverseButton);
    auto *historyLayout = new QVBoxLayout(historyBox);
    historyLayout->addWidget(m_payments, 1);
    historyLayout->addLayout(reverseRow);

    // The open orders and the payments made on the left; paying on the right.
    auto *left = new QVBoxLayout;
    left->addWidget(ordersBox, 1);
    left->addWidget(historyBox, 1);
    auto *columns = new QHBoxLayout;
    columns->addLayout(left, 1);
    columns->addWidget(formBox);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(top);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_eshop, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &EshopPaymentsTab::eshopChanged);
    connect(m_account, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &EshopPaymentsTab::accountChanged);
    for (QLineEdit *e : {static_cast<QLineEdit *>(m_amount), m_rate, static_cast<QLineEdit *>(m_difference)})
        connect(e, &QLineEdit::textChanged, this, &EshopPaymentsTab::updatePreview);
    connect(m_date, &QDateEdit::dateChanged, this, &EshopPaymentsTab::updatePreview);
    connect(payButton, &QPushButton::clicked, this, &EshopPaymentsTab::pay);
    connect(reverseButton, &QPushButton::clicked, this, &EshopPaymentsTab::reversePayment);
    refresh();
}

void EshopPaymentsTab::refresh()
{
    fillEshopCombo(m_eshop, m_services, false);
    fillAccountCombo(m_account, m_services);
    m_date->setMaximumDate(m_services.clock.today());
    accountChanged();
    eshopChanged();
}

void EshopPaymentsTab::eshopChanged()
{
    const Currency home = m_services.currencies.home();
    const qint64 id = m_eshop->currentData().toLongLong();
    if (id == 0) {
        m_owed->setText(T("eshopsPage.noEshops"));
        m_orders->setRowCount(0);
        m_payments->setRowCount(0);
        m_preview->clear();
        return;
    }
    m_owed->setText(T("eshopsPage.owedNow").arg(formatMoney(m_services.eshops.owed(id), home)));
    const QList<EshopOrderOwed> orders = m_services.eshops.openOrders(id);
    m_orders->setRowCount(orders.size());
    for (int i = 0; i < orders.size(); ++i) {
        const EshopOrderOwed &o = orders.at(i);
        ui::setCell(m_orders, i, 0, o.number);
        ui::setCell(m_orders, i, 1, o.eshopOrder);
        ui::setCell(m_orders, i, 2, toStoredDate(o.date));
        ui::setCell(m_orders, i, 3, formatAmount(o.commission, home.decimals), true);
        ui::setCell(m_orders, i, 4, formatAmount(o.owed, home.decimals), true);
        ui::setRowId(m_orders, i, o.saleId);
    }
    showPayments();
    updatePreview();
}

void EshopPaymentsTab::accountChanged()
{
    const qint64 id = m_account->currentData().toLongLong();
    const Currency home = m_services.currencies.home();
    Currency c = home;
    if (id != 0)
        c = m_services.currencies.currency(m_services.money.account(id).currency);
    m_amount->setDecimals(c.decimals);
    m_amountCurrency->setText(c.code);
    const bool foreign = c.code != home.code;
    m_rateRow->setVisible(foreign);
    if (!foreign)
        m_rate->clear();
    updatePreview();
}

bool EshopPaymentsTab::readInput(EshopPaymentInput *in, bool quiet)
{
    in->eshopId = m_eshop->currentData().toLongLong();
    in->date = m_date->date();
    in->accountId = m_account->currentData().toLongLong();
    in->differenceReason = m_differenceReason->text();
    in->reference = m_reference->text();
    const auto fail = [&](const QString &text, const char *field) {
        if (!quiet) {
            m_message->showError(text);
            ui::focusField(this, QString::fromLatin1(field));
        }
        return false;
    };
    if (!m_amount->value(&in->amount) || in->amount < 0)
        return fail(T("eshops.paymentInvalid"), "amount");
    if (!m_rateRow->isHidden() && !m_rate->text().trimmed().isEmpty()
        && (!parseRate(m_rate->text(), &in->rate) || in->rate <= 0))
        return fail(T("rates.rateInvalid"), "rate");
    if (!m_difference->value(&in->difference))
        return fail(T("eshopsPage.differenceInvalid"), "difference");
    if (in->amount == 0)
        in->accountId = 0;
    return true;
}

void EshopPaymentsTab::updatePreview()
{
    EshopPaymentInput in;
    if (m_eshop->currentData().toLongLong() == 0 || !readInput(&in, true) || (in.amount == 0 && in.difference == 0)) {
        m_preview->clear();
        return;
    }
    const Currency home = m_services.currencies.home();
    qint64 homeAmount = 0;
    QString rateText;
    if (in.amount > 0) {
        const MoneyAccount account = m_services.money.account(in.accountId);
        const Currency c = m_services.currencies.currency(account.currency);
        qint64 rate = kRateOne;
        if (c.code != home.code) {
            try {
                rate = in.rate > 0 ? in.rate : m_services.currencies.rateFor(c.code, in.date);
            } catch (const Error &e) {
                m_preview->setText(e.message());
                return;
            }
            rateText = T("eshopsPage.atRate").arg(formatRate(rate));
        }
        homeAmount = toHome(in.amount, c.decimals, rate, home.decimals);
    }
    const qint64 owed = m_services.eshops.owed(in.eshopId);
    const qint64 settles = homeAmount + in.difference;
    QString text = T("eshopsPage.preview").arg(formatMoney(settles, home), formatMoney(owed - settles, home));
    if (!rateText.isEmpty())
        text = rateText + QLatin1Char(' ') + text;
    m_preview->setText(text);
}

void EshopPaymentsTab::pay()
{
    if (m_eshop->currentData().toLongLong() == 0) {
        m_message->showError(T("eshopsPage.noEshops"));
        return;
    }
    EshopPaymentInput in;
    if (!readInput(&in, false))
        return;
    try {
        const qint64 id = m_services.eshops.pay(in);
        const EshopPayment p = m_services.eshops.payment(id);
        m_amount->clear();
        m_difference->clear();
        m_differenceReason->clear();
        m_reference->clear();
        m_rate->clear();
        eshopChanged();
        m_message->showOk(T("eshopsPage.paid").arg(p.number, formatMoney(p.settles(), m_services.currencies.home()),
                                                   p.eshopName));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void EshopPaymentsTab::showPayments()
{
    const Currency home = m_services.currencies.home();
    const QList<EshopPayment> list = m_services.eshops.payments(m_eshop->currentData().toLongLong());
    const qint64 keep = ui::selectedRowId(m_payments);
    const bool blocked = m_payments->blockSignals(true);
    m_payments->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const EshopPayment &p = list.at(i);
        const Currency c = p.currency.isEmpty() ? home : m_services.currencies.currency(p.currency);
        ui::setCell(m_payments, i, 0, p.reversed ? T("consignmentPage.reversedName").arg(p.number) : p.number);
        ui::setCell(m_payments, i, 1, toStoredDate(p.date));
        ui::setCell(m_payments, i, 2, p.accountName);
        ui::setCell(m_payments, i, 3, p.amount > 0 ? formatMoneyCode(p.amount, c) : QString(), true);
        ui::setCell(m_payments, i, 4, formatAmount(p.settles(), home.decimals), true);
        QString reference = p.reference;
        if (p.difference != 0)
            reference = T("eshopsPage.differenceNote").arg(formatAmount(p.difference, home.decimals),
                                                           p.differenceReason, p.reference);
        ui::setCell(m_payments, i, 5, p.reversed ? p.reverseReason : reference);
        ui::setRowId(m_payments, i, p.id);
        if (p.reversed)
            ui::greyRow(m_payments, i);
    }
    ui::selectRowById(m_payments, keep);
    m_payments->blockSignals(blocked);
}

void EshopPaymentsTab::reversePayment()
{
    const qint64 id = ui::selectedRowId(m_payments);
    if (id == 0) {
        m_message->showError(T("eshopsPage.choosePayment"));
        return;
    }
    try {
        const EshopPayment p = m_services.eshops.payment(id);
        if (!m_reason->text().trimmed().isEmpty()
            && !ui::confirm(this, T("eshopsPage.reverseConfirm").arg(p.number, p.eshopName)))
            return;
        m_services.eshops.reversePayment(id, m_reason->text());
        m_reason->clear();
        eshopChanged();
        m_message->showOk(T("eshopsPage.reversed").arg(p.number));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Statement -----------------------------------------------------------------------------------------------------

EshopStatementTab::EshopStatementTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const QDate today = services.clock.today();
    m_eshop = new QComboBox(this);
    m_eshop->setObjectName(QStringLiteral("eshop"));
    m_from = ui::dateEdit(QStringLiteral("from"), QDate(today.year(), today.month(), 1).addMonths(-2), this);
    m_to = ui::dateEdit(QStringLiteral("to"), today, this);
    auto *show = ui::button(T("consignmentPage.show"), QStringLiteral("showStatement"), this);
    auto *csvButton = ui::button(T("csv.save"), QStringLiteral("saveCsv"), this);
    auto *filters = new QHBoxLayout;
    filters->addWidget(ui::plainLabel(T("eshopsPage.eshop"), this));
    filters->addWidget(m_eshop);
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
        o.eshopId = m_eshop->currentData().toLongLong();
        o.period.from = m_from->date();
        o.period.to = m_to->date();
        return m_services.reports.build(ReportId::EshopStatement, o);
    });
    m_opening = ui::plainLabel(QString(), this);
    m_opening->setObjectName(QStringLiteral("opening"));
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("statement"));
    ui::setUpTable(m_table, {T("eshopsPage.date"), T("eshopsPage.document"), T("eshopsPage.what"),
                             T("eshopsPage.amount"), T("eshopsPage.balance")});
    ui::keepOrder(m_table);
    ui::stretchColumn(m_table, 2);
    m_closing = ui::plainLabel(QString(), this);
    m_closing->setObjectName(QStringLiteral("closing"));
    m_totals = ui::plainLabel(QString(), this);
    m_totals->setObjectName(QStringLiteral("totals"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(filters);
    layout->addWidget(m_opening);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_closing);
    layout->addWidget(m_totals);
    layout->addWidget(m_message);

    connect(show, &QPushButton::clicked, this, &EshopStatementTab::showStatement);
    connect(m_eshop, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &EshopStatementTab::showStatement);
    connect(csvButton, &QPushButton::clicked, this, &EshopStatementTab::saveCsv);
}

void EshopStatementTab::refresh()
{
    fillEshopCombo(m_eshop, m_services, false);
    showStatement();
}

void EshopStatementTab::showStatement()
{
    const qint64 id = m_eshop->currentData().toLongLong();
    if (id == 0) {
        m_statement = EshopStatement();
        m_table->setRowCount(0);
        m_opening->setText(T("eshopsPage.noEshops"));
        m_closing->clear();
        m_totals->clear();
        return;
    }
    if (m_from->date() > m_to->date()) {
        m_message->showError(T("supplierPage.datesBackwards"));
        ui::focusField(this, QStringLiteral("from"));
        return;
    }
    try {
        m_statement = m_services.eshops.statement(id, m_from->date(), m_to->date());
    } catch (const Error &e) {
        m_message->showError(e.message());
        return;
    }
    const Currency home = m_services.currencies.home();
    m_opening->setText(T("eshopsPage.openingOwed").arg(toStoredDate(m_from->date()),
                                                       formatMoney(m_statement.opening, home)));
    m_closing->setText(T("eshopsPage.closingOwed").arg(toStoredDate(m_to->date()),
                                                       formatMoney(m_statement.closing, home)));
    m_totals->setText(T("eshopsPage.totals").arg(formatMoney(m_statement.orders, home),
                                                 formatMoney(m_statement.returns, home),
                                                 formatMoney(m_statement.payments, home)));
    m_table->setRowCount(m_statement.rows.size());
    for (int i = 0; i < m_statement.rows.size(); ++i) {
        const EshopStatementRow &r = m_statement.rows.at(i);
        ui::setCell(m_table, i, 0, toStoredDate(r.date));
        ui::setCell(m_table, i, 1, r.document);
        ui::setCell(m_table, i, 2, r.what);
        ui::setCell(m_table, i, 3, formatAmount(r.amount, home.decimals), true);
        ui::setCell(m_table, i, 4, formatAmount(r.balance, home.decimals), true);
    }
    m_message->clearMessage();
}

void EshopStatementTab::saveCsv()
{
    const qint64 id = m_eshop->currentData().toLongLong();
    if (id == 0)
        return;
    showStatement();
    const Currency home = m_services.currencies.home();
    const QString name = m_services.eshops.eshop(id).name;
    const QString path = askCsvPath(this, QStringLiteral("eshop-%1.csv").arg(toStoredDate(m_to->date())));
    if (path.isEmpty())
        return;
    QList<QStringList> rows;
    rows << QStringList{T("eshopsPage.date"), T("eshopsPage.document"), T("eshopsPage.what"), T("eshopsPage.amount"),
                        T("eshopsPage.balance")};
    rows << QStringList{toStoredDate(m_from->date()), QString(), T("consignmentPage.openingRow").arg(name), QString(),
                        formatAmount(m_statement.opening, home.decimals)};
    for (const EshopStatementRow &r : m_statement.rows)
        rows << QStringList{toStoredDate(r.date), r.document, r.what, formatAmount(r.amount, home.decimals),
                            formatAmount(r.balance, home.decimals)};
    rows << QStringList{toStoredDate(m_to->date()), QString(), T("consignmentPage.closingRow"), QString(),
                        formatAmount(m_statement.closing, home.decimals)};
    try {
        csv::writeFile(path, rows);
        m_message->showOk(T("csv.saved").arg(QDir::toNativeSeparators(path)));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

// --- The page ------------------------------------------------------------------------------------------------------

EshopsPage::EshopsPage(Services &services, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("eshopsPage"));
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("eshopsTabs"));
    m_tabs->addTab(new EshopsTab(services, m_tabs), T("eshopsPage.eshopsTab"));
    m_tabs->addTab(new EshopRulesTab(services, m_tabs), T("eshopsPage.rulesTab"));
    m_tabs->addTab(new EshopPaymentsTab(services, m_tabs), T("eshopsPage.paymentsTab"));
    m_tabs->addTab(new EshopStatementTab(services, m_tabs), T("eshopsPage.statementTab"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 12, 22, 10);
    layout->addWidget(ui::headingLabel(T("pages.eshops"), this));
    layout->addWidget(m_tabs, 1);
    connect(m_tabs, &QTabWidget::currentChanged, this, &EshopsPage::refresh);
}

void EshopsPage::refresh()
{
    if (QWidget *tab = m_tabs->currentWidget())
        QMetaObject::invokeMethod(tab, "refresh");
}

} // namespace sm

#include "sellpage.h"

#include "approvaldialog.h"
#include "billdialog.h"
#include "customerspage.h"
#include "deliverytabs.h"
#include "error.h"
#include "inputhelper.h"
#include "money.h"
#include "printing.h"
#include "productpicker.h"
#include "quantity.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QComboBox>
#include <QDateEdit>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

enum Column { ProductColumn, QuantityColumn, PriceColumn, DiscountColumn, TotalColumn };

// A discount typed as "10%" (a percentage) or "5.00" (an amount). Returns false if it is neither.
bool parseDiscount(const QString &typed, int decimals, qint64 *amount, qint64 *percent)
{
    *amount = 0;
    *percent = 0;
    const QString text = typed.trimmed();
    if (text.isEmpty())
        return true;
    if (text.endsWith(QLatin1Char('%')))
        return parsePercent(text.left(text.size() - 1), percent) && *percent >= 0 && *percent <= kPercentAll;
    return parseAmount(text, decimals, amount) && *amount >= 0;
}

} // namespace

SellPage::SellPage(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    setObjectName(QStringLiteral("sellPage"));
    const Currency home = services.currencies.home();

    m_heading = ui::headingLabel(T("pages.sell"), this);
    m_exchangeBar = new QFrame(this);
    m_exchangeBar->setProperty("role", QStringLiteral("card"));
    m_exchangeText = ui::plainLabel(QString(), m_exchangeBar);
    m_exchangeText->setObjectName(QStringLiteral("exchangeText"));
    m_exchangeText->setWordWrap(true);
    auto *cancelExchangeButton = ui::button(T("sell.cancelExchange"), QStringLiteral("cancelExchange"), m_exchangeBar);
    auto *exchangeLayout = new QHBoxLayout(m_exchangeBar);
    exchangeLayout->setContentsMargins(10, 6, 10, 6);
    exchangeLayout->addWidget(m_exchangeText, 1);
    exchangeLayout->addWidget(cancelExchangeButton);
    m_exchangeBar->hide();

    // The lines
    m_product = new ui::ProductPicker(services, this);
    m_product->setObjectName(QStringLiteral("search"));
    m_product->setPlaceholderText(T("sell.scanPlaceholder"));
    auto *damagedButton = ui::button(T("sell.damaged"), QStringLiteral("sellDamaged"), this);
    auto *scanRow = new QHBoxLayout;
    scanRow->addWidget(m_product, 1);
    scanRow->addWidget(damagedButton);
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("lines"));
    ui::setUpTable(m_table, {T("sell.product"), T("sell.quantity"), T("sell.price"), T("sell.discount"), T("sell.total")});
    ui::keepOrder(m_table);
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
                             | QAbstractItemView::AnyKeyPressed);
    m_table->setSelectionBehavior(QAbstractItemView::SelectItems);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    ui::stretchColumn(m_table, ProductColumn);
    auto *removeButton = ui::button(T("sell.removeLine"), QStringLiteral("removeLine"), this);
    auto *underLines = new QHBoxLayout;
    underLines->addWidget(removeButton);
    underLines->addWidget(ui::hintLabel(T("sell.linesHint"), this), 1);

    m_saleDiscount = new QLineEdit(this);
    m_saleDiscount->setObjectName(QStringLiteral("saleDiscount"));
    m_saleDiscount->setPlaceholderText(T("sell.discountPlaceholder"));
    m_saleDiscount->setMaximumWidth(110);
    m_note = new QLineEdit(this);
    m_note->setObjectName(QStringLiteral("note"));
    m_date = ui::dateEdit(QStringLiteral("saleDate"), services.clock.today(), this);
    m_date->setMaximumDate(services.clock.today());
    QLabel *dateLabel = ui::plainLabel(T("sell.date"), this);
    const bool admin = services.accounts.isAdmin();
    m_date->setVisible(admin);
    dateLabel->setVisible(admin);
    auto *extras = new QHBoxLayout;
    extras->addWidget(ui::plainLabel(T("sell.saleDiscount"), this));
    extras->addWidget(m_saleDiscount);
    extras->addWidget(ui::plainLabel(T("sell.note"), this));
    extras->addWidget(m_note, 1);
    extras->addWidget(dateLabel);
    extras->addWidget(m_date);
    m_reasonRow = new QWidget(this);
    m_reason = new QLineEdit(m_reasonRow);
    m_reason->setObjectName(QStringLiteral("belowZeroReason"));
    auto *reasonLayout = new QHBoxLayout(m_reasonRow);
    reasonLayout->setContentsMargins(0, 0, 0, 0);
    QLabel *reasonLabel = ui::plainLabel(T("sell.belowZeroReason"), m_reasonRow);
    ui::setStyleProperty(reasonLabel, "kind", QStringLiteral("warning"));
    reasonLayout->addWidget(reasonLabel);
    reasonLayout->addWidget(m_reason, 1);
    m_reasonRow->hide();
    // Sold on an e-shop's channel, and delivered.
    m_channelBox = new QWidget(this);
    m_channel = new QComboBox(m_channelBox);
    m_channel->setObjectName(QStringLiteral("channel"));
    m_channel->setProperty("plainList", true);
    m_eshopOrder = new QLineEdit(m_channelBox);
    m_eshopOrder->setObjectName(QStringLiteral("eshopOrder"));
    m_eshopOrder->setPlaceholderText(T("sell.eshopOrderPlaceholder"));
    m_eshopOrder->setMaximumWidth(150);
    auto *channelLayout = new QHBoxLayout(m_channelBox);
    channelLayout->setContentsMargins(0, 0, 0, 0);
    channelLayout->addWidget(ui::plainLabel(T("sell.channel"), m_channelBox));
    channelLayout->addWidget(m_channel);
    channelLayout->addWidget(m_eshopOrder);
    auto *deliveryButton = ui::button(T("sell.delivery"), QStringLiteral("chooseDelivery"), this);
    m_deliveryText = ui::hintLabel(QString(), this);
    m_deliveryText->setObjectName(QStringLiteral("deliveryText"));
    auto *channelRow = new QHBoxLayout;
    channelRow->addWidget(m_channelBox);
    channelRow->addWidget(deliveryButton);
    channelRow->addWidget(m_deliveryText, 1);

    auto *newButton = ui::button(T("sell.newSale"), QStringLiteral("newSale"), this);
    auto *printButton = ui::button(T("sell.printLast"), QStringLiteral("print"), this);
    auto *pdfButton = ui::button(T("sell.pdfLast"), QStringLiteral("receiptPdf"), this);
    auto *completeButton = ui::button(T("sell.complete"), QStringLiteral("saveSale"), this);
    completeButton->setMinimumWidth(150);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(newButton);
    buttons->addWidget(printButton);
    buttons->addWidget(pdfButton);
    buttons->addStretch();
    buttons->addWidget(completeButton);

    auto *left = new QVBoxLayout;
    left->setContentsMargins(0, 0, 0, 0);
    left->addLayout(scanRow);
    left->addWidget(m_table, 1);
    left->addLayout(underLines);
    left->addLayout(extras);
    left->addLayout(channelRow);
    left->addWidget(m_reasonRow);

    // The customer
    auto *customerBox = new QGroupBox(T("sell.customer"), this);
    m_customer = new QComboBox(customerBox);
    m_customer->setObjectName(QStringLiteral("customer"));
    m_customer->setProperty("allowNew", true);
    ui::limitComboWidth(m_customer, 22);
    auto *addCustomerButton = ui::button(T("sell.addCustomer"), QStringLiteral("addCustomer"), customerBox);
    m_customerInfo = ui::hintLabel(QString(), customerBox);
    m_customerInfo->setObjectName(QStringLiteral("customerInfo"));
    m_customerInfo->setWordWrap(true);
    auto *customerRow = new QHBoxLayout;
    customerRow->addWidget(m_customer, 1);
    customerRow->addWidget(addCustomerButton);
    auto *customerLayout = new QVBoxLayout(customerBox);
    customerLayout->setContentsMargins(8, 4, 8, 6);
    customerLayout->addLayout(customerRow);
    customerLayout->addWidget(m_customerInfo);

    // The payment
    auto *payBox = new QGroupBox(T("sell.payment"), this);
    m_method = new QComboBox(payBox);
    m_method->setObjectName(QStringLiteral("payMethod"));
    m_method->setProperty("plainList", true);
    ui::limitComboWidth(m_method, 12);
    m_currency = new QComboBox(payBox);
    m_currency->setObjectName(QStringLiteral("payCurrency"));
    m_currency->setProperty("plainList", true);
    m_amount = new ui::NumberEdit(home.decimals, payBox);
    m_amount->setObjectName(QStringLiteral("payAmount"));
    m_amount->setPlaceholderText(T("sell.amountPlaceholder"));
    auto *addPayButton = ui::button(T("sell.addPayment"), QStringLiteral("addPayment"), payBox);
    auto *payRestButton = ui::button(T("sell.payRest"), QStringLiteral("payRest"), payBox);
    m_paymentTable = new QTableWidget(payBox);
    m_paymentTable->setObjectName(QStringLiteral("payments"));
    ui::setUpTable(m_paymentTable, {T("sell.method"), T("sell.amount")});
    ui::keepOrder(m_paymentTable);
    ui::stretchColumn(m_paymentTable, 0);
    m_paymentTable->setMinimumHeight(64);
    auto *removePayButton = ui::button(T("sell.removePayment"), QStringLiteral("removePayment"), payBox);
    m_changeRow = new QWidget(payBox);
    m_changeCurrency = new QComboBox(m_changeRow);
    m_changeCurrency->setObjectName(QStringLiteral("changeCurrency"));
    m_changeCurrency->setProperty("plainList", true);
    auto *changeLayout = new QHBoxLayout(m_changeRow);
    changeLayout->setContentsMargins(0, 0, 0, 0);
    changeLayout->addWidget(ui::plainLabel(T("sell.changeIn"), m_changeRow));
    changeLayout->addWidget(m_changeCurrency);
    changeLayout->addStretch();
    auto *methodRow = new QHBoxLayout;
    methodRow->addWidget(m_method, 1);
    methodRow->addWidget(m_currency);
    auto *amountRow = new QHBoxLayout;
    amountRow->addWidget(ui::withSuffix(m_amount, &m_amountCurrency, payBox), 1);
    amountRow->addWidget(addPayButton);
    amountRow->addWidget(payRestButton);
    auto *payUnder = new QHBoxLayout;
    payUnder->addWidget(m_changeRow, 1);
    payUnder->addWidget(removePayButton);
    auto *payLayout = new QVBoxLayout(payBox);
    payLayout->setContentsMargins(8, 4, 8, 6);
    payLayout->addLayout(methodRow);
    payLayout->addLayout(amountRow);
    payLayout->addWidget(m_paymentTable, 1);
    payLayout->addLayout(payUnder);

    // The totals
    auto *totals = new QFrame(this);
    totals->setProperty("role", QStringLiteral("card"));
    ui::addShadow(totals); // FR-T3
    m_total = ui::figureLabel(QString(), totals);
    m_total->setObjectName(QStringLiteral("total"));
    m_breakdown = ui::plainLabel(QString(), totals);
    m_breakdown->setObjectName(QStringLiteral("breakdown"));
    m_breakdown->setWordWrap(true);
    m_remainingTitle = ui::plainLabel(QString(), totals);
    m_remaining = ui::figureLabel(QString(), totals);
    m_remaining->setObjectName(QStringLiteral("remaining"));
    auto *totalsLayout = new QGridLayout(totals);
    totalsLayout->setContentsMargins(12, 8, 12, 8);
    totalsLayout->addWidget(ui::plainLabel(T("sell.totalTitle"), totals), 0, 0);
    totalsLayout->addWidget(m_total, 0, 1, Qt::AlignRight);
    totalsLayout->addWidget(m_breakdown, 1, 0, 1, 2);
    totalsLayout->addWidget(m_remainingTitle, 2, 0);
    totalsLayout->addWidget(m_remaining, 2, 1, Qt::AlignRight);

    auto *right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->addWidget(customerBox);
    right->addWidget(payBox, 1);
    right->addWidget(totals);
    auto *rightPanel = new QWidget(this);
    rightPanel->setLayout(right);
    rightPanel->setFixedWidth(350);

    auto *columns = new QHBoxLayout;
    columns->addLayout(left, 1);
    columns->addWidget(rightPanel);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 12, 22, 10);
    layout->addWidget(m_heading);
    layout->addWidget(m_exchangeBar);
    layout->addLayout(columns, 1);
    layout->addLayout(buttons);
    layout->addWidget(m_message);

    ui::InputHelper::makeSearchable(m_customer);
    connect(m_product, &ui::ProductPicker::productChosen, this, &SellPage::productChosen);
    connect(damagedButton, &QPushButton::clicked, this, &SellPage::chooseDamaged);
    connect(removeButton, &QPushButton::clicked, this, &SellPage::removeLine);
    connect(m_table, &QTableWidget::itemChanged, this, &SellPage::itemChanged);
    connect(m_saleDiscount, &QLineEdit::textChanged, this, &SellPage::updatePreview);
    connect(m_date, &QDateEdit::dateChanged, this, &SellPage::updatePreview);
    connect(m_customer, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SellPage::customerChanged);
    connect(m_customer, &QComboBox::editTextChanged, this, &SellPage::customerChanged);
    connect(addCustomerButton, &QPushButton::clicked, this, &SellPage::addCustomer);
    connect(m_method, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SellPage::methodChanged);
    connect(m_currency, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        const QString code = m_currency->currentData().toString();
        if (!code.isEmpty()) {
            m_amount->setDecimals(m_services.currencies.currency(code).decimals);
            m_amountCurrency->setText(code);
        }
    });
    connect(m_amount, &QLineEdit::returnPressed, this, [this]() {
        if (m_amount->text().trimmed().isEmpty())
            payRest();
        else
            addPayment();
    });
    connect(addPayButton, &QPushButton::clicked, this, &SellPage::addPayment);
    connect(payRestButton, &QPushButton::clicked, this, &SellPage::payRest);
    connect(removePayButton, &QPushButton::clicked, this, &SellPage::removePayment);
    connect(m_changeCurrency, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SellPage::updatePreview);
    connect(newButton, &QPushButton::clicked, this, &SellPage::newSale);
    connect(printButton, &QPushButton::clicked, this, &SellPage::printLast);
    connect(pdfButton, &QPushButton::clicked, this, &SellPage::saveLastPdf);
    connect(completeButton, &QPushButton::clicked, this, &SellPage::complete);
    connect(cancelExchangeButton, &QPushButton::clicked, this, &SellPage::cancelExchange);
    connect(m_channel, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SellPage::channelChanged);
    connect(deliveryButton, &QPushButton::clicked, this, &SellPage::chooseDelivery);

    refresh();
    clearSale();
}

// --- Lists ---------------------------------------------------------------------------------------------------------

void SellPage::refresh()
{
    fillCustomers();
    fillMethods();
    fillChannels();
    const QString keepChange = m_changeCurrency->currentData().toString();
    const bool blocked = m_changeCurrency->blockSignals(true);
    m_changeCurrency->clear();
    const QString home = m_services.currencies.homeCode();
    m_changeCurrency->addItem(home, home);
    for (const Currency &c : m_services.currencies.currencies(true)) {
        if (c.code != home && m_services.currencies.takesCash(c.code))
            m_changeCurrency->addItem(c.code, c.code);
    }
    m_changeCurrency->setCurrentIndex(qMax(0, ui::indexOfData(m_changeCurrency, keepChange)));
    m_changeCurrency->blockSignals(blocked);
    m_date->setMaximumDate(m_services.clock.today());
    updatePreview();
}

void SellPage::fillCustomers()
{
    const qint64 keep = customerId();
    const bool blocked = m_customer->blockSignals(true);
    m_customer->clear();
    m_customer->addItem(T("sell.walkIn"), qint64(0));
    for (const CustomerRow &r : m_services.customers.customers()) {
        const Customer &c = r.customer;
        const QString label = c.name.isEmpty() || c.phone.isEmpty() ? c.displayName()
                                                                     : T("sell.customerItem").arg(c.name, c.phone);
        m_customer->addItem(label, c.id);
    }
    m_customer->setCurrentIndex(qMax(0, ui::indexOfData(m_customer, keep > 0 ? keep : 0)));
    m_customer->blockSignals(blocked);
}

void SellPage::fillMethods()
{
    const qint64 keep = m_method->currentData().toLongLong();
    const bool blocked = m_method->blockSignals(true);
    m_method->clear();
    for (const PaymentMethod &m : m_services.money.methods(true))
        m_method->addItem(m.name, m.id);
    m_method->setCurrentIndex(qMax(0, ui::indexOfData(m_method, keep)));
    m_method->blockSignals(blocked);
    methodChanged();
}

void SellPage::methodChanged()
{
    const qint64 id = m_method->currentData().toLongLong();
    const QString home = m_services.currencies.homeCode();
    const QString keep = m_currency->currentData().toString();
    const bool blocked = m_currency->blockSignals(true);
    m_currency->clear();
    if (id != 0) {
        const PaymentMethod m = m_services.money.method(id);
        if (m.type == MethodType::Cash) {
            m_currency->addItem(home, home);
            for (const Currency &c : m_services.currencies.currencies(true)) {
                if (c.code != home && m_services.currencies.takesCash(c.code))
                    m_currency->addItem(c.code, c.code);
            }
        } else {
            const QString code = m.currency.isEmpty() ? home : m.currency;
            m_currency->addItem(code, code);
        }
    }
    m_currency->setCurrentIndex(qMax(0, ui::indexOfData(m_currency, keep)));
    m_currency->setEnabled(m_currency->count() > 1);
    m_currency->setVisible(m_currency->count() > 1);
    m_currency->blockSignals(blocked);
    const QString code = m_currency->currentData().toString();
    if (!code.isEmpty()) {
        m_amount->setDecimals(m_services.currencies.currency(code).decimals);
        m_amountCurrency->setText(code);
    }
}

void SellPage::fillChannels()
{
    const qint64 keep = m_channel->currentData().toLongLong();
    const bool blocked = m_channel->blockSignals(true);
    m_channel->clear();
    m_channel->addItem(T("sell.inShop"), qint64(0));
    for (const Eshop &e : m_services.eshops.eshops(true))
        m_channel->addItem(e.name, e.id);
    m_channel->setCurrentIndex(qMax(0, ui::indexOfData(m_channel, keep)));
    m_channel->blockSignals(blocked);
    // Only shops that sell through e-shops see the choice.
    m_channelBox->setVisible(m_channel->count() > 1);
    m_eshopOrder->setVisible(m_channel->currentData().toLongLong() != 0);
}

void SellPage::channelChanged()
{
    m_eshopOrder->setVisible(m_channel->currentData().toLongLong() != 0);
    showLines();
    updatePreview();
}

void SellPage::chooseDelivery()
{
    DeliveryDialog dialog(m_services, m_delivery, qMax<qint64>(0, customerId()), this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    setDelivery(dialog.delivery());
}

void SellPage::showDelivery()
{
    if (!m_delivery.wanted) {
        m_deliveryText->setText(T("sell.noDelivery"));
        return;
    }
    const Currency home = m_services.currencies.home();
    QString courier;
    if (m_delivery.courierId != 0)
        courier = m_services.deliveries.courier(m_delivery.courierId).name;
    // FR-D7: a free delivery when the shop pays, else the fee in the currency it was typed in.
    QString fee;
    if (m_delivery.shopPays)
        fee = T("sell.deliveryFree");
    else if (m_delivery.feeCurrency.isEmpty() || m_delivery.feeCurrency == home.code
             || !m_services.currencies.isActive(m_delivery.feeCurrency))
        fee = T("sell.deliveryFeeIs").arg(formatMoney(m_delivery.fee, home));
    else
        fee = T("sell.deliveryFeeIs")
                  .arg(formatMoneyCode(m_delivery.fee, m_services.currencies.currency(m_delivery.feeCurrency)));
    QString text = courier.isEmpty() ? T("sell.deliveryTo").arg(m_delivery.address, fee)
                                     : T("sell.deliveryBy").arg(m_delivery.address, courier, fee);
    if (m_delivery.onAccount)
        text = T("sell.deliveryOnAccount").arg(text);
    m_deliveryText->setText(text);
}

qint64 SellPage::customerId() const
{
    const QString text = m_customer->currentText().trimmed();
    if (text.isEmpty())
        return 0;
    const int index = m_customer->findText(text, Qt::MatchFixedString);
    return index >= 0 ? m_customer->itemData(index).toLongLong() : -1;
}

void SellPage::setCustomer(qint64 customerId)
{
    int index = ui::indexOfData(m_customer, customerId);
    if (index < 0) {
        fillCustomers();
        index = ui::indexOfData(m_customer, customerId);
    }
    m_customer->setCurrentIndex(qMax(0, index));
    m_customer->setEditText(m_customer->currentText());
    customerChanged();
}

void SellPage::setDelivery(const DeliveryInput &delivery)
{
    m_delivery = delivery;
    showDelivery();
    updatePreview();
}

void SellPage::customerChanged()
{
    const qint64 id = customerId();
    if (id < 0) {
        m_customerInfo->setText(T("sell.customerNotFound"));
    } else if (id == 0) {
        m_customerInfo->setText(T("sell.walkInHint"));
    } else {
        const Currency home = m_services.currencies.home();
        const Customer c = m_services.customers.customer(id);
        const CustomerBalance b = m_services.receivables.balance(id);
        QStringList parts;
        if (b.owed > 0)
            parts << T("sell.owes").arg(formatMoney(b.owed, home));
        if (b.credit > 0)
            parts << T("sell.hasCredit").arg(formatMoney(b.credit, home));
        if (c.creditLimit >= 0)
            parts << T("sell.limit").arg(formatMoney(c.creditLimit, home));
        m_customerInfo->setText(parts.isEmpty() ? T("sell.nothingOwed") : parts.join(T("sell.infoSeparator")));
    }
    updatePreview();
}

void SellPage::addCustomer()
{
    const QString typed = customerId() < 0 ? m_customer->currentText() : QString();
    CustomerDialog dialog(m_services, typed, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    fillCustomers();
    setCustomer(dialog.customerId());
    m_message->showOk(T("sell.customerAdded"));
}

// --- Lines -----------------------------------------------------------------------------------------------------------

void SellPage::productChosen(qint64 id)
{
    if (id != 0)
        addProduct(id);
}

void SellPage::addProduct(qint64 productId)
{
    try {
        const Product p = m_services.products.product(productId);
        if (!p.active) {
            m_message->showError(T("sales.productInactive").arg(p.name));
            return;
        }
        // Scanning a product again adds one to its line (FR-S1).
        int row = -1;
        for (int i = 0; i < m_lines.size(); ++i) {
            const Line &l = m_lines.at(i);
            if (l.in.productId == productId && l.in.damageReportId == 0 && l.in.price < 0) {
                m_lines[i].in.quantity += kQuantityOne;
                row = i;
                break;
            }
        }
        if (row < 0) {
            Line l;
            l.in.productId = productId;
            l.in.quantity = kQuantityOne;
            l.name = p.name;
            l.unit = p.unitSymbol;
            l.decimals = p.unitDecimals;
            l.listPrice = p.sellingPrice;
            m_lines.append(l);
            row = m_lines.size() - 1;
        }
        showLines();
        m_table->setCurrentCell(row, QuantityColumn);
        m_message->clearMessage();
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
    m_product->clearProduct();
    m_product->setFocus();
    updatePreview();
}

void SellPage::chooseDamaged()
{
    DamagedGoodsDialog dialog(m_services, this);
    if (dialog.exec() == QDialog::Accepted)
        addDamagedLine(dialog.reportId(), dialog.quantity());
}

void SellPage::addDamagedLine(qint64 reportId, qint64 quantity)
{
    try {
        const DamageReport d = m_services.damage.damageReport(reportId);
        const Product p = m_services.products.product(d.productId);
        Line l;
        l.in.productId = p.id;
        l.in.damageReportId = d.id;
        l.in.quantity = quantity;
        l.name = T("sell.damagedName").arg(p.name);
        l.unit = p.unitSymbol;
        l.decimals = p.unitDecimals;
        l.listPrice = d.salePrice;
        m_lines.append(l);
        showLines();
        m_table->setCurrentCell(m_lines.size() - 1, QuantityColumn);
        updatePreview();
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void SellPage::removeLine()
{
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_lines.size()) {
        m_message->showError(T("sell.chooseLine"));
        return;
    }
    m_lines.removeAt(row);
    showLines();
    updatePreview();
}

bool SellPage::stepCurrent(int steps)
{
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_lines.size())
        return false;
    qint64 &quantity = m_lines[row].in.quantity;
    if (quantity + qint64(steps) * kQuantityOne <= 0)
        return true; // a line keeps at least what it has; Remove line takes it away
    quantity += qint64(steps) * kQuantityOne;
    showLine(row);
    updatePreview();
    return true;
}

void SellPage::itemChanged(QTableWidgetItem *item)
{
    const int i = item ? item->row() : -1;
    if (i < 0 || i >= m_lines.size())
        return;
    Line &l = m_lines[i];
    const int decimals = m_services.currencies.home().decimals;
    switch (item->column()) {
    case QuantityColumn: {
        qint64 q = 0;
        if (!parseQuantity(item->text(), l.decimals, &q) || q <= 0)
            m_message->showError(T("sales.quantityInvalid").arg(l.name).arg(l.decimals));
        else
            l.in.quantity = q;
        break;
    }
    case PriceColumn: {
        qint64 price = 0;
        if (!parseAmount(item->text(), decimals, &price) || price < 0)
            m_message->showError(T("products.priceInvalid"));
        else
            l.in.price = price == l.listPrice ? -1 : price;
        break;
    }
    case DiscountColumn: {
        qint64 amount = 0;
        qint64 percent = 0;
        if (!parseDiscount(item->text(), decimals, &amount, &percent)) {
            m_message->showError(T("sales.discountInvalid"));
        } else {
            l.in.discount = amount;
            l.in.discountPercent = percent;
            l.discountText = amount > 0 ? formatAmount(amount, decimals)
                                        : percent > 0 ? formatPercent(percent) : QString();
        }
        break;
    }
    default:
        return;
    }
    // Update the row in place: rebuilding the table here would delete the item it is still signalling about.
    showLine(i);
    updatePreview();
}

void SellPage::showLines()
{
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(m_lines.size());
    for (int i = 0; i < m_lines.size(); ++i)
        showLine(i);
    m_table->blockSignals(blocked);
}

void SellPage::showLine(int i)
{
    const Line &l = m_lines.at(i);
    const int decimals = m_services.currencies.home().decimals;
    qint64 listPrice = l.listPrice;
    // An e-shop's order sells a listed product at its price there (FR-E6).
    const qint64 eshop = m_channel->currentData().toLongLong();
    if (eshop != 0 && l.in.damageReportId == 0) {
        const qint64 listed = m_services.eshops.listedPrice(eshop, l.in.productId);
        if (listed >= 0)
            listPrice = listed;
    }
    const qint64 price = l.in.price >= 0 ? l.in.price : listPrice;
    const qint64 lineTotal = mulDiv(price, l.in.quantity, kQuantityOne);
    const qint64 discount = l.in.discount > 0 ? l.in.discount : percentOf(lineTotal, l.in.discountPercent);
    const bool blocked = m_table->blockSignals(true);
    const QStringList cells = {l.name, QStringLiteral("%1 %2").arg(formatQuantity(l.in.quantity), l.unit),
                               formatAmount(price, decimals), l.discountText, formatAmount(lineTotal - discount, decimals)};
    for (int c = 0; c < cells.size(); ++c) {
        QTableWidgetItem *item = m_table->item(i, c);
        if (!item) {
            item = new QTableWidgetItem;
            if (c != ProductColumn)
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(i, c, item);
        }
        // The quantity cell is edited as a bare number.
        item->setText(cells.at(c));
        if (c == QuantityColumn)
            item->setData(Qt::EditRole, cells.at(c));
        Qt::ItemFlags flags = item->flags() & ~Qt::ItemIsEditable;
        if (c == QuantityColumn || c == PriceColumn || c == DiscountColumn)
            flags |= Qt::ItemIsEditable;
        item->setFlags(flags);
        if (c == PriceColumn)
            item->setForeground(l.in.price >= 0 ? ui::themeColor(QStringLiteral("warning"))
                                                : ui::themeColor(QStringLiteral("text")));
    }
    m_table->blockSignals(blocked);
}

// --- Payments --------------------------------------------------------------------------------------------------------

QString SellPage::paymentText(const SalePaymentInput &p) const
{
    const PaymentMethod m = m_services.money.method(p.methodId);
    const QString code = p.currency.isEmpty() ? m_services.currencies.homeCode() : p.currency;
    return formatMoneyCode(p.amount, m_services.currencies.currency(code));
}

void SellPage::addPayment()
{
    qint64 amount = 0;
    if (!m_amount->value(&amount, false) || amount <= 0) {
        m_message->showError(T("sales.paymentInvalid"));
        ui::focusField(this, QStringLiteral("payAmount"));
        return;
    }
    SalePaymentInput p;
    p.methodId = m_method->currentData().toLongLong();
    p.currency = m_currency->currentData().toString();
    p.amount = amount;
    m_payments.append(p);
    m_amount->clear();
    ui::markField(m_amount, false);
    showPayments();
    updatePreview();
    m_amount->setFocus();
}

void SellPage::payRest()
{
    updatePreview();
    if (!m_previewOk || m_lines.isEmpty())
        return;
    if (m_preview.remaining <= 0) {
        m_message->showWarning(T("sell.nothingLeft"));
        return;
    }
    const QString code = m_currency->currentData().toString();
    const qint64 amount = code == m_services.currencies.homeCode()
                              ? m_preview.remaining
                              : m_services.sales.inCurrency(m_preview.remaining, code, m_preview.date);
    if (amount <= 0) {
        m_message->showWarning(T("sell.nothingLeft"));
        return;
    }
    m_amount->setValue(amount);
    addPayment();
}

void SellPage::removePayment()
{
    const int row = m_paymentTable->currentRow();
    if (row < 0 || row >= m_payments.size()) {
        m_message->showError(T("sell.choosePayment"));
        return;
    }
    m_payments.removeAt(row);
    showPayments();
    updatePreview();
}

void SellPage::showPayments()
{
    m_paymentTable->setRowCount(m_payments.size());
    for (int i = 0; i < m_payments.size(); ++i) {
        const SalePaymentInput &p = m_payments.at(i);
        ui::setCell(m_paymentTable, i, 0, m_services.money.method(p.methodId).name);
        ui::setCell(m_paymentTable, i, 1, paymentText(p), true);
    }
}

// --- Totals ----------------------------------------------------------------------------------------------------------

SaleInput SellPage::input(bool withPayments) const
{
    SaleInput in;
    const int decimals = m_services.currencies.home().decimals;
    if (m_services.accounts.isAdmin() && m_date->date() != m_services.clock.today())
        in.date = m_date->date();
    in.customerId = qMax<qint64>(0, customerId());
    for (const Line &l : m_lines)
        in.lines << l.in;
    if (!parseDiscount(m_saleDiscount->text(), decimals, &in.saleDiscount, &in.saleDiscountPercent))
        throw Error(T("sales.discountInvalid"), QStringLiteral("saleDiscount"));
    if (withPayments)
        in.payments = m_payments;
    in.changeCurrency = m_changeCurrency->currentData().toString();
    in.note = m_note->text();
    in.belowZeroReason = m_reason->text();
    in.eshopId = m_channel->currentData().toLongLong();
    if (in.eshopId != 0)
        in.eshopOrder = m_eshopOrder->text();
    in.delivery = m_delivery;
    return in;
}

void SellPage::updatePreview()
{
    m_previewOk = false;
    m_preview = Sale();
    if (m_lines.isEmpty()) {
        showTotals();
        return;
    }
    try {
        SaleInput in = input();
        if (m_exchange) {
            // What comes back pays toward the new sale, up to its total.
            SaleInput priced = in;
            priced.payments.clear();
            const qint64 total = m_services.sales.preview(priced).total;
            in.exchangeCredit = qMin(m_returnPreview.value - m_returnPreview.reducesOwed, total);
            if (in.customerId == 0)
                in.customerId = m_return.customerId;
        }
        m_preview = m_services.sales.preview(in);
        m_previewOk = true;
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
    showTotals();
}

void SellPage::showTotals()
{
    const Currency home = m_services.currencies.home();
    const Sale &p = m_preview;
    m_reasonRow->setVisible(m_previewOk && p.needsBelowZeroReason);
    m_changeRow->setVisible(m_changeCurrency->count() > 1);
    if (!m_previewOk) {
        m_total->setText(formatAmount(0, home.decimals));
        m_breakdown->setText(m_lines.isEmpty() ? T("sell.emptyHint") : QString());
        m_remainingTitle->clear();
        m_remaining->clear();
        return;
    }
    m_total->setText(formatMoney(p.total, home));
    QStringList lines;
    if (p.deliveryFee > 0)
        lines << T("sell.deliveryFee").arg(formatAmount(p.deliveryFee, home.decimals));
    if (p.lineDiscounts + p.saleDiscount > 0)
        lines << T("sell.discounts").arg(formatAmount(p.goodsTotal, home.decimals),
                                         formatAmount(p.lineDiscounts + p.saleDiscount, home.decimals));
    if (p.exchangeCredit > 0)
        lines << T("sell.returnPays").arg(formatAmount(p.exchangeCredit, home.decimals));
    if (p.creditUsed > 0)
        lines << T("sell.creditUsed").arg(formatAmount(p.creditUsed, home.decimals));
    if (!p.payments.isEmpty())
        lines << T("sell.paid").arg(formatAmount(p.paid + p.change, home.decimals));
    if (p.rounding != 0)
        lines << T("sell.rounding").arg(formatAmount(p.rounding, home.decimals));
    if (!p.warning.isEmpty())
        lines << p.warning;
    m_breakdown->setText(lines.join(QLatin1Char('\n')));
    const qint64 refund = m_exchange ? m_returnPreview.value - m_returnPreview.reducesOwed - p.exchangeCredit : 0;
    if (refund > 0 && p.remaining <= 0) {
        m_remainingTitle->setText(T("sell.toRefund"));
        m_remaining->setText(formatMoney(refund, home));
        ui::setStyleProperty(m_remaining, "kind", QStringLiteral("warning"));
    } else if (p.change > 0) {
        m_remainingTitle->setText(T("sell.change"));
        m_remaining->setText(p.changeCurrency == home.code
                                 ? formatMoney(p.change, home)
                                 : formatMoneyCode(p.changeAmount, m_services.currencies.currency(p.changeCurrency)));
        ui::setStyleProperty(m_remaining, "kind", QStringLiteral("success"));
    } else if (p.remaining > 0) {
        // FR-D6: the courier collects it, unless the delivery goes on the customer's account.
        m_remainingTitle->setText(m_delivery.wanted && !m_delivery.onAccount ? T("sell.onDelivery")
                                  : p.customerId != 0                         ? T("sell.onAccount")
                                                                              : T("sell.toPay"));
        m_remaining->setText(formatMoney(p.remaining, home));
        ui::setStyleProperty(m_remaining, "kind", QStringLiteral("danger"));
    } else {
        m_remainingTitle->setText(T("sell.toPay"));
        m_remaining->setText(formatMoney(0, home));
        ui::setStyleProperty(m_remaining, "kind", QStringLiteral("success"));
    }
}

// --- Saving ----------------------------------------------------------------------------------------------------------

void SellPage::complete()
{
    if (m_lines.isEmpty()) {
        m_message->showError(T("sales.noLines"));
        m_product->setFocus();
        return;
    }
    if (!m_amount->text().trimmed().isEmpty()) {
        addPayment();
        if (!m_amount->text().trimmed().isEmpty())
            return;
    }
    const qint64 customer = customerId();
    if (customer < 0) {
        m_message->showError(T("sell.chooseCustomer"));
        ui::focusField(this, QStringLiteral("customer"));
        return;
    }
    updatePreview();
    if (!m_previewOk)
        return;
    // Nothing paid: a walk-in pays it all with the method chosen, unless the courier collects it (FR-D6); a
    // customer's sale goes on their account, unless the courier collects it.
    const bool collectedOnDelivery = m_delivery.wanted && !m_delivery.onAccount;
    if (m_payments.isEmpty() && m_preview.remaining > 0) {
        if (customer == 0 && !collectedOnDelivery) {
            payRest();
            if (!m_previewOk || m_payments.isEmpty())
                return;
        } else if (customer != 0 && !collectedOnDelivery
                   && !ui::confirm(this, T("sell.onAccountConfirm")
                                          .arg(formatMoney(m_preview.remaining, m_services.currencies.home()),
                                               m_customer->currentText(), toStoredDate(m_preview.dueDate)))) {
            return;
        }
    }
    qint64 saleId = 0;
    try {
        SaleInput in = input();
        if (m_preview.overCreditLimit) {
            if (!ui::confirm(this, T("sell.overLimitConfirm").arg(m_preview.warning)))
                return;
            in.overLimitConfirmed = true;
        }
        bool done = false;
        if (m_exchange) {
            ReturnInput r = m_return;
            if (in.customerId == 0)
                in.customerId = r.customerId;
            done = runWithApprovals(
                this, m_services, [&]() { m_services.returns.exchange(r, in, &saleId); },
                [&](const QString &action, qint64 id) {
                    if (action == QLatin1String("return"))
                        r.approvalIds << id;
                    else
                        in.approvalIds << id;
                });
        } else {
            done = runWithApprovals(
                this, m_services, [&]() { saleId = m_services.sales.post(in); },
                [&](const QString &, qint64 id) { in.approvalIds << id; });
        }
        if (!done) {
            m_message->showWarning(T("sell.notApproved"));
            return;
        }
    } catch (const Error &e) {
        m_message->showError(e, this);
        return;
    }
    m_lastSale = saleId;
    const Sale s = m_services.sales.saleForReturn(saleId);
    const Currency home = m_services.currencies.home();
    QString text = T("sell.saved").arg(s.number, formatMoney(s.total, home));
    if (s.change > 0)
        text += QLatin1Char(' ')
                + T("sell.giveChange")
                      .arg(s.changeCurrency == home.code
                               ? formatMoney(s.change, home)
                               : formatMoneyCode(s.changeAmount, m_services.currencies.currency(s.changeCurrency)));
    if (s.outstanding > 0 && s.delivery.id != 0 && !s.delivery.onAccount)
        text += QLatin1Char(' ') + T("sell.savedOnDelivery").arg(formatMoney(s.outstanding, home));
    else if (s.outstanding > 0)
        text += QLatin1Char(' ') + T("sell.savedOnAccount").arg(formatMoney(s.outstanding, home), toStoredDate(s.dueDate));
    // What the bill dialog says beside the sale itself (FR-S15).
    QStringList billNotes;
    if (m_exchange) {
        const qint64 refunded = m_returnPreview.value - m_returnPreview.reducesOwed - s.exchangeCredit;
        // FR-S12: what is left is refunded, or kept as credit when the return said so.
        if (refunded > 0) {
            const QString refundText =
                (m_return.keepAsCredit ? T("sell.keptAsCredit") : T("sell.giveRefund")).arg(formatMoney(refunded, home));
            text += QLatin1Char(' ') + refundText;
            billNotes << refundText;
        }
    }
    clearSale();
    m_message->showOk(text);
    emit saleSaved(saleId);
    if (m_services.printSettings.receipt().printAfterSale) {
        QString error;
        if (!ui::printReceipt(m_services, saleId, &error)) {
            m_message->showWarning(text + QLatin1Char(' ') + error);
            billNotes << error;
        }
    }
    // D17: the bill follows every sale; closing it goes back to the product box for the next one.
    showBill(m_services, saleId, billNotes, this, [this]() { m_product->setFocus(); });
}

void SellPage::clearSale()
{
    m_lines.clear();
    m_payments.clear();
    m_exchange = false;
    m_return = ReturnInput();
    m_returnPreview = CustomerReturn();
    m_exchangeBar->hide();
    m_heading->setText(T("pages.sell"));
    showLines();
    showPayments();
    m_saleDiscount->clear();
    m_note->clear();
    m_reason->clear();
    m_amount->clear();
    m_date->setMaximumDate(m_services.clock.today());
    m_date->setDate(m_services.clock.today());
    const bool blocked = m_customer->blockSignals(true);
    m_customer->setCurrentIndex(0);
    m_customer->setEditText(m_customer->itemText(0));
    m_customer->blockSignals(blocked);
    m_method->setCurrentIndex(0);
    m_changeCurrency->setCurrentIndex(0);
    m_delivery = DeliveryInput();
    m_eshopOrder->clear();
    const bool channelBlocked = m_channel->blockSignals(true);
    m_channel->setCurrentIndex(0);
    m_channel->blockSignals(channelBlocked);
    m_eshopOrder->setVisible(false);
    showDelivery();
    for (QWidget *w : findChildren<QWidget *>())
        ui::markField(w, false);
    customerChanged();
    m_product->clearProduct();
    m_product->setFocus();
}

void SellPage::newSale()
{
    if ((!m_lines.isEmpty() || m_exchange) && !ui::confirm(this, T("sell.discardConfirm")))
        return;
    clearSale();
    m_message->clearMessage();
}

void SellPage::printLast()
{
    if (m_lastSale == 0) {
        m_message->showError(T("sell.noLastSale"));
        return;
    }
    QString error;
    if (ui::printReceipt(m_services, m_lastSale, &error))
        m_message->showOk(T("sell.printed"));
    else
        m_message->showError(error);
}

void SellPage::saveLastPdf()
{
    if (m_lastSale == 0) {
        m_message->showError(T("sell.noLastSale"));
        return;
    }
    const QString number = m_services.sales.saleForReturn(m_lastSale).number;
    const QString path = ui::askPdfPath(this, number + QStringLiteral(".pdf"));
    if (path.isEmpty())
        return;
    QString error;
    if (ui::saveReceiptPdf(m_services, m_lastSale, path, &error))
        m_message->showOk(T("printing.pdfSaved").arg(path));
    else
        m_message->showError(error);
}

// --- Exchanges -------------------------------------------------------------------------------------------------------

void SellPage::startExchange(const ReturnInput &input)
{
    CustomerReturn preview;
    try {
        preview = m_services.returns.preview(input);
    } catch (const Error &e) {
        m_message->showError(e.message());
        return;
    }
    clearSale();
    m_exchange = true;
    m_return = input;
    m_returnPreview = preview;
    const Currency home = m_services.currencies.home();
    const qint64 available = preview.value - preview.reducesOwed;
    QStringList items;
    for (const ReturnLine &l : preview.lines)
        items << QStringLiteral("%1 %2 %3").arg(formatQuantity(l.quantity), l.unitSymbol, l.productName);
    QString text = T("sell.exchangeText").arg(items.join(QStringLiteral(", ")), formatMoney(available, home));
    if (preview.reducesOwed > 0)
        text += QLatin1Char(' ') + T("sell.exchangeOwed").arg(formatMoney(preview.reducesOwed, home));
    if (input.keepAsCredit)
        text += QLatin1Char(' ') + T("sell.exchangeKeepsCredit");
    m_exchangeText->setText(text);
    m_exchangeBar->show();
    m_heading->setText(T("sell.exchangeHeading"));
    if (input.customerId != 0 || preview.customerId != 0)
        setCustomer(preview.customerId != 0 ? preview.customerId : input.customerId);
    updatePreview();
    m_message->showOk(T("sell.exchangeStarted"));
    m_product->setFocus();
}

void SellPage::cancelExchange()
{
    if (!m_exchange)
        return;
    clearSale();
    m_message->showOk(T("sell.exchangeCancelled"));
}

// --- Damaged goods -----------------------------------------------------------------------------------------------

DamagedGoodsDialog::DamagedGoodsDialog(Services &services, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
{
    setWindowTitle(T("sell.damagedTitle"));
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("reports"));
    ui::setUpTable(m_table, {T("sell.damagedReport"), T("sell.product"), T("sell.damagedLeft"), T("sell.price")});
    ui::stretchColumn(m_table, 1);
    const Currency home = services.currencies.home();
    QList<DamageReport> onSale;
    for (const DamageReport &d : services.damage.reports(false)) {
        if (d.status == DamageStatus::ForSale && d.quantityLeft > 0)
            onSale << d;
    }
    m_table->setRowCount(onSale.size());
    for (int i = 0; i < onSale.size(); ++i) {
        const DamageReport &d = onSale.at(i);
        ui::setCell(m_table, i, 0, d.number);
        ui::setRowId(m_table, i, d.id);
        ui::setCell(m_table, i, 1, d.productName);
        ui::setCell(m_table, i, 2, QStringLiteral("%1 %2").arg(formatQuantity(d.quantityLeft), d.unitSymbol), true);
        ui::setCell(m_table, i, 3, formatAmount(d.salePrice, home.decimals), true);
    }
    if (!onSale.isEmpty())
        m_table->selectRow(0);
    m_howMany = new ui::QuantityEdit(3, this);
    m_howMany->setObjectName(QStringLiteral("quantity"));
    m_howMany->setQuantity(kQuantityOne);
    m_howMany->setMaximumWidth(100);
    m_message = new ui::MessageLine(this);
    if (onSale.isEmpty())
        m_message->showWarning(T("sell.noDamaged"));
    auto *cancel = ui::button(T("common.cancel"), QStringLiteral("close"), this);
    auto *add = ui::button(T("sell.addDamaged"), QStringLiteral("addDamaged"), this);
    add->setDefault(true);
    auto *row = new QHBoxLayout;
    row->addWidget(ui::plainLabel(T("sell.quantity"), this));
    row->addWidget(m_howMany);
    row->addStretch();
    row->addWidget(cancel);
    row->addWidget(add);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(ui::titleLabel(T("sell.damagedTitle"), this));
    layout->addWidget(m_table, 1);
    layout->addWidget(m_message);
    layout->addLayout(row);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(add, &QPushButton::clicked, this, &DamagedGoodsDialog::choose);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &DamagedGoodsDialog::choose);
    resize(620, 360);
}

void DamagedGoodsDialog::choose()
{
    m_reportId = ui::selectedRowId(m_table);
    if (m_reportId == 0) {
        m_message->showError(T("sell.chooseDamaged"));
        return;
    }
    if (!m_howMany->quantity(&m_quantity) || m_quantity <= 0) {
        m_message->showError(T("stock.quantityMissing"));
        return;
    }
    accept();
}

} // namespace sm

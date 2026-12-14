#include "purchasingpage.h"

#include "error.h"
#include "goodslines.h"
#include "payablestabs.h"
#include "productpicker.h"
#include "quantity.h"
#include "reportview.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

void fillLocations(QComboBox *combo, Services &services)
{
    const qint64 keep = combo->currentData().toLongLong();
    combo->clear();
    for (const Location &l : services.lists.locations(true)) {
        if (l.kind != LocationKind::Damaged)
            combo->addItem(l.name, l.id);
    }
    combo->setCurrentIndex(qMax(0, ui::indexOfData(combo, keep)));
}

void fillCurrencies(QComboBox *combo, Services &services)
{
    const QString keep = combo->currentData().toString();
    const bool blocked = combo->blockSignals(true);
    combo->clear();
    for (const Currency &c : services.currencies.currencies(true))
        combo->addItem(c.code, c.code);
    combo->setCurrentIndex(qMax(0, ui::indexOfData(combo, keep)));
    combo->blockSignals(blocked);
}

// The lines still to come on an order, as lines to receive: in whole packs where they divide, otherwise in units.
QList<GoodsLineInput> outstandingLines(const PurchaseOrder &o)
{
    QList<GoodsLineInput> lines;
    for (const OrderLine &l : o.lines) {
        const qint64 left = l.outstanding();
        if (left <= 0)
            continue;
        GoodsLineInput in;
        in.productId = l.productId;
        in.orderLineId = l.id;
        if ((left * kQuantityOne) % l.packSize == 0) {
            in.packSize = l.packSize;
            in.packs = left * kQuantityOne / l.packSize;
            in.packPrice = l.packPrice;
        } else {
            in.packSize = kQuantityOne;
            in.packs = left;
            in.packPrice = mulDiv(l.packPrice, kQuantityOne, l.packSize);
        }
        lines.append(in);
    }
    return lines;
}

// A quick product for goods that aren't in the list yet (FR-P4): code, name, unit and selling price. Returns its id,
// or 0 if cancelled.
qint64 askNewProduct(Services &services, QWidget *parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(T("receive.newProductTitle"));
    auto *code = new QLineEdit(services.products.nextCode(), &dialog);
    code->setObjectName(QStringLiteral("code"));
    auto *name = new QLineEdit(&dialog);
    name->setObjectName(QStringLiteral("name"));
    auto *unit = new QComboBox(&dialog);
    unit->setObjectName(QStringLiteral("unit"));
    for (const Unit &u : services.lists.units(true))
        unit->addItem(QStringLiteral("%1 (%2)").arg(u.name, u.symbol), u.id);
    auto *price = new ui::NumberEdit(services.currencies.home().decimals, &dialog);
    price->setObjectName(QStringLiteral("sellingPrice"));
    QLabel *priceSuffix = nullptr;
    QWidget *priceRow = ui::withSuffix(price, &priceSuffix, &dialog);
    priceSuffix->setText(services.currencies.homeCode());
    auto *barcode = new QLineEdit(&dialog);
    barcode->setObjectName(QStringLiteral("barcode"));
    auto *message = new ui::MessageLine(&dialog);
    auto *form = new QFormLayout;
    form->addRow(T("products.code"), code);
    form->addRow(T("products.name"), name);
    form->addRow(T("products.unit"), unit);
    form->addRow(T("products.sellingPrice"), priceRow);
    form->addRow(T("receive.barcode"), barcode);
    auto *cancel = ui::button(T("common.cancel"), QStringLiteral("cancelDialog"), &dialog);
    auto *add = ui::button(T("receive.addProduct"), QStringLiteral("addProduct"), &dialog);
    add->setDefault(true);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancel);
    buttons->addWidget(add);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addLayout(form);
    layout->addWidget(ui::hintLabel(T("receive.newProductHint"), &dialog));
    layout->addWidget(message);
    layout->addLayout(buttons);
    dialog.setMinimumWidth(420);
    qint64 id = 0;
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(add, &QPushButton::clicked, &dialog, [&]() {
        Product p;
        p.code = code->text();
        p.name = name->text();
        p.unitId = unit->currentData().toLongLong();
        qint64 selling = 0;
        if (!price->value(&selling)) {
            message->showError(T("products.priceInvalid"));
            ui::focusField(&dialog, QStringLiteral("sellingPrice"));
            return;
        }
        p.sellingPrice = selling;
        if (!barcode->text().trimmed().isEmpty())
            p.barcodes << barcode->text().trimmed();
        try {
            id = services.products.save(p);
            dialog.accept();
        } catch (const Error &e) {
            message->showError(e, &dialog);
        }
    });
    dialog.exec();
    return id;
}

} // namespace

// --- Orders -----------------------------------------------------------------------------------------------------

OrdersTab::OrdersTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    auto *listBox = new QWidget(this);
    m_supplierFilter = new QComboBox(listBox);
    m_supplierFilter->setObjectName(QStringLiteral("supplierFilter"));
    m_openOnly = new QCheckBox(T("orders.openOnly"), listBox);
    m_openOnly->setObjectName(QStringLiteral("openOnly"));
    m_openOnly->setChecked(true);
    m_table = new QTableWidget(listBox);
    m_table->setObjectName(QStringLiteral("orders"));
    ui::setUpTable(m_table, {T("orders.number"), T("orders.supplier"), T("orders.status"), T("orders.total")});
    ui::stretchColumn(m_table, 1);
    auto *newButton = ui::button(T("orders.new"), QStringLiteral("newOrder"), listBox);
    auto *lowStock = ui::button(T("orders.fromLowStock"), QStringLiteral("ordersFromLowStock"), listBox);
    auto *filterRow = new QHBoxLayout;
    filterRow->addWidget(m_supplierFilter, 1);
    filterRow->addWidget(m_openOnly);
    auto *listButtons = new QHBoxLayout;
    listButtons->addWidget(newButton);
    listButtons->addWidget(lowStock);
    listButtons->addStretch();
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->setContentsMargins(0, 0, 0, 0);
    listLayout->addLayout(filterRow);
    listLayout->addWidget(m_table, 1);
    listLayout->addLayout(listButtons);
    listBox->setFixedWidth(320);

    auto *orderBox = new QGroupBox(this);
    m_title = orderBox;
    m_supplier = new QComboBox(orderBox);
    m_supplier->setObjectName(QStringLiteral("supplier"));
    m_orderDate = ui::dateEdit(QStringLiteral("orderDate"), services.clock.today(), orderBox);
    m_expected = ui::dateEdit(QStringLiteral("expectedDate"), services.clock.today().addDays(7), orderBox);
    m_note = new QLineEdit(orderBox);
    m_note->setObjectName(QStringLiteral("note"));
    m_lines = new GoodsLinesEditor(services, orderBox);
    m_total = ui::plainLabel(QString(), orderBox);
    m_total->setObjectName(QStringLiteral("orderTotal"));
    auto *grid = new QGridLayout;
    grid->addWidget(ui::plainLabel(T("orders.supplier"), orderBox), 0, 0);
    grid->addWidget(m_supplier, 0, 1);
    grid->addWidget(ui::plainLabel(T("orders.date"), orderBox), 0, 2);
    grid->addWidget(m_orderDate, 0, 3);
    grid->addWidget(ui::plainLabel(T("orders.expected"), orderBox), 0, 4);
    grid->addWidget(m_expected, 0, 5);
    grid->addWidget(ui::plainLabel(T("orders.note"), orderBox), 1, 0);
    grid->addWidget(m_note, 1, 1, 1, 5);
    grid->setColumnStretch(1, 1);
    m_save = ui::button(T("orders.save"), QStringLiteral("saveOrder"), orderBox);
    m_send = ui::button(T("orders.send"), QStringLiteral("sendOrder"), orderBox);
    m_receive = ui::button(T("orders.receive"), QStringLiteral("receiveOrder"), orderBox);
    m_cancel = ui::button(T("orders.cancel"), QStringLiteral("cancelOrder"), orderBox);
    m_delete = ui::button(T("common.delete"), QStringLiteral("deleteOrder"), orderBox);
    m_message = new ui::MessageLine(this);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_save);
    buttons->addWidget(m_send);
    buttons->addWidget(m_receive);
    buttons->addStretch();
    buttons->addWidget(m_cancel);
    buttons->addWidget(m_delete);
    auto *orderLayout = new QVBoxLayout(orderBox);
    orderLayout->addLayout(grid);
    orderLayout->addWidget(m_lines, 1);
    auto *totalRow = new QHBoxLayout;
    ui::addPrintButtons(totalRow, this, QStringLiteral("Order"), services, m_message, [this]() -> Report {
        if (m_id == 0)
            throw Error(T("orders.printSavedOnly"));
        return m_services.reports.purchaseOrder(m_id);
    });
    totalRow->addStretch();
    totalRow->addWidget(m_total);
    orderLayout->addLayout(totalRow);
    orderLayout->addLayout(buttons);

    auto *columns = new QHBoxLayout;
    columns->addWidget(listBox);
    columns->addWidget(orderBox, 1);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_supplierFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &OrdersTab::showList);
    connect(m_openOnly, &QCheckBox::toggled, this, &OrdersTab::showList);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &OrdersTab::orderChosen);
    connect(newButton, &QPushButton::clicked, this, &OrdersTab::newOrder);
    connect(lowStock, &QPushButton::clicked, this, &OrdersTab::ordersFromLowStock);
    connect(m_supplier, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &OrdersTab::supplierChanged);
    connect(m_lines, &GoodsLinesEditor::changed, this, &OrdersTab::linesChanged);
    connect(m_lines, &GoodsLinesEditor::problem, m_message, QOverload<const QString &>::of(&ui::MessageLine::showError));
    connect(m_save, &QPushButton::clicked, this, &OrdersTab::saveOrder);
    connect(m_send, &QPushButton::clicked, this, &OrdersTab::sendOrder);
    connect(m_receive, &QPushButton::clicked, this, &OrdersTab::receiveOrder);
    connect(m_cancel, &QPushButton::clicked, this, &OrdersTab::cancelOrder);
    connect(m_delete, &QPushButton::clicked, this, &OrdersTab::deleteOrder);

    fillSupplierCombo(m_supplierFilter, services, true);
    fillSupplierCombo(m_supplier, services, false);
    newOrder();
    showList();
}

void OrdersTab::refresh()
{
    fillSupplierCombo(m_supplierFilter, m_services, true);
    const qint64 supplier = m_supplier->currentData().toLongLong();
    fillSupplierCombo(m_supplier, m_services, false);
    if (m_supplier->currentData().toLongLong() != supplier)
        supplierChanged();
    showList();
    if (m_id != 0)
        showOrder(m_id);
}

void OrdersTab::showList()
{
    const QList<PurchaseOrder> list =
        m_services.purchases.orders(m_supplierFilter->currentData().toLongLong(), m_openOnly->isChecked());
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const PurchaseOrder &o = list.at(i);
        ui::setCell(m_table, i, 0, o.number);
        ui::setRowId(m_table, i, o.id);
        ui::setCell(m_table, i, 1, o.supplierName);
        ui::setCell(m_table, i, 2, orderStatusName(o.status));
        ui::setCell(m_table, i, 3, formatAmount(o.total, m_services.currencies.currency(o.currency).decimals), true);
        if (o.status == OrderStatus::Cancelled || o.status == OrderStatus::Received)
            ui::greyRow(m_table, i);
    }
    ui::selectRowById(m_table, m_id);
    m_table->blockSignals(blocked);
}

void OrdersTab::orderChosen()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id != 0 && id != m_id)
        showOrder(id);
}

void OrdersTab::supplierChanged()
{
    const qint64 id = m_supplier->currentData().toLongLong();
    if (id == 0)
        return;
    m_lines->setSupplier(id);
    m_lines->setCurrency(m_services.suppliers.supplier(id).currency);
    linesChanged();
}

void OrdersTab::linesChanged()
{
    const qint64 supplier = m_supplier->currentData().toLongLong();
    if (supplier == 0) {
        m_total->clear();
        return;
    }
    const QString currency = m_id != 0 ? m_services.purchases.order(m_id).currency
                                       : m_services.suppliers.supplier(supplier).currency;
    m_total->setText(T("orders.totalIs").arg(formatMoneyCode(m_lines->goodsTotal(), m_services.currencies.currency(currency))));
}

void OrdersTab::newOrder()
{
    m_id = 0;
    m_table->clearSelection();
    m_title->setTitle(T("orders.newTitle"));
    m_supplier->setEnabled(true);
    m_orderDate->setEnabled(true);
    m_expected->setEnabled(true);
    m_note->setEnabled(true);
    m_orderDate->setDate(m_services.clock.today());
    m_expected->setDate(m_services.clock.today().addDays(7));
    m_note->clear();
    m_lines->setReadOnly(false);
    supplierChanged();
    m_lines->clear();
    m_save->setEnabled(true);
    m_send->setEnabled(true);
    m_receive->setEnabled(false);
    m_cancel->setEnabled(false);
    m_delete->setEnabled(false);
    m_message->clearMessage();
}

void OrdersTab::showOrder(qint64 id)
{
    PurchaseOrder o;
    try {
        o = m_services.purchases.order(id);
    } catch (const Error &e) {
        m_message->showError(e.message());
        return;
    }
    m_id = id;
    const bool draft = o.status == OrderStatus::Draft;
    const bool open = o.status == OrderStatus::Sent || o.status == OrderStatus::Partial;
    m_title->setTitle(T("orders.title").arg(o.number, o.supplierName, orderStatusName(o.status)));
    if (ui::indexOfData(m_supplier, o.supplierId) < 0)
        m_supplier->addItem(o.supplierName, o.supplierId);
    m_supplier->blockSignals(true);
    m_supplier->setCurrentIndex(ui::indexOfData(m_supplier, o.supplierId));
    m_supplier->blockSignals(false);
    m_orderDate->setDate(o.orderDate);
    m_expected->setDate(o.expectedDate.isValid() ? o.expectedDate : o.orderDate);
    m_note->setText(o.note);
    for (QWidget *w : {static_cast<QWidget *>(m_supplier), static_cast<QWidget *>(m_orderDate),
                       static_cast<QWidget *>(m_expected), static_cast<QWidget *>(m_note)})
        w->setEnabled(draft);
    m_lines->setSupplier(o.supplierId);
    m_lines->setCurrency(o.currency);
    QList<GoodsLineInput> lines;
    for (const OrderLine &l : o.lines) {
        GoodsLineInput in;
        in.productId = l.productId;
        in.packSize = l.packSize;
        in.packs = l.packs;
        in.packPrice = l.packPrice;
        lines.append(in);
    }
    m_lines->setReadOnly(!draft);
    m_lines->setLines(lines);
    m_save->setEnabled(draft);
    m_send->setEnabled(draft);
    m_receive->setEnabled(open);
    m_cancel->setEnabled(draft || open);
    m_delete->setEnabled(draft);
    ui::selectRowById(m_table, id);
}

OrderInput OrdersTab::input() const
{
    OrderInput in;
    in.supplierId = m_supplier->currentData().toLongLong();
    in.orderDate = m_orderDate->date();
    in.expectedDate = m_expected->date();
    in.note = m_note->text();
    in.lines = m_lines->lines();
    return in;
}

void OrdersTab::saveOrder()
{
    try {
        if (m_id == 0) {
            const qint64 id = m_services.purchases.createOrder(input());
            m_id = 0;
            showList();
            showOrder(id);
            m_message->showOk(T("orders.saved").arg(m_services.purchases.order(id).number));
        } else {
            m_services.purchases.updateOrder(m_id, input());
            showList();
            showOrder(m_id);
            m_message->showOk(T("common.saved"));
        }
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void OrdersTab::sendOrder()
{
    try {
        qint64 id = m_id;
        if (id == 0)
            id = m_services.purchases.createOrder(input());
        else
            m_services.purchases.updateOrder(id, input());
        m_services.purchases.sendOrder(id);
        m_id = 0;
        showList();
        showOrder(id);
        m_message->showOk(T("orders.sent").arg(m_services.purchases.order(id).number));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void OrdersTab::receiveOrder()
{
    if (m_id != 0)
        emit receiveRequested(m_id);
}

void OrdersTab::cancelOrder()
{
    if (m_id == 0)
        return;
    const PurchaseOrder o = m_services.purchases.order(m_id);
    if (!ui::confirm(this, T("orders.cancelConfirm").arg(o.number)))
        return;
    try {
        m_services.purchases.cancelOrder(m_id);
        showList();
        showOrder(m_id);
        m_message->showOk(T("orders.cancelled").arg(o.number));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void OrdersTab::deleteOrder()
{
    if (m_id == 0)
        return;
    const PurchaseOrder o = m_services.purchases.order(m_id);
    if (!ui::confirm(this, T("orders.deleteConfirm").arg(o.number)))
        return;
    try {
        m_services.purchases.deleteOrder(m_id);
        newOrder();
        showList();
        m_message->showOk(T("orders.deleted").arg(o.number));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void OrdersTab::ordersFromLowStock()
{
    try {
        const QList<qint64> made = m_services.purchases.ordersFromLowStock();
        if (made.isEmpty()) {
            m_message->showWarning(T("orders.nothingLow"));
            return;
        }
        m_openOnly->setChecked(true);
        m_id = 0;
        showList();
        showOrder(made.first());
        m_message->showOk(T("orders.madeFromLowStock", made.size()));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

// --- Receive goods ----------------------------------------------------------------------------------------------

ReceiveTab::ReceiveTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const QDate today = services.clock.today();
    m_supplier = new QComboBox(this);
    m_supplier->setObjectName(QStringLiteral("supplier"));
    m_order = new QComboBox(this);
    m_order->setObjectName(QStringLiteral("order"));
    m_order->setProperty("plainList", true);
    ui::limitComboWidth(m_order);
    m_received = ui::dateEdit(QStringLiteral("receivedDate"), today, this);
    m_invoiceNumber = new QLineEdit(this);
    m_invoiceNumber->setObjectName(QStringLiteral("invoiceNumber"));
    m_invoiceDate = ui::dateEdit(QStringLiteral("invoiceDate"), today, this);
    m_location = new QComboBox(this);
    m_location->setObjectName(QStringLiteral("location"));
    ui::limitComboWidth(m_location, 10);
    m_currency = new QComboBox(this);
    m_currency->setObjectName(QStringLiteral("currency"));
    m_currency->setProperty("plainList", true);
    m_rateLabel = ui::plainLabel(QString(), this);
    m_rate = new QLineEdit(this);
    m_rate->setObjectName(QStringLiteral("rate"));
    m_rate->setMaximumWidth(140);
    auto *head = new QGridLayout;
    head->addWidget(ui::plainLabel(T("receive.supplier"), this), 0, 0);
    head->addWidget(m_supplier, 0, 1);
    head->addWidget(ui::plainLabel(T("receive.order"), this), 0, 2);
    head->addWidget(m_order, 0, 3);
    head->addWidget(ui::plainLabel(T("receive.received"), this), 0, 4);
    head->addWidget(m_received, 0, 5);
    head->addWidget(ui::plainLabel(T("receive.invoice"), this), 1, 0);
    head->addWidget(m_invoiceNumber, 1, 1);
    head->addWidget(ui::plainLabel(T("receive.invoiceDate"), this), 1, 2);
    head->addWidget(m_invoiceDate, 1, 3);
    head->addWidget(ui::plainLabel(T("receive.into"), this), 1, 4);
    head->addWidget(m_location, 1, 5);
    auto *rateRow = new QHBoxLayout;
    rateRow->addWidget(m_currency);
    rateRow->addWidget(m_rateLabel);
    rateRow->addWidget(m_rate);
    rateRow->addStretch();
    head->addWidget(ui::plainLabel(T("receive.currency"), this), 2, 0);
    head->addLayout(rateRow, 2, 1, 1, 5);
    head->setColumnStretch(1, 2);
    head->setColumnStretch(3, 2);

    m_lines = new GoodsLinesEditor(services, this);
    m_lines->setShowPriceChanges(true);
    auto *newProductButton = ui::button(T("receive.newProduct"), QStringLiteral("newProduct"), this);

    m_discount = new ui::NumberEdit(2, this);
    m_discount->setObjectName(QStringLiteral("discount"));
    m_charges = new ui::NumberEdit(2, this);
    m_charges->setObjectName(QStringLiteral("charges"));
    m_note = new QLineEdit(this);
    m_note->setObjectName(QStringLiteral("note"));
    auto *extras = new QGridLayout;
    extras->addWidget(ui::plainLabel(T("receive.discount"), this), 0, 0);
    extras->addWidget(ui::withSuffix(m_discount, &m_discountCurrency, this), 0, 1);
    extras->addWidget(ui::plainLabel(T("receive.charges"), this), 0, 2);
    extras->addWidget(ui::withSuffix(m_charges, &m_chargesCurrency, this), 0, 3);
    extras->addWidget(ui::plainLabel(T("receive.note"), this), 1, 0);
    extras->addWidget(m_note, 1, 1, 1, 3);
    extras->addWidget(ui::hintLabel(T("receive.chargesHint"), this), 2, 0, 1, 4);

    auto *payBox = new QGroupBox(T("receive.payNow"), this);
    m_payAccount = new QComboBox(payBox);
    m_payAccount->setObjectName(QStringLiteral("payAccount"));
    m_payAmount = new ui::NumberEdit(2, payBox);
    m_payAmount->setObjectName(QStringLiteral("payAmount"));
    m_payAmount->setMaximumWidth(110);
    auto *addPay = ui::button(T("receive.addPayment"), QStringLiteral("addPayment"), payBox);
    auto *removePay = ui::button(T("receive.removePayment"), QStringLiteral("removePayment"), payBox);
    m_payments = new QTableWidget(payBox);
    m_payments->setObjectName(QStringLiteral("payments"));
    ui::setUpTable(m_payments, {T("receive.account"), T("receive.amount")});
    ui::keepOrder(m_payments);
    m_payments->setMinimumHeight(50);
    m_payments->setMaximumHeight(64);
    auto *payRow = new QHBoxLayout;
    payRow->addWidget(m_payAccount, 1);
    payRow->addWidget(ui::withSuffix(m_payAmount, &m_payCurrency, payBox));
    payRow->addWidget(addPay);
    auto *payList = new QHBoxLayout;
    payList->addWidget(m_payments, 1);
    payList->addWidget(removePay, 0, Qt::AlignTop);
    auto *payLayout = new QVBoxLayout(payBox);
    payLayout->setContentsMargins(8, 4, 8, 6);
    payLayout->addLayout(payRow);
    payLayout->addLayout(payList);

    auto *bottom = new QHBoxLayout;
    bottom->addLayout(extras, 1);
    bottom->addWidget(payBox, 1);

    m_totals = ui::plainLabel(QString(), this);
    m_totals->setObjectName(QStringLiteral("totals"));
    m_totals->setWordWrap(true);
    auto *clearButton = ui::button(T("receive.clear"), QStringLiteral("clearPurchase"), this);
    auto *post = ui::button(T("receive.post"), QStringLiteral("postPurchase"), this);
    auto *actions = new QHBoxLayout;
    actions->addWidget(newProductButton);
    actions->addWidget(m_totals, 1);
    actions->addWidget(clearButton);
    actions->addWidget(post);

    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(head);
    layout->addWidget(m_lines, 1);
    layout->addLayout(bottom);
    layout->addLayout(actions);
    layout->addWidget(m_message);

    connect(m_supplier, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ReceiveTab::supplierChanged);
    connect(m_order, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ReceiveTab::orderChanged);
    connect(m_currency, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ReceiveTab::currencyChanged);
    connect(m_invoiceDate, &QDateEdit::dateChanged, this, [this]() {
        if (!m_rate->isModified())
            currencyChanged();
    });
    // An invoice is never dated after the goods arrived.
    connect(m_received, &QDateEdit::dateChanged, this, [this](const QDate &date) {
        if (m_invoiceDate->date() > date)
            m_invoiceDate->setDate(date);
    });
    connect(m_rate, &QLineEdit::textEdited, this, &ReceiveTab::updatePreview);
    connect(m_discount, &ui::NumberEdit::valueEdited, this, &ReceiveTab::updatePreview);
    connect(m_charges, &ui::NumberEdit::valueEdited, this, &ReceiveTab::updatePreview);
    connect(m_lines, &GoodsLinesEditor::changed, this, &ReceiveTab::updatePreview);
    connect(m_lines, &GoodsLinesEditor::problem, m_message, QOverload<const QString &>::of(&ui::MessageLine::showError));
    connect(m_payAccount, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ReceiveTab::payAccountChanged);
    connect(m_payAmount, &QLineEdit::returnPressed, this, &ReceiveTab::addPayment);
    connect(addPay, &QPushButton::clicked, this, &ReceiveTab::addPayment);
    connect(removePay, &QPushButton::clicked, this, &ReceiveTab::removePayment);
    connect(newProductButton, &QPushButton::clicked, this, &ReceiveTab::newProduct);
    connect(clearButton, &QPushButton::clicked, this, &ReceiveTab::newPurchase);
    connect(post, &QPushButton::clicked, this, &ReceiveTab::postPurchase);

    refresh();
    supplierChanged();
}

void ReceiveTab::refresh()
{
    const qint64 supplier = m_supplier->currentData().toLongLong();
    fillSupplierCombo(m_supplier, m_services, false);
    fillLocations(m_location, m_services);
    fillCurrencies(m_currency, m_services);
    fillAccountCombo(m_payAccount, m_services);
    payAccountChanged();
    if (m_supplier->currentData().toLongLong() != supplier)
        supplierChanged();
    else
        fillOrders();
}

void ReceiveTab::fillOrders()
{
    const qint64 keep = m_order->currentData().toLongLong();
    const bool blocked = m_order->blockSignals(true);
    m_order->clear();
    m_order->addItem(T("receive.noOrder"), qint64(0));
    const qint64 supplier = m_supplier->currentData().toLongLong();
    if (supplier != 0) {
        for (const PurchaseOrder &o : m_services.purchases.orders(supplier, true)) {
            if (o.status == OrderStatus::Sent || o.status == OrderStatus::Partial)
                m_order->addItem(QStringLiteral("%1 (%2)").arg(o.number, toStoredDate(o.orderDate)), o.id);
        }
    }
    m_order->setCurrentIndex(qMax(0, ui::indexOfData(m_order, keep)));
    m_order->blockSignals(blocked);
}

void ReceiveTab::supplierChanged()
{
    const qint64 id = m_supplier->currentData().toLongLong();
    fillOrders();
    m_order->setCurrentIndex(0);
    if (id == 0) {
        updatePreview();
        return;
    }
    const Supplier s = m_services.suppliers.supplier(id);
    m_lines->setSupplier(id);
    const int index = ui::indexOfData(m_currency, s.currency);
    if (index >= 0 && index != m_currency->currentIndex())
        m_currency->setCurrentIndex(index);
    else
        currencyChanged();
}

void ReceiveTab::orderChanged()
{
    const qint64 id = m_order->currentData().toLongLong();
    if (id == 0) {
        // Lines that came from an order go with it.
        QList<GoodsLineInput> kept;
        for (const GoodsLineInput &l : m_lines->lines()) {
            if (l.orderLineId == 0)
                kept.append(l);
        }
        m_lines->setLines(kept);
        return;
    }
    const PurchaseOrder o = m_services.purchases.order(id);
    const int index = ui::indexOfData(m_currency, o.currency);
    if (index >= 0)
        m_currency->setCurrentIndex(index);
    m_lines->setLines(outstandingLines(o));
    m_message->showOk(T("receive.orderLoaded").arg(o.number));
}

void ReceiveTab::loadOrder(qint64 orderId)
{
    const PurchaseOrder o = m_services.purchases.order(orderId);
    newPurchase();
    if (ui::indexOfData(m_supplier, o.supplierId) < 0)
        return;
    m_supplier->setCurrentIndex(ui::indexOfData(m_supplier, o.supplierId));
    fillOrders();
    const int index = ui::indexOfData(m_order, orderId);
    if (index >= 0) {
        m_order->setCurrentIndex(index);
        orderChanged();
    }
    m_invoiceNumber->setFocus();
}

void ReceiveTab::currencyChanged()
{
    const QString code = m_currency->currentData().toString();
    if (code.isEmpty())
        return;
    const Currency c = m_services.currencies.currency(code);
    const QString home = m_services.currencies.homeCode();
    m_lines->setCurrency(code);
    for (ui::NumberEdit *box : {m_discount, m_charges})
        box->setDecimals(c.decimals);
    m_discountCurrency->setText(code);
    m_chargesCurrency->setText(code);
    const bool foreign = code != home;
    m_rateLabel->setVisible(foreign);
    m_rate->setVisible(foreign);
    m_rateLabel->setText(T("receive.rate").arg(code, home));
    qint64 rate = 0;
    if (foreign && m_services.currencies.rateOn(code, m_invoiceDate->date(), &rate))
        m_rate->setText(formatRate(rate));
    else
        m_rate->clear();
    m_rate->setModified(false);
    updatePreview();
}

PurchaseInput ReceiveTab::input(bool *ok)
{
    *ok = true;
    PurchaseInput in;
    in.supplierId = m_supplier->currentData().toLongLong();
    in.orderId = m_order->currentData().toLongLong();
    in.receivedDate = m_received->date();
    in.invoiceNumber = m_invoiceNumber->text();
    in.invoiceDate = m_invoiceDate->date();
    in.currency = m_currency->currentData().toString();
    in.locationId = m_location->currentData().toLongLong();
    in.note = m_note->text();
    in.lines = m_lines->lines();
    in.payments = m_paymentList;
    if (in.currency != m_services.currencies.homeCode() && !m_rate->text().trimmed().isEmpty()
        && (!parseRate(m_rate->text(), &in.rate) || in.rate <= 0)) {
        *ok = false;
        m_message->showError(T("rates.rateInvalid"));
        ui::focusField(this, QStringLiteral("rate"));
        return in;
    }
    if (!m_discount->value(&in.discount)) {
        *ok = false;
        m_message->showError(T("products.priceInvalid"));
        ui::focusField(this, QStringLiteral("discount"));
        return in;
    }
    if (!m_charges->value(&in.charges)) {
        *ok = false;
        m_message->showError(T("products.priceInvalid"));
        ui::focusField(this, QStringLiteral("charges"));
    }
    return in;
}

void ReceiveTab::updatePreview()
{
    if (m_lines->count() == 0 || m_supplier->currentData().toLongLong() == 0) {
        m_totals->setText(T("receive.addLines"));
        return;
    }
    PurchaseInput in;
    in.supplierId = m_supplier->currentData().toLongLong();
    in.receivedDate = m_received->date();
    in.invoiceDate = m_invoiceDate->date();
    in.currency = m_currency->currentData().toString();
    in.lines = m_lines->lines();
    if (!m_rate->isHidden() && !parseRate(m_rate->text(), &in.rate))
        in.rate = 0;
    m_discount->value(&in.discount);
    m_charges->value(&in.charges);
    try {
        const Purchase p = m_services.purchases.preview(in);
        const Currency c = m_services.currencies.currency(p.currency);
        QString text = T("receive.totalsLine")
                           .arg(formatAmount(p.goodsTotal, c.decimals), formatAmount(p.discount, c.decimals),
                                formatAmount(p.charges, c.decimals), formatMoneyCode(p.total, c));
        if (p.currency != m_services.currencies.homeCode())
            text += QLatin1Char(' ') + T("receive.homeTotal").arg(formatMoneyCode(p.homeTotal, m_services.currencies.home()));
        text += QLatin1Char(' ') + T("receive.dueOn").arg(toStoredDate(p.dueDate));
        m_totals->setText(text);
        m_lines->showPreview(p);
    } catch (const Error &e) {
        m_totals->setText(e.message());
        m_lines->clearPreview();
    }
}

void ReceiveTab::payAccountChanged()
{
    const qint64 id = m_payAccount->currentData().toLongLong();
    if (id == 0)
        return;
    const Currency c = m_services.currencies.currency(m_services.money.account(id).currency);
    m_payCurrency->setText(c.code);
    m_payAmount->setDecimals(c.decimals);
}

void ReceiveTab::addPayment()
{
    const qint64 account = m_payAccount->currentData().toLongLong();
    qint64 amount = 0;
    if (account == 0 || !m_payAmount->value(&amount, false) || amount <= 0) {
        m_message->showError(T("payables.amountMissing"));
        ui::focusField(this, QStringLiteral("payAmount"));
        return;
    }
    SupplierPaymentInput p;
    p.accountId = account;
    p.accountAmount = amount;
    m_paymentList.append(p);
    m_payAmount->clear();
    ui::markField(m_payAmount, false);
    showPayments();
}

void ReceiveTab::removePayment()
{
    const int row = m_payments->currentRow();
    if (row < 0 || row >= m_paymentList.size()) {
        m_message->showError(T("receive.choosePayment"));
        return;
    }
    m_paymentList.removeAt(row);
    showPayments();
}

void ReceiveTab::showPayments()
{
    m_payments->setRowCount(m_paymentList.size());
    for (int i = 0; i < m_paymentList.size(); ++i) {
        const MoneyAccount a = m_services.money.account(m_paymentList.at(i).accountId);
        ui::setCell(m_payments, i, 0, a.name);
        ui::setCell(m_payments, i, 1,
                    formatMoneyCode(m_paymentList.at(i).accountAmount, m_services.currencies.currency(a.currency)), true);
    }
    m_payments->resizeColumnsToContents();
    m_payments->horizontalHeader()->setStretchLastSection(true);
}

void ReceiveTab::newProduct()
{
    const qint64 id = askNewProduct(m_services, this);
    if (id == 0)
        return;
    m_message->showOk(T("receive.productAdded").arg(m_services.products.product(id).name));
    auto *picker = findChild<ui::ProductPicker *>(QStringLiteral("lineProduct"));
    if (picker) {
        picker->setProductId(id);
        emit picker->productChosen(id);
    }
}

void ReceiveTab::newPurchase()
{
    m_order->setCurrentIndex(0);
    m_invoiceNumber->clear();
    m_received->setDate(m_services.clock.today());
    m_invoiceDate->setDate(m_services.clock.today());
    m_discount->clear();
    m_charges->clear();
    m_note->clear();
    m_paymentList.clear();
    showPayments();
    m_lines->clear();
    for (QWidget *w : findChildren<QWidget *>())
        ui::markField(w, false);
    currencyChanged();
    m_message->clearMessage();
}

void ReceiveTab::postPurchase()
{
    bool ok = false;
    const PurchaseInput in = input(&ok);
    if (!ok)
        return;
    if (in.supplierId == 0) {
        m_message->showError(T("receive.chooseSupplier"));
        ui::focusField(this, QStringLiteral("supplier"));
        return;
    }
    try {
        const Purchase preview = m_services.purchases.preview(in);
        const qint64 id = m_services.purchases.post(in);
        const Purchase p = m_services.purchases.purchase(id);
        const Currency c = m_services.currencies.currency(p.currency);
        QString done = T("receive.posted").arg(p.number);
        done += QLatin1Char(' ') + (p.outstanding > 0 ? T("receive.stillOwed").arg(formatMoneyCode(p.outstanding, c),
                                                                                   toStoredDate(p.dueDate))
                                                      : T("receive.paidInFull"));
        QStringList changes;
        for (const PurchaseLine &l : preview.lines) {
            if (l.hasPriceChange)
                changes << QStringLiteral("%1 %2%3").arg(l.productName, l.priceChange > 0 ? QStringLiteral("+") : QString(),
                                                         formatPercent(l.priceChange));
        }
        newPurchase();
        fillOrders();
        if (changes.isEmpty())
            m_message->showOk(done);
        else
            m_message->showWarning(done + QLatin1Char(' ') + T("receive.pricesChanged").arg(changes.join(QStringLiteral(", "))));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Purchases --------------------------------------------------------------------------------------------------

PurchasesTab::PurchasesTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const QDate today = services.clock.today();
    m_supplier = new QComboBox(this);
    m_supplier->setObjectName(QStringLiteral("supplierFilter"));
    m_from = ui::dateEdit(QStringLiteral("from"), today.addMonths(-3), this);
    m_to = ui::dateEdit(QStringLiteral("to"), today, this);
    m_owedOnly = new QCheckBox(T("purchaseList.owedOnly"), this);
    m_owedOnly->setObjectName(QStringLiteral("owedOnly"));
    auto *filters = new QHBoxLayout;
    filters->addWidget(m_supplier, 1);
    filters->addWidget(ui::plainLabel(T("movements.from"), this));
    filters->addWidget(m_from);
    filters->addWidget(ui::plainLabel(T("movements.to"), this));
    filters->addWidget(m_to);
    filters->addWidget(m_owedOnly);
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("purchases"));
    ui::setUpTable(m_table, {T("purchaseList.number"), T("purchaseList.received"), T("purchaseList.supplier"),
                             T("purchaseList.invoice"), T("purchaseList.total"), T("purchaseList.owed"),
                             T("purchaseList.status")});
    ui::setSortReload(m_table, [this]() { refresh(); });
    m_info = ui::plainLabel(QString(), this);
    m_info->setObjectName(QStringLiteral("purchaseInfo"));
    m_info->setWordWrap(true);
    m_lines = new QTableWidget(this);
    m_lines->setObjectName(QStringLiteral("purchaseLines"));
    ui::setUpTable(m_lines, {T("goodsLines.product"), T("goodsLines.packs"), T("goodsLines.quantity"),
                             T("goodsLines.price"), T("goodsLines.total"), T("purchaseList.discount"),
                             T("purchaseList.charges"), T("purchaseList.cost"), T("purchaseList.returned")});
    m_lines->setMinimumHeight(100);
    m_return = ui::button(T("purchaseList.returnGoods"), QStringLiteral("returnGoods"), this);
    m_pay = ui::button(T("purchaseList.pay"), QStringLiteral("payPurchase"), this);
    m_labels = ui::button(T("purchaseList.labels"), QStringLiteral("purchaseLabels"), this);
    m_reason = new QLineEdit(this);
    m_reason->setObjectName(QStringLiteral("reason"));
    m_reason->setPlaceholderText(T("purchaseList.reasonPlaceholder"));
    m_reverse = ui::button(T("purchaseList.reverse"), QStringLiteral("reversePurchase"), this);
    auto *actions = new QHBoxLayout;
    actions->addWidget(m_return);
    actions->addWidget(m_pay);
    actions->addWidget(m_labels);
    actions->addSpacing(20);
    actions->addWidget(m_reason, 1);
    actions->addWidget(m_reverse);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(filters);
    layout->addWidget(m_table, 3);
    layout->addWidget(m_info);
    layout->addWidget(m_lines, 2);
    layout->addLayout(actions);
    layout->addWidget(ui::hintLabel(T("purchaseList.reverseHint"), this));
    layout->addWidget(m_message);

    connect(m_supplier, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PurchasesTab::refresh);
    connect(m_from, &QDateEdit::dateChanged, this, &PurchasesTab::refresh);
    connect(m_to, &QDateEdit::dateChanged, this, &PurchasesTab::refresh);
    connect(m_owedOnly, &QCheckBox::toggled, this, &PurchasesTab::refresh);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &PurchasesTab::purchaseChosen);
    connect(m_return, &QPushButton::clicked, this, &PurchasesTab::returnGoods);
    connect(m_pay, &QPushButton::clicked, this, &PurchasesTab::pay);
    connect(m_labels, &QPushButton::clicked, this, [this]() {
        if (m_id != 0)
            emit labelsRequested(m_id);
    });
    connect(m_reverse, &QPushButton::clicked, this, &PurchasesTab::reversePurchase);
    refresh();
}

void PurchasesTab::refresh()
{
    fillSupplierCombo(m_supplier, m_services, true);
    PurchaseFilter f;
    f.supplierId = m_supplier->currentData().toLongLong();
    f.from = m_from->date();
    f.to = m_to->date();
    f.openOnly = m_owedOnly->isChecked();
    f.order = ui::listOrder(m_table, {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("supplier"),
                                      QStringLiteral("invoice"), QStringLiteral("total"), QStringLiteral("owed"),
                                      QStringLiteral("status")});
    const QList<Purchase> list = m_services.purchases.purchases(f);
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const Purchase &p = list.at(i);
        const Currency c = m_services.currencies.currency(p.currency);
        ui::setCell(m_table, i, 0, p.number);
        ui::setRowId(m_table, i, p.id);
        ui::setCell(m_table, i, 1, toStoredDate(p.receivedDate));
        ui::setCell(m_table, i, 2, p.supplierName);
        ui::setCell(m_table, i, 3, p.invoiceNumber);
        ui::setCell(m_table, i, 4, formatMoneyCode(p.total, c), true);
        ui::setSortValue(m_table, i, 4, p.homeTotal);
        ui::setCell(m_table, i, 5, p.reversed ? QString() : formatAmount(p.outstanding, c.decimals), true);
        ui::setCell(m_table, i, 6, p.reversed ? T("purchaseList.reversed")
                                   : p.outstanding == 0 ? T("purchaseList.paid")
                                   : p.dueDate < m_services.clock.today() ? T("purchaseList.overdue")
                                                                          : T("purchaseList.owing"));
        if (p.reversed)
            ui::greyRow(m_table, i);
        else if (p.outstanding > 0 && p.dueDate < m_services.clock.today())
            m_table->item(i, 6)->setForeground(ui::themeColor(QStringLiteral("danger")));
    }
    ui::setCutShort(m_table, list.size() >= f.limit);
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setStretchLastSection(true);
    if (!ui::selectRowById(m_table, m_id))
        m_id = 0;
    m_table->blockSignals(blocked);
    purchaseChosen();
}

void PurchasesTab::purchaseChosen()
{
    m_id = ui::selectedRowId(m_table);
    m_return->setEnabled(false);
    m_pay->setEnabled(false);
    m_labels->setEnabled(false);
    m_reverse->setEnabled(false);
    if (m_id == 0) {
        m_info->setText(T("purchaseList.chooseOne"));
        m_lines->setRowCount(0);
        return;
    }
    const Purchase p = m_services.purchases.purchase(m_id);
    const Currency c = m_services.currencies.currency(p.currency);
    QStringList info;
    info << T("purchaseList.invoiceInfo").arg(p.invoiceNumber.isEmpty() ? T("purchaseList.noInvoice") : p.invoiceNumber,
                                             toStoredDate(p.invoiceDate), toStoredDate(p.dueDate));
    if (!p.orderNumber.isEmpty())
        info << T("purchaseList.orderInfo").arg(p.orderNumber);
    if (p.currency != m_services.currencies.homeCode())
        info << T("purchaseList.rateInfo").arg(formatRate(p.rate), formatMoneyCode(p.homeTotal, m_services.currencies.home()));
    info << T("purchaseList.intoInfo").arg(m_services.lists.location(p.locationId).name);
    if (!p.note.isEmpty())
        info << p.note;
    if (p.reversed)
        info << T("purchaseList.reversedInfo").arg(p.reverseReason);
    m_info->setText(info.join(QStringLiteral(". ")) + QLatin1Char('.'));
    m_lines->setRowCount(p.lines.size());
    for (int i = 0; i < p.lines.size(); ++i) {
        const PurchaseLine &l = p.lines.at(i);
        ui::setCell(m_lines, i, 0, QStringLiteral("%1 %2").arg(l.productCode, l.productName));
        ui::setCell(m_lines, i, 1, l.packSize == kQuantityOne
                                       ? formatQuantity(l.packs)
                                       : T("purchaseList.packsOf").arg(formatQuantity(l.packs), formatQuantity(l.packSize)),
                    true);
        ui::setCell(m_lines, i, 2, QStringLiteral("%1 %2").arg(formatQuantity(l.quantity), l.unitSymbol), true);
        ui::setCell(m_lines, i, 3, formatAmount(l.packPrice, c.decimals), true);
        ui::setCell(m_lines, i, 4, formatAmount(l.lineTotal, c.decimals), true);
        ui::setCell(m_lines, i, 5, formatAmount(l.discountShare, c.decimals), true);
        ui::setCell(m_lines, i, 6, formatAmount(l.chargesShare, c.decimals), true);
        ui::setCell(m_lines, i, 7, formatAmount(l.netTotal, c.decimals), true);
        ui::setCell(m_lines, i, 8, l.returned == 0 ? QString() : formatQuantity(l.returned), true);
    }
    m_lines->resizeColumnsToContents();
    m_lines->horizontalHeader()->setStretchLastSection(true);
    m_return->setEnabled(!p.reversed);
    m_pay->setEnabled(!p.reversed && p.outstanding > 0);
    m_labels->setEnabled(!p.reversed);
    m_reverse->setEnabled(!p.reversed);
}

void PurchasesTab::returnGoods()
{
    if (m_id != 0)
        emit returnRequested(m_id);
}

void PurchasesTab::pay()
{
    if (m_id != 0)
        emit payRequested(m_id);
}

void PurchasesTab::reversePurchase()
{
    if (m_id == 0) {
        m_message->showError(T("purchaseList.chooseOne"));
        return;
    }
    const Purchase p = m_services.purchases.purchase(m_id);
    if (m_reason->text().trimmed().isEmpty()) {
        m_message->showError(T("stock.reverseReasonMissing"));
        ui::focusField(this, QStringLiteral("reason"));
        return;
    }
    if (!ui::confirm(this, T("purchaseList.reverseConfirm").arg(p.number)))
        return;
    try {
        m_services.purchases.reverse(m_id, m_reason->text());
        m_reason->clear();
        ui::markField(m_reason, false);
        refresh();
        m_message->showOk(T("purchaseList.reversedOk").arg(p.number));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- The page ---------------------------------------------------------------------------------------------------

PurchasingPage::PurchasingPage(Services &services, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("purchasingPage"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 12, 22, 10);
    layout->addWidget(ui::headingLabel(T("pages.purchasing"), this));
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("purchasingTabs"));
    auto *orders = new OrdersTab(services, m_tabs);
    m_receive = new ReceiveTab(services, m_tabs);
    auto *purchases = new PurchasesTab(services, m_tabs);
    m_returns = new SupplierReturnsTab(services, m_tabs);
    m_payments = new SupplierPaymentsTab(services, m_tabs);
    auto *due = new DueTab(services, m_tabs);
    m_tabs->addTab(orders, T("orders.tab"));
    m_tabs->addTab(m_receive, T("receive.tab"));
    m_tabs->addTab(purchases, T("purchaseList.tab"));
    m_tabs->addTab(m_returns, T("supplierReturns.tab"));
    m_tabs->addTab(m_payments, T("supplierPayments.tab"));
    m_tabs->addTab(due, T("due.tab"));
    layout->addWidget(m_tabs, 1);

    connect(m_tabs, &QTabWidget::currentChanged, this, &PurchasingPage::refresh);
    connect(orders, &OrdersTab::receiveRequested, this, [this](qint64 id) {
        m_tabs->setCurrentWidget(m_receive);
        m_receive->loadOrder(id);
    });
    connect(purchases, &PurchasesTab::returnRequested, this, [this](qint64 id) {
        m_tabs->setCurrentWidget(m_returns);
        m_returns->startFor(id);
    });
    auto payFor = [this](qint64 id) {
        m_tabs->setCurrentWidget(m_payments);
        m_payments->startFor(id);
    };
    connect(purchases, &PurchasesTab::payRequested, this, payFor);
    connect(due, &DueTab::payRequested, this, payFor);
    connect(purchases, &PurchasesTab::labelsRequested, this, &PurchasingPage::labelsRequested);
}

void PurchasingPage::refresh()
{
    if (QWidget *tab = m_tabs->currentWidget())
        QMetaObject::invokeMethod(tab, "refresh");
}

} // namespace sm

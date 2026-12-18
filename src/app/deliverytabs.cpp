#include "deliverytabs.h"

#include "accountchooser.h"
#include "error.h"
#include "money.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QPushButton>
#include <QRadioButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

QString dateText(const QDate &date)
{
    return date.isValid() ? toStoredDate(date) : QString();
}

// A walk-in's delivery has no customer (FR-D2).
QString customerText(const QString &name)
{
    return name.isEmpty() ? T("deliveriesTab.walkIn") : name;
}

// A delivery's fee as it was typed (FR-D7): in its own currency, with the home amount beside it.
QString feeText(Services &services, qint64 home, const QString &typedCurrency, qint64 typedAmount)
{
    const Currency h = services.currencies.home();
    if (typedCurrency.isEmpty() || typedCurrency == h.code)
        return formatMoney(home, h);
    return T("deliveryDialog.feeInHome")
        .arg(formatMoneyCode(typedAmount, services.currencies.currency(typedCurrency)), formatMoney(home, h));
}

} // namespace

// --- Settings > Couriers -------------------------------------------------------------------------------------------

CouriersTab::CouriersTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const Currency home = services.currencies.home();
    auto *listBox = new QGroupBox(T("couriersTab.listTitle"), this);
    m_table = new QTableWidget(listBox);
    m_table->setObjectName(QStringLiteral("couriers"));
    ui::setUpTable(m_table, {T("couriersTab.name"), T("couriersTab.company"), T("couriersTab.phone"),
                             T("couriersTab.fee"), T("couriersTab.holds"), T("couriersTab.feesOwed"),
                             T("couriersTab.status")});
    ui::stretchColumn(m_table, 0);
    auto *newButton = ui::button(T("couriersTab.new"), QStringLiteral("newCourier"), listBox);
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addWidget(m_table, 1);
    listLayout->addWidget(newButton, 0, Qt::AlignLeft);

    auto *formBox = new QGroupBox(this);
    m_formTitle = ui::titleLabel(QString(), formBox);
    m_name = new QLineEdit(formBox);
    m_name->setObjectName(QStringLiteral("name"));
    m_company = new QLineEdit(formBox);
    m_company->setObjectName(QStringLiteral("company"));
    m_phone = new QLineEdit(formBox);
    m_phone->setObjectName(QStringLiteral("phone"));
    m_fee = new ui::NumberEdit(home.decimals, formBox);
    m_fee->setObjectName(QStringLiteral("defaultFee"));
    QLabel *feeCurrency = nullptr;
    auto *form = new QFormLayout;
    form->addRow(T("couriersTab.name"), m_name);
    form->addRow(T("couriersTab.company"), m_company);
    form->addRow(T("couriersTab.phone"), m_phone);
    form->addRow(T("couriersTab.usualFee"), ui::withSuffix(m_fee, &feeCurrency, formBox));
    feeCurrency->setText(home.code);
    auto *saveButton = ui::button(T("common.save"), QStringLiteral("save"), formBox);
    m_toggle = ui::button(T("common.deactivate"), QStringLiteral("toggleActive"), formBox);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_toggle);
    buttons->addStretch();
    buttons->addWidget(saveButton);
    auto *formLayout = new QVBoxLayout(formBox);
    formLayout->addWidget(m_formTitle);
    formLayout->addLayout(form);
    formLayout->addWidget(ui::hintLabel(T("couriersTab.hint"), formBox));
    formLayout->addStretch();
    formLayout->addLayout(buttons);
    formBox->setFixedWidth(380);

    m_message = new ui::MessageLine(this);
    auto *columns = new QHBoxLayout;
    columns->addWidget(listBox, 1);
    columns->addWidget(formBox);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_table, &QTableWidget::itemSelectionChanged, this, &CouriersTab::courierChosen);
    connect(newButton, &QPushButton::clicked, this, &CouriersTab::newCourier);
    connect(saveButton, &QPushButton::clicked, this, &CouriersTab::save);
    connect(m_toggle, &QPushButton::clicked, this, &CouriersTab::toggleActive);
    refresh();
    newCourier();
}

void CouriersTab::refresh()
{
    const Currency home = m_services.currencies.home();
    const QList<Courier> list = m_services.deliveries.couriers();
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const Courier &c = list.at(i);
        ui::setCell(m_table, i, 0, c.name);
        ui::setCell(m_table, i, 1, c.company);
        ui::setCell(m_table, i, 2, c.phone);
        ui::setCell(m_table, i, 3, formatAmount(c.defaultFee, home.decimals), true);
        ui::setCell(m_table, i, 4, c.held > 0 ? formatAmount(c.held, home.decimals) : QString(), true);
        ui::setCell(m_table, i, 5, c.feesOwed != 0 ? formatAmount(c.feesOwed, home.decimals) : QString(), true);
        ui::setCell(m_table, i, 6, c.active ? T("common.active") : T("common.inactive"));
        ui::setRowId(m_table, i, c.id);
        if (!c.active)
            ui::greyRow(m_table, i);
    }
    if (m_id != 0)
        ui::selectRowById(m_table, m_id);
    m_table->blockSignals(blocked);
}

void CouriersTab::newCourier()
{
    m_id = 0;
    m_table->clearSelection();
    m_formTitle->setText(T("couriersTab.newTitle"));
    m_name->clear();
    m_company->clear();
    m_phone->clear();
    m_fee->setValue(0);
    m_toggle->hide();
    m_name->setFocus();
}

void CouriersTab::courierChosen()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id == 0)
        return;
    try {
        const Courier c = m_services.deliveries.courier(id);
        m_id = c.id;
        m_formTitle->setText(c.name);
        m_name->setText(c.name);
        m_company->setText(c.company);
        m_phone->setText(c.phone);
        m_fee->setValue(c.defaultFee);
        m_toggle->setText(c.active ? T("common.deactivate") : T("common.activate"));
        m_toggle->show();
        m_message->clearMessage();
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void CouriersTab::save()
{
    Courier c;
    c.id = m_id;
    c.name = m_name->text();
    c.company = m_company->text();
    c.phone = m_phone->text();
    if (!m_fee->value(&c.defaultFee)) {
        m_message->showError(T("couriers.feeInvalid"));
        ui::focusField(this, QStringLiteral("defaultFee"));
        return;
    }
    try {
        const bool added = m_id == 0;
        m_id = m_services.deliveries.saveCourier(c);
        refresh();
        courierChosen();
        m_message->showOk(added ? T("couriersTab.added") : T("common.saved"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void CouriersTab::toggleActive()
{
    if (m_id == 0)
        return;
    try {
        const bool active = m_services.deliveries.courier(m_id).active;
        m_services.deliveries.setCourierActive(m_id, !active);
        refresh();
        courierChosen();
        m_message->showOk(active ? T("couriersTab.deactivated") : T("couriersTab.activated"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

// --- Sales > Deliveries --------------------------------------------------------------------------------------------

DeliveriesTab::DeliveriesTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const Currency home = services.currencies.home();
    auto *listBox = new QGroupBox(T("deliveriesTab.listTitle"), this);
    m_status = new QComboBox(listBox);
    m_status->setObjectName(QStringLiteral("statusFilter"));
    m_status->setProperty("plainList", true);
    m_status->addItem(T("deliveriesTab.open"), int(DeliveryFilter::Open));
    m_status->addItem(T("deliveriesTab.all"), int(DeliveryFilter::All));
    for (DeliveryStatus s : {DeliveryStatus::Waiting, DeliveryStatus::Out, DeliveryStatus::Delivered, DeliveryStatus::Failed,
                             DeliveryStatus::Cancelled})
        m_status->addItem(deliveryStatusName(s), int(s));
    m_courierFilter = new QComboBox(listBox);
    m_courierFilter->setObjectName(QStringLiteral("courierFilter"));
    m_courierFilter->setProperty("plainList", true);
    auto *filters = new QHBoxLayout;
    filters->addWidget(ui::plainLabel(T("deliveriesTab.show"), listBox));
    filters->addWidget(m_status);
    filters->addWidget(m_courierFilter);
    filters->addStretch();
    m_table = new QTableWidget(listBox);
    m_table->setObjectName(QStringLiteral("deliveries"));
    ui::setUpTable(m_table, {T("deliveriesTab.sale"), T("deliveriesTab.date"), T("deliveriesTab.customer"),
                             T("deliveriesTab.address"), T("deliveriesTab.courier"), T("deliveriesTab.status"),
                             T("deliveriesTab.cash")});
    ui::stretchColumn(m_table, 3);
    ui::setSortReload(m_table, [this]() { showList(); });
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addLayout(filters);
    listLayout->addWidget(m_table, 1);

    auto *formBox = new QGroupBox(this);
    m_title = ui::titleLabel(T("deliveriesTab.chooseOne"), formBox);
    m_summary = ui::hintLabel(QString(), formBox);
    m_summary->setObjectName(QStringLiteral("deliverySummary"));
    m_summary->setWordWrap(true);
    m_courier = new QComboBox(formBox);
    m_courier->setObjectName(QStringLiteral("courier"));
    m_courier->setProperty("plainList", true);
    m_address = new QLineEdit(formBox);
    m_address->setObjectName(QStringLiteral("deliveryAddress"));
    m_phone = new QLineEdit(formBox);
    m_phone->setObjectName(QStringLiteral("deliveryPhone"));
    m_courierFee = new ui::NumberEdit(home.decimals, formBox);
    m_courierFee->setObjectName(QStringLiteral("courierFee"));
    m_note = new QLineEdit(formBox);
    m_note->setObjectName(QStringLiteral("deliveryNote"));
    QLabel *feeCurrency = nullptr;
    auto *form = new QFormLayout;
    form->addRow(T("deliveriesTab.courier"), m_courier);
    form->addRow(T("deliveriesTab.address"), m_address);
    form->addRow(T("deliveriesTab.phone"), m_phone);
    form->addRow(T("deliveriesTab.courierFee"), ui::withSuffix(m_courierFee, &feeCurrency, formBox));
    feeCurrency->setText(home.code);
    form->addRow(T("deliveriesTab.note"), m_note);
    m_save = ui::button(T("deliveriesTab.saveChanges"), QStringLiteral("saveDelivery"), formBox);
    m_sendOut = ui::button(T("deliveriesTab.sendOut"), QStringLiteral("sendOut"), formBox);
    m_back = ui::button(T("deliveriesTab.backToWaiting"), QStringLiteral("backToWaiting"), formBox);
    m_delivered = ui::button(T("deliveriesTab.delivered"), QStringLiteral("markDelivered"), formBox);
    auto *steps = new QGridLayout;
    steps->addWidget(m_save, 0, 0);
    steps->addWidget(m_sendOut, 0, 1);
    steps->addWidget(m_back, 1, 0);
    steps->addWidget(m_delivered, 1, 1);
    m_reason = new QLineEdit(formBox);
    m_reason->setObjectName(QStringLiteral("reason"));
    m_reason->setPlaceholderText(T("deliveriesTab.reasonPlaceholder"));
    m_keepAsCredit = new QCheckBox(T("deliveriesTab.keepAsCredit"), formBox);
    m_keepAsCredit->setObjectName(QStringLiteral("keepAsCredit"));
    m_fail = ui::button(T("deliveriesTab.failed"), QStringLiteral("failDelivery"), formBox);
    m_cancel = ui::button(T("deliveriesTab.cancel"), QStringLiteral("cancelDelivery"), formBox);
    auto *endRow = new QHBoxLayout;
    endRow->addWidget(m_keepAsCredit, 1);
    endRow->addWidget(m_cancel);
    endRow->addWidget(m_fail);
    auto *formLayout = new QVBoxLayout(formBox);
    formLayout->addWidget(m_title);
    formLayout->addWidget(m_summary);
    formLayout->addLayout(form);
    formLayout->addLayout(steps);
    formLayout->addStretch();
    formLayout->addWidget(ui::hintLabel(T("deliveriesTab.endHint"), formBox));
    formLayout->addWidget(m_reason);
    formLayout->addLayout(endRow);
    formBox->setFixedWidth(400);
    m_summary->setMaximumWidth(380);

    m_message = new ui::MessageLine(this);
    auto *columns = new QHBoxLayout;
    columns->addWidget(listBox, 1);
    columns->addWidget(formBox);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_status, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &DeliveriesTab::showList);
    connect(m_courierFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &DeliveriesTab::showList);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &DeliveriesTab::deliveryChosen);
    connect(m_save, &QPushButton::clicked, this, &DeliveriesTab::saveDelivery);
    connect(m_sendOut, &QPushButton::clicked, this, &DeliveriesTab::sendOut);
    connect(m_back, &QPushButton::clicked, this, &DeliveriesTab::backToWaiting);
    connect(m_delivered, &QPushButton::clicked, this, &DeliveriesTab::markDelivered);
    connect(m_fail, &QPushButton::clicked, this, &DeliveriesTab::failDelivery);
    connect(m_cancel, &QPushButton::clicked, this, &DeliveriesTab::cancelDelivery);
    refresh();
}

void DeliveriesTab::fillCouriers(QComboBox *combo, const QString &firstItem, qint64 keep)
{
    ui::limitComboWidth(combo, 16);
    const bool blocked = combo->blockSignals(true);
    combo->clear();
    combo->addItem(firstItem, qint64(0));
    for (const Courier &c : m_services.deliveries.couriers()) {
        if (c.active || c.id == keep)
            combo->addItem(c.name, c.id);
    }
    combo->setCurrentIndex(qMax(0, ui::indexOfData(combo, keep)));
    combo->blockSignals(blocked);
}

void DeliveriesTab::refresh()
{
    fillCouriers(m_courierFilter, T("deliveriesTab.allCouriers"), m_courierFilter->currentData().toLongLong());
    showList();
}

void DeliveriesTab::showList()
{
    const Currency home = m_services.currencies.home();
    DeliveryFilter f;
    f.status = m_status->currentData().toInt();
    f.courierId = m_courierFilter->currentData().toLongLong();
    f.order = ui::listOrder(m_table, {QStringLiteral("sale"), QStringLiteral("date"), QStringLiteral("customer"),
                                      QStringLiteral("address"), QStringLiteral("courier"), QStringLiteral("status"),
                                      QStringLiteral("cash")});
    const qint64 keep = m_delivery.id;
    m_list = m_services.deliveries.deliveries(f);
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(m_list.size());
    for (int i = 0; i < m_list.size(); ++i) {
        const Delivery &d = m_list.at(i);
        ui::setCell(m_table, i, 0, d.saleNumber);
        ui::setCell(m_table, i, 1, dateText(d.saleDate));
        ui::setCell(m_table, i, 2, customerText(d.customerName));
        ui::setCell(m_table, i, 3, d.address);
        ui::setCell(m_table, i, 4, d.courierName);
        ui::setCell(m_table, i, 5, deliveryStatusName(d.status));
        const qint64 cash = d.open() ? d.toCollect : d.collected;
        ui::setCell(m_table, i, 6, cash > 0 ? formatAmount(cash, home.decimals) : QString(), true);
        ui::setRowId(m_table, i, d.id);
        if (d.status == DeliveryStatus::Failed || d.status == DeliveryStatus::Cancelled)
            ui::greyRow(m_table, i);
    }
    ui::setCutShort(m_table, m_list.size() >= 1000);
    m_table->blockSignals(blocked);
    if (keep != 0 && ui::selectRowById(m_table, keep))
        showDelivery(keep);
    else
        showDelivery(0);
}

void DeliveriesTab::deliveryChosen()
{
    showDelivery(ui::selectedRowId(m_table));
}

void DeliveriesTab::showDelivery(qint64 id)
{
    const Currency home = m_services.currencies.home();
    m_delivery = Delivery();
    if (id != 0) {
        try {
            m_delivery = m_services.deliveries.delivery(id);
        } catch (const Error &e) {
            m_message->showError(e.message());
        }
    }
    const Delivery &d = m_delivery;
    if (d.id == 0) {
        m_title->setText(T("deliveriesTab.chooseOne"));
        m_summary->clear();
        fillCouriers(m_courier, T("deliveriesTab.noCourier"), 0);
        m_address->clear();
        m_phone->clear();
        m_courierFee->clear();
        m_note->clear();
        setButtons();
        return;
    }
    m_title->setText(T("deliveriesTab.title").arg(d.saleNumber, deliveryStatusName(d.status)));
    QStringList parts;
    // FR-D7: a free delivery, or the fee as it was typed.
    parts << (d.shopPays ? T("deliveriesTab.forCustomerFree").arg(customerText(d.customerName), formatMoney(d.saleTotal, home))
                         : T("deliveriesTab.forCustomer")
                               .arg(customerText(d.customerName), formatMoney(d.saleTotal, home),
                                    feeText(m_services, d.deliveryFee, d.feeCurrency, d.feeAmount)));
    if (!d.eshopName.isEmpty())
        parts << T("deliveriesTab.eshopOrder").arg(d.eshopName, d.eshopOrder);
    if (d.open() && d.onAccount)
        parts << T("deliveriesTab.onAccount");
    else if (d.open())
        parts << (d.toCollect > 0 ? T("deliveriesTab.toCollect").arg(formatMoney(d.toCollect, home))
                                  : T("deliveriesTab.paid"));
    else if (d.status == DeliveryStatus::Delivered && d.onAccount)
        parts << T("deliveriesTab.deliveredOnAccount").arg(dateText(d.finishedDate));
    else if (d.status == DeliveryStatus::Delivered)
        parts << T("deliveriesTab.collected").arg(formatMoney(d.collected, home), dateText(d.finishedDate),
                                                  d.handoverNumber.isEmpty() ? T("deliveriesTab.notHandedOver")
                                                                             : d.handoverNumber);
    else
        parts << T("deliveriesTab.ended").arg(d.reason, d.returnNumber);
    m_summary->setText(parts.join(QLatin1Char('\n')));
    fillCouriers(m_courier, T("deliveriesTab.noCourier"), d.courierId);
    m_address->setText(d.address);
    m_phone->setText(d.phone);
    m_courierFee->setValue(d.courierFee);
    m_note->setText(d.note);
    setButtons();
}

void DeliveriesTab::setButtons()
{
    const Delivery &d = m_delivery;
    const bool waiting = d.id != 0 && d.status == DeliveryStatus::Waiting;
    const bool out = d.id != 0 && d.status == DeliveryStatus::Out;
    for (QWidget *w : QList<QWidget *>{m_courier, m_address, m_phone, m_courierFee, m_note, m_save, m_reason,
                                       m_keepAsCredit})
        w->setEnabled(waiting || out);
    m_sendOut->setEnabled(waiting);
    m_cancel->setEnabled(waiting);
    m_back->setEnabled(out);
    m_delivered->setEnabled(out);
    m_fail->setEnabled(out);
    // What was paid can stay as credit only when something was paid at the counter, by a named customer.
    m_keepAsCredit->setVisible(d.id == 0 || (d.customerId != 0 && d.saleTotal - d.toCollect > 0));
    if (!m_keepAsCredit->isEnabled())
        m_keepAsCredit->setChecked(false);
}

void DeliveriesTab::saveDelivery()
{
    if (m_delivery.id == 0)
        return;
    DeliveryChange c;
    c.courierId = m_courier->currentData().toLongLong();
    c.address = m_address->text();
    c.phone = m_phone->text();
    c.note = m_note->text();
    if (!m_courierFee->value(&c.courierFee)) {
        m_message->showError(T("sales.deliveryFeeInvalid"));
        ui::focusField(this, QStringLiteral("courierFee"));
        return;
    }
    try {
        m_services.deliveries.change(m_delivery.id, c);
        showList();
        m_message->showOk(T("common.saved"));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void DeliveriesTab::sendOut()
{
    if (m_delivery.id == 0)
        return;
    try {
        m_services.deliveries.sendOut(m_delivery.id, m_courier->currentData().toLongLong());
        const QString number = m_delivery.saleNumber;
        showList();
        m_message->showOk(T("deliveriesTab.sentOut").arg(number, m_delivery.courierName));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void DeliveriesTab::backToWaiting()
{
    if (m_delivery.id == 0)
        return;
    try {
        m_services.deliveries.backToWaiting(m_delivery.id);
        showList();
        m_message->showOk(T("deliveriesTab.waitingAgain").arg(m_delivery.saleNumber));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void DeliveriesTab::markDelivered()
{
    if (m_delivery.id == 0)
        return;
    try {
        m_services.deliveries.markDelivered(m_delivery.id);
        showList();
        const Currency home = m_services.currencies.home();
        m_message->showOk(m_delivery.collected > 0
                              ? T("deliveriesTab.deliveredCash").arg(m_delivery.saleNumber, m_delivery.courierName,
                                                                     formatMoney(m_delivery.collected, home))
                              : T("deliveriesTab.deliveredDone").arg(m_delivery.saleNumber));
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void DeliveriesTab::failDelivery()
{
    end(true);
}

void DeliveriesTab::cancelDelivery()
{
    end(false);
}

void DeliveriesTab::end(bool failed)
{
    if (m_delivery.id == 0)
        return;
    const Delivery d = m_delivery;
    if (!ui::confirm(this, (failed ? T("deliveriesTab.failConfirm") : T("deliveriesTab.cancelConfirm")).arg(d.saleNumber)))
        return;
    DeliveryEndInput in;
    in.reason = m_reason->text();
    in.keepAsCredit = m_keepAsCredit->isChecked() && !m_keepAsCredit->isHidden();
    try {
        const qint64 returnId = failed ? m_services.deliveries.fail(d.id, in) : m_services.deliveries.cancel(d.id, in);
        const CustomerReturn r = m_services.returns.customerReturn(returnId);
        const Currency home = m_services.currencies.home();
        m_reason->clear();
        m_keepAsCredit->setChecked(false);
        showList();
        QString text = T("deliveriesTab.ended").arg(in.reason.trimmed(), r.number);
        if (r.refunded > 0)
            text += QLatin1Char(' ') + T("deliveriesTab.refund").arg(formatMoney(r.refunded, home));
        if (r.credited > 0)
            text += QLatin1Char(' ') + T("deliveriesTab.credited").arg(formatMoney(r.credited, home));
        m_message->showOk(text);
        emit changed();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Sales > Couriers' cash ----------------------------------------------------------------------------------------

CourierCashTab::CourierCashTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const Currency home = services.currencies.home();
    auto *cashBox = new QGroupBox(T("courierCash.holdTitle"), this);
    m_couriers = new QTableWidget(cashBox);
    m_couriers->setObjectName(QStringLiteral("courierCash"));
    ui::setUpTable(m_couriers, {T("courierCash.courier"), T("courierCash.holds"), T("courierCash.since")});
    ui::stretchColumn(m_couriers, 0);
    m_heldTitle = ui::plainLabel(QString(), cashBox);
    m_deliveries = new QTableWidget(cashBox);
    m_deliveries->setObjectName(QStringLiteral("heldDeliveries"));
    ui::setUpTable(m_deliveries, {T("courierCash.sale"), T("courierCash.customer"), T("courierCash.collected"),
                                  T("courierCash.fee")});
    ui::keepOrder(m_deliveries);
    ui::stretchColumn(m_deliveries, 1);
    m_deliveries->setSelectionMode(QAbstractItemView::MultiSelection);
    m_fee = new ui::NumberEdit(home.decimals, cashBox);
    m_fee->setObjectName(QStringLiteral("feeTaken"));
    m_into = new AccountChooser(services, cashBox);
    m_note = new QLineEdit(cashBox);
    m_note->setObjectName(QStringLiteral("note"));
    m_preview = ui::hintLabel(QString(), cashBox);
    m_preview->setObjectName(QStringLiteral("handoverPreview"));
    m_preview->setWordWrap(true);
    QLabel *feeCurrency = nullptr;
    auto *form = new QFormLayout;
    form->addRow(T("courierCash.feeKept"), ui::withSuffix(m_fee, &feeCurrency, cashBox));
    feeCurrency->setText(home.code);
    form->addRow(T("courierCash.into"), m_into->combo());
    form->addRow(m_into->amountLabel(), m_into->amountRow());
    form->addRow(T("courierCash.note"), m_note);
    auto *handOverButton = ui::button(T("courierCash.handOver"), QStringLiteral("saveHandover"), cashBox);
    auto *cashLayout = new QVBoxLayout(cashBox);
    cashLayout->addWidget(m_couriers, 2);
    cashLayout->addWidget(m_heldTitle);
    cashLayout->addWidget(m_deliveries, 3);
    cashLayout->addLayout(form);
    auto *handOverRow = new QHBoxLayout;
    handOverRow->addWidget(m_preview, 1);
    handOverRow->addWidget(handOverButton, 0, Qt::AlignBottom);
    cashLayout->addLayout(handOverRow);
    cashBox->setFixedWidth(440);

    auto *listBox = new QGroupBox(T("courierCash.handoversTitle"), this);
    const QDate today = services.clock.today();
    m_from = ui::dateEdit(QStringLiteral("from"), today.addDays(-30), listBox);
    m_to = ui::dateEdit(QStringLiteral("to"), today, listBox);
    auto *filters = new QHBoxLayout;
    filters->addWidget(ui::plainLabel(T("movements.from"), listBox));
    filters->addWidget(m_from);
    filters->addWidget(ui::plainLabel(T("movements.to"), listBox));
    filters->addWidget(m_to);
    filters->addStretch();
    m_handovers = new QTableWidget(listBox);
    m_handovers->setObjectName(QStringLiteral("handovers"));
    ui::setUpTable(m_handovers, {T("courierCash.number"), T("courierCash.date"), T("courierCash.courier"),
                                 T("courierCash.collected"), T("courierCash.fee"), T("courierCash.handedIn"),
                                 T("courierCash.intoDrawer")});
    ui::stretchColumn(m_handovers, 2);
    ui::setSortReload(m_handovers, [this]() { showHandovers(); });
    m_reason = new QLineEdit(listBox);
    m_reason->setObjectName(QStringLiteral("reason"));
    m_reason->setPlaceholderText(T("courierCash.reversePlaceholder"));
    auto *reverse = ui::button(T("courierCash.reverse"), QStringLiteral("reverseHandover"), listBox);
    auto *reverseRow = new QHBoxLayout;
    reverseRow->addWidget(m_reason, 1);
    reverseRow->addWidget(reverse);
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addLayout(filters);
    listLayout->addWidget(m_handovers, 1);
    listLayout->addLayout(reverseRow);
    const bool admin = services.accounts.isAdmin();
    m_reason->setVisible(admin);
    reverse->setVisible(admin);

    m_message = new ui::MessageLine(this);
    auto *columns = new QHBoxLayout;
    columns->addWidget(cashBox);
    columns->addWidget(listBox, 1);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_couriers, &QTableWidget::itemSelectionChanged, this, &CourierCashTab::courierChosen);
    connect(m_deliveries, &QTableWidget::itemSelectionChanged, this, &CourierCashTab::updateFee);
    connect(m_fee, &ui::NumberEdit::valueEdited, this, [this]() {
        m_feeTyped = true;
        updateFee();
    });
    connect(m_into, &AccountChooser::changed, this, &CourierCashTab::updateFee);
    connect(handOverButton, &QPushButton::clicked, this, &CourierCashTab::handOver);
    connect(m_from, &QDateEdit::dateChanged, this, &CourierCashTab::showHandovers);
    connect(m_to, &QDateEdit::dateChanged, this, &CourierCashTab::showHandovers);
    connect(reverse, &QPushButton::clicked, this, &CourierCashTab::reverseHandover);
    refresh();
}

void CourierCashTab::refresh()
{
    const Currency home = m_services.currencies.home();
    m_into->fill(true, m_services.money.cashDrawer(home.code));
    const qint64 keep = ui::selectedRowId(m_couriers);
    const QList<CourierCash> cash = m_services.deliveries.cashHeld();
    const bool blocked = m_couriers->blockSignals(true);
    m_couriers->setRowCount(cash.size());
    for (int i = 0; i < cash.size(); ++i) {
        const CourierCash &c = cash.at(i);
        ui::setCell(m_couriers, i, 0, c.courierName);
        ui::setCell(m_couriers, i, 1, formatAmount(c.held, home.decimals), true);
        ui::setCell(m_couriers, i, 2, dateText(c.since));
        ui::setRowId(m_couriers, i, c.courierId);
    }
    if (!ui::selectRowById(m_couriers, keep) && !cash.isEmpty())
        m_couriers->selectRow(0);
    m_couriers->blockSignals(blocked);
    courierChosen();
    showHandovers();
}

void CourierCashTab::courierChosen()
{
    const Currency home = m_services.currencies.home();
    const qint64 courier = ui::selectedRowId(m_couriers);
    m_held = courier != 0 ? m_services.deliveries.held(courier) : QList<Delivery>();
    m_owed = courier != 0 ? m_services.deliveries.feesOwed(courier) : 0;
    m_heldTitle->setText(courier == 0 ? T("courierCash.nobodyHolds")
                                      : T("courierCash.heldBy").arg(m_services.deliveries.courier(courier).name));
    const bool blocked = m_deliveries->blockSignals(true);
    m_deliveries->setRowCount(m_held.size());
    for (int i = 0; i < m_held.size(); ++i) {
        const Delivery &d = m_held.at(i);
        ui::setCell(m_deliveries, i, 0, d.saleNumber);
        ui::setCell(m_deliveries, i, 1, customerText(d.customerName));
        ui::setCell(m_deliveries, i, 2, formatAmount(d.held(), home.decimals), true);
        ui::setCell(m_deliveries, i, 3, formatAmount(d.courierFee, home.decimals), true);
        ui::setRowId(m_deliveries, i, d.id);
    }
    // All of it is handed over unless some deliveries are picked.
    m_deliveries->selectAll();
    m_deliveries->blockSignals(blocked);
    m_feeTyped = false;
    updateFee();
}

QList<qint64> CourierCashTab::chosenDeliveries() const
{
    QList<qint64> ids;
    for (int i = 0; i < m_held.size(); ++i) {
        if (m_deliveries->item(i, 0) && m_deliveries->item(i, 0)->isSelected())
            ids << m_held.at(i).id;
    }
    return ids;
}

void CourierCashTab::updateFee()
{
    const Currency home = m_services.currencies.home();
    const QList<qint64> chosen = chosenDeliveries();
    qint64 cash = 0;
    for (const Delivery &d : m_held) {
        if (chosen.contains(d.id))
            cash += d.held();
    }
    // By default they keep what the shop owes them, as far as the cash goes (FR-D5).
    if (!m_feeTyped)
        m_fee->setValue(qBound<qint64>(0, m_owed, cash));
    qint64 fee = 0;
    if (!m_fee->value(&fee) || fee > cash) {
        m_preview->setText(T("deliveries.feeTooBig").arg(formatMoney(cash, home)));
        return;
    }
    QStringList lines;
    if (m_owed > 0)
        lines << T("courierCash.feesOwed").arg(formatMoney(m_owed, home));
    if (!chosen.isEmpty()) {
        lines << T("courierCash.preview").arg(formatMoney(cash, home), formatMoney(fee, home),
                                              formatMoney(cash - fee, home));
        const QString into = m_into->preview(cash - fee, m_services.clock.today());
        if (!into.isEmpty())
            lines << into;
    }
    m_preview->setText(lines.join(QLatin1Char(' ')));
}

void CourierCashTab::handOver()
{
    const qint64 courier = ui::selectedRowId(m_couriers);
    if (courier == 0) {
        m_message->showError(T("courierCash.chooseCourier"));
        return;
    }
    HandoverInput in;
    in.courierId = courier;
    in.deliveryIds = chosenDeliveries();
    if (in.deliveryIds.isEmpty()) {
        m_message->showError(T("courierCash.chooseDeliveries"));
        return;
    }
    if (!m_fee->value(&in.feeTaken)) {
        m_message->showError(T("couriers.feeInvalid"));
        ui::focusField(this, QStringLiteral("feeTaken"));
        return;
    }
    in.accountId = m_into->accountId();
    if (!m_into->typedAmount(&in.accountAmount)) {
        m_message->showError(T("accountChooser.amountInvalid"));
        ui::focusField(this, QStringLiteral("accountAmount"));
        return;
    }
    in.note = m_note->text();
    try {
        const qint64 id = m_services.deliveries.handOver(in);
        const Handover h = m_services.deliveries.handover(id);
        m_note->clear();
        m_into->clearAmount();
        refresh();
        m_message->showOk(T("courierCash.handedOver")
                              .arg(h.number,
                                   formatMoneyCode(h.accountAmount, m_services.currencies.currency(h.accountCurrency)),
                                   h.accountName));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void CourierCashTab::showHandovers()
{
    const Currency home = m_services.currencies.home();
    const QList<Handover> list = m_services.deliveries.handovers(
        0, m_from->date(), m_to->date(),
        ui::listOrder(m_handovers, {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("courier"),
                                    QStringLiteral("collected"), QStringLiteral("fee"), QStringLiteral("handedIn"),
                                    QStringLiteral("into")}));
    QMap<QString, Currency> currencies;
    m_handovers->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const Handover &h = list.at(i);
        const QString code = h.accountCurrency.isEmpty() ? home.code : h.accountCurrency;
        if (!currencies.contains(code))
            currencies.insert(code, m_services.currencies.currency(code));
        ui::setCell(m_handovers, i, 0, h.number);
        ui::setCell(m_handovers, i, 1, dateText(h.date));
        ui::setCell(m_handovers, i, 2, h.reversed ? T("courierCash.reversedName").arg(h.courierName) : h.courierName);
        ui::setCell(m_handovers, i, 3, formatAmount(h.collected, home.decimals), true);
        ui::setCell(m_handovers, i, 4, formatAmount(h.feeTaken, home.decimals), true);
        ui::setCell(m_handovers, i, 5, formatAmount(h.handedIn(), home.decimals), true);
        // The drawer's own currency: it sorts by currency, then amount.
        ui::setCell(m_handovers, i, 6, formatMoneyCode(h.accountAmount, currencies.value(code)), true);
        ui::setSortValue(m_handovers, i, 6, code + QStringLiteral(" %1").arg(h.accountAmount, 20, 10, QLatin1Char('0')));
        m_handovers->item(i, 6)->setToolTip(h.accountName);
        ui::setRowId(m_handovers, i, h.id);
        if (h.reversed)
            ui::greyRow(m_handovers, i);
    }
    ui::setCutShort(m_handovers, list.size() >= 1000);
}

void CourierCashTab::reverseHandover()
{
    const qint64 id = ui::selectedRowId(m_handovers);
    if (id == 0) {
        m_message->showError(T("courierCash.chooseHandover"));
        return;
    }
    try {
        const Handover h = m_services.deliveries.handover(id);
        if (!ui::confirm(this, T("courierCash.reverseConfirm").arg(h.number, h.courierName)))
            return;
        m_services.deliveries.reverseHandover(id, m_reason->text());
        m_reason->clear();
        refresh();
        m_message->showOk(T("courierCash.reversed").arg(h.number));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Sales > Courier fees ------------------------------------------------------------------------------------------

CourierFeesTab::CourierFeesTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const Currency home = services.currencies.home();
    const QDate today = services.clock.today();
    const bool admin = services.accounts.isAdmin();
    auto *owedBox = new QGroupBox(T("courierFees.owedTitle"), this);
    m_owed = new QTableWidget(owedBox);
    m_owed->setObjectName(QStringLiteral("feesOwed"));
    ui::setUpTable(m_owed, {T("courierFees.courier"), T("courierFees.owed")});
    ui::stretchColumn(m_owed, 0);
    auto *owedLayout = new QVBoxLayout(owedBox);
    owedLayout->addWidget(m_owed, 1);
    owedLayout->addWidget(ui::hintLabel(T("courierFees.hint"), owedBox));

    auto *formBox = new QGroupBox(this);
    m_formTitle = ui::titleLabel(QString(), formBox);
    m_date = ui::dateEdit(QStringLiteral("date"), today, formBox);
    m_date->setMaximumDate(today);
    m_amount = new ui::NumberEdit(home.decimals, formBox);
    m_amount->setObjectName(QStringLiteral("amount"));
    m_amount->setMaximumWidth(130);
    QLabel *amountCurrency = nullptr;
    QWidget *amountRow = ui::withSuffix(m_amount, &amountCurrency, formBox);
    amountCurrency->setText(home.code);
    m_from = new AccountChooser(services, formBox);
    m_reference = new QLineEdit(formBox);
    m_reference->setObjectName(QStringLiteral("reference"));
    m_note = new QLineEdit(formBox);
    m_note->setObjectName(QStringLiteral("note"));
    m_preview = ui::hintLabel(QString(), formBox);
    m_preview->setObjectName(QStringLiteral("paymentPreview"));
    m_preview->setWordWrap(true);
    auto *payButton = ui::button(T("courierFees.pay"), QStringLiteral("savePayment"), formBox);
    auto *form = new QFormLayout;
    // A clerk pays today (D16); an admin may date it earlier.
    if (admin)
        form->addRow(T("courierFees.date"), m_date);
    else
        m_date->hide();
    form->addRow(T("courierFees.amount"), amountRow);
    form->addRow(T("courierFees.from"), m_from->combo());
    form->addRow(m_from->amountLabel(), m_from->amountRow());
    form->addRow(T("courierFees.reference"), m_reference);
    form->addRow(T("courierFees.note"), m_note);
    auto *formLayout = new QVBoxLayout(formBox);
    formLayout->addWidget(m_formTitle);
    formLayout->addLayout(form);
    formLayout->addWidget(m_preview);
    formLayout->addStretch();
    formLayout->addWidget(payButton, 0, Qt::AlignRight);
    formBox->setFixedWidth(440);

    auto *listBox = new QGroupBox(T("courierFees.paymentsTitle"), this);
    m_listFrom = ui::dateEdit(QStringLiteral("from"), today.addDays(-30), listBox);
    m_listTo = ui::dateEdit(QStringLiteral("to"), today, listBox);
    auto *filters = new QHBoxLayout;
    filters->addWidget(ui::plainLabel(T("movements.from"), listBox));
    filters->addWidget(m_listFrom);
    filters->addWidget(ui::plainLabel(T("movements.to"), listBox));
    filters->addWidget(m_listTo);
    filters->addStretch();
    m_payments = new QTableWidget(listBox);
    m_payments->setObjectName(QStringLiteral("courierPayments"));
    ui::setUpTable(m_payments, {T("courierFees.number"), T("courierFees.date"), T("courierFees.courier"),
                                T("courierFees.paid"), T("courierFees.account"), T("courierFees.outOfAccount")});
    ui::stretchColumn(m_payments, 2);
    ui::setSortReload(m_payments, [this]() { showPayments(); });
    m_reason = new QLineEdit(listBox);
    m_reason->setObjectName(QStringLiteral("reason"));
    m_reason->setPlaceholderText(T("courierFees.reversePlaceholder"));
    auto *reverse = ui::button(T("courierFees.reverse"), QStringLiteral("reversePayment"), listBox);
    auto *reverseRow = new QHBoxLayout;
    reverseRow->addWidget(m_reason, 1);
    reverseRow->addWidget(reverse);
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addLayout(filters);
    listLayout->addWidget(m_payments, 1);
    listLayout->addLayout(reverseRow);
    m_reason->setVisible(admin);
    reverse->setVisible(admin);

    // What is owed and the payments made on the left; paying the chosen courier on the right.
    auto *left = new QVBoxLayout;
    left->addWidget(owedBox, 2);
    left->addWidget(listBox, 3);
    auto *columns = new QHBoxLayout;
    columns->addLayout(left, 1);
    columns->addWidget(formBox);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_owed, &QTableWidget::itemSelectionChanged, this, &CourierFeesTab::courierChosen);
    connect(m_amount, &QLineEdit::textChanged, this, &CourierFeesTab::updatePreview);
    connect(m_date, &QDateEdit::dateChanged, this, &CourierFeesTab::updatePreview);
    connect(m_from, &AccountChooser::changed, this, &CourierFeesTab::updatePreview);
    connect(payButton, &QPushButton::clicked, this, &CourierFeesTab::pay);
    connect(m_listFrom, &QDateEdit::dateChanged, this, &CourierFeesTab::showPayments);
    connect(m_listTo, &QDateEdit::dateChanged, this, &CourierFeesTab::showPayments);
    connect(reverse, &QPushButton::clicked, this, &CourierFeesTab::reversePayment);
    refresh();
}

void CourierFeesTab::refresh()
{
    const Currency home = m_services.currencies.home();
    const QDate today = m_services.clock.today();
    m_date->setMaximumDate(today);
    if (!m_services.accounts.isAdmin())
        m_date->setDate(today);
    m_from->fill(!m_services.accounts.isAdmin(), m_services.money.cashDrawer(home.code));
    const qint64 keep = ui::selectedRowId(m_owed);
    QList<Courier> owed;
    for (const Courier &c : m_services.deliveries.couriers()) {
        if (c.feesOwed > 0)
            owed << c;
    }
    const bool blocked = m_owed->blockSignals(true);
    m_owed->setRowCount(owed.size());
    for (int i = 0; i < owed.size(); ++i) {
        const Courier &c = owed.at(i);
        ui::setCell(m_owed, i, 0, c.name);
        ui::setCell(m_owed, i, 1, formatAmount(c.feesOwed, home.decimals), true);
        ui::setRowId(m_owed, i, c.id);
    }
    if (!ui::selectRowById(m_owed, keep) && !owed.isEmpty())
        m_owed->selectRow(0);
    m_owed->blockSignals(blocked);
    courierChosen();
    showPayments();
}

void CourierFeesTab::courierChosen()
{
    const qint64 courier = ui::selectedRowId(m_owed);
    if (courier == 0) {
        m_formTitle->setText(T("courierFees.nothingOwed"));
        m_amount->clear();
        m_preview->clear();
        return;
    }
    const Courier c = m_services.deliveries.courier(courier);
    m_formTitle->setText(T("courierFees.payTitle").arg(c.name));
    m_amount->setValue(c.feesOwed);
    m_message->clearMessage();
    updatePreview();
}

bool CourierFeesTab::readInput(CourierPaymentInput *in, bool quiet)
{
    const auto fail = [&](const QString &text, const char *field) {
        if (!quiet) {
            m_message->showError(text);
            ui::focusField(this, QString::fromLatin1(field));
        }
        return false;
    };
    in->courierId = ui::selectedRowId(m_owed);
    if (in->courierId == 0)
        return fail(T("courierFees.chooseCourier"), "feesOwed");
    in->date = m_date->date();
    if (!m_amount->value(&in->amount) || in->amount <= 0)
        return fail(T("couriers.paymentAmountMissing"), "amount");
    in->accountId = m_from->accountId();
    if (!m_from->typedAmount(&in->accountAmount))
        return fail(T("accountChooser.amountInvalid"), "accountAmount");
    in->reference = m_reference->text();
    in->note = m_note->text();
    return true;
}

void CourierFeesTab::updatePreview()
{
    CourierPaymentInput in;
    if (!readInput(&in, true)) {
        m_preview->clear();
        return;
    }
    const Currency home = m_services.currencies.home();
    const qint64 owed = m_services.deliveries.feesOwed(in.courierId);
    QStringList lines;
    lines << T("courierFees.preview").arg(formatMoney(owed - in.amount, home));
    const QString from = m_from->preview(in.amount, in.date);
    if (!from.isEmpty())
        lines << from;
    m_preview->setText(lines.join(QLatin1Char(' ')));
}

void CourierFeesTab::pay()
{
    CourierPaymentInput in;
    if (!readInput(&in, false))
        return;
    try {
        const qint64 id = m_services.deliveries.payCourier(in);
        const CourierPayment p = m_services.deliveries.courierPayment(id);
        m_reference->clear();
        m_note->clear();
        m_from->clearAmount();
        refresh();
        m_message->showOk(T("courierFees.saved").arg(
            p.number, formatMoneyCode(p.accountAmount, m_services.currencies.currency(p.accountCurrency)),
            p.courierName));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void CourierFeesTab::showPayments()
{
    const Currency home = m_services.currencies.home();
    const qint64 keep = ui::selectedRowId(m_payments);
    const QList<CourierPayment> list = m_services.deliveries.courierPayments(
        0, m_listFrom->date(), m_listTo->date(),
        ui::listOrder(m_payments, {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("courier"),
                                   QStringLiteral("amount"), QStringLiteral("account"), QStringLiteral("paid")}));
    QMap<QString, Currency> currencies;
    const bool blocked = m_payments->blockSignals(true);
    m_payments->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const CourierPayment &p = list.at(i);
        if (!currencies.contains(p.accountCurrency))
            currencies.insert(p.accountCurrency, m_services.currencies.currency(p.accountCurrency));
        ui::setCell(m_payments, i, 0, p.number);
        ui::setCell(m_payments, i, 1, dateText(p.date));
        ui::setCell(m_payments, i, 2, p.reversed ? T("courierFees.reversedName").arg(p.courierName) : p.courierName);
        ui::setCell(m_payments, i, 3, formatAmount(p.amount, home.decimals), true);
        ui::setCell(m_payments, i, 4, p.accountName);
        // What left the account sorts by its currency, then size.
        ui::setCell(m_payments, i, 5, formatMoneyCode(p.accountAmount, currencies.value(p.accountCurrency)), true);
        ui::setSortValue(m_payments, i, 5,
                         p.accountCurrency + QStringLiteral(" %1").arg(p.accountAmount, 20, 10, QLatin1Char('0')));
        ui::setRowId(m_payments, i, p.id);
        QStringList tip;
        if (!p.reference.isEmpty())
            tip << p.reference;
        if (!p.note.isEmpty())
            tip << p.note;
        if (p.reversed)
            tip << T("courierFees.reversedBecause").arg(p.reverseReason);
        for (int c = 0; c < m_payments->columnCount(); ++c)
            m_payments->item(i, c)->setToolTip(tip.join(QLatin1Char('\n')));
        if (p.reversed)
            ui::greyRow(m_payments, i);
    }
    ui::setCutShort(m_payments, list.size() >= 1000);
    ui::selectRowById(m_payments, keep);
    m_payments->blockSignals(blocked);
}

void CourierFeesTab::reversePayment()
{
    const qint64 id = ui::selectedRowId(m_payments);
    if (id == 0) {
        m_message->showError(T("courierFees.choosePayment"));
        return;
    }
    try {
        const CourierPayment p = m_services.deliveries.courierPayment(id);
        if (!ui::confirm(this, T("courierFees.reverseConfirm").arg(p.number, p.courierName, p.accountName)))
            return;
        m_services.deliveries.reverseCourierPayment(id, m_reason->text());
        m_reason->clear();
        refresh();
        m_message->showOk(T("courierFees.reversed").arg(p.number));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- The Sell page's delivery ----------------------------------------------------------------------------------------

DeliveryDialog::DeliveryDialog(Services &services, const DeliveryInput &delivery, qint64 customerId, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
    , m_result(delivery)
{
    setWindowTitle(T("deliveryDialog.title"));
    const Currency home = services.currencies.home();
    m_courier = new QComboBox(this);
    m_courier->setObjectName(QStringLiteral("courier"));
    m_courier->setProperty("plainList", true);
    m_courier->addItem(T("deliveryDialog.later"), qint64(0));
    for (const Courier &c : services.deliveries.couriers(true))
        m_courier->addItem(c.name, c.id);
    m_courier->setCurrentIndex(qMax(0, ui::indexOfData(m_courier, delivery.courierId)));
    m_address = new QLineEdit(this);
    m_address->setObjectName(QStringLiteral("deliveryAddress"));
    m_phone = new QLineEdit(this);
    m_phone->setObjectName(QStringLiteral("deliveryPhone"));
    m_note = new QLineEdit(this);
    m_note->setObjectName(QStringLiteral("deliveryNote"));
    // The customer's address and phone unless others were typed; a walk-in's are typed (FR-D2).
    Customer customer;
    if (customerId > 0)
        customer = services.customers.customer(customerId);
    m_address->setText(delivery.wanted && !delivery.address.isEmpty() ? delivery.address : customer.address);
    m_phone->setText(delivery.wanted && !delivery.phone.isEmpty() ? delivery.phone : customer.phone);
    if (customerId <= 0)
        m_address->setPlaceholderText(T("deliveryDialog.walkInAddress"));
    m_note->setText(delivery.note);

    // Who pays the delivery (FR-D7).
    m_customerPays = new QRadioButton(T("deliveryDialog.customerPays"), this);
    m_customerPays->setObjectName(QStringLiteral("customerPays"));
    m_shopPays = new QRadioButton(T("deliveryDialog.shopPays"), this);
    m_shopPays->setObjectName(QStringLiteral("shopPays"));
    auto *payers = new QButtonGroup(this);
    payers->addButton(m_customerPays);
    payers->addButton(m_shopPays);
    (delivery.wanted && delivery.shopPays ? m_shopPays : m_customerPays)->setChecked(true);
    auto *payerRow = new QHBoxLayout;
    payerRow->setContentsMargins(0, 0, 0, 0);
    payerRow->addWidget(m_customerPays);
    payerRow->addWidget(m_shopPays);
    payerRow->addStretch();

    // The fees, each in any active currency (FR-D7).
    m_fee = new ui::NumberEdit(home.decimals, this);
    m_fee->setObjectName(QStringLiteral("deliveryFee"));
    m_feeCurrency = currencyBox(QStringLiteral("deliveryFeeCurrency"), delivery.wanted ? delivery.feeCurrency : QString(),
                                m_fee);
    m_feeInHome = ui::hintLabel(QString(), this);
    m_feeInHome->setObjectName(QStringLiteral("deliveryFeeInHome"));
    m_feeRow = new QWidget(this);
    auto *feeLayout = new QHBoxLayout(m_feeRow);
    feeLayout->setContentsMargins(0, 0, 0, 0);
    feeLayout->addWidget(m_fee, 1);
    feeLayout->addWidget(m_feeCurrency);
    feeLayout->addWidget(m_feeInHome, 1);
    m_fee->setValue(delivery.wanted && !delivery.shopPays ? delivery.fee : 0);
    m_courierFee = new ui::NumberEdit(home.decimals, this);
    m_courierFee->setObjectName(QStringLiteral("courierFee"));
    m_courierFeeCurrency =
        currencyBox(QStringLiteral("courierFeeCurrency"),
                    delivery.wanted && delivery.courierFee >= 0 ? delivery.courierFeeCurrency : QString(), m_courierFee);
    m_courierFeeInHome = ui::hintLabel(QString(), this);
    m_courierFeeInHome->setObjectName(QStringLiteral("courierFeeInHome"));
    auto *courierFeeLayout = new QHBoxLayout;
    courierFeeLayout->setContentsMargins(0, 0, 0, 0);
    courierFeeLayout->addWidget(m_courierFee, 1);
    courierFeeLayout->addWidget(m_courierFeeCurrency);
    courierFeeLayout->addWidget(m_courierFeeInHome, 1);

    // What isn't paid at the counter (FR-D4, FR-D6): only a named customer's can go on their account.
    m_onDelivery = new QRadioButton(T("deliveryDialog.onDelivery"), this);
    m_onDelivery->setObjectName(QStringLiteral("collectOnDelivery"));
    m_onAccount = new QRadioButton(T("deliveryDialog.onAccount"), this);
    m_onAccount->setObjectName(QStringLiteral("onAccount"));
    auto *collection = new QButtonGroup(this);
    collection->addButton(m_onDelivery);
    collection->addButton(m_onAccount);
    const bool named = customerId > 0;
    m_onAccount->setEnabled(named);
    if (!named)
        m_onAccount->setToolTip(T("deliveryDialog.onAccountNeedsCustomer"));
    (named && delivery.wanted && delivery.onAccount ? m_onAccount : m_onDelivery)->setChecked(true);
    auto *collectionRow = new QHBoxLayout;
    collectionRow->setContentsMargins(0, 0, 0, 0);
    collectionRow->addWidget(m_onDelivery);
    collectionRow->addWidget(m_onAccount);
    collectionRow->addStretch();

    auto *form = new QFormLayout;
    form->addRow(T("deliveryDialog.courier"), m_courier);
    form->addRow(T("deliveryDialog.address"), m_address);
    form->addRow(T("deliveryDialog.phone"), m_phone);
    form->addRow(T("deliveryDialog.paidBy"), payerRow);
    form->addRow(T("deliveryDialog.fee"), m_feeRow);
    form->addRow(T("deliveryDialog.courierFee"), courierFeeLayout);
    form->addRow(T("deliveryDialog.unpaid"), collectionRow);
    form->addRow(T("deliveryDialog.note"), m_note);
    m_message = new ui::MessageLine(this);
    auto *remove = ui::button(T("deliveryDialog.none"), QStringLiteral("removeDelivery"), this);
    remove->setVisible(delivery.wanted);
    auto *cancel = ui::button(T("common.cancel"), QStringLiteral("close"), this);
    auto *ok = ui::button(T("deliveryDialog.ok"), QStringLiteral("saveDelivery"), this);
    ok->setDefault(true);
    auto *row = new QHBoxLayout;
    row->addWidget(remove);
    row->addStretch();
    row->addWidget(cancel);
    row->addWidget(ok);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 18, 22, 16);
    layout->setSpacing(10);
    layout->addWidget(ui::titleLabel(T("deliveryDialog.title"), this));
    layout->addLayout(form);
    layout->addWidget(ui::hintLabel(T("deliveryDialog.hint"), this));
    layout->addWidget(m_message);
    layout->addLayout(row);
    if (delivery.wanted && delivery.courierFee >= 0)
        m_courierFee->setValue(delivery.courierFee);
    else
        courierChanged();
    payerChanged();
    showInHome();
    connect(m_courier, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &DeliveryDialog::courierChanged);
    connect(m_customerPays, &QRadioButton::toggled, this, &DeliveryDialog::payerChanged);
    connect(m_fee, &QLineEdit::textChanged, this, &DeliveryDialog::showInHome);
    connect(m_courierFee, &QLineEdit::textChanged, this, &DeliveryDialog::showInHome);
    connect(m_feeCurrency, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &DeliveryDialog::showInHome);
    connect(m_courierFeeCurrency, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &DeliveryDialog::showInHome);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &DeliveryDialog::accept);
    connect(remove, &QPushButton::clicked, this, &DeliveryDialog::removeDelivery);
    resize(560, sizeHint().height());
}

// The home currency and every other active one; hidden when the shop uses only its own. Choosing one sets the
// box's decimals.
QComboBox *DeliveryDialog::currencyBox(const QString &objectName, const QString &current, ui::NumberEdit *edit)
{
    const QString home = m_services.currencies.homeCode();
    auto *combo = new QComboBox(this);
    combo->setObjectName(objectName);
    combo->setProperty("plainList", true);
    combo->addItem(home, home);
    for (const Currency &c : m_services.currencies.currencies(true)) {
        if (c.code != home)
            combo->addItem(c.code, c.code);
    }
    combo->setCurrentIndex(qMax(0, ui::indexOfData(combo, current.isEmpty() ? home : current)));
    combo->setVisible(combo->count() > 1);
    edit->setDecimals(m_services.currencies.currency(combo->currentData().toString()).decimals);
    connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), edit, [this, combo, edit]() {
        edit->setDecimals(m_services.currencies.currency(combo->currentData().toString()).decimals);
    });
    return combo;
}

void DeliveryDialog::courierChanged()
{
    // The courier's usual fee is in the home currency.
    const qint64 id = m_courier->currentData().toLongLong();
    m_courierFeeCurrency->setCurrentIndex(0);
    m_courierFee->setValue(id != 0 ? m_services.deliveries.courier(id).defaultFee : 0);
}

void DeliveryDialog::payerChanged()
{
    // A free delivery puts nothing on the bill (D18).
    const bool customer = m_customerPays->isChecked();
    m_feeRow->setEnabled(customer);
    if (!customer)
        m_fee->setValue(0);
}

// What a fee typed in another currency comes to in the home currency, at today's rate.
QString DeliveryDialog::inHomeText(ui::NumberEdit *edit, QComboBox *currency) const
{
    const Currency home = m_services.currencies.home();
    const QString code = currency->currentData().toString();
    qint64 amount = 0;
    if (code.isEmpty() || code == home.code || !edit->value(&amount) || amount == 0)
        return QString();
    qint64 rate = 0;
    try {
        rate = m_services.currencies.rateFor(code, m_services.clock.today());
    } catch (const Error &) {
        return T("deliveryDialog.noRate").arg(code);
    }
    const Currency c = m_services.currencies.currency(code);
    return T("deliveryDialog.inHome").arg(formatMoney(toHome(amount, c.decimals, rate, home.decimals), home));
}

void DeliveryDialog::showInHome()
{
    m_feeInHome->setText(inHomeText(m_fee, m_feeCurrency));
    m_courierFeeInHome->setText(inHomeText(m_courierFee, m_courierFeeCurrency));
}

void DeliveryDialog::accept()
{
    const QString home = m_services.currencies.homeCode();
    DeliveryInput d;
    d.wanted = true;
    d.courierId = m_courier->currentData().toLongLong();
    d.address = m_address->text().trimmed();
    d.phone = m_phone->text().trimmed();
    d.note = m_note->text().trimmed();
    d.shopPays = m_shopPays->isChecked();
    d.onAccount = m_onAccount->isChecked() && m_onAccount->isEnabled();
    if (d.address.isEmpty()) {
        m_message->showError(T("sales.deliveryAddressMissing"));
        ui::focusField(this, QStringLiteral("deliveryAddress"));
        return;
    }
    if (!d.shopPays) {
        if (!m_fee->value(&d.fee)) {
            m_message->showError(T("sales.deliveryFeeInvalid"));
            ui::focusField(this, QStringLiteral("deliveryFee"));
            return;
        }
        const QString code = m_feeCurrency->currentData().toString();
        d.feeCurrency = code == home ? QString() : code;
    }
    if (!m_courierFee->value(&d.courierFee)) {
        m_message->showError(T("sales.deliveryFeeInvalid"));
        ui::focusField(this, QStringLiteral("courierFee"));
        return;
    }
    const QString courierCode = m_courierFeeCurrency->currentData().toString();
    d.courierFeeCurrency = courierCode == home ? QString() : courierCode;
    m_result = d;
    QDialog::accept();
}

void DeliveryDialog::removeDelivery()
{
    m_result = DeliveryInput();
    QDialog::accept();
}

} // namespace sm

#include "salespage.h"

#include "approvaldialog.h"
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

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QGridLayout>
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

enum ReturnColumn { RProduct, RSold, RLeft, RPaid, RReturn, RDamaged };

void fillCustomerFilter(QComboBox *combo, Services &services, const QString &firstItem)
{
    const qint64 keep = combo->currentData().toLongLong();
    const bool blocked = combo->blockSignals(true);
    combo->clear();
    combo->addItem(firstItem, qint64(0));
    for (const CustomerRow &r : services.customers.customers(QString(), true))
        combo->addItem(r.customer.displayName(), r.customer.id);
    combo->setCurrentIndex(qMax(0, ui::indexOfData(combo, keep)));
    combo->blockSignals(blocked);
}

QString paymentLine(Services &services, const SalePayment &p)
{
    const Currency home = services.currencies.home();
    const Currency c = services.currencies.currency(p.currency);
    const QString amount = p.currency == home.code ? formatMoney(p.amount, home)
                                                   : T("salesList.foreignAmount")
                                                         .arg(formatMoneyCode(p.amount, c), formatMoney(p.homeAmount, home));
    return p.change ? T("salesList.changeGiven").arg(amount) : T("salesList.paidBy").arg(p.methodName, amount);
}

} // namespace

// --- The sales list ------------------------------------------------------------------------------------------------

SalesListTab::SalesListTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const QDate today = services.clock.today();
    const bool admin = services.accounts.isAdmin();
    m_from = ui::dateEdit(QStringLiteral("from"), today.addDays(admin ? -30 : 0), this);
    m_to = ui::dateEdit(QStringLiteral("to"), today, this);
    m_status = new QComboBox(this);
    m_status->setObjectName(QStringLiteral("status"));
    m_status->setProperty("plainList", true);
    m_status->addItem(T("salesList.all"), -1);
    m_status->addItem(T("salesList.standing"), 0);
    m_status->addItem(T("salesList.voided"), 1);
    m_customer = new QComboBox(this);
    m_customer->setObjectName(QStringLiteral("saleCustomer"));
    ui::limitComboWidth(m_customer);
    m_number = new QLineEdit(this);
    m_number->setObjectName(QStringLiteral("saleFilter"));
    m_number->setPlaceholderText(T("salesList.numberPlaceholder"));
    m_number->setClearButtonEnabled(true);
    m_number->setMaximumWidth(150);
    // A clerk sees only their own sales of the day (FR-S9), so has no dates to choose.
    QLabel *fromLabel = ui::plainLabel(T("salesList.from"), this);
    QLabel *toLabel = ui::plainLabel(T("salesList.to"), this);
    for (QWidget *w : {static_cast<QWidget *>(fromLabel), static_cast<QWidget *>(m_from),
                       static_cast<QWidget *>(toLabel), static_cast<QWidget *>(m_to)})
        w->setVisible(admin);
    auto *filters = new QHBoxLayout;
    filters->addWidget(fromLabel);
    filters->addWidget(m_from);
    filters->addWidget(toLabel);
    filters->addWidget(m_to);
    filters->addWidget(m_status);
    filters->addWidget(m_customer, 1);
    filters->addWidget(m_number);

    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("sales"));
    ui::setUpTable(m_table, {T("salesList.number"), T("salesList.date"), T("salesList.customer"), T("salesList.total"),
                             T("salesList.owed"), T("salesList.status")});
    ui::stretchColumn(m_table, 2);

    m_summary = ui::plainLabel(QString(), this);
    m_summary->setObjectName(QStringLiteral("saleSummary"));
    m_summary->setWordWrap(true);
    m_lines = new QTableWidget(this);
    m_lines->setObjectName(QStringLiteral("saleLines"));
    ui::setUpTable(m_lines, {T("salesList.product"), T("salesList.quantity"), T("salesList.paidFor"),
                             T("salesList.returned")});
    ui::stretchColumn(m_lines, 0);
    m_payments = ui::plainLabel(QString(), this);
    m_payments->setObjectName(QStringLiteral("salePayments"));
    m_payments->setWordWrap(true);
    auto *printButton = ui::button(T("salesList.print"), QStringLiteral("print"), this);
    auto *pdfButton = ui::button(T("salesList.savePdf"), QStringLiteral("receiptPdf"), this);
    auto *returnButton = ui::button(T("salesList.returnGoods"), QStringLiteral("returnGoods"), this);
    auto *actions = new QHBoxLayout;
    actions->addWidget(printButton);
    actions->addWidget(pdfButton);
    actions->addStretch();
    actions->addWidget(returnButton);
    m_reason = new QLineEdit(this);
    m_reason->setObjectName(QStringLiteral("reason"));
    m_reason->setPlaceholderText(T("salesList.voidReason"));
    m_void = ui::button(T("salesList.void"), QStringLiteral("voidSale"), this);
    auto *voidRow = new QHBoxLayout;
    voidRow->addWidget(m_reason, 1);
    voidRow->addWidget(m_void);
    auto *details = new QVBoxLayout;
    details->setContentsMargins(0, 0, 0, 0);
    details->addWidget(m_summary);
    details->addWidget(m_lines, 1);
    details->addWidget(m_payments);
    details->addLayout(actions);
    details->addLayout(voidRow);
    auto *detailsPanel = new QWidget(this);
    detailsPanel->setLayout(details);
    detailsPanel->setFixedWidth(420);

    auto *columns = new QHBoxLayout;
    columns->addWidget(m_table, 1);
    columns->addWidget(detailsPanel);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(filters);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_from, &QDateEdit::dateChanged, this, &SalesListTab::refresh);
    connect(m_to, &QDateEdit::dateChanged, this, &SalesListTab::refresh);
    connect(m_status, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SalesListTab::refresh);
    connect(m_customer, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SalesListTab::refresh);
    connect(m_number, &QLineEdit::textChanged, this, &SalesListTab::refresh);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &SalesListTab::saleChosen);
    ui::setSortReload(m_table, [this]() { refresh(); });
    connect(printButton, &QPushButton::clicked, this, &SalesListTab::print);
    connect(pdfButton, &QPushButton::clicked, this, &SalesListTab::savePdf);
    connect(returnButton, &QPushButton::clicked, this, &SalesListTab::returnGoods);
    connect(m_void, &QPushButton::clicked, this, &SalesListTab::voidSale);

    fillCustomerFilter(m_customer, services, T("salesList.allCustomers"));
    refresh();
}

void SalesListTab::refresh()
{
    fillCustomerFilter(m_customer, m_services, T("salesList.allCustomers"));
    SaleFilter f;
    f.from = m_from->date();
    f.to = m_to->date();
    f.status = m_status->currentData().toInt();
    f.customerId = m_customer->currentData().toLongLong();
    f.number = m_number->text();
    f.order = ui::listOrder(m_table, {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("customer"),
                                      QStringLiteral("total"), QStringLiteral("owed"), QStringLiteral("status")});
    const QList<Sale> list = m_services.sales.sales(f);
    const Currency home = m_services.currencies.home();
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const Sale &s = list.at(i);
        ui::setCell(m_table, i, 0, s.number);
        ui::setRowId(m_table, i, s.id);
        ui::setCell(m_table, i, 1, toStoredDate(s.date));
        ui::setCell(m_table, i, 2, s.customerName);
        ui::setCell(m_table, i, 3, formatAmount(s.total, home.decimals), true);
        ui::setCell(m_table, i, 4, s.outstanding > 0 ? formatAmount(s.outstanding, home.decimals) : QString(), true);
        ui::setCell(m_table, i, 5, s.voided ? T("salesList.voidStatus") : QString());
        if (s.voided)
            ui::greyRow(m_table, i);
    }
    m_table->blockSignals(blocked);
    ui::setCutShort(m_table, list.size() >= f.limit);
    if (m_id != 0 && ui::selectRowById(m_table, m_id))
        showSale(m_id);
    else if (m_table->rowCount() > 0)
        showSale(ui::rowId(m_table, 0));
    else
        showSale(0);
}

void SalesListTab::saleChosen()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id != 0 && id != m_id)
        showSale(id);
}

void SalesListTab::showSale(qint64 id)
{
    m_id = id;
    m_lines->setRowCount(0);
    m_payments->clear();
    m_summary->clear();
    m_void->setEnabled(false);
    if (id == 0)
        return;
    Sale s;
    try {
        s = m_services.sales.sale(id);
    } catch (const Error &e) {
        m_message->showError(e.message());
        m_id = 0;
        return;
    }
    const bool blocked = m_table->blockSignals(true);
    ui::selectRowById(m_table, id);
    m_table->blockSignals(blocked);
    const Currency home = m_services.currencies.home();
    QStringList summary;
    summary << T("salesList.summary").arg(s.number, toStoredDate(s.date), s.clerk);
    if (s.customerId != 0)
        summary << T("salesList.forCustomer").arg(s.customerName);
    summary << T("salesList.totals").arg(formatMoney(s.total, home), formatMoney(s.lineDiscounts + s.saleDiscount, home));
    if (s.eshopId != 0) {
        // Clerks enter e-shop orders but don't see what the e-shop takes (FR-E3).
        summary << (m_services.accounts.isAdmin()
                        ? T("salesList.eshopCommission").arg(s.eshopName, s.eshopOrder, formatMoney(s.commission, home))
                        : T("salesList.eshopOrder").arg(s.eshopName, s.eshopOrder));
    }
    if (s.delivery.id != 0) {
        const QString status = deliveryStatusName(deliveryStatusFromCode(s.delivery.status));
        summary << (s.delivery.courierName.isEmpty()
                        ? T("salesList.delivery").arg(status, s.delivery.address, formatMoney(s.deliveryFee, home))
                        : T("salesList.deliveryBy").arg(status, s.delivery.courierName, s.delivery.address,
                                                        formatMoney(s.deliveryFee, home)));
    }
    if (s.outstanding > 0 && s.delivery.id != 0)
        summary << T("salesList.toCollect").arg(formatMoney(s.outstanding, home));
    else if (s.outstanding > 0)
        summary << T("salesList.stillOwed").arg(formatMoney(s.outstanding, home), toStoredDate(s.dueDate));
    if (s.voided)
        summary << T("salesList.voidedBecause").arg(s.voidReason);
    if (!s.note.isEmpty())
        summary << s.note;
    m_summary->setText(summary.join(QLatin1Char('\n')));
    m_lines->setRowCount(s.lines.size());
    for (int i = 0; i < s.lines.size(); ++i) {
        const SaleLine &l = s.lines.at(i);
        ui::setCell(m_lines, i, 0, l.damaged() ? T("sell.damagedName").arg(l.productName) : l.productName);
        ui::setCell(m_lines, i, 1, QStringLiteral("%1 %2").arg(formatQuantity(l.quantity), l.unitSymbol), true);
        ui::setCell(m_lines, i, 2, formatAmount(l.netTotal, home.decimals), true);
        ui::setCell(m_lines, i, 3, l.returnedQuantity > 0 ? formatQuantity(l.returnedQuantity) : QString(), true);
    }
    QStringList pays;
    for (const SalePayment &p : s.payments)
        pays << paymentLine(m_services, p);
    if (s.creditUsed > 0)
        pays << T("salesList.creditUsed").arg(formatMoney(s.creditUsed, home));
    if (s.exchangeCredit > 0)
        pays << T("salesList.exchangeCredit").arg(formatMoney(s.exchangeCredit, home));
    if (!s.returnNumbers.isEmpty())
        pays << T("salesList.returns").arg(s.returnNumbers.join(QStringLiteral(", ")));
    m_payments->setText(pays.join(QLatin1Char('\n')));
    m_void->setEnabled(!s.voided);
}

void SalesListTab::print()
{
    if (m_id == 0) {
        m_message->showError(T("salesList.chooseSale"));
        return;
    }
    QString error;
    if (ui::printReceipt(m_services, m_id, &error))
        m_message->showOk(T("sell.printed"));
    else
        m_message->showError(error);
}

void SalesListTab::savePdf()
{
    if (m_id == 0) {
        m_message->showError(T("salesList.chooseSale"));
        return;
    }
    const QString path = ui::askPdfPath(this, m_services.sales.sale(m_id).number + QStringLiteral(".pdf"));
    if (path.isEmpty())
        return;
    QString error;
    if (ui::saveReceiptPdf(m_services, m_id, path, &error))
        m_message->showOk(T("printing.pdfSaved").arg(path));
    else
        m_message->showError(error);
}

void SalesListTab::returnGoods()
{
    if (m_id == 0) {
        m_message->showError(T("salesList.chooseSale"));
        return;
    }
    emit returnRequested(m_id);
}

void SalesListTab::voidSale()
{
    if (m_id == 0)
        return;
    try {
        const Sale s = m_services.sales.sale(m_id);
        if (!ui::confirm(this, T("salesList.voidConfirm").arg(s.number)))
            return;
        QList<qint64> approvals;
        const QString reason = m_reason->text();
        const bool done = runWithApprovals(
            this, m_services, [&]() { m_services.sales.voidSale(s.id, reason, approvals); },
            [&](const QString &, qint64 id) { approvals << id; });
        if (!done) {
            m_message->showWarning(T("sell.notApproved"));
            return;
        }
        m_reason->clear();
        refresh();
        m_message->showOk(T("salesList.voidedMessage").arg(s.number));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Returns and exchanges -----------------------------------------------------------------------------------------

CustomerReturnTab::CustomerReturnTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    m_find = new QLineEdit(this);
    m_find->setObjectName(QStringLiteral("findSale"));
    m_find->setPlaceholderText(T("returnTab.findPlaceholder"));
    m_find->setClearButtonEnabled(true);
    auto *findButton = ui::button(T("returnTab.find"), QStringLiteral("findSales"), this);
    m_without = new QCheckBox(T("returnTab.withoutSale"), this);
    m_without->setObjectName(QStringLiteral("withoutSale"));
    auto *findRow = new QHBoxLayout;
    findRow->addWidget(m_find, 1);
    findRow->addWidget(findButton);
    findRow->addSpacing(12);
    findRow->addWidget(m_without);

    m_found = new QTableWidget(this);
    m_found->setObjectName(QStringLiteral("found"));
    ui::setUpTable(m_found, {T("salesList.number"), T("salesList.date"), T("salesList.customer"), T("salesList.total")});
    ui::stretchColumn(m_found, 2);
    m_found->setFixedWidth(330);

    m_saleLabel = ui::titleLabel(QString(), this);
    m_saleLabel->setObjectName(QStringLiteral("saleLabel"));
    m_withoutRow = new QWidget(this);
    m_product = new ui::ProductPicker(services, m_withoutRow);
    m_product->setObjectName(QStringLiteral("returnProduct"));
    m_quantity = new ui::QuantityEdit(3, m_withoutRow);
    m_quantity->setObjectName(QStringLiteral("returnQuantity"));
    m_quantity->setPlaceholderText(T("returnTab.howMany"));
    m_quantity->setMaximumWidth(80);
    m_paid = new ui::NumberEdit(services.currencies.home().decimals, m_withoutRow);
    m_paid->setObjectName(QStringLiteral("returnPaid"));
    m_paid->setPlaceholderText(T("returnTab.paidPlaceholder"));
    m_paid->setMaximumWidth(100);
    auto *addButton = ui::button(T("returnTab.add"), QStringLiteral("addReturnLine"), m_withoutRow);
    m_customer = new QComboBox(m_withoutRow);
    m_customer->setObjectName(QStringLiteral("customer"));
    ui::limitComboWidth(m_customer);
    auto *withoutLayout = new QGridLayout(m_withoutRow);
    withoutLayout->setContentsMargins(0, 0, 0, 0);
    withoutLayout->addWidget(m_product, 0, 0, 1, 2);
    withoutLayout->addWidget(m_quantity, 0, 2);
    withoutLayout->addWidget(m_paid, 0, 3);
    withoutLayout->addWidget(addButton, 0, 4);
    withoutLayout->addWidget(ui::plainLabel(T("returnTab.customer"), m_withoutRow), 1, 0);
    withoutLayout->addWidget(m_customer, 1, 1, 1, 4);
    withoutLayout->setColumnStretch(1, 1);
    m_withoutRow->hide();

    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("returnLines"));
    ui::setUpTable(m_table, {T("returnTab.product"), T("returnTab.sold"), T("returnTab.left"), T("returnTab.paidFor"),
                             T("returnTab.return"), T("returnTab.damaged")});
    ui::keepOrder(m_table);
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
                             | QAbstractItemView::AnyKeyPressed);
    m_table->setSelectionBehavior(QAbstractItemView::SelectItems);
    ui::stretchColumn(m_table, RProduct);

    m_reason = new QComboBox(this);
    m_reason->setObjectName(QStringLiteral("reason"));
    m_reason->setProperty("plainList", true);
    ui::limitComboWidth(m_reason);
    m_note = new QLineEdit(this);
    m_note->setObjectName(QStringLiteral("note"));
    m_refundMethod = new QComboBox(this);
    m_refundMethod->setObjectName(QStringLiteral("refundMethod"));
    m_refundMethod->setProperty("plainList", true);
    ui::limitComboWidth(m_refundMethod);
    m_refundCurrency = new QComboBox(this);
    m_refundCurrency->setObjectName(QStringLiteral("refundCurrency"));
    m_refundCurrency->setProperty("plainList", true);
    m_keepAsCredit = new QCheckBox(T("returnTab.keepAsCredit"), this);
    m_keepAsCredit->setObjectName(QStringLiteral("keepAsCredit"));
    auto *form = new QGridLayout;
    form->addWidget(ui::plainLabel(T("returnTab.reason"), this), 0, 0);
    form->addWidget(m_reason, 0, 1);
    form->addWidget(ui::plainLabel(T("returnTab.note"), this), 0, 2);
    form->addWidget(m_note, 0, 3, 1, 2);
    auto *refundRow = new QHBoxLayout;
    refundRow->addWidget(m_refundMethod);
    refundRow->addWidget(m_refundCurrency);
    refundRow->addWidget(m_keepAsCredit);
    refundRow->addStretch();
    form->addWidget(ui::plainLabel(T("returnTab.refundBy"), this), 1, 0);
    form->addLayout(refundRow, 1, 1, 1, 4);
    form->setColumnStretch(3, 1);
    m_summary = ui::plainLabel(QString(), this);
    m_summary->setObjectName(QStringLiteral("returnSummary"));
    m_summary->setWordWrap(true);
    auto *exchangeButton = ui::button(T("returnTab.exchange"), QStringLiteral("exchange"), this);
    auto *postButton = ui::button(T("returnTab.post"), QStringLiteral("postReturn"), this);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_summary, 1);
    buttons->addWidget(exchangeButton);
    buttons->addWidget(postButton);

    auto *right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->addWidget(m_saleLabel);
    right->addWidget(m_withoutRow);
    right->addWidget(m_table, 1);
    right->addWidget(ui::hintLabel(T("returnTab.hint"), this));
    right->addLayout(form);
    auto *columns = new QHBoxLayout;
    columns->addWidget(m_found);
    columns->addLayout(right, 1);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(findRow);
    layout->addLayout(columns, 1);
    layout->addLayout(buttons);
    layout->addWidget(m_message);

    ui::InputHelper::makeSearchable(m_customer);
    connect(m_find, &QLineEdit::returnPressed, this, &CustomerReturnTab::findSales);
    connect(findButton, &QPushButton::clicked, this, &CustomerReturnTab::findSales);
    connect(m_without, &QCheckBox::toggled, this, &CustomerReturnTab::setWithoutSale);
    connect(m_found, &QTableWidget::itemSelectionChanged, this, &CustomerReturnTab::foundChosen);
    connect(m_table, &QTableWidget::itemChanged, this, &CustomerReturnTab::itemChanged);
    connect(addButton, &QPushButton::clicked, this, &CustomerReturnTab::addWithoutSale);
    connect(m_paid, &QLineEdit::returnPressed, this, &CustomerReturnTab::addWithoutSale);
    connect(m_customer, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CustomerReturnTab::updatePreview);
    connect(m_reason, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CustomerReturnTab::updatePreview);
    connect(m_refundMethod, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &CustomerReturnTab::refundMethodChanged);
    connect(m_refundCurrency, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &CustomerReturnTab::updatePreview);
    connect(m_keepAsCredit, &QCheckBox::toggled, this, &CustomerReturnTab::updatePreview);
    connect(postButton, &QPushButton::clicked, this, &CustomerReturnTab::postReturn);
    connect(exchangeButton, &QPushButton::clicked, this, &CustomerReturnTab::exchange);

    refresh();
    clearReturn();
}

void CustomerReturnTab::refresh()
{
    const qint64 keepReason = m_reason->currentData().toLongLong();
    const bool blocked = m_reason->blockSignals(true);
    m_reason->clear();
    for (const ListItem &i : m_services.lists.items(ListKind::ReturnReason, true))
        m_reason->addItem(i.name, i.id);
    m_reason->setCurrentIndex(qMax(0, ui::indexOfData(m_reason, keepReason)));
    m_reason->blockSignals(blocked);

    const qint64 keepMethod = m_refundMethod->currentData().toLongLong();
    const bool methodsBlocked = m_refundMethod->blockSignals(true);
    m_refundMethod->clear();
    m_refundMethod->addItem(T("returnTab.asPaid"), qint64(0));
    for (const PaymentMethod &m : m_services.money.methods(true))
        m_refundMethod->addItem(m.name, m.id);
    m_refundMethod->setCurrentIndex(qMax(0, ui::indexOfData(m_refundMethod, keepMethod)));
    m_refundMethod->blockSignals(methodsBlocked);
    fillCustomerFilter(m_customer, m_services, T("sell.walkIn"));
    refundMethodChanged();
}

void CustomerReturnTab::refundMethodChanged()
{
    const qint64 id = m_refundMethod->currentData().toLongLong();
    const QString home = m_services.currencies.homeCode();
    const bool blocked = m_refundCurrency->blockSignals(true);
    m_refundCurrency->clear();
    if (id != 0) {
        const PaymentMethod m = m_services.money.method(id);
        if (m.type == MethodType::Cash) {
            m_refundCurrency->addItem(home, home);
            for (const Currency &c : m_services.currencies.currencies(true)) {
                if (c.code != home && m_services.currencies.takesCash(c.code))
                    m_refundCurrency->addItem(c.code, c.code);
            }
        } else {
            const QString code = m.currency.isEmpty() ? home : m.currency;
            m_refundCurrency->addItem(code, code);
        }
    }
    m_refundCurrency->setVisible(m_refundCurrency->count() > 1);
    m_refundCurrency->blockSignals(blocked);
    updatePreview();
}

void CustomerReturnTab::clearReturn()
{
    m_rows.clear();
    m_saleId = 0;
    showRows();
    m_note->clear();
    m_keepAsCredit->setChecked(false);
    m_refundMethod->setCurrentIndex(0);
    m_saleLabel->setText(m_withoutSale ? T("returnTab.withoutSaleTitle") : T("returnTab.chooseSale"));
    updatePreview();
}

void CustomerReturnTab::findSales()
{
    const QList<Sale> found = m_services.returns.findSales(m_find->text());
    const Currency home = m_services.currencies.home();
    const bool blocked = m_found->blockSignals(true);
    m_found->setRowCount(found.size());
    for (int i = 0; i < found.size(); ++i) {
        const Sale &s = found.at(i);
        ui::setCell(m_found, i, 0, s.number);
        ui::setRowId(m_found, i, s.id);
        ui::setCell(m_found, i, 1, toStoredDate(s.date));
        ui::setCell(m_found, i, 2, s.customerName);
        ui::setCell(m_found, i, 3, formatAmount(s.total, home.decimals), true);
    }
    m_found->blockSignals(blocked);
    if (found.isEmpty()) {
        m_message->showWarning(T("returnTab.noneFound"));
    } else {
        m_message->clearMessage();
        if (found.size() == 1)
            loadSale(found.first().id);
    }
}

void CustomerReturnTab::foundChosen()
{
    const qint64 id = ui::selectedRowId(m_found);
    if (id != 0 && id != m_saleId)
        loadSale(id);
}

void CustomerReturnTab::loadSale(qint64 saleId)
{
    if (m_without->isChecked())
        m_without->setChecked(false);
    clearReturn();
    QList<SaleReturnableLine> lines;
    Sale s;
    try {
        s = m_services.sales.saleForReturn(saleId);
        lines = m_services.returns.returnable(saleId);
    } catch (const Error &e) {
        m_message->showError(e.message());
        return;
    }
    m_saleId = saleId;
    const bool blocked = m_found->blockSignals(true);
    if (!ui::selectRowById(m_found, saleId)) {
        const int row = m_found->rowCount();
        m_found->setRowCount(row + 1);
        ui::setCell(m_found, row, 0, s.number);
        ui::setRowId(m_found, row, s.id);
        ui::setCell(m_found, row, 1, toStoredDate(s.date));
        ui::setCell(m_found, row, 2, s.customerName);
        ui::setCell(m_found, row, 3, formatAmount(s.total, m_services.currencies.home().decimals), true);
        ui::selectRowById(m_found, saleId);
    }
    m_found->blockSignals(blocked);
    m_saleLabel->setText(s.customerName.isEmpty() ? T("returnTab.saleTitle").arg(s.number, toStoredDate(s.date))
                                                  : T("returnTab.saleTitleCustomer").arg(s.number, toStoredDate(s.date),
                                                                                         s.customerName));
    for (const SaleReturnableLine &r : lines) {
        Row row;
        row.saleLineId = r.line.id;
        row.productId = r.line.productId;
        row.name = r.line.damaged() ? T("sell.damagedName").arg(r.line.productName) : r.line.productName;
        row.unit = r.line.unitSymbol;
        row.decimals = r.line.unitDecimals;
        row.sold = r.line.quantity;
        row.left = r.quantityLeft;
        row.valueLeft = r.valueLeft;
        m_rows.append(row);
    }
    showRows();
    if (s.voided)
        m_message->showWarning(T("customerReturns.saleVoided").arg(s.number));
    else
        m_message->clearMessage();
    updatePreview();
}

void CustomerReturnTab::setWithoutSale(bool without)
{
    m_withoutSale = without;
    if (m_without->isChecked() != without)
        m_without->setChecked(without);
    m_withoutRow->setVisible(without);
    m_found->setEnabled(!without);
    const bool blocked = m_found->blockSignals(true);
    m_found->clearSelection();
    m_found->blockSignals(blocked);
    clearReturn();
    m_table->setColumnHidden(RSold, without);
    m_table->setColumnHidden(RLeft, without);
    if (without)
        m_product->setFocus();
}

void CustomerReturnTab::addWithoutSale()
{
    if (m_product->productId() == 0 && !m_product->pickTyped()) {
        m_message->showError(T("stockEntries.chooseProduct"));
        ui::focusField(this, QStringLiteral("returnProduct"));
        return;
    }
    const Product p = m_services.products.product(m_product->productId());
    qint64 quantity = 0;
    if (!m_quantity->quantity(&quantity) || quantity <= 0 || !fitsDecimals(quantity, p.unitDecimals)) {
        m_message->showError(T("sales.quantityInvalid").arg(p.name).arg(p.unitDecimals));
        ui::focusField(this, QStringLiteral("returnQuantity"));
        return;
    }
    qint64 paid = 0;
    if (!m_paid->value(&paid, false) || paid < 0) {
        m_message->showError(T("customerReturns.valueMissing").arg(p.name));
        ui::focusField(this, QStringLiteral("returnPaid"));
        return;
    }
    Row row;
    row.productId = p.id;
    row.name = p.name;
    row.unit = p.unitSymbol;
    row.decimals = p.unitDecimals;
    row.quantity = quantity;
    row.value = paid;
    m_rows.append(row);
    showRows();
    m_product->clearProduct();
    m_quantity->clear();
    m_paid->clear();
    m_message->clearMessage();
    m_product->setFocus();
    updatePreview();
}

void CustomerReturnTab::showRows()
{
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(m_rows.size());
    for (int i = 0; i < m_rows.size(); ++i)
        showRow(i);
    m_table->blockSignals(blocked);
}

void CustomerReturnTab::showRow(int i)
{
    const Row &r = m_rows.at(i);
    const int decimals = m_services.currencies.home().decimals;
    const bool blocked = m_table->blockSignals(true);
    const QStringList cells = {r.name,
                               r.saleLineId != 0 ? QStringLiteral("%1 %2").arg(formatQuantity(r.sold), r.unit) : QString(),
                               r.saleLineId != 0 ? QStringLiteral("%1 %2").arg(formatQuantity(r.left), r.unit) : QString(),
                               r.saleLineId != 0 ? formatAmount(r.valueLeft, decimals) : formatAmount(r.value, decimals),
                               r.quantity > 0 ? formatQuantity(r.quantity) : QString(),
                               QString()};
    for (int c = 0; c < cells.size(); ++c) {
        QTableWidgetItem *item = m_table->item(i, c);
        if (!item) {
            item = new QTableWidgetItem;
            if (c != RProduct)
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(i, c, item);
        }
        item->setText(cells.at(c));
        Qt::ItemFlags flags = item->flags() & ~(Qt::ItemIsEditable | Qt::ItemIsUserCheckable);
        if (c == RReturn || (c == RPaid && r.saleLineId == 0))
            flags |= Qt::ItemIsEditable;
        if (c == RDamaged) {
            flags |= Qt::ItemIsUserCheckable;
            item->setCheckState(r.damaged ? Qt::Checked : Qt::Unchecked);
        }
        item->setFlags(flags);
    }
    m_table->blockSignals(blocked);
}

void CustomerReturnTab::itemChanged(QTableWidgetItem *item)
{
    const int i = item ? item->row() : -1;
    if (i < 0 || i >= m_rows.size())
        return;
    Row &r = m_rows[i];
    if (item->column() == RReturn) {
        qint64 q = 0;
        if (item->text().trimmed().isEmpty())
            r.quantity = 0;
        else if (!parseQuantity(item->text(), r.decimals, &q) || q < 0)
            m_message->showError(T("sales.quantityInvalid").arg(r.name).arg(r.decimals));
        else
            r.quantity = r.saleLineId != 0 ? qMin(q, r.left) : q;
    } else if (item->column() == RPaid && r.saleLineId == 0) {
        qint64 v = 0;
        if (!parseAmount(item->text(), m_services.currencies.home().decimals, &v) || v < 0)
            m_message->showError(T("customerReturns.valueMissing").arg(r.name));
        else
            r.value = v;
    } else if (item->column() == RDamaged) {
        r.damaged = item->checkState() == Qt::Checked;
    } else {
        return;
    }
    showRow(i);
    updatePreview();
}

ReturnInput CustomerReturnTab::input() const
{
    ReturnInput in;
    in.saleId = m_withoutSale ? 0 : m_saleId;
    if (m_withoutSale)
        in.customerId = m_customer->currentData().toLongLong();
    for (const Row &r : m_rows) {
        if (r.quantity <= 0)
            continue;
        ReturnLineInput l;
        l.saleLineId = r.saleLineId;
        l.productId = r.productId;
        l.quantity = r.quantity;
        l.value = r.value;
        l.damaged = r.damaged;
        in.lines << l;
    }
    in.reasonId = m_reason->currentData().toLongLong();
    in.note = m_note->text();
    in.keepAsCredit = m_keepAsCredit->isChecked();
    in.refundMethodId = m_refundMethod->currentData().toLongLong();
    in.refundCurrency = m_refundCurrency->currentData().toString();
    return in;
}

void CustomerReturnTab::updatePreview()
{
    const ReturnInput in = input();
    if (in.lines.isEmpty()) {
        m_summary->setText(m_withoutSale ? T("returnTab.addWhatComesBack") : T("returnTab.typeHowMany"));
        return;
    }
    try {
        const CustomerReturn r = m_services.returns.preview(in);
        const Currency home = m_services.currencies.home();
        QStringList parts;
        parts << T("returnTab.value").arg(formatMoney(r.value, home));
        if (r.reducesOwed > 0)
            parts << T("returnTab.reducesOwed").arg(formatMoney(r.reducesOwed, home));
        if (r.credited > 0)
            parts << T("returnTab.credited").arg(formatMoney(r.credited, home));
        if (r.refunded > 0)
            parts << T("returnTab.refunded").arg(formatMoney(r.refunded, home));
        if (!r.needs.isEmpty())
            parts << T("returnTab.needsApproval");
        m_summary->setText(parts.join(QLatin1Char(' ')));
    } catch (const Error &e) {
        m_summary->setText(e.message());
    }
}

void CustomerReturnTab::postReturn()
{
    try {
        ReturnInput in = input();
        qint64 id = 0;
        const bool done = runWithApprovals(
            this, m_services, [&]() { id = m_services.returns.post(in); },
            [&](const QString &, qint64 approval) { in.approvalIds << approval; });
        if (!done) {
            m_message->showWarning(T("sell.notApproved"));
            return;
        }
        const CustomerReturn r = m_services.returns.customerReturn(id);
        const Currency home = m_services.currencies.home();
        QString text = T("returnTab.saved").arg(r.number);
        if (r.refunded > 0)
            text += QLatin1Char(' ') + T("returnTab.giveBack").arg(r.refundCurrency == home.code
                                                                       ? formatMoney(r.refundAmount, home)
                                                                       : formatMoneyCode(r.refundAmount,
                                                                                         m_services.currencies.currency(r.refundCurrency)),
                                                                   r.refundMethod);
        if (r.credited > 0)
            text += QLatin1Char(' ') + T("returnTab.creditKept").arg(formatMoney(r.credited, home));
        if (m_withoutSale)
            clearReturn();
        else
            loadSale(m_saleId);
        m_message->showOk(text);
        emit returnSaved(id);
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void CustomerReturnTab::exchange()
{
    try {
        const ReturnInput in = input();
        m_services.returns.preview(in);
        emit exchangeRequested(in);
        if (m_withoutSale)
            clearReturn();
        else
            loadSale(m_saleId);
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- The returns taken -----------------------------------------------------------------------------------------------

ReturnsListTab::ReturnsListTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    const QDate today = services.clock.today();
    const bool admin = services.accounts.isAdmin();
    m_from = ui::dateEdit(QStringLiteral("returnsFrom"), today.addDays(admin ? -30 : 0), this);
    m_to = ui::dateEdit(QStringLiteral("returnsTo"), today, this);
    auto *filters = new QHBoxLayout;
    filters->addWidget(ui::plainLabel(T("salesList.from"), this));
    filters->addWidget(m_from);
    filters->addWidget(ui::plainLabel(T("salesList.to"), this));
    filters->addWidget(m_to);
    filters->addStretch();
    for (QDateEdit *d : {m_from, m_to})
        d->setEnabled(admin);
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("returns"));
    ui::setUpTable(m_table, {T("returnsList.number"), T("salesList.date"), T("returnsList.sale"), T("salesList.customer"),
                             T("returnsList.value"), T("returnsList.refunded"), T("salesList.status")});
    ui::stretchColumn(m_table, 3);
    m_details = ui::plainLabel(QString(), this);
    m_details->setObjectName(QStringLiteral("returnDetails"));
    m_details->setWordWrap(true);
    m_reason = new QLineEdit(this);
    m_reason->setObjectName(QStringLiteral("returnVoidReason"));
    m_reason->setPlaceholderText(T("returnsList.voidReason"));
    m_void = ui::button(T("returnsList.void"), QStringLiteral("voidReturn"), this);
    auto *voidRow = new QHBoxLayout;
    voidRow->addWidget(m_reason, 1);
    voidRow->addWidget(m_void);
    m_reason->setVisible(admin);
    m_void->setVisible(admin);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(filters);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_details);
    layout->addLayout(voidRow);
    layout->addWidget(m_message);
    connect(m_from, &QDateEdit::dateChanged, this, &ReturnsListTab::refresh);
    connect(m_to, &QDateEdit::dateChanged, this, &ReturnsListTab::refresh);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &ReturnsListTab::returnChosen);
    ui::setSortReload(m_table, [this]() { refresh(); });
    connect(m_void, &QPushButton::clicked, this, &ReturnsListTab::voidReturn);
    refresh();
}

void ReturnsListTab::refresh()
{
    const int limit = 500;
    const QList<CustomerReturn> list = m_services.returns.returns(
        m_from->date(), m_to->date(), limit,
        ui::listOrder(m_table, {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("sale"),
                                QStringLiteral("customer"), QStringLiteral("value"), QString(), QStringLiteral("status")}));
    ui::setCutShort(m_table, list.size() >= limit);
    const Currency home = m_services.currencies.home();
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const CustomerReturn &r = list.at(i);
        ui::setCell(m_table, i, 0, r.number);
        ui::setRowId(m_table, i, r.id);
        ui::setCell(m_table, i, 1, toStoredDate(r.date));
        ui::setCell(m_table, i, 2, r.saleNumber.isEmpty() ? T("customerReturns.withoutSale") : r.saleNumber);
        ui::setCell(m_table, i, 3, r.customerName);
        ui::setCell(m_table, i, 4, formatAmount(r.value, home.decimals), true);
        ui::setCell(m_table, i, 5, r.refunded > 0 ? formatAmount(r.refunded, home.decimals) : QString(), true);
        ui::setCell(m_table, i, 6, r.voided ? T("salesList.voidStatus") : QString());
        if (r.voided)
            ui::greyRow(m_table, i);
    }
    if (!ui::selectRowById(m_table, m_id))
        m_id = 0;
    m_table->blockSignals(blocked);
    returnChosen();
}

void ReturnsListTab::returnChosen()
{
    m_id = ui::selectedRowId(m_table);
    m_details->clear();
    m_void->setEnabled(false);
    if (m_id == 0)
        return;
    const CustomerReturn r = m_services.returns.customerReturn(m_id);
    const Currency home = m_services.currencies.home();
    QStringList lines;
    for (const ReturnLine &l : r.lines)
        lines << T("returnsList.line").arg(formatQuantity(l.quantity), l.unitSymbol, l.productName,
                                           l.damaged ? T("returnsList.damaged") : QString())
                     .trimmed();
    QStringList parts;
    parts << T("returnsList.details").arg(r.number, r.reasonName, r.clerk) << lines.join(QStringLiteral("; "));
    if (r.reducesOwed > 0)
        parts << T("returnTab.reducesOwed").arg(formatMoney(r.reducesOwed, home));
    if (r.toExchange > 0)
        parts << T("returnsList.exchange").arg(formatMoney(r.toExchange, home), r.exchangeSaleNumber);
    if (r.credited > 0)
        parts << T("returnTab.credited").arg(formatMoney(r.credited, home));
    if (r.voided)
        parts << T("salesList.voidedBecause").arg(r.voidReason);
    m_details->setText(parts.join(QLatin1Char('\n')));
    m_void->setEnabled(!r.voided && r.date == m_services.clock.today());
}

void ReturnsListTab::voidReturn()
{
    if (m_id == 0)
        return;
    try {
        const CustomerReturn r = m_services.returns.customerReturn(m_id);
        if (!ui::confirm(this, T("returnsList.voidConfirm").arg(r.number)))
            return;
        m_services.returns.voidReturn(m_id, m_reason->text());
        m_reason->clear();
        refresh();
        m_message->showOk(T("returnsList.voided").arg(r.number));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- The page ------------------------------------------------------------------------------------------------------

SalesPage::SalesPage(Services &services, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("salesPage"));
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("salesTabs"));
    m_sales = new SalesListTab(services, m_tabs);
    m_return = new CustomerReturnTab(services, m_tabs);
    m_returns = new ReturnsListTab(services, m_tabs);
    m_tabs->addTab(m_sales, T("salesPage.salesTab"));
    m_tabs->addTab(m_return, T("salesPage.returnTab"));
    m_tabs->addTab(m_returns, T("salesPage.returnsTab"));
    m_deliveries = new DeliveriesTab(services, m_tabs);
    m_courierCash = new CourierCashTab(services, m_tabs);
    m_courierFees = new CourierFeesTab(services, m_tabs);
    m_tabs->addTab(m_deliveries, T("salesPage.deliveriesTab"));
    m_tabs->addTab(m_courierCash, T("salesPage.courierCashTab"));
    m_tabs->addTab(m_courierFees, T("salesPage.courierFeesTab"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 12, 22, 10);
    layout->addWidget(ui::headingLabel(T("pages.sales"), this));
    layout->addWidget(m_tabs, 1);
    connect(m_sales, &SalesListTab::returnRequested, this, &SalesPage::startReturn);
    connect(m_return, &CustomerReturnTab::exchangeRequested, this, &SalesPage::exchangeRequested);
    connect(m_return, &CustomerReturnTab::returnSaved, m_returns, &ReturnsListTab::refresh);
    connect(m_tabs, &QTabWidget::currentChanged, this, &SalesPage::refresh);
}

void SalesPage::refresh()
{
    if (QWidget *tab = m_tabs->currentWidget())
        QMetaObject::invokeMethod(tab, "refresh");
}

void SalesPage::showDeliveries()
{
    m_tabs->setCurrentWidget(m_deliveries);
}

void SalesPage::showCourierCash()
{
    m_tabs->setCurrentWidget(m_courierCash);
}

void SalesPage::showReturns()
{
    m_tabs->setCurrentWidget(m_return);
    if (QWidget *find = m_return->findChild<QWidget *>(QStringLiteral("findSale")))
        find->setFocus();
}

void SalesPage::startReturn(qint64 saleId)
{
    m_tabs->setCurrentWidget(m_return);
    m_return->loadSale(saleId);
}

} // namespace sm

#include "payablestabs.h"

#include "error.h"
#include "goodslines.h"
#include "productpicker.h"
#include "quantity.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <algorithm>

#include <QButtonGroup>
#include <QHash>
#include <QMap>
#include <QPair>
#include <QComboBox>
#include <QDateEdit>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSet>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

enum ReturnColumn { ProductColumn, FromColumn, LeftColumn, QuantityColumn, CreditColumn };

void fillCurrencyCombo(QComboBox *combo, Services &services)
{
    const QString keep = combo->currentData().toString();
    const bool blocked = combo->blockSignals(true);
    combo->clear();
    for (const Currency &c : services.currencies.currencies(true))
        combo->addItem(c.code, c.code);
    combo->setCurrentIndex(qMax(0, ui::indexOfData(combo, keep)));
    combo->blockSignals(blocked);
}

} // namespace

// --- Returns to suppliers ---------------------------------------------------------------------------------------

SupplierReturnsTab::SupplierReturnsTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    m_formBox = new QGroupBox(T("supplierReturns.newTitle"), this);
    m_supplier = new QComboBox(m_formBox);
    m_supplier->setObjectName(QStringLiteral("supplier"));
    m_purchase = new QComboBox(m_formBox);
    m_purchase->setObjectName(QStringLiteral("purchase"));
    ui::limitComboWidth(m_purchase, 20);
    m_date = ui::dateEdit(QStringLiteral("date"), services.clock.today(), m_formBox);
    m_reason = new QComboBox(m_formBox);
    m_reason->setObjectName(QStringLiteral("reason"));
    ui::limitComboWidth(m_reason, 10);
    m_location = new QComboBox(m_formBox);
    m_location->setObjectName(QStringLiteral("location"));
    ui::limitComboWidth(m_location, 10);
    auto *head = new QGridLayout;
    head->addWidget(ui::plainLabel(T("supplierReturns.supplier"), m_formBox), 0, 0);
    head->addWidget(m_supplier, 0, 1);
    head->addWidget(ui::plainLabel(T("supplierReturns.purchase"), m_formBox), 0, 2);
    head->addWidget(m_purchase, 0, 3);
    head->addWidget(ui::plainLabel(T("supplierReturns.date"), m_formBox), 1, 0);
    head->addWidget(m_date, 1, 1);
    head->addWidget(ui::plainLabel(T("supplierReturns.reason"), m_formBox), 1, 2);
    head->addWidget(m_reason, 1, 3);
    head->addWidget(ui::plainLabel(T("supplierReturns.leavesFrom"), m_formBox), 2, 0);
    head->addWidget(m_location, 2, 1);
    head->setColumnStretch(1, 1);
    head->setColumnStretch(3, 2);

    m_looseRow = new QWidget(m_formBox);
    m_looseProduct = new ui::ProductPicker(services, m_looseRow);
    m_looseProduct->setObjectName(QStringLiteral("looseProduct"));
    m_looseQuantity = new ui::QuantityEdit(3, m_looseRow);
    m_looseQuantity->setObjectName(QStringLiteral("looseQuantity"));
    m_looseQuantity->setPlaceholderText(T("goodsLines.howMany"));
    m_looseQuantity->setFixedWidth(96);
    m_looseCredit = new ui::NumberEdit(2, m_looseRow);
    m_looseCredit->setObjectName(QStringLiteral("looseCredit"));
    m_looseCredit->setPlaceholderText(T("supplierReturns.creditPlaceholder"));
    m_looseCredit->setFixedWidth(110);
    auto *addLoose = ui::button(T("goodsLines.add"), QStringLiteral("addLine"), m_looseRow);
    auto *looseLayout = new QHBoxLayout(m_looseRow);
    looseLayout->setContentsMargins(0, 0, 0, 0);
    looseLayout->addWidget(m_looseProduct, 1);
    looseLayout->addWidget(m_looseQuantity);
    looseLayout->addWidget(m_looseCredit);
    looseLayout->addWidget(addLoose);

    m_lines = new QTableWidget(m_formBox);
    m_lines->setObjectName(QStringLiteral("lines"));
    ui::setUpTable(m_lines, {T("goodsLines.product"), T("supplierReturns.from"), T("supplierReturns.canGoBack"),
                             T("supplierReturns.returnNow"), T("supplierReturns.credit")});
    ui::keepOrder(m_lines);
    m_lines->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
                             | QAbstractItemView::AnyKeyPressed);
    m_lines->setSelectionBehavior(QAbstractItemView::SelectItems);
    m_lines->setMinimumHeight(110);

    m_creditNote = new QRadioButton(T("supplierReturns.creditNote"), m_formBox);
    m_creditNote->setObjectName(QStringLiteral("creditNote"));
    m_creditNote->setChecked(true);
    m_refund = new QRadioButton(T("supplierReturns.refundInto"), m_formBox);
    m_refund->setObjectName(QStringLiteral("settlement"));
    auto *group = new QButtonGroup(m_formBox);
    group->addButton(m_creditNote);
    group->addButton(m_refund);
    m_refundAccount = new QComboBox(m_formBox);
    m_refundAccount->setObjectName(QStringLiteral("refundAccount"));
    m_refundAmount = new ui::NumberEdit(2, m_formBox);
    m_refundAmount->setObjectName(QStringLiteral("refundAmount"));
    m_refundAmount->setPlaceholderText(T("supplierReturns.atTodaysRate"));
    m_refundAmountRow = ui::withSuffix(m_refundAmount, &m_refundCurrency, m_formBox);
    auto *settleRow = new QHBoxLayout;
    settleRow->addWidget(m_creditNote);
    settleRow->addWidget(m_refund);
    settleRow->addWidget(m_refundAccount, 1);
    settleRow->addWidget(m_refundAmountRow);
    m_note = new QLineEdit(m_formBox);
    m_note->setObjectName(QStringLiteral("note"));
    m_note->setPlaceholderText(T("supplierReturns.notePlaceholder"));
    m_total = ui::plainLabel(QString(), m_formBox);
    m_total->setObjectName(QStringLiteral("returnTotal"));
    auto *post = ui::button(T("supplierReturns.post"), QStringLiteral("postReturn"), m_formBox);
    auto *postRow = new QHBoxLayout;
    postRow->addWidget(m_note, 1);
    postRow->addWidget(m_total);
    postRow->addWidget(post);
    auto *formLayout = new QVBoxLayout(m_formBox);
    formLayout->addLayout(head);
    formLayout->addWidget(m_looseRow);
    formLayout->addWidget(m_lines, 1);
    formLayout->addWidget(ui::hintLabel(T("supplierReturns.hint"), m_formBox));
    formLayout->addLayout(settleRow);
    formLayout->addLayout(postRow);

    m_listBox = new QGroupBox(T("supplierReturns.listTitle"), this);
    m_returns = new QTableWidget(m_listBox);
    m_returns->setObjectName(QStringLiteral("returns"));
    ui::setUpTable(m_returns, {T("supplierReturns.number"), T("supplierReturns.date"), T("supplierReturns.supplier"),
                               T("supplierReturns.credit")});
    ui::stretchColumn(m_returns, 2);
    ui::setSortReload(m_returns, [this]() { showList(); });
    m_reverseReason = new QLineEdit(m_listBox);
    m_reverseReason->setObjectName(QStringLiteral("reason"));
    m_reverseReason->setPlaceholderText(T("supplierReturns.reversePlaceholder"));
    auto *reverse = ui::button(T("supplierReturns.reverse"), QStringLiteral("reverseReturn"), m_listBox);
    auto *reverseRow = new QHBoxLayout;
    reverseRow->addWidget(m_reverseReason, 1);
    reverseRow->addWidget(reverse);
    auto *listLayout = new QVBoxLayout(m_listBox);
    listLayout->addWidget(m_returns, 1);
    listLayout->addLayout(reverseRow);
    m_listBox->setFixedWidth(300);

    m_message = new ui::MessageLine(this);
    auto *columns = new QHBoxLayout;
    columns->addWidget(m_formBox, 1);
    columns->addWidget(m_listBox);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_supplier, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SupplierReturnsTab::supplierChanged);
    connect(m_purchase, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SupplierReturnsTab::purchaseChanged);
    connect(m_creditNote, &QRadioButton::toggled, this, &SupplierReturnsTab::settlementChanged);
    connect(m_refundAccount, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &SupplierReturnsTab::settlementChanged);
    connect(m_lines, &QTableWidget::itemChanged, this, &SupplierReturnsTab::lineEdited);
    connect(m_looseProduct, &ui::ProductPicker::productChosen, this, [this](qint64 id) {
        if (id != 0)
            m_looseQuantity->setDecimals(m_services.products.product(id).unitDecimals);
        m_looseQuantity->setFocus();
    });
    connect(m_looseCredit, &QLineEdit::returnPressed, this, &SupplierReturnsTab::addLooseLine);
    connect(addLoose, &QPushButton::clicked, this, &SupplierReturnsTab::addLooseLine);
    connect(post, &QPushButton::clicked, this, &SupplierReturnsTab::postReturn);
    connect(reverse, &QPushButton::clicked, this, &SupplierReturnsTab::reverseReturn);

    refresh();
    supplierChanged();
}

void SupplierReturnsTab::refresh()
{
    const qint64 supplier = m_supplier->currentData().toLongLong();
    fillSupplierCombo(m_supplier, m_services, false);
    const qint64 keepReason = m_reason->currentData().toLongLong();
    m_reason->clear();
    for (const ListItem &r : m_services.lists.items(ListKind::SupplierReturnReason, true))
        m_reason->addItem(r.name, r.id);
    m_reason->setCurrentIndex(qMax(0, ui::indexOfData(m_reason, keepReason)));
    const qint64 keepLocation = m_location->currentData().toLongLong();
    m_location->clear();
    for (const Location &l : m_services.lists.locations(true)) {
        if (l.kind != LocationKind::Damaged)
            m_location->addItem(l.name, l.id);
    }
    m_location->setCurrentIndex(qMax(0, ui::indexOfData(m_location, keepLocation)));
    fillAccountCombo(m_refundAccount, m_services);
    if (m_supplier->currentData().toLongLong() != supplier)
        supplierChanged();
    showList();
    settlementChanged();
}

void SupplierReturnsTab::fillPurchases()
{
    const bool blocked = m_purchase->blockSignals(true);
    m_purchase->clear();
    m_purchase->addItem(T("supplierReturns.noPurchase"), qint64(0));
    PurchaseFilter f;
    f.supplierId = m_supplier->currentData().toLongLong();
    f.limit = 100;
    if (f.supplierId != 0) {
        for (const Purchase &p : m_services.purchases.purchases(f)) {
            if (!p.reversed)
                m_purchase->addItem(T("supplierReturns.purchaseItem")
                                        .arg(p.number, toStoredDate(p.receivedDate), p.invoiceNumber)
                                        .trimmed(),
                                    p.id);
        }
    }
    m_purchase->setCurrentIndex(m_purchase->count() > 1 ? 1 : 0);
    m_purchase->blockSignals(blocked);
}

void SupplierReturnsTab::supplierChanged()
{
    fillPurchases();
    purchaseChanged();
}

void SupplierReturnsTab::startFor(qint64 purchaseId)
{
    const Purchase p = m_services.purchases.purchase(purchaseId);
    const int supplierIndex = ui::indexOfData(m_supplier, p.supplierId);
    if (supplierIndex < 0)
        return;
    m_supplier->blockSignals(true);
    m_supplier->setCurrentIndex(supplierIndex);
    m_supplier->blockSignals(false);
    fillPurchases();
    m_purchase->blockSignals(true);
    m_purchase->setCurrentIndex(qMax(0, ui::indexOfData(m_purchase, purchaseId)));
    m_purchase->blockSignals(false);
    purchaseChanged();
    m_message->clearMessage();
    m_lines->setFocus();
    if (m_lines->rowCount() > 0)
        m_lines->setCurrentCell(0, QuantityColumn);
}

QString SupplierReturnsTab::returnCurrency() const
{
    const qint64 purchase = m_purchase->currentData().toLongLong();
    if (purchase != 0)
        return m_services.purchases.purchase(purchase).currency;
    const qint64 supplier = m_supplier->currentData().toLongLong();
    return supplier != 0 ? m_services.suppliers.supplier(supplier).currency : m_services.currencies.homeCode();
}

void SupplierReturnsTab::purchaseChanged()
{
    m_rows.clear();
    const qint64 purchase = m_purchase->currentData().toLongLong();
    m_looseRow->setVisible(purchase == 0 && m_supplier->currentData().toLongLong() != 0);
    QHash<qint64, qint64> lineOfProduct; // the first purchase line of each product with something left
    if (purchase != 0) {
        for (const ReturnableLine &l : m_services.supplierReturns.returnable(purchase)) {
            if (l.left() <= 0)
                continue;
            Row r;
            r.purchaseLineId = l.purchaseLineId;
            r.productId = l.productId;
            r.product = l.productName;
            r.unit = l.unitSymbol;
            r.unitDecimals = l.unitDecimals;
            r.left = l.left();
            m_rows.append(r);
            if (!lineOfProduct.contains(l.productId))
                lineOfProduct.insert(l.productId, l.purchaseLineId);
        }
    }
    // Damaged goods marked to go back (FR-G9): of the purchase's products, or any without a purchase.
    for (const DamageReport &d : m_services.damage.reports()) {
        if (d.status != DamageStatus::ToReturn || d.quantityLeft <= 0)
            continue;
        if (purchase != 0 && !lineOfProduct.contains(d.productId))
            continue;
        Row r;
        r.purchaseLineId = lineOfProduct.value(d.productId);
        r.productId = d.productId;
        r.product = d.productName;
        r.unit = d.unitSymbol;
        r.unitDecimals = m_services.products.product(d.productId).unitDecimals;
        r.damageReportId = d.id;
        r.from = T("supplierReturns.fromDamaged").arg(d.number);
        r.left = d.quantityLeft;
        m_rows.append(r);
    }
    const Currency c = m_services.currencies.currency(returnCurrency());
    m_looseCredit->setDecimals(c.decimals);
    showRows();
    settlementChanged();
}

void SupplierReturnsTab::settlementChanged()
{
    const bool refund = m_refund->isChecked();
    m_refundAccount->setEnabled(refund);
    const qint64 account = m_refundAccount->currentData().toLongLong();
    const QString accountCurrency = account != 0 ? m_services.money.account(account).currency : QString();
    // A refund into an account in another currency says what came in; empty works it out at the day's rates.
    const bool otherCurrency = refund && !accountCurrency.isEmpty() && accountCurrency != returnCurrency();
    m_refundAmountRow->setVisible(otherCurrency);
    if (otherCurrency) {
        m_refundCurrency->setText(accountCurrency);
        m_refundAmount->setDecimals(m_services.currencies.currency(accountCurrency).decimals);
    }
}

qint64 SupplierReturnsTab::shownCredit(const Row &row) const
{
    if (row.credit >= 0)
        return row.credit;
    if (row.purchaseLineId != 0 && row.quantity > 0)
        return m_services.supplierReturns.defaultCredit(row.purchaseLineId, row.quantity);
    return -1;
}

void SupplierReturnsTab::showRows()
{
    const bool blocked = m_lines->blockSignals(true);
    m_lines->setRowCount(0);
    m_lines->setRowCount(m_rows.size());
    for (int i = 0; i < m_rows.size(); ++i)
        showRow(i);
    m_lines->resizeColumnsToContents();
    m_lines->horizontalHeader()->setStretchLastSection(true);
    m_lines->blockSignals(blocked);
    updateTotal();
}

void SupplierReturnsTab::showRow(int i)
{
    const Row &r = m_rows.at(i);
    const int decimals = m_services.currencies.currency(returnCurrency()).decimals;
    const qint64 credit = shownCredit(r);
    const QStringList cells = {r.product,
                               r.from.isEmpty() ? m_location->currentText() : r.from,
                               r.left < 0 ? QString() : QStringLiteral("%1 %2").arg(formatQuantity(r.left), r.unit),
                               r.quantity == 0 ? QString() : formatQuantity(r.quantity),
                               credit < 0 ? QString() : formatAmount(credit, decimals)};
    const bool blocked = m_lines->blockSignals(true);
    for (int c = 0; c < cells.size(); ++c) {
        QTableWidgetItem *item = m_lines->item(i, c);
        if (!item) {
            item = new QTableWidgetItem;
            if (c >= LeftColumn)
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_lines->setItem(i, c, item);
        }
        item->setText(cells.at(c));
        Qt::ItemFlags flags = item->flags() & ~Qt::ItemIsEditable;
        if (c == QuantityColumn || c == CreditColumn)
            flags |= Qt::ItemIsEditable;
        item->setFlags(flags);
        // A credit worked out from the price paid is grey until it is typed over.
        if (c == CreditColumn)
            item->setForeground(r.credit >= 0 ? ui::themeColor(QStringLiteral("text"))
                                              : ui::themeColor(QStringLiteral("muted")));
    }
    m_lines->blockSignals(blocked);
}

void SupplierReturnsTab::lineEdited(QTableWidgetItem *item)
{
    const int i = item ? item->row() : -1;
    if (i < 0 || i >= m_rows.size())
        return;
    Row &r = m_rows[i];
    const QString text = item->text().trimmed();
    if (item->column() == QuantityColumn) {
        qint64 quantity = 0;
        if (!text.isEmpty() && (!parseQuantity(text, r.unitDecimals, &quantity) || quantity < 0))
            m_message->showError(T("products.quantityInvalid"));
        else if (r.left >= 0 && quantity > r.left)
            m_message->showError(T("supplierReturns.moreThanLeft").arg(formatQuantity(r.left), r.unit));
        else {
            r.quantity = quantity;
            m_message->clearMessage();
        }
    } else if (item->column() == CreditColumn) {
        qint64 credit = 0;
        if (text.isEmpty())
            r.credit = -1;
        else if (!parseAmount(text, m_services.currencies.currency(returnCurrency()).decimals, &credit))
            m_message->showError(T("products.priceInvalid"));
        else
            r.credit = credit;
    }
    // In place: rebuilding the table here would delete the item it is still signalling about.
    showRow(i);
    updateTotal();
}

void SupplierReturnsTab::addLooseLine()
{
    if (m_looseProduct->productId() == 0 && !m_looseProduct->pickTyped()) {
        m_message->showError(T("stockEntries.chooseProduct"));
        ui::focusField(this, QStringLiteral("looseProduct"));
        return;
    }
    qint64 quantity = 0;
    if (!m_looseQuantity->quantity(&quantity) || quantity <= 0) {
        m_message->showError(T("stock.quantityMissing"));
        ui::focusField(this, QStringLiteral("looseQuantity"));
        return;
    }
    qint64 credit = 0;
    if (!m_looseCredit->value(&credit, false)) {
        m_message->showError(T("returns.creditMissing"));
        ui::focusField(this, QStringLiteral("looseCredit"));
        return;
    }
    const Product p = m_services.products.product(m_looseProduct->productId());
    Row r;
    r.productId = p.id;
    r.product = p.name;
    r.unit = p.unitSymbol;
    r.unitDecimals = p.unitDecimals;
    r.quantity = quantity;
    r.credit = credit;
    m_rows.append(r);
    showRows();
    m_looseProduct->clearProduct();
    m_looseQuantity->clear();
    m_looseCredit->clear();
    for (QWidget *w : {static_cast<QWidget *>(m_looseProduct), static_cast<QWidget *>(m_looseQuantity),
                       static_cast<QWidget *>(m_looseCredit)})
        ui::markField(w, false);
    m_looseProduct->setFocus();
}

void SupplierReturnsTab::updateTotal()
{
    qint64 total = 0;
    bool any = false;
    for (const Row &r : m_rows) {
        if (r.quantity <= 0)
            continue;
        any = true;
        total += qMax<qint64>(0, shownCredit(r));
    }
    m_total->setText(any ? T("supplierReturns.totalCredit")
                               .arg(formatMoneyCode(total, m_services.currencies.currency(returnCurrency())))
                         : QString());
}

void SupplierReturnsTab::postReturn()
{
    SupplierReturnInput in;
    in.supplierId = m_supplier->currentData().toLongLong();
    in.purchaseId = m_purchase->currentData().toLongLong();
    in.date = m_date->date();
    in.reasonId = m_reason->currentData().toLongLong();
    in.note = m_note->text();
    in.settlement = m_refund->isChecked() ? ReturnSettlement::Refund : ReturnSettlement::CreditNote;
    if (in.settlement == ReturnSettlement::Refund) {
        in.refundAccountId = m_refundAccount->currentData().toLongLong();
        if (!m_refundAmountRow->isHidden() && !m_refundAmount->value(&in.refundAmount)) {
            m_message->showError(T("products.priceInvalid"));
            ui::focusField(m_formBox, QStringLiteral("refundAmount"));
            return;
        }
    }
    const qint64 location = m_location->currentData().toLongLong();
    for (const Row &r : m_rows) {
        if (r.quantity <= 0)
            continue;
        SupplierReturnLineInput l;
        l.purchaseLineId = r.purchaseLineId;
        l.productId = r.productId;
        l.damageReportId = r.damageReportId;
        l.locationId = r.damageReportId != 0 ? 0 : location;
        l.quantity = r.quantity;
        l.credit = r.credit;
        in.lines.append(l);
    }
    if (in.lines.isEmpty()) {
        m_message->showError(T("supplierReturns.nothingToReturn"));
        m_lines->setFocus();
        return;
    }
    try {
        const qint64 id = m_services.supplierReturns.post(in);
        const SupplierReturn r = m_services.supplierReturns.supplierReturn(id);
        m_note->clear();
        for (QWidget *w : m_formBox->findChildren<QWidget *>())
            ui::markField(w, false);
        purchaseChanged();
        showList();
        const QString credit = formatMoneyCode(r.credit, m_services.currencies.currency(r.currency));
        m_message->showOk(r.settlement == ReturnSettlement::Refund ? T("supplierReturns.postedRefund").arg(r.number, credit)
                                                                   : T("supplierReturns.postedCredit").arg(r.number, credit));
    } catch (const Error &e) {
        m_message->showError(e, m_formBox);
    }
}

void SupplierReturnsTab::showList()
{
    const qint64 keep = ui::selectedRowId(m_returns);
    const QList<SupplierReturn> list = m_services.supplierReturns.returns(
        0, 200,
        ui::listOrder(m_returns, {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("supplier"),
                                  QStringLiteral("credit")}));
    m_returns->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const SupplierReturn &r = list.at(i);
        ui::setCell(m_returns, i, 0, r.number);
        ui::setRowId(m_returns, i, r.id);
        ui::setCell(m_returns, i, 1, toStoredDate(r.date));
        ui::setCell(m_returns, i, 2, r.supplierName);
        QString credit = formatMoneyCode(r.credit, m_services.currencies.currency(r.currency));
        if (r.settlement == ReturnSettlement::Refund)
            credit = T("supplierReturns.refunded").arg(credit);
        if (r.reversed)
            credit = T("stockEntries.reversedMark").arg(credit);
        ui::setCell(m_returns, i, 3, credit, true);
        ui::setSortValue(m_returns, i, 3, r.homeCredit);
        if (r.reversed)
            ui::greyRow(m_returns, i);
    }
    ui::setCutShort(m_returns, list.size() >= 200);
    ui::selectRowById(m_returns, keep);
}

void SupplierReturnsTab::reverseReturn()
{
    const qint64 id = ui::selectedRowId(m_returns);
    if (id == 0) {
        m_message->showError(T("supplierReturns.chooseReturn"));
        return;
    }
    const SupplierReturn r = m_services.supplierReturns.supplierReturn(id);
    if (m_reverseReason->text().trimmed().isEmpty()) {
        m_message->showError(T("stock.reverseReasonMissing"));
        ui::focusField(m_listBox, QStringLiteral("reason"));
        return;
    }
    if (!ui::confirm(this, T("supplierReturns.reverseConfirm").arg(r.number)))
        return;
    try {
        m_services.supplierReturns.reverse(id, m_reverseReason->text());
        m_reverseReason->clear();
        ui::markField(m_reverseReason, false);
        purchaseChanged();
        showList();
        m_message->showOk(T("supplierReturns.reversed").arg(r.number));
    } catch (const Error &e) {
        m_message->showError(e, m_listBox);
    }
}

// --- Payments to suppliers --------------------------------------------------------------------------------------

SupplierPaymentsTab::SupplierPaymentsTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    auto *formBox = new QGroupBox(T("supplierPayments.newTitle"), this);
    m_supplier = new QComboBox(formBox);
    m_supplier->setObjectName(QStringLiteral("supplier"));
    m_date = ui::dateEdit(QStringLiteral("date"), services.clock.today(), formBox);
    m_account = new QComboBox(formBox);
    m_account->setObjectName(QStringLiteral("account"));
    m_amount = new ui::NumberEdit(2, formBox);
    m_amount->setObjectName(QStringLiteral("accountAmount"));
    m_currency = new QComboBox(formBox);
    m_currency->setObjectName(QStringLiteral("currency"));
    m_currency->setProperty("plainList", true);
    m_agreed = new ui::NumberEdit(2, formBox);
    m_agreed->setObjectName(QStringLiteral("agreedAmount"));
    m_agreed->setPlaceholderText(T("supplierPayments.agreedPlaceholder"));
    m_agreedRow = ui::withSuffix(m_agreed, &m_agreedCurrency, formBox);
    m_agreedLabel = ui::plainLabel(T("supplierPayments.agreed"), formBox);
    m_preview = ui::hintLabel(QString(), formBox);
    m_preview->setObjectName(QStringLiteral("paymentPreview"));
    m_preview->setWordWrap(true);
    m_reference = new QLineEdit(formBox);
    m_reference->setObjectName(QStringLiteral("reference"));
    m_note = new QLineEdit(formBox);
    m_note->setObjectName(QStringLiteral("note"));
    auto *form = new QFormLayout;
    form->addRow(T("supplierPayments.supplier"), m_supplier);
    form->addRow(T("supplierPayments.date"), m_date);
    form->addRow(T("supplierPayments.from"), m_account);
    form->addRow(T("supplierPayments.amount"), ui::withSuffix(m_amount, &m_accountCurrency, formBox));
    form->addRow(T("supplierPayments.paysOff"), m_currency);
    form->addRow(m_agreedLabel, m_agreedRow);
    form->addRow(QString(), m_preview);
    auto *referenceRow = new QHBoxLayout;
    referenceRow->addWidget(m_reference, 1);
    referenceRow->addWidget(ui::plainLabel(T("supplierPayments.note"), formBox));
    referenceRow->addWidget(m_note, 2);
    form->addRow(T("supplierPayments.reference"), referenceRow);
    auto *formWidget = new QWidget(formBox);
    formWidget->setLayout(form);
    formWidget->setFixedWidth(400);

    m_open = new QTableWidget(formBox);
    m_open->setObjectName(QStringLiteral("openPurchases"));
    ui::setUpTable(m_open, {T("purchaseList.number"), T("purchaseList.invoice"), T("purchaseList.due"),
                            T("purchaseList.owed")});
    ui::keepOrder(m_open);
    auto *pay = ui::button(T("supplierPayments.pay"), QStringLiteral("payNow"), formBox);
    auto *openBox = new QVBoxLayout;
    openBox->addWidget(ui::plainLabel(T("supplierPayments.payFirst"), formBox));
    openBox->addWidget(m_open, 1);
    auto *payRow = new QHBoxLayout;
    payRow->addWidget(ui::hintLabel(T("supplierPayments.hint"), formBox), 1);
    payRow->addWidget(pay, 0, Qt::AlignBottom);
    openBox->addLayout(payRow);
    auto *formLayout = new QHBoxLayout(formBox);
    formLayout->addWidget(formWidget);
    formLayout->addLayout(openBox, 1);

    auto *listBox = new QGroupBox(T("supplierPayments.listTitle"), this);
    m_payments = new QTableWidget(listBox);
    m_payments->setObjectName(QStringLiteral("payments"));
    ui::setUpTable(m_payments, {T("supplierPayments.number"), T("supplierPayments.date"),
                                T("supplierPayments.supplier"), T("supplierPayments.from"),
                                T("supplierPayments.paidColumn"), T("supplierPayments.paysOff"),
                                T("supplierPayments.unused")});
    ui::setSortReload(m_payments, [this]() { showList(); });
    m_payments->setMinimumHeight(100);
    m_voidReason = new QLineEdit(listBox);
    m_voidReason->setObjectName(QStringLiteral("reason"));
    m_voidReason->setPlaceholderText(T("supplierPayments.voidPlaceholder"));
    auto *voidButton = ui::button(T("supplierPayments.void"), QStringLiteral("voidPayment"), listBox);
    auto *voidRow = new QHBoxLayout;
    voidRow->addWidget(m_voidReason, 1);
    voidRow->addWidget(voidButton);
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addWidget(m_payments, 1);
    listLayout->addLayout(voidRow);

    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addWidget(formBox, 3);
    layout->addWidget(listBox, 2);
    layout->addWidget(m_message);

    connect(m_supplier, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SupplierPaymentsTab::supplierChanged);
    connect(m_account, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SupplierPaymentsTab::currencyChanged);
    connect(m_currency, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SupplierPaymentsTab::currencyChanged);
    connect(m_date, &QDateEdit::dateChanged, this, &SupplierPaymentsTab::updatePreview);
    connect(m_amount, &ui::NumberEdit::valueEdited, this, &SupplierPaymentsTab::updatePreview);
    connect(m_agreed, &ui::NumberEdit::valueEdited, this, &SupplierPaymentsTab::updatePreview);
    connect(pay, &QPushButton::clicked, this, &SupplierPaymentsTab::payNow);
    connect(voidButton, &QPushButton::clicked, this, &SupplierPaymentsTab::voidPayment);

    refresh();
    supplierChanged();
}

void SupplierPaymentsTab::refresh()
{
    const qint64 supplier = m_supplier->currentData().toLongLong();
    fillSupplierCombo(m_supplier, m_services, false);
    fillAccountCombo(m_account, m_services);
    fillCurrencyCombo(m_currency, m_services);
    if (m_supplier->currentData().toLongLong() != supplier)
        supplierChanged();
    else
        currencyChanged();
    showList();
}

void SupplierPaymentsTab::supplierChanged()
{
    const qint64 id = m_supplier->currentData().toLongLong();
    if (id == 0)
        return;
    // What is owed in the supplier's own currency first; otherwise in whatever currency something is owed.
    const Supplier s = m_services.suppliers.supplier(id);
    QString currency = s.currency;
    const QList<OpenPurchase> open = m_services.payables.openPurchases(id);
    bool ownOwed = false;
    for (const OpenPurchase &o : open)
        ownOwed = ownOwed || o.currency == s.currency;
    if (!ownOwed && !open.isEmpty())
        currency = open.first().currency;
    const int index = ui::indexOfData(m_currency, currency);
    m_currency->blockSignals(true);
    m_currency->setCurrentIndex(qMax(0, index));
    m_currency->blockSignals(false);
    currencyChanged();
}

void SupplierPaymentsTab::startFor(qint64 purchaseId)
{
    const Purchase p = m_services.purchases.purchase(purchaseId);
    const int index = ui::indexOfData(m_supplier, p.supplierId);
    if (index < 0)
        return;
    m_supplier->blockSignals(true);
    m_supplier->setCurrentIndex(index);
    m_supplier->blockSignals(false);
    m_currency->blockSignals(true);
    m_currency->setCurrentIndex(qMax(0, ui::indexOfData(m_currency, p.currency)));
    m_currency->blockSignals(false);
    currencyChanged();
    fillOpen({purchaseId});
    // The amount still owed, when the account is in the purchase's currency.
    const qint64 account = m_account->currentData().toLongLong();
    if (account != 0 && m_services.money.account(account).currency == p.currency)
        m_amount->setValue(p.outstanding);
    updatePreview();
    m_message->clearMessage();
    m_amount->setFocus();
    m_amount->selectAll();
}

void SupplierPaymentsTab::currencyChanged()
{
    const qint64 account = m_account->currentData().toLongLong();
    const QString paid = m_currency->currentData().toString();
    if (account == 0 || paid.isEmpty())
        return;
    const Currency accountCurrency = m_services.currencies.currency(m_services.money.account(account).currency);
    const Currency paidCurrency = m_services.currencies.currency(paid);
    m_accountCurrency->setText(accountCurrency.code);
    m_amount->setDecimals(accountCurrency.decimals);
    const bool differs = accountCurrency.code != paidCurrency.code;
    m_agreedLabel->setVisible(differs);
    m_agreedRow->setVisible(differs);
    m_agreedCurrency->setText(paidCurrency.code);
    m_agreed->setDecimals(paidCurrency.decimals);
    fillOpen();
    updatePreview();
}

void SupplierPaymentsTab::fillOpen(const QList<qint64> &ticked)
{
    QList<qint64> keep = ticked;
    if (keep.isEmpty()) {
        for (int i = 0; i < m_open->rowCount(); ++i) {
            if (m_open->item(i, 0)->checkState() == Qt::Checked)
                keep << ui::rowId(m_open, i);
        }
    }
    const qint64 supplier = m_supplier->currentData().toLongLong();
    const QString currency = m_currency->currentData().toString();
    const QList<OpenPurchase> open =
        supplier != 0 ? m_services.payables.openPurchases(supplier, currency) : QList<OpenPurchase>();
    const QDate today = m_services.clock.today();
    m_open->setRowCount(open.size());
    for (int i = 0; i < open.size(); ++i) {
        const OpenPurchase &o = open.at(i);
        const Currency c = m_services.currencies.currency(o.currency);
        ui::setCell(m_open, i, 0, o.number);
        ui::setRowId(m_open, i, o.purchaseId);
        m_open->item(i, 0)->setFlags(m_open->item(i, 0)->flags() | Qt::ItemIsUserCheckable);
        m_open->item(i, 0)->setCheckState(keep.contains(o.purchaseId) ? Qt::Checked : Qt::Unchecked);
        ui::setCell(m_open, i, 1, o.invoiceNumber);
        ui::setCell(m_open, i, 2, toStoredDate(o.dueDate));
        ui::setCell(m_open, i, 3, formatAmount(o.outstanding, c.decimals), true);
        if (o.dueDate < today)
            m_open->item(i, 2)->setForeground(ui::themeColor(QStringLiteral("danger")));
    }
    m_open->resizeColumnsToContents();
    m_open->horizontalHeader()->setStretchLastSection(true);
}

void SupplierPaymentsTab::updatePreview()
{
    SupplierPaymentInput in;
    in.supplierId = m_supplier->currentData().toLongLong();
    in.date = m_date->date();
    in.accountId = m_account->currentData().toLongLong();
    in.currency = m_currency->currentData().toString();
    if (in.supplierId == 0 || in.accountId == 0 || !m_amount->value(&in.accountAmount) || in.accountAmount <= 0) {
        m_preview->clear();
        return;
    }
    if (!m_agreedRow->isHidden())
        m_agreed->value(&in.agreedAmount);
    qint64 amount = 0;
    qint64 rate = 0;
    qint64 home = 0;
    try {
        m_services.payables.preview(in, &amount, &rate, &home);
        const Currency c = m_services.currencies.currency(in.currency);
        QString text = T("supplierPayments.paysOffAmount").arg(formatMoneyCode(amount, c));
        if (in.currency != m_services.currencies.homeCode())
            text += QLatin1Char(' ') + T("supplierPayments.atRate").arg(in.currency, formatRate(rate),
                                                                        m_services.currencies.homeCode());
        qint64 owed = 0;
        for (const OpenPurchase &o : m_services.payables.openPurchases(in.supplierId, in.currency))
            owed += o.outstanding;
        if (amount > owed)
            text += QLatin1Char(' ') + T("supplierPayments.becomesCredit").arg(formatMoneyCode(amount - owed, c));
        m_preview->setText(text);
    } catch (const Error &e) {
        m_preview->setText(e.message());
    }
}

void SupplierPaymentsTab::payNow()
{
    SupplierPaymentInput in;
    in.supplierId = m_supplier->currentData().toLongLong();
    in.date = m_date->date();
    in.accountId = m_account->currentData().toLongLong();
    in.currency = m_currency->currentData().toString();
    in.reference = m_reference->text();
    in.note = m_note->text();
    if (in.supplierId == 0) {
        m_message->showError(T("receive.chooseSupplier"));
        ui::focusField(this, QStringLiteral("supplier"));
        return;
    }
    if (!m_amount->value(&in.accountAmount, false) || in.accountAmount <= 0) {
        m_message->showError(T("payables.amountMissing"));
        ui::focusField(this, QStringLiteral("accountAmount"));
        return;
    }
    if (!m_agreedRow->isHidden() && !m_agreed->value(&in.agreedAmount)) {
        m_message->showError(T("products.priceInvalid"));
        ui::focusField(this, QStringLiteral("agreedAmount"));
        return;
    }
    for (int i = 0; i < m_open->rowCount(); ++i) {
        if (m_open->item(i, 0)->checkState() == Qt::Checked)
            in.purchaseIds << ui::rowId(m_open, i);
    }
    try {
        const qint64 id = m_services.payables.pay(in);
        const SupplierPayment p = m_services.payables.payment(id);
        m_amount->clear();
        m_agreed->clear();
        m_reference->clear();
        m_note->clear();
        for (QWidget *w : findChildren<QWidget *>())
            ui::markField(w, false);
        m_open->setRowCount(0);
        fillOpen();
        showList();
        updatePreview();
        const Currency c = m_services.currencies.currency(p.currency);
        QString done = T("supplierPayments.paid").arg(p.number, formatMoneyCode(p.amount, c));
        if (p.unused > 0)
            done += QLatin1Char(' ') + T("supplierPayments.creditLeft").arg(formatMoneyCode(p.unused, c));
        m_message->showOk(done);
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void SupplierPaymentsTab::showList()
{
    const qint64 keep = ui::selectedRowId(m_payments);
    const QList<SupplierPayment> list = m_services.payables.payments(
        0, 200,
        ui::listOrder(m_payments, {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("supplier"),
                                   QStringLiteral("account"), QStringLiteral("paid"), QStringLiteral("paysOff"),
                                   QStringLiteral("unused")}));
    m_payments->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const SupplierPayment &p = list.at(i);
        const Currency paid = m_services.currencies.currency(p.accountCurrency);
        const Currency c = m_services.currencies.currency(p.currency);
        ui::setCell(m_payments, i, 0, p.number);
        ui::setRowId(m_payments, i, p.id);
        ui::setCell(m_payments, i, 1, toStoredDate(p.date));
        ui::setCell(m_payments, i, 2, p.supplierName);
        ui::setCell(m_payments, i, 3, p.accountName);
        ui::setCell(m_payments, i, 4, formatMoneyCode(p.accountAmount, paid), true);
        ui::setCell(m_payments, i, 5, p.voided ? T("supplierPayments.voided") : formatMoneyCode(p.amount, c), true);
        ui::setSortValue(m_payments, i, 4, p.homeAmount);
        if (!p.voided)
            ui::setSortValue(m_payments, i, 5, p.homeAmount);
        ui::setCell(m_payments, i, 6, p.voided || p.unused == 0 ? QString() : formatAmount(p.unused, c.decimals), true);
        if (p.voided)
            ui::greyRow(m_payments, i);
    }
    ui::setCutShort(m_payments, list.size() >= 200);
    m_payments->resizeColumnsToContents();
    m_payments->horizontalHeader()->setStretchLastSection(true);
    ui::selectRowById(m_payments, keep);
}

void SupplierPaymentsTab::voidPayment()
{
    const qint64 id = ui::selectedRowId(m_payments);
    if (id == 0) {
        m_message->showError(T("supplierPayments.choosePayment"));
        return;
    }
    const SupplierPayment p = m_services.payables.payment(id);
    if (m_voidReason->text().trimmed().isEmpty()) {
        m_message->showError(T("payables.voidReasonMissing"));
        ui::focusField(this, QStringLiteral("reason"));
        return;
    }
    if (!ui::confirm(this, T("supplierPayments.voidConfirm").arg(p.number)))
        return;
    try {
        m_services.payables.voidPayment(id, m_voidReason->text());
        m_voidReason->clear();
        ui::markField(m_voidReason, false);
        fillOpen();
        showList();
        m_message->showOk(T("supplierPayments.voidedOk").arg(p.number));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- What is due ------------------------------------------------------------------------------------------------

DueTab::DueTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    m_summary = ui::plainLabel(QString(), this);
    m_summary->setObjectName(QStringLiteral("dueSummary"));
    m_summary->setWordWrap(true);
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("due"));
    ui::setUpTable(m_table, {T("due.dueDate"), T("due.when"), T("due.supplier"), T("purchaseList.number"),
                             T("purchaseList.invoice"), T("purchaseList.owed")});
    auto *pay = ui::button(T("purchaseList.pay"), QStringLiteral("payPurchase"), this);
    m_changes = new QTableWidget(this);
    m_changes->setObjectName(QStringLiteral("priceChanges"));
    ui::setUpTable(m_changes, {T("supplierPage.date"), T("purchaseList.number"), T("due.supplier"),
                               T("goodsLines.product"), T("goodsLines.change")});
    m_changes->setMinimumHeight(90);
    m_message = new ui::MessageLine(this);
    auto *payRow = new QHBoxLayout;
    payRow->addWidget(m_summary, 1);
    payRow->addWidget(pay);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(payRow);
    layout->addWidget(m_table, 3);
    layout->addWidget(ui::titleLabel(T("due.priceChanges"), this));
    layout->addWidget(m_changes, 2);
    layout->addWidget(m_message);
    connect(pay, &QPushButton::clicked, this, &DueTab::pay);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &DueTab::pay);
    refresh();
}

void DueTab::refresh()
{
    const QDate today = m_services.clock.today();
    QList<OpenPurchase> open = m_services.payables.openPurchases();
    std::stable_sort(open.begin(), open.end(),
                     [](const OpenPurchase &a, const OpenPurchase &b) { return a.dueDate < b.dueDate; });
    QMap<QString, QPair<qint64, qint64>> totals; // currency: owed, overdue
    m_table->setRowCount(open.size());
    for (int i = 0; i < open.size(); ++i) {
        const OpenPurchase &o = open.at(i);
        const Currency c = m_services.currencies.currency(o.currency);
        const qint64 days = today.daysTo(o.dueDate);
        ui::setCell(m_table, i, 0, toStoredDate(o.dueDate));
        ui::setRowId(m_table, i, o.purchaseId);
        ui::setCell(m_table, i, 1, days < 0    ? T("due.overdueDays", int(-days))
                                   : days == 0 ? T("due.today")
                                               : T("due.inDays", int(days)));
        ui::setCell(m_table, i, 2, o.supplierName);
        ui::setCell(m_table, i, 3, o.number);
        ui::setCell(m_table, i, 4, o.invoiceNumber);
        ui::setCell(m_table, i, 5, formatMoneyCode(o.outstanding, c), true);
        if (days < 0)
            m_table->item(i, 1)->setForeground(ui::themeColor(QStringLiteral("danger")));
        else if (days <= 7)
            m_table->item(i, 1)->setForeground(ui::themeColor(QStringLiteral("warning")));
        totals[o.currency].first += o.outstanding;
        if (days < 0)
            totals[o.currency].second += o.outstanding;
    }
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setStretchLastSection(true);
    QStringList parts;
    for (auto it = totals.constBegin(); it != totals.constEnd(); ++it) {
        const Currency c = m_services.currencies.currency(it.key());
        parts << (it.value().second > 0 ? T("due.owedOverdue").arg(formatMoneyCode(it.value().first, c),
                                                                    formatMoneyCode(it.value().second, c))
                                        : formatMoneyCode(it.value().first, c));
    }
    m_summary->setText(parts.isEmpty() ? T("due.nothingOwed") : T("due.owed").arg(parts.join(QStringLiteral("; "))));

    const QList<PriceChangeAlert> changes = m_services.purchases.priceChanges(today.addDays(-30));
    m_changes->setRowCount(changes.size());
    for (int i = 0; i < changes.size(); ++i) {
        const PriceChangeAlert &a = changes.at(i);
        ui::setCell(m_changes, i, 0, toStoredDate(a.date));
        ui::setCell(m_changes, i, 1, a.purchaseNumber);
        ui::setCell(m_changes, i, 2, a.supplierName);
        ui::setCell(m_changes, i, 3, a.productName);
        ui::setCell(m_changes, i, 4, (a.change > 0 ? QStringLiteral("+") : QString()) + formatPercent(a.change), true);
        m_changes->item(i, 4)->setForeground(a.change > 0 ? ui::themeColor(QStringLiteral("danger"))
                                                          : ui::themeColor(QStringLiteral("success")));
    }
    m_changes->resizeColumnsToContents();
    m_changes->horizontalHeader()->setStretchLastSection(true);
}

void DueTab::pay()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id == 0) {
        m_message->showError(T("due.choosePurchase"));
        return;
    }
    emit payRequested(id);
}

} // namespace sm

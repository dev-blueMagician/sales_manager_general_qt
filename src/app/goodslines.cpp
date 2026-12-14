#include "goodslines.h"

#include "error.h"
#include "money.h"
#include "productpicker.h"
#include "quantity.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

enum Column { ProductColumn, PackColumn, PacksColumn, QuantityColumn, PriceColumn, TotalColumn, ChangeColumn };

qint64 lineQuantity(const GoodsLineInput &l)
{
    return mulDiv(l.packs, l.packSize, kQuantityOne);
}

} // namespace

void fillSupplierCombo(QComboBox *combo, Services &services, bool allOption)
{
    ui::limitComboWidth(combo);
    const qint64 keep = combo->currentData().toLongLong();
    const bool blocked = combo->blockSignals(true);
    combo->clear();
    if (allOption)
        combo->addItem(T("purchaseList.allSuppliers"), qint64(0));
    for (const Supplier &s : services.suppliers.suppliers(true)) {
        if (s.sells)
            combo->addItem(s.name, s.id);
    }
    const int index = ui::indexOfData(combo, keep);
    combo->setCurrentIndex(index >= 0 ? index : 0);
    combo->blockSignals(blocked);
}

void fillAccountCombo(QComboBox *combo, Services &services)
{
    ui::limitComboWidth(combo);
    const qint64 keep = combo->currentData().toLongLong();
    const bool blocked = combo->blockSignals(true);
    combo->clear();
    for (const MoneyAccount &a : services.money.accounts(true))
        combo->addItem(a.name.contains(a.currency) ? a.name : QStringLiteral("%1 (%2)").arg(a.name, a.currency), a.id);
    const int index = ui::indexOfData(combo, keep);
    combo->setCurrentIndex(index >= 0 ? index : 0);
    combo->blockSignals(blocked);
}

GoodsLinesEditor::GoodsLinesEditor(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    m_entry = new QWidget(this);
    m_product = new ui::ProductPicker(services, m_entry);
    m_product->setObjectName(QStringLiteral("lineProduct"));
    m_pack = new QComboBox(m_entry);
    m_pack->setObjectName(QStringLiteral("linePack"));
    m_pack->setProperty("plainList", true);
    ui::limitComboWidth(m_pack, 12);
    m_packs = new ui::QuantityEdit(3, m_entry);
    m_packs->setObjectName(QStringLiteral("linePacks"));
    m_packs->setPlaceholderText(T("goodsLines.howMany"));
    m_packs->setFixedWidth(96);
    m_price = new ui::NumberEdit(2, m_entry);
    m_price->setObjectName(QStringLiteral("linePrice"));
    m_price->setPlaceholderText(T("goodsLines.priceOfOne"));
    m_price->setFixedWidth(100);
    QWidget *priceRow = ui::withSuffix(m_price, &m_currencyLabel, m_entry);
    auto *add = ui::button(T("goodsLines.add"), QStringLiteral("addLine"), m_entry);
    auto *entryLayout = new QHBoxLayout(m_entry);
    entryLayout->setContentsMargins(0, 0, 0, 0);
    entryLayout->addWidget(m_product, 1);
    entryLayout->addWidget(m_pack);
    entryLayout->addWidget(m_packs);
    entryLayout->addWidget(priceRow);
    entryLayout->addWidget(add);

    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("lines"));
    ui::setUpTable(m_table, {T("goodsLines.product"), T("goodsLines.pack"), T("goodsLines.packs"),
                             T("goodsLines.quantity"), T("goodsLines.price"), T("goodsLines.total"),
                             T("goodsLines.change")});
    ui::keepOrder(m_table);
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
                             | QAbstractItemView::AnyKeyPressed);
    m_table->setSelectionBehavior(QAbstractItemView::SelectItems);
    m_table->setColumnHidden(ChangeColumn, true);
    m_table->setMinimumHeight(120);
    m_remove = ui::button(T("goodsLines.remove"), QStringLiteral("removeLine"), this);
    m_hint = ui::hintLabel(T("goodsLines.hint"), this);
    auto *below = new QHBoxLayout;
    below->addWidget(m_remove);
    below->addWidget(m_hint, 1);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_entry);
    layout->addWidget(m_table, 1);
    layout->addLayout(below);

    connect(m_product, &ui::ProductPicker::productChosen, this, &GoodsLinesEditor::productChosen);
    connect(m_pack, QOverload<int>::of(&QComboBox::activated), this, &GoodsLinesEditor::packChosen);
    connect(m_packs, &QLineEdit::returnPressed, this, &GoodsLinesEditor::addLine);
    connect(m_price, &QLineEdit::returnPressed, this, &GoodsLinesEditor::addLine);
    connect(add, &QPushButton::clicked, this, &GoodsLinesEditor::addLine);
    connect(m_remove, &QPushButton::clicked, this, &GoodsLinesEditor::removeLine);
    connect(m_table, &QTableWidget::itemChanged, this, &GoodsLinesEditor::itemChanged);
    setCurrency(services.currencies.homeCode());
}

void GoodsLinesEditor::setSupplier(qint64 supplierId)
{
    m_supplierId = supplierId;
    if (m_product->productId() != 0)
        productChosen(m_product->productId());
}

void GoodsLinesEditor::setCurrency(const QString &code)
{
    m_currency = code;
    m_decimals = m_services.currencies.currency(code).decimals;
    m_price->setDecimals(m_decimals);
    m_currencyLabel->setText(code);
    showAll();
}

void GoodsLinesEditor::setReadOnly(bool readOnly)
{
    m_readOnly = readOnly;
    m_entry->setVisible(!readOnly);
    m_remove->setVisible(!readOnly);
    m_hint->setVisible(!readOnly);
    showAll();
}

void GoodsLinesEditor::setShowPriceChanges(bool show)
{
    m_showChanges = show;
    m_table->setColumnHidden(ChangeColumn, !show);
}

GoodsLinesEditor::Row GoodsLinesEditor::rowFor(const GoodsLineInput &in) const
{
    Row r;
    r.in = in;
    const Product p = m_services.products.product(in.productId);
    r.product = QStringLiteral("%1 %2").arg(p.code, p.name);
    r.unit = p.unitSymbol;
    r.unitDecimals = p.unitDecimals;
    if (m_supplierId != 0) {
        const qint64 item = m_services.suppliers.findItem(m_supplierId, in.productId, in.packSize);
        if (item != 0)
            r.packName = m_services.suppliers.item(item).packName;
    }
    return r;
}

void GoodsLinesEditor::setLines(const QList<GoodsLineInput> &lines)
{
    m_rows.clear();
    for (const GoodsLineInput &l : lines)
        m_rows.append(rowFor(l));
    showAll();
    emit changed();
}

QList<GoodsLineInput> GoodsLinesEditor::lines() const
{
    QList<GoodsLineInput> list;
    for (const Row &r : m_rows)
        list.append(r.in);
    return list;
}

qint64 GoodsLinesEditor::goodsTotal() const
{
    qint64 total = 0;
    for (const Row &r : m_rows)
        total += mulDiv(r.in.packs, r.in.packPrice, kQuantityOne);
    return total;
}

void GoodsLinesEditor::clear()
{
    m_rows.clear();
    m_product->clearProduct();
    m_pack->clear();
    m_packs->clear();
    m_price->clear();
    showAll();
    emit changed();
}

QString GoodsLinesEditor::packText(const Row &row) const
{
    if (row.in.packSize == kQuantityOne && row.packName.isEmpty())
        return row.unit;
    const QString size = QStringLiteral("%1 %2").arg(formatQuantity(row.in.packSize), row.unit);
    return row.packName.isEmpty() ? T("goodsLines.packOf").arg(size)
                                  : QStringLiteral("%1 (%2)").arg(row.packName, size);
}

int GoodsLinesEditor::packsDecimals(const Row &row) const
{
    return row.in.packSize == kQuantityOne ? row.unitDecimals : 3;
}

void GoodsLinesEditor::productChosen(qint64 id)
{
    m_pack->clear();
    if (id == 0)
        return;
    const Product p = m_services.products.product(id);
    // One unit, then the supplier's packs of the product; the pack last priced is chosen.
    m_pack->addItem(p.unitSymbol, kQuantityOne);
    int chosen = 0;
    QDate latest;
    if (m_supplierId != 0) {
        for (const SupplierItem &i : m_services.suppliers.items(m_supplierId)) {
            if (i.productId != id || !i.active)
                continue;
            int index = 0; // an item of one unit is the unit itself
            if (i.packSize != kQuantityOne) {
                Row r;
                r.in.packSize = i.packSize;
                r.unit = p.unitSymbol;
                r.packName = i.packName;
                m_pack->addItem(packText(r), i.packSize);
                index = m_pack->count() - 1;
            }
            if (i.priceDate.isValid() && (!latest.isValid() || i.priceDate > latest)) {
                latest = i.priceDate;
                chosen = index;
            }
        }
    }
    m_pack->setCurrentIndex(chosen);
    packChosen();
    m_packs->setFocus();
    m_packs->selectAll();
}

void GoodsLinesEditor::packChosen()
{
    const qint64 productId = m_product->productId();
    if (productId == 0 || m_pack->currentIndex() < 0)
        return;
    const Product p = m_services.products.product(productId);
    const qint64 packSize = m_pack->currentData().toLongLong();
    m_packs->setDecimals(packSize == kQuantityOne ? p.unitDecimals : 3);
    // The price of one pack: the supplier's last price in this currency, or the product's cost.
    qint64 price = -1;
    const qint64 item = m_supplierId != 0 ? m_services.suppliers.findItem(m_supplierId, productId, packSize) : 0;
    if (item != 0) {
        const SupplierItem i = m_services.suppliers.item(item);
        if (i.lastPrice >= 0 && i.priceCurrency == m_currency)
            price = i.lastPrice;
    }
    if (price < 0 && m_currency == m_services.currencies.homeCode() && p.costPrice > 0)
        price = mulDiv(p.costPrice, packSize, kQuantityOne);
    if (price >= 0)
        m_price->setValue(price);
    else
        m_price->clear();
}

void GoodsLinesEditor::addLine()
{
    if (m_product->productId() == 0 && !m_product->pickTyped()) {
        emit problem(T("stockEntries.chooseProduct"));
        ui::focusField(this, QStringLiteral("lineProduct"));
        return;
    }
    qint64 packs = 0;
    if (!m_packs->quantity(&packs) || packs <= 0) {
        emit problem(T("stock.quantityMissing"));
        ui::focusField(this, QStringLiteral("linePacks"));
        return;
    }
    qint64 price = 0;
    if (!m_price->value(&price, false) || price < 0) {
        emit problem(T("goodsLines.priceMissing"));
        ui::focusField(this, QStringLiteral("linePrice"));
        return;
    }
    GoodsLineInput in;
    in.productId = m_product->productId();
    in.packSize = m_pack->currentData().toLongLong();
    in.packs = packs;
    in.packPrice = price;
    try {
        // The same product, pack and price again adds to its line (a scanner adds one at a time).
        bool merged = false;
        for (int i = 0; i < m_rows.size(); ++i) {
            GoodsLineInput &l = m_rows[i].in;
            if (l.productId == in.productId && l.packSize == in.packSize && l.packPrice == in.packPrice) {
                l.packs += in.packs;
                showRow(i);
                merged = true;
                break;
            }
        }
        if (!merged) {
            m_rows.append(rowFor(in));
            showAll();
        }
    } catch (const Error &e) {
        emit problem(e.message());
        return;
    }
    ui::markField(m_product, false);
    ui::markField(m_packs, false);
    ui::markField(m_price, false);
    m_product->clearProduct();
    m_pack->clear();
    m_packs->clear();
    m_price->clear();
    m_product->setFocus();
    emit changed();
}

void GoodsLinesEditor::removeLine()
{
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_rows.size()) {
        emit problem(T("goodsLines.chooseLine"));
        return;
    }
    m_rows.removeAt(row);
    showAll();
    emit changed();
}

void GoodsLinesEditor::itemChanged(QTableWidgetItem *item)
{
    const int i = item ? item->row() : -1;
    if (i < 0 || i >= m_rows.size() || (item->column() != PacksColumn && item->column() != PriceColumn))
        return;
    Row &r = m_rows[i];
    qint64 value = 0;
    if (item->column() == PacksColumn) {
        if (!parseQuantity(item->text(), packsDecimals(r), &value) || value <= 0)
            emit problem(T("products.quantityInvalid"));
        else
            r.in.packs = value;
    } else {
        if (!parseAmount(item->text(), m_decimals, &value))
            emit problem(T("products.priceInvalid"));
        else
            r.in.packPrice = value;
    }
    // Update the row in place: rebuilding the table here would delete the item it is still signalling about.
    showRow(i);
    emit changed();
}

bool GoodsLinesEditor::stepCurrent(int steps)
{
    if (m_readOnly)
        return false;
    const int i = m_table->currentRow();
    if (i < 0 || i >= m_rows.size())
        return false;
    Row &r = m_rows[i];
    r.in.packs = qMax<qint64>(0, r.in.packs + qint64(steps) * kQuantityOne);
    showRow(i);
    emit changed();
    return true;
}

void GoodsLinesEditor::showRow(int i)
{
    const Row &r = m_rows.at(i);
    const bool blocked = m_table->blockSignals(true);
    const QStringList cells = {r.product,
                               packText(r),
                               formatQuantity(r.in.packs),
                               QStringLiteral("%1 %2").arg(formatQuantity(lineQuantity(r.in)), r.unit),
                               formatAmount(r.in.packPrice, m_decimals),
                               formatAmount(mulDiv(r.in.packs, r.in.packPrice, kQuantityOne), m_decimals)};
    for (int c = 0; c < cells.size(); ++c) {
        QTableWidgetItem *item = m_table->item(i, c);
        if (!item) {
            item = new QTableWidgetItem;
            if (c >= PacksColumn)
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(i, c, item);
        }
        item->setText(cells.at(c));
        Qt::ItemFlags flags = item->flags() & ~Qt::ItemIsEditable;
        if (!m_readOnly && (c == PacksColumn || c == PriceColumn))
            flags |= Qt::ItemIsEditable;
        item->setFlags(flags);
    }
    if (!m_table->item(i, ChangeColumn)) {
        auto *change = new QTableWidgetItem;
        change->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        change->setFlags(change->flags() & ~Qt::ItemIsEditable);
        m_table->setItem(i, ChangeColumn, change);
    }
    m_table->blockSignals(blocked);
}

void GoodsLinesEditor::showAll()
{
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(0);
    m_table->setRowCount(m_rows.size());
    for (int i = 0; i < m_rows.size(); ++i)
        showRow(i);
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->blockSignals(blocked);
}

void GoodsLinesEditor::showPreview(const Purchase &preview)
{
    if (!m_showChanges || preview.lines.size() != m_rows.size())
        return;
    const bool blocked = m_table->blockSignals(true);
    for (int i = 0; i < m_rows.size(); ++i) {
        const PurchaseLine &l = preview.lines.at(i);
        QTableWidgetItem *item = m_table->item(i, ChangeColumn);
        if (!item)
            continue;
        item->setText(l.priceChange == 0 ? QString()
                                         : (l.priceChange > 0 ? QStringLiteral("+") : QString())
                                               + formatPercent(l.priceChange));
        item->setForeground(!l.hasPriceChange  ? ui::themeColor(QStringLiteral("muted"))
                            : l.priceChange > 0 ? ui::themeColor(QStringLiteral("danger"))
                                                : ui::themeColor(QStringLiteral("success")));
        item->setToolTip(l.hasPriceChange ? T("goodsLines.priceChanged") : QString());
    }
    m_table->blockSignals(blocked);
}

void GoodsLinesEditor::clearPreview()
{
    const bool blocked = m_table->blockSignals(true);
    for (int i = 0; i < m_table->rowCount(); ++i) {
        if (QTableWidgetItem *item = m_table->item(i, ChangeColumn))
            item->setText(QString());
    }
    m_table->blockSignals(blocked);
}

} // namespace sm

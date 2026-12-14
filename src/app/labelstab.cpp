#include "labelstab.h"

#include "error.h"
#include "money.h"
#include "productpicker.h"
#include "quantity.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

enum Column { ProductColumn, PriceColumn, CodeColumn, CopiesColumn };
const int kMaxCopies = 999;

} // namespace

LabelsTab::LabelsTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    m_product = new ui::ProductPicker(services, this);
    m_product->setObjectName(QStringLiteral("labelProduct"));
    m_copies = new QSpinBox(this);
    m_copies->setObjectName(QStringLiteral("copies"));
    m_copies->setRange(1, kMaxCopies);
    m_copies->setPrefix(T("labels.copiesPrefix"));
    auto *addButton = ui::button(T("labels.add"), QStringLiteral("addLabels"), this);
    m_purchase = new QComboBox(this);
    m_purchase->setObjectName(QStringLiteral("purchase"));
    ui::limitComboWidth(m_purchase, 20);
    auto *addPurchaseButton = ui::button(T("labels.addPurchase"), QStringLiteral("addPurchaseLabels"), this);
    auto *entry = new QGridLayout;
    entry->addWidget(ui::plainLabel(T("labels.product"), this), 0, 0);
    entry->addWidget(m_product, 0, 1);
    entry->addWidget(m_copies, 0, 2);
    entry->addWidget(addButton, 0, 3);
    entry->addWidget(ui::plainLabel(T("labels.fromPurchase"), this), 1, 0);
    entry->addWidget(m_purchase, 1, 1, 1, 2);
    entry->addWidget(addPurchaseButton, 1, 3);
    entry->setColumnStretch(1, 1);

    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("labelList"));
    ui::setUpTable(m_table, {T("labels.product"), T("labels.price"), T("labels.barcode"), T("labels.copies")});
    ui::keepOrder(m_table);
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
                             | QAbstractItemView::AnyKeyPressed);
    m_table->setSelectionBehavior(QAbstractItemView::SelectItems);
    ui::stretchColumn(m_table, ProductColumn);
    auto *removeButton = ui::button(T("labels.remove"), QStringLiteral("removeLabel"), this);
    auto *clearButton = ui::button(T("labels.clear"), QStringLiteral("clearLabels"), this);
    auto *underTable = new QHBoxLayout;
    underTable->addWidget(removeButton);
    underTable->addWidget(clearButton);
    underTable->addWidget(ui::hintLabel(T("labels.hint"), this), 1);

    m_layout = ui::plainLabel(QString(), this);
    m_layout->setObjectName(QStringLiteral("labelLayout"));
    m_layout->setWordWrap(true);
    m_startAt = new QSpinBox(this);
    m_startAt->setObjectName(QStringLiteral("startAt"));
    m_startAt->setMinimum(1);
    auto *pdfButton = ui::button(T("labels.savePdf"), QStringLiteral("labelsPdf"), this);
    auto *printButton = ui::button(T("labels.print"), QStringLiteral("print"), this);
    auto *actions = new QHBoxLayout;
    actions->addWidget(m_layout, 1);
    actions->addWidget(ui::plainLabel(T("labels.startAt"), this));
    actions->addWidget(m_startAt);
    actions->addWidget(pdfButton);
    actions->addWidget(printButton);

    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(entry);
    layout->addWidget(m_table, 1);
    layout->addLayout(underTable);
    layout->addLayout(actions);
    layout->addWidget(m_message);

    connect(m_product, &ui::ProductPicker::productChosen, this, [this]() { m_copies->setFocus(); });
    connect(addButton, &QPushButton::clicked, this, &LabelsTab::addProduct);
    connect(addPurchaseButton, &QPushButton::clicked, this, &LabelsTab::addChosenPurchase);
    connect(removeButton, &QPushButton::clicked, this, &LabelsTab::removeLabel);
    connect(clearButton, &QPushButton::clicked, this, &LabelsTab::clearLabels);
    connect(m_table, &QTableWidget::itemChanged, this, &LabelsTab::itemChanged);
    connect(pdfButton, &QPushButton::clicked, this, &LabelsTab::savePdf);
    connect(printButton, &QPushButton::clicked, this, &LabelsTab::print);
    refresh();
}

void LabelsTab::refresh()
{
    const qint64 keep = m_purchase->currentData().toLongLong();
    const bool blocked = m_purchase->blockSignals(true);
    m_purchase->clear();
    PurchaseFilter f;
    f.limit = 50;
    for (const Purchase &p : m_services.purchases.purchases(f)) {
        if (!p.reversed)
            m_purchase->addItem(T("labels.purchaseItem").arg(p.number, toStoredDate(p.receivedDate), p.supplierName), p.id);
    }
    m_purchase->setCurrentIndex(qMax(0, ui::indexOfData(m_purchase, keep)));
    m_purchase->blockSignals(blocked);
    showSummary();
}

void LabelsTab::addProduct()
{
    if (m_product->productId() == 0 && !m_product->pickTyped()) {
        m_message->showError(T("stockEntries.chooseProduct"));
        ui::focusField(this, QStringLiteral("labelProduct"));
        return;
    }
    try {
        const QList<ui::LabelItem> items = ui::labelsFor(m_services, m_product->productId(), 1);
        Row row;
        row.item = items.first();
        row.copies = m_copies->value();
        m_rows.append(row);
    } catch (const Error &e) {
        m_message->showError(e.message());
        return;
    }
    showRows();
    m_product->clearProduct();
    m_copies->setValue(1);
    m_message->clearMessage();
    m_product->setFocus();
}

void LabelsTab::addChosenPurchase()
{
    const qint64 id = m_purchase->currentData().toLongLong();
    if (id == 0) {
        m_message->showError(T("labels.choosePurchase"));
        return;
    }
    addPurchase(id);
}

void LabelsTab::addPurchase(qint64 purchaseId)
{
    try {
        const Purchase p = m_services.purchases.purchase(purchaseId);
        for (const PurchaseLine &l : p.lines) {
            const Product product = m_services.products.product(l.productId);
            Row row;
            row.item = ui::labelsFor(m_services, l.productId, 1).first();
            // One label a unit; goods sold by weight or length get one.
            row.copies = product.unitDecimals == 0 ? int(qBound<qint64>(1, l.quantity / kQuantityOne, kMaxCopies)) : 1;
            m_rows.append(row);
        }
        showRows();
        const int index = ui::indexOfData(m_purchase, purchaseId);
        if (index >= 0)
            m_purchase->setCurrentIndex(index);
        m_message->showOk(T("labels.purchaseAdded").arg(p.number));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void LabelsTab::removeLabel()
{
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_rows.size()) {
        m_message->showError(T("labels.chooseRow"));
        return;
    }
    m_rows.removeAt(row);
    showRows();
}

void LabelsTab::clearLabels()
{
    m_rows.clear();
    showRows();
    m_message->clearMessage();
}

void LabelsTab::itemChanged(QTableWidgetItem *item)
{
    const int i = item ? item->row() : -1;
    if (i < 0 || i >= m_rows.size() || item->column() != CopiesColumn)
        return;
    bool ok = false;
    const int copies = item->text().trimmed().toInt(&ok);
    if (!ok || copies < 1 || copies > kMaxCopies)
        m_message->showError(T("labels.copiesInvalid").arg(kMaxCopies));
    else
        m_rows[i].copies = copies;
    const bool blocked = m_table->blockSignals(true);
    item->setText(QString::number(m_rows.at(i).copies));
    m_table->blockSignals(blocked);
    showSummary();
}

bool LabelsTab::stepCurrent(int steps)
{
    const int i = m_table->currentRow();
    if (i < 0 || i >= m_rows.size())
        return false;
    m_rows[i].copies = qBound(1, m_rows.at(i).copies + steps, kMaxCopies);
    const bool blocked = m_table->blockSignals(true);
    if (QTableWidgetItem *item = m_table->item(i, CopiesColumn))
        item->setText(QString::number(m_rows.at(i).copies));
    m_table->blockSignals(blocked);
    showSummary();
    return true;
}

void LabelsTab::showRows()
{
    const bool blocked = m_table->blockSignals(true);
    m_table->setRowCount(m_rows.size());
    for (int i = 0; i < m_rows.size(); ++i) {
        const Row &r = m_rows.at(i);
        ui::setCell(m_table, i, ProductColumn, r.item.name);
        ui::setCell(m_table, i, PriceColumn, r.item.price, true);
        ui::setCell(m_table, i, CodeColumn, r.item.code);
        ui::setCell(m_table, i, CopiesColumn, QString::number(r.copies), true);
        for (int c = 0; c < m_table->columnCount(); ++c) {
            QTableWidgetItem *item = m_table->item(i, c);
            item->setFlags(c == CopiesColumn ? item->flags() | Qt::ItemIsEditable : item->flags() & ~Qt::ItemIsEditable);
        }
    }
    m_table->blockSignals(blocked);
    showSummary();
}

void LabelsTab::showSummary()
{
    const LabelLayout layout = m_services.printSettings.labels();
    const QSizeF size = layout.labelSizeMm();
    const QString w = QString::number(size.width(), 'f', 1);
    const QString h = QString::number(size.height(), 'f', 1);
    QString text = layout.sheet ? T("labels.sheetLayout").arg(layout.columns).arg(layout.rows).arg(w, h)
                                : T("labels.printerLayout").arg(w, h);
    const int count = labelCount();
    if (count > 0 && layout.sheet) {
        const int sheets = (m_startAt->value() - 1 + count + layout.perSheet() - 1) / layout.perSheet();
        text += QLatin1Char(' ') + T("labels.sheetsNeeded", count).arg(sheets);
    } else if (count > 0) {
        text += QLatin1Char(' ') + T("labels.labelsNeeded", count);
    }
    m_layout->setText(text);
    m_startAt->setMaximum(layout.perSheet());
    m_startAt->setEnabled(layout.sheet);
}

int LabelsTab::labelCount() const
{
    int count = 0;
    for (const Row &r : m_rows)
        count += r.copies;
    return count;
}

QList<ui::LabelItem> LabelsTab::labels() const
{
    QList<ui::LabelItem> list;
    for (const Row &r : m_rows) {
        for (int i = 0; i < r.copies; ++i)
            list << r.item;
    }
    return list;
}

void LabelsTab::print()
{
    QString error;
    if (ui::printLabels(m_services, labels(), m_startAt->value() - 1, &error))
        m_message->showOk(T("labels.printed", labelCount()));
    else
        m_message->showError(error);
}

void LabelsTab::savePdf()
{
    if (m_rows.isEmpty()) {
        m_message->showError(T("labels.nothingToPrint"));
        return;
    }
    const QString path = ui::askPdfPath(this, T("labels.fileName"));
    if (path.isEmpty())
        return;
    QString error;
    if (ui::saveLabelsPdf(m_services, labels(), m_startAt->value() - 1, path, &error))
        m_message->showOk(T("printing.pdfSaved").arg(path));
    else
        m_message->showError(error);
}

} // namespace sm

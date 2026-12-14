#include "countstab.h"

#include "error.h"
#include "quantity.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

const int kCountedColumn = 4;

} // namespace

CountsTab::CountsTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    m_location = new QComboBox(this);
    m_location->setObjectName(QStringLiteral("countLocation"));
    m_category = new QComboBox(this);
    m_category->setObjectName(QStringLiteral("countCategory"));
    m_brand = new QComboBox(this);
    m_brand->setObjectName(QStringLiteral("countBrand"));
    auto *start = ui::button(T("counts.start"), QStringLiteral("newCount"), this);
    auto *startRow = new QHBoxLayout;
    startRow->addWidget(ui::plainLabel(T("counts.newCount"), this));
    startRow->addWidget(m_location, 1);
    startRow->addWidget(m_category, 1);
    startRow->addWidget(m_brand, 1);
    startRow->addWidget(start);

    auto *listBox = new QGroupBox(T("counts.listTitle"), this);
    m_counts = new QTableWidget(listBox);
    m_counts->setObjectName(QStringLiteral("counts"));
    ui::setUpTable(m_counts, {T("counts.number"), T("movements.date"), T("movements.location"), T("damage.status"),
                              T("counts.progress")});
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addWidget(m_counts);
    listBox->setFixedWidth(400);

    auto *countBox = new QGroupBox(T("counts.countTitle"), this);
    m_title = ui::titleLabel(QString(), countBox);
    m_scan = new QLineEdit(countBox);
    m_scan->setObjectName(QStringLiteral("scan"));
    m_scan->setPlaceholderText(T("counts.scanPlaceholder"));
    m_lines = new QTableWidget(countBox);
    m_lines->setObjectName(QStringLiteral("countLines"));
    ui::setUpTable(m_lines, {T("products.code"), T("products.name"), T("products.unit"), T("counts.expected"),
                             T("counts.counted"), T("counts.difference"), T("movements.value")});
    ui::keepOrder(m_lines);
    m_lines->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
                             | QAbstractItemView::AnyKeyPressed);
    m_lines->setSelectionBehavior(QAbstractItemView::SelectItems);
    m_zero = new QCheckBox(T("counts.zeroUncounted"), countBox);
    m_zero->setObjectName(QStringLiteral("zeroUncounted"));
    m_post = ui::button(T("counts.post"), QStringLiteral("postCount"), countBox);
    m_cancel = ui::button(T("counts.cancel"), QStringLiteral("cancelCount"), countBox);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_zero);
    buttons->addStretch();
    buttons->addWidget(m_cancel);
    buttons->addWidget(m_post);
    auto *countLayout = new QVBoxLayout(countBox);
    countLayout->addWidget(m_title);
    countLayout->addWidget(m_scan);
    countLayout->addWidget(m_lines, 1);
    countLayout->addLayout(buttons);
    countLayout->addWidget(ui::hintLabel(T("counts.hint"), countBox));

    m_message = new ui::MessageLine(this);
    auto *columns = new QHBoxLayout;
    columns->addWidget(listBox);
    columns->addWidget(countBox, 1);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(startRow);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(start, &QPushButton::clicked, this, &CountsTab::startCount);
    connect(m_counts, &QTableWidget::itemSelectionChanged, this, &CountsTab::countChosen);
    connect(m_scan, &QLineEdit::returnPressed, this, &CountsTab::scan);
    connect(m_lines, &QTableWidget::itemChanged, this, &CountsTab::countedEdited);
    connect(m_zero, &QCheckBox::toggled, this, &CountsTab::zeroChanged);
    connect(m_post, &QPushButton::clicked, this, &CountsTab::postCount);
    connect(m_cancel, &QPushButton::clicked, this, &CountsTab::cancelCount);
    refresh();
}

void CountsTab::refresh()
{
    const qint64 keepLocation = m_location->currentData().toLongLong();
    m_location->clear();
    for (const Location &l : m_services.lists.locations(true))
        m_location->addItem(l.name, l.id);
    m_location->setCurrentIndex(qMax(0, ui::indexOfData(m_location, keepLocation)));
    const qint64 keepCategory = m_category->currentData().toLongLong();
    m_category->clear();
    m_category->addItem(T("products.allCategories"), qint64(0));
    for (const Category &c : m_services.lists.categories(true))
        m_category->addItem(c.path, c.id);
    m_category->setCurrentIndex(qMax(0, ui::indexOfData(m_category, keepCategory)));
    const qint64 keepBrand = m_brand->currentData().toLongLong();
    m_brand->clear();
    m_brand->addItem(T("counts.allBrands"), qint64(0));
    for (const ListItem &b : m_services.lists.items(ListKind::Brand, true))
        m_brand->addItem(b.name, b.id);
    m_brand->setCurrentIndex(qMax(0, ui::indexOfData(m_brand, keepBrand)));

    const QList<StockCount> counts = m_services.counts.counts();
    m_counts->blockSignals(true);
    m_counts->setRowCount(counts.size());
    for (int i = 0; i < counts.size(); ++i) {
        const StockCount &c = counts.at(i);
        ui::setCell(m_counts, i, 0, c.number);
        ui::setRowId(m_counts, i, c.id);
        ui::setCell(m_counts, i, 1, toStoredDate(c.date));
        ui::setCell(m_counts, i, 2, c.locationName);
        ui::setCell(m_counts, i, 3, c.posted ? T("counts.statusPosted") : T("counts.statusDraft"));
        ui::setCell(m_counts, i, 4, T("counts.progressOf").arg(c.counted).arg(c.lines));
        if (c.posted)
            ui::greyRow(m_counts, i);
    }
    m_counts->resizeColumnsToContents();
    if (!ui::selectRowById(m_counts, m_countId))
        m_countId = 0;
    m_counts->blockSignals(false);
    showCount();
}

void CountsTab::countChosen()
{
    m_countId = ui::selectedRowId(m_counts);
    m_message->clearMessage();
    showCount();
}

void CountsTab::showCount()
{
    m_lines->blockSignals(true);
    m_lines->setRowCount(0);
    const bool any = m_countId != 0;
    StockCount c;
    if (any)
        c = m_services.counts.count(m_countId);
    const bool draft = any && !c.posted;
    m_scan->setEnabled(draft);
    m_zero->setEnabled(draft);
    m_post->setEnabled(draft);
    m_cancel->setEnabled(draft);
    m_title->setText(any ? T("counts.titleFor").arg(c.number, c.locationName, toStoredDate(c.date))
                         : T("counts.chooseOne"));
    if (!any) {
        m_lines->blockSignals(false);
        return;
    }
    m_zero->blockSignals(true);
    m_zero->setChecked(c.zeroUncounted);
    m_zero->blockSignals(false);
    const Currency home = m_services.currencies.home();
    const QList<CountLine> lines = m_services.counts.lines(m_countId);
    m_lines->setRowCount(lines.size());
    for (int i = 0; i < lines.size(); ++i) {
        const CountLine &l = lines.at(i);
        ui::setCell(m_lines, i, 0, l.code);
        ui::setRowId(m_lines, i, l.productId);
        ui::setCell(m_lines, i, 1, l.name);
        ui::setCell(m_lines, i, 2, l.unitSymbol);
        ui::setCell(m_lines, i, 3, formatQuantity(l.expected), true);
        ui::setCell(m_lines, i, kCountedColumn, l.counted >= 0 ? formatQuantity(l.counted) : QString(), true);
        const bool shown = l.counted >= 0 || c.zeroUncounted || c.posted;
        ui::setCell(m_lines, i, 5, shown ? formatQuantity(l.difference) : QString(), true);
        ui::setCell(m_lines, i, 6, shown ? formatAmount(l.value, home.decimals) : QString(), true);
        for (int col = 0; col < m_lines->columnCount(); ++col) {
            QTableWidgetItem *item = m_lines->item(i, col);
            Qt::ItemFlags flags = item->flags() & ~Qt::ItemIsEditable;
            if (col == kCountedColumn && draft)
                flags |= Qt::ItemIsEditable;
            item->setFlags(flags);
        }
        if (shown && l.difference < 0)
            m_lines->item(i, 5)->setForeground(ui::themeColor(QStringLiteral("danger")));
        else if (shown && l.difference > 0)
            m_lines->item(i, 5)->setForeground(ui::themeColor(QStringLiteral("success")));
    }
    m_lines->resizeColumnsToContents();
    m_lines->blockSignals(false);
}

void CountsTab::startCount()
{
    try {
        m_countId = m_services.counts.start(m_location->currentData().toLongLong(),
                                            m_category->currentData().toLongLong(),
                                            m_brand->currentData().toLongLong(), m_services.clock.today(), QString());
        refresh();
        m_message->showOk(T("counts.started").arg(m_services.counts.count(m_countId).number));
        m_scan->setFocus();
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void CountsTab::scan()
{
    if (m_countId == 0)
        return;
    const QString code = m_scan->text().trimmed();
    if (code.isEmpty())
        return;
    try {
        const qint64 productId = m_services.counts.scan(m_countId, code);
        showCount();
        updateProgress();
        ui::selectRowById(m_lines, productId);
        const Product p = m_services.products.product(productId);
        m_message->showOk(T("counts.scanned").arg(p.name));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
    m_scan->clear();
    m_scan->setFocus();
}

void CountsTab::countedEdited(QTableWidgetItem *item)
{
    if (!item || item->column() != kCountedColumn || m_countId == 0)
        return;
    const qint64 productId = ui::rowId(m_lines, item->row());
    try {
        const Product p = m_services.products.product(productId);
        qint64 quantity = -1;
        if (!item->text().trimmed().isEmpty() && !parseQuantity(item->text(), p.unitDecimals, &quantity))
            throw Error(T("products.quantityInvalid"));
        m_services.counts.setCounted(m_countId, productId, quantity);
        m_message->clearMessage();
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
    // Update this row in place: rebuilding the table here would delete the item the table is still signalling
    // about.
    const int row = item->row();
    const Currency home = m_services.currencies.home();
    const StockCount c = m_services.counts.count(m_countId);
    m_lines->blockSignals(true);
    for (const CountLine &l : m_services.counts.lines(m_countId)) {
        if (l.productId != productId)
            continue;
        const bool shown = l.counted >= 0 || c.zeroUncounted;
        m_lines->item(row, kCountedColumn)->setText(l.counted >= 0 ? formatQuantity(l.counted) : QString());
        m_lines->item(row, 5)->setText(shown ? formatQuantity(l.difference) : QString());
        m_lines->item(row, 6)->setText(shown ? formatAmount(l.value, home.decimals) : QString());
        m_lines->item(row, 5)->setForeground(l.difference < 0   ? ui::themeColor(QStringLiteral("danger"))
                                             : l.difference > 0 ? ui::themeColor(QStringLiteral("success"))
                                                                : ui::themeColor(QStringLiteral("text")));
    }
    m_lines->blockSignals(false);
    updateProgress();
}

void CountsTab::updateProgress()
{
    if (m_countId == 0)
        return;
    const StockCount c = m_services.counts.count(m_countId);
    for (int r = 0; r < m_counts->rowCount(); ++r) {
        if (ui::rowId(m_counts, r) == m_countId)
            m_counts->item(r, 4)->setText(T("counts.progressOf").arg(c.counted).arg(c.lines));
    }
}

bool CountsTab::stepCurrent(int steps)
{
    QTableWidgetItem *item = m_lines->currentItem();
    if (!item || item->column() != kCountedColumn || !(item->flags() & Qt::ItemIsEditable))
        return false;
    qint64 quantity = 0;
    parseQuantity(item->text().isEmpty() ? QStringLiteral("0") : item->text(), 3, &quantity);
    quantity = qMax<qint64>(0, quantity + qint64(steps) * kQuantityOne);
    item->setText(formatQuantity(quantity));
    return true;
}

void CountsTab::zeroChanged(bool zero)
{
    if (m_countId == 0)
        return;
    try {
        m_services.counts.setZeroUncounted(m_countId, zero);
        showCount();
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void CountsTab::postCount()
{
    if (m_countId == 0)
        return;
    const StockCount c = m_services.counts.count(m_countId);
    if (!ui::confirm(this, T("counts.postConfirm").arg(c.number)))
        return;
    try {
        m_services.counts.post(m_countId);
        refresh();
        m_message->showOk(T("counts.postedOk").arg(c.number));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void CountsTab::cancelCount()
{
    if (m_countId == 0)
        return;
    const StockCount c = m_services.counts.count(m_countId);
    if (!ui::confirm(this, T("counts.cancelConfirm").arg(c.number)))
        return;
    try {
        m_services.counts.cancel(m_countId);
        m_countId = 0;
        refresh();
        m_message->showOk(T("counts.cancelled").arg(c.number));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

} // namespace sm

#include "uihelpers.h"

#include "datadir.h"
#include "error.h"
#include "money.h"
#include "quantity.h"
#include "texts.h"
#include "theme.h"

#include <QApplication>
#include <QCollator>
#include <QComboBox>
#include <QDateEdit>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace sm {
namespace ui {

namespace {

std::function<bool(const QString &)> &dialogHook()
{
    static std::function<bool(const QString &)> hook;
    return hook;
}

} // namespace

MessageLine::MessageLine(QWidget *parent)
    : Label(QString(), parent)
{
    setTextFormat(Qt::PlainText);
    setWordWrap(true);
    setProperty("role", QStringLiteral("message"));
    setObjectName(QStringLiteral("message"));
    QLabel::hide();
}

void MessageLine::display(const QString &text, const char *state)
{
    setText(text);
    setStyleProperty(this, "state", QString::fromLatin1(state));
    setVisible(!text.isEmpty());
}

void MessageLine::showOk(const QString &text)
{
    display(text, "ok");
}

void MessageLine::showError(const QString &text)
{
    display(text, "error");
}

void MessageLine::showWarning(const QString &text)
{
    display(text, "warning");
}

void MessageLine::showError(const Error &error, QWidget *scope)
{
    showError(error.message());
    if (scope && !error.field().isEmpty())
        focusField(scope, error.field());
}

void MessageLine::clearMessage()
{
    setText(QString());
    setVisible(false);
}

FitScroll::FitScroll(QWidget *content, QWidget *parent)
    : QScrollArea(parent)
{
    setObjectName(QStringLiteral("fitScroll"));
    setFrameShape(QFrame::NoFrame);
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setWidget(content);
}

NumberEdit::NumberEdit(int decimals, QWidget *parent)
    : QLineEdit(parent)
    , m_decimals(decimals)
{
    setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    connect(this, &QLineEdit::textEdited, this, &NumberEdit::valueEdited);
}

void NumberEdit::setDecimals(int decimals)
{
    m_decimals = decimals;
}

bool NumberEdit::value(qint64 *out, bool emptyIsZero) const
{
    if (text().trimmed().isEmpty()) {
        if (!emptyIsZero)
            return false;
        *out = 0;
        return true;
    }
    return parseAmount(text(), m_decimals, out, m_allowNegative);
}

void NumberEdit::setValue(qint64 value)
{
    QString t = formatAmount(value, m_decimals);
    setText(t);
}

void NumberEdit::step(int steps)
{
    qint64 v = 0;
    if (!value(&v))
        return;
    v += qint64(steps) * pow10(m_decimals);
    if (v < 0 && !m_allowNegative)
        v = 0;
    setValue(v);
    emit valueEdited();
}

QuantityEdit::QuantityEdit(int decimals, QWidget *parent)
    : NumberEdit(decimals, parent)
{
}

bool QuantityEdit::quantity(qint64 *thousandths, bool emptyMeansNone) const
{
    if (text().trimmed().isEmpty()) {
        *thousandths = emptyMeansNone ? -1 : 0;
        return true;
    }
    return parseQuantity(text(), decimals(), thousandths);
}

void QuantityEdit::setQuantity(qint64 thousandths)
{
    setText(thousandths < 0 ? QString() : formatQuantity(thousandths));
}

void QuantityEdit::step(int steps)
{
    qint64 q = 0;
    if (!quantity(&q))
        return;
    setQuantity(qMax<qint64>(0, q + qint64(steps) * kQuantityOne));
    emit valueEdited();
}

QWidget *banner(const QString &subtitle, QWidget *parent)
{
    auto *band = new QFrame(parent);
    band->setObjectName(QStringLiteral("banner"));
    band->setAutoFillBackground(true);
    auto *logo = new QLabel(band);
    logo->setPixmap(logoPixmap(40));
    auto *name = titleLabel(T("app.name"), band);
    name->setFont(themeFont(FontStyle::Heading, FontSize::Large));
    auto *sub = plainLabel(subtitle, band);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(0);
    texts->addWidget(name);
    texts->addWidget(sub);
    auto *layout = new QHBoxLayout(band);
    layout->setContentsMargins(18, 14, 18, 14);
    layout->addWidget(logo);
    layout->addSpacing(8);
    layout->addLayout(texts, 1);
    return band;
}

void markField(QWidget *field, bool problem)
{
    if (field)
        setStyleProperty(field, "state", problem ? QStringLiteral("error") : QString());
}

void focusField(QWidget *scope, const QString &objectName)
{
    QWidget *field = scope->findChild<QWidget *>(objectName);
    if (!field)
        return;
    markField(field, true);
    field->setFocus();
    if (auto *edit = qobject_cast<QLineEdit *>(field))
        edit->selectAll();
}

bool confirm(QWidget *parent, const QString &text)
{
    if (dialogHook())
        return dialogHook()(text);
    QMessageBox box(QMessageBox::Question, T("app.name"), text, QMessageBox::Yes | QMessageBox::No, parent);
    box.setTextFormat(Qt::PlainText);
    box.setDefaultButton(QMessageBox::No);
    box.button(QMessageBox::Yes)->setText(T("common.yes"));
    box.button(QMessageBox::No)->setText(T("common.no"));
    return box.exec() == QMessageBox::Yes;
}

void inform(QWidget *parent, const QString &text)
{
    if (dialogHook()) {
        dialogHook()(text);
        return;
    }
    QMessageBox box(QMessageBox::Information, T("app.name"), text, QMessageBox::Ok, parent);
    box.setTextFormat(Qt::PlainText);
    box.button(QMessageBox::Ok)->setText(T("common.ok"));
    box.exec();
}

void setDialogHookForTests(const std::function<bool(const QString &)> &hook)
{
    dialogHook() = hook;
}

namespace {

const int kSortRole = Qt::UserRole + 1;
const int kPinRole = Qt::UserRole + 2;

// What a cell's text says as a number, in ten-thousandths, when it reads as an amount, quantity or percentage:
// an optional currency symbol or code (put in *prefix), a number written as formatAmount() writes it, and an
// optional unit or %.
bool numberIn(const QString &text, qint64 *value, QString *prefix)
{
    static const QRegularExpression pattern(QStringLiteral(
        "^\\s*(?:([^\\d\\s.,\\-\\x{2212}]{1,6})\\s?)?([\\-\\x{2212}]?)(\\d{1,3}(?:,\\d{3})+|\\d+)(?:\\.(\\d+))?"
        "\\s*(?:%|[^\\d\\s.,]{1,12})?\\s*$"));
    const QRegularExpressionMatch m = pattern.match(text);
    if (!m.hasMatch())
        return false;
    QString whole = m.captured(3);
    whole.remove(QLatin1Char(','));
    if (whole.size() > 14)
        return false;
    const QString fraction = (m.captured(4) + QStringLiteral("0000")).left(4);
    qint64 v = whole.toLongLong() * 10000 + fraction.toLongLong();
    if (!m.captured(2).isEmpty())
        v = -v;
    *value = v;
    *prefix = m.captured(1);
    return true;
}

// Whether two cells compare as numbers: both read as one, in the same currency or with a currency in one at most.
// Words before a number ("Cola 500") are a name, not a currency: "Cola 500" and "Juice 300" compare as text.
bool numbersIn(const QString &a, const QString &b, qint64 *x, qint64 *y)
{
    QString prefixA;
    QString prefixB;
    if (!numberIn(a, x, &prefixA) || !numberIn(b, y, &prefixB))
        return false;
    return prefixA.isEmpty() || prefixB.isEmpty() || QString::compare(prefixA, prefixB, Qt::CaseInsensitive) == 0;
}

QCollator &collator()
{
    static QCollator c = [] {
        QCollator made;
        made.setCaseSensitivity(Qt::CaseInsensitive);
        made.setNumericMode(true);
        return made;
    }();
    return c;
}

// A table cell that sorts as NFR-12 says (see the header).
class SortItem : public QTableWidgetItem
{
public:
    explicit SortItem(const QString &text)
        : QTableWidgetItem(text)
    {
    }

    QTableWidgetItem *clone() const override { return new SortItem(*this); }

    bool operator<(const QTableWidgetItem &other) const override
    {
        // Pinned rows (totals), then empty cells, go last either way: Qt sorts downwards by asking whether the other
        // cell is less.
        const bool down = tableWidget() && tableWidget()->horizontalHeader()->sortIndicatorOrder() == Qt::DescendingOrder;
        const bool myPin = data(kPinRole).toBool();
        const bool theirPin = other.data(kPinRole).toBool();
        if (myPin || theirPin)
            return myPin != theirPin && (myPin ? down : !down);
        const QVariant mine = data(kSortRole);
        const QVariant theirs = other.data(kSortRole);
        const bool myEmpty = !mine.isValid() && text().trimmed().isEmpty();
        const bool theirEmpty = !theirs.isValid() && other.text().trimmed().isEmpty();
        if (myEmpty || theirEmpty)
            return myEmpty != theirEmpty && (myEmpty ? down : !down);
        if (mine.isValid() && theirs.isValid()) {
            const bool numbers = mine.type() != QVariant::String && theirs.type() != QVariant::String;
            if (numbers)
                return mine.toLongLong() < theirs.toLongLong();
            return collator().compare(mine.toString(), theirs.toString()) < 0;
        }
        qint64 a = 0;
        qint64 b = 0;
        if (numbersIn(text(), other.text(), &a, &b))
            return a < b;
        return collator().compare(text(), other.text()) < 0;
    }
};

// Sorts a table by the column whose heading was clicked, and again after each change to the table (see the header).
class TableSorter : public QObject
{
public:
    explicit TableSorter(QTableWidget *table)
        : QObject(table)
        , m_table(table)
    {
        m_timer.setSingleShot(true);
        m_timer.setInterval(0);
        connect(&m_timer, &QTimer::timeout, this, &TableSorter::sortNow);
        QHeaderView *header = table->horizontalHeader();
        header->setSectionsClickable(true);
        header->setSortIndicatorShown(false);
        connect(header, &QHeaderView::sectionClicked, this, &TableSorter::clicked);
        const QAbstractItemModel *model = table->model();
        connect(model, &QAbstractItemModel::rowsInserted, this, &TableSorter::schedule);
        connect(model, &QAbstractItemModel::dataChanged, this, &TableSorter::schedule);
        connect(model, &QAbstractItemModel::modelReset, this, &TableSorter::schedule);
    }

    void stop()
    {
        m_stopped = true;
        m_column = -1;
        m_timer.stop();
        QHeaderView *header = m_table->horizontalHeader();
        header->setSectionsClickable(false);
        header->setSortIndicatorShown(false);
    }

    int column() const { return m_column; }
    bool descending() const { return m_descending; }

    void sortBy(int column, bool descending)
    {
        if (m_stopped || column < 0 || column >= m_table->columnCount())
            return;
        m_column = column;
        m_descending = descending;
        QHeaderView *header = m_table->horizontalHeader();
        header->setSortIndicatorShown(true);
        header->setSortIndicator(column, descending ? Qt::DescendingOrder : Qt::AscendingOrder);
        if (m_cutShort && m_reload)
            m_reload();
        else
            sortNow();
    }

    void setReload(const std::function<void()> &reload) { m_reload = reload; }
    void setCutShort(bool cutShort) { m_cutShort = cutShort; }

private:
    void clicked(int column)
    {
        sortBy(column, column == m_column ? !m_descending : false);
    }

    void schedule()
    {
        if (m_column >= 0 && !m_timer.isActive())
            m_timer.start();
    }

    void sortNow()
    {
        m_timer.stop();
        if (m_column < 0 || m_column >= m_table->columnCount())
            return;
        // The heading keeps the indicator; sorting itself changes the layout, not the data, so it doesn't come back
        // here.
        m_table->sortItems(m_column, m_descending ? Qt::DescendingOrder : Qt::AscendingOrder);
    }

    QTableWidget *m_table;
    QTimer m_timer;
    int m_column = -1;
    bool m_descending = false;
    bool m_stopped = false;
    bool m_cutShort = false;
    std::function<void()> m_reload;
};

TableSorter *sorterOf(QTableWidget *table)
{
    for (QObject *child : table->children()) {
        if (auto *sorter = dynamic_cast<TableSorter *>(child))
            return sorter;
    }
    return nullptr;
}

} // namespace

void setUpTable(QTableWidget *table, const QStringList &headers)
{
    table->setColumnCount(headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setStretchLastSection(true);
    table->horizontalHeader()->setHighlightSections(false);
    table->setWordWrap(false);
    table->setMinimumHeight(140);
    table->setItemPrototype(new SortItem(QString()));
    if (!sorterOf(table))
        new TableSorter(table);
}

void keepOrder(QTableWidget *table)
{
    if (TableSorter *sorter = sorterOf(table))
        sorter->stop();
}

void setSortValue(QTableWidget *table, int row, int column, const QVariant &value)
{
    if (QTableWidgetItem *item = table->item(row, column))
        item->setData(kSortRole, value);
}

void pinRow(QTableWidget *table, int row)
{
    for (int c = 0; c < table->columnCount(); ++c) {
        if (!table->item(row, c))
            table->setItem(row, c, new SortItem(QString()));
        table->item(row, c)->setData(kPinRole, true);
    }
}

int sortColumn(QTableWidget *table)
{
    const TableSorter *sorter = sorterOf(table);
    return sorter ? sorter->column() : -1;
}

bool sortDescending(QTableWidget *table)
{
    const TableSorter *sorter = sorterOf(table);
    return sorter && sorter->descending();
}

void sortBy(QTableWidget *table, int column, bool descending)
{
    if (TableSorter *sorter = sorterOf(table))
        sorter->sortBy(column, descending);
}

void setSortReload(QTableWidget *table, const std::function<void()> &reload)
{
    if (TableSorter *sorter = sorterOf(table))
        sorter->setReload(reload);
}

void setCutShort(QTableWidget *table, bool cutShort)
{
    if (TableSorter *sorter = sorterOf(table))
        sorter->setCutShort(cutShort);
}

ListOrder listOrder(QTableWidget *table, const QStringList &keys)
{
    ListOrder order;
    const int column = sortColumn(table);
    if (column >= 0 && column < keys.size()) {
        order.key = keys.at(column);
        order.descending = sortDescending(table);
    }
    return order;
}

namespace {

// Fits a table's columns, all but the stretched one, to their contents once each time the event loop comes round
// after the table changed. Qt's ResizeToContents mode does the same but, in a table on screen, measures every row
// again for each cell that is set, so filling a list took seconds with a few hundred rows and minutes with a
// thousand: each fill now measures the rows once.
class ColumnFitter : public QObject
{
public:
    ColumnFitter(QTableWidget *table, int stretch)
        : QObject(table)
        , m_table(table)
        , m_stretch(stretch)
    {
        m_timer.setSingleShot(true);
        m_timer.setInterval(0);
        connect(&m_timer, &QTimer::timeout, this, &ColumnFitter::fit);
        const QAbstractItemModel *model = table->model();
        connect(model, &QAbstractItemModel::dataChanged, this, &ColumnFitter::schedule);
        connect(model, &QAbstractItemModel::rowsInserted, this, &ColumnFitter::schedule);
        connect(model, &QAbstractItemModel::rowsRemoved, this, &ColumnFitter::schedule);
        connect(model, &QAbstractItemModel::columnsInserted, this, &ColumnFitter::schedule);
        connect(model, &QAbstractItemModel::modelReset, this, &ColumnFitter::schedule);
        connect(model, &QAbstractItemModel::layoutChanged, this, &ColumnFitter::schedule);
        connect(model, &QAbstractItemModel::headerDataChanged, this, &ColumnFitter::schedule);
        table->installEventFilter(this);
        schedule();
    }

    void setStretch(int stretch)
    {
        m_stretch = stretch;
        schedule();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        // The widths depend on the font, which the style sheet sets when the table is first shown.
        if (watched == m_table && (event->type() == QEvent::Show || event->type() == QEvent::FontChange
                                   || event->type() == QEvent::StyleChange))
            schedule();
        return QObject::eventFilter(watched, event);
    }

private:
    void schedule()
    {
        if (!m_timer.isActive())
            m_timer.start();
    }

    void fit()
    {
        m_table->ensurePolished();
        for (int c = 0; c < m_table->columnCount(); ++c) {
            if (c != m_stretch && !m_table->isColumnHidden(c))
                m_table->resizeColumnToContents(c);
        }
    }

    QTableWidget *m_table;
    int m_stretch;
    QTimer m_timer;
};

} // namespace

void stretchColumn(QTableWidget *table, int column)
{
    QHeaderView *header = table->horizontalHeader();
    header->setStretchLastSection(false);
    for (int c = 0; c < table->columnCount(); ++c)
        header->setSectionResizeMode(c, c == column ? QHeaderView::Stretch : QHeaderView::Interactive);
    for (QObject *child : table->children()) {
        if (auto *fitter = dynamic_cast<ColumnFitter *>(child)) {
            fitter->setStretch(column);
            return;
        }
    }
    new ColumnFitter(table, column);
}

void setCell(QTableWidget *table, int row, int column, const QString &text, bool alignRight)
{
    auto *item = new SortItem(text);
    if (alignRight)
        item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    table->setItem(row, column, item);
}

void setRowId(QTableWidget *table, int row, qint64 id)
{
    if (QTableWidgetItem *item = table->item(row, 0))
        item->setData(Qt::UserRole, id);
}

qint64 rowId(QTableWidget *table, int row)
{
    const QTableWidgetItem *item = table->item(row, 0);
    return item ? item->data(Qt::UserRole).toLongLong() : 0;
}

qint64 selectedRowId(QTableWidget *table)
{
    const QList<QTableWidgetItem *> items = table->selectedItems();
    return items.isEmpty() ? 0 : rowId(table, items.first()->row());
}

bool selectRowById(QTableWidget *table, qint64 id)
{
    for (int r = 0; r < table->rowCount(); ++r) {
        if (rowId(table, r) == id) {
            table->selectRow(r);
            return true;
        }
    }
    return false;
}

void greyRow(QTableWidget *table, int row)
{
    const QColor muted = themeColor(QStringLiteral("muted"));
    for (int c = 0; c < table->columnCount(); ++c) {
        if (QTableWidgetItem *item = table->item(row, c))
            item->setForeground(muted);
    }
}

QDateEdit *dateEdit(const QString &objectName, const QDate &date, QWidget *parent)
{
    auto *edit = new QDateEdit(date, parent);
    edit->setObjectName(objectName);
    edit->setCalendarPopup(true);
    edit->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
    return edit;
}

QWidget *withSuffix(QWidget *box, QLabel **suffixLabel, QWidget *parent)
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    box->setParent(row);
    layout->addWidget(box, 1);
    auto *label = plainLabel(QString(), row);
    label->setProperty("role", QStringLiteral("hint"));
    layout->addWidget(label);
    if (suffixLabel)
        *suffixLabel = label;
    return row;
}

void limitComboWidth(QComboBox *combo, int characters)
{
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(characters);
}

int indexOfData(QComboBox *combo, const QVariant &data)
{
    for (int i = 0; i < combo->count(); ++i) {
        if (combo->itemData(i) == data)
            return i;
    }
    return -1;
}

QPushButton *button(const QString &text, const QString &objectName, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setObjectName(objectName);
    return b;
}

void restoreWindowSize(QWidget *window, const QString &name, const QString &dataDir)
{
    QSettings ini(windowStatePath(dataDir), QSettings::IniFormat);
    const QByteArray geometry = ini.value(name + QStringLiteral("/geometry")).toByteArray();
    if (!geometry.isEmpty())
        window->restoreGeometry(geometry);
}

void saveWindowSize(QWidget *window, const QString &name, const QString &dataDir)
{
    QSettings ini(windowStatePath(dataDir), QSettings::IniFormat);
    ini.setValue(name + QStringLiteral("/geometry"), window->saveGeometry());
}

} // namespace ui
} // namespace sm

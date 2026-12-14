#ifndef SM_UIHELPERS_H
#define SM_UIHELPERS_H

#include "listorder.h"
#include "theme.h"

#include <QLineEdit>
#include <QScrollArea>
#include <QString>

#include <functional>

class QComboBox;
class QDateEdit;
class QDialog;
class QFormLayout;
class QPushButton;
class QTableWidget;

namespace sm {

class Error;

namespace ui {

// The line under a form's buttons that says what happened (FR-X4): red for a problem, green for a result.
class MessageLine : public Label
{
    Q_OBJECT

public:
    explicit MessageLine(QWidget *parent = nullptr);
    void showOk(const QString &text);
    void showError(const QString &text);
    void showWarning(const QString &text);
    // Shows the error and, if it names a field, puts the cursor in the box of that object name inside scope.
    void showError(const Error &error, QWidget *scope);
    void clearMessage();

private:
    void display(const QString &text, const char *state);
};

// Holds a page and scrolls only when the window is smaller than the page's minimum size (UI-DESIGN.md, Small
// windows).
class FitScroll : public QScrollArea
{
    Q_OBJECT

public:
    explicit FitScroll(QWidget *content, QWidget *parent = nullptr);
};

// A box for an amount or quantity with a fixed number of decimals. Ctrl and +/− change it by one (FR-X2).
class NumberEdit : public QLineEdit
{
    Q_OBJECT

public:
    explicit NumberEdit(int decimals, QWidget *parent = nullptr);

    void setDecimals(int decimals);
    int decimals() const { return m_decimals; }
    void setAllowNegative(bool allow) { m_allowNegative = allow; }
    // The value in units of 10^-decimals. Returns false if the text isn't a valid number (an empty box is 0 when
    // emptyIsZero is true).
    bool value(qint64 *out, bool emptyIsZero = true) const;
    void setValue(qint64 value);
    // Adds steps whole units, never going below zero unless negatives are allowed.
    virtual void step(int steps);

signals:
    void valueEdited();

private:
    int m_decimals;
    bool m_allowNegative = false;
};

// A box for a quantity in a unit with 0 to 3 decimals. Quantities are kept as thousandths (FR-G2).
class QuantityEdit : public NumberEdit
{
    Q_OBJECT

public:
    explicit QuantityEdit(int decimals, QWidget *parent = nullptr);
    // Returns false if the text isn't a valid quantity. An empty box is 0, or -1 when emptyMeansNone is true.
    bool quantity(qint64 *thousandths, bool emptyMeansNone = false) const;
    // Shows the quantity without trailing zeros; -1 shows an empty box.
    void setQuantity(qint64 thousandths);
    void step(int steps) override;
};

// The dark band with the logo and the program's name at the top of the sign-in, set-up, activation and lock screens.
QWidget *banner(const QString &subtitle, QWidget *parent = nullptr);

// Marks a box as having a problem (red border) or not.
void markField(QWidget *field, bool problem);
// Puts the cursor in the child of scope with this object name, and marks it.
void focusField(QWidget *scope, const QString &objectName);

// Questions and notices. Tests answer them through a hook, because message boxes can't be shown on the offscreen
// platform Qt 5.12 uses for tests.
bool confirm(QWidget *parent, const QString &text);
void inform(QWidget *parent, const QString &text);
void setDialogHookForTests(const std::function<bool(const QString &)> &hook);

// Common table set-up: whole rows selected, not editable, alternating colours, no row numbers. The table sorts by
// any column with a click on its heading (NFR-12; see keepOrder).
void setUpTable(QTableWidget *table, const QStringList &headers);

// --- Sorting (NFR-12) ---
// A click on a heading sorts by that column, a second click the other way. Text sorts alphabetically, ignoring
// capitals, with numbers in it in number order; a cell that reads as an amount, quantity or percentage (US$ -1,234.50,
// 2.5 kg, 12%) sorts by its value; empty cells go last either way. The order holds when the table is filled again:
// the rows are sorted once each time the event loop comes round after the table changed, so code that fills a table
// keeps using the row numbers it filled, and reads ids with rowId() afterwards.
// Lines being typed in a form keep the order they were entered in: call keepOrder() after setUpTable().
void keepOrder(QTableWidget *table);
// What a cell sorts by when its text doesn't say it, such as an amount shown with words or in several currencies:
// a number (sorted by size) or a text. Call after the cell is set.
void setSortValue(QTableWidget *table, int row, int column, const QVariant &value);
// Keeps a row, such as a total, at the bottom whichever way the table is sorted. Call after its cells are set.
void pinRow(QTableWidget *table, int row);
// The column the table is sorted by (-1 for none, as loaded) and whether it runs down.
int sortColumn(QTableWidget *table);
bool sortDescending(QTableWidget *table);
// Sorts by a column, as a click on its heading does (for tests, and for pages that start sorted).
void sortBy(QTableWidget *table, int column, bool descending);
// For a list that shows only its newest rows when more match its filter: when the order changes while the list is
// cut short, reload is called instead of sorting what is shown, so the page loads the first rows in the new order
// from the database (sortColumn and sortDescending say which). The page says after each fill whether it was cut
// short.
void setSortReload(QTableWidget *table, const std::function<void()> &reload);
void setCutShort(QTableWidget *table, bool cutShort);
// The order to load such a list in: the key of the column it is sorted by (keys has one per column; an empty key
// for a column the database can't order by), or none.
ListOrder listOrder(QTableWidget *table, const QStringList &keys);
// For a list in a narrow panel: one column (a name) takes the room left and shortens long text with "...", and the
// others keep to their contents, so a long name can't push them out of sight. The columns then size themselves, once
// each time the event loop comes round after the table changed (not Qt's ResizeToContents, which is slow on long
// lists): a test that reads their widths processes events first.
void stretchColumn(QTableWidget *table, int column);
// Sets a cell's text, optionally right-aligned (for numbers and money).
void setCell(QTableWidget *table, int row, int column, const QString &text, bool alignRight = false);
// Rows remember the id of what they show, in their first cell.
void setRowId(QTableWidget *table, int row, qint64 id);
qint64 rowId(QTableWidget *table, int row);
qint64 selectedRowId(QTableWidget *table);
// Selects the row showing this id; returns false if there is none.
bool selectRowById(QTableWidget *table, qint64 id);
// Greys a row out, for things that are inactive, voided or reversed.
void greyRow(QTableWidget *table, int row);

// A calendar date box showing 2026-12-07 (UI-DESIGN.md, Input).
QDateEdit *dateEdit(const QString &objectName, const QDate &date, QWidget *parent);
// A box followed by a small label, such as the currency of an amount or the unit of a quantity.
QWidget *withSuffix(QWidget *box, QLabel **suffixLabel, QWidget *parent);
// Keeps a list's width to about this many characters whatever its items hold, so long names don't widen a page
// past the window's first size (NFR-7).
void limitComboWidth(QComboBox *combo, int characters = 14);
// The index of the item holding this data, or -1.
int indexOfData(QComboBox *combo, const QVariant &data);
// A button with a name for the input helper.
QPushButton *button(const QString &text, const QString &objectName, QWidget *parent);

// Remembers and restores a window's size in windows.ini in the data folder (NFR-7).
void restoreWindowSize(QWidget *window, const QString &name, const QString &dataDir);
void saveWindowSize(QWidget *window, const QString &name, const QString &dataDir);

} // namespace ui
} // namespace sm

#endif

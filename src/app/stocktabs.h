#ifndef SM_STOCKTABS_H
#define SM_STOCKTABS_H

#include <QWidget>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace sm {

class Services;

namespace ui {
class MessageLine;
class NumberEdit;
class ProductPicker;
class QuantityEdit;
}

// Products & stock > Stock in and out (admins): opening stock, write-offs and moves between locations, with the
// recent ones and their reversal (FR-G6, FR-G10, FR-G11).
class StockEntriesTab : public QWidget
{
    Q_OBJECT

public:
    explicit StockEntriesTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void kindChanged();
    void productChosen(qint64 id);
    void save();
    void reverseEntry();

private:
    enum Kind { Opening, WriteOff, Move };
    void fillLocations();

    Services &m_services;
    QComboBox *m_kind;
    ui::ProductPicker *m_product;
    QComboBox *m_location;
    QLabel *m_toLabel;
    QComboBox *m_toLocation;
    ui::QuantityEdit *m_quantity;
    QLabel *m_unit = nullptr;
    QLabel *m_costLabel;
    QWidget *m_costRow;
    ui::NumberEdit *m_unitCost;
    QLabel *m_reasonLabel;
    QComboBox *m_reason;
    QDateEdit *m_date;
    QLineEdit *m_note;
    QLabel *m_onHand;
    QTableWidget *m_recent;
    QLineEdit *m_reverseReason;
    ui::MessageLine *m_message;
};

// Products & stock > Damaged goods (FR-G9): anyone reports them; admins decide what happens.
class DamageTab : public QWidget
{
    Q_OBJECT

public:
    explicit DamageTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void productChosen(qint64 id);
    void saveDamage();
    void selectionChanged();
    void writeOff();
    void markForReturn();
    void putOnSale();
    void backToShop();

private:
    qint64 selectedId() const;

    Services &m_services;
    bool m_admin;
    ui::ProductPicker *m_product;
    QComboBox *m_location;
    ui::QuantityEdit *m_quantity;
    QLabel *m_unit = nullptr;
    QComboBox *m_reason;
    QLineEdit *m_note;
    QCheckBox *m_undecidedOnly;
    QTableWidget *m_reports;
    QWidget *m_decisions;
    ui::NumberEdit *m_salePrice;
    ui::MessageLine *m_message;
};

// Products & stock > Movements (FR-G14): the stock ledger, filtered, and saved as CSV.
class MovementsTab : public QWidget
{
    Q_OBJECT

public:
    explicit MovementsTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void saveCsv();

private:
    Services &m_services;
    ui::ProductPicker *m_product;
    QComboBox *m_location;
    QComboBox *m_kind;
    QDateEdit *m_from;
    QDateEdit *m_to;
    QTableWidget *m_table;
    QLabel *m_summary;
    ui::MessageLine *m_message;
};

// Products & stock > Low stock (FR-G13).
class LowStockTab : public QWidget
{
    Q_OBJECT

public:
    explicit LowStockTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void saveCsv();

private:
    Services &m_services;
    QTableWidget *m_table;
    ui::MessageLine *m_message;
};

// Asks where to save a CSV file; an empty string if cancelled. Tests set the answer (setCsvPathForTests).
QString askCsvPath(QWidget *parent, const QString &suggestedName);
void setCsvPathForTests(const QString &path);

} // namespace sm

#endif

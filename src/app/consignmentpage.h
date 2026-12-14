#ifndef SM_CONSIGNMENTPAGE_H
#define SM_CONSIGNMENTPAGE_H

#include "consignment.h"
#include "damage.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTableWidget;

namespace sm {

class AccountChooser;
class PayoutRuleEdit;
class Services;

namespace ui {
class MessageLine;
class NumberEdit;
class ProductPicker;
class QuantityEdit;
}

// Fills a list of the active consignors (with "All consignors" first when asked), keeping the one chosen.
void fillConsignorCombo(QComboBox *combo, Services &services, bool allOption);

// Consignment > Receive goods (FR-N1): the consignor, the dates, and lines of their products with the quantity, the
// selling price, the lowest price and the payout rule; the receipts, and reversing one whose goods are all still here.
class ConsignmentReceiveTab : public QWidget
{
    Q_OBJECT

public:
    explicit ConsignmentReceiveTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

signals:
    void changed();

private slots:
    void consignorChanged();
    void productChosen(qint64 id);
    void addLine();
    void removeLine();
    void saveReceipt();
    void receiptChosen();
    void reverseReceipt();

private:
    struct Row
    {
        ConsignmentLineInput line;
        QString name;
        QString unit;
        int decimals = 0;
    };

    void showLines();
    void clearReceipt();
    void showReceipts();

    Services &m_services;
    QList<Row> m_rows;
    QComboBox *m_consignor;
    QDateEdit *m_date;
    QCheckBox *m_hasEnd;
    QDateEdit *m_end;
    QComboBox *m_location;
    QLineEdit *m_note;
    ui::ProductPicker *m_product;
    ui::QuantityEdit *m_quantity;
    QLabel *m_unit;
    ui::NumberEdit *m_price;
    ui::NumberEdit *m_minPrice;
    PayoutRuleEdit *m_rule;
    QTableWidget *m_lines;
    QLabel *m_ruleHint;
    QTableWidget *m_receipts;
    QLabel *m_details;
    QLineEdit *m_reason;
    ui::MessageLine *m_message;
};

// Consignment > Goods (FR-N1, FR-N5, FR-N7): every consigned product with its terms, what is on hand and since when,
// the aged ones marked; changing the terms, and giving unsold goods back.
class ConsignedGoodsTab : public QWidget
{
    Q_OBJECT

public:
    explicit ConsignedGoodsTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

signals:
    void changed();

private slots:
    void goodsChosen();
    void saveTerms();
    void giveBack();
    void saveAgeDays();

private:
    Services &m_services;
    QList<ConsignedGoods> m_goods;
    QComboBox *m_consignor;
    QCheckBox *m_agedOnly;
    QSpinBox *m_ageDays;
    QTableWidget *m_table;
    QLabel *m_title;
    PayoutRuleEdit *m_rule;
    ui::NumberEdit *m_minPrice;
    QComboBox *m_location;
    ui::QuantityEdit *m_quantity;
    QLabel *m_unit;
    QLineEdit *m_note;
    ui::MessageLine *m_message;
};

// Consignment > Damaged (FR-N6): a consignor's goods reported damaged are given back, or paid for and written off as
// the shop's loss.
class ConsignedDamagedTab : public QWidget
{
    Q_OBJECT

public:
    explicit ConsignedDamagedTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

signals:
    void changed();

private slots:
    void reportChosen();
    void payDamaged();
    void giveBackDamaged();

private:
    Services &m_services;
    QList<DamageReport> m_reports;
    QTableWidget *m_table;
    QLabel *m_details;
    ui::NumberEdit *m_amount;
    QLineEdit *m_note;
    ui::MessageLine *m_message;
};

// Consignment > Given back (FR-N5): goods given back to consignors; one made by mistake is reversed.
class GivenBackTab : public QWidget
{
    Q_OBJECT

public:
    explicit GivenBackTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

signals:
    void changed();

private slots:
    void recordChosen();
    void reverseGiveBack();

private:
    Services &m_services;
    QList<GivenBack> m_list;
    QComboBox *m_consignor;
    QTableWidget *m_table;
    QLabel *m_details;
    QLineEdit *m_reason;
    ui::MessageLine *m_message;
};

// Consignment > Payouts (FR-N3): what is owed to each consignor and since when, the items not yet paid, paying the
// ones picked from a home-currency account, and the payouts made; one made by mistake is reversed.
class ConsignorPayoutsTab : public QWidget
{
    Q_OBJECT

public:
    explicit ConsignorPayoutsTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

signals:
    void changed();

private slots:
    void consignorChosen();
    void updatePreview();
    void pay();
    void payoutChosen();
    void reversePayout();

private:
    QStringList pickedItems() const;
    void showPayouts();

    Services &m_services;
    QList<ConsignorItem> m_items;
    QList<ConsignorPayout> m_payouts;
    QTableWidget *m_owed;
    QLabel *m_itemsTitle;
    QTableWidget *m_itemsTable;
    QDateEdit *m_date;
    AccountChooser *m_account;
    QLineEdit *m_reference;
    QLineEdit *m_note;
    QLabel *m_preview;
    QTableWidget *m_payoutsTable;
    QLineEdit *m_reason;
    ui::MessageLine *m_message;
};

// Consignment > Statement (FR-N7): what was received, sold, given back and paid, what is owed, and the goods.
class ConsignorStatementTab : public QWidget
{
    Q_OBJECT

public:
    explicit ConsignorStatementTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();
    void showStatement();

private slots:
    void saveCsv();

private:
    Services &m_services;
    ConsignorStatement m_statement;
    QComboBox *m_consignor;
    QDateEdit *m_from;
    QDateEdit *m_to;
    QLabel *m_opening;
    QTableWidget *m_table;
    QLabel *m_closing;
    QTableWidget *m_goods;
    ui::MessageLine *m_message;
};

// Consignment (section 10.2), admins only.
class ConsignmentPage : public QWidget
{
    Q_OBJECT

public:
    explicit ConsignmentPage(Services &services, QWidget *parent = nullptr);
    QTabWidget *tabs() const { return m_tabs; }

public slots:
    void refresh();

private:
    QTabWidget *m_tabs;
};

} // namespace sm

#endif

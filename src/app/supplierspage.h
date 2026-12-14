#ifndef SM_SUPPLIERSPAGE_H
#define SM_SUPPLIERSPAGE_H

#include "payables.h"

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

class PayoutRuleEdit;

class Services;

namespace ui {
class MessageLine;
class NumberEdit;
class ProductPicker;
class QuantityEdit;
}

// Suppliers (admins, section 7): the list on the left; the chosen supplier's details, the items it sells with a
// price comparison, what is owed to it, and its statement on the right (FR-P1, FR-P2, FR-P8, FR-P11).
class SuppliersPage : public QWidget
{
    Q_OBJECT

public:
    explicit SuppliersPage(Services &services, QWidget *parent = nullptr);
    qint64 currentSupplierId() const { return m_id; }

public slots:
    void refresh();
    void newSupplier();
    void showSupplier(qint64 id);

private slots:
    void filterChanged();
    void supplierChosen();
    void save();
    void toggleActive();
    void itemChosen();
    void itemProductChosen(qint64 id);
    void newItem();
    void saveItem();
    void toggleItem();
    void showStatement();
    void statementCurrencyChanged();
    void saveCsv();

private:
    void fillCurrencies();
    void showItems();
    void showComparison(qint64 productId);
    void showOwed();
    void enableSupplierParts(bool enabled);

    Services &m_services;
    qint64 m_id = 0;
    qint64 m_itemId = 0;
    QList<SupplierStatement> m_statements;

    QLineEdit *m_search;
    QCheckBox *m_showInactive;
    QTableWidget *m_table;
    QTabWidget *m_tabs;

    // Details
    QLineEdit *m_name;
    QLineEdit *m_contact;
    QLineEdit *m_phone;
    QLineEdit *m_email;
    QLineEdit *m_address;
    QLineEdit *m_taxNumber;
    QComboBox *m_currency;
    QSpinBox *m_terms;
    QCheckBox *m_sells;
    QCheckBox *m_consigns;
    QWidget *m_payoutRow;
    PayoutRuleEdit *m_payoutRule;
    QLineEdit *m_notes;
    QPushButton *m_toggle;

    // Items
    QTableWidget *m_items;
    ui::ProductPicker *m_itemProduct;
    QLineEdit *m_itemCode;
    QLineEdit *m_itemName;
    QLineEdit *m_packName;
    ui::QuantityEdit *m_packSize;
    QLabel *m_packUnit = nullptr;
    ui::NumberEdit *m_itemPrice;
    QLabel *m_itemCurrency = nullptr;
    QPushButton *m_toggleItem;
    QTableWidget *m_comparison;
    QLabel *m_comparisonTitle;

    // Owed
    QTableWidget *m_balances;
    QTableWidget *m_open;

    // Statement
    QDateEdit *m_from;
    QDateEdit *m_to;
    QComboBox *m_statementCurrency;
    QLabel *m_opening;
    QTableWidget *m_statement;
    QLabel *m_closing;

    ui::MessageLine *m_message;
};

} // namespace sm

#endif

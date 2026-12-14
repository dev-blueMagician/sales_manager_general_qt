#ifndef SM_PRODUCTSPAGE_H
#define SM_PRODUCTSPAGE_H

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTabWidget;
class QTableWidget;

namespace sm {

class LabelsTab;
class Services;
struct Product;

namespace ui {
class MessageLine;
class NumberEdit;
class QuantityEdit;
}

// Products & stock > Products: the product list, and one product's details, barcodes and price history (section 6).
// Clerks see it read-only, without costs.
class ProductsTab : public QWidget
{
    Q_OBJECT

public:
    explicit ProductsTab(Services &services, QWidget *parent = nullptr);
    qint64 currentProductId() const { return m_id; }

public slots:
    void refresh();
    void newProduct();
    void showProduct(qint64 id);
    // Checks a CSV file and imports it after asking (FR-G16).
    void importFrom(const QString &path);

private slots:
    void filterChanged();
    void productChosen();
    void unitChanged();
    void pricesChanged();
    void save();
    void toggleActive();
    void deleteProduct();
    void addBarcode();
    void addInStoreBarcode();
    void removeBarcode();
    void importProducts();
    void saveTemplate();
    void saveCsv();

private:
    void fillChoices();
    void showHistory();
    void showChannels(const Product &p);

    Services &m_services;
    bool m_admin;
    qint64 m_id = 0;

    QLineEdit *m_search;
    QComboBox *m_categoryFilter;
    QCheckBox *m_showInactive;
    QTableWidget *m_table;

    QLabel *m_stockInfo;
    QTabWidget *m_tabs;
    QLineEdit *m_code;
    QLineEdit *m_name;
    QComboBox *m_category;
    QComboBox *m_brand;
    QComboBox *m_supplier;
    QComboBox *m_unit;
    ui::NumberEdit *m_selling;
    ui::NumberEdit *m_cost;
    QLabel *m_margin;
    ui::QuantityEdit *m_reorderLevel;
    ui::QuantityEdit *m_reorderQuantity;
    QLabel *m_levelSuffix = nullptr;
    QLabel *m_quantitySuffix = nullptr;
    QLineEdit *m_shelf;
    QLineEdit *m_notes;
    QListWidget *m_barcodes;
    QLineEdit *m_barcode;
    QTableWidget *m_history;
    QLabel *m_consignedInfo;
    QTableWidget *m_eshopRules;
    QPushButton *m_save;
    QPushButton *m_toggle;
    QPushButton *m_delete;
    QWidget *m_barcodeButtons;
    ui::MessageLine *m_message;
};

// The Products & stock page. Build step 3 adds stock movements, counts and low stock as further tabs.
class ProductsPage : public QWidget
{
    Q_OBJECT

public:
    explicit ProductsPage(Services &services, QWidget *parent = nullptr);
    QTabWidget *tabs() const { return m_tabs; }
    ProductsTab *productsTab() const { return m_products; }
    LabelsTab *labelsTab() const { return m_labels; }

public slots:
    void refresh();
    // Opens the Labels tab with a purchase's goods (admins).
    void showPurchaseLabels(qint64 purchaseId);

private:
    QTabWidget *m_tabs;
    ProductsTab *m_products;
    LabelsTab *m_labels = nullptr;
};

} // namespace sm

#endif

#ifndef SM_SALESPAGE_H
#define SM_SALESPAGE_H

#include "customerreturns.h"
#include "sales.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;
class QTableWidget;
class QTableWidgetItem;

namespace sm {

class CourierCashTab;
class CourierFeesTab;
class DeliveriesTab;
class Services;

namespace ui {
class MessageLine;
class NumberEdit;
class ProductPicker;
class QuantityEdit;
}

// The sales list (FR-S9): filtered by dates, customer, status and number; the chosen sale's lines, payments and
// returns; print its receipt again, return goods from it, or void it (FR-S8).
class SalesListTab : public QWidget
{
    Q_OBJECT

public:
    explicit SalesListTab(Services &services, QWidget *parent = nullptr);
    qint64 currentSaleId() const { return m_id; }

public slots:
    void refresh();
    void showSale(qint64 id);

signals:
    void returnRequested(qint64 saleId);

private slots:
    void saleChosen();
    void print();
    void savePdf();
    void returnGoods();
    void voidSale();

private:
    Services &m_services;
    qint64 m_id = 0;
    QDateEdit *m_from;
    QDateEdit *m_to;
    QComboBox *m_status;
    QComboBox *m_customer;
    QLineEdit *m_number;
    QTableWidget *m_table;
    QLabel *m_summary;
    QTableWidget *m_lines;
    QLabel *m_payments;
    QLineEdit *m_reason;
    QPushButton *m_void;
    ui::MessageLine *m_message;
};

// Returns and exchanges (section 9.2): find the sale, pick what comes back, its condition and why, and refund it,
// keep it as credit, or exchange it for other goods on the sale screen.
class CustomerReturnTab : public QWidget
{
    Q_OBJECT

public:
    explicit CustomerReturnTab(Services &services, QWidget *parent = nullptr);
    qint64 saleId() const { return m_saleId; }
    // The return as chosen. Throws Error.
    ReturnInput input() const;

public slots:
    void refresh();
    void findSales();
    void loadSale(qint64 saleId);
    void setWithoutSale(bool without);
    void postReturn();
    void exchange();

signals:
    void exchangeRequested(const sm::ReturnInput &input);
    void returnSaved(qint64 returnId);

private slots:
    void foundChosen();
    void itemChanged(QTableWidgetItem *item);
    void addWithoutSale();
    void refundMethodChanged();
    void updatePreview();

private:
    struct Row
    {
        qint64 saleLineId = 0;
        qint64 productId = 0;
        QString name;
        QString unit;
        int decimals = 0;
        qint64 sold = 0;
        qint64 left = 0;
        qint64 valueLeft = 0;
        qint64 quantity = 0; // to return
        qint64 value = -1;   // without the sale: what was paid
        bool damaged = false;
    };

    void showRows();
    void showRow(int i);
    void clearReturn();

    Services &m_services;
    qint64 m_saleId = 0;
    bool m_withoutSale = false;
    QList<Row> m_rows;

    QLineEdit *m_find;
    QTableWidget *m_found;
    QCheckBox *m_without;
    QWidget *m_withoutRow;
    ui::ProductPicker *m_product;
    ui::QuantityEdit *m_quantity;
    ui::NumberEdit *m_paid;
    QComboBox *m_customer;
    QLabel *m_saleLabel;
    QTableWidget *m_table;
    QComboBox *m_reason;
    QLineEdit *m_note;
    QComboBox *m_refundMethod;
    QComboBox *m_refundCurrency;
    QCheckBox *m_keepAsCredit;
    QLabel *m_summary;
    ui::MessageLine *m_message;
};

// The returns taken (FR-S14): an admin voids one entered by mistake, on the same day.
class ReturnsListTab : public QWidget
{
    Q_OBJECT

public:
    explicit ReturnsListTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void returnChosen();
    void voidReturn();

private:
    Services &m_services;
    qint64 m_id = 0;
    QDateEdit *m_from;
    QDateEdit *m_to;
    QTableWidget *m_table;
    QLabel *m_details;
    QLineEdit *m_reason;
    QPushButton *m_void;
    ui::MessageLine *m_message;
};

// Sales: the list, returns and exchanges, the returns taken, deliveries and the cash couriers hold.
class SalesPage : public QWidget
{
    Q_OBJECT

public:
    explicit SalesPage(Services &services, QWidget *parent = nullptr);
    QTabWidget *tabs() const { return m_tabs; }
    SalesListTab *salesTab() const { return m_sales; }
    CustomerReturnTab *returnTab() const { return m_return; }
    ReturnsListTab *returnsTab() const { return m_returns; }
    DeliveriesTab *deliveriesTab() const { return m_deliveries; }
    CourierCashTab *courierCashTab() const { return m_courierCash; }
    CourierFeesTab *courierFeesTab() const { return m_courierFees; }

public slots:
    void refresh();
    void showReturns();
    void startReturn(qint64 saleId);
    void showDeliveries();
    void showCourierCash();

signals:
    void exchangeRequested(const sm::ReturnInput &input);

private:
    QTabWidget *m_tabs;
    SalesListTab *m_sales;
    CustomerReturnTab *m_return;
    ReturnsListTab *m_returns;
    DeliveriesTab *m_deliveries;
    CourierCashTab *m_courierCash;
    CourierFeesTab *m_courierFees;
};

} // namespace sm

#endif

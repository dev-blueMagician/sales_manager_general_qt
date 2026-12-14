#ifndef SM_PURCHASINGPAGE_H
#define SM_PURCHASINGPAGE_H

#include "purchases.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;
class QTableWidget;

namespace sm {

class GoodsLinesEditor;
class Services;
class SupplierPaymentsTab;
class SupplierReturnsTab;

namespace ui {
class MessageLine;
class NumberEdit;
}

// Purchasing > Orders (FR-P3): the orders on the left; the chosen one on the right, changed while it is a draft,
// then sent, received (on the Receive goods tab) or cancelled.
class OrdersTab : public QWidget
{
    Q_OBJECT

public:
    explicit OrdersTab(Services &services, QWidget *parent = nullptr);

signals:
    void receiveRequested(qint64 orderId);

public slots:
    void refresh();
    void newOrder();
    void showOrder(qint64 id);

private slots:
    void orderChosen();
    void supplierChanged();
    void linesChanged();
    void saveOrder();
    void sendOrder();
    void receiveOrder();
    void cancelOrder();
    void deleteOrder();
    void ordersFromLowStock();

private:
    void showList();
    OrderInput input() const;

    Services &m_services;
    qint64 m_id = 0;
    QComboBox *m_supplierFilter;
    QCheckBox *m_openOnly;
    QTableWidget *m_table;
    QGroupBox *m_title;
    QComboBox *m_supplier;
    QDateEdit *m_orderDate;
    QDateEdit *m_expected;
    QLineEdit *m_note;
    GoodsLinesEditor *m_lines;
    QLabel *m_total;
    QPushButton *m_save;
    QPushButton *m_send;
    QPushButton *m_receive;
    QPushButton *m_cancel;
    QPushButton *m_delete;
    ui::MessageLine *m_message;
};

// Purchasing > Receive goods (FR-P4): a purchase, with or without an order, its discount and extra charges, and any
// payments made now. The totals and price changes show as it is typed.
class ReceiveTab : public QWidget
{
    Q_OBJECT

public:
    explicit ReceiveTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();
    void loadOrder(qint64 orderId);
    void newPurchase();

private slots:
    void supplierChanged();
    void orderChanged();
    void currencyChanged();
    void updatePreview();
    void payAccountChanged();
    void addPayment();
    void removePayment();
    void newProduct();
    void postPurchase();

private:
    PurchaseInput input(bool *ok);
    void fillOrders();
    void showPayments();

    Services &m_services;
    QComboBox *m_supplier;
    QComboBox *m_order;
    QDateEdit *m_received;
    QLineEdit *m_invoiceNumber;
    QDateEdit *m_invoiceDate;
    QComboBox *m_location;
    QComboBox *m_currency;
    QLabel *m_rateLabel;
    QLineEdit *m_rate;
    GoodsLinesEditor *m_lines;
    ui::NumberEdit *m_discount;
    ui::NumberEdit *m_charges;
    QLabel *m_discountCurrency = nullptr;
    QLabel *m_chargesCurrency = nullptr;
    QLineEdit *m_note;
    QComboBox *m_payAccount;
    ui::NumberEdit *m_payAmount;
    QLabel *m_payCurrency = nullptr;
    QTableWidget *m_payments;
    QList<SupplierPaymentInput> m_paymentList;
    QLabel *m_totals;
    ui::MessageLine *m_message;
};

// Purchasing > Purchases (FR-P7): the purchases, one purchase's lines, and its reversal.
class PurchasesTab : public QWidget
{
    Q_OBJECT

public:
    explicit PurchasesTab(Services &services, QWidget *parent = nullptr);

signals:
    void returnRequested(qint64 purchaseId);
    void payRequested(qint64 purchaseId);
    void labelsRequested(qint64 purchaseId);

public slots:
    void refresh();

private slots:
    void purchaseChosen();
    void returnGoods();
    void pay();
    void reversePurchase();

private:
    Services &m_services;
    qint64 m_id = 0;
    QComboBox *m_supplier;
    QDateEdit *m_from;
    QDateEdit *m_to;
    QCheckBox *m_owedOnly;
    QTableWidget *m_table;
    QLabel *m_info;
    QTableWidget *m_lines;
    QLineEdit *m_reason;
    QPushButton *m_return;
    QPushButton *m_pay;
    QPushButton *m_labels;
    QPushButton *m_reverse;
    ui::MessageLine *m_message;
};

// Purchasing (admins, section 7): orders, receiving goods, purchases, returns to suppliers, payments and what is due.
class PurchasingPage : public QWidget
{
    Q_OBJECT

public:
    explicit PurchasingPage(Services &services, QWidget *parent = nullptr);

signals:
    // Labels for a purchase's goods (FR-G15), printed from Products & stock > Labels.
    void labelsRequested(qint64 purchaseId);

public slots:
    void refresh();

private:
    QTabWidget *m_tabs;
    ReceiveTab *m_receive;
    SupplierReturnsTab *m_returns;
    SupplierPaymentsTab *m_payments;
};

} // namespace sm

#endif

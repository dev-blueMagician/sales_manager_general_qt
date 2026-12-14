#ifndef SM_SELLPAGE_H
#define SM_SELLPAGE_H

#include "customerreturns.h"
#include "sales.h"

#include <QDialog>
#include <QWidget>

class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTableWidgetItem;

namespace sm {

class Services;

namespace ui {
class MessageLine;
class NumberEdit;
class ProductPicker;
class QuantityEdit;
}

// The sale screen (section 9.1): scan or find products, change quantities, prices and discounts, choose the
// customer, take a split payment in any currency, and complete the sale. In an exchange, what comes back pays
// toward the new goods (FR-S12).
class SellPage : public QWidget
{
    Q_OBJECT

public:
    explicit SellPage(Services &services, QWidget *parent = nullptr);

    qint64 lastSaleId() const { return m_lastSale; }
    bool inExchange() const { return m_exchange; }
    int lineCount() const { return m_lines.size(); }
    const Sale &preview() const { return m_preview; }

public slots:
    void refresh();
    void newSale();
    // Ctrl and +/−: the chosen line's quantity (FR-S1).
    bool stepCurrent(int steps);
    void addProduct(qint64 productId);
    void addDamagedLine(qint64 reportId, qint64 quantity);
    void setCustomer(qint64 customerId);
    // The delivery as chosen in its dialog (FR-D2).
    void setDelivery(const sm::DeliveryInput &delivery);
    void addPayment();
    void payRest();
    void complete();
    void printLast();
    void saveLastPdf();
    // FR-S12: the return (with its approvals) pays toward the sale about to be made.
    void startExchange(const sm::ReturnInput &input);
    void cancelExchange();

signals:
    void saleSaved(qint64 saleId);

private slots:
    void productChosen(qint64 id);
    void chooseDamaged();
    void removeLine();
    void itemChanged(QTableWidgetItem *item);
    void customerChanged();
    void addCustomer();
    void methodChanged();
    void removePayment();
    void updatePreview();
    void channelChanged();
    void chooseDelivery();

private:
    struct Line
    {
        SaleLineInput in;
        QString name;
        QString unit;
        int decimals = 0;
        qint64 listPrice = 0;
        QString discountText;
    };

    void fillCustomers();
    void fillMethods();
    // The customer chosen: 0 for walk-in, -1 when the box holds text that is no customer.
    qint64 customerId() const;
    SaleInput input(bool withPayments = true) const;
    void showLines();
    void showLine(int i);
    void showPayments();
    void showTotals();
    void clearSale();
    void fillChannels();
    void showDelivery();
    QString paymentText(const SalePaymentInput &p) const;

    Services &m_services;
    QList<Line> m_lines;
    QList<SalePaymentInput> m_payments;
    Sale m_preview;
    bool m_previewOk = false;
    qint64 m_lastSale = 0;
    bool m_exchange = false;
    ReturnInput m_return;
    CustomerReturn m_returnPreview;

    QLabel *m_heading;
    QWidget *m_exchangeBar;
    QLabel *m_exchangeText;
    ui::ProductPicker *m_product;
    QTableWidget *m_table;
    QLineEdit *m_saleDiscount;
    QLineEdit *m_note;
    QDateEdit *m_date;
    QWidget *m_reasonRow;
    QLineEdit *m_reason;
    // An e-shop's order (FR-E3) and a delivery (FR-D2).
    QWidget *m_channelBox;
    QComboBox *m_channel;
    QLineEdit *m_eshopOrder;
    QLabel *m_deliveryText;
    DeliveryInput m_delivery;
    QComboBox *m_customer;
    QLabel *m_customerInfo;
    QComboBox *m_method;
    QComboBox *m_currency;
    ui::NumberEdit *m_amount;
    QLabel *m_amountCurrency;
    QTableWidget *m_paymentTable;
    QWidget *m_changeRow;
    QComboBox *m_changeCurrency;
    QLabel *m_total;
    QLabel *m_breakdown;
    QLabel *m_remainingTitle;
    QLabel *m_remaining;
    ui::MessageLine *m_message;
};

// Damaged goods on sale (FR-G9), to add to a sale: the report, its product, what is left and the price.
class DamagedGoodsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit DamagedGoodsDialog(Services &services, QWidget *parent = nullptr);
    qint64 reportId() const { return m_reportId; }
    qint64 quantity() const { return m_quantity; }

private slots:
    void choose();

private:
    Services &m_services;
    QTableWidget *m_table;
    ui::QuantityEdit *m_howMany;
    ui::MessageLine *m_message;
    qint64 m_reportId = 0;
    qint64 m_quantity = 0;
};

} // namespace sm

#endif

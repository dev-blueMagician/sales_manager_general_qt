#ifndef SM_PAYABLESTABS_H
#define SM_PAYABLESTABS_H

#include <QWidget>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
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

// Purchasing > Returns (FR-P6): goods going back to a supplier, from a purchase or without one, including damaged
// goods marked to go back; settled as a credit note or a refund. The returns made, with their reversal, are on the
// right.
class SupplierReturnsTab : public QWidget
{
    Q_OBJECT

public:
    explicit SupplierReturnsTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();
    void startFor(qint64 purchaseId);

private slots:
    void supplierChanged();
    void purchaseChanged();
    void settlementChanged();
    void lineEdited(QTableWidgetItem *item);
    void addLooseLine();
    void postReturn();
    void reverseReturn();

private:
    struct Row
    {
        qint64 purchaseLineId = 0;
        qint64 productId = 0;
        QString product;
        QString unit;
        int unitDecimals = 0;
        qint64 damageReportId = 0;
        QString from;
        qint64 left = -1; // -1 when there is no limit shown
        qint64 quantity = 0;
        qint64 credit = -1; // typed by hand; -1 for the price paid
    };
    void fillPurchases();
    void showRows();
    void showRow(int i);
    qint64 shownCredit(const Row &row) const;
    void updateTotal();
    void showList();
    QString returnCurrency() const;

    Services &m_services;
    QList<Row> m_rows;
    QGroupBox *m_formBox;
    QGroupBox *m_listBox;
    QComboBox *m_supplier;
    QComboBox *m_purchase;
    QDateEdit *m_date;
    QComboBox *m_reason;
    QComboBox *m_location;
    QWidget *m_looseRow;
    ui::ProductPicker *m_looseProduct;
    ui::QuantityEdit *m_looseQuantity;
    ui::NumberEdit *m_looseCredit;
    QTableWidget *m_lines;
    QRadioButton *m_creditNote;
    QRadioButton *m_refund;
    QComboBox *m_refundAccount;
    ui::NumberEdit *m_refundAmount;
    QLabel *m_refundCurrency = nullptr;
    QWidget *m_refundAmountRow;
    QLineEdit *m_note;
    QLabel *m_total;
    QTableWidget *m_returns;
    QLineEdit *m_reverseReason;
    ui::MessageLine *m_message;
};

// Purchasing > Payments (FR-P9): paying a supplier from any money account, in any currency, with the purchases to
// pay first; and the payments made, with their voiding.
class SupplierPaymentsTab : public QWidget
{
    Q_OBJECT

public:
    explicit SupplierPaymentsTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();
    void startFor(qint64 purchaseId);

private slots:
    void supplierChanged();
    void currencyChanged();
    void updatePreview();
    void payNow();
    void voidPayment();

private:
    void fillOpen(const QList<qint64> &ticked = QList<qint64>());
    void showList();

    Services &m_services;
    QComboBox *m_supplier;
    QDateEdit *m_date;
    QComboBox *m_account;
    ui::NumberEdit *m_amount;
    QLabel *m_accountCurrency = nullptr;
    QComboBox *m_currency;
    QLabel *m_agreedLabel;
    QWidget *m_agreedRow;
    ui::NumberEdit *m_agreed;
    QLabel *m_agreedCurrency = nullptr;
    QLabel *m_preview;
    QLineEdit *m_reference;
    QLineEdit *m_note;
    QTableWidget *m_open;
    QTableWidget *m_payments;
    QLineEdit *m_voidReason;
    ui::MessageLine *m_message;
};

// Purchasing > Due (FR-P8, FR-P5): what is owed to every supplier, the overdue first, and the recent price changes.
class DueTab : public QWidget
{
    Q_OBJECT

public:
    explicit DueTab(Services &services, QWidget *parent = nullptr);

signals:
    void payRequested(qint64 purchaseId);

public slots:
    void refresh();

private slots:
    void pay();

private:
    Services &m_services;
    QLabel *m_summary;
    QTableWidget *m_table;
    QTableWidget *m_changes;
    ui::MessageLine *m_message;
};

} // namespace sm

#endif

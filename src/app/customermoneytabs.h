#ifndef SM_CUSTOMERMONEYTABS_H
#define SM_CUSTOMERMONEYTABS_H

#include "customerpayments.h"

#include <QWidget>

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
}

// Customers > Payments (FR-K4): a payment from the chosen customer, paying the sales ticked first and then the
// oldest due; and their payments, with the receipt and, for admins, voiding.
class CustomerPaymentsTab : public QWidget
{
    Q_OBJECT

public:
    CustomerPaymentsTab(Services &services, ui::MessageLine *message, QWidget *parent = nullptr);
    void setCustomer(qint64 id);

signals:
    // A payment was taken or voided: what the customer owes has changed.
    void paymentsChanged();

public slots:
    void refresh();

private slots:
    void methodChanged();
    void updatePreview();
    void takePayment();
    void printReceipt();
    void savePdf();
    void voidPayment();

private:
    // What is typed. Returns false, after saying why, when a box holds something that isn't a number.
    bool readInput(CustomerPaymentInput *in, bool quiet) const;
    void fillMethods();
    void fillOpen(const QList<qint64> &ticked = QList<qint64>());
    void showList();
    qint64 chosenPayment() const;

    Services &m_services;
    ui::MessageLine *m_message;
    qint64 m_customerId = 0;
    QComboBox *m_method;
    QComboBox *m_currency;
    ui::NumberEdit *m_amount;
    QLabel *m_amountCurrency = nullptr;
    QLabel *m_rateLabel;
    QLineEdit *m_rate;
    QLabel *m_dateLabel;
    QDateEdit *m_date;
    QLineEdit *m_reference;
    QLineEdit *m_note;
    QLabel *m_preview;
    QTableWidget *m_open;
    QTableWidget *m_payments;
    QLineEdit *m_voidReason;
    QPushButton *m_void;
};

// Customers > Store credit (FR-K5): the chosen customer's store credit, paying it back (a clerk pays today, in cash,
// D16), and what was paid back, with the receipt and, for admins, voiding.
class CustomerCreditTab : public QWidget
{
    Q_OBJECT

public:
    CustomerCreditTab(Services &services, ui::MessageLine *message, QWidget *parent = nullptr);
    void setCustomer(qint64 id);

signals:
    // Credit was paid back or a payback voided: the customer's credit has changed.
    void creditChanged();

public slots:
    void refresh();

private slots:
    void methodChanged();
    void updatePreview();
    void payBack();
    void printReceipt();
    void savePdf();
    void voidPayback();

private:
    bool readInput(PaybackInput *in, bool quiet) const;
    void fillMethods();
    void showCredit();
    void showList();
    qint64 chosenPayback() const;

    Services &m_services;
    ui::MessageLine *m_message;
    qint64 m_customerId = 0;
    QLabel *m_credit;
    QComboBox *m_method;
    QComboBox *m_currency;
    ui::NumberEdit *m_amount;
    QLabel *m_amountCurrency = nullptr;
    QLabel *m_rateLabel;
    QLineEdit *m_rate;
    QLabel *m_dateLabel;
    QDateEdit *m_date;
    QLineEdit *m_reference;
    QLineEdit *m_note;
    QLabel *m_preview;
    QTableWidget *m_paybacks;
    QLineEdit *m_voidReason;
    QPushButton *m_void;
};

// Customers > Statement (FR-K6), for admins: what was owed before the period, then each sale, return and payment
// with the running balance. Saved as CSV; printing comes with the reports.
class CustomerStatementTab : public QWidget
{
    Q_OBJECT

public:
    CustomerStatementTab(Services &services, ui::MessageLine *message, QWidget *parent = nullptr);
    void setCustomer(qint64 id);

public slots:
    void refresh();

private slots:
    void showStatement();
    void saveCsv();

private:
    Services &m_services;
    ui::MessageLine *m_message;
    qint64 m_customerId = 0;
    QDateEdit *m_from;
    QDateEdit *m_to;
    QLabel *m_opening;
    QTableWidget *m_table;
    QLabel *m_closing;
    CustomerStatement m_statement;
};

} // namespace sm

#endif

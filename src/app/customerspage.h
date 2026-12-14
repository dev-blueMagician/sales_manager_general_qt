#ifndef SM_CUSTOMERSPAGE_H
#define SM_CUSTOMERSPAGE_H

#include "customers.h"

#include <QDialog>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;
class QTableWidget;

namespace sm {

class CustomerCreditTab;
class CustomerPaymentsTab;
class CustomerStatementTab;
class Services;

namespace ui {
class MessageLine;
class NumberEdit;
}

// A customer's details (FR-K1). The boxes are named after the customer service's fields.
class CustomerForm : public QWidget
{
    Q_OBJECT

public:
    explicit CustomerForm(Services &services, QWidget *parent = nullptr);
    void setCustomer(const Customer &customer);
    // The customer as typed, over `base`. Throws Error for a payment term or credit limit that isn't a number.
    Customer customer(const Customer &base) const;
    void clear();

private:
    Services &m_services;
    QLineEdit *m_name;
    QLineEdit *m_phone;
    QLineEdit *m_email;
    QLineEdit *m_address;
    QLineEdit *m_taxNumber;
    QLineEdit *m_terms;
    ui::NumberEdit *m_limit;
    QLineEdit *m_notes;
};

// Adds a customer without leaving the sale screen (FR-K1). What was typed in the customer box starts the name, or
// the phone number when it is mostly digits.
class CustomerDialog : public QDialog
{
    Q_OBJECT

public:
    CustomerDialog(Services &services, const QString &typed, QWidget *parent = nullptr);
    qint64 customerId() const { return m_id; }

public slots:
    void save();

private:
    Services &m_services;
    CustomerForm *m_form;
    ui::MessageLine *m_message;
    qint64 m_id = 0;
};

// Customers (section 8): the list with each balance (what they owe, or their credit; FR-K8), filtered by it if asked,
// and the chosen customer's details, history with their account, payments, store credit and (admins) statement.
class CustomersPage : public QWidget
{
    Q_OBJECT

public:
    explicit CustomersPage(Services &services, QWidget *parent = nullptr);
    QTabWidget *tabs() const { return m_tabs; }

public slots:
    void refresh();
    void newCustomer();
    void showCustomer(qint64 id);

private slots:
    void filterChanged();
    void customerChosen();
    void save();
    void toggleActive();
    void erase();

private:
    void showHistory();

    Services &m_services;
    qint64 m_id = 0;
    QLineEdit *m_search;
    QCheckBox *m_showInactive;
    QComboBox *m_balanceFilter;
    QTableWidget *m_table;
    QTabWidget *m_tabs;
    CustomerForm *m_form;
    QPushButton *m_toggle;
    QPushButton *m_erase;
    QLabel *m_summary;
    QLabel *m_account;
    QTableWidget *m_history;
    CustomerPaymentsTab *m_payments;
    CustomerCreditTab *m_credit;
    CustomerStatementTab *m_statement = nullptr; // admins only
    ui::MessageLine *m_message;
};

// What a customer owes, or their credit, for lists: "Owes 12.00" or "In credit 5.00", and "overdue" when some of
// what they owe is.
QString customerBalanceText(Services &services, qint64 balance, qint64 overdue = 0);

} // namespace sm

#endif

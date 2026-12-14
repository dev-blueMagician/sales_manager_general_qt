#ifndef SM_MONEYTAB_H
#define SM_MONEYTAB_H

#include <QDialog>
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

// Adds or changes a money account (FR-C7).
class MoneyAccountDialog : public QDialog
{
    Q_OBJECT

public:
    // id 0 adds a new account.
    MoneyAccountDialog(Services &services, qint64 id, QWidget *parent = nullptr);

private slots:
    void currencyChanged();
    void save();

private:
    Services &m_services;
    qint64 m_id;
    QLineEdit *m_name;
    QComboBox *m_kind;
    QComboBox *m_currency;
    ui::NumberEdit *m_opening;
    QLabel *m_openingSuffix = nullptr;
    QDateEdit *m_openingDate;
    ui::MessageLine *m_message;
};

// Adds or changes a payment method (FR-C6).
class PaymentMethodDialog : public QDialog
{
    Q_OBJECT

public:
    PaymentMethodDialog(Services &services, qint64 id, QWidget *parent = nullptr);

private slots:
    void typeChanged();
    void currencyChanged();
    void save();

private:
    Services &m_services;
    qint64 m_id;
    QLineEdit *m_name;
    QComboBox *m_type;
    QComboBox *m_currency;
    QComboBox *m_account;
    QLineEdit *m_fee;
    QWidget *m_currencyRow;
    QWidget *m_accountRow;
    ui::MessageLine *m_message;
};

// Settings > Money: money accounts and payment methods (section 5).
class MoneyTab : public QWidget
{
    Q_OBJECT

public:
    explicit MoneyTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void newAccount();
    void editAccount();
    void toggleAccount();
    void newMethod();
    void editMethod();
    void moveMethodUp();
    void moveMethodDown();
    void toggleMethod();
    void selectionChanged();

private:
    Services &m_services;
    QTableWidget *m_accounts;
    QTableWidget *m_methods;
    QPushButton *m_editAccount;
    QPushButton *m_toggleAccount;
    QPushButton *m_editMethod;
    QPushButton *m_up;
    QPushButton *m_down;
    QPushButton *m_toggleMethod;
    ui::MessageLine *m_message;
};

} // namespace sm

#endif

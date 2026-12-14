#ifndef SM_ESHOPSPAGE_H
#define SM_ESHOPSPAGE_H

#include "eshops.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;
class QTableWidget;

namespace sm {

class CommissionEdit;
class Services;

namespace ui {
class MessageLine;
class NumberEdit;
class ProductPicker;
}

// Fills a list of the e-shops (active ones only unless asked), keeping the one chosen.
void fillEshopCombo(QComboBox *combo, Services &services, bool activeOnly);

// E-shops > E-shops (FR-E1): the list, and each one's contact, usual commission, order fee, whether its percentage
// takes in the delivery fee, and what it keeps when goods come back.
class EshopsTab : public QWidget
{
    Q_OBJECT

public:
    explicit EshopsTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();
    void newEshop();

signals:
    void changed();

private slots:
    void eshopChosen();
    void save();
    void toggleActive();

private:
    Services &m_services;
    qint64 m_id = 0;
    QTableWidget *m_table;
    QLabel *m_formTitle;
    QLineEdit *m_name;
    QLineEdit *m_contact;
    QLineEdit *m_phone;
    QLineEdit *m_website;
    CommissionEdit *m_commission;
    ui::NumberEdit *m_orderFee;
    QCheckBox *m_onDeliveryFee;
    ui::NumberEdit *m_returnKeep;
    QLineEdit *m_notes;
    QPushButton *m_toggle;
    ui::MessageLine *m_message;
};

// E-shops > Rules and listings (FR-E2, FR-E6): an e-shop's commission for a product or a category, and the products
// listed on it with their price there.
class EshopRulesTab : public QWidget
{
    Q_OBJECT

public:
    explicit EshopRulesTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void eshopChanged();
    void ruleForChanged();
    void saveRule();
    void removeRule();
    void ruleChosen();
    void listingChosen();
    void saveListing();
    void unlist();

private:
    void showRules();
    void showListings();

    Services &m_services;
    QList<CommissionRule> m_rules;
    QList<EshopListing> m_listings;
    QComboBox *m_eshop;
    QLabel *m_usual;
    QTableWidget *m_rulesTable;
    QComboBox *m_ruleFor;
    ui::ProductPicker *m_ruleProduct;
    QComboBox *m_ruleCategory;
    CommissionEdit *m_ruleCommission;
    QTableWidget *m_listingsTable;
    ui::ProductPicker *m_listingProduct;
    ui::NumberEdit *m_listingPrice;
    ui::MessageLine *m_message;
};

// E-shops > Payments (FR-E5): what is owed to an e-shop and on which orders, paying it from any account with a
// difference such as bank charges, and the payments made; one made by mistake is reversed.
class EshopPaymentsTab : public QWidget
{
    Q_OBJECT

public:
    explicit EshopPaymentsTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

signals:
    void changed();

private slots:
    void eshopChanged();
    void accountChanged();
    void updatePreview();
    void pay();
    void reversePayment();

private:
    bool readInput(EshopPaymentInput *in, bool quiet);
    void showPayments();

    Services &m_services;
    QComboBox *m_eshop;
    QLabel *m_owed;
    QTableWidget *m_orders;
    QDateEdit *m_date;
    QComboBox *m_account;
    ui::NumberEdit *m_amount;
    QLabel *m_amountCurrency = nullptr;
    QWidget *m_rateRow;
    QLineEdit *m_rate;
    ui::NumberEdit *m_difference;
    QLineEdit *m_differenceReason;
    QLineEdit *m_reference;
    QLabel *m_preview;
    QTableWidget *m_payments;
    QLineEdit *m_reason;
    ui::MessageLine *m_message;
};

// E-shops > Statement (FR-E6): orders, returns, commission, payments and what is owed, for a period.
class EshopStatementTab : public QWidget
{
    Q_OBJECT

public:
    explicit EshopStatementTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();
    void showStatement();

private slots:
    void saveCsv();

private:
    Services &m_services;
    EshopStatement m_statement;
    QComboBox *m_eshop;
    QDateEdit *m_from;
    QDateEdit *m_to;
    QLabel *m_opening;
    QTableWidget *m_table;
    QLabel *m_closing;
    QLabel *m_totals;
    ui::MessageLine *m_message;
};

// E-shops (section 10.3), admins only.
class EshopsPage : public QWidget
{
    Q_OBJECT

public:
    explicit EshopsPage(Services &services, QWidget *parent = nullptr);
    QTabWidget *tabs() const { return m_tabs; }

public slots:
    void refresh();

private:
    QTabWidget *m_tabs;
};

} // namespace sm

#endif

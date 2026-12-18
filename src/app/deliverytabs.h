#ifndef SM_DELIVERYTABS_H
#define SM_DELIVERYTABS_H

#include "deliveries.h"
#include "sales.h"

#include <QDialog>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QTableWidget;

namespace sm {

class AccountChooser;
class Services;

namespace ui {
class MessageLine;
class NumberEdit;
}

// Settings > Couriers (FR-D1), admins only: the list, each courier's details and usual fee, and the cash each holds.
class CouriersTab : public QWidget
{
    Q_OBJECT

public:
    explicit CouriersTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();
    void newCourier();

private slots:
    void courierChosen();
    void save();
    void toggleActive();

private:
    Services &m_services;
    qint64 m_id = 0;
    QTableWidget *m_table;
    QLabel *m_formTitle;
    QLineEdit *m_name;
    QLineEdit *m_company;
    QLineEdit *m_phone;
    ui::NumberEdit *m_fee;
    QPushButton *m_toggle;
    ui::MessageLine *m_message;
};

// Sales > Deliveries (FR-D3): what is waiting and what is out, each delivery's details while open, sending it out,
// marking it delivered, and failing or cancelling it, which brings the goods back.
class DeliveriesTab : public QWidget
{
    Q_OBJECT

public:
    explicit DeliveriesTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();
    void showDelivery(qint64 id);

signals:
    void changed();

private slots:
    void showList();
    void deliveryChosen();
    void saveDelivery();
    void sendOut();
    void backToWaiting();
    void markDelivered();
    void failDelivery();
    void cancelDelivery();

private:
    void fillCouriers(QComboBox *combo, const QString &firstItem, qint64 keep);
    void end(bool failed);
    void setButtons();

    Services &m_services;
    QList<Delivery> m_list;
    Delivery m_delivery;
    QComboBox *m_status;
    QComboBox *m_courierFilter;
    QTableWidget *m_table;
    QLabel *m_title;
    QLabel *m_summary;
    QComboBox *m_courier;
    QLineEdit *m_address;
    QLineEdit *m_phone;
    ui::NumberEdit *m_courierFee;
    QLineEdit *m_note;
    QPushButton *m_save;
    QPushButton *m_sendOut;
    QPushButton *m_back;
    QPushButton *m_delivered;
    QLineEdit *m_reason;
    QCheckBox *m_keepAsCredit;
    QPushButton *m_fail;
    QPushButton *m_cancel;
    ui::MessageLine *m_message;
};

// Sales > Couriers' cash (FR-D4): what each courier holds from deliveries and since when, handing it over into a
// cash drawer of any currency less the fee they keep (by default what the shop owes them, FR-D5), and the handovers
// made; an admin reverses one made by mistake.
class CourierCashTab : public QWidget
{
    Q_OBJECT

public:
    explicit CourierCashTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void courierChosen();
    void updateFee();
    void handOver();
    void showHandovers();
    void reverseHandover();

private:
    QList<qint64> chosenDeliveries() const;

    Services &m_services;
    QList<Delivery> m_held;
    qint64 m_owed = 0;
    bool m_feeTyped = false;
    QTableWidget *m_couriers;
    QLabel *m_heldTitle;
    QTableWidget *m_deliveries;
    ui::NumberEdit *m_fee;
    AccountChooser *m_into;
    QLineEdit *m_note;
    QLabel *m_preview;
    QDateEdit *m_from;
    QDateEdit *m_to;
    QTableWidget *m_handovers;
    QLineEdit *m_reason;
    ui::MessageLine *m_message;
};

// Sales > Courier fees (FR-D5): what the shop owes each courier for their deliveries, paying it from any account in
// any currency (a clerk pays today, from a cash drawer, D16), and the payments made; an admin reverses one made by
// mistake.
class CourierFeesTab : public QWidget
{
    Q_OBJECT

public:
    explicit CourierFeesTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void courierChosen();
    void updatePreview();
    void pay();
    void showPayments();
    void reversePayment();

private:
    bool readInput(CourierPaymentInput *in, bool quiet);

    Services &m_services;
    QTableWidget *m_owed;
    QLabel *m_formTitle;
    QDateEdit *m_date;
    ui::NumberEdit *m_amount;
    AccountChooser *m_from;
    QLineEdit *m_reference;
    QLineEdit *m_note;
    QLabel *m_preview;
    QDateEdit *m_listFrom;
    QDateEdit *m_listTo;
    QTableWidget *m_payments;
    QLineEdit *m_reason;
    ui::MessageLine *m_message;
};

// The Sell page's delivery (FR-D2): the courier, the address and phone (the customer's unless changed), the fee the
// customer pays, what the shop pays the courier, and a note.
// The sale screen's delivery (FR-D2, FR-D6, FR-D7): where to, by which courier, who pays it and in which currency,
// and whether what isn't paid at the counter is collected by the courier or goes on the customer's account.
class DeliveryDialog : public QDialog
{
    Q_OBJECT

public:
    // customerId 0 for a walk-in, whose address is typed and whose delivery is always collected.
    DeliveryDialog(Services &services, const DeliveryInput &delivery, qint64 customerId, QWidget *parent = nullptr);
    DeliveryInput delivery() const { return m_result; }

private slots:
    void courierChanged();
    void payerChanged();
    void showInHome();
    void accept() override;
    void removeDelivery();

private:
    QComboBox *currencyBox(const QString &objectName, const QString &current, ui::NumberEdit *edit);
    QString inHomeText(ui::NumberEdit *edit, QComboBox *currency) const;

    Services &m_services;
    DeliveryInput m_result;
    QComboBox *m_courier;
    QLineEdit *m_address;
    QLineEdit *m_phone;
    QRadioButton *m_customerPays;
    QRadioButton *m_shopPays;
    QWidget *m_feeRow;
    ui::NumberEdit *m_fee;
    QComboBox *m_feeCurrency;
    QLabel *m_feeInHome;
    ui::NumberEdit *m_courierFee;
    QComboBox *m_courierFeeCurrency;
    QLabel *m_courierFeeInHome;
    QRadioButton *m_onDelivery;
    QRadioButton *m_onAccount;
    QLineEdit *m_note;
    ui::MessageLine *m_message;
};

} // namespace sm

#endif

#ifndef SM_DELIVERIES_H
#define SM_DELIVERIES_H

#include <QDate>
#include <QList>
#include <QString>

#include "listorder.h"

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class CurrencyService;
class Database;
class MoneyService;
class ReceivablesService;
class ReturnService;
class SaleService;

// FR-D3: waiting, then with the courier, then delivered or failed; cancelled if it ends before going out.
enum class DeliveryStatus { Waiting, Out, Delivered, Failed, Cancelled };
QString deliveryStatusCode(DeliveryStatus status);
DeliveryStatus deliveryStatusFromCode(const QString &code);
QString deliveryStatusName(DeliveryStatus status);

// FR-D1.
struct Courier
{
    qint64 id = 0;
    QString name;
    QString company;
    QString phone;
    qint64 defaultFee = 0; // home minor units: what the shop usually pays for one delivery
    bool active = true;
    qint64 held = 0;       // read only: cash collected on delivery and not yet handed over (FR-D4)
    QDate heldSince;       // read only: the oldest delivery of that cash
    qint64 feesOwed = 0;   // read only: their fees the shop still owes them (FR-D5); below 0 when paid ahead
};

struct Delivery
{
    qint64 id = 0;
    qint64 saleId = 0;
    QString saleNumber;
    QDate saleDate;
    qint64 saleTotal = 0;
    qint64 customerId = 0;
    QString customerName;
    qint64 courierId = 0;
    QString courierName;
    QString address;
    QString phone;
    QString note;
    qint64 deliveryFee = 0; // charged to the customer, part of the sale's total
    qint64 courierFee = 0;  // what the shop pays the courier
    bool shopPays = false;  // a free delivery (FR-D7)
    bool onAccount = false; // what the sale left unpaid is on the customer's account, not collected (FR-D6)
    // The fees as typed (FR-D7): the currency is empty when typed in the home currency.
    QString feeCurrency;
    qint64 feeAmount = 0;
    QString courierFeeCurrency;
    qint64 courierFeeAmount = 0;
    DeliveryStatus status = DeliveryStatus::Waiting;
    QDate outDate;
    QDate finishedDate;
    qint64 toCollect = 0;   // while open: what the sale still owes, which the courier collects (0 on account)
    qint64 collected = 0;   // once delivered
    qint64 handedOver = 0;  // of what was collected
    QString handoverNumber;
    QString reason;         // why it failed or was cancelled
    qint64 returnId = 0;    // the return that brought the goods back
    QString returnNumber;
    QString eshopName;
    QString eshopOrder;
    QString changedBy;
    bool open() const { return status == DeliveryStatus::Waiting || status == DeliveryStatus::Out; }
    qint64 held() const { return collected - handedOver; }
};

struct DeliveryFilter
{
    enum { Open = -1, All = -2 };
    int status = Open;      // a DeliveryStatus, Open (waiting and out) or All
    qint64 courierId = 0;
    QDate from;             // the sales' dates; invalid for no limit
    QDate to;
    ListOrder order;        // keys: sale, date, customer, address, courier, status, cash (NFR-12)
};

// What can change while a delivery is waiting or out.
struct DeliveryChange
{
    qint64 courierId = 0;   // 0 for none, while waiting
    QString address;
    QString phone;
    qint64 courierFee = 0;
    QString note;
};

// FR-D3: a failed or cancelled delivery brings the goods back and refunds or cancels what was paid, in one step.
struct DeliveryEndInput
{
    QString reason;
    bool keepAsCredit = false; // what was paid stays on the customer's account
    qint64 refundMethodId = 0; // 0 for the sale's first method
    QString refundCurrency;
};

// What each courier holds, for the home screen (FR-D4).
struct CourierCash
{
    qint64 courierId = 0;
    QString courierName;
    qint64 held = 0;
    QDate since;
    int deliveries = 0;
};

struct HandoverInput
{
    qint64 courierId = 0;
    QList<qint64> deliveryIds; // empty for everything the courier holds
    qint64 feeTaken = -1;      // the courier's fees kept out of the cash; -1 for what the shop owes them (FR-D5), as
                               // far as the cash goes
    qint64 accountId = 0;      // the cash drawer it goes into; 0 for the home currency's (FR-C10)
    qint64 accountAmount = 0;  // what was put in that drawer when it isn't the home currency's: 0 for the value at
                               // the day's rate, or what the courier really handed over
    QString note;
};

struct HandoverLine
{
    qint64 deliveryId = 0;
    qint64 saleId = 0;
    QString saleNumber;
    QString customerName;
    qint64 amount = 0;
    qint64 courierFee = 0;
};

// FR-D4: cash collected on delivery put into the home cash drawer, less the courier's fee when it is taken out of it.
struct Handover
{
    qint64 id = 0;
    QString number;
    qint64 courierId = 0;
    QString courierName;
    QDate date;
    qint64 collected = 0;
    qint64 feeTaken = 0;
    qint64 accountId = 0;
    QString accountName;
    QString accountCurrency;
    qint64 accountAmount = 0; // what went into the drawer, in its currency
    qint64 rate = 0;          // the rate that implies, for one unit of the drawer's currency
    QString note;
    bool reversed = false;
    QString reverseReason;
    QString clerk;
    QList<HandoverLine> lines;
    qint64 handedIn() const { return collected - feeTaken; } // what it settles, in the home currency
};

// FR-D5: a payment of what the shop owes a courier for their deliveries, from any account (FR-C10).
struct CourierPaymentInput
{
    qint64 courierId = 0;
    QDate date;               // invalid for today; clerks always pay today
    qint64 amount = 0;        // what it pays off, in the home currency
    qint64 accountId = 0;     // what it is paid from; a clerk pays from a cash drawer
    qint64 accountAmount = 0; // what leaves the account when it isn't in the home currency: 0 for the value at the
                              // day's rate, or the amount agreed
    QString reference;
    QString note;
};

struct CourierPayment
{
    qint64 id = 0;
    QString number;
    qint64 courierId = 0;
    QString courierName;
    QDate date;
    qint64 amount = 0;
    qint64 accountId = 0;
    QString accountName;
    QString accountCurrency;
    qint64 accountAmount = 0;
    qint64 rate = 0;
    QString reference;
    QString note;
    bool reversed = false;
    QString reverseReason;
    QString clerk;
};

// Deliveries and couriers (section 10.1). Delivery sales are made by the sale service; this one takes them through
// their statuses, collects cash on delivery, and hands that cash over.
class DeliveryService
{
public:
    DeliveryService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                    MoneyService &money, ReceivablesService &receivables, SaleService &sales, ReturnService &returns,
                    const Clock &clock);

    // Couriers: an admin adds and changes them.
    QList<Courier> couriers(bool activeOnly = false) const;
    Courier courier(qint64 id) const;
    qint64 saveCourier(Courier courier);
    void setCourierActive(qint64 id, bool active);

    QList<Delivery> deliveries(const DeliveryFilter &filter = DeliveryFilter()) const;
    Delivery delivery(qint64 id) const;
    // 0 when the sale isn't delivered.
    qint64 deliveryForSale(qint64 saleId) const;

    void change(qint64 id, const DeliveryChange &change);
    // Waiting to with the courier; courierId 0 keeps the one chosen.
    void sendOut(qint64 id, qint64 courierId = 0);
    void backToWaiting(qint64 id);
    // With the courier to delivered: what the sale still owes is collected, and the courier holds it; on account
    // (FR-D6), nothing is collected and the customer still owes it.
    void markDelivered(qint64 id);
    // With the courier to failed, or waiting to cancelled: the goods come back. Return the return's id.
    qint64 fail(qint64 id, const DeliveryEndInput &input);
    qint64 cancel(qint64 id, const DeliveryEndInput &input);

    QList<CourierCash> cashHeld() const;
    // Delivered, with cash the courier still holds.
    QList<Delivery> held(qint64 courierId) const;
    qint64 handOver(const HandoverInput &input);
    // An admin, for a handover made by mistake: the cash goes back to the courier.
    void reverseHandover(qint64 id, const QString &reason);
    // Newest first unless ordered otherwise (keys: number, date, courier, collected, fee, handedIn); at most 1,000.
    QList<Handover> handovers(qint64 courierId = 0, const QDate &from = QDate(), const QDate &to = QDate(),
                              const ListOrder &order = ListOrder()) const;
    Handover handover(qint64 id) const;

    // FR-D5: what the shop owes a courier: the fees of their delivered and failed deliveries, less those kept out of
    // handovers and what was paid them (D15: only deliveries and handovers since build step 10 count).
    qint64 feesOwed(qint64 courierId) const;
    // Works out what leaves the account, without saving: the form shows it as it is typed. Throws Error.
    qint64 courierPaymentAccountAmount(const CourierPaymentInput &input, qint64 *rate = nullptr) const;
    qint64 payCourier(const CourierPaymentInput &input);
    // Admins only, with a reason: what it paid is owed again.
    void reverseCourierPayment(qint64 id, const QString &reason);
    // Newest first unless ordered otherwise (keys: number, date, courier, amount, account, paid); at most 1,000.
    QList<CourierPayment> courierPayments(qint64 courierId = 0, const QDate &from = QDate(), const QDate &to = QDate(),
                                          const ListOrder &order = ListOrder()) const;
    CourierPayment courierPayment(qint64 id) const;

private:
    qint64 end(qint64 id, const DeliveryEndInput &input, DeliveryStatus from, DeliveryStatus to);
    void setStatus(qint64 id, DeliveryStatus status);

    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    CurrencyService &m_currencies;
    MoneyService &m_money;
    ReceivablesService &m_receivables;
    SaleService &m_sales;
    ReturnService &m_returns;
    const Clock &m_clock;
};

} // namespace sm

#endif

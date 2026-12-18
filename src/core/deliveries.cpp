#include "deliveries.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "currencies.h"
#include "customerreturns.h"
#include "customers.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "money.h"
#include "moneyaccounts.h"
#include "sales.h"
#include "texts.h"

#include <QHash>
#include <QSet>
#include <QSqlQuery>

namespace sm {

namespace {

const char *const kStatusCodes[] = {"waiting", "out", "delivered", "failed", "cancelled"};

// What has been handed over of a delivery's cash, by handovers not reversed.
const char kHandedSql[] = "coalesce((SELECT sum(h.amount) FROM handover_deliveries h JOIN handovers ho ON "
                          "ho.id = h.handover_id WHERE h.delivery_id = d.id AND ho.status = 'posted'), 0)";

QString deliveryColumns()
{
    return QStringLiteral("SELECT d.id, d.sale_id, s.number, s.sale_date, s.total, coalesce(s.customer_id, 0), "
                          "coalesce(c.name, ''), coalesce(c.phone, ''), coalesce(d.courier_id, 0), coalesce(co.name, ''), "
                          "d.address, d.phone, d.note, s.delivery_fee, d.courier_fee, d.status, coalesce(d.out_date, ''), "
                          "coalesce(d.finished_date, ''), d.collected, %1, coalesce((SELECT ho.number FROM "
                          "handover_deliveries h JOIN handovers ho ON ho.id = h.handover_id WHERE h.delivery_id = d.id AND "
                          "ho.status = 'posted' ORDER BY ho.id DESC LIMIT 1), ''), d.reason, coalesce(d.return_id, 0), "
                          "coalesce(r.number, ''), coalesce(e.name, ''), s.eshop_order, coalesce(u.username, ''), "
                          "d.shop_pays, d.on_account, coalesce(d.fee_currency, ''), coalesce(d.fee_amount, 0), "
                          "coalesce(d.courier_fee_currency, ''), coalesce(d.courier_fee_amount, 0) "
                          "FROM deliveries d JOIN sales s ON s.id = d.sale_id LEFT JOIN customers c ON c.id = s.customer_id "
                          "LEFT JOIN couriers co ON co.id = d.courier_id LEFT JOIN customer_returns r ON r.id = d.return_id "
                          "LEFT JOIN eshops e ON e.id = s.eshop_id LEFT JOIN users u ON u.id = d.changed_by")
        .arg(QLatin1String(kHandedSql));
}

Delivery deliveryFromRow(const QSqlQuery &q)
{
    Delivery d;
    d.id = q.value(0).toLongLong();
    d.saleId = q.value(1).toLongLong();
    d.saleNumber = q.value(2).toString();
    d.saleDate = fromStoredDate(q.value(3).toString());
    d.saleTotal = q.value(4).toLongLong();
    d.customerId = q.value(5).toLongLong();
    d.customerName = q.value(6).toString().isEmpty() ? q.value(7).toString() : q.value(6).toString();
    d.courierId = q.value(8).toLongLong();
    d.courierName = q.value(9).toString();
    d.address = q.value(10).toString();
    d.phone = q.value(11).toString();
    d.note = q.value(12).toString();
    d.deliveryFee = q.value(13).toLongLong();
    d.courierFee = q.value(14).toLongLong();
    d.status = deliveryStatusFromCode(q.value(15).toString());
    d.outDate = fromStoredDate(q.value(16).toString());
    d.finishedDate = fromStoredDate(q.value(17).toString());
    d.collected = q.value(18).toLongLong();
    d.handedOver = q.value(19).toLongLong();
    d.handoverNumber = q.value(20).toString();
    d.reason = q.value(21).toString();
    d.returnId = q.value(22).toLongLong();
    d.returnNumber = q.value(23).toString();
    d.eshopName = q.value(24).toString();
    d.eshopOrder = q.value(25).toString();
    d.changedBy = q.value(26).toString();
    d.shopPays = q.value(27).toInt() == 1;
    d.onAccount = q.value(28).toInt() == 1;
    d.feeCurrency = q.value(29).toString();
    d.feeAmount = q.value(30).toLongLong();
    d.courierFeeCurrency = q.value(31).toString();
    d.courierFeeAmount = q.value(32).toLongLong();
    return d;
}

// What the shop owes the courier co (FR-D5): the fees of their delivered and failed deliveries, less those kept out
// of handovers and what was paid them. D15: deliveries settled before build step 10, and the handovers before it,
// are left out.
const char kFeesOwedSql[] =
    "(coalesce((SELECT sum(d.courier_fee) FROM deliveries d WHERE d.courier_id = co.id AND d.fee_owed = 1 AND "
    "d.status IN ('delivered', 'failed')), 0) - coalesce((SELECT sum(h.fee_taken) FROM handovers h WHERE "
    "h.courier_id = co.id AND h.status = 'posted' AND h.fee_settles = 1), 0) - coalesce((SELECT sum(p.amount) FROM "
    "courier_payments p WHERE p.courier_id = co.id AND p.status = 'posted'), 0))";

QString courierColumns()
{
    return QStringLiteral("SELECT co.id, co.name, co.company, co.phone, co.default_fee, co.active, %1 FROM couriers co")
        .arg(QLatin1String(kFeesOwedSql));
}

Courier courierFromRow(const QSqlQuery &q)
{
    Courier c;
    c.id = q.value(0).toLongLong();
    c.name = q.value(1).toString();
    c.company = q.value(2).toString();
    c.phone = q.value(3).toString();
    c.defaultFee = q.value(4).toLongLong();
    c.active = q.value(5).toInt() == 1;
    c.feesOwed = q.value(6).toLongLong();
    return c;
}

// Handovers before build step 10 went into the home cash drawer and keep no amount of their own there.
const char kHandoverColumns[] =
    "SELECT h.id, h.number, h.courier_id, co.name, h.handover_date, h.collected, h.fee_taken, h.account_id, a.name, "
    "h.note, h.status = 'reversed', h.reverse_reason, coalesce(u.username, ''), a.currency_code, "
    "coalesce(h.account_amount, h.collected - h.fee_taken), coalesce(h.rate, 0) FROM handovers h JOIN couriers co ON "
    "co.id = h.courier_id JOIN money_accounts a ON a.id = h.account_id LEFT JOIN users u ON u.id = h.created_by";

const char kCourierPaymentColumns[] =
    "SELECT p.id, p.number, p.courier_id, co.name, p.payment_date, p.amount, p.account_id, a.name, a.currency_code, "
    "p.account_amount, p.rate, p.reference, p.note, p.status = 'reversed', p.reverse_reason, coalesce(u.username, '') "
    "FROM courier_payments p JOIN couriers co ON co.id = p.courier_id JOIN money_accounts a ON a.id = p.account_id "
    "LEFT JOIN users u ON u.id = p.created_by";

CourierPayment courierPaymentFromRow(const QSqlQuery &q)
{
    CourierPayment p;
    p.id = q.value(0).toLongLong();
    p.number = q.value(1).toString();
    p.courierId = q.value(2).toLongLong();
    p.courierName = q.value(3).toString();
    p.date = fromStoredDate(q.value(4).toString());
    p.amount = q.value(5).toLongLong();
    p.accountId = q.value(6).toLongLong();
    p.accountName = q.value(7).toString();
    p.accountCurrency = q.value(8).toString();
    p.accountAmount = q.value(9).toLongLong();
    p.rate = q.value(10).toLongLong();
    p.reference = q.value(11).toString();
    p.note = q.value(12).toString();
    p.reversed = q.value(13).toInt() == 1;
    p.reverseReason = q.value(14).toString();
    p.clerk = q.value(15).toString();
    return p;
}

Handover handoverFromRow(const QSqlQuery &q)
{
    Handover h;
    h.id = q.value(0).toLongLong();
    h.number = q.value(1).toString();
    h.courierId = q.value(2).toLongLong();
    h.courierName = q.value(3).toString();
    h.date = fromStoredDate(q.value(4).toString());
    h.collected = q.value(5).toLongLong();
    h.feeTaken = q.value(6).toLongLong();
    h.accountId = q.value(7).toLongLong();
    h.accountName = q.value(8).toString();
    h.note = q.value(9).toString();
    h.reversed = q.value(10).toInt() == 1;
    h.reverseReason = q.value(11).toString();
    h.clerk = q.value(12).toString();
    h.accountCurrency = q.value(13).toString();
    h.accountAmount = q.value(14).toLongLong();
    h.rate = q.value(15).toLongLong() > 0 ? q.value(15).toLongLong() : kRateOne;
    return h;
}

} // namespace

QString deliveryStatusCode(DeliveryStatus status)
{
    return QLatin1String(kStatusCodes[int(status)]);
}

DeliveryStatus deliveryStatusFromCode(const QString &code)
{
    for (int i = 0; i < 5; ++i) {
        if (code == QLatin1String(kStatusCodes[i]))
            return DeliveryStatus(i);
    }
    return DeliveryStatus::Waiting;
}

QString deliveryStatusName(DeliveryStatus status)
{
    return T(QStringLiteral(SM_TEXT_PREFIX("deliveryStatuses.")) + deliveryStatusCode(status));
}

DeliveryService::DeliveryService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                                 MoneyService &money, ReceivablesService &receivables, SaleService &sales,
                                 ReturnService &returns, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_currencies(currencies)
    , m_money(money)
    , m_receivables(receivables)
    , m_sales(sales)
    , m_returns(returns)
    , m_clock(clock)
{
}

// --- Couriers ---

QList<Courier> DeliveryService::couriers(bool activeOnly) const
{
    QHash<qint64, CourierCash> cash;
    for (const CourierCash &c : cashHeld())
        cash.insert(c.courierId, c);
    QList<Courier> list;
    QSqlQuery q = m_db.exec(courierColumns()
                            + (activeOnly ? QStringLiteral(" WHERE co.active = 1") : QString())
                            + QStringLiteral(" ORDER BY co.active DESC, co.name COLLATE NOCASE"));
    while (q.next()) {
        Courier c = courierFromRow(q);
        c.held = cash.value(c.id).held;
        c.heldSince = cash.value(c.id).since;
        list.append(c);
    }
    return list;
}

Courier DeliveryService::courier(qint64 id) const
{
    QSqlQuery q = m_db.exec(courierColumns() + QStringLiteral(" WHERE co.id = ?"), {id});
    if (!q.next())
        throw Error(T("couriers.unknown"), QStringLiteral("courier"));
    Courier c = courierFromRow(q);
    for (const CourierCash &cash : cashHeld()) {
        if (cash.courierId == id) {
            c.held = cash.held;
            c.heldSince = cash.since;
        }
    }
    return c;
}

qint64 DeliveryService::saveCourier(Courier c)
{
    m_accounts.requireAdmin();
    c.name = c.name.simplified();
    if (c.name.isEmpty())
        throw Error(T("couriers.nameMissing"), QStringLiteral("name"));
    const qint64 other = m_db.scalarInt(QStringLiteral("SELECT id FROM couriers WHERE name = ?"), {c.name});
    if (other != 0 && other != c.id)
        throw Error(T("couriers.nameTaken").arg(c.name), QStringLiteral("name"));
    if (c.defaultFee < 0)
        throw Error(T("couriers.feeInvalid"), QStringLiteral("defaultFee"));
    Transaction tx(m_db);
    if (c.id == 0) {
        c.id = m_db.insert(QStringLiteral("INSERT INTO couriers (name, company, phone, default_fee, created_at, created_by) "
                                          "VALUES (?, ?, ?, ?, ?, ?)"),
                           {c.name, c.company.trimmed(), c.phone.trimmed(), c.defaultFee, toStoredTime(m_clock.nowUtc()),
                            m_accounts.currentUser().id});
        m_audit.record(QStringLiteral("courierAdded"), c.name);
    } else {
        courier(c.id);
        m_db.exec(QStringLiteral("UPDATE couriers SET name = ?, company = ?, phone = ?, default_fee = ? WHERE id = ?"),
                  {c.name, c.company.trimmed(), c.phone.trimmed(), c.defaultFee, c.id});
        m_audit.record(QStringLiteral("courierChanged"), c.name);
    }
    tx.commit();
    return c.id;
}

void DeliveryService::setCourierActive(qint64 id, bool active)
{
    m_accounts.requireAdmin();
    const Courier c = courier(id);
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE couriers SET active = ? WHERE id = ?"), {active ? 1 : 0, id});
    m_audit.record(active ? QStringLiteral("courierActivated") : QStringLiteral("courierDeactivated"), c.name);
    tx.commit();
}

// --- Deliveries ---

QList<Delivery> DeliveryService::deliveries(const DeliveryFilter &filter) const
{
    QString sql = deliveryColumns() + QStringLiteral(" WHERE 1 = 1");
    QVariantList binds;
    if (filter.status == DeliveryFilter::Open) {
        sql += QStringLiteral(" AND d.status IN ('waiting', 'out')");
    } else if (filter.status >= 0) {
        sql += QStringLiteral(" AND d.status = ?");
        binds << deliveryStatusCode(DeliveryStatus(filter.status));
    }
    if (filter.courierId != 0) {
        sql += QStringLiteral(" AND d.courier_id = ?");
        binds << filter.courierId;
    }
    if (filter.from.isValid()) {
        sql += QStringLiteral(" AND s.sale_date >= ?");
        binds << toStoredDate(filter.from);
    }
    if (filter.to.isValid()) {
        sql += QStringLiteral(" AND s.sale_date <= ?");
        binds << toStoredDate(filter.to);
    }
    // An open delivery's cash is what is still to collect, worked out after the query: its sale's total stands in.
    static const OrderColumns columns = {
        {QStringLiteral("sale"), QStringLiteral("s.number")},
        {QStringLiteral("date"), QStringLiteral("s.sale_date")},
        {QStringLiteral("customer"), QStringLiteral("c.name")},
        {QStringLiteral("address"), QStringLiteral("d.address")},
        {QStringLiteral("courier"), QStringLiteral("co.name")},
        {QStringLiteral("status"), QStringLiteral("d.status")},
        {QStringLiteral("cash"),
         QStringLiteral("nullif(CASE WHEN d.status IN ('waiting', 'out') AND d.on_account = 0 THEN s.total WHEN "
                        "d.status IN ('waiting', 'out') THEN 0 ELSE d.collected END, 0)")}};
    sql += orderBy(filter.order, columns, QStringLiteral("s.sale_date DESC, d.id DESC")) + QStringLiteral(" LIMIT 1000");
    QList<Delivery> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        list.append(deliveryFromRow(q));
    for (Delivery &d : list) {
        if (d.open() && !d.onAccount)
            d.toCollect = qMax<qint64>(m_receivables.outstanding(d.saleId), 0);
    }
    return list;
}

Delivery DeliveryService::delivery(qint64 id) const
{
    QSqlQuery q = m_db.exec(deliveryColumns() + QStringLiteral(" WHERE d.id = ?"), {id});
    if (!q.next())
        throw Error(T("deliveries.unknown"));
    Delivery d = deliveryFromRow(q);
    if (d.open() && !d.onAccount)
        d.toCollect = qMax<qint64>(m_receivables.outstanding(d.saleId), 0);
    return d;
}

qint64 DeliveryService::deliveryForSale(qint64 saleId) const
{
    return m_db.scalarInt(QStringLiteral("SELECT coalesce(max(id), 0) FROM deliveries WHERE sale_id = ?"), {saleId});
}

void DeliveryService::setStatus(qint64 id, DeliveryStatus status)
{
    m_db.exec(QStringLiteral("UPDATE deliveries SET status = ?, changed_at = ?, changed_by = ? WHERE id = ?"),
              {deliveryStatusCode(status), toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, id});
}

void DeliveryService::change(qint64 id, const DeliveryChange &change)
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    const Delivery d = delivery(id);
    if (!d.open())
        throw Error(T("deliveries.finished").arg(d.saleNumber, deliveryStatusName(d.status)));
    const QString address = change.address.trimmed();
    if (address.isEmpty())
        throw Error(T("sales.deliveryAddressMissing"), QStringLiteral("deliveryAddress"));
    if (change.courierFee < 0)
        throw Error(T("sales.deliveryFeeInvalid"), QStringLiteral("courierFee"));
    if (change.courierId == 0 && d.status == DeliveryStatus::Out)
        throw Error(T("deliveries.courierMissing"), QStringLiteral("courier"));
    if (change.courierId != 0 && change.courierId != d.courierId && !courier(change.courierId).active)
        throw Error(T("sales.courierInactive"), QStringLiteral("courier"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE deliveries SET courier_id = ?, address = ?, phone = ?, courier_fee = ?, note = ?, "
                             "changed_at = ?, changed_by = ? WHERE id = ?"),
              {change.courierId == 0 ? QVariant() : QVariant(change.courierId), address, change.phone.trimmed(),
               change.courierFee, change.note.trimmed(), toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, id});
    // A courier fee changed here is typed in the home currency (D18).
    if (change.courierFee != d.courierFee)
        m_db.exec(QStringLiteral("UPDATE deliveries SET courier_fee_currency = NULL, courier_fee_amount = NULL WHERE id = ?"),
                  {id});
    m_audit.record(QStringLiteral("deliveryChanged"), d.saleNumber);
    tx.commit();
}

void DeliveryService::sendOut(qint64 id, qint64 courierId)
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    const Delivery d = delivery(id);
    if (d.status != DeliveryStatus::Waiting)
        throw Error(T("deliveries.notWaiting").arg(d.saleNumber, deliveryStatusName(d.status)));
    const qint64 chosen = courierId != 0 ? courierId : d.courierId;
    if (chosen == 0)
        throw Error(T("deliveries.courierMissing"), QStringLiteral("courier"));
    const Courier c = courier(chosen);
    if (!c.active)
        throw Error(T("sales.courierInactive"), QStringLiteral("courier"));
    Transaction tx(m_db);
    // A courier chosen now brings their usual fee, unless one was agreed for this delivery.
    qint64 fee = d.courierFee;
    if (chosen != d.courierId && d.courierFee == 0)
        fee = c.defaultFee;
    m_db.exec(QStringLiteral("UPDATE deliveries SET status = 'out', courier_id = ?, courier_fee = ?, out_date = ?, "
                             "changed_at = ?, changed_by = ? WHERE id = ?"),
              {chosen, fee, toStoredDate(m_clock.today()), toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, id});
    if (fee != d.courierFee)
        m_db.exec(QStringLiteral("UPDATE deliveries SET courier_fee_currency = NULL, courier_fee_amount = NULL WHERE id = ?"),
                  {id});
    m_audit.record(QStringLiteral("deliverySentOut"), T("auditDetails.delivery").arg(d.saleNumber, c.name));
    tx.commit();
}

void DeliveryService::backToWaiting(qint64 id)
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    const Delivery d = delivery(id);
    if (d.status != DeliveryStatus::Out)
        throw Error(T("deliveries.notOut").arg(d.saleNumber, deliveryStatusName(d.status)));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE deliveries SET status = 'waiting', out_date = NULL, changed_at = ?, changed_by = ? "
                             "WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, id});
    m_audit.record(QStringLiteral("deliveryBackToWaiting"), T("auditDetails.delivery").arg(d.saleNumber, d.courierName));
    tx.commit();
}

void DeliveryService::markDelivered(qint64 id)
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    const Delivery d = delivery(id);
    if (d.status != DeliveryStatus::Out)
        throw Error(T("deliveries.notOut").arg(d.saleNumber, deliveryStatusName(d.status)));
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    // FR-D4: what the sale still owes is paid to the courier, who holds it until the handover. On account (FR-D6) the
    // customer still owes it, as for any sale on credit.
    const qint64 collected = d.onAccount ? 0 : qMax<qint64>(m_receivables.outstanding(d.saleId), 0);
    m_receivables.allocate(QStringLiteral("delivery"), id, d.saleId, collected, today);
    m_db.exec(QStringLiteral("UPDATE deliveries SET status = 'delivered', finished_date = ?, collected = ?, changed_at = ?, "
                             "changed_by = ? WHERE id = ?"),
              {toStoredDate(today), collected, toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, id});
    m_audit.record(QStringLiteral("deliveryDelivered"), T("auditDetails.delivery").arg(d.saleNumber, d.courierName));
    tx.commit();
}

qint64 DeliveryService::fail(qint64 id, const DeliveryEndInput &input)
{
    return end(id, input, DeliveryStatus::Out, DeliveryStatus::Failed);
}

qint64 DeliveryService::cancel(qint64 id, const DeliveryEndInput &input)
{
    return end(id, input, DeliveryStatus::Waiting, DeliveryStatus::Cancelled);
}

qint64 DeliveryService::end(qint64 id, const DeliveryEndInput &input, DeliveryStatus from, DeliveryStatus to)
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    const Delivery d = delivery(id);
    if (d.status != from)
        throw Error((from == DeliveryStatus::Out ? T("deliveries.notOut") : T("deliveries.notWaiting"))
                        .arg(d.saleNumber, deliveryStatusName(d.status)));
    const QString reason = input.reason.trimmed();
    if (reason.isEmpty())
        throw Error(T("deliveries.reasonMissing"), QStringLiteral("reason"));
    // Everything comes back, damaged goods as damaged, and the delivery fee with them (FR-D3).
    const Sale sale = m_sales.saleForReturn(d.saleId);
    ReturnInput r;
    r.saleId = sale.id;
    r.customerId = sale.customerId;
    r.deliveryId = id;
    r.note = reason;
    r.keepAsCredit = input.keepAsCredit;
    r.refundMethodId = input.refundMethodId;
    r.refundCurrency = input.refundCurrency;
    for (const SaleLine &l : sale.lines) {
        ReturnLineInput line;
        line.saleLineId = l.id;
        line.quantity = l.quantity - l.returnedQuantity;
        line.damaged = l.damaged();
        if (line.quantity > 0)
            r.lines.append(line);
    }
    Transaction tx(m_db);
    const qint64 returnId = m_returns.post(r);
    m_db.exec(QStringLiteral("UPDATE deliveries SET status = ?, finished_date = ?, return_id = ?, reason = ?, changed_at = ?, "
                             "changed_by = ? WHERE id = ?"),
              {deliveryStatusCode(to), toStoredDate(m_clock.today()), returnId, reason, toStoredTime(m_clock.nowUtc()),
               m_accounts.currentUser().id, id});
    m_audit.record(to == DeliveryStatus::Failed ? QStringLiteral("deliveryFailed") : QStringLiteral("deliveryCancelled"),
                   T("auditDetails.deliveryEnded").arg(d.saleNumber, reason));
    tx.commit();
    return returnId;
}

// --- Cash on delivery ---

QList<CourierCash> DeliveryService::cashHeld() const
{
    QList<CourierCash> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT co.id, co.name, sum(d.collected - %1), min(d.finished_date), count(*) "
                                           "FROM deliveries d JOIN couriers co ON co.id = d.courier_id WHERE "
                                           "d.status = 'delivered' AND d.collected > %1 GROUP BY co.id, co.name "
                                           "ORDER BY min(d.finished_date), co.name COLLATE NOCASE")
                                .arg(QLatin1String(kHandedSql)));
    while (q.next()) {
        CourierCash c;
        c.courierId = q.value(0).toLongLong();
        c.courierName = q.value(1).toString();
        c.held = q.value(2).toLongLong();
        c.since = fromStoredDate(q.value(3).toString());
        c.deliveries = q.value(4).toInt();
        list.append(c);
    }
    return list;
}

QList<Delivery> DeliveryService::held(qint64 courierId) const
{
    QList<Delivery> list;
    QSqlQuery q = m_db.exec(deliveryColumns()
                                + QStringLiteral(" WHERE d.courier_id = ? AND d.status = 'delivered' AND d.collected > %1 "
                                                 "ORDER BY d.finished_date, d.id")
                                      .arg(QLatin1String(kHandedSql)),
                            {courierId});
    while (q.next())
        list.append(deliveryFromRow(q));
    return list;
}

qint64 DeliveryService::handOver(const HandoverInput &input)
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    const Courier c = courier(input.courierId);
    const Currency home = m_currencies.home();
    const QList<Delivery> holding = held(c.id);
    QList<Delivery> chosen;
    if (input.deliveryIds.isEmpty()) {
        chosen = holding;
    } else {
        QSet<qint64> wanted;
        for (qint64 id : input.deliveryIds)
            wanted.insert(id);
        for (const Delivery &d : holding) {
            if (wanted.remove(d.id))
                chosen.append(d);
        }
        if (!wanted.isEmpty())
            throw Error(T("deliveries.notHeld").arg(c.name), QStringLiteral("deliveries"));
    }
    if (chosen.isEmpty())
        throw Error(T("deliveries.nothingHeld").arg(c.name), QStringLiteral("deliveries"));
    qint64 collected = 0;
    for (const Delivery &d : chosen)
        collected += d.held();
    // By default the courier keeps what the shop owes them, as far as the cash goes (FR-D5).
    const qint64 feeTaken = input.feeTaken < 0 ? qBound<qint64>(0, feesOwed(c.id), collected) : input.feeTaken;
    if (feeTaken > collected)
        throw Error(T("deliveries.feeTooBig").arg(formatMoney(collected, home)), QStringLiteral("feeTaken"));
    const qint64 handedIn = collected - feeTaken;
    const QDate today = m_clock.today();
    // Into the cash drawer of any currency (FR-C10); what it settles stays in the home currency.
    const qint64 account = input.accountId != 0 ? input.accountId : m_money.cashDrawer(home.code);
    const MoneyAccount drawer = m_money.account(account);
    if (drawer.kind != AccountKind::Cash || !drawer.active)
        throw Error(T("deliveries.intoCashDrawer"), QStringLiteral("account"));
    const bool homeDrawer = drawer.currency == home.code;
    qint64 rate = kRateOne;
    const qint64 accountAmount = !homeDrawer && handedIn > 0
                                     ? m_money.inAccount(account, handedIn, today, input.accountAmount, &rate)
                                     : handedIn;
    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("HO"), today.year());
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO handovers (number, courier_id, handover_date, collected, fee_taken, account_id, "
                       "account_amount, rate, note, created_at, created_by) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, c.id, toStoredDate(today), collected, feeTaken, account,
         accountAmount > 0 ? QVariant(accountAmount) : QVariant(), rate, input.note.trimmed(),
         toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
    for (const Delivery &d : chosen)
        m_db.exec(QStringLiteral("INSERT INTO handover_deliveries (handover_id, delivery_id, amount) VALUES (?, ?, ?)"),
                  {id, d.id, d.held()});
    NewAccountEntry e;
    e.accountId = account;
    e.date = today;
    e.kind = QStringLiteral("handover");
    e.documentType = QStringLiteral("handover");
    e.documentId = id;
    e.note = c.name;
    qint64 entry = 0;
    qint64 feeEntry = 0;
    if (homeDrawer) {
        // The cash goes into the drawer, and the courier's fee comes out of it when they keep it.
        e.amount = collected;
        entry = m_money.addEntry(e);
        if (feeTaken > 0) {
            e.amount = -feeTaken;
            e.kind = QStringLiteral("courierFee");
            feeEntry = m_money.addEntry(e);
        }
    } else if (accountAmount > 0) {
        // What the courier handed over, in the drawer's currency, net of the fee they kept.
        e.amount = accountAmount;
        entry = m_money.addEntry(e);
    }
    m_db.exec(QStringLiteral("UPDATE handovers SET entry_id = ?, fee_entry_id = ? WHERE id = ?"),
              {entry == 0 ? QVariant() : QVariant(entry), feeEntry == 0 ? QVariant() : QVariant(feeEntry), id});
    m_audit.record(QStringLiteral("handoverSaved"),
                   T("auditDetails.handover")
                       .arg(number, c.name,
                            formatMoney(accountAmount, m_currencies.currency(drawer.currency))));
    tx.commit();
    return id;
}

qint64 DeliveryService::feesOwed(qint64 courierId) const
{
    return m_db.scalarInt(QStringLiteral("SELECT %1 FROM couriers co WHERE co.id = ?").arg(QLatin1String(kFeesOwedSql)),
                          {courierId});
}

qint64 DeliveryService::courierPaymentAccountAmount(const CourierPaymentInput &input, qint64 *rate) const
{
    if (input.amount <= 0)
        throw Error(T("couriers.paymentAmountMissing"), QStringLiteral("amount"));
    if (input.accountId == 0)
        throw Error(T("couriers.paymentAccountMissing"), QStringLiteral("account"));
    const QDate date = input.date.isValid() ? input.date : m_clock.today();
    qint64 r = 0;
    const qint64 amount = m_money.inAccount(input.accountId, input.amount, date, input.accountAmount, &r);
    if (rate)
        *rate = r;
    return amount;
}

qint64 DeliveryService::payCourier(const CourierPaymentInput &input)
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    const Courier c = courier(input.courierId);
    const Currency home = m_currencies.home();
    const QDate today = m_clock.today();
    const bool admin = m_accounts.isAdmin();
    const QDate date = input.date.isValid() && admin ? input.date : today;
    if (date > today)
        throw Error(T("dates.notFuture"), QStringLiteral("date"));
    if (input.amount <= 0)
        throw Error(T("couriers.paymentAmountMissing"), QStringLiteral("amount"));
    const qint64 owed = feesOwed(c.id);
    if (input.amount > owed)
        throw Error(T("couriers.paysMoreThanOwed").arg(formatMoney(qMax<qint64>(owed, 0), home)), QStringLiteral("amount"));
    if (input.accountId == 0)
        throw Error(T("couriers.paymentAccountMissing"), QStringLiteral("account"));
    const MoneyAccount account = m_money.account(input.accountId);
    if (!account.active)
        throw Error(T("moneyAccounts.inactive").arg(account.name), QStringLiteral("account"));
    // D16: a clerk pays from a cash drawer.
    if (!admin && account.kind != AccountKind::Cash)
        throw Error(T("couriers.clerkPaysCash"), QStringLiteral("account"));
    CourierPaymentInput in = input;
    in.date = date;
    qint64 rate = 0;
    const qint64 accountAmount = courierPaymentAccountAmount(in, &rate);
    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("KP"), date.year());
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO courier_payments (number, courier_id, payment_date, amount, account_id, "
                       "account_amount, rate, reference, note, created_at, created_by) "
                       "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, c.id, toStoredDate(date), input.amount, account.id, accountAmount, rate, input.reference.trimmed(),
         input.note.trimmed(), toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
    NewAccountEntry e;
    e.accountId = account.id;
    e.date = date;
    e.amount = -accountAmount;
    e.kind = QStringLiteral("courierPayment");
    e.documentType = QStringLiteral("courierPayment");
    e.documentId = id;
    e.note = c.name;
    const qint64 entry = m_money.addEntry(e);
    m_db.exec(QStringLiteral("UPDATE courier_payments SET entry_id = ? WHERE id = ?"), {entry, id});
    m_audit.record(QStringLiteral("courierPaid"),
                   T("auditDetails.courierPayment")
                       .arg(number, c.name, formatMoney(accountAmount, m_currencies.currency(account.currency))));
    tx.commit();
    return id;
}

void DeliveryService::reverseCourierPayment(qint64 id, const QString &reason)
{
    m_accounts.requireAdmin();
    const CourierPayment p = courierPayment(id);
    if (p.reversed)
        throw Error(T("couriers.paymentReversed").arg(p.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("deliveries.reasonMissing"), QStringLiteral("reason"));
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    const qint64 entry = m_db.scalarInt(QStringLiteral("SELECT coalesce(entry_id, 0) FROM courier_payments WHERE id = ?"),
                                        {id});
    if (entry != 0)
        m_money.reverseEntry(entry, today, T("couriers.paymentReversedNote").arg(p.number));
    m_db.exec(QStringLiteral("UPDATE courier_payments SET status = 'reversed', reversed_at = ?, reversed_by = ?, "
                             "reverse_reason = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, reason.trimmed(), id});
    m_audit.record(QStringLiteral("courierPaymentReversed"), QStringLiteral("%1: %2").arg(p.number, reason.trimmed()));
    tx.commit();
}

QList<CourierPayment> DeliveryService::courierPayments(qint64 courierId, const QDate &from, const QDate &to,
                                                       const ListOrder &order) const
{
    QString sql = QString::fromLatin1(kCourierPaymentColumns) + QStringLiteral(" WHERE 1 = 1");
    QVariantList binds;
    if (courierId != 0) {
        sql += QStringLiteral(" AND p.courier_id = ?");
        binds << courierId;
    }
    if (from.isValid()) {
        sql += QStringLiteral(" AND p.payment_date >= ?");
        binds << toStoredDate(from);
    }
    if (to.isValid()) {
        sql += QStringLiteral(" AND p.payment_date <= ?");
        binds << toStoredDate(to);
    }
    // What left the account sorts by currency, then size.
    static const OrderColumns columns = {
        {QStringLiteral("number"), QStringLiteral("p.number")},
        {QStringLiteral("date"), QStringLiteral("p.payment_date")},
        {QStringLiteral("courier"), QStringLiteral("co.name")},
        {QStringLiteral("amount"), QStringLiteral("p.amount")},
        {QStringLiteral("account"), QStringLiteral("a.name")},
        {QStringLiteral("paid"), QStringLiteral("a.currency_code || ' ' || printf('%020d', p.account_amount)")}};
    sql += orderBy(order, columns, QStringLiteral("p.payment_date DESC, p.id DESC")) + QStringLiteral(" LIMIT 1000");
    QList<CourierPayment> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        list.append(courierPaymentFromRow(q));
    return list;
}

CourierPayment DeliveryService::courierPayment(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kCourierPaymentColumns) + QStringLiteral(" WHERE p.id = ?"), {id});
    if (!q.next())
        throw Error(T("couriers.paymentUnknown"));
    return courierPaymentFromRow(q);
}

void DeliveryService::reverseHandover(qint64 id, const QString &reason)
{
    m_accounts.requireAdmin();
    const Handover h = handover(id);
    if (h.reversed)
        throw Error(T("deliveries.handoverReversed").arg(h.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("deliveries.reasonMissing"), QStringLiteral("reason"));
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT coalesce(entry_id, 0), coalesce(fee_entry_id, 0) FROM handovers WHERE id = ?"),
                            {id});
    q.next();
    const qint64 entry = q.value(0).toLongLong();
    const qint64 feeEntry = q.value(1).toLongLong();
    const QString note = T("deliveries.handoverReversedNote").arg(h.number);
    if (entry != 0)
        m_money.reverseEntry(entry, today, note);
    if (feeEntry != 0)
        m_money.reverseEntry(feeEntry, today, note);
    m_db.exec(QStringLiteral("UPDATE handovers SET status = 'reversed', reversed_at = ?, reversed_by = ?, reverse_reason = ? "
                             "WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, reason.trimmed(), id});
    m_audit.record(QStringLiteral("handoverReversed"), QStringLiteral("%1: %2").arg(h.number, reason.trimmed()));
    tx.commit();
}

QList<Handover> DeliveryService::handovers(qint64 courierId, const QDate &from, const QDate &to,
                                           const ListOrder &order) const
{
    QString sql = QString::fromLatin1(kHandoverColumns) + QStringLiteral(" WHERE 1 = 1");
    QVariantList binds;
    if (courierId != 0) {
        sql += QStringLiteral(" AND h.courier_id = ?");
        binds << courierId;
    }
    if (from.isValid()) {
        sql += QStringLiteral(" AND h.handover_date >= ?");
        binds << toStoredDate(from);
    }
    if (to.isValid()) {
        sql += QStringLiteral(" AND h.handover_date <= ?");
        binds << toStoredDate(to);
    }
    static const OrderColumns columns = {
        {QStringLiteral("number"), QStringLiteral("h.number")},
        {QStringLiteral("date"), QStringLiteral("h.handover_date")},
        {QStringLiteral("courier"), QStringLiteral("co.name")},
        {QStringLiteral("collected"), QStringLiteral("h.collected")},
        {QStringLiteral("fee"), QStringLiteral("h.fee_taken")},
        {QStringLiteral("handedIn"), QStringLiteral("h.collected - h.fee_taken")},
        // What went into the drawer sorts by its currency, then size.
        {QStringLiteral("into"),
         QStringLiteral("a.currency_code || ' ' || printf('%020d', coalesce(h.account_amount, h.collected - h.fee_taken))")}};
    sql += orderBy(order, columns, QStringLiteral("h.handover_date DESC, h.id DESC")) + QStringLiteral(" LIMIT 1000");
    QList<Handover> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        list.append(handoverFromRow(q));
    return list;
}

Handover DeliveryService::handover(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kHandoverColumns) + QStringLiteral(" WHERE h.id = ?"), {id});
    if (!q.next())
        throw Error(T("deliveries.handoverUnknown"));
    Handover h = handoverFromRow(q);
    QSqlQuery l = m_db.exec(QStringLiteral("SELECT hd.delivery_id, d.sale_id, s.number, coalesce(c.name, ''), "
                                           "coalesce(c.phone, ''), hd.amount, d.courier_fee FROM handover_deliveries hd JOIN "
                                           "deliveries d ON d.id = hd.delivery_id JOIN sales s ON s.id = d.sale_id LEFT JOIN "
                                           "customers c ON c.id = s.customer_id WHERE hd.handover_id = ? ORDER BY s.id"),
                            {id});
    while (l.next()) {
        HandoverLine line;
        line.deliveryId = l.value(0).toLongLong();
        line.saleId = l.value(1).toLongLong();
        line.saleNumber = l.value(2).toString();
        line.customerName = l.value(3).toString().isEmpty() ? l.value(4).toString() : l.value(3).toString();
        line.amount = l.value(5).toLongLong();
        line.courierFee = l.value(6).toLongLong();
        h.lines.append(line);
    }
    return h;
}

} // namespace sm

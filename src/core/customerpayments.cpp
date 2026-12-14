#include "customerpayments.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "currencies.h"
#include "customers.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "money.h"
#include "moneyaccounts.h"
#include "texts.h"

#include <QSqlQuery>
#include <algorithm>

namespace sm {

namespace {

QDate localDate(const QVariant &storedTime)
{
    return fromStoredTime(storedTime.toString()).toLocalTime().date();
}

const char *const kPaymentColumns =
    "p.id, p.number, p.customer_id, c.name, c.phone, p.payment_date, p.method_id, m.name, p.account_id, a.name, "
    "p.currency_code, p.amount, p.rate, p.home_amount, p.fee, "
    "CASE WHEN p.status = 'posted' THEN p.home_amount - coalesce((SELECT sum(x.amount) FROM customer_allocations x "
    "WHERE x.source_type = 'payment' AND x.source_id = p.id), 0) ELSE 0 END, "
    "p.reference, p.note, p.status = 'voided', p.void_reason, coalesce(u.username, ''), p.created_at "
    "FROM customer_payments p JOIN customers c ON c.id = p.customer_id JOIN payment_methods m ON m.id = p.method_id "
    "JOIN money_accounts a ON a.id = p.account_id LEFT JOIN users u ON u.id = p.created_by";

CustomerPayment readPayment(const QSqlQuery &q)
{
    CustomerPayment p;
    p.id = q.value(0).toLongLong();
    p.number = q.value(1).toString();
    p.customerId = q.value(2).toLongLong();
    p.customerName = q.value(3).toString().isEmpty() ? q.value(4).toString() : q.value(3).toString();
    p.date = fromStoredDate(q.value(5).toString());
    p.methodId = q.value(6).toLongLong();
    p.methodName = q.value(7).toString();
    p.accountId = q.value(8).toLongLong();
    p.accountName = q.value(9).toString();
    p.currency = q.value(10).toString();
    p.amount = q.value(11).toLongLong();
    p.rate = q.value(12).toLongLong();
    p.homeAmount = q.value(13).toLongLong();
    p.fee = q.value(14).toLongLong();
    p.unused = q.value(15).toLongLong();
    p.reference = q.value(16).toString();
    p.note = q.value(17).toString();
    p.voided = q.value(18).toInt() == 1;
    p.voidReason = q.value(19).toString();
    p.clerk = q.value(20).toString();
    p.createdAt = fromStoredTime(q.value(21).toString());
    return p;
}

const char *const kPaybackColumns =
    "b.id, b.number, b.customer_id, c.name, c.phone, b.payback_date, b.method_id, m.name, b.account_id, a.name, "
    "b.currency_code, b.amount, b.rate, b.home_amount, b.reference, b.note, b.status = 'voided', b.void_reason, "
    "coalesce(u.username, ''), b.created_at "
    "FROM customer_paybacks b JOIN customers c ON c.id = b.customer_id JOIN payment_methods m ON m.id = b.method_id "
    "JOIN money_accounts a ON a.id = b.account_id LEFT JOIN users u ON u.id = b.created_by";

CustomerPayback readPayback(const QSqlQuery &q)
{
    CustomerPayback b;
    b.id = q.value(0).toLongLong();
    b.number = q.value(1).toString();
    b.customerId = q.value(2).toLongLong();
    b.customerName = q.value(3).toString().isEmpty() ? q.value(4).toString() : q.value(3).toString();
    b.date = fromStoredDate(q.value(5).toString());
    b.methodId = q.value(6).toLongLong();
    b.methodName = q.value(7).toString();
    b.accountId = q.value(8).toLongLong();
    b.accountName = q.value(9).toString();
    b.currency = q.value(10).toString();
    b.amount = q.value(11).toLongLong();
    b.rate = q.value(12).toLongLong();
    b.homeAmount = q.value(13).toLongLong();
    b.reference = q.value(14).toString();
    b.note = q.value(15).toString();
    b.voided = q.value(16).toInt() == 1;
    b.voidReason = q.value(17).toString();
    b.clerk = q.value(18).toString();
    b.createdAt = fromStoredTime(q.value(19).toString());
    return b;
}

} // namespace

CustomerPaymentService::CustomerPaymentService(Database &db, AuditLog &audit, AccountService &accounts,
                                               CurrencyService &currencies, MoneyService &money,
                                               CustomerService &customers, ReceivablesService &receivables,
                                               const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_currencies(currencies)
    , m_money(money)
    , m_customers(customers)
    , m_receivables(receivables)
    , m_clock(clock)
{
}

CustomerPayment CustomerPaymentService::work(const CustomerPaymentInput &input) const
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    CustomerPayment p;
    if (input.customerId == 0)
        throw Error(T("customerPayments.customerMissing"), QStringLiteral("customer"));
    const Customer customer = m_customers.customer(input.customerId);
    if (customer.erased)
        throw Error(T("customers.erased"), QStringLiteral("customer"));
    p.customerId = customer.id;
    p.customerName = customer.displayName();
    const QDate today = m_clock.today();
    p.date = input.date.isValid() ? input.date : today;
    if (p.date > today)
        throw Error(T("dates.notFuture"), QStringLiteral("date"));
    if (p.date != today && !m_accounts.isAdmin())
        throw Error(T("customerPayments.todayOnly"), QStringLiteral("date"));

    if (input.methodId == 0)
        throw Error(T("customerPayments.methodMissing"), QStringLiteral("method"));
    const PaymentMethod method = m_money.method(input.methodId);
    if (!method.active)
        throw Error(T("customerPayments.methodInactive").arg(method.name), QStringLiteral("method"));
    p.methodId = method.id;
    p.methodName = method.name;
    p.fee = method.fee;
    const Currency home = m_currencies.home();
    p.currency = !input.currency.isEmpty() ? input.currency
                                           : (method.type == MethodType::Cash ? home.code : method.currency);
    p.accountId = m_money.accountFor(method.id, p.currency);
    p.accountName = m_money.account(p.accountId).name;
    if (input.amount <= 0)
        throw Error(T("customerPayments.amountMissing"), QStringLiteral("amount"));
    p.amount = input.amount;
    if (input.rate > 0 && p.currency != home.code) {
        if (!m_accounts.isAdmin())
            throw Error(T("customerPayments.rateAdminOnly"), QStringLiteral("rate"));
        p.rate = input.rate;
    } else {
        p.rate = m_currencies.rateFor(p.currency, p.date);
    }
    const Currency currency = m_currencies.currency(p.currency);
    p.homeAmount = toHome(p.amount, currency.decimals, p.rate, home.decimals);
    if (p.homeAmount <= 0)
        throw Error(T("customerPayments.tooSmall"), QStringLiteral("amount"));
    p.reference = input.reference.trimmed();
    p.note = input.note.trimmed();

    // The chosen sales first, then the oldest due (FR-K4).
    const QList<OpenSale> open = m_receivables.openSales(customer.id);
    QList<OpenSale> ordered;
    for (qint64 chosen : input.saleIds) {
        for (const OpenSale &o : open) {
            if (o.saleId == chosen)
                ordered.append(o);
        }
    }
    for (const OpenSale &o : open) {
        if (!input.saleIds.contains(o.saleId))
            ordered.append(o);
    }
    qint64 left = p.homeAmount;
    for (const OpenSale &o : ordered) {
        if (left == 0)
            break;
        PaymentAllocation a;
        a.saleId = o.saleId;
        a.saleNumber = o.number;
        a.amount = qMin(left, o.outstanding);
        p.allocations.append(a);
        left -= a.amount;
    }
    p.unused = left;
    p.balanceAfter = m_receivables.balance(customer.id).balance() - p.homeAmount;
    return p;
}

CustomerPayment CustomerPaymentService::preview(const CustomerPaymentInput &input) const
{
    return work(input);
}

qint64 CustomerPaymentService::pay(const CustomerPaymentInput &input)
{
    const CustomerPayment p = work(input);
    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("CP"), p.date.year());
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO customer_payments (number, customer_id, payment_date, method_id, account_id, "
                       "currency_code, amount, rate, home_amount, fee, reference, note, created_at, created_by) "
                       "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, p.customerId, toStoredDate(p.date), p.methodId, p.accountId, p.currency, p.amount, p.rate,
         p.homeAmount, p.fee, p.reference, p.note, toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
    NewAccountEntry e;
    e.accountId = p.accountId;
    e.date = p.date;
    e.amount = p.amount;
    e.kind = QStringLiteral("customerPayment");
    e.documentType = QStringLiteral("customerPayment");
    e.documentId = id;
    e.note = p.customerName;
    const qint64 entry = m_money.addEntry(e);
    m_db.exec(QStringLiteral("UPDATE customer_payments SET entry_id = ? WHERE id = ?"), {entry, id});
    for (const PaymentAllocation &a : p.allocations)
        m_receivables.allocate(QStringLiteral("payment"), id, a.saleId, a.amount, p.date);
    m_audit.record(QStringLiteral("customerPaid"),
                   T("auditDetails.customerPayment")
                       .arg(number, p.customerName, formatMoneyCode(p.amount, m_currencies.currency(p.currency)),
                            p.accountName));
    tx.commit();
    return id;
}

void CustomerPaymentService::voidPayment(qint64 id, const QString &reason)
{
    m_accounts.requireAdmin();
    const CustomerPayment p = payment(id);
    if (p.voided)
        throw Error(T("customerPayments.alreadyVoided").arg(p.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("customerPayments.voidReasonMissing"), QStringLiteral("reason"));
    const QString paidBack = m_receivables.paidBackBy(QStringLiteral("payment"), id);
    if (!paidBack.isEmpty())
        throw Error(T("customerPaybacks.voidFirst").arg(p.number, paidBack));
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    m_receivables.unallocateSource(QStringLiteral("payment"), id, today);
    const qint64 entry = m_db.scalarInt(QStringLiteral("SELECT entry_id FROM customer_payments WHERE id = ?"), {id});
    m_money.reverseEntry(entry, today, reason.trimmed());
    m_db.exec(QStringLiteral("UPDATE customer_payments SET status = 'voided', voided_at = ?, voided_by = ?, "
                             "void_reason = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, reason.trimmed(), id});
    // Other credit of the customer may now go to the sales this one no longer pays.
    m_receivables.applyCredit(p.customerId, today);
    m_audit.record(QStringLiteral("customerPaymentVoided"), QStringLiteral("%1: %2").arg(p.number, reason.trimmed()));
    tx.commit();
}

QList<CustomerPayment> CustomerPaymentService::payments(qint64 customerId, const QDate &from, const QDate &to,
                                                        const ListOrder &order) const
{
    QString sql = QStringLiteral("SELECT %1 WHERE 1 = 1").arg(QLatin1String(kPaymentColumns));
    QVariantList binds;
    if (customerId != 0) {
        sql += QStringLiteral(" AND p.customer_id = ?");
        binds << customerId;
    }
    if (from.isValid()) {
        sql += QStringLiteral(" AND p.payment_date >= ?");
        binds << toStoredDate(from);
    }
    if (to.isValid()) {
        sql += QStringLiteral(" AND p.payment_date <= ?");
        binds << toStoredDate(to);
    }
    static const OrderColumns columns = {
        {QStringLiteral("number"), QStringLiteral("p.number")},
        {QStringLiteral("date"), QStringLiteral("p.payment_date")},
        {QStringLiteral("method"), QStringLiteral("m.name")},
        {QStringLiteral("amount"), QStringLiteral("p.home_amount")},
        {QStringLiteral("unused"),
         QStringLiteral("CASE WHEN p.status = 'posted' THEN nullif(p.home_amount - coalesce((SELECT sum(x.amount) "
                        "FROM customer_allocations x WHERE x.source_type = 'payment' AND x.source_id = p.id), 0), 0) END")}};
    sql += orderBy(order, columns, QStringLiteral("p.payment_date DESC, p.id DESC")) + QStringLiteral(" LIMIT 2000");
    QList<CustomerPayment> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        list.append(readPayment(q));
    return list;
}

CustomerPayment CustomerPaymentService::payment(qint64 id) const
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT %1 WHERE p.id = ?").arg(QLatin1String(kPaymentColumns)), {id});
    if (!q.next())
        throw Error(T("customerPayments.notFound"));
    CustomerPayment p = readPayment(q);
    q = m_db.exec(QStringLiteral("SELECT a.sale_id, s.number, sum(a.amount) FROM customer_allocations a JOIN sales s ON "
                                 "s.id = a.sale_id WHERE a.source_type = 'payment' AND a.source_id = ? GROUP BY a.sale_id "
                                 "HAVING sum(a.amount) <> 0 ORDER BY min(a.id)"),
                  {id});
    while (q.next()) {
        PaymentAllocation a;
        a.saleId = q.value(0).toLongLong();
        a.saleNumber = q.value(1).toString();
        a.amount = q.value(2).toLongLong();
        p.allocations.append(a);
    }
    return p;
}

CustomerPayback CustomerPaymentService::workPayback(const PaybackInput &input) const
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    CustomerPayback b;
    if (input.customerId == 0)
        throw Error(T("customerPayments.customerMissing"), QStringLiteral("customer"));
    const Customer customer = m_customers.customer(input.customerId);
    b.customerId = customer.id;
    b.customerName = customer.displayName();
    const bool admin = m_accounts.isAdmin();
    const QDate today = m_clock.today();
    b.date = input.date.isValid() ? input.date : today;
    if (b.date > today)
        throw Error(T("dates.notFuture"), QStringLiteral("date"));
    if (b.date != today && !admin)
        throw Error(T("customerPayments.todayOnly"), QStringLiteral("date"));

    if (input.methodId == 0)
        throw Error(T("customerPayments.methodMissing"), QStringLiteral("method"));
    const PaymentMethod method = m_money.method(input.methodId);
    if (!method.active)
        throw Error(T("customerPayments.methodInactive").arg(method.name), QStringLiteral("method"));
    // D16: a clerk pays back from a cash drawer.
    if (!admin && method.type != MethodType::Cash)
        throw Error(T("customerPaybacks.clerkPaysCash"), QStringLiteral("method"));
    b.methodId = method.id;
    b.methodName = method.name;
    const Currency home = m_currencies.home();
    b.currency = !input.currency.isEmpty() ? input.currency
                                           : (method.type == MethodType::Cash ? home.code : method.currency);
    b.accountId = m_money.accountFor(method.id, b.currency);
    b.accountName = m_money.account(b.accountId).name;
    if (input.amount <= 0)
        throw Error(T("customerPayments.amountMissing"), QStringLiteral("amount"));
    b.amount = input.amount;
    if (input.rate > 0 && b.currency != home.code) {
        if (!admin)
            throw Error(T("customerPayments.rateAdminOnly"), QStringLiteral("rate"));
        b.rate = input.rate;
    } else {
        b.rate = m_currencies.rateFor(b.currency, b.date);
    }
    const Currency currency = m_currencies.currency(b.currency);
    b.homeAmount = toHome(b.amount, currency.decimals, b.rate, home.decimals);
    if (b.homeAmount <= 0)
        throw Error(T("customerPayments.tooSmall"), QStringLiteral("amount"));
    // Never more than the credit. Paying it all in another currency may come to a little more once converted: the
    // smallest amount that covers the credit pays back exactly the credit.
    const qint64 credit = m_receivables.balance(customer.id).credit;
    if (b.homeAmount > credit) {
        if (credit > 0 && toHome(b.amount - 1, currency.decimals, b.rate, home.decimals) < credit)
            b.homeAmount = credit;
        else
            throw Error(T("customerPaybacks.moreThanCredit2").arg(formatMoney(credit, home)), QStringLiteral("amount"));
    }
    b.reference = input.reference.trimmed();
    b.note = input.note.trimmed();
    b.creditAfter = credit - b.homeAmount;
    return b;
}

CustomerPayback CustomerPaymentService::previewPayback(const PaybackInput &input) const
{
    return workPayback(input);
}

qint64 CustomerPaymentService::payBack(const PaybackInput &input)
{
    const CustomerPayback b = workPayback(input);
    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("CP"), b.date.year());
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO customer_paybacks (number, customer_id, payback_date, method_id, account_id, "
                       "currency_code, amount, rate, home_amount, reference, note, created_at, created_by) "
                       "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, b.customerId, toStoredDate(b.date), b.methodId, b.accountId, b.currency, b.amount, b.rate,
         b.homeAmount, b.reference, b.note, toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
    NewAccountEntry e;
    e.accountId = b.accountId;
    e.date = b.date;
    e.amount = -b.amount;
    e.kind = QStringLiteral("customerPayback");
    e.documentType = QStringLiteral("customerPayback");
    e.documentId = id;
    e.note = b.customerName;
    const qint64 entry = m_money.addEntry(e);
    m_db.exec(QStringLiteral("UPDATE customer_paybacks SET entry_id = ? WHERE id = ?"), {entry, id});
    m_receivables.payBackCredit(b.customerId, id, b.homeAmount, b.date);
    m_audit.record(QStringLiteral("creditPaidBack"),
                   T("auditDetails.customerPayback")
                       .arg(number, b.customerName, formatMoneyCode(b.amount, m_currencies.currency(b.currency)),
                            b.accountName));
    tx.commit();
    return id;
}

void CustomerPaymentService::voidPayback(qint64 id, const QString &reason)
{
    m_accounts.requireAdmin();
    const CustomerPayback b = payback(id);
    if (b.voided)
        throw Error(T("customerPayments.alreadyVoided").arg(b.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("customerPayments.voidReasonMissing"), QStringLiteral("reason"));
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    m_receivables.undoPayback(id, today);
    const qint64 entry = m_db.scalarInt(QStringLiteral("SELECT entry_id FROM customer_paybacks WHERE id = ?"), {id});
    m_money.reverseEntry(entry, today, reason.trimmed());
    m_db.exec(QStringLiteral("UPDATE customer_paybacks SET status = 'voided', voided_at = ?, voided_by = ?, "
                             "void_reason = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, reason.trimmed(), id});
    // The credit is back: it goes to anything the customer owes now.
    m_receivables.applyCredit(b.customerId, today);
    m_audit.record(QStringLiteral("creditPaybackVoided"), QStringLiteral("%1: %2").arg(b.number, reason.trimmed()));
    tx.commit();
}

QList<CustomerPayback> CustomerPaymentService::paybacks(qint64 customerId, const QDate &from, const QDate &to) const
{
    QString sql = QStringLiteral("SELECT %1 WHERE 1 = 1").arg(QLatin1String(kPaybackColumns));
    QVariantList binds;
    if (customerId != 0) {
        sql += QStringLiteral(" AND b.customer_id = ?");
        binds << customerId;
    }
    if (from.isValid()) {
        sql += QStringLiteral(" AND b.payback_date >= ?");
        binds << toStoredDate(from);
    }
    if (to.isValid()) {
        sql += QStringLiteral(" AND b.payback_date <= ?");
        binds << toStoredDate(to);
    }
    sql += QStringLiteral(" ORDER BY b.payback_date DESC, b.id DESC LIMIT 2000");
    QList<CustomerPayback> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        list.append(readPayback(q));
    return list;
}

CustomerPayback CustomerPaymentService::payback(qint64 id) const
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT %1 WHERE b.id = ?").arg(QLatin1String(kPaybackColumns)), {id});
    if (!q.next())
        throw Error(T("customerPaybacks.notFound"));
    return readPayback(q);
}

CustomerStatement CustomerPaymentService::statement(qint64 customerId, const QDate &from, const QDate &to) const
{
    m_accounts.requireAdmin();
    struct Event
    {
        QDate date;
        int order;
        QString document;
        QString description;
        qint64 amount;
    };
    QList<Event> events;
    int order = 0;
    const Currency home = m_currencies.home();
    // A sale adds what was left on account: its total less what was paid at the counter and the rounding.
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT number, sale_date, total, paid, rounding, status, voided_at, void_reason "
                                           "FROM sales WHERE customer_id = ? ORDER BY id"),
                            {customerId});
    while (q.next()) {
        const QString number = q.value(0).toString();
        const qint64 total = q.value(2).toLongLong();
        const qint64 paid = q.value(3).toLongLong();
        const qint64 onAccount = total - paid - q.value(4).toLongLong();
        const QString description = paid > 0 ? T("customerStatement.salePaid").arg(formatMoney(total, home), formatMoney(paid, home))
                                              : T("customerStatement.sale").arg(formatMoney(total, home));
        events.append({fromStoredDate(q.value(1).toString()), order++, number, description, onAccount});
        if (q.value(5).toString() == QLatin1String("voided"))
            events.append({localDate(q.value(6)), order++, number,
                           T("customerStatement.voided").arg(q.value(7).toString()), -onAccount});
    }
    // A return takes its value off; a refund paid out puts it back.
    q = m_db.exec(QStringLiteral("SELECT r.number, r.return_date, r.value, coalesce((SELECT sum(f.home_amount) FROM "
                                 "customer_refunds f WHERE f.return_id = r.id), 0), r.status, r.voided_at, r.void_reason "
                                 "FROM customer_returns r WHERE r.customer_id = ? ORDER BY r.id"),
                  {customerId});
    while (q.next()) {
        const QString number = q.value(0).toString();
        const QDate date = fromStoredDate(q.value(1).toString());
        const qint64 value = q.value(2).toLongLong();
        const qint64 refunded = q.value(3).toLongLong();
        events.append({date, order++, number, T("customerStatement.return"), -value});
        if (refunded > 0)
            events.append({date, order++, number, T("customerStatement.refund"), refunded});
        if (q.value(4).toString() == QLatin1String("voided")) {
            const QDate when = localDate(q.value(5));
            events.append({when, order++, number, T("customerStatement.voided").arg(q.value(6).toString()), value});
            if (refunded > 0)
                events.append({when, order++, number, T("customerStatement.refundVoided"), -refunded});
        }
    }
    q = m_db.exec(QStringLiteral("SELECT p.number, p.payment_date, p.home_amount, p.status, p.voided_at, p.void_reason, "
                                 "m.name, p.currency_code, p.amount, p.reference FROM customer_payments p JOIN "
                                 "payment_methods m ON m.id = p.method_id WHERE p.customer_id = ? ORDER BY p.id"),
                  {customerId});
    while (q.next()) {
        const QString number = q.value(0).toString();
        const qint64 amount = q.value(2).toLongLong();
        QString description = T("customerStatement.payment").arg(q.value(6).toString());
        if (q.value(7).toString() != home.code)
            description += QStringLiteral(", ") + formatMoneyCode(q.value(8).toLongLong(), m_currencies.currency(q.value(7).toString()));
        if (!q.value(9).toString().isEmpty())
            description += QStringLiteral(", ") + q.value(9).toString();
        events.append({fromStoredDate(q.value(1).toString()), order++, number, description, -amount});
        if (q.value(3).toString() == QLatin1String("voided"))
            events.append({localDate(q.value(4)), order++, number,
                           T("customerStatement.voided").arg(q.value(5).toString()), amount});
    }
    // Store credit paid back adds to the balance: the shop owes the customer less (FR-K5).
    q = m_db.exec(QStringLiteral("SELECT b.number, b.payback_date, b.home_amount, b.status, b.voided_at, b.void_reason, "
                                 "m.name, b.currency_code, b.amount, b.reference FROM customer_paybacks b JOIN "
                                 "payment_methods m ON m.id = b.method_id WHERE b.customer_id = ? ORDER BY b.id"),
                  {customerId});
    while (q.next()) {
        const QString number = q.value(0).toString();
        const qint64 amount = q.value(2).toLongLong();
        QString description = T("customerStatement.paidBack").arg(q.value(6).toString());
        if (q.value(7).toString() != home.code)
            description += QStringLiteral(", ") + formatMoneyCode(q.value(8).toLongLong(), m_currencies.currency(q.value(7).toString()));
        if (!q.value(9).toString().isEmpty())
            description += QStringLiteral(", ") + q.value(9).toString();
        events.append({fromStoredDate(q.value(1).toString()), order++, number, description, amount});
        if (q.value(3).toString() == QLatin1String("voided"))
            events.append({localDate(q.value(4)), order++, number,
                           T("customerStatement.voided").arg(q.value(5).toString()), -amount});
    }
    // Cash a courier collected on delivery pays the sale (FR-D4).
    q = m_db.exec(QStringLiteral("SELECT s.number, d.finished_date, d.collected, coalesce(c.name, '') FROM deliveries d "
                                 "JOIN sales s ON s.id = d.sale_id LEFT JOIN couriers c ON c.id = d.courier_id WHERE "
                                 "s.customer_id = ? AND d.status = 'delivered' AND d.collected > 0 ORDER BY d.id"),
                  {customerId});
    while (q.next())
        events.append({fromStoredDate(q.value(1).toString()), order++, q.value(0).toString(),
                       T("customerStatement.collected").arg(q.value(3).toString()), -q.value(2).toLongLong()});
    std::stable_sort(events.begin(), events.end(), [](const Event &a, const Event &b) {
        if (a.date != b.date)
            return a.date < b.date;
        return a.order < b.order;
    });
    CustomerStatement s;
    for (const Event &e : events) {
        if (from.isValid() && e.date < from) {
            s.opening += e.amount;
            continue;
        }
        if (to.isValid() && e.date > to)
            continue;
        CustomerStatementRow row;
        row.date = e.date;
        row.document = e.document;
        row.description = e.description;
        row.amount = e.amount;
        s.rows.append(row);
    }
    qint64 balance = s.opening;
    for (CustomerStatementRow &row : s.rows) {
        balance += row.amount;
        row.balance = balance;
    }
    s.closing = balance;
    return s;
}

} // namespace sm

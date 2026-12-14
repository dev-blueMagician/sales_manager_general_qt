#include "customers.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "db/database.h"
#include "error.h"
#include "settings.h"
#include "texts.h"

#include <QSqlQuery>
#include <QStringList>

namespace sm {

namespace {

const char *const kCustomerColumns = "id, name, phone, email, address, tax_number, payment_terms, credit_limit, notes, "
                                     "active, erased_at IS NOT NULL";

Customer readCustomer(const QSqlQuery &q, int first = 0)
{
    Customer c;
    c.id = q.value(first).toLongLong();
    c.name = q.value(first + 1).toString();
    c.phone = q.value(first + 2).toString();
    c.email = q.value(first + 3).toString();
    c.address = q.value(first + 4).toString();
    c.taxNumber = q.value(first + 5).toString();
    c.paymentTerms = q.value(first + 6).isNull() ? -1 : q.value(first + 6).toInt();
    c.creditLimit = q.value(first + 7).isNull() ? -1 : q.value(first + 7).toLongLong();
    c.notes = q.value(first + 8).toString();
    c.active = q.value(first + 9).toInt() == 1;
    c.erased = q.value(first + 10).toInt() == 1;
    return c;
}

// The digits of a phone number, so "0912 345 678" finds "0912-345-678".
QString digitsOf(const QString &text)
{
    QString digits;
    for (const QChar c : text) {
        if (c.isDigit())
            digits += c;
    }
    return digits;
}

const char *const kPhoneDigits = "replace(replace(replace(replace(replace(phone, ' ', ''), '-', ''), '(', ''), ')', ''), "
                                 "'+', '')";

// What a sale still owes: its total less what was paid at the counter, the currency rounding and its allocations.
const char *const kOutstandingSql = "CASE s.status WHEN 'voided' THEN 0 ELSE s.total - s.paid - s.rounding - "
                                    "coalesce((SELECT sum(a.amount) FROM customer_allocations a WHERE a.sale_id = s.id), 0) "
                                    "END";

} // namespace

QString Customer::displayName() const
{
    return name.trimmed().isEmpty() ? phone : name;
}

CustomerService::CustomerService(Database &db, AuditLog &audit, AccountService &accounts, SettingsService &settings,
                                 ReceivablesService &receivables, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_settings(settings)
    , m_receivables(receivables)
    , m_clock(clock)
{
}

QList<CustomerRow> CustomerService::customers(const QString &search, bool includeInactive, BalanceFilter balance) const
{
    QString sql = QStringLiteral("SELECT %1, (SELECT max(d) FROM (SELECT max(sale_date) AS d FROM sales WHERE customer_id = "
                                 "customers.id AND status = 'posted' UNION ALL SELECT max(return_date) FROM customer_returns "
                                 "WHERE customer_id = customers.id AND status = 'posted')) FROM customers WHERE erased_at IS NULL")
                      .arg(QLatin1String(kCustomerColumns));
    QVariantList binds;
    if (!includeInactive)
        sql += QStringLiteral(" AND active = 1");
    const QString text = search.trimmed();
    if (!text.isEmpty()) {
        const QString digits = digitsOf(text);
        sql += QStringLiteral(" AND (name LIKE ? ESCAPE '\\' OR email LIKE ? ESCAPE '\\'");
        QString like = text;
        like.replace(QLatin1String("\\"), QLatin1String("\\\\")).replace(QLatin1String("%"), QLatin1String("\\%"))
            .replace(QLatin1String("_"), QLatin1String("\\_"));
        binds << QStringLiteral("%") + like + QStringLiteral("%") << QStringLiteral("%") + like + QStringLiteral("%");
        if (!digits.isEmpty()) {
            sql += QStringLiteral(" OR %1 LIKE ?").arg(QLatin1String(kPhoneDigits));
            binds << QStringLiteral("%") + digits + QStringLiteral("%");
        }
        sql += QStringLiteral(")");
    }
    sql += QStringLiteral(" ORDER BY name COLLATE NOCASE, phone");
    QList<CustomerRow> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next()) {
        CustomerRow row;
        row.customer = readCustomer(q);
        row.lastVisit = fromStoredDate(q.value(11).toString());
        const CustomerBalance b = m_receivables.account(row.customer.id);
        row.balance = b.balance();
        row.owingSince = b.owingSince;
        row.overdue = b.overdue;
        if ((balance == BalanceFilter::Owes && row.balance <= 0) || (balance == BalanceFilter::Overdue && row.overdue <= 0)
            || (balance == BalanceFilter::HasCredit && row.balance >= 0))
            continue;
        list.append(row);
    }
    return list;
}

QList<Customer> CustomerService::find(const QString &text, int limit) const
{
    QList<Customer> list;
    const QString typed = text.trimmed();
    if (typed.isEmpty())
        return list;
    QString like = typed;
    like.replace(QLatin1String("\\"), QLatin1String("\\\\")).replace(QLatin1String("%"), QLatin1String("\\%"))
        .replace(QLatin1String("_"), QLatin1String("\\_"));
    const QString digits = digitsOf(typed);
    // Names starting with the text, then containing it; phone numbers containing its digits.
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT %1 FROM customers WHERE active = 1 AND erased_at IS NULL AND (name LIKE ? "
                                           "ESCAPE '\\' OR (? <> '' AND %2 LIKE ?)) ORDER BY CASE WHEN name LIKE ? ESCAPE '\\' "
                                           "THEN 0 ELSE 1 END, name COLLATE NOCASE LIMIT ?")
                                .arg(QLatin1String(kCustomerColumns), QLatin1String(kPhoneDigits)),
                            {QStringLiteral("%") + like + QStringLiteral("%"), digits,
                             QStringLiteral("%") + digits + QStringLiteral("%"), like + QStringLiteral("%"), limit});
    while (q.next())
        list.append(readCustomer(q));
    return list;
}

Customer CustomerService::customer(qint64 id) const
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT %1 FROM customers WHERE id = ?").arg(QLatin1String(kCustomerColumns)),
                            {id});
    if (!q.next())
        throw Error(T("customers.notFound"));
    return readCustomer(q);
}

qint64 CustomerService::save(Customer c)
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    c.name = c.name.simplified();
    c.phone = c.phone.trimmed();
    c.email = c.email.trimmed();
    c.address = c.address.trimmed();
    c.taxNumber = c.taxNumber.trimmed();
    c.notes = c.notes.trimmed();
    if (c.name.isEmpty() && c.phone.isEmpty())
        throw Error(T("customers.nameOrPhone"), QStringLiteral("name"));
    if (c.paymentTerms > 365)
        throw Error(T("customers.termsInvalid"), QStringLiteral("paymentTerms"));
    if (c.creditLimit < -1)
        throw Error(T("customers.limitInvalid"), QStringLiteral("creditLimit"));
    if (!c.phone.isEmpty()) {
        const qint64 other = m_db.scalarInt(QStringLiteral("SELECT coalesce(max(id), 0) FROM customers WHERE phone = ? AND "
                                                           "id <> ? AND erased_at IS NULL"),
                                            {c.phone, c.id});
        if (other != 0)
            throw Error(T("customers.phoneTaken").arg(c.phone, customer(other).displayName()), QStringLiteral("phone"));
    }
    const QVariant terms = c.paymentTerms < 0 ? QVariant() : QVariant(c.paymentTerms);
    const QVariant limit = c.creditLimit < 0 ? QVariant() : QVariant(c.creditLimit);
    Transaction tx(m_db);
    if (c.id == 0) {
        c.id = m_db.insert(QStringLiteral("INSERT INTO customers (name, phone, email, address, tax_number, payment_terms, "
                                          "credit_limit, notes, active, created_at, created_by) VALUES "
                                          "(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                           {c.name, c.phone, c.email, c.address, c.taxNumber, terms, limit, c.notes, c.active ? 1 : 0,
                            toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
        m_audit.record(QStringLiteral("customerAdded"), T("auditDetails.customer").arg(c.id));
    } else {
        const Customer old = customer(c.id);
        if (old.erased)
            throw Error(T("customers.erased"));
        // FR-K7: the log names the fields that changed, never what they hold.
        QStringList changed;
        if (old.name != c.name)
            changed << T("customers.name");
        if (old.phone != c.phone)
            changed << T("customers.phone");
        if (old.email != c.email)
            changed << T("customers.email");
        if (old.address != c.address)
            changed << T("customers.address");
        if (old.taxNumber != c.taxNumber)
            changed << T("customers.taxNumber");
        if (old.paymentTerms != c.paymentTerms)
            changed << T("customers.paymentTerms");
        if (old.creditLimit != c.creditLimit)
            changed << T("customers.creditLimit");
        if (old.notes != c.notes)
            changed << T("customers.notes");
        if (old.active != c.active)
            changed << T("customers.active");
        m_db.exec(QStringLiteral("UPDATE customers SET name = ?, phone = ?, email = ?, address = ?, tax_number = ?, "
                                 "payment_terms = ?, credit_limit = ?, notes = ?, active = ? WHERE id = ?"),
                  {c.name, c.phone, c.email, c.address, c.taxNumber, terms, limit, c.notes, c.active ? 1 : 0, c.id});
        if (!changed.isEmpty())
            m_audit.record(QStringLiteral("customerChanged"),
                           T("auditDetails.customerFields").arg(c.id).arg(changed.join(QStringLiteral(", "))));
    }
    tx.commit();
    return c.id;
}

void CustomerService::setActive(qint64 id, bool active)
{
    Customer c = customer(id);
    c.active = active;
    save(c);
}

void CustomerService::erase(qint64 id)
{
    m_accounts.requireAdmin();
    const Customer c = customer(id);
    if (c.erased)
        return;
    const CustomerBalance b = m_receivables.balance(id);
    if (b.owed != 0)
        throw Error(T("customers.eraseOwes"));
    if (b.credit != 0)
        throw Error(T("customers.eraseCredit"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE customers SET name = '', phone = '', email = '', address = '', tax_number = '', "
                             "notes = '', active = 0, erased_at = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), id});
    m_audit.record(QStringLiteral("customerErased"), T("auditDetails.customer").arg(id));
    tx.commit();
}

CustomerHistory CustomerService::history(qint64 id) const
{
    CustomerHistory h;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT s.sale_date, 'sale', s.id, s.number, s.total, %1, s.status = 'voided' "
                                           "FROM sales s WHERE s.customer_id = ? UNION ALL "
                                           "SELECT r.return_date, 'return', r.id, r.number, -r.value, 0, r.status = 'voided' "
                                           "FROM customer_returns r WHERE r.customer_id = ? UNION ALL "
                                           "SELECT p.payment_date, 'payment', p.id, p.number, -p.home_amount, 0, "
                                           "p.status = 'voided' FROM customer_payments p WHERE p.customer_id = ? UNION ALL "
                                           "SELECT b.payback_date, 'payback', b.id, b.number, b.home_amount, 0, "
                                           "b.status = 'voided' FROM customer_paybacks b WHERE b.customer_id = ? UNION ALL "
                                           "SELECT d.finished_date, 'delivery', s.id, s.number, -d.collected, 0, 0 FROM "
                                           "deliveries d JOIN sales s ON s.id = d.sale_id WHERE s.customer_id = ? AND "
                                           "d.status = 'delivered' AND d.collected > 0 "
                                           "ORDER BY 1 DESC, 3 DESC")
                                .arg(QLatin1String(kOutstandingSql)),
                            {id, id, id, id, id});
    while (q.next()) {
        CustomerHistoryRow row;
        row.date = fromStoredDate(q.value(0).toString());
        row.kind = q.value(1).toString();
        row.documentId = q.value(2).toLongLong();
        row.number = q.value(3).toString();
        row.amount = q.value(4).toLongLong();
        row.outstanding = q.value(5).toLongLong();
        row.voided = q.value(6).toInt() == 1;
        if (!row.voided && (row.kind == QLatin1String("sale") || row.kind == QLatin1String("return"))) {
            h.totalSpent += row.amount;
            if (!h.lastVisit.isValid() || row.date > h.lastVisit)
                h.lastVisit = row.date;
        }
        h.rows.append(row);
    }
    const CustomerBalance b = m_receivables.account(id);
    h.owed = b.owed;
    h.credit = b.credit;
    h.owingSince = b.owingSince;
    h.overdue = b.overdue;
    return h;
}

int CustomerService::defaultPaymentTerms() const
{
    return int(m_settings.intValue(setting::kCustomerTerms, 30));
}

void CustomerService::setDefaultPaymentTerms(int days)
{
    m_accounts.requireAdmin();
    if (days < 0 || days > 365)
        throw Error(T("customers.termsInvalid"), QStringLiteral("defaultTerms"));
    Transaction tx(m_db);
    m_settings.setInt(setting::kCustomerTerms, days);
    m_audit.record(QStringLiteral("settingsChanged"), T("settings.defaultTerms"));
    tx.commit();
}

int CustomerService::paymentTerms(const Customer &customer) const
{
    return customer.paymentTerms >= 0 ? customer.paymentTerms : defaultPaymentTerms();
}

// --- Receivables ---

ReceivablesService::ReceivablesService(Database &db, AccountService &accounts, const Clock &clock)
    : m_db(db)
    , m_accounts(accounts)
    , m_clock(clock)
{
}

qint64 ReceivablesService::outstanding(qint64 saleId) const
{
    return m_db.scalarInt(QStringLiteral("SELECT %1 FROM sales s WHERE s.id = ?").arg(QLatin1String(kOutstandingSql)),
                          {saleId});
}

qint64 ReceivablesService::unused(const QString &sourceType, qint64 sourceId) const
{
    qint64 value = 0;
    if (sourceType == QLatin1String("return"))
        value = m_db.scalarInt(QStringLiteral("SELECT coalesce(max(value), 0) FROM customer_returns WHERE id = ? AND "
                                              "status = 'posted'"),
                               {sourceId});
    else if (sourceType == QLatin1String("payment"))
        value = m_db.scalarInt(QStringLiteral("SELECT coalesce(max(home_amount), 0) FROM customer_payments WHERE id = ? "
                                              "AND status = 'posted'"),
                               {sourceId});
    const qint64 used = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(amount), 0) FROM customer_allocations WHERE "
                                                      "source_type = ? AND source_id = ?"),
                                       {sourceType, sourceId});
    return value - used;
}

QList<ReceivablesService::Source> ReceivablesService::sourcesWithCredit(qint64 customerId) const
{
    QList<Source> list;
    // Returns and payments, the oldest first.
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT 'return', r.id, r.value - coalesce((SELECT sum(a.amount) FROM "
                                           "customer_allocations a WHERE a.source_type = 'return' AND a.source_id = r.id), 0), "
                                           "r.return_date, r.created_at FROM customer_returns r WHERE r.customer_id = ? AND "
                                           "r.status = 'posted' UNION ALL "
                                           "SELECT 'payment', p.id, p.home_amount - coalesce((SELECT sum(a.amount) FROM "
                                           "customer_allocations a WHERE a.source_type = 'payment' AND a.source_id = p.id), 0), "
                                           "p.payment_date, p.created_at FROM customer_payments p WHERE p.customer_id = ? AND "
                                           "p.status = 'posted' ORDER BY 4, 5, 2"),
                            {customerId, customerId});
    while (q.next()) {
        Source s;
        s.type = q.value(0).toString();
        s.id = q.value(1).toLongLong();
        s.unused = q.value(2).toLongLong();
        if (s.unused > 0)
            list.append(s);
    }
    return list;
}

CustomerBalance ReceivablesService::balance(qint64 customerId) const
{
    CustomerBalance b;
    b.owed = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(%1), 0) FROM sales s WHERE s.customer_id = ?")
                                .arg(QLatin1String(kOutstandingSql)),
                            {customerId});
    for (const Source &s : sourcesWithCredit(customerId))
        b.credit += s.unused;
    return b;
}

CustomerBalance ReceivablesService::account(qint64 customerId) const
{
    CustomerBalance b = balance(customerId);
    if (b.balance() <= 0)
        return b;
    const QDate today = m_clock.today();
    for (const OpenSale &s : openSales(customerId)) {
        if (!b.owingSince.isValid() || s.date < b.owingSince)
            b.owingSince = s.date;
        if (s.dueDate.isValid() && s.dueDate < today)
            b.overdue += s.outstanding;
    }
    // Unused credit (such as a payment not yet set against a sale) lessens what is overdue too.
    b.overdue = qMin(b.overdue, b.balance());
    return b;
}

QList<OpenSale> ReceivablesService::openSales(qint64 customerId) const
{
    QList<OpenSale> list;
    QString sql = QStringLiteral("SELECT s.id, s.number, s.customer_id, c.name, c.phone, s.sale_date, s.due_date, s.total, %1 "
                                 "FROM sales s LEFT JOIN customers c ON c.id = s.customer_id WHERE s.status = 'posted'")
                      .arg(QLatin1String(kOutstandingSql));
    QVariantList binds;
    if (customerId != 0) {
        sql += QStringLiteral(" AND s.customer_id = ?");
        binds << customerId;
    }
    sql += QStringLiteral(" ORDER BY coalesce(s.due_date, s.sale_date), s.id");
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next()) {
        const qint64 outstanding = q.value(8).toLongLong();
        if (outstanding <= 0)
            continue;
        OpenSale o;
        o.saleId = q.value(0).toLongLong();
        o.number = q.value(1).toString();
        o.customerId = q.value(2).toLongLong();
        o.customerName = q.value(3).toString().isEmpty() ? q.value(4).toString() : q.value(3).toString();
        o.date = fromStoredDate(q.value(5).toString());
        o.dueDate = fromStoredDate(q.value(6).toString());
        o.total = q.value(7).toLongLong();
        o.outstanding = outstanding;
        list.append(o);
    }
    return list;
}

void ReceivablesService::allocate(const QString &sourceType, qint64 sourceId, qint64 saleId, qint64 amount,
                                  const QDate &date, qint64 paybackId)
{
    Q_ASSERT(m_db.transactionDepth() > 0);
    if (amount == 0)
        return;
    m_db.exec(QStringLiteral("INSERT INTO customer_allocations (source_type, source_id, sale_id, amount, allocation_date, "
                             "created_at, created_by, payback_id) VALUES (?, ?, ?, ?, ?, ?, ?, ?)"),
              {sourceType, sourceId, saleId == 0 ? QVariant() : QVariant(saleId), amount, toStoredDate(date),
               toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id,
               paybackId == 0 ? QVariant() : QVariant(paybackId)});
}

void ReceivablesService::payBackCredit(qint64 customerId, qint64 paybackId, qint64 amount, const QDate &date)
{
    for (const Source &source : sourcesWithCredit(customerId)) {
        if (amount <= 0)
            break;
        const qint64 part = qMin(amount, source.unused);
        allocate(source.type, source.id, 0, part, date, paybackId);
        amount -= part;
    }
    if (amount != 0)
        throw Error(T("customerPaybacks.moreThanCredit"));
}

void ReceivablesService::undoPayback(qint64 paybackId, const QDate &date)
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT source_type, source_id, sum(amount) FROM customer_allocations WHERE "
                                           "payback_id = ? GROUP BY source_type, source_id HAVING sum(amount) <> 0"),
                            {paybackId});
    QList<QVariantList> rows;
    while (q.next())
        rows << QVariantList{q.value(0), q.value(1), q.value(2)};
    for (const QVariantList &r : rows)
        allocate(r.at(0).toString(), r.at(1).toLongLong(), 0, -r.at(2).toLongLong(), date, paybackId);
}

QString ReceivablesService::paidBackBy(const QString &sourceType, qint64 sourceId) const
{
    return m_db.scalar(QStringLiteral("SELECT b.number FROM customer_allocations a JOIN customer_paybacks b ON "
                                      "b.id = a.payback_id WHERE a.source_type = ? AND a.source_id = ? AND "
                                      "b.status = 'posted' GROUP BY b.id HAVING sum(a.amount) <> 0 ORDER BY b.id "
                                      "LIMIT 1"),
                       {sourceType, sourceId})
        .toString();
}

qint64 ReceivablesService::applyCredit(qint64 customerId, const QDate &date, qint64 firstSale)
{
    if (customerId == 0)
        return 0;
    QList<Source> sources = sourcesWithCredit(customerId);
    if (sources.isEmpty())
        return 0;
    QList<OpenSale> sales = openSales(customerId);
    if (firstSale != 0) {
        for (int i = 0; i < sales.size(); ++i) {
            if (sales.at(i).saleId == firstSale) {
                sales.move(i, 0);
                break;
            }
        }
    }
    qint64 used = 0;
    int s = 0;
    for (OpenSale &sale : sales) {
        while (sale.outstanding > 0 && s < sources.size()) {
            Source &source = sources[s];
            const qint64 amount = qMin(sale.outstanding, source.unused);
            allocate(source.type, source.id, sale.saleId, amount, date);
            sale.outstanding -= amount;
            source.unused -= amount;
            used += amount;
            if (source.unused == 0)
                ++s;
        }
    }
    return used;
}

void ReceivablesService::useCredit(qint64 customerId, qint64 saleId, qint64 amount, const QDate &date)
{
    for (const Source &source : sourcesWithCredit(customerId)) {
        if (amount <= 0)
            break;
        const qint64 part = qMin(amount, source.unused);
        allocate(source.type, source.id, saleId, part, date);
        amount -= part;
    }
    Q_ASSERT(amount == 0);
}

void ReceivablesService::unallocateSale(qint64 saleId, const QDate &date)
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT source_type, source_id, sum(amount) FROM customer_allocations WHERE "
                                           "sale_id = ? GROUP BY source_type, source_id HAVING sum(amount) <> 0"),
                            {saleId});
    QList<QVariantList> rows;
    while (q.next())
        rows << QVariantList{q.value(0), q.value(1), q.value(2)};
    for (const QVariantList &r : rows)
        allocate(r.at(0).toString(), r.at(1).toLongLong(), saleId, -r.at(2).toLongLong(), date);
}

void ReceivablesService::unallocateSource(const QString &sourceType, qint64 sourceId, const QDate &date)
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT coalesce(sale_id, 0), sum(amount) FROM customer_allocations WHERE "
                                           "source_type = ? AND source_id = ? GROUP BY coalesce(sale_id, 0) "
                                           "HAVING sum(amount) <> 0"),
                            {sourceType, sourceId});
    QList<QPair<qint64, qint64>> rows;
    while (q.next())
        rows << qMakePair(q.value(0).toLongLong(), q.value(1).toLongLong());
    for (const auto &r : rows)
        allocate(sourceType, sourceId, r.first, -r.second, date);
}

} // namespace sm

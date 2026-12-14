#include "dayclose.h"

#include "accounts.h"
#include "audit.h"
#include "bookslock.h"
#include "clock.h"
#include "currencies.h"
#include "db/database.h"
#include "error.h"
#include "money.h"
#include "moneyaccounts.h"
#include "settings.h"
#include "texts.h"

#include <QHash>
#include <QSqlQuery>
#include <cstdlib>

namespace sm {

namespace {

// Ten home units unless set.
const qint64 kDefaultLimitUnits = 10;

const char *const kCloseColumns =
    "d.id, d.close_date, d.note, coalesce(u.username, ''), d.created_at, coalesce(v.username, '') "
    "FROM day_closes d LEFT JOIN users u ON u.id = d.created_by LEFT JOIN approvals p ON p.id = d.approval_id "
    "LEFT JOIN users v ON v.id = p.approved_by";

DayClose readClose(const QSqlQuery &q)
{
    DayClose c;
    c.id = q.value(0).toLongLong();
    c.date = fromStoredDate(q.value(1).toString());
    c.note = q.value(2).toString();
    c.clerk = q.value(3).toString();
    c.createdAt = fromStoredTime(q.value(4).toString());
    c.approvedBy = q.value(5).toString();
    return c;
}

} // namespace

DayCloseService::DayCloseService(Database &db, AuditLog &audit, AccountService &accounts, SettingsService &settings,
                                 ApprovalService &approvals, CurrencyService &currencies, MoneyService &money,
                                 const BooksLock &books, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_settings(settings)
    , m_approvals(approvals)
    , m_currencies(currencies)
    , m_money(money)
    , m_books(books)
    , m_clock(clock)
{
}

qint64 DayCloseService::differenceLimit() const
{
    const qint64 fallback = kDefaultLimitUnits * pow10(m_currencies.home().decimals);
    const qint64 limit = m_settings.intValue(setting::kCashDifferenceLimit, fallback);
    return limit < 0 ? fallback : limit;
}

void DayCloseService::setDifferenceLimit(qint64 homeMinor)
{
    m_accounts.requireAdmin();
    if (homeMinor < 0)
        throw Error(T("dayClose.limitNegative"), QStringLiteral("differenceLimit"));
    if (homeMinor == differenceLimit())
        return;
    Transaction tx(m_db);
    m_settings.setInt(setting::kCashDifferenceLimit, homeMinor);
    m_audit.record(QStringLiteral("settingsChanged"),
                   T("settings.cashDifferenceLimit").arg(formatMoneyCode(homeMinor, m_currencies.home())));
    tx.commit();
}

DayClose DayCloseService::work(const DayCloseInput &input) const
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    const bool admin = m_accounts.isAdmin();
    DayClose c;
    const QDate today = m_clock.today();
    c.date = input.date.isValid() ? input.date : today;
    if (c.date > today)
        throw Error(T("dates.notFuture"), QStringLiteral("date"));
    if (!admin && c.date != today)
        throw Error(T("dayClose.todayOnly"), QStringLiteral("date"));
    m_books.check(c.date);
    c.note = input.note.trimmed();

    QHash<qint64, qint64> counts;
    for (const DrawerCountInput &in : input.counts) {
        if (in.counted < 0)
            throw Error(T("dayClose.countNegative"), QStringLiteral("count%1").arg(in.accountId));
        counts.insert(in.accountId, in.counted);
    }

    const Currency home = m_currencies.home();
    for (const MoneyAccount &a : m_money.accounts(true)) {
        if (a.kind != AccountKind::Cash)
            continue;
        DrawerCount d;
        d.accountId = a.id;
        d.accountName = a.name;
        d.currency = a.currency;
        d.expected = m_money.balanceAt(a.id, c.date);
        if (counts.contains(a.id)) {
            d.counted = counts.value(a.id);
            d.difference = d.counted - d.expected;
            qint64 rate = 0;
            if (m_currencies.rateOn(a.currency, c.date, &rate)) {
                d.rate = rate;
                d.homeDifference = toHome(d.difference, m_currencies.currency(a.currency).decimals, rate, home.decimals);
                c.differenceTotal += d.homeDifference;
            }
        }
        c.drawers.append(d);
    }
    for (const DrawerCountInput &in : input.counts) {
        bool known = false;
        for (const DrawerCount &d : c.drawers)
            known = known || d.accountId == in.accountId;
        if (!known)
            throw Error(T("dayClose.notADrawer"));
    }

    c.takings = takingsOn(c.date);
    for (const Taking &t : c.takings)
        c.takingsTotal += t.homeAmount;

    if (!admin) {
        qint64 absolute = 0;
        bool unpriced = false;
        for (const DrawerCount &d : c.drawers) {
            if (!d.isCounted() || d.difference == 0)
                continue;
            if (d.rate == 0)
                unpriced = true;
            else
                absolute += std::llabs(d.homeDifference);
        }
        if (unpriced || absolute > differenceLimit()) {
            QStringList parts;
            for (const DrawerCount &d : c.drawers) {
                if (d.isCounted() && d.difference != 0)
                    parts << QStringLiteral("%1:%2").arg(d.accountId).arg(d.difference);
            }
            c.needs << ApprovalNeed{QStringLiteral("cashDifference:%1:%2").arg(toStoredDate(c.date), parts.join(QLatin1Char(','))),
                                    T("approvals.cashDifference").arg(formatMoneyCode(absolute, home))};
        }
    }
    return c;
}

DayClose DayCloseService::preview(const DayCloseInput &input) const
{
    return work(input);
}

qint64 DayCloseService::close(const DayCloseInput &input)
{
    const DayClose c = work(input);
    bool anyCounted = false;
    for (const DrawerCount &d : c.drawers)
        anyCounted = anyCounted || d.isCounted();
    if (!anyCounted)
        throw Error(T("dayClose.nothingCounted"));
    const qint64 approval = m_approvals.require(QStringLiteral("dayClose"), c.needs, input.approvalIds);

    Transaction tx(m_db);
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO day_closes (close_date, note, approval_id, created_at, created_by) "
                       "VALUES (?, ?, ?, ?, ?)"),
        {toStoredDate(c.date), c.note, approval == 0 ? QVariant() : QVariant(approval), toStoredTime(m_clock.nowUtc()),
         m_accounts.currentUser().id});
    for (const DrawerCount &d : c.drawers) {
        if (!d.isCounted())
            continue;
        QVariant entry;
        if (d.difference != 0) {
            NewAccountEntry e;
            e.accountId = d.accountId;
            e.date = c.date;
            e.amount = d.difference;
            e.kind = QStringLiteral("countDifference");
            e.documentType = QStringLiteral("dayClose");
            e.documentId = id;
            e.note = c.note;
            entry = m_money.addEntry(e);
        }
        m_db.exec(QStringLiteral("INSERT INTO cash_counts (day_close_id, account_id, currency_code, expected, counted, "
                                 "difference, rate, home_difference, entry_id) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                  {id, d.accountId, d.currency, d.expected, d.counted, d.difference,
                   d.rate == 0 ? QVariant() : QVariant(d.rate), d.rate == 0 ? QVariant() : QVariant(d.homeDifference),
                   entry});
    }
    for (const Taking &t : c.takings) {
        m_db.exec(QStringLiteral("INSERT INTO day_close_takings (day_close_id, method_name, currency_code, amount, "
                                 "home_amount) VALUES (?, ?, ?, ?, ?)"),
                  {id, t.methodName, t.currency, t.amount, t.homeAmount});
    }
    if (approval != 0)
        m_approvals.use(approval, QStringLiteral("day_closes"), id);
    const Currency home = m_currencies.home();
    m_audit.record(QStringLiteral("dayClosed"),
                   T("auditDetails.dayClose")
                       .arg(toStoredDate(c.date), formatMoneyCode(c.takingsTotal, home),
                            formatMoneyCode(c.differenceTotal, home)));
    tx.commit();
    return id;
}

QList<Taking> DayCloseService::takingsOn(const QDate &date) const
{
    // Change comes back in cash, which has no method on the row: it's put with the first cash method.
    const QString sql = QStringLiteral(
        "SELECT name, currency, sum(amount), sum(home) FROM ("
        " SELECT coalesce(m.name, (SELECT name FROM payment_methods WHERE type = 'cash' ORDER BY sort_order, id "
        "LIMIT 1), '') AS name, sp.currency_code AS currency, "
        " CASE WHEN sp.kind = 'change' THEN -sp.amount ELSE sp.amount END AS amount, "
        " CASE WHEN sp.kind = 'change' THEN -sp.home_amount ELSE sp.home_amount END AS home "
        " FROM sale_payments sp JOIN sales s ON s.id = sp.sale_id LEFT JOIN payment_methods m ON m.id = sp.method_id "
        " WHERE s.status = 'posted' AND s.sale_date = ?"
        " UNION ALL"
        " SELECT m.name, p.currency_code, p.amount, p.home_amount FROM customer_payments p "
        " JOIN payment_methods m ON m.id = p.method_id WHERE p.status = 'posted' AND p.payment_date = ?"
        " UNION ALL"
        " SELECT coalesce(m.name, (SELECT name FROM payment_methods WHERE type = 'cash' ORDER BY sort_order, id "
        "LIMIT 1), ''), f.currency_code, -f.amount, -f.home_amount FROM customer_refunds f "
        " JOIN customer_returns r ON r.id = f.return_id LEFT JOIN payment_methods m ON m.id = f.method_id "
        " WHERE r.status = 'posted' AND r.return_date = ?"
        ") GROUP BY name, currency HAVING sum(amount) <> 0 OR sum(home) <> 0 ORDER BY name, currency");
    const QString day = toStoredDate(date);
    QList<Taking> list;
    QSqlQuery q = m_db.exec(sql, {day, day, day});
    while (q.next()) {
        Taking t;
        t.methodName = q.value(0).toString();
        t.currency = q.value(1).toString();
        t.amount = q.value(2).toLongLong();
        t.homeAmount = q.value(3).toLongLong();
        list.append(t);
    }
    return list;
}

void DayCloseService::loadDetails(DayClose *c) const
{
    QSqlQuery q = m_db.exec(
        QStringLiteral("SELECT k.account_id, a.name, k.currency_code, k.expected, k.counted, k.difference, "
                       "coalesce(k.rate, 0), coalesce(k.home_difference, 0) FROM cash_counts k "
                       "JOIN money_accounts a ON a.id = k.account_id WHERE k.day_close_id = ? ORDER BY a.name"),
        {c->id});
    while (q.next()) {
        DrawerCount d;
        d.accountId = q.value(0).toLongLong();
        d.accountName = q.value(1).toString();
        d.currency = q.value(2).toString();
        d.expected = q.value(3).toLongLong();
        d.counted = q.value(4).toLongLong();
        d.difference = q.value(5).toLongLong();
        d.rate = q.value(6).toLongLong();
        d.homeDifference = q.value(7).toLongLong();
        c->differenceTotal += d.homeDifference;
        c->drawers.append(d);
    }
    QSqlQuery t = m_db.exec(QStringLiteral("SELECT method_name, currency_code, amount, home_amount FROM day_close_takings "
                                           "WHERE day_close_id = ? ORDER BY id"),
                            {c->id});
    while (t.next()) {
        Taking k;
        k.methodName = t.value(0).toString();
        k.currency = t.value(1).toString();
        k.amount = t.value(2).toLongLong();
        k.homeAmount = t.value(3).toLongLong();
        c->takingsTotal += k.homeAmount;
        c->takings.append(k);
    }
}

QList<DayClose> DayCloseService::closes(const QDate &from, const QDate &to) const
{
    QString sql = QStringLiteral("SELECT %1 WHERE 1 = 1").arg(QLatin1String(kCloseColumns));
    QVariantList binds;
    if (!m_accounts.isAdmin()) {
        // A clerk sees the closes of today.
        sql += QStringLiteral(" AND d.close_date = ?");
        binds << toStoredDate(m_clock.today());
    }
    if (from.isValid()) {
        sql += QStringLiteral(" AND d.close_date >= ?");
        binds << toStoredDate(from);
    }
    if (to.isValid()) {
        sql += QStringLiteral(" AND d.close_date <= ?");
        binds << toStoredDate(to);
    }
    sql += QStringLiteral(" ORDER BY d.close_date DESC, d.id DESC LIMIT 1000");
    QList<DayClose> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        list.append(readClose(q));
    for (DayClose &c : list)
        loadDetails(&c);
    return list;
}

DayClose DayCloseService::dayClose(qint64 id) const
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT %1 WHERE d.id = ?").arg(QLatin1String(kCloseColumns)), {id});
    if (!q.next())
        throw Error(T("dayClose.notFound"));
    DayClose c = readClose(q);
    loadDetails(&c);
    return c;
}

} // namespace sm

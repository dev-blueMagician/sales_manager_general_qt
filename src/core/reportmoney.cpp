// The money reports (section 12): R16 to R21, the statements, and the purchase order document.

#include "reports.h"

#include "accounts.h"
#include "clock.h"
#include "consignment.h"
#include "currencies.h"
#include "customerpayments.h"
#include "db/database.h"
#include "deliveries.h"
#include "error.h"
#include "eshops.h"
#include "moneyaccounts.h"
#include "quantity.h"
#include "texts.h"

#include <QMap>
#include <QSqlQuery>
#include <QVector>
#include <algorithm>

namespace sm {

namespace {

QVariantList dates(const ReportPeriod &p)
{
    return {toStoredDate(p.from), toStoredDate(p.to)};
}

// The age bands of what is overdue (R18, R19): not yet due, then 1-30, 31-60, 61-90 and over 90 days.
const int kBands = 5;

int bandOf(const QDate &due, const QDate &today)
{
    const qint64 late = due.isValid() ? due.daysTo(today) : 0;
    if (late <= 0)
        return 0;
    if (late <= 30)
        return 1;
    if (late <= 60)
        return 2;
    if (late <= 90)
        return 3;
    return 4;
}

QStringList bandColumns()
{
    return {T("report.current"), T("report.late30"), T("report.late60"), T("report.late90"), T("report.lateMore")};
}

} // namespace

qint64 ReportService::toHomeAt(qint64 amount, const QString &currency, const QDate &date, QStringList *missing) const
{
    const Currency h = home();
    if (currency == h.code || amount == 0)
        return amount;
    qint64 rate = 0;
    if (!m_currencies.rateOn(currency, date, &rate)) {
        if (missing && !missing->contains(currency))
            missing->append(currency);
        return 0;
    }
    return toHome(amount, m_currencies.currency(currency).decimals, rate, h.decimals);
}

// --- R16 Takings -------------------------------------------------------------------------------------------------

Report ReportService::takings(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    QString cashName = m_db.scalar(QStringLiteral("SELECT name FROM payment_methods WHERE type = 'cash' ORDER BY "
                                                  "sort_order, id LIMIT 1"))
                           .toString();
    if (cashName.isEmpty())
        cashName = T("report.cash");

    // Money received: sale payments less change, customer payments, refunds (negative), and the cash couriers
    // handed over less the fees they kept.
    struct Received
    {
        qint64 amount = 0;
        qint64 homeAmount = 0;
    };
    QMap<QPair<QString, QString>, Received> byMethod;
    enum Source { Sales, Payments, Refunds, Couriers, SourceCount };
    QMap<QDate, QVector<qint64>> byDay;
    auto add = [&](const QString &method, const QString &currency, qint64 amount, qint64 homeAmount, const QDate &day,
                   Source source) {
        Received &m = byMethod[qMakePair(method, currency)];
        m.amount += amount;
        m.homeAmount += homeAmount;
        QVector<qint64> &d = byDay[day];
        if (d.isEmpty())
            d.resize(SourceCount);
        d[source] += homeAmount;
    };
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT coalesce(m.name, ''), p.currency_code, sum(CASE p.kind WHEN 'change' "
                                           "THEN -p.amount ELSE p.amount END), sum(CASE p.kind WHEN 'change' THEN "
                                           "-p.home_amount ELSE p.home_amount END), s.sale_date FROM sale_payments p JOIN "
                                           "sales s ON s.id = p.sale_id LEFT JOIN payment_methods m ON m.id = "
                                           "p.method_id WHERE s.status = 'posted' AND s.sale_date BETWEEN ? AND ? GROUP "
                                           "BY 1, 2, 5"),
                            dates(o.period));
    while (q.next())
        add(q.value(0).toString().isEmpty() ? cashName : q.value(0).toString(), q.value(1).toString(),
            q.value(2).toLongLong(), q.value(3).toLongLong(), fromStoredDate(q.value(4).toString()), Sales);
    q = m_db.exec(QStringLiteral("SELECT m.name, c.currency_code, sum(c.amount), sum(c.home_amount), c.payment_date FROM "
                                 "customer_payments c JOIN payment_methods m ON m.id = c.method_id WHERE c.status = "
                                 "'posted' AND c.payment_date BETWEEN ? AND ? GROUP BY 1, 2, 5"),
                  dates(o.period));
    while (q.next())
        add(q.value(0).toString(), q.value(1).toString(), q.value(2).toLongLong(), q.value(3).toLongLong(),
            fromStoredDate(q.value(4).toString()), Payments);
    q = m_db.exec(QStringLiteral("SELECT coalesce(m.name, ''), f.currency_code, sum(f.amount), sum(f.home_amount), "
                                 "r.return_date FROM customer_refunds f JOIN customer_returns r ON r.id = f.return_id LEFT "
                                 "JOIN payment_methods m ON m.id = f.method_id WHERE r.status = 'posted' AND "
                                 "r.return_date BETWEEN ? AND ? GROUP BY 1, 2, 5"),
                  dates(o.period));
    while (q.next())
        add(q.value(0).toString().isEmpty() ? cashName : q.value(0).toString(), q.value(1).toString(),
            -q.value(2).toLongLong(), -q.value(3).toLongLong(), fromStoredDate(q.value(4).toString()), Refunds);
    // Store credit paid back is money given back to customers, like a refund (FR-C10).
    q = m_db.exec(QStringLiteral("SELECT m.name, b.currency_code, sum(b.amount), sum(b.home_amount), b.payback_date FROM "
                                 "customer_paybacks b JOIN payment_methods m ON m.id = b.method_id WHERE b.status = "
                                 "'posted' AND b.payback_date BETWEEN ? AND ? GROUP BY 1, 2, 5"),
                  dates(o.period));
    while (q.next())
        add(q.value(0).toString(), q.value(1).toString(), -q.value(2).toLongLong(), -q.value(3).toLongLong(),
            fromStoredDate(q.value(4).toString()), Refunds);
    // A courier's cash goes into a drawer of any currency (FR-C10); its home value is what it settled.
    q = m_db.exec(QStringLiteral("SELECT a.currency_code, sum(coalesce(h.account_amount, h.collected - h.fee_taken)), "
                                 "sum(h.collected - h.fee_taken), h.handover_date FROM handovers h JOIN money_accounts a "
                                 "ON a.id = h.account_id WHERE h.status = 'posted' AND h.handover_date BETWEEN ? AND ? "
                                 "GROUP BY 1, 4"),
                  dates(o.period));
    while (q.next())
        add(T("report.fromCouriers"), q.value(0).toString(), q.value(1).toLongLong(), q.value(2).toLongLong(),
            fromStoredDate(q.value(3).toString()), Couriers);

    QMap<QString, Currency> currencies;
    ReportTable methods;
    methods.title = T("report.byMethod");
    methods.columns << T("report.method") << T("report.currency") << T("report.amount") << T("report.inHome");
    qint64 total = 0;
    for (auto it = byMethod.begin(); it != byMethod.end(); ++it) {
        const QString code = it.key().second;
        if (!currencies.contains(code))
            currencies.insert(code, m_currencies.currency(code));
        methods.addRow({textCell(it.key().first), textCell(code), moneyCell(it->amount, currencies.value(code), code == h.code),
                        moneyCell(it->homeAmount, h)});
        total += it->homeAmount;
    }
    methods.addRow({textCell(T("report.total")), blankCell(), blankCell(ReportCell::Money), moneyCell(total, h)}, true);
    r.tables << methods;

    ReportTable trend;
    trend.title = T("report.byGroup").arg(groupingName(o.grouping));
    trend.columns << groupingName(o.grouping) << T("report.fromSales") << T("report.customerPayments")
                  << T("report.refunds") << T("report.fromCouriers") << T("report.total");
    r.chart.kind = ReportChart::Bars;
    r.chart.title = T("report.takingsBy").arg(groupingName(o.grouping));
    r.chart.decimals = h.decimals;
    r.chart.seriesNames << T("report.total");
    QList<qint64> values;
    QVector<qint64> sums(SourceCount);
    for (const ReportPeriod &g : groupPeriods(o.period, o.grouping)) {
        QVector<qint64> s(SourceCount);
        for (auto it = byDay.lowerBound(g.from); it != byDay.end() && it.key() <= g.to; ++it) {
            for (int i = 0; i < SourceCount; ++i)
                s[i] += it->at(i);
        }
        const qint64 all = s[Sales] + s[Payments] + s[Refunds] + s[Couriers];
        const QString label = groupLabel(groupStart(g.from, o.grouping), o.grouping);
        trend.addRow({textCell(label), moneyCell(s[Sales], h), moneyCell(s[Payments], h), moneyCell(s[Refunds], h),
                      moneyCell(s[Couriers], h), moneyCell(all, h)});
        for (int i = 0; i < SourceCount; ++i)
            sums[i] += s[i];
        r.chart.labels << label;
        values << all;
    }
    trend.addRow({textCell(T("report.total")), moneyCell(sums[Sales], h), moneyCell(sums[Payments], h),
                  moneyCell(sums[Refunds], h), moneyCell(sums[Couriers], h), moneyCell(total, h)},
                 true);
    r.chart.series << values;
    r.tables << trend;

    // The day closes in the period and their cash counts (FR-F5).
    ReportTable closes;
    closes.title = T("report.dayCloses");
    closes.columns << T("report.date") << T("report.closedBy") << T("report.currency") << T("report.expected")
                   << T("report.counted") << T("report.difference");
    q = m_db.exec(QStringLiteral("SELECT d.close_date, coalesce(u.username, ''), c.currency_code, c.expected, c.counted, "
                                 "c.difference FROM day_closes d JOIN cash_counts c ON c.day_close_id = d.id LEFT JOIN "
                                 "users u ON u.id = d.created_by WHERE d.close_date BETWEEN ? AND ? ORDER BY "
                                 "d.close_date, d.id, c.id"),
                  dates(o.period));
    while (q.next()) {
        const QString code = q.value(2).toString();
        if (!currencies.contains(code))
            currencies.insert(code, m_currencies.currency(code));
        const Currency c = currencies.value(code);
        const bool isHome = code == h.code;
        closes.addRow({dateCell(fromStoredDate(q.value(0).toString())), textCell(q.value(1).toString()), textCell(code),
                       moneyCell(q.value(3).toLongLong(), c, isHome), moneyCell(q.value(4).toLongLong(), c, isHome),
                       moneyCell(q.value(5).toLongLong(), c, isHome)});
    }
    r.tables << closes;
    r.notes << T("report.takingsNote");
    return r;
}

// --- R17 Expenses ------------------------------------------------------------------------------------------------

Report ReportService::expenses(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    const qint64 netSales = salesTotals(o.period).netSales();
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT coalesce(li.name, ''), count(*), sum(e.home_amount) FROM expenses e "
                                           "LEFT JOIN list_items li ON li.id = e.category_id WHERE e.status = 'posted' "
                                           "AND e.expense_date BETWEEN ? AND ? GROUP BY e.category_id ORDER BY 3 DESC"),
                            dates(o.period));
    struct Row
    {
        QString name;
        int count = 0;
        qint64 amount = 0;
    };
    QList<Row> rows;
    qint64 total = 0;
    int count = 0;
    while (q.next()) {
        Row row;
        row.name = q.value(0).toString();
        row.count = q.value(1).toInt();
        row.amount = q.value(2).toLongLong();
        rows.append(row);
        total += row.amount;
        count += row.count;
    }
    ReportTable categories;
    categories.title = T("report.byExpenseCategory");
    categories.columns << T("report.category") << T("report.expenseCount") << T("report.amount") << T("report.share")
                       << T("report.ofNetSales");
    for (const Row &row : rows)
        categories.addRow({textCell(row.name), countCell(row.count), moneyCell(row.amount, h), shareCell(row.amount, total),
                           shareCell(row.amount, netSales)});
    categories.addRow({textCell(T("report.total")), countCell(count), moneyCell(total, h), blankCell(ReportCell::Percent),
                       shareCell(total, netSales)},
                      true);
    r.tables << categories;

    QMap<QDate, qint64> byDay;
    q = m_db.exec(QStringLiteral("SELECT expense_date, sum(home_amount) FROM expenses WHERE status = 'posted' AND "
                                 "expense_date BETWEEN ? AND ? GROUP BY expense_date"),
                  dates(o.period));
    while (q.next())
        byDay[fromStoredDate(q.value(0).toString())] = q.value(1).toLongLong();
    ReportTable trend;
    trend.title = T("report.byGroup").arg(groupingName(o.grouping));
    trend.columns << groupingName(o.grouping) << T("report.expenses") << T("report.netSales") << T("report.ofNetSales");
    r.chart.kind = ReportChart::Bars;
    r.chart.title = T("report.expensesBy").arg(groupingName(o.grouping));
    r.chart.decimals = h.decimals;
    r.chart.seriesNames << T("report.expenses");
    QList<qint64> values;
    for (const ReportPeriod &g : groupPeriods(o.period, o.grouping)) {
        qint64 sum = 0;
        for (auto it = byDay.lowerBound(g.from); it != byDay.end() && it.key() <= g.to; ++it)
            sum += it.value();
        const qint64 sales = salesTotals(g).netSales();
        const QString label = groupLabel(groupStart(g.from, o.grouping), o.grouping);
        trend.addRow({textCell(label), moneyCell(sum, h), moneyCell(sales, h), shareCell(sum, sales)});
        r.chart.labels << label;
        values << sum;
    }
    trend.addRow({textCell(T("report.total")), moneyCell(total, h), moneyCell(netSales, h), shareCell(total, netSales)},
                 true);
    r.chart.series << values;
    r.tables << trend;
    return r;
}

// --- R18 Receivables ---------------------------------------------------------------------------------------------

Report ReportService::receivablesReport(const ReportOptions &o) const
{
    const Currency h = home();
    const QDate today = m_clock.today();
    Report r;
    struct Row
    {
        QString name;
        qint64 sales = 0;
        qint64 payments = 0;
        qint64 owed = 0;
        qint64 credit = 0;
        qint64 creditLimit = -1;
        QDate oldest;
        qint64 bands[kBands] = {};
    };
    QMap<qint64, Row> rows;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT customer_id, sum(total) FROM sales WHERE status = 'posted' AND "
                                           "sale_date BETWEEN ? AND ? AND customer_id IS NOT NULL GROUP BY customer_id"),
                            dates(o.period));
    while (q.next())
        rows[q.value(0).toLongLong()].sales = q.value(1).toLongLong();
    q = m_db.exec(QStringLiteral("SELECT customer_id, sum(home_amount) FROM customer_payments WHERE status = 'posted' AND "
                                 "payment_date BETWEEN ? AND ? GROUP BY customer_id"),
                  dates(o.period));
    while (q.next())
        rows[q.value(0).toLongLong()].payments = q.value(1).toLongLong();
    for (const OpenSale &s : m_receivables.openSales()) {
        if (s.customerId == 0)
            continue;
        Row &row = rows[s.customerId];
        row.owed += s.outstanding;
        row.bands[bandOf(s.dueDate, today)] += s.outstanding;
        if (!row.oldest.isValid() || s.date < row.oldest)
            row.oldest = s.date;
    }
    // Credit: what returns and payments haven't been used for yet.
    q = m_db.exec(QStringLiteral("SELECT customer_id, sum(v) FROM (SELECT r.customer_id, r.value - coalesce((SELECT "
                                 "sum(a.amount) FROM customer_allocations a WHERE a.source_type = 'return' AND "
                                 "a.source_id = r.id), 0) AS v FROM customer_returns r WHERE r.status = 'posted' AND "
                                 "r.customer_id IS NOT NULL UNION ALL SELECT p.customer_id, p.home_amount - "
                                 "coalesce((SELECT sum(a.amount) FROM customer_allocations a WHERE a.source_type = "
                                 "'payment' AND a.source_id = p.id), 0) FROM customer_payments p WHERE p.status = "
                                 "'posted') GROUP BY customer_id HAVING sum(v) <> 0"));
    while (q.next())
        rows[q.value(0).toLongLong()].credit = q.value(1).toLongLong();
    q = m_db.exec(QStringLiteral("SELECT id, name, phone, erased_at IS NOT NULL, credit_limit FROM customers"));
    while (q.next()) {
        const qint64 id = q.value(0).toLongLong();
        if (!rows.contains(id))
            continue;
        Row &row = rows[id];
        row.creditLimit = q.value(4).isNull() ? -1 : q.value(4).toLongLong();
        row.name = q.value(3).toBool()                      ? T("report.erasedCustomer")
                   : q.value(1).toString().trimmed().isEmpty() ? q.value(2).toString()
                                                               : q.value(1).toString();
    }
    QList<Row> list = rows.values();
    std::stable_sort(list.begin(), list.end(),
                     [](const Row &a, const Row &b) { return a.owed - a.credit > b.owed - b.credit; });
    ReportTable t;
    t.columns << T("report.customer") << T("report.salesInPeriod") << T("report.paymentsInPeriod") << T("report.owed")
              << T("report.customerCredit") << T("report.balance") << T("report.creditLimit") << T("report.oldestUnpaid")
              << bandColumns();
    Row total;
    for (const Row &row : list) {
        QList<ReportCell> cells{textCell(row.name), moneyCell(row.sales, h), moneyCell(row.payments, h),
                                moneyCell(row.owed, h), moneyCell(row.credit, h), moneyCell(row.owed - row.credit, h),
                                row.creditLimit < 0 ? blankCell(ReportCell::Money) : moneyCell(row.creditLimit, h),
                                dateCell(row.oldest)};
        for (int i = 0; i < kBands; ++i) {
            cells << moneyCell(row.bands[i], h);
            total.bands[i] += row.bands[i];
        }
        t.addRow(cells);
        total.sales += row.sales;
        total.payments += row.payments;
        total.owed += row.owed;
        total.credit += row.credit;
    }
    QList<ReportCell> cells{textCell(T("report.total")), moneyCell(total.sales, h), moneyCell(total.payments, h),
                            moneyCell(total.owed, h), moneyCell(total.credit, h), moneyCell(total.owed - total.credit, h),
                            blankCell(ReportCell::Money), blankCell()};
    for (int i = 0; i < kBands; ++i)
        cells << moneyCell(total.bands[i], h);
    t.addRow(cells, true);
    r.tables << t;
    r.chart.kind = ReportChart::Bars;
    r.chart.title = T("report.byAge");
    r.chart.decimals = h.decimals;
    r.chart.labels = bandColumns();
    r.chart.seriesNames << T("report.owed");
    QList<qint64> values;
    for (int i = 0; i < kBands; ++i)
        values << total.bands[i];
    r.chart.series << values;
    r.notes << T("report.ageNote").arg(toStoredDate(today));
    return r;
}

// --- R19 Payables ------------------------------------------------------------------------------------------------

Report ReportService::payablesReport(const ReportOptions &) const
{
    const Currency h = home();
    const QDate today = m_clock.today();
    Report r;
    struct Row
    {
        QString supplier;
        QString currency;
        qint64 owed = 0;
        qint64 credit = 0;
        qint64 bands[kBands] = {};
    };
    QMap<QPair<QString, QString>, Row> rows;
    QMap<qint64, QString> suppliers;
    for (const OpenPurchase &p : m_payables.openPurchases()) {
        Row &row = rows[qMakePair(p.supplierName, p.currency)];
        row.supplier = p.supplierName;
        row.currency = p.currency;
        row.owed += p.outstanding;
        row.bands[bandOf(p.dueDate, today)] += p.outstanding;
        suppliers.insert(p.supplierId, p.supplierName);
    }
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id, name FROM suppliers"));
    while (q.next()) {
        for (const SupplierBalance &b : m_payables.balances(q.value(0).toLongLong())) {
            if (b.credit == 0)
                continue;
            Row &row = rows[qMakePair(q.value(1).toString(), b.currency)];
            row.supplier = q.value(1).toString();
            row.currency = b.currency;
            row.credit = b.credit;
        }
    }
    ReportTable t;
    t.columns << T("report.supplier") << T("report.currency") << T("report.owed") << T("report.credit")
              << T("report.balance") << bandColumns() << T("report.inHome");
    QMap<QString, Currency> currencies;
    QStringList missing;
    qint64 totalHome = 0;
    qint64 bands[kBands] = {};
    for (const Row &row : rows) {
        if (!currencies.contains(row.currency))
            currencies.insert(row.currency, m_currencies.currency(row.currency));
        const Currency c = currencies.value(row.currency);
        const bool isHome = row.currency == h.code;
        QList<ReportCell> cells{textCell(row.supplier), textCell(row.currency), moneyCell(row.owed, c, isHome),
                                moneyCell(row.credit, c, isHome), moneyCell(row.owed - row.credit, c, isHome)};
        for (int i = 0; i < kBands; ++i) {
            cells << moneyCell(row.bands[i], c, isHome);
            bands[i] += toHomeAt(row.bands[i], row.currency, today, &missing);
        }
        const qint64 inHome = toHomeAt(row.owed - row.credit, row.currency, today, &missing);
        cells << moneyCell(inHome, h);
        totalHome += inHome;
        t.addRow(cells);
    }
    QList<ReportCell> cells{textCell(T("report.totalHome")), blankCell(), blankCell(ReportCell::Money),
                            blankCell(ReportCell::Money), blankCell(ReportCell::Money)};
    for (int i = 0; i < kBands; ++i)
        cells << moneyCell(bands[i], h);
    cells << moneyCell(totalHome, h);
    t.addRow(cells, true);
    r.tables << t;
    r.chart.kind = ReportChart::Bars;
    r.chart.title = T("report.byAge");
    r.chart.decimals = h.decimals;
    r.chart.labels = bandColumns();
    r.chart.seriesNames << T("report.owed");
    QList<qint64> values;
    for (int i = 0; i < kBands; ++i)
        values << bands[i];
    r.chart.series << values;
    r.notes << T("report.payablesNote");
    if (!missing.isEmpty())
        r.notes << T("report.missingRates").arg(missing.join(QStringLiteral(", ")));
    return r;
}

// --- R20 Money accounts ------------------------------------------------------------------------------------------

Report ReportService::accountsReport(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT a.name, a.currency_code, a.opening_balance, a.opening_date, "
                                           "coalesce((SELECT sum(e.amount) FROM account_entries e WHERE e.account_id = "
                                           "a.id AND e.entry_date < ?), 0), coalesce((SELECT sum(e.amount) FROM "
                                           "account_entries e WHERE e.account_id = a.id AND e.entry_date BETWEEN ? AND ? "
                                           "AND e.amount > 0), 0), coalesce((SELECT sum(e.amount) FROM account_entries e "
                                           "WHERE e.account_id = a.id AND e.entry_date BETWEEN ? AND ? AND e.amount < 0), "
                                           "0) FROM money_accounts a ORDER BY a.kind <> 'cash', a.sort_order, a.name"),
                            {toStoredDate(o.period.from), toStoredDate(o.period.from), toStoredDate(o.period.to),
                             toStoredDate(o.period.from), toStoredDate(o.period.to)});
    ReportTable t;
    t.columns << T("report.account") << T("report.currency") << T("report.opening") << T("report.moneyIn")
              << T("report.moneyOut") << T("report.closing") << T("report.inHome");
    QMap<QString, Currency> currencies;
    QStringList missing;
    qint64 total = 0;
    while (q.next()) {
        const QString code = q.value(1).toString();
        if (!currencies.contains(code))
            currencies.insert(code, m_currencies.currency(code));
        const Currency c = currencies.value(code);
        const bool isHome = code == h.code;
        const QDate openingDate = fromStoredDate(q.value(3).toString());
        const qint64 openingBalance = q.value(2).toLongLong();
        qint64 opening = q.value(4).toLongLong() + (openingDate < o.period.from ? openingBalance : 0);
        qint64 in = q.value(5).toLongLong() + (o.period.contains(openingDate) ? openingBalance : 0);
        const qint64 out = q.value(6).toLongLong();
        const qint64 closing = opening + in + out;
        const qint64 inHome = toHomeAt(closing, code, o.period.to, &missing);
        total += inHome;
        t.addRow({textCell(q.value(0).toString()), textCell(code), moneyCell(opening, c, isHome), moneyCell(in, c, isHome),
                  moneyCell(-out, c, isHome), moneyCell(closing, c, isHome), moneyCell(inHome, h)});
    }
    t.addRow({textCell(T("report.totalHome")), blankCell(), blankCell(ReportCell::Money), blankCell(ReportCell::Money),
              blankCell(ReportCell::Money), blankCell(ReportCell::Money), moneyCell(total, h)},
             true);
    r.tables << t;
    r.notes << T("report.accountsNote").arg(toStoredDate(o.period.to));
    if (!missing.isEmpty())
        r.notes << T("report.missingRates").arg(missing.join(QStringLiteral(", ")));
    return r;
}

// --- R21 Assets --------------------------------------------------------------------------------------------------

ReportService::Assets ReportService::assetsAt(const QDate &date) const
{
    Assets a;
    const QString day = toStoredDate(date);
    // Each account's balance that day, at that day's rate.
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT a.currency_code, CASE WHEN a.opening_date <= ? THEN a.opening_balance "
                                           "ELSE 0 END + coalesce((SELECT sum(e.amount) FROM account_entries e WHERE "
                                           "e.account_id = a.id AND e.entry_date <= ?), 0) FROM money_accounts a"),
                            {day, day});
    while (q.next())
        a.accounts += toHomeAt(q.value(1).toLongLong(), q.value(0).toString(), date, &a.missingRates);
    a.stock = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(value), 0) FROM stock_movements WHERE movement_date <= ?"),
                             {day});

    // What customers owed: their sales less what was paid by then; and their store credit then, from returns and
    // payments not used or paid back by then.
    a.receivables = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(s.total - s.paid - s.rounding - coalesce((SELECT "
                                                      "sum(x.amount) FROM customer_allocations x WHERE x.sale_id = s.id "
                                                      "AND x.allocation_date <= ?), 0)), 0) FROM sales s WHERE s.status = "
                                                      "'posted' AND s.sale_date <= ?"),
                                       {day, day});
    const qint64 returnCredit = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(r.value - coalesce((SELECT sum(x.amount) "
                                                              "FROM customer_allocations x WHERE x.source_type = 'return' "
                                                              "AND x.source_id = r.id AND x.allocation_date <= ?), 0)), 0) "
                                                              "FROM customer_returns r WHERE r.status = 'posted' AND "
                                                              "r.return_date <= ?"),
                                               {day, day});
    const qint64 paymentCredit = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(p.home_amount - coalesce((SELECT "
                                                               "sum(x.amount) FROM customer_allocations x WHERE "
                                                               "x.source_type = 'payment' AND x.source_id = p.id AND "
                                                               "x.allocation_date <= ?), 0)), 0) FROM customer_payments p "
                                                               "WHERE p.status = 'posted' AND p.payment_date <= ?"),
                                                {day, day});
    a.storeCredit = returnCredit + paymentCredit;

    // Cash on delivery the couriers held, and their fees still to pay (FR-D5; D15 leaves out the fees settled
    // before build step 10).
    a.courierCash = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(collected), 0) FROM deliveries WHERE status = "
                                                  "'delivered' AND finished_date <= ?"),
                                   {day})
                    - m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(collected), 0) FROM handovers WHERE status = "
                                                    "'posted' AND handover_date <= ?"),
                                     {day});
    a.couriers = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(courier_fee), 0) FROM deliveries WHERE fee_owed = 1 AND "
                                               "status IN ('delivered', 'failed') AND finished_date <= ?"),
                                {day})
                 - m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(fee_taken), 0) FROM handovers WHERE status = 'posted' "
                                                 "AND fee_settles = 1 AND handover_date <= ?"),
                                  {day})
                 - m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(amount), 0) FROM courier_payments WHERE status = "
                                                 "'posted' AND payment_date <= ?"),
                                  {day});

    // What was owed to consignors (FR-N2) and e-shops (FR-E4), in the home currency.
    a.consignors = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(e.amount), 0) FROM consignor_entries e WHERE "
                                                 "e.entry_date <= ? AND NOT EXISTS (SELECT 1 FROM consignor_payout_entries "
                                                 "pe JOIN consignor_payouts po ON po.id = pe.payout_id WHERE pe.entry_id = "
                                                 "e.id AND po.status = 'posted' AND po.payout_date <= ?)"),
                                  {day, day});
    a.eshops = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(amount), 0) FROM eshop_entries WHERE entry_date <= ?"),
                              {day});

    // What was owed to suppliers, in each currency, less the credit with them then.
    QMap<QString, qint64> payables;
    q = m_db.exec(QStringLiteral("SELECT p.currency_code, sum(p.total - coalesce((SELECT sum(x.amount) FROM "
                                 "supplier_allocations x WHERE x.purchase_id = p.id AND x.allocation_date <= ?), 0)) FROM "
                                 "purchases p WHERE p.status = 'posted' AND p.invoice_date <= ? GROUP BY p.currency_code"),
                  {day, day});
    while (q.next())
        payables[q.value(0).toString()] += q.value(1).toLongLong();
    q = m_db.exec(QStringLiteral("SELECT p.currency_code, sum(p.amount - coalesce((SELECT sum(x.amount) FROM "
                                 "supplier_allocations x WHERE x.source_type = 'payment' AND x.source_id = p.id AND "
                                 "x.allocation_date <= ?), 0)) FROM supplier_payments p WHERE p.status = 'posted' AND "
                                 "p.payment_date <= ? GROUP BY p.currency_code"),
                  {day, day});
    while (q.next())
        payables[q.value(0).toString()] -= q.value(1).toLongLong();
    q = m_db.exec(QStringLiteral("SELECT r.currency_code, sum(r.credit - coalesce((SELECT sum(x.amount) FROM "
                                 "supplier_allocations x WHERE x.source_type = 'return' AND x.source_id = r.id AND "
                                 "x.allocation_date <= ?), 0)) FROM supplier_returns r WHERE r.status = 'posted' AND "
                                 "r.return_date <= ? GROUP BY r.currency_code"),
                  {day, day});
    while (q.next())
        payables[q.value(0).toString()] -= q.value(1).toLongLong();
    for (auto it = payables.begin(); it != payables.end(); ++it)
        a.payables += toHomeAt(it.value(), it.key(), date, &a.missingRates);
    return a;
}

Report ReportService::assets(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    const QDate date = o.period.to;
    r.subtitle = T("report.atEndOf").arg(toStoredDate(date));
    const Assets now = assetsAt(date);
    ReportTable t;
    t.columns << T("report.figure") << T("report.amount");
    t.addRow({textCell(T("report.cashAndAccounts")), moneyCell(now.accounts, h)});
    t.addRow({textCell(T("report.stockAtCost")), moneyCell(now.stock, h)});
    t.addRow({textCell(T("report.customersOwe")), moneyCell(now.receivables, h)});
    t.addRow({textCell(T("report.couriersHold")), moneyCell(now.courierCash, h)});
    t.addRow({textCell(T("report.owedToSuppliers")), moneyCell(-now.payables, h)});
    t.addRow({textCell(T("report.owedToConsignors")), moneyCell(-now.consignors, h)});
    t.addRow({textCell(T("report.owedToEshops")), moneyCell(-now.eshops, h)});
    t.addRow({textCell(T("report.owedToCouriers")), moneyCell(-now.couriers, h)});
    t.addRow({textCell(T("report.storeCredit")), moneyCell(-now.storeCredit, h)});
    t.addRow({textCell(T("report.netAssets")), moneyCell(now.net(), h)}, true);
    r.tables << t;

    // Month by month, back up to three years, from the first month with any records.
    const QDate first = fromStoredDate(
        m_db.scalar(QStringLiteral("SELECT min(d) FROM (SELECT min(movement_date) AS d FROM stock_movements UNION ALL "
                                   "SELECT min(entry_date) FROM account_entries UNION ALL SELECT min(opening_date) FROM "
                                   "money_accounts UNION ALL SELECT min(sale_date) FROM sales UNION ALL SELECT "
                                   "min(invoice_date) FROM purchases)"))
            .toString());
    QList<QDate> ends;
    QDate end = date;
    for (int i = 0; i < 36; ++i) {
        ends.prepend(end);
        end = QDate(end.year(), end.month(), 1).addDays(-1);
        if (!first.isValid() || end < first)
            break;
    }
    ReportTable trend;
    trend.title = T("report.monthByMonth");
    trend.columns << T("report.monthEnd") << T("report.cashAndAccounts") << T("report.stockAtCost")
                  << T("report.owedToShop") << T("report.shopOwes") << T("report.netAssets");
    r.chart.kind = ReportChart::Lines;
    r.chart.title = T("report.netAssetsChart");
    r.chart.decimals = h.decimals;
    r.chart.seriesNames << T("report.netAssets") << T("report.stockAtCost") << T("report.cashAndAccounts");
    QList<qint64> net;
    QList<qint64> stock;
    QList<qint64> accounts;
    QStringList missing = now.missingRates;
    for (const QDate &d : ends) {
        const Assets a = d == date ? now : assetsAt(d);
        trend.addRow({dateCell(d), moneyCell(a.accounts, h), moneyCell(a.stock, h), moneyCell(a.receivables + a.courierCash, h),
                      moneyCell(-(a.payables + a.consignors + a.eshops + a.couriers + a.storeCredit), h),
                      moneyCell(a.net(), h)});
        r.chart.labels << d.toString(QStringLiteral("yyyy-MM"));
        net << a.net();
        stock << a.stock;
        accounts << a.accounts;
        for (const QString &code : a.missingRates) {
            if (!missing.contains(code))
                missing << code;
        }
    }
    r.chart.series << net << stock << accounts;
    r.tables << trend;
    r.notes << T("report.assetsNote");
    if (!missing.isEmpty())
        r.notes << T("report.missingRates").arg(missing.join(QStringLiteral(", ")));
    return r;
}

// --- Statements --------------------------------------------------------------------------------------------------

Report ReportService::customerStatement(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT name, phone, address, erased_at IS NOT NULL FROM customers WHERE id = ?"),
                            {o.customerId});
    if (!q.next())
        throw Error(T("customers.notFound"));
    const QString name = q.value(3).toBool() ? T("report.erasedCustomer")
                         : q.value(0).toString().trimmed().isEmpty() ? q.value(1).toString()
                                                                     : q.value(0).toString();
    r.title = T("report.statementFor").arg(name);
    if (!q.value(3).toBool()) {
        for (int i = 1; i <= 2; ++i) {
            if (!q.value(i).toString().trimmed().isEmpty())
                r.header << q.value(i).toString().trimmed();
        }
    }
    const CustomerStatement st = m_customerPayments.statement(o.customerId, o.period.from, o.period.to);
    ReportTable t;
    t.keepOrder = true;
    t.columns << T("report.date") << T("report.document") << T("report.what") << T("report.amount")
              << T("report.balance");
    t.addRow({dateCell(o.period.from), blankCell(), textCell(T("report.openingBalance")), blankCell(ReportCell::Money),
              moneyCell(st.opening, h)},
             true);
    for (const CustomerStatementRow &row : st.rows)
        t.addRow({dateCell(row.date), textCell(row.document), textCell(row.description), moneyCell(row.amount, h),
                  moneyCell(row.balance, h)});
    t.addRow({dateCell(o.period.to), blankCell(), textCell(T("report.closingBalance")), blankCell(ReportCell::Money),
              moneyCell(st.closing, h)},
             true);
    r.tables << t;
    r.notes << T("report.customerStatementNote");
    return r;
}

Report ReportService::supplierStatement(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT name, contact, phone, email, address FROM suppliers WHERE id = ?"),
                            {o.supplierId});
    if (!q.next())
        throw Error(T("suppliers.unknown"));
    r.title = T("report.statementFor").arg(q.value(0).toString());
    for (int i = 1; i <= 4; ++i) {
        if (!q.value(i).toString().trimmed().isEmpty())
            r.header << q.value(i).toString().trimmed();
    }
    const QList<SupplierStatement> statements = m_payables.statement(o.supplierId, o.period.from, o.period.to);
    for (const SupplierStatement &st : statements) {
        const Currency c = m_currencies.currency(st.currency);
        const bool isHome = c.code == h.code;
        ReportTable t;
        t.keepOrder = true;
        t.title = T("report.inCurrency").arg(c.code);
        t.columns << T("report.date") << T("report.document") << T("report.what") << T("report.amount")
                  << T("report.balance");
        t.addRow({dateCell(o.period.from), blankCell(), textCell(T("report.openingBalance")), blankCell(ReportCell::Money),
                  moneyCell(st.opening, c, isHome)},
                 true);
        for (const StatementRow &row : st.rows)
            t.addRow({dateCell(row.date), textCell(row.document), textCell(row.description),
                      moneyCell(row.amount, c, isHome), moneyCell(row.balance, c, isHome)});
        t.addRow({dateCell(o.period.to), blankCell(), textCell(T("report.closingBalance")), blankCell(ReportCell::Money),
                  moneyCell(st.closing, c, isHome)},
                 true);
        r.tables << t;
    }
    if (statements.isEmpty())
        r.notes << T("report.nothingInPeriod");
    r.notes << T("report.supplierStatementNote");
    return r;
}

Report ReportService::consignorStatement(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT name, contact, phone, address FROM suppliers WHERE id = ?"),
                            {o.supplierId});
    if (!q.next())
        throw Error(T("suppliers.unknown"));
    r.title = T("report.statementFor").arg(q.value(0).toString());
    for (int i = 1; i <= 3; ++i) {
        if (!q.value(i).toString().trimmed().isEmpty())
            r.header << q.value(i).toString().trimmed();
    }
    const ConsignorStatement st = m_consignment.statement(o.supplierId, o.period.from, o.period.to);
    ReportTable t;
    t.keepOrder = true;
    t.columns << T("report.date") << T("report.document") << T("report.what") << T("report.product")
              << T("report.quantity") << T("report.amount") << T("report.owedColumn");
    t.addRow({dateCell(o.period.from), blankCell(), textCell(T("report.openingOwed")), blankCell(),
              blankCell(ReportCell::Quantity), blankCell(ReportCell::Money), moneyCell(st.opening, h)},
             true);
    for (const ConsignorStatementRow &row : st.rows)
        t.addRow({dateCell(row.date), textCell(row.document), textCell(row.what), textCell(row.productName),
                  row.quantity != 0 ? quantityCell(row.quantity, row.unitSymbol) : blankCell(ReportCell::Quantity),
                  moneyCell(row.amount, h), moneyCell(row.balance, h)});
    t.addRow({dateCell(o.period.to), blankCell(), textCell(T("report.closingOwed")), blankCell(),
              blankCell(ReportCell::Quantity), blankCell(ReportCell::Money), moneyCell(st.closing, h)},
             true);
    r.tables << t;
    ReportTable goods;
    goods.title = T("report.goods");
    goods.columns << T("report.code") << T("report.product") << T("report.received") << T("report.sold")
                  << T("report.givenBack") << T("report.damagedPaid") << T("report.inStock");
    for (const ConsignorGoodsLine &g : st.goods)
        goods.addRow({textCell(g.productCode), textCell(g.productName), quantityCell(g.received, g.unitSymbol),
                      quantityCell(g.sold, g.unitSymbol), quantityCell(g.givenBack, g.unitSymbol),
                      quantityCell(g.writtenOff, g.unitSymbol), quantityCell(g.inStock, g.unitSymbol)});
    r.tables << goods;
    r.notes << T("report.paidInPeriod").arg(formatMoney(st.paid, h));
    return r;
}

Report ReportService::eshopStatement(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    const QString name = m_db.scalar(QStringLiteral("SELECT name FROM eshops WHERE id = ?"), {o.eshopId}).toString();
    if (name.isEmpty())
        throw Error(T("eshops.unknown"));
    r.title = T("report.statementFor").arg(name);
    const EshopStatement st = m_eshops.statement(o.eshopId, o.period.from, o.period.to);
    ReportTable t;
    t.keepOrder = true;
    t.columns << T("report.date") << T("report.document") << T("report.what") << T("report.amount")
              << T("report.owedColumn");
    t.addRow({dateCell(o.period.from), blankCell(), textCell(T("report.openingOwed")), blankCell(ReportCell::Money),
              moneyCell(st.opening, h)},
             true);
    for (const EshopStatementRow &row : st.rows)
        t.addRow({dateCell(row.date), textCell(row.document), textCell(row.what), moneyCell(row.amount, h),
                  moneyCell(row.balance, h)});
    t.addRow({dateCell(o.period.to), blankCell(), textCell(T("report.closingOwed")), blankCell(ReportCell::Money),
              moneyCell(st.closing, h)},
             true);
    r.tables << t;
    ReportTable totals;
    totals.title = T("report.periodTotals");
    totals.columns << T("report.figure") << T("report.amount");
    totals.addRow({textCell(T("report.ordersAdded")), moneyCell(st.orders, h)});
    totals.addRow({textCell(T("report.returnsTookOff")), moneyCell(st.returns, h)});
    totals.addRow({textCell(T("report.paymentsSettled")), moneyCell(st.payments, h)});
    r.tables << totals;
    return r;
}

Report ReportService::courierStatement(const ReportOptions &o) const
{
    const Currency h = home();
    Report r;
    const Courier c = m_deliveries.courier(o.courierId);
    r.title = T("report.statementFor").arg(c.name);
    if (!c.company.trimmed().isEmpty())
        r.header << c.company.trimmed();
    if (!c.phone.trimmed().isEmpty())
        r.header << c.phone.trimmed();
    DeliveryFilter f;
    f.status = DeliveryFilter::All;
    f.courierId = c.id;
    f.from = o.period.from;
    f.to = o.period.to;
    ReportTable deliveries;
    deliveries.title = T("report.deliveriesTable");
    deliveries.columns << T("report.sale") << T("report.date") << T("report.customer") << T("report.status")
                       << T("report.finished") << T("report.courierFee") << T("report.collected")
                       << T("report.handedOver");
    qint64 fees = 0;
    qint64 collected = 0;
    qint64 handed = 0;
    QList<Delivery> list = m_deliveries.deliveries(f);
    std::reverse(list.begin(), list.end());
    for (const Delivery &d : list) {
        // A walk-in's delivery has no customer (FR-D2).
        deliveries.addRow({textCell(d.saleNumber), dateCell(d.saleDate),
                           textCell(d.customerId == 0 ? T("report.walkInCustomer") : d.customerName),
                           textCell(deliveryStatusName(d.status)), dateCell(d.finishedDate), moneyCell(d.courierFee, h),
                           moneyCell(d.collected, h), moneyCell(d.handedOver, h)});
        if (d.status == DeliveryStatus::Delivered || d.status == DeliveryStatus::Failed)
            fees += d.courierFee;
        collected += d.collected;
        handed += d.handedOver;
    }
    deliveries.addRow({textCell(T("report.total")), blankCell(), blankCell(), blankCell(), blankCell(),
                       moneyCell(fees, h), moneyCell(collected, h), moneyCell(handed, h)},
                      true);
    r.tables << deliveries;
    // The cash goes into a drawer of any currency (FR-C10): what it settles is in the home currency.
    QMap<QString, Currency> currencies;
    auto currencyOf = [&](const QString &code) {
        if (code.isEmpty())
            return h;
        if (!currencies.contains(code))
            currencies.insert(code, m_currencies.currency(code));
        return currencies.value(code);
    };
    ReportTable handovers;
    handovers.title = T("report.handovers");
    handovers.columns << T("report.document") << T("report.date") << T("report.collected") << T("report.feesKept")
                      << T("report.handedOver") << T("report.account") << T("report.intoDrawer") << T("report.status");
    for (const Handover &ho : m_deliveries.handovers(c.id, o.period.from, o.period.to)) {
        const Currency in = currencyOf(ho.accountCurrency);
        handovers.addRow({textCell(ho.number), dateCell(ho.date), moneyCell(ho.collected, h), moneyCell(ho.feeTaken, h),
                          moneyCell(ho.handedIn(), h), textCell(ho.accountName),
                          moneyCell(ho.accountAmount, in, in.code == h.code),
                          textCell(ho.reversed ? T("report.reversed") : QString())});
    }
    r.tables << handovers;
    // What the shop paid the courier for their fees (FR-D5).
    ReportTable payments;
    payments.title = T("report.courierPayments");
    payments.columns << T("report.document") << T("report.date") << T("report.paid") << T("report.account")
                     << T("report.fromAccount") << T("report.status");
    for (const CourierPayment &p : m_deliveries.courierPayments(c.id, o.period.from, o.period.to)) {
        const Currency from = currencyOf(p.accountCurrency);
        payments.addRow({textCell(p.number), dateCell(p.date), moneyCell(p.amount, h), textCell(p.accountName),
                         moneyCell(p.accountAmount, from, from.code == h.code),
                         textCell(p.reversed ? T("report.reversed") : QString())});
    }
    r.tables << payments;
    r.notes << T("report.heldNowNote").arg(formatMoney(c.held, h));
    r.notes << T("report.feesOwedNote").arg(formatMoney(c.feesOwed, h));
    return r;
}

Report ReportService::accountHistory(const ReportOptions &o) const
{
    Report r;
    const MoneyAccount a = m_money.account(o.accountId);
    const Currency c = m_currencies.currency(a.currency);
    const bool isHome = c.code == home().code;
    r.title = T("report.historyOf").arg(a.name);
    const qint64 opening = (a.openingDate < o.period.from ? a.openingBalance : 0)
                           + m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(amount), 0) FROM account_entries WHERE "
                                                           "account_id = ? AND entry_date < ?"),
                                            {a.id, toStoredDate(o.period.from)});
    ReportTable t;
    t.keepOrder = true;
    t.columns << T("report.date") << T("report.document") << T("report.what") << T("report.note") << T("report.amount")
              << T("report.balance");
    t.addRow({dateCell(o.period.from), blankCell(), textCell(T("report.openingBalance")), blankCell(),
              blankCell(ReportCell::Money), moneyCell(opening, c, isHome)},
             true);
    qint64 balance = opening;
    qint64 in = 0;
    qint64 out = 0;
    if (o.period.contains(a.openingDate) && a.openingBalance != 0) {
        balance += a.openingBalance;
        in += a.openingBalance;
        t.addRow({dateCell(a.openingDate), blankCell(), textCell(T("report.accountOpened")), blankCell(),
                  moneyCell(a.openingBalance, c, isHome), moneyCell(balance, c, isHome)});
    }
    QList<AccountEntry> entries = m_money.entries(a.id, o.period.from, o.period.to);
    std::stable_sort(entries.begin(), entries.end(), [](const AccountEntry &x, const AccountEntry &y) {
        return x.date != y.date ? x.date < y.date : x.id < y.id;
    });
    for (const AccountEntry &e : entries) {
        balance += e.amount;
        if (e.amount > 0)
            in += e.amount;
        else
            out += e.amount;
        t.addRow({dateCell(e.date), textCell(e.documentNumber), textCell(entryKindName(e.kind)), textCell(e.note),
                  moneyCell(e.amount, c, isHome), moneyCell(balance, c, isHome)});
    }
    t.addRow({dateCell(o.period.to), blankCell(), textCell(T("report.closingBalance")), blankCell(),
              blankCell(ReportCell::Money), moneyCell(balance, c, isHome)},
             true);
    r.tables << t;
    r.notes << T("report.inOut").arg(formatMoneyCode(in, c), formatMoneyCode(-out, c));
    return r;
}

// --- Purchase order ----------------------------------------------------------------------------------------------

Report ReportService::purchaseOrder(qint64 orderId) const
{
    m_accounts.requireAdmin();
    const Currency h = home();
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT o.number, o.order_date, o.expected_date, o.currency_code, o.note, "
                                           "o.supplier_id, s.name, s.contact, s.phone, s.email, s.address FROM "
                                           "purchase_orders o JOIN suppliers s ON s.id = o.supplier_id WHERE o.id = ?"),
                            {orderId});
    if (!q.next())
        throw Error(T("purchases.unknownOrder"));
    Report r;
    r.title = T("report.purchaseOrderTitle").arg(q.value(0).toString());
    r.subtitle = T("report.orderDate").arg(q.value(1).toString());
    r.header << T("report.orderTo").arg(q.value(6).toString());
    for (int i = 7; i <= 10; ++i) {
        if (!q.value(i).toString().trimmed().isEmpty())
            r.header << q.value(i).toString().trimmed();
    }
    if (!q.value(2).toString().isEmpty())
        r.header << T("report.expectedBy").arg(q.value(2).toString());
    const QString note = q.value(4).toString().trimmed();
    const qint64 supplierId = q.value(5).toLongLong();
    const Currency c = m_currencies.currency(q.value(3).toString());
    const bool isHome = c.code == h.code;
    ReportTable t;
    t.columns << T("report.line") << T("report.theirCode") << T("report.product") << T("report.packs")
              << T("report.pack") << T("report.packPrice") << T("report.quantity") << T("report.lineTotal");
    q = m_db.exec(QStringLiteral("SELECT l.line_no, coalesce(si.supplier_code, ''), p.code, coalesce(nullif(si.supplier_name, ''), "
                                 "p.name), l.packs, l.pack_size, coalesce(si.pack_name, ''), l.pack_price, l.quantity, "
                                 "u.symbol FROM purchase_order_lines l JOIN products p ON p.id = l.product_id JOIN units "
                                 "u ON u.id = p.unit_id LEFT JOIN supplier_items si ON si.supplier_id = ? AND "
                                 "si.product_id = l.product_id AND si.pack_size = l.pack_size WHERE l.order_id = ? "
                                 "ORDER BY l.line_no"),
                  {supplierId, orderId});
    qint64 total = 0;
    while (q.next()) {
        const qint64 packs = q.value(4).toLongLong();
        const qint64 lineTotal = mulDiv(q.value(7).toLongLong(), packs, kQuantityOne);
        const QString packName = q.value(6).toString().trimmed();
        const QString pack = packName.isEmpty()
                                 ? T("report.packOf").arg(formatQuantity(q.value(5).toLongLong()), q.value(9).toString())
                                 : T("report.namedPack").arg(packName, formatQuantity(q.value(5).toLongLong()),
                                                              q.value(9).toString());
        t.addRow({countCell(q.value(0).toLongLong()), textCell(q.value(1).toString()),
                  textCell(productLine(q.value(2).toString(), q.value(3).toString())), quantityCell(packs), textCell(pack),
                  moneyCell(q.value(7).toLongLong(), c, isHome), quantityCell(q.value(8).toLongLong(), q.value(9).toString()),
                  moneyCell(lineTotal, c, isHome)});
        total += lineTotal;
    }
    t.addRow({blankCell(ReportCell::Count), blankCell(), textCell(T("report.total")), blankCell(ReportCell::Quantity),
              blankCell(), blankCell(ReportCell::Money), blankCell(ReportCell::Quantity), moneyCell(total, c, isHome)},
             true);
    r.tables << t;
    if (!note.isEmpty())
        r.notes << note;
    return r;
}

} // namespace sm

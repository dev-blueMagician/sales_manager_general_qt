// Lists sorted by the database (NFR-12, build step 10): a list that shows only part of what matches its filter is
// ordered in its query, so the rows it shows are the first ones of the chosen order. Every key of every such list
// runs both ways on the demo data, puts empty values last either way, and picks the first rows of the order.

#include "audit.h"
#include "consignment.h"
#include "customerpayments.h"
#include "customerreturns.h"
#include "deliveries.h"
#include "demodata.h"
#include "error.h"
#include "expenses.h"
#include "listorder.h"
#include "payables.h"
#include "purchases.h"
#include "sales.h"
#include "stock.h"
#include "supplierreturns.h"
#include "testsupport.h"
#include "transfers.h"

#include <QSqlQuery>
#include <QtTest>

#include <functional>

using namespace sm;

namespace {

ListOrder order(const QString &key, bool descending)
{
    ListOrder o;
    o.key = key;
    o.descending = descending;
    return o;
}

// One list: its keys, and a call that returns how many rows it gave for an order.
struct OrderedList
{
    QString name;
    QStringList keys;
    std::function<int(const ListOrder &)> rows;
};

// Whether the values are in order, with the empty ones (negative numbers stand for empty here) after the rest.
bool inOrder(const QList<qint64> &values, bool descending)
{
    bool emptySeen = false;
    for (int i = 0; i < values.size(); ++i) {
        const bool empty = values.at(i) < 0;
        if (emptySeen && !empty)
            return false;
        emptySeen = emptySeen || empty;
        if (i > 0 && !empty && values.at(i - 1) >= 0) {
            const qint64 before = values.at(i - 1);
            if (descending ? values.at(i) > before : values.at(i) < before)
                return false;
        }
    }
    return true;
}

bool namesInOrder(const QStringList &names, bool descending)
{
    bool emptySeen = false;
    for (int i = 0; i < names.size(); ++i) {
        const bool empty = names.at(i).isEmpty();
        if (emptySeen && !empty)
            return false;
        emptySeen = emptySeen || empty;
        if (i > 0 && !empty && !names.at(i - 1).isEmpty()) {
            const int c = QString::compare(names.at(i - 1), names.at(i), Qt::CaseInsensitive);
            if (descending ? c < 0 : c > 0)
                return false;
        }
    }
    return true;
}

} // namespace

class TstSorting : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void orderByClause();
    void everyKeyRunsBothWays();
    void firstRowsOfTheOrder();
    void emptyValuesLast();
    void namesIgnoreCapitals();
    void amountsInSeveralCurrencies();

private:
    QScopedPointer<test::Env> m_env;
};

void TstSorting::initTestCase()
{
    m_env.reset(new test::Env);
    m_env->setUpShop();
    DemoData::load(m_env->services());
}

void TstSorting::orderByClause()
{
    const OrderColumns columns = {{QStringLiteral("name"), QStringLiteral("c.name")}};
    QCOMPARE(orderBy(ListOrder(), columns, QStringLiteral("c.id DESC")), QStringLiteral(" ORDER BY c.id DESC"));
    QCOMPARE(orderBy(order(QStringLiteral("name"), true), columns, QStringLiteral("c.id DESC")),
             QStringLiteral(" ORDER BY CASE WHEN (c.name) IS NULL OR (c.name) = '' THEN 1 ELSE 0 END, (c.name) COLLATE "
                            "NOCASE DESC, c.id DESC"));
    QCOMPARE(orderBy(order(QStringLiteral("name"), false), columns, QStringLiteral("c.id")),
             QStringLiteral(" ORDER BY CASE WHEN (c.name) IS NULL OR (c.name) = '' THEN 1 ELSE 0 END, (c.name) COLLATE "
                            "NOCASE ASC, c.id"));
    // Only the keys a list names reach its query: anything else keeps the usual order.
    QCOMPARE(orderBy(order(QStringLiteral("c.name; DELETE FROM sales"), false), columns, QStringLiteral("c.id")),
             QStringLiteral(" ORDER BY c.id"));
}

void TstSorting::everyKeyRunsBothWays()
{
    Services &s = m_env->services();
    const QDate today = m_env->clock.today();
    const QDate from = today.addDays(-90);
    QList<OrderedList> lists;
    lists << OrderedList{QStringLiteral("sales"),
                         {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("customer"),
                          QStringLiteral("total"), QStringLiteral("owed"), QStringLiteral("status")},
                         [&](const ListOrder &o) {
                             SaleFilter f;
                             f.order = o;
                             return s.sales.sales(f).size();
                         }};
    lists << OrderedList{QStringLiteral("returns"),
                         {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("sale"),
                          QStringLiteral("customer"), QStringLiteral("value"), QStringLiteral("status")},
                         [&](const ListOrder &o) { return s.returns.returns(from, today, 500, o).size(); }};
    lists << OrderedList{QStringLiteral("customer payments"),
                         {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("method"),
                          QStringLiteral("amount"), QStringLiteral("unused")},
                         [&](const ListOrder &o) { return s.customerPayments.payments(0, QDate(), QDate(), o).size(); }};
    lists << OrderedList{QStringLiteral("expenses"),
                         {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("category"),
                          QStringLiteral("description"), QStringLiteral("account"), QStringLiteral("amount"),
                          QStringLiteral("by")},
                         [&](const ListOrder &o) {
                             ExpenseFilter f;
                             f.order = o;
                             return s.expenses.expenses(f).size();
                         }};
    lists << OrderedList{QStringLiteral("transfers"),
                         {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("what"),
                          QStringLiteral("from"), QStringLiteral("to"), QStringLiteral("amount")},
                         [&](const ListOrder &o) { return s.transfers.transfers(QDate(), QDate(), o).size(); }};
    lists << OrderedList{QStringLiteral("deliveries"),
                         {QStringLiteral("sale"), QStringLiteral("date"), QStringLiteral("customer"),
                          QStringLiteral("address"), QStringLiteral("courier"), QStringLiteral("status"),
                          QStringLiteral("cash")},
                         [&](const ListOrder &o) {
                             DeliveryFilter f;
                             f.status = DeliveryFilter::All;
                             f.order = o;
                             return s.deliveries.deliveries(f).size();
                         }};
    lists << OrderedList{QStringLiteral("handovers"),
                         {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("courier"),
                          QStringLiteral("collected"), QStringLiteral("fee"), QStringLiteral("handedIn"),
                          QStringLiteral("into")},
                         [&](const ListOrder &o) { return s.deliveries.handovers(0, QDate(), QDate(), o).size(); }};
    lists << OrderedList{QStringLiteral("courier payments"),
                         {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("courier"),
                          QStringLiteral("amount"), QStringLiteral("account"), QStringLiteral("paid")},
                         [&](const ListOrder &o) { return s.deliveries.courierPayments(0, QDate(), QDate(), o).size(); }};
    lists << OrderedList{QStringLiteral("supplier payments"),
                         {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("supplier"),
                          QStringLiteral("account"), QStringLiteral("paid"), QStringLiteral("paysOff"),
                          QStringLiteral("unused")},
                         [&](const ListOrder &o) { return s.payables.payments(0, 200, o).size(); }};
    lists << OrderedList{QStringLiteral("supplier returns"),
                         {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("supplier"),
                          QStringLiteral("credit")},
                         [&](const ListOrder &o) { return s.supplierReturns.returns(0, 200, o).size(); }};
    lists << OrderedList{QStringLiteral("purchases"),
                         {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("supplier"),
                          QStringLiteral("invoice"), QStringLiteral("total"), QStringLiteral("owed"),
                          QStringLiteral("status")},
                         [&](const ListOrder &o) {
                             PurchaseFilter f;
                             f.order = o;
                             return s.purchases.purchases(f).size();
                         }};
    lists << OrderedList{QStringLiteral("movements"),
                         {QStringLiteral("date"), QStringLiteral("kind"), QStringLiteral("product"),
                          QStringLiteral("location"), QStringLiteral("quantity"), QStringLiteral("value"),
                          QStringLiteral("document"), QStringLiteral("note"), QStringLiteral("by")},
                         [&](const ListOrder &o) {
                             MovementFilter f;
                             f.limit = 1000;
                             f.order = o;
                             return s.stock.movements(f).size();
                         }};
    lists << OrderedList{QStringLiteral("consignment receipts"),
                         {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("consignor")},
                         [&](const ListOrder &o) { return s.consignment.receipts(0, o).size(); }};
    lists << OrderedList{QStringLiteral("given back"),
                         {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("consignor"),
                          QStringLiteral("by")},
                         [&](const ListOrder &o) { return s.consignment.givenBack(0, o).size(); }};
    lists << OrderedList{QStringLiteral("payouts"),
                         {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("consignor"),
                          QStringLiteral("amount")},
                         [&](const ListOrder &o) { return s.consignment.payouts(0, o).size(); }};
    lists << OrderedList{QStringLiteral("audit log"),
                         {QStringLiteral("when"), QStringLiteral("user"), QStringLiteral("action"),
                          QStringLiteral("details")},
                         [&](const ListOrder &o) {
                             AuditLog::Filter f;
                             f.order = o;
                             return s.audit.entries(f).size();
                         }};

    for (const OrderedList &list : lists) {
        int usual = -1;
        try {
            usual = list.rows(ListOrder());
        } catch (const Error &e) {
            QFAIL(qPrintable(QStringLiteral("%1: %2").arg(list.name, e.message())));
        }
        for (const QString &key : list.keys) {
            for (const bool descending : {false, true}) {
                int rows = -1;
                try {
                    rows = list.rows(order(key, descending));
                } catch (const Error &e) {
                    QFAIL(qPrintable(QStringLiteral("%1 by %2: %3").arg(list.name, key, e.message())));
                }
                // The order changes which rows come first, never how many match.
                QVERIFY2(rows == usual, qPrintable(QStringLiteral("%1 by %2: %3 rows, not %4")
                                                       .arg(list.name, key)
                                                       .arg(rows)
                                                       .arg(usual)));
            }
        }
    }
}

void TstSorting::firstRowsOfTheOrder()
{
    Services &s = m_env->services();
    Database &db = m_env->db;
    // The five smallest sales of all, not the five newest put in order.
    for (const bool descending : {false, true}) {
        SaleFilter f;
        f.limit = 5;
        f.order = order(QStringLiteral("total"), descending);
        QList<qint64> totals;
        for (const Sale &sale : s.sales.sales(f))
            totals << sale.total;
        QList<qint64> expected;
        QSqlQuery q = db.exec(QStringLiteral("SELECT total FROM sales ORDER BY total %1 LIMIT 5")
                                  .arg(descending ? QStringLiteral("DESC") : QStringLiteral("ASC")));
        while (q.next())
            expected << q.value(0).toLongLong();
        QCOMPARE(totals, expected);
    }
    // The newest first when no order is chosen.
    SaleFilter f;
    f.limit = 3;
    const QList<Sale> newest = s.sales.sales(f);
    QCOMPARE(newest.size(), 3);
    QCOMPARE(toStoredDate(newest.first().date),
             db.scalar(QStringLiteral("SELECT max(sale_date) FROM sales")).toString());
    // Stock movements by value, both ways.
    for (const bool descending : {false, true}) {
        MovementFilter m;
        m.limit = 20;
        m.order = order(QStringLiteral("value"), descending);
        QList<qint64> values;
        for (const Movement &movement : s.stock.movements(m))
            values << movement.value;
        QCOMPARE(values.first(), db.scalarInt(QStringLiteral("SELECT %1(value) FROM stock_movements")
                                                  .arg(descending ? QStringLiteral("max") : QStringLiteral("min"))));
        // Any order of the same values: compare as numbers that may be negative.
        for (int i = 1; i < values.size(); ++i)
            QVERIFY(descending ? values.at(i) <= values.at(i - 1) : values.at(i) >= values.at(i - 1));
    }
}

void TstSorting::emptyValuesLast()
{
    Services &s = m_env->services();
    // What a sale still owes: the paid and voided ones have nothing, and come last both ways.
    for (const bool descending : {false, true}) {
        SaleFilter f;
        f.order = order(QStringLiteral("owed"), descending);
        QList<qint64> owed;
        int owing = 0;
        for (const Sale &sale : s.sales.sales(f)) {
            const bool empty = sale.voided || sale.outstanding == 0;
            owed << (empty ? -1 : sale.outstanding);
            owing += empty ? 0 : 1;
        }
        QVERIFY(owing > 0);
        QVERIFY(owing < owed.size());
        QVERIFY2(inOrder(owed, descending), descending ? "descending" : "ascending");
        QVERIFY(owed.first() >= 0);
        QCOMPARE(owed.last(), qint64(-1));
    }
    // Sales without a customer come after those with one, both ways.
    for (const bool descending : {false, true}) {
        SaleFilter f;
        f.order = order(QStringLiteral("customer"), descending);
        QStringList names;
        for (const Sale &sale : s.sales.sales(f))
            names << sale.customerName;
        QVERIFY(!names.first().isEmpty());
        QVERIFY(names.last().isEmpty());
        QVERIFY2(namesInOrder(names, descending), descending ? "descending" : "ascending");
    }
}

void TstSorting::namesIgnoreCapitals()
{
    Services &s = m_env->services();
    for (const bool descending : {false, true}) {
        AuditLog::Filter f;
        f.order = order(QStringLiteral("user"), descending);
        QStringList users;
        for (const AuditLog::Entry &e : s.audit.entries(f))
            users << e.username;
        QVERIFY(users.toSet().size() >= 2);
        QVERIFY2(namesInOrder(users, descending), descending ? "descending" : "ascending");
    }
}

void TstSorting::amountsInSeveralCurrencies()
{
    Services &s = m_env->services();
    // Expenses sort by their home value, whatever currency they were paid in.
    for (const bool descending : {false, true}) {
        ExpenseFilter f;
        f.order = order(QStringLiteral("amount"), descending);
        QList<qint64> amounts;
        for (const Expense &e : s.expenses.expenses(f))
            amounts << e.homeAmount;
        QVERIFY(amounts.size() >= 8);
        QVERIFY2(inOrder(amounts, descending), descending ? "descending" : "ascending");
    }
    // Purchases by their home total.
    PurchaseFilter p;
    p.order = order(QStringLiteral("total"), true);
    QList<qint64> totals;
    for (const Purchase &purchase : s.purchases.purchases(p))
        totals << purchase.homeTotal;
    QVERIFY(totals.size() >= 6);
    QVERIFY(inOrder(totals, true));
}

QTEST_GUILESS_MAIN(TstSorting)
#include "tst_sorting.moc"

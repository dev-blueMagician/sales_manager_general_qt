#include "supplierreturns.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "currencies.h"
#include "damage.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "lists.h"
#include "moneyaccounts.h"
#include "payables.h"
#include "products.h"
#include "quantity.h"
#include "stock.h"
#include "suppliers.h"
#include "texts.h"

#include <QHash>
#include <QSqlQuery>

namespace sm {

SupplierReturnService::SupplierReturnService(Database &db, AuditLog &audit, AccountService &accounts,
                                             CurrencyService &currencies, ListService &lists, ProductService &products,
                                             StockService &stock, DamageService &damage, MoneyService &money,
                                             SupplierService &suppliers, PayablesService &payables, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_currencies(currencies)
    , m_lists(lists)
    , m_products(products)
    , m_stock(stock)
    , m_damage(damage)
    , m_money(money)
    , m_suppliers(suppliers)
    , m_payables(payables)
    , m_clock(clock)
{
}

QList<ReturnableLine> SupplierReturnService::returnable(qint64 purchaseId) const
{
    QList<ReturnableLine> list;
    QSqlQuery q = m_db.exec(
        QStringLiteral("SELECT l.id, l.product_id, p.name, u.symbol, u.decimals, l.quantity, l.net_total, "
                       "coalesce((SELECT sum(x.quantity) FROM supplier_return_lines x JOIN supplier_returns r ON "
                       "r.id = x.return_id WHERE x.purchase_line_id = l.id AND r.status = 'posted'), 0) "
                       "FROM purchase_lines l JOIN products p ON p.id = l.product_id JOIN units u ON u.id = p.unit_id "
                       "WHERE l.purchase_id = ? ORDER BY l.line_no"),
        {purchaseId});
    while (q.next()) {
        ReturnableLine r;
        r.purchaseLineId = q.value(0).toLongLong();
        r.productId = q.value(1).toLongLong();
        r.productName = q.value(2).toString();
        r.unitSymbol = q.value(3).toString();
        r.unitDecimals = q.value(4).toInt();
        r.bought = q.value(5).toLongLong();
        r.netTotal = q.value(6).toLongLong();
        r.returned = q.value(7).toLongLong();
        list.append(r);
    }
    return list;
}

qint64 SupplierReturnService::defaultCredit(qint64 purchaseLineId, qint64 quantity) const
{
    QSqlQuery q = m_db.exec(
        QStringLiteral("SELECT l.quantity, l.net_total, "
                       "coalesce((SELECT sum(x.quantity) FROM supplier_return_lines x JOIN supplier_returns r ON "
                       "r.id = x.return_id WHERE x.purchase_line_id = l.id AND r.status = 'posted'), 0), "
                       "coalesce((SELECT sum(x.credit) FROM supplier_return_lines x JOIN supplier_returns r ON "
                       "r.id = x.return_id WHERE x.purchase_line_id = l.id AND r.status = 'posted'), 0) "
                       "FROM purchase_lines l WHERE l.id = ?"),
        {purchaseLineId});
    if (!q.next())
        return 0;
    const qint64 bought = q.value(0).toLongLong();
    const qint64 net = q.value(1).toLongLong();
    const qint64 returned = q.value(2).toLongLong();
    const qint64 credited = q.value(3).toLongLong();
    // The rest of the line takes exactly what is left of its cost, so a full return credits the whole line.
    if (quantity >= bought - returned)
        return net - credited;
    return mulDiv(quantity, net, bought);
}

qint64 SupplierReturnService::post(const SupplierReturnInput &input)
{
    m_accounts.requireAdmin();
    const Supplier s = m_suppliers.supplier(input.supplierId);
    const QDate date = input.date.isValid() ? input.date : m_clock.today();
    m_stock.checkDate(date);
    if (input.reasonId == 0 || !m_lists.itemIsOfKind(input.reasonId, ListKind::SupplierReturnReason))
        throw Error(T("stock.reasonMissing"), QStringLiteral("reason"));
    if (input.lines.isEmpty())
        throw Error(T("purchases.noLines"), QStringLiteral("lines"));

    QString currency;
    qint64 rate = 0;
    if (input.purchaseId != 0) {
        QSqlQuery q = m_db.exec(QStringLiteral("SELECT supplier_id, status, currency_code, rate, number FROM purchases "
                                               "WHERE id = ?"),
                                {input.purchaseId});
        if (!q.next())
            throw Error(T("purchases.unknown"));
        if (q.value(0).toLongLong() != input.supplierId)
            throw Error(T("returns.otherSupplier"), QStringLiteral("purchase"));
        if (q.value(1).toString() != QLatin1String("posted"))
            throw Error(T("returns.purchaseReversed").arg(q.value(4).toString()), QStringLiteral("purchase"));
        currency = q.value(2).toString();
        // The credit is worth in the home currency what the goods cost: at the purchase's rate.
        rate = q.value(3).toLongLong();
    } else {
        currency = input.currency.isEmpty() ? s.currency : input.currency;
        rate = m_currencies.rateFor(currency, date);
    }
    const Currency cur = m_currencies.currency(currency);
    const Currency home = m_currencies.home();

    // Check the lines and work out each one's credit.
    struct Planned
    {
        SupplierReturnLineInput in;
        qint64 credit;
    };
    QList<Planned> planned;
    QHash<qint64, qint64> perLine;
    const QList<ReturnableLine> returnableLines =
        input.purchaseId != 0 ? returnable(input.purchaseId) : QList<ReturnableLine>();
    qint64 totalCredit = 0;
    for (SupplierReturnLineInput l : input.lines) {
        if (l.purchaseLineId != 0) {
            const ReturnableLine *r = nullptr;
            for (const ReturnableLine &x : returnableLines) {
                if (x.purchaseLineId == l.purchaseLineId)
                    r = &x;
            }
            if (!r)
                throw Error(T("purchases.lineNotOnOrder"), QStringLiteral("lines"));
            l.productId = r->productId;
            perLine[l.purchaseLineId] += l.quantity;
            if (perLine.value(l.purchaseLineId) > r->left())
                throw Error(T("returns.moreThanBought")
                                .arg(r->productName, formatQuantity(r->left()), r->unitSymbol),
                            QStringLiteral("lines"));
        } else if (input.purchaseId != 0) {
            throw Error(T("returns.chooseLine"), QStringLiteral("lines"));
        }
        m_stock.checkQuantity(l.productId, l.quantity);
        if (l.damageReportId != 0) {
            const DamageReport d = m_damage.damageReport(l.damageReportId);
            if (d.productId != l.productId)
                throw Error(T("returns.damageOtherProduct").arg(d.number), QStringLiteral("lines"));
            if (l.quantity > d.quantityLeft)
                throw Error(T("damage.notEnoughLeft").arg(d.number, formatQuantity(d.quantityLeft), d.unitSymbol),
                            QStringLiteral("lines"));
            l.locationId = m_lists.damagedLocation();
        }
        if (l.locationId == 0)
            l.locationId = m_lists.shopLocation();
        qint64 credit = l.credit;
        if (credit < 0) {
            if (l.purchaseLineId == 0)
                throw Error(T("returns.creditMissing"), QStringLiteral("lines"));
            credit = defaultCredit(l.purchaseLineId, perLine.value(l.purchaseLineId)) -
                     (perLine.value(l.purchaseLineId) == l.quantity
                          ? 0
                          : defaultCredit(l.purchaseLineId, perLine.value(l.purchaseLineId) - l.quantity));
        }
        totalCredit += credit;
        planned.append({l, credit});
    }
    const qint64 homeCredit = toHome(totalCredit, cur.decimals, rate, home.decimals);

    qint64 refundAmount = 0;
    if (input.settlement == ReturnSettlement::Refund) {
        // A refund is for goods already paid for; while the purchase still owes, the credit note takes it off.
        if (input.purchaseId != 0 && m_payables.outstanding(input.purchaseId) > 0)
            throw Error(T("returns.refundWhileOwed"), QStringLiteral("settlement"));
        const MoneyAccount account = m_money.account(input.refundAccountId);
        if (!account.active)
            throw Error(T("paymentMethods.accountInactive").arg(account.name), QStringLiteral("refundAccount"));
        if (account.currency == currency) {
            refundAmount = totalCredit;
        } else if (input.refundAmount > 0) {
            refundAmount = input.refundAmount;
        } else {
            const Currency accountCurrency = m_currencies.currency(account.currency);
            refundAmount = fromHome(homeCredit, home.decimals, m_currencies.rateFor(account.currency, date),
                                    accountCurrency.decimals);
        }
    }

    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("RS"), date.year());
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO supplier_returns (number, supplier_id, purchase_id, return_date, currency_code, rate, "
                       "reason_id, note, credit, home_credit, settlement, refund_account_id, refund_amount, created_at, "
                       "created_by) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, input.supplierId, input.purchaseId == 0 ? QVariant() : QVariant(input.purchaseId), toStoredDate(date),
         currency, rate, input.reasonId, input.note.trimmed(), totalCredit, homeCredit,
         input.settlement == ReturnSettlement::Refund ? QStringLiteral("refund") : QStringLiteral("credit"),
         input.settlement == ReturnSettlement::Refund ? QVariant(input.refundAccountId) : QVariant(),
         input.settlement == ReturnSettlement::Refund ? QVariant(refundAmount) : QVariant(),
         toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
    for (const Planned &p : planned) {
        qint64 value = 0;
        const qint64 movement = m_stock.issue(p.in.productId, p.in.locationId, date, MovementKind::SupplierReturn,
                                              p.in.quantity, QStringLiteral("supplierReturn"), id, false, &value,
                                              input.reasonId);
        m_db.exec(QStringLiteral("INSERT INTO supplier_return_lines (return_id, purchase_line_id, product_id, location_id, "
                                 "damage_report_id, quantity, credit, stock_value, movement_id) "
                                 "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                  {id, p.in.purchaseLineId == 0 ? QVariant() : QVariant(p.in.purchaseLineId), p.in.productId,
                   p.in.locationId, p.in.damageReportId == 0 ? QVariant() : QVariant(p.in.damageReportId),
                   p.in.quantity, p.credit, value, movement});
        if (p.in.damageReportId != 0)
            m_damage.take(p.in.damageReportId, p.in.quantity, DamageStatus::Returned);
    }
    if (input.settlement == ReturnSettlement::CreditNote) {
        // The credit takes off what its purchase still owes; the rest is credit with the supplier (FR-F1).
        if (input.purchaseId != 0) {
            const qint64 onPurchase = qMin(totalCredit, m_payables.outstanding(input.purchaseId));
            m_payables.allocate(QStringLiteral("return"), id, input.purchaseId, onPurchase, date);
        }
        m_payables.applyCredit(input.supplierId, currency, date);
    } else {
        m_payables.allocate(QStringLiteral("return"), id, 0, totalCredit, date);
        NewAccountEntry e;
        e.accountId = input.refundAccountId;
        e.date = date;
        e.amount = refundAmount;
        e.kind = QStringLiteral("supplierRefund");
        e.documentType = QStringLiteral("supplierReturn");
        e.documentId = id;
        e.note = s.name;
        const qint64 entry = m_money.addEntry(e);
        m_db.exec(QStringLiteral("UPDATE supplier_returns SET refund_entry_id = ? WHERE id = ?"), {entry, id});
    }
    m_audit.record(QStringLiteral("supplierReturnPosted"), T("auditDetails.supplierReturn")
                                                               .arg(number, s.name, formatMoneyCode(totalCredit, cur)));
    tx.commit();
    return id;
}

void SupplierReturnService::reverse(qint64 id, const QString &reason)
{
    m_accounts.requireAdmin();
    const SupplierReturn r = supplierReturn(id);
    if (r.reversed)
        throw Error(T("purchases.alreadyReversed").arg(r.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("stock.reverseReasonMissing"), QStringLiteral("reason"));
    const QDate today = m_clock.today();
    const QString note = reason.trimmed();
    Transaction tx(m_db);
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT movement_id, damage_report_id, quantity FROM supplier_return_lines "
                                           "WHERE return_id = ?"),
                            {id});
    QList<QVariantList> lines;
    while (q.next())
        lines.append({q.value(0), q.value(1), q.value(2)});
    for (const QVariantList &l : lines) {
        // The goods come back to where they left from, at the value they left at.
        m_stock.reverse(l.at(0).toLongLong(), today, note);
        if (!l.at(1).isNull())
            m_db.exec(QStringLiteral("UPDATE damage_reports SET quantity_left = quantity_left + ?, status = 'toReturn' "
                                     "WHERE id = ?"),
                      {l.at(2), l.at(1)});
    }
    m_payables.unallocateSource(QStringLiteral("return"), id, today);
    const QVariant refundEntry =
        m_db.scalar(QStringLiteral("SELECT refund_entry_id FROM supplier_returns WHERE id = ?"), {id});
    if (refundEntry.isValid() && !refundEntry.isNull())
        m_money.reverseEntry(refundEntry.toLongLong(), today, note);
    m_db.exec(QStringLiteral("UPDATE supplier_returns SET status = 'reversed', reversed_at = ?, reversed_by = ?, "
                             "reverse_reason = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, note, id});
    m_payables.applyCredit(r.supplierId, r.currency, today);
    m_audit.record(QStringLiteral("supplierReturnReversed"), QStringLiteral("%1: %2").arg(r.number, note));
    tx.commit();
}

QList<SupplierReturn> SupplierReturnService::returns(qint64 supplierId, int limit, const ListOrder &order) const
{
    QString sql = QStringLiteral("SELECT r.id FROM supplier_returns r JOIN suppliers s ON s.id = r.supplier_id");
    QVariantList binds;
    if (supplierId != 0) {
        sql += QStringLiteral(" WHERE r.supplier_id = ?");
        binds << supplierId;
    }
    static const OrderColumns columns = {
        {QStringLiteral("number"), QStringLiteral("r.number")},
        {QStringLiteral("date"), QStringLiteral("r.return_date")},
        {QStringLiteral("supplier"), QStringLiteral("s.name")},
        {QStringLiteral("credit"), QStringLiteral("r.home_credit")}};
    sql += orderBy(order, columns, QStringLiteral("r.id DESC")) + QStringLiteral(" LIMIT %1").arg(limit);
    QList<qint64> ids;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        ids.append(q.value(0).toLongLong());
    QList<SupplierReturn> list;
    for (qint64 id : ids)
        list.append(supplierReturn(id));
    return list;
}

SupplierReturn SupplierReturnService::supplierReturn(qint64 id) const
{
    QSqlQuery q = m_db.exec(
        QStringLiteral("SELECT r.id, r.number, r.supplier_id, s.name, coalesce(r.purchase_id, 0), coalesce(p.number, ''), "
                       "r.return_date, r.currency_code, r.credit, r.home_credit, r.settlement, coalesce(i.name, ''), "
                       "r.note, r.status = 'reversed' FROM supplier_returns r JOIN suppliers s ON s.id = r.supplier_id "
                       "LEFT JOIN purchases p ON p.id = r.purchase_id LEFT JOIN list_items i ON i.id = r.reason_id "
                       "WHERE r.id = ?"),
        {id});
    if (!q.next())
        throw Error(T("returns.unknown"));
    SupplierReturn r;
    r.id = q.value(0).toLongLong();
    r.number = q.value(1).toString();
    r.supplierId = q.value(2).toLongLong();
    r.supplierName = q.value(3).toString();
    r.purchaseId = q.value(4).toLongLong();
    r.purchaseNumber = q.value(5).toString();
    r.date = fromStoredDate(q.value(6).toString());
    r.currency = q.value(7).toString();
    r.credit = q.value(8).toLongLong();
    r.homeCredit = q.value(9).toLongLong();
    r.settlement = q.value(10).toString() == QLatin1String("refund") ? ReturnSettlement::Refund
                                                                     : ReturnSettlement::CreditNote;
    r.reasonName = q.value(11).toString();
    r.note = q.value(12).toString();
    r.reversed = q.value(13).toInt() == 1;
    QSqlQuery l = m_db.exec(QStringLiteral("SELECT x.id, coalesce(x.purchase_line_id, 0), x.product_id, p.name, u.symbol, "
                                           "x.location_id, x.quantity, x.credit, x.stock_value FROM supplier_return_lines x "
                                           "JOIN products p ON p.id = x.product_id JOIN units u ON u.id = p.unit_id "
                                           "WHERE x.return_id = ? ORDER BY x.id"),
                            {id});
    while (l.next()) {
        SupplierReturnLine line;
        line.id = l.value(0).toLongLong();
        line.purchaseLineId = l.value(1).toLongLong();
        line.productId = l.value(2).toLongLong();
        line.productName = l.value(3).toString();
        line.unitSymbol = l.value(4).toString();
        line.locationId = l.value(5).toLongLong();
        line.quantity = l.value(6).toLongLong();
        line.credit = l.value(7).toLongLong();
        line.stockValue = l.value(8).toLongLong();
        r.lines.append(line);
    }
    return r;
}

} // namespace sm

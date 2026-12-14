#include "customerreturns.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "consignment.h"
#include "currencies.h"
#include "customers.h"
#include "damage.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "eshops.h"
#include "lists.h"
#include "money.h"
#include "moneyaccounts.h"
#include "products.h"
#include "quantity.h"
#include "settings.h"
#include "stock.h"
#include "texts.h"

#include <QHash>
#include <QSqlQuery>

namespace sm {

namespace {

const char *const kReturnColumns =
    "SELECT r.id, r.number, r.return_date, coalesce(r.sale_id, 0), coalesce(s.number, ''), coalesce(r.customer_id, 0), "
    "coalesce(c.name, ''), coalesce(c.phone, ''), coalesce(r.reason_id, 0), coalesce(li.name, ''), r.note, r.value, "
    "coalesce(r.exchange_sale_id, 0), coalesce(x.number, ''), r.status = 'voided', r.void_reason, coalesce(u.username, ''), "
    "r.created_at, r.delivery_fee, coalesce(d.id, 0) FROM customer_returns r LEFT JOIN sales s ON s.id = r.sale_id "
    "LEFT JOIN sales x ON x.id = r.exchange_sale_id LEFT JOIN customers c ON c.id = r.customer_id LEFT JOIN list_items "
    "li ON li.id = r.reason_id LEFT JOIN users u ON u.id = r.created_by LEFT JOIN deliveries d ON d.return_id = r.id";

CustomerReturn readReturn(const QSqlQuery &q)
{
    CustomerReturn r;
    r.id = q.value(0).toLongLong();
    r.number = q.value(1).toString();
    r.date = fromStoredDate(q.value(2).toString());
    r.saleId = q.value(3).toLongLong();
    r.saleNumber = q.value(4).toString();
    r.customerId = q.value(5).toLongLong();
    r.customerName = q.value(6).toString().isEmpty() ? q.value(7).toString() : q.value(6).toString();
    r.reasonId = q.value(8).toLongLong();
    r.reasonName = q.value(9).toString();
    r.note = q.value(10).toString();
    r.value = q.value(11).toLongLong();
    r.exchangeSaleId = q.value(12).toLongLong();
    r.exchangeSaleNumber = q.value(13).toString();
    r.voided = q.value(14).toInt() == 1;
    r.voidReason = q.value(15).toString();
    r.clerk = q.value(16).toString();
    r.createdAt = fromStoredTime(q.value(17).toString());
    r.deliveryFee = q.value(18).toLongLong();
    r.deliveryId = q.value(19).toLongLong();
    return r;
}

} // namespace

ReturnService::ReturnService(Database &db, AuditLog &audit, AccountService &accounts, ApprovalService &approvals,
                             SettingsService &settings, CurrencyService &currencies, ListService &lists,
                             ProductService &products, StockService &stock, DamageService &damage, MoneyService &money,
                             CustomerService &customers, ReceivablesService &receivables, SaleService &sales,
                             EshopService &eshops, ConsignmentService &consignment, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_approvals(approvals)
    , m_settings(settings)
    , m_currencies(currencies)
    , m_lists(lists)
    , m_products(products)
    , m_stock(stock)
    , m_damage(damage)
    , m_money(money)
    , m_customers(customers)
    , m_receivables(receivables)
    , m_sales(sales)
    , m_eshops(eshops)
    , m_consignment(consignment)
    , m_clock(clock)
{
}

int ReturnService::returnDays() const
{
    return int(m_settings.intValue(setting::kReturnDays, 14));
}

void ReturnService::setReturnDays(int days)
{
    m_accounts.requireAdmin();
    if (days < 0 || days > 3650)
        throw Error(T("settings.returnDaysInvalid"), QStringLiteral("returnDays"));
    Transaction tx(m_db);
    m_settings.setInt(setting::kReturnDays, days);
    m_audit.record(QStringLiteral("settingsChanged"), T("settings.returnDays"));
    tx.commit();
}

QList<Sale> ReturnService::findSales(const QString &text) const
{
    QList<Sale> found;
    const QString typed = text.trimmed();
    if (typed.isEmpty())
        return found;
    // A sale number, as scanned from the receipt.
    const qint64 byNumber = m_sales.findByNumber(typed);
    if (byNumber != 0) {
        found << m_sales.saleForReturn(byNumber);
        return found;
    }
    QList<qint64> ids;
    // A product's barcode or code: the recent sales with it.
    qint64 product = m_products.idForBarcode(typed);
    if (product == 0)
        product = m_products.idForCode(typed);
    if (product != 0) {
        QSqlQuery q = m_db.exec(QStringLiteral("SELECT DISTINCT s.id FROM sales s JOIN sale_lines l ON l.sale_id = s.id WHERE "
                                               "l.product_id = ? AND s.status = 'posted' ORDER BY s.id DESC LIMIT 50"),
                                {product});
        while (q.next())
            ids << q.value(0).toLongLong();
    } else {
        // A customer's name or phone: their recent sales.
        for (const Customer &c : m_customers.find(typed, 10)) {
            QSqlQuery q = m_db.exec(QStringLiteral("SELECT id FROM sales WHERE customer_id = ? AND status = 'posted' ORDER BY "
                                                   "id DESC LIMIT 20"),
                                    {c.id});
            while (q.next())
                ids << q.value(0).toLongLong();
        }
    }
    for (qint64 id : ids)
        found << m_sales.saleForReturn(id);
    return found;
}

QList<SaleReturnableLine> ReturnService::returnable(qint64 saleId) const
{
    QList<SaleReturnableLine> list;
    const Sale s = m_sales.saleForReturn(saleId);
    if (s.voided)
        return list;
    for (const SaleLine &l : s.lines) {
        SaleReturnableLine r;
        r.line = l;
        r.quantityLeft = l.quantity - l.returnedQuantity;
        r.valueLeft = l.netTotal - l.returnedValue;
        list.append(r);
    }
    return list;
}

CustomerReturn ReturnService::preview(const ReturnInput &input) const
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    const bool admin = m_accounts.isAdmin();
    const QDate today = m_clock.today();
    CustomerReturn r;
    r.date = today;
    r.note = input.note.trimmed();
    if (input.lines.isEmpty())
        throw Error(T("customerReturns.noLines"), QStringLiteral("lines"));
    const bool delivery = input.deliveryId != 0;
    if (delivery && input.saleId == 0)
        throw Error(T("customerReturns.lineNotOnSale"), QStringLiteral("lines"));
    if (input.reasonId != 0 || !delivery) {
        if (input.reasonId == 0 || !m_lists.itemIsOfKind(input.reasonId, ListKind::ReturnReason))
            throw Error(T("customerReturns.reasonMissing"), QStringLiteral("reason"));
        r.reasonId = input.reasonId;
        r.reasonName = m_lists.itemName(input.reasonId);
    }

    Sale sale;
    if (input.saleId != 0) {
        sale = m_sales.saleForReturn(input.saleId);
        if (sale.voided)
            throw Error(T("customerReturns.saleVoided").arg(sale.number), QStringLiteral("sale"));
        r.saleId = sale.id;
        r.saleNumber = sale.number;
        r.customerId = sale.customerId;
        r.customerName = sale.customerName;
        // FR-D3: goods on their way come back only by the delivery failing or being cancelled.
        const bool open = sale.delivery.id != 0 && (sale.delivery.status == QLatin1String("waiting")
                                                    || sale.delivery.status == QLatin1String("out"));
        if (delivery) {
            if (!open || sale.delivery.id != input.deliveryId)
                throw Error(T("customerReturns.deliveryNotOpen").arg(sale.number));
            r.deliveryId = input.deliveryId;
            r.deliveryFee = sale.deliveryFee;
        } else if (open) {
            throw Error(T("customerReturns.deliveryOpen").arg(sale.number), QStringLiteral("sale"));
        }
        // FR-S13: after the return period a clerk needs approval.
        if (!delivery && !admin && sale.date.daysTo(today) > returnDays())
            r.needs << ApprovalNeed{QStringLiteral("lateReturn:%1").arg(sale.id),
                                    T("approvals.lateReturn").arg(sale.number).arg(sale.date.daysTo(today)).arg(returnDays())};
    } else if (input.customerId != 0) {
        const Customer c = m_customers.customer(input.customerId);
        r.customerId = c.id;
        r.customerName = c.displayName();
    }

    QHash<qint64, qint64> taken; // sale line → quantity on this return
    QStringList withoutSale;
    for (const ReturnLineInput &in : input.lines) {
        ReturnLine l;
        l.quantity = in.quantity;
        l.damaged = in.damaged;
        if (input.saleId != 0) {
            const SaleLine *line = nullptr;
            for (const SaleLine &sl : sale.lines) {
                if (sl.id == in.saleLineId)
                    line = &sl;
            }
            if (!line)
                throw Error(T("customerReturns.lineNotOnSale"), QStringLiteral("lines"));
            if (in.quantity <= 0 || !fitsDecimals(in.quantity, line->unitDecimals))
                throw Error(T("sales.quantityInvalid").arg(line->productName).arg(line->unitDecimals), QStringLiteral("lines"));
            const qint64 before = line->returnedQuantity + taken.value(line->id);
            const qint64 after = before + in.quantity;
            if (after > line->quantity)
                throw Error(T("customerReturns.moreThanLeft").arg(line->productName, formatQuantity(line->quantity - before),
                                                          line->unitSymbol),
                            QStringLiteral("lines"));
            taken[line->id] += in.quantity;
            l.saleLineId = line->id;
            l.productId = line->productId;
            l.productCode = line->productCode;
            l.productName = line->productName;
            l.unitSymbol = line->unitSymbol;
            // FR-S11: what each line has left is tracked, so a full return gives back exactly what was paid.
            l.value = mulDiv(line->netTotal, after, line->quantity) - mulDiv(line->netTotal, before, line->quantity);
            // Consigned goods have no value in stock: their cost was what the consignor gets (FR-N1, FR-N2).
            if (line->consignorId == 0)
                l.cost = mulDiv(line->cost, after, line->quantity) - mulDiv(line->cost, before, line->quantity);
        } else {
            const Product p = m_products.product(in.productId);
            if (in.quantity <= 0 || !fitsDecimals(in.quantity, p.unitDecimals))
                throw Error(T("sales.quantityInvalid").arg(p.name).arg(p.unitDecimals), QStringLiteral("lines"));
            if (in.value < 0)
                throw Error(T("customerReturns.valueMissing").arg(p.name), QStringLiteral("lines"));
            l.productId = p.id;
            l.productCode = p.code;
            l.productName = p.name;
            l.unitSymbol = p.unitSymbol;
            l.value = in.value;
            // Without the sale, the goods come back at the current average cost.
            if (p.consignorId == 0)
                l.cost = mulDiv(m_stock.unitCost(p.id), in.quantity, kQuantityOne);
            withoutSale << QStringLiteral("%1:%2:%3").arg(p.id).arg(in.quantity).arg(in.value);
        }
        r.value += l.value;
        r.lines.append(l);
    }
    if (delivery) {
        // Everything comes back, and the delivery fee is given back with the goods.
        for (const SaleLine &sl : sale.lines) {
            if (taken.value(sl.id) + sl.returnedQuantity != sl.quantity)
                throw Error(T("customerReturns.deliveryAll"), QStringLiteral("lines"));
        }
        r.value += r.deliveryFee;
    }
    if (input.saleId == 0 && !admin)
        r.needs << ApprovalNeed{QStringLiteral("returnWithoutSale:%1").arg(withoutSale.join(QLatin1Char(','))),
                                T("approvals.returnWithoutSale")};

    // How it is settled: first what the sale still owes, then a refund or credit.
    if (sale.id != 0)
        r.reducesOwed = qMin(r.value, qMax<qint64>(sale.outstanding, 0));
    const qint64 rest = r.value - r.reducesOwed;
    if (input.keepAsCredit) {
        if (r.customerId == 0)
            throw Error(T("customerReturns.creditNeedsCustomer"), QStringLiteral("customer"));
        r.credited = rest;
    } else {
        r.refunded = rest;
    }
    return r;
}

qint64 ReturnService::post(const ReturnInput &input)
{
    Transaction tx(m_db);
    const CustomerReturn r = preview(input);
    const qint64 approval = m_approvals.require(QStringLiteral("return"), r.needs, input.approvalIds);
    const qint64 id = save(r, input, 0, 0);
    m_approvals.use(approval, QStringLiteral("customer_returns"), id);
    tx.commit();
    return id;
}

qint64 ReturnService::exchange(const ReturnInput &input, SaleInput sale, qint64 *saleId)
{
    Transaction tx(m_db);
    CustomerReturn r = preview(input);
    const qint64 approval = m_approvals.require(QStringLiteral("return"), r.needs, input.approvalIds);
    // What comes back, after what the old sale owed, pays for the new sale; the rest is refunded or kept.
    const qint64 available = r.value - r.reducesOwed;
    if (sale.customerId == 0)
        sale.customerId = r.customerId;
    SaleInput priced = sale;
    priced.exchangeCredit = 0;
    priced.payments.clear();
    const Sale newSale = m_sales.preview(priced);
    sale.exchangeCredit = qMin(available, newSale.total);
    const qint64 newId = m_sales.postInTransaction(sale);
    r.toExchange = sale.exchangeCredit;
    if (input.keepAsCredit)
        r.credited = available - r.toExchange;
    else
        r.refunded = available - r.toExchange;
    const qint64 id = save(r, input, newId, r.toExchange);
    m_approvals.use(approval, QStringLiteral("customer_returns"), id);
    tx.commit();
    if (saleId)
        *saleId = newId;
    return id;
}

qint64 ReturnService::save(const CustomerReturn &r, const ReturnInput &input, qint64 exchangeSaleId, qint64 exchangeCredit)
{
    Transaction tx(m_db);
    const Currency home = m_currencies.home();
    const QString number = nextDocumentNumber(m_db, QStringLiteral("R"), r.date.year());
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO customer_returns (number, return_date, sale_id, customer_id, reason_id, value, "
                       "exchange_sale_id, note, created_at, created_by, delivery_fee) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, toStoredDate(r.date), r.saleId == 0 ? QVariant() : QVariant(r.saleId),
         r.customerId == 0 ? QVariant() : QVariant(r.customerId), r.reasonId == 0 ? QVariant() : QVariant(r.reasonId), r.value,
         exchangeSaleId == 0 ? QVariant() : QVariant(exchangeSaleId), r.note, toStoredTime(m_clock.nowUtc()),
         m_accounts.currentUser().id, r.deliveryFee});
    const qint64 shop = m_lists.shopLocation();
    const qint64 damaged = m_lists.damagedLocation();
    for (const ReturnLine &l : r.lines) {
        // Goods that can be sold again go back to the Shop; damaged ones to Damaged, for an admin to decide on.
        const qint64 location = l.damaged ? damaged : shop;
        const qint64 movement = m_stock.receive(l.productId, location, r.date, MovementKind::CustomerReturn, l.quantity,
                                                l.cost, QStringLiteral("customerReturn"), id, number);
        qint64 report = 0;
        if (l.damaged)
            report = m_damage.recordReturned(l.productId, l.quantity, T("customerReturns.damagedNote").arg(number), id);
        m_db.exec(QStringLiteral("INSERT INTO customer_return_lines (return_id, sale_line_id, product_id, quantity, value, "
                                 "condition, location_id, cost, movement_id, damage_report_id) VALUES "
                                 "(?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                  {id, l.saleLineId == 0 ? QVariant() : QVariant(l.saleLineId), l.productId, l.quantity, l.value,
                   l.damaged ? QStringLiteral("damaged") : QStringLiteral("resell"), location, l.cost, movement,
                   report == 0 ? QVariant() : QVariant(report)});
    }
    // What was owed to consignors and e-shops for the goods is taken off (FR-N4, FR-E4).
    m_consignment.recordReturn(id, r.date);
    m_eshops.recordReturn(id, r.date);
    // FR-S11: the return first reduces what the sale owed, then pays for an exchange, then is refunded or kept.
    if (r.reducesOwed > 0)
        m_receivables.allocate(QStringLiteral("return"), id, r.saleId, r.reducesOwed, r.date);
    if (exchangeCredit > 0)
        m_receivables.allocate(QStringLiteral("return"), id, exchangeSaleId, exchangeCredit, r.date);
    if (r.refunded > 0) {
        // By the sale's first method by default; a refund in another currency uses today's rate.
        qint64 methodId = input.refundMethodId;
        QString currency = input.refundCurrency;
        if (methodId == 0 && r.saleId != 0) {
            const Sale sale = m_sales.saleForReturn(r.saleId);
            for (const SalePayment &p : sale.payments) {
                if (!p.change && p.methodId != 0) {
                    methodId = p.methodId;
                    if (currency.isEmpty())
                        currency = p.currency;
                    break;
                }
            }
        }
        if (methodId == 0) {
            for (const PaymentMethod &m : m_money.methods(true)) {
                if (m.type == MethodType::Cash) {
                    methodId = m.id;
                    break;
                }
            }
        }
        const PaymentMethod method = m_money.method(methodId);
        if (currency.isEmpty())
            currency = method.type == MethodType::Cash ? home.code : method.currency;
        const qint64 account = m_money.accountFor(method.id, currency);
        const Currency c = m_currencies.currency(currency);
        const qint64 rate = m_currencies.rateFor(currency, r.date);
        const qint64 amount = fromHome(r.refunded, home.decimals, rate, c.decimals);
        if (amount <= 0)
            throw Error(T("customerReturns.refundTooSmall"));
        NewAccountEntry e;
        e.accountId = account;
        e.date = r.date;
        e.amount = -amount;
        e.kind = QStringLiteral("refund");
        e.documentType = QStringLiteral("customer_returns");
        e.documentId = id;
        e.note = r.customerName;
        const qint64 entry = m_money.addEntry(e);
        m_db.exec(QStringLiteral("INSERT INTO customer_refunds (return_id, method_id, account_id, currency_code, amount, rate, "
                                 "home_amount, fee, entry_id) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                  {id, method.id, account, currency, amount, rate, r.refunded, method.fee, entry});
        m_receivables.allocate(QStringLiteral("return"), id, 0, r.refunded, r.date);
    }
    // Credit kept on the account pays the customer's other open sales first (FR-K4).
    if (r.credited > 0)
        m_receivables.applyCredit(r.customerId, r.date);
    m_audit.record(QStringLiteral("returnSaved"),
                   T("auditDetails.customerReturn").arg(number, r.saleNumber.isEmpty() ? T("customerReturns.withoutSale") : r.saleNumber,
                                                        formatMoney(r.value, home)));
    tx.commit();
    return id;
}

void ReturnService::voidReturn(qint64 id, const QString &reason)
{
    m_accounts.requireAdmin();
    const CustomerReturn r = customerReturn(id);
    if (r.voided)
        throw Error(T("customerReturns.alreadyVoided").arg(r.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("sales.voidReasonMissing"), QStringLiteral("reason"));
    if (r.date != m_clock.today())
        throw Error(T("customerReturns.voidSameDay").arg(r.number));
    if (r.deliveryId != 0)
        throw Error(T("customerReturns.voidDelivery").arg(r.number));
    const QString paidBack = m_receivables.paidBackBy(QStringLiteral("return"), id);
    if (!paidBack.isEmpty())
        throw Error(T("customerPaybacks.voidFirst").arg(r.number, paidBack));
    // An exchange's new sale goes with it, unless goods from it have come back since.
    const Sale exchangeSale = r.exchangeSaleId != 0 ? m_sales.saleForReturn(r.exchangeSaleId) : Sale();
    if (!exchangeSale.returnNumbers.isEmpty())
        throw Error(T("sales.voidReturned").arg(exchangeSale.number, exchangeSale.returnNumbers.join(QStringLiteral(", "))));
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    if (exchangeSale.id != 0 && !exchangeSale.voided)
        m_sales.voidInTransaction(exchangeSale.id, reason);
    // The goods leave stock again.
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT movement_id, coalesce(damage_report_id, 0) FROM customer_return_lines "
                                           "WHERE return_id = ? ORDER BY id"),
                            {id});
    QList<QPair<qint64, qint64>> lines;
    while (q.next())
        lines << qMakePair(q.value(0).toLongLong(), q.value(1).toLongLong());
    for (const auto &l : lines) {
        if (l.second != 0)
            m_damage.cancelReturned(l.second);
        m_stock.reverse(l.first, today, T("customerReturns.voidNote").arg(r.number));
    }
    // The refund is taken back, and what the return paid or credited is undone.
    QSqlQuery p = m_db.exec(QStringLiteral("SELECT entry_id FROM customer_refunds WHERE return_id = ?"), {id});
    QList<qint64> entries;
    while (p.next())
        entries << p.value(0).toLongLong();
    for (qint64 entry : entries)
        m_money.reverseEntry(entry, today, T("customerReturns.voidNote").arg(r.number));
    m_receivables.unallocateSource(QStringLiteral("return"), id, today);
    m_consignment.recordReturnVoid(id, today);
    m_eshops.recordReturnVoid(id, today);
    m_db.exec(QStringLiteral("UPDATE customer_returns SET status = 'voided', voided_at = ?, voided_by = ?, void_reason = ? "
                             "WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, reason.trimmed(), id});
    m_audit.record(QStringLiteral("returnVoided"), T("auditDetails.voided").arg(r.number, reason.trimmed()));
    tx.commit();
}

QList<CustomerReturn> ReturnService::returns(const QDate &from, const QDate &to, int limit, const ListOrder &order) const
{
    QString sql = QString::fromLatin1(kReturnColumns) + QStringLiteral(" WHERE 1 = 1");
    QVariantList binds;
    if (!m_accounts.isAdmin()) {
        sql += QStringLiteral(" AND r.created_by = ? AND r.return_date = ?");
        binds << m_accounts.currentUser().id << toStoredDate(m_clock.today());
    }
    if (from.isValid()) {
        sql += QStringLiteral(" AND r.return_date >= ?");
        binds << toStoredDate(from);
    }
    if (to.isValid()) {
        sql += QStringLiteral(" AND r.return_date <= ?");
        binds << toStoredDate(to);
    }
    static const OrderColumns columns = {
        {QStringLiteral("number"), QStringLiteral("r.number")},
        {QStringLiteral("date"), QStringLiteral("r.return_date")},
        {QStringLiteral("sale"), QStringLiteral("s.number")},
        {QStringLiteral("customer"), QStringLiteral("c.name")},
        {QStringLiteral("value"), QStringLiteral("r.value")},
        {QStringLiteral("status"), QStringLiteral("CASE r.status WHEN 'voided' THEN 'voided' END")}};
    sql += orderBy(order, columns, QStringLiteral("r.return_date DESC, r.id DESC")) + QStringLiteral(" LIMIT ?");
    binds << limit;
    QList<CustomerReturn> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        list.append(readReturn(q));
    return list;
}

CustomerReturn ReturnService::customerReturn(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kReturnColumns) + QStringLiteral(" WHERE r.id = ?"), {id});
    if (!q.next())
        throw Error(T("customerReturns.notFound"));
    CustomerReturn r = readReturn(q);
    QSqlQuery l = m_db.exec(QStringLiteral("SELECT l.id, coalesce(l.sale_line_id, 0), l.product_id, p.code, p.name, u.symbol, "
                                           "l.quantity, l.value, l.cost, l.condition = 'damaged', coalesce(l.damage_report_id, 0) "
                                           "FROM customer_return_lines l JOIN products p ON p.id = l.product_id JOIN units u ON "
                                           "u.id = p.unit_id WHERE l.return_id = ? ORDER BY l.id"),
                            {id});
    while (l.next()) {
        ReturnLine line;
        line.id = l.value(0).toLongLong();
        line.saleLineId = l.value(1).toLongLong();
        line.productId = l.value(2).toLongLong();
        line.productCode = l.value(3).toString();
        line.productName = l.value(4).toString();
        line.unitSymbol = l.value(5).toString();
        line.quantity = l.value(6).toLongLong();
        line.value = l.value(7).toLongLong();
        line.cost = l.value(8).toLongLong();
        line.damaged = l.value(9).toInt() == 1;
        line.damageReportId = l.value(10).toLongLong();
        r.lines.append(line);
    }
    // How it was settled, from its allocations and refund.
    QSqlQuery a = m_db.exec(QStringLiteral("SELECT coalesce(sale_id, 0), sum(amount) FROM customer_allocations WHERE "
                                           "source_type = 'return' AND source_id = ? GROUP BY coalesce(sale_id, 0)"),
                            {id});
    while (a.next()) {
        const qint64 sale = a.value(0).toLongLong();
        const qint64 amount = a.value(1).toLongLong();
        if (sale == 0)
            r.refunded += amount;
        else if (sale == r.saleId)
            r.reducesOwed += amount;
        else if (sale == r.exchangeSaleId)
            r.toExchange += amount;
    }
    if (!r.voided)
        r.credited = m_receivables.unused(QStringLiteral("return"), id);
    QSqlQuery f = m_db.exec(QStringLiteral("SELECT m.name, f.currency_code, f.amount FROM customer_refunds f JOIN payment_methods m "
                                           "ON m.id = f.method_id WHERE f.return_id = ?"),
                            {id});
    if (f.next()) {
        r.refundMethod = f.value(0).toString();
        r.refundCurrency = f.value(1).toString();
        r.refundAmount = f.value(2).toLongLong();
    }
    return r;
}

} // namespace sm

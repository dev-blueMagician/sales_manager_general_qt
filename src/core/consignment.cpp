#include "consignment.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "currencies.h"
#include "damage.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "lists.h"
#include "money.h"
#include "moneyaccounts.h"
#include "products.h"
#include "quantity.h"
#include "settings.h"
#include "stock.h"
#include "suppliers.h"
#include "texts.h"

#include <QHash>
#include <QSet>
#include <QSqlQuery>

namespace sm {

namespace {

// An entry not linked to a payout that stands.
const char kUnpaid[] =
    "NOT EXISTS (SELECT 1 FROM consignor_payout_entries pe JOIN consignor_payouts po ON po.id = pe.payout_id "
    "WHERE pe.entry_id = e.id AND po.status = 'posted')";

// The document an entry came from.
const char kEntryDocument[] =
    "CASE e.document_type WHEN 'sales' THEN (SELECT number FROM sales WHERE id = e.document_id) "
    "WHEN 'customer_returns' THEN (SELECT number FROM customer_returns WHERE id = e.document_id) "
    "WHEN 'damage' THEN (SELECT number FROM damage_reports WHERE id = e.document_id) ELSE '' END";

PayoutRule ruleFromColumns(const QVariant &kind, const QVariant &amount)
{
    PayoutRule r;
    r.set = payoutKindFromCode(kind.toString(), &r.kind);
    r.amount = r.set ? amount.toLongLong() : 0;
    return r;
}

const char kReceiptColumns[] =
    "SELECT r.id, r.number, r.consignor_id, s.name, r.receipt_date, coalesce(r.agreement_end, ''), r.location_id, "
    "l.name, r.note, r.status = 'reversed', r.reverse_reason, coalesce(u.username, '') FROM consignment_receipts r "
    "JOIN suppliers s ON s.id = r.consignor_id JOIN locations l ON l.id = r.location_id "
    "LEFT JOIN users u ON u.id = r.created_by";

const char kGivenBackColumns[] =
    "SELECT r.id, r.number, r.consignor_id, s.name, r.return_date, r.note, r.status = 'reversed', r.reverse_reason, "
    "coalesce(u.username, '') FROM consignor_returns r JOIN suppliers s ON s.id = r.consignor_id "
    "LEFT JOIN users u ON u.id = r.created_by";

const char kPayoutColumns[] =
    "SELECT p.id, p.number, p.consignor_id, s.name, p.payout_date, p.account_id, a.name, p.amount, p.reference, p.note, "
    "p.status = 'reversed', p.reverse_reason, coalesce(u.username, ''), a.currency_code, "
    "coalesce(p.account_amount, p.amount), coalesce(p.rate, 0) FROM consignor_payouts p "
    "JOIN suppliers s ON s.id = p.consignor_id JOIN money_accounts a ON a.id = p.account_id "
    "LEFT JOIN users u ON u.id = p.created_by";

ConsignorPayout payoutFromRow(const QSqlQuery &q)
{
    ConsignorPayout p;
    p.id = q.value(0).toLongLong();
    p.number = q.value(1).toString();
    p.consignorId = q.value(2).toLongLong();
    p.consignorName = q.value(3).toString();
    p.date = fromStoredDate(q.value(4).toString());
    p.accountId = q.value(5).toLongLong();
    p.accountName = q.value(6).toString();
    p.amount = q.value(7).toLongLong();
    p.reference = q.value(8).toString();
    p.note = q.value(9).toString();
    p.reversed = q.value(10).toInt() == 1;
    p.reverseReason = q.value(11).toString();
    p.clerk = q.value(12).toString();
    p.accountCurrency = q.value(13).toString();
    p.accountAmount = q.value(14).toLongLong();
    p.rate = q.value(15).toLongLong() > 0 ? q.value(15).toLongLong() : kRateOne;
    return p;
}

} // namespace

ConsignmentService::ConsignmentService(Database &db, AuditLog &audit, AccountService &accounts, SettingsService &settings,
                                       CurrencyService &currencies, MoneyService &money, ListService &lists,
                                       ProductService &products, StockService &stock, DamageService &damage,
                                       SupplierService &suppliers, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_settings(settings)
    , m_currencies(currencies)
    , m_money(money)
    , m_lists(lists)
    , m_products(products)
    , m_stock(stock)
    , m_damage(damage)
    , m_suppliers(suppliers)
    , m_clock(clock)
{
}

int ConsignmentService::ageDays() const
{
    return int(m_settings.intValue(setting::kConsignmentAgeDays, 90));
}

void ConsignmentService::setAgeDays(int days)
{
    m_accounts.requireAdmin();
    if (days < 1 || days > 3650)
        throw Error(T("consignment.ageInvalid"), QStringLiteral("ageDays"));
    Transaction tx(m_db);
    m_settings.setInt(setting::kConsignmentAgeDays, days);
    m_audit.record(QStringLiteral("settingsChanged"), T("consignment.ageSetting"));
    tx.commit();
}

PayoutRule ConsignmentService::ruleFor(const Product &product) const
{
    if (product.payoutRule.set)
        return product.payoutRule;
    if (product.consignorId == 0)
        return PayoutRule();
    return m_suppliers.supplier(product.consignorId).payoutRule;
}

void ConsignmentService::setProductTerms(qint64 productId, const PayoutRule &rule, qint64 minPrice)
{
    m_accounts.requireAdmin();
    const Product p = m_products.product(productId);
    if (p.consignorId == 0)
        throw Error(T("consignment.notConsigned").arg(p.name));
    checkPayoutRule(rule, QStringLiteral("payoutAmount"));
    if (minPrice < -1)
        throw Error(T("products.priceNegative"), QStringLiteral("minPrice"));
    const Currency home = m_currencies.home();
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE products SET payout_kind = ?, payout_amount = ?, min_price = ? WHERE id = ?"),
              {rule.set ? QVariant(payoutKindCode(rule.kind)) : QVariant(), rule.set ? rule.amount : 0,
               minPrice >= 0 ? QVariant(minPrice) : QVariant(), p.id});
    m_audit.record(QStringLiteral("consignedTermsChanged"),
                   T("auditDetails.consignedTerms").arg(p.name, payoutRuleText(rule, home),
                                                        minPrice >= 0 ? formatMoney(minPrice, home) : T("consignment.noMinimum")));
    tx.commit();
}

qint64 ConsignmentService::receive(const ConsignmentReceiptInput &input)
{
    m_accounts.requireAdmin();
    if (input.consignorId == 0)
        throw Error(T("consignment.consignorMissing"), QStringLiteral("consignor"));
    const Supplier consignor = m_suppliers.supplier(input.consignorId);
    if (!consignor.consigns || !consignor.active)
        throw Error(T("consignment.notConsignor").arg(consignor.name), QStringLiteral("consignor"));
    const QDate date = input.date.isValid() ? input.date : m_clock.today();
    m_stock.checkDate(date);
    if (input.agreementEnd.isValid() && input.agreementEnd < date)
        throw Error(T("consignment.endBeforeDate"), QStringLiteral("agreementEnd"));
    const qint64 location = input.locationId != 0 ? input.locationId : m_lists.shopLocation();
    if (location == m_lists.damagedLocation())
        throw Error(T("consignment.notToDamaged"), QStringLiteral("location"));
    if (input.lines.isEmpty())
        throw Error(T("consignment.noLines"), QStringLiteral("lines"));

    struct Line
    {
        Product product;
        qint64 quantity;
        qint64 price;
        qint64 minPrice;
        PayoutRule rule;
    };
    QList<Line> lines;
    QSet<qint64> seen;
    for (const ConsignmentLineInput &in : input.lines) {
        Line l;
        l.product = m_products.product(in.productId);
        const Product &p = l.product;
        if (p.consignorId != 0 && p.consignorId != consignor.id)
            throw Error(T("consignment.otherConsignor").arg(p.name, p.consignorName), QStringLiteral("lines"));
        if (p.consignorId == 0 && m_products.hasMovements(p.id))
            throw Error(T("consignment.shopsOwn").arg(p.name), QStringLiteral("lines"));
        if (seen.contains(p.id))
            throw Error(T("consignment.productTwice").arg(p.name), QStringLiteral("lines"));
        seen.insert(p.id);
        if (in.quantity <= 0 || !fitsDecimals(in.quantity, p.unitDecimals))
            throw Error(T("sales.quantityInvalid").arg(p.name).arg(p.unitDecimals), QStringLiteral("lines"));
        if (in.price < -1 || in.minPrice < -2)
            throw Error(T("products.priceNegative"), QStringLiteral("lines"));
        checkPayoutRule(in.rule, QStringLiteral("lines"));
        l.quantity = in.quantity;
        l.price = in.price >= 0 ? in.price : p.sellingPrice;
        l.minPrice = in.minPrice >= -1 ? in.minPrice : p.minPrice;
        l.rule = in.rule.set ? in.rule : p.payoutRule.set ? p.payoutRule : consignor.payoutRule;
        if (!l.rule.set)
            throw Error(T("consignment.ruleMissing").arg(p.name), QStringLiteral("lines"));
        lines.append(l);
    }

    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("CI"), date.year());
    const QString now = toStoredTime(m_clock.nowUtc());
    const qint64 userId = m_accounts.currentUser().id;
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO consignment_receipts (number, consignor_id, receipt_date, agreement_end, location_id, note, "
                       "created_at, created_by) VALUES (?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, consignor.id, toStoredDate(date),
         input.agreementEnd.isValid() ? QVariant(toStoredDate(input.agreementEnd)) : QVariant(), location,
         input.note.trimmed(), now, userId});
    for (const Line &l : lines) {
        const Product &p = l.product;
        // The rule, the lowest price and the selling price belong to the product, set by its latest receipt; consigned
        // goods cost the shop nothing.
        if (l.price != p.sellingPrice)
            m_db.exec(QStringLiteral("INSERT INTO price_history (product_id, kind, old_price, new_price, changed_at, changed_by) "
                                     "VALUES (?, 'selling', ?, ?, ?, ?)"),
                      {p.id, p.sellingPrice, l.price, now, userId});
        if (p.costPrice != 0)
            m_db.exec(QStringLiteral("INSERT INTO price_history (product_id, kind, old_price, new_price, changed_at, changed_by) "
                                     "VALUES (?, 'cost', ?, 0, ?, ?)"),
                      {p.id, p.costPrice, now, userId});
        m_db.exec(QStringLiteral("UPDATE products SET consignor_id = ?, selling_price = ?, cost_price = 0, payout_kind = ?, "
                                 "payout_amount = ?, min_price = ? WHERE id = ?"),
                  {consignor.id, l.price, payoutKindCode(l.rule.kind), l.rule.amount,
                   l.minPrice >= 0 ? QVariant(l.minPrice) : QVariant(), p.id});
        const qint64 movement = m_stock.receive(p.id, location, date, MovementKind::ConsignmentIn, l.quantity, 0,
                                                QStringLiteral("consignmentReceipt"), id, number);
        m_db.exec(QStringLiteral("INSERT INTO consignment_receipt_lines (receipt_id, product_id, quantity, price, min_price, "
                                 "payout_kind, payout_amount, movement_id) VALUES (?, ?, ?, ?, ?, ?, ?, ?)"),
                  {id, p.id, l.quantity, l.price, l.minPrice >= 0 ? QVariant(l.minPrice) : QVariant(),
                   payoutKindCode(l.rule.kind), l.rule.amount, movement});
    }
    m_audit.record(QStringLiteral("consignmentReceived"),
                   T("auditDetails.consignmentReceipt").arg(number, consignor.name).arg(lines.size()));
    tx.commit();
    return id;
}

void ConsignmentService::reverseReceipt(qint64 id, const QString &reason)
{
    m_accounts.requireAdmin();
    const ConsignmentReceipt r = receipt(id);
    if (r.reversed)
        throw Error(T("consignment.alreadyReversed").arg(r.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("consignment.reasonMissing"), QStringLiteral("reason"));
    for (const ConsignmentReceiptLine &l : r.lines) {
        if (m_stock.onHand(l.productId, r.locationId) < l.quantity)
            throw Error(T("consignment.goodsLeft").arg(r.number, l.productName));
    }
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT movement_id FROM consignment_receipt_lines WHERE receipt_id = ? ORDER BY id"),
                            {id});
    QList<qint64> movements;
    while (q.next())
        movements << q.value(0).toLongLong();
    for (qint64 movement : movements)
        m_stock.reverse(movement, today, T("consignment.reversedNote").arg(r.number));
    m_db.exec(QStringLiteral("UPDATE consignment_receipts SET status = 'reversed', reversed_at = ?, reversed_by = ?, "
                             "reverse_reason = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, reason.trimmed(), id});
    m_audit.record(QStringLiteral("consignmentReversed"), QStringLiteral("%1: %2").arg(r.number, reason.trimmed()));
    tx.commit();
}

QList<ConsignmentReceipt> ConsignmentService::receipts(qint64 consignorId, const ListOrder &order) const
{
    QList<ConsignmentReceipt> list;
    QString sql = QString::fromLatin1(kReceiptColumns);
    QVariantList binds;
    if (consignorId != 0) {
        sql += QStringLiteral(" WHERE r.consignor_id = ?");
        binds << consignorId;
    }
    static const OrderColumns columns = {{QStringLiteral("number"), QStringLiteral("r.number")},
                                         {QStringLiteral("date"), QStringLiteral("r.receipt_date")},
                                         {QStringLiteral("consignor"), QStringLiteral("s.name")}};
    sql += orderBy(order, columns, QStringLiteral("r.receipt_date DESC, r.id DESC")) + QStringLiteral(" LIMIT 500");
    QSqlQuery q = m_db.exec(sql, binds);
    QList<qint64> ids;
    while (q.next())
        ids << q.value(0).toLongLong();
    for (qint64 id : ids)
        list.append(receipt(id));
    return list;
}

ConsignmentReceipt ConsignmentService::receipt(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kReceiptColumns) + QStringLiteral(" WHERE r.id = ?"), {id});
    if (!q.next())
        throw Error(T("consignment.receiptUnknown"));
    ConsignmentReceipt r;
    r.id = q.value(0).toLongLong();
    r.number = q.value(1).toString();
    r.consignorId = q.value(2).toLongLong();
    r.consignorName = q.value(3).toString();
    r.date = fromStoredDate(q.value(4).toString());
    r.agreementEnd = fromStoredDate(q.value(5).toString());
    r.locationId = q.value(6).toLongLong();
    r.locationName = q.value(7).toString();
    r.note = q.value(8).toString();
    r.reversed = q.value(9).toInt() == 1;
    r.reverseReason = q.value(10).toString();
    r.clerk = q.value(11).toString();
    QSqlQuery l = m_db.exec(QStringLiteral("SELECT l.product_id, p.code, p.name, u.symbol, l.quantity, l.price, "
                                           "coalesce(l.min_price, -1), l.payout_kind, l.payout_amount FROM "
                                           "consignment_receipt_lines l JOIN products p ON p.id = l.product_id JOIN units u ON "
                                           "u.id = p.unit_id WHERE l.receipt_id = ? ORDER BY l.id"),
                            {id});
    while (l.next()) {
        ConsignmentReceiptLine line;
        line.productId = l.value(0).toLongLong();
        line.productCode = l.value(1).toString();
        line.productName = l.value(2).toString();
        line.unitSymbol = l.value(3).toString();
        line.quantity = l.value(4).toLongLong();
        line.price = l.value(5).toLongLong();
        line.minPrice = l.value(6).toLongLong();
        line.rule = ruleFromColumns(l.value(7), l.value(8));
        r.lines.append(line);
    }
    return r;
}

QList<ConsignedGoods> ConsignmentService::goods(qint64 consignorId, bool agedOnly) const
{
    QList<ConsignedGoods> list;
    QString sql = QStringLiteral("SELECT p.id FROM products p JOIN suppliers s ON s.id = p.consignor_id WHERE p.active = 1");
    QVariantList binds;
    if (consignorId != 0) {
        sql += QStringLiteral(" AND p.consignor_id = ?");
        binds << consignorId;
    }
    sql += QStringLiteral(" ORDER BY s.name COLLATE NOCASE, p.name COLLATE NOCASE");
    QSqlQuery q = m_db.exec(sql, binds);
    QList<qint64> ids;
    while (q.next())
        ids << q.value(0).toLongLong();
    const QDate today = m_clock.today();
    const int days = ageDays();
    const qint64 damagedLocation = m_lists.damagedLocation();
    for (qint64 id : ids) {
        const Product p = m_products.product(id);
        ConsignedGoods g;
        g.productId = p.id;
        g.productCode = p.code;
        g.productName = p.name;
        g.unitSymbol = p.unitSymbol;
        g.consignorId = p.consignorId;
        g.consignorName = p.consignorName;
        g.price = p.sellingPrice;
        g.minPrice = p.minPrice;
        g.ownRule = p.payoutRule.set;
        g.rule = ruleFor(p);
        g.onHand = m_stock.onHandForSale(p.id);
        g.damaged = m_stock.onHand(p.id, damagedLocation);
        // Goods sell oldest first, so those on hand came in with the latest receipts.
        qint64 toCover = g.onHand + g.damaged;
        QSqlQuery r = m_db.exec(QStringLiteral("SELECT r.receipt_date, coalesce(r.agreement_end, ''), l.quantity FROM "
                                               "consignment_receipt_lines l JOIN consignment_receipts r ON r.id = l.receipt_id "
                                               "WHERE l.product_id = ? AND r.status = 'posted' ORDER BY r.receipt_date DESC, "
                                               "r.id DESC"),
                                {p.id});
        while (toCover > 0 && r.next()) {
            g.oldestOnHand = fromStoredDate(r.value(0).toString());
            const QDate end = fromStoredDate(r.value(1).toString());
            if (end.isValid() && (!g.agreementEnd.isValid() || end < g.agreementEnd))
                g.agreementEnd = end;
            toCover -= r.value(2).toLongLong();
        }
        if (g.oldestOnHand.isValid()) {
            g.age = int(g.oldestOnHand.daysTo(today));
            g.aged = g.age > days || (g.agreementEnd.isValid() && g.agreementEnd < today);
        }
        if (agedOnly && !g.aged)
            continue;
        list.append(g);
    }
    return list;
}

qint64 ConsignmentService::giveBack(const GiveBackInput &input)
{
    m_accounts.requireAdmin();
    if (input.consignorId == 0)
        throw Error(T("consignment.consignorMissing"), QStringLiteral("consignor"));
    const Supplier consignor = m_suppliers.supplier(input.consignorId);
    const QDate date = input.date.isValid() ? input.date : m_clock.today();
    m_stock.checkDate(date);
    if (input.lines.isEmpty())
        throw Error(T("consignment.noLines"), QStringLiteral("lines"));
    const qint64 shop = m_lists.shopLocation();
    const qint64 damagedLocation = m_lists.damagedLocation();
    QHash<QPair<qint64, qint64>, qint64> wanted;
    QHash<qint64, qint64> fromReports;
    for (const GiveBackLineInput &l : input.lines) {
        const Product p = m_products.product(l.productId);
        if (p.consignorId != consignor.id)
            throw Error(T("consignment.notTheirs").arg(p.name, consignor.name), QStringLiteral("lines"));
        if (l.quantity <= 0 || !fitsDecimals(l.quantity, p.unitDecimals))
            throw Error(T("sales.quantityInvalid").arg(p.name).arg(p.unitDecimals), QStringLiteral("lines"));
        if (l.damageReportId != 0) {
            const DamageReport d = m_damage.damageReport(l.damageReportId);
            if (d.productId != p.id
                || (d.status != DamageStatus::Open && d.status != DamageStatus::ToReturn && d.status != DamageStatus::ForSale))
                throw Error(T("damage.decided").arg(d.number, damageStatusName(d.status)), QStringLiteral("lines"));
            fromReports[d.id] += l.quantity;
            if (fromReports.value(d.id) > d.quantityLeft)
                throw Error(T("damage.notEnoughLeft").arg(d.number, formatQuantity(d.quantityLeft), d.unitSymbol),
                            QStringLiteral("lines"));
        } else {
            const qint64 location = l.locationId != 0 ? l.locationId : shop;
            if (location == damagedLocation)
                throw Error(T("consignment.damagedNeedsReport").arg(p.name), QStringLiteral("lines"));
            const QPair<qint64, qint64> key(p.id, location);
            wanted[key] += l.quantity;
            const qint64 onHand = m_stock.onHand(p.id, location);
            if (wanted.value(key) > onHand)
                throw Error(T("consignment.notEnough").arg(p.name, formatQuantity(onHand), p.unitSymbol),
                            QStringLiteral("lines"));
        }
    }
    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("CB"), date.year());
    const qint64 id = m_db.insert(QStringLiteral("INSERT INTO consignor_returns (number, consignor_id, return_date, note, "
                                                 "created_at, created_by) VALUES (?, ?, ?, ?, ?, ?)"),
                                  {number, consignor.id, toStoredDate(date), input.note.trimmed(),
                                   toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
    for (const GiveBackLineInput &l : input.lines) {
        const qint64 location = l.damageReportId != 0 ? damagedLocation : l.locationId != 0 ? l.locationId : shop;
        const qint64 movement = m_stock.issue(l.productId, location, date, MovementKind::ConsignorReturn, l.quantity,
                                              QStringLiteral("consignorReturn"), id, false, nullptr, 0, number);
        if (l.damageReportId != 0)
            m_damage.take(l.damageReportId, l.quantity, DamageStatus::Returned);
        m_db.exec(QStringLiteral("INSERT INTO consignor_return_lines (return_id, product_id, location_id, quantity, "
                                 "damage_report_id, movement_id) VALUES (?, ?, ?, ?, ?, ?)"),
                  {id, l.productId, location, l.quantity, l.damageReportId != 0 ? QVariant(l.damageReportId) : QVariant(),
                   movement});
    }
    m_audit.record(QStringLiteral("consignmentGivenBack"),
                   T("auditDetails.consignmentGivenBack").arg(number, consignor.name).arg(input.lines.size()));
    tx.commit();
    return id;
}

void ConsignmentService::reverseGiveBack(qint64 id, const QString &reason)
{
    m_accounts.requireAdmin();
    QSqlQuery q = m_db.exec(QString::fromLatin1(kGivenBackColumns) + QStringLiteral(" WHERE r.id = ?"), {id});
    if (!q.next())
        throw Error(T("consignment.givenBackUnknown"));
    const QString number = q.value(1).toString();
    if (q.value(6).toInt() == 1)
        throw Error(T("consignment.alreadyReversed").arg(number));
    if (reason.trimmed().isEmpty())
        throw Error(T("consignment.reasonMissing"), QStringLiteral("reason"));
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    QSqlQuery l = m_db.exec(QStringLiteral("SELECT movement_id, coalesce(damage_report_id, 0), quantity FROM "
                                           "consignor_return_lines WHERE return_id = ? ORDER BY id"),
                            {id});
    QList<QVariantList> lines;
    while (l.next())
        lines << QVariantList{l.value(0), l.value(1), l.value(2)};
    for (const QVariantList &line : lines) {
        m_stock.reverse(line.at(0).toLongLong(), today, T("consignment.reversedNote").arg(number));
        if (line.at(1).toLongLong() != 0)
            m_db.exec(QStringLiteral("UPDATE damage_reports SET quantity_left = quantity_left + ?, status = CASE WHEN "
                                     "status = 'returned' THEN 'toReturn' ELSE status END WHERE id = ?"),
                      {line.at(2), line.at(1)});
    }
    m_db.exec(QStringLiteral("UPDATE consignor_returns SET status = 'reversed', reversed_at = ?, reversed_by = ?, "
                             "reverse_reason = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, reason.trimmed(), id});
    m_audit.record(QStringLiteral("consignmentGiveBackReversed"), QStringLiteral("%1: %2").arg(number, reason.trimmed()));
    tx.commit();
}

QList<GivenBack> ConsignmentService::givenBack(qint64 consignorId, const ListOrder &order) const
{
    QList<GivenBack> list;
    QString sql = QString::fromLatin1(kGivenBackColumns);
    QVariantList binds;
    if (consignorId != 0) {
        sql += QStringLiteral(" WHERE r.consignor_id = ?");
        binds << consignorId;
    }
    static const OrderColumns columns = {{QStringLiteral("number"), QStringLiteral("r.number")},
                                         {QStringLiteral("date"), QStringLiteral("r.return_date")},
                                         {QStringLiteral("consignor"), QStringLiteral("s.name")},
                                         {QStringLiteral("by"), QStringLiteral("u.username")}};
    sql += orderBy(order, columns, QStringLiteral("r.return_date DESC, r.id DESC")) + QStringLiteral(" LIMIT 500");
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next()) {
        GivenBack g;
        g.id = q.value(0).toLongLong();
        g.number = q.value(1).toString();
        g.consignorId = q.value(2).toLongLong();
        g.consignorName = q.value(3).toString();
        g.date = fromStoredDate(q.value(4).toString());
        g.note = q.value(5).toString();
        g.reversed = q.value(6).toInt() == 1;
        g.reverseReason = q.value(7).toString();
        g.clerk = q.value(8).toString();
        list.append(g);
    }
    for (GivenBack &g : list) {
        QSqlQuery l = m_db.exec(QStringLiteral("SELECT l.product_id, p.code, p.name, u.symbol, loc.name, l.quantity FROM "
                                               "consignor_return_lines l JOIN products p ON p.id = l.product_id JOIN units u "
                                               "ON u.id = p.unit_id JOIN locations loc ON loc.id = l.location_id WHERE "
                                               "l.return_id = ? ORDER BY l.id"),
                                {g.id});
        while (l.next()) {
            GivenBackLine line;
            line.productId = l.value(0).toLongLong();
            line.productCode = l.value(1).toString();
            line.productName = l.value(2).toString();
            line.unitSymbol = l.value(3).toString();
            line.locationName = l.value(4).toString();
            line.quantity = l.value(5).toLongLong();
            g.lines.append(line);
        }
    }
    return list;
}

qint64 ConsignmentService::damagedPayout(qint64 damageReportId) const
{
    const DamageReport d = m_damage.damageReport(damageReportId);
    const Product p = m_products.product(d.productId);
    return consignorShare(ruleFor(p), mulDiv(p.sellingPrice, d.quantityLeft, kQuantityOne), d.quantityLeft);
}

void ConsignmentService::payForDamaged(qint64 damageReportId, qint64 amount, const QString &note)
{
    m_accounts.requireAdmin();
    const DamageReport d = m_damage.damageReport(damageReportId);
    const Product p = m_products.product(d.productId);
    if (p.consignorId == 0)
        throw Error(T("consignment.notConsigned").arg(p.name));
    if (amount < -1)
        throw Error(T("consignment.amountInvalid"), QStringLiteral("damagedAmount"));
    const qint64 pays = amount >= 0 ? amount : damagedPayout(damageReportId);
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    // The consignor is owed for the goods, and the shop writes them off as its own loss (FR-N6).
    addEntry(p.consignorId, today, QStringLiteral("damaged"), QStringLiteral("damage:%1").arg(d.id), p.id, d.quantityLeft,
             pays, QStringLiteral("damage"), d.id, note.trimmed());
    m_damage.writeOff(d.id, note, true);
    m_audit.record(QStringLiteral("consignedDamagedPaid"),
                   T("auditDetails.consignedDamaged").arg(d.number, p.consignorName, formatMoney(pays, m_currencies.home())));
    tx.commit();
}

void ConsignmentService::addEntry(qint64 consignorId, const QDate &date, const QString &kind, const QString &item,
                                  qint64 productId, qint64 quantity, qint64 amount, const QString &documentType,
                                  qint64 documentId, const QString &note)
{
    Q_ASSERT(m_db.transactionDepth() > 0);
    m_db.exec(QStringLiteral("INSERT INTO consignor_entries (consignor_id, entry_date, kind, item, product_id, quantity, "
                             "amount, document_type, document_id, note, created_at, created_by) VALUES "
                             "(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
              {consignorId, toStoredDate(date), kind, item, productId == 0 ? QVariant() : QVariant(productId), quantity,
               amount, documentType, documentId == 0 ? QVariant() : QVariant(documentId), note,
               toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
}

void ConsignmentService::recordSale(qint64 saleId, const QDate &date)
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id, consignor_id, product_id, quantity, payout FROM sale_lines WHERE "
                                           "sale_id = ? AND consignor_id IS NOT NULL ORDER BY line_no"),
                            {saleId});
    QList<QVariantList> lines;
    while (q.next())
        lines << QVariantList{q.value(0), q.value(1), q.value(2), q.value(3), q.value(4)};
    for (const QVariantList &l : lines)
        addEntry(l.at(1).toLongLong(), date, QStringLiteral("sale"), QStringLiteral("line:%1").arg(l.at(0).toLongLong()),
                 l.at(2).toLongLong(), l.at(3).toLongLong(), l.at(4).toLongLong(), QStringLiteral("sales"), saleId);
}

void ConsignmentService::recordVoid(qint64 saleId, const QDate &date)
{
    // What each consigned line added is cancelled; if it was paid, the next payout takes it off (FR-N4).
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT e.consignor_id, e.item, e.product_id, sum(e.quantity), sum(e.amount) FROM "
                                           "consignor_entries e JOIN sale_lines l ON e.item = 'line:' || l.id WHERE "
                                           "l.sale_id = ? GROUP BY e.consignor_id, e.item, e.product_id"),
                            {saleId});
    QList<QVariantList> rows;
    while (q.next())
        rows << QVariantList{q.value(0), q.value(1), q.value(2), q.value(3), q.value(4)};
    for (const QVariantList &r : rows)
        addEntry(r.at(0).toLongLong(), date, QStringLiteral("void"), r.at(1).toString(), r.at(2).toLongLong(),
                 -r.at(3).toLongLong(), -r.at(4).toLongLong(), QStringLiteral("sales"), saleId);
}

void ConsignmentService::recordReturn(qint64 returnId, const QDate &date)
{
    // Goods from a sale: their share of what the line added, tracked so a full return takes off exactly that.
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT sl.id, sl.consignor_id, sl.product_id, sl.payout, sl.quantity, rl.quantity, "
                                           "coalesce((SELECT sum(o.quantity) FROM customer_return_lines o JOIN customer_returns "
                                           "orr ON orr.id = o.return_id WHERE o.sale_line_id = sl.id AND orr.status = 'posted' "
                                           "AND o.return_id <> rl.return_id), 0) FROM customer_return_lines rl JOIN sale_lines "
                                           "sl ON sl.id = rl.sale_line_id WHERE rl.return_id = ? AND sl.consignor_id IS NOT NULL "
                                           "ORDER BY rl.id"),
                            {returnId});
    QList<QVariantList> lines;
    while (q.next())
        lines << QVariantList{q.value(0), q.value(1), q.value(2), q.value(3), q.value(4), q.value(5), q.value(6)};
    for (const QVariantList &l : lines) {
        const qint64 payout = l.at(3).toLongLong();
        const qint64 quantity = l.at(4).toLongLong();
        const qint64 now = l.at(5).toLongLong();
        const qint64 before = l.at(6).toLongLong();
        const qint64 share = mulDiv(payout, before + now, quantity) - mulDiv(payout, before, quantity);
        addEntry(l.at(1).toLongLong(), date, QStringLiteral("return"), QStringLiteral("line:%1").arg(l.at(0).toLongLong()),
                 l.at(2).toLongLong(), -now, -share, QStringLiteral("customer_returns"), returnId);
    }
    // Consigned goods brought back without their sale come off at what the rule gives for the price typed.
    QSqlQuery w = m_db.exec(QStringLiteral("SELECT rl.id, p.id, rl.quantity, rl.value FROM customer_return_lines rl JOIN "
                                           "products p ON p.id = rl.product_id WHERE rl.return_id = ? AND rl.sale_line_id IS "
                                           "NULL AND p.consignor_id IS NOT NULL ORDER BY rl.id"),
                            {returnId});
    QList<QVariantList> without;
    while (w.next())
        without << QVariantList{w.value(0), w.value(1), w.value(2), w.value(3)};
    for (const QVariantList &l : without) {
        const Product p = m_products.product(l.at(1).toLongLong());
        const qint64 quantity = l.at(2).toLongLong();
        const qint64 share = consignorShare(ruleFor(p), l.at(3).toLongLong(), quantity);
        addEntry(p.consignorId, date, QStringLiteral("return"), QStringLiteral("return:%1").arg(l.at(0).toLongLong()), p.id,
                 -quantity, -share, QStringLiteral("customer_returns"), returnId);
    }
}

void ConsignmentService::recordReturnVoid(qint64 returnId, const QDate &date)
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT consignor_id, item, product_id, sum(quantity), sum(amount) FROM "
                                           "consignor_entries WHERE document_type = 'customer_returns' AND document_id = ? "
                                           "GROUP BY consignor_id, item, product_id"),
                            {returnId});
    QList<QVariantList> rows;
    while (q.next())
        rows << QVariantList{q.value(0), q.value(1), q.value(2), q.value(3), q.value(4)};
    for (const QVariantList &r : rows)
        addEntry(r.at(0).toLongLong(), date, QStringLiteral("returnVoid"), r.at(1).toString(), r.at(2).toLongLong(),
                 -r.at(3).toLongLong(), -r.at(4).toLongLong(), QStringLiteral("customer_returns"), returnId);
}

qint64 ConsignmentService::owed(qint64 consignorId) const
{
    return m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(e.amount), 0) FROM consignor_entries e WHERE e.consignor_id = ? "
                                         "AND %1")
                              .arg(QLatin1String(kUnpaid)),
                          {consignorId});
}

QList<ConsignorOwed> ConsignmentService::owedToAll() const
{
    QList<ConsignorOwed> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT e.consignor_id, s.name, sum(e.amount), min(e.entry_date) FROM "
                                           "consignor_entries e JOIN suppliers s ON s.id = e.consignor_id WHERE %1 GROUP BY "
                                           "e.consignor_id HAVING sum(e.amount) <> 0 ORDER BY s.name COLLATE NOCASE")
                                .arg(QLatin1String(kUnpaid)));
    while (q.next()) {
        ConsignorOwed o;
        o.consignorId = q.value(0).toLongLong();
        o.consignorName = q.value(1).toString();
        o.owed = q.value(2).toLongLong();
        o.since = fromStoredDate(q.value(3).toString());
        list.append(o);
    }
    return list;
}

QList<ConsignorItem> ConsignmentService::unpaid(qint64 consignorId) const
{
    QList<ConsignorItem> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT e.item, min(e.entry_date), min(e.id), coalesce(p.name, ''), sum(e.quantity), "
                                           "coalesce(u.symbol, ''), sum(e.amount) FROM consignor_entries e LEFT JOIN products p "
                                           "ON p.id = e.product_id LEFT JOIN units u ON u.id = p.unit_id WHERE "
                                           "e.consignor_id = ? AND %1 GROUP BY e.item ORDER BY min(e.entry_date), min(e.id)")
                                .arg(QLatin1String(kUnpaid)),
                            {consignorId});
    QList<qint64> firstEntries;
    while (q.next()) {
        ConsignorItem i;
        i.item = q.value(0).toString();
        i.date = fromStoredDate(q.value(1).toString());
        firstEntries << q.value(2).toLongLong();
        i.productName = q.value(3).toString();
        i.quantity = q.value(4).toLongLong();
        i.unitSymbol = q.value(5).toString();
        i.amount = q.value(6).toLongLong();
        list.append(i);
    }
    for (int i = 0; i < list.size(); ++i)
        list[i].document = m_db.scalar(QStringLiteral("SELECT %1 FROM consignor_entries e WHERE e.id = ?")
                                           .arg(QLatin1String(kEntryDocument)),
                                       {firstEntries.at(i)})
                               .toString();
    return list;
}

QList<qint64> ConsignmentService::entriesToPay(qint64 consignorId, const QStringList &items) const
{
    // The items picked that are owed, and every item that comes to nothing or less (FR-N4).
    QSet<QString> pay;
    for (const ConsignorItem &i : unpaid(consignorId)) {
        if (i.takenOff() || items.isEmpty() || items.contains(i.item))
            pay.insert(i.item);
    }
    QList<qint64> ids;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT e.id, e.item FROM consignor_entries e WHERE e.consignor_id = ? AND %1 "
                                           "ORDER BY e.id")
                                .arg(QLatin1String(kUnpaid)),
                            {consignorId});
    while (q.next()) {
        if (pay.contains(q.value(1).toString()))
            ids << q.value(0).toLongLong();
    }
    return ids;
}

qint64 ConsignmentService::payoutAmount(qint64 consignorId, const QStringList &items) const
{
    qint64 amount = 0;
    for (const ConsignorItem &i : unpaid(consignorId)) {
        if (i.takenOff() || items.isEmpty() || items.contains(i.item))
            amount += i.amount;
    }
    return amount;
}

qint64 ConsignmentService::pay(const PayoutInput &input)
{
    m_accounts.requireAdmin();
    if (input.consignorId == 0)
        throw Error(T("consignment.consignorMissing"), QStringLiteral("consignor"));
    const Supplier consignor = m_suppliers.supplier(input.consignorId);
    if (input.accountId == 0)
        throw Error(T("consignment.accountMissing"), QStringLiteral("account"));
    const MoneyAccount account = m_money.account(input.accountId);
    if (!account.active)
        throw Error(T("moneyAccounts.inactive").arg(account.name), QStringLiteral("account"));
    const QDate date = input.date.isValid() ? input.date : m_clock.today();
    QSet<QString> known;
    for (const ConsignorItem &i : unpaid(consignor.id))
        known.insert(i.item);
    for (const QString &item : input.items) {
        if (!known.contains(item))
            throw Error(T("consignment.itemPaid"), QStringLiteral("items"));
    }
    const QList<qint64> entries = entriesToPay(consignor.id, input.items);
    const qint64 amount = payoutAmount(consignor.id, input.items);
    if (amount <= 0)
        throw Error(T("consignment.nothingToPay").arg(consignor.name), QStringLiteral("items"));
    // What is owed stays in the home currency; what leaves the account is in its own (FR-C10).
    qint64 rate = 0;
    const qint64 accountAmount = m_money.inAccount(account.id, amount, date, input.accountAmount, &rate);
    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("CO"), date.year());
    const qint64 id = m_db.insert(QStringLiteral("INSERT INTO consignor_payouts (number, consignor_id, payout_date, account_id, "
                                                 "amount, account_amount, rate, reference, note, created_at, created_by) "
                                                 "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                                  {number, consignor.id, toStoredDate(date), account.id, amount, accountAmount, rate,
                                   input.reference.trimmed(), input.note.trimmed(), toStoredTime(m_clock.nowUtc()),
                                   m_accounts.currentUser().id});
    NewAccountEntry e;
    e.accountId = account.id;
    e.date = date;
    e.amount = -accountAmount;
    e.kind = QStringLiteral("consignorPayout");
    e.documentType = QStringLiteral("consignorPayout");
    e.documentId = id;
    e.note = consignor.name;
    const qint64 entry = m_money.addEntry(e);
    m_db.exec(QStringLiteral("UPDATE consignor_payouts SET entry_id = ? WHERE id = ?"), {entry, id});
    for (qint64 entryId : entries)
        m_db.exec(QStringLiteral("INSERT INTO consignor_payout_entries (payout_id, entry_id) VALUES (?, ?)"), {id, entryId});
    m_audit.record(QStringLiteral("consignorPaid"),
                   T("auditDetails.consignorPayout")
                       .arg(number, consignor.name,
                            formatMoney(accountAmount, m_currencies.currency(account.currency))));
    tx.commit();
    return id;
}

qint64 ConsignmentService::payoutAccountAmount(const PayoutInput &input, qint64 *rate) const
{
    if (input.accountId == 0)
        throw Error(T("consignment.accountMissing"), QStringLiteral("account"));
    const qint64 amount = payoutAmount(input.consignorId, input.items);
    if (amount <= 0)
        return 0;
    qint64 r = 0;
    const qint64 accountAmount = m_money.inAccount(input.accountId, amount,
                                                   input.date.isValid() ? input.date : m_clock.today(),
                                                   input.accountAmount, &r);
    if (rate)
        *rate = r;
    return accountAmount;
}

void ConsignmentService::reversePayout(qint64 id, const QString &reason)
{
    m_accounts.requireAdmin();
    const ConsignorPayout p = payout(id);
    if (p.reversed)
        throw Error(T("consignment.alreadyReversed").arg(p.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("consignment.reasonMissing"), QStringLiteral("reason"));
    Transaction tx(m_db);
    // The money comes back, and what it paid is owed again.
    m_money.reverseEntry(m_db.scalarInt(QStringLiteral("SELECT entry_id FROM consignor_payouts WHERE id = ?"), {id}),
                         m_clock.today(), T("consignment.reversedNote").arg(p.number));
    m_db.exec(QStringLiteral("UPDATE consignor_payouts SET status = 'reversed', reversed_at = ?, reversed_by = ?, "
                             "reverse_reason = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, reason.trimmed(), id});
    m_audit.record(QStringLiteral("consignorPayoutReversed"), QStringLiteral("%1: %2").arg(p.number, reason.trimmed()));
    tx.commit();
}

QList<ConsignorPayout> ConsignmentService::payouts(qint64 consignorId, const ListOrder &order) const
{
    QList<ConsignorPayout> list;
    QString sql = QString::fromLatin1(kPayoutColumns);
    QVariantList binds;
    if (consignorId != 0) {
        sql += QStringLiteral(" WHERE p.consignor_id = ?");
        binds << consignorId;
    }
    static const OrderColumns columns = {{QStringLiteral("number"), QStringLiteral("p.number")},
                                         {QStringLiteral("date"), QStringLiteral("p.payout_date")},
                                         {QStringLiteral("consignor"), QStringLiteral("s.name")},
                                         {QStringLiteral("amount"), QStringLiteral("p.amount")}};
    sql += orderBy(order, columns, QStringLiteral("p.payout_date DESC, p.id DESC")) + QStringLiteral(" LIMIT 500");
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        list.append(payoutFromRow(q));
    return list;
}

ConsignorPayout ConsignmentService::payout(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kPayoutColumns) + QStringLiteral(" WHERE p.id = ?"), {id});
    if (!q.next())
        throw Error(T("consignment.payoutUnknown"));
    return payoutFromRow(q);
}

ConsignorStatement ConsignmentService::statement(qint64 consignorId, const QDate &from, const QDate &to) const
{
    m_accounts.requireAdmin();
    m_suppliers.supplier(consignorId);
    ConsignorStatement s;
    const QString f = toStoredDate(from);
    const QString t = toStoredDate(to);
    s.opening = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(amount), 0) FROM consignor_entries WHERE consignor_id = ? "
                                              "AND entry_date < ?"),
                               {consignorId, f})
                - m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(amount), 0) FROM consignor_payouts WHERE consignor_id = ? "
                                                "AND status = 'posted' AND payout_date < ?"),
                                 {consignorId, f});
    // The money: what each sale, return and damaged item added, and the payouts that stand.
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT e.entry_date, %1, e.kind, coalesce(p.name, ''), e.quantity, coalesce(u.symbol, ''), "
                                           "e.amount, e.id FROM consignor_entries e LEFT JOIN products p ON p.id = e.product_id "
                                           "LEFT JOIN units u ON u.id = p.unit_id WHERE e.consignor_id = ? AND e.entry_date "
                                           "BETWEEN ? AND ? UNION ALL SELECT p.payout_date, p.number, 'payout', '', 0, '', "
                                           "-p.amount, 0 FROM consignor_payouts p WHERE p.consignor_id = ? AND p.status = "
                                           "'posted' AND p.payout_date BETWEEN ? AND ? ORDER BY 1, 8")
                                .arg(QLatin1String(kEntryDocument)),
                            {consignorId, f, t, consignorId, f, t});
    qint64 balance = s.opening;
    while (q.next()) {
        ConsignorStatementRow r;
        r.date = fromStoredDate(q.value(0).toString());
        r.document = q.value(1).toString();
        const QString kind = q.value(2).toString();
        r.what = T(QStringLiteral(SM_TEXT_PREFIX("consignorEntryKinds.")) + kind);
        r.productName = q.value(3).toString();
        r.quantity = q.value(4).toLongLong();
        r.unitSymbol = q.value(5).toString();
        r.amount = q.value(6).toLongLong();
        balance += r.amount;
        r.balance = balance;
        if (kind == QLatin1String("payout"))
            s.paid -= r.amount;
        s.rows.append(r);
    }
    s.closing = balance;
    // The goods, in the period: received, sold less what came back, given back, written off; and in stock now.
    QSqlQuery g = m_db.exec(QStringLiteral("SELECT p.id, p.code, p.name, u.symbol, "
                                           "coalesce((SELECT sum(l.quantity) FROM consignment_receipt_lines l JOIN "
                                           "consignment_receipts r ON r.id = l.receipt_id WHERE l.product_id = p.id AND "
                                           "r.status = 'posted' AND r.consignor_id = ? AND r.receipt_date BETWEEN ? AND ?), 0), "
                                           "coalesce((SELECT sum(e.quantity) FROM consignor_entries e WHERE e.product_id = p.id "
                                           "AND e.consignor_id = ? AND e.kind <> 'damaged' AND e.entry_date BETWEEN ? AND ?), 0), "
                                           "coalesce((SELECT sum(l.quantity) FROM consignor_return_lines l JOIN consignor_returns r "
                                           "ON r.id = l.return_id WHERE l.product_id = p.id AND r.status = 'posted' AND "
                                           "r.consignor_id = ? AND r.return_date BETWEEN ? AND ?), 0), "
                                           "coalesce((SELECT sum(e.quantity) FROM consignor_entries e WHERE e.product_id = p.id "
                                           "AND e.consignor_id = ? AND e.kind = 'damaged' AND e.entry_date BETWEEN ? AND ?), 0), "
                                           "coalesce((SELECT sum(quantity) FROM stock_levels sl WHERE sl.product_id = p.id), 0) "
                                           "FROM products p JOIN units u ON u.id = p.unit_id WHERE p.consignor_id = ? ORDER BY "
                                           "p.name COLLATE NOCASE"),
                            {consignorId, f, t, consignorId, f, t, consignorId, f, t, consignorId, f, t, consignorId});
    while (g.next()) {
        ConsignorGoodsLine l;
        l.productId = g.value(0).toLongLong();
        l.productCode = g.value(1).toString();
        l.productName = g.value(2).toString();
        l.unitSymbol = g.value(3).toString();
        l.received = g.value(4).toLongLong();
        l.sold = g.value(5).toLongLong();
        l.givenBack = g.value(6).toLongLong();
        l.writtenOff = g.value(7).toLongLong();
        l.inStock = g.value(8).toLongLong();
        if (l.received != 0 || l.sold != 0 || l.givenBack != 0 || l.writtenOff != 0 || l.inStock != 0)
            s.goods.append(l);
    }
    return s;
}

} // namespace sm

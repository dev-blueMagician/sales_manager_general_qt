#include "damage.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "lists.h"
#include "money.h"
#include "products.h"
#include "quantity.h"
#include "stock.h"
#include "texts.h"

#include <QSqlQuery>

namespace sm {

namespace {

const char *const kStatusCodes[] = {"open", "writtenOff", "toReturn", "returned", "forSale", "sold", "backToShop"};
const char *const kStatusNames[] = {SM_TEXT_KEY("damageStatus.open"),     SM_TEXT_KEY("damageStatus.writtenOff"),
                                    SM_TEXT_KEY("damageStatus.toReturn"), SM_TEXT_KEY("damageStatus.returned"),
                                    SM_TEXT_KEY("damageStatus.forSale"),  SM_TEXT_KEY("damageStatus.sold"),
                                    SM_TEXT_KEY("damageStatus.backToShop")};

const char kColumns[] =
    "SELECT d.id, d.number, d.report_date, d.product_id, p.code, p.name, u.symbol, d.from_location_id, l.name, "
    "d.quantity, d.quantity_left, coalesce(d.reason_id, 0), coalesce(r.name, ''), d.note, d.status, "
    "coalesce(d.sale_price, -1), coalesce(us.username, '') FROM damage_reports d "
    "JOIN products p ON p.id = d.product_id JOIN units u ON u.id = p.unit_id "
    "JOIN locations l ON l.id = d.from_location_id LEFT JOIN list_items r ON r.id = d.reason_id "
    "LEFT JOIN users us ON us.id = d.created_by";

DamageReport fromRow(QSqlQuery &q)
{
    DamageReport d;
    d.id = q.value(0).toLongLong();
    d.number = q.value(1).toString();
    d.date = fromStoredDate(q.value(2).toString());
    d.productId = q.value(3).toLongLong();
    d.productCode = q.value(4).toString();
    d.productName = q.value(5).toString();
    d.unitSymbol = q.value(6).toString();
    d.fromLocationId = q.value(7).toLongLong();
    d.fromLocationName = q.value(8).toString();
    d.quantity = q.value(9).toLongLong();
    d.quantityLeft = q.value(10).toLongLong();
    d.reasonId = q.value(11).toLongLong();
    d.reasonName = q.value(12).toString();
    d.note = q.value(13).toString();
    d.status = damageStatusFromCode(q.value(14).toString());
    d.salePrice = q.value(15).toLongLong();
    d.reportedBy = q.value(16).toString();
    return d;
}

bool undecided(DamageStatus s)
{
    return s == DamageStatus::Open || s == DamageStatus::ToReturn || s == DamageStatus::ForSale;
}

} // namespace

QString damageStatusCode(DamageStatus status)
{
    return QString::fromLatin1(kStatusCodes[int(status)]);
}

DamageStatus damageStatusFromCode(const QString &code)
{
    for (int i = 0; i < 7; ++i) {
        if (code == QLatin1String(kStatusCodes[i]))
            return DamageStatus(i);
    }
    return DamageStatus::Open;
}

QString damageStatusName(DamageStatus status)
{
    return T(kStatusNames[int(status)]);
}

DamageService::DamageService(Database &db, AuditLog &audit, AccountService &accounts, ListService &lists,
                             ProductService &products, StockService &stock, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_lists(lists)
    , m_products(products)
    , m_stock(stock)
    , m_clock(clock)
{
}

QString DamageService::report(qint64 productId, qint64 fromLocationId, qint64 quantity, qint64 reasonId,
                              const QString &note)
{
    if (!m_accounts.isSignedIn())
        throw Error(T("users.adminOnly"));
    m_stock.checkQuantity(productId, quantity);
    if (reasonId == 0 || !m_lists.itemIsOfKind(reasonId, ListKind::DamageReason))
        throw Error(T("stock.reasonMissing"), QStringLiteral("reason"));
    const qint64 damaged = m_lists.damagedLocation();
    if (fromLocationId == damaged)
        throw Error(T("damage.alreadyDamaged"), QStringLiteral("location"));
    const QDate today = m_clock.today();
    const Product p = m_products.product(productId);
    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("DM"), today.year());
    const qint64 userId = m_accounts.currentUser().id;
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO damage_reports (number, report_date, product_id, from_location_id, quantity, "
                       "reason_id, note, quantity_left, created_at, created_by) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, toStoredDate(today), productId, fromLocationId, quantity, reasonId, note.trimmed(), quantity,
         toStoredTime(m_clock.nowUtc()), userId});
    m_stock.move(productId, fromLocationId, damaged, quantity, today, QStringLiteral("damage"), id, note.trimmed());
    m_audit.record(QStringLiteral("damageReported"), QStringLiteral("%1: %2 %3, %4 %5, %6")
                                                         .arg(number, p.code, p.name, formatQuantity(quantity),
                                                              p.unitSymbol, m_lists.itemName(reasonId)));
    tx.commit();
    return number;
}

QList<DamageReport> DamageService::reports(bool undecidedOnly) const
{
    QList<DamageReport> list;
    QSqlQuery q = m_db.exec(QString::fromLatin1(kColumns) + QStringLiteral(" WHERE d.cancelled = 0")
                            + (undecidedOnly ? QStringLiteral(" AND d.status IN ('open', 'toReturn', 'forSale')")
                                             : QString())
                            + QStringLiteral(" ORDER BY d.id DESC"));
    while (q.next())
        list.append(fromRow(q));
    return list;
}

DamageReport DamageService::damageReport(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kColumns) + QStringLiteral(" WHERE d.id = ?"), {id});
    if (!q.next())
        throw Error(T("damage.unknown"));
    return fromRow(q);
}

void DamageService::writeOff(qint64 id, const QString &note, bool consignorPaid)
{
    m_accounts.requireAdmin();
    const DamageReport d = damageReport(id);
    if (!undecided(d.status) || d.quantityLeft == 0)
        throw Error(T("damage.decided").arg(d.number, damageStatusName(d.status)));
    if (!consignorPaid && m_products.product(d.productId).consignorId != 0)
        throw Error(T("damage.consignedWriteOff").arg(d.productName));
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    m_stock.issue(d.productId, m_lists.damagedLocation(), today, MovementKind::WriteOff, d.quantityLeft,
                  QStringLiteral("damage"), id, false, nullptr, d.reasonId, note.trimmed());
    m_db.exec(QStringLiteral("UPDATE damage_reports SET status = 'writtenOff', quantity_left = 0, decided_at = ?, "
                             "decided_by = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, id});
    m_audit.record(QStringLiteral("damageWrittenOff"), QStringLiteral("%1: %2 %3")
                                                           .arg(d.number, formatQuantity(d.quantityLeft), d.unitSymbol));
    tx.commit();
}

void DamageService::markForReturn(qint64 id)
{
    m_accounts.requireAdmin();
    const DamageReport d = damageReport(id);
    if (d.status != DamageStatus::Open && d.status != DamageStatus::ForSale)
        throw Error(T("damage.decided").arg(d.number, damageStatusName(d.status)));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE damage_reports SET status = 'toReturn', sale_price = NULL, decided_at = ?, "
                             "decided_by = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, id});
    m_audit.record(QStringLiteral("damageToReturn"), d.number);
    tx.commit();
}

void DamageService::putOnSale(qint64 id, qint64 price)
{
    m_accounts.requireAdmin();
    const DamageReport d = damageReport(id);
    if (!undecided(d.status))
        throw Error(T("damage.decided").arg(d.number, damageStatusName(d.status)));
    if (price < 0)
        throw Error(T("products.priceNegative"), QStringLiteral("salePrice"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE damage_reports SET status = 'forSale', sale_price = ?, decided_at = ?, "
                             "decided_by = ? WHERE id = ?"),
              {price, toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, id});
    m_audit.record(QStringLiteral("damageForSale"), d.number);
    tx.commit();
}

void DamageService::backToShop(qint64 id)
{
    m_accounts.requireAdmin();
    const DamageReport d = damageReport(id);
    if (!undecided(d.status) || d.quantityLeft == 0)
        throw Error(T("damage.decided").arg(d.number, damageStatusName(d.status)));
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    m_stock.move(d.productId, m_lists.damagedLocation(), m_lists.shopLocation(), d.quantityLeft, today,
                 QStringLiteral("damage"), id);
    m_db.exec(QStringLiteral("UPDATE damage_reports SET status = 'backToShop', quantity_left = 0, decided_at = ?, "
                             "decided_by = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, id});
    m_audit.record(QStringLiteral("damageBackToShop"), d.number);
    tx.commit();
}

QList<DamageReport> DamageService::onSale(qint64 productId) const
{
    QList<DamageReport> list;
    QSqlQuery q = m_db.exec(QString::fromLatin1(kColumns)
                                + QStringLiteral(" WHERE d.product_id = ? AND d.status = 'forSale' AND d.quantity_left > 0 "
                                                 "AND d.cancelled = 0 ORDER BY d.id"),
                            {productId});
    while (q.next())
        list.append(fromRow(q));
    return list;
}

void DamageService::take(qint64 id, qint64 quantity, DamageStatus whenEmpty)
{
    Q_ASSERT(m_db.transactionDepth() > 0);
    const DamageReport d = damageReport(id);
    if (quantity > d.quantityLeft)
        throw Error(T("damage.notEnoughLeft").arg(d.number, formatQuantity(d.quantityLeft), d.unitSymbol));
    const qint64 left = d.quantityLeft - quantity;
    m_db.exec(QStringLiteral("UPDATE damage_reports SET quantity_left = ?, status = ? WHERE id = ?"),
              {left, left == 0 ? damageStatusCode(whenEmpty) : damageStatusCode(d.status), id});
}

void DamageService::giveBack(qint64 id, qint64 quantity)
{
    Q_ASSERT(m_db.transactionDepth() > 0);
    m_db.exec(QStringLiteral("UPDATE damage_reports SET quantity_left = quantity_left + ?, status = 'forSale' WHERE id = ?"),
              {quantity, id});
}

qint64 DamageService::recordReturned(qint64 productId, qint64 quantity, const QString &note, qint64 returnId)
{
    Q_ASSERT(m_db.transactionDepth() > 0);
    const QDate today = m_clock.today();
    const QString number = nextDocumentNumber(m_db, QStringLiteral("DM"), today.year());
    return m_db.insert(QStringLiteral("INSERT INTO damage_reports (number, report_date, product_id, from_location_id, quantity, "
                                      "note, quantity_left, return_id, created_at, created_by) VALUES "
                                      "(?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                       {number, toStoredDate(today), productId, m_lists.shopLocation(), quantity, note.trimmed(), quantity,
                        returnId, toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
}

void DamageService::cancelReturned(qint64 id)
{
    Q_ASSERT(m_db.transactionDepth() > 0);
    const DamageReport d = damageReport(id);
    if (d.status != DamageStatus::Open || d.quantityLeft != d.quantity)
        throw Error(T("customerReturns.damagedDecided").arg(d.number, damageStatusName(d.status)));
    m_db.exec(QStringLiteral("UPDATE damage_reports SET quantity_left = 0, cancelled = 1 WHERE id = ?"), {id});
}

} // namespace sm

#include "stock.h"

#include "accounts.h"
#include "audit.h"
#include "bookslock.h"
#include "clock.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "lists.h"
#include "money.h"
#include "products.h"
#include "quantity.h"
#include "texts.h"

#include <QSqlQuery>
#include <QStringList>

namespace sm {

namespace {

const char *const kKindCodes[] = {"opening",     "purchase",   "supplierReturn", "sale",       "customerReturn",
                                  "writeOff",    "countGain",  "countLoss",      "transferIn", "transferOut",
                                  "costAdjustment", "consignmentIn", "consignorReturn"};
const char *const kKindNames[] = {
    SM_TEXT_KEY("movementKinds.opening"),        SM_TEXT_KEY("movementKinds.purchase"),
    SM_TEXT_KEY("movementKinds.supplierReturn"), SM_TEXT_KEY("movementKinds.sale"),
    SM_TEXT_KEY("movementKinds.customerReturn"), SM_TEXT_KEY("movementKinds.writeOff"),
    SM_TEXT_KEY("movementKinds.countGain"),      SM_TEXT_KEY("movementKinds.countLoss"),
    SM_TEXT_KEY("movementKinds.transferIn"),     SM_TEXT_KEY("movementKinds.transferOut"),
    SM_TEXT_KEY("movementKinds.costAdjustment"), SM_TEXT_KEY("movementKinds.consignmentIn"),
    SM_TEXT_KEY("movementKinds.consignorReturn")};

// Where each kind of document keeps its number, for showing it beside a movement. Later build steps add theirs.
struct DocumentTable
{
    const char *type;
    const char *table;
};
const DocumentTable kDocumentTables[] = {
    {"count", "stock_counts"},
    {"damage", "damage_reports"},
    {"transfer", "stock_transfers"},
    {"purchase", "purchases"},
    {"supplierReturn", "supplier_returns"},
    {"sale", "sales"},
    {"customerReturn", "customer_returns"},
    {"consignmentReceipt", "consignment_receipts"},
    {"consignorReturn", "consignor_returns"},
};

QString documentNumberExpression()
{
    QString sql = QStringLiteral("CASE m.document_type");
    for (const DocumentTable &d : kDocumentTables)
        sql += QStringLiteral(" WHEN '%1' THEN (SELECT number FROM %2 WHERE id = m.document_id)")
                   .arg(QLatin1String(d.type), QLatin1String(d.table));
    sql += QStringLiteral(" ELSE '' END");
    return sql;
}

qint64 roundUpToStep(qint64 quantity, int decimals)
{
    const qint64 step = pow10(3 - decimals);
    if (quantity <= 0)
        return 0;
    return ((quantity + step - 1) / step) * step;
}

} // namespace

QString movementKindCode(MovementKind kind)
{
    return QString::fromLatin1(kKindCodes[int(kind)]);
}

MovementKind movementKindFromCode(const QString &code)
{
    for (int i = 0; i < kMovementKindCount; ++i) {
        if (code == QLatin1String(kKindCodes[i]))
            return MovementKind(i);
    }
    return MovementKind::Opening;
}

QString movementKindName(MovementKind kind)
{
    return T(kKindNames[int(kind)]);
}

StockService::StockService(Database &db, AuditLog &audit, AccountService &accounts, ListService &lists,
                           ProductService &products, const BooksLock &books, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_lists(lists)
    , m_products(products)
    , m_books(books)
    , m_clock(clock)
{
}

// --- Reading ---------------------------------------------------------------------------------------------------

StockPosition StockService::position(qint64 productId) const
{
    StockPosition p;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT quantity, value, basis_quantity, basis_value FROM stock_values "
                                           "WHERE product_id = ?"),
                            {productId});
    if (q.next()) {
        p.quantity = q.value(0).toLongLong();
        p.value = q.value(1).toLongLong();
        p.basisQuantity = q.value(2).toLongLong();
        p.basisValue = q.value(3).toLongLong();
    }
    return p;
}

qint64 StockService::onHand(qint64 productId, qint64 locationId) const
{
    return m_db.scalarInt(QStringLiteral("SELECT quantity FROM stock_levels WHERE product_id = ? AND location_id = ?"),
                          {productId, locationId});
}

qint64 StockService::onHandForSale(qint64 productId) const
{
    return m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(s.quantity), 0) FROM stock_levels s JOIN locations l ON "
                                         "l.id = s.location_id WHERE s.product_id = ? AND l.kind <> 'damaged'"),
                          {productId});
}

QList<StockLevel> StockService::levels(qint64 productId) const
{
    QList<StockLevel> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT l.id, l.name, s.quantity FROM stock_levels s JOIN locations l ON "
                                           "l.id = s.location_id WHERE s.product_id = ? AND s.quantity <> 0 "
                                           "ORDER BY l.kind = 'shop' DESC, l.kind = 'damaged', l.sort_order, l.name"),
                            {productId});
    while (q.next()) {
        StockLevel s;
        s.locationId = q.value(0).toLongLong();
        s.locationName = q.value(1).toString();
        s.quantity = q.value(2).toLongLong();
        list.append(s);
    }
    return list;
}

qint64 StockService::unitCost(qint64 productId) const
{
    const StockPosition p = position(productId);
    if (p.quantity > 0)
        return mulDiv(p.value, kQuantityOne, p.quantity);
    if (p.hasCostBasis())
        return mulDiv(p.basisValue, kQuantityOne, p.basisQuantity);
    return m_products.product(productId).costPrice;
}

qint64 StockService::valueOut(qint64 productId, qint64 quantity) const
{
    const StockPosition p = position(productId);
    if (p.quantity > 0 && quantity <= p.quantity)
        return quantity == p.quantity ? p.value : mulDiv(p.value, quantity, p.quantity);
    // Going below zero: what is there takes all its value, the rest the last average cost (FR-G7).
    const qint64 covered = qMax<qint64>(0, p.quantity);
    qint64 value = covered > 0 ? p.value : 0;
    const qint64 rest = quantity - covered;
    if (p.hasCostBasis())
        value += mulDiv(rest, p.basisValue, p.basisQuantity);
    else
        value += mulDiv(rest, m_products.product(productId).costPrice, kQuantityOne);
    return value;
}

QList<Movement> StockService::movements(const MovementFilter &f) const
{
    QString sql = QStringLiteral(
        "SELECT m.id, m.product_id, p.code, p.name, u.symbol, m.location_id, l.name, m.movement_date, m.kind, "
        "m.quantity, m.value, m.document_type, coalesce(m.document_id, 0), %1 AS doc_number, coalesce(m.reason_id, 0), "
        "coalesce(r.name, ''), m.note, coalesce(m.reverses_id, 0), "
        "coalesce((SELECT x.id FROM stock_movements x WHERE x.reverses_id = m.id), 0), m.created_at, "
        "coalesce(us.username, '') FROM stock_movements m JOIN products p ON p.id = m.product_id "
        "JOIN units u ON u.id = p.unit_id JOIN locations l ON l.id = m.location_id "
        "LEFT JOIN list_items r ON r.id = m.reason_id LEFT JOIN users us ON us.id = m.created_by WHERE 1 = 1")
                      .arg(documentNumberExpression());
    QVariantList binds;
    if (f.productId != 0) {
        sql += QStringLiteral(" AND m.product_id = ?");
        binds << f.productId;
    }
    if (f.locationId != 0) {
        sql += QStringLiteral(" AND m.location_id = ?");
        binds << f.locationId;
    }
    if (!f.kinds.isEmpty()) {
        QStringList codes;
        for (MovementKind k : f.kinds)
            codes << QLatin1Char('\'') + movementKindCode(k) + QLatin1Char('\'');
        sql += QStringLiteral(" AND m.kind IN (%1)").arg(codes.join(QLatin1Char(',')));
    }
    if (f.from.isValid()) {
        sql += QStringLiteral(" AND m.movement_date >= ?");
        binds << toStoredDate(f.from);
    }
    if (f.to.isValid()) {
        sql += QStringLiteral(" AND m.movement_date <= ?");
        binds << toStoredDate(f.to);
    }
    static const OrderColumns columns = {
        {QStringLiteral("date"), QStringLiteral("m.movement_date")},
        {QStringLiteral("kind"), QStringLiteral("m.kind")},
        {QStringLiteral("product"), QStringLiteral("p.code || ' ' || p.name")},
        {QStringLiteral("location"), QStringLiteral("l.name")},
        {QStringLiteral("quantity"), QStringLiteral("nullif(m.quantity, 0)")},
        {QStringLiteral("value"), QStringLiteral("m.value")},
        {QStringLiteral("document"), QStringLiteral("doc_number")},
        {QStringLiteral("note"), QStringLiteral("CASE WHEN r.name IS NULL OR r.name = '' THEN m.note ELSE r.name END")},
        {QStringLiteral("by"), QStringLiteral("us.username")}};
    sql += orderBy(f.order, columns, QStringLiteral("m.movement_date DESC, m.id DESC"));
    if (f.limit > 0)
        sql += QStringLiteral(" LIMIT %1").arg(f.limit);
    QList<Movement> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next()) {
        Movement m;
        m.id = q.value(0).toLongLong();
        m.productId = q.value(1).toLongLong();
        m.productCode = q.value(2).toString();
        m.productName = q.value(3).toString();
        m.unitSymbol = q.value(4).toString();
        m.locationId = q.value(5).toLongLong();
        m.locationName = q.value(6).toString();
        m.date = fromStoredDate(q.value(7).toString());
        m.kind = movementKindFromCode(q.value(8).toString());
        m.quantity = q.value(9).toLongLong();
        m.value = q.value(10).toLongLong();
        m.documentType = q.value(11).toString();
        m.documentId = q.value(12).toLongLong();
        m.documentNumber = q.value(13).toString();
        m.reasonId = q.value(14).toLongLong();
        m.reasonName = q.value(15).toString();
        m.note = q.value(16).toString();
        m.reversesId = q.value(17).toLongLong();
        m.reversedById = q.value(18).toLongLong();
        m.createdAt = fromStoredTime(q.value(19).toString());
        m.username = q.value(20).toString();
        list.append(m);
    }
    return list;
}

QList<LowStockLine> StockService::lowStock() const
{
    QList<LowStockLine> list;
    QSqlQuery q = m_db.exec(QStringLiteral(
        "SELECT p.id, p.code, p.name, u.symbol, u.decimals, p.reorder_level, coalesce(p.reorder_quantity, 0), "
        "coalesce((SELECT sum(s.quantity) FROM stock_levels s JOIN locations l ON l.id = s.location_id "
        "WHERE s.product_id = p.id AND l.kind <> 'damaged'), 0) AS on_hand, coalesce(p.supplier_id, 0), "
        "coalesce(sp.name, '') FROM products p JOIN units u ON u.id = p.unit_id "
        "LEFT JOIN suppliers sp ON sp.id = p.supplier_id "
        "WHERE p.active = 1 AND p.reorder_level IS NOT NULL AND on_hand <= p.reorder_level "
        "ORDER BY sp.name IS NULL, sp.name COLLATE NOCASE, p.name COLLATE NOCASE"));
    while (q.next()) {
        LowStockLine l;
        l.productId = q.value(0).toLongLong();
        l.code = q.value(1).toString();
        l.name = q.value(2).toString();
        l.unitSymbol = q.value(3).toString();
        const int decimals = q.value(4).toInt();
        l.reorderLevel = q.value(5).toLongLong();
        const qint64 reorderQuantity = q.value(6).toLongLong();
        l.onHand = q.value(7).toLongLong();
        l.supplierId = q.value(8).toLongLong();
        l.supplierName = q.value(9).toString();
        // The reorder quantity, or enough to reach twice the reorder level (FR-G13).
        l.suggested = roundUpToStep(reorderQuantity > 0 ? reorderQuantity : 2 * l.reorderLevel - l.onHand, decimals);
        list.append(l);
    }
    return list;
}

QList<StockTransfer> StockService::transfers(int limit) const
{
    QList<StockTransfer> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT t.id, t.number, t.transfer_date, t.product_id, p.name, "
                                           "t.from_location_id, t.to_location_id, t.quantity, t.note, "
                                           "t.reversed_at IS NOT NULL FROM stock_transfers t JOIN products p ON "
                                           "p.id = t.product_id ORDER BY t.id DESC LIMIT %1")
                                .arg(limit));
    while (q.next()) {
        StockTransfer t;
        t.id = q.value(0).toLongLong();
        t.number = q.value(1).toString();
        t.date = fromStoredDate(q.value(2).toString());
        t.productId = q.value(3).toLongLong();
        t.productName = q.value(4).toString();
        t.fromLocationId = q.value(5).toLongLong();
        t.toLocationId = q.value(6).toLongLong();
        t.quantity = q.value(7).toLongLong();
        t.note = q.value(8).toString();
        t.reversed = q.value(9).toInt() == 1;
        list.append(t);
    }
    return list;
}

QList<qint64> StockService::productsBelowZero() const
{
    QList<qint64> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT DISTINCT product_id FROM stock_levels WHERE quantity < 0"));
    while (q.next())
        list.append(q.value(0).toLongLong());
    return list;
}

// --- Building blocks -------------------------------------------------------------------------------------------

qint64 StockService::insert(qint64 productId, qint64 locationId, const QDate &date, MovementKind kind, qint64 quantity,
                            qint64 value, const QString &documentType, qint64 documentId, qint64 reasonId,
                            const QString &note, qint64 reversesId)
{
    Q_ASSERT(m_db.transactionDepth() > 0);
    m_books.check(date);
    const qint64 userId = m_accounts.currentUser().id;
    return m_db.insert(
        QStringLiteral("INSERT INTO stock_movements (product_id, location_id, movement_date, kind, quantity, value, "
                       "document_type, document_id, reason_id, note, reverses_id, created_at, created_by) "
                       "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {productId, locationId, toStoredDate(date), movementKindCode(kind), quantity, value, documentType,
         documentId == 0 ? QVariant() : QVariant(documentId), reasonId == 0 ? QVariant() : QVariant(reasonId), note,
         reversesId == 0 ? QVariant() : QVariant(reversesId), toStoredTime(m_clock.nowUtc()),
         userId == 0 ? QVariant() : QVariant(userId)});
}

qint64 StockService::receive(qint64 productId, qint64 locationId, const QDate &date, MovementKind kind,
                             qint64 quantity, qint64 value, const QString &documentType, qint64 documentId,
                             const QString &note, qint64 reasonId)
{
    Q_ASSERT(quantity > 0);
    const StockPosition before = position(productId);
    const qint64 id = insert(productId, locationId, date, kind, quantity, value, documentType, documentId, reasonId,
                             note, 0);
    if (before.quantity < 0) {
        // The items sold short take this receipt's cost; the difference goes to the cost of goods sold (FR-G7).
        const qint64 after = before.quantity + quantity;
        const qint64 target = mulDiv(after, value, quantity);
        const qint64 adjustment = target - (before.value + value);
        if (adjustment != 0)
            insert(productId, locationId, date, MovementKind::CostAdjustment, 0, adjustment, documentType, documentId,
                   0, note, 0);
    }
    return id;
}

qint64 StockService::issue(qint64 productId, qint64 locationId, const QDate &date, MovementKind kind, qint64 quantity,
                           const QString &documentType, qint64 documentId, bool allowNegative, qint64 *value,
                           qint64 reasonId, const QString &note)
{
    Q_ASSERT(quantity > 0);
    const qint64 there = onHand(productId, locationId);
    if (!allowNegative && there < quantity) {
        const Product p = m_products.product(productId);
        throw Error(T("stock.notEnough")
                        .arg(formatQuantity(qMax<qint64>(0, there)), p.unitSymbol, p.name,
                             m_lists.location(locationId).name),
                    QStringLiteral("quantity"));
    }
    const qint64 v = valueOut(productId, quantity);
    const qint64 id = insert(productId, locationId, date, kind, -quantity, -v, documentType, documentId, reasonId, note, 0);
    if (value)
        *value = v;
    return id;
}

void StockService::move(qint64 productId, qint64 fromLocation, qint64 toLocation, qint64 quantity, const QDate &date,
                        const QString &documentType, qint64 documentId, const QString &note)
{
    const qint64 there = onHand(productId, fromLocation);
    if (there < quantity) {
        const Product p = m_products.product(productId);
        throw Error(T("stock.notEnough")
                        .arg(formatQuantity(qMax<qint64>(0, there)), p.unitSymbol, p.name,
                             m_lists.location(fromLocation).name),
                    QStringLiteral("quantity"));
    }
    const qint64 value = valueOut(productId, quantity);
    insert(productId, fromLocation, date, MovementKind::TransferOut, -quantity, -value, documentType, documentId, 0,
           note, 0);
    insert(productId, toLocation, date, MovementKind::TransferIn, quantity, value, documentType, documentId, 0, note, 0);
}

qint64 StockService::reverse(qint64 movementId, const QDate &date, const QString &note)
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT product_id, location_id, kind, quantity, value, document_type, "
                                           "coalesce(document_id, 0), coalesce(reason_id, 0), coalesce(reverses_id, 0), "
                                           "movement_date FROM stock_movements WHERE id = ?"),
                            {movementId});
    if (!q.next())
        throw Error(T("stock.unknownMovement"));
    m_books.check(fromStoredDate(q.value(9).toString()));
    if (q.value(8).toLongLong() != 0
        || m_db.scalar(QStringLiteral("SELECT 1 FROM stock_movements WHERE reverses_id = ?"), {movementId}).isValid())
        throw Error(T("stock.alreadyReversed"));
    return insert(q.value(0).toLongLong(), q.value(1).toLongLong(), date, movementKindFromCode(q.value(2).toString()),
                  -q.value(3).toLongLong(), -q.value(4).toLongLong(), q.value(5).toString(), q.value(6).toLongLong(),
                  q.value(7).toLongLong(), note, movementId);
}

// --- The admin's own entries -----------------------------------------------------------------------------------

QString StockService::productLabel(qint64 productId) const
{
    const Product p = m_products.product(productId);
    return QStringLiteral("%1 %2").arg(p.code, p.name);
}

void StockService::checkQuantity(qint64 productId, qint64 quantity) const
{
    const Product p = m_products.product(productId);
    if (quantity <= 0)
        throw Error(T("stock.quantityMissing"), QStringLiteral("quantity"));
    if (!fitsDecimals(quantity, p.unitDecimals))
        throw Error(T("products.quantityDecimals").arg(p.unitName), QStringLiteral("quantity"));
}

void StockService::checkDate(const QDate &date) const
{
    const QDate today = m_clock.today();
    if (!date.isValid())
        throw Error(T("stock.dateMissing"), QStringLiteral("date"));
    if (date > today)
        throw Error(T("dates.notFuture"), QStringLiteral("date"));
    if (date != today && !m_accounts.isAdmin())
        throw Error(T("dates.clerksToday"), QStringLiteral("date"));
}

qint64 StockService::addOpeningStock(qint64 productId, qint64 locationId, qint64 quantity, qint64 unitCost,
                                     const QDate &date, const QString &note)
{
    m_accounts.requireAdmin();
    checkQuantity(productId, quantity);
    checkDate(date);
    if (unitCost < 0)
        throw Error(T("products.priceNegative"), QStringLiteral("unitCost"));
    const Location location = m_lists.location(locationId);
    if (!location.active)
        throw Error(T("stock.locationInactive").arg(location.name), QStringLiteral("location"));
    const qint64 value = mulDiv(quantity, unitCost, kQuantityOne);
    Transaction tx(m_db);
    const qint64 id = receive(productId, locationId, date, MovementKind::Opening, quantity, value,
                              QStringLiteral("opening"), 0, note.trimmed());
    m_audit.record(QStringLiteral("openingStock"), T("auditDetails.stockEntry")
                                                       .arg(productLabel(productId), formatQuantity(quantity),
                                                            location.name, toStoredDate(date)));
    tx.commit();
    return id;
}

qint64 StockService::writeOff(qint64 productId, qint64 locationId, qint64 quantity, qint64 reasonId,
                              const QDate &date, const QString &note)
{
    m_accounts.requireAdmin();
    checkQuantity(productId, quantity);
    checkDate(date);
    if (reasonId == 0 || !m_lists.itemIsOfKind(reasonId, ListKind::WriteOffReason))
        throw Error(T("stock.reasonMissing"), QStringLiteral("reason"));
    const Location location = m_lists.location(locationId);
    Transaction tx(m_db);
    const qint64 id = issue(productId, locationId, date, MovementKind::WriteOff, quantity, QStringLiteral("writeOff"),
                            0, false, nullptr, reasonId, note.trimmed());
    m_audit.record(QStringLiteral("writeOff"), T("auditDetails.stockEntry")
                                                   .arg(productLabel(productId), formatQuantity(quantity), location.name,
                                                        toStoredDate(date))
                                                   + QStringLiteral(", ") + m_lists.itemName(reasonId));
    tx.commit();
    return id;
}

QString StockService::transfer(qint64 productId, qint64 fromLocation, qint64 toLocation, qint64 quantity,
                               const QDate &date, const QString &note)
{
    m_accounts.requireAdmin();
    checkQuantity(productId, quantity);
    checkDate(date);
    if (fromLocation == toLocation)
        throw Error(T("stock.sameLocation"), QStringLiteral("toLocation"));
    const Location from = m_lists.location(fromLocation);
    const Location to = m_lists.location(toLocation);
    if (!to.active)
        throw Error(T("stock.locationInactive").arg(to.name), QStringLiteral("toLocation"));
    Transaction tx(m_db);
    const QString number = nextDocumentNumber(m_db, QStringLiteral("ST"), date.year());
    const qint64 userId = m_accounts.currentUser().id;
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO stock_transfers (number, transfer_date, product_id, from_location_id, to_location_id, "
                       "quantity, note, created_at, created_by) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, toStoredDate(date), productId, fromLocation, toLocation, quantity, note.trimmed(),
         toStoredTime(m_clock.nowUtc()), userId == 0 ? QVariant() : QVariant(userId)});
    move(productId, fromLocation, toLocation, quantity, date, QStringLiteral("transfer"), id, note.trimmed());
    m_audit.record(QStringLiteral("stockTransfer"), T("auditDetails.transfer")
                                                        .arg(number, productLabel(productId), formatQuantity(quantity),
                                                             from.name, to.name));
    tx.commit();
    return number;
}

void StockService::reverseEntry(qint64 movementId, const QString &reason)
{
    m_accounts.requireAdmin();
    if (reason.trimmed().isEmpty())
        throw Error(T("stock.reverseReasonMissing"), QStringLiteral("reason"));
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT product_id, location_id, kind, quantity, document_type, "
                                           "coalesce(document_id, 0), coalesce(reverses_id, 0) FROM stock_movements "
                                           "WHERE id = ?"),
                            {movementId});
    if (!q.next())
        throw Error(T("stock.unknownMovement"));
    const qint64 productId = q.value(0).toLongLong();
    const qint64 locationId = q.value(1).toLongLong();
    const MovementKind kind = movementKindFromCode(q.value(2).toString());
    const qint64 quantity = q.value(3).toLongLong();
    const QString documentType = q.value(4).toString();
    const qint64 documentId = q.value(5).toLongLong();
    if (q.value(6).toLongLong() != 0)
        throw Error(T("stock.cantReverseReversal"));
    const QDate today = m_clock.today();
    const QString note = reason.trimmed();

    Transaction tx(m_db);
    if (kind == MovementKind::Opening) {
        // Only while none of the product has gone out since; otherwise a stock count corrects it (FR-G11).
        if (m_db.scalar(QStringLiteral("SELECT 1 FROM stock_movements WHERE product_id = ? AND id > ? AND quantity < 0 "
                                       "AND kind NOT IN ('transferOut') LIMIT 1"),
                        {productId, movementId})
                .isValid())
            throw Error(T("stock.openingUsed"));
        if (onHand(productId, locationId) < quantity)
            throw Error(T("stock.openingMoved"));
        reverse(movementId, today, note);
    } else if (kind == MovementKind::WriteOff) {
        reverse(movementId, today, note);
    } else if ((kind == MovementKind::TransferOut || kind == MovementKind::TransferIn)
               && documentType == QLatin1String("transfer")) {
        QSqlQuery t = m_db.exec(QStringLiteral("SELECT to_location_id, quantity, reversed_at IS NOT NULL, number FROM "
                                               "stock_transfers WHERE id = ?"),
                                {documentId});
        if (!t.next())
            throw Error(T("stock.unknownMovement"));
        if (t.value(2).toInt() == 1)
            throw Error(T("stock.alreadyReversed"));
        if (onHand(productId, t.value(0).toLongLong()) < t.value(1).toLongLong())
            throw Error(T("stock.transferMoved"));
        QList<qint64> legs;
        QSqlQuery m = m_db.exec(QStringLiteral("SELECT id FROM stock_movements WHERE document_type = 'transfer' AND "
                                               "document_id = ? AND reverses_id IS NULL ORDER BY id DESC"),
                                {documentId});
        while (m.next())
            legs.append(m.value(0).toLongLong());
        // The leg into the destination is undone first, so it never shows less than nothing.
        for (qint64 leg : legs)
            reverse(leg, today, note);
        const qint64 userId = m_accounts.currentUser().id;
        m_db.exec(QStringLiteral("UPDATE stock_transfers SET reversed_at = ?, reversed_by = ?, reverse_reason = ? WHERE id = ?"),
                  {toStoredTime(m_clock.nowUtc()), userId, note, documentId});
    } else {
        throw Error(T("stock.cantReverseHere"));
    }
    m_audit.record(QStringLiteral("stockReversed"), T("auditDetails.reversed")
                                                        .arg(movementKindName(kind), productLabel(productId), note));
    tx.commit();
}

} // namespace sm

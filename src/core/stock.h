#ifndef SM_STOCK_H
#define SM_STOCK_H

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>

#include "listorder.h"

namespace sm {

class AccountService;
class BooksLock;
class AuditLog;
class Clock;
class Database;
class ListService;
class ProductService;

// What caused a stock movement (FR-G5).
enum class MovementKind {
    Opening,
    Purchase,
    SupplierReturn,
    Sale,
    CustomerReturn,
    WriteOff,
    CountGain,
    CountLoss,
    TransferIn,
    TransferOut,
    CostAdjustment,
    ConsignmentIn,
    ConsignorReturn
};
const int kMovementKindCount = 13;
QString movementKindCode(MovementKind kind);
MovementKind movementKindFromCode(const QString &code);
QString movementKindName(MovementKind kind);

// One row of the stock ledger. Quantity (thousandths) and value (home minor units) are signed: positive comes in,
// negative goes out. A cost adjustment has no quantity.
struct Movement
{
    qint64 id = 0;
    qint64 productId = 0;
    QString productCode;
    QString productName;
    QString unitSymbol;
    qint64 locationId = 0;
    QString locationName;
    QDate date;
    MovementKind kind = MovementKind::Opening;
    qint64 quantity = 0;
    qint64 value = 0;
    QString documentType;
    qint64 documentId = 0;
    QString documentNumber;
    qint64 reasonId = 0;
    QString reasonName;
    QString note;
    qint64 reversesId = 0;
    qint64 reversedById = 0;
    QDateTime createdAt;
    QString username;
};

struct MovementFilter
{
    qint64 productId = 0;
    qint64 locationId = 0;
    QList<MovementKind> kinds; // empty for all
    QDate from;                // invalid for no limit
    QDate to;
    int limit = 0;             // newest first; 0 for no limit
    ListOrder order;           // keys: date, kind, product, location, quantity, value, document, note, by
};

// A product's stock and its value (FR-G7).
struct StockPosition
{
    qint64 quantity = 0;      // all locations
    qint64 value = 0;         // home minor units
    // The quantity and value at the last moment there was stock: they give the last average cost.
    qint64 basisQuantity = 0;
    qint64 basisValue = 0;
    bool hasCostBasis() const { return basisQuantity > 0; }
};

struct StockLevel
{
    qint64 locationId = 0;
    QString locationName;
    qint64 quantity = 0;
};

struct LowStockLine
{
    qint64 productId = 0;
    QString code;
    QString name;
    QString unitSymbol;
    qint64 supplierId = 0;
    QString supplierName;
    qint64 onHand = 0;
    qint64 reorderLevel = 0;
    qint64 suggested = 0;
};

struct StockTransfer
{
    qint64 id = 0;
    QString number;
    QDate date;
    qint64 productId = 0;
    QString productName;
    qint64 fromLocationId = 0;
    qint64 toLocationId = 0;
    qint64 quantity = 0;
    QString note;
    bool reversed = false;
};

// The stock ledger (section 6). Stock is valued at weighted average cost in the home currency, one average per
// product over all its locations. Other services write their movements through receive() and issue() inside their
// own transactions; the admin's own entries (opening stock, write-offs, transfers) have methods of their own.
class StockService
{
public:
    StockService(Database &db, AuditLog &audit, AccountService &accounts, ListService &lists,
                 ProductService &products, const BooksLock &books, const Clock &clock);

    // --- Reading ---
    StockPosition position(qint64 productId) const;
    qint64 onHand(qint64 productId, qint64 locationId) const;
    // What can be sold or used: every location except Damaged.
    qint64 onHandForSale(qint64 productId) const;
    QList<StockLevel> levels(qint64 productId) const;
    // The cost of one unit now: the average, the last average while stock is below zero, else the cost price.
    // In home minor units per whole unit, rounded.
    qint64 unitCost(qint64 productId) const;
    // The value a quantity going out takes (FR-G7).
    qint64 valueOut(qint64 productId, qint64 quantity) const;
    QList<Movement> movements(const MovementFilter &filter) const;
    QList<LowStockLine> lowStock() const;
    QList<StockTransfer> transfers(int limit = 200) const;
    // Products sold beyond what was on hand, still below zero (FR-G8).
    QList<qint64> productsBelowZero() const;

    // --- Building blocks for documents, inside the caller's transaction ---
    // Adds stock at a value. If stock was below zero, the items sold short take this cost: a cost adjustment moves
    // the difference into the cost of goods sold. Returns the movement's id.
    qint64 receive(qint64 productId, qint64 locationId, const QDate &date, MovementKind kind, qint64 quantity,
                   qint64 value, const QString &documentType, qint64 documentId, const QString &note = QString(),
                   qint64 reasonId = 0);
    // Takes stock out at the average cost. Throws Error if the location doesn't have enough, unless allowNegative.
    // Returns the movement's id; the value taken goes in *value when given.
    qint64 issue(qint64 productId, qint64 locationId, const QDate &date, MovementKind kind, qint64 quantity,
                 const QString &documentType, qint64 documentId, bool allowNegative, qint64 *value = nullptr,
                 qint64 reasonId = 0, const QString &note = QString());
    // Moves quantity between locations; the value moves with it.
    void move(qint64 productId, qint64 fromLocation, qint64 toLocation, qint64 quantity, const QDate &date,
              const QString &documentType, qint64 documentId, const QString &note = QString());
    // Writes the exact opposite of a movement (both stay in the ledger). Returns the new movement's id.
    qint64 reverse(qint64 movementId, const QDate &date, const QString &note);

    // --- The admin's own entries (FR-G10, FR-G11, FR-G6). Each is one transaction with its audit entry ---
    qint64 addOpeningStock(qint64 productId, qint64 locationId, qint64 quantity, qint64 unitCost, const QDate &date,
                           const QString &note = QString());
    qint64 writeOff(qint64 productId, qint64 locationId, qint64 quantity, qint64 reasonId, const QDate &date,
                    const QString &note = QString());
    QString transfer(qint64 productId, qint64 fromLocation, qint64 toLocation, qint64 quantity, const QDate &date,
                     const QString &note = QString());
    // Reverses opening stock (while none of the product has gone out since), a write-off or a transfer, with a
    // reason.
    void reverseEntry(qint64 movementId, const QString &reason);

    // Checks a quantity typed for a product: above zero and within its unit's decimals. Throws Error.
    void checkQuantity(qint64 productId, qint64 quantity) const;
    // Checks a date for an entry: not in the future; clerks only today (D10). Throws Error.
    void checkDate(const QDate &date) const;

private:
    qint64 insert(qint64 productId, qint64 locationId, const QDate &date, MovementKind kind, qint64 quantity,
                  qint64 value, const QString &documentType, qint64 documentId, qint64 reasonId, const QString &note,
                  qint64 reversesId);
    QString productLabel(qint64 productId) const;

    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    ListService &m_lists;
    ProductService &m_products;
    const BooksLock &m_books;
    const Clock &m_clock;
};

} // namespace sm

#endif

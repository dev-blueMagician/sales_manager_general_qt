#ifndef SM_DAMAGE_H
#define SM_DAMAGE_H

#include <QDate>
#include <QList>
#include <QString>

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class Database;
class ListService;
class ProductService;
class StockService;

// What happens to damaged goods (FR-G9): open until an admin decides.
enum class DamageStatus { Open, WrittenOff, ToReturn, Returned, ForSale, Sold, BackToShop };
QString damageStatusCode(DamageStatus status);
DamageStatus damageStatusFromCode(const QString &code);
QString damageStatusName(DamageStatus status);

struct DamageReport
{
    qint64 id = 0;
    QString number;
    QDate date;
    qint64 productId = 0;
    QString productCode;
    QString productName;
    QString unitSymbol;
    qint64 fromLocationId = 0;
    QString fromLocationName;
    qint64 quantity = 0;
    qint64 quantityLeft = 0; // still in the Damaged location under this report
    qint64 reasonId = 0;
    QString reasonName;
    QString note;
    DamageStatus status = DamageStatus::Open;
    qint64 salePrice = -1;   // for goods put on sale as damaged; -1 for none
    QString reportedBy;
};

class DamageService
{
public:
    DamageService(Database &db, AuditLog &audit, AccountService &accounts, ListService &lists, ProductService &products,
                  StockService &stock, const Clock &clock);

    // Anyone reports damaged goods: they move to the Damaged location today. Returns the report's number.
    QString report(qint64 productId, qint64 fromLocationId, qint64 quantity, qint64 reasonId, const QString &note);
    // Newest first; undecided ones only when asked.
    QList<DamageReport> reports(bool undecidedOnly = false) const;
    DamageReport damageReport(qint64 id) const;

    // An admin's decisions. Throw Error.
    // A consignor's goods are never simply written off: ConsignmentService pays for them first (FR-N6) and says so.
    void writeOff(qint64 id, const QString &note = QString(), bool consignorPaid = false);
    void markForReturn(qint64 id);
    void putOnSale(qint64 id, qint64 price);
    void backToShop(qint64 id);

    // Damaged goods of a product on sale at a lower price, for the sale screen.
    QList<DamageReport> onSale(qint64 productId) const;
    // Inside a sale's or a supplier return's transaction: takes goods off a report's quantity left. A report
    // with nothing left becomes sold or returned.
    void take(qint64 id, qint64 quantity, DamageStatus whenEmpty);
    // Inside a voided sale's transaction: puts goods sold as damaged back on the report, on sale again.
    void giveBack(qint64 id, qint64 quantity);
    // Inside a customer return's transaction: goods that came back damaged are already in the Damaged location;
    // this opens a report for them, for an admin to decide on (FR-S10). Returns its id.
    qint64 recordReturned(qint64 productId, qint64 quantity, const QString &note, qint64 returnId);
    // When that return is voided: the report goes, unless an admin has already decided on it (then Error).
    void cancelReturned(qint64 id);

private:
    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    ListService &m_lists;
    ProductService &m_products;
    StockService &m_stock;
    const Clock &m_clock;
};

} // namespace sm

#endif

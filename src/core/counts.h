#ifndef SM_COUNTS_H
#define SM_COUNTS_H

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

struct StockCount
{
    qint64 id = 0;
    QString number;
    QDate date;
    qint64 locationId = 0;
    QString locationName;
    qint64 categoryId = 0;
    qint64 brandId = 0;
    bool posted = false;
    bool zeroUncounted = false;
    QString note;
    int lines = 0;
    int counted = 0;
};

struct CountLine
{
    qint64 productId = 0;
    QString code;
    QString name;
    QString unitSymbol;
    int unitDecimals = 0;
    qint64 expected = 0;   // on hand now (a draft) or when posted
    qint64 counted = -1;   // -1 for not counted
    qint64 difference = 0; // counted less expected
    qint64 value = 0;      // the difference's value
};

// Stock counts (FR-G12), by the admin: of one location, for everything or one category or brand.
class CountService
{
public:
    CountService(Database &db, AuditLog &audit, AccountService &accounts, ListService &lists, ProductService &products,
                 StockService &stock, const Clock &clock);

    // Starts a draft with a line for every active product in the category or brand (0 for all), and every product
    // with stock in the location. Returns its id.
    qint64 start(qint64 locationId, qint64 categoryId, qint64 brandId, const QDate &date, const QString &note);
    QList<StockCount> counts() const;
    StockCount count(qint64 id) const;
    QList<CountLine> lines(qint64 countId) const;

    // On a draft: sets a counted quantity (-1 clears it).
    void setCounted(qint64 countId, qint64 productId, qint64 quantity);
    // On a draft: adds one of the scanned product (adding the product's line if it has none). Returns its id.
    qint64 scan(qint64 countId, const QString &barcode);
    void setZeroUncounted(qint64 countId, bool zero);

    // Writes the differences against what is on hand now as stock movements. Throws Error.
    void post(qint64 countId);
    // Deletes a draft.
    void cancel(qint64 countId);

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

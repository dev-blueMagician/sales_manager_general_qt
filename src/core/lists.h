#ifndef SM_LISTS_H
#define SM_LISTS_H

#include <QList>
#include <QString>
#include <QVariantList>

namespace sm {

class AccountService;
class AuditLog;
class Database;

// The lists admins edit in Settings > Lists (section 13).
enum class ListKind { Brand, DamageReason, WriteOffReason, ReturnReason, SupplierReturnReason, ExpenseCategory };
const int kListKindCount = 6;
QString listKindCode(ListKind kind);
QString listKindName(ListKind kind);

struct ListItem
{
    qint64 id = 0;
    QString name;
    int sortOrder = 0;
    bool active = true;
};

struct Category
{
    qint64 id = 0;
    QString name;
    qint64 parentId = 0; // 0 for a top-level category
    int sortOrder = 0;
    bool active = true;
    QString path;        // "Tools > Hand tools"
};

struct Unit
{
    qint64 id = 0;
    QString name;
    QString symbol;
    int decimals = 0;
    int sortOrder = 0;
    bool active = true;
};

enum class LocationKind { Shop, Damaged, Other };

struct Location
{
    qint64 id = 0;
    QString name;
    LocationKind kind = LocationKind::Other;
    int sortOrder = 0;
    bool active = true;
};

class ListService
{
public:
    ListService(Database &db, AuditLog &audit, AccountService &accounts);

    // Brands, reasons and expense categories. Changes are for admins only and throw Error.
    QList<ListItem> items(ListKind kind, bool activeOnly = false) const;
    QString itemName(qint64 id) const;
    bool itemIsOfKind(qint64 id, ListKind kind) const;
    qint64 addItem(ListKind kind, const QString &name);
    void renameItem(qint64 id, const QString &name);
    void moveItem(qint64 id, int delta);
    void setItemActive(qint64 id, bool active);
    // Only an item nothing uses can be deleted; others are deactivated.
    void removeItem(qint64 id);

    // Categories, each top-level one followed by its children.
    QList<Category> categories(bool activeOnly = false) const;
    Category category(qint64 id) const;
    // The category and its children, for filtering.
    QList<qint64> categoryAndChildren(qint64 id) const;
    qint64 addCategory(const QString &name, qint64 parentId);
    void renameCategory(qint64 id, const QString &name);
    void moveCategory(qint64 id, int delta);
    void setCategoryActive(qint64 id, bool active);
    void removeCategory(qint64 id);

    QList<Unit> units(bool activeOnly = false) const;
    Unit unit(qint64 id) const;
    qint64 addUnit(const QString &name, const QString &symbol, int decimals);
    // The decimals can change only while no product uses the unit.
    void updateUnit(qint64 id, const QString &name, const QString &symbol, int decimals);
    void moveUnit(qint64 id, int delta);
    void setUnitActive(qint64 id, bool active);
    void removeUnit(qint64 id);

    QList<Location> locations(bool activeOnly = false) const;
    Location location(qint64 id) const;
    qint64 shopLocation() const;
    qint64 damagedLocation() const;
    qint64 addLocation(const QString &name);
    void renameLocation(qint64 id, const QString &name);
    void moveLocation(qint64 id, int delta);
    // The Shop and Damaged locations are always active.
    void setLocationActive(qint64 id, bool active);
    void removeLocation(qint64 id);

    // The starting lists, at first run, in the language of the text file.
    void seedDefaults();

private:
    void reorder(const QString &table, const QString &where, const QVariantList &binds, qint64 id, int delta);
    void removeRow(const QString &table, qint64 id, const QString &what);
    void record(const QString &what, const QString &details);

    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
};

} // namespace sm

#endif

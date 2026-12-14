#include "lists.h"

#include "accounts.h"
#include "audit.h"
#include "db/database.h"
#include "error.h"
#include "texts.h"

#include <QSqlQuery>
#include <QStringList>

namespace sm {

namespace {

const char *const kListCodes[] = {"brand", "damageReason", "writeOffReason", "returnReason", "supplierReturnReason",
                                  "expenseCategory"};
const char *const kListNames[] = {SM_TEXT_KEY("lists.brands"),          SM_TEXT_KEY("lists.damageReasons"),
                                  SM_TEXT_KEY("lists.writeOffReasons"), SM_TEXT_KEY("lists.returnReasons"),
                                  SM_TEXT_KEY("lists.supplierReturnReasons"), SM_TEXT_KEY("lists.expenseCategories")};

QString cleanName(const QString &name)
{
    return name.simplified();
}

LocationKind locationKindFromCode(const QString &code)
{
    if (code == QLatin1String("shop"))
        return LocationKind::Shop;
    if (code == QLatin1String("damaged"))
        return LocationKind::Damaged;
    return LocationKind::Other;
}

} // namespace

QString listKindCode(ListKind kind)
{
    return QString::fromLatin1(kListCodes[int(kind)]);
}

QString listKindName(ListKind kind)
{
    return T(kListNames[int(kind)]);
}

ListService::ListService(Database &db, AuditLog &audit, AccountService &accounts)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
{
}

void ListService::record(const QString &what, const QString &details)
{
    m_audit.record(QStringLiteral("listChanged"), what + QStringLiteral(": ") + details);
}

void ListService::reorder(const QString &table, const QString &where, const QVariantList &binds, qint64 id, int delta)
{
    QList<qint64> ids;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id FROM %1 WHERE %2 ORDER BY sort_order, name").arg(table, where),
                            binds);
    while (q.next())
        ids.append(q.value(0).toLongLong());
    const int from = ids.indexOf(id);
    const int to = from + delta;
    if (from < 0 || to < 0 || to >= ids.size())
        return;
    ids.move(from, to);
    Transaction tx(m_db);
    for (int i = 0; i < ids.size(); ++i)
        m_db.exec(QStringLiteral("UPDATE %1 SET sort_order = ? WHERE id = ?").arg(table), {i + 1, ids.at(i)});
    tx.commit();
}

void ListService::removeRow(const QString &table, qint64 id, const QString &what)
{
    try {
        Transaction tx(m_db);
        m_db.exec(QStringLiteral("DELETE FROM %1 WHERE id = ?").arg(table), {id});
        record(what, T("auditDetails.deleted"));
        tx.commit();
    } catch (const Error &) {
        throw Error(T("lists.inUse"));
    }
}

// --- Simple lists ----------------------------------------------------------------------------------------------

QList<ListItem> ListService::items(ListKind kind, bool activeOnly) const
{
    QList<ListItem> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id, name, sort_order, active FROM list_items WHERE list = ? %1 "
                                           "ORDER BY sort_order, name")
                                .arg(activeOnly ? QStringLiteral("AND active = 1") : QString()),
                            {listKindCode(kind)});
    while (q.next()) {
        ListItem i;
        i.id = q.value(0).toLongLong();
        i.name = q.value(1).toString();
        i.sortOrder = q.value(2).toInt();
        i.active = q.value(3).toInt() == 1;
        list.append(i);
    }
    return list;
}

QString ListService::itemName(qint64 id) const
{
    return m_db.scalar(QStringLiteral("SELECT name FROM list_items WHERE id = ?"), {id}).toString();
}

bool ListService::itemIsOfKind(qint64 id, ListKind kind) const
{
    return m_db.scalar(QStringLiteral("SELECT 1 FROM list_items WHERE id = ? AND list = ?"), {id, listKindCode(kind)})
        .isValid();
}

qint64 ListService::addItem(ListKind kind, const QString &name)
{
    m_accounts.requireAdmin();
    const QString n = cleanName(name);
    if (n.isEmpty())
        throw Error(T("lists.nameMissing"), QStringLiteral("name"));
    if (m_db.scalar(QStringLiteral("SELECT 1 FROM list_items WHERE list = ? AND name = ? COLLATE NOCASE"),
                    {listKindCode(kind), n})
            .isValid())
        throw Error(T("lists.nameTaken").arg(n), QStringLiteral("name"));
    Transaction tx(m_db);
    const qint64 id = m_db.insert(QStringLiteral("INSERT INTO list_items (list, name, sort_order) VALUES (?, ?, "
                                                 "(SELECT coalesce(max(sort_order), 0) + 1 FROM list_items WHERE list = ?))"),
                                  {listKindCode(kind), n, listKindCode(kind)});
    record(listKindName(kind), T("auditDetails.added").arg(n));
    tx.commit();
    return id;
}

void ListService::renameItem(qint64 id, const QString &name)
{
    m_accounts.requireAdmin();
    const QString n = cleanName(name);
    if (n.isEmpty())
        throw Error(T("lists.nameMissing"), QStringLiteral("name"));
    const QString list = m_db.scalar(QStringLiteral("SELECT list FROM list_items WHERE id = ?"), {id}).toString();
    const qint64 other = m_db.scalarInt(QStringLiteral("SELECT id FROM list_items WHERE list = ? AND name = ? COLLATE NOCASE"),
                                        {list, n});
    if (other != 0 && other != id)
        throw Error(T("lists.nameTaken").arg(n), QStringLiteral("name"));
    const QString old = itemName(id);
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE list_items SET name = ? WHERE id = ?"), {n, id});
    record(old, T("auditDetails.renamed").arg(old, n));
    tx.commit();
}

void ListService::moveItem(qint64 id, int delta)
{
    m_accounts.requireAdmin();
    const QString list = m_db.scalar(QStringLiteral("SELECT list FROM list_items WHERE id = ?"), {id}).toString();
    reorder(QStringLiteral("list_items"), QStringLiteral("list = ?"), {list}, id, delta);
}

void ListService::setItemActive(qint64 id, bool active)
{
    m_accounts.requireAdmin();
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE list_items SET active = ? WHERE id = ?"), {active ? 1 : 0, id});
    record(itemName(id), active ? T("auditDetails.activated") : T("auditDetails.deactivated"));
    tx.commit();
}

void ListService::removeItem(qint64 id)
{
    m_accounts.requireAdmin();
    removeRow(QStringLiteral("list_items"), id, itemName(id));
}

// --- Categories ------------------------------------------------------------------------------------------------

QList<Category> ListService::categories(bool activeOnly) const
{
    QList<Category> tops;
    QList<Category> children;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id, name, coalesce(parent_id, 0), sort_order, active FROM categories "
                                           "%1 ORDER BY sort_order, name")
                                .arg(activeOnly ? QStringLiteral("WHERE active = 1") : QString()));
    while (q.next()) {
        Category c;
        c.id = q.value(0).toLongLong();
        c.name = q.value(1).toString();
        c.parentId = q.value(2).toLongLong();
        c.sortOrder = q.value(3).toInt();
        c.active = q.value(4).toInt() == 1;
        (c.parentId == 0 ? tops : children).append(c);
    }
    QList<Category> list;
    for (Category top : tops) {
        top.path = top.name;
        list.append(top);
        for (Category child : children) {
            if (child.parentId == top.id) {
                child.path = top.name + QStringLiteral(" > ") + child.name;
                list.append(child);
            }
        }
    }
    return list;
}

Category ListService::category(qint64 id) const
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT c.id, c.name, coalesce(c.parent_id, 0), c.sort_order, c.active, "
                                           "p.name FROM categories c LEFT JOIN categories p ON p.id = c.parent_id "
                                           "WHERE c.id = ?"),
                            {id});
    if (!q.next())
        throw Error(T("lists.unknownCategory"));
    Category c;
    c.id = q.value(0).toLongLong();
    c.name = q.value(1).toString();
    c.parentId = q.value(2).toLongLong();
    c.sortOrder = q.value(3).toInt();
    c.active = q.value(4).toInt() == 1;
    c.path = c.parentId == 0 ? c.name : q.value(5).toString() + QStringLiteral(" > ") + c.name;
    return c;
}

QList<qint64> ListService::categoryAndChildren(qint64 id) const
{
    QList<qint64> ids{id};
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id FROM categories WHERE parent_id = ?"), {id});
    while (q.next())
        ids.append(q.value(0).toLongLong());
    return ids;
}

qint64 ListService::addCategory(const QString &name, qint64 parentId)
{
    m_accounts.requireAdmin();
    const QString n = cleanName(name);
    if (n.isEmpty())
        throw Error(T("lists.nameMissing"), QStringLiteral("name"));
    if (parentId != 0 && category(parentId).parentId != 0)
        throw Error(T("lists.twoLevels"), QStringLiteral("parent"));
    if (m_db.scalar(QStringLiteral("SELECT 1 FROM categories WHERE coalesce(parent_id, 0) = ? AND name = ? COLLATE NOCASE"),
                    {parentId, n})
            .isValid())
        throw Error(T("lists.nameTaken").arg(n), QStringLiteral("name"));
    Transaction tx(m_db);
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO categories (name, parent_id, sort_order) VALUES (?, ?, (SELECT coalesce(max(sort_order), "
                       "0) + 1 FROM categories WHERE coalesce(parent_id, 0) = ?))"),
        {n, parentId == 0 ? QVariant() : QVariant(parentId), parentId});
    record(T("lists.categories"), T("auditDetails.added").arg(category(id).path));
    tx.commit();
    return id;
}

void ListService::renameCategory(qint64 id, const QString &name)
{
    m_accounts.requireAdmin();
    const Category c = category(id);
    const QString n = cleanName(name);
    if (n.isEmpty())
        throw Error(T("lists.nameMissing"), QStringLiteral("name"));
    const qint64 other = m_db.scalarInt(
        QStringLiteral("SELECT id FROM categories WHERE coalesce(parent_id, 0) = ? AND name = ? COLLATE NOCASE"),
        {c.parentId, n});
    if (other != 0 && other != id)
        throw Error(T("lists.nameTaken").arg(n), QStringLiteral("name"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE categories SET name = ? WHERE id = ?"), {n, id});
    record(T("lists.categories"), T("auditDetails.renamed").arg(c.name, n));
    tx.commit();
}

void ListService::moveCategory(qint64 id, int delta)
{
    m_accounts.requireAdmin();
    const Category c = category(id);
    reorder(QStringLiteral("categories"), QStringLiteral("coalesce(parent_id, 0) = ?"), {c.parentId}, id, delta);
}

void ListService::setCategoryActive(qint64 id, bool active)
{
    m_accounts.requireAdmin();
    const Category c = category(id);
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE categories SET active = ? WHERE id = ?"), {active ? 1 : 0, id});
    record(c.path, active ? T("auditDetails.activated") : T("auditDetails.deactivated"));
    tx.commit();
}

void ListService::removeCategory(qint64 id)
{
    m_accounts.requireAdmin();
    removeRow(QStringLiteral("categories"), id, category(id).path);
}

// --- Units -----------------------------------------------------------------------------------------------------

QList<Unit> ListService::units(bool activeOnly) const
{
    QList<Unit> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id, name, symbol, decimals, sort_order, active FROM units %1 "
                                           "ORDER BY sort_order, name")
                                .arg(activeOnly ? QStringLiteral("WHERE active = 1") : QString()));
    while (q.next()) {
        Unit u;
        u.id = q.value(0).toLongLong();
        u.name = q.value(1).toString();
        u.symbol = q.value(2).toString();
        u.decimals = q.value(3).toInt();
        u.sortOrder = q.value(4).toInt();
        u.active = q.value(5).toInt() == 1;
        list.append(u);
    }
    return list;
}

Unit ListService::unit(qint64 id) const
{
    for (const Unit &u : units()) {
        if (u.id == id)
            return u;
    }
    throw Error(T("lists.unknownUnit"));
}

qint64 ListService::addUnit(const QString &name, const QString &symbol, int decimals)
{
    m_accounts.requireAdmin();
    const QString n = cleanName(name);
    const QString s = symbol.trimmed();
    if (n.isEmpty())
        throw Error(T("lists.nameMissing"), QStringLiteral("name"));
    if (s.isEmpty())
        throw Error(T("lists.symbolMissing"), QStringLiteral("symbol"));
    if (decimals < 0 || decimals > 3)
        throw Error(T("lists.unitDecimals"), QStringLiteral("decimals"));
    if (m_db.scalar(QStringLiteral("SELECT 1 FROM units WHERE name = ?"), {n}).isValid())
        throw Error(T("lists.nameTaken").arg(n), QStringLiteral("name"));
    Transaction tx(m_db);
    const qint64 id = m_db.insert(QStringLiteral("INSERT INTO units (name, symbol, decimals, sort_order) VALUES (?, ?, ?, "
                                                 "(SELECT coalesce(max(sort_order), 0) + 1 FROM units))"),
                                  {n, s, decimals});
    record(T("lists.units"), T("auditDetails.added").arg(n));
    tx.commit();
    return id;
}

void ListService::updateUnit(qint64 id, const QString &name, const QString &symbol, int decimals)
{
    m_accounts.requireAdmin();
    const Unit old = unit(id);
    const QString n = cleanName(name);
    const QString s = symbol.trimmed();
    if (n.isEmpty())
        throw Error(T("lists.nameMissing"), QStringLiteral("name"));
    if (s.isEmpty())
        throw Error(T("lists.symbolMissing"), QStringLiteral("symbol"));
    if (decimals < 0 || decimals > 3)
        throw Error(T("lists.unitDecimals"), QStringLiteral("decimals"));
    if (decimals != old.decimals
        && m_db.scalar(QStringLiteral("SELECT 1 FROM products WHERE unit_id = ?"), {id}).isValid())
        throw Error(T("lists.unitDecimalsFixed").arg(old.name), QStringLiteral("decimals"));
    const qint64 other = m_db.scalarInt(QStringLiteral("SELECT id FROM units WHERE name = ?"), {n});
    if (other != 0 && other != id)
        throw Error(T("lists.nameTaken").arg(n), QStringLiteral("name"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE units SET name = ?, symbol = ?, decimals = ? WHERE id = ?"), {n, s, decimals, id});
    record(T("lists.units"), QStringLiteral("%1 (%2, %3)").arg(n, s).arg(T("currencies.decimalsCount", decimals)));
    tx.commit();
}

void ListService::moveUnit(qint64 id, int delta)
{
    m_accounts.requireAdmin();
    reorder(QStringLiteral("units"), QStringLiteral("1 = 1"), {}, id, delta);
}

void ListService::setUnitActive(qint64 id, bool active)
{
    m_accounts.requireAdmin();
    const Unit u = unit(id);
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE units SET active = ? WHERE id = ?"), {active ? 1 : 0, id});
    record(u.name, active ? T("auditDetails.activated") : T("auditDetails.deactivated"));
    tx.commit();
}

void ListService::removeUnit(qint64 id)
{
    m_accounts.requireAdmin();
    removeRow(QStringLiteral("units"), id, unit(id).name);
}

// --- Locations -------------------------------------------------------------------------------------------------

QList<Location> ListService::locations(bool activeOnly) const
{
    QList<Location> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id, name, kind, sort_order, active FROM locations %1 "
                                           "ORDER BY kind = 'shop' DESC, kind = 'damaged' DESC, sort_order, name")
                                .arg(activeOnly ? QStringLiteral("WHERE active = 1") : QString()));
    while (q.next()) {
        Location l;
        l.id = q.value(0).toLongLong();
        l.name = q.value(1).toString();
        l.kind = locationKindFromCode(q.value(2).toString());
        l.sortOrder = q.value(3).toInt();
        l.active = q.value(4).toInt() == 1;
        list.append(l);
    }
    return list;
}

Location ListService::location(qint64 id) const
{
    for (const Location &l : locations()) {
        if (l.id == id)
            return l;
    }
    throw Error(T("lists.unknownLocation"));
}

qint64 ListService::shopLocation() const
{
    return m_db.scalarInt(QStringLiteral("SELECT id FROM locations WHERE kind = 'shop'"));
}

qint64 ListService::damagedLocation() const
{
    return m_db.scalarInt(QStringLiteral("SELECT id FROM locations WHERE kind = 'damaged'"));
}

qint64 ListService::addLocation(const QString &name)
{
    m_accounts.requireAdmin();
    const QString n = cleanName(name);
    if (n.isEmpty())
        throw Error(T("lists.nameMissing"), QStringLiteral("name"));
    if (m_db.scalar(QStringLiteral("SELECT 1 FROM locations WHERE name = ?"), {n}).isValid())
        throw Error(T("lists.nameTaken").arg(n), QStringLiteral("name"));
    Transaction tx(m_db);
    const qint64 id = m_db.insert(QStringLiteral("INSERT INTO locations (name, kind, sort_order) VALUES (?, 'other', "
                                                 "(SELECT coalesce(max(sort_order), 0) + 1 FROM locations))"),
                                  {n});
    record(T("lists.locations"), T("auditDetails.added").arg(n));
    tx.commit();
    return id;
}

void ListService::renameLocation(qint64 id, const QString &name)
{
    m_accounts.requireAdmin();
    const Location l = location(id);
    const QString n = cleanName(name);
    if (n.isEmpty())
        throw Error(T("lists.nameMissing"), QStringLiteral("name"));
    const qint64 other = m_db.scalarInt(QStringLiteral("SELECT id FROM locations WHERE name = ?"), {n});
    if (other != 0 && other != id)
        throw Error(T("lists.nameTaken").arg(n), QStringLiteral("name"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE locations SET name = ? WHERE id = ?"), {n, id});
    record(T("lists.locations"), T("auditDetails.renamed").arg(l.name, n));
    tx.commit();
}

void ListService::moveLocation(qint64 id, int delta)
{
    m_accounts.requireAdmin();
    reorder(QStringLiteral("locations"), QStringLiteral("kind = 'other'"), {}, id, delta);
}

void ListService::setLocationActive(qint64 id, bool active)
{
    m_accounts.requireAdmin();
    const Location l = location(id);
    if (!active && l.kind != LocationKind::Other)
        throw Error(T("lists.locationAlwaysActive").arg(l.name));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE locations SET active = ? WHERE id = ?"), {active ? 1 : 0, id});
    record(l.name, active ? T("auditDetails.activated") : T("auditDetails.deactivated"));
    tx.commit();
}

void ListService::removeLocation(qint64 id)
{
    m_accounts.requireAdmin();
    const Location l = location(id);
    if (l.kind != LocationKind::Other)
        throw Error(T("lists.locationAlwaysActive").arg(l.name));
    removeRow(QStringLiteral("locations"), id, l.name);
}

// --- Starting lists --------------------------------------------------------------------------------------------

void ListService::seedDefaults()
{
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("INSERT INTO locations (name, kind, sort_order) VALUES (?, 'shop', 0)"), {T("seed.shop")});
    m_db.exec(QStringLiteral("INSERT INTO locations (name, kind, sort_order) VALUES (?, 'damaged', 0)"),
              {T("seed.damaged")});
    struct SeedUnit
    {
        const char *name;
        const char *symbol;
        int decimals;
    };
    const SeedUnit units[] = {{SM_TEXT_KEY("seed.unitPiece"), SM_TEXT_KEY("seed.unitPieceSymbol"), 0},
                              {SM_TEXT_KEY("seed.unitKg"), SM_TEXT_KEY("seed.unitKgSymbol"), 3},
                              {SM_TEXT_KEY("seed.unitGram"), SM_TEXT_KEY("seed.unitGramSymbol"), 0},
                              {SM_TEXT_KEY("seed.unitMetre"), SM_TEXT_KEY("seed.unitMetreSymbol"), 2},
                              {SM_TEXT_KEY("seed.unitLitre"), SM_TEXT_KEY("seed.unitLitreSymbol"), 3},
                              {SM_TEXT_KEY("seed.unitBox"), SM_TEXT_KEY("seed.unitBoxSymbol"), 0},
                              {SM_TEXT_KEY("seed.unitPack"), SM_TEXT_KEY("seed.unitPackSymbol"), 0}};
    int order = 1;
    for (const SeedUnit &u : units)
        m_db.exec(QStringLiteral("INSERT INTO units (name, symbol, decimals, sort_order) VALUES (?, ?, ?, ?)"),
                  {T(u.name), T(u.symbol), u.decimals, order++});

    // Each starting list is a text with its items separated by "|".
    const struct
    {
        ListKind kind;
        const char *items;
    } lists[] = {{ListKind::DamageReason, SM_TEXT_KEY("seed.damageReasons")},
                 {ListKind::WriteOffReason, SM_TEXT_KEY("seed.writeOffReasons")},
                 {ListKind::ReturnReason, SM_TEXT_KEY("seed.returnReasons")},
                 {ListKind::SupplierReturnReason, SM_TEXT_KEY("seed.supplierReturnReasons")},
                 {ListKind::ExpenseCategory, SM_TEXT_KEY("seed.expenseCategories")}};
    for (const auto &l : lists) {
        order = 1;
        for (const QString &item : T(l.items).split(QLatin1Char('|'), QString::SkipEmptyParts))
            m_db.exec(QStringLiteral("INSERT INTO list_items (list, name, sort_order) VALUES (?, ?, ?)"),
                      {listKindCode(l.kind), item.trimmed(), order++});
    }
    tx.commit();
}

} // namespace sm

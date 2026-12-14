#ifndef SM_LISTORDER_H
#define SM_LISTORDER_H

#include <QList>
#include <QPair>
#include <QString>

namespace sm {

// The order a list that shows only its newest rows is loaded in (NFR-12): one of the keys that list knows, up or
// down. With no key, or one the list doesn't know, the list keeps its usual order (newest first), so a screen can
// never order by anything but the list's own columns.
struct ListOrder
{
    QString key;
    bool descending = false;
};

// A list's sortable columns: each key with the SQL expression it orders by.
typedef QList<QPair<QString, QString>> OrderColumns;

// " ORDER BY ...": the column the order names, with empty values (NULL or '') last either way, then the list's usual
// order to break ties; or the usual order alone.
QString orderBy(const ListOrder &order, const OrderColumns &columns, const QString &usual);

} // namespace sm

#endif

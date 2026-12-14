#include "listorder.h"

namespace sm {

QString orderBy(const ListOrder &order, const OrderColumns &columns, const QString &usual)
{
    for (const QPair<QString, QString> &column : columns) {
        if (column.first != order.key)
            continue;
        const QString &e = column.second;
        return QStringLiteral(" ORDER BY CASE WHEN (%1) IS NULL OR (%1) = '' THEN 1 ELSE 0 END, (%1) COLLATE NOCASE %2, %3")
            .arg(e, order.descending ? QStringLiteral("DESC") : QStringLiteral("ASC"), usual);
    }
    return QStringLiteral(" ORDER BY ") + usual;
}

} // namespace sm

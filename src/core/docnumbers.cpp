#include "docnumbers.h"

#include "db/database.h"

namespace sm {

QString nextDocumentNumber(Database &db, const QString &prefix, int year)
{
    db.exec(QStringLiteral("INSERT INTO document_numbers (prefix, year, last) VALUES (?, ?, 1) "
                           "ON CONFLICT (prefix, year) DO UPDATE SET last = last + 1"),
            {prefix, year});
    const qint64 n = db.scalarInt(QStringLiteral("SELECT last FROM document_numbers WHERE prefix = ? AND year = ?"),
                                  {prefix, year});
    return QStringLiteral("%1-%2-%3").arg(prefix).arg(year).arg(n, 6, 10, QLatin1Char('0'));
}

} // namespace sm

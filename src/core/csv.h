#ifndef SM_CSV_H
#define SM_CSV_H

#include <QList>
#include <QString>
#include <QStringList>

namespace sm {
namespace csv {

// One field, quoted when it holds the separator, a quote, a line break or a semicolon.
QString field(const QString &value);
// One line of fields joined by commas.
QString line(const QStringList &fields);
// Splits one line into fields; quotes and doubled quotes are understood.
QStringList parseLine(const QString &line, QChar separator = QLatin1Char(','));
// The separator a file uses, from its header line: a semicolon if it has more of them than commas.
QChar detectSeparator(const QString &headerLine);

// Writes rows (the first being the headers) as UTF-8 with a byte order mark, which Excel needs to read accents.
// Throws Error.
void writeFile(const QString &path, const QList<QStringList> &rows);
// Reads every line of a UTF-8 file (a byte order mark is skipped), without the line breaks. Throws Error.
QStringList readLines(const QString &path);

} // namespace csv
} // namespace sm

#endif

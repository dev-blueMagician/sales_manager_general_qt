#include "issuelog.h"

#include "clock.h"
#include "csv.h"
#include "error.h"
#include "texts.h"

#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QTextStream>

namespace sm {
namespace licence {

namespace {

const char kHeader[] = "issued_utc,kind,machine_code,note,issued";

} // namespace

IssueLog::IssueLog(const QString &path)
    : m_path(path)
{
}

void IssueLog::append(const Entry &entry)
{
    const bool isNew = !QFileInfo::exists(m_path) || QFileInfo(m_path).size() == 0;
    QFile file(m_path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        throw Error(T("vendorKey.cantWriteLog").arg(m_path));
    QTextStream out(&file);
    out.setCodec("UTF-8");
    if (isNew)
        out << kHeader << '\n';
    QString note = entry.note;
    note.replace(QLatin1Char('\n'), QLatin1Char(' '));
    note.replace(QLatin1Char('\r'), QLatin1Char(' '));
    out << csv::field(toStoredTime(entry.issuedUtc)) << ',' << csv::field(entry.kind) << ','
        << csv::field(entry.machineCode) << ',' << csv::field(note) << ',' << csv::field(entry.issued) << '\n';
    out.flush();
    if (out.status() != QTextStream::Ok || !file.flush())
        throw Error(T("vendorKey.cantWriteLog").arg(m_path));
}

QList<IssueLog::Entry> IssueLog::entries() const
{
    QList<Entry> list;
    QFile file(m_path);
    if (!file.exists())
        return list;
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        throw Error(T("vendorKey.cantReadLog").arg(m_path));
    QTextStream in(&file);
    in.setCodec("UTF-8");
    bool first = true;
    while (!in.atEnd()) {
        const QString line = in.readLine();
        if (first) {
            first = false;
            if (line.startsWith(QLatin1String("issued_utc")))
                continue;
        }
        if (line.trimmed().isEmpty())
            continue;
        const QStringList f = csv::parseLine(line);
        if (f.size() < 5)
            continue;
        Entry e;
        e.issuedUtc = fromStoredTime(f.at(0));
        e.kind = f.at(1);
        e.machineCode = f.at(2);
        e.note = f.at(3);
        e.issued = f.at(4);
        list.append(e);
    }
    return list;
}

} // namespace licence
} // namespace sm

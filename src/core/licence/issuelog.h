#ifndef SM_ISSUELOG_H
#define SM_ISSUELOG_H

#include <QDateTime>
#include <QList>
#include <QString>

namespace sm {
namespace licence {

// The key generator's log of every key and code it issued (FR-L5): issued_keys.csv beside the private key file,
// one row per key, in UTF-8 with a header row.
class IssueLog
{
public:
    struct Entry
    {
        QDateTime issuedUtc;
        QString kind;        // "licence" or "reset"
        QString machineCode; // for a reset, the request's machine code part
        QString note;
        QString issued;      // the key or code itself
    };

    explicit IssueLog(const QString &path);

    QString path() const { return m_path; }
    // Adds a row, making the file with its header if needed. Throws Error.
    void append(const Entry &entry);
    // All rows, oldest first. Throws Error if the file exists but can't be read.
    QList<Entry> entries() const;

private:
    QString m_path;
};


} // namespace licence
} // namespace sm

#endif

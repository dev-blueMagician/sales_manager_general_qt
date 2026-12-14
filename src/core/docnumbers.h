#ifndef SM_DOCNUMBERS_H
#define SM_DOCNUMBERS_H

#include <QString>

namespace sm {

class Database;

// Document numbers such as "S-2026-000123" (section 16, Data model). Each prefix counts from 1 each year and a
// number is never reused, voided documents included. Call inside the transaction that saves the document.
QString nextDocumentNumber(Database &db, const QString &prefix, int year);

} // namespace sm

#endif

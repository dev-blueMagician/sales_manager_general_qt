#ifndef SM_BOOKSLOCK_H
#define SM_BOOKSLOCK_H

#include <QDate>

namespace sm {

class AccountService;
class AuditLog;
class Database;
class SettingsService;

// FR-F6: the lock date. Up to it nothing can be entered, voided or reversed. The stock and money ledgers check it
// for every row they write, so every document is covered; triggers in the database are the last defence.
class BooksLock
{
public:
    BooksLock(Database &db, SettingsService &settings, AuditLog &audit, AccountService &accounts);

    // Invalid when the books aren't locked.
    QDate lockedUpTo() const;
    // Admins only; an invalid date unlocks. Recorded in the audit log.
    void setLockedUpTo(const QDate &date);
    // Throws Error (field "date") if the date is on or before the lock date.
    void check(const QDate &date) const;

private:
    Database &m_db;
    SettingsService &m_settings;
    AuditLog &m_audit;
    AccountService &m_accounts;
};

} // namespace sm

#endif

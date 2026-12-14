#include "bookslock.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "db/database.h"
#include "error.h"
#include "settings.h"
#include "texts.h"

namespace sm {

BooksLock::BooksLock(Database &db, SettingsService &settings, AuditLog &audit, AccountService &accounts)
    : m_db(db)
    , m_settings(settings)
    , m_audit(audit)
    , m_accounts(accounts)
{
}

QDate BooksLock::lockedUpTo() const
{
    return fromStoredDate(m_settings.value(setting::kLockDate));
}

void BooksLock::setLockedUpTo(const QDate &date)
{
    m_accounts.requireAdmin();
    const QDate old = lockedUpTo();
    if (old == date || (!old.isValid() && !date.isValid()))
        return;
    Transaction tx(m_db);
    if (date.isValid())
        m_settings.setValue(setting::kLockDate, toStoredDate(date));
    else
        m_settings.remove(setting::kLockDate);
    m_audit.record(QStringLiteral("lockDateChanged"),
                   T("auditDetails.lockDate")
                       .arg(old.isValid() ? toStoredDate(old) : T("books.notLocked"),
                            date.isValid() ? toStoredDate(date) : T("books.notLocked")));
    tx.commit();
}

void BooksLock::check(const QDate &date) const
{
    const QDate locked = lockedUpTo();
    if (locked.isValid() && date.isValid() && date <= locked)
        throw Error(T("books.locked").arg(toStoredDate(date), toStoredDate(locked)), QStringLiteral("date"));
}

} // namespace sm

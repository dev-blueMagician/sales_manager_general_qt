#ifndef SM_SHOP_H
#define SM_SHOP_H

#include <QString>

namespace sm {

class AccountService;
class AuditLog;
class Database;
class SettingsService;

// The shop's details and the general settings (section 13), as Settings > General shows them.
struct ShopDetails
{
    QString name;
    QString address;
    QString phone;
    QString taxNumber;
    int idleLockMinutes = 10;
};

class ShopService
{
public:
    ShopService(Database &db, SettingsService &settings, AuditLog &audit, AccountService &accounts);

    ShopDetails details() const;
    // Admins only. Throws Error.
    void save(const ShopDetails &details);

private:
    Database &m_db;
    SettingsService &m_settings;
    AuditLog &m_audit;
    AccountService &m_accounts;
};

} // namespace sm

#endif

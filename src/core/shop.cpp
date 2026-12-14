#include "shop.h"

#include "accounts.h"
#include "audit.h"
#include "db/database.h"
#include "error.h"
#include "settings.h"
#include "texts.h"

#include <QStringList>

namespace sm {

ShopService::ShopService(Database &db, SettingsService &settings, AuditLog &audit, AccountService &accounts)
    : m_db(db)
    , m_settings(settings)
    , m_audit(audit)
    , m_accounts(accounts)
{
}

ShopDetails ShopService::details() const
{
    ShopDetails d;
    d.name = m_settings.value(setting::kShopName);
    d.address = m_settings.value(setting::kShopAddress);
    d.phone = m_settings.value(setting::kShopPhone);
    d.taxNumber = m_settings.value(setting::kShopTaxNumber);
    d.idleLockMinutes = m_settings.idleLockMinutes();
    return d;
}

void ShopService::save(const ShopDetails &details)
{
    m_accounts.requireAdmin();
    ShopDetails d = details;
    d.name = d.name.trimmed();
    d.address = d.address.trimmed();
    d.phone = d.phone.trimmed();
    d.taxNumber = d.taxNumber.trimmed();
    if (d.name.isEmpty())
        throw Error(T("firstRun.shopNameMissing"), QStringLiteral("shopName"));
    if (d.idleLockMinutes < 1 || d.idleLockMinutes > 60)
        throw Error(T("settings.idleLockRange"), QStringLiteral("idleLock"));

    const ShopDetails old = this->details();
    QStringList changed;
    if (old.name != d.name)
        changed << T("settings.shopName");
    if (old.address != d.address)
        changed << T("settings.address");
    if (old.phone != d.phone)
        changed << T("settings.phone");
    if (old.taxNumber != d.taxNumber)
        changed << T("settings.taxNumber");
    if (old.idleLockMinutes != d.idleLockMinutes)
        changed << T("settings.idleLock");
    if (changed.isEmpty())
        return;

    Transaction tx(m_db);
    m_settings.setValue(setting::kShopName, d.name);
    m_settings.setValue(setting::kShopAddress, d.address);
    m_settings.setValue(setting::kShopPhone, d.phone);
    m_settings.setValue(setting::kShopTaxNumber, d.taxNumber);
    m_settings.setInt(setting::kIdleLockMinutes, d.idleLockMinutes);
    m_audit.record(QStringLiteral("settingsChanged"), changed.join(QStringLiteral(", ")));
    tx.commit();
}

} // namespace sm

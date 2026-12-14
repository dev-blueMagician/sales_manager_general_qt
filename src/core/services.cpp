#include "services.h"

#include "datadir.h"
#include "db/database.h"

namespace sm {

// The currency and account services refer to each other; each only keeps the other's reference while being built.
Services::Services(Database &db, const Clock &clock, const QString &dataDir)
    : db(db)
    , clock(clock)
    , dataDir(dataDir)
    , settings(db)
    , audit(db, clock)
    , currencies(db, audit, settings, accounts, clock)
    , accounts(db, audit, settings, currencies, clock)
    , licence(licencePath(dataDir), audit)
    , shop(db, settings, audit, accounts)
    , lists(db, audit, accounts)
    , books(db, settings, audit, accounts)
    , money(db, audit, accounts, currencies, books, clock)
    , products(db, audit, settings, accounts, currencies, lists, clock)
    , stock(db, audit, accounts, lists, products, books, clock)
    , damage(db, audit, accounts, lists, products, stock, clock)
    , counts(db, audit, accounts, lists, products, stock, clock)
    , productImport(db, accounts, currencies, lists, products, stock, clock)
    , suppliers(db, audit, accounts, currencies, products, clock)
    , payables(db, audit, accounts, currencies, money, clock)
    , purchases(db, audit, accounts, settings, currencies, lists, products, stock, suppliers, payables, clock)
    , supplierReturns(db, audit, accounts, currencies, lists, products, stock, damage, money, suppliers, payables, clock)
    , approvals(db, audit, accounts, clock)
    , receivables(db, accounts, clock)
    , customers(db, audit, accounts, settings, receivables, clock)
    , eshops(db, audit, accounts, currencies, money, lists, products, stock, clock)
    , consignment(db, audit, accounts, settings, currencies, money, lists, products, stock, damage, suppliers, clock)
    , sales(db, audit, accounts, approvals, settings, currencies, lists, products, stock, damage, money, customers,
            receivables, eshops, consignment, clock)
    , returns(db, audit, accounts, approvals, settings, currencies, lists, products, stock, damage, money, customers,
              receivables, sales, eshops, consignment, clock)
    , deliveries(db, audit, accounts, currencies, money, receivables, sales, returns, clock)
    , printSettings(db, settings, accounts, audit)
    , customerPayments(db, audit, accounts, currencies, money, customers, receivables, clock)
    , expenses(db, audit, accounts, settings, currencies, lists, money, clock)
    , transfers(db, audit, accounts, currencies, money, clock)
    , dayCloses(db, audit, accounts, settings, approvals, currencies, money, books, clock)
    , reports(db, accounts, settings, currencies, lists, stock, money, purchases, payables, receivables, customerPayments,
              consignment, eshops, deliveries, shop, clock)
    , backups(db, clock, dataDir, settings, audit, accounts)
{
    currencies.setCashDrawerMaker([this](const QString &code) { money.ensureCashDrawer(code); });
}

QString Services::shopName() const
{
    return settings.value(setting::kShopName);
}

void Services::firstRun(const QString &shopName, const Currency &home, const QString &username,
                        const QString &password, const QString &passwordAgain)
{
    Transaction tx(db);
    accounts.firstRun(shopName, home, username, password, passwordAgain);
    lists.seedDefaults();
    money.seedDefaults(currencies.home());
    tx.commit();
}

} // namespace sm

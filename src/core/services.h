#ifndef SM_SERVICES_H
#define SM_SERVICES_H

#include "accounts.h"
#include "approvals.h"
#include "audit.h"
#include "backup.h"
#include "bookslock.h"
#include "clock.h"
#include "counts.h"
#include "currencies.h"
#include "customerpayments.h"
#include "customerreturns.h"
#include "dayclose.h"
#include "consignment.h"
#include "customers.h"
#include "damage.h"
#include "deliveries.h"
#include "eshops.h"
#include "expenses.h"
#include "licenceservice.h"
#include "lists.h"
#include "moneyaccounts.h"
#include "payables.h"
#include "productimport.h"
#include "products.h"
#include "purchases.h"
#include "printsettings.h"
#include "reports.h"
#include "sales.h"
#include "settings.h"
#include "shop.h"
#include "stock.h"
#include "supplierreturns.h"
#include "suppliers.h"
#include "transfers.h"

#include <QString>

namespace sm {

class Clock;
class Database;

// Every service, built once over an open, migrated database. The screens get this and use only the services,
// never SQL (section 16, Layers).
class Services
{
public:
    Services(Database &db, const Clock &clock, const QString &dataDir);

    Database &db;
    const Clock &clock;
    const QString dataDir;

    SettingsService settings;
    AuditLog audit;
    CurrencyService currencies;
    AccountService accounts;
    LicenceService licence;
    ShopService shop;
    ListService lists;
    BooksLock books;
    MoneyService money;
    ProductService products;
    StockService stock;
    DamageService damage;
    CountService counts;
    ProductImport productImport;
    SupplierService suppliers;
    PayablesService payables;
    PurchaseService purchases;
    SupplierReturnService supplierReturns;
    ApprovalService approvals;
    ReceivablesService receivables;
    CustomerService customers;
    EshopService eshops;
    ConsignmentService consignment;
    SaleService sales;
    ReturnService returns;
    DeliveryService deliveries;
    PrintSettings printSettings;
    CustomerPaymentService customerPayments;
    ExpenseService expenses;
    TransferService transfers;
    DayCloseService dayCloses;
    ReportService reports;
    BackupService backups;

    QString shopName() const;

    // First run (FR-A1) with the starting lists, money accounts and payment methods, in one step. Throws Error.
    void firstRun(const QString &shopName, const Currency &home, const QString &username, const QString &password,
                  const QString &passwordAgain);
};

} // namespace sm

#endif

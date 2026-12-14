#ifndef SM_SETTINGS_H
#define SM_SETTINGS_H

#include <QString>

namespace sm {

class Database;

// The names of the settings kept in the database (section 13).
namespace setting {
const char *const kShopName = "shop.name";
const char *const kShopAddress = "shop.address";
const char *const kShopPhone = "shop.phone";
const char *const kShopTaxNumber = "shop.taxNumber";
const char *const kHomeCurrency = "money.homeCurrency";
const char *const kIdleLockMinutes = "security.idleLockMinutes";
const char *const kResetNonce = "security.resetNonce";
const char *const kNextInStoreBarcode = "barcodes.nextInStore";
const char *const kAutoInStoreBarcode = "barcodes.autoInStore";
const char *const kPriceAlert = "purchasing.priceAlert";
const char *const kCustomerTerms = "customers.paymentTerms";
const char *const kDiscountLimit = "sales.clerkDiscountLimit";
const char *const kReturnDays = "sales.returnDays";
const char *const kBelowZeroFreely = "sales.belowZeroWithoutAsking";
const char *const kReceiptPaper = "receipts.paper";
const char *const kReceiptHeader = "receipts.header";
const char *const kReceiptFooter = "receipts.footer";
const char *const kReturnPolicy = "receipts.returnPolicy";
const char *const kPrintAfterSale = "receipts.printAfterSale";
const char *const kReceiptPrinter = "receipts.printer";
const char *const kReceiptLogo = "receipts.logo";
const char *const kLabelLayout = "labels.layout";
const char *const kLabelPrinter = "labels.printer";
const char *const kLockDate = "books.lockDate"; // the triggers of migration 6 read this key too
const char *const kClerkExpenses = "money.clerkExpenses";
const char *const kCashDifferenceLimit = "money.cashDifferenceLimit";
const char *const kConsignmentAgeDays = "consignment.ageDays";
const char *const kLastBackupCopy = "backup.lastCopy";
} // namespace setting

// Key and value pairs in the settings table. Callers write the audit entry for what they change.
class SettingsService
{
public:
    explicit SettingsService(Database &db);

    QString value(const char *key, const QString &fallback = QString()) const;
    qint64 intValue(const char *key, qint64 fallback) const;
    bool boolValue(const char *key, bool fallback) const;
    bool contains(const char *key) const;

    void setValue(const char *key, const QString &value);
    void setInt(const char *key, qint64 value);
    void setBool(const char *key, bool value);
    void remove(const char *key);

    // The idle lock minutes (FR-A6): 10 unless set, always from 1 to 60.
    int idleLockMinutes() const;

private:
    Database &m_db;
};

} // namespace sm

#endif

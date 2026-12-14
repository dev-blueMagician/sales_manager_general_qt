#ifndef SM_SUPPLIERRETURNS_H
#define SM_SUPPLIERRETURNS_H

#include <QDate>
#include <QList>
#include <QString>

#include "listorder.h"

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class CurrencyService;
class DamageService;
class Database;
class ListService;
class MoneyService;
class PayablesService;
class ProductService;
class StockService;
class SupplierService;

struct SupplierReturnLineInput
{
    qint64 purchaseLineId = 0; // the purchase line the goods came from; 0 without a purchase
    qint64 productId = 0;      // needed without a purchase line
    qint64 locationId = 0;     // where the goods leave from; the Shop when not given
    qint64 damageReportId = 0; // damaged goods marked to go back (FR-G9)
    qint64 quantity = 0;
    qint64 credit = -1;        // in the return's currency; -1 for the price paid (FR-P6)
};

enum class ReturnSettlement { CreditNote, Refund };

struct SupplierReturnInput
{
    qint64 supplierId = 0;
    qint64 purchaseId = 0; // 0 for goods returned without their purchase
    QDate date;
    QString currency;      // without a purchase: the supplier's currency when not given
    qint64 reasonId = 0;
    QString note;
    ReturnSettlement settlement = ReturnSettlement::CreditNote;
    qint64 refundAccountId = 0; // for a refund: the account the money goes into
    qint64 refundAmount = 0;    // in that account's currency; 0 for the credit at the day's rates
    QList<SupplierReturnLineInput> lines;
};

struct SupplierReturnLine
{
    qint64 id = 0;
    qint64 purchaseLineId = 0;
    qint64 productId = 0;
    QString productName;
    QString unitSymbol;
    qint64 locationId = 0;
    qint64 quantity = 0;
    qint64 credit = 0;
    qint64 stockValue = 0;
};

struct SupplierReturn
{
    qint64 id = 0;
    QString number;
    qint64 supplierId = 0;
    QString supplierName;
    qint64 purchaseId = 0;
    QString purchaseNumber;
    QDate date;
    QString currency;
    qint64 credit = 0;
    qint64 homeCredit = 0;
    ReturnSettlement settlement = ReturnSettlement::CreditNote;
    QString reasonName;
    QString note;
    bool reversed = false;
    QList<SupplierReturnLine> lines;
};

// What can still go back from a purchase line.
struct ReturnableLine
{
    qint64 purchaseLineId = 0;
    qint64 productId = 0;
    QString productName;
    QString unitSymbol;
    int unitDecimals = 0;
    qint64 bought = 0;
    qint64 returned = 0;
    qint64 left() const { return bought - returned; }
    qint64 netTotal = 0; // what the whole line cost, in the purchase's currency
};

// Returns to suppliers (FR-P6). Admins only.
class SupplierReturnService
{
public:
    SupplierReturnService(Database &db, AuditLog &audit, AccountService &accounts, CurrencyService &currencies,
                          ListService &lists, ProductService &products, StockService &stock, DamageService &damage,
                          MoneyService &money, SupplierService &suppliers, PayablesService &payables,
                          const Clock &clock);

    QList<ReturnableLine> returnable(qint64 purchaseId) const;
    // The credit for returning a quantity of a purchase line: its share of what the line cost; the last of the line
    // takes exactly what is left.
    qint64 defaultCredit(qint64 purchaseLineId, qint64 quantity) const;
    qint64 post(const SupplierReturnInput &input);
    void reverse(qint64 id, const QString &reason);
    // Newest first unless ordered otherwise (keys: number, date, supplier, credit).
    QList<SupplierReturn> returns(qint64 supplierId = 0, int limit = 500, const ListOrder &order = ListOrder()) const;
    SupplierReturn supplierReturn(qint64 id) const;

private:
    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    CurrencyService &m_currencies;
    ListService &m_lists;
    ProductService &m_products;
    StockService &m_stock;
    DamageService &m_damage;
    MoneyService &m_money;
    SupplierService &m_suppliers;
    PayablesService &m_payables;
    const Clock &m_clock;
};

} // namespace sm

#endif

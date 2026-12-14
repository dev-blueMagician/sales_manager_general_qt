#ifndef SM_CONSIGNMENT_H
#define SM_CONSIGNMENT_H

#include "listorder.h"
#include "payout.h"

#include <QDate>
#include <QList>
#include <QString>
#include <QStringList>

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class CurrencyService;
class Database;
class DamageService;
class ListService;
class MoneyService;
class ProductService;
class SettingsService;
class StockService;
class SupplierService;
struct Product;

struct ConsignmentLineInput
{
    qint64 productId = 0;
    qint64 quantity = 0;   // thousandths
    qint64 price = -1;     // the selling price; -1 keeps the product's
    qint64 minPrice = -2;  // -2 keeps the product's, -1 for none
    PayoutRule rule;       // not set: the product's own, else the consignor's usual
};

// FR-N1: goods a consignor leaves with the shop. Nothing is owed, and they have no value in the shop's stock.
struct ConsignmentReceiptInput
{
    qint64 consignorId = 0;
    QDate date;           // invalid for today
    QDate agreementEnd;   // invalid for none
    qint64 locationId = 0; // 0 for the Shop
    QString note;
    QList<ConsignmentLineInput> lines;
};

struct ConsignmentReceiptLine
{
    qint64 productId = 0;
    QString productCode;
    QString productName;
    QString unitSymbol;
    qint64 quantity = 0;
    qint64 price = 0;
    qint64 minPrice = -1;
    PayoutRule rule;
};

struct ConsignmentReceipt
{
    qint64 id = 0;
    QString number;
    qint64 consignorId = 0;
    QString consignorName;
    QDate date;
    QDate agreementEnd;
    qint64 locationId = 0;
    QString locationName;
    QString note;
    bool reversed = false;
    QString reverseReason;
    QString clerk;
    QList<ConsignmentReceiptLine> lines;
};

// A consigned product and how long its goods have waited (FR-N7, ageing).
struct ConsignedGoods
{
    qint64 productId = 0;
    QString productCode;
    QString productName;
    QString unitSymbol;
    qint64 consignorId = 0;
    QString consignorName;
    qint64 price = 0;
    qint64 minPrice = -1;
    PayoutRule rule;      // the one sales use: the product's own, else the consignor's
    bool ownRule = false;
    qint64 onHand = 0;    // for sale
    qint64 damaged = 0;   // in the Damaged location
    QDate oldestOnHand;   // goods sell oldest first, so those on hand are the latest received
    int age = 0;          // days since then
    QDate agreementEnd;   // the earliest among the receipts of the goods on hand
    bool aged = false;    // past the age setting or the agreement's end
};

struct GiveBackLineInput
{
    qint64 productId = 0;
    qint64 locationId = 0;     // 0 for the Shop
    qint64 quantity = 0;
    qint64 damageReportId = 0; // from the Damaged location, under this report
};

// FR-N5: unsold goods given back to their consignor. No money moves.
struct GiveBackInput
{
    qint64 consignorId = 0;
    QDate date;
    QString note;
    QList<GiveBackLineInput> lines;
};

struct GivenBackLine
{
    qint64 productId = 0;
    QString productCode;
    QString productName;
    QString unitSymbol;
    QString locationName;
    qint64 quantity = 0;
};

struct GivenBack
{
    qint64 id = 0;
    QString number;
    qint64 consignorId = 0;
    QString consignorName;
    QDate date;
    QString note;
    bool reversed = false;
    QString reverseReason;
    QString clerk;
    QList<GivenBackLine> lines;
};

// What the shop owes a consignor for one thing (a sale's line, damaged goods paid for, goods brought back), not yet
// paid. Entries for the same thing are added up; what comes to nothing or less is taken off the next payout.
struct ConsignorItem
{
    QString item;
    QDate date;
    QString document;
    QString productName;
    qint64 quantity = 0;
    QString unitSymbol;
    qint64 amount = 0;
    bool takenOff() const { return amount <= 0; }
};

struct PayoutInput
{
    qint64 consignorId = 0;
    QDate date;
    qint64 accountId = 0;     // any account (FR-C10)
    qint64 accountAmount = 0; // what leaves it when it isn't in the home currency: 0 for the value at the day's rate,
                              // or the amount agreed
    QStringList items;        // empty for every item owed
    QString reference;
    QString note;
};

struct ConsignorPayout
{
    qint64 id = 0;
    QString number;
    qint64 consignorId = 0;
    QString consignorName;
    QDate date;
    qint64 accountId = 0;
    QString accountName;
    qint64 amount = 0;
    QString accountCurrency;
    qint64 accountAmount = 0; // what left the account, in its currency
    qint64 rate = 0;          // the rate that implies, for one unit of the account's currency
    QString reference;
    QString note;
    bool reversed = false;
    QString reverseReason;
    QString clerk;
};

struct ConsignorOwed
{
    qint64 consignorId = 0;
    QString consignorName;
    qint64 owed = 0;
    QDate since; // the oldest thing not yet paid
};

struct ConsignorStatementRow
{
    QDate date;
    QString document;
    QString what;
    QString productName;
    qint64 quantity = 0;
    QString unitSymbol;
    qint64 amount = 0;  // + adds to what the shop owes
    qint64 balance = 0;
};

struct ConsignorGoodsLine
{
    qint64 productId = 0;
    QString productCode;
    QString productName;
    QString unitSymbol;
    qint64 received = 0;
    qint64 sold = 0;      // less what customers brought back
    qint64 givenBack = 0;
    qint64 writtenOff = 0; // damaged and paid for
    qint64 inStock = 0;
};

// FR-N7: received, sold, given back, in stock, paid and owed.
struct ConsignorStatement
{
    qint64 opening = 0;
    QList<ConsignorStatementRow> rows;
    qint64 closing = 0;
    qint64 paid = 0; // in the period
    QList<ConsignorGoodsLine> goods;
};

// Consignment in (section 10.2): receipts, the rules that share each price, what is owed to each consignor in an
// insert-only ledger in the home currency, payouts, goods given back, damaged consigned goods, statements and ageing.
// Sales and returns call the record...() functions inside their transactions.
class ConsignmentService
{
public:
    ConsignmentService(Database &db, AuditLog &audit, AccountService &accounts, SettingsService &settings,
                       CurrencyService &currencies, MoneyService &money, ListService &lists, ProductService &products,
                       StockService &stock, DamageService &damage, SupplierService &suppliers, const Clock &clock);

    // FR-N7: consigned goods unsold for longer than this are listed (90 days unless set).
    int ageDays() const;
    void setAgeDays(int days);

    // The rule sales use for a consigned product: its own, else its consignor's usual. Not set if neither is.
    PayoutRule ruleFor(const Product &product) const;
    // FR-N1: an admin changes a consigned product's rule or lowest price when they are agreed again.
    void setProductTerms(qint64 productId, const PayoutRule &rule, qint64 minPrice);

    qint64 receive(const ConsignmentReceiptInput &input);
    // Only while all of its goods are still on hand.
    void reverseReceipt(qint64 id, const QString &reason);
    // Newest first unless ordered otherwise (keys: number, date, consignor); at most 500.
    QList<ConsignmentReceipt> receipts(qint64 consignorId = 0, const ListOrder &order = ListOrder()) const;
    ConsignmentReceipt receipt(qint64 id) const;

    QList<ConsignedGoods> goods(qint64 consignorId = 0, bool agedOnly = false) const;

    qint64 giveBack(const GiveBackInput &input);
    void reverseGiveBack(qint64 id, const QString &reason);
    // Newest first unless ordered otherwise (keys: number, date, consignor, by); at most 500.
    QList<GivenBack> givenBack(qint64 consignorId = 0, const ListOrder &order = ListOrder()) const;

    // FR-N6: damaged consigned goods are paid for and written off as the shop's loss: amount -1 pays what the rule
    // gives at the selling price.
    void payForDamaged(qint64 damageReportId, qint64 amount = -1, const QString &note = QString());
    // What payForDamaged() pays when no amount is agreed.
    qint64 damagedPayout(qint64 damageReportId) const;

    // What is owed (FR-N3).
    qint64 owed(qint64 consignorId) const;
    QList<ConsignorOwed> owedToAll() const;
    QList<ConsignorItem> unpaid(qint64 consignorId) const;
    // What a payout of these items comes to: the items picked (all when empty) less everything brought back.
    qint64 payoutAmount(qint64 consignorId, const QStringList &items) const;
    // What a payout takes from its account, worked out as the form is filled in. Throws Error.
    qint64 payoutAccountAmount(const PayoutInput &input, qint64 *rate = nullptr) const;
    qint64 pay(const PayoutInput &input);
    void reversePayout(qint64 id, const QString &reason);
    // Newest first unless ordered otherwise (keys: number, date, consignor, amount); at most 500.
    QList<ConsignorPayout> payouts(qint64 consignorId = 0, const ListOrder &order = ListOrder()) const;
    ConsignorPayout payout(qint64 id) const;

    ConsignorStatement statement(qint64 consignorId, const QDate &from, const QDate &to) const;

    // Inside a sale's or return's transaction (FR-N2, FR-N4).
    void recordSale(qint64 saleId, const QDate &date);
    void recordVoid(qint64 saleId, const QDate &date);
    void recordReturn(qint64 returnId, const QDate &date);
    void recordReturnVoid(qint64 returnId, const QDate &date);

private:
    void addEntry(qint64 consignorId, const QDate &date, const QString &kind, const QString &item, qint64 productId,
                  qint64 quantity, qint64 amount, const QString &documentType, qint64 documentId,
                  const QString &note = QString());
    QList<qint64> entriesToPay(qint64 consignorId, const QStringList &items) const;

    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    SettingsService &m_settings;
    CurrencyService &m_currencies;
    MoneyService &m_money;
    ListService &m_lists;
    ProductService &m_products;
    StockService &m_stock;
    DamageService &m_damage;
    SupplierService &m_suppliers;
    const Clock &m_clock;
};

} // namespace sm

#endif

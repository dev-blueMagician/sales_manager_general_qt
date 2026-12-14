#ifndef SM_REPORTS_H
#define SM_REPORTS_H

#include "customers.h"
#include "payables.h"
#include "purchases.h"

#include <QDate>
#include <QList>
#include <QString>
#include <QStringList>

#include <limits>

namespace sm {

class AccountService;
class ConsignmentService;
class CurrencyService;
class CustomerPaymentService;
class Clock;
class Database;
class DeliveryService;
class EshopService;
class ListService;
class MoneyService;
class PayablesService;
class PurchaseService;
class ReceivablesService;
class SettingsService;
class ShopService;
class StockService;
struct Currency;

// --- Periods (section 12) ----------------------------------------------------------------------------------------

struct ReportPeriod
{
    QDate from;
    QDate to;

    bool isValid() const { return from.isValid() && to.isValid() && from <= to; }
    int days() const { return isValid() ? int(from.daysTo(to)) + 1 : 0; }
    bool contains(const QDate &date) const { return date >= from && date <= to; }
};

enum class PeriodPreset { Today, ThisWeek, ThisMonth, LastMonth, ThisQuarter, ThisYear, Custom };
const int kPeriodPresetCount = 7;
// Weeks start on Monday. Custom gives today.
ReportPeriod presetPeriod(PeriodPreset preset, const QDate &today);
QString presetName(PeriodPreset preset);

enum class Compare { None, PreviousPeriod, LastYear };
const int kCompareCount = 3;
QString compareName(Compare compare);
// The period to compare with: the previous month(s) for whole months, otherwise the same number of days just before.
ReportPeriod previousPeriod(const ReportPeriod &period);
// The same dates a year earlier (29 February becomes the 28th).
ReportPeriod sameLastYear(const ReportPeriod &period);
ReportPeriod comparedPeriod(const ReportPeriod &period, Compare compare);
// "2026-11-01 to 2026-11-30", or one date.
QString periodText(const ReportPeriod &period);

enum class Grouping { Day, Week, Month, Quarter, Year };
const int kGroupingCount = 5;
QString groupingName(Grouping grouping);
// The start of the day, week, month, quarter or year that holds the date.
QDate groupStart(const QDate &date, Grouping grouping);
QDate nextGroupStart(const QDate &start, Grouping grouping);
// "2026-11-15", "Week of 2026-11-09", "2026-11", "2026 Q4", "2026"
QString groupLabel(const QDate &start, Grouping grouping);
// The groups a period touches, each cut to the period.
QList<ReportPeriod> groupPeriods(const ReportPeriod &period, Grouping grouping);

// --- What a report holds -----------------------------------------------------------------------------------------

// One cell of a report table. Numbers keep their value, so the screen shows them formatted and CSV gets them plain.
struct ReportCell
{
    enum Kind { Text, Money, Quantity, Percent, Count, Days, Date };
    Kind kind = Text;
    QString text;      // Text; a Quantity's unit; a Money cell's currency code when not the home currency
    qint64 value = 0;  // minor units, thousandths, hundredths of a percent, a count, or thousandths of a day
    int decimals = 0;  // a Money cell's
    bool blank = false;

    bool isNumber() const { return kind != Text && kind != Date; }
};

ReportCell textCell(const QString &text);
ReportCell moneyCell(qint64 minor, const Currency &currency, bool home = true);
ReportCell quantityCell(qint64 thousandths, const QString &unit = QString());
ReportCell percentCell(qint64 hundredths);
ReportCell countCell(qint64 count);
ReportCell daysCell(qint64 thousandths);
ReportCell dateCell(const QDate &date);
ReportCell blankCell(ReportCell::Kind kind = ReportCell::Text);
// part as a percentage of whole, or a blank when whole is 0.
ReportCell shareCell(qint64 part, qint64 whole);
// The change from before to now as a percentage, or a blank when before is 0.
ReportCell changeCell(qint64 now, qint64 before);

// As shown on the screen and printed: amounts with separators, a Money cell's code after it when foreign.
QString cellText(const ReportCell &cell);
// As written to CSV: numbers plain, with a dot for decimals and no separators.
QString cellCsv(const ReportCell &cell);

struct ReportTable
{
    QString title;
    QStringList columns;
    QList<QList<ReportCell>> rows;
    QList<int> totalRows; // shown bold, and kept at the bottom when the table is sorted on screen (NFR-12)
    bool keepOrder = false; // not sorted on screen: a statement, whose running balance follows its dates

    void addRow(const QList<ReportCell> &row, bool total = false);
    bool isTotal(int row) const { return totalRows.contains(row); }
    // Whether a column holds numbers (right-aligned): its first cell that isn't blank says.
    bool isNumberColumn(int column) const;
};

// A chart, drawn with QPainter (no Qt Charts). Values are whole numbers of the kind named.
struct ReportChart
{
    enum Kind { None, Bars, Lines };
    static const qint64 kNoValue = std::numeric_limits<qint64>::min();

    Kind kind = None;
    QString title;
    QStringList labels; // along the bottom
    QStringList seriesNames;
    QList<QList<qint64>> series; // one value per label; kNoValue where there is none
    ReportCell::Kind valueKind = ReportCell::Money;
    int decimals = 2; // of Money values

    bool isEmpty() const;
    // A value as the axis and tooltips show it.
    QString valueText(qint64 value) const;
};

struct Report
{
    QString title;
    QString subtitle;   // the period, or "As of ..."
    QStringList header; // lines under the title, such as who a statement is for
    QList<ReportTable> tables;
    ReportChart chart;
    QStringList notes;
};

// The whole report as CSV rows, every table under its title, for a spreadsheet (csv::writeFile saves them).
QList<QStringList> reportCsvRows(const Report &report);

// --- The reports -------------------------------------------------------------------------------------------------

enum class ReportId {
    SalesSummary,       // R1
    Profit,             // R2
    ByProduct,          // R3
    ByCategory,         // R4
    ByBrand,            // R5
    ByCustomer,         // R6
    ByClerk,            // R7
    HoursAndDays,       // sales by hour and weekday
    Couriers,           // 10.1
    Consignors,         // 10.2
    Eshops,             // R8
    StockOnHand,        // R10
    Movements,          // R11
    SlowMovers,         // R12
    Losses,             // R13
    SupplierRanking,    // R14
    PurchasePrices,     // R15
    Takings,            // R16
    Expenses,           // R17
    Receivables,        // R18
    Payables,           // R19
    Accounts,           // R20
    Assets,             // R21
    CustomerStatement,  // FR-K6
    SupplierStatement,  // FR-P11
    ConsignorStatement, // FR-N
    EshopStatement,     // FR-E6
    CourierStatement,   // FR-D
    AccountHistory      // FR-C7
};

enum class ReportGroup { Sales, Stock, Buying, Money, Statements };
QString reportGroupName(ReportGroup group);

// What a report asks for besides its period.
enum ReportFilter {
    NoFilter = 0,
    FilterProduct = 1,
    FilterCategory = 2,
    FilterBrand = 4,
    FilterLocation = 8,
    FilterSupplier = 16,
    FilterCustomer = 32,
    FilterCourier = 64,
    FilterConsignor = 128,
    FilterEshop = 256,
    FilterAccount = 512,
    FilterMovementKind = 1024,
    FilterStockBy = 2048,
    FilterDays = 4096
};

struct ReportInfo
{
    ReportId id = ReportId::SalesSummary;
    ReportGroup group = ReportGroup::Sales;
    QString code; // "R1", or empty
    QString title;
    QString about; // one line on what it shows
    bool usesPeriod = true;
    bool usesGrouping = false;
    bool usesCompare = false;
    int filters = NoFilter;  // the ones it offers
    int required = NoFilter; // the ones that must be chosen
};

QList<ReportInfo> reportList();
ReportInfo reportInfo(ReportId id);

enum class StockBy { Category, Brand, Location };
const int kStockByCount = 3;
QString stockByName(StockBy by);

struct ReportOptions
{
    ReportPeriod period;
    Grouping grouping = Grouping::Day;
    Compare compare = Compare::None;
    qint64 productId = 0;
    qint64 categoryId = 0; // with its subcategories
    qint64 brandId = 0;
    qint64 locationId = 0;
    qint64 supplierId = 0; // a supplier, or the consignor for FilterConsignor
    qint64 customerId = 0;
    qint64 courierId = 0;
    qint64 eshopId = 0;
    qint64 accountId = 0;
    QString movementKind; // a MovementKind code, or empty for all
    StockBy stockBy = StockBy::Category;
    int days = 0; // R12's "not sold for", 0 for the setting
};

// --- The home dashboard (section 12) -----------------------------------------------------------------------------

struct SalesComparison
{
    qint64 now = 0;    // net sales so far
    qint64 before = 0; // the same days before
    int sales = 0;
};

struct Dashboard
{
    SalesComparison today;
    SalesComparison week;
    SalesComparison month;
    qint64 grossProfitMonth = 0;
    ReportChart lastDays; // net sales of the last 30 days
    int lowStock = 0;
    int payablesOverdue = 0;
    int payablesDueSoon = 0; // within 7 days
    int receivablesOverdue = 0; // more than 30 days overdue
    qint64 receivablesOverdueAmount = 0;
    QList<PriceChangeAlert> priceRises; // the last 30 days, over the alert threshold
    QStringList oldRates;                 // currencies in use with no rate for today or yesterday
    int deliveriesWaiting = 0;
    int deliveriesOut = 0;
    qint64 couriersHold = 0;
    qint64 owedConsignors = 0;
    qint64 owedEshops = 0;
    qint64 owedCouriers = 0; // couriers' fees still to pay (FR-D5)
    qint64 storeCredit = 0;  // what customers have in store credit (FR-K5)
};

// The reports (section 12), the dashboard and printed documents. Reports are for admins; each one reads the
// ledgers and documents as they stand and changes nothing.
class ReportService
{
public:
    ReportService(Database &db, AccountService &accounts, SettingsService &settings, CurrencyService &currencies,
                  ListService &lists, StockService &stock, MoneyService &money, PurchaseService &purchases,
                  PayablesService &payables, ReceivablesService &receivables, CustomerPaymentService &customerPayments,
                  ConsignmentService &consignment, EshopService &eshops, DeliveryService &deliveries,
                  ShopService &shop, const Clock &clock);

    // Admins only. Throws Error when the period is wrong or something it needs isn't chosen.
    Report build(ReportId id, const ReportOptions &options) const;
    // A purchase order to send to its supplier (FR-P2), laid out as a report. Admins only.
    Report purchaseOrder(qint64 orderId) const;
    // The admin's home screen figures. Admins only.
    Dashboard dashboard() const;

    // R12: products in stock that haven't sold for this many days are slow movers (90 unless set).
    int slowMoverDays() const;
    void setSlowMoverDays(int days);

    // What the profit report adds up, for one period (R2). Amounts in home minor units; costs and losses positive.
    struct Profit
    {
        qint64 grossSales = 0;
        qint64 discounts = 0;
        qint64 returns = 0;
        qint64 netSales = 0;
        qint64 costOfGoods = 0; // the shop's own goods, with cost adjustments
        qint64 consignorsShare = 0;
        qint64 cardFees = 0;
        qint64 grossProfit = 0;
        qint64 eshopCommission = 0;
        qint64 deliveryFees = 0; // charged, less refunded
        qint64 courierFees = 0;
        qint64 expenses = 0;
        qint64 writeOffs = 0;
        qint64 damagedWrittenOff = 0;
        qint64 countDifferences = 0; // losses less gains
        qint64 consignedDamaged = 0; // paid to consignors for their goods damaged in the shop
        qint64 supplierReturns = 0;  // stock returned to suppliers for less than its cost
        qint64 cashDifferences = 0;  // gains less losses
        qint64 rounding = 0;         // gains less losses
        qint64 exchange = 0;         // gains less losses
        qint64 netProfit = 0;
    };
    Profit profit(const ReportPeriod &period) const;

private:
    struct SalesTotals
    {
        int sales = 0;
        qint64 items = 0;
        qint64 gross = 0;
        qint64 discounts = 0;
        qint64 goods = 0; // what the goods sold for, after discounts
        qint64 returns = 0;
        int returnCount = 0;
        qint64 netSales() const { return goods - returns; }
        int voids = 0;
        qint64 voidValue = 0;
        qint64 deliveryFees = 0;
    };
    SalesTotals salesTotals(const ReportPeriod &period) const;
    void checkPeriod(const ReportOptions &options) const;
    QString categoryCondition(qint64 categoryId, const QString &column) const;
    Currency home() const;
    QString productLine(const QString &code, const QString &name) const;

    Report salesSummary(const ReportOptions &o) const;
    Report profitReport(const ReportOptions &o) const;
    Report byProduct(const ReportOptions &o, ReportId id) const;
    Report byCustomer(const ReportOptions &o) const;
    Report byClerk(const ReportOptions &o) const;
    Report hoursAndDays(const ReportOptions &o) const;
    Report couriers(const ReportOptions &o) const;
    Report consignors(const ReportOptions &o) const;
    Report eshopsReport(const ReportOptions &o) const;
    Report stockOnHand(const ReportOptions &o) const;
    Report movements(const ReportOptions &o) const;
    Report slowMovers(const ReportOptions &o) const;
    Report losses(const ReportOptions &o) const;
    Report supplierRanking(const ReportOptions &o) const;
    Report purchasePrices(const ReportOptions &o) const;
    Report takings(const ReportOptions &o) const;
    Report expenses(const ReportOptions &o) const;
    Report receivablesReport(const ReportOptions &o) const;
    Report payablesReport(const ReportOptions &o) const;
    Report accountsReport(const ReportOptions &o) const;
    Report assets(const ReportOptions &o) const;
    Report customerStatement(const ReportOptions &o) const;
    Report supplierStatement(const ReportOptions &o) const;
    Report consignorStatement(const ReportOptions &o) const;
    Report eshopStatement(const ReportOptions &o) const;
    Report courierStatement(const ReportOptions &o) const;
    Report accountHistory(const ReportOptions &o) const;

    // R21's parts at the end of a day, in home minor units.
    struct Assets
    {
        qint64 accounts = 0;
        qint64 stock = 0;
        qint64 receivables = 0; // what customers owe, before their store credit
        qint64 courierCash = 0; // cash on delivery couriers still hold
        qint64 payables = 0;
        qint64 consignors = 0;
        qint64 eshops = 0;
        qint64 couriers = 0;    // couriers' fees still to pay
        qint64 storeCredit = 0;
        QStringList missingRates;
        qint64 net() const
        {
            return accounts + stock + receivables + courierCash - payables - consignors - eshops - couriers - storeCredit;
        }
    };
    Assets assetsAt(const QDate &date) const;
    qint64 toHomeAt(qint64 amount, const QString &currency, const QDate &date, QStringList *missing) const;

    Database &m_db;
    AccountService &m_accounts;
    SettingsService &m_settings;
    CurrencyService &m_currencies;
    ListService &m_lists;
    StockService &m_stock;
    MoneyService &m_money;
    PurchaseService &m_purchases;
    PayablesService &m_payables;
    ReceivablesService &m_receivables;
    CustomerPaymentService &m_customerPayments;
    ConsignmentService &m_consignment;
    EshopService &m_eshops;
    DeliveryService &m_deliveries;
    ShopService &m_shop;
    const Clock &m_clock;
};

} // namespace sm

#endif

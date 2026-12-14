#include "reports.h"

#include "accounts.h"
#include "clock.h"
#include "consignment.h"
#include "currencies.h"
#include "db/database.h"
#include "deliveries.h"
#include "error.h"
#include "eshops.h"
#include "lists.h"
#include "purchases.h"
#include "quantity.h"
#include "settings.h"
#include "stock.h"
#include "texts.h"

#include <QSqlQuery>

namespace sm {

namespace {

const char *const kSlowMoverDays = "reports.slowMoverDays";
const int kDefaultSlowMoverDays = 90;

const char *const kPresetKeys[] = {SM_TEXT_KEY("reportPeriods.today"),     SM_TEXT_KEY("reportPeriods.thisWeek"),
                                   SM_TEXT_KEY("reportPeriods.thisMonth"), SM_TEXT_KEY("reportPeriods.lastMonth"),
                                   SM_TEXT_KEY("reportPeriods.thisQuarter"), SM_TEXT_KEY("reportPeriods.thisYear"),
                                   SM_TEXT_KEY("reportPeriods.custom")};
const char *const kCompareKeys[] = {SM_TEXT_KEY("reportCompare.none"), SM_TEXT_KEY("reportCompare.previous"),
                                    SM_TEXT_KEY("reportCompare.lastYear")};
const char *const kGroupingKeys[] = {SM_TEXT_KEY("groupings.day"), SM_TEXT_KEY("groupings.week"),
                                     SM_TEXT_KEY("groupings.month"), SM_TEXT_KEY("groupings.quarter"),
                                     SM_TEXT_KEY("groupings.year")};
const char *const kGroupKeys[] = {SM_TEXT_KEY("reportGroups.sales"), SM_TEXT_KEY("reportGroups.stock"),
                                  SM_TEXT_KEY("reportGroups.buying"), SM_TEXT_KEY("reportGroups.money"),
                                  SM_TEXT_KEY("reportGroups.statements")};
const char *const kStockByKeys[] = {SM_TEXT_KEY("stockBy.category"), SM_TEXT_KEY("stockBy.brand"),
                                    SM_TEXT_KEY("stockBy.location")};

// Every report, in the order the Reports page lists them. The key names its title and its line in
// reportTitles and reportAbout.
struct ReportDef
{
    ReportId id;
    ReportGroup group;
    const char *code;
    const char *key;
    bool period;
    bool grouping;
    bool compare;
    int filters;
    int required;
};

const ReportDef kReports[] = {
    {ReportId::SalesSummary, ReportGroup::Sales, "R1", "salesSummary", true, true, true, NoFilter, NoFilter},
    {ReportId::Profit, ReportGroup::Sales, "R2", "profit", true, true, true, NoFilter, NoFilter},
    {ReportId::ByProduct, ReportGroup::Sales, "R3", "byProduct", true, false, false, FilterCategory | FilterBrand,
     NoFilter},
    {ReportId::ByCategory, ReportGroup::Sales, "R4", "byCategory", true, false, false, NoFilter, NoFilter},
    {ReportId::ByBrand, ReportGroup::Sales, "R5", "byBrand", true, false, false, NoFilter, NoFilter},
    {ReportId::ByCustomer, ReportGroup::Sales, "R6", "byCustomer", true, false, false, NoFilter, NoFilter},
    {ReportId::ByClerk, ReportGroup::Sales, "R7", "byClerk", true, false, false, NoFilter, NoFilter},
    {ReportId::HoursAndDays, ReportGroup::Sales, "", "hoursAndDays", true, false, false, NoFilter, NoFilter},
    {ReportId::Couriers, ReportGroup::Sales, "", "couriers", true, false, false, NoFilter, NoFilter},
    {ReportId::Consignors, ReportGroup::Sales, "", "consignors", true, false, false, NoFilter, NoFilter},
    {ReportId::Eshops, ReportGroup::Sales, "R8", "eshops", true, false, false, NoFilter, NoFilter},
    {ReportId::StockOnHand, ReportGroup::Stock, "R10", "stockOnHand", false, false, false, FilterStockBy, NoFilter},
    {ReportId::Movements, ReportGroup::Stock, "R11", "movements", true, true, false,
     FilterMovementKind | FilterProduct | FilterCategory | FilterLocation, NoFilter},
    {ReportId::SlowMovers, ReportGroup::Stock, "R12", "slowMovers", true, false, false, FilterDays | FilterCategory,
     NoFilter},
    {ReportId::Losses, ReportGroup::Stock, "R13", "losses", true, false, false, NoFilter, NoFilter},
    {ReportId::SupplierRanking, ReportGroup::Buying, "R14", "supplierRanking", true, false, false, NoFilter, NoFilter},
    {ReportId::PurchasePrices, ReportGroup::Buying, "R15", "purchasePrices", true, false, false,
     FilterProduct | FilterSupplier, NoFilter},
    {ReportId::Takings, ReportGroup::Money, "R16", "takings", true, true, false, NoFilter, NoFilter},
    {ReportId::Expenses, ReportGroup::Money, "R17", "expenses", true, true, false, NoFilter, NoFilter},
    {ReportId::Receivables, ReportGroup::Money, "R18", "receivables", true, false, false, NoFilter, NoFilter},
    {ReportId::Payables, ReportGroup::Money, "R19", "payables", false, false, false, NoFilter, NoFilter},
    {ReportId::Accounts, ReportGroup::Money, "R20", "accounts", true, false, false, NoFilter, NoFilter},
    {ReportId::Assets, ReportGroup::Money, "R21", "assets", true, false, false, NoFilter, NoFilter},
    {ReportId::CustomerStatement, ReportGroup::Statements, "", "customerStatement", true, false, false, FilterCustomer,
     FilterCustomer},
    {ReportId::SupplierStatement, ReportGroup::Statements, "", "supplierStatement", true, false, false, FilterSupplier,
     FilterSupplier},
    {ReportId::ConsignorStatement, ReportGroup::Statements, "", "consignorStatement", true, false, false,
     FilterConsignor, FilterConsignor},
    {ReportId::EshopStatement, ReportGroup::Statements, "", "eshopStatement", true, false, false, FilterEshop,
     FilterEshop},
    {ReportId::CourierStatement, ReportGroup::Statements, "", "courierStatement", true, false, false, FilterCourier,
     FilterCourier},
    {ReportId::AccountHistory, ReportGroup::Statements, "", "accountHistory", true, false, false, FilterAccount,
     FilterAccount},
};

ReportInfo infoFrom(const ReportDef &d)
{
    ReportInfo info;
    info.id = d.id;
    info.group = d.group;
    info.code = QString::fromLatin1(d.code);
    info.title = T(QStringLiteral(SM_TEXT_PREFIX("reportTitles.")) + QLatin1String(d.key));
    info.about = T(QStringLiteral(SM_TEXT_PREFIX("reportAbout.")) + QLatin1String(d.key));
    info.usesPeriod = d.period;
    info.usesGrouping = d.grouping;
    info.usesCompare = d.compare;
    info.filters = d.filters;
    info.required = d.required;
    return info;
}

// A number with a dot for decimals and no separators, for CSV.
QString plainNumber(qint64 value, int decimals)
{
    if (decimals <= 0)
        return QString::number(value);
    const bool negative = value < 0;
    const quint64 magnitude = negative ? quint64(0) - quint64(value) : quint64(value);
    const quint64 scale = quint64(pow10(decimals));
    QString text = QString::number(magnitude / scale) + QLatin1Char('.')
                   + QString::number(magnitude % scale).rightJustified(decimals, QLatin1Char('0'));
    return negative ? QLatin1Char('-') + text : text;
}

QString trimZeros(QString text)
{
    if (!text.contains(QLatin1Char('.')))
        return text;
    while (text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text;
}

} // namespace

// --- Periods -----------------------------------------------------------------------------------------------------

ReportPeriod presetPeriod(PeriodPreset preset, const QDate &today)
{
    ReportPeriod p;
    p.from = today;
    p.to = today;
    switch (preset) {
    case PeriodPreset::Today:
    case PeriodPreset::Custom:
        break;
    case PeriodPreset::ThisWeek:
        p.from = today.addDays(1 - today.dayOfWeek());
        p.to = p.from.addDays(6);
        break;
    case PeriodPreset::ThisMonth:
        p.from = QDate(today.year(), today.month(), 1);
        p.to = p.from.addMonths(1).addDays(-1);
        break;
    case PeriodPreset::LastMonth:
        p.from = QDate(today.year(), today.month(), 1).addMonths(-1);
        p.to = p.from.addMonths(1).addDays(-1);
        break;
    case PeriodPreset::ThisQuarter:
        p.from = QDate(today.year(), ((today.month() - 1) / 3) * 3 + 1, 1);
        p.to = p.from.addMonths(3).addDays(-1);
        break;
    case PeriodPreset::ThisYear:
        p.from = QDate(today.year(), 1, 1);
        p.to = QDate(today.year(), 12, 31);
        break;
    }
    return p;
}

QString presetName(PeriodPreset preset)
{
    return T(kPresetKeys[int(preset)]);
}

QString compareName(Compare compare)
{
    return T(kCompareKeys[int(compare)]);
}

ReportPeriod previousPeriod(const ReportPeriod &period)
{
    ReportPeriod p;
    if (!period.isValid())
        return p;
    const bool wholeMonths = period.from.day() == 1 && period.to.addDays(1).day() == 1;
    if (wholeMonths) {
        const int months = (period.to.year() - period.from.year()) * 12 + period.to.month() - period.from.month() + 1;
        p.from = period.from.addMonths(-months);
        p.to = period.from.addDays(-1);
    } else {
        p.to = period.from.addDays(-1);
        p.from = p.to.addDays(-(period.days() - 1));
    }
    return p;
}

ReportPeriod sameLastYear(const ReportPeriod &period)
{
    ReportPeriod p;
    p.from = period.from.addYears(-1);
    p.to = period.to.addYears(-1);
    return p;
}

ReportPeriod comparedPeriod(const ReportPeriod &period, Compare compare)
{
    switch (compare) {
    case Compare::PreviousPeriod:
        return previousPeriod(period);
    case Compare::LastYear:
        return sameLastYear(period);
    case Compare::None:
        break;
    }
    return ReportPeriod();
}

QString periodText(const ReportPeriod &period)
{
    if (period.from == period.to)
        return toStoredDate(period.from);
    return T("report.periodText").arg(toStoredDate(period.from), toStoredDate(period.to));
}

QString groupingName(Grouping grouping)
{
    return T(kGroupingKeys[int(grouping)]);
}

QDate groupStart(const QDate &date, Grouping grouping)
{
    switch (grouping) {
    case Grouping::Day:
        return date;
    case Grouping::Week:
        return date.addDays(1 - date.dayOfWeek());
    case Grouping::Month:
        return QDate(date.year(), date.month(), 1);
    case Grouping::Quarter:
        return QDate(date.year(), ((date.month() - 1) / 3) * 3 + 1, 1);
    case Grouping::Year:
        return QDate(date.year(), 1, 1);
    }
    return date;
}

QDate nextGroupStart(const QDate &start, Grouping grouping)
{
    switch (grouping) {
    case Grouping::Day:
        return start.addDays(1);
    case Grouping::Week:
        return start.addDays(7);
    case Grouping::Month:
        return start.addMonths(1);
    case Grouping::Quarter:
        return start.addMonths(3);
    case Grouping::Year:
        return start.addYears(1);
    }
    return start.addDays(1);
}

QString groupLabel(const QDate &start, Grouping grouping)
{
    switch (grouping) {
    case Grouping::Day:
        return toStoredDate(start);
    case Grouping::Week:
        return T("groupLabels.week").arg(toStoredDate(start));
    case Grouping::Month:
        return start.toString(QStringLiteral("yyyy-MM"));
    case Grouping::Quarter:
        return T("groupLabels.quarter").arg(start.year()).arg((start.month() - 1) / 3 + 1);
    case Grouping::Year:
        return QString::number(start.year());
    }
    return toStoredDate(start);
}

QList<ReportPeriod> groupPeriods(const ReportPeriod &period, Grouping grouping)
{
    QList<ReportPeriod> list;
    if (!period.isValid())
        return list;
    for (QDate start = groupStart(period.from, grouping); start <= period.to; start = nextGroupStart(start, grouping)) {
        ReportPeriod g;
        g.from = qMax(start, period.from);
        g.to = qMin(nextGroupStart(start, grouping).addDays(-1), period.to);
        list.append(g);
    }
    return list;
}

// --- Cells and tables --------------------------------------------------------------------------------------------

ReportCell textCell(const QString &text)
{
    ReportCell c;
    c.text = text;
    return c;
}

ReportCell moneyCell(qint64 minor, const Currency &currency, bool home)
{
    ReportCell c;
    c.kind = ReportCell::Money;
    c.value = minor;
    c.decimals = currency.decimals;
    if (!home)
        c.text = currency.code;
    return c;
}

ReportCell quantityCell(qint64 thousandths, const QString &unit)
{
    ReportCell c;
    c.kind = ReportCell::Quantity;
    c.value = thousandths;
    c.text = unit;
    return c;
}

ReportCell percentCell(qint64 hundredths)
{
    ReportCell c;
    c.kind = ReportCell::Percent;
    c.value = hundredths;
    return c;
}

ReportCell countCell(qint64 count)
{
    ReportCell c;
    c.kind = ReportCell::Count;
    c.value = count;
    return c;
}

ReportCell daysCell(qint64 thousandths)
{
    ReportCell c;
    c.kind = ReportCell::Days;
    c.value = thousandths;
    return c;
}

ReportCell dateCell(const QDate &date)
{
    ReportCell c;
    c.kind = ReportCell::Date;
    c.text = date.isValid() ? toStoredDate(date) : QString();
    c.blank = !date.isValid();
    return c;
}

ReportCell blankCell(ReportCell::Kind kind)
{
    ReportCell c;
    c.kind = kind;
    c.blank = true;
    return c;
}

ReportCell shareCell(qint64 part, qint64 whole)
{
    if (whole == 0)
        return blankCell(ReportCell::Percent);
    return percentCell(mulDiv(part, kPercentAll, whole));
}

ReportCell changeCell(qint64 now, qint64 before)
{
    if (before == 0)
        return blankCell(ReportCell::Percent);
    return percentCell(mulDiv(now - before, kPercentAll, qAbs(before)));
}

QString cellText(const ReportCell &cell)
{
    if (cell.blank)
        return QString();
    switch (cell.kind) {
    case ReportCell::Text:
    case ReportCell::Date:
        return cell.text;
    case ReportCell::Money: {
        const QString amount = formatAmount(cell.value, cell.decimals);
        return cell.text.isEmpty() ? amount : amount + QLatin1Char(' ') + cell.text;
    }
    case ReportCell::Quantity:
        return cell.text.isEmpty() ? formatQuantity(cell.value)
                                   : formatQuantity(cell.value) + QLatin1Char(' ') + cell.text;
    case ReportCell::Percent:
        return formatAmount(roundDiv(cell.value, 10), 1) + QLatin1Char('%');
    case ReportCell::Count:
        return formatAmount(cell.value, 0);
    case ReportCell::Days:
        return formatAmount(roundDiv(cell.value, 100), 1);
    }
    return cell.text;
}

QString cellCsv(const ReportCell &cell)
{
    if (cell.blank)
        return QString();
    switch (cell.kind) {
    case ReportCell::Text:
    case ReportCell::Date:
        return cell.text;
    case ReportCell::Money:
        return plainNumber(cell.value, cell.decimals);
    case ReportCell::Quantity:
        return trimZeros(plainNumber(cell.value, 3));
    case ReportCell::Percent:
        return plainNumber(roundDiv(cell.value, 10), 1);
    case ReportCell::Count:
        return QString::number(cell.value);
    case ReportCell::Days:
        return plainNumber(roundDiv(cell.value, 100), 1);
    }
    return cell.text;
}

void ReportTable::addRow(const QList<ReportCell> &row, bool total)
{
    if (total)
        totalRows.append(rows.size());
    rows.append(row);
}

bool ReportTable::isNumberColumn(int column) const
{
    for (const QList<ReportCell> &row : rows) {
        if (column < row.size() && !row.at(column).blank)
            return row.at(column).isNumber();
    }
    for (const QList<ReportCell> &row : rows) {
        if (column < row.size())
            return row.at(column).isNumber();
    }
    return false;
}

bool ReportChart::isEmpty() const
{
    if (kind == None || labels.isEmpty())
        return true;
    for (const QList<qint64> &s : series) {
        for (qint64 v : s) {
            if (v != kNoValue && v != 0)
                return false;
        }
    }
    return true;
}

QString ReportChart::valueText(qint64 value) const
{
    ReportCell c;
    c.kind = valueKind;
    c.value = value;
    c.decimals = decimals;
    return cellText(c);
}

QList<QStringList> reportCsvRows(const Report &report)
{
    QList<QStringList> rows;
    rows << QStringList{report.title};
    if (!report.subtitle.isEmpty())
        rows << QStringList{report.subtitle};
    for (const QString &h : report.header)
        rows << QStringList{h};
    for (const ReportTable &t : report.tables) {
        rows << QStringList();
        if (!t.title.isEmpty())
            rows << QStringList{t.title};
        rows << t.columns;
        for (const QList<ReportCell> &row : t.rows) {
            QStringList fields;
            for (const ReportCell &c : row)
                fields << cellCsv(c);
            rows << fields;
        }
    }
    if (!report.notes.isEmpty()) {
        rows << QStringList();
        for (const QString &n : report.notes)
            rows << QStringList{n};
    }
    return rows;
}

// --- The list ----------------------------------------------------------------------------------------------------

QString reportGroupName(ReportGroup group)
{
    return T(kGroupKeys[int(group)]);
}

QString stockByName(StockBy by)
{
    return T(kStockByKeys[int(by)]);
}

QList<ReportInfo> reportList()
{
    QList<ReportInfo> list;
    for (const ReportDef &d : kReports)
        list.append(infoFrom(d));
    return list;
}

ReportInfo reportInfo(ReportId id)
{
    for (const ReportDef &d : kReports) {
        if (d.id == id)
            return infoFrom(d);
    }
    return ReportInfo();
}

// --- The service -------------------------------------------------------------------------------------------------

ReportService::ReportService(Database &db, AccountService &accounts, SettingsService &settings,
                             CurrencyService &currencies, ListService &lists, StockService &stock, MoneyService &money,
                             PurchaseService &purchases, PayablesService &payables, ReceivablesService &receivables,
                             CustomerPaymentService &customerPayments, ConsignmentService &consignment,
                             EshopService &eshops, DeliveryService &deliveries, ShopService &shop, const Clock &clock)
    : m_db(db)
    , m_accounts(accounts)
    , m_settings(settings)
    , m_currencies(currencies)
    , m_lists(lists)
    , m_stock(stock)
    , m_money(money)
    , m_purchases(purchases)
    , m_payables(payables)
    , m_receivables(receivables)
    , m_customerPayments(customerPayments)
    , m_consignment(consignment)
    , m_eshops(eshops)
    , m_deliveries(deliveries)
    , m_shop(shop)
    , m_clock(clock)
{
}

int ReportService::slowMoverDays() const
{
    return int(qBound<qint64>(1, m_settings.intValue(kSlowMoverDays, kDefaultSlowMoverDays), 3650));
}

void ReportService::setSlowMoverDays(int days)
{
    m_accounts.requireAdmin();
    if (days < 1 || days > 3650)
        throw Error(T("report.daysInvalid"), QStringLiteral("days"));
    m_settings.setInt(kSlowMoverDays, days);
}

Currency ReportService::home() const
{
    return m_currencies.home();
}

void ReportService::checkPeriod(const ReportOptions &options) const
{
    if (!options.period.isValid())
        throw Error(T("report.periodInvalid"), QStringLiteral("from"));
    if (options.period.days() > 366 * 20)
        throw Error(T("report.periodTooLong"), QStringLiteral("from"));
}

// "column IN (the category and its subcategories)", or "1" for every category.
QString ReportService::categoryCondition(qint64 categoryId, const QString &column) const
{
    if (categoryId == 0)
        return QStringLiteral("1");
    QStringList ids;
    for (qint64 id : m_lists.categoryAndChildren(categoryId))
        ids << QString::number(id);
    return QStringLiteral("%1 IN (%2)").arg(column, ids.join(QLatin1Char(',')));
}

QString ReportService::productLine(const QString &code, const QString &name) const
{
    return QStringLiteral("%1 %2").arg(code, name);
}

Report ReportService::build(ReportId id, const ReportOptions &options) const
{
    m_accounts.requireAdmin();
    const ReportInfo info = reportInfo(id);
    if (info.usesPeriod)
        checkPeriod(options);
    if ((info.required & FilterCustomer) && options.customerId == 0)
        throw Error(T("report.chooseCustomer"), QStringLiteral("customer"));
    if ((info.required & FilterSupplier) && options.supplierId == 0)
        throw Error(T("report.chooseSupplier"), QStringLiteral("supplier"));
    if ((info.required & FilterConsignor) && options.supplierId == 0)
        throw Error(T("report.chooseConsignor"), QStringLiteral("consignor"));
    if ((info.required & FilterEshop) && options.eshopId == 0)
        throw Error(T("report.chooseEshop"), QStringLiteral("eshop"));
    if ((info.required & FilterCourier) && options.courierId == 0)
        throw Error(T("report.chooseCourier"), QStringLiteral("courier"));
    if ((info.required & FilterAccount) && options.accountId == 0)
        throw Error(T("report.chooseAccount"), QStringLiteral("account"));

    Report r;
    switch (id) {
    case ReportId::SalesSummary:
        r = salesSummary(options);
        break;
    case ReportId::Profit:
        r = profitReport(options);
        break;
    case ReportId::ByProduct:
    case ReportId::ByCategory:
    case ReportId::ByBrand:
        r = byProduct(options, id);
        break;
    case ReportId::ByCustomer:
        r = byCustomer(options);
        break;
    case ReportId::ByClerk:
        r = byClerk(options);
        break;
    case ReportId::HoursAndDays:
        r = hoursAndDays(options);
        break;
    case ReportId::Couriers:
        r = couriers(options);
        break;
    case ReportId::Consignors:
        r = consignors(options);
        break;
    case ReportId::Eshops:
        r = eshopsReport(options);
        break;
    case ReportId::StockOnHand:
        r = stockOnHand(options);
        break;
    case ReportId::Movements:
        r = movements(options);
        break;
    case ReportId::SlowMovers:
        r = slowMovers(options);
        break;
    case ReportId::Losses:
        r = losses(options);
        break;
    case ReportId::SupplierRanking:
        r = supplierRanking(options);
        break;
    case ReportId::PurchasePrices:
        r = purchasePrices(options);
        break;
    case ReportId::Takings:
        r = takings(options);
        break;
    case ReportId::Expenses:
        r = expenses(options);
        break;
    case ReportId::Receivables:
        r = receivablesReport(options);
        break;
    case ReportId::Payables:
        r = payablesReport(options);
        break;
    case ReportId::Accounts:
        r = accountsReport(options);
        break;
    case ReportId::Assets:
        r = assets(options);
        break;
    case ReportId::CustomerStatement:
        r = customerStatement(options);
        break;
    case ReportId::SupplierStatement:
        r = supplierStatement(options);
        break;
    case ReportId::ConsignorStatement:
        r = consignorStatement(options);
        break;
    case ReportId::EshopStatement:
        r = eshopStatement(options);
        break;
    case ReportId::CourierStatement:
        r = courierStatement(options);
        break;
    case ReportId::AccountHistory:
        r = accountHistory(options);
        break;
    }
    if (r.title.isEmpty())
        r.title = info.title;
    if (r.subtitle.isEmpty())
        r.subtitle = info.usesPeriod ? periodText(options.period)
                                     : T("report.asOf").arg(toStoredDate(m_clock.today()));
    return r;
}

// --- The dashboard -----------------------------------------------------------------------------------------------

Dashboard ReportService::dashboard() const
{
    m_accounts.requireAdmin();
    Dashboard d;
    const QDate today = m_clock.today();
    const Currency homeCurrency = home();

    // Net sales so far against the same days before (section 12, Home screens).
    auto compare = [this](const QDate &from, const QDate &to, const QDate &beforeFrom, const QDate &beforeTo) {
        SalesComparison c;
        ReportPeriod now;
        now.from = from;
        now.to = to;
        ReportPeriod before;
        before.from = beforeFrom;
        before.to = beforeTo;
        const SalesTotals n = salesTotals(now);
        c.now = n.netSales();
        c.sales = n.sales;
        c.before = salesTotals(before).netSales();
        return c;
    };
    d.today = compare(today, today, today.addDays(-1), today.addDays(-1));
    const QDate weekStart = today.addDays(1 - today.dayOfWeek());
    d.week = compare(weekStart, today, weekStart.addDays(-7), today.addDays(-7));
    const QDate monthStart(today.year(), today.month(), 1);
    const QDate lastMonthStart = monthStart.addMonths(-1);
    const QDate lastMonthSameDay = qMin(lastMonthStart.addDays(today.day() - 1), monthStart.addDays(-1));
    d.month = compare(monthStart, today, lastMonthStart, lastMonthSameDay);
    ReportPeriod month;
    month.from = monthStart;
    month.to = today;
    d.grossProfitMonth = profit(month).grossProfit;

    // The last 30 days, one bar each.
    d.lastDays.kind = ReportChart::Bars;
    d.lastDays.title = T("dashboard.lastDays");
    d.lastDays.valueKind = ReportCell::Money;
    d.lastDays.decimals = homeCurrency.decimals;
    d.lastDays.seriesNames << T("report.netSales");
    QList<qint64> values;
    QMap<QDate, qint64> byDay;
    const QDate first = today.addDays(-29);
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT s.sale_date, sum(l.net_total) FROM sale_lines l JOIN sales s ON "
                                           "s.id = l.sale_id WHERE s.status = 'posted' AND s.sale_date BETWEEN ? AND ? "
                                           "GROUP BY s.sale_date"),
                            {toStoredDate(first), toStoredDate(today)});
    while (q.next())
        byDay[fromStoredDate(q.value(0).toString())] += q.value(1).toLongLong();
    q = m_db.exec(QStringLiteral("SELECT r.return_date, sum(l.value) FROM customer_return_lines l JOIN customer_returns r "
                                 "ON r.id = l.return_id WHERE r.status = 'posted' AND r.return_date BETWEEN ? AND ? "
                                 "GROUP BY r.return_date"),
                  {toStoredDate(first), toStoredDate(today)});
    while (q.next())
        byDay[fromStoredDate(q.value(0).toString())] -= q.value(1).toLongLong();
    for (QDate day = first; day <= today; day = day.addDays(1)) {
        d.lastDays.labels << day.toString(QStringLiteral("MM-dd"));
        values << byDay.value(day);
    }
    d.lastDays.series << values;

    d.lowStock = m_stock.lowStock().size();

    // Supplier bills overdue, or due within a week.
    for (const OpenPurchase &p : m_payables.openPurchases()) {
        if (p.dueDate < today)
            ++d.payablesOverdue;
        else if (p.dueDate <= today.addDays(7))
            ++d.payablesDueSoon;
    }
    // Customers' sales more than 30 days past their due date.
    for (const OpenSale &s : m_receivables.openSales()) {
        if (s.dueDate.isValid() && s.dueDate.daysTo(today) > 30) {
            ++d.receivablesOverdue;
            d.receivablesOverdueAmount += s.outstanding;
        }
    }

    // Purchase prices that rose past the alert threshold in the last 30 days.
    for (const PriceChangeAlert &a : m_purchases.priceChanges(today.addDays(-30), 20)) {
        if (a.change > 0 && d.priceRises.size() < 5)
            d.priceRises.append(a);
    }

    // Currencies in use with no rate for today or yesterday (FR-C4).
    for (const Currency &c : m_currencies.currencies(true)) {
        if (c.code == homeCurrency.code)
            continue;
        QDate rateDate;
        qint64 rate = 0;
        if (!m_currencies.rateOn(c.code, today, &rate, &rateDate) || rateDate < today.addDays(-1))
            d.oldRates << c.code;
    }

    DeliveryFilter open;
    for (const Delivery &delivery : m_deliveries.deliveries(open)) {
        if (delivery.status == DeliveryStatus::Waiting)
            ++d.deliveriesWaiting;
        else if (delivery.status == DeliveryStatus::Out)
            ++d.deliveriesOut;
    }
    for (const CourierCash &c : m_deliveries.cashHeld())
        d.couriersHold += c.held;
    for (const ConsignorOwed &o : m_consignment.owedToAll())
        d.owedConsignors += o.owed;
    d.owedEshops = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(amount), 0) FROM eshop_entries"));
    for (const Courier &c : m_deliveries.couriers())
        d.owedCouriers += c.feesOwed;
    d.storeCredit = m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(r.value - coalesce((SELECT sum(a.amount) FROM "
                                                  "customer_allocations a WHERE a.source_type = 'return' AND a.source_id = "
                                                  "r.id), 0)), 0) FROM customer_returns r WHERE r.status = 'posted' AND "
                                                  "r.customer_id IS NOT NULL"))
                    + m_db.scalarInt(QStringLiteral("SELECT coalesce(sum(p.home_amount - coalesce((SELECT sum(a.amount) "
                                                    "FROM customer_allocations a WHERE a.source_type = 'payment' AND "
                                                    "a.source_id = p.id), 0)), 0) FROM customer_payments p WHERE p.status = "
                                                    "'posted'"));
    return d;
}

} // namespace sm

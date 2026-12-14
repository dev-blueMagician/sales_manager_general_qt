#include "currencies.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "db/database.h"
#include "error.h"
#include "settings.h"
#include "texts.h"

#include <QSqlQuery>

namespace sm {

namespace {

struct Common
{
    const char *code;
    const char *symbol;
    int decimals;
};

// ISO 4217 codes and minor units. The names are in the text file under currencyNames.
const Common kCommon[] = {
    {"AED", "AED", 2},   {"AFN", "؋", 2}, {"ARS", "AR$", 2},  {"AUD", "A$", 2},    {"BDT", "৳", 2},
    {"BGN", "BGN", 2},   {"BHD", "BHD", 3},    {"BRL", "R$", 2},   {"CAD", "CA$", 2},   {"CHF", "CHF", 2},
    {"CLP", "CL$", 0},   {"CNY", "CN¥", 2}, {"COP", "COL$", 2}, {"CZK", "Kč", 2}, {"DKK", "DKK", 2},
    {"EGP", "E£", 2}, {"EUR", "€", 2}, {"GBP", "£", 2}, {"GHS", "GH₵", 2}, {"HKD", "HK$", 2},
    {"HUF", "Ft", 2},    {"IDR", "Rp", 2},     {"ILS", "₪", 2}, {"INR", "₹", 2}, {"JOD", "JOD", 3},
    {"JPY", "JP¥", 0}, {"KES", "KSh", 2}, {"KGS", "KGS", 2},  {"KHR", "៛", 2}, {"KRW", "₩", 0},
    {"KWD", "KWD", 3},   {"KZT", "₸", 2}, {"LAK", "₭", 2}, {"LKR", "LKR", 2},  {"MAD", "MAD", 2},
    {"MMK", "MMK", 2},   {"MNT", "₮", 2}, {"MOP", "MOP$", 2}, {"MXN", "MX$", 2},   {"MYR", "RM", 2},
    {"NGN", "₦", 2}, {"NOK", "NOK", 2},   {"NPR", "NPR", 2},  {"NZD", "NZ$", 2},   {"OMR", "OMR", 3},
    {"PEN", "S/", 2},    {"PHP", "₱", 2}, {"PKR", "PKR", 2},  {"PLN", "zł", 2}, {"QAR", "QAR", 2},
    {"RON", "lei", 2},   {"RUB", "₽", 2}, {"SAR", "SAR", 2},  {"SEK", "SEK", 2},   {"SGD", "S$", 2},
    {"THB", "฿", 2}, {"TRY", "₺", 2}, {"TWD", "NT$", 2}, {"UAH", "₴", 2}, {"USD", "US$", 2},
    {"UZS", "UZS", 2},   {"VND", "₫", 0}, {"ZAR", "R", 2},
};

Currency fromRow(QSqlQuery &q)
{
    Currency c;
    c.code = q.value(0).toString();
    c.name = q.value(1).toString();
    c.symbol = q.value(2).toString();
    c.decimals = q.value(3).toInt();
    return c;
}

// Queries that find money or rates recorded in a currency (FR-C1). Each takes the currency code once. Later build
// steps add the tables they bring.
const char *const kUsageInCurrency[] = {
    "SELECT 1 FROM exchange_rates WHERE currency_code = ? LIMIT 1",
    "SELECT 1 FROM account_entries e JOIN money_accounts a ON a.id = e.account_id WHERE a.currency_code = ? LIMIT 1",
    "SELECT 1 FROM money_accounts WHERE currency_code = ? AND opening_balance <> 0 LIMIT 1",
    "SELECT 1 FROM purchases WHERE currency_code = ? LIMIT 1",
    "SELECT 1 FROM supplier_payments WHERE currency_code = ? LIMIT 1",
    "SELECT 1 FROM supplier_returns WHERE currency_code = ? LIMIT 1",
    "SELECT 1 FROM purchase_orders WHERE currency_code = ? LIMIT 1",
    "SELECT 1 FROM sale_payments WHERE currency_code = ? LIMIT 1",
    "SELECT 1 FROM customer_refunds WHERE currency_code = ? LIMIT 1",
    "SELECT 1 FROM eshop_payments WHERE currency_code = ? LIMIT 1",
    "SELECT 1 FROM customer_payments WHERE currency_code = ? LIMIT 1",
    "SELECT 1 FROM customer_paybacks WHERE currency_code = ? LIMIT 1",
};

// The home currency is also used once any money at all, or any rate, has been recorded.
const char *const kUsageAny[] = {
    "SELECT 1 FROM exchange_rates LIMIT 1",
    "SELECT 1 FROM account_entries LIMIT 1",
    "SELECT 1 FROM money_accounts WHERE opening_balance <> 0 LIMIT 1",
    "SELECT 1 FROM products WHERE selling_price <> 0 OR cost_price <> 0 LIMIT 1",
    "SELECT 1 FROM stock_movements WHERE value <> 0 LIMIT 1",
    "SELECT 1 FROM sales WHERE total <> 0 LIMIT 1",
    "SELECT 1 FROM customer_returns WHERE value <> 0 LIMIT 1",
    "SELECT 1 FROM customers WHERE credit_limit > 0 LIMIT 1",
    "SELECT 1 FROM couriers WHERE default_fee > 0 LIMIT 1",
    "SELECT 1 FROM eshops WHERE commission_kind = 'fixed' AND commission > 0 OR order_fee > 0 LIMIT 1",
    "SELECT 1 FROM eshop_entries LIMIT 1",
    "SELECT 1 FROM consignor_entries LIMIT 1",
    "SELECT 1 FROM suppliers WHERE payout_kind IN ('consignorFixed', 'shopFixed') AND payout_amount > 0 LIMIT 1",
};

} // namespace

QList<Currency> commonCurrencies()
{
    QList<Currency> list;
    for (const Common &c : kCommon) {
        Currency currency;
        currency.code = QString::fromLatin1(c.code);
        currency.name = T(QStringLiteral(SM_TEXT_PREFIX("currencyNames.")) + currency.code);
        currency.symbol = QString::fromUtf8(c.symbol);
        currency.decimals = c.decimals;
        list.append(currency);
    }
    return list;
}

Currency commonCurrency(const QString &code)
{
    for (const Currency &c : commonCurrencies()) {
        if (c.code == code)
            return c;
    }
    return Currency();
}

CurrencyService::CurrencyService(Database &db, AuditLog &audit, SettingsService &settings, AccountService &accounts,
                                 const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_settings(settings)
    , m_accounts(accounts)
    , m_clock(clock)
{
}

void CurrencyService::requireAdmin() const
{
    m_accounts.requireAdmin();
}

Currency CurrencyService::home() const
{
    const QString code = homeCode();
    if (code.isEmpty() || !exists(code))
        return Currency();
    return currency(code);
}

QString CurrencyService::homeCode() const
{
    return m_settings.value(setting::kHomeCurrency);
}

bool CurrencyService::exists(const QString &code) const
{
    return m_db.scalar(QStringLiteral("SELECT 1 FROM currencies WHERE code = ?"), {code}).isValid();
}

Currency CurrencyService::currency(const QString &code) const
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT code, name, symbol, decimals FROM currencies WHERE code = ?"), {code});
    if (!q.next())
        throw Error(T("currency.unknown").arg(code));
    return fromRow(q);
}

QList<Currency> CurrencyService::currencies(bool activeOnly) const
{
    QList<Currency> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT code, name, symbol, decimals FROM currencies %1 "
                                           "ORDER BY code = ? DESC, code")
                                .arg(activeOnly ? QStringLiteral("WHERE active = 1") : QString()),
                            {homeCode()});
    while (q.next())
        list.append(fromRow(q));
    return list;
}

QList<CurrencyRow> CurrencyService::rows() const
{
    QList<CurrencyRow> list;
    const QString homeCodeValue = homeCode();
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT code, name, symbol, decimals, active, cash FROM currencies "
                                           "ORDER BY code = ? DESC, code"),
                            {homeCodeValue});
    while (q.next()) {
        CurrencyRow r;
        r.currency = fromRow(q);
        r.active = q.value(4).toInt() == 1;
        r.cash = q.value(5).toInt() == 1;
        r.home = r.currency.code == homeCodeValue;
        list.append(r);
    }
    for (CurrencyRow &r : list) {
        r.used = isUsed(r.currency.code);
        if (!r.home)
            rateOn(r.currency.code, QDate(9999, 12, 31), &r.latestRate, &r.latestRateDate);
    }
    return list;
}

bool CurrencyService::isActive(const QString &code) const
{
    return m_db.scalarInt(QStringLiteral("SELECT active FROM currencies WHERE code = ?"), {code}) == 1;
}

bool CurrencyService::takesCash(const QString &code) const
{
    return m_db.scalarInt(QStringLiteral("SELECT cash FROM currencies WHERE code = ? AND active = 1"), {code}) == 1;
}

QList<Currency> CurrencyService::cashCurrencies() const
{
    QList<Currency> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT code, name, symbol, decimals FROM currencies "
                                           "WHERE active = 1 AND cash = 1 ORDER BY code = ? DESC, code"),
                            {homeCode()});
    while (q.next())
        list.append(fromRow(q));
    return list;
}

bool CurrencyService::isUsed(const QString &code) const
{
    for (const char *sql : kUsageInCurrency) {
        if (m_db.scalar(QString::fromLatin1(sql), {code}).isValid())
            return true;
    }
    if (code == homeCode()) {
        for (const char *sql : kUsageAny) {
            if (m_db.scalar(QString::fromLatin1(sql)).isValid())
                return true;
        }
    }
    return false;
}

void CurrencyService::setUpHome(Currency currency)
{
    validateCurrency(&currency);
    Transaction tx(m_db);
    if (!exists(currency.code)) {
        m_db.exec(QStringLiteral("INSERT INTO currencies (code, name, symbol, decimals, active, created_at) "
                                 "VALUES (?, ?, ?, ?, 1, ?)"),
                  {currency.code, currency.name, currency.symbol, currency.decimals, toStoredTime(m_clock.nowUtc())});
    }
    m_settings.setValue(setting::kHomeCurrency, currency.code);
    m_audit.record(QStringLiteral("homeCurrencySet"), QStringLiteral("%1 (%2, %3)")
                                                          .arg(currency.code, currency.name)
                                                          .arg(T("currencies.decimalsCount", currency.decimals)));
    tx.commit();
}

void CurrencyService::addCurrency(Currency currency, bool cash)
{
    requireAdmin();
    validateCurrency(&currency);
    if (exists(currency.code))
        throw Error(T("currencies.exists").arg(currency.code), QStringLiteral("code"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("INSERT INTO currencies (code, name, symbol, decimals, active, cash, created_at) "
                             "VALUES (?, ?, ?, ?, 1, ?, ?)"),
              {currency.code, currency.name, currency.symbol, currency.decimals, cash ? 1 : 0,
               toStoredTime(m_clock.nowUtc())});
    if (cash && m_makeDrawer)
        m_makeDrawer(currency.code);
    m_audit.record(QStringLiteral("currencyAdded"), QStringLiteral("%1 (%2)").arg(currency.code, currency.name));
    tx.commit();
}

void CurrencyService::updateCurrency(const QString &code, const QString &name, const QString &symbol, int decimals)
{
    requireAdmin();
    Currency c = currency(code);
    const int oldDecimals = c.decimals;
    c.name = name;
    c.symbol = symbol;
    c.decimals = decimals;
    validateCurrency(&c);
    if (c.decimals != oldDecimals && isUsed(code))
        throw Error(T("currencies.decimalsFixed").arg(code), QStringLiteral("decimals"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE currencies SET name = ?, symbol = ?, decimals = ? WHERE code = ?"),
              {c.name, c.symbol, c.decimals, code});
    m_audit.record(QStringLiteral("currencyChanged"), QStringLiteral("%1 (%2, %3, %4)")
                                                          .arg(code, c.name, c.symbol)
                                                          .arg(T("currencies.decimalsCount", c.decimals)));
    tx.commit();
}

void CurrencyService::correctHome(Currency currency)
{
    requireAdmin();
    validateCurrency(&currency);
    const QString old = homeCode();
    if (currency.code == old) {
        updateCurrency(old, currency.name, currency.symbol, currency.decimals);
        return;
    }
    if (isUsed(old))
        throw Error(T("currencies.homeFixed"), QStringLiteral("code"));
    if (exists(currency.code))
        throw Error(T("currencies.exists").arg(currency.code), QStringLiteral("code"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("INSERT INTO currencies (code, name, symbol, decimals, active, cash, created_at) "
                             "VALUES (?, ?, ?, ?, 1, 1, ?)"),
              {currency.code, currency.name, currency.symbol, currency.decimals, toStoredTime(m_clock.nowUtc())});
    // Nothing has been recorded in the old currency, so its accounts and methods simply move to the new one.
    m_db.exec(QStringLiteral("UPDATE money_accounts SET currency_code = ? WHERE currency_code = ?"), {currency.code, old});
    m_db.exec(QStringLiteral("UPDATE money_accounts SET name = ? WHERE kind = 'cash' AND currency_code = ? AND name = ?"),
              {T("seed.cashDrawer").arg(currency.code), currency.code, T("seed.cashDrawer").arg(old)});
    m_db.exec(QStringLiteral("UPDATE payment_methods SET currency_code = ? WHERE currency_code = ?"), {currency.code, old});
    m_settings.setValue(setting::kHomeCurrency, currency.code);
    m_db.exec(QStringLiteral("DELETE FROM currencies WHERE code = ?"), {old});
    m_audit.record(QStringLiteral("homeCurrencySet"), T("auditDetails.renamed").arg(old, currency.code));
    tx.commit();
}

void CurrencyService::setActive(const QString &code, bool active)
{
    requireAdmin();
    currency(code);
    if (!active && code == homeCode())
        throw Error(T("currencies.homeAlwaysActive"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE currencies SET active = ? WHERE code = ?"), {active ? 1 : 0, code});
    m_audit.record(active ? QStringLiteral("currencyActivated") : QStringLiteral("currencyDeactivated"), code);
    tx.commit();
}

void CurrencyService::setCash(const QString &code, bool cash)
{
    requireAdmin();
    currency(code);
    if (!cash && code == homeCode())
        throw Error(T("currencies.homeCash"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE currencies SET cash = ? WHERE code = ?"), {cash ? 1 : 0, code});
    if (cash && m_makeDrawer)
        m_makeDrawer(code);
    m_audit.record(cash ? QStringLiteral("currencyCashOn") : QStringLiteral("currencyCashOff"), code);
    tx.commit();
}

void CurrencyService::setRate(const QString &code, const QDate &date, qint64 rate)
{
    requireAdmin();
    currency(code);
    if (code == homeCode())
        throw Error(T("rates.notForHome"));
    if (!date.isValid())
        throw Error(T("rates.dateMissing"), QStringLiteral("rateDate"));
    if (rate <= 0)
        throw Error(T("money.rateInvalid"), QStringLiteral("rate"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("INSERT INTO exchange_rates (currency_code, rate_date, rate, created_at, created_by) "
                             "VALUES (?, ?, ?, ?, ?) ON CONFLICT (currency_code, rate_date) DO UPDATE SET "
                             "rate = excluded.rate, created_at = excluded.created_at, created_by = excluded.created_by"),
              {code, toStoredDate(date), rate, toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id});
    m_audit.record(QStringLiteral("rateSet"), T("auditDetails.rate").arg(code, toStoredDate(date), formatRate(rate),
                                                                         homeCode()));
    tx.commit();
}

void CurrencyService::deleteRate(const QString &code, const QDate &date)
{
    requireAdmin();
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("DELETE FROM exchange_rates WHERE currency_code = ? AND rate_date = ?"),
              {code, toStoredDate(date)});
    m_audit.record(QStringLiteral("rateDeleted"), QStringLiteral("%1 %2").arg(code, toStoredDate(date)));
    tx.commit();
}

QList<ExchangeRate> CurrencyService::rates(const QString &code) const
{
    QList<ExchangeRate> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT rate_date, rate FROM exchange_rates WHERE currency_code = ? "
                                           "ORDER BY rate_date DESC"),
                            {code});
    while (q.next()) {
        ExchangeRate r;
        r.code = code;
        r.date = fromStoredDate(q.value(0).toString());
        r.rate = q.value(1).toLongLong();
        list.append(r);
    }
    return list;
}

bool CurrencyService::rateOn(const QString &code, const QDate &date, qint64 *rate, QDate *rateDate) const
{
    if (code == homeCode()) {
        *rate = kRateOne;
        if (rateDate)
            *rateDate = date;
        return true;
    }
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT rate, rate_date FROM exchange_rates WHERE currency_code = ? "
                                           "AND rate_date <= ? ORDER BY rate_date DESC LIMIT 1"),
                            {code, toStoredDate(date)});
    if (!q.next())
        return false;
    *rate = q.value(0).toLongLong();
    if (rateDate)
        *rateDate = fromStoredDate(q.value(1).toString());
    return true;
}

qint64 CurrencyService::rateFor(const QString &code, const QDate &date) const
{
    qint64 rate = 0;
    if (!rateOn(code, date, &rate))
        throw Error(T("rates.missing").arg(code, toStoredDate(date)), QStringLiteral("rate"));
    return rate;
}

} // namespace sm

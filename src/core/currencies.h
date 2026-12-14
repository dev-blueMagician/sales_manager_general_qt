#ifndef SM_CURRENCIES_H
#define SM_CURRENCIES_H

#include "money.h"

#include <QDate>
#include <QList>
#include <QString>
#include <functional>

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class Database;
class SettingsService;

// The common currencies offered at first run and when adding a currency (FR-C1), with their usual symbols. Symbols
// that several currencies share are written in full, such as US$ and HK$, or replaced by the code.
QList<Currency> commonCurrencies();
// A common currency by code, or an invalid one.
Currency commonCurrency(const QString &code);

struct CurrencyRow
{
    Currency currency;
    bool home = false;
    bool active = true;
    bool cash = false;       // the shop takes cash in it, into its own drawer
    bool used = false;       // money or a rate has been recorded: its code and decimals are fixed
    QDate latestRateDate;    // invalid if none
    qint64 latestRate = 0;
};

struct ExchangeRate
{
    QString code;
    QDate date;
    qint64 rate = 0; // home units per one unit of the currency, in 10^-10
};

// Currencies and exchange rates (section 5).
class CurrencyService
{
public:
    CurrencyService(Database &db, AuditLog &audit, SettingsService &settings, AccountService &accounts,
                    const Clock &clock);

    // Called when a currency is first taken for cash, so its drawer exists (MoneyService does this).
    void setCashDrawerMaker(const std::function<void(const QString &)> &maker) { m_makeDrawer = maker; }

    // The home currency. Invalid before first run.
    Currency home() const;
    QString homeCode() const;

    bool exists(const QString &code) const;
    // Throws Error if there is no such currency.
    Currency currency(const QString &code) const;
    // The home currency first, then the others by code.
    QList<Currency> currencies(bool activeOnly = false) const;
    QList<CurrencyRow> rows() const;
    bool isActive(const QString &code) const;
    bool takesCash(const QString &code) const;
    // The active currencies the shop takes cash in, home first.
    QList<Currency> cashCurrencies() const;
    // True once money or a rate in this currency has been recorded (for the home currency: any money or rate).
    bool isUsed(const QString &code) const;

    // Used by first run: adds the home currency and records it as such. Throws Error.
    void setUpHome(Currency currency);

    // FR-C1, FR-C2: admins only. Throw Error.
    void addCurrency(Currency currency, bool cash);
    // The name and symbol can always change; the decimals only while the currency isn't used.
    void updateCurrency(const QString &code, const QString &name, const QString &symbol, int decimals);
    // Corrects the home currency's code (and the rest) while nothing has been recorded in it.
    void correctHome(Currency currency);
    void setActive(const QString &code, bool active);
    void setCash(const QString &code, bool cash);

    // FR-C3: one rate per currency per day; saving another for the same day replaces it.
    void setRate(const QString &code, const QDate &date, qint64 rate);
    void deleteRate(const QString &code, const QDate &date);
    // Newest first.
    QList<ExchangeRate> rates(const QString &code) const;
    // The latest rate on or before the date. The home currency's rate is always 1. Returns false if there is none.
    bool rateOn(const QString &code, const QDate &date, qint64 *rate, QDate *rateDate = nullptr) const;
    // Like rateOn(), but throws Error saying which rate is missing.
    qint64 rateFor(const QString &code, const QDate &date) const;

private:
    void requireAdmin() const;

    Database &m_db;
    AuditLog &m_audit;
    SettingsService &m_settings;
    AccountService &m_accounts;
    const Clock &m_clock;
    std::function<void(const QString &)> m_makeDrawer;
};

} // namespace sm

#endif

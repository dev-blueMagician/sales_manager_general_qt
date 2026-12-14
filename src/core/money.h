#ifndef SM_MONEY_H
#define SM_MONEY_H

#include <QList>
#include <QString>
#include <QtGlobal>

// Money, exchange rates and percentages (section 5, NFR-3). Everything is a whole number:
// - an amount is whole minor units of its currency, such as cents
// - a rate is whole units of 10^-10, meaning home-currency units per one unit of the other currency, so
//   "1 USD = 32.45" is 324500000000
// - a percentage is whole hundredths of a percent, so 12.5% is 1250.
// Every division rounds half away from zero, through roundDiv(), so reversing an entry gives exactly the
// negative of its conversion.

namespace sm {

struct Currency
{
    QString code;   // three capital letters
    QString name;
    QString symbol;
    int decimals = 2; // 0 to 3

    bool isValid() const { return !code.isEmpty(); }
};

// Trims a currency typed by hand and puts its code in capitals. Throws Error if something is wrong (FR-C1).
void validateCurrency(Currency *currency);

const int kRateDecimals = 10;
const qint64 kRateOne = 10000000000LL;
const qint64 kPercentOne = 100;    // 1% in hundredths of a percent
const qint64 kPercentAll = 10000;  // 100%

// 10 to the power n, for n from 0 to 18.
qint64 pow10(int n);

// n / d, rounded half away from zero. Throws Error if d is 0 or the result doesn't fit in 64 bits.
qint64 roundDiv(__int128 n, __int128 d);
// a * b / c, rounded half away from zero, without overflow in between.
qint64 mulDiv(qint64 a, qint64 b, qint64 c);

// Converts an amount in another currency to the home currency at a rate (FR-C4).
qint64 toHome(qint64 minor, int fromDecimals, qint64 rate, int homeDecimals);
// Converts a home-currency amount to another currency at a rate.
qint64 fromHome(qint64 homeMinor, int homeDecimals, qint64 rate, int toDecimals);
// The rate at which foreignMinor is worth homeMinor, as when a supplier agrees what a payment pays off (FR-P9).
// Throws Error if either amount is zero or they have different signs.
qint64 impliedRate(qint64 foreignMinor, int foreignDecimals, qint64 homeMinor, int homeDecimals);

// Splits total over the lines in proportion to their weights, so that the parts add up to total exactly. Each
// part is first cut toward zero, and the units left over go to the lines with the largest remainders (the
// earlier line on a tie). Weights must not be negative; if they are all zero, the lines share equally.
QList<qint64> splitByWeights(qint64 total, const QList<qint64> &weights);

// "1,234.50": an amount in major units with thousands separators.
QString formatAmount(qint64 minor, int decimals);
// "NT$ 1,234" with the symbol.
QString formatMoney(qint64 minor, const Currency &currency);
// "USD 1,234.50" with the code.
QString formatMoneyCode(qint64 minor, const Currency &currency);

// Reads an amount typed in major units, such as "1,234.5". Commas are thousands separators and the point is the
// decimal point. Fails if it isn't a number, has more decimals than allowed, is negative when that isn't allowed,
// or is too big.
bool parseAmount(const QString &text, int decimals, qint64 *minor, bool allowNegative = false);

// Reads a rate such as "32.45": above zero, with up to 10 decimals (FR-C3).
bool parseRate(const QString &text, qint64 *rate);
// "32.45", without trailing zeros.
QString formatRate(qint64 rate);

// Reads a percentage such as "12.5" or "12.5%", from 0 to 100, with up to 2 decimals.
bool parsePercent(const QString &text, qint64 *hundredths);
// "12.5%"
QString formatPercent(qint64 hundredths);
// amount * percentage, rounded.
qint64 percentOf(qint64 amount, qint64 hundredths);

} // namespace sm

#endif

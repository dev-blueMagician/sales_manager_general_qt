#include "money.h"

#include "error.h"
#include "texts.h"

#include <QVector>

#include <algorithm>
#include <limits>

namespace sm {

namespace {

const __int128 kInt64Max = static_cast<__int128>(std::numeric_limits<qint64>::max());
const __int128 kInt64Min = static_cast<__int128>(std::numeric_limits<qint64>::min());

__int128 abs128(__int128 v)
{
    return v < 0 ? -v : v;
}

qint64 checked(__int128 v)
{
    if (v > kInt64Max || v < kInt64Min)
        throw Error(T("money.tooBig"));
    return static_cast<qint64>(v);
}

// Reads "[-]digits[.digits]" with at most maxDecimals decimals (extra zeros after them are allowed) and at most
// maxIntegerDigits before the point. Commas are dropped first. The result is scaled by 10^scale.
bool parseScaled(QString text, int scale, int maxDecimals, int maxIntegerDigits, bool allowNegative, qint64 *out)
{
    text = text.trimmed();
    text.remove(QLatin1Char(','));
    text.remove(QLatin1Char(' '));
    if (text.isEmpty())
        return false;
    bool negative = false;
    if (text.startsWith(QLatin1Char('-')) || text.startsWith(QChar(0x2212))) {
        negative = true;
        text.remove(0, 1);
    } else if (text.startsWith(QLatin1Char('+'))) {
        text.remove(0, 1);
    }
    if (negative && !allowNegative)
        return false;
    const int point = text.indexOf(QLatin1Char('.'));
    QString whole = point < 0 ? text : text.left(point);
    QString fraction = point < 0 ? QString() : text.mid(point + 1);
    if (whole.isEmpty() && fraction.isEmpty())
        return false;
    if (fraction.contains(QLatin1Char('.')))
        return false;
    for (QChar c : whole + fraction) {
        if (c < QLatin1Char('0') || c > QLatin1Char('9'))
            return false;
    }
    while (whole.size() > 1 && whole.startsWith(QLatin1Char('0')))
        whole.remove(0, 1);
    if (whole.size() > maxIntegerDigits)
        return false;
    while (fraction.size() > maxDecimals && fraction.endsWith(QLatin1Char('0')))
        fraction.chop(1);
    if (fraction.size() > maxDecimals)
        return false;
    while (fraction.size() < scale)
        fraction.append(QLatin1Char('0'));
    const QString digits = (whole.isEmpty() ? QStringLiteral("0") : whole) + fraction;
    bool ok = false;
    const qint64 value = digits.toLongLong(&ok);
    if (!ok)
        return false;
    *out = negative ? -value : value;
    return true;
}

QString grouped(quint64 n)
{
    QString digits = QString::number(n);
    for (int i = digits.size() - 3; i > 0; i -= 3)
        digits.insert(i, QLatin1Char(','));
    return digits;
}

} // namespace

void validateCurrency(Currency *currency)
{
    currency->code = currency->code.trimmed().toUpper();
    currency->name = currency->name.trimmed();
    currency->symbol = currency->symbol.trimmed();
    if (currency->code.size() != 3)
        throw Error(T("currency.codeInvalid"), QStringLiteral("code"));
    for (QChar c : currency->code) {
        if (c < QLatin1Char('A') || c > QLatin1Char('Z'))
            throw Error(T("currency.codeInvalid"), QStringLiteral("code"));
    }
    if (currency->name.isEmpty())
        throw Error(T("currency.nameMissing"), QStringLiteral("name"));
    if (currency->symbol.isEmpty())
        currency->symbol = currency->code;
    if (currency->decimals < 0 || currency->decimals > 3)
        throw Error(T("currency.decimalsInvalid"), QStringLiteral("decimals"));
}

qint64 pow10(int n)
{
    Q_ASSERT(n >= 0 && n <= 18);
    qint64 v = 1;
    for (int i = 0; i < n; ++i)
        v *= 10;
    return v;
}

qint64 roundDiv(__int128 n, __int128 d)
{
    if (d == 0)
        throw Error(T("money.divideByZero"));
    __int128 q = n / d;
    const __int128 r = n % d;
    if (2 * abs128(r) >= abs128(d))
        q += ((n < 0) != (d < 0)) ? -1 : 1;
    return checked(q);
}

qint64 mulDiv(qint64 a, qint64 b, qint64 c)
{
    return roundDiv(static_cast<__int128>(a) * b, c);
}

qint64 toHome(qint64 minor, int fromDecimals, qint64 rate, int homeDecimals)
{
    const __int128 n = static_cast<__int128>(minor) * rate * pow10(homeDecimals);
    const __int128 d = static_cast<__int128>(pow10(fromDecimals)) * kRateOne;
    return roundDiv(n, d);
}

qint64 fromHome(qint64 homeMinor, int homeDecimals, qint64 rate, int toDecimals)
{
    if (rate <= 0)
        throw Error(T("money.rateInvalid"));
    const __int128 n = static_cast<__int128>(homeMinor) * kRateOne * pow10(toDecimals);
    const __int128 d = static_cast<__int128>(rate) * pow10(homeDecimals);
    return roundDiv(n, d);
}

qint64 impliedRate(qint64 foreignMinor, int foreignDecimals, qint64 homeMinor, int homeDecimals)
{
    if (foreignMinor == 0 || homeMinor == 0 || ((foreignMinor < 0) != (homeMinor < 0)))
        throw Error(T("money.rateInvalid"));
    const __int128 n = static_cast<__int128>(homeMinor) * pow10(foreignDecimals) * kRateOne;
    const __int128 d = static_cast<__int128>(foreignMinor) * pow10(homeDecimals);
    const qint64 rate = roundDiv(n, d);
    if (rate <= 0)
        throw Error(T("money.rateInvalid"));
    return rate;
}

QList<qint64> splitByWeights(qint64 total, const QList<qint64> &weights)
{
    QList<qint64> parts;
    const int count = weights.size();
    if (count == 0)
        return parts;
    __int128 sum = 0;
    for (qint64 w : weights) {
        Q_ASSERT(w >= 0);
        sum += w;
    }
    QVector<__int128> rawWeights(count);
    for (int i = 0; i < count; ++i)
        rawWeights[i] = sum == 0 ? 1 : weights.at(i);
    const __int128 divisor = sum == 0 ? count : sum;

    QVector<__int128> remainders(count);
    __int128 allocated = 0;
    for (int i = 0; i < count; ++i) {
        const __int128 product = static_cast<__int128>(total) * rawWeights[i];
        const __int128 q = product / divisor; // toward zero
        remainders[i] = abs128(product % divisor);
        parts.append(static_cast<qint64>(q));
        allocated += q;
    }
    __int128 left = static_cast<__int128>(total) - allocated;
    const int step = left < 0 ? -1 : 1;
    QVector<int> order(count);
    for (int i = 0; i < count; ++i)
        order[i] = i;
    std::stable_sort(order.begin(), order.end(),
                     [&remainders](int a, int b) { return remainders[a] > remainders[b]; });
    for (int k = 0; left != 0 && k < count; ++k) {
        parts[order[k]] += step;
        left -= step;
    }
    Q_ASSERT(left == 0);
    return parts;
}

QString formatAmount(qint64 minor, int decimals)
{
    const bool negative = minor < 0;
    // Work with the magnitude in 128 bits so the smallest qint64 can be shown too.
    const __int128 magnitude = abs128(minor);
    const quint64 scale = static_cast<quint64>(pow10(decimals));
    const quint64 whole = static_cast<quint64>(magnitude / scale);
    const quint64 fraction = static_cast<quint64>(magnitude % scale);
    QString text = grouped(whole);
    if (decimals > 0)
        text += QLatin1Char('.') + QString::number(fraction).rightJustified(decimals, QLatin1Char('0'));
    return negative ? QLatin1Char('-') + text : text;
}

QString formatMoney(qint64 minor, const Currency &currency)
{
    return currency.symbol + QLatin1Char(' ') + formatAmount(minor, currency.decimals);
}

QString formatMoneyCode(qint64 minor, const Currency &currency)
{
    return currency.code + QLatin1Char(' ') + formatAmount(minor, currency.decimals);
}

bool parseAmount(const QString &text, int decimals, qint64 *minor, bool allowNegative)
{
    return parseScaled(text, decimals, decimals, 15, allowNegative, minor);
}

bool parseRate(const QString &text, qint64 *rate)
{
    qint64 value = 0;
    if (!parseScaled(text, kRateDecimals, kRateDecimals, 8, false, &value) || value <= 0)
        return false;
    *rate = value;
    return true;
}

QString formatRate(qint64 rate)
{
    QString text = formatAmount(rate, kRateDecimals);
    text.remove(QLatin1Char(','));
    while (text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text;
}

bool parsePercent(const QString &text, qint64 *hundredths)
{
    QString t = text.trimmed();
    if (t.endsWith(QLatin1Char('%')))
        t.chop(1);
    qint64 value = 0;
    if (!parseScaled(t, 2, 2, 3, false, &value) || value > kPercentAll)
        return false;
    *hundredths = value;
    return true;
}

QString formatPercent(qint64 hundredths)
{
    QString text = formatAmount(hundredths, 2);
    while (text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text + QLatin1Char('%');
}

qint64 percentOf(qint64 amount, qint64 hundredths)
{
    return mulDiv(amount, hundredths, kPercentAll);
}

} // namespace sm

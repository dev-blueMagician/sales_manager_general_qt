#include "quantity.h"

#include "money.h"

namespace sm {

bool parseQuantity(const QString &text, int decimals, qint64 *thousandths, bool allowNegative)
{
    Q_ASSERT(decimals >= 0 && decimals <= 3);
    qint64 value = 0;
    // Read with three decimals, then check the unit's own limit.
    if (!parseAmount(text, 3, &value, allowNegative))
        return false;
    if (!fitsDecimals(value, decimals))
        return false;
    *thousandths = value;
    return true;
}

QString formatQuantity(qint64 thousandths)
{
    QString text = formatAmount(thousandths, 3);
    while (text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text;
}

bool fitsDecimals(qint64 thousandths, int decimals)
{
    const qint64 step = pow10(3 - decimals);
    return thousandths % step == 0;
}

} // namespace sm

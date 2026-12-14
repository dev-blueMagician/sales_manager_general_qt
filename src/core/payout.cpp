#include "payout.h"

#include "error.h"
#include "money.h"
#include "quantity.h"
#include "texts.h"

namespace sm {

namespace {

const char *const kCodes[kPayoutKindCount] = {"consignorFixed", "consignorPercent", "shopFixed", "shopPercent"};

} // namespace

QString payoutKindCode(PayoutKind kind)
{
    return QString::fromLatin1(kCodes[int(kind)]);
}

bool payoutKindFromCode(const QString &code, PayoutKind *kind)
{
    for (int i = 0; i < kPayoutKindCount; ++i) {
        if (code == QLatin1String(kCodes[i])) {
            *kind = PayoutKind(i);
            return true;
        }
    }
    return false;
}

QString payoutKindName(PayoutKind kind)
{
    return T(QStringLiteral(SM_TEXT_PREFIX("payoutKinds.")) + payoutKindCode(kind));
}

qint64 consignorShare(const PayoutRule &rule, qint64 netTotal, qint64 quantity)
{
    if (!rule.set)
        return 0;
    switch (rule.kind) {
    case PayoutKind::ConsignorFixed:
        return mulDiv(rule.amount, quantity, kQuantityOne);
    case PayoutKind::ConsignorPercent:
        return percentOf(netTotal, rule.amount);
    case PayoutKind::ShopFixed:
        return qMax<qint64>(0, netTotal - mulDiv(rule.amount, quantity, kQuantityOne));
    case PayoutKind::ShopPercent:
        return netTotal - percentOf(netTotal, rule.amount);
    }
    return 0;
}

QString payoutRuleText(const PayoutRule &rule, const Currency &home)
{
    if (!rule.set)
        return T("payoutKinds.none");
    const QString amount = rule.isPercent() ? formatPercent(rule.amount) : formatMoney(rule.amount, home);
    return T(QStringLiteral(SM_TEXT_PREFIX("payoutRules.")) + payoutKindCode(rule.kind)).arg(amount);
}

void checkPayoutRule(const PayoutRule &rule, const QString &field)
{
    if (!rule.set)
        return;
    if (rule.amount < 0 || (rule.isPercent() && rule.amount > kPercentAll))
        throw Error(T("consignment.ruleInvalid"), field);
}

} // namespace sm

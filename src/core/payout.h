#ifndef SM_PAYOUT_H
#define SM_PAYOUT_H

#include <QString>

namespace sm {

struct Currency;

// How a consigned item's price is shared (FR-N1): the consignor gets a fixed amount or a percentage of it, or the
// shop keeps one and the consignor gets the rest.
enum class PayoutKind { ConsignorFixed, ConsignorPercent, ShopFixed, ShopPercent };
const int kPayoutKindCount = 4;
QString payoutKindCode(PayoutKind kind);
// False when the code names no kind.
bool payoutKindFromCode(const QString &code, PayoutKind *kind);
QString payoutKindName(PayoutKind kind);

struct PayoutRule
{
    bool set = false;
    PayoutKind kind = PayoutKind::ConsignorPercent;
    qint64 amount = 0; // home minor units for each unit with a fixed rule; hundredths of a percent otherwise
    bool isPercent() const { return kind == PayoutKind::ConsignorPercent || kind == PayoutKind::ShopPercent; }
};

// What the consignor gets for goods sold for netTotal (home minor units after discounts), quantity in thousandths.
// Never below 0: when the shop keeps a fixed amount and the price falls below it, the consignor gets nothing.
qint64 consignorShare(const PayoutRule &rule, qint64 netTotal, qint64 quantity);
// The rule in words, such as "The consignor gets 70%" or "The shop keeps US$ 3.00 each".
QString payoutRuleText(const PayoutRule &rule, const Currency &home);
// Throws Error, naming field, unless a set rule is a percentage of at most 100% or a fixed amount of 0 or more.
void checkPayoutRule(const PayoutRule &rule, const QString &field);

} // namespace sm

#endif

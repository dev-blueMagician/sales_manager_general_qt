#ifndef SM_QUANTITY_H
#define SM_QUANTITY_H

#include <QString>
#include <QtGlobal>

// Quantities (FR-G2, NFR-3) are whole thousandths of a product's unit: 1.25 kg is 1250 and 3 pieces are 3000.
// A unit's decimal places (0 to 3) limit what can be typed: a piece takes whole numbers only.

namespace sm {

const qint64 kQuantityOne = 1000;

// Reads a quantity such as "1.25" or "1,200" with at most `decimals` decimals. Fails if it isn't a number, has
// too many decimals, is negative when that isn't allowed, or is too big.
bool parseQuantity(const QString &text, int decimals, qint64 *thousandths, bool allowNegative = false);

// "1.25", "3" or "1,200.5": the quantity with thousands separators and without trailing zeros.
QString formatQuantity(qint64 thousandths);

// True if the quantity has no more decimals than the unit allows.
bool fitsDecimals(qint64 thousandths, int decimals);

} // namespace sm

#endif

#ifndef SM_BARCODES_H
#define SM_BARCODES_H

#include <QChar>
#include <QString>

namespace sm {

// Barcodes (FR-G3). EAN-8, UPC-A (12 digits) and EAN-13 codes carry a check digit, which catches typing mistakes;
// other codes, such as Code 128 text, are taken as they are.
namespace barcode {

// The GS1 check digit for the digits before it (7, 11 or 12 of them).
QChar checkDigit(const QString &digits);
// True if the text is all digits.
bool isNumeric(const QString &text);
// Trims a typed or scanned code. Returns false (and a reason key for the text file) if it can't be a barcode:
// empty, too long, containing spaces or control characters, or a GS1 code with the wrong check digit.
bool clean(const QString &typed, QString *code, const char **problemKey = nullptr);

// An in-store EAN-13 for the counter's number n: "200", nine digits of n, and the check digit. The range starting
// with 2 is kept for use inside one shop.
QString inStoreEan13(qint64 n);

// The bars of a barcode as modules, '1' for a bar and '0' for a space, without the quiet zones (FR-G15, FR-S6).
// EAN-13: the 95 modules of a 13-digit code with the right check digit; empty for anything else.
QString ean13Modules(const QString &code);
// Code 128 of printable ASCII text: code set C for an even number of digits, code set B otherwise, with its check
// symbol. Empty for empty text or other characters.
QString code128Modules(const QString &text);
// What to draw for a code: EAN-13 for a 13-digit GS1 code (or a 12-digit UPC-A, as EAN-13 with a leading 0),
// otherwise Code 128. *isEan says which.
QString modulesFor(const QString &code, bool *isEan = nullptr);

} // namespace barcode
} // namespace sm

#endif

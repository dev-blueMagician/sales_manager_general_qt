#include "barcodes.h"

#include "texts.h"

#include <QList>

namespace sm {
namespace barcode {

QChar checkDigit(const QString &digits)
{
    // From the right, the digits are weighted 3, 1, 3, 1...
    int sum = 0;
    int weight = 3;
    for (int i = digits.size() - 1; i >= 0; --i) {
        sum += digits.at(i).digitValue() * weight;
        weight = weight == 3 ? 1 : 3;
    }
    return QChar('0' + (10 - sum % 10) % 10);
}

bool isNumeric(const QString &text)
{
    if (text.isEmpty())
        return false;
    for (QChar c : text) {
        if (c < QLatin1Char('0') || c > QLatin1Char('9'))
            return false;
    }
    return true;
}

bool clean(const QString &typed, QString *code, const char **problemKey)
{
    const QString t = typed.trimmed();
    const char *problem = nullptr;
    if (t.isEmpty())
        problem = SM_TEXT_KEY("barcodes.empty");
    else if (t.size() > 48)
        problem = SM_TEXT_KEY("barcodes.tooLong");
    else {
        for (QChar c : t) {
            if (c.isSpace() || c.category() == QChar::Other_Control) {
                problem = SM_TEXT_KEY("barcodes.badCharacters");
                break;
            }
        }
    }
    if (!problem && isNumeric(t) && (t.size() == 8 || t.size() == 12 || t.size() == 13)) {
        if (checkDigit(t.left(t.size() - 1)) != t.at(t.size() - 1))
            problem = SM_TEXT_KEY("barcodes.wrongCheckDigit");
    }
    if (problem) {
        if (problemKey)
            *problemKey = problem;
        return false;
    }
    *code = t;
    return true;
}

QString inStoreEan13(qint64 n)
{
    const QString body = QStringLiteral("200") + QString::number(n).rightJustified(9, QLatin1Char('0')).right(9);
    return body + checkDigit(body);
}

namespace {

// EAN-13 digit codes: L (odd parity), G (even parity); R is L with bars and spaces swapped.
const char *const kEanL[10] = {"0001101", "0011001", "0010011", "0111101", "0100011",
                               "0110001", "0101111", "0111011", "0110111", "0001011"};
const char *const kEanG[10] = {"0100111", "0110011", "0011011", "0100001", "0011101",
                               "0111001", "0000101", "0010001", "0001001", "0010111"};
// The first digit is carried by which of the left six digits use G.
const char *const kEanParity[10] = {"LLLLLL", "LLGLGG", "LLGGLG", "LLGGGL", "LGLLGG",
                                    "LGGLLG", "LGGGLL", "LGLGLG", "LGLGGL", "LGGLGL"};

// Code 128 symbols 0 to 106 as the widths of bar, space, bar, space, bar, space (and a last bar for the stop).
const char *const kCode128[107] = {
    "212222", "222122", "222221", "121223", "121322", "131222", "122213", "122312", "132212", "221213", "221312",
    "231212", "112232", "122132", "122231", "113222", "123122", "123221", "223211", "221132", "221231", "213212",
    "223112", "312131", "311222", "321122", "321221", "312212", "322112", "322211", "212123", "212321", "232121",
    "111323", "131123", "131321", "112313", "132113", "132311", "211313", "231113", "231311", "112133", "112331",
    "132131", "113123", "113321", "133121", "313121", "211331", "231131", "213113", "213311", "213131", "311123",
    "311321", "331121", "312113", "312311", "332111", "314111", "221411", "431111", "111224", "111422", "121124",
    "121421", "141122", "141221", "112214", "112412", "122114", "122411", "142112", "142211", "241211", "221114",
    "413111", "241112", "134111", "111242", "121142", "121241", "114212", "124112", "124211", "411212", "421112",
    "421211", "212141", "214121", "412121", "111143", "111341", "131141", "114113", "114311", "411113", "411311",
    "113141", "114131", "311141", "411131", "211412", "211214", "211232", "2331112"};
const int kStartB = 104;
const int kStartC = 105;
const int kStop = 106;

QString code128Symbol(int value)
{
    QString modules;
    const char *widths = kCode128[value];
    for (int i = 0; widths[i]; ++i)
        modules += QString(widths[i] - '0', i % 2 == 0 ? QLatin1Char('1') : QLatin1Char('0'));
    return modules;
}

} // namespace

QString ean13Modules(const QString &code)
{
    if (code.size() != 13 || !isNumeric(code) || checkDigit(code.left(12)) != code.at(12))
        return QString();
    const int first = code.at(0).digitValue();
    QString modules = QStringLiteral("101");
    for (int i = 1; i <= 6; ++i) {
        const int d = code.at(i).digitValue();
        modules += QLatin1String(kEanParity[first][i - 1] == 'L' ? kEanL[d] : kEanG[d]);
    }
    modules += QStringLiteral("01010");
    for (int i = 7; i <= 12; ++i) {
        const QString l = QLatin1String(kEanL[code.at(i).digitValue()]);
        for (const QChar c : l)
            modules += c == QLatin1Char('0') ? QLatin1Char('1') : QLatin1Char('0');
    }
    modules += QStringLiteral("101");
    return modules;
}

QString code128Modules(const QString &text)
{
    if (text.isEmpty())
        return QString();
    QList<int> values;
    if (isNumeric(text) && text.size() % 2 == 0) {
        values << kStartC;
        for (int i = 0; i < text.size(); i += 2)
            values << text.mid(i, 2).toInt();
    } else {
        values << kStartB;
        for (const QChar c : text) {
            if (c.unicode() < 32 || c.unicode() > 126)
                return QString();
            values << c.unicode() - 32;
        }
    }
    int sum = values.first();
    for (int i = 1; i < values.size(); ++i)
        sum += i * values.at(i);
    values << sum % 103 << kStop;
    QString modules;
    for (int v : values)
        modules += code128Symbol(v);
    return modules;
}

QString modulesFor(const QString &code, bool *isEan)
{
    QString ean;
    if (isNumeric(code) && code.size() == 13)
        ean = ean13Modules(code);
    else if (isNumeric(code) && code.size() == 12)
        ean = ean13Modules(QLatin1Char('0') + code);
    if (isEan)
        *isEan = !ean.isEmpty();
    return ean.isEmpty() ? code128Modules(code) : ean;
}

} // namespace barcode
} // namespace sm

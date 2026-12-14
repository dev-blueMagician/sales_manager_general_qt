#include "machinecode.h"

#include "crypto.h"
#include "error.h"
#include "texts.h"

#include <QSettings>

#include <windows.h>

namespace sm {

namespace {

// Part of the hash, so the same PC has a different code in this product than in any other (FR-L1).
const char kDomain[] = "Sales Manager (general, Qt) machine code v1";

QString readMachineGuid()
{
    QSettings key(QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Cryptography"),
                  QSettings::Registry64Format);
    return key.value(QStringLiteral("MachineGuid")).toString().trimmed();
}

bool readSystemVolumeSerial(quint32 *serial)
{
    wchar_t windowsDir[MAX_PATH] = {0};
    const UINT length = GetWindowsDirectoryW(windowsDir, MAX_PATH);
    if (length < 3 || length >= MAX_PATH)
        return false;
    wchar_t root[4] = {windowsDir[0], L':', L'\\', 0};
    DWORD value = 0;
    if (!GetVolumeInformationW(root, nullptr, 0, &value, nullptr, nullptr, nullptr, 0))
        return false;
    *serial = quint32(value);
    return true;
}

} // namespace

namespace machinecode {

QString current()
{
    const QString guid = readMachineGuid();
    quint32 serial = 0;
    if (guid.isEmpty() || !readSystemVolumeSerial(&serial))
        throw Error(T("licence.noMachineCode"));
    return fromIdentity(guid, serial);
}

QString fromIdentity(const QString &machineGuid, quint32 volumeSerial)
{
    const QByteArray input = QByteArray(kDomain) + '\n' + machineGuid.trimmed().toLower().toUtf8() + '\n'
                             + QByteArray::number(volumeSerial, 16);
    const QByteArray hash = crypto::blake2b(input, 32);
    // 19 characters take 95 bits; 12 bytes give 96, and base32Encode() writes 20 characters for them, of which
    // the first 19 are used.
    const QString body = crypto::base32Encode(hash.left(12)).left(kLength - 1);
    return body + luhn32Check(body);
}

QString parse(const QString &text)
{
    const QString clean = crypto::cleanCode(text);
    if (clean.size() != kLength || !luhn32Valid(clean))
        return QString();
    return clean;
}

QString format(const QString &code)
{
    return groupCode(code, 5);
}

} // namespace machinecode

QChar luhn32Check(const QString &body)
{
    // Luhn mod N, from the right: every second value is doubled and its base 32 digits added.
    int factor = 2;
    int sum = 0;
    for (int i = body.size() - 1; i >= 0; --i) {
        const int value = crypto::base32Value(body.at(i));
        Q_ASSERT(value >= 0);
        int addend = factor * value;
        factor = factor == 2 ? 1 : 2;
        addend = addend / 32 + addend % 32;
        sum += addend;
    }
    const int check = (32 - sum % 32) % 32;
    return crypto::base32Digit(check);
}

bool luhn32Valid(const QString &codeWithCheck)
{
    if (codeWithCheck.size() < 2)
        return false;
    for (QChar c : codeWithCheck) {
        if (crypto::base32Value(c) < 0)
            return false;
    }
    return luhn32Check(codeWithCheck.left(codeWithCheck.size() - 1)) == codeWithCheck.at(codeWithCheck.size() - 1);
}

QString groupCode(const QString &code, int groupSize)
{
    QString out;
    for (int i = 0; i < code.size(); i += groupSize) {
        if (!out.isEmpty())
            out.append(QLatin1Char('-'));
        out.append(code.mid(i, groupSize));
    }
    return out;
}

} // namespace sm

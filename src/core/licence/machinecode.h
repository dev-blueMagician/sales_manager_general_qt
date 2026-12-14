#ifndef SM_MACHINECODE_H
#define SM_MACHINECODE_H

#include <QChar>
#include <QString>

namespace sm {

// The machine code (FR-L1): 20 base 32 characters that identify this PC, shown in groups as "7KD2M-Q9X4T-...".
// The first 19 are a BLAKE2b hash of the Windows machine ID and the system drive's serial number, with this
// product's name in the hash, and the last is a check character.
namespace machinecode {

const int kLength = 20;

// This PC's code. Throws Error if Windows doesn't report the machine ID or the drive's serial number.
QString current();

// The code for a given machine ID and drive serial number; current() uses this.
QString fromIdentity(const QString &machineGuid, quint32 volumeSerial);

// Reads a code as typed or pasted (any capitals, with or without dashes and spaces, O for 0, I or L for 1) and
// checks its check character. Returns the 20 characters, or an empty string.
QString parse(const QString &text);

// "7KD2M-Q9X4T-0B3XE-HN1VR"
QString format(const QString &code);

} // namespace machinecode

// Luhn mod 32 check characters (used by the machine code and the reset request). They catch every single
// mistyped character and most swaps of neighbouring characters.
QChar luhn32Check(const QString &body);
bool luhn32Valid(const QString &codeWithCheck);

// "ABCDE-FGHIJ-..."
QString groupCode(const QString &code, int groupSize = 5);

} // namespace sm

#endif

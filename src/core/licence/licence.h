#ifndef SM_LICENCE_H
#define SM_LICENCE_H

#include <QByteArray>
#include <QString>

// Licence keys (FR-L3) and password reset codes (FR-A5). Both are Ed25519 signatures made with the vendor's private
// key and written as 103 base 32 characters. They sign different messages, each naming this product, so a licence
// key never works as a reset code, nor a key for another product here.

namespace sm {
namespace licence {

// A licence key or reset code as text.
const int kSignatureLength = 103;
// A reset request: the machine code's first 19 characters, 10 random ones and a check character.
const int kResetRequestLength = 30;
const int kResetNonceLength = 10;

// The vendor's public key built into this program (FR-L6), or an empty array if the build only has the all-zero
// placeholder, in which case no key is accepted.
QByteArray builtInPublicKey();
// True if the built-in key is the mock development key (FR-L7).
bool builtInKeyIsMock();
// The public key from its 64-character hex form, or an empty array if it isn't one (or is all zeros).
QByteArray publicKeyFromHex(const QString &hex);

// A pasted key or code in its clean form (103 characters, no spaces or dashes), or an empty string if it can't be
// one.
QString cleanSignature(const QString &text);
// Splits a key into groups of 5 for showing.
QString formatSignature(const QString &signature);

// --- Licence keys ---

// For the key generator: signs a machine code (as returned by machinecode::parse()).
QString issueLicenceKey(const QString &machineCode, const QByteArray &secretKey);
// True if the key is the vendor's signature of this machine code. Always false for an empty public key.
bool verifyLicenceKey(const QString &key, const QString &machineCode, const QByteArray &publicKey);

// Reads licence.key: an empty string if there is none.
QString readKeyFile(const QString &path);
// Writes licence.key safely. Throws Error.
void writeKeyFile(const QString &path, const QString &key);

// --- Password reset ---

// A new random part for a reset request.
QString newResetNonce();
// The reset request shown on the sign-in screen.
QString makeResetRequest(const QString &machineCode, const QString &nonce);
// For the key generator: checks a request as typed or pasted, and returns it clean, with its machine code's first
// 19 characters.
bool parseResetRequest(const QString &text, QString *request, QString *machineCodeBody);
// For the key generator: signs a clean reset request.
QString issueResetCode(const QString &request, const QByteArray &secretKey);
// True if the code is the vendor's signature of this request.
bool verifyResetCode(const QString &code, const QString &request, const QByteArray &publicKey);

} // namespace licence
} // namespace sm

#endif

#ifndef SM_CRYPTO_H
#define SM_CRYPTO_H

#include <QByteArray>
#include <QString>

// The program's cryptography: thin wrappers over Monocypher (3rdparty/monocypher) and Windows' random number
// generator (NFR-5).

namespace sm {
namespace crypto {

// Cryptographically secure random bytes from BCryptGenRandom. Throws Error if Windows can't supply them.
QByteArray randomBytes(int count);

// Base 32 in Crockford's alphabet: the digits and the capital letters without I, L, O and U (FR-L1). Bits are
// taken most significant first; there is no padding.
QString base32Encode(const QByteArray &bytes);
// Decodes text made by base32Encode() back into exactly byteCount bytes. The text must already be clean (see
// cleanCode()). Fails if the length is wrong or the unused bits at the end aren't zero.
bool base32Decode(const QString &text, int byteCount, QByteArray *out);
// The value of a clean base 32 character, or -1.
int base32Value(QChar c);
QChar base32Digit(int value);
// Cleans a code or key someone typed or pasted: drops spaces, line breaks and dashes, puts letters in capitals,
// and reads O as 0 and I and L as 1, which are easy to confuse. Returns an empty string if anything else is left
// that isn't in the alphabet.
QString cleanCode(const QString &text);

QByteArray blake2b(const QByteArray &data, int hashSize);

// Ed25519 (RFC 8032, with SHA-512).
struct SigningKey
{
    QByteArray secretKey; // 64 bytes: the seed followed by the public key
    QByteArray publicKey; // 32 bytes
};
SigningKey signingKeyFromSeed(const QByteArray &seed);
QByteArray sign(const QByteArray &secretKey, const QByteArray &message);
bool verify(const QByteArray &signature, const QByteArray &publicKey, const QByteArray &message);

// Argon2id with one lane. kib is the memory in KiB (at least 8).
QByteArray argon2id(const QByteArray &password, const QByteArray &salt, quint32 kib, quint32 passes, int hashSize);

// Passwords and PINs (NFR-5), stored as a PHC string: "$argon2id$v=19$m=65536,t=3,p=1$<salt>$<hash>". The
// cost is kept in the string, so a hash made with another cost still checks.
QString hashSecret(const QString &secret, quint32 kib, quint32 passes);
bool verifySecret(const QString &secret, const QString &stored);

// XChaCha20-Poly1305. lock() returns the 16-byte MAC followed by the cipher text; unlock() fails if anything was
// changed.
QByteArray lock(const QByteArray &key, const QByteArray &nonce, const QByteArray &associated,
                const QByteArray &plain);
bool unlock(const QByteArray &key, const QByteArray &nonce, const QByteArray &associated,
            const QByteArray &macAndCipher, QByteArray *plain);

// Overwrites a secret in memory.
void wipe(QByteArray *secret);

} // namespace crypto
} // namespace sm

#endif

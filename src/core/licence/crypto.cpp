#include "crypto.h"

#include "error.h"
#include "texts.h"

#include <QStringList>
#include <QVector>

#include <windows.h>
#include <bcrypt.h>

extern "C" {
#include "monocypher.h"
#include "monocypher-ed25519.h"
}

namespace sm {
namespace crypto {

namespace {

const char kAlphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

const uint8_t *bytes(const QByteArray &a)
{
    return reinterpret_cast<const uint8_t *>(a.constData());
}

uint8_t *bytes(QByteArray &a)
{
    return reinterpret_cast<uint8_t *>(a.data());
}

QByteArray base64(const QByteArray &data)
{
    QByteArray text = data.toBase64(QByteArray::Base64Encoding | QByteArray::OmitTrailingEquals);
    return text;
}

} // namespace

QByteArray randomBytes(int count)
{
    QByteArray out(count, '\0');
    if (count == 0)
        return out;
    const NTSTATUS status = BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(out.data()), ULONG(count),
                                            BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if (status != 0)
        throw Error(T("crypto.noRandom"));
    return out;
}

QString base32Encode(const QByteArray &data)
{
    QString out;
    quint32 buffer = 0;
    int bits = 0;
    for (int i = 0; i < data.size(); ++i) {
        buffer = (buffer << 8) | quint8(data.at(i));
        bits += 8;
        while (bits >= 5) {
            out.append(QLatin1Char(kAlphabet[(buffer >> (bits - 5)) & 31]));
            bits -= 5;
        }
    }
    if (bits > 0)
        out.append(QLatin1Char(kAlphabet[(buffer << (5 - bits)) & 31]));
    return out;
}

bool base32Decode(const QString &text, int byteCount, QByteArray *out)
{
    const int expected = (byteCount * 8 + 4) / 5;
    if (text.size() != expected)
        return false;
    QByteArray result;
    result.reserve(byteCount);
    quint32 buffer = 0;
    int bits = 0;
    for (QChar c : text) {
        const int v = base32Value(c);
        if (v < 0)
            return false;
        buffer = (buffer << 5) | quint32(v);
        bits += 5;
        if (bits >= 8) {
            result.append(char((buffer >> (bits - 8)) & 0xFF));
            bits -= 8;
        }
    }
    if (bits > 0 && (buffer & ((1u << bits) - 1)) != 0)
        return false;
    if (result.size() != byteCount)
        return false;
    *out = result;
    return true;
}

int base32Value(QChar c)
{
    const char ch = c.toLatin1();
    for (int i = 0; i < 32; ++i) {
        if (kAlphabet[i] == ch)
            return i;
    }
    return -1;
}

QChar base32Digit(int value)
{
    Q_ASSERT(value >= 0 && value < 32);
    return QLatin1Char(kAlphabet[value]);
}

QString cleanCode(const QString &text)
{
    QString out;
    for (QChar c : text) {
        if (c.isSpace() || c == QLatin1Char('-'))
            continue;
        QChar u = c.toUpper();
        if (u == QLatin1Char('O'))
            u = QLatin1Char('0');
        else if (u == QLatin1Char('I') || u == QLatin1Char('L'))
            u = QLatin1Char('1');
        if (base32Value(u) < 0)
            return QString();
        out.append(u);
    }
    return out;
}

QByteArray blake2b(const QByteArray &data, int hashSize)
{
    Q_ASSERT(hashSize >= 1 && hashSize <= 64);
    QByteArray hash(hashSize, '\0');
    crypto_blake2b(bytes(hash), size_t(hashSize), bytes(data), size_t(data.size()));
    return hash;
}

SigningKey signingKeyFromSeed(const QByteArray &seed)
{
    Q_ASSERT(seed.size() == 32);
    QByteArray seedCopy = seed; // Monocypher wipes the seed it is given
    seedCopy.detach();
    SigningKey key;
    key.secretKey = QByteArray(64, '\0');
    key.publicKey = QByteArray(32, '\0');
    crypto_ed25519_key_pair(bytes(key.secretKey), bytes(key.publicKey), bytes(seedCopy));
    wipe(&seedCopy);
    return key;
}

QByteArray sign(const QByteArray &secretKey, const QByteArray &message)
{
    Q_ASSERT(secretKey.size() == 64);
    QByteArray signature(64, '\0');
    crypto_ed25519_sign(bytes(signature), bytes(secretKey), bytes(message), size_t(message.size()));
    return signature;
}

bool verify(const QByteArray &signature, const QByteArray &publicKey, const QByteArray &message)
{
    if (signature.size() != 64 || publicKey.size() != 32)
        return false;
    return crypto_ed25519_check(bytes(signature), bytes(publicKey), bytes(message), size_t(message.size())) == 0;
}

QByteArray argon2id(const QByteArray &password, const QByteArray &salt, quint32 kib, quint32 passes, int hashSize)
{
    if (kib < 8)
        kib = 8;
    if (passes < 1)
        passes = 1;
    QVector<quint64> work;
    try {
        work.resize(int(kib) * 128); // 1 KiB blocks of 128 64-bit words
    } catch (const std::bad_alloc &) {
        throw Error(T("crypto.noMemory"));
    }
    QByteArray hash(hashSize, '\0');
    crypto_argon2_config config;
    config.algorithm = CRYPTO_ARGON2_ID;
    config.nb_blocks = kib;
    config.nb_passes = passes;
    config.nb_lanes = 1;
    crypto_argon2_inputs inputs;
    inputs.pass = bytes(password);
    inputs.pass_size = quint32(password.size());
    inputs.salt = bytes(salt);
    inputs.salt_size = quint32(salt.size());
    crypto_argon2(bytes(hash), quint32(hashSize), work.data(), config, inputs, crypto_argon2_no_extras);
    crypto_wipe(work.data(), size_t(work.size()) * sizeof(quint64));
    return hash;
}

QString hashSecret(const QString &secret, quint32 kib, quint32 passes)
{
    QByteArray pass = secret.toUtf8();
    const QByteArray salt = randomBytes(16);
    const QByteArray hash = argon2id(pass, salt, kib, passes, 32);
    wipe(&pass);
    return QStringLiteral("$argon2id$v=19$m=%1,t=%2,p=1$%3$%4")
        .arg(kib)
        .arg(passes)
        .arg(QString::fromLatin1(base64(salt)), QString::fromLatin1(base64(hash)));
}

bool verifySecret(const QString &secret, const QString &stored)
{
    // $argon2id$v=19$m=...,t=...,p=1$salt$hash
    const QStringList parts = stored.split(QLatin1Char('$'));
    if (parts.size() != 6 || parts.at(1) != QLatin1String("argon2id") || parts.at(2) != QLatin1String("v=19"))
        return false;
    quint32 kib = 0;
    quint32 passes = 0;
    for (const QString &p : parts.at(3).split(QLatin1Char(','))) {
        if (p.startsWith(QLatin1String("m=")))
            kib = p.mid(2).toUInt();
        else if (p.startsWith(QLatin1String("t=")))
            passes = p.mid(2).toUInt();
    }
    if (kib < 8 || passes < 1 || kib > 4u * 1024 * 1024)
        return false;
    const QByteArray salt = QByteArray::fromBase64(parts.at(4).toLatin1(), QByteArray::Base64Encoding);
    const QByteArray expected = QByteArray::fromBase64(parts.at(5).toLatin1(), QByteArray::Base64Encoding);
    if (salt.size() < 8 || expected.size() != 32)
        return false;
    QByteArray pass = secret.toUtf8();
    const QByteArray actual = argon2id(pass, salt, kib, passes, 32);
    wipe(&pass);
    return crypto_verify32(bytes(actual), bytes(expected)) == 0;
}

QByteArray lock(const QByteArray &key, const QByteArray &nonce, const QByteArray &associated, const QByteArray &plain)
{
    Q_ASSERT(key.size() == 32 && nonce.size() == 24);
    QByteArray out(16 + plain.size(), '\0');
    uint8_t *mac = bytes(out);
    crypto_aead_lock(mac + 16, mac, bytes(key), bytes(nonce), bytes(associated), size_t(associated.size()),
                     bytes(plain), size_t(plain.size()));
    return out;
}

bool unlock(const QByteArray &key, const QByteArray &nonce, const QByteArray &associated,
            const QByteArray &macAndCipher, QByteArray *plain)
{
    if (key.size() != 32 || nonce.size() != 24 || macAndCipher.size() < 16)
        return false;
    QByteArray out(macAndCipher.size() - 16, '\0');
    const uint8_t *mac = bytes(macAndCipher);
    if (crypto_aead_unlock(bytes(out), mac, bytes(key), bytes(nonce), bytes(associated), size_t(associated.size()),
                           mac + 16, size_t(out.size()))
        != 0)
        return false;
    *plain = out;
    return true;
}

void wipe(QByteArray *secret)
{
    if (secret->isEmpty())
        return;
    crypto_wipe(secret->data(), size_t(secret->size()));
    secret->clear();
}

} // namespace crypto
} // namespace sm

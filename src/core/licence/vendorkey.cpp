#include "vendorkey.h"

#include "crypto.h"
#include "error.h"
#include "texts.h"

#include <QFile>
#include <QFileInfo>
#include <QtEndian>

namespace sm {
namespace licence {

namespace {

const char kMagic[] = "SMGVKEY1";
const int kMagicSize = 8;
const quint32 kFormatVersion = 1;
const int kHeaderSize = kMagicSize + 4 + 4 + 4 + 16 + 24 + 32; // up to and including the public key
const int kFileSize = kHeaderSize + 16 + 32;

QByteArray u32(quint32 v)
{
    QByteArray b(4, '\0');
    qToLittleEndian(v, reinterpret_cast<uchar *>(b.data()));
    return b;
}

quint32 readU32(const QByteArray &data, int offset)
{
    return qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(data.constData() + offset));
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw Error(T("vendorKey.cantRead").arg(QFileInfo(path).fileName()));
    const QByteArray data = file.read(kFileSize + 1);
    if (data.size() != kFileSize || !data.startsWith(kMagic) || readU32(data, kMagicSize) != kFormatVersion)
        throw Error(T("vendorKey.notAKeyFile").arg(QFileInfo(path).fileName()));
    return data;
}

} // namespace

VendorKey::VendorKey(const QByteArray &secretKey, const QByteArray &publicKey)
    : m_secretKey(secretKey)
    , m_publicKey(publicKey)
{
    m_secretKey.detach();
}

VendorKey::~VendorKey()
{
    crypto::wipe(&m_secretKey);
}

namespace vendorkey {

QByteArray create(const QString &path, const QString &passphrase, quint32 kib, quint32 passes)
{
    if (passphrase.size() < kMinPassphraseLength)
        throw Error(T("vendorKey.passphraseShort").arg(kMinPassphraseLength));
    if (QFileInfo::exists(path))
        throw Error(T("vendorKey.exists").arg(QFileInfo(path).fileName()));

    QByteArray seed = crypto::randomBytes(32);
    crypto::SigningKey key = crypto::signingKeyFromSeed(seed);
    const QByteArray salt = crypto::randomBytes(16);
    const QByteArray nonce = crypto::randomBytes(24);
    QByteArray pass = passphrase.toUtf8();
    QByteArray wrapKey = crypto::argon2id(pass, salt, kib, passes, 32);
    crypto::wipe(&pass);

    const QByteArray header = QByteArray(kMagic, kMagicSize) + u32(kFormatVersion) + u32(kib) + u32(passes) + salt
                              + nonce + key.publicKey;
    const QByteArray sealed = crypto::lock(wrapKey, nonce, header, seed);
    crypto::wipe(&wrapKey);
    crypto::wipe(&seed);
    crypto::wipe(&key.secretKey);

    QFile file(path);
    if (!file.open(QIODevice::NewOnly | QIODevice::WriteOnly))
        throw Error(T("vendorKey.cantWrite").arg(QFileInfo(path).fileName()));
    const QByteArray data = header + sealed;
    Q_ASSERT(data.size() == kFileSize);
    if (file.write(data) != data.size() || !file.flush()) {
        file.close();
        file.remove();
        throw Error(T("vendorKey.cantWrite").arg(QFileInfo(path).fileName()));
    }
    file.close();
    return key.publicKey;
}

VendorKey *open(const QString &path, const QString &passphrase)
{
    const QByteArray data = readFile(path);
    const quint32 kib = readU32(data, kMagicSize + 4);
    const quint32 passes = readU32(data, kMagicSize + 8);
    if (kib < 8 || kib > 4u * 1024 * 1024 || passes < 1 || passes > 100)
        throw Error(T("vendorKey.notAKeyFile").arg(QFileInfo(path).fileName()));
    int offset = kMagicSize + 12;
    const QByteArray salt = data.mid(offset, 16);
    offset += 16;
    const QByteArray nonce = data.mid(offset, 24);
    offset += 24;
    const QByteArray publicKey = data.mid(offset, 32);
    const QByteArray header = data.left(kHeaderSize);
    const QByteArray sealed = data.mid(kHeaderSize);

    QByteArray pass = passphrase.toUtf8();
    QByteArray wrapKey = crypto::argon2id(pass, salt, kib, passes, 32);
    crypto::wipe(&pass);
    QByteArray seed;
    const bool ok = crypto::unlock(wrapKey, nonce, header, sealed, &seed);
    crypto::wipe(&wrapKey);
    if (!ok)
        throw Error(T("vendorKey.wrongPassphrase"));
    crypto::SigningKey key = crypto::signingKeyFromSeed(seed);
    crypto::wipe(&seed);
    if (key.publicKey != publicKey) {
        crypto::wipe(&key.secretKey);
        throw Error(T("vendorKey.notAKeyFile").arg(QFileInfo(path).fileName()));
    }
    VendorKey *result = new VendorKey(key.secretKey, key.publicKey);
    crypto::wipe(&key.secretKey);
    return result;
}

QByteArray readPublicKey(const QString &path)
{
    const QByteArray data = readFile(path);
    return data.mid(kMagicSize + 12 + 16 + 24, 32);
}

QString publicKeyHex(const QByteArray &publicKey)
{
    return QString::fromLatin1(publicKey.toHex());
}

QString publicKeyLine(const QByteArray &publicKey)
{
    return QStringLiteral("#define SM_VENDOR_PUBLIC_KEY \"%1\"").arg(publicKeyHex(publicKey));
}

} // namespace vendorkey
} // namespace licence
} // namespace sm

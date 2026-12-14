#ifndef SM_VENDORKEY_H
#define SM_VENDORKEY_H

#include <QByteArray>
#include <QString>

// The key generator's private key file (FR-L5), `vendor_private.smkey`. The Ed25519 seed is encrypted with
// XChaCha20-Poly1305 under a key that Argon2id derives from the vendor's passphrase. The file is 140 bytes:
//
//   "SMGVKEY1" (8) | format version, 1 (u32 LE) | Argon2 memory in KiB (u32 LE) | Argon2 passes (u32 LE)
//   | salt (16) | nonce (24) | public key (32) | MAC (16) | encrypted seed (32)
//
// Everything before the MAC is authenticated, so changing any byte makes the file fail to open.

namespace sm {
namespace licence {

const int kMinPassphraseLength = 12;

// The vendor's key pair while the key generator holds it. The secret is wiped when this is destroyed.
class VendorKey
{
public:
    VendorKey(const QByteArray &secretKey, const QByteArray &publicKey);
    ~VendorKey();

    const QByteArray &secretKey() const { return m_secretKey; }
    const QByteArray &publicKey() const { return m_publicKey; }

private:
    QByteArray m_secretKey;
    QByteArray m_publicKey;

    VendorKey(const VendorKey &) = delete;
    VendorKey &operator=(const VendorKey &) = delete;
};

namespace vendorkey {

// The default Argon2id cost: 256 MiB and 3 passes, a second or two on an ordinary PC.
const quint32 kDefaultKib = 262144;
const quint32 kDefaultPasses = 3;

// Makes a new key pair and saves it to path, never overwriting a file. Returns the public key. Throws Error.
QByteArray create(const QString &path, const QString &passphrase, quint32 kib = kDefaultKib,
                  quint32 passes = kDefaultPasses);

// Decrypts the file. Throws Error if the passphrase is wrong or the file is damaged. The caller owns the result.
VendorKey *open(const QString &path, const QString &passphrase);

// The public key without the passphrase (it is stored in the clear). Throws Error.
QByteArray readPublicKey(const QString &path);

// The public key as the 64 hex characters vendorpublickey.h takes.
QString publicKeyHex(const QByteArray &publicKey);
// The whole line to paste into vendorpublickey.h.
QString publicKeyLine(const QByteArray &publicKey);

} // namespace vendorkey
} // namespace licence
} // namespace sm

#endif

#include "licence.h"

#include "crypto.h"
#include "error.h"
#include "machinecode.h"
#include "texts.h"
#include "vendorpublickey.h"

#include <QFile>
#include <QSaveFile>

namespace sm {
namespace licence {

namespace {

const char kLicenceDomain[] = "Sales Manager (general, Qt) licence v1:";
const char kResetDomain[] = "Sales Manager (general, Qt) password reset v1:";

QByteArray licenceMessage(const QString &machineCode)
{
    return QByteArray(kLicenceDomain) + machineCode.toLatin1();
}

QByteArray resetMessage(const QString &request)
{
    return QByteArray(kResetDomain) + request.toLatin1();
}

QString signatureText(const QByteArray &signature)
{
    return crypto::base32Encode(signature);
}

bool signatureBytes(const QString &text, QByteArray *signature)
{
    const QString clean = cleanSignature(text);
    if (clean.isEmpty())
        return false;
    return crypto::base32Decode(clean, 64, signature);
}

} // namespace

QByteArray publicKeyFromHex(const QString &hex)
{
    if (hex.size() != 64)
        return QByteArray();
    const QByteArray key = QByteArray::fromHex(hex.toLatin1());
    if (key.size() != 32 || key == QByteArray(32, '\0'))
        return QByteArray();
    return key;
}

QByteArray builtInPublicKey()
{
    return publicKeyFromHex(QStringLiteral(SM_VENDOR_PUBLIC_KEY));
}

bool builtInKeyIsMock()
{
    return QStringLiteral(SM_VENDOR_PUBLIC_KEY) == QLatin1String(SM_MOCK_VENDOR_PUBLIC_KEY);
}

QString cleanSignature(const QString &text)
{
    const QString clean = crypto::cleanCode(text);
    return clean.size() == kSignatureLength ? clean : QString();
}

QString formatSignature(const QString &signature)
{
    return groupCode(signature, 5);
}

QString issueLicenceKey(const QString &machineCode, const QByteArray &secretKey)
{
    return signatureText(crypto::sign(secretKey, licenceMessage(machineCode)));
}

bool verifyLicenceKey(const QString &key, const QString &machineCode, const QByteArray &publicKey)
{
    if (publicKey.size() != 32 || machineCode.isEmpty())
        return false;
    QByteArray signature;
    if (!signatureBytes(key, &signature))
        return false;
    return crypto::verify(signature, publicKey, licenceMessage(machineCode));
}

QString readKeyFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromLatin1(file.read(4096)).trimmed();
}

void writeKeyFile(const QString &path, const QString &key)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(key.toLatin1() + "\r\n") < 0 || !file.commit())
        throw Error(T("licence.cantSave").arg(path));
}

QString newResetNonce()
{
    // 10 characters of 5 bits each.
    const QByteArray random = crypto::randomBytes(7);
    return crypto::base32Encode(random).left(kResetNonceLength);
}

QString makeResetRequest(const QString &machineCode, const QString &nonce)
{
    const QString body = machineCode.left(machinecode::kLength - 1) + nonce;
    return body + luhn32Check(body);
}

bool parseResetRequest(const QString &text, QString *request, QString *machineCodeBody)
{
    const QString clean = crypto::cleanCode(text);
    if (clean.size() != kResetRequestLength || !luhn32Valid(clean))
        return false;
    *request = clean;
    *machineCodeBody = clean.left(machinecode::kLength - 1);
    return true;
}

QString issueResetCode(const QString &request, const QByteArray &secretKey)
{
    return signatureText(crypto::sign(secretKey, resetMessage(request)));
}

bool verifyResetCode(const QString &code, const QString &request, const QByteArray &publicKey)
{
    if (publicKey.size() != 32 || request.isEmpty())
        return false;
    QByteArray signature;
    if (!signatureBytes(code, &signature))
        return false;
    return crypto::verify(signature, publicKey, resetMessage(request));
}

} // namespace licence
} // namespace sm

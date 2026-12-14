#include "licenceservice.h"

#include "audit.h"
#include "error.h"
#include "licence/licence.h"
#include "licence/machinecode.h"
#include "texts.h"

namespace sm {

LicenceService::LicenceService(const QString &keyPath, AuditLog &audit)
    : m_keyPath(keyPath)
    , m_audit(audit)
    , m_publicKey(licence::builtInPublicKey())
{
}

QString LicenceService::machineCode() const
{
    if (m_machineCode.isEmpty())
        m_machineCode = machinecode::current();
    return m_machineCode;
}

bool LicenceService::isValid() const
{
    const QString key = licence::readKeyFile(m_keyPath);
    if (key.isEmpty())
        return false;
    try {
        return licence::verifyLicenceKey(key, machineCode(), m_publicKey);
    } catch (const Error &) {
        return false;
    }
}

void LicenceService::activate(const QString &key)
{
    const QString clean = licence::cleanSignature(key);
    if (clean.isEmpty())
        throw Error(T("licence.keyMalformed"), QStringLiteral("key"));
    if (m_publicKey.isEmpty())
        throw Error(T("licence.noVendorKey"));
    if (!licence::verifyLicenceKey(clean, machineCode(), m_publicKey))
        throw Error(T("licence.keyWrong"), QStringLiteral("key"));
    licence::writeKeyFile(m_keyPath, clean);
    m_audit.record(QStringLiteral("licenceActivated"), machinecode::format(machineCode()));
}

QString LicenceService::readKeyFrom(const QString &path)
{
    const QString text = licence::readKeyFile(path);
    if (text.isEmpty())
        throw Error(T("licence.cantReadFile").arg(path));
    return text;
}

} // namespace sm

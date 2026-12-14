#ifndef SM_LICENCESERVICE_H
#define SM_LICENCESERVICE_H

#include <QByteArray>
#include <QString>

namespace sm {

class AuditLog;

// This PC's licence (section 2): the machine code, the saved key and activation.
class LicenceService
{
public:
    LicenceService(const QString &keyPath, AuditLog &audit);

    // This PC's machine code, worked out once. Throws Error if Windows doesn't report what it needs.
    QString machineCode() const;
    // Tests and the demo set the code and key instead of using this PC's.
    void setMachineCode(const QString &code) { m_machineCode = code; }
    QByteArray publicKey() const { return m_publicKey; }
    void setPublicKey(const QByteArray &key) { m_publicKey = key; }

    // True if licence.key holds a valid key for this PC (FR-L4).
    bool isValid() const;
    // Checks a pasted key and saves it (FR-L2). Throws Error if it isn't valid for this PC.
    void activate(const QString &key);
    // Reads a key from a file the user chose, without saving it.
    static QString readKeyFrom(const QString &path);

private:
    QString m_keyPath;
    AuditLog &m_audit;
    mutable QString m_machineCode;
    QByteArray m_publicKey;
};

} // namespace sm

#endif

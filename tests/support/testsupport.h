#ifndef SM_TESTSUPPORT_H
#define SM_TESTSUPPORT_H

#include "clock.h"
#include "db/database.h"
#include "services.h"

#include <QByteArray>
#include <QScopedPointer>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

namespace sm {
namespace test {

// The test vendor key pair, made from a fixed seed. Tests never use the mock or a real vendor key.
QByteArray testSecretKey();
QByteArray testPublicKey();

// A machine code for tests (valid check character).
QString testMachineCode();

// The rules every scenario must leave true (NFR-10): ledgerProblems() of datachecks.h, which a restore checks too.
QStringList invariantProblems(Database &db);

// A data folder in a temporary directory with a migrated database, a fixed clock and every service, using the test
// key pair and cheap password hashing.
class Env
{
public:
    explicit Env(bool fileDatabase = true);
    ~Env();

    QString dataDir() const { return m_dir.path(); }
    Database db;
    FixedClock clock;
    Services &services() { return *m_services; }

    // First run as "Test shop" in US dollars, with the admin "admin" / kAdminPassword, signed in.
    void setUpShop();
    // Adds a clerk "clerk" / kClerkPassword (as the admin).
    qint64 addClerk();
    void signInAs(const QString &username, const QString &password);

    static const char *const kAdminPassword;
    static const char *const kClerkPassword;

private:
    QTemporaryDir m_dir;
    QScopedPointer<Services> m_services;
};

} // namespace test
} // namespace sm

#endif

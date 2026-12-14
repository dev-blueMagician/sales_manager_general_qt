#include "testsupport.h"

#include "currencies.h"
#include "datachecks.h"
#include "datadir.h"
#include "db/migrations.h"
#include "licence/crypto.h"
#include "licence/machinecode.h"

namespace sm {
namespace test {

const char *const Env::kAdminPassword = "admin password 1";
const char *const Env::kClerkPassword = "clerk password 1";

namespace {

crypto::SigningKey testKey()
{
    static const crypto::SigningKey key = crypto::signingKeyFromSeed(QByteArray(32, '\x42'));
    return key;
}

} // namespace

QByteArray testSecretKey()
{
    return testKey().secretKey;
}

QByteArray testPublicKey()
{
    return testKey().publicKey;
}

QString testMachineCode()
{
    return machinecode::fromIdentity(QStringLiteral("00000000-1111-2222-3333-444444444444"), 0x12345678u);
}

QStringList invariantProblems(Database &db)
{
    return ledgerProblems(db);
}

Env::Env(bool fileDatabase)
    : clock(QDateTime(QDate(2026, 12, 7), QTime(10, 0), Qt::UTC))
{
    if (fileDatabase)
        db.open(databasePath(m_dir.path()));
    else
        db.openInMemory();
    migrate(db);
    m_services.reset(new Services(db, clock, m_dir.path()));
    m_services->accounts.setHashCost(16, 1);
    m_services->licence.setMachineCode(testMachineCode());
    m_services->licence.setPublicKey(testPublicKey());
}

Env::~Env()
{
    m_services.reset();
    db.close();
}

void Env::setUpShop()
{
    m_services->firstRun(QStringLiteral("Test shop"), commonCurrency(QStringLiteral("USD")), QStringLiteral("admin"),
                         QString::fromLatin1(kAdminPassword), QString::fromLatin1(kAdminPassword));
    signInAs(QStringLiteral("admin"), QString::fromLatin1(kAdminPassword));
}

qint64 Env::addClerk()
{
    return m_services->accounts.addUser(QStringLiteral("clerk"), Role::Clerk, QString::fromLatin1(kClerkPassword),
                                        QString::fromLatin1(kClerkPassword));
}

void Env::signInAs(const QString &username, const QString &password)
{
    m_services->accounts.signOut();
    m_services->accounts.signIn(username, password);
}

} // namespace test
} // namespace sm

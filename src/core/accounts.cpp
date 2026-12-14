#include "accounts.h"

#include "audit.h"
#include "clock.h"
#include "currencies.h"
#include "db/database.h"
#include "error.h"
#include "licence/crypto.h"
#include "licence/licence.h"
#include "settings.h"
#include "texts.h"

#include <QSqlQuery>

namespace sm {

QString roleCode(Role role)
{
    return role == Role::Admin ? QStringLiteral("admin") : QStringLiteral("clerk");
}

QString roleName(Role role)
{
    return role == Role::Admin ? T("roles.admin") : T("roles.clerk");
}

Role roleFromCode(const QString &code)
{
    return code == QLatin1String("admin") ? Role::Admin : Role::Clerk;
}

AccountService::AccountService(Database &db, AuditLog &audit, SettingsService &settings, CurrencyService &currencies,
                               const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_settings(settings)
    , m_currencies(currencies)
    , m_clock(clock)
{
}

void AccountService::setHashCost(quint32 kib, quint32 passes)
{
    m_hashKib = kib;
    m_hashPasses = passes;
}

bool AccountService::hasUsers() const
{
    return m_db.scalarInt(QStringLiteral("SELECT count(*) FROM users")) > 0;
}

QString AccountService::cleanUsername(const QString &username)
{
    return username.trimmed();
}

void AccountService::checkNewPassword(const QString &username, const QString &password, const QString &again)
{
    if (password.size() < kMinPasswordLength)
        throw Error(T("password.tooShort").arg(kMinPasswordLength), QStringLiteral("password"));
    if (password.compare(username.trimmed(), Qt::CaseInsensitive) == 0)
        throw Error(T("password.sameAsUsername"), QStringLiteral("password"));
    if (password != again)
        throw Error(T("password.mismatch"), QStringLiteral("again"));
}

void AccountService::firstRun(const QString &shopName, const Currency &home, const QString &username,
                              const QString &password, const QString &passwordAgain)
{
    if (hasUsers())
        throw Error(T("firstRun.alreadyDone"));
    const QString shop = shopName.trimmed();
    if (shop.isEmpty())
        throw Error(T("firstRun.shopNameMissing"), QStringLiteral("shopName"));
    const QString name = cleanUsername(username);
    if (name.isEmpty())
        throw Error(T("users.usernameMissing"), QStringLiteral("username"));
    checkNewPassword(name, password, passwordAgain);
    Currency currency = home;
    validateCurrency(&currency);

    const QString hash = crypto::hashSecret(password, m_hashKib, m_hashPasses);
    Transaction tx(m_db);
    m_currencies.setUpHome(currency);
    m_settings.setValue(setting::kShopName, shop);
    m_db.insert(QStringLiteral("INSERT INTO users (username, role, password_hash, created_at) VALUES (?, 'admin', ?, ?)"),
                {name, hash, toStoredTime(m_clock.nowUtc())});
    m_audit.record(QStringLiteral("firstRun"), T("auditDetails.firstRun").arg(shop, name));
    tx.commit();
}

qint64 AccountService::findUserId(const QString &username) const
{
    return m_db.scalarInt(QStringLiteral("SELECT id FROM users WHERE username = ? COLLATE NOCASE"),
                          {cleanUsername(username)});
}

User AccountService::readUser(qint64 id) const
{
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id, username, role, active, pin_hash IS NOT NULL, last_sign_in, "
                                           "look = 'plain' FROM users WHERE id = ?"),
                            {id});
    User u;
    if (q.next()) {
        u.id = q.value(0).toLongLong();
        u.username = q.value(1).toString();
        u.role = roleFromCode(q.value(2).toString());
        u.active = q.value(3).toInt() == 1;
        u.hasPin = q.value(4).toInt() == 1;
        if (!q.value(5).isNull())
            u.lastSignIn = fromStoredTime(q.value(5).toString());
        u.plainLook = q.value(6).toInt() == 1;
    }
    return u;
}

void AccountService::throwIfWaiting(qint64 userId) const
{
    const QVariant until = m_db.scalar(QStringLiteral("SELECT locked_until FROM users WHERE id = ?"), {userId});
    if (!until.isValid() || until.isNull())
        return;
    const qint64 seconds = m_clock.nowUtc().secsTo(fromStoredTime(until.toString()));
    if (seconds > 0)
        throw Error(T("signIn.wait", seconds));
}

int AccountService::secondsToWait(const QString &username) const
{
    const qint64 id = findUserId(username);
    if (id == 0)
        return 0;
    const QVariant until = m_db.scalar(QStringLiteral("SELECT locked_until FROM users WHERE id = ?"), {id});
    if (!until.isValid() || until.isNull())
        return 0;
    return int(qMax<qint64>(0, m_clock.nowUtc().secsTo(fromStoredTime(until.toString()))));
}

void AccountService::recordFailure(qint64 userId)
{
    const int failures = int(m_db.scalarInt(QStringLiteral("SELECT failed_attempts FROM users WHERE id = ?"), {userId})) + 1;
    QVariant until; // NULL: no wait
    if (failures >= kFreeTries) {
        qint64 wait = kFirstWaitSeconds;
        for (int i = kFreeTries; i < failures && wait < kLongestWaitSeconds; ++i)
            wait *= 2;
        wait = qMin<qint64>(wait, kLongestWaitSeconds);
        until = toStoredTime(m_clock.nowUtc().addSecs(wait));
    }
    m_db.exec(QStringLiteral("UPDATE users SET failed_attempts = ?, locked_until = ? WHERE id = ?"),
              {failures, until, userId});
}

User AccountService::signIn(const QString &username, const QString &password)
{
    const QString name = cleanUsername(username);
    const qint64 id = findUserId(name);
    if (id == 0) {
        m_audit.record(QStringLiteral("signInFailed"), T("auditDetails.unknownUser").arg(name));
        throw Error(T("signIn.wrong"));
    }
    throwIfWaiting(id);
    const QString hash = m_db.scalar(QStringLiteral("SELECT password_hash FROM users WHERE id = ?"), {id}).toString();
    if (!crypto::verifySecret(password, hash)) {
        recordFailure(id);
        m_audit.record(QStringLiteral("signInFailed"), readUser(id).username);
        throw Error(T("signIn.wrong"));
    }
    User user = readUser(id);
    if (!user.active)
        throw Error(T("signIn.inactive"));
    const QDateTime now = m_clock.nowUtc();
    m_db.exec(QStringLiteral("UPDATE users SET failed_attempts = 0, locked_until = NULL, last_sign_in = ? WHERE id = ?"),
              {toStoredTime(now), id});
    user.lastSignIn = now;
    m_current = user;
    m_audit.setUser(user.id, user.username);
    m_audit.record(QStringLiteral("signIn"));
    return user;
}

void AccountService::signOut()
{
    if (!isSignedIn())
        return;
    m_audit.record(QStringLiteral("signOut"));
    m_audit.clearUser();
    m_current = User();
}

void AccountService::requireAdmin() const
{
    if (!isAdmin())
        throw Error(T("users.adminOnly"));
}

void AccountService::continueSessionOf(const AccountService &other)
{
    m_current = other.m_current;
    m_hashKib = other.m_hashKib;
    m_hashPasses = other.m_hashPasses;
    if (m_current.id > 0)
        m_audit.setUser(m_current.id, m_current.username);
    else
        m_audit.clearUser();
}

bool AccountService::checkPassword(const QString &password)
{
    if (!isSignedIn())
        return false;
    throwIfWaiting(m_current.id);
    const QString hash =
        m_db.scalar(QStringLiteral("SELECT password_hash FROM users WHERE id = ?"), {m_current.id}).toString();
    if (!crypto::verifySecret(password, hash)) {
        recordFailure(m_current.id);
        m_audit.record(QStringLiteral("passwordCheckFailed"));
        return false;
    }
    m_db.exec(QStringLiteral("UPDATE users SET failed_attempts = 0, locked_until = NULL WHERE id = ?"), {m_current.id});
    return true;
}

void AccountService::changeOwnPassword(const QString &current, const QString &newPassword, const QString &again)
{
    if (!checkPassword(current))
        throw Error(T("account.currentPasswordWrong"), QStringLiteral("current"));
    checkNewPassword(m_current.username, newPassword, again);
    const QString hash = crypto::hashSecret(newPassword, m_hashKib, m_hashPasses);
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE users SET password_hash = ? WHERE id = ?"), {hash, m_current.id});
    m_audit.record(QStringLiteral("passwordChanged"));
    tx.commit();
}

void AccountService::setOwnPin(const QString &pin, const QString &again, const QString &password)
{
    requireAdmin();
    if (!checkPassword(password))
        throw Error(T("account.currentPasswordWrong"), QStringLiteral("pinPassword"));
    const QString clean = pin.trimmed();
    if (!clean.isEmpty()) {
        bool digits = clean.size() >= 4 && clean.size() <= 6;
        for (const QChar c : clean)
            digits = digits && c.isDigit() && c.unicode() < 128;
        if (!digits)
            throw Error(T("pin.invalid"), QStringLiteral("pin"));
        if (clean != again.trimmed())
            throw Error(T("pin.mismatch"), QStringLiteral("pinAgain"));
    }
    const QVariant hash = clean.isEmpty() ? QVariant() : QVariant(crypto::hashSecret(clean, m_hashKib, m_hashPasses));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE users SET pin_hash = ? WHERE id = ?"), {hash, m_current.id});
    m_db.exec(QStringLiteral("DELETE FROM pin_failures WHERE user_id = ?"), {m_current.id});
    m_audit.record(clean.isEmpty() ? QStringLiteral("pinRemoved") : QStringLiteral("pinSet"));
    tx.commit();
    m_current.hasPin = !clean.isEmpty();
}

void AccountService::setOwnLook(bool plain)
{
    // A preference of the user's own, like a window's size: nothing for the audit log.
    if (!isSignedIn())
        return;
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE users SET look = ? WHERE id = ?"),
              {plain ? QStringLiteral("plain") : QStringLiteral("colourful"), m_current.id});
    tx.commit();
    m_current.plainLook = plain;
}

void AccountService::changeOwnUsername(const QString &newUsername, const QString &password)
{
    if (!checkPassword(password))
        throw Error(T("account.currentPasswordWrong"), QStringLiteral("password"));
    const QString name = cleanUsername(newUsername);
    if (name.isEmpty())
        throw Error(T("users.usernameMissing"), QStringLiteral("username"));
    if (password.compare(name, Qt::CaseInsensitive) == 0)
        throw Error(T("password.sameAsUsername"), QStringLiteral("username"));
    const qint64 other = findUserId(name);
    if (other != 0 && other != m_current.id)
        throw Error(T("users.usernameTaken").arg(name), QStringLiteral("username"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE users SET username = ? WHERE id = ?"), {name, m_current.id});
    m_audit.record(QStringLiteral("usernameChanged"), T("auditDetails.renamed").arg(m_current.username, name));
    tx.commit();
    m_current.username = name;
    m_audit.setUser(m_current.id, name);
}

QList<User> AccountService::users() const
{
    QList<User> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id FROM users ORDER BY active DESC, username COLLATE NOCASE"));
    QList<qint64> ids;
    while (q.next())
        ids.append(q.value(0).toLongLong());
    for (qint64 id : ids)
        list.append(readUser(id));
    return list;
}

User AccountService::user(qint64 id) const
{
    const User u = readUser(id);
    if (u.id == 0)
        throw Error(T("users.unknown"));
    return u;
}

qint64 AccountService::addUser(const QString &username, Role role, const QString &password, const QString &again)
{
    requireAdmin();
    const QString name = cleanUsername(username);
    if (name.isEmpty())
        throw Error(T("users.usernameMissing"), QStringLiteral("username"));
    if (findUserId(name) != 0)
        throw Error(T("users.usernameTaken").arg(name), QStringLiteral("username"));
    checkNewPassword(name, password, again);
    const QString hash = crypto::hashSecret(password, m_hashKib, m_hashPasses);
    Transaction tx(m_db);
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO users (username, role, password_hash, created_at, created_by) VALUES (?, ?, ?, ?, ?)"),
        {name, roleCode(role), hash, toStoredTime(m_clock.nowUtc()), m_current.id});
    m_audit.record(QStringLiteral("userAdded"), T("auditDetails.userWithRole").arg(name, roleName(role)));
    tx.commit();
    return id;
}

void AccountService::setRole(qint64 userId, Role role)
{
    requireAdmin();
    const User u = user(userId);
    if (u.role == role)
        return;
    if (u.isAdmin() && u.active
        && m_db.scalarInt(QStringLiteral("SELECT count(*) FROM users WHERE role = 'admin' AND active = 1")) <= 1)
        throw Error(T("users.lastAdmin"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE users SET role = ? WHERE id = ?"), {roleCode(role), userId});
    m_audit.record(QStringLiteral("userRoleChanged"), T("auditDetails.userWithRole").arg(u.username, roleName(role)));
    tx.commit();
    if (userId == m_current.id)
        m_current.role = role;
}

void AccountService::setPassword(qint64 userId, const QString &password, const QString &again)
{
    requireAdmin();
    const User u = user(userId);
    checkNewPassword(u.username, password, again);
    const QString hash = crypto::hashSecret(password, m_hashKib, m_hashPasses);
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE users SET password_hash = ?, failed_attempts = 0, locked_until = NULL WHERE id = ?"),
              {hash, userId});
    m_audit.record(QStringLiteral("userPasswordSet"), u.username);
    tx.commit();
}

void AccountService::setActive(qint64 userId, bool active)
{
    requireAdmin();
    const User u = user(userId);
    if (u.active == active)
        return;
    if (!active && userId == m_current.id)
        throw Error(T("users.notYourself"));
    if (!active && u.isAdmin()
        && m_db.scalarInt(QStringLiteral("SELECT count(*) FROM users WHERE role = 'admin' AND active = 1")) <= 1)
        throw Error(T("users.lastAdmin"));
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE users SET active = ? WHERE id = ?"), {active ? 1 : 0, userId});
    m_audit.record(active ? QStringLiteral("userActivated") : QStringLiteral("userDeactivated"), u.username);
    tx.commit();
}

QString AccountService::newResetRequest(const QString &machineCode)
{
    const QString nonce = licence::newResetNonce();
    Transaction tx(m_db);
    m_settings.setValue(setting::kResetNonce, nonce);
    m_audit.record(QStringLiteral("resetRequested"));
    tx.commit();
    return licence::makeResetRequest(machineCode, nonce);
}

QString AccountService::pendingResetRequest(const QString &machineCode) const
{
    const QString nonce = m_settings.value(setting::kResetNonce);
    return nonce.isEmpty() ? QString() : licence::makeResetRequest(machineCode, nonce);
}

QList<User> AccountService::admins() const
{
    QList<User> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id FROM users WHERE role = 'admin' ORDER BY username COLLATE NOCASE"));
    QList<qint64> ids;
    while (q.next())
        ids.append(q.value(0).toLongLong());
    for (qint64 id : ids)
        list.append(readUser(id));
    return list;
}

void AccountService::resetWithCode(const QString &code, const QString &machineCode, const QByteArray &publicKey,
                                   qint64 adminId, const QString &password, const QString &again)
{
    const QString nonce = m_settings.value(setting::kResetNonce);
    if (nonce.isEmpty())
        throw Error(T("reset.noRequest"));
    const QString request = licence::makeResetRequest(machineCode, nonce);
    if (!licence::verifyResetCode(code, request, publicKey))
        throw Error(T("reset.codeWrong"), QStringLiteral("code"));
    const User u = readUser(adminId);
    if (u.id == 0 || !u.isAdmin())
        throw Error(T("reset.chooseAdmin"), QStringLiteral("admin"));
    checkNewPassword(u.username, password, again);
    const QString hash = crypto::hashSecret(password, m_hashKib, m_hashPasses);
    Transaction tx(m_db);
    m_db.exec(QStringLiteral("UPDATE users SET password_hash = ?, failed_attempts = 0, locked_until = NULL, active = 1 "
                             "WHERE id = ?"),
              {hash, adminId});
    m_settings.remove(setting::kResetNonce);
    m_audit.record(QStringLiteral("passwordReset"), u.username);
    tx.commit();
}

} // namespace sm

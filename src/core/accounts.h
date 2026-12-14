#ifndef SM_ACCOUNTS_H
#define SM_ACCOUNTS_H

#include "money.h"

#include <QDateTime>
#include <QList>
#include <QString>

namespace sm {

class AuditLog;
class Clock;
class CurrencyService;
class Database;
class SettingsService;

enum class Role { Admin, Clerk };

QString roleCode(Role role);
QString roleName(Role role);
Role roleFromCode(const QString &code);

struct User
{
    qint64 id = 0;
    QString username;
    Role role = Role::Clerk;
    bool active = true;
    bool hasPin = false;
    QDateTime lastSignIn;
    bool plainLook = false; // FR-T3: the user chose the plain style over the colourful one

    bool isAdmin() const { return role == Role::Admin; }
};

// Users, signing in and passwords (section 3).
class AccountService
{
public:
    // How many failed tries in a row are free, and the waits after them (FR-A2).
    static const int kFreeTries = 5;
    static const int kFirstWaitSeconds = 30;
    static const int kLongestWaitSeconds = 15 * 60;
    static const int kMinPasswordLength = 8;

    AccountService(Database &db, AuditLog &audit, SettingsService &settings, CurrencyService &currencies,
                   const Clock &clock);

    // The Argon2id cost for new hashes. Tests make it cheap.
    void setHashCost(quint32 kib, quint32 passes);

    bool hasUsers() const;

    // First run (FR-A1): the shop's name, the home currency and the first admin, in one step. Throws Error.
    void firstRun(const QString &shopName, const Currency &home, const QString &username, const QString &password,
                  const QString &passwordAgain);

    // Signs in (FR-A2). Throws Error for a wrong username or password, an inactive user, or while the user must
    // wait. On success the user is the current user and the audit log names them.
    User signIn(const QString &username, const QString &password);
    // How many seconds the user must still wait before trying again; 0 if none.
    int secondsToWait(const QString &username) const;
    void signOut();
    // Acts as the user signed in to another AccountService over the same database, with its hash cost: the demo
    // data's own services, on their own clock, work as the admin who loads it.
    void continueSessionOf(const AccountService &other);

    bool isSignedIn() const { return m_current.id > 0; }
    const User &currentUser() const { return m_current; }
    bool isAdmin() const { return isSignedIn() && m_current.isAdmin(); }
    // Throws Error unless an admin is signed in.
    void requireAdmin() const;

    // Checks the signed-in user's password, for the lock screen and before a restore. A wrong one counts as a
    // failed try (FR-A2, FR-B3). Throws Error while the user must wait.
    bool checkPassword(const QString &password);

    // FR-A7
    void changeOwnPassword(const QString &current, const QString &newPassword, const QString &again);
    void changeOwnUsername(const QString &newUsername, const QString &password);
    // FR-A8: an admin's own approval PIN, 4 to 6 digits, typed twice; an empty PIN removes it. Needs the password.
    void setOwnPin(const QString &pin, const QString &again, const QString &password);
    // FR-T3: the signed-in user's choice of the plain style, kept with their account.
    void setOwnLook(bool plain);

    // FR-A3: admins only.
    QList<User> users() const;
    User user(qint64 id) const;
    qint64 addUser(const QString &username, Role role, const QString &password, const QString &again);
    void setRole(qint64 userId, Role role);
    void setPassword(qint64 userId, const QString &password, const QString &again);
    void setActive(qint64 userId, bool active);

    // FR-A5: a forgotten admin password, with a reset code from the vendor.
    // Makes a new reset request for this PC; any earlier request stops working.
    QString newResetRequest(const QString &machineCode);
    // The latest request, if one is waiting for its code; otherwise an empty string.
    QString pendingResetRequest(const QString &machineCode) const;
    // The admins whose password a reset code can set.
    QList<User> admins() const;
    // Checks the code against the latest request and sets the admin's new password. The request is used up.
    // Throws Error.
    void resetWithCode(const QString &code, const QString &machineCode, const QByteArray &publicKey, qint64 adminId,
                       const QString &password, const QString &again);

    // Checks a new password against the rules of FR-A1. Throws Error.
    static void checkNewPassword(const QString &username, const QString &password, const QString &again);
    static QString cleanUsername(const QString &username);

private:
    User readUser(qint64 id) const;
    qint64 findUserId(const QString &username) const;
    void recordFailure(qint64 userId);
    void throwIfWaiting(qint64 userId) const;

    Database &m_db;
    AuditLog &m_audit;
    SettingsService &m_settings;
    CurrencyService &m_currencies;
    const Clock &m_clock;
    User m_current;
    quint32 m_hashKib = 65536;
    quint32 m_hashPasses = 3;
};

} // namespace sm

#endif

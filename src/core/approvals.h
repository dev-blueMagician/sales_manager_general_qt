#ifndef SM_APPROVALS_H
#define SM_APPROVALS_H

#include "error.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace sm {

class AccountService;
class AuditLog;
class Clock;
class Database;

// One thing a clerk may not do alone (FR-A4), such as a discount over their limit: `key` says exactly what (and how
// much), `text` says it in the user's words.
struct ApprovalNeed
{
    QString key;
    QString text;
};

// Thrown by a service when the signed-in clerk needs an admin's approval for what they asked (FR-A8). The screen
// asks an admin, records the approval with ApprovalService::approve(), and tries again with its id.
class ApprovalNeeded : public Error
{
public:
    ApprovalNeeded(const QString &action, const QList<ApprovalNeed> &needs);

    const QString &action() const { return m_action; }
    const QList<ApprovalNeed> &needs() const { return m_needs; }
    QStringList reasons() const;
    // What an approval must be for: the action's needs, exactly.
    QString subject() const;
    static QString subjectOf(const QList<ApprovalNeed> &needs);

private:
    QString m_action;
    QList<ApprovalNeed> m_needs;
};

struct Approval
{
    qint64 id = 0;
    QDateTime at;
    QString action;
    QString details;
    QString askedBy;
    QString approvedBy;
    bool byPin = false;
    QString note;
    QString documentType;
    qint64 documentId = 0;
    bool used = false;
};

// Approvals (FR-A8): an admin approves one action of a clerk with their PIN or password. An approval is for that
// one action and is used up when the action is saved. An admin's own actions need none.
class ApprovalService
{
public:
    // Wrong PINs that stop approval by PIN for a while.
    static const int kPinTries = 5;
    static const int kPinWindowMinutes = 10;

    ApprovalService(Database &db, AuditLog &audit, AccountService &accounts, const Clock &clock);

    // The admins who can approve: active, with whether each has a PIN.
    struct Approver
    {
        qint64 id = 0;
        QString username;
        bool hasPin = false;
    };
    QList<Approver> approvers() const;

    // Checks the admin's PIN (4 to 6 digits) or password and records the approval for the signed-in user. Returns
    // its id. Throws Error for a wrong PIN or password, or while approval by PIN is stopped.
    qint64 approve(const ApprovalNeeded &request, qint64 adminId, const QString &secret, const QString &note);

    // For a service, before its change: throws ApprovalNeeded unless the user is an admin, there is nothing to
    // approve, or one of the ids is an unused approval of this user for exactly these needs. Returns that id (0 when
    // none is needed).
    qint64 require(const QString &action, const QList<ApprovalNeed> &needs, const QList<qint64> &approvalIds) const;
    // Inside the change's transaction: marks the approval used by the document.
    void use(qint64 approvalId, const QString &documentType, qint64 documentId);

    // Newest first.
    QList<Approval> approvals(const QDate &from, const QDate &to) const;

private:
    Database &m_db;
    AuditLog &m_audit;
    AccountService &m_accounts;
    const Clock &m_clock;
};

} // namespace sm

#endif

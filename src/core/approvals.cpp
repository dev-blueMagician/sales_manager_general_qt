#include "approvals.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "db/database.h"
#include "licence/crypto.h"
#include "texts.h"

#include <QSqlQuery>

namespace sm {

namespace {

QString joinTexts(const QList<ApprovalNeed> &needs)
{
    QStringList texts;
    for (const ApprovalNeed &n : needs)
        texts << n.text;
    return texts.join(QLatin1Char(' '));
}

} // namespace

ApprovalNeeded::ApprovalNeeded(const QString &action, const QList<ApprovalNeed> &needs)
    : Error(T("approvals.needed").arg(joinTexts(needs)))
    , m_action(action)
    , m_needs(needs)
{
}

QStringList ApprovalNeeded::reasons() const
{
    QStringList texts;
    for (const ApprovalNeed &n : m_needs)
        texts << n.text;
    return texts;
}

QString ApprovalNeeded::subject() const
{
    return subjectOf(m_needs);
}

QString ApprovalNeeded::subjectOf(const QList<ApprovalNeed> &needs)
{
    QStringList keys;
    for (const ApprovalNeed &n : needs)
        keys << n.key;
    keys.sort();
    return keys.join(QLatin1Char('|'));
}

ApprovalService::ApprovalService(Database &db, AuditLog &audit, AccountService &accounts, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_clock(clock)
{
}

QList<ApprovalService::Approver> ApprovalService::approvers() const
{
    QList<Approver> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT id, username, pin_hash IS NOT NULL FROM users WHERE role = 'admin' "
                                           "AND active = 1 ORDER BY username COLLATE NOCASE"));
    while (q.next()) {
        Approver a;
        a.id = q.value(0).toLongLong();
        a.username = q.value(1).toString();
        a.hasPin = q.value(2).toInt() == 1;
        list.append(a);
    }
    return list;
}

qint64 ApprovalService::approve(const ApprovalNeeded &request, qint64 adminId, const QString &secret,
                                const QString &note)
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT username, role, active, password_hash, pin_hash FROM users WHERE id = ?"),
                            {adminId});
    if (!q.next() || q.value(1).toString() != QLatin1String("admin") || q.value(2).toInt() != 1)
        throw Error(T("approvals.chooseAdmin"), QStringLiteral("approver"));
    const QString admin = q.value(0).toString();
    const QString passwordHash = q.value(3).toString();
    const QString pinHash = q.value(4).toString();
    const QString typed = secret.trimmed();
    if (typed.isEmpty())
        throw Error(T("approvals.typeSecret"), QStringLiteral("secret"));

    // A PIN is 4 to 6 digits; a password is at least 8 characters, so the two never mix.
    bool looksLikePin = typed.size() >= 4 && typed.size() <= 6;
    for (const QChar c : typed)
        looksLikePin = looksLikePin && c.isDigit() && c.unicode() < 128;
    const QDateTime now = m_clock.nowUtc();
    bool byPin = false;
    if (looksLikePin && !pinHash.isEmpty()) {
        const qint64 recent = m_db.scalarInt(QStringLiteral("SELECT count(*) FROM pin_failures WHERE user_id = ? AND "
                                                            "failed_at > ?"),
                                             {adminId, toStoredTime(now.addSecs(-60 * kPinWindowMinutes))});
        if (recent >= kPinTries)
            throw Error(T("approvals.pinStopped").arg(kPinWindowMinutes), QStringLiteral("secret"));
        if (!crypto::verifySecret(typed, pinHash)) {
            Transaction tx(m_db);
            m_db.exec(QStringLiteral("INSERT INTO pin_failures (user_id, failed_at) VALUES (?, ?)"),
                      {adminId, toStoredTime(now)});
            m_audit.record(QStringLiteral("approvalRefused"), T("auditDetails.approvalRefused").arg(admin));
            tx.commit();
            throw Error(T("approvals.wrongSecret"), QStringLiteral("secret"));
        }
        byPin = true;
    } else if (!crypto::verifySecret(typed, passwordHash)) {
        Transaction tx(m_db);
        m_audit.record(QStringLiteral("approvalRefused"), T("auditDetails.approvalRefused").arg(admin));
        tx.commit();
        throw Error(T("approvals.wrongSecret"), QStringLiteral("secret"));
    }

    const QString details = joinTexts(request.needs());
    Transaction tx(m_db);
    const qint64 id = m_db.insert(QStringLiteral("INSERT INTO approvals (action, subject, details, asked_by, approved_by, by_pin, "
                                                 "note, created_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?)"),
                                  {request.action(), request.subject(), details, m_accounts.currentUser().id, adminId,
                                   byPin ? 1 : 0, note.trimmed(), toStoredTime(now)});
    m_audit.record(QStringLiteral("approvalGiven"), T("auditDetails.approval")
                                                        .arg(admin, m_accounts.currentUser().username, details));
    tx.commit();
    return id;
}

qint64 ApprovalService::require(const QString &action, const QList<ApprovalNeed> &needs,
                                const QList<qint64> &approvalIds) const
{
    if (needs.isEmpty() || m_accounts.isAdmin())
        return 0;
    const QString subject = ApprovalNeeded::subjectOf(needs);
    for (qint64 id : approvalIds) {
        QSqlQuery q = m_db.exec(QStringLiteral("SELECT 1 FROM approvals WHERE id = ? AND action = ? AND subject = ? AND "
                                               "asked_by = ? AND used_at IS NULL"),
                                {id, action, subject, m_accounts.currentUser().id});
        if (q.next())
            return id;
    }
    throw ApprovalNeeded(action, needs);
}

void ApprovalService::use(qint64 approvalId, const QString &documentType, qint64 documentId)
{
    if (approvalId == 0)
        return;
    Q_ASSERT(m_db.transactionDepth() > 0);
    m_db.exec(QStringLiteral("UPDATE approvals SET used_at = ?, document_type = ?, document_id = ? WHERE id = ? AND "
                             "used_at IS NULL"),
              {toStoredTime(m_clock.nowUtc()), documentType, documentId, approvalId});
}

QList<Approval> ApprovalService::approvals(const QDate &from, const QDate &to) const
{
    QList<Approval> list;
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT a.id, a.created_at, a.action, a.details, asker.username, admin.username, "
                                           "a.by_pin, a.note, a.document_type, a.document_id, a.used_at IS NOT NULL "
                                           "FROM approvals a JOIN users asker ON asker.id = a.asked_by "
                                           "JOIN users admin ON admin.id = a.approved_by "
                                           "WHERE a.created_at >= ? AND a.created_at < ? ORDER BY a.id DESC"),
                            {toStoredTime(QDateTime(from, QTime(0, 0)).toUTC()),
                             toStoredTime(QDateTime(to.addDays(1), QTime(0, 0)).toUTC())});
    while (q.next()) {
        Approval a;
        a.id = q.value(0).toLongLong();
        a.at = fromStoredTime(q.value(1).toString());
        a.action = q.value(2).toString();
        a.details = q.value(3).toString();
        a.askedBy = q.value(4).toString();
        a.approvedBy = q.value(5).toString();
        a.byPin = q.value(6).toInt() == 1;
        a.note = q.value(7).toString();
        a.documentType = q.value(8).toString();
        a.documentId = q.value(9).toLongLong();
        a.used = q.value(10).toInt() == 1;
        list.append(a);
    }
    return list;
}

} // namespace sm

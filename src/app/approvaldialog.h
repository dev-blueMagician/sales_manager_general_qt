#ifndef SM_APPROVALDIALOG_H
#define SM_APPROVALDIALOG_H

#include "approvals.h"

#include <QDialog>
#include <functional>

class QComboBox;
class QLineEdit;

namespace sm {

class Services;

namespace ui {
class MessageLine;
}

// FR-A8: says what a clerk asked for and why it needs approval; an admin picks their name and types their PIN or
// password, and the clerk can add a note.
class ApprovalDialog : public QDialog
{
    Q_OBJECT

public:
    ApprovalDialog(Services &services, const ApprovalNeeded &request, QWidget *parent = nullptr);
    qint64 approvalId() const { return m_approvalId; }

public slots:
    void approve();

private:
    Services &m_services;
    ApprovalNeeded m_request;
    QComboBox *m_admin;
    QLineEdit *m_secret;
    QLineEdit *m_note;
    ui::MessageLine *m_message;
    qint64 m_approvalId = 0;
};

// Runs an action that may need an admin's approval. Each time it throws ApprovalNeeded, the approval dialog asks
// for one; addApproval gets its id (with the action it is for) and the action runs again. Returns false if the
// dialog was cancelled; other errors are thrown on.
bool runWithApprovals(QWidget *parent, Services &services, const std::function<void()> &action,
                      const std::function<void(const QString &action, qint64 approvalId)> &addApproval);

// Tests answer the dialog through this hook: it returns an approval's id, or 0 to cancel.
void setApprovalHookForTests(const std::function<qint64(const ApprovalNeeded &)> &hook);

} // namespace sm

#endif

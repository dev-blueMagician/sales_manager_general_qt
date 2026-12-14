#include "approvaldialog.h"

#include "error.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace sm {

namespace {

std::function<qint64(const ApprovalNeeded &)> g_hook;

} // namespace

ApprovalDialog::ApprovalDialog(Services &services, const ApprovalNeeded &request, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
    , m_request(request)
{
    setWindowTitle(T("approvalDialog.title"));
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(ui::titleLabel(T("approvalDialog.heading"), this));
    for (const QString &reason : request.reasons()) {
        QLabel *line = ui::plainLabel(T("approvalDialog.reason").arg(reason), this);
        line->setWordWrap(true);
        layout->addWidget(line);
    }
    m_admin = new QComboBox(this);
    m_admin->setObjectName(QStringLiteral("approver"));
    m_admin->setProperty("plainList", true);
    bool anyPin = false;
    for (const ApprovalService::Approver &a : services.approvals.approvers()) {
        m_admin->addItem(a.hasPin ? T("approvalDialog.withPin").arg(a.username) : a.username, a.id);
        anyPin = anyPin || a.hasPin;
    }
    m_secret = new QLineEdit(this);
    m_secret->setObjectName(QStringLiteral("secret"));
    m_secret->setEchoMode(QLineEdit::Password);
    m_note = new QLineEdit(this);
    m_note->setObjectName(QStringLiteral("note"));
    auto *form = new QFormLayout;
    form->addRow(T("approvalDialog.admin"), m_admin);
    form->addRow(anyPin ? T("approvalDialog.pinOrPassword") : T("approvalDialog.password"), m_secret);
    form->addRow(T("approvalDialog.note"), m_note);
    layout->addSpacing(6);
    layout->addLayout(form);
    m_message = new ui::MessageLine(this);
    layout->addWidget(m_message);
    auto *cancel = ui::button(T("common.cancel"), QStringLiteral("close"), this);
    auto *ok = ui::button(T("approvalDialog.approve"), QStringLiteral("confirmApproval"), this);
    ok->setDefault(true);
    auto *row = new QHBoxLayout;
    row->addStretch();
    row->addWidget(cancel);
    row->addWidget(ok);
    layout->addLayout(row);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, &ApprovalDialog::approve);
    connect(m_secret, &QLineEdit::returnPressed, this, &ApprovalDialog::approve);
    m_secret->setFocus();
    resize(460, sizeHint().height());
}

void ApprovalDialog::approve()
{
    try {
        m_approvalId = m_services.approvals.approve(m_request, m_admin->currentData().toLongLong(), m_secret->text(),
                                                    m_note->text());
        accept();
    } catch (const Error &e) {
        m_secret->clear();
        m_message->showError(e, this);
    }
}

bool runWithApprovals(QWidget *parent, Services &services, const std::function<void()> &action,
                      const std::function<void(const QString &, qint64)> &addApproval)
{
    // Each round approves what was asked; a change that asks for more (or a different amount) asks again.
    for (int round = 0;; ++round) {
        try {
            action();
            return true;
        } catch (const ApprovalNeeded &e) {
            if (round >= 5)
                throw;
            qint64 id = 0;
            if (g_hook) {
                id = g_hook(e);
            } else {
                ApprovalDialog dialog(services, e, parent);
                if (dialog.exec() == QDialog::Accepted)
                    id = dialog.approvalId();
            }
            if (id == 0)
                return false;
            addApproval(e.action(), id);
        }
    }
}

void setApprovalHookForTests(const std::function<qint64(const ApprovalNeeded &)> &hook)
{
    g_hook = hook;
}

} // namespace sm

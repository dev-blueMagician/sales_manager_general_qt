#ifndef SM_BILLDIALOG_H
#define SM_BILLDIALOG_H

#include <QDialog>
#include <QStringList>
#include <functional>

class QWidget;

namespace sm {

class Services;

namespace ui {
class MessageLine;
}

// FR-S15: the bill after a sale, in the manner of Material Design. A heading with a tick and the sale's number, the
// customer, the total in large type, what was paid, the change to give, what goes on the customer's account or is
// collected on delivery, and the receipt as it prints. Print and Save PDF act on the receipt; "New sale" is the
// default, so Enter or Esc carries on selling (D17).
class BillDialog : public QDialog
{
    Q_OBJECT

public:
    // notes are said under the figures, such as a refund to give after an exchange.
    BillDialog(Services &services, qint64 saleId, const QStringList &notes, QWidget *parent = nullptr);
    qint64 saleId() const { return m_saleId; }

public slots:
    void print();
    void savePdf();

private:
    Services &m_services;
    qint64 m_saleId;
    QString m_number;
    ui::MessageLine *m_message;
};

// Shows the bill for a sale that was just saved, without blocking the screen behind it; whenClosed runs when it
// closes. While a test hook is set the dialog isn't shown: the hook gets the sale's id and notes instead.
void showBill(Services &services, qint64 saleId, const QStringList &notes, QWidget *parent,
              const std::function<void()> &whenClosed);
void setBillHookForTests(const std::function<void(qint64 saleId, const QStringList &notes)> &hook);

} // namespace sm

#endif

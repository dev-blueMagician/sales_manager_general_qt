#ifndef SM_ACCOUNTCHOOSER_H
#define SM_ACCOUNTCHOOSER_H

#include <QDate>
#include <QObject>

class QComboBox;
class QLabel;
class QWidget;

namespace sm {

class Services;

namespace ui {
class NumberEdit;
}

// FR-C10: the money account a payment comes from or goes into and, when that account isn't in the home currency,
// what leaves or enters it: left blank for the value at the day's rate, or typed when the two sides agreed another
// amount. What is owed stays in the home currency. The form places combo() and, as a row of its own,
// amountLabel() with amountRow(), which hide for a home-currency account. The boxes are named "account" and
// "accountAmount", after the services' Error::field() values.
class AccountChooser : public QObject
{
    Q_OBJECT

public:
    AccountChooser(Services &services, QWidget *parent);

    QComboBox *combo() const { return m_combo; }
    QLabel *amountLabel() const { return m_amountLabel; }
    QWidget *amountRow() const { return m_amountRow; }

    // Lists the active accounts, or only the cash drawers; keeps the one chosen, or else picks `preferred`.
    void fill(bool cashDrawersOnly, qint64 preferred = 0);
    qint64 accountId() const;
    bool isForeign() const;
    // What was typed in the account's currency: 0 when blank. False when it isn't a valid amount.
    bool typedAmount(qint64 *amount) const;
    void clearAmount();
    // What homeAmount comes to in the account on that date, for a preview: empty for a home-currency account, the
    // problem when there is no rate.
    QString preview(qint64 homeAmount, const QDate &date) const;

signals:
    void changed();

private:
    void accountChanged();

    Services &m_services;
    QComboBox *m_combo;
    QLabel *m_amountLabel;
    QWidget *m_amountRow;
    ui::NumberEdit *m_amount;
    QLabel *m_amountCurrency = nullptr;
};

} // namespace sm

#endif

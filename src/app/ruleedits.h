#ifndef SM_RULEEDITS_H
#define SM_RULEEDITS_H

#include "eshops.h"
#include "money.h"
#include "payout.h"

#include <QWidget>

class QComboBox;
class QLabel;

namespace sm {

namespace ui {
class NumberEdit;
}

// A payout rule (FR-N1): its kind, and a percentage or a home-currency amount for each unit. With a "none" item
// first, the rule can be left unset (the consignor's usual applies). The boxes are named kindName and amountName,
// after the fields the services name in their errors.
class PayoutRuleEdit : public QWidget
{
    Q_OBJECT

public:
    PayoutRuleEdit(const Currency &home, const QString &noneText, const QString &kindName, const QString &amountName,
                   QWidget *parent = nullptr);
    void setHome(const Currency &home);
    void setRule(const PayoutRule &rule);
    // False when the amount isn't a number; an unset rule when "none" is chosen.
    bool rule(PayoutRule *out) const;
    void clear();

signals:
    void changed();

private slots:
    void kindChanged();

private:
    Currency m_home;
    QComboBox *m_kind;
    ui::NumberEdit *m_amount;
    QLabel *m_suffix;
};

// An e-shop's commission (FR-E2): a percentage, or a home-currency amount for each unit.
class CommissionEdit : public QWidget
{
    Q_OBJECT

public:
    CommissionEdit(const Currency &home, const QString &kindName, const QString &amountName,
                   QWidget *parent = nullptr);
    void setHome(const Currency &home);
    void setCommission(const Commission &c);
    // False when the amount isn't a number.
    bool commission(Commission *out) const;
    void clear();

signals:
    void changed();

private slots:
    void kindChanged();

private:
    Currency m_home;
    QComboBox *m_kind;
    ui::NumberEdit *m_amount;
    QLabel *m_suffix;
};

} // namespace sm

#endif

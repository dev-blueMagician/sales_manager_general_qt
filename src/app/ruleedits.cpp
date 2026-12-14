#include "ruleedits.h"

#include "texts.h"
#include "uihelpers.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>

namespace sm {

namespace {

const int kNone = -1;
const int kPercentDecimals = 2; // percentages are kept in hundredths

} // namespace

PayoutRuleEdit::PayoutRuleEdit(const Currency &home, const QString &noneText, const QString &kindName,
                               const QString &amountName, QWidget *parent)
    : QWidget(parent)
    , m_home(home)
{
    m_kind = new QComboBox(this);
    m_kind->setObjectName(kindName);
    m_kind->setProperty("plainList", true);
    if (!noneText.isEmpty())
        m_kind->addItem(noneText, kNone);
    for (int i = 0; i < kPayoutKindCount; ++i)
        m_kind->addItem(payoutKindName(PayoutKind(i)), i);
    ui::limitComboWidth(m_kind, 22);
    m_amount = new ui::NumberEdit(kPercentDecimals, this);
    m_amount->setObjectName(amountName);
    m_amount->setMaximumWidth(90);
    QWidget *amountRow = ui::withSuffix(m_amount, &m_suffix, this);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_kind, 1);
    layout->addWidget(amountRow);
    connect(m_kind, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PayoutRuleEdit::kindChanged);
    connect(m_amount, &QLineEdit::textEdited, this, &PayoutRuleEdit::changed);
    kindChanged();
}

void PayoutRuleEdit::setHome(const Currency &home)
{
    m_home = home;
    kindChanged();
}

void PayoutRuleEdit::kindChanged()
{
    const int kind = m_kind->currentData().toInt();
    const bool none = kind == kNone;
    PayoutRule chosen;
    chosen.kind = none ? PayoutKind::ConsignorPercent : PayoutKind(kind);
    const bool percent = !none && chosen.isPercent();
    m_amount->setEnabled(!none);
    m_amount->setDecimals(percent || none ? kPercentDecimals : m_home.decimals);
    m_suffix->setText(none ? QString() : percent ? T("settings.percentSuffix") : m_home.symbol);
    if (none)
        m_amount->clear();
    emit changed();
}

void PayoutRuleEdit::setRule(const PayoutRule &rule)
{
    const bool blocked = m_kind->blockSignals(true);
    const int index = rule.set ? ui::indexOfData(m_kind, int(rule.kind)) : ui::indexOfData(m_kind, kNone);
    m_kind->setCurrentIndex(qMax(0, index));
    m_kind->blockSignals(blocked);
    kindChanged();
    if (rule.set)
        m_amount->setValue(rule.amount);
}

bool PayoutRuleEdit::rule(PayoutRule *out) const
{
    *out = PayoutRule();
    const int kind = m_kind->currentData().toInt();
    if (kind == kNone)
        return true;
    out->set = true;
    out->kind = PayoutKind(kind);
    qint64 amount = 0;
    if (!m_amount->value(&amount))
        return false;
    out->amount = amount;
    return true;
}

void PayoutRuleEdit::clear()
{
    setRule(PayoutRule());
    m_amount->clear();
}

// --- Commission ---------------------------------------------------------------------------------------------------

CommissionEdit::CommissionEdit(const Currency &home, const QString &kindName, const QString &amountName,
                               QWidget *parent)
    : QWidget(parent)
    , m_home(home)
{
    m_kind = new QComboBox(this);
    m_kind->setObjectName(kindName);
    m_kind->setProperty("plainList", true);
    m_kind->addItem(T("ruleEdits.percent"), int(CommissionKind::Percent));
    m_kind->addItem(T("ruleEdits.fixedEach"), int(CommissionKind::Fixed));
    m_amount = new ui::NumberEdit(kPercentDecimals, this);
    m_amount->setObjectName(amountName);
    m_amount->setMaximumWidth(90);
    QWidget *amountRow = ui::withSuffix(m_amount, &m_suffix, this);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_kind, 1);
    layout->addWidget(amountRow);
    connect(m_kind, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CommissionEdit::kindChanged);
    connect(m_amount, &QLineEdit::textEdited, this, &CommissionEdit::changed);
    kindChanged();
}

void CommissionEdit::setHome(const Currency &home)
{
    m_home = home;
    kindChanged();
}

void CommissionEdit::kindChanged()
{
    const bool percent = CommissionKind(m_kind->currentData().toInt()) == CommissionKind::Percent;
    m_amount->setDecimals(percent ? kPercentDecimals : m_home.decimals);
    m_suffix->setText(percent ? T("settings.percentSuffix") : m_home.symbol);
    emit changed();
}

void CommissionEdit::setCommission(const Commission &c)
{
    const bool blocked = m_kind->blockSignals(true);
    m_kind->setCurrentIndex(qMax(0, ui::indexOfData(m_kind, int(c.kind))));
    m_kind->blockSignals(blocked);
    kindChanged();
    m_amount->setValue(c.amount);
}

bool CommissionEdit::commission(Commission *out) const
{
    out->kind = CommissionKind(m_kind->currentData().toInt());
    qint64 amount = 0;
    if (!m_amount->value(&amount))
        return false;
    out->amount = amount;
    return true;
}

void CommissionEdit::clear()
{
    m_kind->setCurrentIndex(0);
    m_amount->clear();
}

} // namespace sm

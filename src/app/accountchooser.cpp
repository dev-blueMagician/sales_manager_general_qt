#include "accountchooser.h"

#include "error.h"
#include "money.h"
#include "services.h"
#include "texts.h"
#include "uihelpers.h"

#include <QComboBox>
#include <QLabel>

namespace sm {

AccountChooser::AccountChooser(Services &services, QWidget *parent)
    : QObject(parent)
    , m_services(services)
{
    m_combo = new QComboBox(parent);
    m_combo->setObjectName(QStringLiteral("account"));
    ui::limitComboWidth(m_combo, 22);
    m_amount = new ui::NumberEdit(services.currencies.home().decimals, parent);
    m_amount->setObjectName(QStringLiteral("accountAmount"));
    m_amount->setPlaceholderText(T("accountChooser.dayRate"));
    m_amount->setMaximumWidth(130);
    m_amountRow = ui::withSuffix(m_amount, &m_amountCurrency, parent);
    m_amountLabel = ui::plainLabel(QString(), parent);
    m_amountLabel->setBuddy(m_amount);
    m_amountLabel->hide();
    m_amountRow->hide();
    connect(m_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &AccountChooser::accountChanged);
    connect(m_amount, &QLineEdit::textChanged, this, &AccountChooser::changed);
}

void AccountChooser::fill(bool cashDrawersOnly, qint64 preferred)
{
    const qint64 keep = m_combo->currentData().toLongLong();
    const bool blocked = m_combo->blockSignals(true);
    m_combo->clear();
    for (const MoneyAccount &a : m_services.money.accounts(true)) {
        if (!cashDrawersOnly || a.kind == AccountKind::Cash)
            m_combo->addItem(a.name, a.id);
    }
    int index = ui::indexOfData(m_combo, keep);
    if (index < 0)
        index = ui::indexOfData(m_combo, preferred);
    m_combo->setCurrentIndex(qMax(0, index));
    m_combo->blockSignals(blocked);
    accountChanged();
}

qint64 AccountChooser::accountId() const
{
    return m_combo->currentData().toLongLong();
}

bool AccountChooser::isForeign() const
{
    const qint64 id = accountId();
    return id != 0 && m_services.money.account(id).currency != m_services.currencies.homeCode();
}

bool AccountChooser::typedAmount(qint64 *amount) const
{
    *amount = 0;
    if (m_amountRow->isHidden())
        return true;
    return m_amount->value(amount) && *amount >= 0;
}

void AccountChooser::clearAmount()
{
    m_amount->clear();
}

QString AccountChooser::preview(qint64 homeAmount, const QDate &date) const
{
    if (!isForeign() || homeAmount <= 0)
        return QString();
    qint64 typed = 0;
    if (!typedAmount(&typed))
        return T("accountChooser.amountInvalid");
    try {
        const MoneyAccount a = m_services.money.account(accountId());
        qint64 rate = 0;
        const qint64 amount = m_services.money.inAccount(a.id, homeAmount, date, typed, &rate);
        const Currency c = m_services.currencies.currency(a.currency);
        return T("accountChooser.preview").arg(formatMoneyCode(amount, c), a.name, formatRate(rate));
    } catch (const Error &e) {
        return e.message();
    }
}

void AccountChooser::accountChanged()
{
    const qint64 id = accountId();
    const Currency home = m_services.currencies.home();
    Currency c = home;
    if (id != 0)
        c = m_services.currencies.currency(m_services.money.account(id).currency);
    const bool foreign = c.code != home.code;
    m_amount->setDecimals(c.decimals);
    m_amountCurrency->setText(c.code);
    m_amountLabel->setText(T("accountChooser.amountIn").arg(c.code));
    if (!foreign)
        m_amount->clear();
    m_amountLabel->setVisible(foreign);
    m_amountRow->setVisible(foreign);
    emit changed();
}

} // namespace sm

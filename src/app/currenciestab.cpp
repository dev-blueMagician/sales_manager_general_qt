#include "currenciestab.h"

#include "error.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

const char kByHand[] = "*hand*";

} // namespace

// --- The dialog ------------------------------------------------------------------------------------------------

CurrencyDialog::CurrencyDialog(Services &services, const QString &code, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
    , m_code(code)
{
    const bool adding = code.isEmpty();
    setWindowTitle(adding ? T("currencies.addTitle") : T("currencies.editTitle"));
    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    if (adding) {
        m_common = new QComboBox(this);
        m_common->setObjectName(QStringLiteral("common"));
        for (const Currency &c : commonCurrencies()) {
            if (!m_services.currencies.exists(c.code))
                m_common->addItem(QStringLiteral("%1 - %2 (%3)").arg(c.code, c.name, c.symbol), c.code);
        }
        m_common->addItem(T("firstRun.otherCurrency"), QString::fromLatin1(kByHand));
        form->addRow(T("currencies.common"), m_common);
    }
    m_codeBox = new QLineEdit(this);
    m_codeBox->setObjectName(QStringLiteral("code"));
    m_codeBox->setMaxLength(3);
    m_name = new QLineEdit(this);
    m_name->setObjectName(QStringLiteral("name"));
    m_symbol = new QLineEdit(this);
    m_symbol->setObjectName(QStringLiteral("symbol"));
    m_decimals = new QSpinBox(this);
    m_decimals->setObjectName(QStringLiteral("decimals"));
    m_decimals->setRange(0, 3);
    form->addRow(T("currencies.code"), m_codeBox);
    form->addRow(T("currencies.name"), m_name);
    form->addRow(T("currencies.symbol"), m_symbol);
    form->addRow(T("currencies.decimals"), m_decimals);
    if (adding) {
        m_cash = new QCheckBox(T("currencies.takeCash"), this);
        m_cash->setObjectName(QStringLiteral("cash"));
        form->addRow(QString(), m_cash);
    }
    layout->addLayout(form);
    if (!adding) {
        const Currency c = m_services.currencies.currency(code);
        m_codeBox->setText(c.code);
        // Only the home currency's code can be corrected, and only while nothing is recorded in it (FR-C1).
        const bool codeEditable = code == m_services.currencies.homeCode() && !m_services.currencies.isUsed(code);
        m_codeBox->setReadOnly(!codeEditable);
        m_name->setText(c.name);
        m_symbol->setText(c.symbol);
        m_decimals->setValue(c.decimals);
        if (m_services.currencies.isUsed(code)) {
            m_decimals->setEnabled(false);
            layout->addWidget(ui::hintLabel(T("currencies.fixedHint"), this));
        }
    }
    m_message = new ui::MessageLine(this);
    layout->addWidget(m_message);
    layout->addStretch();
    auto *save = ui::button(T("common.save"), QStringLiteral("saveCurrency"), this);
    save->setDefault(true);
    auto *close = ui::button(T("common.cancel"), QStringLiteral("close"), this);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(close);
    buttons->addWidget(save);
    layout->addLayout(buttons);
    connect(save, &QPushButton::clicked, this, &CurrencyDialog::save);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    if (m_common) {
        connect(m_common, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CurrencyDialog::commonChanged);
        commonChanged();
    }
    resize(440, 300);
}

void CurrencyDialog::commonChanged()
{
    const QString code = m_common->currentData().toString();
    const bool byHand = code == QLatin1String(kByHand);
    m_codeBox->setReadOnly(!byHand);
    if (byHand) {
        m_codeBox->clear();
        m_name->clear();
        m_symbol->clear();
        m_decimals->setValue(2);
        return;
    }
    const Currency c = commonCurrency(code);
    m_codeBox->setText(c.code);
    m_name->setText(c.name);
    m_symbol->setText(c.symbol);
    m_decimals->setValue(c.decimals);
}

void CurrencyDialog::save()
{
    Currency c;
    c.code = m_codeBox->text();
    c.name = m_name->text();
    c.symbol = m_symbol->text();
    c.decimals = m_decimals->value();
    try {
        if (m_code.isEmpty())
            m_services.currencies.addCurrency(c, m_cash->isChecked());
        else if (m_code == m_services.currencies.homeCode())
            m_services.currencies.correctHome(c);
        else
            m_services.currencies.updateCurrency(m_code, c.name, c.symbol, c.decimals);
        accept();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- The tab ---------------------------------------------------------------------------------------------------

CurrenciesTab::CurrenciesTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    auto *listBox = new QGroupBox(T("currencies.listTitle"), this);
    m_currencies = new QTableWidget(listBox);
    m_currencies->setObjectName(QStringLiteral("currencies"));
    ui::setUpTable(m_currencies, {T("currencies.code"), T("currencies.name"), T("currencies.symbol"),
                                  T("currencies.decimals"), T("currencies.cash"), T("currencies.status"),
                                  T("currencies.latestRate")});
    auto *add = ui::button(T("currencies.add"), QStringLiteral("newCurrency"), listBox);
    m_edit = ui::button(T("common.edit"), QStringLiteral("editCurrency"), listBox);
    m_cash = ui::button(T("currencies.takeCashButton"), QStringLiteral("toggleCash"), listBox);
    m_active = ui::button(T("common.deactivate"), QStringLiteral("deactivateCurrency"), listBox);
    auto *listButtons = new QHBoxLayout;
    listButtons->addWidget(add);
    listButtons->addWidget(m_edit);
    listButtons->addWidget(m_cash);
    listButtons->addWidget(m_active);
    listButtons->addStretch();
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addWidget(m_currencies, 1);
    listLayout->addLayout(listButtons);

    m_ratesBox = new QGroupBox(T("rates.title"), this);
    m_rateHint = ui::hintLabel(QString(), m_ratesBox);
    m_rates = new QTableWidget(m_ratesBox);
    m_rates->setObjectName(QStringLiteral("rates"));
    ui::setUpTable(m_rates, {T("rates.date"), T("rates.rate")});
    m_rateDate = ui::dateEdit(QStringLiteral("rateDate"), m_services.clock.today(), m_ratesBox);
    m_rate = new QLineEdit(m_ratesBox);
    m_rate->setObjectName(QStringLiteral("rate"));
    m_rate->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_saveRate = ui::button(T("rates.save"), QStringLiteral("saveRate"), m_ratesBox);
    m_deleteRate = ui::button(T("rates.delete"), QStringLiteral("deleteRate"), m_ratesBox);
    auto *rateForm = new QFormLayout;
    rateForm->addRow(T("rates.date"), m_rateDate);
    rateForm->addRow(T("rates.rate"), m_rate);
    auto *rateButtons = new QHBoxLayout;
    rateButtons->addWidget(m_deleteRate);
    rateButtons->addStretch();
    rateButtons->addWidget(m_saveRate);
    auto *ratesLayout = new QVBoxLayout(m_ratesBox);
    ratesLayout->addWidget(m_rateHint);
    ratesLayout->addWidget(m_rates, 1);
    ratesLayout->addLayout(rateForm);
    ratesLayout->addLayout(rateButtons);
    m_ratesBox->setMinimumWidth(300);

    auto *columns = new QHBoxLayout;
    columns->addWidget(listBox, 3);
    columns->addWidget(m_ratesBox, 2);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(columns, 1);
    layout->addWidget(ui::hintLabel(T("currencies.hint"), this));
    layout->addWidget(m_message);

    connect(add, &QPushButton::clicked, this, &CurrenciesTab::addCurrency);
    connect(m_edit, &QPushButton::clicked, this, &CurrenciesTab::editCurrency);
    connect(m_cash, &QPushButton::clicked, this, &CurrenciesTab::toggleCash);
    connect(m_active, &QPushButton::clicked, this, &CurrenciesTab::toggleActive);
    connect(m_currencies, &QTableWidget::itemSelectionChanged, this, &CurrenciesTab::currencyChanged);
    connect(m_rates, &QTableWidget::itemSelectionChanged, this, &CurrenciesTab::rateChosen);
    connect(m_saveRate, &QPushButton::clicked, this, &CurrenciesTab::saveRate);
    connect(m_rate, &QLineEdit::returnPressed, this, &CurrenciesTab::saveRate);
    connect(m_deleteRate, &QPushButton::clicked, this, &CurrenciesTab::deleteRate);
    refresh();
}

QString CurrenciesTab::selectedCode() const
{
    const QList<QTableWidgetItem *> items = m_currencies->selectedItems();
    return items.isEmpty() ? QString() : m_currencies->item(items.first()->row(), 0)->text();
}

void CurrenciesTab::refresh()
{
    const QString keep = selectedCode();
    const QList<CurrencyRow> rows = m_services.currencies.rows();
    const Currency home = m_services.currencies.home();
    m_currencies->setRowCount(rows.size());
    int select = 0;
    for (int i = 0; i < rows.size(); ++i) {
        const CurrencyRow &r = rows.at(i);
        ui::setCell(m_currencies, i, 0, r.currency.code);
        ui::setCell(m_currencies, i, 1, r.home ? T("currencies.homeName").arg(r.currency.name) : r.currency.name);
        ui::setCell(m_currencies, i, 2, r.currency.symbol);
        ui::setCell(m_currencies, i, 3, QString::number(r.currency.decimals), true);
        ui::setCell(m_currencies, i, 4, r.cash ? T("common.yes") : T("common.no"));
        ui::setCell(m_currencies, i, 5, r.active ? T("common.active") : T("common.inactive"));
        QString latest;
        if (r.home)
            latest = QStringLiteral("1");
        else if (r.latestRateDate.isValid())
            latest = T("rates.latest").arg(formatRate(r.latestRate), home.code, toStoredDate(r.latestRateDate));
        else
            latest = T("rates.none");
        ui::setCell(m_currencies, i, 6, latest);
        if (!r.active)
            ui::greyRow(m_currencies, i);
        if (r.currency.code == keep)
            select = i;
    }
    m_currencies->resizeColumnsToContents();
    if (!rows.isEmpty())
        m_currencies->selectRow(select);
    currencyChanged();
}

void CurrenciesTab::currencyChanged()
{
    const QString code = selectedCode();
    const bool any = !code.isEmpty();
    m_edit->setEnabled(any);
    m_cash->setEnabled(any);
    m_active->setEnabled(any);
    if (any) {
        const QList<CurrencyRow> rows = m_services.currencies.rows();
        for (const CurrencyRow &r : rows) {
            if (r.currency.code != code)
                continue;
            m_cash->setText(r.cash ? T("currencies.stopCashButton") : T("currencies.takeCashButton"));
            m_active->setText(r.active ? T("common.deactivate") : T("common.activate"));
            m_active->setObjectName(r.active ? QStringLiteral("deactivateCurrency") : QStringLiteral("activateCurrency"));
            ui::applyButtonVariant(m_active);
            m_cash->setEnabled(!r.home);
            m_active->setEnabled(!r.home);
        }
    }
    showRates();
}

void CurrenciesTab::showRates()
{
    const QString code = selectedCode();
    const QString homeCode = m_services.currencies.homeCode();
    const bool canHaveRates = !code.isEmpty() && code != homeCode;
    m_ratesBox->setTitle(canHaveRates ? T("rates.titleFor").arg(code) : T("rates.title"));
    m_rateHint->setText(canHaveRates ? T("rates.hint").arg(code, homeCode) : T("rates.homeHint").arg(homeCode));
    m_rates->setRowCount(0);
    m_rateDate->setEnabled(canHaveRates);
    m_rate->setEnabled(canHaveRates);
    m_saveRate->setEnabled(canHaveRates);
    m_deleteRate->setEnabled(false);
    if (!canHaveRates)
        return;
    const QList<ExchangeRate> rates = m_services.currencies.rates(code);
    m_rates->setRowCount(rates.size());
    for (int i = 0; i < rates.size(); ++i) {
        ui::setCell(m_rates, i, 0, toStoredDate(rates.at(i).date));
        ui::setCell(m_rates, i, 1, formatRate(rates.at(i).rate), true);
    }
    m_rates->resizeColumnsToContents();
}

void CurrenciesTab::rateChosen()
{
    const QList<QTableWidgetItem *> items = m_rates->selectedItems();
    m_deleteRate->setEnabled(!items.isEmpty());
    if (items.isEmpty())
        return;
    const int row = items.first()->row();
    m_rateDate->setDate(fromStoredDate(m_rates->item(row, 0)->text()));
    m_rate->setText(m_rates->item(row, 1)->text());
}

void CurrenciesTab::addCurrency()
{
    CurrencyDialog dialog(m_services, QString(), this);
    if (dialog.exec() == QDialog::Accepted) {
        refresh();
        m_message->showOk(T("currencies.added"));
    }
}

void CurrenciesTab::editCurrency()
{
    const QString code = selectedCode();
    if (code.isEmpty())
        return;
    CurrencyDialog dialog(m_services, code, this);
    if (dialog.exec() == QDialog::Accepted) {
        refresh();
        m_message->showOk(T("common.saved"));
    }
}

void CurrenciesTab::toggleCash()
{
    const QString code = selectedCode();
    try {
        const bool cash = m_services.currencies.takesCash(code);
        m_services.currencies.setCash(code, !cash);
        refresh();
        m_message->showOk(cash ? T("currencies.cashOff").arg(code) : T("currencies.cashOn").arg(code));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void CurrenciesTab::toggleActive()
{
    const QString code = selectedCode();
    try {
        m_services.currencies.setActive(code, !m_services.currencies.isActive(code));
        refresh();
        m_message->showOk(T("common.saved"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void CurrenciesTab::saveRate()
{
    const QString code = selectedCode();
    qint64 rate = 0;
    if (!parseRate(m_rate->text(), &rate)) {
        m_message->showError(T("rates.rateInvalid"));
        ui::focusField(this, QStringLiteral("rate"));
        return;
    }
    try {
        m_services.currencies.setRate(code, m_rateDate->date(), rate);
        showRates();
        refresh();
        m_message->showOk(T("rates.saved").arg(code, toStoredDate(m_rateDate->date())));
        ui::markField(m_rate, false);
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void CurrenciesTab::deleteRate()
{
    const QString code = selectedCode();
    const QDate date = m_rateDate->date();
    if (!ui::confirm(this, T("rates.deleteConfirm").arg(code, toStoredDate(date))))
        return;
    try {
        m_services.currencies.deleteRate(code, date);
        refresh();
        m_message->showOk(T("rates.deleted"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

} // namespace sm

#include "customermoneytabs.h"

#include "csv.h"
#include "error.h"
#include "money.h"
#include "printing.h"
#include "reportview.h"
#include "services.h"
#include "stocktabs.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QComboBox>
#include <QDateEdit>
#include <QDir>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

// --- Payments ----------------------------------------------------------------------------------------------------

CustomerPaymentsTab::CustomerPaymentsTab(Services &services, ui::MessageLine *message, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
    , m_message(message)
{
    const bool admin = services.accounts.isAdmin();
    auto *formBox = new QGroupBox(T("customerPayments.newTitle"), this);
    m_method = new QComboBox(formBox);
    m_method->setObjectName(QStringLiteral("method"));
    ui::limitComboWidth(m_method);
    m_currency = new QComboBox(formBox);
    m_currency->setObjectName(QStringLiteral("currency"));
    m_currency->setProperty("plainList", true);
    m_amount = new ui::NumberEdit(2, formBox);
    m_amount->setObjectName(QStringLiteral("amount"));
    auto *amountRow = new QHBoxLayout;
    amountRow->addWidget(ui::withSuffix(m_amount, &m_amountCurrency, formBox), 1);
    amountRow->addWidget(m_currency);
    m_rate = new QLineEdit(formBox);
    m_rate->setObjectName(QStringLiteral("rate"));
    m_rate->setPlaceholderText(T("customerPayments.dayRate"));
    m_rateLabel = ui::plainLabel(T("customerPayments.rate"), formBox);
    m_date = ui::dateEdit(QStringLiteral("date"), services.clock.today(), formBox);
    m_dateLabel = ui::plainLabel(T("customerPayments.date"), formBox);
    m_reference = new QLineEdit(formBox);
    m_reference->setObjectName(QStringLiteral("reference"));
    m_note = new QLineEdit(formBox);
    m_note->setObjectName(QStringLiteral("note"));
    auto *form = new QFormLayout;
    form->setContentsMargins(0, 0, 0, 0);
    form->addRow(T("customerPayments.method"), m_method);
    form->addRow(T("customerPayments.amount"), amountRow);
    form->addRow(m_rateLabel, m_rate);
    form->addRow(m_dateLabel, m_date);
    form->addRow(T("customerPayments.reference"), m_reference);
    form->addRow(T("customerPayments.note"), m_note);
    auto *formWidget = new QWidget(formBox);
    formWidget->setLayout(form);
    formWidget->setFixedWidth(290);
    m_dateLabel->setVisible(admin);
    m_date->setVisible(admin);

    m_open = new QTableWidget(formBox);
    m_open->setObjectName(QStringLiteral("openSales"));
    ui::setUpTable(m_open, {T("customerPayments.sale"), T("customerPayments.due"), T("customerPayments.owed")});
    ui::keepOrder(m_open);
    m_preview = ui::hintLabel(QString(), formBox);
    m_preview->setObjectName(QStringLiteral("paymentPreview"));
    m_preview->setWordWrap(true);
    auto *take = ui::button(T("customerPayments.take"), QStringLiteral("takePayment"), formBox);
    auto *openBox = new QVBoxLayout;
    QLabel *payFirst = ui::hintLabel(T("customerPayments.payFirst"), formBox);
    payFirst->setWordWrap(true);
    openBox->addWidget(payFirst);
    openBox->addWidget(m_open, 1);
    auto *formColumns = new QHBoxLayout;
    formColumns->addWidget(formWidget);
    formColumns->addLayout(openBox, 1);
    auto *takeRow = new QHBoxLayout;
    takeRow->addWidget(m_preview, 1);
    takeRow->addWidget(take, 0, Qt::AlignBottom);
    auto *formLayout = new QVBoxLayout(formBox);
    formLayout->addLayout(formColumns, 1);
    formLayout->addLayout(takeRow);

    auto *listBox = new QGroupBox(T("customerPayments.listTitle"), this);
    m_payments = new QTableWidget(listBox);
    m_payments->setObjectName(QStringLiteral("payments"));
    ui::setUpTable(m_payments, {T("customerPayments.number"), T("customerPayments.date"), T("customerPayments.method"),
                                T("customerPayments.amount"), T("customerPayments.unused")});
    m_payments->setMinimumHeight(90);
    ui::setSortReload(m_payments, [this]() { showList(); });
    auto *print = ui::button(T("customerPayments.print"), QStringLiteral("print"), listBox);
    auto *pdf = ui::button(T("customerPayments.pdf"), QStringLiteral("paymentPdf"), listBox);
    m_voidReason = new QLineEdit(listBox);
    m_voidReason->setObjectName(QStringLiteral("reason"));
    m_voidReason->setPlaceholderText(T("customerPayments.voidPlaceholder"));
    m_void = ui::button(T("customerPayments.void"), QStringLiteral("voidPayment"), listBox);
    m_voidReason->setVisible(admin);
    m_void->setVisible(admin);
    auto *listButtons = new QHBoxLayout;
    listButtons->addWidget(print);
    listButtons->addWidget(pdf);
    listButtons->addStretch();
    listButtons->addWidget(m_voidReason, 1);
    listButtons->addWidget(m_void);
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addWidget(m_payments, 1);
    listLayout->addLayout(listButtons);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(formBox, 3);
    layout->addWidget(listBox, 2);

    connect(m_method, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CustomerPaymentsTab::methodChanged);
    connect(m_currency, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CustomerPaymentsTab::methodChanged);
    connect(m_amount, &ui::NumberEdit::valueEdited, this, &CustomerPaymentsTab::updatePreview);
    connect(m_amount, &QLineEdit::returnPressed, this, &CustomerPaymentsTab::takePayment);
    connect(m_rate, &QLineEdit::textChanged, this, &CustomerPaymentsTab::updatePreview);
    connect(m_date, &QDateEdit::dateChanged, this, &CustomerPaymentsTab::updatePreview);
    connect(m_open, &QTableWidget::itemChanged, this, &CustomerPaymentsTab::updatePreview);
    connect(take, &QPushButton::clicked, this, &CustomerPaymentsTab::takePayment);
    connect(print, &QPushButton::clicked, this, &CustomerPaymentsTab::printReceipt);
    connect(pdf, &QPushButton::clicked, this, &CustomerPaymentsTab::savePdf);
    connect(m_void, &QPushButton::clicked, this, &CustomerPaymentsTab::voidPayment);

    fillMethods();
}

void CustomerPaymentsTab::fillMethods()
{
    const qint64 keep = m_method->currentData().toLongLong();
    const bool blocked = m_method->blockSignals(true);
    m_method->clear();
    for (const PaymentMethod &m : m_services.money.methods(true))
        m_method->addItem(m.name, m.id);
    m_method->setCurrentIndex(qMax(0, ui::indexOfData(m_method, keep)));
    m_method->blockSignals(blocked);
    methodChanged();
}

void CustomerPaymentsTab::refresh()
{
    fillMethods();
    setCustomer(m_customerId);
}

void CustomerPaymentsTab::setCustomer(qint64 id)
{
    if (id != m_customerId) {
        m_amount->clear();
        m_rate->clear();
        m_reference->clear();
        m_note->clear();
        m_voidReason->clear();
        m_open->setRowCount(0);
    }
    m_customerId = id;
    m_date->setDate(m_services.clock.today());
    fillOpen();
    showList();
    updatePreview();
}

void CustomerPaymentsTab::methodChanged()
{
    // Cash can be paid in any currency the shop takes cash in; other methods in their own.
    const qint64 id = m_method->currentData().toLongLong();
    const QString home = m_services.currencies.homeCode();
    if (sender() != m_currency) {
        const QString keep = m_currency->currentData().toString();
        const bool blocked = m_currency->blockSignals(true);
        m_currency->clear();
        if (id != 0) {
            const PaymentMethod m = m_services.money.method(id);
            if (m.type == MethodType::Cash) {
                m_currency->addItem(home, home);
                for (const Currency &c : m_services.currencies.currencies(true)) {
                    if (c.code != home && m_services.currencies.takesCash(c.code))
                        m_currency->addItem(c.code, c.code);
                }
            } else {
                const QString code = m.currency.isEmpty() ? home : m.currency;
                m_currency->addItem(code, code);
            }
        }
        m_currency->setCurrentIndex(qMax(0, ui::indexOfData(m_currency, keep)));
        m_currency->setVisible(m_currency->count() > 1);
        m_currency->blockSignals(blocked);
    }
    const QString code = m_currency->currentData().toString();
    if (!code.isEmpty()) {
        m_amount->setDecimals(m_services.currencies.currency(code).decimals);
        m_amountCurrency->setText(code);
    }
    const bool foreign = !code.isEmpty() && code != home && m_services.accounts.isAdmin();
    m_rateLabel->setVisible(foreign);
    m_rate->setVisible(foreign);
    if (!foreign)
        m_rate->clear();
    updatePreview();
}

bool CustomerPaymentsTab::readInput(CustomerPaymentInput *in, bool quiet) const
{
    in->customerId = m_customerId;
    in->methodId = m_method->currentData().toLongLong();
    in->currency = m_currency->currentData().toString();
    if (!m_date->isHidden())
        in->date = m_date->date();
    in->reference = m_reference->text();
    in->note = m_note->text();
    for (int i = 0; i < m_open->rowCount(); ++i) {
        if (m_open->item(i, 0)->checkState() == Qt::Checked)
            in->saleIds << ui::rowId(m_open, i);
    }
    if (!m_amount->value(&in->amount, false) || in->amount <= 0) {
        if (!quiet) {
            m_message->showError(T("customerPayments.amountMissing"));
            ui::focusField(const_cast<CustomerPaymentsTab *>(this), QStringLiteral("amount"));
        }
        return false;
    }
    if (!m_rate->isHidden() && !m_rate->text().trimmed().isEmpty()
        && (!parseRate(m_rate->text(), &in->rate) || in->rate <= 0)) {
        if (!quiet) {
            m_message->showError(T("rates.rateInvalid"));
            ui::focusField(const_cast<CustomerPaymentsTab *>(this), QStringLiteral("rate"));
        }
        return false;
    }
    return true;
}

void CustomerPaymentsTab::updatePreview()
{
    CustomerPaymentInput in;
    if (m_customerId == 0 || !readInput(&in, true)) {
        m_preview->clear();
        return;
    }
    try {
        const CustomerPayment p = m_services.customerPayments.preview(in);
        const Currency home = m_services.currencies.home();
        QStringList parts;
        if (p.currency != home.code)
            parts << T("customerPayments.previewHome").arg(formatMoney(p.homeAmount, home), formatRate(p.rate));
        QStringList pays;
        for (const PaymentAllocation &a : p.allocations)
            pays << QStringLiteral("%1 (%2)").arg(a.saleNumber, formatAmount(a.amount, home.decimals));
        if (!pays.isEmpty())
            parts << T("customerPayments.previewPays").arg(pays.join(QStringLiteral(", ")));
        if (p.unused > 0)
            parts << T("customerPayments.previewCredit").arg(formatMoney(p.unused, home));
        if (p.balanceAfter > 0)
            parts << T("customerPayments.previewOwes").arg(formatMoney(p.balanceAfter, home));
        else if (p.balanceAfter < 0)
            parts << T("customerPayments.previewInCredit").arg(formatMoney(-p.balanceAfter, home));
        else
            parts << T("customerPayments.previewSettled");
        m_preview->setText(parts.join(QLatin1Char(' ')));
    } catch (const Error &e) {
        m_preview->setText(e.message());
    }
}

void CustomerPaymentsTab::fillOpen(const QList<qint64> &ticked)
{
    QList<qint64> keep = ticked;
    if (keep.isEmpty()) {
        for (int i = 0; i < m_open->rowCount(); ++i) {
            if (m_open->item(i, 0)->checkState() == Qt::Checked)
                keep << ui::rowId(m_open, i);
        }
    }
    const QList<OpenSale> open = m_customerId != 0 ? m_services.receivables.openSales(m_customerId) : QList<OpenSale>();
    const Currency home = m_services.currencies.home();
    const QDate today = m_services.clock.today();
    const bool blocked = m_open->blockSignals(true);
    m_open->setRowCount(open.size());
    for (int i = 0; i < open.size(); ++i) {
        const OpenSale &o = open.at(i);
        ui::setCell(m_open, i, 0, o.number);
        ui::setRowId(m_open, i, o.saleId);
        m_open->item(i, 0)->setFlags(m_open->item(i, 0)->flags() | Qt::ItemIsUserCheckable);
        m_open->item(i, 0)->setCheckState(keep.contains(o.saleId) ? Qt::Checked : Qt::Unchecked);
        ui::setCell(m_open, i, 1, o.dueDate.isValid() ? toStoredDate(o.dueDate) : QString());
        ui::setCell(m_open, i, 2, formatAmount(o.outstanding, home.decimals), true);
        if (o.dueDate.isValid() && o.dueDate < today)
            m_open->item(i, 1)->setForeground(ui::themeColor(QStringLiteral("danger")));
    }
    m_open->resizeColumnsToContents();
    m_open->horizontalHeader()->setStretchLastSection(true);
    m_open->blockSignals(blocked);
}

void CustomerPaymentsTab::showList()
{
    const qint64 keep = ui::selectedRowId(m_payments);
    const QList<CustomerPayment> list =
        m_customerId != 0
            ? m_services.customerPayments.payments(
                  m_customerId, QDate(), QDate(),
                  ui::listOrder(m_payments, {QStringLiteral("number"), QStringLiteral("date"), QStringLiteral("method"),
                                             QStringLiteral("amount"), QStringLiteral("unused")}))
            : QList<CustomerPayment>();
    const Currency home = m_services.currencies.home();
    m_payments->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const CustomerPayment &p = list.at(i);
        const Currency c = m_services.currencies.currency(p.currency);
        ui::setCell(m_payments, i, 0, p.number);
        ui::setRowId(m_payments, i, p.id);
        ui::setCell(m_payments, i, 1, toStoredDate(p.date));
        ui::setCell(m_payments, i, 2, p.methodName);
        QString amount = formatAmount(p.homeAmount, home.decimals);
        if (p.currency != home.code)
            amount = QStringLiteral("%1 | %2").arg(formatMoneyCode(p.amount, c), amount);
        ui::setCell(m_payments, i, 3, amount, true);
        ui::setSortValue(m_payments, i, 3, p.homeAmount);
        ui::setCell(m_payments, i, 4,
                    p.voided ? T("customerPayments.voided")
                             : (p.unused > 0 ? formatAmount(p.unused, home.decimals) : QString()),
                    true);
        if (p.voided)
            ui::greyRow(m_payments, i);
    }
    ui::setCutShort(m_payments, list.size() >= 2000);
    m_payments->resizeColumnsToContents();
    m_payments->horizontalHeader()->setStretchLastSection(true);
    ui::selectRowById(m_payments, keep);
}

void CustomerPaymentsTab::takePayment()
{
    if (m_customerId == 0) {
        m_message->showError(T("customerPayments.customerMissing"));
        return;
    }
    CustomerPaymentInput in;
    if (!readInput(&in, false))
        return;
    try {
        const qint64 id = m_services.customerPayments.pay(in);
        const CustomerPayment p = m_services.customerPayments.payment(id);
        m_amount->clear();
        m_rate->clear();
        m_reference->clear();
        m_note->clear();
        for (QWidget *w : findChildren<QWidget *>())
            ui::markField(w, false);
        m_open->setRowCount(0);
        fillOpen();
        showList();
        ui::selectRowById(m_payments, id);
        updatePreview();
        emit paymentsChanged();
        QString done = T("customerPayments.taken").arg(p.number, formatMoneyCode(p.amount, m_services.currencies.currency(p.currency)));
        if (p.unused > 0)
            done += QLatin1Char(' ') + T("customerPayments.previewCredit").arg(formatMoney(p.unused, m_services.currencies.home()));
        m_message->showOk(done);
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

qint64 CustomerPaymentsTab::chosenPayment() const
{
    const qint64 id = ui::selectedRowId(m_payments);
    if (id == 0)
        m_message->showError(T("customerPayments.choosePayment"));
    return id;
}

void CustomerPaymentsTab::printReceipt()
{
    const qint64 id = chosenPayment();
    if (id == 0)
        return;
    QString error;
    if (ui::printSlip(m_services, ui::Slip{ui::SlipKind::CustomerPayment, id}, &error))
        m_message->showOk(T("printing.printed"));
    else
        m_message->showError(error);
}

void CustomerPaymentsTab::savePdf()
{
    const qint64 id = chosenPayment();
    if (id == 0)
        return;
    const QString number = m_services.customerPayments.payment(id).number;
    const QString path = ui::askPdfPath(this, number + QStringLiteral(".pdf"));
    if (path.isEmpty())
        return;
    QString error;
    if (ui::saveSlipPdf(m_services, ui::Slip{ui::SlipKind::CustomerPayment, id}, path, &error))
        m_message->showOk(T("printing.pdfSaved").arg(QDir::toNativeSeparators(path)));
    else
        m_message->showError(error);
}

void CustomerPaymentsTab::voidPayment()
{
    const qint64 id = chosenPayment();
    if (id == 0)
        return;
    if (m_voidReason->text().trimmed().isEmpty()) {
        m_message->showError(T("customerPayments.voidReasonMissing"));
        ui::focusField(this, QStringLiteral("reason"));
        return;
    }
    try {
        const CustomerPayment p = m_services.customerPayments.payment(id);
        if (!ui::confirm(this, T("customerPayments.voidConfirm").arg(p.number)))
            return;
        m_services.customerPayments.voidPayment(id, m_voidReason->text());
        m_voidReason->clear();
        fillOpen();
        showList();
        updatePreview();
        emit paymentsChanged();
        m_message->showOk(T("customerPayments.voidDone").arg(p.number));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Store credit ------------------------------------------------------------------------------------------------

CustomerCreditTab::CustomerCreditTab(Services &services, ui::MessageLine *message, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
    , m_message(message)
{
    const bool admin = services.accounts.isAdmin();
    auto *formBox = new QGroupBox(T("customerCredit.payBackTitle"), this);
    m_method = new QComboBox(formBox);
    m_method->setObjectName(QStringLiteral("method"));
    ui::limitComboWidth(m_method);
    m_currency = new QComboBox(formBox);
    m_currency->setObjectName(QStringLiteral("currency"));
    m_currency->setProperty("plainList", true);
    m_amount = new ui::NumberEdit(2, formBox);
    m_amount->setObjectName(QStringLiteral("amount"));
    auto *amountRow = new QHBoxLayout;
    amountRow->addWidget(ui::withSuffix(m_amount, &m_amountCurrency, formBox), 1);
    amountRow->addWidget(m_currency);
    m_rate = new QLineEdit(formBox);
    m_rate->setObjectName(QStringLiteral("rate"));
    m_rate->setPlaceholderText(T("customerPayments.dayRate"));
    m_rateLabel = ui::plainLabel(T("customerPayments.rate"), formBox);
    m_date = ui::dateEdit(QStringLiteral("date"), services.clock.today(), formBox);
    m_dateLabel = ui::plainLabel(T("customerPayments.date"), formBox);
    m_reference = new QLineEdit(formBox);
    m_reference->setObjectName(QStringLiteral("reference"));
    m_note = new QLineEdit(formBox);
    m_note->setObjectName(QStringLiteral("note"));
    auto *form = new QFormLayout;
    form->setContentsMargins(0, 0, 0, 0);
    form->addRow(T("customerPayments.method"), m_method);
    form->addRow(T("customerCredit.amount"), amountRow);
    form->addRow(m_rateLabel, m_rate);
    form->addRow(m_dateLabel, m_date);
    form->addRow(T("customerPayments.reference"), m_reference);
    form->addRow(T("customerPayments.note"), m_note);
    auto *formWidget = new QWidget(formBox);
    formWidget->setLayout(form);
    formWidget->setFixedWidth(290);
    m_dateLabel->setVisible(admin);
    m_date->setVisible(admin);

    m_credit = ui::figureLabel(QString(), formBox);
    m_credit->setObjectName(QStringLiteral("credit"));
    QLabel *hint = ui::hintLabel(admin ? T("customerCredit.hint") : T("customerCredit.clerkHint"), formBox);
    hint->setWordWrap(true);
    m_preview = ui::hintLabel(QString(), formBox);
    m_preview->setObjectName(QStringLiteral("paybackPreview"));
    m_preview->setWordWrap(true);
    auto *payBackButton = ui::button(T("customerCredit.payBack"), QStringLiteral("savePayback"), formBox);
    auto *side = new QVBoxLayout;
    side->addWidget(m_credit);
    side->addWidget(hint);
    side->addWidget(m_preview);
    side->addStretch();
    side->addWidget(payBackButton, 0, Qt::AlignRight);
    auto *formColumns = new QHBoxLayout(formBox);
    formColumns->addWidget(formWidget);
    formColumns->addSpacing(12);
    formColumns->addLayout(side, 1);

    auto *listBox = new QGroupBox(T("customerCredit.listTitle"), this);
    m_paybacks = new QTableWidget(listBox);
    m_paybacks->setObjectName(QStringLiteral("paybacks"));
    ui::setUpTable(m_paybacks, {T("customerPayments.number"), T("customerPayments.date"), T("customerPayments.method"),
                                T("customerCredit.paid"), T("customerCredit.status")});
    m_paybacks->setMinimumHeight(90);
    ui::stretchColumn(m_paybacks, 4);
    auto *print = ui::button(T("customerPayments.print"), QStringLiteral("print"), listBox);
    auto *pdf = ui::button(T("customerPayments.pdf"), QStringLiteral("paybackPdf"), listBox);
    m_voidReason = new QLineEdit(listBox);
    m_voidReason->setObjectName(QStringLiteral("reason"));
    m_voidReason->setPlaceholderText(T("customerPayments.voidPlaceholder"));
    m_void = ui::button(T("customerPayments.void"), QStringLiteral("voidPayback"), listBox);
    m_voidReason->setVisible(admin);
    m_void->setVisible(admin);
    auto *listButtons = new QHBoxLayout;
    listButtons->addWidget(print);
    listButtons->addWidget(pdf);
    listButtons->addStretch();
    listButtons->addWidget(m_voidReason, 1);
    listButtons->addWidget(m_void);
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addWidget(m_paybacks, 1);
    listLayout->addLayout(listButtons);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(formBox, 3);
    layout->addWidget(listBox, 2);

    connect(m_method, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CustomerCreditTab::methodChanged);
    connect(m_currency, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &CustomerCreditTab::methodChanged);
    connect(m_amount, &QLineEdit::textChanged, this, &CustomerCreditTab::updatePreview);
    connect(m_amount, &QLineEdit::returnPressed, this, &CustomerCreditTab::payBack);
    connect(m_rate, &QLineEdit::textChanged, this, &CustomerCreditTab::updatePreview);
    connect(m_date, &QDateEdit::dateChanged, this, &CustomerCreditTab::updatePreview);
    connect(payBackButton, &QPushButton::clicked, this, &CustomerCreditTab::payBack);
    connect(print, &QPushButton::clicked, this, &CustomerCreditTab::printReceipt);
    connect(pdf, &QPushButton::clicked, this, &CustomerCreditTab::savePdf);
    connect(m_void, &QPushButton::clicked, this, &CustomerCreditTab::voidPayback);

    fillMethods();
}

void CustomerCreditTab::fillMethods()
{
    // A clerk pays back in cash (D16); an admin by any method.
    const bool admin = m_services.accounts.isAdmin();
    const qint64 keep = m_method->currentData().toLongLong();
    const bool blocked = m_method->blockSignals(true);
    m_method->clear();
    for (const PaymentMethod &m : m_services.money.methods(true)) {
        if (admin || m.type == MethodType::Cash)
            m_method->addItem(m.name, m.id);
    }
    m_method->setCurrentIndex(qMax(0, ui::indexOfData(m_method, keep)));
    m_method->blockSignals(blocked);
    methodChanged();
}

void CustomerCreditTab::refresh()
{
    fillMethods();
    setCustomer(m_customerId);
}

void CustomerCreditTab::setCustomer(qint64 id)
{
    if (id != m_customerId) {
        m_rate->clear();
        m_reference->clear();
        m_note->clear();
        m_voidReason->clear();
    }
    m_customerId = id;
    m_date->setDate(m_services.clock.today());
    showCredit();
    showList();
}

void CustomerCreditTab::showCredit()
{
    const Currency home = m_services.currencies.home();
    const qint64 credit = m_customerId != 0 ? m_services.receivables.balance(m_customerId).credit : 0;
    m_credit->setText(T("customerCredit.creditNow").arg(formatMoney(credit, home)));
    // All of it, by default, when it is paid back in the home currency.
    if (m_currency->currentData().toString() == home.code && credit > 0)
        m_amount->setValue(credit);
    else
        m_amount->clear();
    updatePreview();
}

void CustomerCreditTab::methodChanged()
{
    // Cash can be paid in any currency the shop takes cash in; other methods in their own.
    const qint64 id = m_method->currentData().toLongLong();
    const QString home = m_services.currencies.homeCode();
    if (sender() != m_currency) {
        const QString keep = m_currency->currentData().toString();
        const bool blocked = m_currency->blockSignals(true);
        m_currency->clear();
        if (id != 0) {
            const PaymentMethod m = m_services.money.method(id);
            if (m.type == MethodType::Cash) {
                m_currency->addItem(home, home);
                for (const Currency &c : m_services.currencies.currencies(true)) {
                    if (c.code != home && m_services.currencies.takesCash(c.code))
                        m_currency->addItem(c.code, c.code);
                }
            } else {
                const QString code = m.currency.isEmpty() ? home : m.currency;
                m_currency->addItem(code, code);
            }
        }
        m_currency->setCurrentIndex(qMax(0, ui::indexOfData(m_currency, keep)));
        m_currency->setVisible(m_currency->count() > 1);
        m_currency->blockSignals(blocked);
    }
    const QString code = m_currency->currentData().toString();
    if (!code.isEmpty()) {
        m_amount->setDecimals(m_services.currencies.currency(code).decimals);
        m_amountCurrency->setText(code);
    }
    const bool foreign = !code.isEmpty() && code != home && m_services.accounts.isAdmin();
    m_rateLabel->setVisible(foreign);
    m_rate->setVisible(foreign);
    if (!foreign)
        m_rate->clear();
    updatePreview();
}

bool CustomerCreditTab::readInput(PaybackInput *in, bool quiet) const
{
    in->customerId = m_customerId;
    in->methodId = m_method->currentData().toLongLong();
    in->currency = m_currency->currentData().toString();
    if (!m_date->isHidden())
        in->date = m_date->date();
    in->reference = m_reference->text();
    in->note = m_note->text();
    if (!m_amount->value(&in->amount, false) || in->amount <= 0) {
        if (!quiet) {
            m_message->showError(T("customerPayments.amountMissing"));
            ui::focusField(const_cast<CustomerCreditTab *>(this), QStringLiteral("amount"));
        }
        return false;
    }
    if (!m_rate->isHidden() && !m_rate->text().trimmed().isEmpty()
        && (!parseRate(m_rate->text(), &in->rate) || in->rate <= 0)) {
        if (!quiet) {
            m_message->showError(T("rates.rateInvalid"));
            ui::focusField(const_cast<CustomerCreditTab *>(this), QStringLiteral("rate"));
        }
        return false;
    }
    return true;
}

void CustomerCreditTab::updatePreview()
{
    PaybackInput in;
    if (m_customerId == 0 || !readInput(&in, true)) {
        m_preview->clear();
        return;
    }
    try {
        const CustomerPayback b = m_services.customerPayments.previewPayback(in);
        const Currency home = m_services.currencies.home();
        QStringList parts;
        if (b.currency != home.code)
            parts << T("customerPayments.previewHome").arg(formatMoney(b.homeAmount, home), formatRate(b.rate));
        parts << T("customerCredit.preview").arg(b.accountName, formatMoney(b.creditAfter, home));
        m_preview->setText(parts.join(QLatin1Char(' ')));
    } catch (const Error &e) {
        m_preview->setText(e.message());
    }
}

void CustomerCreditTab::showList()
{
    const qint64 keep = ui::selectedRowId(m_paybacks);
    const QList<CustomerPayback> list =
        m_customerId != 0 ? m_services.customerPayments.paybacks(m_customerId) : QList<CustomerPayback>();
    const Currency home = m_services.currencies.home();
    m_paybacks->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const CustomerPayback &b = list.at(i);
        ui::setCell(m_paybacks, i, 0, b.number);
        ui::setRowId(m_paybacks, i, b.id);
        ui::setCell(m_paybacks, i, 1, toStoredDate(b.date));
        ui::setCell(m_paybacks, i, 2, b.methodName);
        QString amount = formatAmount(b.homeAmount, home.decimals);
        if (b.currency != home.code)
            amount = QStringLiteral("%1 | %2").arg(formatMoneyCode(b.amount, m_services.currencies.currency(b.currency)),
                                                   amount);
        ui::setCell(m_paybacks, i, 3, amount, true);
        ui::setSortValue(m_paybacks, i, 3, b.homeAmount);
        ui::setCell(m_paybacks, i, 4, b.voided ? T("customerCredit.voided").arg(b.voidReason) : b.reference);
        if (b.voided)
            ui::greyRow(m_paybacks, i);
    }
    ui::selectRowById(m_paybacks, keep);
}

void CustomerCreditTab::payBack()
{
    if (m_customerId == 0) {
        m_message->showError(T("customerPayments.customerMissing"));
        return;
    }
    PaybackInput in;
    if (!readInput(&in, false))
        return;
    try {
        const CustomerPayback preview = m_services.customerPayments.previewPayback(in);
        const Currency c = m_services.currencies.currency(preview.currency);
        if (!ui::confirm(this, T("customerCredit.confirm").arg(formatMoneyCode(preview.amount, c), preview.customerName,
                                                                preview.accountName)))
            return;
        const qint64 id = m_services.customerPayments.payBack(in);
        const CustomerPayback b = m_services.customerPayments.payback(id);
        m_rate->clear();
        m_reference->clear();
        m_note->clear();
        for (QWidget *w : findChildren<QWidget *>())
            ui::markField(w, false);
        showCredit();
        showList();
        ui::selectRowById(m_paybacks, id);
        emit creditChanged();
        m_message->showOk(T("customerCredit.done").arg(b.number, formatMoneyCode(b.amount, c)));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

qint64 CustomerCreditTab::chosenPayback() const
{
    const qint64 id = ui::selectedRowId(m_paybacks);
    if (id == 0)
        m_message->showError(T("customerCredit.choosePayback"));
    return id;
}

void CustomerCreditTab::printReceipt()
{
    const qint64 id = chosenPayback();
    if (id == 0)
        return;
    QString error;
    if (ui::printSlip(m_services, ui::Slip{ui::SlipKind::CustomerPayback, id}, &error))
        m_message->showOk(T("printing.printed"));
    else
        m_message->showError(error);
}

void CustomerCreditTab::savePdf()
{
    const qint64 id = chosenPayback();
    if (id == 0)
        return;
    const QString number = m_services.customerPayments.payback(id).number;
    const QString path = ui::askPdfPath(this, number + QStringLiteral(".pdf"));
    if (path.isEmpty())
        return;
    QString error;
    if (ui::saveSlipPdf(m_services, ui::Slip{ui::SlipKind::CustomerPayback, id}, path, &error))
        m_message->showOk(T("printing.pdfSaved").arg(QDir::toNativeSeparators(path)));
    else
        m_message->showError(error);
}

void CustomerCreditTab::voidPayback()
{
    const qint64 id = chosenPayback();
    if (id == 0)
        return;
    if (m_voidReason->text().trimmed().isEmpty()) {
        m_message->showError(T("customerPayments.voidReasonMissing"));
        ui::focusField(this, QStringLiteral("reason"));
        return;
    }
    try {
        const CustomerPayback b = m_services.customerPayments.payback(id);
        if (!ui::confirm(this, T("customerCredit.voidConfirm").arg(b.number)))
            return;
        m_services.customerPayments.voidPayback(id, m_voidReason->text());
        m_voidReason->clear();
        showCredit();
        showList();
        emit creditChanged();
        m_message->showOk(T("customerCredit.voidDone").arg(b.number));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Statement ---------------------------------------------------------------------------------------------------

CustomerStatementTab::CustomerStatementTab(Services &services, ui::MessageLine *message, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
    , m_message(message)
{
    const QDate today = services.clock.today();
    m_from = ui::dateEdit(QStringLiteral("from"), QDate(today.year(), today.month(), 1).addMonths(-2), this);
    m_to = ui::dateEdit(QStringLiteral("to"), today, this);
    auto *show = ui::button(T("customerStatement.show"), QStringLiteral("showStatement"), this);
    auto *csvButton = ui::button(T("csv.save"), QStringLiteral("saveCsv"), this);
    auto *filters = new QHBoxLayout;
    filters->addWidget(ui::plainLabel(T("movements.from"), this));
    filters->addWidget(m_from);
    filters->addWidget(ui::plainLabel(T("movements.to"), this));
    filters->addWidget(m_to);
    filters->addWidget(show);
    filters->addStretch();
    auto *output = new QHBoxLayout;
    output->addStretch();
    output->addWidget(csvButton);
    ui::addPrintButtons(output, this, QStringLiteral("Statement"), services, message, [this]() {
        ReportOptions o;
        o.customerId = m_customerId;
        o.period.from = m_from->date();
        o.period.to = m_to->date();
        return m_services.reports.build(ReportId::CustomerStatement, o);
    });
    m_opening = ui::plainLabel(QString(), this);
    m_opening->setObjectName(QStringLiteral("opening"));
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("statement"));
    ui::setUpTable(m_table, {T("customerStatement.date"), T("customerStatement.document"), T("customerStatement.what"),
                             T("customerStatement.amount"), T("customerStatement.balance")});
    ui::keepOrder(m_table);
    m_closing = ui::plainLabel(QString(), this);
    m_closing->setObjectName(QStringLiteral("closing"));
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(filters);
    layout->addWidget(m_opening);
    layout->addWidget(m_table, 1);
    output->insertWidget(0, m_closing);
    layout->addLayout(output);
    layout->addWidget(ui::hintLabel(T("customerStatement.hint"), this));

    connect(show, &QPushButton::clicked, this, &CustomerStatementTab::showStatement);
    connect(csvButton, &QPushButton::clicked, this, &CustomerStatementTab::saveCsv);
}

void CustomerStatementTab::setCustomer(qint64 id)
{
    m_customerId = id;
    m_statement = CustomerStatement();
    m_table->setRowCount(0);
    m_opening->clear();
    m_closing->clear();
}

void CustomerStatementTab::refresh()
{
    if (m_customerId != 0 && m_table->rowCount() > 0)
        showStatement();
}

void CustomerStatementTab::showStatement()
{
    if (m_customerId == 0)
        return;
    if (m_from->date() > m_to->date()) {
        m_message->showError(T("supplierPage.datesBackwards"));
        ui::focusField(this, QStringLiteral("from"));
        return;
    }
    try {
        m_statement = m_services.customerPayments.statement(m_customerId, m_from->date(), m_to->date());
    } catch (const Error &e) {
        m_message->showError(e.message());
        return;
    }
    const Currency home = m_services.currencies.home();
    m_opening->setText(T("customerStatement.openingBalance").arg(toStoredDate(m_from->date()),
                                                                 formatMoney(m_statement.opening, home)));
    m_closing->setText(T("customerStatement.closingBalance").arg(toStoredDate(m_to->date()),
                                                                 formatMoney(m_statement.closing, home)));
    m_table->setRowCount(m_statement.rows.size());
    for (int i = 0; i < m_statement.rows.size(); ++i) {
        const CustomerStatementRow &r = m_statement.rows.at(i);
        ui::setCell(m_table, i, 0, toStoredDate(r.date));
        ui::setCell(m_table, i, 1, r.document);
        ui::setCell(m_table, i, 2, r.description);
        ui::setCell(m_table, i, 3, formatAmount(r.amount, home.decimals), true);
        ui::setCell(m_table, i, 4, formatAmount(r.balance, home.decimals), true);
    }
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setStretchLastSection(true);
    if (m_statement.rows.isEmpty() && m_statement.opening == 0)
        m_message->showOk(T("customerStatement.nothingInPeriod"));
    else
        m_message->clearMessage();
}

void CustomerStatementTab::saveCsv()
{
    if (m_customerId == 0)
        return;
    showStatement();
    const Customer c = m_services.customers.customer(m_customerId);
    const QString path = askCsvPath(this, QStringLiteral("statement-%1.csv").arg(toStoredDate(m_to->date())));
    if (path.isEmpty())
        return;
    const Currency home = m_services.currencies.home();
    QList<QStringList> rows;
    rows << QStringList{T("customerStatement.date"), T("customerStatement.document"), T("customerStatement.what"),
                        T("customerStatement.amount"), T("customerStatement.balance")};
    rows << QStringList{toStoredDate(m_from->date()), QString(), T("customerStatement.opening").arg(c.displayName()),
                        QString(), formatAmount(m_statement.opening, home.decimals)};
    for (const CustomerStatementRow &r : m_statement.rows)
        rows << QStringList{toStoredDate(r.date), r.document, r.description, formatAmount(r.amount, home.decimals),
                            formatAmount(r.balance, home.decimals)};
    rows << QStringList{toStoredDate(m_to->date()), QString(), T("customerStatement.closing"), QString(),
                        formatAmount(m_statement.closing, home.decimals)};
    try {
        csv::writeFile(path, rows);
        m_message->showOk(T("csv.saved").arg(QDir::toNativeSeparators(path)));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

} // namespace sm

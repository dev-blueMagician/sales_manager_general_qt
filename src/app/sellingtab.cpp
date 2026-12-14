#include "sellingtab.h"

#include "error.h"
#include "money.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPrinterInfo>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace sm {

namespace {

const int kLogoWidth = 384; // dots across an 80 mm receipt printer's logo area

QPlainTextEdit *textBox(const char *name, QWidget *parent)
{
    auto *box = new QPlainTextEdit(parent);
    box->setObjectName(QString::fromLatin1(name));
    box->setTabChangesFocus(true);
    box->setFixedHeight(48);
    return box;
}

ui::NumberEdit *mmBox(const char *name, QWidget *parent)
{
    auto *box = new ui::NumberEdit(1, parent);
    box->setObjectName(QString::fromLatin1(name));
    box->setMaximumWidth(70);
    return box;
}

void fillPrinters(QComboBox *combo, const QString &chosen)
{
    const bool blocked = combo->blockSignals(true);
    combo->clear();
    combo->addItem(T("sellingTab.defaultPrinter"), QString());
    for (const QString &name : QPrinterInfo::availablePrinterNames())
        combo->addItem(name, name);
    if (!chosen.isEmpty() && ui::indexOfData(combo, chosen) < 0)
        combo->addItem(chosen, chosen);
    combo->setCurrentIndex(qMax(0, ui::indexOfData(combo, chosen)));
    combo->blockSignals(blocked);
}

QWidget *pairRow(QWidget *parent, const QString &first, QWidget *a, const QString &second, QWidget *b)
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(a);
    if (!first.isEmpty())
        layout->addWidget(ui::plainLabel(first, row));
    layout->addSpacing(10);
    layout->addWidget(ui::plainLabel(second, row));
    layout->addWidget(b);
    layout->addStretch();
    return row;
}

} // namespace

SellingTab::SellingTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    // Receipts
    auto *receipts = new QGroupBox(T("sellingTab.receipts"), this);
    m_paper = new QComboBox(receipts);
    m_paper->setObjectName(QStringLiteral("receiptPaper"));
    m_paper->setProperty("plainList", true);
    m_paper->addItem(T("sellingTab.roll80"), int(ReceiptPaper::Roll80));
    m_paper->addItem(T("sellingTab.a5"), int(ReceiptPaper::A5));
    m_paper->addItem(T("sellingTab.a4"), int(ReceiptPaper::A4));
    m_receiptPrinter = new QComboBox(receipts);
    m_receiptPrinter->setObjectName(QStringLiteral("receiptPrinter"));
    m_receiptPrinter->setProperty("plainList", true);
    ui::limitComboWidth(m_receiptPrinter, 20);
    m_header = textBox("receiptHeader", receipts);
    m_footer = textBox("receiptFooter", receipts);
    m_policy = textBox("returnPolicy", receipts);
    m_printAfter = new QCheckBox(T("sellingTab.printAfterSale"), receipts);
    m_printAfter->setObjectName(QStringLiteral("printAfterSale"));
    m_logoState = ui::plainLabel(QString(), receipts);
    auto *chooseLogoButton = ui::button(T("sellingTab.chooseLogo"), QStringLiteral("chooseLogo"), receipts);
    auto *removeLogoButton = ui::button(T("sellingTab.removeLogo"), QStringLiteral("removeLogo"), receipts);
    auto *logoRow = new QHBoxLayout;
    logoRow->addWidget(m_logoState, 1);
    logoRow->addWidget(chooseLogoButton);
    logoRow->addWidget(removeLogoButton);
    auto *receiptForm = new QFormLayout(receipts);
    receiptForm->addRow(T("sellingTab.paper"), m_paper);
    receiptForm->addRow(T("sellingTab.printer"), m_receiptPrinter);
    receiptForm->addRow(T("sellingTab.header"), m_header);
    receiptForm->addRow(T("sellingTab.footer"), m_footer);
    receiptForm->addRow(T("sellingTab.returnPolicy"), m_policy);
    receiptForm->addRow(T("sellingTab.logo"), logoRow);
    receiptForm->addRow(QString(), m_printAfter);

    // Clerks and customers
    auto *limits = new QGroupBox(T("sellingTab.limits"), this);
    m_discountLimit = new ui::NumberEdit(2, limits);
    m_discountLimit->setObjectName(QStringLiteral("discountLimit"));
    m_discountLimit->setMaximumWidth(80);
    QLabel *percent = nullptr;
    QWidget *discountRow = ui::withSuffix(m_discountLimit, &percent, limits);
    percent->setText(T("settings.percentSuffix"));
    m_returnDays = new QSpinBox(limits);
    m_returnDays->setObjectName(QStringLiteral("returnDays"));
    m_returnDays->setRange(0, 3650);
    m_returnDays->setSuffix(T("sellingTab.daysSuffix"));
    m_belowZero = new QCheckBox(T("settings.belowZeroFreely"), limits);
    m_belowZero->setObjectName(QStringLiteral("belowZeroFreely"));
    m_terms = new QSpinBox(limits);
    m_terms->setObjectName(QStringLiteral("defaultTerms"));
    m_terms->setRange(0, 365);
    m_terms->setSuffix(T("sellingTab.daysSuffix"));
    auto *limitsForm = new QFormLayout(limits);
    limitsForm->addRow(T("settings.discountLimit"), discountRow);
    limitsForm->addRow(T("settings.returnDays"), m_returnDays);
    limitsForm->addRow(QString(), m_belowZero);
    limitsForm->addRow(T("settings.defaultTerms"), m_terms);
    // Money at the counter (FR-F1, FR-C9).
    auto *moneyBox = new QGroupBox(T("sellingTab.moneyBox"), this);
    m_clerkExpenses = new QCheckBox(T("settings.clerkExpenses"), moneyBox);
    m_clerkExpenses->setObjectName(QStringLiteral("clerkExpenses"));
    m_differenceLimit = new ui::NumberEdit(services.currencies.home().decimals, moneyBox);
    m_differenceLimit->setObjectName(QStringLiteral("differenceLimit"));
    m_differenceLimit->setMaximumWidth(90);
    QLabel *limitCurrency = nullptr;
    QWidget *differenceRow = ui::withSuffix(m_differenceLimit, &limitCurrency, moneyBox);
    limitCurrency->setText(services.currencies.homeCode());
    auto *moneyForm = new QFormLayout(moneyBox);
    moneyForm->addRow(QString(), m_clerkExpenses);
    moneyForm->addRow(T("sellingTab.differenceLimit"), differenceRow);
    m_differenceLimit->setToolTip(T("sellingTab.differenceHint"));

    // Labels
    auto *labels = new QGroupBox(T("sellingTab.labels"), this);
    m_labelKind = new QComboBox(labels);
    m_labelKind->setObjectName(QStringLiteral("labelKind"));
    m_labelKind->setProperty("plainList", true);
    m_labelKind->addItem(T("sellingTab.sheets"), true);
    m_labelKind->addItem(T("sellingTab.labelPrinter"), false);
    m_columns = new QSpinBox(labels);
    m_columns->setObjectName(QStringLiteral("labelColumns"));
    m_columns->setRange(1, 10);
    m_rows = new QSpinBox(labels);
    m_rows->setObjectName(QStringLiteral("labelRows"));
    m_rows->setRange(1, 30);
    m_marginTop = mmBox("labelMarginTop", labels);
    m_marginLeft = mmBox("labelMarginLeft", labels);
    m_gapX = mmBox("labelGapX", labels);
    m_gapY = mmBox("labelGapY", labels);
    m_labelWidth = mmBox("labelWidth", labels);
    m_labelHeight = mmBox("labelHeight", labels);
    m_labelPrinter = new QComboBox(labels);
    m_labelPrinter->setObjectName(QStringLiteral("labelPrinter"));
    m_labelPrinter->setProperty("plainList", true);
    ui::limitComboWidth(m_labelPrinter, 20);
    m_sheetBoxes = new QWidget(labels);
    auto *sheetForm = new QFormLayout(m_sheetBoxes);
    sheetForm->setContentsMargins(0, 0, 0, 0);
    sheetForm->addRow(T("sellingTab.columns"),
                      pairRow(m_sheetBoxes, QString(), m_columns, T("sellingTab.rows"), m_rows));
    sheetForm->addRow(T("sellingTab.marginTop"),
                      pairRow(m_sheetBoxes, T("sellingTab.mm"), m_marginTop, T("sellingTab.marginLeft"), m_marginLeft));
    sheetForm->addRow(T("sellingTab.gapX"),
                      pairRow(m_sheetBoxes, T("sellingTab.mm"), m_gapX, T("sellingTab.gapY"), m_gapY));
    m_printerBoxes = new QWidget(labels);
    auto *printerForm = new QFormLayout(m_printerBoxes);
    printerForm->setContentsMargins(0, 0, 0, 0);
    printerForm->addRow(T("sellingTab.labelWidth"),
                        pairRow(m_printerBoxes, T("sellingTab.mm"), m_labelWidth, T("sellingTab.labelHeight"),
                                m_labelHeight));
    auto *labelsLayout = new QFormLayout(labels);
    labelsLayout->addRow(T("sellingTab.labelKind"), m_labelKind);
    labelsLayout->addRow(m_sheetBoxes);
    labelsLayout->addRow(m_printerBoxes);
    labelsLayout->addRow(T("sellingTab.printer"), m_labelPrinter);

    auto *right = new QVBoxLayout;
    right->addWidget(limits);
    right->addWidget(labels);
    right->addStretch();
    auto *leftColumn = new QVBoxLayout;
    leftColumn->addWidget(receipts);
    leftColumn->addWidget(moneyBox);
    leftColumn->addStretch();
    auto *columns = new QHBoxLayout;
    columns->addLayout(leftColumn, 1);
    columns->addLayout(right, 1);
    auto *saveButton = ui::button(T("common.save"), QStringLiteral("save"), this);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(saveButton);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addLayout(buttons);
    layout->addWidget(m_message);

    connect(chooseLogoButton, &QPushButton::clicked, this, &SellingTab::chooseLogo);
    connect(removeLogoButton, &QPushButton::clicked, this, &SellingTab::removeLogo);
    connect(m_labelKind, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &SellingTab::labelKindChanged);
    connect(saveButton, &QPushButton::clicked, this, &SellingTab::save);
    refresh();
}

void SellingTab::refresh()
{
    const ReceiptSettings r = m_services.printSettings.receipt();
    m_paper->setCurrentIndex(qMax(0, ui::indexOfData(m_paper, int(r.paper))));
    fillPrinters(m_receiptPrinter, r.printer);
    m_header->setPlainText(r.header);
    m_footer->setPlainText(r.footer);
    m_policy->setPlainText(r.returnPolicy);
    m_printAfter->setChecked(r.printAfterSale);
    m_logo = r.logo;
    showLogoState();
    m_discountLimit->setValue(m_services.sales.clerkDiscountLimit());
    m_returnDays->setValue(m_services.returns.returnDays());
    m_belowZero->setChecked(m_services.sales.belowZeroFreely());
    m_terms->setValue(m_services.customers.defaultPaymentTerms());
    m_clerkExpenses->setChecked(m_services.expenses.clerksMayRecord());
    m_differenceLimit->setValue(m_services.dayCloses.differenceLimit());
    const LabelLayout l = m_services.printSettings.labels();
    m_labelKind->setCurrentIndex(l.sheet ? 0 : 1);
    m_columns->setValue(l.columns);
    m_rows->setValue(l.rows);
    m_marginTop->setValue(l.marginTop);
    m_marginLeft->setValue(l.marginLeft);
    m_gapX->setValue(l.gapX);
    m_gapY->setValue(l.gapY);
    m_labelWidth->setValue(l.labelWidth);
    m_labelHeight->setValue(l.labelHeight);
    fillPrinters(m_labelPrinter, l.printer);
    labelKindChanged();
}

void SellingTab::labelKindChanged()
{
    const bool sheet = m_labelKind->currentData().toBool();
    m_sheetBoxes->setVisible(sheet);
    m_printerBoxes->setVisible(!sheet);
}

void SellingTab::showLogoState()
{
    m_logoState->setText(m_logo.isEmpty() ? T("sellingTab.noLogo") : T("sellingTab.logoSet"));
}

void SellingTab::setLogo(const QImage &image)
{
    const QImage scaled = image.width() > kLogoWidth ? image.scaledToWidth(kLogoWidth, Qt::SmoothTransformation) : image;
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    scaled.save(&buffer, "PNG");
    m_logo = png;
    showLogoState();
}

void SellingTab::chooseLogo()
{
    const QString path = QFileDialog::getOpenFileName(this, T("sellingTab.chooseLogoTitle"), QString(),
                                                      T("sellingTab.imageFilter"));
    if (path.isEmpty())
        return;
    QImage image;
    if (!image.load(path)) {
        m_message->showError(T("sellingTab.logoUnreadable"));
        return;
    }
    setLogo(image);
    m_message->showWarning(T("sellingTab.logoChosen"));
}

void SellingTab::removeLogo()
{
    m_logo.clear();
    showLogoState();
}

void SellingTab::save()
{
    try {
        LabelLayout l;
        l.sheet = m_labelKind->currentData().toBool();
        l.columns = m_columns->value();
        l.rows = m_rows->value();
        qint64 v = 0;
        const auto read = [&](ui::NumberEdit *box, int *out) {
            if (!box->value(&v) || v < 0 || v > 10000)
                throw Error(T("printing.lengthInvalid"), box->objectName());
            *out = int(v);
        };
        read(m_marginTop, &l.marginTop);
        read(m_marginLeft, &l.marginLeft);
        read(m_gapX, &l.gapX);
        read(m_gapY, &l.gapY);
        read(m_labelWidth, &l.labelWidth);
        read(m_labelHeight, &l.labelHeight);
        l.printer = m_labelPrinter->currentData().toString();
        m_services.printSettings.saveLabels(l);

        qint64 limit = 0;
        if (!m_discountLimit->value(&limit))
            throw Error(T("settings.discountLimitInvalid"), QStringLiteral("discountLimit"));
        m_services.sales.setClerkDiscountLimit(limit);
        m_services.returns.setReturnDays(m_returnDays->value());
        m_services.sales.setBelowZeroFreely(m_belowZero->isChecked());
        m_services.customers.setDefaultPaymentTerms(m_terms->value());
        m_services.expenses.setClerksMayRecord(m_clerkExpenses->isChecked());
        qint64 difference = 0;
        if (!m_differenceLimit->value(&difference, false) || difference < 0)
            throw Error(T("dayClose.limitNegative"), QStringLiteral("differenceLimit"));
        m_services.dayCloses.setDifferenceLimit(difference);

        ReceiptSettings r;
        r.paper = ReceiptPaper(m_paper->currentData().toInt());
        r.printer = m_receiptPrinter->currentData().toString();
        r.header = m_header->toPlainText();
        r.footer = m_footer->toPlainText();
        r.returnPolicy = m_policy->toPlainText();
        r.printAfterSale = m_printAfter->isChecked();
        r.logo = m_logo;
        m_services.printSettings.saveReceipt(r);
        refresh();
        m_message->showOk(T("common.saved"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

} // namespace sm

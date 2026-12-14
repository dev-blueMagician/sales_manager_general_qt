#include "printsettings.h"

#include "accounts.h"
#include "audit.h"
#include "db/database.h"
#include "error.h"
#include "settings.h"
#include "texts.h"

#include <QStringList>

namespace sm {

namespace {

const int kA4Width = 2100; // tenths of a millimetre
const int kA4Height = 2970;

QString paperCode(ReceiptPaper paper)
{
    switch (paper) {
    case ReceiptPaper::A5:
        return QStringLiteral("A5");
    case ReceiptPaper::A4:
        return QStringLiteral("A4");
    case ReceiptPaper::Roll80:
        break;
    }
    return QStringLiteral("80mm");
}

ReceiptPaper paperFromCode(const QString &code)
{
    if (code == QLatin1String("A5"))
        return ReceiptPaper::A5;
    if (code == QLatin1String("A4"))
        return ReceiptPaper::A4;
    return ReceiptPaper::Roll80;
}

} // namespace

QSizeF LabelLayout::labelSizeMm() const
{
    if (!sheet)
        return QSizeF(labelWidth / 10.0, labelHeight / 10.0);
    const double width = (kA4Width - 2.0 * marginLeft - (columns - 1) * gapX) / qMax(columns, 1);
    const double height = (kA4Height - 2.0 * marginTop - (rows - 1) * gapY) / qMax(rows, 1);
    return QSizeF(width / 10.0, height / 10.0);
}

PrintSettings::PrintSettings(Database &db, SettingsService &settings, AccountService &accounts, AuditLog &audit)
    : m_db(db)
    , m_settings(settings)
    , m_accounts(accounts)
    , m_audit(audit)
{
}

ReceiptSettings PrintSettings::receipt() const
{
    ReceiptSettings r;
    r.paper = paperFromCode(m_settings.value(setting::kReceiptPaper));
    r.printer = m_settings.value(setting::kReceiptPrinter);
    r.header = m_settings.value(setting::kReceiptHeader);
    r.footer = m_settings.value(setting::kReceiptFooter);
    r.returnPolicy = m_settings.value(setting::kReturnPolicy);
    r.printAfterSale = m_settings.boolValue(setting::kPrintAfterSale, false);
    r.logo = QByteArray::fromBase64(m_settings.value(setting::kReceiptLogo).toLatin1());
    return r;
}

void PrintSettings::saveReceipt(const ReceiptSettings &receipt)
{
    m_accounts.requireAdmin();
    if (receipt.logo.size() > kMaxLogoBytes)
        throw Error(T("printing.logoTooBig"), QStringLiteral("logo"));
    Transaction tx(m_db);
    m_settings.setValue(setting::kReceiptPaper, paperCode(receipt.paper));
    m_settings.setValue(setting::kReceiptPrinter, receipt.printer.trimmed());
    m_settings.setValue(setting::kReceiptHeader, receipt.header.trimmed());
    m_settings.setValue(setting::kReceiptFooter, receipt.footer.trimmed());
    m_settings.setValue(setting::kReturnPolicy, receipt.returnPolicy.trimmed());
    m_settings.setBool(setting::kPrintAfterSale, receipt.printAfterSale);
    m_settings.setValue(setting::kReceiptLogo, QString::fromLatin1(receipt.logo.toBase64()));
    m_audit.record(QStringLiteral("settingsChanged"), T("printing.receipts"));
    tx.commit();
}

LabelLayout PrintSettings::labels() const
{
    LabelLayout l;
    const QStringList parts = m_settings.value(setting::kLabelLayout).split(QLatin1Char(';'));
    if (parts.size() == 9) {
        l.sheet = parts.at(0) != QLatin1String("printer");
        int *fields[] = {&l.columns, &l.rows, &l.marginTop, &l.marginLeft, &l.gapX, &l.gapY, &l.labelWidth,
                         &l.labelHeight};
        for (int i = 0; i < 8; ++i) {
            bool ok = false;
            const int v = parts.at(i + 1).toInt(&ok);
            if (ok)
                *fields[i] = v;
        }
    }
    l.printer = m_settings.value(setting::kLabelPrinter);
    return l;
}

void PrintSettings::saveLabels(const LabelLayout &layout)
{
    m_accounts.requireAdmin();
    if (layout.sheet) {
        if (layout.columns < 1 || layout.columns > 10)
            throw Error(T("printing.columnsInvalid"), QStringLiteral("labelColumns"));
        if (layout.rows < 1 || layout.rows > 30)
            throw Error(T("printing.rowsInvalid"), QStringLiteral("labelRows"));
        if (layout.marginTop < 0 || layout.marginLeft < 0 || layout.gapX < 0 || layout.gapY < 0)
            throw Error(T("printing.lengthInvalid"), QStringLiteral("labelMarginTop"));
        const QSizeF size = layout.labelSizeMm();
        if (size.width() * 10 < kMinLabelWidth)
            throw Error(T("printing.labelsTooNarrow"), QStringLiteral("labelColumns"));
        if (size.height() * 10 < kMinLabelHeight)
            throw Error(T("printing.labelsTooShort"), QStringLiteral("labelRows"));
    } else {
        if (layout.labelWidth < kMinLabelWidth || layout.labelWidth > kMaxLabelSide)
            throw Error(T("printing.labelWidthInvalid"), QStringLiteral("labelWidth"));
        if (layout.labelHeight < kMinLabelHeight || layout.labelHeight > kMaxLabelSide)
            throw Error(T("printing.labelHeightInvalid"), QStringLiteral("labelHeight"));
    }
    const QString value = QStringLiteral("%1;%2;%3;%4;%5;%6;%7;%8;%9")
                              .arg(layout.sheet ? QStringLiteral("sheet") : QStringLiteral("printer"))
                              .arg(layout.columns)
                              .arg(layout.rows)
                              .arg(layout.marginTop)
                              .arg(layout.marginLeft)
                              .arg(layout.gapX)
                              .arg(layout.gapY)
                              .arg(layout.labelWidth)
                              .arg(layout.labelHeight);
    Transaction tx(m_db);
    m_settings.setValue(setting::kLabelLayout, value);
    m_settings.setValue(setting::kLabelPrinter, layout.printer.trimmed());
    m_audit.record(QStringLiteral("settingsChanged"), T("printing.labels"));
    tx.commit();
}

} // namespace sm

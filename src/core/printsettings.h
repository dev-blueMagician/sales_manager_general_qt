#ifndef SM_PRINTSETTINGS_H
#define SM_PRINTSETTINGS_H

#include <QByteArray>
#include <QSizeF>
#include <QString>

namespace sm {

class AccountService;
class AuditLog;
class Database;
class SettingsService;

enum class ReceiptPaper { Roll80, A5, A4 };

// How receipts are printed (FR-S6, section 13).
struct ReceiptSettings
{
    ReceiptPaper paper = ReceiptPaper::Roll80;
    QString printer;  // empty for the default printer
    QString header;   // lines under the shop's details
    QString footer;   // lines at the end
    QString returnPolicy;
    bool printAfterSale = false;
    QByteArray logo;  // a PNG, empty for none
};

// How barcode labels are laid out (FR-G15). Lengths are in tenths of a millimetre.
struct LabelLayout
{
    bool sheet = true; // A4 label sheets; otherwise a label printer, one label a page
    QString printer;   // empty for the default printer
    int columns = 3;
    int rows = 8;
    int marginTop = 105;  // from the top edge of the sheet to the first row
    int marginLeft = 70;  // from the left edge to the first column
    int gapX = 25;        // between columns
    int gapY = 0;         // between rows
    int labelWidth = 500; // a label printer's label
    int labelHeight = 300;

    int perSheet() const { return sheet ? columns * rows : 1; }
    // The size of one label: on a sheet, what the margins (the same on both sides) and gaps leave of A4.
    QSizeF labelSizeMm() const;
};

// The receipt and label settings, kept in the settings table. Admins change them.
class PrintSettings
{
public:
    // Limits for the label layout.
    static const int kMinLabelWidth = 150;  // 15 mm
    static const int kMinLabelHeight = 100; // 10 mm
    static const int kMaxLabelSide = 2000;  // 200 mm
    static const int kMaxLogoBytes = 200 * 1024;

    PrintSettings(Database &db, SettingsService &settings, AccountService &accounts, AuditLog &audit);

    ReceiptSettings receipt() const;
    // Throws Error.
    void saveReceipt(const ReceiptSettings &receipt);

    LabelLayout labels() const;
    // Throws Error naming the box of a value that doesn't fit.
    void saveLabels(const LabelLayout &layout);

private:
    Database &m_db;
    SettingsService &m_settings;
    AccountService &m_accounts;
    AuditLog &m_audit;
};

} // namespace sm

#endif

#ifndef SM_PRINTING_H
#define SM_PRINTING_H

#include <QImage>
#include <QList>
#include <QRectF>
#include <QString>

class QPainter;
class QWidget;

namespace sm {

class Services;
struct Report;

namespace ui {

// Draws a barcode (EAN-13 or Code 128, barcode::modulesFor) filling a rectangle, with its text under the bars
// when asked. Returns false if the code can't be drawn.
bool drawBarcode(QPainter &painter, const QRectF &rect, const QString &code, bool withText);

// One barcode label (FR-G15).
struct LabelItem
{
    QString name;
    QString price; // formatted, with the currency
    QString code;  // the barcode to draw
};

// The labels for a product, `copies` times: its first barcode, or its code when it has none.
QList<LabelItem> labelsFor(Services &services, qint64 productId, int copies);

// Receipts (FR-S6) and labels go to the printer chosen in Settings > Selling, or to the default printer, or are
// saved as PDF. Each returns false and says why in *error. `startAt` skips labels already used on the first sheet.
bool printReceipt(Services &services, qint64 saleId, QString *error);
bool saveReceiptPdf(Services &services, qint64 saleId, const QString &path, QString *error);
bool printLabels(Services &services, const QList<LabelItem> &labels, int startAt, QString *error);
bool saveLabelsPdf(Services &services, const QList<LabelItem> &labels, int startAt, const QString &path,
                   QString *error);

// The other slips printed like receipts, on the receipt paper: a customer's payment, store credit paid back to a
// customer, and a day close.
enum class SlipKind { Sale, CustomerPayment, CustomerPayback, DayClose };
struct Slip
{
    SlipKind kind;
    qint64 id;
};
bool printSlip(Services &services, const Slip &slip, QString *error);
bool saveSlipPdf(Services &services, const Slip &slip, const QString &path, QString *error);
QImage slipImage(Services &services, const Slip &slip, int dpi);

// Reports, statements and purchase orders on A4 (section 12), turned to landscape when a table is too wide: to the
// default printer, or saved as PDF. The shop's name and the page number head every page.
bool printReport(Services &services, const Report &report, QString *error);
bool saveReportPdf(Services &services, const Report &report, const QString &path, QString *error);
// The pages of a report as pictures, for tests and previews.
QList<QImage> reportImages(Services &services, const Report &report, int dpi);

// Asks where to save a PDF, starting in the Documents folder. Empty if cancelled.
QString askPdfPath(QWidget *parent, const QString &suggestedName);
void setPdfPathForTests(const QString &path);

// A picture of a receipt at a resolution, for previews and tests.
QImage receiptImage(Services &services, qint64 saleId, int dpi);
// Whether a printer is installed.
bool hasPrinter();

} // namespace ui
} // namespace sm

#endif

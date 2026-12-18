#include "printing.h"

#include "barcodes.h"
#include "chartview.h"
#include "error.h"
#include "money.h"
#include "quantity.h"
#include "reports.h"
#include "services.h"
#include "texts.h"
#include "theme.h"

#include <QDir>
#include <QFileDialog>
#include <QFontMetricsF>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPrinter>
#include <QPrinterInfo>
#include <QStandardPaths>
#include <QtMath>
#include <functional>

namespace sm {
namespace ui {

namespace {

const int kPdfDpi = 300;
const double kRollWidthMm = 80.0;
const double kRollMarginMm = 4.0;
const double kSheetMarginMm = 15.0;
const double kWideReceiptMm = 120.0; // on A5 and A4 a receipt is at most this wide, centred
const double kTearOffMm = 12.0;      // paper fed past the end of a roll receipt

qreal mmToPx(const QPainter &p, double mm)
{
    return mm * p.device()->logicalDpiY() / 25.4;
}

QFont fontOf(FontStyle style, FontSize size)
{
    return themeFont(style, size);
}

// One part of a receipt, top to bottom.
struct Block
{
    enum Kind { Text, Pair, Columns, Rule, Space, Barcode, Image };
    Kind kind = Text;
    QString left;
    QString right;
    QStringList cells;
    bool bold = false;
    FontSize size = FontSize::Normal;
    Qt::Alignment align = Qt::AlignLeft;
    QImage image;
    double mm = 0; // a space's height
};

Block text(const QString &t, Qt::Alignment align = Qt::AlignLeft, bool bold = false, FontSize size = FontSize::Normal)
{
    Block b;
    b.kind = Block::Text;
    b.left = t;
    b.align = align;
    b.bold = bold;
    b.size = size;
    return b;
}

Block pair(const QString &left, const QString &right, bool bold = false, FontSize size = FontSize::Normal)
{
    Block b;
    b.kind = Block::Pair;
    b.left = left;
    b.right = right;
    b.bold = bold;
    b.size = size;
    return b;
}

Block rule()
{
    Block b;
    b.kind = Block::Rule;
    return b;
}

Block space(double mm)
{
    Block b;
    b.kind = Block::Space;
    b.mm = mm;
    return b;
}

// Lays the blocks out from top within a column of the given width, drawing them when draw is true. A block that
// would pass pageBottom starts a new page through newPage (when given). Returns where the last block ended.
qreal layOut(QPainter &p, const QList<Block> &blocks, qreal left, qreal top, qreal width, bool draw, qreal pageBottom,
             const std::function<void()> &newPage)
{
    qreal y = top;
    const qreal gap = mmToPx(p, 0.6);
    for (const Block &b : blocks) {
        const QFont font = fontOf(b.bold ? FontStyle::Heading : FontStyle::Text, b.size);
        p.setFont(font);
        qreal h = 0;
        QRectF leftRect;
        QRectF rightRect;
        QList<QRectF> cellRects;
        switch (b.kind) {
        case Block::Text:
            leftRect = p.boundingRect(QRectF(left, y, width, 1e6), int(b.align) | Qt::TextWordWrap, b.left);
            h = leftRect.height();
            break;
        case Block::Pair: {
            const qreal rightWidth = b.right.isEmpty() ? 0 : p.boundingRect(QRectF(), Qt::AlignLeft, b.right).width();
            const qreal leftWidth = qMax<qreal>(width * 0.4, width - rightWidth - mmToPx(p, 2));
            leftRect = p.boundingRect(QRectF(left, y, leftWidth, 1e6), Qt::AlignLeft | Qt::TextWordWrap, b.left);
            rightRect = QRectF(left + width - rightWidth, y, rightWidth, leftRect.height());
            h = qMax(leftRect.height(), p.boundingRect(QRectF(), Qt::AlignLeft, b.right).height());
            break;
        }
        case Block::Columns: {
            // The first cell takes what the others leave; they are right-aligned.
            const qreal other = mmToPx(p, 24);
            const qreal first = width - other * (b.cells.size() - 1);
            qreal x = left;
            for (int i = 0; i < b.cells.size(); ++i) {
                const qreal w = i == 0 ? first : other;
                const QRectF r = p.boundingRect(QRectF(x, y, w - mmToPx(p, 1), 1e6),
                                                (i == 0 ? Qt::AlignLeft : Qt::AlignRight) | Qt::TextWordWrap, b.cells.at(i));
                cellRects << QRectF(x, y, w - mmToPx(p, 1), r.height());
                h = qMax(h, r.height());
                x += w;
            }
            break;
        }
        case Block::Rule:
            h = mmToPx(p, 2.5);
            break;
        case Block::Space:
            h = mmToPx(p, b.mm);
            break;
        case Block::Barcode:
            h = mmToPx(p, 14);
            break;
        case Block::Image: {
            const qreal maxW = qMin(width, mmToPx(p, 45));
            const qreal maxH = mmToPx(p, 20);
            const QSizeF size = QSizeF(b.image.size()).scaled(maxW, maxH, Qt::KeepAspectRatio);
            h = size.height();
            leftRect = QRectF(left + (width - size.width()) / 2, y, size.width(), size.height());
            break;
        }
        }
        if (draw && newPage && y + h > pageBottom && y > top) {
            newPage();
            const qreal shift = top - y;
            y = top;
            leftRect.translate(0, shift);
            rightRect.translate(0, shift);
            for (QRectF &r : cellRects)
                r.translate(0, shift);
            p.setFont(font);
        }
        if (draw) {
            p.setPen(themeColor(QStringLiteral("ink")));
            switch (b.kind) {
            case Block::Text:
                p.drawText(QRectF(left, y, width, h), int(b.align) | Qt::TextWordWrap, b.left);
                break;
            case Block::Pair:
                p.drawText(QRectF(leftRect.left(), y, leftRect.width(), h), Qt::AlignLeft | Qt::TextWordWrap, b.left);
                p.drawText(QRectF(rightRect.left(), y, rightRect.width(), h), Qt::AlignRight | Qt::AlignTop, b.right);
                break;
            case Block::Columns:
                for (int i = 0; i < cellRects.size(); ++i)
                    p.drawText(QRectF(cellRects.at(i).left(), y, cellRects.at(i).width(), h),
                               (i == 0 ? Qt::AlignLeft : Qt::AlignRight) | Qt::TextWordWrap, b.cells.at(i));
                break;
            case Block::Rule: {
                QPen pen(themeColor(QStringLiteral("ink")));
                pen.setWidthF(mmToPx(p, 0.2));
                pen.setStyle(Qt::DashLine);
                p.setPen(pen);
                p.drawLine(QPointF(left, y + h / 2), QPointF(left + width, y + h / 2));
                break;
            }
            case Block::Barcode:
                drawBarcode(p, QRectF(left, y + mmToPx(p, 1), width, h - mmToPx(p, 1)), b.left, true);
                break;
            case Block::Image:
                p.drawImage(QRectF(leftRect.left(), y, leftRect.width(), h), b.image);
                break;
            case Block::Space:
                break;
            }
        }
        y += h + (b.kind == Block::Space || b.kind == Block::Rule ? 0 : gap);
    }
    return y;
}

QString amountIn(qint64 amount, const Currency &currency, const Currency &home)
{
    return currency.code == home.code ? formatAmount(amount, home.decimals) : formatMoneyCode(amount, currency);
}

// The top of every slip: the logo, the shop's name and details, and the receipt header.
QList<Block> shopBlocks(Services &services, const ReceiptSettings &settings)
{
    const ShopDetails shop = services.shop.details();
    QList<Block> blocks;
    if (!settings.logo.isEmpty()) {
        QImage logo;
        if (logo.loadFromData(settings.logo)) {
            Block b;
            b.kind = Block::Image;
            b.image = logo;
            blocks << b;
        }
    }
    blocks << text(services.shopName(), Qt::AlignHCenter, true, FontSize::Large);
    for (const QString &line : {shop.address, shop.phone}) {
        if (!line.trimmed().isEmpty())
            blocks << text(line.trimmed(), Qt::AlignHCenter);
    }
    if (!shop.taxNumber.trimmed().isEmpty())
        blocks << text(T("receipt.taxNumber").arg(shop.taxNumber.trimmed()), Qt::AlignHCenter);
    if (!settings.header.isEmpty())
        blocks << text(settings.header, Qt::AlignHCenter);
    blocks << rule();
    return blocks;
}

// Everything a receipt shows, for paper of this width.
QList<Block> receiptBlocks(Services &services, qint64 saleId, bool wide)
{
    const Sale s = services.sales.saleForReturn(saleId);
    const ReceiptSettings settings = services.printSettings.receipt();
    const Currency home = services.currencies.home();
    QList<Block> blocks;
    if (s.voided) {
        blocks << text(T("receipt.voided"), Qt::AlignHCenter, true, FontSize::Large);
    }
    blocks << shopBlocks(services, settings);
    blocks << pair(T("receipt.sale").arg(s.number), s.createdAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                   true);
    blocks << text(T("receipt.clerk").arg(s.clerk), Qt::AlignLeft, false, FontSize::Small);
    if (s.customerId != 0 && !s.customerName.isEmpty())
        blocks << text(T("receipt.customer").arg(s.customerName), Qt::AlignLeft, false, FontSize::Small);
    if (s.eshopId != 0)
        blocks << text(T("receipt.eshopOrder").arg(s.eshopName, s.eshopOrder), Qt::AlignLeft, false, FontSize::Small);
    if (s.delivery.id != 0) {
        const QString to = s.delivery.phone.isEmpty() ? s.delivery.address
                                                      : T("receipt.addressPhone").arg(s.delivery.address, s.delivery.phone);
        blocks << text(T("receipt.deliverTo").arg(to), Qt::AlignLeft, false, FontSize::Small);
    }
    blocks << rule();
    if (wide) {
        Block head;
        head.kind = Block::Columns;
        head.bold = true;
        head.size = FontSize::Small;
        head.cells = QStringList{T("receipt.item"), T("receipt.quantity"), T("receipt.price"), T("receipt.amount")};
        blocks << head;
    }
    for (const SaleLine &l : s.lines) {
        const QString name = l.damaged() ? T("receipt.damagedItem").arg(l.productName) : l.productName;
        const QString quantity = QStringLiteral("%1 %2").arg(formatQuantity(l.quantity), l.unitSymbol);
        if (wide) {
            Block row;
            row.kind = Block::Columns;
            row.cells = QStringList{name, quantity, formatAmount(l.price, home.decimals),
                                    formatAmount(l.lineTotal, home.decimals)};
            blocks << row;
        } else {
            blocks << text(name);
            blocks << pair(T("receipt.quantityAtPrice").arg(quantity, formatAmount(l.price, home.decimals)),
                           formatAmount(l.lineTotal, home.decimals), false, FontSize::Small);
        }
        if (l.lineDiscount > 0)
            blocks << pair(T("receipt.lineDiscount"), formatAmount(-l.lineDiscount, home.decimals), false, FontSize::Small);
    }
    blocks << rule();
    if (s.lineDiscounts + s.saleDiscount > 0 || s.deliveryFee > 0)
        blocks << pair(T("receipt.goods"), formatAmount(s.goodsTotal, home.decimals));
    if (s.lineDiscounts + s.saleDiscount > 0)
        blocks << pair(T("receipt.discounts"), formatAmount(-(s.lineDiscounts + s.saleDiscount), home.decimals));
    // FR-D7: a free delivery says so; a fee typed in another currency shows it beside the home amount.
    if (s.delivery.id != 0 && s.delivery.shopPays)
        blocks << pair(T("receipt.deliveryFee"), T("receipt.deliveryFree"));
    else if (s.deliveryFee > 0 && !s.delivery.feeCurrency.isEmpty() && s.delivery.feeCurrency != home.code)
        blocks << pair(T("receipt.deliveryFeeTyped")
                           .arg(formatMoneyCode(s.delivery.feeAmount, services.currencies.currency(s.delivery.feeCurrency))),
                       formatAmount(s.deliveryFee, home.decimals));
    else if (s.deliveryFee > 0)
        blocks << pair(T("receipt.deliveryFee"), formatAmount(s.deliveryFee, home.decimals));
    blocks << pair(T("receipt.total").arg(home.code), formatAmount(s.total, home.decimals), true, FontSize::Large);
    if (s.exchangeCredit > 0)
        blocks << pair(T("receipt.exchange"), formatAmount(-s.exchangeCredit, home.decimals));
    if (s.creditUsed > 0)
        blocks << pair(T("receipt.creditUsed"), formatAmount(-s.creditUsed, home.decimals));
    for (const SalePayment &p : s.payments) {
        const Currency c = services.currencies.currency(p.currency);
        if (p.change) {
            blocks << pair(T("receipt.change"), amountIn(p.amount, c, home), true);
        } else {
            QString label = p.methodName;
            if (p.currency != home.code)
                label = T("receipt.foreignPayment").arg(p.methodName, formatAmount(p.homeAmount, home.decimals));
            blocks << pair(label, amountIn(p.amount, c, home));
        }
    }
    if (s.rounding != 0)
        blocks << pair(T("receipt.rounding"), formatAmount(s.rounding, home.decimals), false, FontSize::Small);
    if (s.outstanding > 0 && s.delivery.id != 0 && !s.delivery.onAccount) {
        blocks << pair(T("receipt.onDelivery"), formatAmount(s.outstanding, home.decimals), true);
    } else if (s.outstanding > 0) {
        blocks << pair(T("receipt.owed"), formatAmount(s.outstanding, home.decimals), true);
        if (s.dueDate.isValid())
            blocks << text(T("receipt.dueBy").arg(toStoredDate(s.dueDate)), Qt::AlignLeft, false, FontSize::Small);
    }
    if (!s.returnNumbers.isEmpty())
        blocks << text(T("receipt.returns").arg(s.returnNumbers.join(QStringLiteral(", "))), Qt::AlignLeft, false,
                       FontSize::Small);
    blocks << rule();
    if (!settings.returnPolicy.isEmpty())
        blocks << text(settings.returnPolicy, Qt::AlignLeft, false, FontSize::Small);
    if (!settings.footer.isEmpty())
        blocks << text(settings.footer, Qt::AlignHCenter);
    blocks << space(1.5);
    Block code;
    code.kind = Block::Barcode;
    code.left = s.number;
    blocks << code;
    return blocks;
}

// A receipt for a customer's payment (FR-K4): what was paid, what it paid, and what the customer owes now.
QList<Block> paymentBlocks(Services &services, qint64 paymentId)
{
    const CustomerPayment p = services.customerPayments.payment(paymentId);
    const ReceiptSettings settings = services.printSettings.receipt();
    const Currency home = services.currencies.home();
    QList<Block> blocks;
    if (p.voided)
        blocks << text(T("receipt.voided"), Qt::AlignHCenter, true, FontSize::Large);
    blocks << shopBlocks(services, settings);
    blocks << pair(T("receipt.payment").arg(p.number), p.createdAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                   true);
    if (p.date != p.createdAt.toLocalTime().date())
        blocks << text(T("receipt.paidOn").arg(toStoredDate(p.date)), Qt::AlignLeft, false, FontSize::Small);
    blocks << text(T("receipt.clerk").arg(p.clerk), Qt::AlignLeft, false, FontSize::Small);
    blocks << text(T("receipt.customer").arg(p.customerName), Qt::AlignLeft, false, FontSize::Small);
    blocks << rule();
    const Currency c = services.currencies.currency(p.currency);
    QString label = p.methodName;
    if (p.currency != home.code)
        label = T("receipt.foreignPayment").arg(p.methodName, formatAmount(p.homeAmount, home.decimals));
    blocks << pair(label, amountIn(p.amount, c, home), true, FontSize::Large);
    if (!p.reference.isEmpty())
        blocks << text(T("receipt.reference").arg(p.reference), Qt::AlignLeft, false, FontSize::Small);
    if (!p.allocations.isEmpty()) {
        blocks << text(T("receipt.pays"), Qt::AlignLeft, true);
        for (const PaymentAllocation &a : p.allocations)
            blocks << pair(T("receipt.sale").arg(a.saleNumber), formatAmount(a.amount, home.decimals), false, FontSize::Small);
    }
    if (p.unused > 0)
        blocks << pair(T("receipt.creditKept"), formatAmount(p.unused, home.decimals));
    blocks << rule();
    const CustomerBalance b = services.receivables.balance(p.customerId);
    if (b.balance() > 0)
        blocks << pair(T("receipt.owedNow"), formatAmount(b.balance(), home.decimals), true);
    else if (b.balance() < 0)
        blocks << pair(T("receipt.creditNow"), formatAmount(-b.balance(), home.decimals), true);
    else
        blocks << text(T("receipt.nothingOwed"), Qt::AlignLeft, true);
    if (!settings.footer.isEmpty())
        blocks << text(settings.footer, Qt::AlignHCenter);
    return blocks;
}

// A receipt for store credit paid back to a customer (FR-K5): what was paid, and the credit left.
QList<Block> paybackBlocks(Services &services, qint64 paybackId)
{
    const CustomerPayback p = services.customerPayments.payback(paybackId);
    const ReceiptSettings settings = services.printSettings.receipt();
    const Currency home = services.currencies.home();
    QList<Block> blocks;
    if (p.voided)
        blocks << text(T("receipt.voided"), Qt::AlignHCenter, true, FontSize::Large);
    blocks << shopBlocks(services, settings);
    blocks << pair(T("receipt.payback").arg(p.number), p.createdAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")),
                   true);
    if (p.date != p.createdAt.toLocalTime().date())
        blocks << text(T("receipt.paidOn").arg(toStoredDate(p.date)), Qt::AlignLeft, false, FontSize::Small);
    blocks << text(T("receipt.clerk").arg(p.clerk), Qt::AlignLeft, false, FontSize::Small);
    blocks << text(T("receipt.customer").arg(p.customerName), Qt::AlignLeft, false, FontSize::Small);
    blocks << rule();
    const Currency c = services.currencies.currency(p.currency);
    QString label = p.methodName;
    if (p.currency != home.code)
        label = T("receipt.foreignPayment").arg(p.methodName, formatAmount(p.homeAmount, home.decimals));
    blocks << pair(label, amountIn(p.amount, c, home), true, FontSize::Large);
    if (!p.reference.isEmpty())
        blocks << text(T("receipt.reference").arg(p.reference), Qt::AlignLeft, false, FontSize::Small);
    blocks << rule();
    const CustomerBalance b = services.receivables.balance(p.customerId);
    blocks << pair(T("receipt.creditLeft"), formatAmount(b.credit, home.decimals), true);
    if (b.owed > 0)
        blocks << pair(T("receipt.owedNow"), formatAmount(b.owed, home.decimals));
    blocks << space(1.5);
    blocks << text(T("receipt.signature"), Qt::AlignLeft, false, FontSize::Small);
    if (!settings.footer.isEmpty())
        blocks << text(settings.footer, Qt::AlignHCenter);
    return blocks;
}

// A day close slip (FR-C9): the day's takings and each drawer's count.
QList<Block> dayCloseBlocks(Services &services, qint64 closeId)
{
    const DayClose d = services.dayCloses.dayClose(closeId);
    const Currency home = services.currencies.home();
    QList<Block> blocks;
    blocks << text(services.shopName(), Qt::AlignHCenter, true, FontSize::Large);
    blocks << text(T("receipt.dayClose").arg(toStoredDate(d.date)), Qt::AlignHCenter, true);
    blocks << text(T("receipt.closedAt").arg(d.createdAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")), d.clerk),
                   Qt::AlignLeft, false, FontSize::Small);
    if (!d.approvedBy.isEmpty())
        blocks << text(T("receipt.approvedBy").arg(d.approvedBy), Qt::AlignLeft, false, FontSize::Small);
    blocks << rule();
    blocks << text(T("receipt.takings"), Qt::AlignLeft, true);
    for (const Taking &t : d.takings) {
        const Currency c = services.currencies.currency(t.currency);
        const QString label = t.currency == home.code ? t.methodName : QStringLiteral("%1 (%2)").arg(t.methodName, t.currency);
        blocks << pair(label, amountIn(t.amount, c, home));
    }
    if (d.takings.isEmpty())
        blocks << text(T("receipt.noTakings"), Qt::AlignLeft, false, FontSize::Small);
    blocks << pair(T("receipt.takingsTotal").arg(home.code), formatAmount(d.takingsTotal, home.decimals), true);
    blocks << rule();
    for (const DrawerCount &c : d.drawers) {
        const Currency currency = services.currencies.currency(c.currency);
        blocks << text(c.accountName, Qt::AlignLeft, true);
        blocks << pair(T("receipt.expected"), formatAmount(c.expected, currency.decimals), false, FontSize::Small);
        blocks << pair(T("receipt.counted"), formatAmount(c.counted, currency.decimals), false, FontSize::Small);
        blocks << pair(T("receipt.difference"), formatAmount(c.difference, currency.decimals), c.difference != 0,
                       FontSize::Small);
    }
    if (!d.note.isEmpty()) {
        blocks << rule();
        blocks << text(d.note, Qt::AlignLeft, false, FontSize::Small);
    }
    blocks << space(1.5);
    return blocks;
}

QList<Block> slipBlocks(Services &services, const Slip &slip, bool wide)
{
    switch (slip.kind) {
    case SlipKind::CustomerPayment:
        return paymentBlocks(services, slip.id);
    case SlipKind::CustomerPayback:
        return paybackBlocks(services, slip.id);
    case SlipKind::DayClose:
        return dayCloseBlocks(services, slip.id);
    case SlipKind::Sale:
        break;
    }
    return receiptBlocks(services, slip.id, wide);
}

QString slipTitle(Services &services, const Slip &slip)
{
    switch (slip.kind) {
    case SlipKind::CustomerPayment:
        return services.customerPayments.payment(slip.id).number;
    case SlipKind::CustomerPayback:
        return services.customerPayments.payback(slip.id).number;
    case SlipKind::DayClose:
        return T("receipt.dayClose").arg(toStoredDate(services.dayCloses.dayClose(slip.id).date));
    case SlipKind::Sale:
        break;
    }
    return services.sales.saleForReturn(slip.id).number;
}

// The column a receipt takes on its paper, in millimetres: left edge and width.
void receiptColumn(ReceiptPaper paper, double *left, double *width, double *pageWidth, double *pageHeight)
{
    switch (paper) {
    case ReceiptPaper::Roll80:
        *pageWidth = kRollWidthMm;
        *pageHeight = 0; // as long as the receipt
        break;
    case ReceiptPaper::A5:
        *pageWidth = 148;
        *pageHeight = 210;
        break;
    case ReceiptPaper::A4:
        *pageWidth = 210;
        *pageHeight = 297;
        break;
    }
    const double margin = paper == ReceiptPaper::Roll80 ? kRollMarginMm : kSheetMarginMm;
    *width = qMin(*pageWidth - 2 * margin, paper == ReceiptPaper::Roll80 ? 1000.0 : kWideReceiptMm);
    *left = (*pageWidth - *width) / 2;
}

// How long a roll receipt is, in millimetres, measured at a resolution.
double receiptLengthMm(const QList<Block> &blocks, double widthMm, int dpi)
{
    QImage probe(8, 8, QImage::Format_RGB32);
    probe.setDotsPerMeterX(qRound(dpi / 0.0254));
    probe.setDotsPerMeterY(qRound(dpi / 0.0254));
    QPainter p(&probe);
    const qreal top = mmToPx(p, kRollMarginMm);
    const qreal end = layOut(p, blocks, 0, top, mmToPx(p, widthMm), false, 0, nullptr);
    return end * 25.4 / dpi + kRollMarginMm + kTearOffMm;
}

// Paints a receipt on a device that is already set to its page size.
void paintReceipt(QPainter &p, const QList<Block> &blocks, ReceiptPaper paper, const std::function<void()> &newPage)
{
    double left = 0;
    double width = 0;
    double pageWidth = 0;
    double pageHeight = 0;
    receiptColumn(paper, &left, &width, &pageWidth, &pageHeight);
    const double margin = paper == ReceiptPaper::Roll80 ? kRollMarginMm : kSheetMarginMm;
    const qreal bottom = pageHeight > 0 ? mmToPx(p, pageHeight - margin) : 1e9;
    layOut(p, blocks, mmToPx(p, left), mmToPx(p, margin), mmToPx(p, width), true, bottom, newPage);
}

QPageSize receiptPageSize(ReceiptPaper paper, const QList<Block> &blocks, int dpi)
{
    if (paper == ReceiptPaper::A5)
        return QPageSize(QPageSize::A5);
    if (paper == ReceiptPaper::A4)
        return QPageSize(QPageSize::A4);
    double left = 0;
    double width = 0;
    double pageWidth = 0;
    double pageHeight = 0;
    receiptColumn(paper, &left, &width, &pageWidth, &pageHeight);
    return QPageSize(QSizeF(kRollWidthMm, receiptLengthMm(blocks, width, dpi)), QPageSize::Millimeter,
                     QString(), QPageSize::ExactMatch);
}

// Sets up a printer by its name (empty for the default). Returns false with the reason.
bool setUpPrinter(QPrinter &printer, const QString &name, QString *error)
{
    if (QPrinterInfo::availablePrinterNames().isEmpty()) {
        *error = T("printing.noPrinter");
        return false;
    }
    if (!name.isEmpty()) {
        if (!QPrinterInfo::availablePrinterNames().contains(name)) {
            *error = T("printing.printerMissing").arg(name);
            return false;
        }
        printer.setPrinterName(name);
    }
    if (!printer.isValid()) {
        *error = T("printing.noPrinter");
        return false;
    }
    printer.setFullPage(true);
    return true;
}

// Where each label goes: the rectangle of label i (counting from the first on the sheet) in millimetres.
QRectF labelRectMm(const LabelLayout &layout, int i)
{
    const QSizeF size = layout.labelSizeMm();
    if (!layout.sheet)
        return QRectF(QPointF(0, 0), size);
    const int column = i % layout.columns;
    const int row = (i / layout.columns) % layout.rows;
    return QRectF(layout.marginLeft / 10.0 + column * (size.width() + layout.gapX / 10.0),
                  layout.marginTop / 10.0 + row * (size.height() + layout.gapY / 10.0), size.width(), size.height());
}

void paintLabel(QPainter &p, const QRectF &rect, const LabelItem &item)
{
    const qreal pad = mmToPx(p, 1.5);
    const QRectF inner = rect.adjusted(pad, pad, -pad, -pad);
    p.setPen(themeColor(QStringLiteral("ink")));
    p.setFont(fontOf(FontStyle::Text, FontSize::Small));
    const QFontMetricsF small(p.font(), p.device());
    // The name on up to two lines, then the price, then the barcode in what is left.
    const QRectF nameRect(inner.left(), inner.top(), inner.width(), qMin(inner.height() / 3, small.lineSpacing() * 2));
    p.drawText(nameRect, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, item.name);
    p.setFont(fontOf(FontStyle::Heading, FontSize::Normal));
    const QFontMetricsF big(p.font(), p.device());
    const QRectF priceRect(inner.left(), nameRect.bottom(), inner.width(), big.lineSpacing());
    p.drawText(priceRect, Qt::AlignLeft | Qt::AlignVCenter, item.price);
    const QRectF codeRect(inner.left(), priceRect.bottom() + mmToPx(p, 0.5), inner.width(),
                          inner.bottom() - priceRect.bottom() - mmToPx(p, 0.5));
    if (codeRect.height() > mmToPx(p, 4))
        drawBarcode(p, codeRect, item.code, codeRect.height() > mmToPx(p, 9));
}

// Paints labels onto pages; newPage moves to the next page.
void paintLabels(QPainter &p, const LabelLayout &layout, const QList<LabelItem> &labels, int startAt,
                 const std::function<void()> &newPage)
{
    const int perPage = layout.perSheet();
    int slot = layout.sheet ? qBound(0, startAt, perPage - 1) : 0;
    for (int i = 0; i < labels.size(); ++i) {
        if (i > 0 && slot % perPage == 0)
            newPage();
        const QRectF mm = labelRectMm(layout, slot % perPage);
        paintLabel(p, QRectF(mmToPx(p, mm.left()), mmToPx(p, mm.top()), mmToPx(p, mm.width()), mmToPx(p, mm.height())),
                   labels.at(i));
        ++slot;
    }
}

QPageSize labelPageSize(const LabelLayout &layout)
{
    if (layout.sheet)
        return QPageSize(QPageSize::A4);
    return QPageSize(layout.labelSizeMm(), QPageSize::Millimeter, QString(), QPageSize::ExactMatch);
}

} // namespace

bool drawBarcode(QPainter &painter, const QRectF &rect, const QString &code, bool withText)
{
    const QString modules = barcode::modulesFor(code);
    if (modules.isEmpty() || rect.width() <= 0 || rect.height() <= 0)
        return false;
    const int quiet = 10;
    qreal module = rect.width() / (modules.size() + 2 * quiet);
    // Whole device pixels keep the bars even on a printer.
    if (module >= 1)
        module = qFloor(module);
    qreal textHeight = 0;
    if (withText) {
        painter.setFont(themeFont(FontStyle::Text, FontSize::Small));
        textHeight = QFontMetricsF(painter.font(), painter.device()).height();
    }
    const qreal barsHeight = rect.height() - textHeight;
    if (barsHeight <= 0)
        return false;
    const qreal width = module * modules.size();
    qreal x = rect.left() + (rect.width() - width) / 2;
    painter.save();
    painter.setPen(Qt::NoPen);
    painter.setBrush(themeColor(QStringLiteral("ink")));
    int i = 0;
    while (i < modules.size()) {
        if (modules.at(i) == QLatin1Char('1')) {
            int run = 1;
            while (i + run < modules.size() && modules.at(i + run) == QLatin1Char('1'))
                ++run;
            painter.drawRect(QRectF(x + i * module, rect.top(), run * module, barsHeight));
            i += run;
        } else {
            ++i;
        }
    }
    painter.restore();
    if (withText) {
        painter.setPen(themeColor(QStringLiteral("ink")));
        painter.drawText(QRectF(rect.left(), rect.top() + barsHeight, rect.width(), textHeight), Qt::AlignCenter, code);
    }
    return true;
}

QList<LabelItem> labelsFor(Services &services, qint64 productId, int copies)
{
    QList<LabelItem> list;
    const Product p = services.products.product(productId);
    LabelItem item;
    item.name = p.name;
    item.price = formatMoney(p.sellingPrice, services.currencies.home());
    item.code = p.barcodes.isEmpty() ? p.code : p.barcodes.first();
    for (int i = 0; i < copies; ++i)
        list << item;
    return list;
}

bool printSlip(Services &services, const Slip &slip, QString *error)
{
    try {
        const ReceiptSettings settings = services.printSettings.receipt();
        QPrinter printer(QPrinter::HighResolution);
        if (!setUpPrinter(printer, settings.printer, error))
            return false;
        const bool wide = settings.paper != ReceiptPaper::Roll80;
        const QList<Block> blocks = slipBlocks(services, slip, wide);
        printer.setPageSize(receiptPageSize(settings.paper, blocks, printer.resolution()));
        printer.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);
        printer.setDocName(slipTitle(services, slip));
        QPainter p;
        if (!p.begin(&printer)) {
            *error = T("printing.printFailed");
            return false;
        }
        paintReceipt(p, blocks, settings.paper, [&printer]() { printer.newPage(); });
        p.end();
        return true;
    } catch (const Error &e) {
        *error = e.message();
        return false;
    }
}

bool saveSlipPdf(Services &services, const Slip &slip, const QString &path, QString *error)
{
    try {
        const ReceiptSettings settings = services.printSettings.receipt();
        const bool wide = settings.paper != ReceiptPaper::Roll80;
        const QList<Block> blocks = slipBlocks(services, slip, wide);
        QPdfWriter pdf(path);
        pdf.setResolution(kPdfDpi);
        pdf.setPageSize(receiptPageSize(settings.paper, blocks, kPdfDpi));
        pdf.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);
        pdf.setTitle(slipTitle(services, slip));
        QPainter p;
        if (!p.begin(&pdf)) {
            *error = T("printing.pdfFailed").arg(path);
            return false;
        }
        paintReceipt(p, blocks, settings.paper, [&pdf]() { pdf.newPage(); });
        p.end();
        return true;
    } catch (const Error &e) {
        *error = e.message();
        return false;
    }
}

QImage slipImage(Services &services, const Slip &slip, int dpi)
{
    const QList<Block> blocks = slipBlocks(services, slip, false);
    double left = 0;
    double width = 0;
    double pageWidth = 0;
    double pageHeight = 0;
    receiptColumn(ReceiptPaper::Roll80, &left, &width, &pageWidth, &pageHeight);
    const double length = receiptLengthMm(blocks, width, dpi);
    QImage image(qRound(kRollWidthMm * dpi / 25.4), qRound(length * dpi / 25.4), QImage::Format_RGB32);
    image.setDotsPerMeterX(qRound(dpi / 0.0254));
    image.setDotsPerMeterY(qRound(dpi / 0.0254));
    image.fill(themeColor(QStringLiteral("paper")));
    QPainter p(&image);
    paintReceipt(p, blocks, ReceiptPaper::Roll80, nullptr);
    return image;
}

bool printReceipt(Services &services, qint64 saleId, QString *error)
{
    return printSlip(services, Slip{SlipKind::Sale, saleId}, error);
}

bool saveReceiptPdf(Services &services, qint64 saleId, const QString &path, QString *error)
{
    return saveSlipPdf(services, Slip{SlipKind::Sale, saleId}, path, error);
}

QImage receiptImage(Services &services, qint64 saleId, int dpi)
{
    return slipImage(services, Slip{SlipKind::Sale, saleId}, dpi);
}

bool printLabels(Services &services, const QList<LabelItem> &labels, int startAt, QString *error)
{
    if (labels.isEmpty()) {
        *error = T("labels.nothingToPrint");
        return false;
    }
    const LabelLayout layout = services.printSettings.labels();
    QPrinter printer(QPrinter::HighResolution);
    if (!setUpPrinter(printer, layout.printer, error))
        return false;
    printer.setPageSize(labelPageSize(layout));
    printer.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);
    printer.setDocName(T("printing.labels"));
    QPainter p;
    if (!p.begin(&printer)) {
        *error = T("printing.printFailed");
        return false;
    }
    paintLabels(p, layout, labels, startAt, [&printer]() { printer.newPage(); });
    p.end();
    return true;
}

bool saveLabelsPdf(Services &services, const QList<LabelItem> &labels, int startAt, const QString &path,
                   QString *error)
{
    if (labels.isEmpty()) {
        *error = T("labels.nothingToPrint");
        return false;
    }
    const LabelLayout layout = services.printSettings.labels();
    QPdfWriter pdf(path);
    pdf.setResolution(kPdfDpi);
    pdf.setPageSize(labelPageSize(layout));
    pdf.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);
    pdf.setTitle(T("printing.labels"));
    QPainter p;
    if (!p.begin(&pdf)) {
        *error = T("printing.pdfFailed").arg(path);
        return false;
    }
    paintLabels(p, layout, labels, startAt, [&pdf]() { pdf.newPage(); });
    p.end();
    return true;
}

// --- Reports -----------------------------------------------------------------------------------------------------

namespace {

const double kReportMarginMm = 14.0;
const double kChartHeightMm = 78.0;
const double kCellPaddingMm = 1.6;
const int kMeasureDpi = 300;

QFont cellFont(bool total)
{
    return themeFont(total ? FontStyle::Heading : FontStyle::Text, FontSize::Small);
}

// A text's width in millimetres in a font.
double textWidthMm(const QFont &font, const QString &text)
{
    static QImage device = []() {
        QImage image(1, 1, QImage::Format_RGB32);
        image.setDotsPerMeterX(qRound(kMeasureDpi / 0.0254));
        image.setDotsPerMeterY(qRound(kMeasureDpi / 0.0254));
        return image;
    }();
    return QFontMetricsF(font, &device).horizontalAdvance(text) * 25.4 / kMeasureDpi;
}

// Each column's natural width in millimetres: its widest cell or heading.
QList<double> naturalWidths(const ReportTable &table)
{
    QList<double> widths;
    const QFont header = themeFont(FontStyle::Heading, FontSize::Small);
    for (int c = 0; c < table.columns.size(); ++c) {
        double w = textWidthMm(header, table.columns.at(c));
        for (int r = 0; r < table.rows.size(); ++r) {
            if (c < table.rows.at(r).size())
                w = qMax(w, textWidthMm(cellFont(table.isTotal(r)), cellText(table.rows.at(r).at(c))));
        }
        widths << w + 2 * kCellPaddingMm;
    }
    return widths;
}

double sum(const QList<double> &values)
{
    double total = 0;
    for (double v : values)
        total += v;
    return total;
}

// A report laid out on A4 pages: landscape when a table is wider than a portrait page.
class ReportLayout
{
public:
    ReportLayout(Services &services, const Report &report)
        : m_services(services)
        , m_report(report)
    {
        // Measured finely; a coarse device draws small text a little wider, which the tables then absorb.
        const double portrait = 210.0 - 2 * kReportMarginMm;
        for (const ReportTable &t : report.tables) {
            if (sum(naturalWidths(t)) > portrait)
                m_landscape = true;
        }
    }

    bool landscape() const { return m_landscape; }
    QPageLayout::Orientation orientation() const { return m_landscape ? QPageLayout::Landscape : QPageLayout::Portrait; }
    QSizeF pageMm() const { return m_landscape ? QSizeF(297, 210) : QSizeF(210, 297); }

    void paint(QPainter &p, const std::function<void()> &newPage)
    {
        m_painter = &p;
        m_newPage = newPage;
        m_page = 1;
        m_left = mmToPx(p, kReportMarginMm);
        m_width = mmToPx(p, pageMm().width() - 2 * kReportMarginMm);
        m_bottom = mmToPx(p, pageMm().height() - kReportMarginMm);
        startPage();

        // The title, the period and who it is for.
        line(m_report.title, themeFont(FontStyle::Heading, FontSize::Large), QStringLiteral("heading"));
        if (!m_report.subtitle.isEmpty())
            line(m_report.subtitle, themeFont(FontStyle::Text, FontSize::Normal), QStringLiteral("muted"));
        for (const QString &h : m_report.header)
            line(h, themeFont(FontStyle::Text, FontSize::Normal), QStringLiteral("text"));
        m_y += mmToPx(p, 4);

        if (!m_report.chart.isEmpty()) {
            const qreal height = mmToPx(p, kChartHeightMm);
            room(height);
            drawChart(p, QRectF(m_left, m_y, m_width, height), m_report.chart);
            m_y += height + mmToPx(p, 6);
        }
        for (const ReportTable &t : m_report.tables)
            table(t);
        for (const QString &n : m_report.notes)
            paragraph(n);
    }

private:
    qreal rowHeight(const QFont &font) const
    {
        return QFontMetricsF(font, m_painter->device()).height() * 1.45;
    }

    // The shop's name and the page number at the top of each page.
    void startPage()
    {
        QPainter &p = *m_painter;
        const QFont font = themeFont(FontStyle::Text, FontSize::Small);
        const qreal h = QFontMetricsF(font, p.device()).height();
        m_y = mmToPx(p, kReportMarginMm);
        p.setFont(font);
        p.setPen(themeColor(QStringLiteral("muted")));
        p.drawText(QRectF(m_left, m_y, m_width, h), Qt::AlignLeft | Qt::AlignVCenter, m_services.shopName());
        p.drawText(QRectF(m_left, m_y, m_width, h), Qt::AlignRight | Qt::AlignVCenter,
                   T("printing.page").arg(m_page));
        m_y += h + mmToPx(p, 1);
        p.setPen(QPen(themeColor(QStringLiteral("border")), mmToPx(p, 0.2)));
        p.drawLine(QPointF(m_left, m_y), QPointF(m_left + m_width, m_y));
        m_y += mmToPx(p, 4);
    }

    void nextPage()
    {
        if (m_newPage)
            m_newPage();
        ++m_page;
        startPage();
    }

    // Starts a new page unless this much room is left on this one.
    void room(qreal height)
    {
        if (m_y + height > m_bottom && m_y > mmToPx(*m_painter, kReportMarginMm + 12))
            nextPage();
    }

    void line(const QString &text, const QFont &font, const QString &color)
    {
        QPainter &p = *m_painter;
        const qreal h = QFontMetricsF(font, p.device()).height() * 1.2;
        room(h);
        p.setFont(font);
        p.setPen(themeColor(color));
        p.drawText(QRectF(m_left, m_y, m_width, h), Qt::AlignLeft | Qt::AlignVCenter, text);
        m_y += h;
    }

    void paragraph(const QString &text)
    {
        QPainter &p = *m_painter;
        const QFont font = themeFont(FontStyle::Text, FontSize::Small);
        p.setFont(font);
        const QRectF bounds = p.boundingRect(QRectF(m_left, 0, m_width, 10000), Qt::TextWordWrap, text);
        room(bounds.height());
        p.setPen(themeColor(QStringLiteral("muted")));
        p.drawText(QRectF(m_left, m_y, m_width, bounds.height()), Qt::TextWordWrap, text);
        m_y += bounds.height() + mmToPx(p, 1.5);
    }

    void headerRow(const ReportTable &t, const QList<qreal> &widths, qreal height)
    {
        QPainter &p = *m_painter;
        p.fillRect(QRectF(m_left, m_y, m_width, height), themeColor(QStringLiteral("tableHeader")));
        p.setFont(themeFont(FontStyle::Heading, FontSize::Small));
        p.setPen(themeColor(QStringLiteral("heading")));
        const qreal pad = mmToPx(p, kCellPaddingMm);
        qreal x = m_left;
        for (int c = 0; c < t.columns.size(); ++c) {
            const QRectF cell(x + pad, m_y, widths.at(c) - 2 * pad, height);
            const QString text = QFontMetricsF(p.font(), p.device()).elidedText(t.columns.at(c), Qt::ElideRight, cell.width());
            p.drawText(cell, (t.isNumberColumn(c) ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter, text);
            x += widths.at(c);
        }
        m_y += height;
    }

    // Each column's natural width on this device (small text is wider on a coarse one): its widest cell or heading.
    QList<qreal> naturalWidthsPx(const ReportTable &t) const
    {
        QPainter &p = *m_painter;
        const QFontMetricsF header(themeFont(FontStyle::Heading, FontSize::Small), p.device());
        const QFontMetricsF plain(cellFont(false), p.device());
        const QFontMetricsF bold(cellFont(true), p.device());
        const qreal extra = mmToPx(p, 2 * kCellPaddingMm + 0.5);
        QList<qreal> widths;
        for (int c = 0; c < t.columns.size(); ++c) {
            qreal w = header.horizontalAdvance(t.columns.at(c));
            for (int r = 0; r < t.rows.size(); ++r) {
                if (c < t.rows.at(r).size())
                    w = qMax(w, (t.isTotal(r) ? bold : plain).horizontalAdvance(cellText(t.rows.at(r).at(c))));
            }
            widths << w + extra;
        }
        return widths;
    }

    void table(const ReportTable &t)
    {
        QPainter &p = *m_painter;
        // The columns at their natural widths, made narrower all alike when they don't fit.
        QList<qreal> widths = naturalWidthsPx(t);
        qreal natural = 0;
        for (qreal w : widths)
            natural += w;
        if (natural > m_width) {
            for (qreal &w : widths)
                w = w * m_width / natural;
        }
        const qreal height = rowHeight(cellFont(true));
        const QFont titleFont = themeFont(FontStyle::Heading, FontSize::Normal);
        const qreal titleHeight = t.title.isEmpty() ? 0 : QFontMetricsF(titleFont, p.device()).height() * 1.4;
        room(titleHeight + 3 * height);
        if (!t.title.isEmpty()) {
            p.setFont(titleFont);
            p.setPen(themeColor(QStringLiteral("heading")));
            p.drawText(QRectF(m_left, m_y, m_width, titleHeight), Qt::AlignLeft | Qt::AlignVCenter, t.title);
            m_y += titleHeight;
        }
        headerRow(t, widths, height);
        const qreal pad = mmToPx(p, kCellPaddingMm);
        for (int r = 0; r < t.rows.size(); ++r) {
            if (m_y + height > m_bottom) {
                nextPage();
                headerRow(t, widths, height);
            }
            const bool total = t.isTotal(r);
            if (r % 2 == 1)
                p.fillRect(QRectF(m_left, m_y, m_width, height), themeColor(QStringLiteral("altRow")));
            if (total) {
                p.setPen(QPen(themeColor(QStringLiteral("borderStrong")), mmToPx(p, 0.2)));
                p.drawLine(QPointF(m_left, m_y), QPointF(m_left + m_width, m_y));
            }
            p.setFont(cellFont(total));
            p.setPen(themeColor(QStringLiteral("text")));
            const QFontMetricsF metrics(p.font(), p.device());
            qreal x = m_left;
            const QList<ReportCell> &row = t.rows.at(r);
            for (int c = 0; c < t.columns.size() && c < row.size(); ++c) {
                const QRectF cell(x + pad, m_y, widths.at(c) - 2 * pad, height);
                const QString text = metrics.elidedText(cellText(row.at(c)), Qt::ElideRight, cell.width());
                p.drawText(cell, (row.at(c).isNumber() ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter, text);
                x += widths.at(c);
            }
            m_y += height;
        }
        p.setPen(QPen(themeColor(QStringLiteral("border")), mmToPx(p, 0.2)));
        p.drawLine(QPointF(m_left, m_y), QPointF(m_left + m_width, m_y));
        m_y += mmToPx(p, 6);
    }

    Services &m_services;
    const Report &m_report;
    bool m_landscape = false;
    QPainter *m_painter = nullptr;
    std::function<void()> m_newPage;
    int m_page = 1;
    qreal m_left = 0;
    qreal m_width = 0;
    qreal m_bottom = 0;
    qreal m_y = 0;
};

QImage blankPage(const QSizeF &mm, int dpi)
{
    QImage image(qRound(mm.width() * dpi / 25.4), qRound(mm.height() * dpi / 25.4), QImage::Format_RGB32);
    image.setDotsPerMeterX(qRound(dpi / 0.0254));
    image.setDotsPerMeterY(qRound(dpi / 0.0254));
    image.fill(themeColor(QStringLiteral("paper")));
    return image;
}

} // namespace

bool printReport(Services &services, const Report &report, QString *error)
{
    ReportLayout layout(services, report);
    QPrinter printer(QPrinter::HighResolution);
    if (!setUpPrinter(printer, QString(), error))
        return false;
    printer.setPageSize(QPageSize(QPageSize::A4));
    printer.setPageOrientation(layout.orientation());
    printer.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);
    printer.setDocName(report.title);
    QPainter p;
    if (!p.begin(&printer)) {
        *error = T("printing.printFailed");
        return false;
    }
    layout.paint(p, [&printer]() { printer.newPage(); });
    p.end();
    return true;
}

bool saveReportPdf(Services &services, const Report &report, const QString &path, QString *error)
{
    ReportLayout layout(services, report);
    QPdfWriter pdf(path);
    pdf.setResolution(kPdfDpi);
    pdf.setPageSize(QPageSize(QPageSize::A4));
    pdf.setPageOrientation(layout.orientation());
    pdf.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);
    pdf.setTitle(report.title);
    QPainter p;
    if (!p.begin(&pdf)) {
        *error = T("printing.pdfFailed").arg(path);
        return false;
    }
    layout.paint(p, [&pdf]() { pdf.newPage(); });
    p.end();
    return true;
}

QList<QImage> reportImages(Services &services, const Report &report, int dpi)
{
    ReportLayout layout(services, report);
    QList<QImage> pages;
    QImage current = blankPage(layout.pageMm(), dpi);
    QPainter p(&current);
    layout.paint(p, [&]() {
        p.end();
        pages << current;
        current = blankPage(layout.pageMm(), dpi);
        p.begin(&current);
    });
    p.end();
    pages << current;
    return pages;
}

bool hasPrinter()
{
    return !QPrinterInfo::availablePrinterNames().isEmpty();
}

namespace {
QString g_pdfPathForTests;
} // namespace

QString askPdfPath(QWidget *parent, const QString &suggestedName)
{
    if (!g_pdfPathForTests.isEmpty())
        return g_pdfPathForTests;
    return QFileDialog::getSaveFileName(
        parent, T("printing.saveTitle"),
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(suggestedName),
        T("printing.pdfFilter"));
}

void setPdfPathForTests(const QString &path)
{
    g_pdfPathForTests = path;
}

} // namespace ui
} // namespace sm

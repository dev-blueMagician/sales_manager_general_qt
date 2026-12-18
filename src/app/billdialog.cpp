#include "billdialog.h"

#include "clock.h"
#include "money.h"
#include "printing.h"
#include "sales.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QtMath>

namespace sm {

namespace {

std::function<void(qint64, const QStringList &)> g_billHook;

// The receipt is drawn at the screen's resolution (an 80 mm roll is about 300 pixels across), and shown no wider
// than kMaxPaperWidth.
const int kScreenDpi = 96;
const int kMaxPaperWidth = 380;

QString amountText(Services &services, qint64 amount, const QString &code)
{
    const Currency home = services.currencies.home();
    if (code.isEmpty() || code == home.code)
        return formatMoney(amount, home);
    return formatMoneyCode(amount, services.currencies.currency(code));
}

// One line of the bill's figures: what it is on the left, the amount on the right, coloured by kind.
void addRow(QGridLayout *grid, QWidget *parent, const QString &title, const QString &value, const QString &objectName,
            const QString &kind = QString())
{
    const int row = grid->rowCount();
    QLabel *name = ui::hintLabel(title, parent);
    name->setWordWrap(false);
    QLabel *figure = ui::plainLabel(value, parent);
    figure->setObjectName(objectName);
    figure->setWordWrap(true);
    figure->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    if (!kind.isEmpty())
        ui::setStyleProperty(figure, "kind", kind);
    grid->addWidget(name, row, 0, Qt::AlignLeft | Qt::AlignTop);
    grid->addWidget(figure, row, 1);
}

} // namespace

BillDialog::BillDialog(Services &services, qint64 saleId, const QStringList &notes, QWidget *parent)
    : QDialog(parent)
    , m_services(services)
    , m_saleId(saleId)
{
    setObjectName(QStringLiteral("billDialog"));
    setWindowTitle(T("bill.title"));
    const Sale s = services.sales.saleForReturn(saleId);
    const Currency home = services.currencies.home();
    m_number = s.number;

    // The heading: a tick, the sale's number, when and by whom.
    auto *head = new QFrame(this);
    head->setObjectName(QStringLiteral("billHead"));
    head->setProperty("role", QStringLiteral("billHead"));
    auto *tick = new QLabel(head);
    tick->setObjectName(QStringLiteral("billTick"));
    tick->setPixmap(ui::themePixmap(QStringLiteral("check-circle"), 44,
                                    ui::currentLook() == ui::Look::Colourful ? QStringLiteral("gold")
                                                                             : QStringLiteral("success")));
    QLabel *heading = ui::headingLabel(T("bill.heading").arg(s.number), head);
    heading->setObjectName(QStringLiteral("billHeading"));
    QLabel *when = ui::hintLabel(
        T("bill.when").arg(s.createdAt.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")), s.clerk), head);
    auto *headText = new QVBoxLayout;
    headText->setSpacing(2);
    headText->addWidget(heading);
    headText->addWidget(when);
    auto *headLayout = new QHBoxLayout(head);
    headLayout->setContentsMargins(16, 12, 16, 12);
    headLayout->setSpacing(14);
    headLayout->addWidget(tick, 0, Qt::AlignTop);
    headLayout->addLayout(headText, 1);

    // The figures, on a card with a soft shadow.
    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("billCard"));
    card->setProperty("role", QStringLiteral("card"));
    card->setProperty("accent", QStringLiteral("gold"));
    QLabel *totalTitle = ui::hintLabel(T("bill.total"), card);
    QLabel *total = ui::displayLabel(formatMoney(s.total, home), card);
    total->setObjectName(QStringLiteral("billTotal"));
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(18);
    grid->setVerticalSpacing(6);
    grid->setColumnStretch(1, 1);
    addRow(grid, card, T("bill.customer"), s.customerId != 0 ? s.customerName : T("bill.walkIn"),
           QStringLiteral("billCustomer"));
    if (s.eshopId != 0)
        addRow(grid, card, T("bill.soldOn"), T("bill.eshopOrder").arg(s.eshopName, s.eshopOrder),
               QStringLiteral("billEshop"));
    if (s.exchangeCredit > 0)
        addRow(grid, card, T("bill.exchange"), formatMoney(s.exchangeCredit, home),
               QStringLiteral("billExchange"));
    if (s.creditUsed > 0)
        addRow(grid, card, T("bill.creditUsed"), formatMoney(s.creditUsed, home),
               QStringLiteral("billCreditUsed"));
    for (const SalePayment &p : s.payments) {
        if (p.change)
            continue;
        QString value = amountText(services, p.amount, p.currency);
        if (p.currency != home.code)
            value = T("bill.inHome").arg(value, formatMoney(p.homeAmount, home));
        addRow(grid, card, T("bill.paidWith").arg(p.methodName), value, QStringLiteral("billPayment"));
    }
    if (s.change > 0) {
        const QString change = s.changeCurrency.isEmpty() || s.changeCurrency == home.code
                                   ? formatMoney(s.change, home)
                                   : amountText(services, s.changeAmount, s.changeCurrency);
        addRow(grid, card, T("bill.change"), change, QStringLiteral("billChange"), QStringLiteral("success"));
    }
    if (s.delivery.id != 0) {
        QString fee;
        if (s.delivery.shopPays)
            fee = T("bill.deliveryFree");
        else if (!s.delivery.feeCurrency.isEmpty() && s.delivery.feeCurrency != home.code)
            fee = T("bill.deliveryFee")
                      .arg(T("bill.inHome").arg(amountText(services, s.delivery.feeAmount, s.delivery.feeCurrency),
                                                formatMoney(s.deliveryFee, home)));
        else
            fee = T("bill.deliveryFee").arg(formatMoney(s.deliveryFee, home));
        const QString to = s.delivery.courierName.isEmpty()
                               ? T("bill.deliveryTo").arg(s.delivery.address, fee)
                               : T("bill.deliveryBy").arg(s.delivery.address, s.delivery.courierName, fee);
        addRow(grid, card, T("bill.delivery"), to, QStringLiteral("billDelivery"));
    }
    if (s.outstanding > 0 && s.delivery.id != 0 && !s.delivery.onAccount) {
        addRow(grid, card, T("bill.onDelivery"), formatMoney(s.outstanding, home), QStringLiteral("billOutstanding"),
               QStringLiteral("warning"));
    } else if (s.outstanding > 0) {
        addRow(grid, card, T("bill.onAccount"),
               s.dueDate.isValid() ? T("bill.dueBy").arg(formatMoney(s.outstanding, home), toStoredDate(s.dueDate))
                                   : formatMoney(s.outstanding, home),
               QStringLiteral("billOutstanding"), QStringLiteral("warning"));
    } else {
        addRow(grid, card, T("bill.balance"), T("bill.paidInFull"), QStringLiteral("billOutstanding"),
               QStringLiteral("success"));
    }
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(20, 16, 20, 16);
    cardLayout->setSpacing(4);
    cardLayout->addWidget(totalTitle);
    cardLayout->addWidget(total);
    cardLayout->addSpacing(10);
    cardLayout->addLayout(grid);
    for (const QString &note : notes) {
        if (note.isEmpty())
            continue;
        QLabel *line = ui::plainLabel(note, card);
        line->setObjectName(QStringLiteral("billNote"));
        line->setWordWrap(true);
        ui::setStyleProperty(line, "kind", QStringLiteral("warning"));
        cardLayout->addSpacing(6);
        cardLayout->addWidget(line);
    }
    cardLayout->addStretch(1);
    ui::addShadow(card);

    // The receipt as it prints, on its paper; one on A5 or A4 is shown narrower, so the bill fits a small window.
    const qreal ratio = devicePixelRatioF();
    QImage image = ui::receiptImage(services, saleId, qRound(kScreenDpi * ratio));
    if (image.width() > qRound(kMaxPaperWidth * ratio))
        image = image.scaledToWidth(qRound(kMaxPaperWidth * ratio), Qt::SmoothTransformation);
    auto *receipt = new QLabel;
    receipt->setObjectName(QStringLiteral("billReceipt"));
    receipt->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    if (!image.isNull()) {
        QPixmap pixmap = QPixmap::fromImage(image);
        pixmap.setDevicePixelRatio(ratio);
        receipt->setPixmap(pixmap);
    }
    auto *paper = new QScrollArea(this);
    paper->setObjectName(QStringLiteral("receiptPreview"));
    paper->setProperty("role", QStringLiteral("receiptPaper"));
    paper->setWidget(receipt);
    paper->setWidgetResizable(false);
    paper->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    paper->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    const int paperWidth = image.isNull() ? 0 : qCeil(image.width() / ratio);
    paper->setFixedWidth(paperWidth + 26);
    auto *receiptColumn = new QVBoxLayout;
    receiptColumn->setSpacing(6);
    receiptColumn->addWidget(ui::hintLabel(T("bill.receipt"), this));
    receiptColumn->addWidget(paper, 1);

    auto *body = new QHBoxLayout;
    body->setSpacing(18);
    body->addWidget(card, 1);
    body->addLayout(receiptColumn);

    m_message = new ui::MessageLine(this);

    auto *printButton = ui::button(T("bill.print"), QStringLiteral("print"), this);
    printButton->setIcon(ui::themeIcon(QStringLiteral("printer")));
    auto *pdfButton = ui::button(T("bill.savePdf"), QStringLiteral("savePdf"), this);
    auto *nextButton = ui::button(T("bill.newSale"), QStringLiteral("newSale"), this);
    nextButton->setIcon(ui::themeIcon(QStringLiteral("plus"), QStringLiteral("onPrimary")));
    // D17: the next sale is the default, so Enter carries on; Esc closes it too.
    printButton->setAutoDefault(false);
    pdfButton->setAutoDefault(false);
    nextButton->setDefault(true);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(printButton);
    buttons->addWidget(pdfButton);
    buttons->addStretch();
    buttons->addWidget(nextButton);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 20, 22, 18);
    layout->setSpacing(14);
    layout->addWidget(head);
    layout->addLayout(body, 1);
    layout->addWidget(m_message);
    layout->addLayout(buttons);

    connect(printButton, &QPushButton::clicked, this, &BillDialog::print);
    connect(pdfButton, &QPushButton::clicked, this, &BillDialog::savePdf);
    connect(nextButton, &QPushButton::clicked, this, &QDialog::accept);
    nextButton->setFocus();
    resize(qMax(720, paperWidth + 470), 560);
}

void BillDialog::print()
{
    QString error;
    if (ui::printReceipt(m_services, m_saleId, &error))
        m_message->showOk(T("sell.printed"));
    else
        m_message->showError(error);
}

void BillDialog::savePdf()
{
    const QString path = ui::askPdfPath(this, m_number + QStringLiteral(".pdf"));
    if (path.isEmpty())
        return;
    QString error;
    if (ui::saveReceiptPdf(m_services, m_saleId, path, &error))
        m_message->showOk(T("printing.pdfSaved").arg(path));
    else
        m_message->showError(error);
}

void showBill(Services &services, qint64 saleId, const QStringList &notes, QWidget *parent,
              const std::function<void()> &whenClosed)
{
    if (g_billHook) {
        g_billHook(saleId, notes);
        if (whenClosed)
            whenClosed();
        return;
    }
    auto *dialog = new BillDialog(services, saleId, notes, parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    if (whenClosed)
        QObject::connect(dialog, &QDialog::finished, dialog, [whenClosed](int) { whenClosed(); });
    dialog->open();
}

void setBillHookForTests(const std::function<void(qint64, const QStringList &)> &hook)
{
    g_billHook = hook;
}

} // namespace sm

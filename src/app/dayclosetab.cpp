#include "moneypage.h"

#include "approvaldialog.h"
#include "error.h"
#include "money.h"
#include "printing.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QDateEdit>
#include <QDir>
#include <QHash>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

DayCloseTab::DayCloseTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    m_pickDate = services.accounts.isAdmin();
    auto *countBox = new QGroupBox(T("dayCloseTab.countTitle"), this);
    m_date = ui::dateEdit(QStringLiteral("date"), services.clock.today(), countBox);
    m_date->setMaximumDate(services.clock.today());
    auto *dateLabel = ui::plainLabel(T("dayCloseTab.date"), countBox);
    m_drawers = new QTableWidget(countBox);
    m_drawers->setObjectName(QStringLiteral("drawers"));
    ui::setUpTable(m_drawers, {T("dayCloseTab.drawer"), T("dayCloseTab.expected"), T("dayCloseTab.counted"),
                               T("dayCloseTab.difference")});
    ui::keepOrder(m_drawers);
    m_drawers->setSelectionMode(QAbstractItemView::NoSelection);
    m_takings = new QTableWidget(countBox);
    m_takings->setObjectName(QStringLiteral("takings"));
    ui::setUpTable(m_takings, {T("dayCloseTab.method"), T("dayCloseTab.currency"), T("dayCloseTab.amount"),
                               T("dayCloseTab.homeAmount")});
    m_note = new QLineEdit(countBox);
    m_note->setObjectName(QStringLiteral("note"));
    m_note->setPlaceholderText(T("dayCloseTab.notePlaceholder"));
    m_summary = ui::plainLabel(QString(), countBox);
    m_summary->setObjectName(QStringLiteral("closeSummary"));
    m_summary->setWordWrap(true);
    auto *close = ui::button(T("dayCloseTab.close"), QStringLiteral("saveDayClose"), countBox);
    auto *closeRow = new QHBoxLayout;
    closeRow->addWidget(m_summary, 1);
    closeRow->addWidget(close, 0, Qt::AlignBottom);
    auto *countLayout = new QVBoxLayout(countBox);
    if (m_pickDate) {
        auto *dateRow = new QHBoxLayout;
        dateRow->addWidget(dateLabel);
        dateRow->addWidget(m_date);
        dateRow->addStretch();
        countLayout->addLayout(dateRow);
    } else { // a clerk closes today only
        dateLabel->hide();
        m_date->hide();
    }
    countLayout->addWidget(m_drawers, 3);
    countLayout->addWidget(ui::plainLabel(T("dayCloseTab.takings"), countBox));
    countLayout->addWidget(m_takings, 2);
    countLayout->addWidget(m_note);
    countLayout->addLayout(closeRow);

    auto *listBox = new QGroupBox(m_pickDate ? T("dayCloseTab.listTitle") : T("dayCloseTab.todayTitle"), this);
    m_closes = new QTableWidget(listBox);
    m_closes->setObjectName(QStringLiteral("closes"));
    ui::setUpTable(m_closes, {T("dayCloseTab.day"), T("dayCloseTab.closedAt"), T("dayCloseTab.takingsColumn"),
                              T("dayCloseTab.difference")});
    auto *print = ui::button(T("dayCloseTab.print"), QStringLiteral("print"), listBox);
    auto *pdf = ui::button(T("dayCloseTab.pdf"), QStringLiteral("dayClosePdf"), listBox);
    auto *listButtons = new QHBoxLayout;
    listButtons->addWidget(print);
    listButtons->addWidget(pdf);
    listButtons->addStretch();
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addWidget(m_closes, 1);
    listLayout->addLayout(listButtons);
    listBox->setFixedWidth(360);

    m_message = new ui::MessageLine(this);
    auto *columns = new QHBoxLayout;
    columns->addWidget(countBox, 1);
    columns->addWidget(listBox);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_date, &QDateEdit::dateChanged, this, &DayCloseTab::dateChanged);
    connect(close, &QPushButton::clicked, this, &DayCloseTab::closeDay);
    connect(print, &QPushButton::clicked, this, &DayCloseTab::printSlip);
    connect(pdf, &QPushButton::clicked, this, &DayCloseTab::saveSlipPdf);
    refresh();
}

void DayCloseTab::refresh()
{
    m_date->setMaximumDate(m_services.clock.today());
    showPreview();
    showCloses();
}

void DayCloseTab::dateChanged()
{
    // Counts typed for one day aren't kept for another.
    for (ui::NumberEdit *e : m_counts)
        e->clear();
    showPreview();
}

void DayCloseTab::showPreview()
{
    DayCloseInput in;
    in.date = m_pickDate ? m_date->date() : QDate();
    DayClose d;
    try {
        d = m_services.dayCloses.preview(in);
    } catch (const Error &e) {
        m_drawers->setRowCount(0);
        m_takings->setRowCount(0);
        m_counts.clear();
        m_summary->setText(e.message());
        return;
    }
    // The same drawers keep their boxes, and what was typed in them.
    bool same = m_drawers->rowCount() == d.drawers.size() && m_counts.size() == d.drawers.size();
    for (int i = 0; same && i < d.drawers.size(); ++i)
        same = ui::rowId(m_drawers, i) == d.drawers.at(i).accountId;
    if (!same) {
        m_counts.clear();
        m_drawers->setRowCount(0);
        m_drawers->setRowCount(d.drawers.size());
    }
    for (int i = 0; i < d.drawers.size(); ++i) {
        const DrawerCount &c = d.drawers.at(i);
        const Currency currency = m_services.currencies.currency(c.currency);
        ui::setCell(m_drawers, i, 0, c.accountName);
        ui::setRowId(m_drawers, i, c.accountId);
        ui::setCell(m_drawers, i, 1, formatAmount(c.expected, currency.decimals), true);
        if (same)
            continue;
        auto *count = new ui::NumberEdit(currency.decimals, m_drawers);
        count->setObjectName(QStringLiteral("count%1").arg(c.accountId));
        count->setAlignment(Qt::AlignRight);
        m_drawers->setCellWidget(i, 2, count);
        m_counts << count;
        ui::setCell(m_drawers, i, 3, QString(), true);
        connect(count, &QLineEdit::textChanged, this, &DayCloseTab::updateDifferences);
    }
    m_drawers->resizeColumnsToContents();
    m_drawers->setColumnWidth(2, qMax(m_drawers->columnWidth(2), 130));
    m_drawers->horizontalHeader()->setStretchLastSection(true);
    m_drawers->verticalHeader()->setDefaultSectionSize(qMax(m_drawers->verticalHeader()->defaultSectionSize(), 32));

    const Currency home = m_services.currencies.home();
    m_takings->setRowCount(d.takings.size());
    for (int i = 0; i < d.takings.size(); ++i) {
        const Taking &t = d.takings.at(i);
        ui::setCell(m_takings, i, 0, t.methodName);
        ui::setCell(m_takings, i, 1, t.currency);
        ui::setCell(m_takings, i, 2, formatAmount(t.amount, m_services.currencies.currency(t.currency).decimals), true);
        ui::setCell(m_takings, i, 3, formatAmount(t.homeAmount, home.decimals), true);
    }
    m_takings->resizeColumnsToContents();
    m_takings->horizontalHeader()->setStretchLastSection(true);
    updateDifferences();
}

bool DayCloseTab::readInput(DayCloseInput *in, bool quiet) const
{
    in->date = m_pickDate ? m_date->date() : QDate();
    in->note = m_note->text();
    for (int i = 0; i < m_counts.size(); ++i) {
        ui::NumberEdit *box = m_counts.at(i);
        if (box->text().trimmed().isEmpty())
            continue;
        DrawerCountInput c;
        c.accountId = ui::rowId(m_drawers, i);
        if (!box->value(&c.counted, false)) {
            if (!quiet) {
                m_message->showError(T("dayCloseTab.countInvalid"));
                box->setFocus();
                ui::markField(box, true);
            }
            return false;
        }
        in->counts << c;
    }
    return true;
}

void DayCloseTab::updateDifferences()
{
    DayCloseInput in;
    const bool valid = readInput(&in, true);
    DayCloseInput uncounted;
    uncounted.date = in.date;
    DayClose d;
    try {
        d = m_services.dayCloses.preview(valid ? in : uncounted);
    } catch (const Error &e) {
        m_summary->setText(e.message());
        return;
    }
    const Currency home = m_services.currencies.home();
    for (int i = 0; i < d.drawers.size() && i < m_drawers->rowCount(); ++i) {
        const DrawerCount &c = d.drawers.at(i);
        QString text;
        if (c.isCounted())
            text = formatAmount(c.difference, m_services.currencies.currency(c.currency).decimals);
        ui::setCell(m_drawers, i, 3, text, true);
        if (c.isCounted() && c.difference != 0)
            m_drawers->item(i, 3)->setForeground(ui::themeColor(c.difference < 0 ? QStringLiteral("danger")
                                                                                 : QStringLiteral("warning")));
    }
    QStringList parts;
    parts << T("dayCloseTab.takingsTotal").arg(formatMoney(d.takingsTotal, home));
    if (!in.counts.isEmpty())
        parts << T("dayCloseTab.differenceTotal").arg(formatMoney(d.differenceTotal, home));
    if (!d.needs.isEmpty())
        parts << T("dayCloseTab.needsApproval");
    m_summary->setText(parts.join(QLatin1Char(' ')));
}

void DayCloseTab::closeDay()
{
    DayCloseInput in;
    if (!readInput(&in, false))
        return;
    if (in.counts.isEmpty()) {
        m_message->showError(T("dayClose.nothingCounted"));
        if (!m_counts.isEmpty())
            m_counts.first()->setFocus();
        return;
    }
    try {
        qint64 id = 0;
        const bool done = runWithApprovals(
            this, m_services, [&]() { id = m_services.dayCloses.close(in); },
            [&](const QString &, qint64 approvalId) { in.approvalIds << approvalId; });
        if (!done)
            return;
        const DayClose d = m_services.dayCloses.dayClose(id);
        m_note->clear();
        for (ui::NumberEdit *e : m_counts)
            e->clear();
        for (QWidget *w : findChildren<QWidget *>())
            ui::markField(w, false);
        showPreview();
        showCloses();
        ui::selectRowById(m_closes, id);
        m_message->showOk(T("dayCloseTab.closed").arg(toStoredDate(d.date), formatMoney(d.differenceTotal,
                                                                                         m_services.currencies.home())));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void DayCloseTab::showCloses()
{
    const qint64 keep = ui::selectedRowId(m_closes);
    const QDate today = m_services.clock.today();
    const QList<DayClose> list = m_services.dayCloses.closes(today.addDays(-60), today);
    const Currency home = m_services.currencies.home();
    m_closes->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const DayClose &d = list.at(i);
        ui::setCell(m_closes, i, 0, toStoredDate(d.date));
        ui::setRowId(m_closes, i, d.id);
        QString by = d.createdAt.toLocalTime().toString(QStringLiteral("HH:mm")) + QLatin1Char(' ') + d.clerk;
        if (!d.approvedBy.isEmpty())
            by += QLatin1Char(' ') + T("dayCloseTab.approvedBy").arg(d.approvedBy);
        ui::setCell(m_closes, i, 1, by);
        ui::setCell(m_closes, i, 2, formatAmount(d.takingsTotal, home.decimals), true);
        ui::setCell(m_closes, i, 3, formatAmount(d.differenceTotal, home.decimals), true);
    }
    m_closes->resizeColumnsToContents();
    m_closes->horizontalHeader()->setStretchLastSection(true);
    if (!ui::selectRowById(m_closes, keep) && m_closes->rowCount() > 0)
        m_closes->selectRow(0);
}

qint64 DayCloseTab::chosenClose() const
{
    const qint64 id = ui::selectedRowId(m_closes);
    if (id == 0)
        m_message->showError(T("dayCloseTab.chooseClose"));
    return id;
}

void DayCloseTab::printSlip()
{
    const qint64 id = chosenClose();
    if (id == 0)
        return;
    QString error;
    if (ui::printSlip(m_services, ui::Slip{ui::SlipKind::DayClose, id}, &error))
        m_message->showOk(T("printing.printed"));
    else
        m_message->showError(error);
}

void DayCloseTab::saveSlipPdf()
{
    const qint64 id = chosenClose();
    if (id == 0)
        return;
    const DayClose d = m_services.dayCloses.dayClose(id);
    const QString path = ui::askPdfPath(this, QStringLiteral("day-close-%1.pdf").arg(toStoredDate(d.date)));
    if (path.isEmpty())
        return;
    QString error;
    if (ui::saveSlipPdf(m_services, ui::Slip{ui::SlipKind::DayClose, id}, path, &error))
        m_message->showOk(T("printing.pdfSaved").arg(QDir::toNativeSeparators(path)));
    else
        m_message->showError(error);
}

} // namespace sm

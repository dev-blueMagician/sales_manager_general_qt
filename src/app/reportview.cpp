#include "reportview.h"

#include "chartview.h"
#include "clock.h"
#include "csv.h"
#include "error.h"
#include "printing.h"
#include "services.h"
#include "stocktabs.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QBoxLayout>
#include <QDir>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QScrollBar>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {
namespace ui {

namespace {

// A report table as tall as all its rows, measured when laid out (after the style sheet has set the row height), so
// the view scrolls rather than the table.
class FullTable : public QTableWidget
{
public:
    explicit FullTable(QWidget *parent)
        : QTableWidget(parent)
    {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override { return QSize(QTableWidget::sizeHint().width(), fullHeight()); }
    QSize minimumSizeHint() const override { return QSize(QTableWidget::minimumSizeHint().width(), fullHeight()); }

private:
    int fullHeight() const
    {
        return horizontalHeader()->sizeHint().height() + verticalHeader()->length() + 2 * frameWidth();
    }
};

} // namespace

ReportView::ReportView(QWidget *parent)
    : QScrollArea(parent)
{
    setObjectName(QStringLiteral("reportView"));
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    m_content = new QWidget;
    m_content->setObjectName(QStringLiteral("reportContent"));
    m_layout = new QVBoxLayout(m_content);
    m_layout->setContentsMargins(0, 0, 10, 0);
    m_title = titleLabel(QString(), m_content);
    m_title->setObjectName(QStringLiteral("reportTitle"));
    m_subtitle = hintLabel(QString(), m_content);
    m_subtitle->setObjectName(QStringLiteral("reportSubtitle"));
    m_header = plainLabel(QString(), m_content);
    m_header->setObjectName(QStringLiteral("reportHeader"));
    m_chart = new ChartView(m_content);
    m_chart->setFixedHeight(320);
    m_tablesLayout = new QVBoxLayout;
    m_tablesLayout->setContentsMargins(0, 0, 0, 0);
    m_tablesLayout->setSpacing(6);
    m_notes = hintLabel(QString(), m_content);
    m_notes->setObjectName(QStringLiteral("reportNotes"));
    m_notes->setWordWrap(true);
    m_hint = hintLabel(QString(), m_content);
    m_hint->setObjectName(QStringLiteral("reportHint"));
    m_hint->setWordWrap(true);
    m_layout->addWidget(m_hint);
    m_layout->addWidget(m_title);
    m_layout->addWidget(m_subtitle);
    m_layout->addWidget(m_header);
    m_layout->addWidget(m_chart);
    m_layout->addLayout(m_tablesLayout);
    m_layout->addWidget(m_notes);
    m_layout->addStretch();
    setWidget(m_content);
    clearReport(QString());
}

void ReportView::setReport(const Report &report)
{
    m_report = report;
    m_hasReport = true;
    rebuild();
}

void ReportView::clearReport(const QString &hint)
{
    m_report = Report();
    m_hasReport = false;
    m_hint->setText(hint);
    rebuild();
}

void ReportView::setChartShown(bool shown)
{
    m_chartShown = shown;
    rebuild();
}

void ReportView::rebuild()
{
    qDeleteAll(m_parts);
    m_parts.clear();
    m_tables.clear();
    m_hint->setVisible(!m_hasReport && !m_hint->text().isEmpty());
    m_title->setVisible(m_hasReport);
    m_subtitle->setVisible(m_hasReport && !m_report.subtitle.isEmpty());
    m_header->setVisible(m_hasReport && !m_report.header.isEmpty());
    m_notes->setVisible(m_hasReport && !m_report.notes.isEmpty());
    m_title->setText(m_report.title);
    m_subtitle->setText(m_report.subtitle);
    m_header->setText(m_report.header.join(QLatin1Char('\n')));
    m_notes->setText(m_report.notes.join(QLatin1Char('\n')));
    const bool chart = m_hasReport && m_chartShown && m_report.chart.kind != ReportChart::None;
    m_chart->setChart(m_report.chart);
    m_chart->setVisible(chart);
    if (!m_hasReport || chart)
        return;

    const QFont total = themeFont(FontStyle::Heading, FontSize::Normal);
    for (const ReportTable &t : m_report.tables) {
        if (!t.title.isEmpty()) {
            QLabel *title = titleLabel(t.title, m_content);
            m_tablesLayout->addWidget(title);
            title->show(); // made while the view may be showing: shown now, so the layout counts it at once
            m_parts << title;
        }
        auto *table = new FullTable(m_content);
        table->setObjectName(QStringLiteral("reportTable"));
        setUpTable(table, t.columns);
        table->setRowCount(t.rows.size());
        // NFR-12: a table sorts with its totals kept at the bottom, unless it keeps its order (a statement's running
        // balance follows its dates) or has totals between its rows, which belong with the rows above them.
        bool totalsLast = true;
        for (int r : t.totalRows) {
            for (int below = r + 1; below < t.rows.size(); ++below)
                totalsLast = totalsLast && t.isTotal(below);
        }
        for (int r = 0; r < t.rows.size(); ++r) {
            const QList<ReportCell> &row = t.rows.at(r);
            for (int c = 0; c < row.size() && c < t.columns.size(); ++c) {
                const ReportCell &cell = row.at(c);
                setCell(table, r, c, cellText(cell), cell.isNumber());
                if (cell.isNumber() && !cell.blank && (cell.kind != ReportCell::Money || cell.text.isEmpty()))
                    setSortValue(table, r, c, cell.value);
                if (t.isTotal(r))
                    table->item(r, c)->setFont(total);
            }
            if (t.isTotal(r))
                pinRow(table, r);
        }
        if (t.keepOrder || !totalsLast)
            keepOrder(table);
        // Every row shows: the view scrolls, not the table.
        table->resizeColumnsToContents();
        table->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        table->setMinimumHeight(0);
        int width = 2 * table->frameWidth();
        for (int c = 0; c < table->columnCount(); ++c)
            width += table->horizontalHeader()->sectionSize(c);
        table->setMinimumWidth(width);
        m_tablesLayout->addWidget(table);
        table->show();
        m_parts << table;
        m_tables << table;
    }
}

QString reportFileName(const Report &report, const QDate &date)
{
    QString name;
    for (const QChar &ch : report.title.toLower()) {
        if (ch.isLetterOrNumber())
            name += ch;
        else if (!name.endsWith(QLatin1Char('-')))
            name += QLatin1Char('-');
    }
    while (name.endsWith(QLatin1Char('-')))
        name.chop(1);
    return name + QLatin1Char('-') + toStoredDate(date);
}

void saveReportCsv(QWidget *parent, const Report &report, MessageLine *message)
{
    const QString path = askCsvPath(parent, reportFileName(report, QDate::currentDate()) + QStringLiteral(".csv"));
    if (path.isEmpty())
        return;
    try {
        csv::writeFile(path, reportCsvRows(report));
        message->showOk(T("csv.saved").arg(QDir::toNativeSeparators(path)));
    } catch (const Error &e) {
        message->showError(e.message());
    }
}

void saveReportAsPdf(QWidget *parent, Services &services, const Report &report, MessageLine *message)
{
    const QString path = askPdfPath(parent, reportFileName(report, services.clock.today()) + QStringLiteral(".pdf"));
    if (path.isEmpty())
        return;
    QString error;
    if (saveReportPdf(services, report, path, &error))
        message->showOk(T("printing.pdfSaved").arg(QDir::toNativeSeparators(path)));
    else
        message->showError(error);
}

void printReportOn(Services &services, const Report &report, MessageLine *message)
{
    QString error;
    if (printReport(services, report, &error))
        message->showOk(T("printing.printed"));
    else
        message->showError(error);
}

void addPrintButtons(QBoxLayout *row, QWidget *tab, const QString &what, Services &services, MessageLine *message,
                     const std::function<Report()> &build)
{
    QPushButton *print = button(T("reportsPage.print"), QStringLiteral("print") + what, tab);
    QPushButton *pdf = button(T("reportsPage.savePdf"), QStringLiteral("savePdf"), tab);
    row->addWidget(print);
    row->addWidget(pdf);
    Services *s = &services;
    QObject::connect(print, &QPushButton::clicked, tab, [s, tab, message, build]() {
        try {
            printReportOn(*s, build(), message);
        } catch (const Error &e) {
            message->showError(e, tab);
        }
    });
    QObject::connect(pdf, &QPushButton::clicked, tab, [s, tab, message, build]() {
        try {
            saveReportAsPdf(tab, *s, build(), message);
        } catch (const Error &e) {
            message->showError(e, tab);
        }
    });
}

} // namespace ui
} // namespace sm

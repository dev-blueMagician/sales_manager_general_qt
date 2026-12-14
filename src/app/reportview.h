#ifndef SM_REPORTVIEW_H
#define SM_REPORTVIEW_H

#include "reports.h"

#include <QScrollArea>

#include <functional>

class QBoxLayout;
class QLabel;
class QTableWidget;
class QVBoxLayout;

namespace sm {

class Services;

namespace ui {

class ChartView;
class MessageLine;

// A report on the screen: its title, period and header lines, then its tables or its chart, then its notes. Tables
// show every row at full height; the view scrolls.
class ReportView : public QScrollArea
{
    Q_OBJECT

public:
    explicit ReportView(QWidget *parent = nullptr);

    void setReport(const Report &report);
    // Empties the view and shows a line saying what to do.
    void clearReport(const QString &hint);
    bool hasReport() const { return m_hasReport; }
    const Report &report() const { return m_report; }
    // The chart instead of the tables, when the report has one.
    void setChartShown(bool shown);
    bool chartShown() const { return m_chartShown; }
    QList<QTableWidget *> tables() const { return m_tables; }
    ChartView *chartView() const { return m_chart; }

private:
    void rebuild();

    Report m_report;
    bool m_hasReport = false;
    bool m_chartShown = false;
    QWidget *m_content;
    QVBoxLayout *m_layout;
    QLabel *m_title;
    QLabel *m_subtitle;
    QLabel *m_header;
    ChartView *m_chart;
    QVBoxLayout *m_tablesLayout;
    QLabel *m_notes;
    QLabel *m_hint;
    QList<QWidget *> m_parts; // the tables and their titles, made for each report
    QList<QTableWidget *> m_tables;
};

// What to do with a report, saying how it went on the message line: save it as CSV or PDF (asking where, starting
// from a name made from its title and date), or print it.
void saveReportCsv(QWidget *parent, const Report &report, MessageLine *message);
void saveReportAsPdf(QWidget *parent, Services &services, const Report &report, MessageLine *message);
void printReportOn(Services &services, const Report &report, MessageLine *message);
// Adds Print and Save PDF buttons (named "print<what>" and "savePdf") to a row of a tab. Each click builds the
// document afresh, saying on the message line what went wrong if it can't.
void addPrintButtons(QBoxLayout *row, QWidget *tab, const QString &what, Services &services, MessageLine *message,
                     const std::function<Report()> &build);
// A file name for a report, such as "sales-summary-2026-12-07".
QString reportFileName(const Report &report, const QDate &date);

} // namespace ui
} // namespace sm

#endif

#ifndef SM_CHARTVIEW_H
#define SM_CHARTVIEW_H

#include "reports.h"

#include <QWidget>

class QPainter;

namespace sm {
namespace ui {

// Draws a report's chart (bars or lines) in a rectangle, with its title, legend and axes, in the theme's colours.
// The same drawing goes on the screen, on paper and into PDFs (no Qt Charts).
void drawChart(QPainter &painter, const QRectF &rect, const ReportChart &chart);

// A chart on the screen. Hovering over a bar or point shows its values.
class ChartView : public QWidget
{
    Q_OBJECT

public:
    explicit ChartView(QWidget *parent = nullptr);
    void setChart(const ReportChart &chart);
    const ReportChart &chart() const { return m_chart; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool event(QEvent *event) override;

private:
    ReportChart m_chart;
};

} // namespace ui
} // namespace sm

#endif

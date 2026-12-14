#include "chartview.h"

#include "money.h"
#include "texts.h"
#include "theme.h"

#include <QFontMetricsF>
#include <QHelpEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QtMath>

namespace sm {
namespace ui {

namespace {

const int kTicks = 5;

// Where the parts of a chart go, and the range of its axis.
struct ChartLayout
{
    QRectF title;
    QRectF legend;
    QRectF plot;
    qint64 low = 0;
    qint64 high = 1;
    qint64 step = 1;
    int count = 0;
    qreal unit = 1; // one screen pixel, in the device's pixels

    qreal groupWidth() const { return count > 0 ? plot.width() / count : plot.width(); }
    qreal yOf(qint64 value) const
    {
        const qreal share = qreal(value - low) / qreal(high - low);
        return plot.bottom() - share * plot.height();
    }
};

qint64 floorTo(qint64 value, qint64 step)
{
    qint64 q = value / step;
    if (value % step != 0 && value < 0)
        --q;
    return q * step;
}

qint64 ceilTo(qint64 value, qint64 step)
{
    qint64 q = value / step;
    if (value % step != 0 && value > 0)
        ++q;
    return q * step;
}

// A round step (1, 2 or 5 times a power of ten) that splits the range into about this many parts.
qint64 niceStep(qint64 range, int parts)
{
    if (range <= 0)
        return 1;
    const qint64 raw = (range + parts - 1) / parts;
    qint64 power = 1;
    while (power <= raw / 10)
        power *= 10;
    const qint64 multiples[] = {1, 2, 5, 10};
    for (qint64 m : multiples) {
        if (m * power >= raw)
            return m * power;
    }
    return 10 * power;
}

// How many stored units make one whole unit of the chart's values.
qint64 unitScale(const ReportChart &chart)
{
    switch (chart.valueKind) {
    case ReportCell::Money:
        return pow10(chart.decimals);
    case ReportCell::Quantity:
    case ReportCell::Days:
        return 1000;
    case ReportCell::Percent:
        return 100;
    default:
        return 1;
    }
}

// An axis label: whole units when the step allows, so the axis stays short.
QString axisText(const ReportChart &chart, qint64 value, qint64 step)
{
    const qint64 scale = unitScale(chart);
    if (scale > 1 && step % scale == 0) {
        const QString text = formatAmount(value / scale, 0);
        return chart.valueKind == ReportCell::Percent ? text + QLatin1Char('%') : text;
    }
    return chart.valueText(value);
}

QFont labelFont()
{
    return themeFont(FontStyle::Text, FontSize::Small);
}

QFont titleFont()
{
    return themeFont(FontStyle::Heading, FontSize::Normal);
}

ChartLayout layOut(const QRectF &rect, const ReportChart &chart, const QFontMetricsF &label,
                   const QFontMetricsF &title, qreal unit)
{
    ChartLayout l;
    l.unit = unit;
    l.count = chart.labels.size();
    const qreal gap = 6 * unit;
    qreal top = rect.top();
    if (!chart.title.isEmpty()) {
        l.title = QRectF(rect.left(), top, rect.width(), title.height());
        top += title.height() + gap;
    }
    if (chart.series.size() > 1) {
        l.legend = QRectF(rect.left(), top, rect.width(), label.height());
        top += label.height() + gap;
    }

    // The range covers every value and 0.
    qint64 low = 0;
    qint64 high = 0;
    for (const QList<qint64> &s : chart.series) {
        for (qint64 v : s) {
            if (v == ReportChart::kNoValue)
                continue;
            low = qMin(low, v);
            high = qMax(high, v);
        }
    }
    if (high == low)
        high = low + unitScale(chart);
    l.step = niceStep(high - low, kTicks);
    l.low = floorTo(low, l.step);
    l.high = ceilTo(high, l.step);
    if (l.high == l.low)
        l.high = l.low + l.step;

    qreal axisWidth = 0;
    for (qint64 v = l.low; v <= l.high; v += l.step)
        axisWidth = qMax(axisWidth, label.horizontalAdvance(axisText(chart, v, l.step)));
    const qreal left = rect.left() + axisWidth + gap;
    const qreal bottom = rect.bottom() - label.height() - gap;
    l.plot = QRectF(left, top + label.height() / 2, qMax<qreal>(10, rect.right() - left - gap),
                    qMax<qreal>(10, bottom - top - label.height() / 2));
    return l;
}

QColor seriesColor(int i)
{
    const QList<QColor> colors = chartColors();
    return colors.at(i % colors.size());
}

} // namespace

void drawChart(QPainter &painter, const QRectF &rect, const ReportChart &chart)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    const qreal unit = painter.device()->logicalDpiY() / 96.0;
    const QFont small = labelFont();
    const QFont heading = titleFont();
    const QFontMetricsF label(small, painter.device());
    const QFontMetricsF title(heading, painter.device());
    const ChartLayout l = layOut(rect, chart, label, title, unit);

    if (!chart.title.isEmpty()) {
        painter.setFont(heading);
        painter.setPen(themeColor(QStringLiteral("heading")));
        painter.drawText(l.title, Qt::AlignLeft | Qt::AlignVCenter, chart.title);
    }
    painter.setFont(small);
    if (chart.isEmpty()) {
        painter.setPen(themeColor(QStringLiteral("muted")));
        painter.drawText(l.plot, Qt::AlignCenter, T("chart.empty"));
        painter.restore();
        return;
    }

    // The legend: a square of each series' colour and its name.
    if (!l.legend.isNull()) {
        qreal x = l.legend.left();
        const qreal box = label.height() * 0.7;
        for (int s = 0; s < chart.series.size() && s < chart.seriesNames.size(); ++s) {
            painter.fillRect(QRectF(x, l.legend.center().y() - box / 2, box, box), seriesColor(s));
            x += box + 4 * unit;
            painter.setPen(themeColor(QStringLiteral("text")));
            const qreal width = label.horizontalAdvance(chart.seriesNames.at(s));
            painter.drawText(QRectF(x, l.legend.top(), width + 2 * unit, l.legend.height()), Qt::AlignVCenter,
                             chart.seriesNames.at(s));
            x += width + 14 * unit;
        }
    }

    // Grid lines and the axis labels; the zero line stronger.
    for (qint64 v = l.low; v <= l.high; v += l.step) {
        const qreal y = l.yOf(v);
        painter.setPen(QPen(themeColor(v == 0 ? QStringLiteral("borderStrong") : QStringLiteral("gridline")), unit));
        painter.drawLine(QPointF(l.plot.left(), y), QPointF(l.plot.right(), y));
        painter.setPen(themeColor(QStringLiteral("muted")));
        painter.drawText(QRectF(l.plot.left() - 200 * unit, y - label.height() / 2, 200 * unit - 6 * unit, label.height()),
                         Qt::AlignRight | Qt::AlignVCenter, axisText(chart, v, l.step));
    }

    // The labels along the bottom, every one or every few so they don't overlap.
    const qreal groupWidth = l.groupWidth();
    qreal widest = 0;
    for (const QString &text : chart.labels)
        widest = qMax(widest, label.horizontalAdvance(text));
    const int every = qMax(1, qCeil((widest + 8 * unit) / qMax<qreal>(1, groupWidth)));
    painter.setPen(themeColor(QStringLiteral("muted")));
    for (int i = 0; i < l.count; i += every) {
        const qreal centre = l.plot.left() + (i + 0.5) * groupWidth;
        const qreal width = groupWidth * every;
        painter.drawText(QRectF(centre - width / 2, l.plot.bottom() + 4 * unit, width, label.height()),
                         Qt::AlignHCenter | Qt::AlignTop,
                         label.elidedText(chart.labels.at(i), Qt::ElideRight, width - 2 * unit));
    }

    const int seriesCount = chart.series.size();
    if (chart.kind == ReportChart::Bars) {
        const qreal inner = groupWidth * 0.72;
        const qreal barWidth = inner / qMax(1, seriesCount);
        const qreal zero = l.yOf(0);
        for (int s = 0; s < seriesCount; ++s) {
            const QList<qint64> &values = chart.series.at(s);
            for (int i = 0; i < l.count && i < values.size(); ++i) {
                if (values.at(i) == ReportChart::kNoValue || values.at(i) == 0)
                    continue;
                const qreal x = l.plot.left() + i * groupWidth + (groupWidth - inner) / 2 + s * barWidth;
                const qreal y = l.yOf(values.at(i));
                painter.fillRect(QRectF(QPointF(x, qMin(y, zero)), QPointF(x + barWidth - unit, qMax(y, zero))),
                                 seriesColor(s));
            }
        }
    } else {
        const bool dots = l.count <= 40;
        for (int s = 0; s < seriesCount; ++s) {
            const QList<qint64> &values = chart.series.at(s);
            painter.setPen(QPen(seriesColor(s), 2 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            QPainterPath path;
            bool drawing = false;
            for (int i = 0; i < l.count && i < values.size(); ++i) {
                if (values.at(i) == ReportChart::kNoValue) {
                    drawing = false;
                    continue;
                }
                const QPointF point(l.plot.left() + (i + 0.5) * groupWidth, l.yOf(values.at(i)));
                if (drawing)
                    path.lineTo(point);
                else
                    path.moveTo(point);
                drawing = true;
            }
            painter.drawPath(path);
            if (dots) {
                painter.setBrush(seriesColor(s));
                for (int i = 0; i < l.count && i < values.size(); ++i) {
                    if (values.at(i) != ReportChart::kNoValue)
                        painter.drawEllipse(QPointF(l.plot.left() + (i + 0.5) * groupWidth, l.yOf(values.at(i))),
                                            2.5 * unit, 2.5 * unit);
                }
                painter.setBrush(Qt::NoBrush);
            }
        }
    }
    painter.restore();
}

ChartView::ChartView(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("chart"));
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
}

void ChartView::setChart(const ReportChart &chart)
{
    m_chart = chart;
    update();
}

QSize ChartView::sizeHint() const
{
    return QSize(640, 300);
}

QSize ChartView::minimumSizeHint() const
{
    return QSize(240, 160);
}

void ChartView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), themeColor(QStringLiteral("surface")));
    drawChart(p, QRectF(rect()).adjusted(12, 10, -12, -8), m_chart);
}

bool ChartView::event(QEvent *event)
{
    if (event->type() != QEvent::ToolTip)
        return QWidget::event(event);
    auto *help = static_cast<QHelpEvent *>(event);
    const ChartLayout l = layOut(QRectF(rect()).adjusted(12, 10, -12, -8), m_chart,
                                 QFontMetricsF(labelFont(), this), QFontMetricsF(titleFont(), this), 1);
    const QPointF at = help->pos();
    if (m_chart.isEmpty() || !l.plot.contains(at) || l.count == 0) {
        QToolTip::hideText();
        return true;
    }
    const int i = qBound(0, int((at.x() - l.plot.left()) / l.groupWidth()), l.count - 1);
    QStringList lines{m_chart.labels.at(i)};
    for (int s = 0; s < m_chart.series.size(); ++s) {
        if (i >= m_chart.series.at(s).size() || m_chart.series.at(s).at(i) == ReportChart::kNoValue)
            continue;
        const QString value = m_chart.valueText(m_chart.series.at(s).at(i));
        lines << (s < m_chart.seriesNames.size() ? T("chart.seriesValue").arg(m_chart.seriesNames.at(s), value) : value);
    }
    QToolTip::showText(help->globalPos(), lines.join(QLatin1Char('\n')), this);
    return true;
}

} // namespace ui
} // namespace sm

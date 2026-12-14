#ifndef SM_HOMEPAGE_H
#define SM_HOMEPAGE_H

#include <QWidget>

class QLabel;

namespace sm {

class Services;
struct SalesComparison;

namespace ui {
class ChartView;
}

// The home screen (section 12, Home screens). An admin sees the dashboard: sales today, this week and this month
// against the same days before, gross profit this month, the last 30 days as a chart, and what needs attention. A
// clerk sees their own sales today. Both have the cash couriers hold and the buttons to the counter.
class HomePage : public QWidget
{
    Q_OBJECT

public:
    explicit HomePage(Services &services, QWidget *parent = nullptr);

signals:
    void sellRequested();
    void returnRequested();
    void customersRequested();
    void dayCloseRequested();
    void courierCashRequested();

public slots:
    void refresh();

private:
    void refreshDashboard();
    void showComparison(const SalesComparison &c, QLabel *figure, QLabel *before, const QString &beforeKey);

    Services &m_services;
    bool m_admin;
    QLabel *m_welcome;
    QLabel *m_todayTotal;
    QLabel *m_todayCount;
    // The admin's dashboard
    QLabel *m_todayBefore = nullptr;
    QLabel *m_weekTotal = nullptr;
    QLabel *m_weekBefore = nullptr;
    QLabel *m_monthTotal = nullptr;
    QLabel *m_monthBefore = nullptr;
    QLabel *m_profit = nullptr;
    QLabel *m_margin = nullptr;
    ui::ChartView *m_chart = nullptr;
    QLabel *m_alerts = nullptr;
    QWidget *m_couriersCard;
    QLabel *m_couriers;
};

} // namespace sm

#endif

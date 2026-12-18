#include "homepage.h"

#include "chartview.h"
#include "money.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace sm {

namespace {

QFrame *card(QWidget *parent, const char *accent = nullptr)
{
    auto *frame = new QFrame(parent);
    frame->setProperty("role", QStringLiteral("card"));
    if (accent)
        frame->setProperty("accent", QString::fromLatin1(accent));
    return frame;
}

// A card with a title, a key figure and a line under it.
QFrame *figureCard(QWidget *parent, const QString &title, const char *name, QLabel **figure, QLabel **line,
                   const char *accent)
{
    QFrame *frame = card(parent, accent);
    ui::addShadow(frame); // FR-T3: the cards that hold figures have a soft shadow
    auto *layout = new QVBoxLayout(frame);
    QLabel *heading = ui::plainLabel(title, frame);
    heading->setProperty("role", QStringLiteral("cardTitle")); // tinted in the colourful style (FR-T3)
    layout->addWidget(heading);
    *figure = ui::figureLabel(QString(), frame);
    (*figure)->setObjectName(QString::fromLatin1(name));
    *line = ui::hintLabel(QString(), frame);
    (*line)->setObjectName(QString::fromLatin1(name) + QStringLiteral("Before"));
    (*line)->setWordWrap(true);
    layout->addWidget(*figure);
    layout->addWidget(*line);
    layout->addStretch();
    return frame;
}

} // namespace

HomePage::HomePage(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
    , m_admin(services.accounts.isAdmin())
{
    setObjectName(QStringLiteral("homePage"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 12, 22, 10);
    layout->addWidget(ui::headingLabel(T("pages.home"), this));
    m_welcome = ui::hintLabel(QString(), this);
    m_welcome->setObjectName(QStringLiteral("welcome"));
    m_welcome->setWordWrap(true);
    layout->addWidget(m_welcome);

    if (m_admin) {
        // Sales today, this week and this month, each against the same days before, and the month's gross profit.
        auto *figures = new QHBoxLayout;
        figures->setSpacing(12);
        figures->addWidget(figureCard(this, T("home.todayShop"), "todayTotal", &m_todayTotal, &m_todayBefore, "primary"),
                           1);
        figures->addWidget(figureCard(this, T("home.thisWeek"), "weekTotal", &m_weekTotal, &m_weekBefore, "info"), 1);
        figures->addWidget(figureCard(this, T("home.thisMonth"), "monthTotal", &m_monthTotal, &m_monthBefore, "violet"),
                           1);
        figures->addWidget(figureCard(this, T("home.grossProfitMonth"), "grossProfit", &m_profit, &m_margin, "success"),
                           1);
        layout->addLayout(figures);
        m_todayCount = nullptr;

        // The last 30 days beside what needs attention.
        QFrame *chartCard = card(this);
        auto *chartLayout = new QVBoxLayout(chartCard);
        m_chart = new ui::ChartView(chartCard);
        m_chart->setObjectName(QStringLiteral("lastDays"));
        m_chart->setMinimumHeight(220);
        chartLayout->addWidget(m_chart, 1);
        QFrame *alertsCard = card(this, "amber");
        auto *alertsLayout = new QVBoxLayout(alertsCard);
        alertsLayout->addWidget(ui::titleLabel(T("home.attention"), alertsCard));
        m_alerts = ui::plainLabel(QString(), alertsCard);
        m_alerts->setObjectName(QStringLiteral("alerts"));
        m_alerts->setWordWrap(true);
        m_alerts->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        alertsLayout->addWidget(m_alerts, 1);
        auto *middle = new QHBoxLayout;
        middle->setSpacing(12);
        middle->addWidget(chartCard, 3);
        middle->addWidget(alertsCard, 2);
        layout->addLayout(middle, 1);
    } else {
        // A clerk's own sales today (FR-S9).
        QFrame *today = card(this, "primary");
        auto *todayLayout = new QVBoxLayout(today);
        todayLayout->addWidget(ui::titleLabel(T("home.todayOwn"), today));
        m_todayTotal = ui::figureLabel(QString(), today);
        m_todayTotal->setObjectName(QStringLiteral("todayTotal"));
        m_todayCount = ui::plainLabel(QString(), today);
        m_todayCount->setObjectName(QStringLiteral("todayCount"));
        todayLayout->addWidget(m_todayTotal);
        todayLayout->addWidget(m_todayCount);
        layout->addWidget(today);
    }

    // The cash couriers hold from deliveries, and since when (FR-D4); shown only while some is held.
    m_couriersCard = card(this);
    auto *couriersLayout = new QHBoxLayout(m_couriersCard);
    auto *couriersText = new QVBoxLayout;
    couriersText->addWidget(ui::titleLabel(T("home.couriersHold"), m_couriersCard));
    m_couriers = ui::plainLabel(QString(), m_couriersCard);
    m_couriers->setObjectName(QStringLiteral("couriersHold"));
    couriersText->addWidget(m_couriers);
    couriersLayout->addLayout(couriersText, 1);
    auto *courierCash = ui::button(T("home.courierCash"), QStringLiteral("goCourierCash"), m_couriersCard);
    couriersLayout->addWidget(courierCash, 0, Qt::AlignBottom);
    layout->addWidget(m_couriersCard);

    auto *sell = ui::button(T("home.newSale"), QStringLiteral("newSale"), this);
    auto *returnGoods = ui::button(T("home.takeReturn"), QStringLiteral("goReturn"), this);
    auto *customers = ui::button(T("home.customers"), QStringLiteral("goCustomers"), this);
    auto *dayClose = ui::button(T("home.dayClose"), QStringLiteral("goDayClose"), this);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(sell);
    buttons->addWidget(returnGoods);
    buttons->addWidget(customers);
    buttons->addWidget(dayClose);
    buttons->addStretch();
    layout->addLayout(buttons);
    if (!m_admin)
        layout->addStretch();

    connect(sell, &QPushButton::clicked, this, &HomePage::sellRequested);
    connect(returnGoods, &QPushButton::clicked, this, &HomePage::returnRequested);
    connect(customers, &QPushButton::clicked, this, &HomePage::customersRequested);
    connect(dayClose, &QPushButton::clicked, this, &HomePage::dayCloseRequested);
    connect(courierCash, &QPushButton::clicked, this, &HomePage::courierCashRequested);
    refresh();
}

void HomePage::refresh()
{
    const User &user = m_services.accounts.currentUser();
    m_welcome->setText(T("home.welcome").arg(user.username, roleName(user.role), m_services.shopName()));
    const Currency home = m_services.currencies.home();
    if (m_admin) {
        refreshDashboard();
    } else {
        SaleFilter f;
        f.from = m_services.clock.today();
        f.to = f.from;
        f.status = 0;
        f.limit = 100000;
        qint64 total = 0;
        int count = 0;
        for (const Sale &s : m_services.sales.sales(f)) {
            total += s.total;
            ++count;
        }
        m_todayTotal->setText(formatMoney(total, home));
        m_todayCount->setText(T("home.salesCount", count));
    }

    QStringList held;
    for (const CourierCash &c : m_services.deliveries.cashHeld())
        held << T("home.courierHolds").arg(c.courierName, formatMoney(c.held, home), toStoredDate(c.since));
    m_couriers->setText(held.join(QLatin1Char('\n')));
    m_couriersCard->setVisible(!held.isEmpty());
}

void HomePage::showComparison(const SalesComparison &c, QLabel *figure, QLabel *before, const QString &beforeKey)
{
    const Currency home = m_services.currencies.home();
    figure->setText(formatMoney(c.now, home));
    QString line = T(beforeKey).arg(formatMoney(c.before, home));
    QString kind;
    if (c.before > 0 && c.now != c.before) {
        const qint64 change = mulDiv(qAbs(c.now - c.before), kPercentAll, c.before);
        line = c.now > c.before ? T("home.up").arg(line, formatPercent(change))
                                : T("home.down").arg(line, formatPercent(change));
        kind = c.now > c.before ? QStringLiteral("success") : QStringLiteral("danger");
    }
    before->setText(T("home.salesCount", c.sales) + QLatin1Char('\n') + line);
    ui::setStyleProperty(before, "kind", kind);
}

void HomePage::refreshDashboard()
{
    const Currency home = m_services.currencies.home();
    const Dashboard d = m_services.reports.dashboard();
    showComparison(d.today, m_todayTotal, m_todayBefore, SM_TEXT_KEY("home.yesterday"));
    showComparison(d.week, m_weekTotal, m_weekBefore, SM_TEXT_KEY("home.lastWeek"));
    showComparison(d.month, m_monthTotal, m_monthBefore, SM_TEXT_KEY("home.lastMonth"));
    m_profit->setText(formatMoney(d.grossProfitMonth, home));
    m_margin->setText(d.month.now != 0
                          ? T("home.margin").arg(formatPercent(mulDiv(d.grossProfitMonth, kPercentAll, d.month.now)))
                          : QString());
    m_chart->setChart(d.lastDays);

    // What needs attention, the most pressing first: the backups (FR-B1, FR-B2), then the shop.
    QStringList lines;
    const BackupStatus backup = m_services.backups.status();
    if (!backup.failure.isEmpty())
        lines << T("home.backupFailed").arg(backup.failure);
    if (backup.copyDue) {
        if (backup.lastCopy.isValid())
            lines << T("home.copyOld", backup.lastCopy.daysTo(m_services.clock.nowUtc()));
        else
            lines << T("home.copyNever");
    }
    if (d.lowStock > 0)
        lines << T("home.lowStock", d.lowStock);
    if (d.payablesOverdue > 0)
        lines << T("home.payablesOverdue", d.payablesOverdue);
    if (d.payablesDueSoon > 0)
        lines << T("home.payablesDueSoon", d.payablesDueSoon);
    if (d.receivablesOverdue > 0)
        lines << T("home.receivablesOverdue", d.receivablesOverdue).arg(formatMoney(d.receivablesOverdueAmount, home));
    if (!d.oldRates.isEmpty())
        lines << T("home.oldRates").arg(d.oldRates.join(QStringLiteral(", ")));
    for (const PriceChangeAlert &a : d.priceRises)
        lines << T("home.priceRise").arg(a.productName, a.supplierName, formatPercent(a.change), toStoredDate(a.date));
    if (d.deliveriesWaiting > 0 || d.deliveriesOut > 0)
        lines << T("home.deliveries").arg(d.deliveriesWaiting).arg(d.deliveriesOut);
    if (d.owedConsignors > 0)
        lines << T("home.owedConsignors").arg(formatMoney(d.owedConsignors, home));
    if (d.owedEshops > 0)
        lines << T("home.owedEshops").arg(formatMoney(d.owedEshops, home));
    if (d.owedCouriers > 0)
        lines << T("home.owedCouriers").arg(formatMoney(d.owedCouriers, home));
    if (d.storeCredit > 0)
        lines << T("home.storeCredit").arg(formatMoney(d.storeCredit, home));
    if (lines.isEmpty())
        lines << T("home.nothing");
    m_alerts->setText(lines.join(QLatin1Char('\n')));
}

} // namespace sm

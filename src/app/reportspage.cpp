#include "reportspage.h"

#include "error.h"
#include "productpicker.h"
#include "reportview.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QComboBox>
#include <QDateEdit>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

const int kOptionColumns = 4;

enum OptionPart { NotPart, PeriodPart, GroupingPart, ComparePart };

// Fills a list with a first item (data 0) and then the items, keeping the one chosen.
void fillList(QComboBox *combo, const QString &first, const QList<QPair<QString, qint64>> &items)
{
    const qint64 keep = combo->currentData().toLongLong();
    const bool blocked = combo->blockSignals(true);
    combo->clear();
    combo->addItem(first, qint64(0));
    for (const QPair<QString, qint64> &item : items)
        combo->addItem(item.first, item.second);
    combo->setCurrentIndex(qMax(0, ui::indexOfData(combo, keep)));
    combo->blockSignals(blocked);
}

QComboBox *makeCombo(const QString &objectName, QWidget *parent)
{
    auto *combo = new QComboBox(parent);
    combo->setObjectName(objectName);
    ui::limitComboWidth(combo);
    return combo;
}

} // namespace

ReportsPage::ReportsPage(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    setObjectName(QStringLiteral("reportsPage"));
    const QDate today = services.clock.today();

    // The list of reports, in their groups.
    m_list = new QTreeWidget(this);
    m_list->setObjectName(QStringLiteral("reportList"));
    m_list->setHeaderHidden(true);
    m_list->setRootIsDecorated(false);
    m_list->setFixedWidth(240);
    m_list->setIndentation(12);
    QMap<int, QTreeWidgetItem *> groups;
    for (const ReportInfo &info : reportList()) {
        QTreeWidgetItem *group = groups.value(int(info.group), nullptr);
        if (!group) {
            group = new QTreeWidgetItem(m_list, {reportGroupName(info.group)});
            group->setFlags(Qt::ItemIsEnabled);
            group->setFont(0, ui::themeFont(ui::FontStyle::Heading, ui::FontSize::Normal));
            groups.insert(int(info.group), group);
        }
        auto *item = new QTreeWidgetItem(group, {info.title});
        item->setData(0, Qt::UserRole, int(info.id));
        item->setToolTip(0, info.about);
    }
    m_list->expandAll();

    // The options: each a label above its box, laid out four to a row for the chosen report.
    m_about = ui::hintLabel(QString(), this);
    m_about->setObjectName(QStringLiteral("reportAbout"));
    m_about->setWordWrap(true);
    m_preset = makeCombo(QStringLiteral("periodPreset"), this);
    for (int p = 0; p < kPeriodPresetCount; ++p)
        m_preset->addItem(presetName(PeriodPreset(p)), p);
    m_preset->setCurrentIndex(int(PeriodPreset::ThisMonth));
    const ReportPeriod month = presetPeriod(PeriodPreset::ThisMonth, today);
    m_from = ui::dateEdit(QStringLiteral("from"), month.from, this);
    m_to = ui::dateEdit(QStringLiteral("to"), month.to, this);
    m_grouping = makeCombo(QStringLiteral("grouping"), this);
    for (int g = 0; g < kGroupingCount; ++g)
        m_grouping->addItem(groupingName(Grouping(g)), g);
    m_compare = makeCombo(QStringLiteral("compare"), this);
    for (int c = 0; c < 3; ++c)
        m_compare->addItem(compareName(Compare(c)), c);
    m_product = new ui::ProductPicker(services, this);
    m_product->setObjectName(QStringLiteral("product"));
    m_product->setIncludeInactive(true);
    m_product->setPlaceholderText(T("reportsPage.allProducts"));
    m_category = makeCombo(QStringLiteral("category"), this);
    m_brand = makeCombo(QStringLiteral("brand"), this);
    m_location = makeCombo(QStringLiteral("location"), this);
    m_supplier = makeCombo(QStringLiteral("supplier"), this);
    m_consignor = makeCombo(QStringLiteral("consignor"), this);
    m_customer = makeCombo(QStringLiteral("customer"), this);
    m_courier = makeCombo(QStringLiteral("courier"), this);
    m_eshop = makeCombo(QStringLiteral("eshop"), this);
    m_account = makeCombo(QStringLiteral("account"), this);
    m_movementKind = makeCombo(QStringLiteral("movementKind"), this);
    m_movementKind->addItem(T("reportsPage.allKinds"), QString());
    for (int k = 0; k < kMovementKindCount; ++k)
        m_movementKind->addItem(movementKindName(MovementKind(k)), movementKindCode(MovementKind(k)));
    m_stockBy = makeCombo(QStringLiteral("stockBy"), this);
    for (int s = 0; s < kStockByCount; ++s)
        m_stockBy->addItem(stockByName(StockBy(s)), s);
    m_days = new QSpinBox(this);
    m_days->setObjectName(QStringLiteral("days"));
    m_days->setRange(1, 3650);
    m_days->setValue(services.reports.slowMoverDays());

    addOption(T("reportsPage.period"), m_preset, NoFilter, PeriodPart);
    addOption(T("reportsPage.from"), m_from, NoFilter, PeriodPart);
    addOption(T("reportsPage.to"), m_to, NoFilter, PeriodPart);
    addOption(T("reportsPage.grouping"), m_grouping, NoFilter, GroupingPart);
    addOption(T("reportsPage.compare"), m_compare, NoFilter, ComparePart);
    addOption(T("reportsPage.stockBy"), m_stockBy, FilterStockBy, NotPart);
    addOption(T("reportsPage.days"), m_days, FilterDays, NotPart);
    addOption(T("reportsPage.movementKind"), m_movementKind, FilterMovementKind, NotPart);
    addOption(T("reportsPage.product"), m_product, FilterProduct, NotPart);
    addOption(T("reportsPage.category"), m_category, FilterCategory, NotPart);
    addOption(T("reportsPage.brand"), m_brand, FilterBrand, NotPart);
    addOption(T("reportsPage.location"), m_location, FilterLocation, NotPart);
    addOption(T("reportsPage.supplier"), m_supplier, FilterSupplier, NotPart);
    addOption(T("reportsPage.consignor"), m_consignor, FilterConsignor, NotPart);
    addOption(T("reportsPage.customer"), m_customer, FilterCustomer, NotPart);
    addOption(T("reportsPage.courier"), m_courier, FilterCourier, NotPart);
    addOption(T("reportsPage.eshop"), m_eshop, FilterEshop, NotPart);
    addOption(T("reportsPage.account"), m_account, FilterAccount, NotPart);
    m_optionsGrid = new QGridLayout;
    m_optionsGrid->setContentsMargins(0, 0, 0, 0);
    m_optionsGrid->setHorizontalSpacing(12);
    m_optionsGrid->setVerticalSpacing(6);
    for (int c = 0; c < kOptionColumns; ++c)
        m_optionsGrid->setColumnStretch(c, 1);

    auto *show = ui::button(T("reportsPage.show"), QStringLiteral("showReport"), this);
    m_chart = ui::button(T("reportsPage.showChart"), QStringLiteral("chartToggle"), this);
    m_csv = ui::button(T("csv.save"), QStringLiteral("saveCsv"), this);
    m_print = ui::button(T("reportsPage.print"), QStringLiteral("print"), this);
    m_pdf = ui::button(T("reportsPage.savePdf"), QStringLiteral("savePdf"), this);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(show);
    buttons->addWidget(m_chart);
    buttons->addStretch();
    buttons->addWidget(m_csv);
    buttons->addWidget(m_print);
    buttons->addWidget(m_pdf);
    m_message = new ui::MessageLine(this);
    m_view = new ui::ReportView(this);

    auto *right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->addWidget(m_about);
    right->addLayout(m_optionsGrid);
    right->addLayout(buttons);
    right->addWidget(m_message);
    right->addWidget(m_view, 1);
    auto *body = new QHBoxLayout;
    body->setSpacing(16);
    body->addWidget(m_list);
    body->addLayout(right, 1);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 12, 22, 10);
    layout->addWidget(ui::headingLabel(T("pages.reports"), this));
    layout->addLayout(body, 1);

    connect(m_list, &QTreeWidget::itemClicked, this, &ReportsPage::reportClicked);
    connect(m_list, &QTreeWidget::itemActivated, this, &ReportsPage::reportClicked);
    connect(m_preset, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ReportsPage::presetChanged);
    connect(m_from, &QDateEdit::dateChanged, this, &ReportsPage::dateEdited);
    connect(m_to, &QDateEdit::dateChanged, this, &ReportsPage::dateEdited);
    for (QComboBox *combo : {m_grouping, m_compare, m_category, m_brand, m_location, m_supplier, m_consignor,
                             m_customer, m_courier, m_eshop, m_account, m_movementKind, m_stockBy})
        connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ReportsPage::optionChanged);
    connect(m_product, &ui::ProductPicker::productChosen, this, &ReportsPage::optionChanged);
    connect(show, &QPushButton::clicked, this, &ReportsPage::showReport);
    connect(m_chart, &QPushButton::clicked, this, &ReportsPage::toggleChart);
    connect(m_csv, &QPushButton::clicked, this, &ReportsPage::saveCsv);
    connect(m_print, &QPushButton::clicked, this, &ReportsPage::print);
    connect(m_pdf, &QPushButton::clicked, this, &ReportsPage::savePdf);

    fillChoices();
    chooseReport(ReportId::SalesSummary);
}

QWidget *ReportsPage::addOption(const QString &label, QWidget *control, int filter, int part)
{
    auto *cell = new QWidget(this);
    auto *layout = new QVBoxLayout(cell);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    layout->addWidget(ui::plainLabel(label, cell));
    layout->addWidget(control);
    cell->hide();
    m_options.append({cell, filter, part});
    return cell;
}

void ReportsPage::fillChoices()
{
    m_quiet = true;
    const ReportInfo info = reportInfo(m_current);
    auto firstItem = [&info](int filter) {
        return (info.required & filter) ? T("reportsPage.choose") : T("reportsPage.all");
    };
    QList<QPair<QString, qint64>> items;
    for (const Category &c : m_services.lists.categories(false))
        items.append({c.path.isEmpty() ? c.name : c.path, c.id});
    fillList(m_category, firstItem(FilterCategory), items);
    items.clear();
    for (const ListItem &b : m_services.lists.items(ListKind::Brand, false))
        items.append({b.name, b.id});
    fillList(m_brand, firstItem(FilterBrand), items);
    items.clear();
    for (const Location &l : m_services.lists.locations(false))
        items.append({l.name, l.id});
    fillList(m_location, firstItem(FilterLocation), items);
    items.clear();
    QList<QPair<QString, qint64>> consignors;
    for (const Supplier &s : m_services.suppliers.suppliers(false)) {
        items.append({s.name, s.id});
        if (s.consigns)
            consignors.append({s.name, s.id});
    }
    fillList(m_supplier, firstItem(FilterSupplier), items);
    fillList(m_consignor, firstItem(FilterConsignor), consignors);
    items.clear();
    for (const CustomerRow &r : m_services.customers.customers(QString(), true))
        items.append({r.customer.displayName(), r.customer.id});
    fillList(m_customer, firstItem(FilterCustomer), items);
    items.clear();
    for (const Courier &c : m_services.deliveries.couriers(false))
        items.append({c.name, c.id});
    fillList(m_courier, firstItem(FilterCourier), items);
    items.clear();
    for (const Eshop &e : m_services.eshops.eshops(false))
        items.append({e.name, e.id});
    fillList(m_eshop, firstItem(FilterEshop), items);
    items.clear();
    for (const MoneyAccount &a : m_services.money.accounts(false))
        items.append({a.name.contains(a.currency) ? a.name : QStringLiteral("%1 (%2)").arg(a.name, a.currency), a.id});
    fillList(m_account, firstItem(FilterAccount), items);
    m_quiet = false;
}

void ReportsPage::layOutOptions(const ReportInfo &info)
{
    for (const Option &o : m_options) {
        m_optionsGrid->removeWidget(o.cell);
        o.cell->hide();
    }
    int n = 0;
    for (const Option &o : m_options) {
        bool shown = false;
        if (o.part == PeriodPart)
            shown = info.usesPeriod;
        else if (o.part == GroupingPart)
            shown = info.usesGrouping;
        else if (o.part == ComparePart)
            shown = info.usesCompare;
        else
            shown = (info.filters & o.filter) != 0;
        if (!shown)
            continue;
        m_optionsGrid->addWidget(o.cell, n / kOptionColumns, n % kOptionColumns);
        o.cell->show();
        ++n;
    }
}

void ReportsPage::chooseReport(ReportId id)
{
    m_current = id;
    const ReportInfo info = reportInfo(id);
    for (int g = 0; g < m_list->topLevelItemCount(); ++g) {
        QTreeWidgetItem *group = m_list->topLevelItem(g);
        for (int i = 0; i < group->childCount(); ++i) {
            if (group->child(i)->data(0, Qt::UserRole).toInt() == int(id))
                m_list->setCurrentItem(group->child(i));
        }
    }
    m_about->setText(info.about);
    fillChoices();
    layOutOptions(info);
    m_message->clearMessage();
    if (missingRequired(info))
        m_view->clearReport(T("reportsPage.chooseFirst"));
    else
        showReport();
    updateButtons();
}

void ReportsPage::reportClicked()
{
    QTreeWidgetItem *item = m_list->currentItem();
    if (!item || !item->parent())
        return;
    const ReportId id = ReportId(item->data(0, Qt::UserRole).toInt());
    if (id != m_current || !m_view->hasReport())
        chooseReport(id);
}

void ReportsPage::refresh()
{
    fillChoices();
    if (m_view->hasReport())
        showReport();
}

bool ReportsPage::missingRequired(const ReportInfo &info) const
{
    const ReportOptions o = options();
    return ((info.required & FilterCustomer) && o.customerId == 0)
           || ((info.required & FilterSupplier) && o.supplierId == 0)
           || ((info.required & FilterConsignor) && o.supplierId == 0)
           || ((info.required & FilterEshop) && o.eshopId == 0)
           || ((info.required & FilterCourier) && o.courierId == 0)
           || ((info.required & FilterAccount) && o.accountId == 0);
}

ReportOptions ReportsPage::options() const
{
    const ReportInfo info = reportInfo(m_current);
    ReportOptions o;
    o.period.from = m_from->date();
    o.period.to = m_to->date();
    o.grouping = Grouping(m_grouping->currentData().toInt());
    o.compare = Compare(m_compare->currentData().toInt());
    if (info.filters & FilterProduct)
        o.productId = m_product->text().trimmed().isEmpty() ? 0 : m_product->productId();
    if (info.filters & FilterCategory)
        o.categoryId = m_category->currentData().toLongLong();
    if (info.filters & FilterBrand)
        o.brandId = m_brand->currentData().toLongLong();
    if (info.filters & FilterLocation)
        o.locationId = m_location->currentData().toLongLong();
    if (info.filters & FilterSupplier)
        o.supplierId = m_supplier->currentData().toLongLong();
    if (info.filters & FilterConsignor)
        o.supplierId = m_consignor->currentData().toLongLong();
    if (info.filters & FilterCustomer)
        o.customerId = m_customer->currentData().toLongLong();
    if (info.filters & FilterCourier)
        o.courierId = m_courier->currentData().toLongLong();
    if (info.filters & FilterEshop)
        o.eshopId = m_eshop->currentData().toLongLong();
    if (info.filters & FilterAccount)
        o.accountId = m_account->currentData().toLongLong();
    if (info.filters & FilterMovementKind)
        o.movementKind = m_movementKind->currentData().toString();
    o.stockBy = StockBy(m_stockBy->currentData().toInt());
    if (info.filters & FilterDays)
        o.days = m_days->value();
    return o;
}

void ReportsPage::showReport()
{
    const ReportInfo info = reportInfo(m_current);
    try {
        if ((info.filters & FilterDays) && m_days->value() != m_services.reports.slowMoverDays())
            m_services.reports.setSlowMoverDays(m_days->value());
        m_view->setReport(m_services.reports.build(m_current, options()));
        m_message->clearMessage();
    } catch (const Error &e) {
        m_view->clearReport(QString());
        m_message->showError(e, this);
    }
    updateButtons();
}

void ReportsPage::presetChanged()
{
    const PeriodPreset preset = PeriodPreset(m_preset->currentData().toInt());
    if (preset == PeriodPreset::Custom)
        return;
    const ReportPeriod period = presetPeriod(preset, m_services.clock.today());
    m_quiet = true;
    m_from->setDate(period.from);
    m_to->setDate(period.to);
    m_quiet = false;
    optionChanged();
}

void ReportsPage::dateEdited()
{
    if (m_quiet)
        return;
    // Dates typed by hand make a period of their own; Show runs the report with them.
    const bool blocked = m_preset->blockSignals(true);
    m_preset->setCurrentIndex(m_preset->findData(int(PeriodPreset::Custom)));
    m_preset->blockSignals(blocked);
}

void ReportsPage::optionChanged()
{
    if (m_quiet)
        return;
    const ReportInfo info = reportInfo(m_current);
    if (missingRequired(info)) {
        m_view->clearReport(T("reportsPage.chooseFirst"));
        updateButtons();
        return;
    }
    showReport();
}

void ReportsPage::toggleChart()
{
    m_view->setChartShown(!m_view->chartShown());
    updateButtons();
}

void ReportsPage::updateButtons()
{
    const bool has = m_view->hasReport();
    const bool chart = has && m_view->report().chart.kind != ReportChart::None;
    m_chart->setVisible(chart);
    m_chart->setText(m_view->chartShown() ? T("reportsPage.showTables") : T("reportsPage.showChart"));
    m_csv->setEnabled(has);
    m_print->setEnabled(has);
    m_pdf->setEnabled(has);
}

void ReportsPage::saveCsv()
{
    if (m_view->hasReport())
        ui::saveReportCsv(this, m_view->report(), m_message);
}

void ReportsPage::print()
{
    if (m_view->hasReport())
        ui::printReportOn(m_services, m_view->report(), m_message);
}

void ReportsPage::savePdf()
{
    if (m_view->hasReport())
        ui::saveReportAsPdf(this, m_services, m_view->report(), m_message);
}

} // namespace sm

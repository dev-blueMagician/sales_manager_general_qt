#include "productspage.h"

#include "countstab.h"
#include "csv.h"
#include "labelstab.h"
#include "error.h"
#include "stocktabs.h"
#include "quantity.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSet>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

ProductsTab::ProductsTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
    , m_admin(services.accounts.isAdmin())
{
    const Currency home = m_services.currencies.home();

    // The list
    m_search = new QLineEdit(this);
    m_search->setObjectName(QStringLiteral("search"));
    m_search->setPlaceholderText(T("products.searchPlaceholder"));
    m_search->setClearButtonEnabled(true);
    m_categoryFilter = new QComboBox(this);
    m_categoryFilter->setObjectName(QStringLiteral("categoryFilter"));
    m_categoryFilter->setMinimumWidth(170);
    m_showInactive = new QCheckBox(T("products.showInactive"), this);
    m_showInactive->setObjectName(QStringLiteral("showInactive"));
    auto *filters = new QHBoxLayout;
    filters->addWidget(m_search, 1);
    filters->addWidget(m_categoryFilter);
    filters->addWidget(m_showInactive);
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("products"));
    ui::setUpTable(m_table, {T("products.code"), T("products.name"), T("products.category"), T("products.unit"),
                             T("lowStock.onHand"), T("products.sellingPrice"), T("products.barcodes")});
    auto *left = new QVBoxLayout;
    left->addLayout(filters);
    left->addWidget(m_table, 1);
    if (m_admin) {
        auto *importButton = ui::button(T("products.import"), QStringLiteral("importProducts"), this);
        auto *templateButton = ui::button(T("products.template"), QStringLiteral("saveTemplate"), this);
        auto *csvButton = ui::button(T("csv.save"), QStringLiteral("saveCsv"), this);
        auto *tools = new QHBoxLayout;
        tools->addWidget(importButton);
        tools->addWidget(templateButton);
        tools->addStretch();
        tools->addWidget(csvButton);
        left->addLayout(tools);
        connect(importButton, &QPushButton::clicked, this, &ProductsTab::importProducts);
        connect(templateButton, &QPushButton::clicked, this, &ProductsTab::saveTemplate);
        connect(csvButton, &QPushButton::clicked, this, &ProductsTab::saveCsv);
    }

    // The product
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("productTabs"));
    auto *details = new QWidget(m_tabs);
    m_code = new QLineEdit(details);
    m_code->setObjectName(QStringLiteral("code"));
    m_name = new QLineEdit(details);
    m_name->setObjectName(QStringLiteral("name"));
    m_category = new QComboBox(details);
    m_category->setObjectName(QStringLiteral("category"));
    m_brand = new QComboBox(details);
    m_brand->setObjectName(QStringLiteral("brand"));
    m_unit = new QComboBox(details);
    m_unit->setObjectName(QStringLiteral("unit"));
    m_selling = new ui::NumberEdit(home.decimals, details);
    m_selling->setObjectName(QStringLiteral("sellingPrice"));
    m_cost = new ui::NumberEdit(home.decimals, details);
    m_cost->setObjectName(QStringLiteral("costPrice"));
    m_margin = ui::hintLabel(QString(), details);
    m_margin->setObjectName(QStringLiteral("margin"));
    m_reorderLevel = new ui::QuantityEdit(0, details);
    m_reorderLevel->setObjectName(QStringLiteral("reorderLevel"));
    m_reorderQuantity = new ui::QuantityEdit(0, details);
    m_reorderQuantity->setObjectName(QStringLiteral("reorderQuantity"));
    m_shelf = new QLineEdit(details);
    m_shelf->setObjectName(QStringLiteral("shelf"));
    m_notes = new QLineEdit(details);
    m_notes->setObjectName(QStringLiteral("notes"));
    m_supplier = new QComboBox(details);
    m_supplier->setObjectName(QStringLiteral("supplier"));
    // The code and the shelf share a row, so the supplier fits in the window's first size (NFR-7).
    auto *codeRow = new QWidget(details);
    auto *codeLayout = new QHBoxLayout(codeRow);
    codeLayout->setContentsMargins(0, 0, 0, 0);
    codeLayout->addWidget(m_code, 1);
    codeLayout->addWidget(ui::plainLabel(T("products.shelf"), codeRow));
    codeLayout->addWidget(m_shelf, 1);
    QLabel *sellingSuffix = nullptr;
    QLabel *costSuffix = nullptr;
    // The reorder level and quantity share a row, so the form fits the window's first size (NFR-7).
    auto *reorderRow = new QWidget(details);
    auto *reorderLayout = new QHBoxLayout(reorderRow);
    reorderLayout->setContentsMargins(0, 0, 0, 0);
    reorderLayout->addWidget(ui::withSuffix(m_reorderLevel, &m_levelSuffix, reorderRow), 1);
    reorderLayout->addWidget(ui::plainLabel(T("products.reorderQuantity"), reorderRow));
    reorderLayout->addWidget(ui::withSuffix(m_reorderQuantity, &m_quantitySuffix, reorderRow), 1);
    auto *form = new QFormLayout(details);
    form->setVerticalSpacing(6);
    form->addRow(T("products.code"), codeRow);
    form->addRow(T("products.name"), m_name);
    form->addRow(T("products.category"), m_category);
    form->addRow(T("products.brand"), m_brand);
    form->addRow(T("products.unit"), m_unit);
    form->addRow(T("products.sellingPrice"), ui::withSuffix(m_selling, &sellingSuffix, details));
    QWidget *costRow = ui::withSuffix(m_cost, &costSuffix, details);
    form->addRow(T("products.costPrice"), costRow);
    form->addRow(QString(), m_margin);
    form->addRow(T("products.reorderLevel"), reorderRow);
    form->addRow(T("products.supplier"), m_supplier);
    form->addRow(T("products.notes"), m_notes);
    sellingSuffix->setText(home.code);
    costSuffix->setText(home.code);
    m_tabs->addTab(details, T("products.detailsTab"));

    auto *barcodesTab = new QWidget(m_tabs);
    m_barcodes = new QListWidget(barcodesTab);
    m_barcodes->setObjectName(QStringLiteral("barcodeList"));
    m_barcode = new QLineEdit(barcodesTab);
    m_barcode->setObjectName(QStringLiteral("barcode"));
    m_barcode->setPlaceholderText(T("products.barcodePlaceholder"));
    m_barcodeButtons = new QWidget(barcodesTab);
    auto *add = ui::button(T("products.addBarcode"), QStringLiteral("addBarcode"), m_barcodeButtons);
    auto *inStore = ui::button(T("products.inStoreBarcode"), QStringLiteral("addInStoreBarcode"), m_barcodeButtons);
    auto *remove = ui::button(T("products.removeBarcode"), QStringLiteral("removeBarcode"), m_barcodeButtons);
    auto *barcodeButtons = new QHBoxLayout(m_barcodeButtons);
    barcodeButtons->setContentsMargins(0, 0, 0, 0);
    barcodeButtons->addWidget(add);
    barcodeButtons->addWidget(inStore);
    barcodeButtons->addWidget(remove);
    barcodeButtons->addStretch();
    auto *barcodesLayout = new QVBoxLayout(barcodesTab);
    barcodesLayout->addWidget(m_barcodes, 1);
    barcodesLayout->addWidget(m_barcode);
    barcodesLayout->addWidget(m_barcodeButtons);
    barcodesLayout->addWidget(ui::hintLabel(T("products.barcodeHint"), barcodesTab));
    m_tabs->addTab(barcodesTab, T("products.barcodesTab"));

    auto *historyTab = new QWidget(m_tabs);
    m_history = new QTableWidget(historyTab);
    m_history->setObjectName(QStringLiteral("priceHistory"));
    ui::setUpTable(m_history, {T("products.when"), T("products.whichPrice"), T("products.oldPrice"),
                               T("products.newPrice"), T("products.who")});
    auto *historyLayout = new QVBoxLayout(historyTab);
    historyLayout->addWidget(m_history);
    if (m_admin)
        m_tabs->addTab(historyTab, T("products.historyTab"));
    else
        historyTab->hide();

    // Admins see a consigned product's terms (FR-N1) and the commission each e-shop takes on it (FR-E2).
    auto *channelsTab = new QWidget(m_tabs);
    m_consignedInfo = ui::plainLabel(QString(), channelsTab);
    m_consignedInfo->setObjectName(QStringLiteral("consignedInfo"));
    m_consignedInfo->setWordWrap(true);
    m_eshopRules = new QTableWidget(channelsTab);
    m_eshopRules->setObjectName(QStringLiteral("eshopRules"));
    ui::setUpTable(m_eshopRules, {T("products.eshop"), T("products.eshopCommission"), T("products.eshopPrice")});
    ui::stretchColumn(m_eshopRules, 1);
    auto *channelsLayout = new QVBoxLayout(channelsTab);
    channelsLayout->addWidget(m_consignedInfo);
    channelsLayout->addWidget(m_eshopRules, 1);
    channelsLayout->addWidget(ui::hintLabel(T("products.channelsHint"), channelsTab));
    if (m_admin)
        m_tabs->addTab(channelsTab, T("products.channelsTab"));
    else
        channelsTab->hide();

    auto *newButton = ui::button(T("products.new"), QStringLiteral("newProduct"), this);
    m_save = ui::button(T("common.save"), QStringLiteral("save"), this);
    m_toggle = ui::button(T("common.deactivate"), QStringLiteral("deactivateProduct"), this);
    m_delete = ui::button(T("common.delete"), QStringLiteral("deleteProduct"), this);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(newButton);
    buttons->addWidget(m_save);
    buttons->addStretch();
    buttons->addWidget(m_toggle);
    buttons->addWidget(m_delete);
    m_message = new ui::MessageLine(this);
    auto *right = new QVBoxLayout;
    m_stockInfo = ui::hintLabel(QString(), this);
    m_stockInfo->setObjectName(QStringLiteral("stockInfo"));
    right->addWidget(m_stockInfo);
    right->addWidget(m_tabs, 1);
    right->addLayout(buttons);
    right->addWidget(m_message);
    auto *rightPanel = new QWidget(this);
    rightPanel->setLayout(right);
    rightPanel->setFixedWidth(440);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(left, 1);
    layout->addWidget(rightPanel);

    if (!m_admin) {
        // Clerks look products up: no costs, no changes (FR-A4).
        costRow->hide();
        form->labelForField(costRow)->hide();
        m_supplier->hide();
        form->labelForField(m_supplier)->hide();
        m_margin->hide();
        for (QLineEdit *e : {m_code, m_name, m_shelf, m_notes, static_cast<QLineEdit *>(m_selling),
                             static_cast<QLineEdit *>(m_reorderLevel), static_cast<QLineEdit *>(m_reorderQuantity)})
            e->setReadOnly(true);
        for (QComboBox *c : {m_category, m_brand, m_unit})
            c->setEnabled(false);
        m_barcode->hide();
        m_barcodeButtons->hide();
        newButton->hide();
        m_save->hide();
        m_toggle->hide();
        m_delete->hide();
    }

    connect(m_search, &QLineEdit::textChanged, this, &ProductsTab::filterChanged);
    connect(m_categoryFilter, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ProductsTab::filterChanged);
    connect(m_showInactive, &QCheckBox::toggled, this, &ProductsTab::filterChanged);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &ProductsTab::productChosen);
    connect(m_unit, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ProductsTab::unitChanged);
    connect(m_selling, &ui::NumberEdit::valueEdited, this, &ProductsTab::pricesChanged);
    connect(m_cost, &ui::NumberEdit::valueEdited, this, &ProductsTab::pricesChanged);
    connect(newButton, &QPushButton::clicked, this, &ProductsTab::newProduct);
    connect(m_save, &QPushButton::clicked, this, &ProductsTab::save);
    connect(m_toggle, &QPushButton::clicked, this, &ProductsTab::toggleActive);
    connect(m_delete, &QPushButton::clicked, this, &ProductsTab::deleteProduct);
    connect(add, &QPushButton::clicked, this, &ProductsTab::addBarcode);
    connect(m_barcode, &QLineEdit::returnPressed, this, &ProductsTab::addBarcode);
    connect(inStore, &QPushButton::clicked, this, &ProductsTab::addInStoreBarcode);
    connect(remove, &QPushButton::clicked, this, &ProductsTab::removeBarcode);

    fillChoices();
    refresh();
    if (m_table->rowCount() == 0 && m_admin)
        newProduct();
}

void ProductsTab::fillChoices()
{
    const qint64 filterKeep = m_categoryFilter->currentData().toLongLong();
    m_categoryFilter->blockSignals(true);
    m_categoryFilter->clear();
    m_categoryFilter->addItem(T("products.allCategories"), qint64(0));
    for (const Category &c : m_services.lists.categories(true))
        m_categoryFilter->addItem(c.path, c.id);
    m_categoryFilter->setCurrentIndex(qMax(0, ui::indexOfData(m_categoryFilter, filterKeep)));
    m_categoryFilter->blockSignals(false);

    m_category->clear();
    m_category->addItem(T("products.noCategory"), qint64(0));
    for (const Category &c : m_services.lists.categories(true))
        m_category->addItem(c.path, c.id);
    m_brand->clear();
    m_brand->addItem(T("products.noBrand"), qint64(0));
    for (const ListItem &b : m_services.lists.items(ListKind::Brand, true))
        m_brand->addItem(b.name, b.id);
    m_supplier->clear();
    m_supplier->addItem(T("products.noSupplier"), qint64(0));
    for (const Supplier &sp : m_services.suppliers.suppliers(true))
        m_supplier->addItem(sp.name, sp.id);
    m_unit->blockSignals(true);
    m_unit->clear();
    for (const Unit &u : m_services.lists.units(true))
        m_unit->addItem(QStringLiteral("%1 (%2)").arg(u.name, u.symbol), u.id);
    m_unit->blockSignals(false);
}

void ProductsTab::refresh()
{
    fillChoices();
    filterChanged();
    if (m_id != 0)
        showProduct(m_id);
}

void ProductsTab::filterChanged()
{
    ProductFilter f;
    f.text = m_search->text();
    f.categoryId = m_categoryFilter->currentData().toLongLong();
    f.includeInactive = m_showInactive->isChecked();
    const Currency home = m_services.currencies.home();
    const QList<Product> products = m_services.products.products(f);
    m_table->blockSignals(true);
    m_table->setRowCount(products.size());
    for (int i = 0; i < products.size(); ++i) {
        const Product &p = products.at(i);
        ui::setCell(m_table, i, 0, p.code);
        ui::setRowId(m_table, i, p.id);
        ui::setCell(m_table, i, 1, p.name);
        ui::setCell(m_table, i, 2, p.categoryPath);
        ui::setCell(m_table, i, 3, p.unitSymbol);
        ui::setCell(m_table, i, 4, formatQuantity(m_services.stock.onHandForSale(p.id)), true);
        ui::setCell(m_table, i, 5, formatAmount(p.sellingPrice, home.decimals), true);
        ui::setCell(m_table, i, 6, p.barcodes.join(QStringLiteral(", ")));
        if (!p.active)
            ui::greyRow(m_table, i);
    }
    m_table->resizeColumnsToContents();
    ui::selectRowById(m_table, m_id);
    m_table->blockSignals(false);
}

void ProductsTab::productChosen()
{
    const qint64 id = ui::selectedRowId(m_table);
    if (id != 0 && id != m_id)
        showProduct(id);
}

void ProductsTab::showProduct(qint64 id)
{
    Product p;
    try {
        p = m_services.products.product(id);
    } catch (const Error &e) {
        m_message->showError(e.message());
        return;
    }
    m_id = id;
    m_code->setText(p.code);
    m_name->setText(p.name);
    // An inactive choice the product still has stays shown.
    if (p.categoryId != 0 && ui::indexOfData(m_category, p.categoryId) < 0)
        m_category->addItem(p.categoryPath, p.categoryId);
    m_category->setCurrentIndex(qMax(0, ui::indexOfData(m_category, p.categoryId)));
    if (p.brandId != 0 && ui::indexOfData(m_brand, p.brandId) < 0)
        m_brand->addItem(p.brandName, p.brandId);
    m_brand->setCurrentIndex(qMax(0, ui::indexOfData(m_brand, p.brandId)));
    if (p.supplierId != 0 && ui::indexOfData(m_supplier, p.supplierId) < 0)
        m_supplier->addItem(p.supplierName, p.supplierId);
    m_supplier->setCurrentIndex(qMax(0, ui::indexOfData(m_supplier, p.supplierId)));
    if (ui::indexOfData(m_unit, p.unitId) < 0)
        m_unit->addItem(QStringLiteral("%1 (%2)").arg(p.unitName, p.unitSymbol), p.unitId);
    m_unit->setCurrentIndex(ui::indexOfData(m_unit, p.unitId));
    unitChanged();
    m_selling->setValue(p.sellingPrice);
    m_cost->setValue(p.costPrice);
    m_reorderLevel->setQuantity(p.reorderLevel);
    m_reorderQuantity->setQuantity(p.reorderQuantity);
    m_shelf->setText(p.shelf);
    m_notes->setText(p.notes);
    m_barcodes->clear();
    m_barcodes->addItems(p.barcodes);
    m_toggle->setText(p.active ? T("common.deactivate") : T("common.activate"));
    m_toggle->setObjectName(p.active ? QStringLiteral("deactivateProduct") : QStringLiteral("activateProduct"));
    ui::applyButtonVariant(m_toggle);
    m_toggle->setEnabled(true);
    m_delete->setEnabled(true);
    m_barcodeButtons->setEnabled(true);
    m_barcode->setEnabled(true);
    pricesChanged();
    showHistory();
    showChannels(p);
    // "On hand 12 pcs: Shop 10, Back room 2. Value 96.00" (the value for admins only).
    QStringList where;
    for (const StockLevel &l : m_services.stock.levels(id))
        where << QStringLiteral("%1 %2").arg(l.locationName, formatQuantity(l.quantity));
    QString info = T("products.onHandInfo")
                       .arg(formatQuantity(m_services.stock.onHandForSale(id)), p.unitSymbol,
                            where.isEmpty() ? T("products.nowhere") : where.join(QStringLiteral(", ")));
    if (m_admin)
        info += QLatin1Char(' ') + T("products.valueInfo")
                                       .arg(formatMoney(m_services.stock.position(id).value, m_services.currencies.home()));
    m_stockInfo->setText(info);
    ui::selectRowById(m_table, id);
}

void ProductsTab::showChannels(const Product &p)
{
    if (!m_admin)
        return;
    const Currency home = m_services.currencies.home();
    if (p.consignorId == 0) {
        m_consignedInfo->setText(T("products.shopsOwn"));
    } else {
        const PayoutRule rule = m_services.consignment.ruleFor(p);
        m_consignedInfo->setText(T("products.consignedBy")
                                     .arg(p.consignorName,
                                          rule.set ? payoutRuleText(rule, home) : T("consignmentPage.noRule"),
                                          p.minPrice >= 0 ? formatMoney(p.minPrice, home) : T("consignment.noMinimum")));
    }
    const QList<Eshop> eshops = m_services.eshops.eshops(true);
    QSet<qint64> listedOn;
    for (const EshopListing &l : m_services.eshops.listingsForProduct(p.id))
        listedOn.insert(l.eshopId);
    m_eshopRules->setRowCount(eshops.size());
    for (int i = 0; i < eshops.size(); ++i) {
        const Eshop &e = eshops.at(i);
        const qint64 listed = m_services.eshops.listedPrice(e.id, p.id);
        const bool isListed = listedOn.contains(e.id);
        ui::setCell(m_eshopRules, i, 0, e.name);
        ui::setCell(m_eshopRules, i, 1, appliedCommissionText(m_services.eshops.commissionFor(e.id, p.id), home));
        ui::setCell(m_eshopRules, i, 2, !isListed     ? T("products.notListed")
                                        : listed >= 0 ? formatAmount(listed, home.decimals)
                                                      : T("eshops.storePrice"),
                    true);
    }
}

void ProductsTab::newProduct()
{
    m_id = 0;
    m_table->clearSelection();
    m_code->setText(m_services.products.nextCode());
    m_name->clear();
    m_category->setCurrentIndex(0);
    m_brand->setCurrentIndex(0);
    m_supplier->setCurrentIndex(0);
    m_unit->setCurrentIndex(0);
    unitChanged();
    m_selling->clear();
    m_cost->clear();
    m_reorderLevel->clear();
    m_reorderQuantity->clear();
    m_shelf->clear();
    m_notes->clear();
    m_barcodes->clear();
    m_toggle->setEnabled(false);
    m_delete->setEnabled(false);
    m_barcodeButtons->setEnabled(false);
    m_barcode->setEnabled(false);
    m_history->setRowCount(0);
    m_consignedInfo->clear();
    m_eshopRules->setRowCount(0);
    m_stockInfo->setText(T("products.newHint"));
    m_tabs->setCurrentIndex(0);
    m_message->clearMessage();
    pricesChanged();
    m_name->setFocus();
}

void ProductsTab::unitChanged()
{
    const qint64 unitId = m_unit->currentData().toLongLong();
    if (unitId == 0)
        return;
    try {
        const Unit u = m_services.lists.unit(unitId);
        m_reorderLevel->setDecimals(u.decimals);
        m_reorderQuantity->setDecimals(u.decimals);
        m_levelSuffix->setText(u.symbol);
        m_quantitySuffix->setText(u.symbol);
    } catch (const Error &) {
    }
}

void ProductsTab::pricesChanged()
{
    qint64 price = 0;
    qint64 cost = 0;
    if (!m_selling->value(&price) || !m_cost->value(&cost) || price <= 0 || cost <= 0) {
        m_margin->setText(QString());
        return;
    }
    // Margin is the profit as a share of the price; markup is the profit as a share of the cost.
    const qint64 margin = mulDiv(price - cost, kPercentAll, price);
    const qint64 markup = mulDiv(price - cost, kPercentAll, cost);
    m_margin->setText(T("products.marginHint").arg(formatPercent(margin), formatPercent(markup)));
}

void ProductsTab::importProducts()
{
    const QString path = QFileDialog::getOpenFileName(
        this, T("products.import"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        T("csv.filter"));
    if (path.isEmpty())
        return;
    importFrom(path);
}

void ProductsTab::importFrom(const QString &path)
{
    try {
        const ImportResult checked = m_services.productImport.check(path);
        if (!checked.ok()) {
            const int shown = qMin(checked.problems.size(), 12);
            QStringList lines = checked.problems.mid(0, shown);
            if (checked.problems.size() > shown)
                lines << T("products.importMore", checked.problems.size() - shown);
            ui::inform(this, T("products.importProblems") + QStringLiteral("\n\n") + lines.join(QLatin1Char('\n')));
            m_message->showError(T("products.importNothing"));
            return;
        }
        if (!ui::confirm(this, T("products.importConfirm", checked.products).arg(checked.withStock)))
            return;
        const ImportResult done = m_services.productImport.import(path);
        refresh();
        m_message->showOk(T("products.imported", done.products));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void ProductsTab::saveTemplate()
{
    const QString path = askCsvPath(this, QStringLiteral("products-template.csv"));
    if (path.isEmpty())
        return;
    try {
        m_services.productImport.writeTemplate(path);
        m_message->showOk(T("csv.saved").arg(QDir::toNativeSeparators(path)));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void ProductsTab::saveCsv()
{
    const QString path = askCsvPath(this, QStringLiteral("products.csv"));
    if (path.isEmpty())
        return;
    // The same columns the import reads, so the file can be edited and imported elsewhere.
    QList<QStringList> rows;
    rows << ProductImport::headers();
    const Currency home = m_services.currencies.home();
    ProductFilter f;
    f.includeInactive = m_showInactive->isChecked();
    for (const Product &p : m_services.products.products(f)) {
        rows << QStringList{p.code,
                            p.name,
                            p.categoryPath,
                            p.brandName,
                            p.unitSymbol,
                            formatAmount(p.sellingPrice, home.decimals).remove(QLatin1Char(',')),
                            formatAmount(p.costPrice, home.decimals).remove(QLatin1Char(',')),
                            p.barcodes.value(0),
                            p.reorderLevel >= 0 ? formatQuantity(p.reorderLevel).remove(QLatin1Char(',')) : QString(),
                            p.reorderQuantity > 0 ? formatQuantity(p.reorderQuantity).remove(QLatin1Char(','))
                                                  : QString(),
                            formatQuantity(m_services.stock.onHandForSale(p.id)).remove(QLatin1Char(','))};
    }
    try {
        csv::writeFile(path, rows);
        m_message->showOk(T("csv.saved").arg(QDir::toNativeSeparators(path)));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void ProductsTab::showHistory()
{
    m_history->setRowCount(0);
    if (!m_admin || m_id == 0)
        return;
    const Currency home = m_services.currencies.home();
    const QList<PriceChange> history = m_services.products.priceHistory(m_id);
    m_history->setRowCount(history.size());
    for (int i = 0; i < history.size(); ++i) {
        const PriceChange &c = history.at(i);
        ui::setCell(m_history, i, 0, c.at.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
        ui::setCell(m_history, i, 1, c.kind == QLatin1String("cost") ? T("products.costPrice") : T("products.sellingPrice"));
        ui::setCell(m_history, i, 2, formatAmount(c.oldPrice, home.decimals), true);
        ui::setCell(m_history, i, 3, formatAmount(c.newPrice, home.decimals), true);
        ui::setCell(m_history, i, 4, c.username);
    }
    m_history->resizeColumnsToContents();
}

void ProductsTab::save()
{
    Product p;
    if (m_id != 0)
        p = m_services.products.product(m_id);
    p.code = m_code->text();
    p.name = m_name->text();
    p.categoryId = m_category->currentData().toLongLong();
    p.brandId = m_brand->currentData().toLongLong();
    p.supplierId = m_supplier->currentData().toLongLong();
    p.unitId = m_unit->currentData().toLongLong();
    p.shelf = m_shelf->text();
    p.notes = m_notes->text();
    if (!m_selling->value(&p.sellingPrice)) {
        m_message->showError(T("products.priceInvalid"));
        ui::focusField(this, QStringLiteral("sellingPrice"));
        return;
    }
    if (!m_cost->value(&p.costPrice)) {
        m_message->showError(T("products.priceInvalid"));
        ui::focusField(this, QStringLiteral("costPrice"));
        return;
    }
    if (!m_reorderLevel->quantity(&p.reorderLevel, true)) {
        m_message->showError(T("products.quantityInvalid"));
        ui::focusField(this, QStringLiteral("reorderLevel"));
        return;
    }
    if (!m_reorderQuantity->quantity(&p.reorderQuantity, true)) {
        m_message->showError(T("products.quantityInvalid"));
        ui::focusField(this, QStringLiteral("reorderQuantity"));
        return;
    }
    if (m_id == 0)
        p.barcodes.clear();
    try {
        const qint64 id = m_services.products.save(p);
        const bool twin = m_services.products.nameTaken(p.name, id);
        m_id = id;
        filterChanged();
        showProduct(id);
        for (QWidget *w : findChildren<QWidget *>())
            ui::markField(w, false);
        if (twin)
            m_message->showWarning(T("products.savedSameName").arg(p.name.simplified()));
        else
            m_message->showOk(T("products.saved").arg(p.code.trimmed()));
    } catch (const Error &e) {
        m_tabs->setCurrentIndex(0);
        m_message->showError(e, this);
    }
}

void ProductsTab::toggleActive()
{
    if (m_id == 0)
        return;
    try {
        const bool active = m_services.products.product(m_id).active;
        m_services.products.setActive(m_id, !active);
        filterChanged();
        showProduct(m_id);
        m_message->showOk(active ? T("products.deactivated") : T("products.activated"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void ProductsTab::deleteProduct()
{
    if (m_id == 0 || !ui::confirm(this, T("products.deleteConfirm").arg(m_name->text())))
        return;
    try {
        m_services.products.remove(m_id);
        newProduct();
        filterChanged();
        m_message->showOk(T("products.deleted"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void ProductsTab::addBarcode()
{
    if (m_id == 0)
        return;
    try {
        m_services.products.addBarcode(m_id, m_barcode->text());
        m_barcode->clear();
        ui::markField(m_barcode, false);
        showProduct(m_id);
        filterChanged();
        m_message->showOk(T("products.barcodeAdded"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void ProductsTab::addInStoreBarcode()
{
    if (m_id == 0)
        return;
    try {
        const QString code = m_services.products.addInStoreBarcode(m_id);
        showProduct(m_id);
        filterChanged();
        m_message->showOk(T("products.inStoreAdded").arg(code));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void ProductsTab::removeBarcode()
{
    QListWidgetItem *item = m_barcodes->currentItem();
    if (m_id == 0 || !item)
        return;
    const QString code = item->text();
    if (!ui::confirm(this, T("products.removeBarcodeConfirm").arg(code)))
        return;
    try {
        m_services.products.removeBarcode(code);
        showProduct(m_id);
        filterChanged();
        m_message->showOk(T("products.barcodeRemoved"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

ProductsPage::ProductsPage(Services &services, QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("productsPage"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 12, 22, 10);
    layout->addWidget(ui::headingLabel(T("pages.products"), this));
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("productsTabs"));
    m_products = new ProductsTab(services, m_tabs);
    m_tabs->addTab(m_products, T("products.tab"));
    if (services.accounts.isAdmin()) {
        m_tabs->addTab(new StockEntriesTab(services, m_tabs), T("stockEntries.tab"));
        m_tabs->addTab(new DamageTab(services, m_tabs), T("damage.tab"));
        m_tabs->addTab(new CountsTab(services, m_tabs), T("counts.tab"));
        m_tabs->addTab(new MovementsTab(services, m_tabs), T("movements.tab"));
        m_tabs->addTab(new LowStockTab(services, m_tabs), T("lowStock.tab"));
        m_labels = new LabelsTab(services, m_tabs);
        m_tabs->addTab(m_labels, T("labels.tab"));
    } else {
        // Clerks look products up and report damaged goods (FR-A4).
        m_tabs->addTab(new DamageTab(services, m_tabs), T("damage.tab"));
    }
    layout->addWidget(m_tabs, 1);
    connect(m_tabs, &QTabWidget::currentChanged, this, &ProductsPage::refresh);
}

void ProductsPage::showPurchaseLabels(qint64 purchaseId)
{
    if (!m_labels)
        return;
    m_tabs->setCurrentWidget(m_labels);
    m_labels->addPurchase(purchaseId);
}

void ProductsPage::refresh()
{
    if (QWidget *tab = m_tabs->currentWidget())
        QMetaObject::invokeMethod(tab, "refresh");
}

} // namespace sm

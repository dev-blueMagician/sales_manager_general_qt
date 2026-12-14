#include "stocktabs.h"

#include "csv.h"
#include "error.h"
#include "productpicker.h"
#include "quantity.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

namespace {

QString g_csvPathForTests;

// "10 pcs (Shop 8, Back room 2)"
QString stockText(Services &services, qint64 productId)
{
    const Product p = services.products.product(productId);
    QStringList parts;
    for (const StockLevel &l : services.stock.levels(productId))
        parts << QStringLiteral("%1 %2").arg(l.locationName, formatQuantity(l.quantity));
    const QString total = formatQuantity(services.stock.onHandForSale(productId)) + QLatin1Char(' ') + p.unitSymbol;
    return parts.isEmpty() ? T("stockEntries.onHand").arg(total)
                           : T("stockEntries.onHandWhere").arg(total, parts.join(QStringLiteral(", ")));
}

void fillLocationCombo(QComboBox *combo, Services &services, bool includeDamaged, bool allOption)
{
    const qint64 keep = combo->currentData().toLongLong();
    combo->clear();
    if (allOption)
        combo->addItem(T("movements.allLocations"), qint64(0));
    for (const Location &l : services.lists.locations(true)) {
        if (!includeDamaged && l.kind == LocationKind::Damaged)
            continue;
        combo->addItem(l.name, l.id);
    }
    const int index = ui::indexOfData(combo, keep);
    combo->setCurrentIndex(index >= 0 ? index : 0);
}

void setUnit(Services &services, qint64 productId, ui::QuantityEdit *quantity, QLabel *unit)
{
    if (productId == 0) {
        unit->clear();
        return;
    }
    const Product p = services.products.product(productId);
    quantity->setDecimals(p.unitDecimals);
    unit->setText(p.unitSymbol);
}

} // namespace

QString askCsvPath(QWidget *parent, const QString &suggestedName)
{
    if (!g_csvPathForTests.isEmpty())
        return g_csvPathForTests;
    return QFileDialog::getSaveFileName(
        parent, T("csv.saveTitle"),
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(suggestedName),
        T("csv.filter"));
}

void setCsvPathForTests(const QString &path)
{
    g_csvPathForTests = path;
}

// --- Stock in and out --------------------------------------------------------------------------------------------

StockEntriesTab::StockEntriesTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    auto *formBox = new QGroupBox(T("stockEntries.newEntry"), this);
    m_kind = new QComboBox(formBox);
    m_kind->setObjectName(QStringLiteral("entryKind"));
    m_kind->setProperty("plainList", true);
    m_kind->addItem(T("stockEntries.opening"), int(Opening));
    m_kind->addItem(T("stockEntries.writeOff"), int(WriteOff));
    m_kind->addItem(T("stockEntries.move"), int(Move));
    m_product = new ui::ProductPicker(services, formBox);
    m_product->setObjectName(QStringLiteral("product"));
    m_onHand = ui::hintLabel(QString(), formBox);
    m_location = new QComboBox(formBox);
    m_location->setObjectName(QStringLiteral("location"));
    m_toLabel = ui::plainLabel(T("stockEntries.to"), formBox);
    m_toLocation = new QComboBox(formBox);
    m_toLocation->setObjectName(QStringLiteral("toLocation"));
    m_quantity = new ui::QuantityEdit(0, formBox);
    m_quantity->setObjectName(QStringLiteral("quantity"));
    m_costLabel = ui::plainLabel(T("stockEntries.unitCost"), formBox);
    m_unitCost = new ui::NumberEdit(m_services.currencies.home().decimals, formBox);
    m_unitCost->setObjectName(QStringLiteral("unitCost"));
    QLabel *costSuffix = nullptr;
    m_costRow = ui::withSuffix(m_unitCost, &costSuffix, formBox);
    costSuffix->setText(m_services.currencies.homeCode());
    m_reasonLabel = ui::plainLabel(T("stockEntries.reason"), formBox);
    m_reason = new QComboBox(formBox);
    m_reason->setObjectName(QStringLiteral("reason"));
    m_date = ui::dateEdit(QStringLiteral("date"), m_services.clock.today(), formBox);
    m_note = new QLineEdit(formBox);
    m_note->setObjectName(QStringLiteral("note"));
    auto *form = new QFormLayout;
    form->addRow(T("stockEntries.what"), m_kind);
    form->addRow(T("stockEntries.product"), m_product);
    form->addRow(QString(), m_onHand);
    form->addRow(T("stockEntries.location"), m_location);
    form->addRow(m_toLabel, m_toLocation);
    form->addRow(T("stockEntries.quantity"), ui::withSuffix(m_quantity, &m_unit, formBox));
    form->addRow(m_costLabel, m_costRow);
    form->addRow(m_reasonLabel, m_reason);
    form->addRow(T("stockEntries.date"), m_date);
    form->addRow(T("stockEntries.note"), m_note);
    auto *save = ui::button(T("common.save"), QStringLiteral("save"), formBox);
    auto *saveRow = new QHBoxLayout;
    saveRow->addStretch();
    saveRow->addWidget(save);
    auto *formLayout = new QVBoxLayout(formBox);
    formLayout->addLayout(form);
    formLayout->addLayout(saveRow);
    formLayout->addStretch();
    formBox->setFixedWidth(400);

    auto *recentBox = new QGroupBox(T("stockEntries.recent"), this);
    m_recent = new QTableWidget(recentBox);
    m_recent->setObjectName(QStringLiteral("recent"));
    ui::setUpTable(m_recent, {T("movements.date"), T("movements.kind"), T("movements.product"),
                              T("movements.quantity"), T("movements.location"), T("movements.value"),
                              T("movements.reasonOrNote"), T("movements.by")});
    m_reverseReason = new QLineEdit(recentBox);
    m_reverseReason->setObjectName(QStringLiteral("reverseReason"));
    m_reverseReason->setPlaceholderText(T("stockEntries.reverseReasonPlaceholder"));
    auto *reverse = ui::button(T("stockEntries.reverse"), QStringLiteral("reverseEntry"), recentBox);
    auto *reverseRow = new QHBoxLayout;
    reverseRow->addWidget(m_reverseReason, 1);
    reverseRow->addWidget(reverse);
    auto *recentLayout = new QVBoxLayout(recentBox);
    recentLayout->addWidget(m_recent, 1);
    recentLayout->addLayout(reverseRow);
    recentLayout->addWidget(ui::hintLabel(T("stockEntries.reverseHint"), recentBox));

    m_message = new ui::MessageLine(this);
    auto *columns = new QHBoxLayout;
    columns->addWidget(formBox);
    columns->addWidget(recentBox, 1);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_kind, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &StockEntriesTab::kindChanged);
    connect(m_product, &ui::ProductPicker::productChosen, this, &StockEntriesTab::productChosen);
    connect(save, &QPushButton::clicked, this, &StockEntriesTab::save);
    connect(reverse, &QPushButton::clicked, this, &StockEntriesTab::reverseEntry);
    fillLocations();
    kindChanged();
    refresh();
}

void StockEntriesTab::fillLocations()
{
    fillLocationCombo(m_location, m_services, true, false);
    fillLocationCombo(m_toLocation, m_services, true, false);
    const qint64 keep = m_reason->currentData().toLongLong();
    m_reason->clear();
    for (const ListItem &r : m_services.lists.items(ListKind::WriteOffReason, true))
        m_reason->addItem(r.name, r.id);
    m_reason->setCurrentIndex(qMax(0, ui::indexOfData(m_reason, keep)));
}

void StockEntriesTab::kindChanged()
{
    const int kind = m_kind->currentData().toInt();
    m_toLabel->setVisible(kind == Move);
    m_toLocation->setVisible(kind == Move);
    m_costLabel->setVisible(kind == Opening);
    m_costRow->setVisible(kind == Opening);
    m_reasonLabel->setVisible(kind == WriteOff);
    m_reason->setVisible(kind == WriteOff);
    if (kind == Move && m_toLocation->currentData() == m_location->currentData() && m_toLocation->count() > 1)
        m_toLocation->setCurrentIndex(1);
}

void StockEntriesTab::productChosen(qint64 id)
{
    setUnit(m_services, id, m_quantity, m_unit);
    m_onHand->setText(id == 0 ? QString() : stockText(m_services, id));
    if (id != 0 && m_unitCost->text().isEmpty())
        m_unitCost->setValue(m_services.stock.unitCost(id));
    m_quantity->setFocus();
}

void StockEntriesTab::refresh()
{
    fillLocations();
    MovementFilter f;
    f.kinds << MovementKind::Opening << MovementKind::WriteOff << MovementKind::TransferOut;
    f.limit = 200;
    const QList<Movement> list = m_services.stock.movements(f);
    QHash<qint64, QString> transferTo;
    for (const StockTransfer &t : m_services.stock.transfers(400))
        transferTo.insert(t.id, m_services.lists.location(t.toLocationId).name);
    const Currency home = m_services.currencies.home();
    QList<Movement> shown;
    for (const Movement &m : list) {
        if (m.reversesId == 0) // a reversal shows as the "reversed" mark on what it undid
            shown.append(m);
    }
    m_recent->setRowCount(shown.size());
    for (int i = 0; i < shown.size(); ++i) {
        const Movement &m = shown.at(i);
        ui::setCell(m_recent, i, 0, toStoredDate(m.date));
        ui::setRowId(m_recent, i, m.id);
        QString what = movementKindName(m.kind);
        if (m.kind == MovementKind::TransferOut)
            what = T("stockEntries.moveTo").arg(transferTo.value(m.documentId));
        if (m.reversedById != 0)
            what = T("stockEntries.reversedMark").arg(what);
        ui::setCell(m_recent, i, 1, what);
        ui::setCell(m_recent, i, 2, QStringLiteral("%1 %2").arg(m.productCode, m.productName));
        ui::setCell(m_recent, i, 3, formatQuantity(qAbs(m.quantity)) + QLatin1Char(' ') + m.unitSymbol, true);
        ui::setCell(m_recent, i, 4, m.locationName);
        ui::setCell(m_recent, i, 5, formatAmount(m.value, home.decimals), true);
        ui::setCell(m_recent, i, 6, m.reasonName.isEmpty() ? m.note
                                                           : (m.note.isEmpty() ? m.reasonName
                                                                               : m.reasonName + QStringLiteral(": ") + m.note));
        ui::setCell(m_recent, i, 7, m.username);
        if (m.reversedById != 0)
            ui::greyRow(m_recent, i);
    }
    m_recent->resizeColumnsToContents();
}

void StockEntriesTab::save()
{
    const int kind = m_kind->currentData().toInt();
    const qint64 product = m_product->productId();
    if (product == 0 && !m_product->pickTyped()) {
        m_message->showError(T("stockEntries.chooseProduct"));
        ui::focusField(this, QStringLiteral("product"));
        return;
    }
    qint64 quantity = 0;
    if (!m_quantity->quantity(&quantity) || quantity <= 0) {
        m_message->showError(T("stock.quantityMissing"));
        ui::focusField(this, QStringLiteral("quantity"));
        return;
    }
    try {
        const qint64 id = m_product->productId();
        const qint64 location = m_location->currentData().toLongLong();
        QString done;
        if (kind == Opening) {
            qint64 cost = 0;
            if (!m_unitCost->value(&cost)) {
                m_message->showError(T("products.priceInvalid"));
                ui::focusField(this, QStringLiteral("unitCost"));
                return;
            }
            m_services.stock.addOpeningStock(id, location, quantity, cost, m_date->date(), m_note->text());
            done = T("stockEntries.openingSaved");
        } else if (kind == WriteOff) {
            m_services.stock.writeOff(id, location, quantity, m_reason->currentData().toLongLong(), m_date->date(),
                                      m_note->text());
            done = T("stockEntries.writeOffSaved");
        } else {
            const QString number = m_services.stock.transfer(id, location, m_toLocation->currentData().toLongLong(),
                                                             quantity, m_date->date(), m_note->text());
            done = T("stockEntries.moveSaved").arg(number);
        }
        m_quantity->clear();
        m_note->clear();
        m_unitCost->clear();
        m_onHand->setText(stockText(m_services, id));
        for (QWidget *w : findChildren<QWidget *>())
            ui::markField(w, false);
        refresh();
        m_message->showOk(done);
        m_product->setFocus();
        m_product->selectAll();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void StockEntriesTab::reverseEntry()
{
    const qint64 id = ui::selectedRowId(m_recent);
    if (id == 0) {
        m_message->showError(T("stockEntries.chooseEntry"));
        return;
    }
    try {
        m_services.stock.reverseEntry(id, m_reverseReason->text());
        m_reverseReason->clear();
        refresh();
        if (m_product->productId() != 0)
            m_onHand->setText(stockText(m_services, m_product->productId()));
        m_message->showOk(T("stockEntries.reversed"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

// --- Damaged goods ---------------------------------------------------------------------------------------------

DamageTab::DamageTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
    , m_admin(services.accounts.isAdmin())
{
    auto *formBox = new QGroupBox(T("damage.reportTitle"), this);
    m_product = new ui::ProductPicker(services, formBox);
    m_product->setObjectName(QStringLiteral("product"));
    m_location = new QComboBox(formBox);
    m_location->setObjectName(QStringLiteral("location"));
    m_quantity = new ui::QuantityEdit(0, formBox);
    m_quantity->setObjectName(QStringLiteral("quantity"));
    m_reason = new QComboBox(formBox);
    m_reason->setObjectName(QStringLiteral("reason"));
    m_note = new QLineEdit(formBox);
    m_note->setObjectName(QStringLiteral("note"));
    auto *form = new QFormLayout;
    form->addRow(T("stockEntries.product"), m_product);
    form->addRow(T("damage.from"), m_location);
    form->addRow(T("stockEntries.quantity"), ui::withSuffix(m_quantity, &m_unit, formBox));
    form->addRow(T("stockEntries.reason"), m_reason);
    form->addRow(T("stockEntries.note"), m_note);
    auto *report = ui::button(T("damage.report"), QStringLiteral("saveDamage"), formBox);
    auto *reportRow = new QHBoxLayout;
    reportRow->addStretch();
    reportRow->addWidget(report);
    auto *formLayout = new QVBoxLayout(formBox);
    formLayout->addLayout(form);
    formLayout->addLayout(reportRow);
    formLayout->addWidget(ui::hintLabel(T("damage.reportHint"), formBox));
    formLayout->addStretch();
    formBox->setFixedWidth(340);

    auto *listBox = new QGroupBox(T("damage.listTitle"), this);
    m_undecidedOnly = new QCheckBox(T("damage.undecidedOnly"), listBox);
    m_undecidedOnly->setObjectName(QStringLiteral("undecidedOnly"));
    m_undecidedOnly->setChecked(true);
    m_reports = new QTableWidget(listBox);
    m_reports->setObjectName(QStringLiteral("reports"));
    ui::setUpTable(m_reports, {T("damage.number"), T("movements.date"), T("movements.product"), T("damage.left"),
                               T("stockEntries.reason"), T("stockEntries.note"), T("damage.status"),
                               T("movements.by")});
    m_decisions = new QWidget(listBox);
    auto *writeOffButton = ui::button(T("damage.writeOff"), QStringLiteral("writeOffDamage"), m_decisions);
    auto *returnButton = ui::button(T("damage.toReturn"), QStringLiteral("markForReturn"), m_decisions);
    m_salePrice = new ui::NumberEdit(m_services.currencies.home().decimals, m_decisions);
    m_salePrice->setObjectName(QStringLiteral("salePrice"));
    m_salePrice->setPlaceholderText(T("damage.salePricePlaceholder"));
    m_salePrice->setMaximumWidth(120);
    auto *saleButton = ui::button(T("damage.putOnSale"), QStringLiteral("putOnSale"), m_decisions);
    auto *backButton = ui::button(T("damage.backToShop"), QStringLiteral("backToShop"), m_decisions);
    auto *decisions = new QHBoxLayout(m_decisions);
    decisions->setContentsMargins(0, 0, 0, 0);
    decisions->addWidget(writeOffButton);
    decisions->addWidget(returnButton);
    decisions->addWidget(m_salePrice);
    decisions->addWidget(saleButton);
    decisions->addWidget(backButton);
    decisions->addStretch();
    auto *listLayout = new QVBoxLayout(listBox);
    listLayout->addWidget(m_undecidedOnly);
    listLayout->addWidget(m_reports, 1);
    listLayout->addWidget(m_decisions);
    m_decisions->setVisible(m_admin);

    m_message = new ui::MessageLine(this);
    auto *columns = new QHBoxLayout;
    columns->addWidget(formBox);
    columns->addWidget(listBox, 1);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(columns, 1);
    layout->addWidget(m_message);

    connect(m_product, &ui::ProductPicker::productChosen, this, &DamageTab::productChosen);
    connect(report, &QPushButton::clicked, this, &DamageTab::saveDamage);
    connect(m_undecidedOnly, &QCheckBox::toggled, this, &DamageTab::refresh);
    connect(m_reports, &QTableWidget::itemSelectionChanged, this, &DamageTab::selectionChanged);
    connect(writeOffButton, &QPushButton::clicked, this, &DamageTab::writeOff);
    connect(returnButton, &QPushButton::clicked, this, &DamageTab::markForReturn);
    connect(saleButton, &QPushButton::clicked, this, &DamageTab::putOnSale);
    connect(backButton, &QPushButton::clicked, this, &DamageTab::backToShop);
    refresh();
}

void DamageTab::refresh()
{
    fillLocationCombo(m_location, m_services, false, false);
    const qint64 keepReason = m_reason->currentData().toLongLong();
    m_reason->clear();
    for (const ListItem &r : m_services.lists.items(ListKind::DamageReason, true))
        m_reason->addItem(r.name, r.id);
    m_reason->setCurrentIndex(qMax(0, ui::indexOfData(m_reason, keepReason)));

    const qint64 keep = selectedId();
    const QList<DamageReport> reports = m_services.damage.reports(m_undecidedOnly->isChecked());
    m_reports->setRowCount(reports.size());
    for (int i = 0; i < reports.size(); ++i) {
        const DamageReport &d = reports.at(i);
        ui::setCell(m_reports, i, 0, d.number);
        ui::setRowId(m_reports, i, d.id);
        ui::setCell(m_reports, i, 1, toStoredDate(d.date));
        ui::setCell(m_reports, i, 2, QStringLiteral("%1 %2").arg(d.productCode, d.productName));
        ui::setCell(m_reports, i, 3,
                    T("damage.leftOf").arg(formatQuantity(d.quantityLeft), formatQuantity(d.quantity), d.unitSymbol),
                    true);
        ui::setCell(m_reports, i, 4, d.reasonName);
        ui::setCell(m_reports, i, 5, d.note);
        QString status = damageStatusName(d.status);
        if (d.status == DamageStatus::ForSale)
            status += QStringLiteral(" (%1)").arg(formatMoney(d.salePrice, m_services.currencies.home()));
        ui::setCell(m_reports, i, 6, status);
        ui::setCell(m_reports, i, 7, d.reportedBy);
    }
    m_reports->resizeColumnsToContents();
    ui::selectRowById(m_reports, keep);
    selectionChanged();
}

qint64 DamageTab::selectedId() const
{
    return ui::selectedRowId(m_reports);
}

void DamageTab::selectionChanged()
{
    m_decisions->setEnabled(selectedId() != 0);
}

void DamageTab::productChosen(qint64 id)
{
    setUnit(m_services, id, m_quantity, m_unit);
    if (id != 0 && m_quantity->text().isEmpty())
        m_quantity->setQuantity(kQuantityOne);
    m_quantity->setFocus();
    m_quantity->selectAll();
}

void DamageTab::saveDamage()
{
    if (m_product->productId() == 0 && !m_product->pickTyped()) {
        m_message->showError(T("stockEntries.chooseProduct"));
        ui::focusField(this, QStringLiteral("product"));
        return;
    }
    qint64 quantity = 0;
    if (!m_quantity->quantity(&quantity) || quantity <= 0) {
        m_message->showError(T("stock.quantityMissing"));
        ui::focusField(this, QStringLiteral("quantity"));
        return;
    }
    try {
        const QString number = m_services.damage.report(m_product->productId(), m_location->currentData().toLongLong(),
                                                         quantity, m_reason->currentData().toLongLong(),
                                                         m_note->text());
        m_product->clearProduct();
        m_quantity->clear();
        m_note->clear();
        refresh();
        m_message->showOk(m_admin ? T("damage.reportedAdmin").arg(number) : T("damage.reported").arg(number));
        m_product->setFocus();
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void DamageTab::writeOff()
{
    const qint64 id = selectedId();
    if (id == 0 || !ui::confirm(this, T("damage.writeOffConfirm").arg(m_services.damage.damageReport(id).number)))
        return;
    try {
        m_services.damage.writeOff(id);
        refresh();
        m_message->showOk(T("damage.writtenOff"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void DamageTab::markForReturn()
{
    const qint64 id = selectedId();
    if (id == 0)
        return;
    try {
        m_services.damage.markForReturn(id);
        refresh();
        m_message->showOk(T("damage.markedForReturn"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void DamageTab::putOnSale()
{
    const qint64 id = selectedId();
    if (id == 0)
        return;
    qint64 price = 0;
    if (m_salePrice->text().trimmed().isEmpty() || !m_salePrice->value(&price)) {
        m_message->showError(T("damage.salePriceMissing"));
        ui::focusField(this, QStringLiteral("salePrice"));
        return;
    }
    try {
        m_services.damage.putOnSale(id, price);
        m_salePrice->clear();
        ui::markField(m_salePrice, false);
        refresh();
        m_message->showOk(T("damage.onSale"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void DamageTab::backToShop()
{
    const qint64 id = selectedId();
    if (id == 0)
        return;
    try {
        m_services.damage.backToShop(id);
        refresh();
        m_message->showOk(T("damage.backInShop"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

// --- Movements -------------------------------------------------------------------------------------------------

MovementsTab::MovementsTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    m_product = new ui::ProductPicker(services, this);
    m_product->setObjectName(QStringLiteral("productFilter"));
    m_product->setIncludeInactive(true);
    m_location = new QComboBox(this);
    m_location->setObjectName(QStringLiteral("locationFilter"));
    m_kind = new QComboBox(this);
    m_kind->setObjectName(QStringLiteral("kindFilter"));
    m_kind->addItem(T("movements.allKinds"), -1);
    for (int k = 0; k < kMovementKindCount; ++k)
        m_kind->addItem(movementKindName(MovementKind(k)), k);
    const QDate today = m_services.clock.today();
    m_from = ui::dateEdit(QStringLiteral("from"), today.addMonths(-1), this);
    m_to = ui::dateEdit(QStringLiteral("to"), today, this);
    auto *csvButton = ui::button(T("csv.save"), QStringLiteral("saveCsv"), this);
    auto *filters = new QHBoxLayout;
    filters->addWidget(m_product, 2);
    filters->addWidget(m_location, 1);
    filters->addWidget(m_kind, 1);
    filters->addWidget(ui::plainLabel(T("movements.from"), this));
    filters->addWidget(m_from);
    filters->addWidget(ui::plainLabel(T("movements.to"), this));
    filters->addWidget(m_to);
    filters->addWidget(csvButton);
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("movements"));
    ui::setUpTable(m_table, {T("movements.date"), T("movements.kind"), T("movements.product"),
                             T("movements.location"), T("movements.quantity"), T("movements.value"),
                             T("movements.document"), T("movements.reasonOrNote"), T("movements.by")});
    ui::setSortReload(m_table, [this]() { refresh(); });
    m_summary = ui::hintLabel(QString(), this);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(filters);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_summary);
    layout->addWidget(m_message);

    connect(m_product, &ui::ProductPicker::productChosen, this, &MovementsTab::refresh);
    connect(m_product, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (text.isEmpty())
            refresh();
    });
    connect(m_location, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MovementsTab::refresh);
    connect(m_kind, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MovementsTab::refresh);
    connect(m_from, &QDateEdit::dateChanged, this, &MovementsTab::refresh);
    connect(m_to, &QDateEdit::dateChanged, this, &MovementsTab::refresh);
    connect(csvButton, &QPushButton::clicked, this, &MovementsTab::saveCsv);
    fillLocationCombo(m_location, m_services, true, true);
    refresh();
}

void MovementsTab::refresh()
{
    if (m_location->count() == 0)
        return;
    MovementFilter f;
    f.productId = m_product->text().trimmed().isEmpty() ? 0 : m_product->productId();
    f.locationId = m_location->currentData().toLongLong();
    if (m_kind->currentData().toInt() >= 0)
        f.kinds << MovementKind(m_kind->currentData().toInt());
    f.from = m_from->date();
    f.to = m_to->date();
    f.limit = 1000;
    f.order = ui::listOrder(m_table, {QStringLiteral("date"), QStringLiteral("kind"), QStringLiteral("product"),
                                      QStringLiteral("location"), QStringLiteral("quantity"), QStringLiteral("value"),
                                      QStringLiteral("document"), QStringLiteral("note"), QStringLiteral("by")});
    const QList<Movement> list = m_services.stock.movements(f);
    const Currency home = m_services.currencies.home();
    m_table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const Movement &m = list.at(i);
        ui::setCell(m_table, i, 0, toStoredDate(m.date));
        ui::setRowId(m_table, i, m.id);
        QString kind = movementKindName(m.kind);
        if (m.reversesId != 0)
            kind = T("movements.reversal").arg(kind);
        ui::setCell(m_table, i, 1, kind);
        ui::setCell(m_table, i, 2, QStringLiteral("%1 %2").arg(m.productCode, m.productName));
        ui::setCell(m_table, i, 3, m.locationName);
        ui::setCell(m_table, i, 4,
                    m.quantity == 0 ? QString() : formatQuantity(m.quantity) + QLatin1Char(' ') + m.unitSymbol, true);
        ui::setCell(m_table, i, 5, formatAmount(m.value, home.decimals), true);
        ui::setCell(m_table, i, 6, m.documentNumber);
        ui::setCell(m_table, i, 7, m.reasonName.isEmpty() ? m.note
                                                          : (m.note.isEmpty() ? m.reasonName
                                                                              : m.reasonName + QStringLiteral(": ") + m.note));
        ui::setCell(m_table, i, 8, m.username);
    }
    ui::setCutShort(m_table, list.size() >= f.limit);
    m_table->resizeColumnsToContents();
    m_summary->setText(list.size() >= 1000 ? T("movements.latestOnly", 1000) : T("movements.count", list.size()));
}

void MovementsTab::saveCsv()
{
    const QString path = askCsvPath(this, QStringLiteral("stock-movements.csv"));
    if (path.isEmpty())
        return;
    QList<QStringList> rows;
    QStringList header;
    for (int c = 0; c < m_table->columnCount(); ++c)
        header << m_table->horizontalHeaderItem(c)->text();
    rows << header;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        QStringList row;
        for (int c = 0; c < m_table->columnCount(); ++c)
            row << (m_table->item(r, c) ? m_table->item(r, c)->text() : QString());
        rows << row;
    }
    try {
        csv::writeFile(path, rows);
        m_message->showOk(T("csv.saved").arg(QDir::toNativeSeparators(path)));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

// --- Low stock -------------------------------------------------------------------------------------------------

LowStockTab::LowStockTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    m_table = new QTableWidget(this);
    m_table->setObjectName(QStringLiteral("lowStock"));
    ui::setUpTable(m_table, {T("products.code"), T("products.name"), T("lowStock.onHand"), T("lowStock.reorderAt"),
                             T("lowStock.suggested"), T("products.unit"), T("products.supplier")});
    auto *csvButton = ui::button(T("csv.save"), QStringLiteral("saveCsv"), this);
    auto *row = new QHBoxLayout;
    row->addWidget(ui::hintLabel(T("lowStock.hint"), this), 1);
    row->addWidget(csvButton);
    m_message = new ui::MessageLine(this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 8, 0, 0);
    layout->addLayout(row);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_message);
    connect(csvButton, &QPushButton::clicked, this, &LowStockTab::saveCsv);
    refresh();
}

void LowStockTab::refresh()
{
    const QList<LowStockLine> list = m_services.stock.lowStock();
    m_table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const LowStockLine &l = list.at(i);
        ui::setCell(m_table, i, 0, l.code);
        ui::setRowId(m_table, i, l.productId);
        ui::setCell(m_table, i, 1, l.name);
        ui::setCell(m_table, i, 2, formatQuantity(l.onHand), true);
        ui::setCell(m_table, i, 3, formatQuantity(l.reorderLevel), true);
        ui::setCell(m_table, i, 4, formatQuantity(l.suggested), true);
        ui::setCell(m_table, i, 5, l.unitSymbol);
        ui::setCell(m_table, i, 6, l.supplierName);
    }
    m_table->resizeColumnsToContents();
}

void LowStockTab::saveCsv()
{
    const QString path = askCsvPath(this, QStringLiteral("low-stock.csv"));
    if (path.isEmpty())
        return;
    QList<QStringList> rows;
    rows << QStringList{T("products.code"), T("products.name"), T("lowStock.onHand"), T("lowStock.reorderAt"),
                        T("lowStock.suggested"), T("products.unit"), T("products.supplier")};
    for (const LowStockLine &l : m_services.stock.lowStock())
        rows << QStringList{l.code, l.name, formatQuantity(l.onHand), formatQuantity(l.reorderLevel),
                            formatQuantity(l.suggested), l.unitSymbol, l.supplierName};
    try {
        csv::writeFile(path, rows);
        m_message->showOk(T("csv.saved").arg(QDir::toNativeSeparators(path)));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

} // namespace sm

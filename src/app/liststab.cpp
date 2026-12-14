#include "liststab.h"

#include "error.h"
#include "services.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

namespace sm {

ListsTab::ListsTab(Services &services, QWidget *parent)
    : QWidget(parent)
    , m_services(services)
{
    m_lists = new QListWidget(this);
    m_lists->setObjectName(QStringLiteral("lists"));
    m_lists->addItem(T("lists.categories"));
    m_lists->addItem(T("lists.units"));
    m_lists->addItem(T("lists.locations"));
    for (int k = 0; k < kListKindCount; ++k)
        m_lists->addItem(listKindName(ListKind(k)));
    m_lists->setFixedWidth(230);

    m_items = new QTableWidget(this);
    m_items->setObjectName(QStringLiteral("items"));
    ui::setUpTable(m_items, {T("lists.name")});
    ui::keepOrder(m_items);

    m_name = new QLineEdit(this);
    m_name->setObjectName(QStringLiteral("name"));
    m_parentLabel = ui::plainLabel(T("lists.within"), this);
    m_parent = new QComboBox(this);
    m_parent->setObjectName(QStringLiteral("parent"));
    m_symbolLabel = ui::plainLabel(T("lists.symbol"), this);
    m_symbol = new QLineEdit(this);
    m_symbol->setObjectName(QStringLiteral("symbol"));
    m_decimalsLabel = ui::plainLabel(T("currencies.decimals"), this);
    m_decimals = new QSpinBox(this);
    m_decimals->setObjectName(QStringLiteral("decimals"));
    m_decimals->setRange(0, 3);
    auto *form = new QFormLayout;
    form->addRow(T("lists.name"), m_name);
    form->addRow(m_parentLabel, m_parent);
    form->addRow(m_symbolLabel, m_symbol);
    form->addRow(m_decimalsLabel, m_decimals);

    auto *add = ui::button(T("lists.add"), QStringLiteral("addItem"), this);
    m_save = ui::button(T("lists.saveChanges"), QStringLiteral("saveItem"), this);
    m_up = ui::button(T("common.moveUp"), QStringLiteral("moveUp"), this);
    m_down = ui::button(T("common.moveDown"), QStringLiteral("moveDown"), this);
    m_toggle = ui::button(T("common.deactivate"), QStringLiteral("deactivateItem"), this);
    m_delete = ui::button(T("common.delete"), QStringLiteral("deleteItem"), this);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(add);
    buttons->addWidget(m_save);
    buttons->addWidget(m_up);
    buttons->addWidget(m_down);
    buttons->addWidget(m_toggle);
    buttons->addWidget(m_delete);
    buttons->addStretch();

    m_message = new ui::MessageLine(this);
    auto *right = new QVBoxLayout;
    right->addWidget(m_items, 1);
    right->addLayout(form);
    right->addLayout(buttons);
    right->addWidget(ui::hintLabel(T("lists.hint"), this));
    right->addWidget(m_message);
    auto *layout = new QHBoxLayout(this);
    layout->addWidget(m_lists);
    layout->addLayout(right, 1);

    connect(m_lists, &QListWidget::currentRowChanged, this, &ListsTab::listChanged);
    connect(m_items, &QTableWidget::itemSelectionChanged, this, &ListsTab::itemChosen);
    connect(add, &QPushButton::clicked, this, &ListsTab::addItem);
    connect(m_save, &QPushButton::clicked, this, &ListsTab::saveItem);
    connect(m_up, &QPushButton::clicked, this, &ListsTab::moveUp);
    connect(m_down, &QPushButton::clicked, this, &ListsTab::moveDown);
    connect(m_toggle, &QPushButton::clicked, this, &ListsTab::toggleItem);
    connect(m_delete, &QPushButton::clicked, this, &ListsTab::deleteItem);
    m_lists->setCurrentRow(0);
}

int ListsTab::which() const
{
    return qMax(0, m_lists->currentRow());
}

void ListsTab::fillParents()
{
    const qint64 keep = m_parent->currentData().toLongLong();
    m_parent->clear();
    m_parent->addItem(T("lists.topLevel"), qint64(0));
    for (const Category &c : m_services.lists.categories(true)) {
        if (c.parentId == 0)
            m_parent->addItem(c.name, c.id);
    }
    m_parent->setCurrentIndex(qMax(0, ui::indexOfData(m_parent, keep)));
}

void ListsTab::listChanged()
{
    const int w = which();
    m_parentLabel->setVisible(w == Categories);
    m_parent->setVisible(w == Categories);
    m_symbolLabel->setVisible(w == Units);
    m_symbol->setVisible(w == Units);
    m_decimalsLabel->setVisible(w == Units);
    m_decimals->setVisible(w == Units);
    m_name->clear();
    m_symbol->clear();
    m_decimals->setValue(0);
    m_message->clearMessage();
    refresh();
}

void ListsTab::refresh()
{
    const qint64 keep = ui::selectedRowId(m_items);
    const int w = which();
    m_items->clearContents();
    if (w == Categories) {
        fillParents();
        m_items->setColumnCount(3);
        m_items->setHorizontalHeaderLabels({T("lists.name"), T("lists.within"), T("currencies.status")});
        const QList<Category> categories = m_services.lists.categories();
        m_items->setRowCount(categories.size());
        for (int i = 0; i < categories.size(); ++i) {
            const Category &c = categories.at(i);
            ui::setCell(m_items, i, 0, c.parentId == 0 ? c.name : QStringLiteral("    ") + c.name);
            ui::setRowId(m_items, i, c.id);
            ui::setCell(m_items, i, 1, c.parentId == 0 ? QString() : m_services.lists.category(c.parentId).name);
            ui::setCell(m_items, i, 2, c.active ? T("common.active") : T("common.inactive"));
            if (!c.active)
                ui::greyRow(m_items, i);
        }
    } else if (w == Units) {
        m_items->setColumnCount(4);
        m_items->setHorizontalHeaderLabels(
            {T("lists.name"), T("lists.symbol"), T("currencies.decimals"), T("currencies.status")});
        const QList<Unit> units = m_services.lists.units();
        m_items->setRowCount(units.size());
        for (int i = 0; i < units.size(); ++i) {
            const Unit &u = units.at(i);
            ui::setCell(m_items, i, 0, u.name);
            ui::setRowId(m_items, i, u.id);
            ui::setCell(m_items, i, 1, u.symbol);
            ui::setCell(m_items, i, 2, QString::number(u.decimals), true);
            ui::setCell(m_items, i, 3, u.active ? T("common.active") : T("common.inactive"));
            if (!u.active)
                ui::greyRow(m_items, i);
        }
    } else if (w == Locations) {
        m_items->setColumnCount(3);
        m_items->setHorizontalHeaderLabels({T("lists.name"), T("lists.locationKind"), T("currencies.status")});
        const QList<Location> locations = m_services.lists.locations();
        m_items->setRowCount(locations.size());
        for (int i = 0; i < locations.size(); ++i) {
            const Location &l = locations.at(i);
            ui::setCell(m_items, i, 0, l.name);
            ui::setRowId(m_items, i, l.id);
            ui::setCell(m_items, i, 1,
                        l.kind == LocationKind::Shop      ? T("lists.locationShop")
                        : l.kind == LocationKind::Damaged ? T("lists.locationDamaged")
                                                          : T("lists.locationOther"));
            ui::setCell(m_items, i, 2, l.active ? T("common.active") : T("common.inactive"));
            if (!l.active)
                ui::greyRow(m_items, i);
        }
    } else {
        m_items->setColumnCount(2);
        m_items->setHorizontalHeaderLabels({T("lists.name"), T("currencies.status")});
        const QList<ListItem> items = m_services.lists.items(ListKind(w - FirstSimple));
        m_items->setRowCount(items.size());
        for (int i = 0; i < items.size(); ++i) {
            ui::setCell(m_items, i, 0, items.at(i).name);
            ui::setRowId(m_items, i, items.at(i).id);
            ui::setCell(m_items, i, 1, items.at(i).active ? T("common.active") : T("common.inactive"));
            if (!items.at(i).active)
                ui::greyRow(m_items, i);
        }
    }
    m_items->resizeColumnsToContents();
    ui::selectRowById(m_items, keep);
    itemChosen();
}

void ListsTab::itemChosen()
{
    const qint64 id = ui::selectedRowId(m_items);
    const bool any = id != 0;
    m_save->setEnabled(any);
    m_up->setEnabled(any);
    m_down->setEnabled(any);
    m_toggle->setEnabled(any);
    m_delete->setEnabled(any);
    if (!any)
        return;
    bool active = true;
    try {
        switch (which()) {
        case Categories: {
            const Category c = m_services.lists.category(id);
            m_name->setText(c.name);
            m_parent->setCurrentIndex(qMax(0, ui::indexOfData(m_parent, c.parentId)));
            active = c.active;
            break;
        }
        case Units: {
            const Unit u = m_services.lists.unit(id);
            m_name->setText(u.name);
            m_symbol->setText(u.symbol);
            m_decimals->setValue(u.decimals);
            active = u.active;
            break;
        }
        case Locations: {
            const Location l = m_services.lists.location(id);
            m_name->setText(l.name);
            active = l.active;
            const bool fixed = l.kind != LocationKind::Other;
            m_up->setEnabled(!fixed);
            m_down->setEnabled(!fixed);
            m_toggle->setEnabled(!fixed);
            m_delete->setEnabled(!fixed);
            break;
        }
        default:
            m_name->setText(m_services.lists.itemName(id));
            for (const ListItem &i : m_services.lists.items(ListKind(which() - FirstSimple))) {
                if (i.id == id)
                    active = i.active;
            }
        }
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
    m_toggle->setText(active ? T("common.deactivate") : T("common.activate"));
    m_toggle->setObjectName(active ? QStringLiteral("deactivateItem") : QStringLiteral("activateItem"));
    ui::applyButtonVariant(m_toggle);
}

void ListsTab::addItem()
{
    try {
        qint64 id = 0;
        switch (which()) {
        case Categories:
            id = m_services.lists.addCategory(m_name->text(), m_parent->currentData().toLongLong());
            break;
        case Units:
            id = m_services.lists.addUnit(m_name->text(), m_symbol->text(), m_decimals->value());
            break;
        case Locations:
            id = m_services.lists.addLocation(m_name->text());
            break;
        default:
            id = m_services.lists.addItem(ListKind(which() - FirstSimple), m_name->text());
        }
        refresh();
        ui::selectRowById(m_items, id);
        m_message->showOk(T("lists.added"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void ListsTab::saveItem()
{
    const qint64 id = ui::selectedRowId(m_items);
    if (id == 0)
        return;
    try {
        switch (which()) {
        case Categories:
            m_services.lists.renameCategory(id, m_name->text());
            break;
        case Units:
            m_services.lists.updateUnit(id, m_name->text(), m_symbol->text(), m_decimals->value());
            break;
        case Locations:
            m_services.lists.renameLocation(id, m_name->text());
            break;
        default:
            m_services.lists.renameItem(id, m_name->text());
        }
        refresh();
        m_message->showOk(T("common.saved"));
    } catch (const Error &e) {
        m_message->showError(e, this);
    }
}

void ListsTab::move(int delta)
{
    const qint64 id = ui::selectedRowId(m_items);
    if (id == 0)
        return;
    try {
        switch (which()) {
        case Categories:
            m_services.lists.moveCategory(id, delta);
            break;
        case Units:
            m_services.lists.moveUnit(id, delta);
            break;
        case Locations:
            m_services.lists.moveLocation(id, delta);
            break;
        default:
            m_services.lists.moveItem(id, delta);
        }
        refresh();
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void ListsTab::moveUp()
{
    move(-1);
}

void ListsTab::moveDown()
{
    move(1);
}

void ListsTab::toggleItem()
{
    const qint64 id = ui::selectedRowId(m_items);
    if (id == 0)
        return;
    const bool activate = m_toggle->objectName() == QLatin1String("activateItem");
    try {
        switch (which()) {
        case Categories:
            m_services.lists.setCategoryActive(id, activate);
            break;
        case Units:
            m_services.lists.setUnitActive(id, activate);
            break;
        case Locations:
            m_services.lists.setLocationActive(id, activate);
            break;
        default:
            m_services.lists.setItemActive(id, activate);
        }
        refresh();
        m_message->showOk(T("common.saved"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

void ListsTab::deleteItem()
{
    const qint64 id = ui::selectedRowId(m_items);
    if (id == 0 || !ui::confirm(this, T("lists.deleteConfirm").arg(m_name->text())))
        return;
    try {
        switch (which()) {
        case Categories:
            m_services.lists.removeCategory(id);
            break;
        case Units:
            m_services.lists.removeUnit(id);
            break;
        case Locations:
            m_services.lists.removeLocation(id);
            break;
        default:
            m_services.lists.removeItem(id);
        }
        m_name->clear();
        refresh();
        m_message->showOk(T("lists.deleted"));
    } catch (const Error &e) {
        m_message->showError(e.message());
    }
}

} // namespace sm

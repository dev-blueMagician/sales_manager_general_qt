#include "productpicker.h"

#include "services.h"
#include "texts.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QStandardItemModel>

namespace sm {
namespace ui {

namespace {

QString label(const Product &p)
{
    return QStringLiteral("%1  %2").arg(p.code, p.name);
}

} // namespace

ProductPicker::ProductPicker(Services &services, QWidget *parent)
    : QLineEdit(parent)
    , m_services(services)
{
    setPlaceholderText(T("picker.placeholder"));
    setClearButtonEnabled(true);
    m_model = new QStandardItemModel(this);
    m_completer = new QCompleter(m_model, this);
    m_completer->setCompletionMode(QCompleter::UnfilteredPopupCompletion);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_completer->setWidget(this);
    connect(this, &QLineEdit::textEdited, this, &ProductPicker::edited);
    connect(this, &QLineEdit::returnPressed, this, &ProductPicker::pickTyped);
    connect(m_completer, QOverload<const QModelIndex &>::of(&QCompleter::activated), this, &ProductPicker::activated);
}

void ProductPicker::setProductId(qint64 id)
{
    m_id = 0;
    if (id != 0) {
        try {
            const Product p = m_services.products.product(id);
            m_id = id;
            setText(label(p));
        } catch (const std::exception &) {
            clear();
        }
    } else {
        clear();
    }
}

void ProductPicker::clearProduct()
{
    m_id = 0;
    clear();
    m_model->clear();
}

void ProductPicker::edited(const QString &text)
{
    m_id = 0;
    m_model->clear();
    if (text.trimmed().isEmpty())
        return;
    for (const Product &p : m_services.products.search(text, 20, m_includeInactive)) {
        auto *item = new QStandardItem(label(p));
        item->setData(p.id, Qt::UserRole);
        m_model->appendRow(item);
    }
    if (m_model->rowCount() > 0)
        m_completer->complete();
}

void ProductPicker::activated(const QModelIndex &index)
{
    const qint64 id = index.data(Qt::UserRole).toLongLong();
    if (id == 0)
        return;
    setProductId(id);
    emit productChosen(id);
}

bool ProductPicker::pickTyped()
{
    if (m_id != 0) {
        emit productChosen(m_id);
        return true;
    }
    const QString typed = text().trimmed();
    if (typed.isEmpty())
        return false;
    qint64 id = m_services.products.idForBarcode(typed);
    if (id == 0)
        id = m_services.products.idForCode(typed);
    if (id == 0) {
        const QList<Product> matches = m_services.products.search(typed, 2, m_includeInactive);
        if (matches.size() == 1)
            id = matches.first().id;
    }
    if (id == 0) {
        edited(typed);
        return false;
    }
    if (m_completer->popup())
        m_completer->popup()->hide();
    setProductId(id);
    emit productChosen(id);
    return true;
}

} // namespace ui
} // namespace sm

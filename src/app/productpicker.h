#ifndef SM_PRODUCTPICKER_H
#define SM_PRODUCTPICKER_H

#include <QLineEdit>

class QCompleter;
class QStandardItemModel;

namespace sm {

class Services;

namespace ui {

// A box for choosing a product (FR-X1, FR-S1): typing part of a code, name or barcode lists the matches, and a
// scanned barcode followed by Enter picks its product at once.
class ProductPicker : public QLineEdit
{
    Q_OBJECT

public:
    explicit ProductPicker(Services &services, QWidget *parent = nullptr);

    qint64 productId() const { return m_id; }
    void setProductId(qint64 id);
    void clearProduct();
    // Whether inactive products are offered too.
    void setIncludeInactive(bool include) { m_includeInactive = include; }
    // Picks what was typed, as Enter does: an exact barcode or code, or the only match. Returns false if nothing
    // was picked.
    bool pickTyped();

signals:
    void productChosen(qint64 id);

private slots:
    void edited(const QString &text);
    void activated(const QModelIndex &index);

private:
    Services &m_services;
    QCompleter *m_completer;
    QStandardItemModel *m_model;
    qint64 m_id = 0;
    bool m_includeInactive = false;
};

} // namespace ui
} // namespace sm

#endif

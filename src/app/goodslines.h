#ifndef SM_GOODSLINES_H
#define SM_GOODSLINES_H

#include "purchases.h"

#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;
class QTableWidgetItem;

namespace sm {

class Services;

namespace ui {
class NumberEdit;
class ProductPicker;
class QuantityEdit;
}

// The lines of a purchase order or a purchase (FR-P3, FR-P4): a product, its pack (one unit, or one of the
// supplier's packs), how many and the price of one pack, then Add line. In the table the Packs and Price cells can
// be typed in, and Ctrl and +/− change the chosen line's packs.
class GoodsLinesEditor : public QWidget
{
    Q_OBJECT

public:
    explicit GoodsLinesEditor(Services &services, QWidget *parent = nullptr);

    // The packs offered come from the supplier's items, and prices are in the document's currency.
    void setSupplier(qint64 supplierId);
    void setCurrency(const QString &code);
    void setReadOnly(bool readOnly);
    void setLines(const QList<GoodsLineInput> &lines);
    QList<GoodsLineInput> lines() const;
    int count() const { return m_rows.size(); }
    qint64 goodsTotal() const;
    // A purchase's lines show their price change against the supplier's previous price (FR-P5).
    void setShowPriceChanges(bool show);
    void showPreview(const Purchase &preview);
    void clearPreview();

signals:
    void changed();
    void problem(const QString &text);

public slots:
    void clear();
    bool stepCurrent(int steps);

private slots:
    void productChosen(qint64 id);
    void packChosen();
    void addLine();
    void removeLine();
    void itemChanged(QTableWidgetItem *item);

private:
    struct Row
    {
        GoodsLineInput in;
        QString product;
        QString unit;
        int unitDecimals = 0;
        QString packName;
    };
    Row rowFor(const GoodsLineInput &in) const;
    QString packText(const Row &row) const;
    int packsDecimals(const Row &row) const;
    void showRow(int i);
    void showAll();

    Services &m_services;
    qint64 m_supplierId = 0;
    QString m_currency;
    int m_decimals = 2;
    bool m_readOnly = false;
    bool m_showChanges = false;
    QList<Row> m_rows;
    QWidget *m_entry;
    ui::ProductPicker *m_product;
    QComboBox *m_pack;
    ui::QuantityEdit *m_packs;
    ui::NumberEdit *m_price;
    QLabel *m_currencyLabel = nullptr;
    QTableWidget *m_table;
    QPushButton *m_remove;
    QLabel *m_hint;
};

// Fills a list of the active suppliers that sell to the shop (with "All suppliers" first when asked), keeping the
// supplier chosen.
void fillSupplierCombo(QComboBox *combo, Services &services, bool allOption);
// Fills a list of the active money accounts, with each one's currency, keeping the account chosen.
void fillAccountCombo(QComboBox *combo, Services &services);

} // namespace sm

#endif

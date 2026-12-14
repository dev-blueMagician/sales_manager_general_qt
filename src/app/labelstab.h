#ifndef SM_LABELSTAB_H
#define SM_LABELSTAB_H

#include "printing.h"

#include <QWidget>

class QComboBox;
class QLabel;
class QSpinBox;
class QTableWidget;
class QTableWidgetItem;

namespace sm {

class Services;

namespace ui {
class MessageLine;
class ProductPicker;
}

// Products & stock > Labels (FR-G15): barcode labels for chosen products, or for the goods of a purchase, in any
// quantity, on A4 label sheets or a label printer as Settings > Selling says.
class LabelsTab : public QWidget
{
    Q_OBJECT

public:
    explicit LabelsTab(Services &services, QWidget *parent = nullptr);
    // How many labels are waiting to be printed.
    int labelCount() const;
    QList<ui::LabelItem> labels() const;

public slots:
    void refresh();
    void addProduct();
    void addPurchase(qint64 purchaseId);
    void print();
    void savePdf();
    bool stepCurrent(int steps);

private slots:
    void addChosenPurchase();
    void removeLabel();
    void clearLabels();
    void itemChanged(QTableWidgetItem *item);

private:
    struct Row
    {
        ui::LabelItem item;
        int copies = 1;
    };
    void showRows();
    void showSummary();

    Services &m_services;
    QList<Row> m_rows;
    ui::ProductPicker *m_product;
    QSpinBox *m_copies;
    QComboBox *m_purchase;
    QTableWidget *m_table;
    QSpinBox *m_startAt;
    QLabel *m_layout;
    ui::MessageLine *m_message;
};

} // namespace sm

#endif

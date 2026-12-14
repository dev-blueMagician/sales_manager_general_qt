#ifndef SM_REPORTSPAGE_H
#define SM_REPORTSPAGE_H

#include "reports.h"

#include <QWidget>

class QComboBox;
class QDateEdit;
class QGridLayout;
class QLabel;
class QPushButton;
class QSpinBox;
class QTreeWidget;

namespace sm {

class Services;

namespace ui {
class MessageLine;
class ProductPicker;
class ReportView;
}

// Reports (section 12), admins only: the reports in groups on the left; on the right the chosen one's options (only
// those it uses), then the report as tables or a chart, to save as CSV or PDF or to print.
class ReportsPage : public QWidget
{
    Q_OBJECT

public:
    explicit ReportsPage(Services &services, QWidget *parent = nullptr);

    // Chooses a report, as clicking it in the list does; it runs unless something it needs isn't chosen yet.
    void chooseReport(ReportId id);
    ReportId currentReport() const { return m_current; }
    ui::ReportView *view() const { return m_view; }

public slots:
    void refresh();
    void showReport();

private slots:
    void reportClicked();
    void presetChanged();
    void dateEdited();
    void optionChanged();
    void toggleChart();
    void saveCsv();
    void print();
    void savePdf();

private:
    struct Option
    {
        QWidget *cell;
        int filter; // a ReportFilter, or 0 for the period, grouping and compare boxes
        int part;   // which of those: 1 period, 2 grouping, 3 compare
    };

    QWidget *addOption(const QString &label, QWidget *control, int filter, int part);
    void fillChoices();
    void layOutOptions(const ReportInfo &info);
    ReportOptions options() const;
    bool missingRequired(const ReportInfo &info) const;
    void updateButtons();

    Services &m_services;
    ReportId m_current = ReportId::SalesSummary;
    bool m_quiet = false; // set while boxes are filled or dates set by the page itself
    QTreeWidget *m_list;
    QLabel *m_about;
    QGridLayout *m_optionsGrid;
    QList<Option> m_options;
    QComboBox *m_preset;
    QDateEdit *m_from;
    QDateEdit *m_to;
    QComboBox *m_grouping;
    QComboBox *m_compare;
    ui::ProductPicker *m_product;
    QComboBox *m_category;
    QComboBox *m_brand;
    QComboBox *m_location;
    QComboBox *m_supplier;
    QComboBox *m_consignor;
    QComboBox *m_customer;
    QComboBox *m_courier;
    QComboBox *m_eshop;
    QComboBox *m_account;
    QComboBox *m_movementKind;
    QComboBox *m_stockBy;
    QSpinBox *m_days;
    QPushButton *m_chart;
    QPushButton *m_csv;
    QPushButton *m_print;
    QPushButton *m_pdf;
    ui::MessageLine *m_message;
    ui::ReportView *m_view;
};

} // namespace sm

#endif

#ifndef SM_SELLINGTAB_H
#define SM_SELLINGTAB_H

#include <QByteArray>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QImage;
class QLabel;
class QPlainTextEdit;
class QSpinBox;

namespace sm {

class Services;

namespace ui {
class MessageLine;
class NumberEdit;
}

// Settings > Selling (section 13): receipts (FR-S6), the clerk's limits, customers' payment terms, and the label
// layout (FR-G15).
class SellingTab : public QWidget
{
    Q_OBJECT

public:
    explicit SellingTab(Services &services, QWidget *parent = nullptr);
    // A logo for receipts, scaled to fit a receipt printer.
    void setLogo(const QImage &image);

public slots:
    void refresh();
    void save();

private slots:
    void chooseLogo();
    void removeLogo();
    void labelKindChanged();

private:
    void showLogoState();

    Services &m_services;
    QByteArray m_logo;
    QComboBox *m_paper;
    QComboBox *m_receiptPrinter;
    QPlainTextEdit *m_header;
    QPlainTextEdit *m_footer;
    QPlainTextEdit *m_policy;
    QCheckBox *m_printAfter;
    QLabel *m_logoState;
    ui::NumberEdit *m_discountLimit;
    QSpinBox *m_returnDays;
    QCheckBox *m_belowZero;
    QSpinBox *m_terms;
    QCheckBox *m_clerkExpenses;
    ui::NumberEdit *m_differenceLimit;
    QComboBox *m_labelKind;
    QSpinBox *m_columns;
    QSpinBox *m_rows;
    ui::NumberEdit *m_marginTop;
    ui::NumberEdit *m_marginLeft;
    ui::NumberEdit *m_gapX;
    ui::NumberEdit *m_gapY;
    ui::NumberEdit *m_labelWidth;
    ui::NumberEdit *m_labelHeight;
    QComboBox *m_labelPrinter;
    QWidget *m_sheetBoxes;
    QWidget *m_printerBoxes;
    ui::MessageLine *m_message;
};

} // namespace sm

#endif

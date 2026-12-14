#ifndef SM_COUNTSTAB_H
#define SM_COUNTSTAB_H

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTableWidgetItem;

namespace sm {

class Services;

namespace ui {
class MessageLine;
}

// Products & stock > Stock counts (FR-G12, admins): start a count, type or scan what is there, and post it.
class CountsTab : public QWidget
{
    Q_OBJECT

public:
    explicit CountsTab(Services &services, QWidget *parent = nullptr);
    qint64 currentCountId() const { return m_countId; }

public slots:
    void refresh();
    // Ctrl and +/- on a counted quantity (FR-X2).
    bool stepCurrent(int steps);

private slots:
    void startCount();
    void countChosen();
    void scan();
    void countedEdited(QTableWidgetItem *item);
    void zeroChanged(bool zero);
    void postCount();
    void cancelCount();

private:
    void showCount();
    void updateProgress();

    Services &m_services;
    qint64 m_countId = 0;
    QComboBox *m_location;
    QComboBox *m_category;
    QComboBox *m_brand;
    QTableWidget *m_counts;
    QLabel *m_title;
    QLineEdit *m_scan;
    QTableWidget *m_lines;
    QCheckBox *m_zero;
    QPushButton *m_post;
    QPushButton *m_cancel;
    ui::MessageLine *m_message;
};

} // namespace sm

#endif

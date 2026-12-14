#ifndef SM_LISTSTAB_H
#define SM_LISTSTAB_H

#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace sm {

class Services;

namespace ui {
class MessageLine;
}

// Settings > Lists: categories, units, locations, brands, reasons and expense categories (section 13).
class ListsTab : public QWidget
{
    Q_OBJECT

public:
    explicit ListsTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void listChanged();
    void itemChosen();
    void addItem();
    void saveItem();
    void moveUp();
    void moveDown();
    void toggleItem();
    void deleteItem();

private:
    enum Which { Categories, Units, Locations, FirstSimple };
    int which() const;
    void move(int delta);
    void fillParents();

    Services &m_services;
    QListWidget *m_lists;
    QTableWidget *m_items;
    QLineEdit *m_name;
    QLabel *m_parentLabel;
    QComboBox *m_parent;
    QLabel *m_symbolLabel;
    QLineEdit *m_symbol;
    QLabel *m_decimalsLabel;
    QSpinBox *m_decimals;
    QPushButton *m_save;
    QPushButton *m_up;
    QPushButton *m_down;
    QPushButton *m_toggle;
    QPushButton *m_delete;
    ui::MessageLine *m_message;
};

} // namespace sm

#endif

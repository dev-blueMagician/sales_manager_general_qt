#ifndef SM_SETTINGSPAGE_H
#define SM_SETTINGSPAGE_H

#include <QWidget>

class QCheckBox;
class QDateEdit;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTableWidget;

namespace sm {

class Services;

namespace ui {
class MessageLine;
class NumberEdit;
}

// Settings > General: the shop's details and the idle lock (section 13).
class GeneralTab : public QWidget
{
    Q_OBJECT

public:
    explicit GeneralTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void save();

private:
    Services &m_services;
    QLineEdit *m_shopName;
    QPlainTextEdit *m_address;
    QLineEdit *m_phone;
    QLineEdit *m_taxNumber;
    QSpinBox *m_idleLock;
    QCheckBox *m_autoBarcode;
    ui::NumberEdit *m_priceAlert;
    QCheckBox *m_lockBooks;
    QDateEdit *m_lockDate;
    ui::MessageLine *m_message;
};

// Settings > Users (FR-A3).
class UsersTab : public QWidget
{
    Q_OBJECT

public:
    explicit UsersTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void addUser();
    void changeRole();
    void setPassword();
    void toggleActive();
    void selectionChanged();

private:
    qint64 selectedId() const;

    Services &m_services;
    QTableWidget *m_table;
    QPushButton *m_role;
    QPushButton *m_password;
    QPushButton *m_active;
    ui::MessageLine *m_message;
};

// The Settings page: one tab per kind of setting. Admins only.
class SettingsPage : public QWidget
{
    Q_OBJECT

public:
    explicit SettingsPage(Services &services, QWidget *parent = nullptr);
    QTabWidget *tabs() const { return m_tabs; }

public slots:
    void refresh();

private:
    Services &m_services;
    QTabWidget *m_tabs;
};

} // namespace sm

#endif

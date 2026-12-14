#ifndef SM_ACCOUNTDIALOGS_H
#define SM_ACCOUNTDIALOGS_H

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;

namespace sm {

class Services;
struct User;

namespace ui {
class MessageLine;
}

// FR-A7: the signed-in user changes their own password or username; an admin also sets an approval PIN (FR-A8).
class OwnAccountDialog : public QDialog
{
    Q_OBJECT

public:
    explicit OwnAccountDialog(Services &services, QWidget *parent = nullptr);

private slots:
    void savePassword();
    void saveUsername();
    void savePin();
    void removePin();

private:
    void showPinState();

    Services &m_services;
    QWidget *m_pinTab = nullptr;
    QLineEdit *m_pin = nullptr;
    QLineEdit *m_pinAgain = nullptr;
    QLineEdit *m_pinPassword = nullptr;
    QLabel *m_pinState = nullptr;
    QLineEdit *m_current;
    QLineEdit *m_new;
    QLineEdit *m_again;
    QLineEdit *m_username;
    QLineEdit *m_usernamePassword;
    ui::MessageLine *m_message;
};

// FR-A3: an admin adds a user.
class AddUserDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AddUserDialog(Services &services, QWidget *parent = nullptr);
    qint64 userId() const { return m_userId; }

private slots:
    void addUser();

private:
    Services &m_services;
    QLineEdit *m_username;
    QComboBox *m_role;
    QLineEdit *m_password;
    QLineEdit *m_again;
    ui::MessageLine *m_message;
    qint64 m_userId = 0;
};

// FR-A3: an admin sets a new password for a user.
class SetPasswordDialog : public QDialog
{
    Q_OBJECT

public:
    SetPasswordDialog(Services &services, const User &user, QWidget *parent = nullptr);

private slots:
    void savePassword();

private:
    Services &m_services;
    qint64 m_userId;
    QLineEdit *m_password;
    QLineEdit *m_again;
    ui::MessageLine *m_message;
};

} // namespace sm

#endif

#ifndef SM_STARTUPDIALOGS_H
#define SM_STARTUPDIALOGS_H

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QWidget;

namespace sm {

class Services;

namespace ui {
class MessageLine;
}

// FR-L2: the only screen without a valid licence key.
class ActivationDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ActivationDialog(Services &services, QWidget *parent = nullptr);

private slots:
    void copyCode();
    void loadKey();
    void activate();

private:
    Services &m_services;
    QString m_machineCode;
    QPlainTextEdit *m_key;
    QPushButton *m_activate;
    ui::MessageLine *m_message;
};

// FR-A1: the shop's name, the home currency and the first admin.
class FirstRunDialog : public QDialog
{
    Q_OBJECT

public:
    explicit FirstRunDialog(Services &services, QWidget *parent = nullptr);

private slots:
    void currencyChanged();
    void setUp();

private:
    Services &m_services;
    QLineEdit *m_shopName;
    QComboBox *m_currency;
    QWidget *m_byHand;
    QLineEdit *m_code;
    QLineEdit *m_currencyName;
    QLineEdit *m_symbol;
    QSpinBox *m_decimals;
    QLineEdit *m_username;
    QLineEdit *m_password;
    QLineEdit *m_again;
    ui::MessageLine *m_message;
};

// FR-A2: signing in. Accepted once someone has signed in.
class SignInDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SignInDialog(Services &services, QWidget *parent = nullptr);

private slots:
    void signIn();
    void forgotPassword();

private:
    Services &m_services;
    QLineEdit *m_username;
    QLineEdit *m_password;
    ui::MessageLine *m_message;
};

// FR-A5: a forgotten admin password, with a reset code from the vendor.
class ResetPasswordDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ResetPasswordDialog(Services &services, QWidget *parent = nullptr);

private slots:
    void newRequest();
    void copyRequest();
    void savePassword();

private:
    void showRequest(const QString &request);

    Services &m_services;
    QString m_machineCode;
    QLabel *m_request;
    QComboBox *m_admin;
    QPlainTextEdit *m_code;
    QLineEdit *m_password;
    QLineEdit *m_again;
    ui::MessageLine *m_message;
};

} // namespace sm

#endif

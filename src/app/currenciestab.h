#ifndef SM_CURRENCIESTAB_H
#define SM_CURRENCIESTAB_H

#include <QDialog>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDateEdit;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace sm {

class Services;

namespace ui {
class MessageLine;
}

// Adds a currency, or changes one (FR-C1, FR-C2).
class CurrencyDialog : public QDialog
{
    Q_OBJECT

public:
    // An empty code adds a new currency.
    CurrencyDialog(Services &services, const QString &code, QWidget *parent = nullptr);

private slots:
    void commonChanged();
    void save();

private:
    Services &m_services;
    QString m_code;
    QComboBox *m_common = nullptr;
    QLineEdit *m_codeBox;
    QLineEdit *m_name;
    QLineEdit *m_symbol;
    QSpinBox *m_decimals;
    QCheckBox *m_cash = nullptr;
    ui::MessageLine *m_message;
};

// Settings > Currencies: the currencies, and each one's exchange rates by date (section 5).
class CurrenciesTab : public QWidget
{
    Q_OBJECT

public:
    explicit CurrenciesTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void addCurrency();
    void editCurrency();
    void toggleCash();
    void toggleActive();
    void currencyChanged();
    void rateChosen();
    void saveRate();
    void deleteRate();

private:
    QString selectedCode() const;
    void showRates();

    Services &m_services;
    QTableWidget *m_currencies;
    QPushButton *m_edit;
    QPushButton *m_cash;
    QPushButton *m_active;
    QGroupBox *m_ratesBox;
    QLabel *m_rateHint;
    QTableWidget *m_rates;
    QDateEdit *m_rateDate;
    QLineEdit *m_rate;
    QPushButton *m_saveRate;
    QPushButton *m_deleteRate;
    ui::MessageLine *m_message;
};

} // namespace sm

#endif

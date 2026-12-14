#ifndef SM_MONEYPAGE_H
#define SM_MONEYPAGE_H

#include "dayclose.h"
#include "expenses.h"
#include "moneyaccounts.h"
#include "transfers.h"

#include <QWidget>

class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;
class QTableWidget;

namespace sm {

class Services;

namespace ui {
class MessageLine;
class NumberEdit;
}

// Money > Accounts (FR-F5), admins only: every account's balance, and the chosen one's entries one by one with the
// document each came from and the balance after it.
class AccountsTab : public QWidget
{
    Q_OBJECT

public:
    explicit AccountsTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void accountChosen();
    void showEntries();
    void saveCsv();

private:
    Services &m_services;
    qint64 m_id = 0;
    QList<AccountEntry> m_entries;
    QTableWidget *m_accounts;
    QLabel *m_title;
    QDateEdit *m_from;
    QDateEdit *m_to;
    QTableWidget *m_table;
    ui::MessageLine *m_message;
};

// Money > Expenses (FR-F1, FR-F2): recording one, and the list with voiding for admins. A clerk, when allowed,
// pays from the home cash drawer today and sees only their own of the day.
class ExpensesTab : public QWidget
{
    Q_OBJECT

public:
    explicit ExpensesTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void accountChanged();
    void updatePreview();
    void recordExpense();
    void showList();
    void voidExpense();

private:
    bool readInput(ExpenseInput *in, bool quiet) const;

    Services &m_services;
    QDateEdit *m_date;
    QComboBox *m_category;
    QLineEdit *m_description;
    QComboBox *m_account;
    ui::NumberEdit *m_amount;
    QLabel *m_amountCurrency = nullptr;
    QLabel *m_rateLabel;
    QLineEdit *m_rate;
    QComboBox *m_supplier;
    QLineEdit *m_reference;
    QLabel *m_preview;
    QDateEdit *m_from;
    QDateEdit *m_to;
    QComboBox *m_categoryFilter;
    QComboBox *m_status;
    QTableWidget *m_table;
    QLineEdit *m_voidReason;
    ui::MessageLine *m_message;
};

// Money > Transfers (FR-F3, FR-F4), admins only: money moved between accounts, and money the owner put in or took
// out; each reversed with a reason.
class TransfersTab : public QWidget
{
    Q_OBJECT

public:
    explicit TransfersTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void kindChanged();
    void updatePreview();
    void recordTransfer();
    void showList();
    void reverseTransfer();

private:
    bool readInput(TransferInput *in, bool quiet) const;
    bool currenciesDiffer() const;

    Services &m_services;
    QComboBox *m_kind;
    QDateEdit *m_date;
    QList<QWidget *> m_betweenRows; // the labels and boxes shown for a transfer between accounts
    QList<QWidget *> m_ownerRows;   // and for the owner's money
    QComboBox *m_from;
    ui::NumberEdit *m_fromAmount;
    QLabel *m_fromCurrency = nullptr;
    QComboBox *m_to;
    QLabel *m_toAmountLabel;
    QWidget *m_toAmountRow;
    ui::NumberEdit *m_toAmount;
    QLabel *m_toCurrency = nullptr;
    QComboBox *m_ownerAccount;
    ui::NumberEdit *m_ownerAmount;
    QLabel *m_ownerCurrency = nullptr;
    QLineEdit *m_reference;
    QLineEdit *m_note;
    QLabel *m_preview;
    QDateEdit *m_listFrom;
    QDateEdit *m_listTo;
    QTableWidget *m_table;
    QLineEdit *m_reason;
    ui::MessageLine *m_message;
};

// Money > Day close (FR-C9): each cash drawer counted against what it should hold, the day's takings by payment
// method, and the closes made, printed as slips.
class DayCloseTab : public QWidget
{
    Q_OBJECT

public:
    explicit DayCloseTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void dateChanged();
    void updateDifferences();
    void closeDay();
    void showCloses();
    void printSlip();
    void saveSlipPdf();

private:
    // The counts typed; false, after saying why, if one isn't a number.
    bool readInput(DayCloseInput *in, bool quiet) const;
    void showPreview();
    qint64 chosenClose() const;

    Services &m_services;
    bool m_pickDate = false; // admins close any day; a clerk today only
    QDateEdit *m_date;
    QTableWidget *m_drawers;
    QList<ui::NumberEdit *> m_counts;
    QTableWidget *m_takings;
    QLineEdit *m_note;
    QLabel *m_summary;
    QTableWidget *m_closes;
    ui::MessageLine *m_message;
};

// Money (section 11): for admins the accounts, expenses, transfers and the day close; for a clerk the day close,
// and expenses when an admin allows them.
class MoneyPage : public QWidget
{
    Q_OBJECT

public:
    explicit MoneyPage(Services &services, QWidget *parent = nullptr);
    QTabWidget *tabs() const { return m_tabs; }

public slots:
    void refresh();
    void showDayClose();

private:
    QTabWidget *m_tabs;
    DayCloseTab *m_dayClose;
};

} // namespace sm

#endif

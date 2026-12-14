#ifndef SM_BACKUPTABS_H
#define SM_BACKUPTABS_H

#include "backup.h"

#include <QDialog>
#include <QWidget>

class QComboBox;
class QDateEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace sm {

class Services;

namespace ui {
class MessageLine;

// Asks for a folder to copy a backup to, or a backup file to restore; an empty string if cancelled. Tests set the
// answers.
QString askBackupFolder(QWidget *parent);
QString askBackupFile(QWidget *parent, const QString &startFolder);
void setBackupPathsForTests(const QString &folder, const QString &file);
} // namespace ui

// What a chosen backup holds and whether it passed the checks; if it did, the admin's password, and the backup is
// staged for the next start (FR-B3).
class RestoreDialog : public QDialog
{
    Q_OBJECT

public:
    RestoreDialog(Services &services, const QString &path, const BackupContents &contents, QWidget *parent = nullptr);

private slots:
    void restore();

private:
    Services &m_services;
    QString m_path;
    QLineEdit *m_password = nullptr;
    ui::MessageLine *m_message = nullptr;
};

// Settings > Backup (section 14): the daily backups, a copy to a folder, restore and the demo data.
class BackupTab : public QWidget
{
    Q_OBJECT

public:
    explicit BackupTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void backUpTo();
    void restoreBackup();
    void cancelRestore();
    void openFolder();
    void loadDemo();

private:
    Services &m_services;
    QLabel *m_dailyState;
    QTableWidget *m_table;
    QLabel *m_copyState;
    QWidget *m_staged;
    QPushButton *m_loadDemo;
    QLabel *m_demoState;
    ui::MessageLine *m_message;
};

// Settings > Audit log (FR-A9): who did what and when, filtered by dates, user, action and words.
class AuditTab : public QWidget
{
    Q_OBJECT

public:
    explicit AuditTab(Services &services, QWidget *parent = nullptr);

public slots:
    void refresh();
    void showEntries();

private slots:
    void saveCsv();

private:
    Services &m_services;
    QDateEdit *m_from;
    QDateEdit *m_to;
    QComboBox *m_user;
    QComboBox *m_action;
    QLineEdit *m_words;
    QTableWidget *m_table;
    QLabel *m_count;
    ui::MessageLine *m_message;
};

} // namespace sm

#endif

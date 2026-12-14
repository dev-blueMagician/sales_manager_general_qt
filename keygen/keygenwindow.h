#ifndef SM_KEYGENWINDOW_H
#define SM_KEYGENWINDOW_H

#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QRadioButton;
class QTableWidget;

namespace sm {

// The key generator's window (FR-L5): open or create the vendor key pair, issue licence keys and reset codes,
// and see the log.
class KeygenWindow : public QWidget
{
    Q_OBJECT

public:
    explicit KeygenWindow(QWidget *parent = nullptr);

    // The folder offered by default: Documents\SalesKeygen.
    static QString defaultFolder();

private slots:
    void openKeyFile();
    void createKeyPair();
    void issue();
    void copyResult();
    void saveResult();
    void kindChanged();

private:
    void setKeyFile(const QString &path);
    void showLog();
    void showMessage(const QString &text, bool problem);
    QString askPassphrase();

    QString m_keyFile;
    QLabel *m_keyFileLabel;
    QLabel *m_publicKeyLabel;
    QRadioButton *m_licenceKind;
    QRadioButton *m_resetKind;
    QLineEdit *m_code;
    QLineEdit *m_note;
    QCheckBox *m_confirmed;
    QPushButton *m_issue;
    QPlainTextEdit *m_result;
    QPushButton *m_copy;
    QPushButton *m_save;
    QLabel *m_message;
    QTableWidget *m_log;
    QString m_issued;
};

} // namespace sm

#endif

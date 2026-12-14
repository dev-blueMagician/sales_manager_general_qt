#ifndef SM_MAINWINDOW_H
#define SM_MAINWINDOW_H

#include <QList>
#include <QMainWindow>
#include <QMap>
#include <QPointer>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTimer;

namespace sm {

class Services;

namespace ui {
class MessageLine;
}

// The main window (section 16, Main window): the sidebar, the header and one page at a time, the idle lock and
// the hotkeys. It shows the signed-in user's look (FR-T3) while it is open, and the colourful style again after.
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    // app.exec() returns these to runApplication().
    static const int kSignOutExitCode = 1001;
    static const int kRestartExitCode = 1002;

    enum class Page {
        Home,
        Sell,
        Sales,
        Customers,
        Products,
        Suppliers,
        Purchasing,
        Consignment,
        Eshops,
        Money,
        Reports,
        Settings
    };

    explicit MainWindow(Services &services, QWidget *parent = nullptr);
    ~MainWindow() override;

    // Whether the signed-in user's role may see a page (FR-A4).
    bool canSee(Page page) const;
    bool hasPage(Page page) const { return m_pages.contains(page); }
    QWidget *page(Page page) const;
    Page currentPage() const;
    bool isLocked() const { return m_locked; }
    QList<Page> pageOrder() const { return m_order; }

public slots:
    void showPage(sm::MainWindow::Page page);
    void showPageAt(int index);
    void lock();
    void signOut();
    void showHotkeys();
    void showOwnAccount();
    // FR-T3: switches the signed-in user between the colourful and the plain style, and keeps the choice.
    void toggleLook();
    void refreshCurrent();
    // Asks runApplication() to start again, for a restore.
    void restart();

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void unlock();
    void checkIdle();
    void checkBackup();
    void sidebarChanged(int row);

private:
    void buildPages();
    void addPage(Page page, QWidget *widget);
    QWidget *buildHeader();
    QWidget *buildLockScreen();
    // The sidebar's icons and the look button's text, for the current look.
    void showLook();

    Services &m_services;
    QListWidget *m_sidebar;
    QPushButton *m_lookButton = nullptr;
    QStackedWidget *m_stack;
    QWidget *m_content;
    QWidget *m_lockScreen;
    QLineEdit *m_unlockPassword;
    ui::MessageLine *m_lockMessage;
    QTimer *m_idleTimer;
    QTimer *m_backupTimer;
    QMap<Page, QWidget *> m_pages;
    QList<Page> m_order;
    bool m_locked = false;
    QList<QPointer<QWidget>> m_hiddenWindows;
};

} // namespace sm

#endif

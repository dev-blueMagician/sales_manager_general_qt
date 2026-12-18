#include "mainwindow.h"

#include "accountdialogs.h"
#include "consignmentpage.h"
#include "customerspage.h"
#include "error.h"
#include "eshopspage.h"
#include "homepage.h"
#include "inputhelper.h"
#include "moneypage.h"
#include "productspage.h"
#include "purchasingpage.h"
#include "reportspage.h"
#include "salespage.h"
#include "services.h"
#include "sellpage.h"
#include "settingspage.h"
#include "supplierspage.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMetaObject>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace sm {

namespace {

QPushButton *headerButton(const QString &text, const QString &name, const QString &icon, QWidget *parent)
{
    auto *b = new QPushButton(text, parent);
    b->setObjectName(name);
    // The icon's colour follows the look (MainWindow::showLook): gold on the colourful style's navy header.
    b->setProperty("headerIcon", icon);
    b->setIcon(ui::themeIcon(icon, ui::headerIconColor()));
    b->setFocusPolicy(Qt::NoFocus);
    ui::setStyleProperty(b, "variant", QStringLiteral("ghost"));
    return b;
}

struct PageInfo
{
    MainWindow::Page page;
    const char *title;
    const char *icon;
};

// Every page in sidebar order, with its title and icon.
const PageInfo kPageInfo[] = {
    {MainWindow::Page::Home, SM_TEXT_KEY("pages.home"), "home"},
    {MainWindow::Page::Sell, SM_TEXT_KEY("pages.sell"), "sell"},
    {MainWindow::Page::Sales, SM_TEXT_KEY("pages.sales"), "sales"},
    {MainWindow::Page::Customers, SM_TEXT_KEY("pages.customers"), "customers"},
    {MainWindow::Page::Products, SM_TEXT_KEY("pages.products"), "products"},
    {MainWindow::Page::Suppliers, SM_TEXT_KEY("pages.suppliers"), "suppliers"},
    {MainWindow::Page::Purchasing, SM_TEXT_KEY("pages.purchasing"), "purchasing"},
    {MainWindow::Page::Consignment, SM_TEXT_KEY("pages.consignment"), "consignment"},
    {MainWindow::Page::Eshops, SM_TEXT_KEY("pages.eshops"), "eshops"},
    {MainWindow::Page::Money, SM_TEXT_KEY("pages.money"), "money"},
    {MainWindow::Page::Reports, SM_TEXT_KEY("pages.reports"), "reports"},
    {MainWindow::Page::Settings, SM_TEXT_KEY("pages.settings"), "settings"},
};

const PageInfo &pageInfo(MainWindow::Page page)
{
    for (const PageInfo &info : kPageInfo) {
        if (info.page == page)
            return info;
    }
    return kPageInfo[0];
}

struct HotkeyRow
{
    const char *keys;
    const char *what;
};

const HotkeyRow kHotkeys[] = {
    {SM_TEXT_KEY("hotkeys.f1Keys"), SM_TEXT_KEY("hotkeys.f1")},
    {SM_TEXT_KEY("hotkeys.pagesKeys"), SM_TEXT_KEY("hotkeys.pages")},
    {SM_TEXT_KEY("hotkeys.newKeys"), SM_TEXT_KEY("hotkeys.new")},
    {SM_TEXT_KEY("hotkeys.saveKeys"), SM_TEXT_KEY("hotkeys.save")},
    {SM_TEXT_KEY("hotkeys.saveNextKeys"), SM_TEXT_KEY("hotkeys.saveNext")},
    {SM_TEXT_KEY("hotkeys.searchKeys"), SM_TEXT_KEY("hotkeys.search")},
    {SM_TEXT_KEY("hotkeys.refreshKeys"), SM_TEXT_KEY("hotkeys.refresh")},
    {SM_TEXT_KEY("hotkeys.printKeys"), SM_TEXT_KEY("hotkeys.print")},
    {SM_TEXT_KEY("hotkeys.lockKeys"), SM_TEXT_KEY("hotkeys.lock")},
    {SM_TEXT_KEY("hotkeys.stepKeys"), SM_TEXT_KEY("hotkeys.step")},
    {SM_TEXT_KEY("hotkeys.saleKeys"), SM_TEXT_KEY("hotkeys.sale")},
};

} // namespace

MainWindow::MainWindow(Services &services, QWidget *parent)
    : QMainWindow(parent)
    , m_services(services)
{
    setWindowTitle(T("app.name") + QStringLiteral(" - ") + m_services.shopName());
    setObjectName(QStringLiteral("mainWindow"));
    // FR-T3: the user's look applies from sign-in.
    ui::setLook(m_services.accounts.currentUser().plainLook ? ui::Look::Plain : ui::Look::Colourful);

    auto *central = new QWidget(this);
    auto *centralLayout = new QVBoxLayout(central);
    centralLayout->setContentsMargins(0, 0, 0, 0);
    centralLayout->setSpacing(0);

    m_content = new QWidget(central);
    auto *contentLayout = new QHBoxLayout(m_content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    auto *sidebarPanel = new QFrame(m_content);
    sidebarPanel->setObjectName(QStringLiteral("sidebarPanel"));
    sidebarPanel->setFixedWidth(210);
    auto *sidebarLayout = new QVBoxLayout(sidebarPanel);
    sidebarLayout->setContentsMargins(0, 14, 0, 10);
    sidebarLayout->setSpacing(8);
    auto *brandRow = new QHBoxLayout;
    brandRow->setContentsMargins(14, 0, 14, 6);
    auto *logo = new QLabel(sidebarPanel);
    logo->setPixmap(ui::logoPixmap(30));
    auto *brand = ui::titleLabel(T("app.name"), sidebarPanel);
    brand->setObjectName(QStringLiteral("sidebarBrand"));
    brandRow->addWidget(logo);
    brandRow->addWidget(brand, 1);
    sidebarLayout->addLayout(brandRow);
    m_sidebar = new QListWidget(sidebarPanel);
    m_sidebar->setObjectName(QStringLiteral("sidebar"));
    m_sidebar->setIconSize(QSize(20, 20));
    m_sidebar->setFocusPolicy(Qt::NoFocus);
    m_sidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sidebarLayout->addWidget(m_sidebar, 1);
    auto *version = ui::hintLabel(T("app.version").arg(QStringLiteral(SM_VERSION)), sidebarPanel);
    version->setObjectName(QStringLiteral("sidebarVersion"));
    version->setContentsMargins(14, 0, 14, 0);
    sidebarLayout->addWidget(version);
    contentLayout->addWidget(sidebarPanel);

    auto *right = new QWidget(m_content);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);
    rightLayout->addWidget(buildHeader());
    m_stack = new QStackedWidget(right);
    m_stack->setObjectName(QStringLiteral("pages"));
    rightLayout->addWidget(m_stack, 1);
    auto *footer = ui::hintLabel(T("hotkeys.footer"), right);
    footer->setAlignment(Qt::AlignRight);
    footer->setContentsMargins(0, 2, 14, 4);
    rightLayout->addWidget(footer);
    contentLayout->addWidget(right, 1);

    centralLayout->addWidget(m_content, 1);
    m_lockScreen = buildLockScreen();
    m_lockScreen->setParent(central);
    centralLayout->addWidget(m_lockScreen, 1);
    m_lockScreen->hide();
    setCentralWidget(central);

    buildPages();
    showLook();
    connect(m_sidebar, &QListWidget::currentRowChanged, this, &MainWindow::sidebarChanged);
    if (!m_order.isEmpty())
        showPage(m_services.accounts.isAdmin() ? Page::Home : (hasPage(Page::Sell) ? Page::Sell : m_order.first()));

    if (ui::InputHelper *helper = ui::InputHelper::instance()) {
        connect(helper, &ui::InputHelper::pageRequested, this, &MainWindow::showPageAt);
        connect(helper, &ui::InputHelper::lockRequested, this, &MainWindow::lock);
        connect(helper, &ui::InputHelper::hotkeysRequested, this, &MainWindow::showHotkeys);
        connect(helper, &ui::InputHelper::refreshRequested, this, &MainWindow::refreshCurrent);
        helper->noteInput();
    }
    m_idleTimer = new QTimer(this);
    m_idleTimer->setInterval(5000);
    connect(m_idleTimer, &QTimer::timeout, this, &MainWindow::checkIdle);
    m_idleTimer->start();
    // The daily backup is checked every 15 minutes, so one is made on a new day while the app stays open (FR-B1).
    m_backupTimer = new QTimer(this);
    m_backupTimer->setInterval(15 * 60 * 1000);
    connect(m_backupTimer, &QTimer::timeout, this, &MainWindow::checkBackup);
    m_backupTimer->start();

    resize(1200, 720);
    ui::restoreWindowSize(this, QStringLiteral("main"), m_services.dataDir);
}

MainWindow::~MainWindow()
{
    if (ui::InputHelper *helper = ui::InputHelper::instance())
        helper->setLocked(false);
    // The sign-in screen and first run are in the colourful style.
    ui::setLook(ui::Look::Colourful);
}

QWidget *MainWindow::buildHeader()
{
    auto *header = new QFrame(this);
    header->setObjectName(QStringLiteral("header"));
    auto *layout = new QHBoxLayout(header);
    layout->setContentsMargins(18, 8, 12, 8);
    layout->addWidget(ui::titleLabel(m_services.shopName(), header));
    layout->addStretch();
    const User &user = m_services.accounts.currentUser();
    auto *chip = new QLabel(T("header.signedInAs").arg(user.username, roleName(user.role)), header);
    chip->setObjectName(QStringLiteral("userChip"));
    chip->setTextFormat(Qt::PlainText);
    layout->addWidget(chip);
    layout->addSpacing(6);
    QPushButton *hotkeys = headerButton(T("header.hotkeys"), QStringLiteral("hotkeysButton"), QStringLiteral("hotkeys"), header);
    QPushButton *account = headerButton(T("header.password"), QStringLiteral("accountButton"), QStringLiteral("password"), header);
    m_lookButton = headerButton(QString(), QStringLiteral("lookButton"), QStringLiteral("look"), header);
    QPushButton *out = headerButton(T("header.signOut"), QStringLiteral("signOutButton"), QStringLiteral("signout"), header);
    QPushButton *lockButton = headerButton(T("header.lock"), QStringLiteral("lockButton"), QStringLiteral("lock"), header);
    hotkeys->setToolTip(T("hotkeys.f1Keys"));
    lockButton->setToolTip(T("hotkeys.lockKeys"));
    layout->addWidget(hotkeys);
    layout->addWidget(account);
    layout->addWidget(m_lookButton);
    layout->addWidget(out);
    layout->addWidget(lockButton);
    connect(hotkeys, &QPushButton::clicked, this, &MainWindow::showHotkeys);
    connect(account, &QPushButton::clicked, this, &MainWindow::showOwnAccount);
    connect(m_lookButton, &QPushButton::clicked, this, &MainWindow::toggleLook);
    connect(out, &QPushButton::clicked, this, &MainWindow::signOut);
    connect(lockButton, &QPushButton::clicked, this, &MainWindow::lock);
    return header;
}

QWidget *MainWindow::buildLockScreen()
{
    auto *screen = new QWidget(this);
    screen->setObjectName(QStringLiteral("lockScreen"));
    auto *outer = new QVBoxLayout(screen);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(ui::banner(T("lock.title"), screen));
    auto *body = new QWidget(screen);
    body->setObjectName(QStringLiteral("pageBody"));
    outer->addWidget(body, 1);
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->addStretch(1);
    auto *card = new QFrame(body);
    card->setProperty("role", QStringLiteral("card"));
    card->setProperty("accent", QStringLiteral("primary"));
    card->setMaximumWidth(460);
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(20, 16, 20, 16);
    auto *who = ui::titleLabel(QString(), card);
    who->setObjectName(QStringLiteral("lockedUser"));
    cardLayout->addWidget(who);
    cardLayout->addWidget(ui::hintLabel(T("lock.explain"), card));
    m_unlockPassword = new QLineEdit(card);
    m_unlockPassword->setObjectName(QStringLiteral("unlockPassword"));
    m_unlockPassword->setEchoMode(QLineEdit::Password);
    auto *form = new QFormLayout;
    form->addRow(T("signIn.password"), m_unlockPassword);
    cardLayout->addLayout(form);
    m_lockMessage = new ui::MessageLine(card);
    cardLayout->addWidget(m_lockMessage);
    auto *unlockButton = new QPushButton(T("lock.unlock"), card);
    unlockButton->setObjectName(QStringLiteral("unlock"));
    unlockButton->setDefault(true);
    auto *out = new QPushButton(T("lock.signOut"), card);
    out->setObjectName(QStringLiteral("lockSignOut"));
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(out);
    buttons->addStretch();
    buttons->addWidget(unlockButton);
    cardLayout->addLayout(buttons);
    auto *centre = new QHBoxLayout;
    centre->addStretch();
    centre->addWidget(card, 1);
    centre->addStretch();
    bodyLayout->addLayout(centre);
    bodyLayout->addStretch(2);
    connect(unlockButton, &QPushButton::clicked, this, &MainWindow::unlock);
    connect(m_unlockPassword, &QLineEdit::returnPressed, this, &MainWindow::unlock);
    connect(out, &QPushButton::clicked, this, [this]() {
        if (ui::confirm(this, T("lock.signOutConfirm")))
            signOut();
    });
    return screen;
}

void MainWindow::addPage(Page page, QWidget *widget)
{
    if (!canSee(page)) {
        delete widget;
        return;
    }
    const PageInfo &info = pageInfo(page);
    m_pages.insert(page, widget);
    m_order.append(page);
    m_stack->addWidget(new ui::FitScroll(widget, m_stack));
    auto *item = new QListWidgetItem(T(info.title), m_sidebar); // its icon comes from showLook()
    const int n = m_order.size();
    if (n <= 10)
        item->setToolTip(QStringLiteral("Ctrl+%1").arg(n == 10 ? 0 : n));
}

void MainWindow::buildPages()
{
    // Pages a role may not see aren't built at all.
    auto *home = new HomePage(m_services);
    auto *sell = new SellPage(m_services);
    auto *sales = new SalesPage(m_services);
    auto *products = new ProductsPage(m_services);
    addPage(Page::Home, home);
    addPage(Page::Sell, sell);
    addPage(Page::Sales, sales);
    addPage(Page::Customers, new CustomersPage(m_services));
    addPage(Page::Products, products);
    if (canSee(Page::Suppliers))
        addPage(Page::Suppliers, new SuppliersPage(m_services));
    if (canSee(Page::Purchasing)) {
        auto *purchasing = new PurchasingPage(m_services);
        addPage(Page::Purchasing, purchasing);
        connect(purchasing, &PurchasingPage::labelsRequested, this, [this, products](qint64 id) {
            showPage(Page::Products);
            products->showPurchaseLabels(id);
        });
    }
    if (canSee(Page::Consignment))
        addPage(Page::Consignment, new ConsignmentPage(m_services));
    if (canSee(Page::Eshops))
        addPage(Page::Eshops, new EshopsPage(m_services));
    auto *money = new MoneyPage(m_services);
    addPage(Page::Money, money);
    if (canSee(Page::Reports))
        addPage(Page::Reports, new ReportsPage(m_services));
    if (canSee(Page::Settings))
        addPage(Page::Settings, new SettingsPage(m_services));

    connect(home, &HomePage::sellRequested, this, [this, sell]() {
        showPage(Page::Sell);
        sell->newSale();
    });
    connect(home, &HomePage::returnRequested, this, [this, sales]() {
        showPage(Page::Sales);
        sales->showReturns();
    });
    connect(home, &HomePage::customersRequested, this, [this]() { showPage(Page::Customers); });
    connect(home, &HomePage::courierCashRequested, this, [this, sales]() {
        showPage(Page::Sales);
        sales->showCourierCash();
    });
    connect(home, &HomePage::dayCloseRequested, this, [this, money]() {
        showPage(Page::Money);
        money->showDayClose();
    });
    // An exchange: the return is put together on the Sales page, the new sale at the counter (FR-S11).
    connect(sales, &SalesPage::exchangeRequested, this, [this, sell](const ReturnInput &input) {
        showPage(Page::Sell);
        sell->startExchange(input);
    });
    connect(sell, &SellPage::saleSaved, sales, &SalesPage::refresh);
}

bool MainWindow::canSee(Page page) const
{
    if (m_services.accounts.isAdmin())
        return true;
    switch (page) {
    case Page::Home:
    case Page::Sell:
    case Page::Sales:
    case Page::Customers:
    case Page::Products:
    case Page::Money:
        return true;
    default:
        return false;
    }
}

QWidget *MainWindow::page(Page page) const
{
    return m_pages.value(page, nullptr);
}

MainWindow::Page MainWindow::currentPage() const
{
    const int row = m_sidebar->currentRow();
    return row >= 0 && row < m_order.size() ? m_order.at(row) : Page::Home;
}

void MainWindow::showPage(Page page)
{
    const int index = m_order.indexOf(page);
    if (index >= 0)
        showPageAt(index);
}

void MainWindow::showPageAt(int index)
{
    if (m_locked || index < 0 || index >= m_order.size())
        return;
    if (m_sidebar->currentRow() != index)
        m_sidebar->setCurrentRow(index);
    else
        sidebarChanged(index);
}

void MainWindow::sidebarChanged(int row)
{
    if (row < 0 || row >= m_order.size())
        return;
    m_stack->setCurrentIndex(row);
    refreshCurrent();
}

void MainWindow::refreshCurrent()
{
    if (m_locked)
        return;
    if (QWidget *w = page(currentPage())) {
        if (w->metaObject()->indexOfMethod("refresh()") >= 0)
            QMetaObject::invokeMethod(w, "refresh");
    }
}

void MainWindow::lock()
{
    if (m_locked)
        return;
    m_locked = true;
    if (ui::InputHelper *helper = ui::InputHelper::instance())
        helper->setLocked(true);
    m_hiddenWindows.clear();
    for (QWidget *w : QApplication::topLevelWidgets()) {
        if (w != this && w->isVisible() && w->isWindow() && qobject_cast<QDialog *>(w)) {
            m_hiddenWindows.append(w);
            w->hide();
        }
    }
    const User &user = m_services.accounts.currentUser();
    if (auto *who = m_lockScreen->findChild<QLabel *>(QStringLiteral("lockedUser")))
        who->setText(T("lock.signedInAs").arg(user.username));
    m_content->hide();
    m_lockScreen->show();
    m_lockMessage->clearMessage();
    m_unlockPassword->clear();
    m_unlockPassword->setFocus();
    m_services.audit.record(QStringLiteral("locked"));
}

void MainWindow::unlock()
{
    try {
        if (!m_services.accounts.checkPassword(m_unlockPassword->text())) {
            m_lockMessage->showError(T("lock.wrongPassword"));
            m_unlockPassword->clear();
            m_unlockPassword->setFocus();
            return;
        }
    } catch (const Error &e) {
        m_lockMessage->showError(e.message());
        return;
    }
    m_locked = false;
    if (ui::InputHelper *helper = ui::InputHelper::instance()) {
        helper->setLocked(false);
        helper->noteInput();
    }
    m_unlockPassword->clear();
    m_lockScreen->hide();
    m_content->show();
    m_services.audit.record(QStringLiteral("unlocked"));
    for (const QPointer<QWidget> &w : m_hiddenWindows) {
        if (w)
            w->show();
    }
    m_hiddenWindows.clear();
}

void MainWindow::checkIdle()
{
    if (m_locked)
        return;
    ui::InputHelper *helper = ui::InputHelper::instance();
    if (!helper)
        return;
    const qint64 limit = qint64(m_services.settings.idleLockMinutes()) * 60 * 1000;
    if (helper->msSinceInput() >= limit)
        lock();
}

void MainWindow::checkBackup()
{
    m_services.backups.makeDailyBackup();
}

void MainWindow::signOut()
{
    m_services.accounts.signOut();
    ui::saveWindowSize(this, QStringLiteral("main"), m_services.dataDir);
    QApplication::exit(kSignOutExitCode);
}

void MainWindow::restart()
{
    ui::saveWindowSize(this, QStringLiteral("main"), m_services.dataDir);
    QApplication::exit(kRestartExitCode);
}

void MainWindow::showHotkeys()
{
    if (m_locked)
        return;
    QDialog dialog(this);
    dialog.setWindowTitle(T("hotkeys.title"));
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(ui::titleLabel(T("hotkeys.title"), &dialog));
    auto *table = new QTableWidget(&dialog);
    table->setObjectName(QStringLiteral("hotkeys"));
    ui::setUpTable(table, {T("hotkeys.keysColumn"), T("hotkeys.whatColumn")});
    ui::keepOrder(table);
    const int count = int(sizeof(kHotkeys) / sizeof(kHotkeys[0]));
    table->setRowCount(count);
    for (int i = 0; i < count; ++i) {
        ui::setCell(table, i, 0, T(kHotkeys[i].keys));
        ui::setCell(table, i, 1, T(kHotkeys[i].what));
    }
    table->resizeColumnsToContents();
    layout->addWidget(table, 1);
    auto *close = new QPushButton(T("common.close"), &dialog);
    close->setObjectName(QStringLiteral("close"));
    close->setDefault(true);
    auto *row = new QHBoxLayout;
    row->addStretch();
    row->addWidget(close);
    layout->addLayout(row);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.resize(640, 440);
    dialog.exec();
}

void MainWindow::showOwnAccount()
{
    if (m_locked)
        return;
    OwnAccountDialog dialog(m_services, this);
    dialog.exec();
}

void MainWindow::toggleLook()
{
    if (m_locked)
        return;
    const bool plain = ui::currentLook() == ui::Look::Colourful;
    m_services.accounts.setOwnLook(plain);
    ui::setLook(plain ? ui::Look::Plain : ui::Look::Colourful);
    showLook();
}

void MainWindow::showLook()
{
    for (int i = 0; i < m_order.size() && i < m_sidebar->count(); ++i) {
        const QString icon = QString::fromLatin1(pageInfo(m_order.at(i)).icon);
        m_sidebar->item(i)->setIcon(ui::themeIcon(icon, ui::sidebarIconColor(icon)));
    }
    for (QPushButton *b : findChildren<QPushButton *>()) {
        const QString icon = b->property("headerIcon").toString();
        if (!icon.isEmpty())
            b->setIcon(ui::themeIcon(icon, ui::headerIconColor()));
    }
    const bool colourful = ui::currentLook() == ui::Look::Colourful;
    m_lookButton->setText(colourful ? T("header.plainStyle") : T("header.colourfulStyle"));
    m_lookButton->setToolTip(colourful ? T("header.plainStyleTip") : T("header.colourfulStyleTip"));
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    ui::saveWindowSize(this, QStringLiteral("main"), m_services.dataDir);
    event->accept();
}

} // namespace sm

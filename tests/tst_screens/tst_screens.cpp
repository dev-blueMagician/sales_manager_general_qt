// Every screen and dialog opens and does its main job (NFR-10). Runs on Qt's offscreen platform, where message
// boxes can't be shown, so ui::confirm() and ui::inform() are answered through the test hook.

#include "accountdialogs.h"
#include "approvaldialog.h"
#include "backuptabs.h"
#include "billdialog.h"
#include "consignmentpage.h"
#include "reportspage.h"
#include "chartview.h"
#include "reportview.h"
#include "countstab.h"
#include "customerspage.h"
#include "deliverytabs.h"
#include "eshopspage.h"
#include "csv.h"
#include "demodata.h"
#include "currenciestab.h"
#include "error.h"
#include "goodslines.h"
#include "homepage.h"
#include "payablestabs.h"
#include "productpicker.h"
#include "quantity.h"
#include "stocktabs.h"
#include "liststab.h"
#include "moneytab.h"
#include "productspage.h"
#include "purchasingpage.h"
#include "inputhelper.h"
#include "labelstab.h"
#include "licence/licence.h"
#include "mainwindow.h"
#include "moneypage.h"
#include "printing.h"
#include "salespage.h"
#include "sellingtab.h"
#include "sellpage.h"
#include "settingspage.h"
#include "startupdialogs.h"
#include "supplierspage.h"
#include "testsupport.h"
#include "texts.h"
#include "theme.h"
#include "uihelpers.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QListWidget>
#include <QCompleter>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QGraphicsEffect>
#include <QImage>
#include <QPainter>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QTimer>
#include <QtTest>

#include <limits>

using namespace sm;

namespace {

template <typename T>
T *child(QWidget *parent, const char *name)
{
    T *w = parent->findChild<T *>(QString::fromLatin1(name));
    if (!w)
        qWarning() << "No child" << name;
    return w;
}

void click(QWidget *parent, const char *name)
{
    QPushButton *b = child<QPushButton>(parent, name);
    QVERIFY(b);
    b->click();
}

// With SM_SCREENSHOT_DIR set, saves a picture of the widget there, for checking the look by eye.
void snap(QWidget *widget, const char *name)
{
    const QString dir = QString::fromLocal8Bit(qgetenv("SM_SCREENSHOT_DIR"));
    if (dir.isEmpty())
        return;
    QApplication::processEvents();
    widget->grab().save(QDir(dir).filePath(QString::fromLatin1(name) + QStringLiteral(".png")));
}

void closeModalSoon()
{
    QTimer::singleShot(50, []() {
        if (QWidget *w = QApplication::activeModalWidget())
            w->close();
    });
}

} // namespace

class TstScreens : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void activation();
    void firstRun();
    void signIn();
    void resetPassword();
    void adminMainWindow();
    void clerkMainWindow();
    void looks();
    void lockAndUnlock();
    void hotkeysFindButtons();
    void usersTab();
    void generalTab();
    void ownAccount();
    void comboBoxesAreSearchable();
    void numberEditSteps();
    void buttonsGetTheirLook();
    void currencies();
    void moneyAccountsAndMethods();
    void lists();
    void products();
    void productsForClerks();
    void stockEntries();
    void damagedGoods();
    void stockCounts();
    void movementsAndLowStock();
    void importingProducts();
    void suppliers();
    void ordersAndReceiving();
    void purchasesAndReturns();
    void paymentsAndDue();
    void sellAtTheCounter();
    void clerkAsksForApproval();
    void approvalDialog();
    void returnsAndExchanges();
    void voidingFromTheList();
    void customersPage();
    void labels();
    void sellingSettings();
    void approvalPin();
    void customerPaymentsAndStatement();
    void moneyPage();
    void clerkDayClose();
    void booksAndMoneySettings();
    void deliveriesAtTheCounter();
    void deliveriesForAnyone();
    void billDialog();
    void paymentsInAnyCurrencyScreens();
    void consignmentScreens();
    void eshopScreens();
    void reportsScreens();
    void backupScreens();
    void auditScreens();
    void tableSorting();
    void longListsOpenQuickly();

private:
    QStringList m_dialogTexts;
    QList<qint64> m_bills; // the sales whose bill would have been shown
    ui::InputHelper *m_helper = nullptr;
};

void TstScreens::initTestCase()
{
    Texts::load(QStringLiteral("en"), QStringLiteral("does-not-exist"));
    ui::loadTheme(QStringLiteral("does-not-exist"));
    m_helper = new ui::InputHelper(qApp);
    qApp->installEventFilter(m_helper);
    ui::setDialogHookForTests([this](const QString &text) {
        m_dialogTexts.append(text);
        return true;
    });
    // FR-S15: the bill after each sale is noted rather than shown; billDialog() opens one itself.
    setBillHookForTests([this](qint64 saleId, const QStringList &) { m_bills.append(saleId); });
}

void TstScreens::activation()
{
    test::Env env;
    ActivationDialog dialog(env.services());
    dialog.show();
    QLabel *code = child<QLabel>(&dialog, "machineCode");
    QVERIFY(code);
    QCOMPARE(code->text().remove(QLatin1Char('-')), test::testMachineCode());
    QPlainTextEdit *key = child<QPlainTextEdit>(&dialog, "key");
    key->setPlainText(QStringLiteral("not a key"));
    click(&dialog, "activate");
    QVERIFY(dialog.result() != QDialog::Accepted);
    QVERIFY(child<QLabel>(&dialog, "message")->isVisible());
    snap(&dialog, "activation");
    key->setPlainText(licence::issueLicenceKey(test::testMachineCode(), test::testSecretKey()));
    click(&dialog, "activate");
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QVERIFY(env.services().licence.isValid());
}

void TstScreens::firstRun()
{
    test::Env env;
    FirstRunDialog dialog(env.services());
    dialog.show();
    child<QLineEdit>(&dialog, "shopName")->setText(QStringLiteral("Corner Shop"));
    QComboBox *currency = child<QComboBox>(&dialog, "currency");
    QVERIFY(currency->property("searchable").toBool());
    currency->setCurrentIndex(currency->findData(QStringLiteral("EUR")));
    child<QLineEdit>(&dialog, "username")->setText(QStringLiteral("owner"));
    child<QLineEdit>(&dialog, "password")->setText(QStringLiteral("short"));
    child<QLineEdit>(&dialog, "again")->setText(QStringLiteral("short"));
    click(&dialog, "setUp");
    QVERIFY(dialog.result() != QDialog::Accepted);
    // The box the problem is about is marked.
    QCOMPARE(child<QLineEdit>(&dialog, "password")->property("state").toString(), QStringLiteral("error"));
    snap(&dialog, "firstrun");
    child<QLineEdit>(&dialog, "password")->setText(QStringLiteral("long enough"));
    child<QLineEdit>(&dialog, "again")->setText(QStringLiteral("long enough"));
    click(&dialog, "setUp");
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(env.services().currencies.homeCode(), QStringLiteral("EUR"));
    // Typing a currency by hand shows its boxes.
    test::Env env2;
    FirstRunDialog second(env2.services());
    second.show();
    QComboBox *c2 = child<QComboBox>(&second, "currency");
    c2->setCurrentIndex(c2->count() - 1);
    QVERIFY(child<QLineEdit>(&second, "code")->isVisible());
}

void TstScreens::signIn()
{
    test::Env env;
    env.setUpShop();
    env.services().accounts.signOut();
    SignInDialog dialog(env.services());
    dialog.show();
    child<QLineEdit>(&dialog, "username")->setText(QStringLiteral("admin"));
    child<QLineEdit>(&dialog, "password")->setText(QStringLiteral("wrong password"));
    click(&dialog, "signIn");
    QVERIFY(dialog.result() != QDialog::Accepted);
    QCOMPARE(child<QLabel>(&dialog, "message")->text(), T("signIn.wrong"));
    snap(&dialog, "signin");
    child<QLineEdit>(&dialog, "password")->setText(QString::fromLatin1(test::Env::kAdminPassword));
    click(&dialog, "signIn");
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QVERIFY(env.services().accounts.isSignedIn());
}

void TstScreens::resetPassword()
{
    test::Env env;
    env.setUpShop();
    env.services().accounts.signOut();
    ResetPasswordDialog dialog(env.services());
    dialog.show();
    const QString request = child<QLabel>(&dialog, "request")->text().remove(QLatin1Char('-'));
    QCOMPARE(request.size(), licence::kResetRequestLength);
    child<QPlainTextEdit>(&dialog, "code")->setPlainText(licence::issueResetCode(request, test::testSecretKey()));
    child<QLineEdit>(&dialog, "password")->setText(QStringLiteral("new password 1"));
    child<QLineEdit>(&dialog, "again")->setText(QStringLiteral("new password 1"));
    click(&dialog, "savePassword");
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    env.services().accounts.signIn(QStringLiteral("admin"), QStringLiteral("new password 1"));
    // Opening the dialog again shows a new request, as the old one was used up.
    ResetPasswordDialog again(env.services());
    QVERIFY(child<QLabel>(&again, "request")->text().remove(QLatin1Char('-')) != request);
}

void TstScreens::adminMainWindow()
{
    test::Env env;
    env.setUpShop();
    {
        // Long names mustn't widen the pages past the window's first size.
        Supplier s;
        s.name = QStringLiteral("Northern Hardware and Garden Supplies Wholesale Limited");
        s.currency = QStringLiteral("USD");
        const qint64 supplier = env.services().suppliers.save(s);
        Product p;
        p.code = env.services().products.nextCode();
        p.name = QStringLiteral("Heavy duty stainless steel garden hose reel with wall bracket, 30 metres");
        p.unitId = env.services().lists.units().first().id;
        const qint64 product = env.services().products.save(p);
        PurchaseInput in;
        in.supplierId = supplier;
        in.invoiceNumber = QStringLiteral("INV-2026-0001234567-NORTHERN");
        GoodsLineInput l;
        l.productId = product;
        l.packs = 1000;
        l.packPrice = 4500;
        in.lines << l;
        env.services().purchases.post(in);
    }
    MainWindow window(env.services());
    window.show();
    QVERIFY(window.hasPage(MainWindow::Page::Home));
    QVERIFY(window.hasPage(MainWindow::Page::Settings));
    QVERIFY(window.hasPage(MainWindow::Page::Suppliers));
    QVERIFY(window.hasPage(MainWindow::Page::Purchasing));
    QVERIFY(window.hasPage(MainWindow::Page::Consignment));
    QVERIFY(window.hasPage(MainWindow::Page::Eshops));
    QVERIFY(window.hasPage(MainWindow::Page::Reports));
    QCOMPARE(window.currentPage(), MainWindow::Page::Home);
    snap(&window, "home");
    window.showPage(MainWindow::Page::Settings);
    QCOMPARE(window.currentPage(), MainWindow::Page::Settings);
    snap(&window, "settings-general");
    qobject_cast<SettingsPage *>(window.page(MainWindow::Page::Settings))->tabs()->setCurrentIndex(1);
    snap(&window, "settings-users");
    window.showPage(MainWindow::Page::Suppliers);
    QApplication::processEvents();
    // A long name is shortened in the list rather than pushing the other columns out of sight.
    QCOMPARE(child<QTableWidget>(window.page(MainWindow::Page::Suppliers), "suppliers")->horizontalScrollBar()->maximum(),
             0);
    snap(&window, "window-suppliers");
    window.showPage(MainWindow::Page::Purchasing);
    snap(&window, "window-purchasing");
    // A searchable list shows the start of a long name, not the end where the cursor was left.
    int longNames = 0;
    for (QComboBox *combo : window.page(MainWindow::Page::Purchasing)->findChildren<QComboBox *>()) {
        if (combo->lineEdit() && !combo->lineEdit()->hasFocus()
            && combo->currentText().startsWith(QLatin1String("Northern Hardware"))) {
            QCOMPARE(combo->lineEdit()->cursorPosition(), 0);
            ++longNames;
        }
    }
    QVERIFY(longNames > 0);
    // Every page and every tab fits the first window size without scrolling (NFR-7).
    QStringList tooBig;
    for (MainWindow::Page p :
         {MainWindow::Page::Home, MainWindow::Page::Sell, MainWindow::Page::Sales, MainWindow::Page::Customers,
          MainWindow::Page::Products, MainWindow::Page::Suppliers, MainWindow::Page::Purchasing,
          MainWindow::Page::Consignment, MainWindow::Page::Eshops, MainWindow::Page::Money, MainWindow::Page::Reports,
          MainWindow::Page::Settings}) {
        window.showPage(p);
        QApplication::processEvents();
        QWidget *page = window.page(p);
        auto *area = qobject_cast<QScrollArea *>(page->parentWidget()->parentWidget());
        QVERIFY(area);
        const QSize room = area->maximumViewportSize();
        const auto check = [&](const QString &name, const QSize &need) {
            if (need.width() > room.width() || need.height() > room.height() || area->verticalScrollBar()->isVisible()
                || area->horizontalScrollBar()->isVisible())
                tooBig << QStringLiteral("%1 needs %2 x %3 of %4 x %5")
                              .arg(name)
                              .arg(need.width())
                              .arg(need.height())
                              .arg(room.width())
                              .arg(room.height());
        };
        QTabWidget *tabs = nullptr;
        for (QTabWidget *t : page->findChildren<QTabWidget *>())
            if (t->parentWidget() == page)
                tabs = t;
        if (auto *reports = qobject_cast<ReportsPage *>(page)) {
            // The options differ from report to report.
            for (const ReportInfo &info : reportList()) {
                reports->chooseReport(info.id);
                QApplication::processEvents();
                check(page->objectName() + QStringLiteral(" > ") + info.title, page->minimumSizeHint());
            }
            continue;
        }
        if (!tabs) {
            check(page->objectName(), page->minimumSizeHint());
            continue;
        }
        // A page with tabs is as big as its biggest tab, and wrapped text is measured in the tab shown: show
        // each tab in turn and name the ones too big.
        const int shown = tabs->currentIndex();
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            QApplication::processEvents();
            QSize biggest;
            for (int j = 0; j < tabs->count(); ++j)
                biggest = biggest.expandedTo(tabs->widget(j)->minimumSizeHint());
            check(page->objectName() + QStringLiteral(" > ") + tabs->tabText(i),
                  tabs->widget(i)->minimumSizeHint() + page->minimumSizeHint() - biggest);
        }
        tabs->setCurrentIndex(shown);
    }
    QVERIFY2(tooBig.isEmpty(), qPrintable(tooBig.join(QStringLiteral("; "))));
    window.lock();
    snap(&window, "locked");
    child<QLineEdit>(&window, "unlockPassword")->setText(QString::fromLatin1(test::Env::kAdminPassword));
    click(&window, "unlock");
    window.showPageAt(0);
    QCOMPARE(window.currentPage(), MainWindow::Page::Home);
    // Fits the first window size (NFR-7).
    QVERIFY2(window.minimumSizeHint().width() <= 1200, qPrintable(QString::number(window.minimumSizeHint().width())));
    QVERIFY2(window.minimumSizeHint().height() <= 720, qPrintable(QString::number(window.minimumSizeHint().height())));
    closeModalSoon();
    window.showHotkeys();
}

void TstScreens::clerkMainWindow()
{
    test::Env env;
    env.setUpShop();
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    MainWindow window(env.services());
    window.show();
    QVERIFY(window.hasPage(MainWindow::Page::Home));
    QVERIFY(!window.hasPage(MainWindow::Page::Settings));
    QVERIFY(!window.canSee(MainWindow::Page::Reports));
    QVERIFY(!window.canSee(MainWindow::Page::Suppliers));
    QVERIFY(window.canSee(MainWindow::Page::Sell));
    QVERIFY(window.hasPage(MainWindow::Page::Money));
    QVERIFY(!window.findChild<SettingsPage *>());
    QVERIFY(!window.findChild<SuppliersPage *>());
    QVERIFY(!window.findChild<PurchasingPage *>());
    // Consignment and e-shops are an admin's (sections 10.2 and 10.3).
    QVERIFY(!window.findChild<ConsignmentPage *>());
    QVERIFY(!window.findChild<EshopsPage *>());
    QVERIFY(!window.findChild<ReportsPage *>());
}

void TstScreens::lockAndUnlock()
{
    test::Env env;
    env.setUpShop();
    MainWindow window(env.services());
    window.show();
    window.lock();
    QVERIFY(window.isLocked());
    QVERIFY(child<QWidget>(&window, "lockScreen")->isVisible());
    // Pages can't be reached while locked.
    window.showPage(MainWindow::Page::Settings);
    QCOMPARE(window.currentPage(), MainWindow::Page::Home);
    QLineEdit *password = child<QLineEdit>(&window, "unlockPassword");
    password->setText(QStringLiteral("wrong"));
    click(&window, "unlock");
    QVERIFY(window.isLocked());
    password->setText(QString::fromLatin1(test::Env::kAdminPassword));
    click(&window, "unlock");
    QVERIFY(!window.isLocked());
    QVERIFY(!child<QWidget>(&window, "lockScreen")->isVisible());
}

void TstScreens::hotkeysFindButtons()
{
    test::Env env;
    env.setUpShop();
    MainWindow window(env.services());
    window.show();
    window.showPage(MainWindow::Page::Settings);
    auto *settings = qobject_cast<SettingsPage *>(window.page(MainWindow::Page::Settings));
    QVERIFY(settings);
    // On the General tab, Ctrl+S saves.
    QAbstractButton *save = ui::InputHelper::findHotkeyButton(&window, settings->tabs()->currentWidget(), QStringLiteral("save"));
    QVERIFY(save);
    QCOMPARE(save->objectName(), QStringLiteral("save"));
    // On the Users tab, Ctrl+N adds a user.
    settings->tabs()->setCurrentIndex(1);
    QAbstractButton *add = ui::InputHelper::findHotkeyButton(&window, settings->tabs()->currentWidget(), QStringLiteral("new"));
    QVERIFY(add);
    QCOMPARE(add->objectName(), QStringLiteral("newUser"));
    // Hidden buttons are never pressed.
    QVERIFY(!ui::InputHelper::findHotkeyButton(&window, settings->tabs()->currentWidget(), QStringLiteral("save")));
}

void TstScreens::usersTab()
{
    test::Env env;
    env.setUpShop();
    env.addClerk();
    UsersTab tab(env.services());
    tab.show();
    QTableWidget *table = child<QTableWidget>(&tab, "users");
    QCOMPARE(table->rowCount(), 2);
    // Select the clerk and deactivate them (the confirmation is answered yes by the hook).
    int clerkRow = -1;
    for (int r = 0; r < table->rowCount(); ++r) {
        if (table->item(r, 0)->text() == QLatin1String("clerk"))
            clerkRow = r;
    }
    QVERIFY(clerkRow >= 0);
    table->selectRow(clerkRow);
    click(&tab, "deactivateUser");
    bool clerkActive = true;
    for (const User &u : env.services().accounts.users()) {
        if (u.username == QLatin1String("clerk"))
            clerkActive = u.active;
    }
    QVERIFY(!clerkActive);
    QVERIFY(!m_dialogTexts.isEmpty());
    // Making the only admin a clerk is refused, with a message.
    for (int r = 0; r < table->rowCount(); ++r) {
        if (table->item(r, 0)->text() == QLatin1String("admin"))
            table->selectRow(r);
    }
    click(&tab, "changeRole");
    QCOMPARE(child<QLabel>(&tab, "message")->text(), T("users.lastAdmin"));
}

void TstScreens::generalTab()
{
    test::Env env;
    env.setUpShop();
    GeneralTab tab(env.services());
    tab.show();
    QCOMPARE(child<QLineEdit>(&tab, "shopName")->text(), QStringLiteral("Test shop"));
    child<QLineEdit>(&tab, "shopName")->setText(QStringLiteral("Renamed shop"));
    child<QSpinBox>(&tab, "idleLock")->setValue(3);
    click(&tab, "save");
    QCOMPARE(env.services().shop.details().name, QStringLiteral("Renamed shop"));
    QCOMPARE(env.services().settings.idleLockMinutes(), 3);
    child<QLineEdit>(&tab, "shopName")->clear();
    click(&tab, "save");
    QCOMPARE(child<QLabel>(&tab, "message")->text(), T("firstRun.shopNameMissing"));
}

void TstScreens::ownAccount()
{
    test::Env env;
    env.setUpShop();
    OwnAccountDialog dialog(env.services());
    dialog.show();
    child<QLineEdit>(&dialog, "current")->setText(QString::fromLatin1(test::Env::kAdminPassword));
    child<QLineEdit>(&dialog, "password")->setText(QStringLiteral("changed pass 1"));
    child<QLineEdit>(&dialog, "again")->setText(QStringLiteral("changed pass 1"));
    click(&dialog, "savePassword");
    QCOMPARE(child<QLabel>(&dialog, "message")->text(), T("ownAccount.passwordSaved"));
    QVERIFY(env.services().accounts.checkPassword(QStringLiteral("changed pass 1")));
}

void TstScreens::comboBoxesAreSearchable()
{
    QWidget host;
    auto *combo = new QComboBox(&host);
    combo->addItems({QStringLiteral("Apples"), QStringLiteral("Bananas"), QStringLiteral("Cherries")});
    auto *plain = new QComboBox(&host);
    plain->setProperty("plainList", true);
    host.show();
    QVERIFY(combo->isEditable());
    QVERIFY(combo->property("searchable").toBool());
    QCOMPARE(combo->completer()->filterMode(), Qt::MatchContains);
    QVERIFY(!plain->isEditable());
}

void TstScreens::numberEditSteps()
{
    ui::NumberEdit edit(2);
    edit.setValue(150);
    QCOMPARE(edit.text(), QStringLiteral("1.50"));
    edit.step(1);
    qint64 v = 0;
    QVERIFY(edit.value(&v));
    QCOMPARE(v, qint64(250));
    edit.step(-5);
    QVERIFY(edit.value(&v));
    QCOMPARE(v, qint64(0));
    edit.setText(QStringLiteral("abc"));
    QVERIFY(!edit.value(&v));
}

void TstScreens::buttonsGetTheirLook()
{
    QCOMPARE(ui::buttonVariant(QStringLiteral("newUser")), QStringLiteral("primary"));
    QCOMPARE(ui::buttonVariant(QStringLiteral("save")), QStringLiteral("primary"));
    QCOMPARE(ui::buttonVariant(QStringLiteral("savePdf")), QString());
    QCOMPARE(ui::buttonVariant(QStringLiteral("voidSale")), QStringLiteral("danger"));
    QCOMPARE(ui::buttonVariant(QStringLiteral("deactivateUser")), QStringLiteral("danger"));
    QCOMPARE(ui::buttonVariant(QStringLiteral("newsletter")), QString());
    QCOMPARE(ui::buttonVariant(QStringLiteral("print")), QString());
    QVERIFY(ui::themeColor(QStringLiteral("primary")).isValid());
    QVERIFY(!ui::themeIcon(QStringLiteral("home")).isNull());
}

void TstScreens::currencies()
{
    test::Env env;
    env.setUpShop();
    CurrencyDialog add(env.services(), QString());
    add.show();
    QComboBox *common = child<QComboBox>(&add, "common");
    common->setCurrentIndex(common->findData(QStringLiteral("EUR")));
    QCOMPARE(child<QLineEdit>(&add, "code")->text(), QStringLiteral("EUR"));
    child<QCheckBox>(&add, "cash")->setChecked(true);
    click(&add, "saveCurrency");
    QCOMPARE(add.result(), int(QDialog::Accepted));
    QVERIFY(env.services().currencies.takesCash(QStringLiteral("EUR")));

    CurrenciesTab tab(env.services());
    tab.resize(1000, 600);
    tab.show();
    QTableWidget *list = child<QTableWidget>(&tab, "currencies");
    QCOMPARE(list->rowCount(), 2);
    list->selectRow(1);
    child<QLineEdit>(&tab, "rate")->setText(QStringLiteral("1.0875"));
    click(&tab, "saveRate");
    qint64 rate = 0;
    QVERIFY(env.services().currencies.rateOn(QStringLiteral("EUR"), env.clock.today(), &rate));
    QCOMPARE(formatRate(rate), QStringLiteral("1.0875"));
    QCOMPARE(child<QTableWidget>(&tab, "rates")->rowCount(), 1);
    child<QLineEdit>(&tab, "rate")->setText(QStringLiteral("abc"));
    click(&tab, "saveRate");
    QCOMPARE(child<QLabel>(&tab, "message")->text(), T("rates.rateInvalid"));
    snap(&tab, "settings-currencies");
}

void TstScreens::moneyAccountsAndMethods()
{
    test::Env env;
    env.setUpShop();
    MoneyAccountDialog account(env.services(), 0);
    account.show();
    child<QLineEdit>(&account, "name")->setText(QStringLiteral("Savings"));
    child<QLineEdit>(&account, "openingBalance")->setText(QStringLiteral("1,500.25"));
    click(&account, "save");
    QCOMPARE(account.result(), int(QDialog::Accepted));
    qint64 savings = 0;
    for (const MoneyAccount &a : env.services().money.accounts()) {
        if (a.name == QLatin1String("Savings"))
            savings = a.id;
    }
    QVERIFY(savings != 0);
    QCOMPARE(env.services().money.account(savings).balance, qint64(150025));

    PaymentMethodDialog method(env.services(), 0);
    method.show();
    child<QLineEdit>(&method, "name")->setText(QStringLiteral("Cheque"));
    QComboBox *type = child<QComboBox>(&method, "type");
    type->setCurrentIndex(type->findData(int(MethodType::Cheque)));
    QComboBox *into = child<QComboBox>(&method, "account");
    into->setCurrentIndex(into->findData(savings));
    child<QLineEdit>(&method, "fee")->setText(QStringLiteral("1.5%"));
    click(&method, "save");
    QCOMPARE(method.result(), int(QDialog::Accepted));
    QCOMPARE(env.services().money.methods().last().fee, qint64(150));

    MoneyTab tab(env.services());
    tab.resize(1000, 600);
    tab.show();
    QCOMPARE(child<QTableWidget>(&tab, "accounts")->rowCount(), 5);
    QCOMPARE(child<QTableWidget>(&tab, "methods")->rowCount(), 5);
    snap(&tab, "settings-money");
}

void TstScreens::lists()
{
    test::Env env;
    env.setUpShop();
    ListsTab tab(env.services());
    tab.resize(1000, 600);
    tab.show();
    QListWidget *lists = child<QListWidget>(&tab, "lists");
    // Categories: a top-level one, then one inside it.
    lists->setCurrentRow(0);
    child<QLineEdit>(&tab, "name")->setText(QStringLiteral("Tools"));
    click(&tab, "addItem");
    child<QLineEdit>(&tab, "name")->setText(QStringLiteral("Hand tools"));
    QComboBox *parent = child<QComboBox>(&tab, "parent");
    parent->setCurrentIndex(1);
    click(&tab, "addItem");
    QCOMPARE(env.services().lists.categories().size(), 2);
    QCOMPARE(env.services().lists.categories().at(1).path, QStringLiteral("Tools > Hand tools"));
    // Brands
    lists->setCurrentRow(3);
    QVERIFY(!child<QComboBox>(&tab, "parent")->isVisible());
    child<QLineEdit>(&tab, "name")->setText(QStringLiteral("Acme"));
    click(&tab, "addItem");
    QCOMPARE(env.services().lists.items(ListKind::Brand).size(), 1);
    // Units, with their decimals
    lists->setCurrentRow(1);
    QVERIFY(child<QSpinBox>(&tab, "decimals")->isVisible());
    child<QLineEdit>(&tab, "name")->setText(QStringLiteral("Roll"));
    child<QLineEdit>(&tab, "symbol")->setText(QStringLiteral("roll"));
    click(&tab, "addItem");
    QCOMPARE(env.services().lists.units().size(), 8);
    snap(&tab, "settings-lists");
    // Deleting asks first (answered yes here).
    click(&tab, "deleteItem");
    QCOMPARE(env.services().lists.units().size(), 7);
}

void TstScreens::products()
{
    test::Env env;
    env.setUpShop();
    env.services().lists.addCategory(QStringLiteral("Tools"), 0);
    MainWindow window(env.services());
    window.show();
    window.showPage(MainWindow::Page::Products);
    auto *page = qobject_cast<ProductsPage *>(window.page(MainWindow::Page::Products));
    QVERIFY(page);
    ProductsTab *tab = page->productsTab();
    // With no products yet, the form starts a new one.
    QCOMPARE(child<QLineEdit>(tab, "code")->text(), QStringLiteral("1001"));
    child<QLineEdit>(tab, "name")->setText(QStringLiteral("Claw hammer"));
    QComboBox *category = child<QComboBox>(tab, "category");
    category->setCurrentIndex(1);
    child<QLineEdit>(tab, "sellingPrice")->setText(QStringLiteral("12.50"));
    child<QLineEdit>(tab, "costPrice")->setText(QStringLiteral("8"));
    emit child<ui::NumberEdit>(tab, "costPrice")->valueEdited();
    QCOMPARE(child<QLabel>(tab, "margin")->text(), T("products.marginHint").arg(QStringLiteral("36%"),
                                                                                QStringLiteral("56.25%")));
    child<QLineEdit>(tab, "reorderLevel")->setText(QStringLiteral("1.5")); // pieces are whole
    click(tab, "save");
    QCOMPARE(child<QLineEdit>(tab, "reorderLevel")->property("state").toString(), QStringLiteral("error"));
    child<QLineEdit>(tab, "reorderLevel")->setText(QStringLiteral("5"));
    click(tab, "save");
    QCOMPARE(env.services().products.products().size(), 1);
    const Product p = env.services().products.products().first();
    QCOMPARE(p.sellingPrice, qint64(1250));
    QCOMPARE(p.reorderLevel, qint64(5000));
    QCOMPARE(p.barcodes.size(), 1); // an in-store barcode, given at once
    QCOMPARE(child<QTableWidget>(tab, "products")->rowCount(), 1);
    // Barcodes
    child<QLineEdit>(tab, "barcode")->setText(QStringLiteral("4006381333931"));
    click(tab, "addBarcode");
    QCOMPARE(env.services().products.product(p.id).barcodes.size(), 2);
    child<QLineEdit>(tab, "barcode")->setText(QStringLiteral("4006381333932"));
    click(tab, "addBarcode");
    QCOMPARE(child<QLabel>(tab, "message")->text(), T("barcodes.wrongCheckDigit"));
    // Search by barcode
    child<QLineEdit>(tab, "search")->setText(QStringLiteral("400638"));
    QCOMPARE(child<QTableWidget>(tab, "products")->rowCount(), 1);
    child<QLineEdit>(tab, "search")->setText(QStringLiteral("nothing like it"));
    QCOMPARE(child<QTableWidget>(tab, "products")->rowCount(), 0);
    child<QLineEdit>(tab, "search")->clear();
    // Ctrl+N starts a new product.
    QAbstractButton *newButton = ui::InputHelper::findHotkeyButton(&window, tab, QStringLiteral("new"));
    QVERIFY(newButton);
    newButton->click();
    QCOMPARE(child<QLineEdit>(tab, "code")->text(), QStringLiteral("1002"));
    window.showPage(MainWindow::Page::Products);
    tab->showProduct(p.id);
    snap(&window, "products");
}

void TstScreens::productsForClerks()
{
    test::Env env;
    env.setUpShop();
    Product p;
    p.code = QStringLiteral("1001");
    p.name = QStringLiteral("Hammer");
    p.unitId = env.services().lists.units().first().id;
    p.costPrice = 800;
    env.services().products.save(p);
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    ProductsTab tab(env.services());
    tab.show();
    QCOMPARE(child<QTableWidget>(&tab, "products")->rowCount(), 1);
    QVERIFY(!child<QWidget>(&tab, "costPrice")->isVisible());
    QVERIFY(!child<QPushButton>(&tab, "save")->isVisible());
    QVERIFY(child<QLineEdit>(&tab, "name")->isReadOnly());
}

namespace {

qint64 addHammer(test::Env &env, qint64 reorderLevel = -1)
{
    Product p;
    p.code = env.services().products.nextCode();
    p.name = QStringLiteral("Claw hammer");
    p.unitId = env.services().lists.units().first().id; // pieces
    p.sellingPrice = 1250;
    p.costPrice = 800;
    p.reorderLevel = reorderLevel;
    return env.services().products.save(p);
}

void pick(ui::ProductPicker *picker, const QString &typed)
{
    picker->setText(typed);
    QVERIFY(picker->pickTyped());
}

} // namespace

void TstScreens::stockEntries()
{
    test::Env env;
    env.setUpShop();
    const qint64 hammer = addHammer(env);
    StockEntriesTab tab(env.services());
    tab.resize(1000, 600);
    tab.show();
    pick(child<ui::ProductPicker>(&tab, "product"), env.services().products.product(hammer).code);
    QCOMPARE(child<QLineEdit>(&tab, "unitCost")->text(), QStringLiteral("8.00")); // the cost price
    child<QLineEdit>(&tab, "quantity")->setText(QStringLiteral("12"));
    click(&tab, "save");
    QCOMPARE(env.services().stock.onHandForSale(hammer), qint64(12000));
    // A write-off
    QComboBox *kind = child<QComboBox>(&tab, "entryKind");
    kind->setCurrentIndex(1);
    QVERIFY(child<QComboBox>(&tab, "reason")->isVisible());
    child<QLineEdit>(&tab, "quantity")->setText(QStringLiteral("20"));
    click(&tab, "save"); // more than there is
    QCOMPARE(child<QLineEdit>(&tab, "quantity")->property("state").toString(), QStringLiteral("error"));
    child<QLineEdit>(&tab, "quantity")->setText(QStringLiteral("2"));
    click(&tab, "save");
    QCOMPARE(env.services().stock.onHandForSale(hammer), qint64(10000));
    // A move to the Damaged location (its "to" box shows only for moves)
    kind->setCurrentIndex(2);
    QVERIFY(child<QComboBox>(&tab, "toLocation")->isVisible());
    child<QLineEdit>(&tab, "quantity")->setText(QStringLiteral("1"));
    click(&tab, "save");
    QCOMPARE(env.services().stock.onHandForSale(hammer), qint64(9000));
    // Reverse the write-off: choose it in the list, give a reason.
    QTableWidget *recent = child<QTableWidget>(&tab, "recent");
    QCOMPARE(recent->rowCount(), 3);
    recent->selectRow(1);
    click(&tab, "reverseEntry"); // no reason yet
    QCOMPARE(child<QLabel>(&tab, "message")->text(), T("stock.reverseReasonMissing"));
    child<QLineEdit>(&tab, "reverseReason")->setText(QStringLiteral("counted wrong"));
    click(&tab, "reverseEntry");
    QCOMPARE(env.services().stock.onHandForSale(hammer), qint64(11000));
    snap(&tab, "stock-entries");
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::damagedGoods()
{
    test::Env env;
    env.setUpShop();
    const qint64 hammer = addHammer(env);
    env.services().stock.addOpeningStock(hammer, env.services().lists.shopLocation(), 5000, 800, env.clock.today());
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    {
        // A clerk reports; there are no decisions for them.
        DamageTab tab(env.services());
        tab.show();
        QVERIFY(!child<QWidget>(&tab, "putOnSale")->isVisible());
        pick(child<ui::ProductPicker>(&tab, "product"), QStringLiteral("hammer"));
        QCOMPARE(child<QLineEdit>(&tab, "quantity")->text(), QStringLiteral("1"));
        click(&tab, "saveDamage");
        QCOMPARE(child<QTableWidget>(&tab, "reports")->rowCount(), 1);
    }
    env.signInAs(QStringLiteral("admin"), QString::fromLatin1(test::Env::kAdminPassword));
    DamageTab tab(env.services());
    tab.resize(1000, 600);
    tab.show();
    QTableWidget *reports = child<QTableWidget>(&tab, "reports");
    reports->selectRow(0);
    click(&tab, "putOnSale"); // no price yet
    QCOMPARE(child<QLabel>(&tab, "message")->text(), T("damage.salePriceMissing"));
    child<QLineEdit>(&tab, "salePrice")->setText(QStringLiteral("5"));
    click(&tab, "putOnSale");
    QCOMPARE(env.services().damage.onSale(hammer).size(), 1);
    snap(&tab, "damaged-goods");
    reports->selectRow(0);
    click(&tab, "backToShop");
    QCOMPARE(env.services().stock.onHandForSale(hammer), qint64(5000));
    QCOMPARE(reports->rowCount(), 0); // decided ones are hidden by default
}

void TstScreens::stockCounts()
{
    test::Env env;
    env.setUpShop();
    const qint64 hammer = addHammer(env);
    env.services().stock.addOpeningStock(hammer, env.services().lists.shopLocation(), 5000, 800, env.clock.today());
    CountsTab tab(env.services());
    tab.resize(1000, 600);
    tab.show();
    click(&tab, "newCount");
    QVERIFY(tab.currentCountId() != 0);
    QTableWidget *lines = child<QTableWidget>(&tab, "countLines");
    QCOMPARE(lines->rowCount(), 1);
    // Typing in the counted cell
    lines->item(0, 4)->setText(QStringLiteral("3"));
    QCOMPARE(env.services().counts.lines(tab.currentCountId()).first().counted, qint64(3000));
    QCOMPARE(lines->item(0, 5)->text(), QStringLiteral("-2"));
    // Ctrl and + on the cell adds one
    lines->setCurrentCell(0, 4);
    QVERIFY(tab.stepCurrent(1));
    QCOMPARE(env.services().counts.lines(tab.currentCountId()).first().counted, qint64(4000));
    // Scanning adds one more
    child<QLineEdit>(&tab, "scan")->setText(env.services().products.product(hammer).barcodes.first());
    QMetaObject::invokeMethod(child<QLineEdit>(&tab, "scan"), "returnPressed");
    QCOMPARE(env.services().counts.lines(tab.currentCountId()).first().counted, qint64(5000));
    lines->item(0, 4)->setText(QStringLiteral("abc"));
    QVERIFY(child<QLabel>(&tab, "message")->isVisible());
    snap(&tab, "stock-count");
    click(&tab, "postCount"); // confirmed by the hook
    QVERIFY(env.services().counts.count(tab.currentCountId()).posted);
    QVERIFY(!child<QPushButton>(&tab, "postCount")->isEnabled());
    QCOMPARE(env.services().stock.onHandForSale(hammer), qint64(5000));
}

void TstScreens::movementsAndLowStock()
{
    test::Env env;
    env.setUpShop();
    const qint64 hammer = addHammer(env, 10000);
    env.services().stock.addOpeningStock(hammer, env.services().lists.shopLocation(), 4000, 800, env.clock.today());
    MovementsTab movements(env.services());
    movements.resize(1000, 600);
    movements.show();
    QCOMPARE(child<QTableWidget>(&movements, "movements")->rowCount(), 1);
    QComboBox *kind = child<QComboBox>(&movements, "kindFilter");
    kind->setCurrentIndex(kind->findData(int(MovementKind::WriteOff)));
    QCOMPARE(child<QTableWidget>(&movements, "movements")->rowCount(), 0);
    kind->setCurrentIndex(0);
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("movements.csv"));
    setCsvPathForTests(path);
    click(&movements, "saveCsv");
    setCsvPathForTests(QString());
    const QStringList lines = csv::readLines(path);
    QCOMPARE(lines.size(), 2);
    QVERIFY(lines.at(1).contains(QStringLiteral("Claw hammer")));
    snap(&movements, "movements");

    LowStockTab low(env.services());
    low.show();
    QTableWidget *table = child<QTableWidget>(&low, "lowStock");
    QCOMPARE(table->rowCount(), 1);
    QCOMPARE(table->item(0, 4)->text(), QStringLiteral("16")); // twice 10, less 4
}

void TstScreens::importingProducts()
{
    test::Env env;
    env.setUpShop();
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("import.csv"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("name,unit,selling price,cost price,opening quantity\nScrewdriver,pcs,4.50,2,6\nPliers,pcs,7,3,\n");
    file.close();
    ProductsPage page(env.services());
    page.resize(1100, 640);
    page.show();
    m_dialogTexts.clear();
    page.productsTab()->importFrom(path);
    QCOMPARE(m_dialogTexts.size(), 1); // the question before importing
    QCOMPARE(env.services().products.products().size(), 2);
    QTableWidget *table = child<QTableWidget>(page.productsTab(), "products");
    QCOMPARE(table->rowCount(), 2);
    QCOMPARE(table->item(1, 4)->text(), QStringLiteral("6")); // Screwdriver, on hand
    // A file with problems imports nothing and says why.
    QFile bad(dir.filePath(QStringLiteral("bad.csv")));
    QVERIFY(bad.open(QIODevice::WriteOnly));
    bad.write("name,unit\n,pcs\n");
    bad.close();
    m_dialogTexts.clear();
    page.productsTab()->importFrom(bad.fileName());
    QVERIFY(m_dialogTexts.first().startsWith(T("products.importProblems")));
    QCOMPARE(env.services().products.products().size(), 2);
    QCOMPARE(page.tabs()->count(), 7);
}

namespace {

qint64 addAcme(test::Env &env)
{
    Supplier s;
    s.name = QStringLiteral("Acme Tools");
    s.currency = QStringLiteral("USD");
    s.paymentTerms = 30;
    return env.services().suppliers.save(s);
}

qint64 buy(test::Env &env, qint64 supplier, qint64 product, qint64 quantity, qint64 price, int daysAgo = 0)
{
    PurchaseInput in;
    in.supplierId = supplier;
    in.receivedDate = env.clock.today().addDays(-daysAgo);
    in.invoiceDate = in.receivedDate;
    GoodsLineInput l;
    l.productId = product;
    l.packs = quantity;
    l.packPrice = price;
    in.lines << l;
    return env.services().purchases.post(in);
}

} // namespace

void TstScreens::suppliers()
{
    test::Env env;
    env.setUpShop();
    const qint64 hammer = addHammer(env);
    SuppliersPage page(env.services());
    page.resize(1100, 640);
    page.show();
    // A new supplier
    click(&page, "save"); // no name
    QCOMPARE(child<QLineEdit>(&page, "name")->property("state").toString(), QStringLiteral("error"));
    child<QLineEdit>(&page, "name")->setText(QStringLiteral("Acme Tools"));
    child<QLineEdit>(&page, "phone")->setText(QStringLiteral("555 0100"));
    click(&page, "save");
    QCOMPARE(env.services().suppliers.suppliers().size(), 1);
    const qint64 acme = page.currentSupplierId();
    QVERIFY(acme != 0);
    snap(&page, "suppliers");
    // What it sells: a box of 12 at 90.00
    child<QTabWidget>(&page, "supplierTabs")->setCurrentIndex(1);
    pick(child<ui::ProductPicker>(&page, "product"), QStringLiteral("hammer"));
    child<QLineEdit>(&page, "packName")->setText(QStringLiteral("Box of 12"));
    child<QLineEdit>(&page, "packSize")->setText(QStringLiteral("12"));
    child<QLineEdit>(&page, "lastPrice")->setText(QStringLiteral("90"));
    click(&page, "saveItem");
    QCOMPARE(env.services().suppliers.items(acme).size(), 1);
    QCOMPARE(env.services().suppliers.items(acme).first().lastPrice, qint64(9000));
    QCOMPARE(child<QTableWidget>(&page, "comparison")->rowCount(), 1);
    QCOMPARE(child<QTableWidget>(&page, "comparison")->item(0, 3)->text(), QStringLiteral("USD 7.50"));
    snap(&page, "supplier-items");
    // What is owed, and the statement
    buy(env, acme, hammer, 10000, 800, 3);
    page.refresh();
    child<QTabWidget>(&page, "supplierTabs")->setCurrentIndex(2);
    QCOMPARE(child<QTableWidget>(&page, "openPurchases")->rowCount(), 1);
    QCOMPARE(child<QTableWidget>(&page, "suppliers")->item(0, 2)->text(), QStringLiteral("USD 80.00"));
    snap(&page, "supplier-owed");
    child<QTabWidget>(&page, "supplierTabs")->setCurrentIndex(3);
    click(&page, "showStatement");
    QCOMPARE(child<QTableWidget>(&page, "statement")->rowCount(), 1);
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("statement.csv"));
    setCsvPathForTests(path);
    click(&page, "saveCsv");
    setCsvPathForTests(QString());
    QCOMPARE(csv::readLines(path).size(), 4); // header, opening, the purchase, closing
    snap(&page, "supplier-statement");
}

void TstScreens::ordersAndReceiving()
{
    test::Env env;
    env.setUpShop();
    const qint64 hammer = addHammer(env);
    addAcme(env);
    PurchasingPage page(env.services());
    page.resize(1100, 640);
    page.show();
    auto *orders = page.findChild<OrdersTab *>();
    QVERIFY(orders);
    // An order of 10 hammers at the cost price, sent
    pick(child<ui::ProductPicker>(orders, "lineProduct"), QStringLiteral("hammer"));
    QCOMPARE(child<QLineEdit>(orders, "linePrice")->text(), QStringLiteral("8.00"));
    child<QLineEdit>(orders, "linePacks")->setText(QStringLiteral("10"));
    click(orders, "addLine");
    QTableWidget *orderLines = child<QTableWidget>(orders, "lines");
    QCOMPARE(orderLines->rowCount(), 1);
    QCOMPARE(orderLines->item(0, 5)->text(), QStringLiteral("80.00"));
    // Ctrl and + on the chosen line adds a pack.
    orderLines->setCurrentCell(0, 2);
    QVERIFY(orders->findChild<GoodsLinesEditor *>()->stepCurrent(1));
    QCOMPARE(orderLines->item(0, 2)->text(), QStringLiteral("11"));
    click(orders, "sendOrder");
    const QList<PurchaseOrder> list = env.services().purchases.orders();
    QCOMPARE(list.size(), 1);
    QCOMPARE(list.first().status, OrderStatus::Sent);
    QVERIFY(!child<QPushButton>(orders, "saveOrder")->isEnabled());
    snap(&page, "orders");
    // Receiving 6 of them, with 20.00 paid now
    click(orders, "receiveOrder");
    auto *receive = page.findChild<ReceiveTab *>();
    QCOMPARE(page.findChild<QTabWidget *>(QStringLiteral("purchasingTabs"))->currentWidget(), receive);
    QTableWidget *lines = child<QTableWidget>(receive, "lines");
    QCOMPARE(lines->rowCount(), 1);
    QCOMPARE(lines->item(0, 2)->text(), QStringLiteral("11"));
    lines->item(0, 2)->setText(QStringLiteral("6"));
    QCOMPARE(lines->item(0, 5)->text(), QStringLiteral("48.00"));
    child<QLineEdit>(receive, "invoiceNumber")->setText(QStringLiteral("INV-100"));
    child<QLineEdit>(receive, "payAmount")->setText(QStringLiteral("20"));
    click(receive, "addPayment");
    QCOMPARE(child<QTableWidget>(receive, "payments")->rowCount(), 1);
    QVERIFY(child<QLabel>(receive, "totals")->text().contains(QStringLiteral("USD 48.00")));
    snap(&page, "receive-goods");
    click(receive, "postPurchase");
    const QList<Purchase> purchases = env.services().purchases.purchases();
    QCOMPARE(purchases.size(), 1);
    QCOMPARE(purchases.first().invoiceNumber, QStringLiteral("INV-100"));
    QCOMPARE(purchases.first().outstanding, qint64(2800));
    QCOMPARE(env.services().stock.onHandForSale(hammer), qint64(6000));
    QCOMPARE(env.services().purchases.order(list.first().id).status, OrderStatus::Partial);
    QCOMPARE(lines->rowCount(), 0); // ready for the next one
    // A new product made from the purchase form
    closeModalSoon();
    click(receive, "newProduct");
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::purchasesAndReturns()
{
    test::Env env;
    env.setUpShop();
    const qint64 hammer = addHammer(env);
    const qint64 acme = addAcme(env);
    buy(env, acme, hammer, 10000, 800);
    PurchasingPage page(env.services());
    page.resize(1100, 640);
    page.show();
    auto *tabs = page.findChild<QTabWidget *>(QStringLiteral("purchasingTabs"));
    auto *purchases = page.findChild<PurchasesTab *>();
    tabs->setCurrentWidget(purchases);
    QTableWidget *table = child<QTableWidget>(purchases, "purchases");
    QCOMPARE(table->rowCount(), 1);
    table->selectRow(0);
    QCOMPARE(child<QTableWidget>(purchases, "purchaseLines")->rowCount(), 1);
    snap(&page, "purchases");
    // Two go back on a credit note.
    click(purchases, "returnGoods");
    auto *returns = page.findChild<SupplierReturnsTab *>();
    QCOMPARE(tabs->currentWidget(), returns);
    QTableWidget *lines = child<QTableWidget>(returns, "lines");
    QCOMPARE(lines->rowCount(), 1);
    lines->item(0, 3)->setText(QStringLiteral("20")); // more than was bought
    QVERIFY(child<QLabel>(returns, "message")->isVisible());
    lines->item(0, 3)->setText(QStringLiteral("2"));
    QCOMPARE(lines->item(0, 4)->text(), QStringLiteral("16.00"));
    snap(&page, "supplier-return");
    click(returns, "postReturn");
    QCOMPARE(env.services().supplierReturns.returns().size(), 1);
    QCOMPARE(env.services().stock.onHandForSale(hammer), qint64(8000));
    QCOMPARE(env.services().payables.openPurchases().first().outstanding, qint64(6400));
    // The purchase can't be reversed while the return stands; the return can.
    tabs->setCurrentWidget(purchases);
    table->selectRow(0);
    child<QLineEdit>(purchases, "reason")->setText(QStringLiteral("wrong supplier"));
    click(purchases, "reversePurchase");
    QCOMPARE(child<QLabel>(purchases, "message")->property("state").toString(), QStringLiteral("error"));
    tabs->setCurrentWidget(returns);
    child<QTableWidget>(returns, "returns")->selectRow(0);
    child<QLineEdit>(returns, "reason")->setText(QStringLiteral("typed wrong"));
    click(returns, "reverseReturn");
    QVERIFY(env.services().supplierReturns.returns().first().reversed);
    tabs->setCurrentWidget(purchases);
    table->selectRow(0);
    child<QLineEdit>(purchases, "reason")->setText(QStringLiteral("wrong supplier"));
    click(purchases, "reversePurchase");
    QVERIFY(env.services().purchases.purchases().first().reversed);
    QCOMPARE(env.services().stock.onHandForSale(hammer), qint64(0));
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::paymentsAndDue()
{
    test::Env env;
    env.setUpShop();
    const qint64 hammer = addHammer(env);
    const qint64 acme = addAcme(env);
    buy(env, acme, hammer, 10000, 800, 40); // overdue
    buy(env, acme, hammer, 5000, 800);
    PurchasingPage page(env.services());
    page.resize(1100, 640);
    page.show();
    auto *tabs = page.findChild<QTabWidget *>(QStringLiteral("purchasingTabs"));
    auto *due = page.findChild<DueTab *>();
    tabs->setCurrentWidget(due);
    QTableWidget *table = child<QTableWidget>(due, "due");
    QCOMPARE(table->rowCount(), 2);
    QCOMPARE(table->item(0, 1)->text(), T("due.overdueDays", 10));
    QVERIFY(child<QLabel>(due, "dueSummary")->text().contains(QStringLiteral("USD 120.00")));
    snap(&page, "due");
    // Paying the newer one from the due list: its amount is filled in.
    table->selectRow(1);
    click(due, "payPurchase");
    auto *payments = page.findChild<SupplierPaymentsTab *>();
    QCOMPARE(tabs->currentWidget(), payments);
    QCOMPARE(child<QLineEdit>(payments, "accountAmount")->text(), QStringLiteral("40.00"));
    QVERIFY(child<QLabel>(payments, "paymentPreview")->text().contains(QStringLiteral("USD 40.00")));
    snap(&page, "supplier-payment");
    click(payments, "payNow");
    const QList<OpenPurchase> open = env.services().payables.openPurchases();
    QCOMPARE(open.size(), 1);
    QCOMPARE(open.first().outstanding, qint64(8000)); // the older one, untouched
    // Voiding it makes the newer one owed again.
    child<QTableWidget>(payments, "payments")->selectRow(0);
    click(payments, "voidPayment"); // no reason
    QCOMPARE(child<QLabel>(payments, "message")->text(), T("payables.voidReasonMissing"));
    child<QLineEdit>(payments, "reason")->setText(QStringLiteral("paid twice"));
    click(payments, "voidPayment");
    QCOMPARE(env.services().payables.openPurchases().size(), 2);
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

namespace {

// A product on the shop floor, priced to sell.
qint64 addSellable(test::Env &env, const QString &name, qint64 price, qint64 units)
{
    Services &s = env.services();
    Product p;
    p.code = s.products.nextCode();
    p.name = name;
    p.unitId = s.lists.units().first().id;
    p.sellingPrice = price;
    p.costPrice = price / 2;
    const qint64 id = s.products.save(p);
    if (units > 0)
        s.stock.addOpeningStock(id, s.lists.shopLocation(), units * kQuantityOne, price / 2, env.clock.today());
    return id;
}

qint64 shopUnits(test::Env &env, qint64 product)
{
    return env.services().stock.onHand(product, env.services().lists.shopLocation()) / kQuantityOne;
}

qint64 adminIdOf(test::Env &env)
{
    for (const ApprovalService::Approver &a : env.services().approvals.approvers())
        return a.id;
    return 0;
}

} // namespace

void TstScreens::sellAtTheCounter()
{
    test::Env env;
    env.setUpShop();
    const qint64 hammer = addSellable(env, QStringLiteral("Claw hammer"), 1250, 5);
    const qint64 nails = addSellable(env, QStringLiteral("Nails, box of 100"), 300, 20);
    SellPage page(env.services());
    page.resize(1100, 640);
    page.show();
    // Scanning a product again adds one to its line.
    page.addProduct(hammer);
    page.addProduct(hammer);
    page.addProduct(nails);
    QCOMPARE(page.lineCount(), 2);
    QCOMPARE(page.preview().total, qint64(2800));
    // A discount of 10% on the nails.
    QTableWidget *lines = child<QTableWidget>(&page, "lines");
    lines->item(1, 3)->setText(QStringLiteral("10%"));
    QCOMPARE(page.preview().total, qint64(2770));
    // Ctrl and + adds one to the chosen line.
    lines->setCurrentCell(1, 1);
    QVERIFY(page.stepCurrent(1));
    QCOMPARE(page.preview().total, qint64(3040));
    // Cash of 50.00 for 30.40: 19.60 change.
    child<QLineEdit>(&page, "payAmount")->setText(QStringLiteral("50"));
    click(&page, "addPayment");
    QCOMPARE(page.preview().remaining, qint64(0));
    QCOMPARE(page.preview().change, qint64(1960));
    snap(&page, "sell");
    click(&page, "saveSale");
    QVERIFY(page.lastSaleId() != 0);
    const Sale sale = env.services().sales.sale(page.lastSaleId());
    QCOMPARE(sale.total, qint64(3040));
    QCOMPARE(sale.change, qint64(1960));
    QVERIFY(child<QLabel>(&page, "message")->text().contains(T("sell.giveChange").arg(formatMoney(1960, env.services().currencies.home()))));
    QCOMPARE(page.lineCount(), 0);
    QCOMPARE(shopUnits(env, hammer), qint64(3));
    QCOMPARE(shopUnits(env, nails), qint64(18));

    // With nothing paid, a walk-in pays it all; the receipt is saved as a PDF.
    page.addProduct(nails);
    click(&page, "saveSale");
    QCOMPARE(env.services().sales.sale(page.lastSaleId()).paid, qint64(300));
    QTemporaryDir dir;
    const QString pdf = dir.filePath(QStringLiteral("receipt.pdf"));
    ui::setPdfPathForTests(pdf);
    page.saveLastPdf();
    ui::setPdfPathForTests(QString());
    QVERIFY(QFileInfo(pdf).size() > 1000);
    const QImage receipt = ui::receiptImage(env.services(), page.lastSaleId(), 150);
    QVERIFY(!receipt.isNull());
    const QString shots = QString::fromLocal8Bit(qgetenv("SM_SCREENSHOT_DIR"));
    if (!shots.isEmpty())
        receipt.save(QDir(shots).filePath(QStringLiteral("receipt.png")));

    // A customer's sale goes on their account once the clerk says so.
    Customer c;
    c.name = QStringLiteral("Dana Builders");
    c.phone = QStringLiteral("0711 222 333");
    const qint64 dana = env.services().customers.save(c);
    page.refresh();
    page.addProduct(hammer);
    page.setCustomer(dana);
    QVERIFY(child<QLabel>(&page, "customerInfo")->text().contains(T("sell.nothingOwed")));
    m_dialogTexts.clear();
    click(&page, "saveSale");
    QCOMPARE(m_dialogTexts.size(), 1);
    QVERIFY(m_dialogTexts.first().contains(QStringLiteral("Dana Builders")));
    const Sale owed = env.services().sales.sale(page.lastSaleId());
    QCOMPARE(owed.outstanding, qint64(1250));
    QCOMPARE(env.services().receivables.balance(dana).owed, qint64(1250));
    if (!shots.isEmpty()) {
        ReceiptSettings settings = env.services().printSettings.receipt();
        settings.header = QStringLiteral("Open every day 8 to 6");
        settings.footer = QStringLiteral("Thank you!");
        settings.returnPolicy = QStringLiteral("Goods can be returned within 14 days with this receipt.");
        env.services().printSettings.saveReceipt(settings);
        ui::receiptImage(env.services(), sale.id, 150).save(QDir(shots).filePath(QStringLiteral("receipt-change.png")));
        ui::receiptImage(env.services(), owed.id, 150).save(QDir(shots).filePath(QStringLiteral("receipt-owed.png")));
    }
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::clerkAsksForApproval()
{
    test::Env env;
    env.setUpShop();
    const qint64 hammer = addSellable(env, QStringLiteral("Claw hammer"), 1000, 5);
    const qint64 admin = adminIdOf(env);
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    SellPage page(env.services());
    page.show();
    page.addProduct(hammer);
    // 25% is over the clerk's limit of 10%.
    child<QLineEdit>(&page, "saleDiscount")->setText(QStringLiteral("25%"));
    QVERIFY(!page.preview().needs.isEmpty());
    // Cancelled: nothing is saved.
    int asked = 0;
    setApprovalHookForTests([&](const ApprovalNeeded &) {
        ++asked;
        return qint64(0);
    });
    click(&page, "saveSale");
    QCOMPARE(asked, 1);
    QCOMPARE(page.lastSaleId(), qint64(0));
    QCOMPARE(child<QLabel>(&page, "message")->text(), T("sell.notApproved"));
    // Approved by the admin's password: the sale is saved with the approval.
    setApprovalHookForTests([&](const ApprovalNeeded &request) {
        ++asked;
        return env.services().approvals.approve(request, admin, QString::fromLatin1(test::Env::kAdminPassword),
                                                QStringLiteral("regular customer"));
    });
    click(&page, "saveSale");
    setApprovalHookForTests(nullptr);
    QCOMPARE(asked, 2);
    QVERIFY(page.lastSaleId() != 0);
    QCOMPARE(env.services().sales.sale(page.lastSaleId()).total, qint64(750));
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::approvalDialog()
{
    test::Env env;
    env.setUpShop();
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    ApprovalNeed need;
    need.key = QStringLiteral("discount");
    need.text = QStringLiteral("A discount of 25%, over the limit of 10%");
    const ApprovalNeeded request(QStringLiteral("sale"), {need});
    ApprovalDialog dialog(env.services(), request);
    dialog.show();
    QCOMPARE(child<QComboBox>(&dialog, "approver")->count(), 1);
    child<QLineEdit>(&dialog, "secret")->setText(QStringLiteral("wrong"));
    click(&dialog, "confirmApproval");
    QCOMPARE(dialog.approvalId(), qint64(0));
    QVERIFY(!child<QLabel>(&dialog, "message")->text().isEmpty());
    snap(&dialog, "approval");
    child<QLineEdit>(&dialog, "secret")->setText(QString::fromLatin1(test::Env::kAdminPassword));
    click(&dialog, "confirmApproval");
    QVERIFY(dialog.approvalId() != 0);
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
}

void TstScreens::returnsAndExchanges()
{
    test::Env env;
    env.setUpShop();
    const qint64 hammer = addSellable(env, QStringLiteral("Claw hammer"), 1000, 5);
    const qint64 saw = addSellable(env, QStringLiteral("Hand saw"), 1500, 5);
    SaleInput in;
    SaleLineInput l;
    l.productId = hammer;
    l.quantity = 2 * kQuantityOne;
    in.lines << l;
    SalePaymentInput cash;
    for (const PaymentMethod &m : env.services().money.methods(true)) {
        if (m.type == MethodType::Cash)
            cash.methodId = m.id;
    }
    cash.amount = 2000;
    in.payments << cash;
    const qint64 saleId = env.services().sales.post(in);
    const QString number = env.services().sales.sale(saleId).number;

    MainWindow window(env.services());
    window.show();
    window.showPage(MainWindow::Page::Sales);
    auto *sales = qobject_cast<SalesPage *>(window.page(MainWindow::Page::Sales));
    QVERIFY(sales);
    QTableWidget *list = child<QTableWidget>(sales->salesTab(), "sales");
    QCOMPARE(list->rowCount(), 1);
    list->selectRow(0);
    snap(&window, "sales-list");
    // Return goods: the return tab opens on the sale.
    click(sales->salesTab(), "returnGoods");
    CustomerReturnTab *returns = sales->returnTab();
    QCOMPARE(sales->tabs()->currentWidget(), returns);
    QCOMPARE(returns->saleId(), saleId);
    QTableWidget *lines = child<QTableWidget>(returns, "returnLines");
    QCOMPARE(lines->rowCount(), 1);
    lines->item(0, 4)->setText(QStringLiteral("1"));
    QVERIFY(child<QLabel>(returns, "returnSummary")->text().contains(T("returnTab.refunded").arg(formatMoney(1000, env.services().currencies.home()))));
    snap(&window, "return");
    click(returns, "postReturn");
    QCOMPARE(env.services().sales.sale(saleId).returnNumbers.size(), 1);
    QCOMPARE(shopUnits(env, hammer), qint64(4));

    // Finding the sale by its number; the other hammer comes back in exchange for a saw.
    window.showPage(MainWindow::Page::Sales);
    sales->showReturns();
    child<QLineEdit>(returns, "findSale")->setText(number);
    click(returns, "findSales");
    QCOMPARE(returns->saleId(), saleId);
    lines->item(0, 4)->setText(QStringLiteral("1"));
    click(returns, "exchange");
    QCOMPARE(window.currentPage(), MainWindow::Page::Sell);
    auto *sell = qobject_cast<SellPage *>(window.page(MainWindow::Page::Sell));
    QVERIFY(sell->inExchange());
    sell->addProduct(saw);
    // The hammer pays 10.00 of the saw's 15.00.
    QCOMPARE(sell->preview().remaining, qint64(500));
    snap(&window, "exchange");
    click(sell, "saveSale");
    QVERIFY(sell->lastSaleId() != 0);
    QVERIFY(!sell->inExchange());
    const Sale exchange = env.services().sales.sale(sell->lastSaleId());
    QCOMPARE(exchange.exchangeCredit, qint64(1000));
    QCOMPARE(exchange.paid, qint64(500));
    QCOMPARE(shopUnits(env, hammer), qint64(5));
    QCOMPARE(shopUnits(env, saw), qint64(4));
    // The returns list shows both.
    window.showPage(MainWindow::Page::Sales);
    sales->tabs()->setCurrentWidget(sales->returnsTab());
    QCOMPARE(child<QTableWidget>(sales->returnsTab(), "returns")->rowCount(), 2);
    snap(&window, "returns-list");
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::voidingFromTheList()
{
    test::Env env;
    env.setUpShop();
    const qint64 hammer = addSellable(env, QStringLiteral("Claw hammer"), 1000, 5);
    SellPage sell(env.services());
    sell.addProduct(hammer);
    sell.complete();
    QVERIFY(sell.lastSaleId() != 0);
    SalesPage page(env.services());
    page.resize(1100, 640);
    page.show();
    page.refresh();
    QTableWidget *list = child<QTableWidget>(page.salesTab(), "sales");
    list->selectRow(0);
    click(page.salesTab(), "voidSale"); // no reason
    QVERIFY(!env.services().sales.sale(sell.lastSaleId()).voided);
    child<QLineEdit>(page.salesTab(), "reason")->setText(QStringLiteral("rang up twice"));
    m_dialogTexts.clear();
    click(page.salesTab(), "voidSale");
    QCOMPARE(m_dialogTexts.size(), 1);
    QVERIFY(env.services().sales.sale(sell.lastSaleId()).voided);
    QCOMPARE(shopUnits(env, hammer), qint64(5));
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::customersPage()
{
    test::Env env;
    env.setUpShop();
    CustomersPage page(env.services());
    page.resize(1100, 640);
    page.show();
    click(&page, "newCustomer");
    child<QLineEdit>(&page, "name")->setText(QStringLiteral("Dana Builders"));
    child<QLineEdit>(&page, "phone")->setText(QStringLiteral("0711 222 333"));
    child<QLineEdit>(&page, "creditLimit")->setText(QStringLiteral("abc"));
    click(&page, "save");
    QCOMPARE(env.services().customers.customers().size(), 0);
    QCOMPARE(child<QLineEdit>(&page, "creditLimit")->property("state").toString(), QStringLiteral("error"));
    child<QLineEdit>(&page, "creditLimit")->setText(QStringLiteral("500"));
    click(&page, "save");
    QCOMPARE(env.services().customers.customers().size(), 1);
    const Customer c = env.services().customers.customers().first().customer;
    QCOMPARE(c.creditLimit, qint64(50000));
    QCOMPARE(child<QTableWidget>(&page, "customers")->rowCount(), 1);
    // A sale on account shows in the list and the history.
    const qint64 hammer = addSellable(env, QStringLiteral("Claw hammer"), 1000, 5);
    SaleInput in;
    in.customerId = c.id;
    SaleLineInput l;
    l.productId = hammer;
    l.quantity = kQuantityOne;
    in.lines << l;
    env.services().sales.post(in);
    page.refresh();
    page.showCustomer(c.id);
    QCOMPARE(child<QTableWidget>(&page, "customers")->item(0, 2)->text(), T("customerPage.owes").arg(QStringLiteral("10.00")));
    page.tabs()->setCurrentIndex(1);
    QCOMPARE(child<QTableWidget>(&page, "history")->rowCount(), 1);
    // FR-K8: since when they owe, none of it late yet, and the terms.
    const QString account = child<QLabel>(&page, "account")->text();
    QVERIFY(account.contains(T("customerPage.accountOwes")
                                 .arg(formatMoney(1000, env.services().currencies.home()), toStoredDate(env.clock.today()))));
    QVERIFY(account.contains(T("customerPage.accountNotOverdue")));
    QVERIFY(account.contains(T("customerPage.accountTerms", 30)));
    snap(&page, "customers");
    // The search finds by phone.
    child<QLineEdit>(&page, "customerFilter")->setText(QStringLiteral("222"));
    QCOMPARE(child<QTableWidget>(&page, "customers")->rowCount(), 1);
    child<QLineEdit>(&page, "customerFilter")->setText(QStringLiteral("nobody"));
    QCOMPARE(child<QTableWidget>(&page, "customers")->rowCount(), 0);

    // Adding a customer from the sale screen: digits start the phone number.
    CustomerDialog dialog(env.services(), QStringLiteral("0722 999"));
    dialog.show();
    QCOMPARE(child<QLineEdit>(&dialog, "phone")->text(), QStringLiteral("0722 999"));
    child<QLineEdit>(&dialog, "name")->setText(QStringLiteral("Sam"));
    click(&dialog, "saveCustomer");
    QVERIFY(dialog.customerId() != 0);
}

void TstScreens::labels()
{
    test::Env env;
    env.setUpShop();
    const qint64 hammer = addSellable(env, QStringLiteral("Claw hammer"), 1250, 0);
    LabelsTab tab(env.services());
    tab.resize(1000, 600);
    tab.show();
    click(&tab, "print"); // nothing yet
    QCOMPARE(child<QLabel>(&tab, "message")->text(), T("labels.nothingToPrint"));
    // A product with no barcode gets its code printed as Code 128.
    child<ui::ProductPicker>(&tab, "labelProduct")->setProductId(hammer);
    child<QSpinBox>(&tab, "copies")->setValue(4);
    click(&tab, "addLabels");
    QCOMPARE(tab.labelCount(), 4);
    QTableWidget *table = child<QTableWidget>(&tab, "labelList");
    table->setCurrentCell(0, 3);
    QVERIFY(tab.stepCurrent(2));
    QCOMPARE(tab.labelCount(), 6);
    QCOMPARE(tab.labels().first().price, formatMoney(1250, env.services().currencies.home()));
    snap(&tab, "labels");
    QTemporaryDir dir;
    const QString pdf = dir.filePath(QStringLiteral("labels.pdf"));
    ui::setPdfPathForTests(pdf);
    click(&tab, "labelsPdf");
    ui::setPdfPathForTests(QString());
    QVERIFY(QFileInfo(pdf).size() > 1000);
    // Bars are drawn for any code.
    QImage image(400, 200, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    QVERIFY(ui::drawBarcode(painter, QRectF(10, 10, 380, 180), QStringLiteral("4006381333931"), true));
    QVERIFY(!ui::drawBarcode(painter, QRectF(10, 10, 380, 180), QString(), true));
}

void TstScreens::sellingSettings()
{
    test::Env env;
    env.setUpShop();
    SettingsPage page(env.services());
    page.resize(1100, 640);
    page.show();
    auto *tab = page.findChild<SellingTab *>();
    QVERIFY(tab);
    page.tabs()->setCurrentWidget(tab);
    child<QPlainTextEdit>(tab, "receiptFooter")->setPlainText(QStringLiteral("Thank you!"));
    child<QLineEdit>(tab, "discountLimit")->setText(QStringLiteral("15"));
    child<QSpinBox>(tab, "returnDays")->setValue(30);
    QImage logo(800, 200, QImage::Format_RGB32);
    logo.fill(Qt::black);
    tab->setLogo(logo);
    // Labels from a label printer.
    QComboBox *kind = child<QComboBox>(tab, "labelKind");
    kind->setCurrentIndex(1);
    QVERIFY(!child<QSpinBox>(tab, "labelColumns")->isVisible());
    QVERIFY(child<QLineEdit>(tab, "labelWidth")->isVisible());
    child<QLineEdit>(tab, "labelWidth")->setText(QStringLiteral("1")); // 1 mm
    click(tab, "save");
    QCOMPARE(child<QLineEdit>(tab, "labelWidth")->property("state").toString(), QStringLiteral("error"));
    child<QLineEdit>(tab, "labelWidth")->setText(QStringLiteral("40"));
    child<QLineEdit>(tab, "labelHeight")->setText(QStringLiteral("25"));
    click(tab, "save");
    QCOMPARE(child<QLabel>(tab, "message")->text(), T("common.saved"));
    const ReceiptSettings r = env.services().printSettings.receipt();
    QCOMPARE(r.footer, QStringLiteral("Thank you!"));
    QImage stored;
    QVERIFY(stored.loadFromData(r.logo));
    QCOMPARE(stored.width(), 384);
    QCOMPARE(env.services().sales.clerkDiscountLimit(), qint64(1500));
    QCOMPARE(env.services().returns.returnDays(), 30);
    const LabelLayout layout = env.services().printSettings.labels();
    QVERIFY(!layout.sheet);
    QCOMPARE(layout.labelWidth, 400);
    QCOMPARE(layout.labelHeight, 250);
    kind->setCurrentIndex(0);
    snap(&page, "settings-selling");
}

void TstScreens::approvalPin()
{
    test::Env env;
    env.setUpShop();
    OwnAccountDialog dialog(env.services());
    dialog.show();
    child<QLineEdit>(&dialog, "pin")->setText(QStringLiteral("1234"));
    child<QLineEdit>(&dialog, "pinAgain")->setText(QStringLiteral("1234"));
    child<QLineEdit>(&dialog, "pinPassword")->setText(QStringLiteral("wrong"));
    click(&dialog, "savePin");
    QCOMPARE(child<QLineEdit>(&dialog, "pinPassword")->property("state").toString(), QStringLiteral("error"));
    QVERIFY(!env.services().accounts.currentUser().hasPin);
    child<QLineEdit>(&dialog, "pinPassword")->setText(QString::fromLatin1(test::Env::kAdminPassword));
    click(&dialog, "savePin");
    QCOMPARE(child<QLabel>(&dialog, "message")->text(), T("ownAccount.pinSaved"));
    QVERIFY(env.services().accounts.currentUser().hasPin);
    // A clerk has no PIN tab.
    env.addClerk();
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    OwnAccountDialog clerk(env.services());
    QVERIFY(!clerk.findChild<QLineEdit *>(QStringLiteral("pin")));
}

void TstScreens::customerPaymentsAndStatement()
{
    test::Env env;
    env.setUpShop();
    env.addClerk();
    Services &s = env.services();
    const qint64 hammer = addSellable(env, QStringLiteral("Claw hammer"), 1000, 10);
    Customer c;
    c.name = QStringLiteral("Dana Builders");
    const qint64 dana = s.customers.save(c);
    SaleInput in;
    in.customerId = dana;
    SaleLineInput l;
    l.productId = hammer;
    l.quantity = 3 * kQuantityOne;
    in.lines << l;
    s.sales.post(in); // 30.00 on account

    CustomersPage page(s);
    page.resize(1100, 640);
    page.show();
    page.showCustomer(dana);
    QCOMPARE(page.tabs()->count(), 5);
    page.tabs()->setCurrentIndex(2);
    QWidget *payments = page.tabs()->currentWidget();
    QCOMPARE(child<QTableWidget>(payments, "openSales")->rowCount(), 1);
    QTest::keyClicks(child<QLineEdit>(payments, "amount"), QStringLiteral("40"));
    QVERIFY(child<QLabel>(payments, "paymentPreview")->text().contains(QStringLiteral("10.00")));
    click(payments, "takePayment");
    QCOMPARE(s.customerPayments.payments(dana).size(), 1);
    QCOMPARE(s.receivables.balance(dana).credit, qint64(1000));
    QCOMPARE(child<QTableWidget>(payments, "payments")->rowCount(), 1);
    QCOMPARE(child<QTableWidget>(payments, "openSales")->rowCount(), 0);
    QCOMPARE(child<QTableWidget>(&page, "customers")->item(0, 2)->text(), T("customerPage.inCredit").arg(QStringLiteral("10.00")));
    // FR-K8: the balance filter, and the account line on the History tab.
    auto *balanceFilter = child<QComboBox>(&page, "balanceFilter");
    balanceFilter->setCurrentIndex(balanceFilter->findData(int(BalanceFilter::Owes)));
    QCOMPARE(child<QTableWidget>(&page, "customers")->rowCount(), 0);
    balanceFilter->setCurrentIndex(balanceFilter->findData(int(BalanceFilter::HasCredit)));
    QCOMPARE(child<QTableWidget>(&page, "customers")->rowCount(), 1);
    balanceFilter->setCurrentIndex(0);
    QVERIFY(child<QLabel>(&page, "account")->text().startsWith(T("customerPage.accountCredit").arg(formatMoney(1000, s.currencies.home()))));
    snap(&page, "customer-payments");

    // The receipt, as a PDF and as a picture.
    child<QTableWidget>(payments, "payments")->selectRow(0);
    const QString pdf = QDir(QDir::tempPath()).filePath(QStringLiteral("sm-payment-test.pdf"));
    QFile::remove(pdf);
    ui::setPdfPathForTests(pdf);
    click(payments, "paymentPdf");
    ui::setPdfPathForTests(QString());
    QVERIFY(QFileInfo(pdf).size() > 1000);
    const qint64 paymentId = s.customerPayments.payments(dana).first().id;
    const QImage receipt = ui::slipImage(s, ui::Slip{ui::SlipKind::CustomerPayment, paymentId}, 150);
    QVERIFY(!receipt.isNull());
    const QString shots = QString::fromLocal8Bit(qgetenv("SM_SCREENSHOT_DIR"));
    if (!shots.isEmpty())
        receipt.save(QDir(shots).filePath(QStringLiteral("payment-receipt.png")));

    // Voided by an admin, with a reason: what it paid is owed again.
    child<QLineEdit>(payments, "reason")->setText(QStringLiteral("Cheque bounced"));
    click(payments, "voidPayment");
    QVERIFY(s.customerPayments.payment(paymentId).voided);
    QCOMPARE(s.receivables.balance(dana).owed, qint64(3000));

    // The statement: the sale, the payment and its void.
    page.tabs()->setCurrentIndex(4);
    QWidget *statement = page.tabs()->currentWidget();
    click(statement, "showStatement");
    QCOMPARE(child<QTableWidget>(statement, "statement")->rowCount(), 3);
    snap(&page, "customer-statement");
    // It prints or saves as a PDF, laid out as a report.
    const QString statementPdf = QDir(QDir::tempPath()).filePath(QStringLiteral("sm-statement-test.pdf"));
    QFile::remove(statementPdf);
    ui::setPdfPathForTests(statementPdf);
    click(statement, "savePdf");
    ui::setPdfPathForTests(QString());
    QVERIFY(QFileInfo(statementPdf).size() > 1000);
    QFile::remove(statementPdf);

    // A clerk takes payments but has no statements and doesn't void.
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    CustomersPage clerkPage(s);
    clerkPage.show();
    QCOMPARE(clerkPage.tabs()->count(), 4);
    QVERIFY(!child<QPushButton>(&clerkPage, "voidPayment")->isVisibleTo(&clerkPage));
    QVERIFY(!child<QDateEdit>(&clerkPage, "date")->isVisibleTo(&clerkPage));
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::moneyPage()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 drawer = s.money.cashDrawer(QStringLiteral("USD"));
    qint64 bank = 0;
    for (const MoneyAccount &a : s.money.accounts(true)) {
        if (a.kind == AccountKind::Bank)
            bank = a.id;
    }
    TransferInput put;
    put.kind = TransferKind::OwnerIn;
    put.toAccountId = drawer;
    put.toAmount = 5000;
    s.transfers.record(put);

    MoneyPage page(s);
    page.resize(1100, 640);
    page.show();
    QCOMPARE(page.tabs()->count(), 4);

    // Accounts: the drawer's entries after the balance brought forward.
    page.tabs()->setCurrentIndex(0);
    QWidget *accounts = page.tabs()->currentWidget();
    QTableWidget *accountList = child<QTableWidget>(accounts, "accounts");
    QVERIFY(ui::selectRowById(accountList, drawer));
    QCOMPARE(child<QTableWidget>(accounts, "entries")->rowCount(), 2);
    QCOMPARE(child<QTableWidget>(accounts, "entries")->item(1, 1)->text(), T("entryKinds.ownerIn"));
    snap(&page, "money-accounts");

    // Expenses.
    page.tabs()->setCurrentIndex(1);
    QWidget *expenses = page.tabs()->currentWidget();
    QComboBox *account = child<QComboBox>(expenses, "account");
    account->setCurrentIndex(ui::indexOfData(account, drawer));
    child<QLineEdit>(expenses, "description")->setText(QStringLiteral("Light bulbs"));
    QTest::keyClicks(child<QLineEdit>(expenses, "amount"), QStringLiteral("12.50"));
    click(expenses, "recordExpense");
    QCOMPARE(s.expenses.expenses(ExpenseFilter()).size(), 1);
    QCOMPARE(child<QTableWidget>(expenses, "expenses")->rowCount(), 1);
    QCOMPARE(s.money.account(drawer).balance, qint64(3750));
    // More than the drawer holds is asked about.
    m_dialogTexts.clear();
    QTest::keyClicks(child<QLineEdit>(expenses, "amount"), QStringLiteral("100"));
    QVERIFY(!child<QLabel>(expenses, "expensePreview")->text().isEmpty());
    click(expenses, "recordExpense");
    QCOMPARE(m_dialogTexts.size(), 1);
    QCOMPARE(s.expenses.expenses(ExpenseFilter()).size(), 2);
    snap(&page, "money-expenses");
    child<QTableWidget>(expenses, "expenses")->selectRow(0);
    child<QLineEdit>(expenses, "reason")->setText(QStringLiteral("Typed twice"));
    click(expenses, "voidExpense");
    QCOMPARE(s.money.account(drawer).balance, qint64(3750));

    // Transfers and the owner's money.
    page.tabs()->setCurrentIndex(2);
    QWidget *transfers = page.tabs()->currentWidget();
    QComboBox *from = child<QComboBox>(transfers, "fromAccount");
    QComboBox *to = child<QComboBox>(transfers, "toAccount");
    from->setCurrentIndex(ui::indexOfData(from, drawer));
    to->setCurrentIndex(ui::indexOfData(to, bank));
    QTest::keyClicks(child<QLineEdit>(transfers, "fromAmount"), QStringLiteral("20"));
    click(transfers, "recordTransfer");
    QCOMPARE(s.money.account(bank).balance, qint64(2000));
    QComboBox *kind = child<QComboBox>(transfers, "kind");
    kind->setCurrentIndex(2); // the owner takes money out
    QVERIFY(!from->isVisibleTo(transfers));
    QComboBox *ownerAccount = child<QComboBox>(transfers, "account");
    ownerAccount->setCurrentIndex(ui::indexOfData(ownerAccount, drawer));
    QTest::keyClicks(child<QLineEdit>(transfers, "amount"), QStringLiteral("5"));
    click(transfers, "recordTransfer");
    QCOMPARE(s.money.account(drawer).balance, qint64(1250));
    QCOMPARE(child<QTableWidget>(transfers, "transfers")->rowCount(), 3);
    snap(&page, "money-transfers");
    child<QTableWidget>(transfers, "transfers")->selectRow(0);
    child<QLineEdit>(transfers, "reason")->setText(QStringLiteral("Put back"));
    click(transfers, "reverseTransfer");
    QCOMPARE(s.money.account(drawer).balance, qint64(1750));

    // The day close: the drawer is a dollar short.
    page.showDayClose();
    QWidget *dayClose = page.tabs()->currentWidget();
    QLineEdit *count = child<QLineEdit>(dayClose, qPrintable(QStringLiteral("count%1").arg(drawer)));
    QVERIFY(count);
    count->setText(QStringLiteral("16.50"));
    QVERIFY2(child<QLabel>(dayClose, "closeSummary")->text().contains(QStringLiteral("-1.00")),
             qPrintable(child<QLabel>(dayClose, "closeSummary")->text()));
    click(dayClose, "saveDayClose");
    QCOMPARE(s.dayCloses.closes(QDate(), QDate()).size(), 1);
    QCOMPARE(s.money.account(drawer).balance, qint64(1650));
    QCOMPARE(child<QTableWidget>(dayClose, "closes")->rowCount(), 1);
    snap(&page, "money-dayclose");
    const QString pdf = QDir(QDir::tempPath()).filePath(QStringLiteral("sm-dayclose-test.pdf"));
    QFile::remove(pdf);
    ui::setPdfPathForTests(pdf);
    click(dayClose, "dayClosePdf");
    ui::setPdfPathForTests(QString());
    QVERIFY(QFileInfo(pdf).size() > 1000);
    const QImage slip = ui::slipImage(s, ui::Slip{ui::SlipKind::DayClose, s.dayCloses.closes(QDate(), QDate()).first().id}, 150);
    QVERIFY(!slip.isNull());
    const QString shots = QString::fromLocal8Bit(qgetenv("SM_SCREENSHOT_DIR"));
    if (!shots.isEmpty())
        slip.save(QDir(shots).filePath(QStringLiteral("dayclose-slip.png")));
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::clerkDayClose()
{
    test::Env env;
    env.setUpShop();
    env.addClerk();
    Services &s = env.services();
    const qint64 drawer = s.money.cashDrawer(QStringLiteral("USD"));
    TransferInput put;
    put.kind = TransferKind::OwnerIn;
    put.toAccountId = drawer;
    put.toAmount = 5000;
    s.transfers.record(put);
    const qint64 admin = adminIdOf(env);
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));

    MainWindow window(s);
    window.show();
    window.showPage(MainWindow::Page::Home);
    click(window.page(MainWindow::Page::Home), "goDayClose");
    QCOMPARE(window.currentPage(), MainWindow::Page::Money);
    auto *money = qobject_cast<MoneyPage *>(window.page(MainWindow::Page::Money));
    QVERIFY(money);
    QCOMPARE(money->tabs()->count(), 1); // no expenses unless an admin allows them
    QWidget *dayClose = money->tabs()->currentWidget();
    QVERIFY(!child<QDateEdit>(dayClose, "date")->isVisibleTo(dayClose));
    for (QLabel *label : dayClose->findChildren<QLabel *>())
        QVERIFY2(label->text() != T("dayCloseTab.date") || !label->isVisibleTo(dayClose), "the day's label shows");
    // 30.00 short is over the clerk's limit of 10.00: an admin approves.
    child<QLineEdit>(dayClose, qPrintable(QStringLiteral("count%1").arg(drawer)))->setText(QStringLiteral("20"));
    QVERIFY2(child<QLabel>(dayClose, "closeSummary")->text().contains(T("dayCloseTab.needsApproval")),
             qPrintable(child<QLabel>(dayClose, "closeSummary")->text()));
    int asked = 0;
    setApprovalHookForTests([&](const ApprovalNeeded &request) {
        ++asked;
        return s.approvals.approve(request, admin, QString::fromLatin1(test::Env::kAdminPassword), QString());
    });
    click(dayClose, "saveDayClose");
    setApprovalHookForTests(nullptr);
    QCOMPARE(asked, 1);
    QCOMPARE(s.money.account(drawer).balance, qint64(2000));
    snap(&window, "clerk-dayclose");
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::booksAndMoneySettings()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    SettingsPage page(s);
    page.resize(1100, 640);
    page.show();
    QWidget *general = page.tabs()->widget(0);
    child<QCheckBox>(general, "lockBooks")->setChecked(true);
    child<QDateEdit>(general, "lockDate")->setDate(env.clock.today().addDays(-3));
    click(general, "save");
    QCOMPARE(s.books.lockedUpTo(), env.clock.today().addDays(-3));
    child<QCheckBox>(general, "lockBooks")->setChecked(false);
    click(general, "save");
    QVERIFY(!s.books.lockedUpTo().isValid());

    auto *selling = page.findChild<SellingTab *>();
    QVERIFY(selling);
    page.tabs()->setCurrentWidget(selling);
    child<QCheckBox>(selling, "clerkExpenses")->setChecked(true);
    child<QLineEdit>(selling, "differenceLimit")->setText(QStringLiteral("25"));
    click(selling, "save");
    QVERIFY(s.expenses.clerksMayRecord());
    QCOMPARE(s.dayCloses.differenceLimit(), qint64(2500));
}

namespace {

qint64 cashMethodOf(test::Env &env)
{
    for (const PaymentMethod &m : env.services().money.methods(true)) {
        if (m.type == MethodType::Cash)
            return m.id;
    }
    return 0;
}

} // namespace

void TstScreens::looks()
{
    // FR-T3: the colourful style is the standard; each user may choose the plain one in the header, and it is kept.
    test::Env env;
    env.setUpShop();
    env.addClerk();
    const qint64 hammer = addSellable(env, QStringLiteral("Claw hammer"), 1000, 10);
    SaleInput in;
    SaleLineInput l;
    l.productId = hammer;
    l.quantity = 2 * kQuantityOne;
    in.lines << l;
    SalePaymentInput cash;
    cash.methodId = cashMethodOf(env);
    cash.amount = 2000;
    in.payments << cash;
    env.services().sales.post(in);
    QCOMPARE(ui::currentLook(), ui::Look::Colourful);
    const QString colourfulSheet = qApp->styleSheet();
    const QList<MainWindow::Page> shown = {MainWindow::Page::Home, MainWindow::Page::Sell, MainWindow::Page::Customers,
                                           MainWindow::Page::Reports};
    const char *const colourfulNames[] = {"look-colourful-home", "look-colourful-sell", "look-colourful-customers",
                                          "look-colourful-reports"};
    const char *const plainNames[] = {"look-plain-home", "look-plain-sell", "look-plain-customers", "look-plain-reports"};
    {
        MainWindow window(env.services());
        window.resize(1200, 720);
        window.show();
        auto *look = child<QPushButton>(&window, "lookButton");
        QCOMPARE(look->text(), T("header.plainStyle"));
        auto *sidebar = child<QListWidget>(&window, "sidebar");
        const QImage homeIcon = sidebar->item(0)->icon().pixmap(20).toImage();
        // The header's icons are gold on its navy (navy and gold, 2026-12-17), grey in the plain style.
        auto *password = child<QPushButton>(&window, "accountButton");
        const QImage passwordIcon = password->icon().pixmap(16).toImage();
        for (int i = 0; i < shown.size(); ++i) {
            window.showPage(shown.at(i));
            snap(&window, colourfulNames[i]);
        }
        click(&window, "lookButton");
        QCOMPARE(ui::currentLook(), ui::Look::Plain);
        QVERIFY(qApp->styleSheet() != colourfulSheet);
        QCOMPARE(look->text(), T("header.colourfulStyle"));
        QVERIFY(env.services().accounts.currentUser().plainLook);
        QVERIFY(sidebar->item(0)->icon().pixmap(20).toImage() != homeIcon);
        QVERIFY(password->icon().pixmap(16).toImage() != passwordIcon);
        // Cards' shadows belong to the colourful style.
        QWidget *shadowed = nullptr;
        for (QFrame *f : window.findChildren<QFrame *>()) {
            if (f->property("shadow").toBool() && !shadowed)
                shadowed = f;
        }
        QVERIFY(shadowed);
        QVERIFY(shadowed->graphicsEffect());
        QVERIFY(!shadowed->graphicsEffect()->isEnabled());
        for (int i = 0; i < shown.size(); ++i) {
            window.showPage(shown.at(i));
            snap(&window, plainNames[i]);
        }
        // The header still fits the first window size (NFR-7).
        QVERIFY2(window.minimumSizeHint().width() <= 1200, qPrintable(QString::number(window.minimumSizeHint().width())));
    }
    // The sign-in screen is colourful again; the choice is kept with the account and applies at sign-in.
    QCOMPARE(ui::currentLook(), ui::Look::Colourful);
    QCOMPARE(qApp->styleSheet(), colourfulSheet);
    env.services().accounts.signOut();
    env.signInAs(QStringLiteral("admin"), QString::fromLatin1(test::Env::kAdminPassword));
    QVERIFY(env.services().accounts.currentUser().plainLook);
    {
        MainWindow window(env.services());
        QCOMPARE(ui::currentLook(), ui::Look::Plain);
    }
    // Each user has their own: the clerk still has the colourful style.
    env.signInAs(QStringLiteral("clerk"), QString::fromLatin1(test::Env::kClerkPassword));
    QVERIFY(!env.services().accounts.currentUser().plainLook);
    {
        MainWindow window(env.services());
        QCOMPARE(ui::currentLook(), ui::Look::Colourful);
        window.toggleLook();
        QCOMPARE(ui::currentLook(), ui::Look::Plain);
        window.toggleLook();
        QCOMPARE(ui::currentLook(), ui::Look::Colourful);
        QVERIFY(!env.services().accounts.currentUser().plainLook);
    }
}

void TstScreens::deliveriesAtTheCounter()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 kettle = addSellable(env, QStringLiteral("Kettle"), 3000, 5);

    // A courier is added in Settings > Couriers, with the fee the shop usually pays them.
    CouriersTab couriers(s);
    couriers.resize(1100, 600);
    couriers.show();
    child<QLineEdit>(&couriers, "name")->setText(QStringLiteral("Fast Bikes"));
    child<QLineEdit>(&couriers, "defaultFee")->setText(QStringLiteral("3"));
    click(&couriers, "save");
    QCOMPARE(s.deliveries.couriers().size(), 1);
    const qint64 fast = s.deliveries.couriers().first().id;
    QCOMPARE(s.deliveries.courier(fast).defaultFee, qint64(300));
    QCOMPARE(child<QTableWidget>(&couriers, "couriers")->rowCount(), 1);
    snap(&couriers, "settings-couriers");

    Customer c;
    c.name = QStringLiteral("Ann Lee");
    c.address = QStringLiteral("1 High Street");
    c.phone = QStringLiteral("0711 000 111");
    const qint64 ann = s.customers.save(c);

    // At the counter, the delivery takes the customer's address and the courier's usual fee unless changed.
    SellPage sell(s);
    sell.resize(1100, 640);
    sell.show();
    sell.addProduct(kettle);
    sell.setCustomer(ann);
    DeliveryDialog dialog(s, DeliveryInput(), ann, &sell);
    QCOMPARE(child<QLineEdit>(&dialog, "deliveryAddress")->text(), QStringLiteral("1 High Street"));
    QCOMPARE(child<QLineEdit>(&dialog, "deliveryPhone")->text(), QStringLiteral("0711 000 111"));
    auto *courier = child<QComboBox>(&dialog, "courier");
    courier->setCurrentIndex(ui::indexOfData(courier, fast));
    child<QLineEdit>(&dialog, "deliveryFee")->setText(QStringLiteral("5"));
    dialog.show();
    snap(&dialog, "delivery-dialog");
    click(&dialog, "saveDelivery");
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    const DeliveryInput delivery = dialog.delivery();
    QVERIFY(delivery.wanted);
    QCOMPARE(delivery.courierId, fast);
    QCOMPARE(delivery.fee, qint64(500));
    QCOMPARE(delivery.courierFee, qint64(300));
    sell.setDelivery(delivery);
    QCOMPARE(sell.preview().total, qint64(3500));
    QCOMPARE(sell.preview().deliveryFee, qint64(500));
    QVERIFY(child<QLabel>(&sell, "deliveryText")->text().contains(QStringLiteral("Fast Bikes")));
    snap(&sell, "sell-delivery");

    // Nothing is paid at the counter: the courier collects it all, so nothing is asked about the account.
    m_dialogTexts.clear();
    click(&sell, "saveSale");
    QVERIFY(m_dialogTexts.isEmpty());
    QVERIFY(sell.lastSaleId() != 0);
    const Sale sale = s.sales.sale(sell.lastSaleId());
    QCOMPARE(sale.outstanding, qint64(3500));
    QVERIFY(sale.delivery.id != 0);
    QCOMPARE(sale.delivery.address, QStringLiteral("1 High Street"));
    // The next sale starts with no delivery.
    QVERIFY(!child<QLabel>(&sell, "deliveryText")->text().contains(QStringLiteral("Fast Bikes")));
    const QImage receipt = ui::receiptImage(s, sale.id, 150);
    QVERIFY(!receipt.isNull());
    const QString shots = QString::fromLocal8Bit(qgetenv("SM_SCREENSHOT_DIR"));
    if (!shots.isEmpty())
        receipt.save(QDir(shots).filePath(QStringLiteral("receipt-delivery.png")));

    // Sales > Deliveries: sent out with the courier, then delivered; the courier holds the cash.
    SalesPage sales(s);
    sales.resize(1100, 640);
    sales.show();
    sales.showDeliveries();
    DeliveriesTab *tab = sales.deliveriesTab();
    tab->refresh();
    auto *table = child<QTableWidget>(tab, "deliveries");
    QCOMPARE(table->rowCount(), 1);
    table->selectRow(0);
    click(tab, "sendOut");
    const qint64 id = s.deliveries.deliveryForSale(sale.id);
    QCOMPARE(s.deliveries.delivery(id).status, DeliveryStatus::Out);
    snap(&sales, "sales-deliveries");
    click(tab, "markDelivered");
    QCOMPARE(s.deliveries.delivery(id).status, DeliveryStatus::Delivered);
    QCOMPARE(s.deliveries.delivery(id).collected, qint64(3500));
    QCOMPARE(s.sales.sale(sale.id).outstanding, qint64(0));

    // Home shows what couriers hold.
    HomePage home(s);
    home.show();
    QVERIFY(!child<QWidget>(&home, "couriersHold")->parentWidget()->isHidden());
    QVERIFY(child<QLabel>(&home, "couriersHold")->text().contains(QStringLiteral("Fast Bikes")));

    // Couriers' cash: the handover puts it into the drawer, less the fee the courier keeps.
    const qint64 drawer = s.money.cashDrawer(s.currencies.homeCode());
    const qint64 before = s.money.account(drawer).balance;
    sales.showCourierCash();
    CourierCashTab *cash = sales.courierCashTab();
    cash->refresh();
    QCOMPARE(child<QTableWidget>(cash, "courierCash")->rowCount(), 1);
    QCOMPARE(child<QTableWidget>(cash, "heldDeliveries")->rowCount(), 1);
    snap(&sales, "sales-courier-cash");
    click(cash, "saveHandover");
    QCOMPARE(s.money.account(drawer).balance, before + 3500 - 300);
    QVERIFY(s.deliveries.cashHeld().isEmpty());
    QCOMPARE(child<QTableWidget>(cash, "handovers")->rowCount(), 1);
    home.refresh();
    QVERIFY(child<QWidget>(&home, "couriersHold")->parentWidget()->isHidden());
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

// Build step 11: a walk-in's delivery collected and handed over (FR-D2), a named customer's on their account and
// paid later (FR-D6), a fee typed in another currency, and a free delivery whose courier fee the shop pays (FR-D7).
void TstScreens::deliveriesForAnyone()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 kettle = addSellable(env, QStringLiteral("Kettle"), 3000, 10);
    Courier courier;
    courier.name = QStringLiteral("Fast Bikes");
    courier.defaultFee = 300;
    const qint64 fast = s.deliveries.saveCourier(courier);
    Currency xts;
    xts.code = QStringLiteral("XTS");
    xts.name = QStringLiteral("Test money");
    xts.symbol = QStringLiteral("T");
    xts.decimals = 0;
    s.currencies.addCurrency(xts, true);
    qint64 rate = 0;
    parseRate(QStringLiteral("0.33"), &rate);
    s.currencies.setRate(xts.code, env.clock.today(), rate);
    Customer c;
    c.name = QStringLiteral("Ann Lee");
    c.address = QStringLiteral("1 High Street");
    const qint64 ann = s.customers.save(c);

    SellPage sell(s);
    sell.resize(1100, 640);
    sell.show();

    // A walk-in: the address is typed, nothing can go on an account, and the courier collects it all.
    sell.addProduct(kettle);
    DeliveryInput walkIn;
    {
        DeliveryDialog dialog(s, DeliveryInput(), 0, &sell);
        dialog.show();
        QVERIFY(!child<QRadioButton>(&dialog, "onAccount")->isEnabled());
        QVERIFY(child<QRadioButton>(&dialog, "collectOnDelivery")->isChecked());
        QVERIFY(child<QRadioButton>(&dialog, "customerPays")->isChecked());
        // Another currency is active, so the fee can be typed in it.
        QVERIFY(!child<QComboBox>(&dialog, "deliveryFeeCurrency")->isHidden());
        auto *courierBox = child<QComboBox>(&dialog, "courier");
        courierBox->setCurrentIndex(ui::indexOfData(courierBox, fast));
        child<QLineEdit>(&dialog, "deliveryFee")->setText(QStringLiteral("5"));
        click(&dialog, "saveDelivery");
        QVERIFY(dialog.result() != int(QDialog::Accepted));
        child<QLineEdit>(&dialog, "deliveryAddress")->setText(QStringLiteral("5 Low Road"));
        click(&dialog, "saveDelivery");
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        walkIn = dialog.delivery();
    }
    QVERIFY(walkIn.wanted);
    QVERIFY(!walkIn.onAccount);
    sell.setDelivery(walkIn);
    QCOMPARE(sell.preview().total, qint64(3500));
    m_dialogTexts.clear();
    m_bills.clear();
    click(&sell, "saveSale");
    QVERIFY(m_dialogTexts.isEmpty());
    const qint64 walkInSale = sell.lastSaleId();
    QVERIFY(walkInSale != 0);
    QCOMPARE(m_bills.size(), 1);
    QCOMPARE(m_bills.first(), walkInSale);
    Sale sale = s.sales.sale(walkInSale);
    QCOMPARE(sale.customerId, qint64(0));
    QVERIFY(sale.payments.isEmpty());
    QCOMPARE(sale.outstanding, qint64(3500));
    QCOMPARE(sale.delivery.address, QStringLiteral("5 Low Road"));
    QVERIFY(!sale.delivery.onAccount);
    const qint64 walkInDelivery = s.deliveries.deliveryForSale(walkInSale);
    QCOMPARE(s.deliveries.delivery(walkInDelivery).toCollect, qint64(3500));
    s.deliveries.sendOut(walkInDelivery);
    s.deliveries.markDelivered(walkInDelivery);
    QCOMPARE(s.deliveries.delivery(walkInDelivery).collected, qint64(3500));
    QCOMPARE(s.sales.sale(walkInSale).outstanding, qint64(0));
    const qint64 drawer = s.money.cashDrawer(s.currencies.homeCode());
    const qint64 before = s.money.account(drawer).balance;
    HandoverInput handover;
    handover.courierId = fast;
    s.deliveries.handOver(handover);
    QCOMPARE(s.money.account(drawer).balance, before + 3500 - 300);

    // Ann's delivery goes on her account, its fee typed in another currency.
    sell.addProduct(kettle);
    sell.setCustomer(ann);
    DeliveryInput onAccount;
    {
        DeliveryDialog dialog(s, DeliveryInput(), ann, &sell);
        dialog.show();
        QCOMPARE(child<QLineEdit>(&dialog, "deliveryAddress")->text(), QStringLiteral("1 High Street"));
        auto *courierBox = child<QComboBox>(&dialog, "courier");
        courierBox->setCurrentIndex(ui::indexOfData(courierBox, fast));
        auto *accountChoice = child<QRadioButton>(&dialog, "onAccount");
        QVERIFY(accountChoice->isEnabled());
        accountChoice->setChecked(true);
        auto *feeCurrency = child<QComboBox>(&dialog, "deliveryFeeCurrency");
        feeCurrency->setCurrentIndex(ui::indexOfData(feeCurrency, xts.code));
        child<QLineEdit>(&dialog, "deliveryFee")->setText(QStringLiteral("10"));
        QVERIFY(!child<QLabel>(&dialog, "deliveryFeeInHome")->text().isEmpty());
        snap(&dialog, "delivery-dialog-on-account");
        click(&dialog, "saveDelivery");
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        onAccount = dialog.delivery();
    }
    QVERIFY(onAccount.onAccount);
    QCOMPARE(onAccount.feeCurrency, xts.code);
    QCOMPARE(onAccount.fee, qint64(10));
    sell.setDelivery(onAccount);
    const qint64 feeHome = toHome(10, 0, rate, s.currencies.home().decimals);
    QVERIFY(feeHome > 0);
    QCOMPARE(sell.preview().deliveryFee, feeHome);
    QVERIFY(child<QLabel>(&sell, "deliveryText")->text().contains(xts.code));
    snap(&sell, "sell-delivery-on-account");
    m_dialogTexts.clear();
    click(&sell, "saveSale");
    // Put on her account, so it is asked first.
    QCOMPARE(m_dialogTexts.size(), 1);
    const qint64 accountSale = sell.lastSaleId();
    QVERIFY(accountSale != walkInSale);
    sale = s.sales.sale(accountSale);
    QCOMPARE(sale.customerId, ann);
    QVERIFY(sale.delivery.onAccount);
    QCOMPARE(sale.delivery.feeCurrency, xts.code);
    QCOMPARE(sale.delivery.feeAmount, qint64(10));
    QCOMPARE(sale.deliveryFee, feeHome);
    QCOMPARE(sale.outstanding, 3000 + feeHome);
    QVERIFY(sale.dueDate.isValid());
    const qint64 accountDelivery = s.deliveries.deliveryForSale(accountSale);
    QCOMPARE(s.deliveries.delivery(accountDelivery).toCollect, qint64(0));
    s.deliveries.sendOut(accountDelivery);
    s.deliveries.markDelivered(accountDelivery);
    // Delivered, nothing collected: Ann still owes it, and pays it later.
    QCOMPARE(s.deliveries.delivery(accountDelivery).collected, qint64(0));
    QCOMPARE(s.sales.sale(accountSale).outstanding, 3000 + feeHome);
    CustomerPaymentInput pay;
    pay.customerId = ann;
    pay.methodId = cashMethodOf(env);
    pay.amount = 3000 + feeHome;
    s.customerPayments.pay(pay);
    QCOMPARE(s.sales.sale(accountSale).outstanding, qint64(0));
    QVERIFY(!ui::receiptImage(s, accountSale, 150).isNull());

    // A free delivery: the shop pays the courier, and the bill has no delivery fee.
    sell.addProduct(kettle);
    DeliveryInput shopPaid;
    {
        DeliveryDialog dialog(s, DeliveryInput(), 0, &sell);
        dialog.show();
        child<QLineEdit>(&dialog, "deliveryAddress")->setText(QStringLiteral("9 Hill Lane"));
        auto *courierBox = child<QComboBox>(&dialog, "courier");
        courierBox->setCurrentIndex(ui::indexOfData(courierBox, fast));
        child<QLineEdit>(&dialog, "deliveryFee")->setText(QStringLiteral("5"));
        child<QRadioButton>(&dialog, "shopPays")->setChecked(true);
        QVERIFY(!child<QLineEdit>(&dialog, "deliveryFee")->isEnabled());
        click(&dialog, "saveDelivery");
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        shopPaid = dialog.delivery();
    }
    QVERIFY(shopPaid.shopPays);
    QCOMPARE(shopPaid.fee, qint64(0));
    QCOMPARE(shopPaid.courierFee, qint64(300));
    sell.setDelivery(shopPaid);
    QCOMPARE(sell.preview().deliveryFee, qint64(0));
    QCOMPARE(sell.preview().total, qint64(3000));
    QVERIFY(child<QLabel>(&sell, "deliveryText")->text().contains(T("sell.deliveryFree")));
    click(&sell, "payRest");
    m_dialogTexts.clear();
    click(&sell, "saveSale");
    QVERIFY(m_dialogTexts.isEmpty());
    const qint64 freeSale = sell.lastSaleId();
    QVERIFY(freeSale != accountSale);
    sale = s.sales.sale(freeSale);
    QVERIFY(sale.delivery.shopPays);
    QCOMPARE(sale.deliveryFee, qint64(0));
    QCOMPARE(sale.outstanding, qint64(0));
    const qint64 freeDelivery = s.deliveries.deliveryForSale(freeSale);
    const qint64 owedBefore = s.deliveries.feesOwed(fast);
    s.deliveries.sendOut(freeDelivery);
    s.deliveries.markDelivered(freeDelivery);
    QCOMPARE(s.deliveries.feesOwed(fast), owedBefore + 300);
    QVERIFY(!ui::receiptImage(s, freeSale, 150).isNull());
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

// FR-S15: the bill after a sale, in both looks.
void TstScreens::billDialog()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const Currency home = s.currencies.home();
    const qint64 kettle = addSellable(env, QStringLiteral("Kettle"), 3000, 5);
    SellPage sell(s);
    sell.resize(1100, 640);
    sell.show();
    sell.addProduct(kettle);
    child<QLineEdit>(&sell, "payAmount")->setText(QStringLiteral("50"));
    click(&sell, "addPayment");
    m_bills.clear();
    click(&sell, "saveSale");
    QCOMPARE(m_bills.size(), 1);
    const qint64 saleId = m_bills.first();
    QCOMPARE(saleId, sell.lastSaleId());

    for (int i = 0; i < 2; ++i) {
        ui::setLook(i == 0 ? ui::Look::Colourful : ui::Look::Plain);
        BillDialog bill(s, saleId, QStringList{QStringLiteral("Give back 5.00.")}, &sell);
        bill.show();
        QCOMPARE(child<QLabel>(&bill, "billTotal")->text(), formatMoney(3000, home));
        QVERIFY(child<QLabel>(&bill, "billHeading")->text().contains(s.sales.sale(saleId).number));
        QCOMPARE(child<QLabel>(&bill, "billCustomer")->text(), T("bill.walkIn"));
        QCOMPARE(child<QLabel>(&bill, "billChange")->text(), formatMoney(2000, home));
        QCOMPARE(child<QLabel>(&bill, "billOutstanding")->text(), T("bill.paidInFull"));
        QCOMPARE(child<QLabel>(&bill, "billNote")->text(), QStringLiteral("Give back 5.00."));
        QLabel *receipt = child<QLabel>(&bill, "billReceipt");
        QVERIFY(receipt->pixmap() && !receipt->pixmap()->isNull());
        // "New sale" is the default, so Enter carries on selling (D17).
        auto *next = child<QPushButton>(&bill, "newSale");
        QVERIFY(next->isDefault());
        QCOMPARE(next->property("variant").toString(), QStringLiteral("primary"));
        // It fits a small window.
        QVERIFY(bill.width() <= 1200);
        QVERIFY(bill.height() <= 720);
        snap(&bill, i == 0 ? "bill" : "bill-plain");
        if (i == 0) {
            QTemporaryDir dir;
            const QString pdf = dir.filePath(QStringLiteral("bill.pdf"));
            ui::setPdfPathForTests(pdf);
            click(&bill, "savePdf");
            ui::setPdfPathForTests(QString());
            QVERIFY(QFileInfo(pdf).size() > 1000);
        }
        QTest::keyClick(next, Qt::Key_Return);
        QCOMPARE(bill.result(), int(QDialog::Accepted));
    }
    ui::setLook(ui::Look::Colourful);

    // Without the test hook, completing a sale opens the bill, and closing it goes back to the product box.
    setBillHookForTests(nullptr);
    sell.addProduct(kettle);
    click(&sell, "payRest");
    click(&sell, "saveSale");
    BillDialog *shown = sell.findChild<BillDialog *>(QStringLiteral("billDialog"));
    setBillHookForTests([this](qint64 id, const QStringList &) { m_bills.append(id); });
    QVERIFY(shown);
    QVERIFY(shown->isVisible());
    QCOMPARE(shown->saleId(), sell.lastSaleId());
    shown->reject();
    QVERIFY(!shown->isVisible());
}

void TstScreens::paymentsInAnyCurrencyScreens()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    Currency xts;
    xts.code = QStringLiteral("XTS");
    xts.name = QStringLiteral("Test money");
    xts.symbol = QStringLiteral("T");
    xts.decimals = 0;
    s.currencies.addCurrency(xts, true);
    qint64 rate = 0;
    parseRate(QStringLiteral("0.33"), &rate);
    s.currencies.setRate(xts.code, env.clock.today(), rate);
    const qint64 xDrawer = s.money.cashDrawer(xts.code);
    const qint64 kettle = addSellable(env, QStringLiteral("Kettle"), 3000, 5);
    Courier courier;
    courier.name = QStringLiteral("Fast Bikes");
    courier.defaultFee = 300;
    const qint64 fast = s.deliveries.saveCourier(courier);
    Customer c;
    c.name = QStringLiteral("Ann Lee");
    c.address = QStringLiteral("1 High Street");
    const qint64 ann = s.customers.save(c);
    for (int i = 0; i < 2; ++i) {
        SaleInput in;
        in.customerId = ann;
        SaleLineInput l;
        l.productId = kettle;
        l.quantity = kQuantityOne;
        in.lines << l;
        in.delivery.wanted = true;
        in.delivery.courierId = fast;
        in.delivery.fee = 500;
        const qint64 d = s.deliveries.deliveryForSale(s.sales.post(in));
        s.deliveries.sendOut(d);
        s.deliveries.markDelivered(d);
    }

    // Couriers' cash: into the XTS drawer, at the day's rate unless typed (FR-C10); the fee kept is what is owed.
    SalesPage sales(s);
    sales.resize(1200, 720);
    sales.show();
    sales.showCourierCash();
    CourierCashTab *cash = sales.courierCashTab();
    cash->refresh();
    QCOMPARE(child<ui::NumberEdit>(cash, "feeTaken")->text(), QStringLiteral("6.00"));
    auto *into = child<QComboBox>(cash, "account");
    QVERIFY(!child<QWidget>(cash, "accountAmount")->isVisibleTo(cash));
    into->setCurrentIndex(ui::indexOfData(into, xDrawer));
    QVERIFY(child<QWidget>(cash, "accountAmount")->isVisibleTo(cash));
    QVERIFY(child<QLabel>(cash, "handoverPreview")->text().contains(QStringLiteral("XTS")));
    // Keeping nothing, so the shop still owes the fees.
    child<ui::NumberEdit>(cash, "accountAmount")->setText(QStringLiteral("210"));
    child<ui::NumberEdit>(cash, "feeTaken")->setText(QStringLiteral("0"));
    snap(&sales, "sales-courier-cash-foreign");
    click(cash, "saveHandover");
    QCOMPARE(s.money.account(xDrawer).balance, qint64(210));
    QVERIFY(s.deliveries.cashHeld().isEmpty());
    QCOMPARE(child<QTableWidget>(cash, "handovers")->item(0, 6)->text(), formatMoneyCode(210, s.currencies.currency(xts.code)));

    // Courier fees: what is owed, paid from the home cash drawer by default.
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(600));
    sales.tabs()->setCurrentWidget(sales.courierFeesTab());
    CourierFeesTab *fees = sales.courierFeesTab();
    QCOMPARE(child<QTableWidget>(fees, "feesOwed")->rowCount(), 1);
    QCOMPARE(child<ui::NumberEdit>(fees, "amount")->text(), QStringLiteral("6.00"));
    child<ui::NumberEdit>(fees, "amount")->setText(QStringLiteral("4"));
    QVERIFY(child<QLabel>(fees, "paymentPreview")->text().contains(QStringLiteral("2.00")));
    snap(&sales, "sales-courier-fees");
    click(fees, "savePayment");
    QCOMPARE(s.deliveries.feesOwed(fast), qint64(200));
    QCOMPARE(child<QTableWidget>(fees, "courierPayments")->rowCount(), 1);
    QCOMPARE(child<ui::NumberEdit>(fees, "amount")->text(), QStringLiteral("2.00"));

    // Customers > Store credit: an advance paid back in part, with its receipt.
    CustomerPaymentInput advance;
    advance.customerId = ann;
    for (const PaymentMethod &m : s.money.methods(true)) {
        if (m.type == MethodType::Cash)
            advance.methodId = m.id;
    }
    advance.amount = 5000;
    s.customerPayments.pay(advance);
    CustomersPage customers(s);
    customers.resize(1200, 720);
    customers.show();
    customers.showCustomer(ann);
    QWidget *credit = customers.findChild<QWidget *>(QStringLiteral("customerCredit"));
    QVERIFY(credit);
    customers.tabs()->setCurrentWidget(credit);
    QVERIFY(child<QLabel>(credit, "credit")->text().contains(QStringLiteral("50.00")));
    QCOMPARE(child<ui::NumberEdit>(credit, "amount")->text(), QStringLiteral("50.00"));
    child<ui::NumberEdit>(credit, "amount")->setText(QStringLiteral("20"));
    QVERIFY(child<QLabel>(credit, "paybackPreview")->text().contains(QStringLiteral("30.00")));
    snap(&customers, "customer-store-credit");
    m_dialogTexts.clear();
    click(credit, "savePayback");
    QCOMPARE(m_dialogTexts.size(), 1); // asked first
    QCOMPARE(s.receivables.balance(ann).credit, qint64(3000));
    auto *paybacks = child<QTableWidget>(credit, "paybacks");
    QCOMPARE(paybacks->rowCount(), 1);
    const qint64 paybackId = s.customerPayments.paybacks(ann).first().id;
    QVERIFY(!ui::slipImage(s, ui::Slip{ui::SlipKind::CustomerPayback, paybackId}, 150).isNull());
    // An admin voids it with a reason: the credit comes back.
    paybacks->selectRow(0);
    child<QLineEdit>(credit, "reason")->setText(QStringLiteral("Typed wrong"));
    click(credit, "voidPayback");
    QVERIFY(s.customerPayments.payback(paybackId).voided);
    QCOMPARE(s.receivables.balance(ann).credit, qint64(5000));
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::consignmentScreens()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 shop = s.lists.shopLocation();
    const qint64 drawer = s.money.cashDrawer(s.currencies.homeCode());

    // A consignor's usual payout rule is set on the Suppliers page, shown once the supplier consigns.
    SuppliersPage suppliers(s);
    suppliers.resize(1100, 640);
    suppliers.show();
    click(&suppliers, "newSupplier");
    child<QLineEdit>(&suppliers, "name")->setText(QStringLiteral("Mary's Pottery"));
    auto *kind = child<QComboBox>(&suppliers, "payoutKind");
    QVERIFY(!kind->isVisibleTo(&suppliers));
    child<QCheckBox>(&suppliers, "consigns")->setChecked(true);
    QVERIFY(kind->isVisibleTo(&suppliers));
    kind->setCurrentIndex(ui::indexOfData(kind, int(PayoutKind::ConsignorPercent)));
    child<QLineEdit>(&suppliers, "payoutAmount")->setText(QStringLiteral("70"));
    click(&suppliers, "save");
    qint64 mary = 0;
    for (const Supplier &x : s.suppliers.suppliers()) {
        if (x.consigns)
            mary = x.id;
    }
    QVERIFY(mary != 0);
    QVERIFY(s.suppliers.supplier(mary).payoutRule.set);
    QCOMPARE(s.suppliers.supplier(mary).payoutRule.amount, qint64(7000));

    // Her goods come in on the Consignment page, as a new product.
    Product p;
    p.code = s.products.nextCode();
    p.name = QStringLiteral("Blue vase");
    p.unitId = s.lists.units().first().id;
    p.sellingPrice = 2000;
    const qint64 vase = s.products.save(p);
    ConsignmentPage page(s);
    page.resize(1100, 640);
    page.show();
    page.refresh();
    QWidget *receive = page.tabs()->widget(0);
    auto *consignor = child<QComboBox>(receive, "consignor");
    consignor->setCurrentIndex(ui::indexOfData(consignor, mary));
    QVERIFY(child<QLabel>(receive, "ruleHint")->text().contains(QStringLiteral("70")));
    child<ui::ProductPicker>(receive, "lineProduct")->setProductId(vase);
    child<QLineEdit>(receive, "lineQuantity")->setText(QStringLiteral("4"));
    click(receive, "addLine");
    QCOMPARE(child<QTableWidget>(receive, "lines")->rowCount(), 1);
    snap(&page, "consignment-receive");
    click(receive, "saveReceipt");
    QCOMPARE(s.consignment.receipts().size(), 1);
    QCOMPARE(child<QTableWidget>(receive, "lines")->rowCount(), 0);
    QCOMPARE(child<QTableWidget>(receive, "receipts")->rowCount(), 1);
    QCOMPARE(s.stock.onHand(vase, shop), 4 * kQuantityOne);
    QCOMPARE(s.products.product(vase).consignorId, mary);

    page.tabs()->setCurrentIndex(1);
    QWidget *goods = page.tabs()->widget(1);
    auto *goodsTable = child<QTableWidget>(goods, "goods");
    QCOMPARE(goodsTable->rowCount(), 1);
    snap(&page, "consignment-goods");

    // Two are sold; she is owed 70% of what they sold for.
    SaleInput in;
    SaleLineInput line;
    line.productId = vase;
    line.quantity = 2 * kQuantityOne;
    in.lines << line;
    SalePaymentInput pay;
    pay.methodId = cashMethodOf(env);
    pay.amount = 4000;
    in.payments << pay;
    s.sales.post(in);
    QCOMPARE(s.consignment.owed(mary), qint64(2800));

    page.tabs()->setCurrentIndex(4);
    QWidget *payouts = page.tabs()->widget(4);
    QCOMPARE(child<QTableWidget>(payouts, "owed")->rowCount(), 1);
    QCOMPARE(child<QTableWidget>(payouts, "items")->rowCount(), 1);
    auto *account = child<QComboBox>(payouts, "account");
    account->setCurrentIndex(ui::indexOfData(account, drawer));
    snap(&page, "consignment-payouts");
    const qint64 before = s.money.account(drawer).balance;
    m_dialogTexts.clear();
    click(payouts, "savePayout");
    QCOMPARE(m_dialogTexts.size(), 1);
    QCOMPARE(s.consignment.owed(mary), qint64(0));
    QCOMPARE(s.consignment.payouts().size(), 1);
    QCOMPARE(s.money.account(drawer).balance, before - 2800);
    QCOMPARE(child<QTableWidget>(payouts, "payouts")->rowCount(), 1);

    page.tabs()->setCurrentIndex(5);
    QWidget *statement = page.tabs()->widget(5);
    QVERIFY(child<QTableWidget>(statement, "statement")->rowCount() >= 2);
    QCOMPARE(child<QTableWidget>(statement, "statementGoods")->rowCount(), 1);
    snap(&page, "consignment-statement");

    // The two left are given back from the Goods tab.
    page.tabs()->setCurrentIndex(1);
    goodsTable->selectRow(0);
    child<QLineEdit>(goods, "giveBackQuantity")->setText(QStringLiteral("2"));
    click(goods, "giveBack");
    QCOMPARE(s.stock.onHand(vase, shop), qint64(0));
    page.tabs()->setCurrentIndex(3);
    QCOMPARE(child<QTableWidget>(page.tabs()->widget(3), "givenBack")->rowCount(), 1);
    snap(&page, "consignment-given-back");
    page.tabs()->setCurrentIndex(2);
    snap(&page, "consignment-damaged");
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::eshopScreens()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const qint64 mug = addSellable(env, QStringLiteral("Mug"), 1000, 10);
    const qint64 drawer = s.money.cashDrawer(s.currencies.homeCode());

    EshopsPage page(s);
    page.resize(1100, 640);
    page.show();
    QWidget *list = page.tabs()->widget(0);
    child<QLineEdit>(list, "name")->setText(QStringLiteral("Market Hub"));
    child<QLineEdit>(list, "commission")->setText(QStringLiteral("10"));
    child<QLineEdit>(list, "orderFee")->setText(QStringLiteral("0.5"));
    click(list, "save");
    QCOMPARE(s.eshops.eshops().size(), 1);
    const Eshop hub = s.eshops.eshops().first();
    QCOMPARE(hub.commission.kind, CommissionKind::Percent);
    QCOMPARE(hub.commission.amount, qint64(1000));
    QCOMPARE(hub.orderFee, qint64(50));
    snap(&page, "eshops-list");

    // The mug has a rule of its own and its own price there.
    page.tabs()->setCurrentIndex(1);
    QWidget *rules = page.tabs()->widget(1);
    child<ui::ProductPicker>(rules, "ruleProduct")->setProductId(mug);
    child<QLineEdit>(rules, "ruleAmount")->setText(QStringLiteral("15"));
    click(rules, "saveRule");
    QCOMPARE(child<QTableWidget>(rules, "rules")->rowCount(), 1);
    QCOMPARE(s.eshops.commissionFor(hub.id, mug).source, RuleSource::Product);
    child<ui::ProductPicker>(rules, "listingProduct")->setProductId(mug);
    child<QLineEdit>(rules, "listingPrice")->setText(QStringLiteral("12"));
    click(rules, "saveListing");
    QCOMPARE(s.eshops.listedPrice(hub.id, mug), qint64(1200));
    QCOMPARE(child<QTableWidget>(rules, "listings")->rowCount(), 1);
    snap(&page, "eshops-rules");

    // An order on its channel at the counter, at the price there, paid in cash.
    SellPage sell(s);
    sell.resize(1100, 640);
    sell.show();
    sell.refresh();
    auto *channel = child<QComboBox>(&sell, "channel");
    QVERIFY(channel->isVisibleTo(&sell));
    QVERIFY(!child<QLineEdit>(&sell, "eshopOrder")->isVisibleTo(&sell));
    channel->setCurrentIndex(ui::indexOfData(channel, hub.id));
    QVERIFY(child<QLineEdit>(&sell, "eshopOrder")->isVisibleTo(&sell));
    child<QLineEdit>(&sell, "eshopOrder")->setText(QStringLiteral("MH-1001"));
    sell.addProduct(mug);
    QCOMPARE(sell.preview().total, qint64(1200));
    snap(&sell, "sell-eshop");
    click(&sell, "saveSale");
    QVERIFY(sell.lastSaleId() != 0);
    const Sale order = s.sales.sale(sell.lastSaleId());
    QCOMPARE(order.eshopId, hub.id);
    QCOMPARE(order.eshopOrder, QStringLiteral("MH-1001"));
    QCOMPARE(order.commission, qint64(180 + 50));
    QCOMPARE(child<QComboBox>(&sell, "channel")->currentData().toLongLong(), qint64(0));

    // What is owed is paid from the drawer.
    page.tabs()->setCurrentIndex(2);
    QWidget *payments = page.tabs()->widget(2);
    QCOMPARE(child<QTableWidget>(payments, "openOrders")->rowCount(), 1);
    auto *account = child<QComboBox>(payments, "account");
    account->setCurrentIndex(ui::indexOfData(account, drawer));
    child<QLineEdit>(payments, "amount")->setText(QStringLiteral("2.30"));
    QVERIFY(!child<QLabel>(payments, "paymentPreview")->text().isEmpty());
    snap(&page, "eshops-payments");
    click(payments, "savePayment");
    QCOMPARE(s.eshops.owed(hub.id), qint64(0));
    QCOMPARE(child<QTableWidget>(payments, "payments")->rowCount(), 1);
    QCOMPARE(child<QTableWidget>(payments, "openOrders")->rowCount(), 0);

    page.tabs()->setCurrentIndex(3);
    QVERIFY(child<QTableWidget>(page.tabs()->widget(3), "statement")->rowCount() >= 2);
    snap(&page, "eshops-statement");

    // The Products page shows which commission applies.
    ProductsPage products(s);
    products.resize(1100, 640);
    products.show();
    auto *productTable = products.findChild<QTableWidget *>(QStringLiteral("products"));
    QVERIFY(productTable);
    QVERIFY(ui::selectRowById(productTable, mug));
    auto *eshopRules = products.findChild<QTableWidget *>(QStringLiteral("eshopRules"));
    QVERIFY(eshopRules);
    QCOMPARE(eshopRules->rowCount(), 1);
    QVERIFY(eshopRules->item(0, 1)->text().contains(QStringLiteral("15")));
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::reportsScreens()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    const QDate today = env.clock.today();
    const qint64 acme = addAcme(env);
    const qint64 hammer = addSellable(env, QStringLiteral("Claw hammer"), 1000, 30);
    const qint64 nails = addSellable(env, QStringLiteral("Nails, 1 kg box"), 400, 50);
    buy(env, acme, hammer, 5 * kQuantityOne, 450, 3);
    const qint64 cash = cashMethodOf(env);
    Customer c;
    c.name = QStringLiteral("Dana Builders");
    const qint64 dana = s.customers.save(c);
    // A week of sales, and one on Dana's account.
    for (int back = 6; back >= 0; --back) {
        env.clock.setLocal(today.addDays(-back));
        SaleInput in;
        SaleLineInput l;
        l.productId = back % 2 == 0 ? hammer : nails;
        l.quantity = (1 + back % 3) * kQuantityOne;
        in.lines << l;
        SalePaymentInput p;
        p.methodId = cash;
        p.amount = (back % 2 == 0 ? 1000 : 400) * (1 + back % 3);
        in.payments << p;
        s.sales.post(in);
    }
    SaleInput onAccount;
    onAccount.customerId = dana;
    SaleLineInput l;
    l.productId = hammer;
    l.quantity = 2 * kQuantityOne;
    onAccount.lines << l;
    s.sales.post(onAccount);
    QVERIFY(test::invariantProblems(env.db).isEmpty());
    const QString shots = QString::fromLocal8Bit(qgetenv("SM_SCREENSHOT_DIR"));

    ReportsPage page(s);
    page.resize(1000, 660);
    page.show();
    page.refresh();
    // It opens on the sales summary, already run.
    QCOMPARE(page.currentReport(), ReportId::SalesSummary);
    QVERIFY(page.view()->hasReport());
    QVERIFY(!page.view()->tables().isEmpty());
    snap(&page, "reports-sales-summary");
    // Each table shows all its rows; the view scrolls.
    for (QTableWidget *t : page.view()->tables())
        QVERIFY(t->height() >= t->verticalHeader()->length());
    // The week in a chart.
    child<QComboBox>(&page, "periodPreset")->setCurrentIndex(int(PeriodPreset::ThisWeek));
    QCOMPARE(child<QDateEdit>(&page, "from")->date(), presetPeriod(PeriodPreset::ThisWeek, today).from);
    QVERIFY(page.view()->hasReport());
    click(&page, "chartToggle");
    QVERIFY(page.view()->chartShown());
    QVERIFY(!page.view()->chartView()->isHidden());
    QVERIFY(!page.view()->chartView()->chart().isEmpty());
    snap(&page, "reports-chart");
    click(&page, "chartToggle");
    QVERIFY(!page.view()->chartShown());
    // Typing a date makes the period custom; Show runs it.
    child<QDateEdit>(&page, "from")->setDate(today.addDays(-20));
    QCOMPARE(child<QComboBox>(&page, "periodPreset")->currentData().toInt(), int(PeriodPreset::Custom));
    click(&page, "showReport");
    QVERIFY(page.view()->report().subtitle.contains(toStoredDate(today.addDays(-20))));

    // Every report opens; the statements wait until it is said whose.
    child<QComboBox>(&page, "periodPreset")->setCurrentIndex(int(PeriodPreset::ThisMonth));
    QStringList problems;
    for (const ReportInfo &info : reportList()) {
        page.chooseReport(info.id);
        QApplication::processEvents();
        const bool waits = info.required != NoFilter;
        if (page.view()->hasReport() == waits)
            problems << info.title + (waits ? QStringLiteral(": ran without its choice") : QStringLiteral(": didn't run"));
        if (!waits && page.view()->tables().size() != page.view()->report().tables.size())
            problems << info.title + QStringLiteral(": tables missing");
        if (child<QPushButton>(&page, "savePdf")->isEnabled() != !waits)
            problems << info.title + QStringLiteral(": Save PDF wrong");
    }
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QStringLiteral("; "))));
    page.chooseReport(ReportId::Profit);
    snap(&page, "reports-profit");
    page.chooseReport(ReportId::StockOnHand);
    QVERIFY(!child<QWidget>(&page, "stockBy")->isHidden());
    QVERIFY(child<QWidget>(&page, "from")->parentWidget()->isHidden());
    snap(&page, "reports-stock");

    // Dana's statement, once she is chosen.
    page.chooseReport(ReportId::CustomerStatement);
    QVERIFY(!page.view()->hasReport());
    auto *customer = child<QComboBox>(&page, "customer");
    QCOMPARE(customer->itemText(0), T("reportsPage.choose"));
    customer->setCurrentIndex(ui::indexOfData(customer, dana));
    QVERIFY(page.view()->hasReport());
    QVERIFY(page.view()->report().title.contains(QStringLiteral("Dana Builders")));
    snap(&page, "reports-customer-statement");

    // Saved as CSV and as PDF.
    QTemporaryDir dir;
    const QString csvPath = dir.filePath(QStringLiteral("statement.csv"));
    setCsvPathForTests(csvPath);
    click(&page, "saveCsv");
    setCsvPathForTests(QString());
    const QStringList csvLines = csv::readLines(csvPath);
    QVERIFY(!csvLines.isEmpty());
    QCOMPARE(csv::parseLine(csvLines.first()).first(), page.view()->report().title);
    const QString pdf = dir.filePath(QStringLiteral("statement.pdf"));
    ui::setPdfPathForTests(pdf);
    click(&page, "savePdf");
    ui::setPdfPathForTests(QString());
    QVERIFY(QFileInfo(pdf).size() > 1000);
    QVERIFY(child<QLabel>(&page, "message")->text().contains(QDir::toNativeSeparators(pdf)));

    // A report's pages as pictures: a wide one turns to landscape, and long ones run onto more pages.
    ReportOptions o;
    o.period = presetPeriod(PeriodPreset::Today, today);
    QList<QImage> pages = ui::reportImages(s, s.reports.build(ReportId::SalesSummary, o), 100);
    QCOMPARE(pages.size(), 1);
    QVERIFY(pages.first().height() > pages.first().width());
    pages = ui::reportImages(s, s.reports.build(ReportId::Receivables, o), 100);
    QVERIFY(!pages.isEmpty());
    QVERIFY(pages.first().width() > pages.first().height());
    o.grouping = Grouping::Day;
    o.period.from = today.addDays(-400);
    Report many = s.reports.build(ReportId::Takings, o);
    pages = ui::reportImages(s, many, 100);
    QVERIFY(pages.size() > 1);
    if (!shots.isEmpty()) {
        ui::reportImages(s, s.reports.build(ReportId::Profit, o), 100).first().save(
            QDir(shots).filePath(QStringLiteral("report-profit-page.png")));
        pages.first().save(QDir(shots).filePath(QStringLiteral("report-takings-page.png")));
    }

    // A purchase order, from the Orders tab.
    OrderInput order;
    order.supplierId = acme;
    order.orderDate = today;
    GoodsLineInput line;
    line.productId = nails;
    line.packs = 10 * kQuantityOne;
    line.packPrice = 250;
    order.lines << line;
    const qint64 orderId = s.purchases.createOrder(order);
    PurchasingPage purchasing(s);
    purchasing.show();
    auto *orders = purchasing.findChild<OrdersTab *>();
    QVERIFY(orders);
    orders->showOrder(orderId);
    const QString orderPdf = dir.filePath(QStringLiteral("order.pdf"));
    ui::setPdfPathForTests(orderPdf);
    click(orders, "savePdf");
    ui::setPdfPathForTests(QString());
    QVERIFY(QFileInfo(orderPdf).size() > 1000);
    if (!shots.isEmpty())
        ui::reportImages(s, s.reports.purchaseOrder(orderId), 100).first().save(
            QDir(shots).filePath(QStringLiteral("purchase-order.png")));
    // A new order isn't printed until it is saved.
    orders->newOrder();
    click(orders, "printOrder");
    QCOMPARE(child<QLabel>(orders, "message")->text(), T("orders.printSavedOnly"));

    // The admin's home: the figures, the last 30 days and what needs attention.
    Product low = s.products.product(nails);
    low.reorderLevel = 100 * kQuantityOne;
    s.products.save(low);
    HomePage home(s);
    home.resize(1000, 660);
    home.show();
    const Dashboard d = s.reports.dashboard();
    QCOMPARE(child<QLabel>(&home, "todayTotal")->text(), formatMoney(d.today.now, s.currencies.home()));
    QVERIFY(d.week.now > 0);
    QCOMPARE(child<QLabel>(&home, "weekTotal")->text(), formatMoney(d.week.now, s.currencies.home()));
    QCOMPARE(child<ui::ChartView>(&home, "lastDays")->chart().labels.size(), 30);
    QVERIFY(child<QLabel>(&home, "alerts")->text().contains(T("home.lowStock", 1)));
    snap(&home, "home-dashboard");
    QVERIFY(test::invariantProblems(env.db).isEmpty());
}

void TstScreens::backupScreens()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    s.backups.makeDailyBackup();
    QTemporaryDir usb;

    BackupTab tab(s);
    tab.resize(1150, 620);
    tab.show();
    tab.refresh();
    QCOMPARE(child<QTableWidget>(&tab, "backups")->rowCount(), 1);
    QCOMPARE(child<QTableWidget>(&tab, "backups")->item(0, 1)->text(), T("backupTab.kindDaily"));
    QCOMPARE(child<QLabel>(&tab, "dailyState")->text(),
             T("backupTab.lastDaily").arg(toStoredDate(env.clock.today())));
    QVERIFY(child<QWidget>(&tab, "cancelRestore")->parentWidget()->isHidden());
    // An empty database takes the demo data.
    QVERIFY(child<QPushButton>(&tab, "loadDemo")->isEnabled());
    QVERIFY(child<QLabel>(&tab, "demoState")->isHidden());

    // A copy to a folder; the dashboard's reminder goes.
    env.clock.advanceDays(8);
    HomePage home(s);
    home.show();
    home.refresh();
    QVERIFY(child<QLabel>(&home, "alerts")->text().contains(T("home.copyNever")));
    ui::setBackupPathsForTests(usb.path(), QString());
    click(&tab, "backUpTo");
    ui::setBackupPathsForTests(QString(), QString());
    const QStringList copies = QDir(usb.path()).entryList(QStringList() << QStringLiteral("sales-copy-*.db"));
    QCOMPARE(copies.size(), 1);
    QVERIFY(child<QLabel>(&tab, "message")->text().contains(copies.first()));
    QVERIFY(child<QLabel>(&tab, "copyState")->text().contains(toStoredDate(env.clock.today())));
    home.refresh();
    QVERIFY(!child<QLabel>(&home, "alerts")->text().contains(T("home.copyNever")));
    snap(&tab, "settings-backup");

    // Restoring: what the backup holds, then the password.
    const QString backup = QDir(usb.path()).filePath(copies.first());
    RestoreDialog dialog(s, backup, BackupService::check(backup));
    dialog.show();
    QCOMPARE(child<QLabel>(&dialog, "backupShop")->text(), QStringLiteral("Test shop"));
    QCOMPARE(child<QLabel>(&dialog, "backupProducts")->text(), QStringLiteral("0"));
    snap(&dialog, "restore-dialog");
    child<QLineEdit>(&dialog, "password")->setText(QStringLiteral("not it"));
    click(&dialog, "confirmRestore");
    QCOMPARE(child<QLabel>(&dialog, "message")->text(), T("backup.wrongPassword"));
    QVERIFY(dialog.result() != QDialog::Accepted);
    QVERIFY(!s.backups.hasStagedRestore());
    child<QLineEdit>(&dialog, "password")->setText(QString::fromLatin1(test::Env::kAdminPassword));
    click(&dialog, "confirmRestore");
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QVERIFY(s.backups.hasStagedRestore());
    tab.refresh();
    QVERIFY(!child<QWidget>(&tab, "cancelRestore")->parentWidget()->isHidden());
    click(&tab, "cancelRestore");
    QVERIFY(!s.backups.hasStagedRestore());
    QVERIFY(child<QWidget>(&tab, "cancelRestore")->parentWidget()->isHidden());

    // A file that fails the checks offers no password.
    const QString junk = usb.filePath(QStringLiteral("junk.db"));
    QFile file(junk);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("junk");
    file.close();
    RestoreDialog refused(s, junk, BackupService::check(junk));
    refused.show();
    QVERIFY(!refused.findChild<QLineEdit *>(QStringLiteral("password")));
    QVERIFY(child<QLabel>(&refused, "message")->text().contains(T("backup.notOurs")));
    snap(&refused, "restore-refused");

    // The demo data, after a question.
    m_dialogTexts.clear();
    click(&tab, "loadDemo");
    QCOMPARE(m_dialogTexts, QStringList() << T("backupTab.demoConfirm"));
    QVERIFY(child<QLabel>(&tab, "message")->text().contains(QString::fromLatin1(DemoData::kClerkPassword)));
    QVERIFY(!child<QPushButton>(&tab, "loadDemo")->isEnabled());
    QVERIFY(!child<QLabel>(&tab, "demoState")->isHidden());
    QVERIFY(test::invariantProblems(env.db).isEmpty());
    home.refresh();
    snap(&home, "home-demo");
}

void TstScreens::auditScreens()
{
    test::Env env;
    env.setUpShop();
    Services &s = env.services();
    env.addClerk();
    Customer c;
    c.name = QStringLiteral("Ann Lee");
    s.customers.save(c);
    c.name = QStringLiteral("Bob Stone");
    const qint64 bob = s.customers.save(c);

    AuditTab tab(s);
    tab.resize(1150, 620);
    tab.show();
    tab.refresh();
    auto *table = child<QTableWidget>(&tab, "auditLog");
    const int all = table->rowCount();
    QVERIFY(all >= 4);
    QCOMPARE(table->item(0, 2)->text(), AuditLog::actionName(QStringLiteral("customerAdded")));
    QCOMPARE(child<QLabel>(&tab, "auditCount")->text(), T("auditTab.count", all));
    snap(&tab, "settings-audit");

    // By action, and by words in the details.
    auto *action = child<QComboBox>(&tab, "actionFilter");
    action->setCurrentIndex(action->findData(QStringLiteral("customerAdded")));
    click(&tab, "showAudit");
    QCOMPARE(table->rowCount(), 2);
    child<QLineEdit>(&tab, "search")->setText(T("auditDetails.customer").arg(bob));
    click(&tab, "showAudit");
    QCOMPARE(table->rowCount(), 1);
    // By user.
    action->setCurrentIndex(0);
    child<QLineEdit>(&tab, "search")->clear();
    auto *user = child<QComboBox>(&tab, "userFilter");
    QVERIFY(user->findData(QStringLiteral("clerk")) > 0);
    user->setCurrentIndex(user->findData(QStringLiteral("clerk")));
    click(&tab, "showAudit");
    QCOMPARE(table->rowCount(), 0);
    user->setCurrentIndex(user->findData(QStringLiteral("admin")));
    click(&tab, "showAudit");
    QVERIFY(table->rowCount() > 0);
    // Days with nothing.
    child<QDateEdit>(&tab, "to")->setDate(env.clock.today().addDays(-1));
    click(&tab, "showAudit");
    QCOMPARE(table->rowCount(), 0);
}

void TstScreens::tableSorting()
{
    // NFR-12: a click on a heading sorts by that column, up and then down; text ignores capitals and reads the numbers
    // in it as numbers; amounts and quantities sort by size; empty cells and totals stay last either way; the order
    // holds when the table is filled again.
    QTableWidget table;
    ui::setUpTable(&table, {QStringLiteral("Name"), QStringLiteral("Amount"), QStringLiteral("Quantity")});
    const auto fill = [&table](const QList<QStringList> &rows) {
        table.setRowCount(rows.size());
        for (int r = 0; r < rows.size(); ++r) {
            for (int c = 0; c < rows.at(r).size(); ++c)
                ui::setCell(&table, r, c, rows.at(r).at(c), c > 0);
        }
    };
    const auto column = [&table](int c) {
        QStringList texts;
        for (int r = 0; r < table.rowCount(); ++r)
            texts << table.item(r, c)->text();
        return texts;
    };
    fill({{QStringLiteral("item 10"), QStringLiteral("1,500.00"), QStringLiteral("12.5 kg")},
          {QStringLiteral("Item 9"), QStringLiteral("200.00"), QStringLiteral("3 kg")},
          {QStringLiteral("apple"), QStringLiteral("-3.50"), QString()},
          {QString(), QString(), QStringLiteral("0.5 kg")},
          {QStringLiteral("Banana"), QStringLiteral("$ 75.25"), QStringLiteral("100 kg")}});
    QCOMPARE(ui::sortColumn(&table), -1); // as filled, until a heading is clicked

    ui::sortBy(&table, 0, false);
    QCOMPARE(column(0), QStringList({QStringLiteral("apple"), QStringLiteral("Banana"), QStringLiteral("Item 9"),
                                     QStringLiteral("item 10"), QString()}));
    ui::sortBy(&table, 0, true);
    QCOMPARE(column(0), QStringList({QStringLiteral("item 10"), QStringLiteral("Item 9"), QStringLiteral("Banana"),
                                     QStringLiteral("apple"), QString()}));
    ui::sortBy(&table, 1, false);
    QCOMPARE(column(1), QStringList({QStringLiteral("-3.50"), QStringLiteral("$ 75.25"), QStringLiteral("200.00"),
                                     QStringLiteral("1,500.00"), QString()}));
    ui::sortBy(&table, 2, true);
    QCOMPARE(column(2), QStringList({QStringLiteral("100 kg"), QStringLiteral("12.5 kg"), QStringLiteral("3 kg"),
                                     QStringLiteral("0.5 kg"), QString()}));
    // Words before a number make a name, not an amount: they sort as text, the number in number order.
    fill({{QStringLiteral("Juice 300")}, {QStringLiteral("Cola 500")}, {QStringLiteral("Cola 1500")}});
    ui::sortBy(&table, 0, false);
    QCOMPARE(column(0),
             QStringList({QStringLiteral("Cola 500"), QStringLiteral("Cola 1500"), QStringLiteral("Juice 300")}));
    fill({{QStringLiteral("item 10"), QStringLiteral("1,500.00"), QStringLiteral("12.5 kg")},
          {QStringLiteral("Item 9"), QStringLiteral("200.00"), QStringLiteral("3 kg")},
          {QStringLiteral("apple"), QStringLiteral("-3.50"), QString()},
          {QString(), QString(), QStringLiteral("0.5 kg")},
          {QStringLiteral("Banana"), QStringLiteral("$ 75.25"), QStringLiteral("100 kg")}});

    // A click on another heading sorts up; a second click on it, down.
    QHeaderView *header = table.horizontalHeader();
    emit header->sectionClicked(1);
    QCOMPARE(ui::sortColumn(&table), 1);
    QVERIFY(!ui::sortDescending(&table));
    QCOMPARE(column(1).first(), QStringLiteral("-3.50"));
    emit header->sectionClicked(1);
    QVERIFY(ui::sortDescending(&table));
    QCOMPARE(column(1).first(), QStringLiteral("1,500.00"));
    QCOMPARE(header->sortIndicatorSection(), 1);
    QCOMPARE(header->sortIndicatorOrder(), Qt::DescendingOrder);

    // Filled again, the table sorts itself once the event loop runs.
    fill({{QStringLiteral("a"), QStringLiteral("5.00"), QString()},
          {QStringLiteral("b"), QStringLiteral("50.00"), QString()},
          {QStringLiteral("c"), QStringLiteral("0.50"), QString()}});
    QApplication::processEvents();
    QCOMPARE(column(0), QStringList({QStringLiteral("b"), QStringLiteral("a"), QStringLiteral("c")}));

    // A cell can sort by a value of its own, such as an amount in another currency by its home value.
    ui::setSortValue(&table, 0, 1, 100);
    ui::setSortValue(&table, 1, 1, 300);
    ui::setSortValue(&table, 2, 1, 200);
    ui::sortBy(&table, 1, false);
    QCOMPARE(column(0), QStringList({QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("a")}));

    // A totals row stays last both ways.
    table.setRowCount(4);
    ui::setCell(&table, 3, 0, QStringLiteral("Total"));
    ui::setCell(&table, 3, 1, QStringLiteral("55.50"), true);
    ui::pinRow(&table, 3);
    for (const bool descending : {false, true}) {
        ui::sortBy(&table, 0, descending);
        QCOMPARE(column(0).last(), QStringLiteral("Total"));
    }

    // A list cut short asks its page to fetch the rows again in the new order, which listOrder() names.
    QTableWidget capped;
    ui::setUpTable(&capped, {QStringLiteral("Number"), QStringLiteral("Customer")});
    int reloads = 0;
    ui::setSortReload(&capped, [&reloads]() { ++reloads; });
    ui::sortBy(&capped, 1, false);
    QCOMPARE(reloads, 0); // everything is shown: sorted here
    ui::setCutShort(&capped, true);
    ui::sortBy(&capped, 1, true);
    QCOMPARE(reloads, 1);
    const ListOrder order = ui::listOrder(&capped, {QStringLiteral("number"), QStringLiteral("customer")});
    QCOMPARE(order.key, QStringLiteral("customer"));
    QVERIFY(order.descending);
    ui::sortBy(&table, 1, false);
    QVERIFY(ui::listOrder(&table, {QStringLiteral("name")}).key.isEmpty()); // no key for the amount column

    // A table that keeps its order doesn't sort.
    QTableWidget kept;
    ui::setUpTable(&kept, {QStringLiteral("Line")});
    ui::keepOrder(&kept);
    kept.setRowCount(2);
    ui::setCell(&kept, 0, 0, QStringLiteral("b"));
    ui::setCell(&kept, 1, 0, QStringLiteral("a"));
    emit kept.horizontalHeader()->sectionClicked(0);
    QApplication::processEvents();
    QCOMPARE(ui::sortColumn(&kept), -1);
    QCOMPARE(kept.item(0, 0)->text(), QStringLiteral("b"));

    // On a page: the Sales list by its total, both ways, with the demo's sales.
    test::Env env;
    env.setUpShop();
    DemoData::load(env.services());
    MainWindow window(env.services());
    window.show();
    window.showPage(MainWindow::Page::Sales);
    QApplication::processEvents();
    auto *sales = child<QTableWidget>(window.page(MainWindow::Page::Sales), "sales");
    QVERIFY(sales->rowCount() > 100);
    int totalColumn = -1;
    for (int c = 0; c < sales->columnCount(); ++c) {
        if (sales->horizontalHeaderItem(c)->text() == T("salesList.total"))
            totalColumn = c;
    }
    QVERIFY(totalColumn >= 0);
    for (const bool descending : {false, true}) {
        ui::sortBy(sales, totalColumn, descending);
        QApplication::processEvents();
        qint64 before = descending ? std::numeric_limits<qint64>::max() : std::numeric_limits<qint64>::min();
        for (int r = 0; r < sales->rowCount(); ++r) {
            qint64 total = 0;
            QVERIFY(parseAmount(sales->item(r, totalColumn)->text().remove(QLatin1Char(',')), 2, &total));
            QVERIFY2(descending ? total <= before : total >= before, qPrintable(QStringLiteral("row %1").arg(r)));
            before = total;
        }
    }
    // Shown again, the page fills its list again in the same order.
    window.showPage(MainWindow::Page::Home);
    window.showPage(MainWindow::Page::Sales);
    QApplication::processEvents();
    QCOMPARE(ui::sortColumn(sales), totalColumn);
    QVERIFY(ui::sortDescending(sales));
}

void TstScreens::longListsOpenQuickly()
{
    // A page refreshes its lists each time it is shown. Filling a list in a table on screen once measured every row
    // again for each cell set, so with the demo's two months of trading the Sales page took 35 seconds to open.
    test::Env env;
    env.setUpShop();
    DemoData::load(env.services());
    MainWindow window(env.services());
    window.show();
    QApplication::processEvents();
    for (const MainWindow::Page page : window.pageOrder()) {
        QElapsedTimer timer;
        timer.start();
        window.showPage(page);
        QApplication::processEvents();
        QVERIFY2(timer.elapsed() < 2000,
                 qPrintable(QStringLiteral("page %1 took %2 ms").arg(int(page)).arg(timer.elapsed())));
    }
    window.showPage(MainWindow::Page::Sales);
    QApplication::processEvents();
    auto *sales = child<QTableWidget>(window.page(MainWindow::Page::Sales), "sales");
    QVERIFY(sales->rowCount() > 100); // the last 30 days
    // The columns still fit what they hold, measured once the list is filled.
    for (int c = 0; c < sales->columnCount(); ++c) {
        if (c == 2) // the customer's name takes the room left
            continue;
        const int width = sales->columnWidth(c);
        QVERIFY(width > 0);
        sales->resizeColumnToContents(c);
        QCOMPARE(sales->columnWidth(c), width);
    }
}

int main(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // The offscreen platform has no fonts of its own; with Windows' fonts, text and the screens' sizes are real.
    const QString windows = qEnvironmentVariable("WINDIR");
    if (qEnvironmentVariableIsEmpty("QT_QPA_FONTDIR") && !windows.isEmpty())
        qputenv("QT_QPA_FONTDIR", QDir(windows).filePath(QStringLiteral("Fonts")).toLocal8Bit());
    QApplication app(argc, argv);
    TstScreens test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_screens.moc"

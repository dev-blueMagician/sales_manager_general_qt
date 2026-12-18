# smapp: the screens and dialogs (section 16). A static library, so the screen tests can open every one of them.

TEMPLATE = lib
CONFIG += staticlib
TARGET = smapp
QT += widgets sql printsupport svg

include($$SM_ROOT/common.pri)
include($$SM_ROOT/src/core/use_core.pri)

DESTDIR = $$SM_LIB_DIR
INCLUDEPATH += $$PWD

HEADERS += \
    theme.h \
    uihelpers.h \
    accountchooser.h \
    inputhelper.h \
    startupdialogs.h \
    accountdialogs.h \
    homepage.h \
    settingspage.h \
    backuptabs.h \
    currenciestab.h \
    moneytab.h \
    liststab.h \
    productspage.h \
    productpicker.h \
    stocktabs.h \
    countstab.h \
    goodslines.h \
    supplierspage.h \
    purchasingpage.h \
    payablestabs.h \
    printing.h \
    approvaldialog.h \
    billdialog.h \
    customerspage.h \
    sellpage.h \
    salespage.h \
    labelstab.h \
    sellingtab.h \
    customermoneytabs.h \
    deliverytabs.h \
    ruleedits.h \
    consignmentpage.h \
    eshopspage.h \
    moneypage.h \
    chartview.h \
    reportview.h \
    reportspage.h \
    mainwindow.h \
    application.h

SOURCES += \
    theme.cpp \
    uihelpers.cpp \
    accountchooser.cpp \
    inputhelper.cpp \
    startupdialogs.cpp \
    accountdialogs.cpp \
    homepage.cpp \
    settingspage.cpp \
    backuptabs.cpp \
    currenciestab.cpp \
    moneytab.cpp \
    liststab.cpp \
    productspage.cpp \
    productpicker.cpp \
    stocktabs.cpp \
    countstab.cpp \
    goodslines.cpp \
    supplierspage.cpp \
    purchasingpage.cpp \
    payablestabs.cpp \
    printing.cpp \
    approvaldialog.cpp \
    billdialog.cpp \
    customerspage.cpp \
    sellpage.cpp \
    salespage.cpp \
    labelstab.cpp \
    sellingtab.cpp \
    customermoneytabs.cpp \
    deliverytabs.cpp \
    ruleedits.cpp \
    consignmentpage.cpp \
    eshopspage.cpp \
    moneypage.cpp \
    dayclosetab.cpp \
    chartview.cpp \
    reportview.cpp \
    reportspage.cpp \
    mainwindow.cpp \
    application.cpp

RESOURCES += theme.qrc

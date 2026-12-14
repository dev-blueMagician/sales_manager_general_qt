# smcore: every rule, check, conversion and audit entry, with no screens (section 16). The tests and the key
# generator use it on its own.

TEMPLATE = lib
CONFIG += staticlib
TARGET = smcore
QT = core sql

include($$SM_ROOT/common.pri)

DESTDIR = $$SM_LIB_DIR
INCLUDEPATH += $$PWD $$SM_ROOT/3rdparty/monocypher

HEADERS += \
    approvals.h \
    customers.h \
    customerreturns.h \
    sales.h \
    printsettings.h \
    error.h \
    texts.h \
    money.h \
    quantity.h \
    clock.h \
    datadir.h \
    settings.h \
    audit.h \
    accounts.h \
    currencies.h \
    licenceservice.h \
    shop.h \
    docnumbers.h \
    listorder.h \
    barcodes.h \
    moneyaccounts.h \
    lists.h \
    products.h \
    csv.h \
    stock.h \
    damage.h \
    counts.h \
    productimport.h \
    suppliers.h \
    payables.h \
    purchases.h \
    supplierreturns.h \
    bookslock.h \
    customerpayments.h \
    expenses.h \
    transfers.h \
    dayclose.h \
    payout.h \
    eshops.h \
    consignment.h \
    deliveries.h \
    reports.h \
    datachecks.h \
    backup.h \
    demodata.h \
    services.h \
    db/database.h \
    db/migrations.h \
    licence/crypto.h \
    licence/machinecode.h \
    licence/licence.h \
    licence/vendorkey.h \
    licence/issuelog.h \
    licence/vendorpublickey.h

SOURCES += \
    approvals.cpp \
    customers.cpp \
    customerreturns.cpp \
    sales.cpp \
    printsettings.cpp \
    texts.cpp \
    money.cpp \
    quantity.cpp \
    clock.cpp \
    datadir.cpp \
    settings.cpp \
    audit.cpp \
    accounts.cpp \
    currencies.cpp \
    licenceservice.cpp \
    shop.cpp \
    docnumbers.cpp \
    listorder.cpp \
    barcodes.cpp \
    moneyaccounts.cpp \
    lists.cpp \
    products.cpp \
    csv.cpp \
    stock.cpp \
    damage.cpp \
    counts.cpp \
    productimport.cpp \
    suppliers.cpp \
    payables.cpp \
    purchases.cpp \
    supplierreturns.cpp \
    bookslock.cpp \
    customerpayments.cpp \
    expenses.cpp \
    transfers.cpp \
    dayclose.cpp \
    payout.cpp \
    eshops.cpp \
    consignment.cpp \
    deliveries.cpp \
    reports.cpp \
    reportsales.cpp \
    reportstock.cpp \
    reportmoney.cpp \
    datachecks.cpp \
    backup.cpp \
    demodata.cpp \
    services.cpp \
    db/database.cpp \
    db/migrations.cpp \
    licence/crypto.cpp \
    licence/machinecode.cpp \
    licence/licence.cpp \
    licence/vendorkey.cpp \
    licence/issuelog.cpp \
    $$SM_ROOT/3rdparty/monocypher/monocypher.c \
    $$SM_ROOT/3rdparty/monocypher/monocypher-ed25519.c

RESOURCES += texts.qrc

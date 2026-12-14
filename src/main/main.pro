# SalesManager.exe

TEMPLATE = app
TARGET = SalesManager
CONFIG += windows

include($$SM_ROOT/common.pri)
include($$SM_ROOT/src/app/use_app.pri)
include($$SM_ROOT/src/core/use_core.pri)

DESTDIR = $$SM_BIN_DIR
SOURCES += main.cpp

RC_ICONS = $$SM_ROOT/resources/icons/app.ico
QMAKE_TARGET_PRODUCT = "Sales Manager"
QMAKE_TARGET_DESCRIPTION = "Sales Manager"
VERSION = $$SM_VERSION

include($$SM_ROOT/qtconf.pri)

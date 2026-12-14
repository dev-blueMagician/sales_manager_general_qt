# SalesKeygen.exe: the vendor's licence key and reset code generator (FR-L5). Never shipped to shops.

TEMPLATE = app
TARGET = SalesKeygen
QT += widgets
CONFIG += windows

include($$SM_ROOT/common.pri)
include($$SM_ROOT/src/core/use_core.pri)

DESTDIR = $$SM_BIN_DIR

HEADERS += keygenwindow.h keygencli.h
SOURCES += main.cpp keygenwindow.cpp keygencli.cpp

exists($$SM_ROOT/resources/icons/keygen.ico): RC_ICONS = $$SM_ROOT/resources/icons/keygen.ico
QMAKE_TARGET_PRODUCT = "Sales Manager key generator"
QMAKE_TARGET_DESCRIPTION = "Sales Manager key generator (vendor only)"
VERSION = $$SM_VERSION

include($$SM_ROOT/qtconf.pri)

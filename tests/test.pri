# Shared settings for the test programs. A test that opens screens sets SM_TEST_USES_APP = 1 before including this.

TEMPLATE = app
QT += testlib sql
CONFIG += console
CONFIG -= app_bundle

include($$SM_ROOT/common.pri)
equals(SM_TEST_USES_APP, 1): include($$SM_ROOT/src/app/use_app.pri)
include($$SM_ROOT/src/core/use_core.pri)

INCLUDEPATH += $$SM_ROOT/tests/support
HEADERS += $$SM_ROOT/tests/support/testsupport.h
SOURCES += $$SM_ROOT/tests/support/testsupport.cpp
DEFINES += SM_SOURCE_ROOT=\\\"$$SM_ROOT\\\"

# Our own check target: qmake's testcase target starts the test through a shell script that mingw32-make can't run
# here. The Qt DLLs come from PATH, and the plugins from the qt.conf that qtconf.pri writes.
check.depends = first
check.commands = $$shell_path($$OUT_PWD/$${TARGET}.exe) $(TESTARGS)
QMAKE_EXTRA_TARGETS += check

include($$SM_ROOT/qtconf.pri)

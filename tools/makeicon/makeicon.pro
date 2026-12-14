# makeicon: turns an SVG logo into a Windows .ico holding every size Explorer and the taskbar use. Not part of the
# main build; build and run it by hand after changing logo.svg or keygen.svg (see main.cpp).

TEMPLATE = app
TARGET = makeicon
QT += gui svg
CONFIG += console c++11 release
CONFIG -= app_bundle debug debug_and_release
SOURCES += main.cpp
include(../../qtconf.pri)

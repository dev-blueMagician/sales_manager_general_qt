# Settings every project in the tree shares.

CONFIG += c++11 warn_on release
CONFIG -= debug debug_and_release debug_and_release_target

SM_VERSION = 1.0.0
DEFINES += QT_DEPRECATED_WARNINGS SM_VERSION=\\\"$$SM_VERSION\\\"

SM_LIB_DIR = $$SM_BUILD/lib
SM_BIN_DIR = $$SM_BUILD/bin

# Include in a project that links smapp, before use_core.pri, so smapp comes first on the link line.

QT += widgets printsupport svg
INCLUDEPATH += $$SM_ROOT/src/app
LIBS += -L$$SM_LIB_DIR -lsmapp
PRE_TARGETDEPS += $$SM_LIB_DIR/libsmapp.a

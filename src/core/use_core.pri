# Include in a project that links smcore. Include use_app.pri first if the project also links smapp, so the
# libraries are linked in the right order.

QT += sql
INCLUDEPATH += $$SM_ROOT/src/core $$SM_ROOT/3rdparty/monocypher
LIBS += -L$$SM_LIB_DIR -lsmcore -lbcrypt
PRE_TARGETDEPS += $$SM_LIB_DIR/libsmcore.a

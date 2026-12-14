# Development builds only. This PC's Qt5Core.dll has the path of the machine Qt was built on compiled in, so a
# program started from the build folder can't find Qt's plugins (the platform plugin and the SQLite driver) and
# hangs on an error box. A qt.conf beside each program points Qt at the real install. The release doesn't need
# this: windeployqt copies the plugins next to the program, and tools/package.ps1 writes its own qt.conf.
#
# Include this after DESTDIR is set.

isEmpty(DESTDIR): SM_QTCONF_DIR = $$OUT_PWD
else: SM_QTCONF_DIR = $$DESTDIR
SM_QTCONF_LINES = "[Paths]" "Prefix=$$[QT_INSTALL_PREFIX]"
!mkpath($$SM_QTCONF_DIR): error("Can't create $$SM_QTCONF_DIR")
!write_file($$SM_QTCONF_DIR/qt.conf, SM_QTCONF_LINES): error("Can't write $$SM_QTCONF_DIR/qt.conf")

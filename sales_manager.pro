# Sales Manager: the whole tree. Build it in build/ (see README.md):
#   mkdir -p build && cd build && qmake ../sales_manager.pro && mingw32-make -j8 && mingw32-make check

TEMPLATE = subdirs

SUBDIRS = core app main keygen tests

core.subdir = src/core

app.subdir = src/app
app.depends = core

main.subdir = src/main
main.depends = core app

keygen.subdir = keygen
keygen.depends = core

tests.subdir = tests
tests.depends = core app

OTHER_FILES += README.md CLAUDE.md docs/REQUIREMENTS.md docs/UI-DESIGN.md

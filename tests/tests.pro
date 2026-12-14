# The QtTest programs (NFR-10). `mingw32-make check` runs them all; add TESTARGS="-o result.txt,txt" to write each
# program's results to result.txt in its build folder.

TEMPLATE = subdirs

SUBDIRS = \
    tst_money \
    tst_licence \
    tst_database \
    tst_account \
    tst_setup \
    tst_products \
    tst_stock \
    tst_buying \
    tst_selling \
    tst_finance \
    tst_options \
    tst_reports \
    tst_backup \
    tst_sorting \
    tst_speed \
    tst_texts \
    tst_screens

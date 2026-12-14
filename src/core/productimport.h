#ifndef SM_PRODUCTIMPORT_H
#define SM_PRODUCTIMPORT_H

#include <QString>
#include <QStringList>

namespace sm {

class AccountService;
class CurrencyService;
class ListService;
class ProductService;
class StockService;
class Database;
class Clock;

struct ImportResult
{
    int products = 0;      // products the file adds
    int withStock = 0;     // of which with opening stock
    QStringList problems;  // one line per problem; nothing is saved while there are any
    bool ok() const { return problems.isEmpty(); }
};

// Importing products and opening stock from a CSV file (FR-G16). Excel files are saved as CSV first. Commas or
// semicolons separate the columns; with semicolons, a decimal comma is read too. One row per product; the columns
// are found by their names in the header row, in any order: code, name, category ("Tools > Hand tools"), brand,
// unit (name or short form), selling price, cost price, barcode, reorder level, reorder quantity, opening quantity.
// Only the name and the unit are needed. Missing categories, brands and units are added; opening quantities become
// opening stock in the Shop location at the cost price.
class ProductImport
{
public:
    ProductImport(Database &db, AccountService &accounts, CurrencyService &currencies, ListService &lists,
                  ProductService &products, StockService &stock, const Clock &clock);

    // The header row of a template file, in the text file's language.
    static QStringList headers();
    void writeTemplate(const QString &path) const;

    // Reads and checks a file without changing anything. Throws Error if it can't be read.
    ImportResult check(const QString &path) const;
    // Checks, then imports everything in one step, or nothing. Admins only. Throws Error.
    ImportResult import(const QString &path);

private:
    ImportResult run(const QString &path, bool save);

    Database &m_db;
    AccountService &m_accounts;
    CurrencyService &m_currencies;
    ListService &m_lists;
    ProductService &m_products;
    StockService &m_stock;
    const Clock &m_clock;
};

} // namespace sm

#endif

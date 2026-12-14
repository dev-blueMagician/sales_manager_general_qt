#include "productimport.h"

#include "accounts.h"
#include "barcodes.h"
#include "clock.h"
#include "csv.h"
#include "currencies.h"
#include "db/database.h"
#include "error.h"
#include "lists.h"
#include "money.h"
#include "products.h"
#include "quantity.h"
#include "stock.h"
#include "texts.h"

#include <QHash>
#include <QSet>
#include <QVector>

namespace sm {

namespace {

enum Column { Code, Name, CategoryCol, Brand, UnitCol, Selling, Cost, Barcode, ReorderLevel, ReorderQuantity, Opening };
const int kColumnCount = 11;

const char *const kColumnKeys[] = {
    SM_TEXT_KEY("import.columns.code"),          SM_TEXT_KEY("import.columns.name"),
    SM_TEXT_KEY("import.columns.category"),      SM_TEXT_KEY("import.columns.brand"),
    SM_TEXT_KEY("import.columns.unit"),          SM_TEXT_KEY("import.columns.sellingPrice"),
    SM_TEXT_KEY("import.columns.costPrice"),     SM_TEXT_KEY("import.columns.barcode"),
    SM_TEXT_KEY("import.columns.reorderLevel"),  SM_TEXT_KEY("import.columns.reorderQuantity"),
    SM_TEXT_KEY("import.columns.openingQuantity")};

// The names a column is known by: the text file's, and the plain English codes, so a file made in one language
// still reads in another.
const char *const kColumnCodes[] = {"code", "name", "category", "brand", "unit", "selling price", "cost price",
                                    "barcode", "reorder level", "reorder quantity", "opening quantity"};

QString normaliseHeader(const QString &h)
{
    return h.simplified().toLower();
}

// A number as written in the file: spaces dropped and, with semicolon-separated files, a decimal comma read.
QString normaliseNumber(QString text, QChar separator)
{
    text = text.trimmed();
    text.remove(QLatin1Char(' '));
    text.remove(QChar(0x00A0));
    if (separator == QLatin1Char(';'))
        text.replace(QLatin1Char(','), QLatin1Char('.'));
    else if (text.contains(QLatin1Char(',')))
        return QStringLiteral("x"); // a comma inside a comma-separated file can't be a number
    return text;
}

struct Row
{
    int line = 0;
    QStringList fields;
    QString get(Column c, const QVector<int> &map) const
    {
        const int i = map.at(c);
        return i >= 0 && i < fields.size() ? fields.at(i).trimmed() : QString();
    }
};

} // namespace

ProductImport::ProductImport(Database &db, AccountService &accounts, CurrencyService &currencies, ListService &lists,
                             ProductService &products, StockService &stock, const Clock &clock)
    : m_db(db)
    , m_accounts(accounts)
    , m_currencies(currencies)
    , m_lists(lists)
    , m_products(products)
    , m_stock(stock)
    , m_clock(clock)
{
}

QStringList ProductImport::headers()
{
    QStringList list;
    for (const char *key : kColumnKeys)
        list << T(key);
    return list;
}

void ProductImport::writeTemplate(const QString &path) const
{
    csv::writeFile(path, {headers()});
}

ImportResult ProductImport::check(const QString &path) const
{
    return const_cast<ProductImport *>(this)->run(path, false);
}

ImportResult ProductImport::import(const QString &path)
{
    m_accounts.requireAdmin();
    return run(path, true);
}

ImportResult ProductImport::run(const QString &path, bool save)
{
    ImportResult result;
    const QStringList lines = csv::readLines(path);
    if (lines.isEmpty() || lines.first().trimmed().isEmpty()) {
        result.problems << T("import.empty");
        return result;
    }
    const QChar separator = csv::detectSeparator(lines.first());

    // Find each column by its header.
    QVector<int> map(kColumnCount, -1);
    const QStringList header = csv::parseLine(lines.first(), separator);
    for (int i = 0; i < header.size(); ++i) {
        const QString h = normaliseHeader(header.at(i));
        for (int c = 0; c < kColumnCount; ++c) {
            if (h == normaliseHeader(T(kColumnKeys[c])) || h == QLatin1String(kColumnCodes[c]))
                map[c] = i;
        }
    }
    if (map.at(Name) < 0 || map.at(UnitCol) < 0) {
        result.problems << T("import.columnsMissing").arg(T(kColumnKeys[Name]), T(kColumnKeys[UnitCol]));
        return result;
    }

    QList<Row> rows;
    for (int i = 1; i < lines.size(); ++i) {
        if (lines.at(i).trimmed().isEmpty())
            continue;
        Row r;
        r.line = i + 1;
        r.fields = csv::parseLine(lines.at(i), separator);
        rows.append(r);
    }
    if (rows.isEmpty()) {
        result.problems << T("import.noRows");
        return result;
    }

    const Currency home = m_currencies.home();
    auto problem = [&result](int line, const QString &message) {
        result.problems << T("import.line").arg(line).arg(message);
    };

    // Units: existing ones by name or short form; new ones get 3 decimals if any quantity for them has decimals.
    QHash<QString, Unit> units;
    for (const Unit &u : m_lists.units()) {
        units.insert(u.name.toLower(), u);
        units.insert(u.symbol.toLower(), u);
    }
    QHash<QString, int> newUnitDecimals;
    for (const Row &r : rows) {
        const QString unit = r.get(UnitCol, map).toLower();
        if (unit.isEmpty() || units.contains(unit))
            continue;
        int decimals = newUnitDecimals.value(unit, 0);
        for (Column c : {ReorderLevel, ReorderQuantity, Opening}) {
            if (normaliseNumber(r.get(c, map), separator).contains(QLatin1Char('.')))
                decimals = 3;
        }
        newUnitDecimals.insert(unit, decimals);
    }

    QHash<QString, qint64> categories; // path, lower case -> id
    for (const Category &c : m_lists.categories())
        categories.insert(c.path.toLower(), c.id);
    QHash<QString, qint64> brands;
    for (const ListItem &b : m_lists.items(ListKind::Brand))
        brands.insert(b.name.toLower(), b.id);

    struct Planned
    {
        int line;
        Product product;
        QString unitKey;
        QString category;
        QString brand;
        qint64 opening = 0;
    };
    QList<Planned> planned;
    QSet<QString> codes;
    QSet<QString> barcodes;
    QString nextCode = m_products.nextCode();
    qint64 nextNumber = nextCode.toLongLong();

    for (const Row &r : rows) {
        Planned p;
        p.line = r.line;
        p.product.name = r.get(Name, map).simplified();
        if (p.product.name.isEmpty())
            problem(r.line, T("products.nameMissing"));
        QString code = r.get(Code, map);
        if (code.isEmpty()) {
            do {
                code = QString::number(nextNumber++);
            } while (codes.contains(code.toLower()) || m_products.idForCode(code) != 0);
        }
        if (codes.contains(code.toLower()) || m_products.idForCode(code) != 0)
            problem(r.line, T("products.codeTaken").arg(code));
        codes.insert(code.toLower());
        p.product.code = code;

        p.unitKey = r.get(UnitCol, map).toLower();
        int decimals = 0;
        if (p.unitKey.isEmpty())
            problem(r.line, T("products.unitMissing"));
        else
            decimals = units.contains(p.unitKey) ? units.value(p.unitKey).decimals : newUnitDecimals.value(p.unitKey);

        const QString selling = normaliseNumber(r.get(Selling, map), separator);
        if (!selling.isEmpty() && !parseAmount(selling, home.decimals, &p.product.sellingPrice))
            problem(r.line, T("import.badPrice").arg(r.get(Selling, map)));
        const QString cost = normaliseNumber(r.get(Cost, map), separator);
        if (!cost.isEmpty() && !parseAmount(cost, home.decimals, &p.product.costPrice))
            problem(r.line, T("import.badPrice").arg(r.get(Cost, map)));

        auto quantity = [&](Column c, qint64 *out) {
            const QString text = normaliseNumber(r.get(c, map), separator);
            if (text.isEmpty())
                return;
            if (!parseQuantity(text, decimals, out))
                problem(r.line, T("import.badQuantity").arg(r.get(c, map)));
        };
        p.product.reorderLevel = -1;
        p.product.reorderQuantity = -1;
        quantity(ReorderLevel, &p.product.reorderLevel);
        quantity(ReorderQuantity, &p.product.reorderQuantity);
        quantity(Opening, &p.opening);

        const QString barcodeText = r.get(Barcode, map);
        if (!barcodeText.isEmpty()) {
            QString clean;
            const char *why = nullptr;
            if (!barcode::clean(barcodeText, &clean, &why))
                problem(r.line, T(why));
            else if (barcodes.contains(clean) || m_products.idForBarcode(clean) != 0)
                problem(r.line, T("import.barcodeTaken").arg(clean));
            else {
                barcodes.insert(clean);
                p.product.barcodes << clean;
            }
        }
        p.category = r.get(CategoryCol, map);
        const QStringList parts = p.category.split(QLatin1Char('>'), QString::SkipEmptyParts);
        if (parts.size() > 2)
            problem(r.line, T("lists.twoLevels"));
        p.brand = r.get(Brand, map).simplified();
        planned.append(p);
    }

    result.products = planned.size();
    for (const Planned &p : planned) {
        if (p.opening > 0)
            ++result.withStock;
    }
    if (!result.ok() || !save)
        return result;

    // Everything is right: save it all in one step.
    const QDate today = m_clock.today();
    Transaction tx(m_db);
    for (auto it = newUnitDecimals.constBegin(); it != newUnitDecimals.constEnd(); ++it) {
        if (units.contains(it.key()))
            continue;
        Unit u;
        u.id = m_lists.addUnit(it.key(), it.key(), it.value());
        u.decimals = it.value();
        units.insert(it.key(), u);
    }
    for (Planned &p : planned) {
        p.product.unitId = units.value(p.unitKey).id;
        if (!p.category.trimmed().isEmpty()) {
            const QStringList parts = p.category.split(QLatin1Char('>'), QString::SkipEmptyParts);
            const QString top = parts.at(0).simplified();
            qint64 topId = categories.value(top.toLower(), 0);
            if (topId == 0) {
                topId = m_lists.addCategory(top, 0);
                categories.insert(top.toLower(), topId);
            }
            p.product.categoryId = topId;
            if (parts.size() == 2) {
                const QString child = parts.at(1).simplified();
                const QString path = (top + QStringLiteral(" > ") + child).toLower();
                qint64 childId = categories.value(path, 0);
                if (childId == 0) {
                    childId = m_lists.addCategory(child, topId);
                    categories.insert(path, childId);
                }
                p.product.categoryId = childId;
            }
        }
        if (!p.brand.isEmpty()) {
            qint64 brandId = brands.value(p.brand.toLower(), 0);
            if (brandId == 0) {
                brandId = m_lists.addItem(ListKind::Brand, p.brand);
                brands.insert(p.brand.toLower(), brandId);
            }
            p.product.brandId = brandId;
        }
        const qint64 id = m_products.save(p.product);
        if (p.opening > 0)
            m_stock.addOpeningStock(id, m_lists.shopLocation(), p.opening, p.product.costPrice, today);
    }
    tx.commit();
    return result;
}

} // namespace sm

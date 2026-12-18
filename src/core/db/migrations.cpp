#include "migrations.h"

#include "database.h"
#include "error.h"
#include "texts.h"

#include <QStringList>

namespace sm {

namespace {

// Statements in a script are separated by lines holding only ";" (see Database::execScript). Tables are made
// without STRICT and use nothing newer than the SQLite 3.36 in Qt 5.12, so other SQLite tools can open the file
// (FR-B7). Ledgers are insert-only, enforced by triggers (NFR-4).

// 1. Foundation: settings, users, the audit log and currencies (build step 1).
const char *const kMigration1 = R"SQL(
CREATE TABLE settings (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL
)
;
CREATE TABLE users (
    id INTEGER PRIMARY KEY,
    username TEXT NOT NULL COLLATE NOCASE UNIQUE CHECK (length(trim(username)) > 0),
    role TEXT NOT NULL CHECK (role IN ('admin', 'clerk')),
    password_hash TEXT NOT NULL,
    pin_hash TEXT,
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1)),
    failed_attempts INTEGER NOT NULL DEFAULT 0 CHECK (failed_attempts >= 0),
    locked_until TEXT,
    last_sign_in TEXT,
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE TRIGGER users_keep_an_admin AFTER UPDATE OF role, active ON users
WHEN (SELECT count(*) FROM users WHERE role = 'admin' AND active = 1) = 0
BEGIN
    SELECT RAISE(ABORT, 'There must always be at least one active admin.');
END
;
CREATE TRIGGER users_keep_signed_in BEFORE DELETE ON users
WHEN OLD.last_sign_in IS NOT NULL
BEGIN
    SELECT RAISE(ABORT, 'A user who has signed in is never deleted.');
END
;
CREATE TABLE audit_log (
    id INTEGER PRIMARY KEY,
    at TEXT NOT NULL,
    user_id INTEGER REFERENCES users(id),
    username TEXT NOT NULL DEFAULT '',
    action TEXT NOT NULL,
    details TEXT NOT NULL DEFAULT ''
)
;
CREATE INDEX audit_log_at ON audit_log(at)
;
CREATE TRIGGER audit_log_no_update BEFORE UPDATE ON audit_log
BEGIN
    SELECT RAISE(ABORT, 'The audit log cannot be changed.');
END
;
CREATE TRIGGER audit_log_no_delete BEFORE DELETE ON audit_log
BEGIN
    SELECT RAISE(ABORT, 'The audit log cannot be changed.');
END
;
CREATE TABLE currencies (
    code TEXT PRIMARY KEY CHECK (length(code) = 3 AND code = upper(code)),
    name TEXT NOT NULL CHECK (length(trim(name)) > 0),
    symbol TEXT NOT NULL CHECK (length(trim(symbol)) > 0),
    decimals INTEGER NOT NULL CHECK (decimals BETWEEN 0 AND 3),
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1)),
    created_at TEXT NOT NULL
)
)SQL";

// 2. Setting up: exchange rates, money accounts and their ledger, payment methods, lists, units, locations,
// products, barcodes, prices and document numbers (build step 2).
const char *const kMigration2 = R"SQL(
ALTER TABLE currencies ADD COLUMN cash INTEGER NOT NULL DEFAULT 0 CHECK (cash IN (0, 1))
;
CREATE TABLE exchange_rates (
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    rate_date TEXT NOT NULL,
    rate INTEGER NOT NULL CHECK (rate > 0),
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id),
    PRIMARY KEY (currency_code, rate_date)
)
;
CREATE TABLE money_accounts (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL COLLATE NOCASE UNIQUE CHECK (length(trim(name)) > 0),
    kind TEXT NOT NULL CHECK (kind IN ('cash', 'card', 'bank', 'ewallet', 'other')),
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    opening_balance INTEGER NOT NULL DEFAULT 0,
    opening_date TEXT NOT NULL,
    balance INTEGER NOT NULL DEFAULT 0,
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1)),
    sort_order INTEGER NOT NULL DEFAULT 0,
    created_at TEXT NOT NULL
)
;
CREATE UNIQUE INDEX money_accounts_one_drawer ON money_accounts(currency_code) WHERE kind = 'cash'
;
CREATE TABLE account_entries (
    id INTEGER PRIMARY KEY,
    account_id INTEGER NOT NULL REFERENCES money_accounts(id),
    entry_date TEXT NOT NULL,
    amount INTEGER NOT NULL,
    kind TEXT NOT NULL,
    document_type TEXT NOT NULL DEFAULT '',
    document_id INTEGER,
    note TEXT NOT NULL DEFAULT '',
    reverses_id INTEGER REFERENCES account_entries(id),
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX account_entries_account ON account_entries(account_id, entry_date)
;
CREATE INDEX account_entries_document ON account_entries(document_type, document_id)
;
CREATE TRIGGER money_accounts_new AFTER INSERT ON money_accounts
BEGIN
    UPDATE money_accounts SET balance = NEW.opening_balance WHERE id = NEW.id;
END
;
CREATE TRIGGER money_accounts_opening AFTER UPDATE OF opening_balance ON money_accounts
BEGIN
    UPDATE money_accounts SET balance = balance + NEW.opening_balance - OLD.opening_balance WHERE id = NEW.id;
END
;
CREATE TRIGGER money_accounts_currency_kept BEFORE UPDATE OF currency_code ON money_accounts
WHEN NEW.currency_code <> OLD.currency_code AND EXISTS (SELECT 1 FROM account_entries WHERE account_id = OLD.id)
BEGIN
    SELECT RAISE(ABORT, 'An account that has been used keeps its currency.');
END
;
CREATE TRIGGER account_entries_balance AFTER INSERT ON account_entries
BEGIN
    UPDATE money_accounts SET balance = balance + NEW.amount WHERE id = NEW.account_id;
END
;
CREATE TRIGGER account_entries_no_update BEFORE UPDATE ON account_entries
BEGIN
    SELECT RAISE(ABORT, 'Account entries cannot be changed; reverse them instead.');
END
;
CREATE TRIGGER account_entries_no_delete BEFORE DELETE ON account_entries
BEGIN
    SELECT RAISE(ABORT, 'Account entries cannot be changed; reverse them instead.');
END
;
CREATE TABLE payment_methods (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL COLLATE NOCASE UNIQUE CHECK (length(trim(name)) > 0),
    type TEXT NOT NULL CHECK (type IN ('cash', 'card', 'bank', 'ewallet', 'cheque', 'other')),
    currency_code TEXT REFERENCES currencies(code),
    account_id INTEGER REFERENCES money_accounts(id),
    fee INTEGER NOT NULL DEFAULT 0 CHECK (fee BETWEEN 0 AND 10000),
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1)),
    sort_order INTEGER NOT NULL DEFAULT 0,
    created_at TEXT NOT NULL,
    CHECK ((type = 'cash') = (currency_code IS NULL)),
    CHECK ((type = 'cash') = (account_id IS NULL))
)
;
CREATE TABLE categories (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL CHECK (length(trim(name)) > 0),
    parent_id INTEGER REFERENCES categories(id),
    sort_order INTEGER NOT NULL DEFAULT 0,
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1))
)
;
CREATE UNIQUE INDEX categories_name ON categories(coalesce(parent_id, 0), name COLLATE NOCASE)
;
CREATE TRIGGER categories_two_levels BEFORE INSERT ON categories
WHEN NEW.parent_id IS NOT NULL AND (SELECT parent_id FROM categories WHERE id = NEW.parent_id) IS NOT NULL
BEGIN
    SELECT RAISE(ABORT, 'Categories have two levels only.');
END
;
CREATE TABLE units (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL COLLATE NOCASE UNIQUE CHECK (length(trim(name)) > 0),
    symbol TEXT NOT NULL CHECK (length(trim(symbol)) > 0),
    decimals INTEGER NOT NULL CHECK (decimals BETWEEN 0 AND 3),
    sort_order INTEGER NOT NULL DEFAULT 0,
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1))
)
;
CREATE TABLE locations (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL COLLATE NOCASE UNIQUE CHECK (length(trim(name)) > 0),
    kind TEXT NOT NULL CHECK (kind IN ('shop', 'damaged', 'other')),
    sort_order INTEGER NOT NULL DEFAULT 0,
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1))
)
;
CREATE UNIQUE INDEX locations_one_of_each ON locations(kind) WHERE kind IN ('shop', 'damaged')
;
CREATE TABLE list_items (
    id INTEGER PRIMARY KEY,
    list TEXT NOT NULL CHECK (list IN ('brand', 'damageReason', 'writeOffReason', 'returnReason',
                                      'supplierReturnReason', 'expenseCategory')),
    name TEXT NOT NULL CHECK (length(trim(name)) > 0),
    sort_order INTEGER NOT NULL DEFAULT 0,
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1))
)
;
CREATE UNIQUE INDEX list_items_name ON list_items(list, name COLLATE NOCASE)
;
CREATE TABLE products (
    id INTEGER PRIMARY KEY,
    code TEXT NOT NULL COLLATE NOCASE UNIQUE CHECK (length(trim(code)) > 0),
    name TEXT NOT NULL CHECK (length(trim(name)) > 0),
    category_id INTEGER REFERENCES categories(id),
    brand_id INTEGER REFERENCES list_items(id),
    unit_id INTEGER NOT NULL REFERENCES units(id),
    selling_price INTEGER NOT NULL DEFAULT 0 CHECK (selling_price >= 0),
    cost_price INTEGER NOT NULL DEFAULT 0 CHECK (cost_price >= 0),
    reorder_level INTEGER CHECK (reorder_level IS NULL OR reorder_level >= 0),
    reorder_quantity INTEGER CHECK (reorder_quantity IS NULL OR reorder_quantity > 0),
    shelf TEXT NOT NULL DEFAULT '',
    notes TEXT NOT NULL DEFAULT '',
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1)),
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX products_name ON products(name COLLATE NOCASE)
;
CREATE INDEX products_category ON products(category_id)
;
CREATE TABLE product_barcodes (
    barcode TEXT PRIMARY KEY CHECK (length(barcode) > 0),
    product_id INTEGER NOT NULL REFERENCES products(id),
    in_store INTEGER NOT NULL DEFAULT 0 CHECK (in_store IN (0, 1)),
    created_at TEXT NOT NULL
)
;
CREATE INDEX product_barcodes_product ON product_barcodes(product_id)
;
CREATE TABLE price_history (
    id INTEGER PRIMARY KEY,
    product_id INTEGER NOT NULL REFERENCES products(id),
    kind TEXT NOT NULL CHECK (kind IN ('selling', 'cost')),
    old_price INTEGER NOT NULL,
    new_price INTEGER NOT NULL,
    changed_at TEXT NOT NULL,
    changed_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX price_history_product ON price_history(product_id, changed_at)
;
CREATE TRIGGER price_history_no_update BEFORE UPDATE ON price_history
BEGIN
    SELECT RAISE(ABORT, 'The price history cannot be changed.');
END
;
CREATE TRIGGER price_history_no_delete BEFORE DELETE ON price_history
BEGIN
    SELECT RAISE(ABORT, 'The price history cannot be changed.');
END
;
CREATE TABLE document_numbers (
    prefix TEXT NOT NULL,
    year INTEGER NOT NULL,
    last INTEGER NOT NULL CHECK (last > 0),
    PRIMARY KEY (prefix, year)
)
)SQL";

// 3. Stock: the stock ledger with the levels and values kept by triggers, transfers, damage reports and stock counts
// (build step 3).
const char *const kMigration3 = R"SQL(
CREATE TABLE stock_movements (
    id INTEGER PRIMARY KEY,
    product_id INTEGER NOT NULL REFERENCES products(id),
    location_id INTEGER NOT NULL REFERENCES locations(id),
    movement_date TEXT NOT NULL,
    kind TEXT NOT NULL CHECK (kind IN ('opening', 'purchase', 'supplierReturn', 'sale', 'customerReturn', 'writeOff',
                                      'countGain', 'countLoss', 'transferIn', 'transferOut', 'costAdjustment',
                                      'consignmentIn', 'consignorReturn')),
    quantity INTEGER NOT NULL,
    value INTEGER NOT NULL,
    document_type TEXT NOT NULL DEFAULT '',
    document_id INTEGER,
    reason_id INTEGER REFERENCES list_items(id),
    note TEXT NOT NULL DEFAULT '',
    reverses_id INTEGER REFERENCES stock_movements(id),
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id),
    CHECK ((kind = 'costAdjustment') = (quantity = 0))
)
;
CREATE INDEX stock_movements_product ON stock_movements(product_id, movement_date)
;
CREATE INDEX stock_movements_date ON stock_movements(movement_date)
;
CREATE INDEX stock_movements_document ON stock_movements(document_type, document_id)
;
CREATE UNIQUE INDEX stock_movements_reversed_once ON stock_movements(reverses_id) WHERE reverses_id IS NOT NULL
;
CREATE TABLE stock_levels (
    product_id INTEGER NOT NULL REFERENCES products(id),
    location_id INTEGER NOT NULL REFERENCES locations(id),
    quantity INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (product_id, location_id)
)
;
CREATE TABLE stock_values (
    product_id INTEGER PRIMARY KEY REFERENCES products(id),
    quantity INTEGER NOT NULL DEFAULT 0,
    value INTEGER NOT NULL DEFAULT 0,
    basis_quantity INTEGER NOT NULL DEFAULT 0,
    basis_value INTEGER NOT NULL DEFAULT 0
)
;
CREATE TRIGGER stock_movements_apply AFTER INSERT ON stock_movements
BEGIN
    INSERT OR IGNORE INTO stock_levels (product_id, location_id, quantity) VALUES (NEW.product_id, NEW.location_id, 0);
    UPDATE stock_levels SET quantity = quantity + NEW.quantity
        WHERE product_id = NEW.product_id AND location_id = NEW.location_id;
    INSERT OR IGNORE INTO stock_values (product_id) VALUES (NEW.product_id);
    UPDATE stock_values SET quantity = quantity + NEW.quantity, value = value + NEW.value
        WHERE product_id = NEW.product_id;
    UPDATE stock_values SET basis_quantity = quantity, basis_value = value
        WHERE product_id = NEW.product_id AND quantity > 0;
END
;
CREATE TRIGGER stock_movements_no_update BEFORE UPDATE ON stock_movements
BEGIN
    SELECT RAISE(ABORT, 'The stock ledger cannot be changed; reverse an entry instead.');
END
;
CREATE TRIGGER stock_movements_no_delete BEFORE DELETE ON stock_movements
BEGIN
    SELECT RAISE(ABORT, 'The stock ledger cannot be changed; reverse an entry instead.');
END
;
CREATE TRIGGER products_unit_kept BEFORE UPDATE OF unit_id ON products
WHEN NEW.unit_id <> OLD.unit_id AND EXISTS (SELECT 1 FROM stock_movements WHERE product_id = OLD.id)
BEGIN
    SELECT RAISE(ABORT, 'A product with stock movements keeps its unit.');
END
;
CREATE TABLE stock_transfers (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    transfer_date TEXT NOT NULL,
    product_id INTEGER NOT NULL REFERENCES products(id),
    from_location_id INTEGER NOT NULL REFERENCES locations(id),
    to_location_id INTEGER NOT NULL REFERENCES locations(id),
    quantity INTEGER NOT NULL CHECK (quantity > 0),
    note TEXT NOT NULL DEFAULT '',
    reversed_at TEXT,
    reversed_by INTEGER REFERENCES users(id),
    reverse_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id),
    CHECK (from_location_id <> to_location_id)
)
;
CREATE TABLE damage_reports (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    report_date TEXT NOT NULL,
    product_id INTEGER NOT NULL REFERENCES products(id),
    from_location_id INTEGER NOT NULL REFERENCES locations(id),
    quantity INTEGER NOT NULL CHECK (quantity > 0),
    reason_id INTEGER REFERENCES list_items(id),
    note TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'open' CHECK (status IN ('open', 'writtenOff', 'toReturn', 'returned', 'forSale',
                                                          'sold', 'backToShop')),
    sale_price INTEGER CHECK (sale_price IS NULL OR sale_price >= 0),
    quantity_left INTEGER NOT NULL CHECK (quantity_left >= 0),
    decided_at TEXT,
    decided_by INTEGER REFERENCES users(id),
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE TABLE stock_counts (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    count_date TEXT NOT NULL,
    location_id INTEGER NOT NULL REFERENCES locations(id),
    category_id INTEGER REFERENCES categories(id),
    brand_id INTEGER REFERENCES list_items(id),
    status TEXT NOT NULL DEFAULT 'draft' CHECK (status IN ('draft', 'posted')),
    zero_uncounted INTEGER NOT NULL DEFAULT 0 CHECK (zero_uncounted IN (0, 1)),
    note TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id),
    posted_at TEXT,
    posted_by INTEGER REFERENCES users(id)
)
;
CREATE TABLE stock_count_lines (
    count_id INTEGER NOT NULL REFERENCES stock_counts(id),
    product_id INTEGER NOT NULL REFERENCES products(id),
    counted INTEGER CHECK (counted IS NULL OR counted >= 0),
    expected INTEGER,
    difference INTEGER,
    value INTEGER,
    PRIMARY KEY (count_id, product_id)
)
;
CREATE TRIGGER stock_count_lines_posted BEFORE UPDATE ON stock_count_lines
WHEN (SELECT status FROM stock_counts WHERE id = OLD.count_id) = 'posted'
BEGIN
    SELECT RAISE(ABORT, 'A posted stock count cannot be changed.');
END
)SQL";

// 4. Buying: suppliers and their items, purchase orders, purchases, returns to suppliers, supplier payments and
// what they pay (build step 4). Amounts are in the document's currency unless named home_.
const char *const kMigration4 = R"SQL(
CREATE TABLE suppliers (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL COLLATE NOCASE UNIQUE CHECK (length(trim(name)) > 0),
    contact TEXT NOT NULL DEFAULT '',
    phone TEXT NOT NULL DEFAULT '',
    email TEXT NOT NULL DEFAULT '',
    address TEXT NOT NULL DEFAULT '',
    tax_number TEXT NOT NULL DEFAULT '',
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    payment_terms INTEGER NOT NULL DEFAULT 0 CHECK (payment_terms BETWEEN 0 AND 3650),
    sells INTEGER NOT NULL DEFAULT 1 CHECK (sells IN (0, 1)),
    consigns INTEGER NOT NULL DEFAULT 0 CHECK (consigns IN (0, 1)),
    notes TEXT NOT NULL DEFAULT '',
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1)),
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
ALTER TABLE products ADD COLUMN supplier_id INTEGER REFERENCES suppliers(id)
;
CREATE TABLE supplier_items (
    id INTEGER PRIMARY KEY,
    supplier_id INTEGER NOT NULL REFERENCES suppliers(id),
    product_id INTEGER NOT NULL REFERENCES products(id),
    supplier_code TEXT NOT NULL DEFAULT '',
    supplier_name TEXT NOT NULL DEFAULT '',
    pack_name TEXT NOT NULL DEFAULT '',
    pack_size INTEGER NOT NULL CHECK (pack_size > 0),
    last_price INTEGER CHECK (last_price IS NULL OR last_price >= 0),
    price_currency TEXT REFERENCES currencies(code),
    price_date TEXT,
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1)),
    UNIQUE (supplier_id, product_id, pack_size)
)
;
CREATE TABLE purchase_orders (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    supplier_id INTEGER NOT NULL REFERENCES suppliers(id),
    order_date TEXT NOT NULL,
    expected_date TEXT,
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    status TEXT NOT NULL DEFAULT 'draft' CHECK (status IN ('draft', 'sent', 'partial', 'received', 'cancelled')),
    note TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE TABLE purchase_order_lines (
    id INTEGER PRIMARY KEY,
    order_id INTEGER NOT NULL REFERENCES purchase_orders(id),
    line_no INTEGER NOT NULL,
    product_id INTEGER NOT NULL REFERENCES products(id),
    pack_size INTEGER NOT NULL CHECK (pack_size > 0),
    packs INTEGER NOT NULL CHECK (packs > 0),
    pack_price INTEGER NOT NULL CHECK (pack_price >= 0),
    quantity INTEGER NOT NULL CHECK (quantity > 0),
    received INTEGER NOT NULL DEFAULT 0 CHECK (received >= 0)
)
;
CREATE TABLE purchases (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    supplier_id INTEGER NOT NULL REFERENCES suppliers(id),
    order_id INTEGER REFERENCES purchase_orders(id),
    received_date TEXT NOT NULL,
    invoice_number TEXT NOT NULL DEFAULT '',
    invoice_date TEXT NOT NULL,
    due_date TEXT NOT NULL,
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    rate INTEGER NOT NULL CHECK (rate > 0),
    location_id INTEGER NOT NULL REFERENCES locations(id),
    goods_total INTEGER NOT NULL CHECK (goods_total >= 0),
    discount INTEGER NOT NULL DEFAULT 0 CHECK (discount >= 0),
    charges INTEGER NOT NULL DEFAULT 0 CHECK (charges >= 0),
    total INTEGER NOT NULL CHECK (total >= 0),
    home_total INTEGER NOT NULL,
    note TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'reversed')),
    reversed_at TEXT,
    reversed_by INTEGER REFERENCES users(id),
    reverse_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id),
    CHECK (total = goods_total - discount + charges)
)
;
CREATE INDEX purchases_supplier ON purchases(supplier_id, invoice_date)
;
CREATE TABLE purchase_lines (
    id INTEGER PRIMARY KEY,
    purchase_id INTEGER NOT NULL REFERENCES purchases(id),
    line_no INTEGER NOT NULL,
    product_id INTEGER NOT NULL REFERENCES products(id),
    order_line_id INTEGER REFERENCES purchase_order_lines(id),
    pack_size INTEGER NOT NULL CHECK (pack_size > 0),
    packs INTEGER NOT NULL CHECK (packs > 0),
    pack_price INTEGER NOT NULL CHECK (pack_price >= 0),
    quantity INTEGER NOT NULL CHECK (quantity > 0),
    line_total INTEGER NOT NULL,
    discount_share INTEGER NOT NULL DEFAULT 0,
    charges_share INTEGER NOT NULL DEFAULT 0,
    net_total INTEGER NOT NULL,
    home_value INTEGER NOT NULL,
    price_change INTEGER,
    movement_id INTEGER REFERENCES stock_movements(id)
)
;
CREATE INDEX purchase_lines_product ON purchase_lines(product_id)
;
CREATE TABLE supplier_returns (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    supplier_id INTEGER NOT NULL REFERENCES suppliers(id),
    purchase_id INTEGER REFERENCES purchases(id),
    return_date TEXT NOT NULL,
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    rate INTEGER NOT NULL CHECK (rate > 0),
    reason_id INTEGER REFERENCES list_items(id),
    note TEXT NOT NULL DEFAULT '',
    credit INTEGER NOT NULL CHECK (credit >= 0),
    home_credit INTEGER NOT NULL,
    settlement TEXT NOT NULL CHECK (settlement IN ('credit', 'refund')),
    refund_account_id INTEGER REFERENCES money_accounts(id),
    refund_amount INTEGER,
    refund_entry_id INTEGER REFERENCES account_entries(id),
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'reversed')),
    reversed_at TEXT,
    reversed_by INTEGER REFERENCES users(id),
    reverse_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE TABLE supplier_return_lines (
    id INTEGER PRIMARY KEY,
    return_id INTEGER NOT NULL REFERENCES supplier_returns(id),
    purchase_line_id INTEGER REFERENCES purchase_lines(id),
    product_id INTEGER NOT NULL REFERENCES products(id),
    location_id INTEGER NOT NULL REFERENCES locations(id),
    damage_report_id INTEGER REFERENCES damage_reports(id),
    quantity INTEGER NOT NULL CHECK (quantity > 0),
    credit INTEGER NOT NULL CHECK (credit >= 0),
    stock_value INTEGER NOT NULL,
    movement_id INTEGER REFERENCES stock_movements(id)
)
;
CREATE TABLE supplier_payments (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    supplier_id INTEGER NOT NULL REFERENCES suppliers(id),
    payment_date TEXT NOT NULL,
    account_id INTEGER NOT NULL REFERENCES money_accounts(id),
    account_amount INTEGER NOT NULL CHECK (account_amount > 0),
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    amount INTEGER NOT NULL CHECK (amount > 0),
    rate INTEGER NOT NULL CHECK (rate > 0),
    home_amount INTEGER NOT NULL,
    reference TEXT NOT NULL DEFAULT '',
    note TEXT NOT NULL DEFAULT '',
    entry_id INTEGER REFERENCES account_entries(id),
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'voided')),
    voided_at TEXT,
    voided_by INTEGER REFERENCES users(id),
    void_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX supplier_payments_supplier ON supplier_payments(supplier_id, payment_date)
;
CREATE TABLE supplier_allocations (
    id INTEGER PRIMARY KEY,
    source_type TEXT NOT NULL CHECK (source_type IN ('payment', 'return')),
    source_id INTEGER NOT NULL,
    purchase_id INTEGER REFERENCES purchases(id),
    amount INTEGER NOT NULL CHECK (amount <> 0),
    allocation_date TEXT NOT NULL,
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX supplier_allocations_purchase ON supplier_allocations(purchase_id)
;
CREATE INDEX supplier_allocations_source ON supplier_allocations(source_type, source_id)
;
CREATE TRIGGER supplier_allocations_no_update BEFORE UPDATE ON supplier_allocations
BEGIN
    SELECT RAISE(ABORT, 'Allocations cannot be changed; add an opposite one instead.');
END
;
CREATE TRIGGER supplier_allocations_no_delete BEFORE DELETE ON supplier_allocations
BEGIN
    SELECT RAISE(ABORT, 'Allocations cannot be changed; add an opposite one instead.');
END
;
CREATE TRIGGER purchase_lines_no_change BEFORE UPDATE ON purchase_lines
BEGIN
    SELECT RAISE(ABORT, 'A posted purchase cannot be changed; reverse it instead.');
END
)SQL";

// 5. Selling: customers, approvals, sales with their lines and payments, customer returns and refunds, and what
// customers owe (build step 5). Amounts are in home minor units unless the row names its currency.
const char *const kMigration5 = R"SQL(
CREATE TABLE customers (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL DEFAULT '',
    phone TEXT NOT NULL DEFAULT '',
    email TEXT NOT NULL DEFAULT '',
    address TEXT NOT NULL DEFAULT '',
    tax_number TEXT NOT NULL DEFAULT '',
    payment_terms INTEGER CHECK (payment_terms IS NULL OR payment_terms BETWEEN 0 AND 365),
    credit_limit INTEGER CHECK (credit_limit IS NULL OR credit_limit >= 0),
    notes TEXT NOT NULL DEFAULT '',
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1)),
    erased_at TEXT,
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id),
    CHECK (erased_at IS NOT NULL OR length(trim(name)) > 0 OR length(trim(phone)) > 0)
)
;
CREATE INDEX customers_name ON customers(name COLLATE NOCASE)
;
CREATE INDEX customers_phone ON customers(phone)
;
CREATE TABLE approvals (
    id INTEGER PRIMARY KEY,
    action TEXT NOT NULL,
    subject TEXT NOT NULL,
    details TEXT NOT NULL,
    asked_by INTEGER NOT NULL REFERENCES users(id),
    approved_by INTEGER NOT NULL REFERENCES users(id),
    by_pin INTEGER NOT NULL CHECK (by_pin IN (0, 1)),
    note TEXT NOT NULL DEFAULT '',
    document_type TEXT NOT NULL DEFAULT '',
    document_id INTEGER,
    used_at TEXT,
    created_at TEXT NOT NULL
)
;
CREATE TABLE pin_failures (
    user_id INTEGER NOT NULL REFERENCES users(id),
    failed_at TEXT NOT NULL
)
;
CREATE INDEX pin_failures_user ON pin_failures(user_id, failed_at)
;
CREATE TABLE sales (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    sale_date TEXT NOT NULL,
    customer_id INTEGER REFERENCES customers(id),
    goods_total INTEGER NOT NULL CHECK (goods_total >= 0),
    line_discounts INTEGER NOT NULL DEFAULT 0 CHECK (line_discounts >= 0),
    sale_discount INTEGER NOT NULL DEFAULT 0 CHECK (sale_discount >= 0),
    total INTEGER NOT NULL CHECK (total >= 0),
    credit_used INTEGER NOT NULL DEFAULT 0 CHECK (credit_used >= 0),
    exchange_credit INTEGER NOT NULL DEFAULT 0 CHECK (exchange_credit >= 0),
    paid INTEGER NOT NULL DEFAULT 0,
    rounding INTEGER NOT NULL DEFAULT 0,
    due_date TEXT,
    note TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'voided')),
    voided_at TEXT,
    voided_by INTEGER REFERENCES users(id),
    void_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id),
    CHECK (total = goods_total - line_discounts - sale_discount)
)
;
CREATE INDEX sales_date ON sales(sale_date)
;
CREATE INDEX sales_customer ON sales(customer_id, sale_date)
;
CREATE TABLE sale_lines (
    id INTEGER PRIMARY KEY,
    sale_id INTEGER NOT NULL REFERENCES sales(id),
    line_no INTEGER NOT NULL,
    product_id INTEGER NOT NULL REFERENCES products(id),
    product_code TEXT NOT NULL,
    product_name TEXT NOT NULL,
    unit_symbol TEXT NOT NULL,
    unit_decimals INTEGER NOT NULL,
    location_id INTEGER NOT NULL REFERENCES locations(id),
    damage_report_id INTEGER REFERENCES damage_reports(id),
    list_price INTEGER NOT NULL CHECK (list_price >= 0),
    price INTEGER NOT NULL CHECK (price >= 0),
    quantity INTEGER NOT NULL CHECK (quantity > 0),
    line_total INTEGER NOT NULL CHECK (line_total >= 0),
    line_discount INTEGER NOT NULL DEFAULT 0 CHECK (line_discount >= 0),
    sale_discount_share INTEGER NOT NULL DEFAULT 0 CHECK (sale_discount_share >= 0),
    net_total INTEGER NOT NULL CHECK (net_total >= 0),
    cost INTEGER NOT NULL,
    movement_id INTEGER REFERENCES stock_movements(id),
    CHECK (net_total = line_total - line_discount - sale_discount_share)
)
;
CREATE INDEX sale_lines_sale ON sale_lines(sale_id)
;
CREATE INDEX sale_lines_product ON sale_lines(product_id)
;
CREATE TABLE sale_payments (
    id INTEGER PRIMARY KEY,
    sale_id INTEGER NOT NULL REFERENCES sales(id),
    kind TEXT NOT NULL CHECK (kind IN ('payment', 'change')),
    method_id INTEGER REFERENCES payment_methods(id),
    account_id INTEGER NOT NULL REFERENCES money_accounts(id),
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    amount INTEGER NOT NULL CHECK (amount > 0),
    rate INTEGER NOT NULL CHECK (rate > 0),
    home_amount INTEGER NOT NULL,
    fee INTEGER NOT NULL DEFAULT 0,
    entry_id INTEGER REFERENCES account_entries(id)
)
;
CREATE INDEX sale_payments_sale ON sale_payments(sale_id)
;
CREATE TABLE customer_returns (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    return_date TEXT NOT NULL,
    sale_id INTEGER REFERENCES sales(id),
    customer_id INTEGER REFERENCES customers(id),
    reason_id INTEGER REFERENCES list_items(id),
    value INTEGER NOT NULL CHECK (value >= 0),
    exchange_sale_id INTEGER REFERENCES sales(id),
    note TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'voided')),
    voided_at TEXT,
    voided_by INTEGER REFERENCES users(id),
    void_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX customer_returns_sale ON customer_returns(sale_id)
;
CREATE INDEX customer_returns_customer ON customer_returns(customer_id, return_date)
;
CREATE TABLE customer_return_lines (
    id INTEGER PRIMARY KEY,
    return_id INTEGER NOT NULL REFERENCES customer_returns(id),
    sale_line_id INTEGER REFERENCES sale_lines(id),
    product_id INTEGER NOT NULL REFERENCES products(id),
    quantity INTEGER NOT NULL CHECK (quantity > 0),
    value INTEGER NOT NULL CHECK (value >= 0),
    condition TEXT NOT NULL CHECK (condition IN ('resell', 'damaged')),
    location_id INTEGER NOT NULL REFERENCES locations(id),
    cost INTEGER NOT NULL,
    movement_id INTEGER REFERENCES stock_movements(id),
    damage_report_id INTEGER REFERENCES damage_reports(id)
)
;
CREATE INDEX customer_return_lines_sale_line ON customer_return_lines(sale_line_id)
;
CREATE TABLE customer_refunds (
    id INTEGER PRIMARY KEY,
    return_id INTEGER NOT NULL REFERENCES customer_returns(id),
    method_id INTEGER REFERENCES payment_methods(id),
    account_id INTEGER NOT NULL REFERENCES money_accounts(id),
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    amount INTEGER NOT NULL CHECK (amount > 0),
    rate INTEGER NOT NULL CHECK (rate > 0),
    home_amount INTEGER NOT NULL,
    fee INTEGER NOT NULL DEFAULT 0,
    entry_id INTEGER REFERENCES account_entries(id)
)
;
CREATE TABLE customer_allocations (
    id INTEGER PRIMARY KEY,
    source_type TEXT NOT NULL CHECK (source_type IN ('payment', 'return')),
    source_id INTEGER NOT NULL,
    sale_id INTEGER REFERENCES sales(id),
    amount INTEGER NOT NULL CHECK (amount <> 0),
    allocation_date TEXT NOT NULL,
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX customer_allocations_sale ON customer_allocations(sale_id)
;
CREATE INDEX customer_allocations_source ON customer_allocations(source_type, source_id)
;
CREATE TRIGGER customer_allocations_no_update BEFORE UPDATE ON customer_allocations
BEGIN
    SELECT RAISE(ABORT, 'Allocations cannot be changed; add an opposite one instead.');
END
;
CREATE TRIGGER customer_allocations_no_delete BEFORE DELETE ON customer_allocations
BEGIN
    SELECT RAISE(ABORT, 'Allocations cannot be changed; add an opposite one instead.');
END
;
CREATE TRIGGER sale_lines_no_change BEFORE UPDATE ON sale_lines
BEGIN
    SELECT RAISE(ABORT, 'A saved sale cannot be changed; void it or take a return instead.');
END
;
CREATE TRIGGER sale_payments_no_change BEFORE UPDATE ON sale_payments
BEGIN
    SELECT RAISE(ABORT, 'A saved sale cannot be changed; void it or take a return instead.');
END
;
CREATE TRIGGER customer_return_lines_no_change BEFORE UPDATE ON customer_return_lines
BEGIN
    SELECT RAISE(ABORT, 'A saved return cannot be changed; void it instead.');
END
;
ALTER TABLE damage_reports ADD COLUMN return_id INTEGER REFERENCES customer_returns(id)
;
ALTER TABLE damage_reports ADD COLUMN cancelled INTEGER NOT NULL DEFAULT 0 CHECK (cancelled IN (0, 1))
)SQL";

// 6. Money: customer payments, expenses, transfers and the owner's money, day closes with their cash counts and
// takings, and the lock date (build step 6). Amounts are in the row's currency unless named home_.
const char *const kMigration6 = R"SQL(
CREATE TABLE customer_payments (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    customer_id INTEGER NOT NULL REFERENCES customers(id),
    payment_date TEXT NOT NULL,
    method_id INTEGER NOT NULL REFERENCES payment_methods(id),
    account_id INTEGER NOT NULL REFERENCES money_accounts(id),
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    amount INTEGER NOT NULL CHECK (amount > 0),
    rate INTEGER NOT NULL CHECK (rate > 0),
    home_amount INTEGER NOT NULL CHECK (home_amount > 0),
    fee INTEGER NOT NULL DEFAULT 0,
    reference TEXT NOT NULL DEFAULT '',
    note TEXT NOT NULL DEFAULT '',
    entry_id INTEGER REFERENCES account_entries(id),
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'voided')),
    voided_at TEXT,
    voided_by INTEGER REFERENCES users(id),
    void_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX customer_payments_customer ON customer_payments(customer_id, payment_date)
;
CREATE TABLE expenses (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    expense_date TEXT NOT NULL,
    category_id INTEGER NOT NULL REFERENCES list_items(id),
    description TEXT NOT NULL DEFAULT '',
    account_id INTEGER NOT NULL REFERENCES money_accounts(id),
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    amount INTEGER NOT NULL CHECK (amount > 0),
    rate INTEGER NOT NULL CHECK (rate > 0),
    home_amount INTEGER NOT NULL,
    supplier_id INTEGER REFERENCES suppliers(id),
    reference TEXT NOT NULL DEFAULT '',
    entry_id INTEGER REFERENCES account_entries(id),
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'voided')),
    voided_at TEXT,
    voided_by INTEGER REFERENCES users(id),
    void_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX expenses_date ON expenses(expense_date)
;
CREATE TABLE transfers (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    kind TEXT NOT NULL CHECK (kind IN ('transfer', 'ownerIn', 'ownerOut')),
    transfer_date TEXT NOT NULL,
    from_account_id INTEGER REFERENCES money_accounts(id),
    from_amount INTEGER CHECK (from_amount IS NULL OR from_amount > 0),
    from_rate INTEGER CHECK (from_rate IS NULL OR from_rate > 0),
    from_entry_id INTEGER REFERENCES account_entries(id),
    to_account_id INTEGER REFERENCES money_accounts(id),
    to_amount INTEGER CHECK (to_amount IS NULL OR to_amount > 0),
    to_rate INTEGER CHECK (to_rate IS NULL OR to_rate > 0),
    to_entry_id INTEGER REFERENCES account_entries(id),
    reference TEXT NOT NULL DEFAULT '',
    note TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'reversed')),
    reversed_at TEXT,
    reversed_by INTEGER REFERENCES users(id),
    reverse_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id),
    CHECK ((kind = 'ownerIn') = (from_account_id IS NULL)),
    CHECK ((kind = 'ownerOut') = (to_account_id IS NULL)),
    CHECK ((from_account_id IS NULL) = (from_amount IS NULL)),
    CHECK ((to_account_id IS NULL) = (to_amount IS NULL)),
    CHECK (from_account_id IS NULL OR to_account_id IS NULL OR from_account_id <> to_account_id)
)
;
CREATE INDEX transfers_date ON transfers(transfer_date)
;
CREATE TABLE day_closes (
    id INTEGER PRIMARY KEY,
    close_date TEXT NOT NULL,
    note TEXT NOT NULL DEFAULT '',
    approval_id INTEGER REFERENCES approvals(id),
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX day_closes_date ON day_closes(close_date)
;
CREATE TABLE cash_counts (
    id INTEGER PRIMARY KEY,
    day_close_id INTEGER NOT NULL REFERENCES day_closes(id),
    account_id INTEGER NOT NULL REFERENCES money_accounts(id),
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    expected INTEGER NOT NULL,
    counted INTEGER NOT NULL CHECK (counted >= 0),
    difference INTEGER NOT NULL,
    rate INTEGER CHECK (rate IS NULL OR rate > 0),
    home_difference INTEGER,
    entry_id INTEGER REFERENCES account_entries(id),
    CHECK (difference = counted - expected),
    CHECK ((rate IS NULL) = (home_difference IS NULL))
)
;
CREATE TABLE day_close_takings (
    id INTEGER PRIMARY KEY,
    day_close_id INTEGER NOT NULL REFERENCES day_closes(id),
    method_name TEXT NOT NULL,
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    amount INTEGER NOT NULL,
    home_amount INTEGER NOT NULL
)
;
CREATE TRIGGER day_closes_no_change BEFORE UPDATE ON day_closes
BEGIN
    SELECT RAISE(ABORT, 'A day close is kept as it was; close the day again instead.');
END
;
CREATE TRIGGER day_closes_no_delete BEFORE DELETE ON day_closes
BEGIN
    SELECT RAISE(ABORT, 'A day close is kept as it was; close the day again instead.');
END
;
CREATE TRIGGER cash_counts_no_change BEFORE UPDATE ON cash_counts
BEGIN
    SELECT RAISE(ABORT, 'A day close is kept as it was; close the day again instead.');
END
;
CREATE TRIGGER cash_counts_no_delete BEFORE DELETE ON cash_counts
BEGIN
    SELECT RAISE(ABORT, 'A day close is kept as it was; close the day again instead.');
END
;
CREATE TRIGGER day_close_takings_no_change BEFORE UPDATE ON day_close_takings
BEGIN
    SELECT RAISE(ABORT, 'A day close is kept as it was; close the day again instead.');
END
;
CREATE TRIGGER day_close_takings_no_delete BEFORE DELETE ON day_close_takings
BEGIN
    SELECT RAISE(ABORT, 'A day close is kept as it was; close the day again instead.');
END
;
CREATE TRIGGER account_entries_locked BEFORE INSERT ON account_entries
WHEN NEW.entry_date <= (SELECT value FROM settings WHERE key = 'books.lockDate')
    OR (NEW.reverses_id IS NOT NULL AND (SELECT entry_date FROM account_entries WHERE id = NEW.reverses_id)
        <= (SELECT value FROM settings WHERE key = 'books.lockDate'))
BEGIN
    SELECT RAISE(ABORT, 'The books are locked up to this date.');
END
;
CREATE TRIGGER stock_movements_locked BEFORE INSERT ON stock_movements
WHEN NEW.movement_date <= (SELECT value FROM settings WHERE key = 'books.lockDate')
    OR (NEW.reverses_id IS NOT NULL AND (SELECT movement_date FROM stock_movements WHERE id = NEW.reverses_id)
        <= (SELECT value FROM settings WHERE key = 'books.lockDate'))
BEGIN
    SELECT RAISE(ABORT, 'The books are locked up to this date.');
END
)SQL";

// 7. The options (Q1): couriers, deliveries and handovers; e-shops with their commission rules, listings, ledger and
// payments; consignment receipts, goods given back, the consignors' ledger and payouts (build step 7). Amounts are in
// home minor units unless the row names its currency. After this script, two CHECKs change (kMigration7Checks).
const char *const kMigration7 = R"SQL(
CREATE TABLE couriers (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL COLLATE NOCASE UNIQUE CHECK (length(trim(name)) > 0),
    company TEXT NOT NULL DEFAULT '',
    phone TEXT NOT NULL DEFAULT '',
    default_fee INTEGER NOT NULL DEFAULT 0 CHECK (default_fee >= 0),
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1)),
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE TABLE eshops (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL COLLATE NOCASE UNIQUE CHECK (length(trim(name)) > 0),
    contact TEXT NOT NULL DEFAULT '',
    phone TEXT NOT NULL DEFAULT '',
    website TEXT NOT NULL DEFAULT '',
    commission_kind TEXT NOT NULL DEFAULT 'percent' CHECK (commission_kind IN ('percent', 'fixed')),
    commission INTEGER NOT NULL DEFAULT 0 CHECK (commission >= 0),
    order_fee INTEGER NOT NULL DEFAULT 0 CHECK (order_fee >= 0),
    on_delivery_fee INTEGER NOT NULL DEFAULT 0 CHECK (on_delivery_fee IN (0, 1)),
    return_keep INTEGER NOT NULL DEFAULT 0 CHECK (return_keep BETWEEN 0 AND 10000),
    notes TEXT NOT NULL DEFAULT '',
    active INTEGER NOT NULL DEFAULT 1 CHECK (active IN (0, 1)),
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id),
    CHECK (commission_kind = 'fixed' OR commission <= 10000)
)
;
CREATE TABLE commission_rules (
    id INTEGER PRIMARY KEY,
    eshop_id INTEGER NOT NULL REFERENCES eshops(id),
    product_id INTEGER REFERENCES products(id),
    category_id INTEGER REFERENCES categories(id),
    kind TEXT NOT NULL CHECK (kind IN ('percent', 'fixed')),
    amount INTEGER NOT NULL CHECK (amount >= 0),
    CHECK ((product_id IS NULL) <> (category_id IS NULL)),
    CHECK (kind = 'fixed' OR amount <= 10000)
)
;
CREATE UNIQUE INDEX commission_rules_product ON commission_rules(eshop_id, product_id) WHERE product_id IS NOT NULL
;
CREATE UNIQUE INDEX commission_rules_category ON commission_rules(eshop_id, category_id) WHERE category_id IS NOT NULL
;
CREATE TABLE eshop_listings (
    eshop_id INTEGER NOT NULL REFERENCES eshops(id),
    product_id INTEGER NOT NULL REFERENCES products(id),
    price INTEGER CHECK (price IS NULL OR price >= 0),
    listed_since TEXT NOT NULL,
    PRIMARY KEY (eshop_id, product_id)
)
;
ALTER TABLE sales ADD COLUMN delivery_fee INTEGER NOT NULL DEFAULT 0 CHECK (delivery_fee >= 0)
;
ALTER TABLE sales ADD COLUMN eshop_id INTEGER REFERENCES eshops(id)
;
ALTER TABLE sales ADD COLUMN eshop_order TEXT NOT NULL DEFAULT ''
;
ALTER TABLE sales ADD COLUMN eshop_order_fee INTEGER NOT NULL DEFAULT 0 CHECK (eshop_order_fee >= 0)
;
ALTER TABLE sales ADD COLUMN eshop_delivery_commission INTEGER NOT NULL DEFAULT 0 CHECK (eshop_delivery_commission >= 0)
;
CREATE INDEX sales_eshop ON sales(eshop_id, sale_date)
;
ALTER TABLE sale_lines ADD COLUMN consignor_id INTEGER REFERENCES suppliers(id)
;
ALTER TABLE sale_lines ADD COLUMN payout INTEGER NOT NULL DEFAULT 0 CHECK (payout >= 0)
;
ALTER TABLE sale_lines ADD COLUMN commission_rule TEXT NOT NULL DEFAULT ''
;
ALTER TABLE sale_lines ADD COLUMN commission_kind TEXT NOT NULL DEFAULT ''
;
ALTER TABLE sale_lines ADD COLUMN commission_rate INTEGER NOT NULL DEFAULT 0
;
ALTER TABLE sale_lines ADD COLUMN commission INTEGER NOT NULL DEFAULT 0 CHECK (commission >= 0)
;
ALTER TABLE customer_returns ADD COLUMN delivery_fee INTEGER NOT NULL DEFAULT 0 CHECK (delivery_fee >= 0)
;
CREATE TABLE deliveries (
    id INTEGER PRIMARY KEY,
    sale_id INTEGER NOT NULL UNIQUE REFERENCES sales(id),
    courier_id INTEGER REFERENCES couriers(id),
    address TEXT NOT NULL CHECK (length(trim(address)) > 0),
    phone TEXT NOT NULL DEFAULT '',
    courier_fee INTEGER NOT NULL DEFAULT 0 CHECK (courier_fee >= 0),
    note TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'waiting' CHECK (status IN ('waiting', 'out', 'delivered', 'failed', 'cancelled')),
    out_date TEXT,
    finished_date TEXT,
    collected INTEGER NOT NULL DEFAULT 0 CHECK (collected >= 0),
    return_id INTEGER REFERENCES customer_returns(id),
    reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    changed_at TEXT,
    changed_by INTEGER REFERENCES users(id),
    CHECK (status IN ('waiting', 'cancelled') OR courier_id IS NOT NULL)
)
;
CREATE INDEX deliveries_status ON deliveries(status)
;
CREATE TABLE handovers (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    courier_id INTEGER NOT NULL REFERENCES couriers(id),
    handover_date TEXT NOT NULL,
    collected INTEGER NOT NULL CHECK (collected > 0),
    fee_taken INTEGER NOT NULL DEFAULT 0 CHECK (fee_taken >= 0 AND fee_taken <= collected),
    account_id INTEGER NOT NULL REFERENCES money_accounts(id),
    entry_id INTEGER REFERENCES account_entries(id),
    fee_entry_id INTEGER REFERENCES account_entries(id),
    note TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'reversed')),
    reversed_at TEXT,
    reversed_by INTEGER REFERENCES users(id),
    reverse_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE TABLE handover_deliveries (
    handover_id INTEGER NOT NULL REFERENCES handovers(id),
    delivery_id INTEGER NOT NULL REFERENCES deliveries(id),
    amount INTEGER NOT NULL CHECK (amount > 0),
    PRIMARY KEY (handover_id, delivery_id)
)
;
CREATE TRIGGER handover_deliveries_no_change BEFORE UPDATE ON handover_deliveries
BEGIN
    SELECT RAISE(ABORT, 'A handover is kept as it was; reverse it instead.');
END
;
CREATE TRIGGER handover_deliveries_no_delete BEFORE DELETE ON handover_deliveries
BEGIN
    SELECT RAISE(ABORT, 'A handover is kept as it was; reverse it instead.');
END
;
CREATE TABLE eshop_payments (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    eshop_id INTEGER NOT NULL REFERENCES eshops(id),
    payment_date TEXT NOT NULL,
    account_id INTEGER REFERENCES money_accounts(id),
    currency_code TEXT REFERENCES currencies(code),
    amount INTEGER NOT NULL DEFAULT 0 CHECK (amount >= 0),
    rate INTEGER CHECK (rate IS NULL OR rate > 0),
    home_amount INTEGER NOT NULL DEFAULT 0 CHECK (home_amount >= 0),
    difference INTEGER NOT NULL DEFAULT 0,
    difference_reason TEXT NOT NULL DEFAULT '',
    reference TEXT NOT NULL DEFAULT '',
    entry_id INTEGER REFERENCES account_entries(id),
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'reversed')),
    reversed_at TEXT,
    reversed_by INTEGER REFERENCES users(id),
    reverse_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id),
    CHECK ((amount = 0) = (account_id IS NULL)),
    CHECK (amount > 0 OR difference <> 0),
    CHECK (difference = 0 OR length(trim(difference_reason)) > 0)
)
;
CREATE TABLE eshop_entries (
    id INTEGER PRIMARY KEY,
    eshop_id INTEGER NOT NULL REFERENCES eshops(id),
    entry_date TEXT NOT NULL,
    kind TEXT NOT NULL CHECK (kind IN ('order', 'return', 'void', 'returnVoid', 'payment', 'difference',
                                      'paymentReversal')),
    amount INTEGER NOT NULL,
    sale_id INTEGER REFERENCES sales(id),
    document_type TEXT NOT NULL DEFAULT '',
    document_id INTEGER,
    note TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX eshop_entries_eshop ON eshop_entries(eshop_id, entry_date)
;
CREATE INDEX eshop_entries_document ON eshop_entries(document_type, document_id)
;
CREATE TRIGGER eshop_entries_no_update BEFORE UPDATE ON eshop_entries
BEGIN
    SELECT RAISE(ABORT, 'The e-shop ledger cannot be changed; add an opposite entry instead.');
END
;
CREATE TRIGGER eshop_entries_no_delete BEFORE DELETE ON eshop_entries
BEGIN
    SELECT RAISE(ABORT, 'The e-shop ledger cannot be changed; add an opposite entry instead.');
END
;
ALTER TABLE suppliers ADD COLUMN payout_kind TEXT CHECK (payout_kind IS NULL OR payout_kind IN
    ('consignorFixed', 'consignorPercent', 'shopFixed', 'shopPercent'))
;
ALTER TABLE suppliers ADD COLUMN payout_amount INTEGER NOT NULL DEFAULT 0 CHECK (payout_amount >= 0)
;
ALTER TABLE products ADD COLUMN consignor_id INTEGER REFERENCES suppliers(id)
;
ALTER TABLE products ADD COLUMN payout_kind TEXT CHECK (payout_kind IS NULL OR payout_kind IN
    ('consignorFixed', 'consignorPercent', 'shopFixed', 'shopPercent'))
;
ALTER TABLE products ADD COLUMN payout_amount INTEGER NOT NULL DEFAULT 0 CHECK (payout_amount >= 0)
;
ALTER TABLE products ADD COLUMN min_price INTEGER CHECK (min_price IS NULL OR min_price >= 0)
;
CREATE INDEX products_consignor ON products(consignor_id)
;
CREATE TABLE consignment_receipts (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    consignor_id INTEGER NOT NULL REFERENCES suppliers(id),
    receipt_date TEXT NOT NULL,
    agreement_end TEXT,
    location_id INTEGER NOT NULL REFERENCES locations(id),
    note TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'reversed')),
    reversed_at TEXT,
    reversed_by INTEGER REFERENCES users(id),
    reverse_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE TABLE consignment_receipt_lines (
    id INTEGER PRIMARY KEY,
    receipt_id INTEGER NOT NULL REFERENCES consignment_receipts(id),
    product_id INTEGER NOT NULL REFERENCES products(id),
    quantity INTEGER NOT NULL CHECK (quantity > 0),
    price INTEGER NOT NULL CHECK (price >= 0),
    min_price INTEGER CHECK (min_price IS NULL OR min_price >= 0),
    payout_kind TEXT NOT NULL CHECK (payout_kind IN ('consignorFixed', 'consignorPercent', 'shopFixed', 'shopPercent')),
    payout_amount INTEGER NOT NULL CHECK (payout_amount >= 0),
    movement_id INTEGER REFERENCES stock_movements(id)
)
;
CREATE INDEX consignment_receipt_lines_product ON consignment_receipt_lines(product_id)
;
CREATE TABLE consignor_returns (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    consignor_id INTEGER NOT NULL REFERENCES suppliers(id),
    return_date TEXT NOT NULL,
    note TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'reversed')),
    reversed_at TEXT,
    reversed_by INTEGER REFERENCES users(id),
    reverse_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE TABLE consignor_return_lines (
    id INTEGER PRIMARY KEY,
    return_id INTEGER NOT NULL REFERENCES consignor_returns(id),
    product_id INTEGER NOT NULL REFERENCES products(id),
    location_id INTEGER NOT NULL REFERENCES locations(id),
    quantity INTEGER NOT NULL CHECK (quantity > 0),
    damage_report_id INTEGER REFERENCES damage_reports(id),
    movement_id INTEGER REFERENCES stock_movements(id)
)
;
CREATE TABLE consignor_entries (
    id INTEGER PRIMARY KEY,
    consignor_id INTEGER NOT NULL REFERENCES suppliers(id),
    entry_date TEXT NOT NULL,
    kind TEXT NOT NULL CHECK (kind IN ('sale', 'return', 'void', 'returnVoid', 'damaged')),
    item TEXT NOT NULL,
    product_id INTEGER REFERENCES products(id),
    quantity INTEGER NOT NULL DEFAULT 0,
    amount INTEGER NOT NULL,
    document_type TEXT NOT NULL DEFAULT '',
    document_id INTEGER,
    note TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX consignor_entries_consignor ON consignor_entries(consignor_id, entry_date)
;
CREATE INDEX consignor_entries_item ON consignor_entries(consignor_id, item)
;
CREATE TABLE consignor_payouts (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    consignor_id INTEGER NOT NULL REFERENCES suppliers(id),
    payout_date TEXT NOT NULL,
    account_id INTEGER NOT NULL REFERENCES money_accounts(id),
    amount INTEGER NOT NULL CHECK (amount > 0),
    entry_id INTEGER REFERENCES account_entries(id),
    reference TEXT NOT NULL DEFAULT '',
    note TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'reversed')),
    reversed_at TEXT,
    reversed_by INTEGER REFERENCES users(id),
    reverse_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE TABLE consignor_payout_entries (
    payout_id INTEGER NOT NULL REFERENCES consignor_payouts(id),
    entry_id INTEGER NOT NULL REFERENCES consignor_entries(id),
    PRIMARY KEY (payout_id, entry_id)
)
;
CREATE TRIGGER consignor_entries_no_update BEFORE UPDATE ON consignor_entries
BEGIN
    SELECT RAISE(ABORT, 'The consignors'' ledger cannot be changed; add an opposite entry instead.');
END
;
CREATE TRIGGER consignor_entries_no_delete BEFORE DELETE ON consignor_entries
BEGIN
    SELECT RAISE(ABORT, 'The consignors'' ledger cannot be changed; add an opposite entry instead.');
END
;
CREATE TRIGGER consignor_payout_entries_no_change BEFORE UPDATE ON consignor_payout_entries
BEGIN
    SELECT RAISE(ABORT, 'A payout is kept as it was; reverse it instead.');
END
;
CREATE TRIGGER consignor_payout_entries_no_delete BEFORE DELETE ON consignor_payout_entries
BEGIN
    SELECT RAISE(ABORT, 'A payout is kept as it was; reverse it instead.');
END
;
CREATE TRIGGER consignment_receipt_lines_no_change BEFORE UPDATE ON consignment_receipt_lines
BEGIN
    SELECT RAISE(ABORT, 'A consignment receipt is kept as it was; reverse it instead.');
END
)SQL";

// 8. The changes of 2026-12-13 (build step 10): handovers and consignor payouts keep what moved in their account's
// currency beside what they settle in the home currency (FR-C10); couriers' fees are owed until paid (FR-D5), those
// settled before this step marked so (D15), and paid by courier payments; store credit paid back (FR-K5); and each
// user's look (FR-T3).
const char *const kMigration8 = R"SQL(
ALTER TABLE handovers ADD COLUMN account_amount INTEGER CHECK (account_amount IS NULL OR account_amount > 0)
;
ALTER TABLE handovers ADD COLUMN rate INTEGER CHECK (rate IS NULL OR rate > 0)
;
ALTER TABLE handovers ADD COLUMN fee_settles INTEGER NOT NULL DEFAULT 1 CHECK (fee_settles IN (0, 1))
;
UPDATE handovers SET fee_settles = 0
;
ALTER TABLE consignor_payouts ADD COLUMN account_amount INTEGER CHECK (account_amount IS NULL OR account_amount > 0)
;
ALTER TABLE consignor_payouts ADD COLUMN rate INTEGER CHECK (rate IS NULL OR rate > 0)
;
ALTER TABLE deliveries ADD COLUMN fee_owed INTEGER NOT NULL DEFAULT 1 CHECK (fee_owed IN (0, 1))
;
UPDATE deliveries SET fee_owed = 0 WHERE status IN ('failed', 'cancelled') OR (status = 'delivered' AND collected <=
    coalesce((SELECT sum(x.amount) FROM handover_deliveries x JOIN handovers h ON h.id = x.handover_id WHERE
    x.delivery_id = deliveries.id AND h.status = 'posted'), 0))
;
CREATE TABLE courier_payments (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    courier_id INTEGER NOT NULL REFERENCES couriers(id),
    payment_date TEXT NOT NULL,
    amount INTEGER NOT NULL CHECK (amount > 0),
    account_id INTEGER NOT NULL REFERENCES money_accounts(id),
    account_amount INTEGER NOT NULL CHECK (account_amount > 0),
    rate INTEGER NOT NULL CHECK (rate > 0),
    entry_id INTEGER REFERENCES account_entries(id),
    reference TEXT NOT NULL DEFAULT '',
    note TEXT NOT NULL DEFAULT '',
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'reversed')),
    reversed_at TEXT,
    reversed_by INTEGER REFERENCES users(id),
    reverse_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX courier_payments_courier ON courier_payments(courier_id, payment_date)
;
CREATE TRIGGER courier_payments_no_delete BEFORE DELETE ON courier_payments
BEGIN
    SELECT RAISE(ABORT, 'A courier payment is kept as it was; reverse it instead.');
END
;
CREATE TABLE customer_paybacks (
    id INTEGER PRIMARY KEY,
    number TEXT NOT NULL UNIQUE,
    customer_id INTEGER NOT NULL REFERENCES customers(id),
    payback_date TEXT NOT NULL,
    method_id INTEGER NOT NULL REFERENCES payment_methods(id),
    account_id INTEGER NOT NULL REFERENCES money_accounts(id),
    currency_code TEXT NOT NULL REFERENCES currencies(code),
    amount INTEGER NOT NULL CHECK (amount > 0),
    rate INTEGER NOT NULL CHECK (rate > 0),
    home_amount INTEGER NOT NULL CHECK (home_amount > 0),
    reference TEXT NOT NULL DEFAULT '',
    note TEXT NOT NULL DEFAULT '',
    entry_id INTEGER REFERENCES account_entries(id),
    status TEXT NOT NULL DEFAULT 'posted' CHECK (status IN ('posted', 'voided')),
    voided_at TEXT,
    voided_by INTEGER REFERENCES users(id),
    void_reason TEXT NOT NULL DEFAULT '',
    created_at TEXT NOT NULL,
    created_by INTEGER REFERENCES users(id)
)
;
CREATE INDEX customer_paybacks_customer ON customer_paybacks(customer_id, payback_date)
;
CREATE TRIGGER customer_paybacks_no_delete BEFORE DELETE ON customer_paybacks
BEGIN
    SELECT RAISE(ABORT, 'Store credit paid back is kept as it was; void it instead.');
END
;
ALTER TABLE customer_allocations ADD COLUMN payback_id INTEGER REFERENCES customer_paybacks(id)
;
CREATE INDEX customer_allocations_payback ON customer_allocations(payback_id)
;
ALTER TABLE users ADD COLUMN look TEXT NOT NULL DEFAULT 'colourful' CHECK (look IN ('colourful', 'plain'))
)SQL";

// 9. The changes of 2026-12-17 (build step 11): what a delivery sale leaves unpaid goes on the customer's account
// instead of to the courier (FR-D6); a free delivery, paid by the shop; and the fees as typed, in any currency
// (FR-D7). Deliveries saved before are the customer's, collected on delivery, in the home currency (D19).
const char *const kMigration9 = R"SQL(
ALTER TABLE deliveries ADD COLUMN on_account INTEGER NOT NULL DEFAULT 0 CHECK (on_account IN (0, 1))
;
ALTER TABLE deliveries ADD COLUMN shop_pays INTEGER NOT NULL DEFAULT 0 CHECK (shop_pays IN (0, 1))
;
ALTER TABLE deliveries ADD COLUMN fee_currency TEXT REFERENCES currencies(code)
;
ALTER TABLE deliveries ADD COLUMN fee_amount INTEGER CHECK (fee_amount IS NULL OR fee_amount >= 0)
;
ALTER TABLE deliveries ADD COLUMN courier_fee_currency TEXT REFERENCES currencies(code)
;
ALTER TABLE deliveries ADD COLUMN courier_fee_amount INTEGER CHECK (courier_fee_amount IS NULL OR courier_fee_amount >= 0)
)SQL";

// A CHECK that a table's stored definition changes after a migration's script: the old text, which must appear once,
// and the new. Every row already meets the new one, so SQLite's procedure for such changes applies: the definition
// is changed in place and the schema version moved on (https://sqlite.org/lang_altertable.html, "otheralter").
struct CheckChange
{
    const char *table;
    const char *from;
    const char *to;
};

// The delivery fee is part of what a sale costs the customer, and cash collected on delivery pays a sale.
const CheckChange kMigration7Checks[] = {
    {"sales", "CHECK (total = goods_total - line_discounts - sale_discount)",
     "CHECK (total = goods_total - line_discounts - sale_discount + delivery_fee)"},
    {"customer_allocations", "CHECK (source_type IN ('payment', 'return'))",
     "CHECK (source_type IN ('payment', 'return', 'delivery'))"},
    {nullptr, nullptr, nullptr},
};

void changeChecks(Database &db, const CheckChange *changes)
{
    if (!changes)
        return;
    const qint64 version = db.scalarInt(QStringLiteral("PRAGMA schema_version"));
    db.exec(QStringLiteral("PRAGMA writable_schema = ON"));
    for (const CheckChange *c = changes; c->table; ++c) {
        const QString table = QString::fromLatin1(c->table);
        QString sql = db.scalar(QStringLiteral("SELECT sql FROM sqlite_master WHERE type = 'table' AND name = ?"), {table})
                          .toString();
        if (sql.count(QString::fromLatin1(c->from)) != 1) {
            db.exec(QStringLiteral("PRAGMA writable_schema = OFF"));
            throw Error(T("db.upgradeFailed").arg(table));
        }
        sql.replace(QString::fromLatin1(c->from), QString::fromLatin1(c->to));
        db.exec(QStringLiteral("UPDATE sqlite_master SET sql = ? WHERE type = 'table' AND name = ?"), {sql, table});
    }
    db.exec(QStringLiteral("PRAGMA schema_version = %1").arg(version + 1));
    db.exec(QStringLiteral("PRAGMA writable_schema = OFF"));
}

struct Migration
{
    const char *script;
    const CheckChange *checks; // changed after the script, or null
};

const Migration kMigrations[] = {
    {kMigration1, nullptr},
    {kMigration2, nullptr},
    {kMigration3, nullptr},
    {kMigration4, nullptr},
    {kMigration5, nullptr},
    {kMigration6, nullptr},
    {kMigration7, kMigration7Checks},
    {kMigration8, nullptr},
    {kMigration9, nullptr},
};

const int kMigrationCount = int(sizeof(kMigrations) / sizeof(kMigrations[0]));

} // namespace

int latestSchemaVersion()
{
    return kMigrationCount;
}

int schemaVersion(Database &db)
{
    return int(db.scalarInt(QStringLiteral("PRAGMA user_version")));
}

bool isSalesManagerDatabase(Database &db)
{
    const qint64 id = db.scalarInt(QStringLiteral("PRAGMA application_id"));
    if (id == kApplicationId)
        return true;
    if (id != 0)
        return false;
    // A new file has no tables at all.
    return db.scalarInt(QStringLiteral("SELECT count(*) FROM sqlite_master")) == 0;
}

void migrate(Database &db, int targetVersion)
{
    if (targetVersion < 0)
        targetVersion = latestSchemaVersion();
    Q_ASSERT(targetVersion <= latestSchemaVersion());
    if (!isSalesManagerDatabase(db))
        throw Error(T("db.notOurs"));
    const int current = schemaVersion(db);
    if (current > latestSchemaVersion())
        throw Error(T("db.tooNew"));
    for (int version = current + 1; version <= targetVersion; ++version) {
        Transaction tx(db);
        db.execScript(QString::fromUtf8(kMigrations[version - 1].script));
        changeChecks(db, kMigrations[version - 1].checks);
        if (version == 1)
            db.exec(QStringLiteral("PRAGMA application_id = %1").arg(kApplicationId));
        db.exec(QStringLiteral("PRAGMA user_version = %1").arg(version));
        tx.commit();
    }
}

} // namespace sm

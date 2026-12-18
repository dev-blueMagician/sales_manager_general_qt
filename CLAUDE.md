# Sales Manager (general, Qt)

A C++/Qt 5 desktop app for one shop of any trade on one Windows PC, using SQLite: the sale screen, stock, suppliers
and purchasing, customers and credit, deliveries, consignment, e-shop commissions, money and reports. The program is
`SalesManager.exe`; the vendor-only licence key generator is `SalesKeygen.exe`.

**The full specification is [docs/REQUIREMENTS.md](docs/REQUIREMENTS.md). Read it before any work.** It holds the
requirements, the user's answers (Q1 to Q4) and the defaults (D1 to D14), the architecture, the data model and the
build order (section 17). Screens follow [docs/UI-DESIGN.md](docs/UI-DESIGN.md).

The references are `../restaurant_manager` (C++/Qt: the model for structure, build, licence and key generator, money
rules, ledgers, backups and packaging) and `../sales manager` (Node/React for a clothing store: the model for the sales
features). **No code is shared with either**; their designs are followed, and Monocypher is vendored from its own
release.

## Status

- 2026-12-06: requirements confirmed. The user chose all four optional parts (selling on credit, deliveries,
  consignment in, e-shop commissions), single-item products in any unit, no tax, and payment in any currency.
- Build step 1 (foundation) done: project, money, quantities and rates, database and migrations, Monocypher,
  licence and key generator (window and command line), the mock key pair, texts and theme, first run, sign in and
  reset codes, users and roles, idle lock, audit log, input helper and hotkeys, Settings > General and Users,
  UI-DESIGN.md. It builds with no warnings and all tests pass.
- Build step 2 (setting up) done: currencies, rates and cash drawers (`CurrencyService`), money accounts, payment
  methods and the insert-only account ledger (`MoneyService`; balances kept by trigger), lists, two-level categories,
  units and locations (`ListService`), products, barcodes with GS1 check digits and in-store EAN-13s, prices and their
  history (`ProductService`), document numbers, and Settings > Currencies, Money accounts and Lists, and Products &
  stock > Products. `Services::firstRun()` seeds the starting lists, accounts and methods from the text file.
- Build step 3 (stock) done: the stock ledger (`StockService`: `receive()` and `issue()` are the building blocks
  other documents use inside their transactions; weighted average cost with the cost adjustment when stock that was
  sold short arrives; levels and values kept by triggers), transfers, opening stock, write-offs and their reversal,
  damaged goods (`DamageService`), stock counts (`CountService`), low stock, movement history, CSV import and export
  (`ProductImport`, `csv.h`), the product picker, and the Stock in and out, Damaged goods, Stock counts, Movements and
  Low stock tabs. Barcode labels moved to step 5, with the receipt printing they share.
- Build step 4 (buying) done: suppliers and supplier items with the price comparison (`SupplierService`), purchase
  orders, purchases with discount and charges spread by value, packs, foreign currency and price change alerts,
  reversals, returns to suppliers as credit notes or refunds (`PurchaseService`), payables kept per currency with
  insert-only allocations, payments in any currency with the agreed amount, credit used oldest first, voids, and
  statements (`PayablesService`); the Suppliers page, the Purchasing page (Orders, Receive goods, Purchases,
  Returns, Payments, Due), the usual supplier on products and Low stock, and the price alert in Settings > General.
  Left for later steps: printing or PDF of purchase orders and statements (step 8, with the other PDFs; statements
  have Save CSV now), labels after a purchase (step 5), overdue bills and price alerts on the home screen (step 8's
  dashboards), and FR-P10's exchange difference, which the profit report (step 8) works out from the rates kept on
  purchases and payments and the allocations between them.
- Build step 5 (selling) done: customers with credit limits, terms and erasing (`CustomerService`), receivables per
  sale with insert-only allocations (`ReceivablesService`), approvals by an admin's PIN or password
  (`ApprovalService`, `ApprovalNeeded`), sales with split payments in any currency, change, rounding, selling on
  credit, damaged goods and voids (`SaleService`), returns, store credit and exchanges (`ReturnService`), receipt and
  label settings (`PrintSettings`), EAN-13 and Code 128 bars (`barcodes.h`); the Home card, Sell page, Sales page
  (Sales, Take a return, Returns), Customers page, Products & stock > Labels, Settings > Selling, the approval dialog
  and the admin's Approval PIN tab; receipts and labels drawn with QPainter, printed or saved as PDF (`printing.h`).
  Clerks take returns against any sale: use `SaleService::saleForReturn()`, not `sale()` (which keeps a clerk to their
  own sales of the day). Screen tests answer the approval dialog with `setApprovalHookForTests()` and the PDF file
  dialog with `ui::setPdfPathForTests()`.
- Build step 6 (money) done: the lock date (`BooksLock`: checked by `StockService` and `MoneyService` and by
  triggers on both ledgers), customer payments in any currency with allocations, voids and statements
  (`CustomerPaymentService`), expenses, with clerks allowed or not (`ExpenseService`), transfers and the owner's
  money (`TransferService`), the day close with cash counts, takings and the clerk's difference limit
  (`DayCloseService`), account history with each entry's document number (`MoneyService::entries()`,
  `entryKindName()`); Customers > Payments and Statement, the Money page (Accounts, Expenses, Transfers, Day close),
  Home's Day close button, the books card in Settings > General and the money card in Settings > Selling; payment
  receipts and day-close slips (`printSlip()` with a `Slip`). Statements print with the reports (step 8).
- Build step 7 (the options) done: couriers, deliveries (waiting, out, delivered, cancelled or not delivered, with the
  goods brought back and what was paid refunded or kept as credit), cash collected on delivery and its handover to
  the drawer (`DeliveryService`); consignment receipts and their reversal, consigned goods with their payout rule
  (`payout.h`) and lowest price, unsold-too-long goods, giving goods back, damaged consigned goods paid for or given
  back, payouts with reversal, and statements (`ConsignmentService`); e-shops with their usual commission, rules for
  a product or a category, listings with their own price, the commission worked out on each sale and return, payments
  in any currency with a difference, and statements (`EshopService`); Settings > Couriers, Sell's "Sold on" and
  Delivery dialog, Sales > Deliveries and Couriers' cash, the Home couriers card, the Consignment page and the
  E-shops page (both admins only), the product Terms tab, the supplier's usual payout, and the receipt's e-shop and
  delivery lines (`ruleedits.h` has the payout rule and commission boxes).
- Build step 8 (reports) done: `ReportService` (`reports.h`; the reports in `reportsales.cpp`, `reportstock.cpp`
  and `reportmoney.cpp`) builds a `Report` of `ReportTable`s of typed `ReportCell`s, a `ReportChart` and notes, for
  R1 to R21, sales by clerk, hour and weekday, couriers and consignors, and the six statements; with periods,
  groupings and comparisons, the profit with every cost and loss (`profit()`), the purchase order document and the
  admin's `dashboard()`. Voided sales and returns count nowhere. The screens: the Reports page (`reportspage.h`), the
  `ReportView` and `ChartView` (QPainter), the admin's Home dashboard, and Print and Save PDF on every statement tab
  and on purchase orders (`ui::addPrintButtons`); reports print on A4 or save as PDF (`printReport`,
  `saveReportPdf`, `reportImages` in `printing.h`). Report filter flags are `FilterProduct` and so on, because
  `ProductFilter` is a struct in `products.h`. A new report goes in `kReports` (`reports.cpp`) with its texts in
  `reportTitles` and `reportAbout`; `tst_reports` builds every one with every grouping.
- Build step 9 (finishing) done: the ledger rules in core (`ledgerProblems()` in `datachecks.h`, which
  `test::invariantProblems()` calls and a restore checks); `BackupService` (`backup.h`: the daily backup with
  `VACUUM INTO` and the last 30 kept, a copy to a folder and the 7-day reminder, the upgrade backup, `check()` on a
  migrated copy, staging as `restore-pending.db` and `.txt`, and `applyStagedRestore()` before the database opens);
  `DemoData` (`demodata.h`: two months of trading on a `FixedClock` of its own, through a second `Services` that
  continues the admin's session with `AccountService::continueSessionOf()`, and a third signed in as the demo clerk;
  `loadDays()` for the speed test); start-up's restore, upgrade and daily backups and the main window's 15-minute
  check; Settings > Backup (with the restore dialog) and Audit log (`backuptabs.h`); the backup alerts on Home;
  `tst_backup` and `tst_speed` (NFR-8: three years of trading, 50,000 products); README.md, docs/SETUP.md,
  docs/GLOSSARY.md, docs/README-release.txt, docs/THIRD-PARTY-NOTICES.txt, `3rdparty/licences`, `tools/package.ps1`
  and `tools/run-dev.cmd`.
- Build step 10 (the changes of 2026-12-13, section 19, from the sales reference's Phase 10) done, in migration 8:
  sorting on every table (NFR-12; `ui::setSortValue`, `ui::setSortReload` and `listOrder()` for lists cut short);
  payments in any currency everywhere (FR-C10: `MoneyService::inAccount()`, the `AccountChooser` widget, handovers
  and consignor payouts keep `account_amount` and `rate`); couriers' fees owed until kept from a handover or paid
  (FR-D5: `deliveries.fee_owed`, `handovers.fee_settles`, `courier_payments` with the "KP" counter, Sales > Courier
  fees; D15 marks what was settled before); store credit paid back (FR-K5: `customer_paybacks` with the "CP"
  counter, allocations naming it in `payback_id`, Customers > Store credit, the payback slip); the customer's
  balance either way with since when and what is overdue, and the list's balance filter (FR-K8:
  `ReceivablesService::account()`, `BalanceFilter`); an exchange's remainder kept as credit (FR-S12); store credit,
  couriers' cash and what is owed to consignors, e-shops and couriers in R18, R21, the profit and the dashboard; and
  the colourful style with each user's choice of the plain one (FR-T3: `users.look`,
  `AccountService::setOwnLook()`, `ui::setLook()`, `resources/colourful.qss` over `style.qss`, the header's style
  button; `MainWindow` applies the user's look and puts the colourful one back when it closes). All ten steps are
  done.
- Build step 11 (the changes of 2026-12-17, section 19, Q5 to Q8, D17 to D19) is **written but not yet built or
  tested** (the toolchain is blocked, below), in migration 9: deliveries for walk-ins, whose address is typed and
  whose courier collects it (FR-D2; the reported error was `sales.deliveryNeedsCustomer` after Sell added a
  pay-the-rest payment); a named customer's delivery on their account, due by their terms and within their credit
  limit (FR-D6: `deliveries.on_account`, `DeliveryInput::onAccount`; `markDelivered` collects nothing); deliveries
  paid by the shop, with no fee on the bill (`shop_pays`), and both fees typed in any active currency at the sale
  date's rate, the typed amounts kept beside the home ones (FR-D7: `fee_currency`, `fee_amount`,
  `courier_fee_currency`, `courier_fee_amount`; `feeInHome()` in `sales.cpp`); the Delivery dialog's Paid by, fee
  currencies and Not paid now; the bill after each sale (FR-S15: `BillDialog` and `showBill()` in `billdialog.h`,
  opened with `open()`; tests set `setBillHookForTests()`); the receipt's free delivery and typed fee; and the navy
  and gold colourful style (FR-T3: `theme.json`, `colourful.qss`, `ui::addShadow()`, `ui::displayLabel()` with
  `FontSize::Display`, `ui::headerIconColor()`, the `check-circle` icon, the logo). New tests: `tst_options`'
  `walkInDeliveries`, `deliveriesOnAccount`, `shopPaysAndFeesInAnyCurrency` and `upgradeKeepsOldDeliveries`;
  `tst_screens`' `deliveriesForAnyone` and `billDialog`. To finish it: build with no warnings, run every test, fix
  what fails, take the screenshots in both styles and look at them, and make `app.ico` again with `tools/makeicon`
  (the logo is now navy and gold).
- Later changes: the schema is released, so a change to it is a new migration at the end of `kMigrations`. As
  document tables are added, extend `kDocumentTables` in `stock.cpp` (document numbers beside movements),
  `kEntryDocuments` in `moneyaccounts.cpp` (document numbers beside account entries), the usage queries in
  `currencies.cpp`, the ledger rules in `datachecks.cpp` and `DemoData::canLoad()`.
- Never give a table column `QHeaderView::ResizeToContents`: in a table on screen Qt then measures every row again
  for each cell set, and the Sales page took 35 seconds to open on the demo data. `ui::stretchColumn()` fits the other
  columns once per pass of the event loop instead (`ColumnFitter` in `uihelpers.cpp`); `tst_screens`'
  `longListsOpenQuickly` times every page with the demo data loaded.
- Widgets made while their parent is showing stay hidden until a queued call shows them, so a layout ignores them
  for a moment: call `show()` on them when adding them (as `ReportView` does with its tables).
- A text key made at run time is marked inline, in the same expression:
  `T(QStringLiteral(SM_TEXT_PREFIX("section.")) + code)`; `tst_texts` misses a marker on a line of its own.
- No "&" in the texts of tabs and buttons: Qt reads it as a shortcut marker and shows "_". Write "and".
- The texts are compiled into smcore's resources: after editing `en.json`, rebuild `src/core` before running tests.
- Python scripts run from a Bash heredoc turn `'\\n'` into a real line break in what they write; put `'\n'` in C++
  code with the Edit tool, and check with `grep -rn "QLatin1Char('$"`.
- In screens, read whether an optional box is in use with `!box->isHidden()`, never `isVisible()`, which is false
  whenever the page itself is hidden.
- `tests/support` has `invariantProblems()`: call it at the end of every scenario that moves stock or money.
- The repository is on GitHub: <https://github.com/dev-blueMagician/sales_manager_general_qt> (branch `main`), first
  pushed on 2026-12-13 after build step 10. Commit and push only when the user asks (D14). `.gitignore` keeps out
  `build/`, `dist/` and every `.exe` and `.dll`; only the mock key pair in `SalesKeygen/` gets through.

## Toolchain (already installed on this PC)

- Qt 5.12.12 with MinGW 7.3, 64-bit: `C:\Qt\5.12.12\mingw73_64` and `C:\Qt\Tools\mingw730_64`. Neither is on PATH;
  in Git Bash: `export PATH="/c/Qt/Tools/mingw730_64/bin:/c/Qt/5.12.12/mingw73_64/bin:$PATH"`.
- `C:\Qt` already has the two hand fixes the Restaurant Manager's CLAUDE.md describes (`bin\qt.conf`, and
  `mkspecs\qconfig.pri` as open source). Don't edit `qconfig.pri`.
- `Qt5Core.dll` has the wrong install path built in, so `qtconf.pri` writes a `qt.conf` beside every program the build
  makes. Programs built elsewhere need `QT_PLUGIN_PATH=C:/Qt/5.12.12/mingw73_64/plugins`.
- Build in Git Bash from the repository root:
  `mkdir -p build && cd build && qmake ../sales_manager.pro && mingw32-make -j8`, then
  `mingw32-make -k check TESTARGS="-o result.txt,txt"` and read `build/tests/*/result.txt` (QtTest prints nothing
  into the Bash tool's pipes; `-k` keeps going after a failing test program). Libraries go to `build/lib`, programs
  to `build/bin`.
- **This PC has an exe-infecting virus (found 2026-12-07): never ship a program built or unzipped on it.** Minutes
  after any .exe is written here, a 779,264-byte read-write-execute section named `UPX1` is added to it, keeping its
  date: every program this build makes, `C:\Qt\Tools\mingw730_64\bin` and `C:\Qt\5.12.12\mingw73_64\bin` programs,
  and `python.exe` (Python 3.14). DLLs were clean. A release zip made straight after linking held a clean
  `SalesManager.exe`, but unzipping it here infected the copy. Releases need a clean PC with Qt and MinGW from the
  official installers. To check a program, list its PE sections: a MinGW program ends with `.tls` or `.rsrc`, never
  `UPX1`. That check misses the virus's second form, seen in .exe files with data appended (such as WinSW, a .NET
  single-file program): the last section is renamed to a second `.rsrc` and grown over the appended data, so the size
  stays the same. Only a byte-for-byte match with the official file proves a program clean. Files without the .exe
  extension (`.node` add-ons, pkg's base binary) matched their official releases.
- **Since 2026-12-17 Defender blocks the infected Qt and MinGW programs** ("Malicious binary reputation"), so nothing
  builds on this PC until it is cleaned (a Defender Offline scan) and Qt, MinGW and Python are reinstalled from the
  official installers. Never add Defender exclusions or restore quarantined files to get round it.
- **Programs freshly built here get held open** for minutes, so the next link fails with "Permission denied" (or a
  run with "Device or resource busy"). On 2026-12-07 the holders were twelve orphaned workers of the infected
  `python.exe` (parent gone since 2026-12-03), stopped with the user's leave; earlier notes blamed `claude.exe`.
  Never stop it. While iterating, build in a folder outside the workspace, such as the session scratchpad:
  `qmake <repo>/sales_manager.pro && mingw32-make -j8` there (`check` works the same); refresh `build/` at the end.
  If it holds a test program even there, link a copy under another name in that test's folder
  (`mingw32-make tst_x.exe DESTDIR_TARGET=tst_x_b.exe`) and run the copy.
- When the PC is short of memory, `-j8` fails with "cc1plus.exe: out of memory" and no "error:" line; use `-j3`, and
  look for `Error` as well as `error:` and `warning:` in the build output.
- **"Permission denied" when linking** means something has the old .exe open. Find out what with
  `powershell -NoProfile -ExecutionPolicy Bypass -File tools\who-locks.ps1 <file>`. On 2026-12-06 and 07 it was the week-old
  Vite dev server and then the `npm run dev:server` (tsx watch) of `../sales manager`, which had every .exe in
  `build` open; the user let Claude stop both. On 2026-12-07 a `python.exe` running another Claude session's
  `tcpserver.py` held the programs of a scratch build; it was left running and copies were linked under other names
  (above). Ask before stopping anyone's process. A short hold right after linking is Defender scanning; build
  again a minute later. A "make" error with no compiler message above it is usually one of these.
- `tst_screens` sets `QT_QPA_FONTDIR` itself, so sizes are measured with real fonts. Its `adminMainWindow` test opens
  every page and tab at 1200 x 720 with long names and fails naming any that would scroll (UI-DESIGN.md, Small
  windows); add new pages to its list.
- The screen tests run on Qt's offscreen platform, where Qt 5.12 crashes in `QMessageBox::showEvent`. Screens ask
  and tell through `ui::confirm()` and `ui::inform()`, which the tests answer with `ui::setDialogHookForTests()`; never
  open a QMessageBox directly. Modal dialogs opened with `exec()` in a test need `closeModalSoon()`.
- To see the screens: `QT_QPA_FONTDIR=C:/Windows/Fonts SM_SCREENSHOT_DIR=<folder> build/tests/tst_screens/tst_screens.exe`
  saves PNGs of them (the offscreen platform has no fonts without `QT_QPA_FONTDIR`).
- To run the app on scratch data: `SALES_MANAGER_DATA_DIR=<folder> build/bin/SalesManager.exe`. This PC's machine
  code is `0W68B-EFR2N-TC1GG-WSBGE`; its development key is in `SalesKeygen/issued_keys.csv`.
- After changing a struct in a core header, qmake's dependency scan can miss the test programs: delete
  `build/tests/*/*.o` if a test crashes oddly.
- The Bash tool can mangle backslashes and complicated quoting in heredocs and `sed`; write files with the Write and
  Edit tools.
- `tools/makeicon` turns `resources/icons/logo.svg` and `keygen.svg` into `app.ico` and `keygen.ico`; build it by hand
  (it isn't part of the tree) after changing a logo.

## Ground rules

- C++11, Qt Widgets, no QML, no Qt Charts (GPL): charts and barcodes are drawn with QPainter. Crypto only from
  Monocypher.
- Money, quantities, rates and percentages are integers (NFR-3): money in minor units, quantities in thousandths,
  rates in 10^-10, percentages in hundredths of a percent. Conversions and splits go through `money.h` (`roundDiv`,
  `mulDiv`, `toHome`, `fromHome`, `splitByWeights`); never use floating point for them.
- Screens hold no SQL and no rules; services in `src/core` do, one transaction per change (`Transaction`), and write
  the audit entry. A service throws `sm::Error` with a message from the text file and, where it helps, the object name
  of the box the problem is about (`Error::field()`), which `MessageLine::showError(error, scope)` puts the cursor in.
- `Database::exec` binds a null QString as empty text; pass `QVariant()` to bind NULL.
- Migrations (`src/core/db/migrations.cpp`) are append-only once released: one per build step for now. Statements in a
  script are separated by a line holding only `;`. No STRICT tables (FR-B7). Ledgers are insert-only, enforced by
  triggers; nothing used is deleted.
- No display text in the code (FR-T1): add it to `resources/texts/en.json` and use `T("section.key")`, or
  `T("key", n)` for one/other forms. A key made at run time is marked with `SM_TEXT_KEY("...")` for each possible
  key, or `SM_TEXT_PREFIX("section.")` for a whole section. `tst_texts` fails on a missing key, an unused text, or any
  `tr(`.
- No fonts or colours in the code (FR-T2): use the label helpers and `ui::themeFont`, `ui::themeColor`,
  `ui::themeIcon` from `theme.h`. Looks that depend on a property (`role`, `state`, `kind`, `accent`, `variant`) are in
  `style.qss` (the plain style), with what differs in the colourful style in `colourful.qss`; change them with
  `ui::setStyleProperty`. Labels show plain text (NFR-6).
- Name widgets for the input helper (UI-DESIGN.md, Input): `new<Thing>`, `save`/`save<Thing>`, `saveNext`,
  `print`, `search` or `<thing>Filter`; a page or tab has a `refresh()` slot. Buttons get their look from their
  name. Form boxes are named after the `Error::field()` values their service uses.
- Screens must work at 1200 x 720; check new ones with the screenshot run.
- The real vendor private key and its log are never committed; only the mock pair in `SalesKeygen/` is. Tests use
  their own key pair (`tests/support`).
- Build in the order of REQUIREMENTS.md section 17. Each step ends with no warnings and every test passing.

# Sales Manager

A desktop app for one shop that buys from suppliers and sells to customers, on one Windows PC. It is meant for any
trade, and covers:

- the sale screen: barcode scanning, discounts, split payments in several currencies, the bill after each sale,
  receipts, voids, returns and exchanges
- products, barcodes, prices and units (pieces, kg, metres, litres), with a stock ledger that can't be edited and
  weighted average cost
- suppliers, purchase orders, purchases on credit, returns to suppliers, supplier payments and statements
- customers, selling on credit, customer payments, store credit and paying it back, and statements
- deliveries with couriers for any customer, collected on delivery or put on the customer's account, paid by the
  customer or free, with fees in any currency; couriers' fees; consignment in, and e-shop commissions
- money accounts, payments in any currency, expenses, transfers and the day close
- reports and the dashboard, with every table sorting by any column
- admins and clerks, each with the navy and gold style or the plain one, the audit log, backups and restore.

It is written in C++11 with Qt 5 Widgets and SQLite, and has no network code. A licence key ties each copy to one PC;
keys come from a separate vendor-only program, `SalesKeygen.exe`.

All ten build steps of the specification are done: version 1.0.0, with the changes of 2026-12-13 (step 10). Step 11,
the changes of 2026-12-17 (deliveries for anyone and on account, free deliveries, fees in any currency, the bill
after a sale, and the navy and gold look), is written and waits to be built and tested on a clean PC.

| Document | What it is for |
| --- | --- |
| [docs/SETUP.md](docs/SETUP.md) | Preparing a PC, building, testing, running, issuing keys and making the release |
| [docs/REQUIREMENTS.md](docs/REQUIREMENTS.md) | The full specification, with the data model and the build order |
| [docs/UI-DESIGN.md](docs/UI-DESIGN.md) | How the screens look and behave |
| [docs/GLOSSARY.md](docs/GLOSSARY.md) | The words the app uses, for the people who use it |
| [docs/README-release.txt](docs/README-release.txt) | The README that goes to shops in the release |
| [SalesKeygen/README.md](SalesKeygen/README.md) | The mock key pair, and activating a PC for development |
| [CLAUDE.md](CLAUDE.md) | Notes for working on the code |

## Building

You need Qt 5.12 with MinGW 7.3, 64-bit (Qt Widgets, Qt SQL with SQLite, Qt Print Support and Qt SVG). The project is
built with qmake. In Git Bash:

```sh
export PATH="/c/Qt/Tools/mingw730_64/bin:/c/Qt/5.12.12/mingw73_64/bin:$PATH"
mkdir -p build && cd build
qmake ../sales_manager.pro
mingw32-make -j8
mingw32-make -k check TESTARGS="-o result.txt,txt"
```

Programs go to `build/bin`, and each test program writes its results to `build/tests/<test>/result.txt`.
[docs/SETUP.md](docs/SETUP.md) has the details, including the two fixes this Qt install needs.

## Running a development build

The data folder is `%APPDATA%\SalesManager`, unless `SALES_MANAGER_DATA_DIR` names another. To try the app without
touching real data:

```sh
SALES_MANAGER_DATA_DIR="$HOME/sm-try" build/bin/SalesManager.exe
```

Activate it with a key from the mock key pair for the machine code it shows ([SalesKeygen/README.md](SalesKeygen/README.md)),
then complete the first run. **Settings > Backup > Load demo data** then fills the empty database with two months of
example trading, and adds the clerk `clerk` with the password `demo-clerk-1`.

## Repository layout

| Folder | What it holds |
| --- | --- |
| `src/core` | Every rule, check, conversion and audit entry (the `smcore` library, no widgets) |
| `src/app` | The screens and dialogs (the `smapp` library) |
| `src/main` | `SalesManager.exe` |
| `keygen` | `SalesKeygen.exe`, the vendor's licence key and reset code generator |
| `SalesKeygen` | The mock development key pair and its log |
| `resources` | The texts (`texts/en.json`), the theme (`theme.json`, `style.qss`, `colourful.qss`) and the icons |
| `tests` | QtTest programs for the rules, the database, the licence, the texts and every screen |
| `3rdparty/monocypher` | Monocypher 4.0.2, the only source of cryptography |
| `tools` | `package.ps1` (the release zip), `run-dev.cmd`, `who-locks.ps1`, `makeicon` (the .ico files) |
| `docs` | The specification, the screen design, the setup guide, the glossary, and the release's README and notices |
| `3rdparty/licences` | The GPL and LGPL version 3 texts the release carries |

## Making the release

```sh
powershell -NoProfile -ExecutionPolicy Bypass -File tools/package.ps1
```

makes `dist\SalesManager-1.0.0.zip` from `build/`: the program, the Qt files it needs, the text and theme files, the
shop's README, the glossary, the notices and the licence texts. `SalesKeygen.exe`, key files and logs never go in.

## Before giving it to a shop

`src/core/licence/vendorpublickey.h` holds the public half of a **mock** vendor key pair, whose private key and
passphrase are in this repository. Replace it with a real key pair first, as [SalesKeygen/README.md](SalesKeygen/README.md)
explains. Until then `tools/package.ps1` refuses to make a release, unless given `-AllowMockKey` for a test zip whose
name ends in `-MOCK-KEY`.

## Data safety

- The data is one SQLite file, `sales.db`, in `%APPDATA%\SalesManager`. The ledgers (stock movements, account
  entries, allocations) are insert-only, enforced by triggers, and stock levels and balances are kept equal to them.
- A daily backup is made with `VACUUM INTO` in the data folder's `backups`, keeping the last 30; admins copy one to
  a USB stick from Settings > Backup, and Home reminds them weekly.
- A restore checks the backup thoroughly (integrity, foreign keys, the ledger rules, an active admin) before the
  admin's password, and again at the next start, and keeps the data as it was.
- Older data is copied to `backups\sales-before-upgrade-<date>-schema<N>.db` before a new version brings it up to
  date.

## Third-party software

Qt 5.12 (LGPL version 3), SQLite (public domain), the MinGW-w64 and GCC runtimes, and Monocypher (BSD 2-clause or CC0).

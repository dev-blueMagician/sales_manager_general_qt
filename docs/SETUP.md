# Setting up, building, running and issuing keys

For whoever builds Sales Manager, tries it, issues licence keys and makes the release for a shop. Everything here
works offline once the tools are on the PC. [CLAUDE.md](../CLAUDE.md) has more detail for working on the code, and
[REQUIREMENTS.md](REQUIREMENTS.md) is the full specification.

## 1. What you need

| | |
| --- | --- |
| Windows | 10 or 11, 64-bit |
| Qt | 5.12.12 for MinGW 7.3.0 64-bit, in `C:\Qt\5.12.12\mingw73_64` |
| Compiler | MinGW 7.3.0 64-bit, in `C:\Qt\Tools\mingw730_64` (comes with Qt) |
| Shell | Git Bash, from Git for Windows |
| Room | about 6 GB for Qt and 1 GB for a build |

## 2. Preparing a PC

### 2.1 Qt and the compiler

Either copy `C:\Qt` from a PC that already has it (zip it, carry it over, unzip it to `C:\Qt`), or run Qt's offline
installer for 5.12.12 and tick **Qt 5.12.12 > MinGW 7.3.0 64-bit** and **Developer and Designer Tools > MinGW 7.3.0
64-bit**, installing into `C:\Qt`.

This Qt needed two small fixes, which a copied `C:\Qt` already has:

- `C:\Qt\5.12.12\mingw73_64\bin\qt.conf` holding `[Paths]` and `Prefix=..`. Without it, `qmake -query
  QT_INSTALL_PREFIX` shows `c:/Users/qt/work/install`.
- `C:\Qt\5.12.12\mingw73_64\mkspecs\qconfig.pri` with `QT_EDITION = OpenSource` and `QT_LICHECK =`, as the
  open-source installer would have written. Without it qmake stops with "Qt license file was not found".

`Qt5Core.dll` still has the wrong install path built in, so the build writes a `qt.conf` beside every program it
makes; a program built somewhere else needs `QT_PLUGIN_PATH=C:/Qt/5.12.12/mingw73_64/plugins`.

### 2.2 The tools on the path

Neither Qt nor MinGW is on the PATH. In each Git Bash window, first:

```sh
export PATH="/c/Qt/Tools/mingw730_64/bin:/c/Qt/5.12.12/mingw73_64/bin:$PATH"
```

## 3. Building

From the repository root:

```sh
mkdir -p build && cd build
qmake ../sales_manager.pro
mingw32-make -j8
```

The libraries go to `build/lib`, and `SalesManager.exe` and `SalesKeygen.exe` to `build/bin`. A clean build has no
warnings.

- On a PC short of memory, `-j8` fails with "cc1plus.exe: out of memory": use `-j3`.
- "Permission denied" when linking means a program still has the old `.exe` open. `tools\who-locks.ps1 <file>` says
  which (`powershell -NoProfile -ExecutionPolicy Bypass -File tools\who-locks.ps1 build\bin\SalesManager.exe`).
  Close it, or wait a minute if it is the virus scanner, and build again.
- After changing a struct in a header of `src/core`, delete `build/tests/*/*.o` if a test crashes oddly.

## 4. Running the tests

```sh
cd build
mingw32-make -k check TESTARGS="-o result.txt,txt"
grep -h "^Totals" tests/*/result.txt
```

Each test program writes its results to `build/tests/<program>/result.txt` (QtTest prints nothing into Git Bash's
pipes); `-k` goes on after a failing program. There are 16 programs: the money rules, the licence, the database,
accounts, setting up, products, stock, buying, selling, money, the options, reports, backups and demo data, speed,
the texts and every screen. `tst_speed` takes about half a minute: it makes three years of trading and 50,000 products and
times the reports, the search and a sale (NFR-8).

To look at the screens without starting the app, save pictures of them:

```sh
mkdir -p ~/shots
QT_QPA_FONTDIR=C:/Windows/Fonts SM_SCREENSHOT_DIR=~/shots build/tests/tst_screens/tst_screens.exe
```

## 5. Running the app

### 5.1 On a data folder of its own

The app keeps its data in `%APPDATA%\SalesManager`, unless `SALES_MANAGER_DATA_DIR` names another folder. Use
another folder to try things, so real data is never touched:

```sh
SALES_MANAGER_DATA_DIR="$HOME/sm-try" build/bin/SalesManager.exe
```

or, from a Command Prompt, `tools\run-dev.cmd` (it uses `%USERPROFILE%\SalesManager-dev`, or the folder given).

### 5.2 The first start

1. **Activate**: the app shows this PC's machine code. Issue a key for it with the mock key pair (section 6) and paste
   it in. A new data folder asks again; the same key works.
2. **First run**: the shop's name, the home currency, and the first admin's username and password (8 characters or
   more, not the username).

### 5.3 Demo data

In a new data folder, after the first run: **Settings > Backup > Load demo data**. It fills the empty database with
two months of trading up to today: suppliers in the home currency and another, products in pieces, kilograms and
metres, purchases and payments, sales by the admin and a clerk in cash (both currencies), by card and on account,
deliveries, returns, customer payments, expenses, transfers, a stock count, consigned goods and an e-shop. It adds
the clerk:

| Username | Password |
| --- | --- |
| `clerk` | `demo-clerk-1` |

It refuses a database that already holds anything but the first admin and the settings.

### 5.4 Useful keys

F1 lists them all. Ctrl+1 to Ctrl+0 open the pages, Ctrl+N starts something new, Ctrl+S saves, Ctrl+Enter saves and
starts the next, Ctrl+F goes to the search box, F5 refreshes, Ctrl+P prints, Ctrl+L locks the screen.

## 6. Issuing keys with SalesKeygen

`SalesKeygen.exe` is the vendor's program: it is never given to a shop and never put in the release.

### 6.1 The key file

- For development, open `SalesKeygen\vendor_private.smkey` in the repository, the **mock** key pair, with the
  passphrase `mock-sales-passphrase-2026` ([SalesKeygen/README.md](../SalesKeygen/README.md)).
- For shops, create a real key pair once with **Create new key pair...** and a long, secret passphrase. It is saved in
  `Documents\SalesKeygen`, outside the repository. Keep a copy offline: **losing the private key file means no more
  keys can be issued** for builds that have its public key.

### 6.2 A licence key

Choose **Licence key, from a machine code**, paste the shop's code, write a note for the log (such as the shop's
name), press **Issue** and give the passphrase. Then **Copy**, or **Save as file...** to send `licence.key`. Every key
issued is logged in `issued_keys.csv` beside the key file.

From a shell:

```sh
SALESKEYGEN_PASSPHRASE="mock-sales-passphrase-2026" build/bin/SalesKeygen.exe issue <machine code> \
    --key SalesKeygen/vendor_private.smkey --note "Laptop, development"
```

### 6.3 A password reset code

When a shop's admins have all forgotten their passwords, the app's **Forgot password...** shows a 30-character
request. Choose **Password reset code, from a reset request**, paste it, tick that you have confirmed who is asking,
and issue the code. The shop types it in and sets a new password.

### 6.4 Before the app goes to a shop

1. Create the real key pair (6.1).
2. Put the line SalesKeygen shows into `src/core/licence/vendorpublickey.h` as `SM_VENDOR_PUBLIC_KEY`, leaving
   `SM_MOCK_VENDOR_PUBLIC_KEY` as it is.
3. Rebuild and run the tests. Keys made with the mock pair stop working in this build.

## 7. Making the release

Build in `build/` first, with the tests passing, then from the repository root:

```sh
powershell -NoProfile -ExecutionPolicy Bypass -File tools/package.ps1
```

It makes `dist\SalesManager-<version>.zip` (the version is `SM_VERSION` in `common.pri`), holding:

- `SalesManager.exe`, the Qt libraries and plugins `windeployqt` gathers (only the SQLite driver), the compiler's
  runtime and a `qt.conf`
- `texts\en.json` and `theme.json`, which the shop may edit to change wording, colours and fonts
- `README.txt` (from `docs/README-release.txt`), `GLOSSARY.txt`, `THIRD-PARTY-NOTICES.txt` and the `licences` folder.

It stops if the vendor public key is still the mock one; `-AllowMockKey` makes a test release whose name ends in
`-MOCK-KEY`. It also stops if anything of the vendor's or of a shop's got in: `SalesKeygen`, key files, the log,
`licence.key`, data, backups or logs.

Before handing it over, unzip it on a PC without Qt (or in a new folder with nothing on the PATH), start
`SalesManager.exe`, activate it and check the sale screen and a receipt PDF.

## 8. Changing texts and the look

- Every text on the screens is in `resources/texts/en.json`, compiled into the program. After editing it, rebuild
  `src/core` before running the tests; `tst_texts` fails on a missing or unused text.
- Colours, fonts and sizes are in `resources/theme.json`, and looks that depend on a state in `resources/style.qss`
  (the plain style), with `resources/colourful.qss` laid over it for the colourful style.
- A copy of `en.json` in a `texts` folder beside the program, or of `theme.json` beside it, overrides the built-in
  one, without rebuilding.

## 9. When something goes wrong

| What you see | What to do |
| --- | --- |
| The program starts and nothing shows | It can't find Qt's plugins: a development build needs its `qt.conf` (the build writes it) or `QT_PLUGIN_PATH`. |
| "Permission denied" when linking | Something has the old program open: see section 3. |
| "This data was saved by a newer version" | Install that version, or restore a backup made by this one. |
| The daily backup failed (on Home) | `sales.log` in the data folder says why; often the disk is full or the backups folder can't be written. |
| A restore was refused | The backup failed a check, and nothing changed. The message says which check. |
| The licence key isn't accepted | It was made for another machine code, or with a key pair this build doesn't have. |

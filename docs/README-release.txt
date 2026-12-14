SALES MANAGER
=============

Sales Manager runs one shop on one Windows PC: the sale screen, stock, suppliers and buying, customers and selling
on credit, deliveries, consignment, e-shops, money and reports. It needs no internet.

GLOSSARY.txt explains the words the app uses.


1. STARTING IT
--------------

1. Unzip this folder somewhere it can stay, such as C:\SalesManager. Keep all the files together.
2. Double-click SalesManager.exe. To make a desktop shortcut, right-click it and choose Send to > Desktop.
3. The first time, it shows "Activate Sales Manager" and this PC's machine code (20 letters and digits). Send the
   code to your supplier of Sales Manager. Paste the licence key they send back, or choose Load from file, and press
   Activate. The key is for this PC only and doesn't expire.
4. Then give the shop's name, the home currency (the one your prices and books are in) and the first admin's username
   and password. Keep the password somewhere safe.


2. THE FIRST DAY
----------------

As an admin, before selling:

- Settings: the shop's address and phone (they go on receipts), other currencies and their rates, money accounts
  and payment methods, lists (categories, brands, units, locations, reasons), receipts, and users for the clerks.
- Products & stock: add the products, or import them from a CSV file, and enter what is on hand as opening stock.
- Suppliers: the shops and firms you buy from.

Then sell from Sell. At the end of the day, Day close counts the cash in the drawer.

Press F1 at any time for the keys: Ctrl+1 to Ctrl+0 open the pages, Ctrl+N starts something new, Ctrl+S saves,
Ctrl+F goes to the search box, F5 shows the latest figures, Ctrl+L locks the screen.


3. YOUR DATA AND BACKUPS
------------------------

The data is in the folder %APPDATA%\SalesManager (type it in File Explorer's address bar):

  sales.db       everything the shop has entered
  backups\       the daily backups
  licence.key    this PC's licence key
  sales.log      notes for your supplier if something goes wrong

- A daily backup is made by itself, the first time the app starts each day. The last 30 are kept in backups\.
- At least once a week, copy a backup away from the PC: Settings > Backup > Back up to a folder, and choose a USB
  stick or another disk. The Home page reminds admins when the last copy is more than 7 days old. A backup that
  stays on this PC is lost with it.
- To go back to a backup: Settings > Backup > Restore a backup. It is checked first and shows what it holds; then
  you type your password and the app starts again with it. Sign in with an account from the backup. The data as it
  was is kept in backups\ as sales-before-restore-<date and time>.db, so a restore can be undone the same way.
- Nothing that has been used is ever deleted: mistakes are voided or reversed, so the history stays complete.


4. A NEW PC, OR WINDOWS REINSTALLED
-----------------------------------

The licence key belongs to the PC. A new PC, a new system disk or a reinstalled Windows has a new machine code.

1. On the old PC, make a backup to a USB stick (Settings > Backup > Back up to a folder).
2. On the new PC, unzip Sales Manager and start it. Send the new machine code to your supplier and activate.
3. Do the first run with any name and password, then Settings > Backup > Restore a backup, and choose the backup on
   the USB stick. After the restart, sign in with your usual account.


5. A FORGOTTEN PASSWORD
-----------------------

Another admin can set a new password for anyone in Settings > Users. If no admin can sign in: on the sign-in screen
choose Forgot password..., send the request it shows to your supplier, and type the reset code they send back. You
then set a new password.


6. A NEW VERSION
----------------

Close Sales Manager and replace the files in its folder with the new ones. The data stays where it is. The first
time the new version opens older data, it keeps a copy as backups\sales-before-upgrade-<date>-schema<N>.db.


7. TRYING IT OUT
----------------

Settings > Backup > Load demo data fills an empty database with two months of made-up trading, and adds a clerk
"clerk" with the password "demo-clerk-1". Use it only in a separate data folder, never with real data. To start
Sales Manager on a separate folder, make a file try.cmd beside SalesManager.exe holding these two lines, and
double-click it:

  set SALES_MANAGER_DATA_DIR=%USERPROFILE%\SalesManager-try
  start "" "%~dp0SalesManager.exe"

It asks for the licence key again there; the same key works.


8. WORDING AND COLOURS
----------------------

The texts on the screens are in texts\en.json, and the colours and fonts in theme.json. They can be edited with a
text editor (keep a copy first); the app reads them when it starts.


9. LICENCES
-----------

Sales Manager uses Qt, SQLite, the MinGW-w64 and GCC runtimes and Monocypher. THIRD-PARTY-NOTICES.txt says what
each is and where its source can be had; the licence texts are in the licences folder.

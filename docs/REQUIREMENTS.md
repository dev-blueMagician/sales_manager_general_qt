# Sales Manager: requirements and architecture

Status: **confirmed**, 2026-12-06. The user answered Q1 to Q4 (section 19): selling on credit, deliveries,
consignment in and e-shop commissions are all in; products are single items in any unit; no tax; customers pay in
any currency. The defaults D1 to D14 stand until the user changes them.

**Changed at the user's request on 2026-12-13** (section 19, "Changes of 2026-12-13"), bringing in the changes the
client made to the sales reference that day: every table sorts by its columns (NFR-12); every payment can be made in
any currency, with couriers' fees kept until paid (FR-C10, FR-D5); a customer's store credit can be paid back, and
the customer's account shows one balance either way (FR-K5, FR-K8); the colourful style is the standard look, and each
user can choose the plain one (FR-T3). The reference's listing of each size and colour on e-shops doesn't apply,
because products here are single items (Q2).

**Changed at the user's request on 2026-12-17** (section 19, "Changes of 2026-12-17"): a delivery no longer needs a
named customer, which fixes the error at Complete for a walk-in's delivery (FR-D2); what a delivery sale leaves unpaid
is collected by the courier or put on the customer's account, chosen for each sale (FR-D6); the delivery is paid by
the customer or by the shop, and its fees can be typed in any currency (FR-D7); a bill dialog in the manner of
Material Design follows every sale, as the sales reference's receipt dialog does (FR-S15); and the standard look is a
navy and gold one (FR-T3).

Items are required unless marked *(Should)*, which are built last within their step if time is short, or *(Could)*,
which wait until after the first release unless there is time. Items marked **(Q1)** to **(Q4)** were settled by
those questions in section 19.

## 1. Product

A Windows desktop app for **one shop that buys goods from suppliers and sells them to customers**, used on one PC by
the owner or manager and the sales clerks. It is meant for any trade: a hardware store, a grocery or mini-market,
stationery, electronics, cosmetics, spare parts, or a small wholesaler. It covers:

- the sale screen at the counter: barcode scanning, split payments in several currencies, receipts, voids, returns
  and exchanges
- products, barcodes and prices, and a stock ledger that can't be edited, valued at weighted average cost
- suppliers, purchase orders, purchases on credit, returns to suppliers, supplier payments and statements
- customers, selling on credit, customer payments and statements (Q1)
- deliveries with couriers and cash on delivery, consignment in, and e-shop commissions (Q1)
- money accounts (cash drawers, bank, card terminal), expenses, transfers and the day close
- reports and a home dashboard
- admins and clerks, the audit log, backups and restore.

It works offline and contains no network code. Each copy runs only on the PC its licence key was issued for.

**Technology:** C++11 with Qt 5.12 Widgets (tested on 5.12.12 with MinGW 7.3, 64-bit), SQLite through Qt's built-in
driver, and Monocypher for cryptography. Built with qmake. Section 16 has the details.

**Who uses it:** Admins (the owner or manager) and Clerks (sales staff), each signing in with their own password on
the same PC (section 3).

**Language:** English. Every text comes from a text file, so a translation can be added without changing code
(FR-T1, D4).

**Tax:** none. Prices are final and receipts show no tax (Q3).

### 1.1 Where the requirements come from

This is a new program. It shares no code with either reference; it follows their designs.

| Reference | What is taken from it |
| --- | --- |
| Restaurant Manager (`../restaurant_manager`, C++/Qt) | The structure and build (a core library, a screens library, the program, the key generator and the tests, built with qmake); the licence, the key generator and password reset codes; admins and clerks; the money rules (integer amounts, rates and quantities, one rounding function, each entry keeping its own rate); insert-only ledgers kept by triggers; weighted average cost; backups and restore; the text and theme files; the hotkeys; demo data; the release zip |
| Sales Manager (`../sales manager`, Node/React, for a clothing department) | The sales features: the sale screen, split payments and change, money accounts, the stock ledger with locations and damaged goods, purchases on credit paid from several accounts, returns to suppliers, customers, customer returns and exchanges, voids, approvals, the day close, expenses and transfers, and most of the reports |

**Left out of the sales reference because they are for clothing:**

- size and colour variants, size scales, colours, and SKUs made from them (Q2 asks whether a general kind of variant
  is wanted)
- height and weight on every sale, the measurement history, "for someone else" lines, the size advisor and the size
  report
- customer photos, and the photo consent that went with the measurements
- gender, season, collection and material on products, and clothing reasons such as "torn" or "wrong size" (the
  reason lists start with general reasons and can be edited)
- markdown suggestions by season (slow movers stay, R12).

**Left out because they belong to its two-PC web design:** the Windows service, the clerk's browser PC, live updates
between PCs, devices and seats in the licence, approval requests sent to another PC, HTTPS, the installer's network
and power settings, the training copy on a second port (demo data in a separate data folder replaces it, as in the
Restaurant Manager), automatic copies to a USB drive, Excel workbooks (CSV and PDF instead), and each user's own
language and accent colour (D4, D5). Each user's choice of the colourful or the plain style is in (FR-T3, changed on
2026-12-13).

**Specific to that store's business rather than to clothing, offered as options, and all chosen (Q1):**
deliveries with couriers and cash on delivery, consignment in, and e-shop commissions (section 10).

**Left out of the restaurant reference:** the menu, recipes, prep recipes, food cost, rooms and tables, bills, the
daily sales sheet, dish prices in two currencies (Q4), and stock counts that close dates (live selling needs FR-G12
instead).

## 2. Licence and key generator

The scheme is the Restaurant Manager's. This product has its own key pair, key generator and machine code, so a key
for one product never opens the other, even when the same vendor makes both.

```text
  Shop PC                                          Vendor
  -------                                          ------
  App shows machine code  ---- copy & send ---->   SalesKeygen.exe + private key file
                                                     signs the machine code
  App checks the key      <--- licence key -----   (about 100 characters)
  with the public key
  built into the app
```

- **FR-L1** On every start the app works out the PC's **machine code**: 20 characters, shown as `7KD2M-Q9X4T-...`.
  - It is a BLAKE2b hash of the Windows machine ID (MachineGuid) and the serial number of the system drive, with
    this product's name in the hash, so the same PC has a different code here than in the Restaurant Manager.
  - It uses digits and capital letters that can't be confused (Crockford's base 32: no I, L, O or U). Its last
    character is a check character (Luhn mod 32), so the key generator rejects a mistyped code.
  - It stays the same after RAM, network card, USB or Windows update changes. It changes after Windows is
    reinstalled or the system disk is replaced or reformatted, and a new key is then needed. The data is not
    affected.
- **FR-L2** Without a valid key the app shows only the **activation screen**: the machine code with a Copy button,
  a box to paste the key, a button to load a key from a file, and Activate. Nothing else is reachable from it.
- **FR-L3** A **licence key** is an Ed25519 signature, made with the vendor's private key, over a message that names
  this product and the machine code. The app holds only the public key, so it can check keys but can't make them.
  - A key is 103 characters, meant to be copied and pasted (by email or chat), not typed. A short typeable key would
    need a secret inside the program, and anyone who dug it out could make unlimited keys.
  - Keys are permanent (D3).
- **FR-L4** The key is saved as `licence.key` in the data folder and checked on every start. If the machine code
  changes, the app returns to the activation screen and shows the new code. The data is untouched.
- **FR-L5** The **key generator**, `SalesKeygen.exe`, is a separate windowed program for the vendor only, never
  shipped to shops. It can:
  - create the vendor key pair, once. The private key file is encrypted with a passphrase of at least 12
    characters (Argon2id and XChaCha20-Poly1305), is never overwritten, and lives in a folder the vendor chooses,
    by default `Documents\SalesKeygen`, outside the build folder and the repository
  - open the key file, asking for the passphrase
  - issue a licence key from a machine code
  - issue a password reset code from a reset request (FR-A5), after the vendor ticks that they have confirmed who
    is asking
  - log every key and code it issues (when, what, the machine code, and the vendor's note such as the shop's name)
    in `issued_keys.csv` beside the private key file
  - copy the result, or save it as `licence.key`.
- **FR-L6** The public key is compiled in from `src/core/licence/vendorpublickey.h`. The key generator shows the line
  to paste there when it creates the key pair. A build with the all-zero placeholder accepts no key. A new key pair
  means rebuilding, and every shop then needs a new key. **Losing the private key file means no new keys can be
  issued** for that build, so the vendor keeps a copy offline.
- **FR-L7** A **mock** development key pair is committed in `SalesKeygen/`, with its passphrase in its README and
  its own `issued_keys.csv`, so the project can be built and activated from the repository alone. `.gitignore` lets
  no other key file or log through. `tools\package.ps1` refuses to make a release that still has the mock public
  key unless it is told to (`-AllowMockKey`), and such a zip's name ends in `-MOCK-KEY`.

## 3. Users and security

- **FR-A1** **First run.** After activation, with no user yet, the app asks for the shop's name, the home currency
  (FR-C1), and the first admin's username and password, entered twice. There is no default password. A password has
  at least 8 characters and isn't the same as the username.
- **FR-A2** **Sign in** with username and password. Failed tries are counted per user: after 5 in a row the app makes
  that user wait 30 seconds, and the wait doubles after each further failure, up to 15 minutes. The count survives
  restarting the app. An unknown username and a wrong password get the same message.
- **FR-A3** **Users** have a username (unique, ignoring capitals), a role (**Admin** or **Clerk**), a password and an
  active flag. There is always at least one active admin. Admins add users, change their role, set a new password
  for them and deactivate them in Settings > Users. A user who has signed in is never deleted.
- **FR-A4** **What each role can do.** "Approval" means FR-A8. "Setting" means off by default, and an admin can allow
  it for clerks.

  | Action | Admin | Clerk |
  | --- | --- | --- |
  | Sell, take payments, print receipts | yes | yes |
  | Discount up to the clerk's limit (10% by default) | yes | yes |
  | A bigger discount, or a price below the selling price | yes | approval |
  | Sell more than is on hand | yes, with a reason | approval |
  | Sell on credit to a named customer, within their credit limit (Q1) | yes | yes |
  | Go over a customer's credit limit (Q1) | yes, after a warning | approval |
  | Customer return within the return period, with the sale | yes | yes |
  | A return after the return period, or without the sale | yes | approval |
  | Void a sale (same day only) | yes | approval |
  | Add and edit customers; take customer payments (Q1) | yes | yes |
  | Customer statements; void customer payments | yes | no |
  | Report a damaged item | yes | yes (an admin decides what happens to it) |
  | Deliveries: courier, status, cash handed over by the courier | yes | yes |
  | E-shop orders (entered as sales on the e-shop's channel) | yes | yes, without seeing commissions |
  | E-shops' commission rules, listings and payments | yes | no |
  | Consignment receipts, giving goods back, consignor payouts | yes | no |
  | Day close and cash count | yes | yes |
  | See products, stock and selling prices | yes | yes |
  | See costs, profit, supplier balances, money accounts and reports | yes | no: only their own sales today |
  | Products and prices, stock counts and write-offs, suppliers, purchasing, supplier payments | yes | no |
  | Expenses | yes | setting (from the home cash drawer only) |
  | Settings, users, currencies and rates, payment methods, money accounts, backup, audit log | yes | no |

- **FR-A5** **Forgotten password.**
  - A clerk asks an admin to set a new one.
  - An admin asks another admin. If there is none, the sign-in screen's "Forgot password" shows a 30-character
    **reset request**: the machine code, a random part and a check character. The vendor's key generator signs it,
    and the **reset code** it returns lets an admin account be given a new password.
  - A reset code works on this PC only, works once, and stops working as soon as a new request is made. The vendor
    should confirm who is asking before issuing one.
- **FR-A6** **Idle lock.** After a time without input (10 minutes by default, settable from 1 to 60) a lock screen
  covers the window and asks for the signed-in user's password. Work in an open form is kept underneath. Ctrl+L locks
  at once. **Sign out** returns to the sign-in screen, so another user can sign in on the same PC. *(Should)* The lock
  screen also offers Sign out, after warning that unsaved work is lost.
- **FR-A7** Anyone can **change their own password** (the current one is required) and username.
- **FR-A8** *(Should)* **Approvals.** Each admin can set a **PIN** of 4 to 6 digits. When a clerk does something that
  needs approval, a dialog says what and why, such as "A discount of 20% is over the clerk's limit of 10%". An admin
  picks their name and types their PIN or password, and the clerk can add a note.
  - An approval is for that one action and is used up when the action is saved.
  - Each approval is recorded: who asked, who approved, what, how much and the note.
  - After 5 wrong PINs in 10 minutes, approval by PIN stops for the rest of those 10 minutes; the admin's password
    still works.
  - An admin's own actions need no approval.
- **FR-A9** **Audit log.** It records who did what and when:
  - activation, sign-ins, failed sign-ins, sign-outs, locks, password changes and resets, users, approvals
  - every document saved, voided or reversed, price changes, stock write-offs and counts
  - settings changes, backups and restores.

  It never records passwords, PINs, keys or codes, and for customers only which fields changed, never their values.
  Admins can view it and filter it by dates, user, action and words in the details.
- **FR-A10** Every record keeps who made it and when.

## 4. Texts, appearance and input

These follow the Restaurant Manager's version 2.

- **FR-T1** **Every text the app shows comes from a text file**, `texts/en.json`, not from the program code. The code
  refers to each text by a key, such as `sale.complete`.
  - The file is built into the program. A file of the same name in a `texts` folder beside the program takes its
    place, so wording can be corrected, or a translation made, without rebuilding.
  - A missing text falls back to the built-in English, then to its key.
  - Texts that depend on a number have a form for one and a form for more ("1 item", "3 items").
  - The `SALES_MANAGER_LANGUAGE` environment variable picks another file (`texts/<language>.json`); without it,
    English is used.
  - Not in the file: what users type, audit log details (stored records), and the database's own rule messages (a
    safety net users don't normally see).
- **FR-T2** **Fonts and colours are set in one place**, `theme.json`, built in and replaceable in the same way.
  - Two font styles (**text** and **heading**) and three sizes (**small**, **normal**, **large**). Each screen element
    uses one combination, as listed in `docs/UI-DESIGN.md`.
  - Colours are named, such as `primary` or `danger`. A style sheet built into the program (`style.qss`, on Qt's
    Fusion style) gives each kind of widget its look from those names.
  - Icons are the program's own SVG line drawings, drawn in theme colours. The program icon is made from its logo.
- **FR-T3** **The colourful style** (changed on 2026-12-13, from the sales reference): the standard look. The left-hand
  menu is on a deep shade of the primary colour, with each page's icon in a colour of its own; the header, page
  titles, card headings and table headings are tinted with the primary colour; and the home page's figures are in
  their cards' colours.
  - *Changed on 2026-12-17:* the colourful style is now **navy and gold**, for a refined, premium look. The primary
    colour is a deep navy and the accent a soft gold. The left-hand menu and the header are deep navy, the menu's
    icons and the chosen page's marker gold; the chosen tab, the box being typed in and the home page's figures are
    marked in gold. Cards and dialogs are white with rounded corners, and the cards that hold figures have a soft
    shadow, in the manner of Material Design. The plain style keeps its plain surfaces, with the navy primary colour.
  - Each user can choose the **plain style** instead, the look before this change, in the header beside Password. The
    choice is kept with their account and applies as soon as it is made; the sign-in screen and first run use the
    colourful style.
  - Both styles take their colours from `theme.json`. Receipts, labels, reports and anything else printed stay black
    on white.
- **FR-X1** **Every choice list can be searched by typing.** Items containing what was typed, anywhere and ignoring
  capitals, are listed at once, and Enter picks the highlighted one. Where a new item can be made, such as a customer
  on a sale, the list offers to make it.
- **FR-X2** **Ctrl and + adds 1, and Ctrl and − takes 1 away**, in any quantity or amount box, and in table cells
  that hold one. A quantity never goes below 0.
- **FR-X3** **Hotkeys.** F1 shows them all. Buttons show theirs in their tooltip.

  | Key | What it does |
  | --- | --- |
  | Ctrl+1 to Ctrl+9, Ctrl+0 | Go to a page (Ctrl+0 is the tenth, Settings) |
  | Ctrl+N | Start something new, such as a new sale |
  | Ctrl+S | Save |
  | Ctrl+Enter | Save and start the next one |
  | Ctrl+F | Go to the page's search box |
  | F5 | Show the latest figures |
  | Ctrl+P | Print |
  | Ctrl+L | Lock the screen |
  | F2, F4, F9 (sale screen) | Find a product; choose the customer; pay and complete |

- **FR-X4** **The screens follow `docs/UI-DESIGN.md`**, written in build step 1. After every action, the message line
  under the buttons says what was done, or what is wrong and how to fix it.

## 5. Currencies, payment methods and money accounts

- **FR-C1** The **home currency** is chosen at first run from a list of common currencies, or entered by hand as
  code, name, symbol and 0 to 3 decimal places. Its code and decimals can be corrected until any money or rate is
  recorded, and are fixed after that; its name and symbol can always change. Prices, costs, stock values, customer
  balances and reports are in the home currency. Symbols that several currencies share are written in full in the
  starting list, such as US$ and HK$.
- **FR-C2** Admins add **other currencies** (code, name, symbol, decimals) and can deactivate them.
- **FR-C3** **Exchange rates** are typed by date: "1 USD = 32.45 in the home currency on 2026-12-06", with up to 10
  decimal places. There is one rate per currency per day; saving another for the same day replaces it. The list
  keeps its history, and rates are never fetched from the internet. A rate entered by mistake can be deleted,
  because every entry keeps its own copy of the rate it used.
- **FR-C4** **Every money entry is in one currency** and stores its amount, currency, rate and home amount. Its form
  shows the home equivalent as you type. The rate is filled in from the latest one on or before the entry's date; an
  admin can override it for that entry, for example with the rate the bank charged. Editing rates later never
  changes recorded amounts.
  - With no rate on or before the date, the form asks for one and offers to save it in the rate list.
  - The sale screen uses the latest earlier rate and says how old it is. The home dashboard warns when a currency
    that is in use has no rate for today or yesterday.
- **FR-C5** **Display.** Lists show the original amount beside the home amount, such as `USD 120.00 | NT$ 3,900`.
  Totals and reports use the home currency.
- **FR-C6** **Payment methods** are a list admins keep. Each has:
  - a type: cash, card, bank transfer, e-wallet, cheque or other
  - a name, such as "Visa and Mastercard" or "Bank A transfer"
  - a currency: cash takes any active currency, into that currency's drawer; the others have a fixed one
  - the money account it pays into (FR-C7)
  - *(Should)* a merchant fee %, which the profit report takes off. Each payment keeps the fee it cost then, and a
    refund by card gives its fee back.
  - an active flag and a place in the list.

  The list starts with Cash, Card, Bank transfer and E-wallet. A method that has been used is deactivated, never
  deleted.
- **FR-C7** **Money accounts.** Each has a name, a kind (cash drawer, card terminal, bank, e-wallet, other), a
  currency, an opening balance with its date, and an active flag.
  - Each cash currency has its own cash drawer, made the first time that currency is enabled for cash. Several
    methods can pay into one account, as two card brands share one card terminal.
  - The starting accounts are the home cash drawer, Card terminal, Bank account and E-wallet.
  - Every amount in or out is an **account entry**, in an insert-only ledger: sale payments, change, refunds,
    customer payments and store credit paid back, supplier payments, refunds from suppliers, couriers' handovers and
    fees, consignor payouts, e-shop payments, expenses, transfers, owner's money and day close differences. A balance is the opening balance plus its entries. An entry that would take a cash drawer below
    zero is warned about, not blocked.
- **FR-C8** **Split payment (Q4).** A sale is priced in the home currency and can be paid in several parts, each with
  its own method, currency and amount: for example USD 20 in cash and the rest by card.
  - The screen shows what is still due, in the home currency and in the chosen currency at today's rate.
  - Card, bank, e-wallet and cheque parts can pay only up to what is due. Only cash gives **change**, in the home
    currency by default or in another cash currency.
  - Each part keeps its currency, amount, rate and home amount, so changing a rate later never changes past sales.
  - Buttons pay the rest in one step: in home cash, in each other cash currency, and by the first three other
    methods.
  - A part in another currency that pays the rest to within one minor unit of its own currency settles the sale.
    The difference, always smaller than that unit, is kept on the sale as **currency rounding** and shown in the
    profit report.
- **FR-C9** *(Should)* **Day close.** At the end of the day the cash in each drawer is counted. The app shows the
  expected amount, the counted amount and the difference, with the day's takings by payment method.
  - The difference is booked to the drawer, so its balance then matches the count.
  - A clerk needs approval when the differences, each converted at today's rate, add up to more than a set amount
    (10 in home currency units by default). A difference in a drawer with no rate always needs it.
  - The day can be closed again later, for example after a late sale; each close is kept and can be printed.
- **FR-C10** **Every payment in any currency** (changed on 2026-12-13, from the sales reference). Money paid out or
  taken in outside a sale can leave or go into any money account, whatever its currency: payments to suppliers
  (FR-P9) and refunds from them (FR-P6), customers' payments and store credit paid back (FR-K4, FR-K5), couriers'
  handovers and fees (FR-D4, FR-D5), consignor payouts (FR-N3) and e-shop payments (FR-E5).
  - What is paid off stays in the currency it was owed in. When the account is in another currency, the form shows
    what that comes to at the day's rate, and the amount that really moved can be typed when it was agreed otherwise.
    Both are kept, with the rate they imply.
  - A clerk, who doesn't see the money accounts, pays from or into the cash drawer of any active currency, or takes
    a customer's payment by any payment method (FR-K4).

## 6. Products and stock

**Products (Q2).** Each product is one stock item with its own code, barcodes, prices and stock. It is sold in a
**unit** such as piece, kg, metre or litre, so a shop can sell 1.25 kg or 3.5 m as easily as 2 pieces. Suppliers'
packs, such as a box of 12, are handled when buying (FR-P2).

- **FR-G1** A **product** has:
  - a code (unique; the next free number is suggested, and it can be changed) and a name. A name that another
    product already has is warned about, not refused.
  - a category from a two-level list admins edit, such as Tools > Hand tools, and an optional brand from a list
  - a unit (FR-G2) and its barcodes (FR-G3)
  - a selling price and a cost price (FR-G4)
  - a reorder level and an optional reorder quantity
  - a default supplier, *(Should)* a shelf location (free text), notes, and an active flag.

  A product that has ever been used is deactivated, never deleted.
- **FR-G2** **Units.** Units are a list (name, symbol, and decimal places from 0 to 3), starting with piece (0), kg
  (3), g (0), m (2), L (3), box (0) and pack (0). Quantities are stored as whole thousandths of the product's unit,
  and its decimals limit what can be typed. A product's unit can change until it has stock movements.
- **FR-G3** **Barcodes.** A product has any number of barcodes, each unique across products.
  - A USB barcode scanner works in every product search, including the sale screen and stock counts.
  - EAN-8, UPC-A and EAN-13 codes must have the right check digit, which catches typing mistakes; other codes are
    taken as typed.
  - A product without a barcode can be given an **in-store EAN-13** (starting with 2, a range kept for use inside one
    shop), at once or on request (a setting). In-store codes are never reused.
- **FR-G4** **Prices.**
  - The **selling price** is what the customer pays. The **cost price** is what the shop expects to pay until the
    first purchase; after that, the average cost from the stock ledger is used (FR-G7). Only admins see costs.
  - Admins can change prices at any time, and every change is kept in the price history (old, new, who, when). A
    sale line keeps the price charged, so past sales never change.
  - Admins see the margin and markup as they type.
  - *(Should)* **Bulk price change**: for a category, brand or supplier, by a % or an amount, rounded to a chosen step
    (such as 0.05 or 1).
  - *(Could)* A second price level, such as a wholesale price, used for customers marked for it; and markdowns that
    start and end on set dates.
- **FR-G5** **Stock ledger.** Every stock change is a movement in a ledger that can't be edited or deleted, and names
  the document that caused it. On hand is the sum of the movements, for each product and location.
  - In: purchase, opening stock, customer return, stock count gain, transfer in.
  - Out: sale, return to supplier, write-off, stock count loss, transfer out.

  A wrong entry is corrected by an exact opposite entry, and both stay in the ledger.
- **FR-G6** **Locations.** "Shop" is where goods are sold from. "Damaged" holds damaged goods until an admin decides
  what happens to them (FR-G9). *(Should)* Admins can add locations, such as Warehouse, and transfer stock between
  them. A transfer moves quantity, not value.
- **FR-G7** **Valuation.** Stock is valued at **weighted average cost** in the home currency, one average per product
  over all its locations.
  - A purchase adds quantity and value at its cost, including its share of discounts and extra costs.
  - Stock going out takes value at the current average cost. Taking out everything on hand takes exactly the value
    left, so rounding never leaves stray value behind.
  - Stock that goes below zero (FR-G8) goes out at the last average cost, or at the cost price if there has never
    been any.
  - A purchase that arrives while stock is below zero costs the items sold short at the purchase's cost: a **cost
    adjustment** movement (with no quantity) moves the difference into the cost of goods sold, so the stock left is
    valued at the purchase's cost.
  - A customer return comes back at the cost its sale line took it out at, so its profit reverses exactly.
  - The average follows the order entries are saved in, not their dates (D8).
- **FR-G8** **Selling more than is on hand** is refused for a clerk without approval. An admin may allow it with a
  reason, for example that the item is on the shelf but was never entered. Such products are listed until a purchase
  or a stock count brings them back to zero or above. A setting allows it without asking, for shops that don't keep
  exact stock of everything. Write-offs, transfers and returns to suppliers can never take more than is on hand.
- **FR-G9** **Damaged goods.** Anyone can report goods as damaged, with a reason (broken, faulty, expired, damaged
  packaging, other) and a note. They move to the Damaged location. An admin then picks one of:
  - **write off**: they leave stock at the average cost, as a loss
  - **return to the supplier** (FR-P6)
  - **sell as damaged**: back on sale at a lower price, marked "damaged" on the receipt
  - **back to the shop**: repaired or fine after all.
- **FR-G10** **Write-offs.** Admins take stock out with a reason (expired, lost or stolen, own use, sample or gift,
  other; the list can be edited) and a note. It goes out at the average cost and can be reversed with a reason.
- **FR-G11** **Opening stock**: quantity and unit cost for each product, for setting up. A wrong entry is reversed;
  once some of it has been sold, a stock count corrects it instead.
- **FR-G12** **Stock count** (stocktake) of everything, or of one category, brand or location, by scanning barcodes
  (each scan adds one) or typing the counts. Admins only.
  - The app shows expected, counted and the difference, in quantity and value.
  - A count can be saved as a draft. Posting it writes the differences as movements, and a zero difference writes
    nothing. Losses show as shrinkage (R13).
  - The difference is taken from what is on hand when the count is posted, as most retail systems do, so count when
    the shop is closed or post soon after counting (D9).
  - Products nobody counted are left as they are, unless the admin chooses to set them to 0.
- **FR-G13** **Low stock.** Products at or below their reorder level are listed, grouped by supplier, with a suggested
  quantity: the reorder quantity, or enough to reach twice the reorder level. The home screen shows how many there
  are. A product with no reorder level is never low. *(Should)* A draft purchase order to each default supplier can
  be made from the list.
- **FR-G14** **Movement history** for one product or all, filtered by date, kind and location, and exported to CSV.
- **FR-G15** *(Should)* **Barcode labels**: name, price and barcode (EAN-13 or Code 128, drawn by the program),
  printed on A4 label sheets (columns, rows and margins are a setting) or on a label printer. Labels can be printed
  for chosen products, or for the goods of a purchase, in any quantity.
- **FR-G16** *(Should)* **Import** products and opening stock from a CSV file, for setting up.
  - Excel files are saved as CSV first. Commas or semicolons, and a decimal point or comma, are all read.
  - Missing categories, brands and units are added. Quantities become opening stock at the cost price.
  - The file is checked first, and nothing is saved until every row is right. Only new products are imported.
  - A template can be saved from the import screen, and the product list can be exported to CSV.

## 7. Suppliers and purchasing

- **FR-P1** A **supplier** has a name (unique), contact person, phone, email, address, tax or registration number,
  default currency, payment terms in days, notes and an active flag.
- **FR-P2** *(Should)* **Supplier items** say what each supplier sells: the product, the supplier's own code and name
  for it, a pack (such as "Box of 12" = 12 pieces), and the last price per pack in its currency, updated from
  purchases (a quoted price can be typed before the first). A product can come from several suppliers. A **price
  comparison** shows the cost per unit from each, in the home currency at the rate of each price's date.
- **FR-P3** *(Should)* A **purchase order** has a supplier, order date, expected date, lines (product, quantity or
  packs, expected price) and a note. It goes draft, then sent, then partly received, then received, or it is
  cancelled. It can be printed or saved as PDF to send to the supplier.
  - Only a draft can be changed or deleted, and goods can be received only against a sent order.
  - A cancelled order is final. A received order opens again if one of its purchases is reversed.
- **FR-P4** A **purchase** (goods receipt) records goods received, against a purchase order (whose outstanding lines
  are filled in) or with none. It has:
  - the supplier, the date received, the supplier's invoice number and invoice date
  - the currency and rate
  - lines of product, quantity (in units or packs) and price
  - the location received into (Shop by default)
  - *(Should)* a discount, and extra costs on the supplier's invoice such as shipping, spread over the lines by value
    so they become part of the cost. Customs or a courier paid to someone else are expenses (section 11).

  Posting a purchase, in one step:
  - adds the stock and updates the average cost
  - records what is owed to the supplier, due on the invoice date plus the payment terms
  - records any payments made now: any number, each from a money account in its own currency (FR-P9)
  - updates the supplier items' last prices and the purchase order's received quantities.

  The home total is split over the lines so that they add up to it exactly. New products can be made from the
  purchase form, and *(Should)* their labels printed afterwards.
- **FR-P5** *(Should)* **Price change alert.** A line whose unit price differs from the same supplier's previous price
  for that product by more than a threshold (5% by default) is highlighted, and listed on the home screen and in
  R15. The comparison is before discount and extra costs, in the invoice currency when both are in the same one, and
  in the home currency otherwise.
- **FR-P6** **Return to supplier**: the supplier, the purchase the goods came from, the lines and quantities, the
  location they leave (Shop or Damaged) and a reason (damaged, faulty, wrong item, unsold, expired, other).
  - Stock goes out at the average cost.
  - The credit is in the purchase's currency, by default the quantity times the price paid after the line's share of
    discount and extra costs. It either reduces what is owed (a **credit note**) or is a **refund** received into a
    money account.
  - A return can be reversed, with a reason.
- **FR-P7** **Posted purchases aren't edited.** A mistake is reversed, with a reason, and entered again. A reversal is
  refused:
  - while returns against it stand (they are reversed first)
  - once any of the products it brought in has left stock since. Without lot tracking this is taken strictly; a
    return to the supplier corrects it instead.

  What payments had paid on it goes back to being credit with the supplier, used on the corrected purchase (changed
  during building, 2026-12-07: refusing would mean voiding a payment that may also pay other purchases). The supplier
  items' last price goes back to the latest purchase that still stands.
- **FR-P8** **Payables.** Each purchase is owed in its own currency, due on the invoice date plus the supplier's
  payment terms. Supplier balances are kept per currency, and the home screen lists what is overdue or due within 7
  days. What is still owed on a purchase is its total, less the credit of its returns that stand, less what payments
  that stand have paid on it. A supplier's balance is what is still owed less any credit with them.
- **FR-P9** A **payment to a supplier** records the date, the money account it left, the amount in that account's
  currency, a reference and a note.
  - When the account's currency differs from what is owed, the payment keeps both amounts: what left the account,
    and what it pays off in the purchases' currency. What it pays off is worked out at the day's rates unless the
    amount the supplier agreed is typed; the rate that amount implies is kept with the payment.
  - It is allocated to open purchases in that currency, the oldest due first by default, or by hand. What is left is
    a credit with the supplier, used against later purchases, oldest payment first, as soon as the next one is posted;
    it can also be used by hand.
  - A return against a purchase that was already paid turns its credit into a credit with the supplier.
  - Allocations are insert-only rows; moving money back off a purchase is a negative row.
  - Payments can't be dated in the future. A payment is voided with a reason, never deleted: what left the account
    goes back exactly, and what it paid is owed again.
- **FR-P10** *(Should)* **Exchange difference.** For each part of a foreign-currency purchase that a payment pays, the
  difference between that part at the purchase's rate and at the payment's rate is an exchange gain or loss, on the
  day it was paid, shown in the profit report.
- **FR-P11** **Supplier statement** for a period: purchases (by invoice date), returns and payments, with an opening
  balance and a running balance for each currency. Reversed and voided entries are shown as such. It can be printed,
  saved as PDF or exported to CSV.

## 8. Customers

- **FR-K1** A **customer** has a name, phone (searched as you type), email, address, tax or registration number,
  payment terms in days and an optional credit limit (Q1), notes and an active flag. Only a name or a phone number
  is needed. Customers can be added from the sale screen without leaving it.
- **FR-K2** **History**: a customer's sales, returns and payments, total spent, last visit and balance.
- **FR-K3** **Selling on credit (Q1).** A sale that isn't fully paid must name a customer, who then owes the rest, due
  on the sale date plus their payment terms (30 days unless set).
  - A sale that would take a customer over their credit limit needs approval for a clerk; an admin is warned.
  - A customer's **balance** is what their sales still owe, less any payment or credit not yet used, in the home
    currency.
- **FR-K4** A **customer payment** records the date, the payment method, the currency and amount (converted at the
  day's rate), and a note. It goes into the method's money account.
  - It pays the customer's oldest unpaid sales first, or the ones chosen. Anything left is a credit, used on their
    next sales: a customer who owes nothing can pay in advance.
  - A receipt for it can be printed.
  - It is voided with a reason by an admin, never deleted; what it paid is owed again.
- **FR-K5** **Store credit** (required since 2026-12-13; it was *(Should)*): money the shop owes a customer, from a
  refund kept on their account (FR-S11) or a payment in advance (FR-K4). It pays their next sales, or is **paid
  back** (changed on 2026-12-13, from the sales reference):
  - Paying back records the date, the payment method, the currency and amount (converted at the day's rate, FR-C10)
    and a note, and takes the money out of the method's money account. It is numbered with the customer payments
    (`CP-`), never pays back more than the credit, and uses the oldest credit first.
  - A receipt for it can be printed. An admin voids one entered by mistake, with a reason: the credit comes back.
- **FR-K6** **Customer statement** for a period: sales, returns, payments and store credit paid back, with an opening
  balance and a running balance. It can be printed, saved as PDF or exported to CSV. *(Should)* A sale on credit can be printed on A4 as an
  invoice with the customer's details and the due date.
- **FR-K7** **Privacy.** The audit log records which fields of a customer changed, never their values. *(Should)* On
  request, an admin can erase a customer's name, contacts and notes; their past sales stay in the statistics without
  them. A customer who still owes money, or has credit, can't be erased.
- **FR-K8** **The customer's account** (changed on 2026-12-13, from the sales reference): one balance per customer, in
  the home currency, either way: what they owe the shop, or their store credit.
  - The customer's page shows the balance as "Owes" or "In credit", since when they owe and whether any of it is
    overdue (past the sale date plus their payment terms), and their credit limit, beside their history (FR-K2),
    payments and statement (FR-K6).
  - The customers list shows each balance the same way, and can be filtered to the customers who owe, whose balance
    is overdue, or who have credit, and sorted by balance (NFR-12).

## 9. Sales and returns

### 9.1 The sale screen

The clerk's main screen, built for speed with the keyboard and a barcode scanner.

- **FR-S1** **Adding items.** Scanning a barcode adds one, or adds one to that product's line. Typing part of a code,
  name or barcode lists the matches with their price and what is on hand. The quantity is typed, or changed with Ctrl
  and +/−, and can have decimals when the unit allows (FR-G2).
- **FR-S2** **Price and discount.** The price comes from the product, or from its damaged price (FR-G9). A discount
  can be given on a line or on the whole sale, typed as "10%" or as an amount, "5.00".
  - Line discounts come first. The discount on the sale is then shared over the lines by their value, so each line,
    and a later refund of it, knows what was really paid. The shares add up exactly.
  - The clerk's limit is checked on each line: its whole discount, including its share of the sale's, against the
    selling price. Over the limit needs approval.
  - Admins can change a line's price; clerks need approval to.
- **FR-S3** **Customer**: walk-in by default, or found by phone or name, or added new.
- **FR-S4** **Payment**: a split payment in any currency (FR-C8). What isn't paid is owed by the customer (FR-K3), so a
  sale with anything unpaid needs a named customer, unless a courier collects it on delivery (FR-D4, FR-D6).
- **FR-S5** **Saving**, in one transaction: the sale; its lines, each with its cost at that moment; the stock
  movements; the payments and their account entries; what the customer owes; and the audit entry. Each sale has a
  number such as `S-2026-000123`. A sale is dated today; an admin can date it earlier (never in the future).
- **FR-S6** *(Should)* **Receipt** on an 80 mm receipt printer, or on A5 or A4 paper, through the Windows printer
  driver: the shop's name, address, phone and optional logo, a header and footer, the lines, discounts, total,
  payments, change, what is still owed, the customer, the clerk, the return policy, and the sale number as a barcode
  for finding it again at a return. It prints after saving (a setting) or on request, can be printed again from the
  sales list, and can be saved as PDF.
- **FR-S7** *(Could)* **Hold** a sale to serve someone else, and go back to it.
- **FR-S15** **The bill after a sale** (added on 2026-12-17, as the sales reference's receipt dialog). When a sale is
  saved, a dialog in the manner of Material Design shows it: a heading with a tick and the sale's number, the
  customer, the total in large type, what was paid, the change to give in each currency, what goes on the customer's
  account or is collected on delivery, and the receipt as it prints. Its buttons print the receipt, save it as PDF,
  and start the next sale, which is the default, so Enter or Esc carries on selling.
- **FR-S8** **Saved sales aren't edited.** A mistake is voided, on the same day, by an admin or with approval, or put
  right with a return.
  - A void puts the goods back exactly, gives every payment back to the account it came from, and cancels what the
    customer owed.
  - It is refused once goods from the sale have been returned or exchanged.
  - A voided sale stays visible, marked void, and is left out of totals.
- **FR-S9** **Sales list**, filtered by dates, customer, clerk, status and number. A sale opens with its lines,
  payments and returns, and can be printed again, voided or returned from there. A clerk sees only their own sales of
  the day.

### 9.2 Customer returns and exchanges

- **FR-S10** **Return** against a sale, found by its number (scanned from the receipt), the customer, a phone number
  or a product's barcode. The clerk picks the lines and quantities (no more than is left unreturned), a reason (faulty,
  not wanted, wrong item, other) and the goods' condition:
  - **can be sold again**: back to the Shop
  - **damaged**: to Damaged (FR-G9).
- **FR-S11** **Refund** of what was paid for the returned lines, after discounts.
  - What each line has left is tracked, so returning the rest later never refunds more than was paid, and a full
    return gives back exactly the total.
  - If the sale still owes something, the return first reduces what is owed, then refunds the rest.
  - The refund goes back by the original method by default, or by another. A refund in another currency uses today's
    rate. Or it is kept as store credit (FR-K5).
- **FR-S12** **Exchange**: a return and a new sale in one step. What comes back pays for the new sale, and the
  difference is paid or refunded. What is left after the new sale can be kept as store credit instead of being
  refunded.
- **FR-S13** **Return period**: a setting, 14 days by default. After it, or without the original sale, a clerk needs
  approval. Without the sale, the clerk scans what comes back and types the price paid, and the goods come back at
  the current average cost.
- **FR-S14** A voided sale can't be returned. *(Should)* A return entered by mistake is voided by an admin on the same
  day: its goods leave stock again and its refund is taken back.

## 10. Optional modules (Q1)

These were in the sales reference for that store's business. Q1 chose all three, so the rules below are required.
They are shorter than the reference's sections 9.2 to 9.4; where this section is silent, those rules apply, adapted
to one PC and to products without variants.

### 10.1 Deliveries and couriers

- **FR-D1** **Couriers** are a list: name, company, phone, default fee and an active flag.
- **FR-D2** A **delivery sale** adds the address and phone (from the customer, editable), the courier, the delivery fee
  charged to the customer (a line of its own, not goods), what the shop pays the courier, and a note. Stock leaves
  when the sale is saved.
  - *Changed on 2026-12-17:* a delivery doesn't need a named customer. For a walk-in, the address (and the phone, if
    there is one) is typed in the delivery itself, as in the sales reference, and whatever isn't paid at the counter
    is collected by the courier. Until then a walk-in's delivery was refused at Complete, after the sale screen had
    already added a payment line for the whole amount.
- **FR-D3** **Status**: waiting, then with the courier, then delivered, or failed. A delivery that ends before any
  courier took it is cancelled. A failed or cancelled delivery brings the goods back and refunds or cancels what was
  paid, in one step. A delivery can go back from with the courier to waiting; a finished one can't change. The
  deliveries list shows what is waiting and what is out.
- **FR-D4** **Cash on delivery.** What a delivery sale doesn't get paid at the counter is collected by the courier, in
  the home currency. When it is marked delivered, the courier holds that cash; the **handover** (`HO-2026-000001`)
  puts it into a cash drawer, less the courier's fee when it is taken out of it. The home screen shows the cash
  each courier holds and since when.
  - *Changed on 2026-12-13:* the handover can go into the cash drawer of any currency (FR-C10). What it settles stays
    in the home currency; the amount put in the drawer is worked out at the day's rate, or typed when the courier
    handed over a different amount.
- **FR-D5** **Couriers' fees** (changed on 2026-12-13, from the sales reference; until then a fee not taken from a
  handover was paid as an expense). What the shop owes each courier is kept until paid: the courier cost of their
  delivered and failed deliveries, less the fees taken out of handovers, less what has been paid them.
  - A **courier payment** (`KP-2026-000001`) pays it from any money account, in any currency (FR-C10). An admin
    reverses one entered by mistake, with a reason.
  - What is still to pay is shown on the couriers' page and in the courier statement, and is owed by the shop in the
    assets report (R21).
  - Report R7 covers couriers.
- **FR-D6** **A delivery on credit** (added on 2026-12-17). For a named customer, the clerk chooses for each delivery
  what happens to whatever isn't paid at the counter: the courier collects it (FR-D4), or it goes on the customer's
  account like any sale on credit, with their payment terms and within their credit limit (FR-K3). Nothing is
  collected when an on-account delivery is delivered; a failed one gives back what was paid and cancels what was
  owed, as before. A walk-in's delivery is always collected by the courier.
- **FR-D7** **Who pays the delivery, in any currency** (added on 2026-12-17). The delivery is paid by the customer,
  with the delivery fee on their bill, or by the shop, as a free delivery: nothing is added to the bill, and the
  courier's fee is the shop's cost (FR-D5). The delivery fee and the courier's fee can each be typed in any active
  currency, and are worked out in the home currency at the sale's day's rate (FR-C4), in which the sale, the courier
  fees owed and the reports keep them. The receipt and the deliveries list show the fee as it was typed.

### 10.2 Consignment in

- **FR-N1** A supplier can be marked as a **consignor**, who leaves goods with the shop to sell. A **consignment
  receipt** has the consignor, the date, *(Should)* the agreement's end date, and lines of products owned by that
  consignor, with the quantity, the selling price, *(Should)* a minimum price, and a **payout rule**: the consignor
  gets a fixed amount or a %, or the shop keeps a fixed amount or a %. Each consignor has a default rule. Nothing is
  owed when goods arrive, and consigned goods have no value in the shop's stock.
- **FR-N2** **Selling** consigned goods works like selling the shop's own. What is owed to the consignor is worked out
  by the rule from the price after discount and recorded at once; it is the line's cost, so the profit is the shop's
  share. A price below the minimum, or one that leaves the shop less than nothing, needs an admin.
- **FR-N3** **Paying a consignor** from any money account, in any currency (FR-C10; until 2026-12-13, home-currency
  accounts only), for the entries picked (all by default). What is owed stays in the home currency. A payout made by
  mistake is reversed.
- **FR-N4** A customer return or void of a consigned item cancels what was owed for it, or, if the consignor was
  already paid, takes it off their next payout.
- **FR-N5** **Giving unsold goods back** to the consignor, from the Shop or Damaged; no money moves. Reversible.
- **FR-N6** **Damaged consigned goods** are given back, or paid for (the payout, or an agreed amount) and written off
  as the shop's loss.
- **FR-N7** **Consignor statement**: received, sold, given back, in stock, paid and owed; printed, PDF or CSV.
  *(Should)* **Ageing**: consigned goods unsold after 90 days (a setting), or past the agreement's end, are listed.

### 10.3 E-shop commissions

- **FR-E1** An **e-shop** passes on orders for the shop's goods and is paid a commission. It has a name, contact,
  website, a default commission (a % or a fixed amount per item), *(Should)* a fee per order, whether its % includes
  the delivery fee, and the % of commission it keeps when goods come back (0 by default).
- **FR-E2** **Commission rules**: the most specific wins: the product's own rule on that e-shop, then *(Should)* its
  category's (its own, then the parent), then the e-shop's default. The product page shows which rule applies.
- **FR-E3** An **e-shop order** is a sale on that e-shop's channel, with the e-shop's order number, paid like any
  other sale (or on delivery, with 10.1). Each line keeps its commission rule and amount. Clerks enter orders but
  don't see commissions.
- **FR-E4** **What is owed to each e-shop** is an insert-only ledger in the home currency: orders add to it; returns,
  failed deliveries, voids and payments take off. The commission is a cost of the sale in the profit report.
- **FR-E5** **Paying an e-shop** from any account covers its orders, oldest first. A difference, such as bank charges,
  is recorded with a reason. A payment made by mistake is reversed.
- **FR-E6** *(Should)* **Listings**: a product can be marked as listed on an e-shop with its own price there, which
  e-shop orders use. **E-shop statement**: orders, returns, commission, payments and what is owed; printed, PDF or
  CSV. Report R8 covers e-shops.
  - The sales reference lists each size and colour of a product on its own since 2026-12-13. Products here are single
    items (Q2), so listing a product already lists exactly one stock item; nothing changes.

## 11. Expenses and money

- **FR-F1** An **expense** has a date, a category (rent, wages, electricity and water, phone and internet, supplies,
  transport, marketing, repairs, bank charges, taxes and fees, other; the list can be edited), a description, the
  amount in the account's currency, the money account it was paid from, the rate (an admin can override it), an
  optional supplier and a reference. A clerk may record expenses only when an admin allows it, from the home cash
  drawer, and sees only their own of the day.
- **FR-F2** Expenses aren't deleted. An admin voids one with a reason; the money goes back into its account, and the
  expense stays visible.
- **FR-F3** **Transfers** between accounts, such as cash taken to the bank or the card terminal's payout: the amount
  that left one and, when the currencies differ, the amount that arrived in the other. A transfer is reversed with a
  reason.
- **FR-F4** *(Should)* **Owner's money** put in or taken out is recorded with the transfers, kept apart from expenses
  so it doesn't change the profit.
- **FR-F5** **Account history**: each account's balance and its entries one by one, with the document each came from.
- **FR-F6** *(Should)* **Lock date.** An admin can set a date up to which nothing can be entered, voided or reversed,
  for example after checking a month. Changing it is recorded in the audit log.

## 12. Reports and home screen

Reports are for admins. Every report:

- takes a period: today, this week, this month, last month, this quarter, this year, or chosen dates. Weeks start on
  Monday.
- groups by day, week, month, quarter or year, where it shows a trend
- shows a table, or *(Should)* a chart, switched with one button. Charts are drawn with QPainter.
- *(Should)* compares with the previous period or the same period last year: the previous month(s) for whole months,
  otherwise the same number of days just before
- exports to CSV, and prints or saves as PDF. The screen, CSV, PDF and printing all show the same figures.

Sales, returns and stock movements count on their own dates, so goods brought back in a period count in that period,
whenever they were sold. Reports that describe now (stock on hand, balances) don't take a period.

**Sales and profit:**

- **R1 Sales summary**: gross sales, discounts, returns, net sales, number of sales, items sold, average sale, and
  voids, with a trend chart.
  - Gross sales are at the selling prices; net sales are what customers paid for the goods, less refunds.
- **R2 Profit**:

  ```text
    net sales
    - cost of goods sold (at average cost, with cost adjustments)
    - card merchant fees                                    (Should, FR-C6)
    = gross profit
    - expenses
    - write-offs, damaged goods written off, and stock count differences (gains count against losses)
    - cash count differences and currency rounding
    +/- exchange gains and losses                           (Should, FR-P10)
    = net profit
  ```

  With the optional modules: e-shop commissions come off gross profit, delivery fees charged less what couriers cost
  are a line of their own, and consigned goods count in sales at full price with only the shop's share as profit.
- **R3 By product**: quantity sold, net sales, cost, profit and margin, returns, and stock now. Here profit is net
  sales less cost; fees and expenses aren't spread over products.
- **R4 By category** and **R5 By brand**: the same figures.
- **R6 By customer**: the 50 top customers, and new and returning customers. A new customer is one whose first sale is
  in the period.
- *(Should)* **R7 By clerk**: sales, discounts, voids and returns. With 10.1, a separate **courier report**:
  deliveries, delivered and failed, fees, fees paid and still to pay (FR-D5), cash collected and still held, and days
  to deliver.
- With 10.2 and 10.3: **by consignor** (sold, paid out, owed, unsold stock) and **R8 by e-shop** (orders, commission,
  paid, owed).
- *(Could)* **Sales by hour and weekday.**

**Stock:**

- **R10 Stock on hand and value** by category, brand and location, with low stock and damaged goods.
- **R11 Stock movements**, filtered by kind, product, category, location and period, with quantity and value, and a
  summary for each period: opening + in − out = closing.
- *(Should)* **R12 Slow movers and sell-through**: products not sold for 90 days (a setting), days in stock, and the %
  of what there was to sell (stock at the start plus what came in) that sold.
- **R13 Stock losses**: write-offs, damaged goods and count differences, by reason and by product.

**Buying:**

- **R14 Supplier ranking** for the period: purchases net of returns in the home currency and share of the total,
  number of purchases and distinct products, average purchase, returns as a %, *(Should)* price rises and on-time
  delivery against purchase orders, and what is owed. This shows who the shop buys most from.
- *(Should)* **R15 Purchase prices**: the price history of each product from each supplier, with a chart, and the list
  of price changes.

**Money:**

- **R16 Takings**: money received by payment method and currency, day by day, and the day closes.
- **R17 Expenses** by category and period, and as a % of net sales.
- **R18 Receivables (Q1)**: each customer's sales and payments in the period, balance, and the date and age of their
  oldest unpaid sale, in age bands (current, 1–30, 31–60, 61–90, over 90 days overdue). *Changed on 2026-12-13:* it
  also lists each customer's store credit and credit limit at the end of the period, and the total store credit.
- **R19 Payables**: what is owed to each supplier, by currency, in the same age bands.
- **R20 Money accounts**: each account's opening balance, money in and out, and closing balance for the period.
- *(Should)* **R21 Assets** at a date: cash and account balances (each currency at that date's rate), plus stock at
  cost, plus what customers owe, less what is owed to suppliers, gives net assets. A monthly trend goes back up to
  three years. *Changed on 2026-12-13*, as in the sales reference:

  ```text
    cash and account balances + stock at cost
    + what customers owe                        + cash on delivery still held by couriers
    - what is owed to suppliers                 - what is owed to consignors
    - commission owed to e-shops                - couriers' fees still to pay
    - customers' store credit
    = net assets
  ```

- **Statements**: supplier and customer statements (FR-P11, FR-K6), and with the options, courier, consignor and
  e-shop ones. The reports page links to them and to each account's history.

**Home screens:**

- **Admin dashboard**: sales today, this week and this month against the same days before; gross profit this month;
  a chart of the last 30 days; low stock; payables overdue or due within 7 days; receivables overdue for more than 30
  days; recent price rises; old exchange rates; and the backup state. With the options: deliveries waiting or out,
  cash held by couriers, couriers' fees still to pay, and what is owed to consignors and e-shops.
- **Clerk home**: their own sales today (number and total), and buttons for New sale, Return or exchange, Customers
  and Day close.

## 13. Settings

- The shop: name, address, phone, tax or registration number, and *(Should)* a logo for receipts.
- Receipts: paper (80 mm or A4), header, footer, return policy, and whether to print after each sale.
- Users and admin PINs.
- Currencies and exchange rates, payment methods, money accounts.
- Lists: categories, brands, units, locations, damage reasons, write-off reasons, return reasons, reasons for returns
  to suppliers, expense categories.
- Clerk limits: the discount limit, the return period, the cash difference that needs approval, whether clerks may
  record expenses, and whether selling below zero needs asking.
- Customers' default payment terms; the idle lock minutes; the price alert threshold; the slow mover days; the label
  layout; whether new products get an in-store barcode at once; the lock date.

## 14. Backup and data

- **FR-B1** **Daily backup.** A dated backup is made on the first start each day, and at the first check of a new day
  if the app stays open (it checks every 15 minutes). It is a whole copy of the database made with SQLite's `VACUUM
  INTO`, so it is consistent while the app is in use: `backups\sales-YYYY-MM-DD.db`. The last 30 are kept. A failed
  backup is logged and shown on the admin dashboard, and doesn't stop the app.
- **FR-B2** **Backup to a folder**, such as a USB stick, at any time. *(Should)* The dashboard reminds admins when the
  last such copy is more than 7 days old.
- **FR-B3** **Restore** needs the signed-in admin's password; wrong tries count toward the sign-in wait (FR-A2).
  - The chosen file is checked thoroughly first, and if any check fails nothing changes. The checks: it is a Sales
    Manager database of this version or older; `PRAGMA integrity_check` and `PRAGMA foreign_key_check` pass; stock
    levels equal the stock ledger and account balances their entries; documents equal their lines; no payment pays
    more than its amount; and there is an active admin.
  - Before the password is asked, the dialog shows what the backup holds: the shop, when it was last changed, and
    how many products, sales, customers and purchases it has.
  - The checked backup is staged in the data folder. The app then starts again, checks it once more and puts it in
    place before opening the database. The data as it was is kept as `backups\sales-before-restore-<date-time>.db`.
    An older backup is brought up to date by the usual migrations. After a restore, sign in with an account from the
    backup.
  - A backup can be restored on another licensed PC, because the data isn't tied to the licence.
- **FR-B4** **Before an upgrade.** When a newer version opens older data, it first copies it to
  `backups\sales-before-upgrade-<date>-schema<N>.db`, which is never deleted automatically.
- **FR-B5** **Nothing that has been used is deleted.** Records are deactivated, voided or reversed. Only drafts can
  be deleted.
- **FR-B6** **Demo data.** Settings > Backup > Load demo data fills an empty database (nothing but the first admin and
  the settings) with two months of example suppliers, products, purchases and payments, sales in two currencies,
  returns, customers on credit and their payments, expenses, transfers and a stock count. It adds a clerk, `clerk`,
  with a mock password shown in the docs. It is meant for trying the app in a separate data folder.
- **FR-B7** The database can be opened in common SQLite tools, such as DB Browser for SQLite or Navicat: its tables
  use nothing newer than the SQLite 3.36 in Qt 5.12.12 (no STRICT tables). Changes made there bypass the app's rules
  and its audit log; the ledgers are still protected by triggers.

## 15. Non-functional requirements

- **NFR-1** Windows 10 or 11, 64-bit. The app contains no network code at all.
- **NFR-2** Only one copy runs at a time; a second start is refused with a clear message.
- **NFR-3** **Exact numbers, never floating point.**
  - Money is whole minor units, such as cents.
  - Quantities are whole thousandths of the product's unit.
  - Rates are whole units of 10⁻¹⁰, meaning home-currency units per one unit of the other currency.
  - Every conversion and every split rounds half away from zero (2.5 becomes 3 and −2.5 becomes −3), in one shared
    function, so reversing an entry gives exactly the negative of its conversion. Intermediate products use 128-bit
    integers, so nothing overflows.
  - A total split over lines (discounts, extra costs, home totals) gives the rounding leftovers to the lines with the
    largest remainders, so the parts add up exactly.
- **NFR-4** **Integrity in the database itself**: foreign keys, checks and triggers. The ledgers (stock movements,
  account entries, allocations) and posted documents can't be edited, and stock levels and account balances always
  equal their ledgers. Every change of more than one step is one transaction.
- **NFR-5** **Passwords and PINs** are hashed with Argon2id and a random salt. Random numbers come from Windows'
  `BCryptGenRandom`.
- **NFR-6** **Plain text.** Text people type is always shown as plain text, never as HTML.
- **NFR-7** **Screens** work at the window's first size, 1200 × 720, and above; a page that doesn't fit scrolls. Every
  screen can be used fully from the keyboard, and windows remember their size.
- **NFR-8** **Speed.** Product search and barcode lookup answer within 0.3 seconds with 50,000 products; saving a sale
  takes under 1 second; reports over 3 years of data open within 2 seconds.
- **NFR-9** **The clerk's speed.** A one-item cash sale with a scanner takes under 15 seconds, without the mouse.
- **NFR-10** **Tests.** Money arithmetic, stock and valuation, purchasing, selling, returns, payments, reports, the
  licence and the database rules are tested without the screens. Each scenario test checks the invariants after it:
  stock equals the ledger, account balances equal their entries, each sale's payments, change and amount owed equal
  its total, and no payment is allocated beyond its amount. Every screen is opened in an automated test. Reports have
  a speed test over three years of generated data.
- **NFR-11** **Language.** English only for now (D4). All texts go through the text file (FR-T1), so a translation
  needs no code change.
- **NFR-12** **Sorting** (changed on 2026-12-13, from the sales reference). Every table sorts by any of its columns, up
  or down, with a click on the heading, which shows an arrow: text alphabetically, ignoring capitals and with numbers
  in it in number order; amounts and quantities by size; dates in order; empty cells last either way. The order is
  kept when the table is refreshed.
  - A list that shows only its newest rows when more match its filter (sales, purchases, payments, expenses,
    transfers, deliveries, the audit log and the like) is sorted by the database, so the rows shown are the first
    ones in the chosen order, not just the newest ones reordered.
  - Report tables sort too; their totals stay at the bottom.
  - Lines being typed in a form (the sale screen, a purchase, a purchase order, a stock count, a return, labels, a
    consignment receipt, what a payment pays) keep the order they were entered in.
  - Statements and account histories keep their date order, because each row's running balance only reads in that
    order; so do lists the user puts in order with Move up and Move down (list items, payment methods) and the
    hotkeys table.
  - An amount column holding several currencies sorts by the home value where the document keeps one, and otherwise
    by currency, then size.

## 16. Architecture

### Build and libraries

| | |
| --- | --- |
| Qt | 5.12.12 with MinGW 7.3, 64-bit, built with `qmake` and `mingw32-make` |
| C++ | C++11 |
| Qt modules | Core, Gui, Widgets, Sql (SQLite), PrintSupport, Svg, Test. All are LGPLv3 and linked dynamically, so the app can be sold. **Qt Charts is not used**, because it is GPL-only. Charts and barcodes are drawn with `QPainter`. |
| Crypto | Monocypher 4.0.2, a small C library under CC0 or BSD-2-Clause, vendored in `3rdparty/monocypher` from the upstream release and checked against its hashes (D13). Ed25519 for keys, Argon2id for passwords, PINs and the key file's passphrase, XChaCha20-Poly1305 for the key file, BLAKE2b for the machine code. No OpenSSL. |

### Layers

```text
  Screens and dialogs (Qt Widgets)   src/app        what users see; no SQL and no business rules
        |
        v
  Services (plain C++)               src/core       every rule, check, conversion and audit entry;
        |                                           one transaction per change
        v
  Database access                    src/core/db    connection, migrations, transactions
        |
        v
  SQLite file                        sales.db       constraints and triggers as the last defence

  Licence and crypto                 src/core/licence   machine code, keys, reset codes, password hashing
  Key generator                      keygen/            vendor-only program, using the licence code
```

`src/core` is a static library with no Widgets dependency, so the tests and the key generator use it without any
screens. `src/app` is a second static library holding the screens, so the screen tests can open every one of them.
`src/main` holds only `main()` for `SalesManager.exe`. The C++ namespace is `sm`.

### Repository layout

```text
sales_manager_general_qt/
  sales_manager.pro           top-level qmake project: core, app, main, keygen, tests
  common.pri, qtconf.pri      shared build settings; the development qt.conf (see CLAUDE.md)
  3rdparty/monocypher/
  src/core/                   money, quantities, database, services, licence
  src/app/                    screens and dialogs
  src/main/                   SalesManager.exe
  keygen/                     SalesKeygen.exe (never shipped)
  SalesKeygen/                the mock development key pair
  resources/                  texts/en.json, theme.json, style.qss, icons
  tests/                      QtTest programs
  tools/                      package.ps1 (the release zip), run-dev.cmd
  docs/                       requirements, UI design, glossary, setup guide, release README and notices
```

### Data model

```text
  users   audit_log   settings   approvals
  lists: categories (two levels), brands, units, locations, reasons, expense_categories

  currencies --< exchange_rates
  payment_methods >-- money_accounts --< account_entries      (insert-only: every amount in or out)
  transfers

  products --< product_barcodes     products --< price_history
  products --< stock_movements >-- locations                  (insert-only; each row names its document)
  stock_levels (product x location) and stock_values (product), kept equal to the movements by triggers

  suppliers --< supplier_items >-- products
            --< purchase_orders --< po_lines
            --< purchases --< purchase_lines
            --< supplier_returns --< supplier_return_lines
            --< supplier_payments --< supplier_allocations    (insert-only)

  customers --< sales --< sale_lines >-- products             (price, discount and cost as they were)
                      --< sale_payments >-- payment_methods
            --< customer_returns --< return_lines, refunds    (an exchange links a return to a sale)
            --< customer_payments --< customer_allocations    (insert-only)

  damaged_reports   write_offs   stock_counts --< count_lines   expenses   day_closes --< cash_counts

  options (Q1): couriers --< deliveries, handovers, courier_payments; consignment_receipts --< lines,
                consignor_entries, consignor_payouts; eshops --< commission_rules, eshop_listings, eshop_entries,
                eshop_payments

  changed on 2026-12-13: customers --< customer_paybacks (store credit paid back; the allocations that pay it out
  name it in customer_allocations.payback_id); handovers, consignor_payouts and courier_payments keep what moved in
  the account's currency (account_amount, rate) beside what they settle in the home currency; deliveries.fee_owed
  (the fee is owed to the courier) and handovers.fee_settles (the fee kept from the cash settles fees owed), both 0
  for what was settled before (D15); users.look ('colourful' or 'plain')

  changed on 2026-12-17: deliveries.on_account (what the sale leaves unpaid goes on the customer's account, not
  collected on delivery), deliveries.shop_pays (a free delivery: the shop bears the courier's fee), and the fees as
  typed: deliveries.fee_currency and fee_amount for the delivery fee, courier_fee_currency and courier_fee_amount
  for the courier's (NULL when typed in the home currency)
```

- **Money rows carry their own currency, rate and home amount**, so changing a rate never changes the past.
- **The ledgers are the truth.** Stock movements, account entries and allocations are insert-only, enforced by
  triggers; stock levels, stock values and account balances are kept equal to them by triggers.
- **Snapshots.** A sale line keeps the product's name, unit, price charged, discount and cost as they were. Later
  product or price changes don't change past sales or profit.
- **Document numbers** such as `S-2026-000123` count from 1 each year and are never reused, voided documents
  included: S sale, R customer return, P purchase, RS return to supplier, PO purchase order, SP supplier payment, CP
  customer payment or store credit paid back, EX expense, TR transfer, SC stock count, ST stock transfer, DM damaged
  goods report, HO courier's cash handover, KP courier payment, CI consignment received, CB consigned goods given
  back, CO consignor payout, EP e-shop payment.
- **Dates.** Business dates are local calendar dates (`YYYY-MM-DD`); the time each row was made is kept in UTC.
- The file has its own SQLite `application_id`, and `user_version` holds the schema version. Migrations are
  append-only once released, one transaction each.

### Key flows

- **Start.** Take the single-copy lock, apply a staged restore if there is one, open the database (making an upgrade
  backup first if it is older) and run any new migrations. Then the licence check (otherwise the activation screen),
  first run (only when there is no user yet), sign in, and the main window.
- **Saving a sale**, in one transaction: check each line's stock, price and discount against the user's rights and
  approvals; write the sale and its lines with their cost snapshots; write the stock movements; convert and write the
  payments, change and account entries; record what the customer owes; write the audit entry. Any failure undoes all
  of it and leaves the sale on screen.
- **Posting a purchase**, in one transaction: read the supplier, products and rate; convert each line to the home
  currency, spreading discount and extra costs; write the purchase, its lines and one stock movement per line, with
  any cost adjustments; record what is owed and the payments made now; update supplier items and the purchase order;
  write the audit entry.
- **Licence check.** Compute the machine code, read the saved key and verify the signature with the built-in public
  key. Nothing is sent anywhere.

### Main window

A left-hand navigation with a header showing the shop and who is signed in, as in the Restaurant Manager:

| Page | Admin | Clerk |
| --- | --- | --- |
| Home | dashboard | clerk home |
| Sell (the sale screen) | yes | yes |
| Sales: list, returns and exchanges (and deliveries, Q1) | yes | own sales of the day |
| Customers: list, add, take payment, pay back store credit | yes | yes |
| Customers: statements, void payments | yes | no |
| Couriers' handovers and payments (Q1) | yes, from any account | yes, into or from a cash drawer |
| Products & stock | yes | look up products, stock and selling prices; report damaged goods |
| Suppliers, Purchasing | yes | no |
| Money: accounts, expenses, transfers, day close | yes | day close; expenses if allowed |
| Reports, Settings | yes | no |

A clerk starts on Sell. Most other pages are a filterable table with a detail form. The header's Look button switches
the signed-in user between the colourful and the plain style (FR-T3).

### Files on disk

The data folder is `%APPDATA%\SalesManager`, unless the `SALES_MANAGER_DATA_DIR` environment variable names another.
It holds `sales.db`, `licence.key`, `backups\`, `sales.log`, the single-copy lock file and window sizes. While a
restore waits for the app to start again, it also holds `restore-pending.db` and `restore-pending.txt`.

The release is `dist\SalesManager-<version>.zip`, made by `tools\package.ps1`: the folder `windeployqt` produces
(with only the SQLite driver), a `qt.conf`, the text and theme files, a README for shops, the glossary, the
third-party notices and the licence texts. `SalesKeygen.exe`, key files and logs are never included, and the script
checks this.

## 17. Build order

Each step ends with its tests passing and no build warnings.

1. **Foundation.** Project skeleton, money, quantities and rates, database and migrations, Monocypher, licence and key
   generator, texts and theme, first run, sign in, users and roles, idle lock, audit log, the input helper and
   hotkeys, `docs/UI-DESIGN.md`.
2. **Setting up.** Currencies and rates, payment methods and money accounts, lists, units, products, barcodes and
   prices.
3. **Stock.** The stock ledger and valuation, locations and transfers, opening stock, write-offs, damaged goods, stock
   counts, low stock, movement history and import. (Barcode labels moved to step 5, with the receipt printing they
   share.)
4. **Buying.** Suppliers, supplier items, purchase orders, purchases, returns to suppliers, reversals, payables,
   supplier payments and statements.
5. **Selling.** Customers, the sale screen, split payments and change, selling on credit, receipts and barcode
   labels, voids, the sales list, returns and exchanges, approvals.
6. **Money.** Customer payments and statements, expenses, transfers, owner's money, account history, the day close,
   the lock date.
7. **Options (Q1).** Deliveries and couriers, consignment in, and e-shop commissions.
8. **Reports.** The report framework, the reports, the dashboards, charts, CSV, PDF and printing.
9. **Finishing.** Backup and restore, the audit log view, demo data, `README.md`, `CLAUDE.md`, `docs/SETUP.md` and
   `docs/GLOSSARY.md`, and the release.
10. **Changes of 2026-12-13** (section 19), in one migration: sorting on every table (NFR-12); every payment in any
    currency, with couriers' fees and courier payments (FR-C10, FR-D4, FR-D5, FR-N3); store credit paid back and the
    customer's account on the customers' pages (FR-K5, FR-K8, FR-S12); the receivables and assets reports and the
    dashboard to match (R18, R21); the colourful style with each user's choice of the plain one (FR-T3); demo data,
    the ledger checks, the docs and the screenshots brought up to date. Done when the tests reproduce store credit
    from a return and from a payment in advance paid back in another currency and voided, a courier's fees paid from
    an account in another currency and reversed, a handover into a foreign cash drawer and a consignor payout from a
    foreign account, with every balance agreeing with the ledgers; every list sorts by each of its columns, either
    way, including the capped lists through the database; and every page opens in both styles at 1200 x 720.
11. **Changes of 2026-12-17** (section 19), in one migration: deliveries for walk-ins (FR-D2), deliveries on credit
    (FR-D6), deliveries paid by the shop and fees in any currency (FR-D7), the bill dialog after a sale (FR-S15), and
    the navy and gold look (FR-T3); the ledger checks, the docs and the screenshots brought up to date. Done when the
    tests reproduce, through the sale screen, a walk-in's delivery collected by the courier and handed over, a
    named customer's delivery put on their account and paid later, a free delivery whose courier fee the shop pays,
    and fees typed in another currency, with every balance agreeing with the ledgers; and every page opens in both
    styles at 1200 x 720.

## 18. Not in the first version

- More than one shop or PC, a network, cloud sync, a phone app.
- Connecting to card terminals, cash drawers, customer displays or scales; scale barcodes with the weight or price in
  them.
- Tax, fiscal printers and e-invoices (unless Q3 changes this).
- Quotations, sales orders and layaway; loyalty points and gift cards; messages to customers.
- Serial numbers, lots and expiry dates; kits and bundles; making products from others.
- Product photos.
- Landed costs paid to others (customs, freight) spread into stock cost; they are expenses.
- Automatic exchange rates, an encrypted database, an installer (the release is a zip), payroll.

Any of these can be added later.

## 19. Decisions and open questions

### Answered by the user on 2026-12-06

- **Q1 Which optional parts?** All four: selling on credit (FR-K3 to FR-K6, R18), deliveries and couriers (10.1),
  consignment in (10.2) and e-shop commissions (10.3).
- **Q2 Products: single items or variants?** Single items: each product is one stock item, sold in any unit (piece,
  kg, metre, litre) with up to 3 decimals, with suppliers' packs handled when buying (section 6). No variants.
- **Q3 Tax?** None, as in both references: prices are final and receipts show no tax.
- **Q4 Currencies at the counter?** Prices are in the home currency, and customers pay in any active currency at the
  day's rate, in split payments, with change (FR-C8). No second price currency.

### Changes of 2026-12-13

The user asked for the changes the client made to the sales reference on 2026-12-13 (its Phase 10) to be made here
too, since this app takes its sales features from it. How each one lands here:

- **Sorting on every table**: in, as NFR-12. Lists that show only their newest rows are sorted by the database, as
  the reference sorts its paged lists on the server.
- **Goods on e-shops by size and colour**: doesn't apply. Products here are single items (Q2), so a listing is
  already for one stock item (FR-E6).
- **Every payment in any currency**: in, as FR-C10. Supplier payments and refunds, customer payments and e-shop
  payments already took any currency here; consignor payouts and couriers' handovers now do too, and couriers' fees,
  which were paid as expenses, are kept until paid and paid from any account (FR-D5).
- **Customers' accounts**: mostly here already: selling on credit within a limit with approval, store credit from
  returns, payments in advance, statements, and no erasing while a balance stands (FR-K3 to FR-K7). New: store credit
  paid back (FR-K5), the balance shown either way with since when it is owed and whether it is overdue, the customers
  list's balance filter (FR-K8), an exchange's remainder kept as credit (FR-S12), and store credit, cash still held by
  couriers and what is owed to consignors, e-shops and couriers in the reports (R18, R21).
- **The colourful style**: in, as FR-T3, with each user's choice of the plain style. This changes D5.

### Changes of 2026-12-17

The user reported an error at Complete when a sale was delivered with a delivery fee, and asked for deliveries on
credit, deliveries paid by the customer or the shop in the home or a foreign currency, a bill dialog after a sale
that looks like Material UI, as in the web app, and a luxurious, smart, good-looking look. Their answers:

- **Q5 What did the error say?** "Choose the customer to deliver to.": the sale was a walk-in's. Fixed by FR-D2's
  change: a walk-in's delivery takes its address in the delivery and is collected by the courier.
- **Q6 How does a customer buy on credit with a delivery?** Chosen for each sale: the courier collects what is
  unpaid, or it goes on the customer's account (FR-D6).
- **Q7 Who pays the delivery?** The customer (the fee on the bill) or the shop (a free delivery), with both fees
  typed in any currency at the day's rate (FR-D7).
- **Q8 Which look?** Navy and gold, replacing the teal colourful style; the plain style stays each user's
  alternative (FR-T3). The bill dialog follows Material Design (FR-S15).

### Defaults

These follow the references or common practice, and can be changed:

- **D1** One PC, no network. Admins and clerks share it, each signing in.
- **D2** Names: the program is "Sales Manager", `SalesManager.exe`; the key generator `SalesKeygen.exe`, with its
  vendor folder `Documents\SalesKeygen` (not `Documents\SMKeygen`, which the Node app's key generator uses); the data
  folder `%APPDATA%\SalesManager`.
- **D3** Licence keys are permanent, as in the Restaurant Manager; no trial or expiry dates.
- **D4** English only, with every text in the text file, so a translation is a file and not a code change.
- **D5** The colours are set in `theme.json`, for everyone; each user only chooses between the colourful and the
  plain style (changed on 2026-12-13, FR-T3; until then there was one look for everyone).
- **D6** The release is a zip, as in the Restaurant Manager; no installer.
- **D7** Reports and statements export to CSV and PDF and print; no Excel workbooks.
- **D8** Average cost follows the order entries are saved in, not their dates, so an admin entering something with an
  earlier date doesn't revalue what happened since.
- **D9** A stock count's difference is taken from what is on hand when it is posted, as in the sales reference;
  counts don't close dates (FR-F6's lock date does that job).
- **D10** Clerks always work on today. Admins can date a sale, purchase, payment or expense earlier, never in the
  future.
- **D11** Hardware: a USB barcode scanner and any Windows printer, including an 80 mm receipt printer, are used if
  present. Without a printer, receipts are saved as PDF.
- **D12** The audit log is kept for good, so it holds no customers' personal details.
- **D13** Monocypher is third-party code, not code from either reference: the same upstream release (4.0.2) is
  vendored and checked against its published hashes.
- **D14** Git: the repository is on GitHub (dev-blueMagician/sales_manager_general_qt, branch `main`). Work is
  committed and pushed only if you ask for that.
- **D15** Couriers' fees for deliveries that were finished when a database is brought up to build step 10 count as
  settled, because until then they were paid as expenses or kept from the cash handed over (FR-D5): failed and
  cancelled deliveries, and delivered ones whose cash was all handed over. The fees of deliveries still open, and of
  delivered ones whose cash a courier still holds, stay owed, and are settled as the rest of their cash is handed
  over or the courier is paid.
- **D16** As in the sales reference, clerks may pay back store credit and pay couriers, from or into a cash drawer;
  only admins void or reverse those payments.
- **D17** The bill dialog (FR-S15) follows every sale and exchange, also when the receipt prints by itself after a
  sale (FR-S6). It doesn't block the screen behind it for long: Enter or Esc closes it and the next sale starts.
- **D18** A delivery paid by the shop has no delivery fee on the bill; switching to "paid by the shop" clears the fee
  typed. A delivery fee or courier fee typed in another currency uses the rate of the sale's date, and needs one
  (FR-C4); a courier fee changed later on the deliveries list is typed in the home currency.
- **D19** Deliveries saved before build step 11 are paid by the customer and collected on delivery, with their fees
  in the home currency, as they were.

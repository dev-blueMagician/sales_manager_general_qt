# Sales Manager: screen design

How the screens look and behave (FR-X4). The requirements are in [REQUIREMENTS.md](REQUIREMENTS.md). This file grows
with the build steps: each step adds its screens here.

## 1. Principles

- **The counter comes first.** Selling, taking a payment and dealing with a return are reached in one click or one key,
  never need the mouse, and keep the cursor where the next thing goes. A scanner works in every product box.
- **Type to find.** Every choice list filters as you type (see Input); nobody scrolls through a long list.
- **One look everywhere.** Every text comes from `texts/en.json`, every font and colour from `theme.json`. Every page
  has the same parts in the same places: heading, filters, table, details or form, buttons, message line.
- **Say what happened.** After every action the message line under the buttons says what was done, or what is wrong
  and how to put it right. The box a problem is about gets a red border and the cursor.
- **Each role sees only its own pages.** Pages a clerk may not use aren't built for them at all.

## 2. Theme

White cards on a light page, and one brand colour, a deep navy, for the main action on each screen. There are two
styles (FR-T3):

- **Colourful**, the standard, **navy and gold** since 2026-12-17 (it was teal before): the sidebar and the header
  deep navy, with gold page icons, a gold bar beside the page shown, gold header icons and a gold line under the
  header; page titles, card headings and table headings in navy; cards and boxes with rounder corners, the figure
  cards with a gold stripe and a soft shadow in the manner of Material Design (`ui::addShadow`), and their figures in
  dark gold; the chosen tab, the focused button and the box being typed in marked in gold. The sign-in screen and
  first run are always in it.
- **Plain**, the look before 2026-12-13: a dark slate sidebar with grey icons, a white header, near-black headings
  and grey table headings, with the navy primary colour and no shadows. Each user can choose it with the header's
  **Plain style** button (then **Colourful style** to go back); the choice is kept with their account (`users.look`)
  and applies when they sign in.

Both styles have the same sizes, so a page that fits in one fits in the other.

Printing uses neither. Everything comes from files built into the program:

- `resources/theme.json`: fonts, colours and chart colours, for both styles. A `theme.json` beside the program, in
  the same shape, replaces any value it gives.
- `resources/style.qss`: how each kind of widget looks, naming colours as `@primary` and so on: the plain style.
  `resources/colourful.qss` is laid over it for the colourful style. The program fills the names in from
  `theme.json`, and `ui::setLook()` puts the other style on at once. Qt's Fusion style is underneath, so every
  Windows PC looks the same.

### 2.1 Fonts

Two styles and four sizes (FR-T2). Sizes are points: small 9, normal 10, large 15, display 24, all Segoe UI;
headings are semibold (`headingWeight` 600). The style sheet sets no fonts.

| Element | Style | Size | Helper |
| --- | --- | --- | --- |
| The one big figure of a dialog (the bill's total) | heading | display | `ui::displayLabel` |
| Page heading | heading | large | `ui::headingLabel` |
| Section title, dialog title, card title | heading | normal | `ui::titleLabel` |
| Key figures (sale total, still due, home screen figures) | heading | large | `ui::figureLabel` |
| Labels, boxes, tables, buttons, the sidebar | text | normal | (the application font) |
| Hints, notes under a form, footnotes | text | small | `ui::hintLabel` |

### 2.2 Colours

| Name | Colour | Used for |
| --- | --- | --- |
| `primary` | navy `#1E3A66` | Main buttons, the selected tab and sidebar item in the plain style, focus borders |
| `primaryHover`, `primaryPressed`, `primaryTint` | darker and paler navy | Hover and pressed states, the user chip, table headings |
| `sidebar`, `sidebarHover`, `sidebarActive` | dark slate `#1F2733` | The plain style's sidebar, banners, tooltips |
| `sidebarText`, `sidebarTextActive` | grey-blue, white | Sidebar text and icons |
| `page`, `surface` | cool light grey `#F3F5F9`, white | The page; cards, tables and boxes |
| `border`, `borderStrong`, `gridline` | greys | Borders and table lines |
| `text`, `heading`, `muted`, `disabled` | near-black to grey | Text, headings and figures, hints, disabled text |
| `selection`, `altRow`, `tableHeader` | pale navy, off-whites | Selected rows, every other row, column headers |
| `success`, `warning`, `danger` (and their `Tint`s) | green, dark orange, red | Messages; paid, owing, overdue; delete and void buttons |
| `info`, `violet`, `amber` | blue, violet, amber | Stripes on the plain style's figure cards |
| `ink`, `paper` | black, white | Receipts, labels and barcodes, which are printed |
| `deepSidebar`, `deepSidebarHover`, `deepSidebarActive`, `deepSidebarText` | deep navy `#0D1B33`, pale grey-blue | The colourful style's sidebar, header, banners, tooltips and the bill's heading |
| `primaryLight`, `primaryInk` | light navy, navy `#1A325C` | The colourful style's table heading line; its headings |
| `gold`, `goldLight`, `goldTint`, `goldInk` | soft gold `#C9A24D`, pale gold, cream, dark gold `#8C6A1F` | The colourful style's marks: the sidebar bar, header line, chosen tab, focus, card stripes and hover; text on navy; figures |
| `headerIcon` | gold `#D8B76A` | The colourful style's header icons (`ui::headerIconColor`) |
| `shadow` | navy at 18% | The soft shadow under figure cards and the bill (`ui::addShadow`) |
| `pageHome`, `pageSell` and so on, one per page | gold `#D8B76A` | The colourful style's sidebar icons (`ui::sidebarIconColor`); a `theme.json` beside the program can give each page its own |

The charts use the `chart` list in order: navy, gold, blue, violet, orange, green, raspberry, grey.

### 2.3 Components

- **Sidebar.** The logo and the program's name at the top, one row per page with a line icon, the version at the
  bottom. The page shown is lighter, with a bar on its left (navy; gold, with pale gold text, in the colourful style).
- **Header.** White (deep navy over a gold line in the colourful style, with the shop's name in pale gold), with the
  shop's name on the left. On the right: who is signed in in a chip, then Hotkeys, Password, Plain style or Colourful
  style, Sign out and Lock as quiet buttons with icons (grey; gold in the colourful style).
- **Cards.** Group boxes are white cards with rounded corners and a grey title (navy in the colourful style, with
  rounder corners). Figure cards on the home screen have a coloured stripe on top (property `accent`; gold in the
  colourful style, except red and green, which keep their meaning) and a soft shadow; their titles have the role
  `cardTitle`. The Sell page's totals card has the shadow too. Put shadows only on cards that hold labels: a shadow
  draws its widget through a picture, which a table or scroll area doesn't need.
- **Account chooser** (`AccountChooser`), wherever money goes in or out of an account (FR-C10): the account (only
  cash drawers for a courier's cash, and for a clerk) and, for an account in another currency, the amount in that currency, blank for the
  day's rate; a line under it says what that is in the home currency and at what rate.
- **Buttons.** A button's look follows its object name (`ui::buttonVariant`), so new screens get it without extra
  code:
  - **primary** (navy, white text; a gold border on hover and focus in the colourful style): names starting `new`, `save`, `add`, `post`, `pay`, `complete`, `confirm`,
    `create`, `take`, `apply`, `activate`, `signIn`, `unlock`, `setUp`, `finish`, `receive`, `record`, `issue`, `ok`
  - **danger** (red outline): `void`, `delete`, `remove`, `reverse`, `deactivate`, `cancel`, `writeOff`, `discard`,
    `erase`
  - **ghost** and **link** are set by hand (`ui::setStyleProperty(button, "variant", ...)`)
  - **normal** (white with a grey border): everything else, including `savePdf` and `saveCsv`. Other PDF buttons
    are named `receiptPdf` or `labelsPdf`, so Ctrl+S never picks them over the screen's real save.
- **Boxes.** White with a grey border and rounded corners; navy (gold in the colourful style) while the box has the
  cursor, red (property `state=error`) when a message is about it.
- **Tables.** White, grey column headers (navy on a pale tint in the colourful style), every other row tinted, the
  selected row pale navy. Numbers and money are
  right-aligned. A list in a narrow side panel lets its name column take the room left and shortens long names with
  "..." (`ui::stretchColumn`), so the other columns stay in sight.
- **Message line.** A rounded band under the form: red on pale red for a problem, green on pale green for a result,
  orange for a warning (`ui::MessageLine`).
- **Banner.** The activation, set-up, sign-in, reset and lock screens start with a dark band holding the logo, the
  program's name and what the screen is for.

### 2.4 Small windows

Every screen works in the window's first size, 1200 by 720 (NFR-7). Each page sits in a `ui::FitScroll`, which scrolls
only when the window is smaller than the page's minimum size: 990 by 647 for the page beside the sidebar. Tables keep
room for a header and four rows.

- **Wrapped text.** All labels are `ui::Label`s (the label helpers make them). With word wrap on, the height of its
  lines at the width it gets is its minimum height. A plain QLabel offers that only as a height-for-width, and Qt's
  scroll area then sizes the whole page by its preferred heights (192 pixels a table) and scrolls a page that fits.
- **Long names** don't widen a page: drop-down lists are limited to about 14 characters (`ui::limitComboWidth`, 20 for
  a list of documents) and show the start of a longer name; side lists shorten it.
- `tst_screens` opens every page and every tab at 1200 by 720 with a long supplier name, a long product name and a
  long invoice number, and fails naming the tab that would scroll.

### 2.5 Icons

Simple line drawings made for this program, in `resources/icons` as SVG files on a 24-point grid, drawn in theme
colours (the word `currentColor` in a file is replaced). `logo.svg` is the program's logo, a gold price tag on navy
(teal until 2026-12-17); `app.ico` holds it at every size Windows uses, made with `tools/makeicon`, and must be made
again after the logo changes. The key generator has its own `keygen.svg`
and `keygen.ico`.

## 3. Main window

```text
+-------------------+-------------------------------------------------------------------------------+
| [logo] Sales      | Corner Shop                   (mary (Clerk)) [Hotkeys] [Password] [Sign out] [Lock] |
|        Manager    +-------------------------------------------------------------------------------+
| Home              |  Page heading                                                                 |
| Sell              |  [filters / search ...............]                                          |
| Sales             |  +-------------------------------------------------------------------------+  |
| Customers         |  | table                                                                   |  |
| Products & stock  |  +-------------------------------------------------------------------------+  |
| Suppliers         |  details or form                                                              |
| Purchasing        |  [Button] [Button]                                         message line       |
| Consignment       |                                                                               |
| E-shops           |                                                                               |
| Money             |                                                                               |
| Reports           |                                                                               |
| Settings          |                                                                 F1: hotkeys   |
| Version 1.0.0     |                                                                               |
+-------------------+-------------------------------------------------------------------------------+
```

Ctrl+1 to Ctrl+9 and Ctrl+0 go to the first ten pages in sidebar order, so a clerk's numbers follow their own shorter
list; an admin reaches the pages after the tenth from the sidebar. An
admin starts on Home, a clerk on Sell. The header's **Password** button opens the dialog for one's own password and
username; an admin's has a third tab, **Approval PIN** (new PIN twice and the password; Save PIN, Remove PIN). Beside
it, **Plain style** (or **Colourful style**) switches the user's style at once and keeps the choice (section 2).

| Page | Admin | Clerk |
| --- | --- | --- |
| Home | dashboard | own sales today, and buttons for the counter's jobs |
| Sell | yes | yes |
| Sales | yes | own sales of the day |
| Customers | yes | yes, without statements or voids |
| Products & stock | yes | look up products, stock and selling prices; report damaged goods |
| Suppliers, Purchasing, Consignment, E-shops, Reports, Settings | yes | not built |
| Money | yes | day close, and expenses if allowed |

### 3.1 Lock screen

The lock covers the whole window with the banner and a card: "Signed in as mary", a password box, **Unlock** and
**Sign out** (which asks first, as unsaved work is lost). Dialogs that were open are hidden while locked and come back
after unlocking. Ctrl+L locks at once; the idle lock follows Settings > General.

## 4. Start-up screens

- **Activate Sales Manager**: the machine code in a large box with Copy, the key box, Load from file..., Quit and
  Activate.
- **Set up Sales Manager**: shop name, home currency (searchable; the last item types one by hand and shows code,
  name, symbol and decimal places), admin username, password twice.
- **Sign in**: username, password, **Forgot password...** as a link, Quit, Sign in.
- After a restore, before signing in, a notice says which shop was restored and where the data as it was is kept;
  if the backup failed the second check, it says why and that nothing changed.
- **Forgotten password**: the reset request with Copy and New request, the admin to reset, the reset code, the new
  password twice.

## 5. Settings

- **General**: the shop card (name, address, phone, tax number) and the books card ("Lock the books up to" a date:
  nothing dated on or before it can be entered, voided or reversed) on the left; the security card (idle lock
  minutes), the products card (in-store barcodes for new products) and the buying card (the price change alert, a
  percentage) on the right; Save.
- **Users**: the users table (username, role, status, last signed in), then Add user..., Make admin / Make clerk, Set
  password..., Deactivate / Activate, and a hint on what each role can do.
- **Currencies**: the currencies on the left (code, name, symbol, decimals, cash, status, latest rate) with Add
  currency..., Edit..., Take cash / Stop taking cash, Deactivate; the chosen currency's rates on the right, newest
  first, with a date, a rate box, Save rate and Delete rate. Choosing a rate fills the boxes.
- **Money accounts**: the accounts (name, kind, currency, opening balance and date, balance, status) and below them
  the payment methods (name, type, currency, pays into, fee, status) with Move up and Move down, each with a dialog
  to add or change one.
- **Lists**: the lists on the left (categories, units, locations, brands, the reasons, expense categories); the
  chosen list's items on the right with a name box (and "Within" for a category, short form and decimal places for a
  unit), Add, Save changes, Move up, Move down, Deactivate, Delete.
- **Selling**: the receipts card on the left (paper: 80 mm roll, A5 or A4; printer, the Windows default unless one is
  chosen; header, footer and return policy; a logo, scaled to 384 dots across; "Print a receipt after each sale")
  and under it the money at the counter card ("Clerks may record expenses", and the cash difference a clerk may
  leave at the day close without an admin); on the right the clerks and customers card (the clerk's discount limit, the return period, "Selling more than is on
  hand without asking", customers' payment terms) and the barcode labels card (A4 label sheets with columns, rows,
  margins and gaps in millimetres, the label size following from them; or a label printer with the label's width and
  height; the printer); Save.
- **Couriers**: the couriers (name, company, phone, usual fee, the cash each holds, status) with New courier; the
  chosen one's name, company, phone and usual fee (what the shop pays them for one delivery); Save, Deactivate /
  Activate.
- **Backup**: on the left the **Daily backups** card: what is made and where, the last daily backup's date (or, in
  red, why the last one failed), the backup folder's files (file, kind: daily, before a restore, before an upgrade;
  when made; size) and **Open the folder**. On the right three cards: **Copy to a folder** (when the last copy was
  made, amber once it is more than 7 days old, and **Back up to a folder...**), **Restore a backup** (what a restore
  does, **Restore a backup...**, and while one waits for the next start, an amber line with **Cancel the restore**),
  and **Demo data** (what it adds, the demo clerk's name and password, and **Load demo data**, after a question;
  greyed out with a note once the database holds anything).
- **Restore a backup** (dialog, after choosing a file, which is checked first): the file, then what it holds (shop,
  last changed, how many products, sales, customers and purchases, and a note if an older version saved it). A file
  that fails a check shows why in red, with only Close. One that passes shows in amber that everything entered since
  will be replaced and the data as it is now kept, then **Your password**, Cancel and **Restore and start again**. A
  wrong password counts as a failed sign-in. The app then says it starts again, and does.
- **Audit log**: one row of filters (from and to dates, user, action, words in the details, **Show**, **Save
  CSV...**), the entries newest first (when to the second, user, action, details), and under them how many are shown
  (the newest 2,000 at most, with a note to narrow the filters). Changing the user or action list shows at once.

## 6. Home

A line saying who is signed in. A clerk then has **Your sales today**: the total and how many sales. An admin has the
dashboard:

- four figure cards: **Today's sales**, **This week** and **This month** (net sales, how many sales, and the same days
  before with "up" in green or "down" in red and by how much), and **Gross profit this month** with its margin
- **Net sales, the last 30 days** as a bar chart (hover a bar for its day and amount), beside **Needs attention**: low
  stock, supplier bills overdue or due within 7 days, sales on account over 30 days overdue, currencies without a
  rate for today or yesterday, purchase prices that rose past the alert in the last 30 days, deliveries waiting or
  out, what is owed to consignors and e-shops, couriers' fees still to pay and customers' store credit; "Nothing
  needs attention." when all is well. The backups come first:
  a daily backup that failed, with why, and a reminder when no backup has been copied to a folder for 7 days (or
  ever, a week after the shop started).

While couriers hold cash from deliveries, a card lists each one's cash and since when, with **Couriers' cash**.
Below, **New sale**, **Take a return**, **Customers** and **Day close** go straight to those jobs.

## 7. Sell

The sale on the left, the customer, payment and totals on the right; everything fits without scrolling.

- **Products.** The product box takes a scanned barcode or part of a code or name; a product scanned again adds one to
  its line. **Damaged goods** adds goods an admin set aside for sale at their own price. In the lines (product,
  quantity, price, discount, total) the quantity, price and discount cells are typed in, a discount as an amount or a
  percentage ("10%"); Ctrl and +/- change the chosen line's quantity. Remove line; below, the discount on the whole
  sale, a note, and (admins) the date. When an admin sells more than is on hand, "Why more than is on hand" appears.
- **Sold on and delivery.** When the shop has e-shops, "Sold on" offers "In the shop" or an e-shop, and then the
  e-shop's order number; a product listed there sells at its price there. **Delivery...** opens the delivery dialog;
  beside it a line says "Taken away" or where the goods go, by whom and the fee (in the currency it was typed in),
  or "free delivery" when the shop pays, and "not paid now goes on account" for a delivery on the customer's account.
- **Customer.** A searchable list, walk-in first. **New** adds a customer without leaving (what was typed starts the
  name, or the phone when it is mostly digits). Under it: what they owe, their credit and their limit, or "A walk-in
  customer pays in full, or the courier collects it on delivery."
- **Payment.** Method, the currency when the method takes several, the amount (Enter adds it; Enter in an empty box
  pays the rest), **Add**, **Pay the rest**; the payments with Remove. "Change in" appears when the change could be
  given in more than one currency.
- **Totals.** The total in large type, then the delivery fee, the goods and discounts, returned goods, credit used,
  paid and rounding, and the last figure: **To pay** (red), **On account**, **On delivery**, **Change** (green) or
  **To refund**. The card has a soft shadow in the colourful style.
- **Complete sale** (Ctrl+S). A walk-in with nothing paid pays the rest with the chosen method, unless the sale is
  delivered, when the courier collects it (FR-D2); a customer with nothing paid is asked whether it goes on their
  account (an admin is also warned past the credit limit), unless the courier collects it. A delivery put on the
  customer's account is asked about like any sale on account (FR-D6). What a clerk may not do alone opens the
  approval dialog. The message gives the sale's number and total and the change or refund to hand over; the receipt
  prints if Settings > Selling says so; then the bill opens. **New sale**, **Print last receipt** and **Last receipt
  as PDF** are under the lines.
- **Exchange.** Started from Sales > Take a return: the heading says Exchange and a bar says what comes back and what
  it is worth, with **Cancel exchange**. The return and the new sale are saved together.

**Delivery dialog.** The courier ("Choose later" first), the address and phone (the customer's unless changed; a
walk-in's are typed), **Paid by** ("The customer, on the bill" or "The shop: free delivery", which clears and greys
the delivery fee), the delivery fee and the courier fee (the courier's usual one when a courier is chosen), each with
its currency when the shop has more than one, and beside it what it comes to in the home currency at today's rate (or
that there is no rate); **Not paid now** ("The courier collects it" or "On the customer's account", greyed out for a
walk-in, with a tooltip saying why); a note; a hint on the two fees; **No delivery** (when one was chosen), Cancel
and **OK**.

**The bill** (FR-S15, `BillDialog`). After every sale and exchange, over the Sell page, in the manner of Material
Design:

```text
+------------------------------------------------------------------------------------+
| (tick)  Sale S-2026-000123 completed                                               |
|         2026-12-17 14:05, served by mary                                           |
+------------------------------------------------------------------------------------+
| +---------------------------------------------+  Receipt                           |
| | Total                                       |  +--------------------------+     |
| | 35.00                                       |  |   the receipt as it      |     |
| | Customer                     Walk-in customer|  |   prints, scrolling      |     |
| | Paid by Cash                           50.00|  |                          |     |
| | Change to give                         15.00|  |                          |     |
| | Delivery     To 5 Low Road by Fast Bikes, fee 5.00                         |     |
| | Collect on delivery / On account / Balance  |  +--------------------------+     |
| +---------------------------------------------+                                    |
| message line                                                                       |
| [Print] [Save as PDF]                                               [+ New sale]   |
+------------------------------------------------------------------------------------+
```

The heading is a navy band with a gold tick in the colourful style (green on pale green in the plain one); the
figures are on a white card with a gold stripe and a soft shadow; the total is in display type. Rows show only what
applies: the e-shop order, returned goods, credit used, each payment (one in another currency with its home value),
the change in its currency, the delivery (free, or the fee as typed), then what is collected on delivery, what goes
on the customer's account and by when, or "Paid in full". A refund to give after an exchange, or why the receipt
didn't print, is said under them. **New sale** is the default button, so Enter (or Esc) closes it and the cursor goes
back to the product box (D17). It opens without blocking the program (`showBill`); tests note the sale instead
(`setBillHookForTests`).

**Approval dialog.** "This needs an admin's approval", each reason on its own line, the admin (those with a PIN are
marked "(PIN)"), "PIN or password", a note, Cancel and **Approve**. After too many wrong PINs, approval by PIN stops
for a while and the password is needed.

## 8. Sales

Six tabs:

- **Sales**: dates (admins; a clerk sees only their own sales of the day), status, customer and a sale number box;
  the sales (number, date, customer, total, owed, status); the chosen sale's summary, its lines (quantity, paid for,
  returned) and payments; **Print receipt**, **Save as PDF**, **Return goods**, and a reason box with **Void sale**
  (the same day; a clerk with approval).
- **Take a return**: find the sale by its number or the customer's name or phone, or tick "Without the sale" (a
  product, how many, what was paid for each, Add, and the customer). The lines show what was sold, what is left to
  return and what it was paid for; **Return** is typed in, and **Damaged** is ticked for goods that go to Damaged
  goods rather than back on the shelf. Reason, note, refund by ("As it was paid" or a method, and its currency),
  "Keep as credit"; a line says what it is worth, what comes off what is owed, what is kept as credit or refunded,
  and whether an admin must approve. **Exchange** goes to Sell (with "Keep as credit" ticked, what is left after the
  new sale is kept as the customer's credit, FR-S12); **Save return**.
- **Returns**: dates; the returns (number, date, sale, customer, value, refunded, status) and the chosen one's lines;
  admins void one with a reason.
- **Deliveries**: show "Waiting and out" or all, and a courier; the deliveries (sale, date, customer, address,
  courier, status, cash to collect or collected; a walk-in shows as "Walk-in customer"). The chosen one on the right:
  its sale, total and fee (as typed, or "free delivery"), what the courier collects or that it goes on the customer's
  account; while it is open the courier, address, phone, courier fee and note with **Save changes**, then
  **Send out**, **Back to waiting** and **Delivered**; a reason box, "Keep what was paid as credit", **Cancel
  delivery** (while waiting) and **Not delivered** (while out), which bring the goods back and refund or keep what
  was paid.
- **Couriers' cash**: the couriers who hold cash (how much, since when); the chosen one's deliveries, all ticked;
  the fee they keep (what the shop owes them in fees, as far as the cash goes, unless typed), the cash drawer it goes
  into with an account chooser (section 2.3; a drawer in another currency takes the amount counted in it), a note, a
  line saying what the shop owes them, what goes into the drawer and at what rate, and **Hand over**. On the right
  the handovers between two dates (number, date, courier, collected, fee, handed in, into which drawer); admins
  reverse one with a reason.
- **Courier fees** (FR-D5): on the left what the shop owes each courier in fees (deliveries delivered or not
  delivered, less fees kept from the cash and payments). On the right, for the chosen courier: the date (admins),
  the amount (all that is owed unless typed), the account it comes from with an account chooser (a clerk pays from a
  cash drawer), reference, note, a line with the payment, and **Pay**. Below, the payments between two dates
  (number, date, courier, paid, account, out of the account); admins reverse one with a reason.

The chosen sale's summary also gives its e-shop order (and, for admins, the commission) and its delivery's status.

## 9. Customers

The customers on the left (search by name, phone or email; show inactive; a balance filter: any balance, owe the
shop, late paying, in credit; name, phone and balance, shown as "Owes 10.00", in red with "late" when some of it is
overdue, or "In credit 10.00" in green, and sorted by its amount) with New customer; the chosen customer on the right
in five tabs (Statement for admins only):

- **Details**: name, phone, email, address, tax number, payment terms in days (empty: the shop's), credit limit
  (empty: none), notes; Save, Deactivate / Activate, and for admins **Erase details**, which removes the personal
  details for good and keeps the sales.
- **History**: the account first (FR-K8): "Owes 90.00, since 2026-12-01." and how much of it is overdue (past the
  sale date plus the payment terms; the line in red), or "In credit 40.00.", then the credit limit and the payment
  terms; under it spent in all and last visit; then each sale, return, payment, credit paid back and cash paid on
  delivery (date, what, number, amount, still owed).
- **Payments**: "Take a payment" on the left: paid by (method), the currency when the method takes several, the
  amount, the rate (admins, for a foreign currency), the date (admins), reference and note. Beside it the sales still
  owed (sale, due, owed), ticked to be paid first (otherwise the oldest are), and a line saying what the payment pays,
  what is kept as credit and what is owed after it; **Take payment**. Below, the customer's payments (number, date,
  paid by, amount, credit left) with **Print receipt**, **Receipt as PDF** and, for admins, a reason box with **Void
  payment**.
- **Store credit** (FR-K5): the customer's store credit, then "Pay back store credit": paid by (a clerk: a cash
  method), the currency, the amount (all the credit unless typed), the rate and date (admins), reference and note; a
  line saying where it is paid from and the credit left; **Pay back**, after a question. Below, the credit paid back
  (number, date, paid by, paid back, reference) with **Print receipt**, **Receipt as PDF** and, for admins, a reason
  box with **Void payment**, which gives the credit back.
- **Statement**: dates, Show; what was owed before the period, then each sale, return, payment and refund (date,
  document, what, amount, balance), and under them what is owed at the end beside **Save CSV...**, **Print** and
  **Save PDF...** (the statement laid out as a report, section 21).

## 10. Products & stock

- **Products**: the list on the left (search by code, name or barcode; category filter; show inactive) and the
  chosen product on the right in four tabs:
  - **Details**: code and shelf, name, category, brand, unit, selling price, cost price (admins) with margin and
    markup as you type, "Reorder at ... then order ...", the usual supplier (admins; Low stock groups by it) and
    notes.
  - **Barcodes**: the product's barcodes, a box to type or scan one, Add barcode, New in-store barcode, Remove.
  - **Price history** (admins): when, which price, was, now, who.
  - **Terms** (admins): whose goods they are and, for a consignor's, the payout rule and lowest price; then each
    e-shop's commission on the product and where it comes from (the product's own rule, a category's or the
    e-shop's usual), and its price there or "Not listed".

  Above the tabs, a line says what is on hand and where (and, for admins, its value). Below: New product, Save,
  Deactivate, Delete. Under the list, admins have Import CSV..., Save template... and Save CSV... A clerk sees the
  same screen read-only, without costs, history or buttons.
- **Stock in and out** (admins): the new entry on the left (what: opening stock, write-off or move; product, with what
  is on hand; location, and "to" for a move; quantity; cost of one for opening stock; reason for a write-off; date;
  note; Save), and the recent entries on the right with a reason box and Reverse.
- **Damaged goods**: the report form on the left (product, where they were, quantity, reason, note, Report), the
  reports on the right (only those waiting for a decision, unless unticked). Admins have Write off, Return to
  supplier, a price with "Sell at this price", and Back to the shop. Clerks see this tab too, without the decisions.
- **Stock counts** (admins): "New count of" a location, category and brand with Start count; the counts on the
  left; the chosen count on the right with a scan box (each scan adds one), its lines (the Counted cell is typed in,
  and Ctrl and +/− change it), "Products not counted are 0", Cancel count and Post count.
- **Movements** (admins): product, location, kind and dates, Save CSV..., and the ledger, newest first (the latest
  1,000).
- **Low stock** (admins): products at or below their reorder level with the suggested order and the usual
  supplier, Save CSV... Purchasing > Orders turns them into draft orders.
- **Labels** (admins): a product and how many copies, Add; or a purchase, **Add its goods** (a label for each unit, one
  for goods sold by weight or length); the list (product, price, barcode, copies, typed in or changed with Ctrl and
  +/-), Remove, Clear all; the layout from Settings > Selling and how many sheets it takes; "Start at label" to use a
  sheet that is partly used; Save as PDF and Print.

The product boxes on these tabs are product pickers: typing part of a code, name or barcode lists the matches, and a
scanned barcode followed by Enter picks its product.

## 11. Suppliers

Admins only. The suppliers on the left (search by name, contact or phone; show inactive; name, currency, what is
owed) with New supplier; the chosen supplier on the right in four tabs:

- **Details**: name, contact, phone and email, address, tax number, currency and "Pays in ... days", "Sells to the
  shop" and "Consigns goods to the shop" (which shows the consignor's usual payout rule: a kind and an amount or
  a percentage), notes; Save, Deactivate / Activate.
- **Items**: what the supplier sells (product, their code, pack, last price, price date). Below: product, their code
  and name, pack name and how many units it holds, price of a pack in the item's currency; New item, Save item,
  Deactivate. Beside them, "Prices of ... from every supplier" compares packs, last prices and the price of one unit.
- **Owed**: each currency's owed, credit and balance, and the purchases still owed (number, invoice and its date,
  due date, total, owed).
- **Statement**: dates and currency, Show; what was owed before the period, then each purchase, return, payment and
  refund (date, document, what, amount, balance), and under them what is owed at the end beside **Save CSV...**,
  **Print** and **Save PDF...** (every currency, one table each).

## 12. Purchasing

Admins only. Six tabs:

- **Orders**: the orders on the left (supplier filter, "Open only"; number, supplier, status, total) with New order
  and From low stock (a draft order for each supplier of the low-stock products). The chosen order on the right:
  supplier, date, expected date, note, and the goods lines; **Print** and **Save PDF...** of the order as saved (to
  send to the supplier: its code and name for each item, packs, prices, the total, the note) beside the total;
  Save order, Mark as sent, Receive goods (opens Receive goods with what is still to come), Cancel order, Delete
  (drafts only).
- **Receive goods**: supplier, order (optional), received date, invoice number and date, into (location), currency
  and its rate when foreign; the goods lines with each line's price change against the supplier's last price
  (highlighted past the alert in Settings > General); discount and extra charges (spread over the lines by value);
  note; "Paid now" (account, amount, Add, Remove, so a purchase can be paid from several accounts); the totals and
  due date; New product... (adds a product without leaving), Clear, Post purchase.
- **Purchases**: supplier, dates and "Still owed only"; the purchases (number, received, supplier, invoice, total,
  owed, status); the chosen one's invoice line and goods (packs, quantity, price, total, discount, charges, cost,
  returned); Return goods..., Pay..., Print labels (opens Products & stock > Labels with its goods), a reason box and
  Reverse.
- **Returns**: supplier, from purchase (or none, typing the credit), date, reason, leaves from; the lines that can go
  back (from the purchase, and damaged goods marked to return) with Return now and Credit cells; credit note or
  refund into an account (with the amount received when its currency differs); note, the credit, Post return. On the
  right, the returns made with a reason box and Reverse.
- **Payments**: supplier, date, from (account), amount paid, pays off (currency) and the amount agreed when the
  currencies differ, a line saying what it pays off, reference and note; the purchases owed, ticked to be paid
  first (otherwise the oldest are); Pay. Below, the payments made with a reason box and Void payment.
- **Due**: what is owed and overdue, the purchases owed by due date ("10 days overdue" in red, "Due today" in
  orange), Pay... (or double-click), and the price changes of the last 30 days.

The goods lines (`GoodsLinesEditor`) are the same on orders and purchases: a product picker, the pack (one unit or
one of the supplier's packs), how many, the price of one pack, Add line; in the table the Packs and Price cells are
typed in and Ctrl and +/− change the chosen line's packs. A product picked again at the same pack and price adds to
its line.

## 13. Consignment

Admins only. Six tabs:

- **Receive goods**: the consignor, date, "Agreement ends" and its date, where the goods go, a note; a product picker,
  quantity, price (the product's unless typed) and lowest price, the payout rule ("Consignor's usual" or one of the
  four kinds with its amount), **Add** and **Remove**; the lines; a line with the consignor's usual rule; **Save
  receipt**. On the right the receipts, the chosen one's goods, and a reason box with **Reverse** (only while all its
  goods are still on hand).
- **Goods**: consignor filter, "Unsold too long only", and "Listed as unsold after ... days" with Save; every
  consigned product (consignor, price, lowest price, payout rule, on hand, damaged, since when with its age, the
  agreement's end; red when unsold too long or past the end). Under it the chosen product's **Terms** (payout rule
  and lowest price, Save terms) and **Give unsold goods back** (from a location, how many, a note, Give back).
- **Damaged**: the consigned goods reported damaged and not yet decided (report, date, product, consignor, how many,
  what the rule pays); the chosen report's details, an agreed amount (empty: what the rule pays) and a note; **Give
  back** and **Pay for it** (which writes them off as the shop's loss).
- **Given back**: consignor filter; the records (number, date, consignor, goods, by whom), the chosen one's lines,
  and a reason box with **Reverse**.
- **Payouts**: on the left what is owed to each consignor and since when, and the payouts made (the account and
  reference show on the row's tooltip) with a reason box and **Reverse**; on the right the chosen consignor's items
  not yet paid (date, document, product, quantity, amount), ticked; goods brought back after they were paid are
  greyed and always taken off. Date, the account it is paid from with an account chooser (section 2.3; any currency),
  reference, note, a line with the payout, **Pay**.
- **Statement**: consignor, dates, Show, Save CSV..., Print, Save PDF...; what was owed at the start, each entry (date, document, what,
  product, quantity, amount, owed), what is owed at the end and what was paid in the period; then the goods
  (received, sold, given back, damaged and paid for, in stock).

## 14. E-shops

Admins only. Four tabs:

- **E-shops**: the list (name, commission, fee per order, owed, status) with New e-shop; the chosen one's name,
  contact, phone, website, usual commission (a percentage or an amount each), "Its percentage is also taken on the
  delivery fee", fee per order, the share of its commission it keeps on returns, notes; Save, Deactivate / Activate.
- **Rules and listings**: the e-shop and its usual commission; on the left its commission rules (for a product or a
  category; the commission), with "For" (a product or a category), the product picker or category, the commission,
  Remove and **Save rule**; on the right its listings (product, store price, price there, listed since, on hand),
  a product picker and its price there (empty: the store price), **Unlist** and **List it**.
- **Payments**: the e-shop and what is owed; on the left the orders not yet settled (sale, order, date, commission,
  owed) and the payments made (number, date, account, amount, what it settled, reference) with a reason box and
  **Reverse**; on the right "Pay the e-shop": date, account, amount (with the rate for a foreign account), a
  difference in the home currency with what it is for, reference, a line with what it settles and what is still
  owed, **Pay**.
- **Statement**: e-shop, dates, Show, Save CSV..., Print, Save PDF...; what was owed at the start, each entry (date, document, what,
  amount, owed), what is owed at the end, and the period's orders, returns and payments.

## 15. Money

Admins have four tabs; a clerk has Day close, and Expenses when Settings > Selling allows it.

- **Accounts** (admins): every account and its balance on the left (accounts are added in Settings > Money
  accounts); on the right the chosen account's name and balance, dates, Show, Save CSV..., Print, Save PDF..., and
  its entries: the balance brought forward, then each entry (date, what, document, note, in, out, the balance after it, by whom).
- **Expenses**: "Record an expense" on the left: date (admins), category, description, paid from (a clerk pays from
  the home cash drawer, today), amount, the rate for a foreign account, supplier (admins), reference, a line with its
  home value, and **Record expense** (which asks first when the drawer would go below zero). On the right the
  expenses: an admin filters by dates, category and standing or voided, and voids one with a reason; a clerk sees
  their own of the day.
- **Transfers** (admins): "Move money" on the left: what (between accounts, owner put money in, owner took money
  out), date; from, amount, to, and the amount that arrived when the two currencies differ; or the account and
  amount for the owner's money; reference, note, a hint that the owner's money is neither a sale nor an expense, and
  **Record** (which also asks first when a cash drawer would go below zero). On the right the transfers between two dates, a reason box and **Reverse**.
- **Day close**: "Count the cash drawers" with the day (admins; a clerk closes today): each drawer, what it should
  hold, the counted box and the difference; the day's takings by method and currency; a note; the takings and
  differences in a line that also says when an admin must approve; **Close the day**. Each drawer then holds what was
  counted. On the right the day closes of the last 60 days (a clerk's: today's) with **Print slip** and **Slip as
  PDF**.

## 16. Reports

Admins only. On the left the reports in five groups (Sales and profit, Stock, Buying, Money, Statements); a report's
tooltip says what it shows. On the right, for the chosen report: a line saying what it shows; its options, each with
its label above, four to a row, and only those it uses (period: This month, Today, This week, Last month, This
quarter, This year or Custom, with From and To; Group by day, week, month, quarter or year; Compare with the
previous period or the same period last year; Show by category, brand or location; not sold for so many days; kind of
movement; product; category; brand; location; supplier, consignor, customer, courier, e-shop or account). Then
**Show**, **Chart** / **Tables** (when it has a chart), **Save CSV...**, **Print** and **Save PDF...**, the message
line, and the report: its title, period and header lines, each table at its full height with total rows in bold
(the view scrolls, not the tables), and its notes.

A report runs when chosen and when a list option changes; typed dates make the period Custom and wait for Show. A
statement waits until its customer, supplier, consignor, e-shop, courier or account is chosen (the list starts with
"Choose...").

## 17. Input

- **Search lists (FR-X1).** Every drop-down list is a search box (`ui::InputHelper`): typing shows the items that
  contain what was typed, anywhere and ignoring capitals; Up and Down move, Enter or Tab picks. Leaving the box with
  text that matches nothing puts back what was chosen. A list where new items can be made (a customer on a sale) has
  the property `allowNew`; one that may be left empty has `allowEmpty`; one that must stay a plain list has
  `plainList`.
- **Numbers (FR-X2).** Ctrl and + (or =) adds 1 and Ctrl and − takes 1 away in any `ui::NumberEdit`, spin box, or
  table that has a `stepCurrent(int)` slot. Quantities stop at 0.
- **Hotkeys (FR-X3)** find buttons by object name: `new<Thing>` (Ctrl+N), `save` or `save<Thing>` (Ctrl+S),
  `saveNext` (Ctrl+Enter), `print` (Ctrl+P); Ctrl+F goes to the box named `search` or `<thing>Filter`. F5 calls the
  nearest `refresh()` slot. When several buttons match, the one nearest the cursor wins; hidden buttons never do.
- **Amounts** are typed as plain numbers ("1250" or "1,250.5"); the currency is shown beside the box, never typed.
- **Dates** use a calendar box showing 2026-12-07.
- **Tab order** follows reading order: left to right, then top to bottom.

## 18. Amounts

- An amount in another currency shows beside its home amount: `USD 120.00 | NT$ 3,900`. Totals and reports are in the
  home currency.
- Money and quantities use one format everywhere, with a comma for thousands and a point for decimals.

## 19. Messages

- The message line names the thing and says what to do: "Choose a customer: 6.50 is still to pay on this sale."
- Questions that change data ("Void sale S-2026-000014?") use a confirmation box (`ui::confirm`). Nothing is deleted
  without one.

## 20. Receipts and labels

Drawn with QPainter in `ink` on `paper`, so they print the same on any printer and as PDFs (300 dots an inch).

- **Receipt**: the logo, the shop's name, address, phone and tax number, the header; the sale's number and time, who
  served, the customer, the e-shop and its order number, where it is delivered; the lines (on an 80 mm roll the name, then quantity x price and the amount; on A5 or A4 in
  four columns), line discounts; goods, discounts, the delivery fee (with the amount typed in another currency beside
  it, or "Free" when the shop pays) and the total in large type; returned goods and credit used; each
  payment (one in another currency with its home value), change, rounding; what is owed and by when (also for a
  delivery on the customer's account), or what is paid on delivery; returns made
  against it; the return policy and the footer; and the sale's number as a Code 128 barcode, which the return tab's
  find box reads. A voided sale's receipt says VOID at the top. On a roll the page is as long as the receipt.
- **Payment receipt**: the shop, the payment's number and time, who took it, the customer; the method and amount in
  large type; the sales it pays and what is kept as credit; what the customer still owes or has in credit after it.
- **Day-close slip**: the shop, the day, when and by whom it was closed (and who approved); the takings by method
  with their total; each drawer's should hold, counted and difference; the note.
- **Labels**: the product's name, price, and barcode as bars with the digits under them (EAN-13 for a 13-digit code
  or a 12-digit UPC-A; Code 128 otherwise; the product code when it has no barcode).
- With no printer, or the chosen one missing, the message says so; **Save as PDF** always works (D11).

## 21. Reports on paper

Reports, statements and purchase orders print on A4 at the default printer, or save as PDF, drawn with QPainter.
Each page is headed by the shop's name and "Page n" over a rule. Then the title in large type, the period, the header
lines (a statement's customer or supplier details; an order's supplier and expected date), the chart when the report
has one (78 mm high), each table (its title, a grey heading row repeated on every page, alternate rows shaded, a rule
over total rows, numbers right-aligned), and the notes in grey. Columns are as wide as their widest cell; the page
turns to landscape when a table is wider than a portrait page, and columns that still don't fit are narrowed alike,
with long texts shortened by "...".

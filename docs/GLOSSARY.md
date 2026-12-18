# Words used in Sales Manager

What the words on Sales Manager's screens mean, grouped by the part of the app they belong to. The release has this
file as GLOSSARY.txt.

## People and safety

- **Admin**: someone who can use the whole app: settings, buying, money, reports, backups. The first user is an admin.
- **Clerk**: someone who sells, takes returns and customer payments, looks up products and closes their day. Some
  things a clerk does need an admin's approval.
- **Approval**: an admin's PIN or password typed on the clerk's screen, to allow one thing the clerk may not do alone,
  such as a big discount or a refund. Each approval is written in the audit log.
- **PIN**: 4 to 6 digits an admin can set (the **Password** button at the top, then **Approval PIN**) to approve
  things faster than with a password.
- **Idle lock**: the screen locks after some minutes without use; the same user signs in again to go on.
- **Audit log**: the list of who did what and when (Settings > Audit log). It can't be changed.
- **Colourful style** and **plain style**: the two looks of the app. Colourful is the standard; each user can choose
  plain with the button at the top, and the app remembers it for them.
- **Machine code**: the 20 letters and digits that identify this PC. The supplier of the app makes the licence key for
  it.
- **Licence key**: the key that lets Sales Manager run on this PC. It is for one PC and doesn't expire.
- **Reset request** and **reset code**: for a forgotten admin password. The app shows a request; the supplier sends
  back a code that lets you set a new password.

## Money

- **Home currency**: the currency the shop keeps its books in. Prices are in it.
- **Rate**: how much one unit of another currency is worth in the home currency on a day. Each payment keeps the
  rate it was made at.
- **Money account**: a place money is kept: a cash drawer, a bank account, a card terminal's account, an e-wallet.
- **Cash drawer**: the cash in the till. There is one for each currency the shop takes in cash.
- **Payment method**: how a customer pays (cash, card, bank transfer, e-wallet...); each one pays into a money account.
- **Expense**: money the shop spends that isn't for goods, such as rent or electricity.
- **Transfer**: money moved between two of the shop's accounts, such as cash taken to the bank.
- **Owner's money**: money the owner puts into the shop or takes out of it.
- **Day close**: counting the cash in the drawer at the end of the day, against what the app expects.
- **Cash difference**: what the count found more or less than expected. A clerk may leave only a small one without
  approval.
- **Lock date**: nothing dated on or before it can be entered, voided or reversed; set it once a month has been
  checked (Settings > General).
- **Minor units**: the smallest coin of a currency, such as cents. The app counts money in whole minor units, so
  totals always add up.

## Products and stock

- **Product**: something the shop sells. It has a code, a name, a unit, a selling price and its usual cost.
- **Unit**: what a product is counted in: pieces, kilograms, metres, litres and so on, with up to 3 decimals.
- **Barcode**: the number on the product's label. A product can have several. An **in-store barcode** (starting with
  200) is one the app makes for goods that have none.
- **Category** and **brand**: groups for products, used in searching, counting and reports. A category can have
  subcategories.
- **Location**: where stock is kept: the Shop, a store room, and Damaged for damaged goods.
- **On hand**: how much of a product is in a location now.
- **Stock movement**: one line in the stock history: goods in or out, with the document that moved them. Movements
  can't be changed; a mistake is put right by a reversal, which is a movement too.
- **Cost (weighted average)**: what one unit of a product cost the shop, averaged over what it has bought. Profit is
  worked out with it.
- **Opening stock**: what was on hand when the shop started using the app.
- **Write-off**: stock taken out because it was lost, stolen, expired or used.
- **Damaged goods**: goods found damaged, moved to the Damaged location until they are sold cheaper, returned to the
  supplier, written off or put back.
- **Stock count**: counting the goods in a location and correcting the app to what was found.
- **Low stock** and **reorder level**: a product is low when it has fewer on hand than its reorder level.

## Buying

- **Supplier**: someone the shop buys from. A supplier has a currency and payment terms.
- **Pack**: how a supplier sells a product, such as a box of 12. Buying in packs fills the stock in units.
- **Purchase order**: what the shop asks a supplier for. It is sent, then received in one go or in parts.
- **Purchase**: goods received with the supplier's bill. Its **discount** and **charges** (such as delivery) are
  spread over the goods by their value.
- **Price change alert**: a purchase price that rose more than the percentage set in Settings > General.
- **Return to supplier**: goods sent back, for a **credit note** (taken off what is owed) or a refund.
- **Payables**: what the shop owes its suppliers.
- **Supplier payment**: money paid to a supplier. It pays the oldest bills first unless others are chosen.
- **Agreed amount**: when a bill in one currency is paid in another, the amount of the bill the supplier agreed the
  payment covers.
- **Statement**: everything with one supplier or customer over a period, with what was owed before and after.

## Selling

- **Sale**: goods sold, with its payments. It has a number such as S-2026-000123.
- **Split payment**: one sale paid in parts: some cash, some card, or in two currencies.
- **Change**: what is given back when the customer pays more than the total.
- **Rounding**: a total rounded to coins that exist, when paying cash.
- **Void**: cancelling a sale or a payment that was a mistake. It stays on the list, marked voided.
- **Return**: goods brought back by a customer. The money goes back as a **refund**, or stays as **store credit** on
  the customer's account.
- **Exchange**: a return and a new sale at once, the return paying toward the sale. What is left is refunded, or kept
  as store credit.
- **Store credit paid back**: store credit given back to the customer in money (Customers > Store credit). It has a
  number such as CP-2026-000004, like a customer payment.
- **Balance**: what a customer owes the shop less their store credit: "Owes" when they owe, "In credit" when the shop
  owes them.
- **Overdue** (late paying): owed past the sale date plus the customer's payment terms.
- **On account** (selling on credit): a customer takes the goods now and pays later.
- **Credit limit**: the most a customer may owe.
- **Payment terms**: how many days a customer or a supplier has to pay.
- **Receivables**: what customers owe the shop.
- **Customer payment**: money a customer pays toward what they owe.
- **Allocation**: which sale or bill a payment paid, and how much of it.
- **Receipt**: the slip given to the customer, printed or saved as PDF.
- **Bill**: the window that shows a sale just completed: the total, what was paid, the change, what is owed or
  collected on delivery, and the receipt, with Print, Save as PDF and New sale.

## The options

- **Delivery**: a sale taken to the customer by a **courier**, also for a walk-in customer, whose address is typed.
  It is waiting, out, delivered, or cancelled or not delivered (the goods come back).
- **Cash on delivery**: the courier takes the money for the sale at the door.
- **Delivery on account**: a named customer's delivery whose unpaid part goes on their account, to be paid later, as
  any sale on account; the courier collects nothing.
- **Free delivery**: a delivery the shop pays for. The bill has no delivery fee; the shop still pays the courier fee.
- **Delivery fee**: what the customer pays for a delivery, on the bill. It and the courier fee can be typed in any
  currency the shop uses, at the day's rate.
- **Handover**: the courier giving the shop the cash collected, less the fee they keep, into a cash drawer in any
  currency.
- **Courier fee**: what the shop pays a courier for a delivery. It is owed once the delivery is delivered or not
  delivered, until the courier keeps it from cash handed over or is paid it (**courier payment**, Sales > Courier
  fees).
- **Consignment**: goods a **consignor** leaves in the shop to sell; the shop pays for them only when they sell.
- **Payout rule**: how much of a consigned sale goes to the consignor: a fixed amount or a percentage.
- **Lowest price**: the least a consigned item may be sold for, as agreed with the consignor.
- **Payout**: money paid to a consignor for goods sold.
- **Given back**: unsold consigned goods returned to the consignor.
- **E-shop**: an online shop that sells the shop's goods for a **commission**.
- **Commission rule**: the commission for one product or category on an e-shop, instead of the e-shop's usual one.
- **Listing**: a product put on an e-shop, with the price it has there.
- **Order fee**: what an e-shop takes for each order.

## Reports

- **Period**: the days a report covers. **Group by** splits it into days, weeks, months, quarters or years.
- **Compare**: the same figures for the period before, or the same period last year.
- **Net sales**: sales less discounts and returns.
- **Cost of goods sold**: what the goods sold cost the shop.
- **Gross profit**: net sales less the cost of goods sold. **Margin** is gross profit as a percentage of net sales.
- **Net profit**: gross profit less expenses, losses and fees.
- **Dashboard**: the admin's Home page: today's, the week's and the month's sales, profit, and what needs attention.

## Backups

- **Daily backup**: a whole copy of the data made each day by itself. The last 30 are kept in the backups folder.
- **Copy to a folder**: a backup put on a USB stick or another disk, away from this PC. Make one at least each week.
- **Restore**: putting a backup in place of the data. The data as it was is kept, so a restore can be undone.
- **Demo data**: two months of made-up trading, for trying the app in a separate data folder.

## Document numbers

Each kind of document is numbered from 1 each year, such as S-2026-000123:

| Letters | Document |
| --- | --- |
| S | sale |
| R | customer return |
| CP | customer payment |
| P | purchase |
| PO | purchase order |
| RS | return to supplier |
| SP | supplier payment |
| EX | expense |
| TR | transfer |
| SC | stock count |
| ST | stock transfer between locations |
| DM | damaged goods report |
| HO | courier's cash handover |
| CI | consigned goods received |
| CB | consigned goods given back |
| CO | consignor payout |
| EP | e-shop payment |

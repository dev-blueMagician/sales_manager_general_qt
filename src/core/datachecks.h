#ifndef SM_DATACHECKS_H
#define SM_DATACHECKS_H

#include <QStringList>

namespace sm {

class Database;

// The rules the data must keep (NFR-4, NFR-10), checked before a backup is restored (FR-B3) and after every test
// scenario. Returns what is wrong, in plain words, or an empty list:
// - stock levels and stock values equal the stock ledger, and no stock is worth something with nothing on hand
// - money account balances equal their opening balance plus their entries
// - purchases equal their lines; nothing pays a purchase or a sale more than it owes, and no payment, return or
//   credit note is used more than it is worth
// - each cash difference at a day close is booked to its drawer
// - cash collected on delivery equals what it paid, and no more of it is handed over than was collected
// - consigned stock has no value, a consigned sale line costs its payout, and payouts equal the entries they paid
// - an e-shop order's ledger entry equals its commission, and a payment's entries equal what it settles.
// The database must have the latest schema.
QStringList ledgerProblems(Database &db);

} // namespace sm

#endif

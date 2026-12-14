#ifndef SM_DEMODATA_H
#define SM_DEMODATA_H

namespace sm {

class Services;

// Demo data (FR-B6), for trying the app in a separate data folder: two months of trading up to today in a general
// store. Suppliers in the home currency and another, products in pieces, kilograms and metres, opening stock,
// purchases, a purchase order, supplier payments, sales (by the admin and the clerk, in cash in both currencies, by
// card, on account, delivered and through an e-shop), returns, customer payments, expenses, transfers, a stock count,
// a write-off, consigned goods with a payout, and the e-shop's commission paid. The names come from the text file.
class DemoData
{
public:
    // The clerk the demo adds, with a mock password the docs show.
    static const char *const kClerkName;
    static const char *const kClerkPassword;

    // True while nothing has been entered: one user, and no products, suppliers, customers, couriers, e-shops,
    // documents or account entries.
    static bool canLoad(Services &services);

    // How many days of trading the demo holds, up to today.
    static const int kDays = 60;
    // Loads it all in one transaction, as the signed-in admin; each day's work is done on that day, on a clock of
    // its own. Throws Error, and then nothing is kept.
    static void load(Services &services);
    // The same over more days, for the speed test (NFR-8).
    static void loadDays(Services &services, int days);
};

} // namespace sm

#endif

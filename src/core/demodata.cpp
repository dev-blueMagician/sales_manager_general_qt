#include "demodata.h"

#include "db/database.h"
#include "error.h"
#include "quantity.h"
#include "services.h"
#include "texts.h"

#include <QStringList>
#include <QTime>

#include <algorithm>

namespace sm {

const char *const DemoData::kClerkName = "clerk";
const char *const DemoData::kClerkPassword = "demo-clerk-1";

namespace {


// The same "random" choices every time, so the demo is always alike.
class Dice
{
public:
    int roll(int sides)
    {
        m_state = m_state * 1664525u + 1013904223u;
        return int((m_state >> 8) % quint32(sides));
    }

private:
    quint32 m_state = 20261207u;
};

struct ProductPlan
{
    int category;      // index into the categories
    int brand;         // index into the brands, or -1
    char unit;         // 'p' pieces, 'k' kilograms, 'm' metres
    qint64 price;      // hundredths of the home currency, for one unit
    qint64 cost;
    qint64 reorder;    // units
    int supplier;      // 0 Northline, 1 Atlas
    qint64 opening;    // units
    qint64 eshopPrice; // hundredths, or 0 when it isn't listed
};

// In the order of demo.products.
const ProductPlan kProducts[] = {
    {1, 0, 'p', 1250, 680, 5, 0, 20, 0},      // claw hammer
    {1, 0, 'p', 1800, 950, 4, 1, 15, 1900},   // screwdriver set
    {1, 0, 'p', 750, 320, 6, 1, 25, 0},       // tape measure
    {2, -1, 'p', 420, 160, 10, 0, 40, 0},     // wood screws
    {2, -1, 'k', 380, 140, 5, 0, 30, 0},      // nails, loose
    {2, -1, 'p', 260, 90, 10, 0, 35, 0},      // wall plugs
    {6, -1, 'm', 120, 45, 20, 0, 150, 0},     // rope
    {4, 1, 'p', 350, 140, 12, 0, 48, 0},      // cleaner
    {4, 1, 'p', 490, 190, 10, 1, 30, 0},      // cloths
    {4, 1, 'p', 220, 80, 15, 0, 60, 0},       // dish soap
    {5, -1, 'p', 690, 280, 5, 1, 18, 0},      // kitchen scissors
    {5, -1, 'p', 1150, 520, 4, 1, 12, 1200},  // storage jars
    {5, -1, 'p', 2400, 1350, 3, 1, 10, 2500}, // kettle
    {6, -1, 'p', 550, 210, 8, 0, 30, 0},      // garden gloves
    {6, -1, 'p', 680, 310, 10, 0, 40, 0},     // potting soil
    {6, -1, 'p', 990, 430, 4, 0, 12, 0},      // watering can
};
const int kProductCount = int(sizeof(kProducts) / sizeof(kProducts[0]));

// Consigned goods, in the order of demo.consigned: price, units received.
const qint64 kConsigned[][2] = {{2200, 6}, {2800, 4}};

const char *const kPhones[] = {"555-0101", "555-0102", "555-0103", "555-0104", "555-0105"};
const qint64 kCreditLimits[] = {40000, 80000, -1, -1, -1};

class Builder
{
public:
    Builder(Services &s, Services &clerk, FixedClock &clock, const QDate &today, const QDateTime &realNow, int days)
        : s(s)
        , m_clerkServices(clerk)
        , m_clock(clock)
        , m_days(days)
        , m_today(today)
        , m_realNow(realNow)
        , m_start(today.addDays(-days))
    {
    }

    void run()
    {
        m_clock.setLocal(m_start, QTime(8, 0));
        setUp();
        for (int i = 0; i <= m_days; ++i) {
            const QDate day = m_start.addDays(i);
            m_clock.setLocal(day, QTime(8, 30));
            setRate(day, i);
            morning(day, i);
            trade(day, i);
            if (day < m_today)
                evening(day);
        }
    }

private:
    qint64 money(qint64 hundredths) const { return mulDiv(hundredths, pow10(m_home.decimals), 100); }

    QString part(const char *key, int index) const
    {
        const QStringList parts = T(key).split(QLatin1Char('|'));
        return index < parts.size() ? parts.at(index).trimmed() : QString::number(index + 1);
    }

    qint64 listItem(ListKind kind, int index) const
    {
        const QList<ListItem> items = s.lists.items(kind, true);
        if (items.isEmpty())
            return 0;
        return items.at(qMin(index, items.size() - 1)).id;
    }

    qint64 unitFor(char unit) const
    {
        const char *key = unit == 'k' ? SM_TEXT_KEY("seed.unitKgSymbol")
                                      : unit == 'm' ? SM_TEXT_KEY("seed.unitMetreSymbol")
                                                    : SM_TEXT_KEY("seed.unitPieceSymbol");
        const QList<Unit> units = s.lists.units(true);
        for (const Unit &u : units) {
            if (u.symbol == T(key))
                return u.id;
        }
        return units.first().id;
    }

    qint64 method(MethodType type) const
    {
        for (const PaymentMethod &m : s.money.methods(true)) {
            if (m.type == type)
                return m.id;
        }
        return 0;
    }

    qint64 accountOf(AccountKind kind) const
    {
        for (const MoneyAccount &a : s.money.accounts(true)) {
            if (a.kind == kind && a.currency == m_home.code)
                return a.id;
        }
        return 0;
    }

    void setUp()
    {
        m_home = s.currencies.home();
        // A second currency, taken in cash, with a rate for every day.
        m_foreign = commonCurrency(m_home.code == QLatin1String("USD") ? QStringLiteral("EUR") : QStringLiteral("USD"));
        s.currencies.addCurrency(m_foreign, true);
        setRate(m_start, 0);

        m_cash = method(MethodType::Cash);
        m_card = method(MethodType::Card);
        m_transfer = method(MethodType::Bank);
        m_wallet = method(MethodType::EWallet);
        m_bank = accountOf(AccountKind::Bank);
        m_drawer = s.money.cashDrawer(m_home.code);
        m_foreignDrawer = s.money.cashDrawer(m_foreign.code);
        MoneyAccount foreignBank;
        foreignBank.name = T("demo.foreignBank").arg(m_foreign.code);
        foreignBank.kind = AccountKind::Bank;
        foreignBank.currency = m_foreign.code;
        foreignBank.openingDate = m_start;
        m_foreignBank = s.money.addAccount(foreignBank);

        // Lists.
        QList<qint64> categories;
        const qint64 hardware = s.lists.addCategory(part(SM_TEXT_KEY("demo.categories"), 0), 0);
        categories << hardware << s.lists.addCategory(part(SM_TEXT_KEY("demo.categories"), 1), hardware)
                   << s.lists.addCategory(part(SM_TEXT_KEY("demo.categories"), 2), hardware);
        const qint64 household = s.lists.addCategory(part(SM_TEXT_KEY("demo.categories"), 3), 0);
        categories << household << s.lists.addCategory(part(SM_TEXT_KEY("demo.categories"), 4), household)
                   << s.lists.addCategory(part(SM_TEXT_KEY("demo.categories"), 5), household)
                   << s.lists.addCategory(part(SM_TEXT_KEY("demo.categories"), 6), 0);
        const qint64 brands[] = {s.lists.addItem(ListKind::Brand, part(SM_TEXT_KEY("demo.brands"), 0)),
                                 s.lists.addItem(ListKind::Brand, part(SM_TEXT_KEY("demo.brands"), 1))};
        m_storeRoom = s.lists.addLocation(T("demo.storeRoom"));
        m_fixings = categories.at(2);

        // Suppliers.
        Supplier north;
        north.name = part(SM_TEXT_KEY("demo.suppliers"), 0);
        north.phone = QStringLiteral("555-0150");
        north.currency = m_home.code;
        north.paymentTerms = 30;
        m_suppliers[0] = s.suppliers.save(north);
        Supplier atlas;
        atlas.name = part(SM_TEXT_KEY("demo.suppliers"), 1);
        atlas.phone = QStringLiteral("555-0160");
        atlas.currency = m_foreign.code;
        atlas.paymentTerms = 45;
        m_suppliers[1] = s.suppliers.save(atlas);
        Supplier maker;
        maker.name = T("demo.consignor");
        maker.phone = QStringLiteral("555-0170");
        maker.currency = m_home.code;
        maker.sells = false;
        maker.consigns = true;
        maker.payoutRule.set = true;
        maker.payoutRule.kind = PayoutKind::ConsignorPercent;
        maker.payoutRule.amount = 7000;
        m_consignor = s.suppliers.save(maker);

        // Products, with opening stock.
        for (int i = 0; i < kProductCount; ++i) {
            const ProductPlan &plan = kProducts[i];
            Product p;
            p.code = s.products.nextCode();
            p.name = part(SM_TEXT_KEY("demo.products"), i);
            p.categoryId = categories.at(plan.category);
            p.brandId = plan.brand >= 0 ? brands[plan.brand] : 0;
            p.unitId = unitFor(plan.unit);
            p.sellingPrice = money(plan.price);
            p.costPrice = money(plan.cost);
            p.reorderLevel = plan.reorder * kQuantityOne;
            p.reorderQuantity = plan.opening * kQuantityOne;
            p.supplierId = m_suppliers[plan.supplier];
            const qint64 id = s.products.save(p);
            m_products << id;
            s.stock.addOpeningStock(id, s.lists.shopLocation(), plan.opening * kQuantityOne, money(plan.cost), m_start);
        }
        for (int i = 0; i < 2; ++i) {
            Product p;
            p.code = s.products.nextCode();
            p.name = part(SM_TEXT_KEY("demo.consigned"), i);
            p.categoryId = categories.at(5);
            p.unitId = unitFor('p');
            p.sellingPrice = money(kConsigned[i][0]);
            m_consignedGoods << s.products.save(p);
        }

        // Customers, two of them buying on account.
        for (int i = 0; i < 5; ++i) {
            Customer c;
            c.name = part(SM_TEXT_KEY("demo.customers"), i);
            c.phone = QString::fromLatin1(kPhones[i]);
            if (i < 4)
                c.address = part(SM_TEXT_KEY("demo.addresses"), i);
            if (kCreditLimits[i] > 0) {
                c.creditLimit = money(kCreditLimits[i]);
                c.paymentTerms = 30;
            }
            m_customers << s.customers.save(c);
        }

        // A courier and an e-shop.
        Courier courier;
        courier.name = T("demo.courier");
        courier.phone = QStringLiteral("555-0180");
        courier.defaultFee = money(300);
        m_courier = s.deliveries.saveCourier(courier);
        Eshop eshop;
        eshop.name = T("demo.eshop");
        eshop.website = QStringLiteral("www.example.com");
        eshop.commission.kind = CommissionKind::Percent;
        eshop.commission.amount = 1000;
        eshop.orderFee = money(50);
        eshop.returnKeep = 2000;
        m_eshop = s.eshops.save(eshop);
        for (int i = 0; i < kProductCount; ++i) {
            if (kProducts[i].eshopPrice > 0) {
                s.eshops.list(m_eshop, m_products.at(i), money(kProducts[i].eshopPrice));
                m_listed << m_products.at(i);
            }
        }

        // The owner's money, a float for the drawer, and some of it changed for the foreign supplier.
        transfer(TransferKind::OwnerIn, 0, 0, m_bank, money(400000), T("demo.startingMoney"));
        transfer(TransferKind::OwnerIn, 0, 0, m_drawer, money(10000), T("demo.float"));
        const qint64 toForeign = money(150000);
        transfer(TransferKind::Transfer, m_bank, toForeign, m_foreignBank,
                 fromHome(toForeign, m_home.decimals, m_rate, m_foreign.decimals),
                 T("demo.exchange").arg(m_foreign.code));

        // The clerk.
        s.accounts.addUser(QString::fromLatin1(DemoData::kClerkName), Role::Clerk,
                           QString::fromLatin1(DemoData::kClerkPassword),
                           QString::fromLatin1(DemoData::kClerkPassword));
        m_clerkServices.accounts.signIn(QString::fromLatin1(DemoData::kClerkName),
                                        QString::fromLatin1(DemoData::kClerkPassword));
        m_clerk = &m_clerkServices;
    }

    void setRate(const QDate &day, int i)
    {
        // Around 1.10 of the home currency, moving a little each day.
        m_rate = 11000000000LL + qint64((i * 7) % 11 - 5) * 20000000LL;
        s.currencies.setRate(m_foreign.code, day, m_rate);
    }

    void transfer(TransferKind kind, qint64 from, qint64 fromAmount, qint64 to, qint64 toAmount, const QString &note)
    {
        TransferInput t;
        t.kind = kind;
        t.date = m_clock.today();
        t.fromAccountId = from;
        t.fromAmount = fromAmount;
        t.toAccountId = to;
        t.toAmount = toAmount;
        t.note = note;
        s.transfers.record(t);
    }

    void expense(int category, const QString &description, qint64 account, qint64 amount)
    {
        ExpenseInput e;
        e.date = m_clock.today();
        e.categoryId = listItem(ListKind::ExpenseCategory, category);
        e.description = description;
        e.accountId = account;
        e.amount = amount;
        s.expenses.record(e);
    }

    void morning(const QDate &day, int i)
    {
        // Two days after opening, the potting soil overflows to the store room.
        if (i == 2)
            s.stock.transfer(m_products.at(14), s.lists.shopLocation(), m_storeRoom, 15 * kQuantityOne, day,
                             T("demo.storeRoomNote"));
        // The consigned goods arrive.
        if (i == 3) {
            ConsignmentReceiptInput r;
            r.consignorId = m_consignor;
            r.agreementEnd = day.addDays(90);
            for (int k = 0; k < 2; ++k) {
                ConsignmentLineInput l;
                l.productId = m_consignedGoods.at(k);
                l.quantity = kConsigned[k][1] * kQuantityOne;
                r.lines << l;
            }
            s.consignment.receive(r);
        }
        // Restocking: Northline every week, Atlas every other week.
        if (i % 7 == 2)
            restock(0, day, i);
        if (i % 14 == 4)
            restock(1, day, i);
        // Paying the suppliers.
        if (i % 14 == 12)
            paySupplier(0, m_bank, m_home.code, day);
        if (i == 40)
            paySupplier(1, m_foreignBank, m_foreign.code, day);
        // Expenses: the rent on the first of the month, the bills mid-month, bags and till rolls on Mondays.
        if (day.day() == 1)
            expense(0, T("demo.rent"), m_bank, money(45000));
        if (day.day() == 15) {
            expense(2, T("demo.electricity"), m_bank, money(6500));
            expense(3, T("demo.internet"), m_bank, money(3000));
        }
        if (day.dayOfWeek() == 1)
            expense(4, T("demo.supplies"), m_drawer, money(1200));
        // The courier is paid what the shop owes them twice a month, from the bank (FR-D5).
        if (day.day() == 1 || day.day() == 16) {
            const qint64 owed = s.deliveries.feesOwed(m_courier);
            if (owed > 0) {
                CourierPaymentInput p;
                p.courierId = m_courier;
                p.date = day;
                p.amount = owed;
                p.accountId = m_bank;
                s.deliveries.payCourier(p);
            }
        }
        // The last customer pays in advance, and later has some of that store credit paid back (FR-K5).
        if (i == 25) {
            CustomerPaymentInput p;
            p.customerId = m_customers.at(4);
            p.date = day;
            p.methodId = m_cash;
            p.amount = money(6000);
            s.customerPayments.pay(p);
        }
        if (i == 52 && s.receivables.balance(m_customers.at(4)).credit >= money(2000)) {
            PaybackInput p;
            p.customerId = m_customers.at(4);
            p.date = day;
            p.methodId = m_cash;
            p.amount = money(2000);
            p.note = T("demo.paybackNote");
            s.customerPayments.payBack(p);
        }
        // Customers on account pay half of what they owe every ten days.
        if (i % 10 == 8) {
            for (int k = 0; k < 2; ++k) {
                const qint64 owed = s.receivables.balance(m_customers.at(k)).balance();
                if (owed <= 0)
                    continue;
                CustomerPaymentInput p;
                p.customerId = m_customers.at(k);
                p.date = day;
                p.methodId = k == 0 ? m_cash : m_transfer;
                p.amount = qMax<qint64>(1, owed / 2);
                s.customerPayments.pay(p);
            }
        }
        // Yesterday's deliveries go out and arrive, but the last ones are still on their way.
        for (const qint64 id : m_waitingDeliveries) {
            if (day >= m_today && id == m_waitingDeliveries.last())
                continue;
            s.deliveries.sendOut(id);
            if (day < m_today)
                s.deliveries.markDelivered(id);
        }
        m_waitingDeliveries.clear();
        // A count of the fixings, a tube of soap lost, and a price rise.
        if (i == 45)
            countFixings(day);
        if (i == 20)
            s.stock.writeOff(m_products.at(9), s.lists.shopLocation(), kQuantityOne,
                             listItem(ListKind::WriteOffReason, 1), day);
        if (i == 30) {
            Product kettle = s.products.product(m_products.at(12));
            kettle.sellingPrice = money(2550);
            s.products.save(kettle);
        }
        // The consignor is paid from the bank account in the other currency (FR-N3), and the e-shop its commission.
        if (i == 40) {
            PayoutInput p;
            p.consignorId = m_consignor;
            p.date = day;
            p.accountId = m_foreignBank;
            if (s.consignment.owed(m_consignor) > 0)
                s.consignment.pay(p);
        }
        if (i == 31 || i == 59) {
            const qint64 owed = s.eshops.owed(m_eshop);
            if (owed > 0) {
                EshopPaymentInput p;
                p.eshopId = m_eshop;
                p.date = day;
                p.accountId = m_bank;
                p.amount = owed;
                s.eshops.pay(p);
            }
        }
        // An order to Atlas, sent and not yet here.
        if (day == m_today.addDays(-3)) {
            OrderInput o;
            o.supplierId = m_suppliers[1];
            o.orderDate = day;
            o.expectedDate = day.addDays(10);
            o.note = T("demo.orderNote");
            for (int k : {1, 12}) {
                GoodsLineInput l;
                l.productId = m_products.at(k);
                l.packs = 6 * kQuantityOne;
                l.packPrice = foreignCost(k);
                o.lines << l;
            }
            s.purchases.sendOrder(s.purchases.createOrder(o));
        }
    }

    qint64 foreignCost(int product) const
    {
        return fromHome(money(kProducts[product].cost), m_home.decimals, m_rate, m_foreign.decimals);
    }

    void restock(int supplier, const QDate &day, int i)
    {
        PurchaseInput p;
        p.supplierId = m_suppliers[supplier];
        p.receivedDate = day;
        p.invoiceNumber = QStringLiteral("%1-%2").arg(supplier == 0 ? QStringLiteral("NW") : QStringLiteral("AI"))
                              .arg(1000 + i);
        for (int k = 0; k < kProductCount; ++k) {
            const ProductPlan &plan = kProducts[k];
            if (plan.supplier != supplier)
                continue;
            const qint64 onHand = s.stock.onHand(m_products.at(k), s.lists.shopLocation());
            const qint64 target = plan.opening * kQuantityOne;
            if (onHand > target / 2)
                continue;
            GoodsLineInput l;
            l.productId = m_products.at(k);
            l.packs = ((target - onHand) / kQuantityOne + 1) * kQuantityOne;
            // The hammer costs 8% more from the second month.
            qint64 cost = money(plan.cost);
            if (k == 0 && i >= 30)
                cost = mulDiv(cost, 108, 100);
            l.packPrice = supplier == 0 ? cost : foreignCost(k);
            p.lines << l;
        }
        if (p.lines.isEmpty())
            return;
        if (supplier == 0 && i % 21 == 2)
            p.charges = money(1500); // delivery
        s.purchases.post(p);
    }

    void paySupplier(int supplier, qint64 account, const QString &currency, const QDate &day)
    {
        qint64 owed = 0;
        for (const SupplierBalance &b : s.payables.balances(m_suppliers[supplier])) {
            if (b.currency == currency)
                owed = b.balance();
        }
        if (owed <= 0)
            return;
        SupplierPaymentInput p;
        p.supplierId = m_suppliers[supplier];
        p.date = day;
        p.accountId = account;
        p.accountAmount = supplier == 0 ? owed : qMin(owed, s.money.account(account).balance);
        p.currency = currency;
        p.reference = QStringLiteral("TR-%1").arg(day.toString(QStringLiteral("MMdd")));
        if (p.accountAmount > 0)
            s.payables.pay(p);
    }

    void countFixings(const QDate &day)
    {
        const qint64 id = s.counts.start(s.lists.shopLocation(), m_fixings, 0, day, T("demo.countNote"));
        bool short1 = false;
        for (const CountLine &l : s.counts.lines(id)) {
            qint64 counted = l.expected;
            if (!short1 && l.expected >= 2 * kQuantityOne) {
                counted -= kQuantityOne;
                short1 = true;
            }
            s.counts.setCounted(id, l.productId, counted);
        }
        s.counts.post(id);
    }

    // One sale's lines: one to three products in stock.
    QList<SaleLineInput> pickLines(bool listedOnly)
    {
        QList<SaleLineInput> lines;
        const int wanted = 1 + m_dice.roll(3);
        QList<qint64> pool = listedOnly ? m_listed : m_products;
        if (!listedOnly && m_dice.roll(6) == 0)
            pool << m_consignedGoods;
        for (int n = 0; n < wanted * 3 && lines.size() < wanted; ++n) {
            const int index = m_dice.roll(pool.size());
            const qint64 product = pool.at(index);
            bool taken = false;
            for (const SaleLineInput &l : lines)
                taken = taken || l.productId == product;
            if (taken)
                continue;
            const int planIndex = m_products.indexOf(product);
            const char unit = planIndex >= 0 ? kProducts[planIndex].unit : 'p';
            qint64 quantity = (1 + m_dice.roll(unit == 'p' ? 2 : 4)) * kQuantityOne;
            if (unit == 'k')
                quantity = quantity / 2 + 250 * m_dice.roll(3);
            if (unit == 'm')
                quantity *= 3;
            if (s.stock.onHandForSale(product) < quantity)
                continue;
            SaleLineInput l;
            l.productId = product;
            l.quantity = quantity;
            lines << l;
        }
        return lines;
    }

    qint64 roundUp(qint64 amount, int decimals) const
    {
        const qint64 unit = pow10(decimals);
        return (amount + unit - 1) / unit * unit;
    }

    SalePaymentInput pay(qint64 methodId, qint64 amount, const QString &currency = QString())
    {
        SalePaymentInput p;
        p.methodId = methodId;
        p.amount = amount;
        p.currency = currency;
        return p;
    }

    void trade(const QDate &day, int i)
    {
        int count = 4 + m_dice.roll(5);
        if (day.dayOfWeek() == 6)
            count += 3;
        if (day.dayOfWeek() == 7)
            count = 2 + m_dice.roll(3);
        QList<int> minutes;
        for (int n = 0; n < count; ++n)
            minutes << 9 * 60 + m_dice.roll(9 * 60);
        std::sort(minutes.begin(), minutes.end());
        const QDateTime realLocal = m_realNow.toLocalTime();
        for (int n = 0; n < count; ++n) {
            const QTime time(minutes.at(n) / 60, minutes.at(n) % 60);
            if (day == m_today && time >= realLocal.time())
                break;
            m_clock.setLocal(day, time);
            sell(day, i, n, time);
        }
        // Takings brought back a few days later: one a week.
        if (i % 7 == 5 && !m_returnable.isEmpty())
            takeReturn();
    }

    void sell(const QDate &day, int i, int n, const QTime &time)
    {
        // The clerk serves on weekday afternoons.
        const bool byClerk = m_clerk && day.dayOfWeek() <= 5 && time.hour() >= 14;
        Services &seller = byClerk ? *m_clerk : s;
        const int kind = m_dice.roll(20);
        SaleInput in;
        in.lines = pickLines(kind == 19 && !byClerk);
        if (in.lines.isEmpty())
            return;
        if (!byClerk && kind == 19) {
            in.eshopId = m_eshop;
            in.eshopOrder = QStringLiteral("MH-%1").arg(5000 + i * 10 + n);
        }
        if (!byClerk && n == 0 && m_dice.roll(4) == 0)
            in.lines.first().discountPercent = 1000;
        // A delivery every third day, and two yesterday, to someone with an address; the courier collects.
        const bool delivered = (n == 1 && i % 3 == 0) || (i == m_days - 1 && (n == 1 || n == 2));
        if (!byClerk && delivered && day > m_start) {
            in.customerId = m_customers.at(2 + m_dice.roll(2));
            in.delivery.wanted = true;
            in.delivery.courierId = m_courier;
            in.delivery.fee = money(400);
            const qint64 saleId = s.sales.post(in);
            m_waitingDeliveries << s.deliveries.deliveryForSale(saleId);
            return;
        }
        const qint64 total = seller.sales.preview(in).total;
        bool homeCash = false;
        if (!byClerk && (kind == 17 || kind == 18)) {
            // On account, while within the limit.
            const int k = kind - 17;
            const qint64 owed = s.receivables.balance(m_customers.at(k)).balance();
            if (owed + total <= money(kCreditLimits[k])) {
                in.customerId = m_customers.at(k);
                s.sales.post(in);
                return;
            }
        }
        if (in.eshopId != 0) {
            in.payments << pay(m_card, total);
        } else if (kind == 16) {
            // Paid in the other currency's cash, with change in the home currency.
            in.payments << pay(m_cash, roundUp(s.sales.inCurrency(total, m_foreign.code, day), m_foreign.decimals),
                               m_foreign.code);
        } else if (kind >= 11 && kind <= 15) {
            in.payments << pay(m_card, total);
        } else if (kind == 10) {
            in.payments << pay(m_wallet, total);
        } else {
            in.payments << pay(m_cash, roundUp(total, m_home.decimals));
            homeCash = true;
        }
        const qint64 saleId = seller.sales.post(in);
        if (homeCash && !byClerk)
            m_returnable << saleId;
    }

    void takeReturn()
    {
        const qint64 saleId = m_returnable.at(m_dice.roll(m_returnable.size()));
        m_returnable.removeAll(saleId);
        const Sale sale = s.sales.saleForReturn(saleId);
        const SaleLine &line = sale.lines.first();
        if (line.quantity < kQuantityOne || line.quantity % kQuantityOne != 0)
            return;
        ReturnInput r;
        r.saleId = saleId;
        ReturnLineInput l;
        l.saleLineId = line.id;
        l.quantity = kQuantityOne;
        r.lines << l;
        r.reasonId = listItem(ListKind::ReturnReason, m_dice.roll(3));
        s.returns.post(r);
    }

    void evening(const QDate &day)
    {
        m_clock.setLocal(day, QTime(18, 45));
        // The courier hands over the cash on Saturdays, keeping their fees every other week (FR-D5). Once they bring
        // it in the other currency, into its drawer (FR-C10).
        if (day.dayOfWeek() == 6 && s.deliveries.courier(m_courier).held > 0) {
            const int i = int(m_start.daysTo(day));
            HandoverInput h;
            h.courierId = m_courier;
            if (day.weekNumber() % 2 == 0)
                h.feeTaken = 0;
            if (i >= 44 && i < 51)
                h.accountId = m_foreignDrawer;
            s.deliveries.handOver(h);
        }
        // The cash beyond the float goes to the bank on Saturdays.
        if (day.dayOfWeek() == 6) {
            const qint64 extra = s.money.account(m_drawer).balance - money(10000);
            if (extra > 0)
                transfer(TransferKind::Transfer, m_drawer, extra, m_bank, 0, T("demo.deposit"));
            const qint64 foreign = s.money.account(m_foreignDrawer).balance;
            if (foreign > 0)
                transfer(TransferKind::Transfer, m_foreignDrawer, foreign, m_foreignBank, 0, T("demo.deposit"));
        }
    }

    Services &s;
    Services &m_clerkServices;
    Services *m_clerk = nullptr;
    FixedClock &m_clock;
    const int m_days;
    const QDate m_today;
    const QDateTime m_realNow;
    const QDate m_start;
    Dice m_dice;
    Currency m_home;
    Currency m_foreign;
    qint64 m_rate = 0;
    qint64 m_cash = 0;
    qint64 m_card = 0;
    qint64 m_transfer = 0;
    qint64 m_wallet = 0;
    qint64 m_bank = 0;
    qint64 m_drawer = 0;
    qint64 m_foreignDrawer = 0;
    qint64 m_foreignBank = 0;
    qint64 m_storeRoom = 0;
    qint64 m_fixings = 0;
    qint64 m_suppliers[2] = {0, 0};
    qint64 m_consignor = 0;
    QList<qint64> m_products;
    QList<qint64> m_consignedGoods;
    QList<qint64> m_listed;
    QList<qint64> m_customers;
    qint64 m_courier = 0;
    qint64 m_eshop = 0;
    QList<qint64> m_waitingDeliveries;
    QList<qint64> m_returnable;
};

} // namespace

bool DemoData::canLoad(Services &services)
{
    Database &db = services.db;
    if (db.scalarInt(QStringLiteral("SELECT count(*) FROM users")) != 1)
        return false;
    const char *const tables[] = {"products", "suppliers", "customers", "couriers", "eshops", "sales",
                                  "purchases", "purchase_orders", "account_entries", "stock_movements"};
    for (const char *table : tables) {
        if (db.scalarInt(QStringLiteral("SELECT count(*) FROM %1").arg(QLatin1String(table))) != 0)
            return false;
    }
    return true;
}

void DemoData::load(Services &main)
{
    loadDays(main, kDays);
}

void DemoData::loadDays(Services &main, int days)
{
    main.accounts.requireAdmin();
    if (!canLoad(main))
        throw Error(T("demo.notEmpty"));
    const QDateTime realNow = main.clock.nowUtc();
    FixedClock clock(realNow);
    Services admin(main.db, clock, main.dataDir);
    admin.accounts.continueSessionOf(main.accounts);
    Transaction tx(main.db);
    // The clerk signs in on the same clock once added.
    Services clerk(main.db, clock, main.dataDir);
    Builder builder(admin, clerk, clock, main.clock.today(), realNow, days);
    builder.run();
    main.audit.record(QStringLiteral("demoLoaded"), T("auditDetails.demoLoaded").arg(days));
    tx.commit();
}

} // namespace sm

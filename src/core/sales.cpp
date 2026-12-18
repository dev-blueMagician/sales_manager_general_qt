#include "sales.h"

#include "accounts.h"
#include "audit.h"
#include "clock.h"
#include "consignment.h"
#include "currencies.h"
#include "customers.h"
#include "damage.h"
#include "db/database.h"
#include "docnumbers.h"
#include "error.h"
#include "lists.h"
#include "money.h"
#include "moneyaccounts.h"
#include "products.h"
#include "quantity.h"
#include "settings.h"
#include "stock.h"
#include "texts.h"

#include <QHash>
#include <QSqlQuery>

namespace sm {

namespace {

// True when a home amount is less than one minor unit of a currency at a rate: then a part in that currency that
// pays the rest to within it settles the sale (FR-C8).
bool underOneUnit(qint64 homeAmount, int decimals, qint64 rate, int homeDecimals)
{
    const __int128 left = static_cast<__int128>(homeAmount) * kRateOne * pow10(decimals);
    const __int128 right = static_cast<__int128>(rate) * pow10(homeDecimals);
    return left < right;
}

// FR-D7: a delivery's fee typed in another currency is worked out in the home currency at the date's rate. What was
// typed is kept for the receipt; nothing is kept when it was typed in the home currency.
qint64 feeInHome(const CurrencyService &currencies, qint64 amount, const QString &code, const QDate &date,
                 QString *typedCurrency, qint64 *typedAmount)
{
    const Currency home = currencies.home();
    if (code.isEmpty() || code == home.code)
        return amount;
    if (!currencies.isActive(code))
        throw Error(T("sales.deliveryCurrencyInactive").arg(code), QStringLiteral("deliveryFee"));
    const Currency c = currencies.currency(code);
    *typedCurrency = c.code;
    *typedAmount = amount;
    return toHome(amount, c.decimals, currencies.rateFor(c.code, date), home.decimals);
}

const char *const kSaleColumns =
    "SELECT s.id, s.number, s.sale_date, coalesce(s.customer_id, 0), coalesce(c.name, ''), coalesce(c.phone, ''), "
    "s.goods_total, s.line_discounts, s.sale_discount, s.total, s.credit_used, s.exchange_credit, s.paid, s.rounding, "
    "coalesce(s.due_date, ''), s.note, s.status = 'voided', s.void_reason, coalesce(u.username, ''), "
    "coalesce(s.created_by, 0), s.created_at, "
    "CASE s.status WHEN 'voided' THEN 0 ELSE s.total - s.paid - s.rounding - "
    "coalesce((SELECT sum(a.amount) FROM customer_allocations a WHERE a.sale_id = s.id), 0) END, "
    "s.delivery_fee, coalesce(s.eshop_id, 0), coalesce(es.name, ''), s.eshop_order, s.eshop_order_fee, "
    "s.eshop_delivery_commission "
    "FROM sales s LEFT JOIN customers c ON c.id = s.customer_id LEFT JOIN users u ON u.id = s.created_by "
    "LEFT JOIN eshops es ON es.id = s.eshop_id";

Sale readSale(const QSqlQuery &q)
{
    Sale s;
    s.id = q.value(0).toLongLong();
    s.number = q.value(1).toString();
    s.date = fromStoredDate(q.value(2).toString());
    s.customerId = q.value(3).toLongLong();
    s.customerName = q.value(4).toString().isEmpty() ? q.value(5).toString() : q.value(4).toString();
    s.goodsTotal = q.value(6).toLongLong();
    s.lineDiscounts = q.value(7).toLongLong();
    s.saleDiscount = q.value(8).toLongLong();
    s.total = q.value(9).toLongLong();
    s.creditUsed = q.value(10).toLongLong();
    s.exchangeCredit = q.value(11).toLongLong();
    s.due = s.total - s.creditUsed - s.exchangeCredit;
    s.paid = q.value(12).toLongLong();
    s.rounding = q.value(13).toLongLong();
    s.dueDate = fromStoredDate(q.value(14).toString());
    s.note = q.value(15).toString();
    s.voided = q.value(16).toInt() == 1;
    s.voidReason = q.value(17).toString();
    s.clerk = q.value(18).toString();
    s.clerkId = q.value(19).toLongLong();
    s.createdAt = fromStoredTime(q.value(20).toString());
    s.outstanding = q.value(21).toLongLong();
    s.deliveryFee = q.value(22).toLongLong();
    s.eshopId = q.value(23).toLongLong();
    s.eshopName = q.value(24).toString();
    s.eshopOrder = q.value(25).toString();
    s.eshopOrderFee = q.value(26).toLongLong();
    s.eshopDeliveryCommission = q.value(27).toLongLong();
    return s;
}

const char *const kRuleSources[] = {"product", "category", "parentCategory", "eshop"};

QString ruleSourceCode(RuleSource source)
{
    return QString::fromLatin1(kRuleSources[int(source)]);
}

RuleSource ruleSourceFromCode(const QString &code)
{
    for (int i = 0; i < 4; ++i) {
        if (code == QLatin1String(kRuleSources[i]))
            return RuleSource(i);
    }
    return RuleSource::Eshop;
}

} // namespace

SaleService::SaleService(Database &db, AuditLog &audit, AccountService &accounts, ApprovalService &approvals,
                         SettingsService &settings, CurrencyService &currencies, ListService &lists,
                         ProductService &products, StockService &stock, DamageService &damage, MoneyService &money,
                         CustomerService &customers, ReceivablesService &receivables, EshopService &eshops,
                         ConsignmentService &consignment, const Clock &clock)
    : m_db(db)
    , m_audit(audit)
    , m_accounts(accounts)
    , m_approvals(approvals)
    , m_settings(settings)
    , m_currencies(currencies)
    , m_lists(lists)
    , m_products(products)
    , m_stock(stock)
    , m_damage(damage)
    , m_money(money)
    , m_customers(customers)
    , m_receivables(receivables)
    , m_eshops(eshops)
    , m_consignment(consignment)
    , m_clock(clock)
{
}

qint64 SaleService::clerkDiscountLimit() const
{
    return m_settings.intValue(setting::kDiscountLimit, 10 * kPercentOne);
}

void SaleService::setClerkDiscountLimit(qint64 hundredths)
{
    m_accounts.requireAdmin();
    if (hundredths < 0 || hundredths > kPercentAll)
        throw Error(T("settings.discountLimitInvalid"), QStringLiteral("discountLimit"));
    Transaction tx(m_db);
    m_settings.setInt(setting::kDiscountLimit, hundredths);
    m_audit.record(QStringLiteral("settingsChanged"), T("settings.discountLimit"));
    tx.commit();
}

bool SaleService::belowZeroFreely() const
{
    return m_settings.boolValue(setting::kBelowZeroFreely, false);
}

void SaleService::setBelowZeroFreely(bool freely)
{
    m_accounts.requireAdmin();
    Transaction tx(m_db);
    m_settings.setBool(setting::kBelowZeroFreely, freely);
    m_audit.record(QStringLiteral("settingsChanged"), T("settings.belowZeroFreely"));
    tx.commit();
}

Sale SaleService::preview(const SaleInput &input) const
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    const Currency home = m_currencies.home();
    const bool admin = m_accounts.isAdmin();
    Sale s;
    s.date = input.date.isValid() ? input.date : m_clock.today();
    s.note = input.note.trimmed();
    Customer customer;
    if (input.customerId != 0) {
        customer = m_customers.customer(input.customerId);
        if (!customer.active || customer.erased)
            throw Error(T("sales.customerInactive").arg(customer.displayName()), QStringLiteral("customer"));
        s.customerId = customer.id;
        s.customerName = customer.displayName();
    }
    if (input.lines.isEmpty())
        throw Error(T("sales.noLines"), QStringLiteral("lines"));

    // An e-shop's order (FR-E3).
    Eshop eshop;
    if (input.eshopId != 0) {
        eshop = m_eshops.eshop(input.eshopId);
        if (!eshop.active)
            throw Error(T("sales.eshopInactive").arg(eshop.name), QStringLiteral("channel"));
        s.eshopId = eshop.id;
        s.eshopName = eshop.name;
        s.eshopOrder = input.eshopOrder.trimmed();
    }
    // A delivery (FR-D2): at the customer's address unless another is typed. A walk-in's address is typed, and what
    // they don't pay at the counter is collected by the courier.
    if (input.delivery.wanted) {
        const DeliveryInput &d = input.delivery;
        s.delivery.address = d.address.trimmed().isEmpty() ? customer.address.trimmed() : d.address.trimmed();
        if (s.delivery.address.isEmpty())
            throw Error(T("sales.deliveryAddressMissing"), QStringLiteral("deliveryAddress"));
        s.delivery.phone = d.phone.trimmed().isEmpty() ? customer.phone.trimmed() : d.phone.trimmed();
        s.delivery.note = d.note.trimmed();
        s.delivery.status = QStringLiteral("waiting");
        // FR-D6: only a named customer's delivery can go on their account.
        if (d.onAccount && customer.id == 0)
            throw Error(T("sales.deliveryOnAccountNeedsCustomer"), QStringLiteral("customer"));
        s.delivery.onAccount = d.onAccount;
        s.delivery.shopPays = d.shopPays;
        qint64 courierFee = 0;
        if (d.courierId != 0) {
            QSqlQuery c = m_db.exec(QStringLiteral("SELECT name, default_fee, active FROM couriers WHERE id = ?"), {d.courierId});
            if (!c.next() || c.value(2).toInt() != 1)
                throw Error(T("sales.courierInactive"), QStringLiteral("courier"));
            s.delivery.courierName = c.value(0).toString();
            courierFee = c.value(1).toLongLong();
        }
        if (d.fee < 0 || d.courierFee < -1)
            throw Error(T("sales.deliveryFeeInvalid"), QStringLiteral("deliveryFee"));
        // FR-D7: a free delivery puts nothing on the bill; a fee typed in another currency goes at the day's rate.
        if (d.shopPays && d.fee != 0)
            throw Error(T("sales.deliveryFeeShopPays"), QStringLiteral("deliveryFee"));
        s.deliveryFee = feeInHome(m_currencies, d.fee, d.feeCurrency, s.date, &s.delivery.feeCurrency,
                                  &s.delivery.feeAmount);
        s.delivery.courierFee = d.courierFee >= 0
                                    ? feeInHome(m_currencies, d.courierFee, d.courierFeeCurrency, s.date,
                                                &s.delivery.courierFeeCurrency, &s.delivery.courierFeeAmount)
                                    : courierFee;
    }

    // The lines: price, line discount, and what each takes from stock.
    const qint64 shop = m_lists.shopLocation();
    const qint64 damagedLocation = m_lists.damagedLocation();
    QList<qint64> wantedOrder;
    QHash<qint64, qint64> wanted;
    QHash<qint64, qint64> fromReports;
    QList<qint64> nets;
    QList<PayoutRule> rules; // a consigned line's
    QList<qint64> minPrices;
    for (int i = 0; i < input.lines.size(); ++i) {
        const SaleLineInput &in = input.lines.at(i);
        const Product p = m_products.product(in.productId);
        if (!p.active)
            throw Error(T("sales.productInactive").arg(p.name), QStringLiteral("lines"));
        if (in.quantity <= 0 || !fitsDecimals(in.quantity, p.unitDecimals))
            throw Error(T("sales.quantityInvalid").arg(p.name).arg(p.unitDecimals), QStringLiteral("lines"));
        SaleLine l;
        l.productId = p.id;
        l.productCode = p.code;
        l.productName = p.name;
        l.unitSymbol = p.unitSymbol;
        l.unitDecimals = p.unitDecimals;
        l.quantity = in.quantity;
        if (in.damageReportId != 0) {
            const DamageReport d = m_damage.damageReport(in.damageReportId);
            if (d.productId != p.id || d.status != DamageStatus::ForSale)
                throw Error(T("sales.damagedNotOnSale").arg(p.name), QStringLiteral("lines"));
            fromReports[d.id] += in.quantity;
            if (fromReports.value(d.id) > d.quantityLeft)
                throw Error(T("sales.damagedNotEnough").arg(p.name, formatQuantity(d.quantityLeft), p.unitSymbol),
                            QStringLiteral("lines"));
            l.damageReportId = d.id;
            l.locationId = damagedLocation;
            l.listPrice = d.salePrice;
        } else {
            l.locationId = shop;
            l.listPrice = p.sellingPrice;
            // An e-shop order sells at the e-shop's price when the product is listed there with one (FR-E6).
            if (eshop.id != 0) {
                const qint64 listed = m_eshops.listedPrice(eshop.id, p.id);
                if (listed >= 0)
                    l.listPrice = listed;
            }
            if (!wanted.contains(p.id))
                wantedOrder << p.id;
            wanted[p.id] += in.quantity;
        }
        if (in.price < -1)
            throw Error(T("products.priceNegative"), QStringLiteral("lines"));
        l.price = in.price >= 0 ? in.price : l.listPrice;
        l.lineTotal = mulDiv(l.price, l.quantity, kQuantityOne);
        if (in.discount < 0 || in.discountPercent < 0 || in.discountPercent > kPercentAll)
            throw Error(T("sales.discountInvalid"), QStringLiteral("lines"));
        l.lineDiscount = in.discount > 0 ? in.discount : percentOf(l.lineTotal, in.discountPercent);
        if (l.lineDiscount > l.lineTotal)
            throw Error(T("sales.discountTooBig").arg(p.name), QStringLiteral("lines"));
        // FR-S2: admins change a line's price; clerks need approval to.
        if (l.price != l.listPrice && !admin)
            s.needs << ApprovalNeed{QStringLiteral("price:%1:%2:%3").arg(i).arg(p.id).arg(l.price),
                                    T("approvals.price").arg(p.name, formatMoney(l.price, home),
                                                             formatMoney(l.listPrice, home))};
        PayoutRule rule;
        if (p.consignorId != 0) {
            rule = m_consignment.ruleFor(p);
            if (!rule.set)
                throw Error(T("sales.consignedNoRule").arg(p.name), QStringLiteral("lines"));
            l.consignorId = p.consignorId;
            l.consignorName = p.consignorName;
        }
        rules << rule;
        minPrices << p.minPrice;
        s.goodsTotal += l.lineTotal;
        s.lineDiscounts += l.lineDiscount;
        nets << l.lineTotal - l.lineDiscount;
        s.lines.append(l);
    }

    // The sale's discount is shared over the lines by their value (FR-S2).
    const qint64 subtotal = s.goodsTotal - s.lineDiscounts;
    if (input.saleDiscount < 0 || input.saleDiscountPercent < 0 || input.saleDiscountPercent > kPercentAll)
        throw Error(T("sales.discountInvalid"), QStringLiteral("saleDiscount"));
    s.saleDiscount = input.saleDiscount > 0 ? input.saleDiscount : percentOf(subtotal, input.saleDiscountPercent);
    if (s.saleDiscount > subtotal)
        throw Error(T("sales.saleDiscountTooBig"), QStringLiteral("saleDiscount"));
    const QList<qint64> shares = splitByWeights(s.saleDiscount, nets);
    const qint64 limit = clerkDiscountLimit();
    for (int i = 0; i < s.lines.size(); ++i) {
        SaleLine &l = s.lines[i];
        l.saleDiscountShare = shares.at(i);
        l.netTotal = l.lineTotal - l.lineDiscount - l.saleDiscountShare;
        // What the consignor gets is worked out from the price after discounts (FR-N2). Below the lowest price, or
        // leaving the shop less than nothing, a clerk needs approval.
        if (l.consignorId != 0) {
            l.payout = consignorShare(rules.at(i), l.netTotal, l.quantity);
            const qint64 minPrice = minPrices.at(i);
            if (!admin && minPrice >= 0 && l.netTotal < mulDiv(minPrice, l.quantity, kQuantityOne))
                s.needs << ApprovalNeed{QStringLiteral("belowMinimum:%1:%2:%3").arg(i).arg(l.productId).arg(l.netTotal),
                                        T("approvals.belowMinimum").arg(l.productName, formatMoney(minPrice, home))};
            if (!admin && l.payout > l.netTotal)
                s.needs << ApprovalNeed{QStringLiteral("consignedLoss:%1:%2:%3").arg(i).arg(l.productId).arg(l.netTotal),
                                        T("approvals.consignedLoss").arg(l.productName, formatMoney(l.payout, home))};
        }
        // An e-shop's commission on the line, by the most specific rule (FR-E2, FR-E4).
        if (eshop.id != 0) {
            l.appliedCommission = m_eshops.commissionFor(eshop.id, l.productId);
            l.commission = commissionOn(l.appliedCommission.commission, l.netTotal, l.quantity);
            s.commission += l.commission;
        }
        // The clerk's limit is checked on each line: its whole discount, its share of the sale's included.
        const qint64 whole = l.lineDiscount + l.saleDiscountShare;
        if (!admin && whole > 0 && static_cast<__int128>(whole) * kPercentAll > static_cast<__int128>(limit) * l.lineTotal) {
            const qint64 percent = roundDiv(static_cast<__int128>(whole) * kPercentAll, l.lineTotal);
            s.needs << ApprovalNeed{QStringLiteral("discount:%1:%2:%3").arg(i).arg(l.productId).arg(whole),
                                    T("approvals.discount").arg(formatPercent(percent), l.productName, formatPercent(limit))};
        }
    }
    s.total = subtotal - s.saleDiscount + s.deliveryFee;
    if (eshop.id != 0) {
        s.eshopOrderFee = eshop.orderFee;
        if (eshop.onDeliveryFee && eshop.commission.kind == CommissionKind::Percent)
            s.eshopDeliveryCommission = percentOf(s.deliveryFee, eshop.commission.amount);
        s.commission += s.eshopOrderFee + s.eshopDeliveryCommission;
    }

    // Selling more than is on hand (FR-G8).
    if (!belowZeroFreely()) {
        for (qint64 productId : wantedOrder) {
            const qint64 onHand = m_stock.onHand(productId, shop);
            if (wanted.value(productId) <= onHand)
                continue;
            const Product p = m_products.product(productId);
            if (admin)
                s.needsBelowZeroReason = true;
            else
                s.needs << ApprovalNeed{QStringLiteral("belowZero:%1:%2").arg(productId).arg(wanted.value(productId)),
                                        T("approvals.belowZero").arg(formatQuantity(wanted.value(productId)),
                                                                     p.unitSymbol, p.name, formatQuantity(onHand))};
        }
    }

    // What the counter takes: the total less what an exchange's return pays and the customer's credit.
    if (input.exchangeCredit < 0 || input.exchangeCredit > s.total)
        throw Error(T("sales.exchangeCreditInvalid"));
    s.exchangeCredit = input.exchangeCredit;
    CustomerBalance balance;
    if (customer.id != 0) {
        balance = m_receivables.balance(customer.id);
        s.creditUsed = qMin(qMax<qint64>(balance.credit, 0), s.total - s.exchangeCredit);
    }
    s.due = s.total - s.exchangeCredit - s.creditUsed;

    // The payments (FR-C8).
    qint64 paid = 0;
    qint64 other = 0;
    for (const SalePaymentInput &in : input.payments) {
        if (in.amount <= 0)
            throw Error(T("sales.paymentInvalid"), QStringLiteral("payAmount"));
        const PaymentMethod m = m_money.method(in.methodId);
        if (!m.active)
            throw Error(T("sales.methodInactive").arg(m.name), QStringLiteral("payMethod"));
        SalePayment p;
        p.methodId = m.id;
        p.methodName = m.name;
        p.cash = m.type == MethodType::Cash;
        p.currency = !in.currency.isEmpty() ? in.currency : p.cash ? home.code : m.currency;
        p.accountId = m_money.accountFor(m.id, p.currency);
        const Currency c = m_currencies.currency(p.currency);
        p.rate = m_currencies.rateFor(p.currency, s.date);
        p.amount = in.amount;
        p.homeAmount = toHome(p.amount, c.decimals, p.rate, home.decimals);
        p.fee = m.fee;
        paid += p.homeAmount;
        if (!p.cash)
            other += p.homeAmount;
        s.payments.append(p);
    }
    // Card, bank, e-wallet and cheque parts pay only up to what is due; only cash gives change.
    if (other > s.due)
        throw Error(T("sales.otherOverDue").arg(formatMoney(s.due, home)), QStringLiteral("payAmount"));
    s.paid = paid;
    const qint64 over = paid - s.due;
    const SalePayment last = s.payments.isEmpty() ? SalePayment() : s.payments.last();
    const bool lastForeign = !s.payments.isEmpty() && last.currency != home.code;
    const int lastDecimals = lastForeign ? m_currencies.currency(last.currency).decimals : home.decimals;
    if (over > 0) {
        if (lastForeign && underOneUnit(over, lastDecimals, last.rate, home.decimals)) {
            s.rounding = -over;
        } else {
            // Card parts pay only up to what is due, so what is over was paid in cash.
            s.changeCurrency = input.changeCurrency.isEmpty() ? home.code : input.changeCurrency;
            if (s.changeCurrency != home.code && !m_currencies.takesCash(s.changeCurrency))
                throw Error(T("sales.changeNotCash").arg(s.changeCurrency), QStringLiteral("changeCurrency"));
            const Currency cc = m_currencies.currency(s.changeCurrency);
            const qint64 rate = m_currencies.rateFor(cc.code, s.date);
            s.changeAmount = fromHome(over, home.decimals, rate, cc.decimals);
            s.change = toHome(s.changeAmount, cc.decimals, rate, home.decimals);
            s.rounding = s.change - over;
            s.paid = paid - s.change;
            if (s.changeAmount > 0) {
                SalePayment ch;
                ch.change = true;
                ch.cash = true;
                ch.currency = cc.code;
                ch.accountId = m_money.cashDrawer(cc.code);
                ch.amount = s.changeAmount;
                ch.rate = rate;
                ch.homeAmount = s.change;
                s.payments.append(ch);
            }
        }
    } else if (over < 0 && lastForeign && underOneUnit(-over, lastDecimals, last.rate, home.decimals)) {
        s.rounding = -over;
    }
    s.outstanding = s.due - s.paid - s.rounding;
    s.remaining = s.outstanding;
    // What a delivery leaves is collected on delivery (FR-D4), unless it goes on the customer's account (FR-D6).
    const bool onDelivery = input.delivery.wanted && !input.delivery.onAccount;
    if (customer.id != 0 && s.outstanding > 0)
        s.dueDate = onDelivery ? s.date : s.date.addDays(m_customers.paymentTerms(customer));

    // Over the customer's credit limit (FR-K3): a clerk needs approval, an admin is warned. What the courier collects
    // isn't credit.
    if (customer.id != 0 && customer.creditLimit >= 0 && s.outstanding > 0 && !onDelivery) {
        const qint64 after = balance.owed + s.outstanding - (balance.credit - s.creditUsed);
        if (after > customer.creditLimit) {
            const QString text = T("approvals.creditLimit")
                                     .arg(customer.displayName(), formatMoney(after, home),
                                          formatMoney(customer.creditLimit, home));
            if (admin) {
                s.overCreditLimit = true;
                s.warning = text;
            } else {
                s.needs << ApprovalNeed{QStringLiteral("creditLimit:%1:%2").arg(customer.id).arg(after), text};
            }
        }
    }
    return s;
}

qint64 SaleService::post(const SaleInput &input)
{
    Transaction tx(m_db);
    const qint64 id = postInTransaction(input);
    tx.commit();
    return id;
}

qint64 SaleService::postInTransaction(const SaleInput &input)
{
    const Sale s = preview(input);
    m_stock.checkDate(s.date);
    // A walk-in pays it all, unless the courier collects the rest on delivery (FR-D2, FR-S4).
    if (s.outstanding > 0 && s.customerId == 0 && !input.delivery.wanted)
        throw Error(T("sales.needCustomer").arg(formatMoney(s.outstanding, m_currencies.home())),
                    QStringLiteral("customer"));
    if (m_accounts.isAdmin()) {
        if (s.needsBelowZeroReason && input.belowZeroReason.trimmed().isEmpty())
            throw Error(T("sales.belowZeroReason"), QStringLiteral("belowZeroReason"));
        if (s.overCreditLimit && !input.overLimitConfirmed)
            throw Error(s.warning, QStringLiteral("customer"));
    }
    const qint64 approval = m_approvals.require(QStringLiteral("sale"), s.needs, input.approvalIds);
    return save(s, input, approval);
}

qint64 SaleService::save(const Sale &s, const SaleInput &input, qint64 approvalId)
{
    Transaction tx(m_db);
    const Currency home = m_currencies.home();
    const QString number = nextDocumentNumber(m_db, QStringLiteral("S"), s.date.year());
    const qint64 id = m_db.insert(
        QStringLiteral("INSERT INTO sales (number, sale_date, customer_id, goods_total, line_discounts, sale_discount, total, "
                       "credit_used, exchange_credit, paid, rounding, due_date, note, created_at, created_by, delivery_fee, "
                       "eshop_id, eshop_order, eshop_order_fee, eshop_delivery_commission) VALUES "
                       "(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
        {number, toStoredDate(s.date), s.customerId == 0 ? QVariant() : QVariant(s.customerId), s.goodsTotal,
         s.lineDiscounts, s.saleDiscount, s.total, s.creditUsed, s.exchangeCredit, s.paid, s.rounding,
         s.dueDate.isValid() ? QVariant(toStoredDate(s.dueDate)) : QVariant(), s.note, toStoredTime(m_clock.nowUtc()),
         m_accounts.currentUser().id, s.deliveryFee, s.eshopId == 0 ? QVariant() : QVariant(s.eshopId), s.eshopOrder,
         s.eshopOrderFee, s.eshopDeliveryCommission});
    const QString belowZeroNote = input.belowZeroReason.trimmed();
    int n = 1;
    for (const SaleLine &l : s.lines) {
        qint64 cost = 0;
        const qint64 movement = m_stock.issue(l.productId, l.locationId, s.date, MovementKind::Sale, l.quantity,
                                              QStringLiteral("sale"), id, !l.damaged(), &cost, 0, belowZeroNote);
        if (l.damaged())
            m_damage.take(l.damageReportId, l.quantity, DamageStatus::Sold);
        // A consigned line's cost is what its consignor gets, so its profit is the shop's share (FR-N2).
        if (l.consignorId != 0)
            cost = l.payout;
        const bool eshopLine = s.eshopId != 0;
        m_db.exec(QStringLiteral("INSERT INTO sale_lines (sale_id, line_no, product_id, product_code, product_name, unit_symbol, "
                                 "unit_decimals, location_id, damage_report_id, list_price, price, quantity, line_total, "
                                 "line_discount, sale_discount_share, net_total, cost, movement_id, consignor_id, payout, "
                                 "commission_rule, commission_kind, commission_rate, commission) VALUES "
                                 "(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                  {id, n++, l.productId, l.productCode, l.productName, l.unitSymbol, l.unitDecimals, l.locationId,
                   l.damaged() ? QVariant(l.damageReportId) : QVariant(), l.listPrice, l.price, l.quantity, l.lineTotal,
                   l.lineDiscount, l.saleDiscountShare, l.netTotal, cost, movement,
                   l.consignorId != 0 ? QVariant(l.consignorId) : QVariant(), l.payout,
                   eshopLine ? ruleSourceCode(l.appliedCommission.source) : QString(),
                   eshopLine ? commissionKindCode(l.appliedCommission.commission.kind) : QString(),
                   eshopLine ? l.appliedCommission.commission.amount : 0, l.commission});
    }
    for (const SalePayment &p : s.payments) {
        NewAccountEntry e;
        e.accountId = p.accountId;
        e.date = s.date;
        e.amount = p.change ? -p.amount : p.amount;
        e.kind = p.change ? QStringLiteral("change") : QStringLiteral("sale");
        e.documentType = QStringLiteral("sales");
        e.documentId = id;
        e.note = s.customerName;
        const qint64 entry = m_money.addEntry(e);
        m_db.exec(QStringLiteral("INSERT INTO sale_payments (sale_id, kind, method_id, account_id, currency_code, amount, rate, "
                                 "home_amount, fee, entry_id) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                  {id, p.change ? QStringLiteral("change") : QStringLiteral("payment"),
                   p.methodId == 0 ? QVariant() : QVariant(p.methodId), p.accountId, p.currency, p.amount, p.rate,
                   p.homeAmount, p.fee, entry});
    }
    if (s.creditUsed > 0)
        m_receivables.useCredit(s.customerId, id, s.creditUsed, s.date);
    m_consignment.recordSale(id, s.date);
    m_eshops.recordOrder(id, s.date);
    if (input.delivery.wanted) {
        const SaleDelivery &d = s.delivery;
        m_db.exec(QStringLiteral("INSERT INTO deliveries (sale_id, courier_id, address, phone, courier_fee, note, created_at, "
                                 "on_account, shop_pays, fee_currency, fee_amount, courier_fee_currency, courier_fee_amount) "
                                 "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"),
                  {id, input.delivery.courierId == 0 ? QVariant() : QVariant(input.delivery.courierId), d.address, d.phone,
                   d.courierFee, d.note, toStoredTime(m_clock.nowUtc()), d.onAccount ? 1 : 0, d.shopPays ? 1 : 0,
                   d.feeCurrency.isEmpty() ? QVariant() : QVariant(d.feeCurrency),
                   d.feeCurrency.isEmpty() ? QVariant() : QVariant(d.feeAmount),
                   d.courierFeeCurrency.isEmpty() ? QVariant() : QVariant(d.courierFeeCurrency),
                   d.courierFeeCurrency.isEmpty() ? QVariant() : QVariant(d.courierFeeAmount)});
    }
    m_approvals.use(approvalId, QStringLiteral("sales"), id);
    m_audit.record(QStringLiteral("saleSaved"),
                   T("auditDetails.sale").arg(number, formatMoney(s.total, home)).arg(s.lines.size()));
    tx.commit();
    return id;
}

void SaleService::voidSale(qint64 id, const QString &reason, const QList<qint64> &approvalIds)
{
    if (!m_accounts.isSignedIn())
        throw Error(T("account.signInFirst"));
    const Sale s = sale(id);
    if (s.voided)
        throw Error(T("sales.alreadyVoided").arg(s.number));
    if (reason.trimmed().isEmpty())
        throw Error(T("sales.voidReasonMissing"), QStringLiteral("reason"));
    if (s.date != m_clock.today())
        throw Error(T("sales.voidSameDay").arg(s.number));
    if (!s.returnNumbers.isEmpty())
        throw Error(T("sales.voidReturned").arg(s.number, s.returnNumbers.join(QStringLiteral(", "))));
    const QString exchange = m_db.scalar(QStringLiteral("SELECT number FROM customer_returns WHERE exchange_sale_id = ? AND "
                                                        "status = 'posted'"),
                                         {id})
                                 .toString();
    if (!exchange.isEmpty())
        throw Error(T("sales.voidExchange").arg(s.number, exchange));
    // A delivery the courier has taken ends as delivered, failed or cancelled instead (FR-D3).
    if (s.delivery.id != 0 && s.delivery.status != QLatin1String("waiting"))
        throw Error(T("sales.voidDelivery").arg(s.number));
    const QList<ApprovalNeed> needs{ApprovalNeed{QStringLiteral("void:%1").arg(id), T("approvals.voidSale").arg(s.number)}};
    const qint64 approval = m_approvals.require(QStringLiteral("voidSale"), needs, approvalIds);
    Transaction tx(m_db);
    voidInTransaction(id, reason);
    m_approvals.use(approval, QStringLiteral("sales"), id);
    tx.commit();
}

void SaleService::voidInTransaction(qint64 id, const QString &reason)
{
    Q_ASSERT(m_db.transactionDepth() > 0);
    const Sale s = saleForReturn(id);
    const QDate today = m_clock.today();
    // The goods go back exactly, at the cost they went out at.
    QSqlQuery q = m_db.exec(QStringLiteral("SELECT movement_id, coalesce(damage_report_id, 0), quantity FROM sale_lines "
                                           "WHERE sale_id = ? ORDER BY line_no"),
                            {id});
    QList<QVariantList> lines;
    while (q.next())
        lines << QVariantList{q.value(0), q.value(1), q.value(2)};
    for (const QVariantList &l : lines) {
        m_stock.reverse(l.at(0).toLongLong(), today, T("sales.voidNote").arg(s.number));
        if (l.at(1).toLongLong() != 0)
            m_damage.giveBack(l.at(1).toLongLong(), l.at(2).toLongLong());
    }
    // Every payment goes back to the account it came from, and the change comes back.
    QSqlQuery p = m_db.exec(QStringLiteral("SELECT entry_id FROM sale_payments WHERE sale_id = ? ORDER BY id"), {id});
    QList<qint64> entries;
    while (p.next())
        entries << p.value(0).toLongLong();
    for (qint64 entry : entries)
        m_money.reverseEntry(entry, today, T("sales.voidNote").arg(s.number));
    // What the customer owed is cancelled; credit used on it is credit again.
    m_receivables.unallocateSale(id, today);
    // What it added for its consignors and its e-shop is cancelled, and a waiting delivery with it.
    m_consignment.recordVoid(id, today);
    m_eshops.recordVoid(id, today);
    m_db.exec(QStringLiteral("UPDATE deliveries SET status = 'cancelled', finished_date = ?, reason = ?, changed_at = ?, "
                             "changed_by = ? WHERE sale_id = ? AND status = 'waiting'"),
              {toStoredDate(today), reason.trimmed(), toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, id});
    m_db.exec(QStringLiteral("UPDATE sales SET status = 'voided', voided_at = ?, voided_by = ?, void_reason = ? WHERE id = ?"),
              {toStoredTime(m_clock.nowUtc()), m_accounts.currentUser().id, reason.trimmed(), id});
    m_audit.record(QStringLiteral("saleVoided"), T("auditDetails.voided").arg(s.number, reason.trimmed()));
}

QList<Sale> SaleService::sales(SaleFilter filter) const
{
    if (!m_accounts.isAdmin()) {
        filter.clerkId = m_accounts.currentUser().id;
        filter.from = m_clock.today();
        filter.to = filter.from;
    }
    QString sql = QString::fromLatin1(kSaleColumns) + QStringLiteral(" WHERE 1 = 1");
    QVariantList binds;
    if (filter.from.isValid()) {
        sql += QStringLiteral(" AND s.sale_date >= ?");
        binds << toStoredDate(filter.from);
    }
    if (filter.to.isValid()) {
        sql += QStringLiteral(" AND s.sale_date <= ?");
        binds << toStoredDate(filter.to);
    }
    if (filter.customerId != 0) {
        sql += QStringLiteral(" AND s.customer_id = ?");
        binds << filter.customerId;
    }
    if (filter.clerkId != 0) {
        sql += QStringLiteral(" AND s.created_by = ?");
        binds << filter.clerkId;
    }
    if (filter.status == 0)
        sql += QStringLiteral(" AND s.status = 'posted'");
    else if (filter.status == 1)
        sql += QStringLiteral(" AND s.status = 'voided'");
    if (!filter.number.trimmed().isEmpty()) {
        sql += QStringLiteral(" AND s.number LIKE ?");
        binds << QStringLiteral("%") + filter.number.trimmed() + QStringLiteral("%");
    }
    static const OrderColumns columns = {
        {QStringLiteral("number"), QStringLiteral("s.number")},
        {QStringLiteral("date"), QStringLiteral("s.sale_date")},
        {QStringLiteral("customer"), QStringLiteral("c.name")},
        {QStringLiteral("total"), QStringLiteral("s.total")},
        {QStringLiteral("owed"), QStringLiteral("CASE s.status WHEN 'voided' THEN NULL ELSE nullif(s.total - s.paid - "
                                                "s.rounding - coalesce((SELECT sum(a.amount) FROM customer_allocations a "
                                                "WHERE a.sale_id = s.id), 0), 0) END")},
        {QStringLiteral("status"), QStringLiteral("CASE s.status WHEN 'voided' THEN 'voided' END")}};
    sql += orderBy(filter.order, columns, QStringLiteral("s.sale_date DESC, s.id DESC")) + QStringLiteral(" LIMIT ?");
    binds << (filter.limit > 0 ? filter.limit : 1000);
    QList<Sale> list;
    QSqlQuery q = m_db.exec(sql, binds);
    while (q.next())
        list.append(readSale(q));
    return list;
}

Sale SaleService::sale(qint64 id) const
{
    const Sale s = saleForReturn(id);
    if (!m_accounts.isAdmin() && (s.clerkId != m_accounts.currentUser().id || s.date != m_clock.today()))
        throw Error(T("sales.notYours"));
    return s;
}

Sale SaleService::saleForReturn(qint64 id) const
{
    QSqlQuery q = m_db.exec(QString::fromLatin1(kSaleColumns) + QStringLiteral(" WHERE s.id = ?"), {id});
    if (!q.next())
        throw Error(T("sales.notFound"));
    Sale s = readSale(q);
    QSqlQuery l = m_db.exec(
        QStringLiteral("SELECT l.id, l.product_id, l.product_code, l.product_name, l.unit_symbol, l.unit_decimals, l.location_id, "
                       "coalesce(l.damage_report_id, 0), l.list_price, l.price, l.quantity, l.line_total, l.line_discount, "
                       "l.sale_discount_share, l.net_total, l.cost, "
                       "coalesce((SELECT sum(rl.quantity) FROM customer_return_lines rl JOIN customer_returns r ON "
                       "r.id = rl.return_id WHERE rl.sale_line_id = l.id AND r.status = 'posted'), 0), "
                       "coalesce((SELECT sum(rl.value) FROM customer_return_lines rl JOIN customer_returns r ON "
                       "r.id = rl.return_id WHERE rl.sale_line_id = l.id AND r.status = 'posted'), 0), "
                       "coalesce(l.consignor_id, 0), coalesce(cs.name, ''), l.payout, l.commission_rule, "
                       "l.commission_kind, l.commission_rate, l.commission, coalesce(cat.name, ''), coalesce(pcat.name, '') "
                       "FROM sale_lines l LEFT JOIN suppliers cs ON cs.id = l.consignor_id "
                       "LEFT JOIN products p ON p.id = l.product_id LEFT JOIN categories cat ON cat.id = p.category_id "
                       "LEFT JOIN categories pcat ON pcat.id = cat.parent_id "
                       "WHERE l.sale_id = ? ORDER BY l.line_no"),
        {id});
    while (l.next()) {
        SaleLine line;
        line.id = l.value(0).toLongLong();
        line.productId = l.value(1).toLongLong();
        line.productCode = l.value(2).toString();
        line.productName = l.value(3).toString();
        line.unitSymbol = l.value(4).toString();
        line.unitDecimals = l.value(5).toInt();
        line.locationId = l.value(6).toLongLong();
        line.damageReportId = l.value(7).toLongLong();
        line.listPrice = l.value(8).toLongLong();
        line.price = l.value(9).toLongLong();
        line.quantity = l.value(10).toLongLong();
        line.lineTotal = l.value(11).toLongLong();
        line.lineDiscount = l.value(12).toLongLong();
        line.saleDiscountShare = l.value(13).toLongLong();
        line.netTotal = l.value(14).toLongLong();
        line.cost = l.value(15).toLongLong();
        line.returnedQuantity = l.value(16).toLongLong();
        line.returnedValue = l.value(17).toLongLong();
        line.consignorId = l.value(18).toLongLong();
        line.consignorName = l.value(19).toString();
        line.payout = l.value(20).toLongLong();
        if (!l.value(21).toString().isEmpty()) {
            line.appliedCommission.source = ruleSourceFromCode(l.value(21).toString());
            line.appliedCommission.commission.kind = commissionKindFromCode(l.value(22).toString());
            line.appliedCommission.commission.amount = l.value(23).toLongLong();
            const QString category = l.value(25).toString();
            const QString parent = l.value(26).toString();
            line.appliedCommission.categoryPath =
                line.appliedCommission.source == RuleSource::ParentCategory ? parent
                : parent.isEmpty()                                           ? category
                                                                             : parent + QStringLiteral(" > ") + category;
        }
        line.commission = l.value(24).toLongLong();
        s.commission += line.commission;
        s.lines.append(line);
    }
    s.commission += s.eshopOrderFee + s.eshopDeliveryCommission;
    QSqlQuery d = m_db.exec(QStringLiteral("SELECT d.id, d.status, coalesce(c.name, ''), d.address, d.phone, d.courier_fee, "
                                           "d.note, d.shop_pays, d.on_account, coalesce(d.fee_currency, ''), "
                                           "coalesce(d.fee_amount, 0), coalesce(d.courier_fee_currency, ''), "
                                           "coalesce(d.courier_fee_amount, 0) FROM deliveries d LEFT JOIN couriers c ON "
                                           "c.id = d.courier_id WHERE d.sale_id = ?"),
                            {id});
    if (d.next()) {
        s.delivery.id = d.value(0).toLongLong();
        s.delivery.status = d.value(1).toString();
        s.delivery.courierName = d.value(2).toString();
        s.delivery.address = d.value(3).toString();
        s.delivery.phone = d.value(4).toString();
        s.delivery.courierFee = d.value(5).toLongLong();
        s.delivery.note = d.value(6).toString();
        s.delivery.shopPays = d.value(7).toInt() == 1;
        s.delivery.onAccount = d.value(8).toInt() == 1;
        s.delivery.feeCurrency = d.value(9).toString();
        s.delivery.feeAmount = d.value(10).toLongLong();
        s.delivery.courierFeeCurrency = d.value(11).toString();
        s.delivery.courierFeeAmount = d.value(12).toLongLong();
    }
    QSqlQuery p = m_db.exec(QStringLiteral("SELECT p.id, p.kind = 'change', coalesce(p.method_id, 0), coalesce(m.name, ''), "
                                           "coalesce(m.type, 'cash') = 'cash', p.account_id, p.currency_code, p.amount, p.rate, "
                                           "p.home_amount, p.fee FROM sale_payments p LEFT JOIN payment_methods m ON "
                                           "m.id = p.method_id WHERE p.sale_id = ? ORDER BY p.kind = 'change', p.id"),
                            {id});
    while (p.next()) {
        SalePayment pay;
        pay.id = p.value(0).toLongLong();
        pay.change = p.value(1).toInt() == 1;
        pay.methodId = p.value(2).toLongLong();
        pay.methodName = p.value(3).toString();
        pay.cash = p.value(4).toInt() == 1;
        pay.accountId = p.value(5).toLongLong();
        pay.currency = p.value(6).toString();
        pay.amount = p.value(7).toLongLong();
        pay.rate = p.value(8).toLongLong();
        pay.homeAmount = p.value(9).toLongLong();
        pay.fee = p.value(10).toLongLong();
        if (pay.change) {
            s.change = pay.homeAmount;
            s.changeAmount = pay.amount;
            s.changeCurrency = pay.currency;
        }
        s.payments.append(pay);
    }
    QSqlQuery r = m_db.exec(QStringLiteral("SELECT number FROM customer_returns WHERE sale_id = ? AND status = 'posted' "
                                           "ORDER BY id"),
                            {id});
    while (r.next())
        s.returnNumbers << r.value(0).toString();
    return s;
}

qint64 SaleService::findByNumber(const QString &number) const
{
    return m_db.scalarInt(QStringLiteral("SELECT coalesce(max(id), 0) FROM sales WHERE number = ? COLLATE NOCASE"),
                          {number.trimmed()});
}

qint64 SaleService::inCurrency(qint64 homeAmount, const QString &currency, const QDate &date) const
{
    const Currency home = m_currencies.home();
    if (currency.isEmpty() || currency == home.code)
        return homeAmount;
    const Currency c = m_currencies.currency(currency);
    return fromHome(homeAmount, home.decimals, m_currencies.rateFor(currency, date.isValid() ? date : m_clock.today()),
                    c.decimals);
}

} // namespace sm

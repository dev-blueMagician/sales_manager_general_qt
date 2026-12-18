#include "datachecks.h"

#include "db/database.h"
#include "texts.h"

namespace sm {

namespace {

struct Check
{
    const char *key; // the text saying what is wrong
    const char *sql; // counts the rows that break the rule
};

const Check kChecks[] = {
    {SM_TEXT_KEY("dataChecks.stockLevels"),
     "SELECT count(*) FROM (SELECT product_id, location_id, sum(quantity) AS q FROM stock_movements "
     "GROUP BY product_id, location_id) m LEFT JOIN stock_levels s ON s.product_id = m.product_id AND "
     "s.location_id = m.location_id WHERE coalesce(s.quantity, 0) <> m.q"},
    {SM_TEXT_KEY("dataChecks.stockValues"),
     "SELECT count(*) FROM (SELECT product_id, sum(quantity) AS q, sum(value) AS v FROM stock_movements "
     "GROUP BY product_id) m LEFT JOIN stock_values s ON s.product_id = m.product_id "
     "WHERE coalesce(s.quantity, 0) <> m.q OR coalesce(s.value, 0) <> m.v"},
    {SM_TEXT_KEY("dataChecks.valueWithoutStock"), "SELECT count(*) FROM stock_values WHERE quantity = 0 AND value <> 0"},
    {SM_TEXT_KEY("dataChecks.accountBalances"),
     "SELECT count(*) FROM money_accounts a WHERE a.balance <> a.opening_balance + "
     "(SELECT coalesce(sum(amount), 0) FROM account_entries e WHERE e.account_id = a.id)"},
    {SM_TEXT_KEY("dataChecks.purchasePaid"),
     "SELECT count(*) FROM purchases p WHERE (SELECT coalesce(sum(amount), 0) FROM supplier_allocations a "
     "WHERE a.purchase_id = p.id) NOT BETWEEN 0 AND CASE WHEN p.status = 'posted' THEN p.total ELSE 0 END"},
    {SM_TEXT_KEY("dataChecks.supplierPaymentUsed"),
     "SELECT count(*) FROM supplier_payments p WHERE (SELECT coalesce(sum(amount), 0) FROM supplier_allocations a "
     "WHERE a.source_type = 'payment' AND a.source_id = p.id) NOT BETWEEN 0 AND "
     "CASE WHEN p.status = 'posted' THEN p.amount ELSE 0 END"},
    {SM_TEXT_KEY("dataChecks.supplierCreditUsed"),
     "SELECT count(*) FROM supplier_returns r WHERE (SELECT coalesce(sum(amount), 0) FROM supplier_allocations a "
     "WHERE a.source_type = 'return' AND a.source_id = r.id) NOT BETWEEN 0 AND "
     "CASE WHEN r.status = 'posted' THEN r.credit ELSE 0 END"},
    {SM_TEXT_KEY("dataChecks.purchaseLines"),
     "SELECT count(*) FROM purchases p WHERE p.total <> (SELECT sum(net_total) FROM purchase_lines l WHERE "
     "l.purchase_id = p.id) OR p.home_total <> (SELECT sum(home_value) FROM purchase_lines l WHERE "
     "l.purchase_id = p.id)"},
    {SM_TEXT_KEY("dataChecks.salePaid"),
     "SELECT count(*) FROM sales s WHERE (SELECT coalesce(sum(amount), 0) FROM customer_allocations a "
     "WHERE a.sale_id = s.id) NOT BETWEEN 0 AND CASE WHEN s.status = 'posted' THEN s.total - s.paid - s.rounding "
     "ELSE 0 END"},
    {SM_TEXT_KEY("dataChecks.customerPaymentUsed"),
     "SELECT count(*) FROM customer_payments p WHERE (SELECT coalesce(sum(amount), 0) FROM customer_allocations a "
     "WHERE a.source_type = 'payment' AND a.source_id = p.id) NOT BETWEEN 0 AND "
     "CASE WHEN p.status = 'posted' THEN p.home_amount ELSE 0 END"},
    {SM_TEXT_KEY("dataChecks.customerCreditUsed"),
     "SELECT count(*) FROM customer_returns r WHERE (SELECT coalesce(sum(amount), 0) FROM customer_allocations a "
     "WHERE a.source_type = 'return' AND a.source_id = r.id) NOT BETWEEN 0 AND "
     "CASE WHEN r.status = 'posted' THEN r.value ELSE 0 END"},
    {SM_TEXT_KEY("dataChecks.cashCounts"),
     "SELECT count(*) FROM cash_counts k WHERE k.difference <> 0 AND (k.entry_id IS NULL OR k.difference <> "
     "(SELECT amount FROM account_entries e WHERE e.id = k.entry_id))"},
    {SM_TEXT_KEY("dataChecks.deliveryCash"),
     "SELECT count(*) FROM deliveries d WHERE d.collected <> (SELECT coalesce(sum(amount), 0) FROM "
     "customer_allocations a WHERE a.source_type = 'delivery' AND a.source_id = d.id)"},
    {SM_TEXT_KEY("dataChecks.handoverLines"),
     "SELECT count(*) FROM handovers h WHERE h.collected <> (SELECT coalesce(sum(amount), 0) FROM "
     "handover_deliveries x WHERE x.handover_id = h.id)"},
    {SM_TEXT_KEY("dataChecks.handedOverTooMuch"),
     "SELECT count(*) FROM deliveries d WHERE d.collected < (SELECT coalesce(sum(x.amount), 0) FROM "
     "handover_deliveries x JOIN handovers h ON h.id = x.handover_id WHERE x.delivery_id = d.id AND "
     "h.status = 'posted')"},
    {SM_TEXT_KEY("dataChecks.consignedCost"),
     "SELECT count(*) FROM sale_lines WHERE consignor_id IS NOT NULL AND cost <> payout"},
    {SM_TEXT_KEY("dataChecks.consignedValue"),
     "SELECT count(*) FROM stock_values v JOIN products p ON p.id = v.product_id WHERE p.consignor_id IS NOT NULL "
     "AND v.value <> 0"},
    {SM_TEXT_KEY("dataChecks.payoutEntries"),
     "SELECT count(*) FROM consignor_payouts p WHERE p.amount <> (SELECT coalesce(sum(e.amount), 0) FROM "
     "consignor_payout_entries x JOIN consignor_entries e ON e.id = x.entry_id WHERE x.payout_id = p.id)"},
    {SM_TEXT_KEY("dataChecks.paidTwice"),
     "SELECT count(*) FROM (SELECT x.entry_id FROM consignor_payout_entries x JOIN consignor_payouts p ON "
     "p.id = x.payout_id WHERE p.status = 'posted' GROUP BY x.entry_id HAVING count(*) > 1)"},
    {SM_TEXT_KEY("dataChecks.eshopOrders"),
     "SELECT count(*) FROM sales s WHERE s.eshop_id IS NOT NULL AND (SELECT coalesce(sum(amount), 0) FROM "
     "eshop_entries e WHERE e.sale_id = s.id AND e.kind = 'order') <> s.eshop_order_fee + "
     "s.eshop_delivery_commission + (SELECT coalesce(sum(commission), 0) FROM sale_lines l WHERE l.sale_id = s.id)"},
    {SM_TEXT_KEY("dataChecks.eshopPayments"),
     "SELECT count(*) FROM eshop_payments p WHERE (SELECT coalesce(sum(amount), 0) FROM eshop_entries e WHERE "
     "e.document_type = 'eshop_payments' AND e.document_id = p.id) <> CASE WHEN p.status = 'posted' THEN "
     "-(p.home_amount + p.difference) ELSE 0 END"},
    // Build step 10: store credit paid back uses exactly its amount of credit, paying no sale (FR-K5).
    {SM_TEXT_KEY("dataChecks.paybackCredit"),
     "SELECT (SELECT count(*) FROM customer_paybacks b WHERE (SELECT coalesce(sum(amount), 0) FROM "
     "customer_allocations a WHERE a.payback_id = b.id) <> CASE WHEN b.status = 'posted' THEN b.home_amount ELSE 0 "
     "END) + (SELECT count(*) FROM customer_allocations WHERE payback_id IS NOT NULL AND sale_id IS NOT NULL)"},
    // What moved in an account is what the document says moved there, in the account's currency (FR-C10).
    {SM_TEXT_KEY("dataChecks.handoverMoney"),
     "SELECT count(*) FROM handovers h WHERE coalesce((SELECT amount FROM account_entries e WHERE e.id = h.entry_id), "
     "0) + coalesce((SELECT amount FROM account_entries e WHERE e.id = h.fee_entry_id), 0) <> "
     "coalesce(h.account_amount, h.collected - h.fee_taken)"},
    {SM_TEXT_KEY("dataChecks.payoutMoney"),
     "SELECT count(*) FROM consignor_payouts p WHERE coalesce((SELECT amount FROM account_entries e WHERE "
     "e.id = p.entry_id), 0) <> -coalesce(p.account_amount, p.amount)"},
    {SM_TEXT_KEY("dataChecks.courierPaymentMoney"),
     "SELECT count(*) FROM courier_payments p WHERE coalesce((SELECT amount FROM account_entries e WHERE "
     "e.id = p.entry_id), 0) <> -p.account_amount"},
    // Build step 11: a delivery on account is a named customer's and collects nothing (FR-D6); a free delivery puts
    // no fee on the bill (FR-D7).
    {SM_TEXT_KEY("dataChecks.deliveryOnAccount"),
     "SELECT count(*) FROM deliveries d JOIN sales s ON s.id = d.sale_id WHERE d.on_account = 1 AND "
     "(d.collected <> 0 OR s.customer_id IS NULL)"},
    {SM_TEXT_KEY("dataChecks.deliveryShopPays"),
     "SELECT count(*) FROM deliveries d JOIN sales s ON s.id = d.sale_id WHERE d.shop_pays = 1 AND s.delivery_fee <> 0"},
};

} // namespace

QStringList ledgerProblems(Database &db)
{
    QStringList problems;
    for (const Check &c : kChecks) {
        if (db.scalarInt(QString::fromLatin1(c.sql)) != 0)
            problems << T(c.key);
    }
    return problems;
}

} // namespace sm

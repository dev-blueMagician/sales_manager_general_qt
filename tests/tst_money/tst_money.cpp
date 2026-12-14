// Money, rates, percentages and quantities (section 5, NFR-3).

#include "error.h"
#include "money.h"
#include "quantity.h"

#include <QtTest>

using namespace sm;

class TstMoney : public QObject
{
    Q_OBJECT

private slots:
    void roundsHalfAwayFromZero_data();
    void roundsHalfAwayFromZero();
    void mulDivDoesNotOverflowInBetween();
    void refusesResultsTooBig();
    void convertsToHome();
    void convertsFromHome();
    void reversalIsExactNegative();
    void impliedRate();
    void splitAddsUpExactly();
    void splitGivesLeftoversToLargestRemainders();
    void splitWithZeroWeightsSharesEqually();
    void splitNegativeTotal();
    void formatsAmounts();
    void parsesAmounts_data();
    void parsesAmounts();
    void parsesAndFormatsRates();
    void parsesAndFormatsPercent();
    void percentOfRounds();
    void quantities();
    void validatesCurrencies();
};

void TstMoney::roundsHalfAwayFromZero_data()
{
    QTest::addColumn<qint64>("n");
    QTest::addColumn<qint64>("d");
    QTest::addColumn<qint64>("expected");
    QTest::newRow("2.5") << qint64(5) << qint64(2) << qint64(3);
    QTest::newRow("-2.5") << qint64(-5) << qint64(2) << qint64(-3);
    QTest::newRow("2.4") << qint64(24) << qint64(10) << qint64(2);
    QTest::newRow("2.6") << qint64(26) << qint64(10) << qint64(3);
    QTest::newRow("-2.4") << qint64(-24) << qint64(10) << qint64(-2);
    QTest::newRow("-2.6") << qint64(-26) << qint64(10) << qint64(-3);
    QTest::newRow("negative divisor") << qint64(5) << qint64(-2) << qint64(-3);
    QTest::newRow("exact") << qint64(10) << qint64(5) << qint64(2);
    QTest::newRow("zero") << qint64(0) << qint64(7) << qint64(0);
}

void TstMoney::roundsHalfAwayFromZero()
{
    QFETCH(qint64, n);
    QFETCH(qint64, d);
    QFETCH(qint64, expected);
    QCOMPARE(roundDiv(n, d), expected);
}

void TstMoney::mulDivDoesNotOverflowInBetween()
{
    // 9e15 * 1e10 overflows 64 bits on its own.
    QCOMPARE(mulDiv(9000000000000000LL, 10000000000LL, 10000000000LL), 9000000000000000LL);
    QCOMPARE(mulDiv(7, 3, 2), qint64(11)); // 10.5 -> 11
    QCOMPARE(mulDiv(-7, 3, 2), qint64(-11));
}

void TstMoney::refusesResultsTooBig()
{
    QVERIFY_EXCEPTION_THROWN(mulDiv(std::numeric_limits<qint64>::max(), 2, 1), Error);
    QVERIFY_EXCEPTION_THROWN(roundDiv(1, 0), Error);
}

void TstMoney::convertsToHome()
{
    qint64 rate = 0;
    QVERIFY(parseRate(QStringLiteral("32.45"), &rate));
    QCOMPARE(rate, 324500000000LL);
    // USD 120.00 at 32.45 = TWD 3,894 (no decimals)
    QCOMPARE(toHome(12000, 2, rate, 0), qint64(3894));
    // USD 0.01 at 32.45 = 0.3245 -> 0
    QCOMPARE(toHome(1, 2, rate, 0), qint64(0));
    // USD 0.02 at 32.45 = 0.649 -> 1
    QCOMPARE(toHome(2, 2, rate, 0), qint64(1));
    // JPY 1,000 at 0.2155 into a 2-decimal currency = 215.50
    QVERIFY(parseRate(QStringLiteral("0.2155"), &rate));
    QCOMPARE(toHome(1000, 0, rate, 2), qint64(21550));
    // Same currency at rate 1
    QCOMPARE(toHome(12345, 2, kRateOne, 2), qint64(12345));
    // A 3-decimal currency
    QVERIFY(parseRate(QStringLiteral("3.2617"), &rate));
    QCOMPARE(toHome(1234, 3, rate, 2), qint64(402)); // KWD 1.234 * 3.2617 = 4.0249 -> 4.02
}

void TstMoney::convertsFromHome()
{
    qint64 rate = 0;
    QVERIFY(parseRate(QStringLiteral("32.45"), &rate));
    // TWD 3,245 -> USD 100.00
    QCOMPARE(fromHome(3245, 0, rate, 2), qint64(10000));
    // TWD 1,000 -> USD 30.8166... -> 30.82
    QCOMPARE(fromHome(1000, 0, rate, 2), qint64(3082));
    QVERIFY_EXCEPTION_THROWN(fromHome(100, 2, 0, 2), Error);
}

void TstMoney::reversalIsExactNegative()
{
    qint64 rate = 0;
    QVERIFY(parseRate(QStringLiteral("1.2345678901"), &rate));
    for (qint64 amount : {1LL, 5LL, 99LL, 12345LL, 100001LL, 333333LL}) {
        QCOMPARE(toHome(-amount, 2, rate, 2), -toHome(amount, 2, rate, 2));
        QCOMPARE(fromHome(-amount, 2, rate, 2), -fromHome(amount, 2, rate, 2));
    }
}

void TstMoney::impliedRate()
{
    // EUR 25.00 paid off by USD 30.00 -> 1 EUR = 1.2 USD
    QCOMPARE(sm::impliedRate(2500, 2, 3000, 2), 12000000000LL);
    QCOMPARE(sm::impliedRate(-2500, 2, -3000, 2), 12000000000LL);
    QVERIFY_EXCEPTION_THROWN(sm::impliedRate(0, 2, 3000, 2), Error);
    QVERIFY_EXCEPTION_THROWN(sm::impliedRate(2500, 2, -3000, 2), Error);
}

void TstMoney::splitAddsUpExactly()
{
    const QList<qint64> weights = {333, 333, 334};
    for (qint64 total : {100LL, 1LL, 0LL, 999LL, 1000LL, 12345LL, -77LL}) {
        const QList<qint64> parts = splitByWeights(total, weights);
        qint64 sum = 0;
        for (qint64 p : parts)
            sum += p;
        QCOMPARE(sum, total);
        QCOMPARE(parts.size(), weights.size());
    }
}

void TstMoney::splitGivesLeftoversToLargestRemainders()
{
    // 10 over 1:1:1 -> 3.33 each: the first line gets the extra unit (ties go to the earlier line).
    QCOMPARE(splitByWeights(10, {1, 1, 1}), (QList<qint64>{4, 3, 3}));
    // 100 over 2:1 -> 66.67 and 33.33: the larger remainder (66.67) gets it.
    QCOMPARE(splitByWeights(100, {2, 1}), (QList<qint64>{67, 33}));
    // A discount of 5.00 over lines of 1,000 and 500 -> 3.33 and 1.67 (500 and 167 hundredths -> 333/167).
    QCOMPARE(splitByWeights(500, {100000, 50000}), (QList<qint64>{333, 167}));
}

void TstMoney::splitWithZeroWeightsSharesEqually()
{
    QCOMPARE(splitByWeights(10, {0, 0, 0}), (QList<qint64>{4, 3, 3}));
    QCOMPARE(splitByWeights(10, {0, 5}), (QList<qint64>{0, 10}));
    QVERIFY(splitByWeights(10, {}).isEmpty());
}

void TstMoney::splitNegativeTotal()
{
    QCOMPARE(splitByWeights(-10, {1, 1, 1}), (QList<qint64>{-4, -3, -3}));
}

void TstMoney::formatsAmounts()
{
    QCOMPARE(formatAmount(123450, 2), QStringLiteral("1,234.50"));
    QCOMPARE(formatAmount(-5, 2), QStringLiteral("-0.05"));
    QCOMPARE(formatAmount(3900, 0), QStringLiteral("3,900"));
    QCOMPARE(formatAmount(1234567, 3), QStringLiteral("1,234.567"));
    QCOMPARE(formatAmount(0, 2), QStringLiteral("0.00"));
    QCOMPARE(formatAmount(100000000000LL, 2), QStringLiteral("1,000,000,000.00"));
    QCOMPARE(formatAmount(std::numeric_limits<qint64>::min(), 0), QStringLiteral("-9,223,372,036,854,775,808"));
    Currency usd;
    usd.code = QStringLiteral("USD");
    usd.symbol = QStringLiteral("US$");
    usd.decimals = 2;
    QCOMPARE(formatMoney(2500, usd), QStringLiteral("US$ 25.00"));
    QCOMPARE(formatMoneyCode(2500, usd), QStringLiteral("USD 25.00"));
}

void TstMoney::parsesAmounts_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<int>("decimals");
    QTest::addColumn<bool>("negativeAllowed");
    QTest::addColumn<bool>("ok");
    QTest::addColumn<qint64>("value");
    QTest::newRow("plain") << "1250" << 2 << false << true << qint64(125000);
    QTest::newRow("thousands") << "1,250.5" << 2 << false << true << qint64(125050);
    QTest::newRow("spaces") << "  12.30 " << 2 << false << true << qint64(1230);
    QTest::newRow("leading point") << ".5" << 2 << false << true << qint64(50);
    QTest::newRow("trailing point") << "5." << 2 << false << true << qint64(500);
    QTest::newRow("extra zeros") << "1.500" << 2 << false << true << qint64(150);
    QTest::newRow("too many decimals") << "1.505" << 2 << false << false << qint64(0);
    QTest::newRow("no decimals allowed") << "10.5" << 0 << false << false << qint64(0);
    QTest::newRow("negative refused") << "-3" << 2 << false << false << qint64(0);
    QTest::newRow("negative allowed") << "-3.25" << 2 << true << true << qint64(-325);
    QTest::newRow("letters") << "12a" << 2 << false << false << qint64(0);
    QTest::newRow("two points") << "1.2.3" << 2 << false << false << qint64(0);
    QTest::newRow("empty") << "" << 2 << false << false << qint64(0);
    QTest::newRow("too big") << "12345678901234567" << 2 << false << false << qint64(0);
    QTest::newRow("leading zeros") << "0007" << 0 << false << true << qint64(7);
}

void TstMoney::parsesAmounts()
{
    QFETCH(QString, text);
    QFETCH(int, decimals);
    QFETCH(bool, negativeAllowed);
    QFETCH(bool, ok);
    QFETCH(qint64, value);
    qint64 out = -999;
    QCOMPARE(parseAmount(text, decimals, &out, negativeAllowed), ok);
    if (ok)
        QCOMPARE(out, value);
}

void TstMoney::parsesAndFormatsRates()
{
    qint64 rate = 0;
    QVERIFY(parseRate(QStringLiteral("1"), &rate));
    QCOMPARE(rate, kRateOne);
    QVERIFY(parseRate(QStringLiteral("0.0000000001"), &rate));
    QCOMPARE(rate, qint64(1));
    QVERIFY(!parseRate(QStringLiteral("0.00000000001"), &rate));
    QVERIFY(!parseRate(QStringLiteral("0"), &rate));
    QVERIFY(!parseRate(QStringLiteral("-1"), &rate));
    QVERIFY(!parseRate(QStringLiteral("abc"), &rate));
    QCOMPARE(formatRate(324500000000LL), QStringLiteral("32.45"));
    QCOMPARE(formatRate(kRateOne * 1000), QStringLiteral("1000"));
    QCOMPARE(formatRate(1), QStringLiteral("0.0000000001"));
}

void TstMoney::parsesAndFormatsPercent()
{
    qint64 p = 0;
    QVERIFY(parsePercent(QStringLiteral("10"), &p));
    QCOMPARE(p, qint64(1000));
    QVERIFY(parsePercent(QStringLiteral("12.5%"), &p));
    QCOMPARE(p, qint64(1250));
    QVERIFY(parsePercent(QStringLiteral("100"), &p));
    QCOMPARE(p, kPercentAll);
    QVERIFY(!parsePercent(QStringLiteral("100.01"), &p));
    QVERIFY(!parsePercent(QStringLiteral("1.234"), &p));
    QVERIFY(!parsePercent(QStringLiteral("-5"), &p));
    QCOMPARE(formatPercent(1250), QStringLiteral("12.5%"));
    QCOMPARE(formatPercent(1000), QStringLiteral("10%"));
    QCOMPARE(formatPercent(5), QStringLiteral("0.05%"));
}

void TstMoney::percentOfRounds()
{
    QCOMPARE(percentOf(100000, 800), qint64(8000)); // 8% of 1,000.00 = 80.00
    QCOMPARE(percentOf(999, 1250), qint64(125));    // 12.5% of 9.99 = 1.24875 -> 1.25
    QCOMPARE(percentOf(-999, 1250), qint64(-125));
}

void TstMoney::quantities()
{
    qint64 q = 0;
    QVERIFY(parseQuantity(QStringLiteral("1.25"), 3, &q));
    QCOMPARE(q, qint64(1250));
    QVERIFY(parseQuantity(QStringLiteral("3"), 0, &q));
    QCOMPARE(q, qint64(3000));
    QVERIFY(!parseQuantity(QStringLiteral("1.5"), 0, &q));
    QVERIFY(parseQuantity(QStringLiteral("2.5"), 1, &q));
    QCOMPARE(q, qint64(2500));
    QVERIFY(!parseQuantity(QStringLiteral("2.55"), 1, &q));
    QVERIFY(!parseQuantity(QStringLiteral("1.0005"), 3, &q));
    QVERIFY(!parseQuantity(QStringLiteral("-1"), 0, &q));
    QVERIFY(parseQuantity(QStringLiteral("-1"), 0, &q, true));
    QCOMPARE(q, qint64(-1000));
    QCOMPARE(formatQuantity(1250), QStringLiteral("1.25"));
    QCOMPARE(formatQuantity(3000), QStringLiteral("3"));
    QCOMPARE(formatQuantity(1200500), QStringLiteral("1,200.5"));
    QCOMPARE(formatQuantity(-500), QStringLiteral("-0.5"));
    QVERIFY(fitsDecimals(3000, 0));
    QVERIFY(!fitsDecimals(3500, 0));
    QVERIFY(fitsDecimals(3500, 1));
}

void TstMoney::validatesCurrencies()
{
    Currency c;
    c.code = QStringLiteral(" usd ");
    c.name = QStringLiteral(" US dollar ");
    c.symbol = QString();
    c.decimals = 2;
    validateCurrency(&c);
    QCOMPARE(c.code, QStringLiteral("USD"));
    QCOMPARE(c.name, QStringLiteral("US dollar"));
    QCOMPARE(c.symbol, QStringLiteral("USD"));
    Currency bad = c;
    bad.code = QStringLiteral("US");
    QVERIFY_EXCEPTION_THROWN(validateCurrency(&bad), Error);
    bad = c;
    bad.code = QStringLiteral("U1D");
    QVERIFY_EXCEPTION_THROWN(validateCurrency(&bad), Error);
    bad = c;
    bad.decimals = 4;
    QVERIFY_EXCEPTION_THROWN(validateCurrency(&bad), Error);
    bad = c;
    bad.name = QStringLiteral("  ");
    QVERIFY_EXCEPTION_THROWN(validateCurrency(&bad), Error);
}

QTEST_GUILESS_MAIN(TstMoney)
#include "tst_money.moc"

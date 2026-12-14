// The text file (FR-T1): every key the code uses exists, every text in the file is used, and no screen text is
// written in the code through Qt's tr().

#include "currencies.h"
#include "texts.h"

#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QtTest>

using namespace sm;

namespace {

struct Usage
{
    QSet<QString> keys;
    QSet<QString> prefixes;
    QStringList trCalls;
};

Usage scanSources()
{
    Usage usage;
    const QRegularExpression keyCall(QStringLiteral("\\b(?:T|SM_TEXT_KEY)\\(\\s*\"([A-Za-z][A-Za-z0-9_.]*)\""));
    const QRegularExpression prefixCall(QStringLiteral("SM_TEXT_PREFIX\\(\\s*\"([A-Za-z][A-Za-z0-9_.]*)\"\\)"));
    const QRegularExpression trCall(QStringLiteral("\\btr\\s*\\("));
    const QStringList roots = {QStringLiteral(SM_SOURCE_ROOT "/src"), QStringLiteral(SM_SOURCE_ROOT "/keygen")};
    for (const QString &root : roots) {
        QDirIterator it(root, {QStringLiteral("*.cpp"), QStringLiteral("*.h")}, QDir::Files,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = it.next();
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly))
                continue;
            const QString source = QString::fromUtf8(file.readAll());
            QRegularExpressionMatchIterator m = keyCall.globalMatch(source);
            while (m.hasNext())
                usage.keys.insert(m.next().captured(1));
            m = prefixCall.globalMatch(source);
            while (m.hasNext())
                usage.prefixes.insert(m.next().captured(1));
            if (trCall.match(source).hasMatch())
                usage.trCalls.append(path);
        }
    }
    return usage;
}

} // namespace

class TstTexts : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void everyKeyUsedExists();
    void everyTextIsUsed();
    void noTrCalls();
    void pluralsHaveBothForms();
    void everyCommonCurrencyHasAName();
    void missingKeyFallsBackToKey();
    void overrideFileReplacesTexts();

private:
    Usage m_usage;
};

void TstTexts::initTestCase()
{
    Texts::load(QStringLiteral("en"), QStringLiteral("does-not-exist"));
    m_usage = scanSources();
    QVERIFY(m_usage.keys.size() > 100);
    QVERIFY(Texts::builtInKeys().size() > 100);
}

void TstTexts::everyKeyUsedExists()
{
    QStringList missing;
    for (const QString &key : m_usage.keys) {
        if (!Texts::contains(key))
            missing.append(key);
    }
    missing.sort();
    QVERIFY2(missing.isEmpty(), qPrintable(QStringLiteral("Missing in en.json: ") + missing.join(QStringLiteral(", "))));
}

void TstTexts::everyTextIsUsed()
{
    QStringList unused;
    for (const QString &key : Texts::builtInKeys()) {
        if (m_usage.keys.contains(key))
            continue;
        bool byPrefix = false;
        for (const QString &prefix : m_usage.prefixes) {
            if (key.startsWith(prefix)) {
                byPrefix = true;
                break;
            }
        }
        if (!byPrefix)
            unused.append(key);
    }
    unused.sort();
    QVERIFY2(unused.isEmpty(), qPrintable(QStringLiteral("Not used: ") + unused.join(QStringLiteral(", "))));
}

void TstTexts::noTrCalls()
{
    QVERIFY2(m_usage.trCalls.isEmpty(), qPrintable(m_usage.trCalls.join(QStringLiteral(", "))));
}

void TstTexts::pluralsHaveBothForms()
{
    QVERIFY(Texts::isPlural(QStringLiteral("signIn.wait")));
    QCOMPARE(T("signIn.wait", 1), QStringLiteral("Too many wrong tries. Try again in 1 second."));
    QCOMPARE(T("signIn.wait", 30), QStringLiteral("Too many wrong tries. Try again in 30 seconds."));
    QCOMPARE(T("signIn.wait", 1200), QStringLiteral("Too many wrong tries. Try again in 1,200 seconds."));
}

void TstTexts::everyCommonCurrencyHasAName()
{
    for (const Currency &c : commonCurrencies())
        QVERIFY2(Texts::contains(QStringLiteral("currencyNames.") + c.code), qPrintable(c.code));
}

void TstTexts::missingKeyFallsBackToKey()
{
    QCOMPARE(T("no.such.key"), QStringLiteral("no.such.key"));
}

void TstTexts::overrideFileReplacesTexts()
{
    QTemporaryDir dir;
    QDir(dir.path()).mkpath(QStringLiteral("texts"));
    QFile file(dir.filePath(QStringLiteral("texts/xx.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("{ \"common\": { \"yes\": \"Ja\" } }");
    file.close();
    Texts::load(QStringLiteral("xx"), dir.path());
    QCOMPARE(Texts::language(), QStringLiteral("xx"));
    QCOMPARE(T("common.yes"), QStringLiteral("Ja"));
    QCOMPARE(T("common.no"), QStringLiteral("No")); // falls back to the built-in English
    Texts::load(QStringLiteral("en"), QStringLiteral("does-not-exist"));
    QCOMPARE(T("common.yes"), QStringLiteral("Yes"));
}

QTEST_GUILESS_MAIN(TstTexts)
#include "tst_texts.moc"

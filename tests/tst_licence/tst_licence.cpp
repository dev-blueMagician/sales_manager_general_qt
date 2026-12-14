// The licence, the key generator's key file and log, and the crypto underneath (section 2, NFR-5).

#include "csv.h"
#include "error.h"
#include "licence/crypto.h"
#include "licence/issuelog.h"
#include "licence/licence.h"
#include "licence/machinecode.h"
#include "licence/vendorkey.h"
#include "licence/vendorpublickey.h"
#include "testsupport.h"

#include <QFile>
#include <QScopedPointer>
#include <QTemporaryDir>
#include <QtTest>

using namespace sm;

class TstLicence : public QObject
{
    Q_OBJECT

private slots:
    void base32RoundTrips();
    void base32RefusesBadInput();
    void cleansTypedCodes();
    void luhnCatchesMistypes();
    void machineCodeIsStableAndChecked();
    void machineCodeParsesWhatPeopleType();
    void machineCodeOfThisPc();
    void licenceKeyVerifies();
    void licenceKeyForAnotherPcFails();
    void tamperedKeyFails();
    void emptyPublicKeyAcceptsNothing();
    void resetCodeIsNotALicenceKey();
    void resetRequestRoundTrip();
    void keyFileRoundTrip();
    void builtInKeyIsTheMockKey();
    void vendorKeyFile();
    void vendorKeyFileRefusesTampering();
    void issueLog();
    void passwordHashes();
    void licenceServiceActivates();
};

void TstLicence::base32RoundTrips()
{
    for (int size : {0, 1, 2, 5, 12, 32, 64}) {
        QByteArray data;
        for (int i = 0; i < size; ++i)
            data.append(char(i * 37 + 11));
        const QString text = crypto::base32Encode(data);
        QCOMPARE(text.size(), (size * 8 + 4) / 5);
        QByteArray back;
        QVERIFY(crypto::base32Decode(text, size, &back));
        QCOMPARE(back, data);
    }
    QCOMPARE(crypto::base32Encode(QByteArray(64, '\0')).size(), licence::kSignatureLength);
}

void TstLicence::base32RefusesBadInput()
{
    QByteArray out;
    QVERIFY(!crypto::base32Decode(QStringLiteral("ABC"), 4, &out)); // wrong length
    QVERIFY(!crypto::base32Decode(QStringLiteral("U0"), 1, &out));  // U isn't in the alphabet
    // One byte takes two characters; the last 2 bits must be zero.
    QVERIFY(crypto::base32Decode(QStringLiteral("Z0"), 1, &out));
    QVERIFY(!crypto::base32Decode(QStringLiteral("Z1"), 1, &out));
}

void TstLicence::cleansTypedCodes()
{
    QCOMPARE(crypto::cleanCode(QStringLiteral(" ab-cd\nO i l ")), QStringLiteral("ABCD011"));
    QCOMPARE(crypto::cleanCode(QStringLiteral("ABCU")), QString()); // U isn't used
    QCOMPARE(crypto::cleanCode(QStringLiteral("AB#C")), QString());
}

void TstLicence::luhnCatchesMistypes()
{
    const QString code = test::testMachineCode();
    QVERIFY(luhn32Valid(code));
    // Every single changed character is caught.
    for (int i = 0; i < code.size(); ++i) {
        for (int v = 0; v < 32; ++v) {
            QString changed = code;
            const QChar c = crypto::base32Digit(v);
            if (c == code.at(i))
                continue;
            changed[i] = c;
            QVERIFY2(!luhn32Valid(changed), qPrintable(changed));
        }
    }
    // Swapping two different neighbours is caught too (Luhn mod N misses only one pair of values).
    int caught = 0;
    int swaps = 0;
    for (int i = 0; i + 1 < code.size(); ++i) {
        if (code.at(i) == code.at(i + 1))
            continue;
        QString swapped = code;
        swapped[i] = code.at(i + 1);
        swapped[i + 1] = code.at(i);
        ++swaps;
        if (!luhn32Valid(swapped))
            ++caught;
    }
    QVERIFY(caught >= swaps - 1);
}

void TstLicence::machineCodeIsStableAndChecked()
{
    const QString a = machinecode::fromIdentity(QStringLiteral("ABCDEF01-2345"), 42);
    const QString b = machinecode::fromIdentity(QStringLiteral("abcdef01-2345"), 42);
    QCOMPARE(a, b); // the machine ID's capitals don't matter
    QCOMPARE(a.size(), machinecode::kLength);
    QVERIFY(luhn32Valid(a));
    QVERIFY(machinecode::fromIdentity(QStringLiteral("ABCDEF01-2345"), 43) != a);
    QVERIFY(machinecode::fromIdentity(QStringLiteral("ABCDEF01-2346"), 42) != a);
    QCOMPARE(machinecode::format(a).size(), 23);
    QCOMPARE(machinecode::format(a).count(QLatin1Char('-')), 3);
}

void TstLicence::machineCodeParsesWhatPeopleType()
{
    const QString code = test::testMachineCode();
    QCOMPARE(machinecode::parse(machinecode::format(code).toLower()), code);
    QString typed = machinecode::format(code);
    typed.replace(QLatin1Char('0'), QLatin1Char('O'));
    typed.replace(QLatin1Char('1'), QLatin1Char('l'));
    QCOMPARE(machinecode::parse(typed), code);
    QCOMPARE(machinecode::parse(code.left(19)), QString());
    QString wrong = code;
    wrong[3] = wrong.at(3) == QLatin1Char('A') ? QLatin1Char('B') : QLatin1Char('A');
    QCOMPARE(machinecode::parse(wrong), QString());
}

void TstLicence::machineCodeOfThisPc()
{
    const QString code = machinecode::current();
    QCOMPARE(code.size(), machinecode::kLength);
    QVERIFY(luhn32Valid(code));
    QCOMPARE(machinecode::current(), code);
}

void TstLicence::licenceKeyVerifies()
{
    const QString code = test::testMachineCode();
    const QString key = licence::issueLicenceKey(code, test::testSecretKey());
    QCOMPARE(key.size(), licence::kSignatureLength);
    QVERIFY(licence::verifyLicenceKey(key, code, test::testPublicKey()));
    // Pasted with spaces, dashes, line breaks and small letters.
    QVERIFY(licence::verifyLicenceKey(licence::formatSignature(key).toLower() + QStringLiteral("\r\n"), code,
                                      test::testPublicKey()));
}

void TstLicence::licenceKeyForAnotherPcFails()
{
    const QString key = licence::issueLicenceKey(test::testMachineCode(), test::testSecretKey());
    const QString other = machinecode::fromIdentity(QStringLiteral("another"), 1);
    QVERIFY(!licence::verifyLicenceKey(key, other, test::testPublicKey()));
}

void TstLicence::tamperedKeyFails()
{
    const QString code = test::testMachineCode();
    QString key = licence::issueLicenceKey(code, test::testSecretKey());
    key[10] = key.at(10) == QLatin1Char('A') ? QLatin1Char('B') : QLatin1Char('A');
    QVERIFY(!licence::verifyLicenceKey(key, code, test::testPublicKey()));
    QVERIFY(!licence::verifyLicenceKey(key.left(100), code, test::testPublicKey()));
    QVERIFY(!licence::verifyLicenceKey(QString(), code, test::testPublicKey()));
}

void TstLicence::emptyPublicKeyAcceptsNothing()
{
    const QString code = test::testMachineCode();
    const QString key = licence::issueLicenceKey(code, test::testSecretKey());
    QVERIFY(!licence::verifyLicenceKey(key, code, QByteArray()));
    QVERIFY(licence::publicKeyFromHex(QString(64, QLatin1Char('0'))).isEmpty());
    QVERIFY(licence::publicKeyFromHex(QStringLiteral("abc")).isEmpty());
}

void TstLicence::resetCodeIsNotALicenceKey()
{
    const QString code = test::testMachineCode();
    const QString request = licence::makeResetRequest(code, QStringLiteral("ABCDEFGHJK"));
    const QString resetCode = licence::issueResetCode(request, test::testSecretKey());
    QVERIFY(licence::verifyResetCode(resetCode, request, test::testPublicKey()));
    QVERIFY(!licence::verifyLicenceKey(resetCode, code, test::testPublicKey()));
    const QString key = licence::issueLicenceKey(code, test::testSecretKey());
    QVERIFY(!licence::verifyResetCode(key, request, test::testPublicKey()));
}

void TstLicence::resetRequestRoundTrip()
{
    const QString code = test::testMachineCode();
    const QString nonce = licence::newResetNonce();
    QCOMPARE(nonce.size(), licence::kResetNonceLength);
    QVERIFY(licence::newResetNonce() != nonce);
    const QString request = licence::makeResetRequest(code, nonce);
    QCOMPARE(request.size(), licence::kResetRequestLength);
    QString parsed;
    QString body;
    QVERIFY(licence::parseResetRequest(groupCode(request, 5).toLower(), &parsed, &body));
    QCOMPARE(parsed, request);
    QCOMPARE(body, code.left(19));
    QString wrong = request;
    wrong[25] = wrong.at(25) == QLatin1Char('A') ? QLatin1Char('B') : QLatin1Char('A');
    QVERIFY(!licence::parseResetRequest(wrong, &parsed, &body));
    // A code for one request doesn't open another.
    const QString other = licence::makeResetRequest(code, licence::newResetNonce());
    QVERIFY(!licence::verifyResetCode(licence::issueResetCode(request, test::testSecretKey()), other,
                                      test::testPublicKey()));
}

void TstLicence::keyFileRoundTrip()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("licence.key"));
    QCOMPARE(licence::readKeyFile(path), QString());
    licence::writeKeyFile(path, QStringLiteral("ABC"));
    QCOMPARE(licence::readKeyFile(path), QStringLiteral("ABC"));
}

void TstLicence::builtInKeyIsTheMockKey()
{
    QCOMPARE(licence::builtInPublicKey().size(), 32);
    QVERIFY(licence::builtInKeyIsMock());
    // The mock key file in the repository holds the matching key.
    const QString mockFile = QStringLiteral(SM_SOURCE_ROOT "/SalesKeygen/vendor_private.smkey");
    QCOMPARE(licence::vendorkey::readPublicKey(mockFile), licence::builtInPublicKey());
}

void TstLicence::vendorKeyFile()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("vendor.smkey"));
    QVERIFY_EXCEPTION_THROWN(licence::vendorkey::create(path, QStringLiteral("short"), 64, 1), Error);
    const QByteArray publicKey = licence::vendorkey::create(path, QStringLiteral("a long passphrase"), 64, 1);
    QCOMPARE(publicKey.size(), 32);
    QCOMPARE(QFile(path).size(), qint64(140));
    // Never overwritten.
    QVERIFY_EXCEPTION_THROWN(licence::vendorkey::create(path, QStringLiteral("a long passphrase"), 64, 1), Error);
    QCOMPARE(licence::vendorkey::readPublicKey(path), publicKey);
    QVERIFY_EXCEPTION_THROWN(licence::vendorkey::open(path, QStringLiteral("the wrong passphrase")), Error);
    QScopedPointer<licence::VendorKey> key(licence::vendorkey::open(path, QStringLiteral("a long passphrase")));
    QCOMPARE(key->publicKey(), publicKey);
    const QString code = test::testMachineCode();
    QVERIFY(licence::verifyLicenceKey(licence::issueLicenceKey(code, key->secretKey()), code, publicKey));
    QCOMPARE(licence::vendorkey::publicKeyLine(publicKey),
             QStringLiteral("#define SM_VENDOR_PUBLIC_KEY \"%1\"").arg(QString::fromLatin1(publicKey.toHex())));
}

void TstLicence::vendorKeyFileRefusesTampering()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("vendor.smkey"));
    licence::vendorkey::create(path, QStringLiteral("a long passphrase"), 64, 1);
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray original = file.readAll();
    file.close();
    // Change one byte in the salt, the public key and the encrypted seed in turn.
    for (int offset : {30, 80, 130}) {
        QByteArray changed = original;
        changed[offset] = char(changed.at(offset) ^ 0x01);
        const QString changedPath = dir.filePath(QStringLiteral("changed%1.smkey").arg(offset));
        QFile out(changedPath);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(changed);
        out.close();
        QVERIFY_EXCEPTION_THROWN(licence::vendorkey::open(changedPath, QStringLiteral("a long passphrase")), Error);
    }
    QFile shortFile(dir.filePath(QStringLiteral("short.smkey")));
    QVERIFY(shortFile.open(QIODevice::WriteOnly));
    shortFile.write(original.left(100));
    shortFile.close();
    QVERIFY_EXCEPTION_THROWN(licence::vendorkey::readPublicKey(shortFile.fileName()), Error);
}

void TstLicence::issueLog()
{
    QTemporaryDir dir;
    licence::IssueLog log(dir.filePath(QStringLiteral("issued_keys.csv")));
    QVERIFY(log.entries().isEmpty());
    licence::IssueLog::Entry e;
    e.issuedUtc = QDateTime(QDate(2026, 12, 6), QTime(9, 30), Qt::UTC);
    e.kind = QStringLiteral("licence");
    e.machineCode = QStringLiteral("AAAAA-BBBBB-CCCCC-DDDDD");
    e.note = QStringLiteral("Shop \"North\", till 1\nsecond line");
    e.issued = QStringLiteral("KEY1");
    log.append(e);
    e.kind = QStringLiteral("reset");
    e.note = QStringLiteral("plain");
    e.issued = QStringLiteral("KEY2");
    log.append(e);
    const QList<licence::IssueLog::Entry> entries = log.entries();
    QCOMPARE(entries.size(), 2);
    QCOMPARE(entries.at(0).note, QStringLiteral("Shop \"North\", till 1 second line"));
    QCOMPARE(entries.at(0).issuedUtc, e.issuedUtc);
    QCOMPARE(entries.at(1).kind, QStringLiteral("reset"));
    QCOMPARE(entries.at(1).issued, QStringLiteral("KEY2"));
    QCOMPARE(csv::parseLine(QStringLiteral("a,\"b,c\",\"d\"\"e\",")),
             (QStringList{QStringLiteral("a"), QStringLiteral("b,c"), QStringLiteral("d\"e"), QString()}));
}

void TstLicence::passwordHashes()
{
    const QString hash = crypto::hashSecret(QStringLiteral("correct horse"), 64, 1);
    QVERIFY(hash.startsWith(QStringLiteral("$argon2id$v=19$m=64,t=1,p=1$")));
    QVERIFY(crypto::verifySecret(QStringLiteral("correct horse"), hash));
    QVERIFY(!crypto::verifySecret(QStringLiteral("correct horsE"), hash));
    QVERIFY(!crypto::verifySecret(QStringLiteral("correct horse"), QStringLiteral("garbage")));
    // Two hashes of the same password differ (random salt).
    QVERIFY(crypto::hashSecret(QStringLiteral("correct horse"), 64, 1) != hash);
    // Argon2id test vector shape: same inputs give the same output.
    const QByteArray a = crypto::argon2id("password", "somesaltsomesalt", 64, 2, 32);
    QCOMPARE(crypto::argon2id("password", "somesaltsomesalt", 64, 2, 32), a);
    QVERIFY(crypto::argon2id("password", "somesaltsomesalT", 64, 2, 32) != a);
}

void TstLicence::licenceServiceActivates()
{
    test::Env env;
    LicenceService &service = env.services().licence;
    QVERIFY(!service.isValid());
    QVERIFY_EXCEPTION_THROWN(service.activate(QStringLiteral("nonsense")), Error);
    const QString otherKey = licence::issueLicenceKey(machinecode::fromIdentity(QStringLiteral("x"), 1), test::testSecretKey());
    QVERIFY_EXCEPTION_THROWN(service.activate(otherKey), Error);
    QVERIFY(!service.isValid());
    const QString key = licence::issueLicenceKey(test::testMachineCode(), test::testSecretKey());
    service.activate(licence::formatSignature(key));
    QVERIFY(service.isValid());
    QCOMPARE(licence::readKeyFile(env.dataDir() + QStringLiteral("/licence.key")), key);
    // A changed machine code (another PC, or Windows reinstalled) makes the key invalid.
    service.setMachineCode(machinecode::fromIdentity(QStringLiteral("new windows"), 2));
    QVERIFY(!service.isValid());
}

QTEST_GUILESS_MAIN(TstLicence)
#include "tst_licence.moc"

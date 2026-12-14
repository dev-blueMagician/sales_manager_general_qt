#include "keygencli.h"

#include "clock.h"
#include "error.h"
#include "licence/issuelog.h"
#include "licence/licence.h"
#include "licence/machinecode.h"
#include "licence/vendorkey.h"
#include "texts.h"

#include <QDir>
#include <QFileInfo>
#include <QScopedPointer>
#include <QTextStream>

#include <cstdio>

namespace sm {

namespace {

QTextStream &out()
{
    static QTextStream s(stdout);
    s.setCodec("UTF-8");
    return s;
}

QTextStream &err()
{
    static QTextStream s(stderr);
    s.setCodec("UTF-8");
    return s;
}

QString option(const QStringList &args, const QString &name)
{
    const int i = args.indexOf(name);
    return i >= 0 && i + 1 < args.size() ? args.at(i + 1) : QString();
}

QString passphrase()
{
    const QString p = QString::fromLocal8Bit(qgetenv("SALESKEYGEN_PASSPHRASE"));
    if (p.isEmpty())
        throw Error(T("keygen.cliNoPassphrase"));
    return p;
}

QString logPathFor(const QString &keyFile)
{
    return QFileInfo(keyFile).absoluteDir().filePath(QStringLiteral("issued_keys.csv"));
}

int usage()
{
    err() << "Usage:\n"
             "  SalesKeygen create <key file>\n"
             "  SalesKeygen issue <machine code> --key <file> [--note <text>]\n"
             "  SalesKeygen reset <reset request> --key <file> --confirmed [--note <text>]\n"
             "  SalesKeygen public-key <key file>\n"
             "  SalesKeygen machine-code\n"
             "The passphrase comes from SALESKEYGEN_PASSPHRASE.\n";
    err().flush();
    return 2;
}

} // namespace

int runKeygenCommand(const QStringList &arguments)
{
    if (arguments.isEmpty())
        return usage();
    const QString command = arguments.first();
    try {
        if (command == QLatin1String("create") && arguments.size() >= 2) {
            const QByteArray publicKey = licence::vendorkey::create(arguments.at(1), passphrase());
            out() << licence::vendorkey::publicKeyLine(publicKey) << '\n';
        } else if (command == QLatin1String("public-key") && arguments.size() >= 2) {
            out() << licence::vendorkey::publicKeyLine(licence::vendorkey::readPublicKey(arguments.at(1))) << '\n';
        } else if (command == QLatin1String("machine-code")) {
            out() << machinecode::format(machinecode::current()) << '\n';
        } else if (command == QLatin1String("issue") && arguments.size() >= 2) {
            const QString keyFile = option(arguments, QStringLiteral("--key"));
            if (keyFile.isEmpty())
                return usage();
            const QString code = machinecode::parse(arguments.at(1));
            if (code.isEmpty())
                throw Error(T("keygen.machineCodeInvalid"));
            QScopedPointer<licence::VendorKey> key(licence::vendorkey::open(keyFile, passphrase()));
            const QString issued = licence::issueLicenceKey(code, key->secretKey());
            licence::IssueLog::Entry entry;
            entry.issuedUtc = QDateTime::currentDateTimeUtc();
            entry.kind = QStringLiteral("licence");
            entry.machineCode = machinecode::format(code);
            entry.note = option(arguments, QStringLiteral("--note"));
            entry.issued = issued;
            licence::IssueLog(logPathFor(keyFile)).append(entry);
            out() << issued << '\n';
        } else if (command == QLatin1String("reset") && arguments.size() >= 2) {
            const QString keyFile = option(arguments, QStringLiteral("--key"));
            if (keyFile.isEmpty() || !arguments.contains(QStringLiteral("--confirmed")))
                return usage();
            QString request;
            QString body;
            if (!licence::parseResetRequest(arguments.at(1), &request, &body))
                throw Error(T("keygen.requestInvalid"));
            QScopedPointer<licence::VendorKey> key(licence::vendorkey::open(keyFile, passphrase()));
            const QString issued = licence::issueResetCode(request, key->secretKey());
            licence::IssueLog::Entry entry;
            entry.issuedUtc = QDateTime::currentDateTimeUtc();
            entry.kind = QStringLiteral("reset");
            entry.machineCode = groupCode(body, 5);
            entry.note = option(arguments, QStringLiteral("--note"));
            entry.issued = issued;
            licence::IssueLog(logPathFor(keyFile)).append(entry);
            out() << issued << '\n';
        } else {
            return usage();
        }
    } catch (const Error &e) {
        err() << e.message() << '\n';
        err().flush();
        return 1;
    }
    out().flush();
    return 0;
}

} // namespace sm

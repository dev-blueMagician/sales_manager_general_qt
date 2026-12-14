#include "texts.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QMutex>
#include <QMutexLocker>
#include <QtDebug>

// Q_INIT_RESOURCE declares a function, so it must be used outside any namespace. The texts are in a static
// library, whose resources aren't registered unless asked for.
static void smInitTextsResource()
{
    Q_INIT_RESOURCE(texts);
}

namespace sm {

namespace {

struct Text
{
    QString one;   // the only form, or the form for one
    QString other; // the form for more; empty for a plain text
};

typedef QHash<QString, Text> TextMap;

struct State
{
    bool loaded = false;
    QString language = QStringLiteral("en");
    TextMap builtIn;
    TextMap current;
    QMutex mutex;
};

State &state()
{
    static State s;
    return s;
}

void flatten(const QJsonObject &object, const QString &prefix, TextMap *out)
{
    for (auto it = object.begin(); it != object.end(); ++it) {
        const QString key = prefix.isEmpty() ? it.key() : prefix + QLatin1Char('.') + it.key();
        const QJsonValue value = it.value();
        if (value.isString()) {
            Text t;
            t.one = value.toString();
            out->insert(key, t);
        } else if (value.isObject()) {
            const QJsonObject inner = value.toObject();
            if (inner.contains(QStringLiteral("one")) && inner.contains(QStringLiteral("other"))
                && inner.value(QStringLiteral("one")).isString()) {
                Text t;
                t.one = inner.value(QStringLiteral("one")).toString();
                t.other = inner.value(QStringLiteral("other")).toString();
                out->insert(key, t);
            } else {
                flatten(inner, key, out);
            }
        }
    }
}

bool readFile(const QString &path, TextMap *out)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        qWarning() << "Texts: can't read" << path << error.errorString();
        return false;
    }
    flatten(doc.object(), QString(), out);
    return true;
}

void loadLocked(State &s, const QString &language, const QString &programDirectory)
{
    smInitTextsResource();
    s.builtIn.clear();
    if (!readFile(QStringLiteral(":/texts/en.json"), &s.builtIn))
        qWarning() << "Texts: the built-in English texts are missing";
    s.current = s.builtIn;

    QString lang = language;
    if (lang.isEmpty())
        lang = QString::fromLocal8Bit(qgetenv("SALES_MANAGER_LANGUAGE")).trimmed();
    if (lang.isEmpty())
        lang = QStringLiteral("en");
    s.language = lang;

    QString dir = programDirectory;
    if (dir.isEmpty() && QCoreApplication::instance())
        dir = QCoreApplication::applicationDirPath();
    if (!dir.isEmpty()) {
        TextMap overrides;
        if (readFile(QDir(dir).filePath(QStringLiteral("texts/%1.json").arg(lang)), &overrides)) {
            for (auto it = overrides.constBegin(); it != overrides.constEnd(); ++it)
                s.current.insert(it.key(), it.value());
        }
    }
    s.loaded = true;
}

Text lookup(const QString &key)
{
    State &s = state();
    QMutexLocker lock(&s.mutex);
    if (!s.loaded)
        loadLocked(s, QString(), QString());
    auto it = s.current.constFind(key);
    if (it != s.current.constEnd())
        return it.value();
    qWarning() << "Texts: no text for" << key;
    Text t;
    t.one = key;
    return t;
}

QString groupedNumber(qint64 n)
{
    QString digits = QString::number(n < 0 ? -n : n);
    for (int i = digits.size() - 3; i > 0; i -= 3)
        digits.insert(i, QLatin1Char(','));
    return n < 0 ? QLatin1Char('-') + digits : digits;
}

} // namespace

void Texts::load(const QString &language, const QString &programDirectory)
{
    State &s = state();
    QMutexLocker lock(&s.mutex);
    loadLocked(s, language, programDirectory);
}

QString Texts::language()
{
    State &s = state();
    QMutexLocker lock(&s.mutex);
    return s.language;
}

bool Texts::contains(const QString &key)
{
    State &s = state();
    QMutexLocker lock(&s.mutex);
    if (!s.loaded)
        loadLocked(s, QString(), QString());
    return s.current.contains(key);
}

QStringList Texts::builtInKeys()
{
    State &s = state();
    QMutexLocker lock(&s.mutex);
    if (!s.loaded)
        loadLocked(s, QString(), QString());
    return s.builtIn.keys();
}

bool Texts::isPlural(const QString &key)
{
    State &s = state();
    QMutexLocker lock(&s.mutex);
    if (!s.loaded)
        loadLocked(s, QString(), QString());
    return !s.builtIn.value(key).other.isEmpty();
}

QString T(const char *key)
{
    return lookup(QString::fromLatin1(key)).one;
}

QString T(const QString &key)
{
    return lookup(key).one;
}

QString T(const char *key, qint64 n)
{
    const Text t = lookup(QString::fromLatin1(key));
    QString s = (n == 1 || t.other.isEmpty()) ? t.one : t.other;
    s.replace(QLatin1String("%n"), groupedNumber(n));
    return s;
}

} // namespace sm

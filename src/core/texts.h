#ifndef SM_TEXTS_H
#define SM_TEXTS_H

#include <QString>
#include <QStringList>

// The texts the program shows (FR-T1). They live in resources/texts/en.json, grouped in sections, and the code
// refers to each by "section.key". A text is either a string or, when it depends on a number, an object with
// "one" and "other" forms in which %n stands for the number.
//
// tst_texts reads the source code to check that every key it uses exists and that every text is used. It finds
// keys written as T("...") or SM_TEXT_KEY("..."). A key put together at run time must be marked: either each
// possible key with SM_TEXT_KEY, or the whole section with SM_TEXT_PREFIX("section.").

#define SM_TEXT_KEY(key) key
#define SM_TEXT_PREFIX(prefix) prefix

namespace sm {

class Texts
{
public:
    // Loads the built-in English texts, then texts/<language>.json beside the program, if there is one, over them.
    // The language comes from SALES_MANAGER_LANGUAGE unless given; English is the default. Called once at start;
    // T() loads the built-in texts by itself if nothing has been loaded.
    static void load(const QString &language = QString(), const QString &programDirectory = QString());

    static QString language();
    static bool contains(const QString &key);
    // Every key in the built-in English file, for tests.
    static QStringList builtInKeys();
    // True if the built-in text has "one" and "other" forms.
    static bool isPlural(const QString &key);
};

// The text for a key. A missing key falls back to the built-in English, then to the key itself.
QString T(const char *key);
QString T(const QString &key);
// The form for one or for more, with %n replaced by n.
QString T(const char *key, qint64 n);

} // namespace sm

#endif

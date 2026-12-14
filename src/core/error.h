#ifndef SM_ERROR_H
#define SM_ERROR_H

#include <QByteArray>
#include <QString>

#include <exception>

namespace sm {

// A problem to show to the user. The message is already in the user's words (from the text file, FR-T1), except
// for the database's own rule messages, which are a safety net. `field` optionally names the box the problem is
// about, so a form can put the cursor there.
class Error : public std::exception
{
public:
    explicit Error(const QString &message, const QString &field = QString())
        : m_message(message)
        , m_field(field)
        , m_utf8(message.toUtf8())
    {
    }

    const QString &message() const { return m_message; }
    const QString &field() const { return m_field; }
    const char *what() const noexcept override { return m_utf8.constData(); }

private:
    QString m_message;
    QString m_field;
    QByteArray m_utf8;
};

} // namespace sm

#endif

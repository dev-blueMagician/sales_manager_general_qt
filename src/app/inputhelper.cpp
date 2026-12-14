#include "inputhelper.h"

#include "theme.h"
#include "uihelpers.h"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QCompleter>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMetaObject>
#include <QPushButton>
#include <QTimer>

namespace sm {
namespace ui {

namespace {

InputHelper *g_instance = nullptr;

bool hasNamePrefix(const QString &name, const char *prefix)
{
    const QString p = QString::fromLatin1(prefix);
    return name.startsWith(p) && (name.size() == p.size() || name.at(p.size()).isUpper());
}

bool matchesKind(const QString &name, const QString &kind)
{
    if (kind == QLatin1String("new"))
        return hasNamePrefix(name, "new");
    if (kind == QLatin1String("save"))
        return hasNamePrefix(name, "save") && name != QLatin1String("savePdf") && name != QLatin1String("saveCsv")
               && name != QLatin1String("saveNext");
    if (kind == QLatin1String("saveNext"))
        return name == QLatin1String("saveNext");
    if (kind == QLatin1String("print"))
        return hasNamePrefix(name, "print");
    return false;
}

// How many ancestors two widgets share: the more, the closer they are.
int closeness(QWidget *a, QWidget *b)
{
    if (!a || !b)
        return 0;
    QList<QWidget *> chainA;
    for (QWidget *w = a; w; w = w->parentWidget())
        chainA.prepend(w);
    QList<QWidget *> chainB;
    for (QWidget *w = b; w; w = w->parentWidget())
        chainB.prepend(w);
    int shared = 0;
    while (shared < chainA.size() && shared < chainB.size() && chainA.at(shared) == chainB.at(shared))
        ++shared;
    return shared;
}

// Restores the shown text of a searchable combo box when what was typed matches no item.
class ComboWatcher : public QObject
{
public:
    explicit ComboWatcher(QComboBox *combo)
        : QObject(combo)
        , m_combo(combo)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::FocusIn) {
            QLineEdit *edit = m_combo->lineEdit();
            if (edit)
                QTimer::singleShot(0, edit, &QLineEdit::selectAll);
        } else if (event->type() == QEvent::FocusOut) {
            settle();
            showStart(m_combo->lineEdit());
        }
        return QObject::eventFilter(watched, event);
    }

public:
    // A name longer than the box shows its start, not its end where the cursor was left.
    static void showStart(QLineEdit *edit)
    {
        if (edit && !edit->hasFocus())
            edit->setCursorPosition(0);
    }

private:
    void settle()
    {
        QLineEdit *edit = m_combo->lineEdit();
        if (!edit || m_combo->property("allowNew").toBool())
            return;
        const QString typed = edit->text().trimmed();
        if (typed.isEmpty() && m_combo->property("allowEmpty").toBool()) {
            m_combo->setCurrentIndex(-1);
            return;
        }
        const int exact = m_combo->findText(typed, Qt::MatchFixedString);
        if (exact >= 0) {
            if (exact != m_combo->currentIndex())
                m_combo->setCurrentIndex(exact);
            edit->setText(m_combo->itemText(exact));
            return;
        }
        edit->setText(m_combo->currentIndex() >= 0 ? m_combo->itemText(m_combo->currentIndex()) : QString());
    }

    QComboBox *m_combo;
};

} // namespace

InputHelper::InputHelper(QObject *parent)
    : QObject(parent)
{
    g_instance = this;
    m_lastInput.start();
}

InputHelper::~InputHelper()
{
    if (g_instance == this)
        g_instance = nullptr;
}

InputHelper *InputHelper::instance()
{
    return g_instance;
}

void InputHelper::makeSearchable(QComboBox *combo)
{
    if (combo->property("searchable").toBool() || combo->property("plainList").toBool())
        return;
    combo->setProperty("searchable", true);
    combo->setEditable(true);
    combo->setInsertPolicy(QComboBox::NoInsert);
    QCompleter *completer = combo->completer();
    if (completer) {
        completer->setFilterMode(Qt::MatchContains);
        completer->setCaseSensitivity(Qt::CaseInsensitive);
        completer->setCompletionMode(QCompleter::PopupCompletion);
    }
    auto *watcher = new ComboWatcher(combo);
    combo->installEventFilter(watcher);
    QLineEdit *edit = combo->lineEdit();
    if (edit) {
        edit->installEventFilter(watcher);
        // The combo box's own signals are often blocked while a screen fills it; the line edit's are not.
        connect(edit, &QLineEdit::textChanged, edit, [edit]() { ComboWatcher::showStart(edit); });
        ComboWatcher::showStart(edit);
    }
}

QAbstractButton *InputHelper::findHotkeyButton(QWidget *window, QWidget *near, const QString &kind)
{
    if (!window)
        return nullptr;
    QAbstractButton *best = nullptr;
    int bestCloseness = -1;
    const QList<QAbstractButton *> buttons = window->findChildren<QAbstractButton *>();
    for (QAbstractButton *b : buttons) {
        if (!b->isVisible() || !b->isEnabled() || !matchesKind(b->objectName(), kind))
            continue;
        const int c = closeness(b, near);
        if (c > bestCloseness) {
            best = b;
            bestCloseness = c;
        }
    }
    return best;
}

bool InputHelper::stepFocused(QWidget *focus, int steps)
{
    if (!focus)
        return false;
    if (auto *number = qobject_cast<NumberEdit *>(focus)) {
        if (number->isReadOnly())
            return false;
        number->step(steps);
        return true;
    }
    if (auto *spin = qobject_cast<QAbstractSpinBox *>(focus)) {
        spin->stepBy(steps);
        return true;
    }
    for (QWidget *w = focus; w; w = w->parentWidget()) {
        if (w->metaObject()->indexOfMethod("stepCurrent(int)") >= 0) {
            bool handled = false;
            QMetaObject::invokeMethod(w, "stepCurrent", Qt::DirectConnection, Q_RETURN_ARG(bool, handled),
                                      Q_ARG(int, steps));
            return handled;
        }
    }
    return false;
}

bool InputHelper::handleKey(QWidget *target, QKeyEvent *event)
{
    const Qt::KeyboardModifiers mods = event->modifiers() & ~Qt::KeypadModifier;
    const int key = event->key();
    QWidget *window = target->window();

    if (m_locked)
        return false;

    if (mods == Qt::NoModifier && key == Qt::Key_F1) {
        emit hotkeysRequested();
        return true;
    }
    if (mods == Qt::NoModifier && key == Qt::Key_F5) {
        for (QWidget *w = target; w; w = w->parentWidget()) {
            if (w->isWindow() && w != window)
                break;
            if (w->metaObject()->indexOfMethod("refresh()") >= 0) {
                QMetaObject::invokeMethod(w, "refresh");
                return true;
            }
        }
        emit refreshRequested();
        return true;
    }

    const bool ctrl = mods == Qt::ControlModifier || mods == (Qt::ControlModifier | Qt::ShiftModifier);
    if (!ctrl)
        return false;

    if (key == Qt::Key_Plus || key == Qt::Key_Equal)
        return stepFocused(target, 1);
    if (key == Qt::Key_Minus || key == Qt::Key_Underscore)
        return stepFocused(target, -1);
    if (mods != Qt::ControlModifier)
        return false;

    if (key >= Qt::Key_0 && key <= Qt::Key_9) {
        emit pageRequested(key == Qt::Key_0 ? 9 : key - Qt::Key_1);
        return true;
    }
    if (key == Qt::Key_L) {
        emit lockRequested();
        return true;
    }
    QString kind;
    if (key == Qt::Key_N)
        kind = QStringLiteral("new");
    else if (key == Qt::Key_S)
        kind = QStringLiteral("save");
    else if (key == Qt::Key_Return || key == Qt::Key_Enter)
        kind = QStringLiteral("saveNext");
    else if (key == Qt::Key_P)
        kind = QStringLiteral("print");
    if (!kind.isEmpty()) {
        QAbstractButton *button = findHotkeyButton(window, target, kind);
        if (!button && kind == QLatin1String("saveNext"))
            button = findHotkeyButton(window, target, QStringLiteral("save"));
        if (button) {
            button->setFocus();
            button->click();
            return true;
        }
        return false;
    }
    if (key == Qt::Key_F) {
        QWidget *best = nullptr;
        int bestCloseness = -1;
        for (QWidget *w : window->findChildren<QWidget *>()) {
            const QString name = w->objectName();
            if (!w->isVisible() || !w->isEnabled())
                continue;
            if (name != QLatin1String("search") && !name.endsWith(QLatin1String("Filter")))
                continue;
            const int c = closeness(w, target);
            if (c > bestCloseness) {
                best = w;
                bestCloseness = c;
            }
        }
        if (best) {
            best->setFocus(Qt::ShortcutFocusReason);
            if (auto *edit = qobject_cast<QLineEdit *>(best))
                edit->selectAll();
            return true;
        }
    }
    return false;
}

bool InputHelper::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::KeyPress:
    case QEvent::MouseButtonPress:
    case QEvent::Wheel:
        m_lastInput.restart();
        break;
    case QEvent::MouseMove:
        if (static_cast<QMouseEvent *>(event)->buttons() != Qt::NoButton)
            m_lastInput.restart();
        break;
    default:
        break;
    }

    if (event->type() == QEvent::Polish && watched->isWidgetType()) {
        if (auto *combo = qobject_cast<QComboBox *>(watched))
            makeSearchable(combo);
        else if (auto *button = qobject_cast<QPushButton *>(watched))
            applyButtonVariant(button);
    } else if (event->type() == QEvent::KeyPress && watched->isWidgetType()) {
        QWidget *widget = static_cast<QWidget *>(watched);
        QWidget *focus = QApplication::focusWidget();
        // A key goes first to the focus widget, then up through its parents; act on it once only.
        if (widget == focus || (!focus && widget->isWindow())) {
            if (handleKey(widget, static_cast<QKeyEvent *>(event)))
                return true;
        }
    }
    return QObject::eventFilter(watched, event);
}

} // namespace ui
} // namespace sm

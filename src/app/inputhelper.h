#ifndef SM_INPUTHELPER_H
#define SM_INPUTHELPER_H

#include <QElapsedTimer>
#include <QObject>

class QAbstractButton;
class QComboBox;
class QKeyEvent;
class QPushButton;
class QWidget;

namespace sm {
namespace ui {

// Installed on the application, it gives every screen the same input behaviour without code of its own
// (section 4):
// - every QComboBox becomes searchable by typing anywhere in an item's name (FR-X1), unless it has the property
//   "plainList" set to true
// - Ctrl and + / Ctrl and − change number boxes, spin boxes and, through a stepCurrent(int) slot, table cells
//   (FR-X2)
// - the hotkeys (FR-X3) press buttons found by object name: new<Thing> (Ctrl+N), save or save<Thing> (Ctrl+S, but
//   not savePdf or saveCsv), saveNext (Ctrl+Enter), print (Ctrl+P); Ctrl+F goes to the box named search or
//   <thing>Filter; the others are signals the main window acts on
// - buttons get their look from their object name (theme.h, buttonVariant)
// - it notes the time of the last keyboard or mouse input, for the idle lock (FR-A6).
class InputHelper : public QObject
{
    Q_OBJECT

public:
    explicit InputHelper(QObject *parent = nullptr);
    ~InputHelper() override;

    static InputHelper *instance();

    qint64 msSinceInput() const { return m_lastInput.elapsed(); }
    void noteInput() { m_lastInput.restart(); }

    // While locked only typing into the lock screen works.
    void setLocked(bool locked) { m_locked = locked; }

    // Makes a combo box searchable now (it is done anyway when the box is first shown).
    static void makeSearchable(QComboBox *combo);
    // The button that a hotkey would press in this window, for tests.
    static QAbstractButton *findHotkeyButton(QWidget *window, QWidget *near, const QString &kind);

signals:
    void pageRequested(int index);
    void lockRequested();
    void hotkeysRequested();
    void refreshRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool handleKey(QWidget *target, QKeyEvent *event);
    bool stepFocused(QWidget *focus, int steps);

    QElapsedTimer m_lastInput;
    bool m_locked = false;
};

} // namespace ui
} // namespace sm

#endif

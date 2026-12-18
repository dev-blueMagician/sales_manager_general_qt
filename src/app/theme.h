#ifndef SM_THEME_H
#define SM_THEME_H

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QLabel>
#include <QList>
#include <QPixmap>
#include <QString>

class QPushButton;
class QWidget;

// Fonts, colours and icons (FR-T2), all from resources/theme.json, which a theme.json beside the program can
// override value by value. The code never names a font or a colour itself.

namespace sm {
namespace ui {

enum class FontStyle { Text, Heading };
enum class FontSize { Small, Normal, Large, Display };

// FR-T3: the colourful style (style.qss with colourful.qss over it) is the standard look; each user may choose the
// plain one (style.qss alone). Both take their colours from theme.json; printing uses neither.
enum class Look { Colourful, Plain };

// Loads theme.json and applies the fonts and the style sheet to the application, in the colourful style. Call once,
// after the QApplication exists.
void loadTheme(const QString &programDirectory = QString());
// Applies a look to the whole application at once.
void setLook(Look look);
Look currentLook();
// The colour of a page's icon in the sidebar: in the colourful style each page has its own ("page" and the icon's
// name, capitalised, in theme.json, such as pageHome); in the plain style they all have the sidebar's text colour.
QString sidebarIconColor(const QString &icon);
// The colour of the header's button icons: "headerIcon" in the colourful style, on its navy header; "muted" in the
// plain one.
QString headerIconColor();

QFont themeFont(FontStyle style, FontSize size);
// A named colour from theme.json, such as "primary" or "danger".
QColor themeColor(const QString &name);
QList<QColor> chartColors();

// One of the program's line icons (resources/icons/<name>.svg), drawn in a named colour.
QIcon themeIcon(const QString &name, const QString &colorName = QStringLiteral("text"));
QPixmap themePixmap(const QString &name, int size, const QString &colorName = QStringLiteral("text"));
// The program's logo, in its own colours.
QPixmap logoPixmap(int size);
QIcon appIcon();

// The program's label. With word wrap on, the height its lines take at the width it was given is its minimum
// height. A plain QLabel offers that height only as a height-for-width, and a scroll area holding a page with one
// then sizes the page by every widget's preferred height (a table's 192 pixels), scrolling a page that would fit
// (UI-DESIGN.md, Small windows).
class Label : public QLabel
{
public:
    explicit Label(const QString &text = QString(), QWidget *parent = nullptr);

    bool hasHeightForWidth() const override;
    QSize minimumSizeHint() const override;
    QSize sizeHint() const override;

protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    // The height of the wrapped lines at the label's width, or -1 when it isn't wrapped or not yet laid out.
    int wrappedHeight() const;
};

// Labels for each kind of text on a screen (UI-DESIGN.md, Fonts). All show plain text (NFR-6).
QLabel *headingLabel(const QString &text, QWidget *parent = nullptr); // page heading
QLabel *titleLabel(const QString &text, QWidget *parent = nullptr);   // section or dialog title
QLabel *figureLabel(const QString &text, QWidget *parent = nullptr);  // a key figure
QLabel *hintLabel(const QString &text, QWidget *parent = nullptr);    // hints and notes
QLabel *plainLabel(const QString &text, QWidget *parent = nullptr);   // ordinary text
QLabel *displayLabel(const QString &text, QWidget *parent = nullptr); // the one big figure of a dialog, such as a total

// A soft shadow under a card, in the manner of Material Design (FR-T3), in the colourful style only. The shadow's
// colour is "shadow" in theme.json. Use it on cards that hold labels, not tables or scroll areas.
void addShadow(QWidget *card);

// A button's look from its object name: "primary", "danger" or "" (UI-DESIGN.md, Buttons).
QString buttonVariant(const QString &objectName);
// Applies the variant for the button's name, unless one was set by hand.
void applyButtonVariant(QPushButton *button);
// Re-applies the style sheet after a property it uses has changed.
void repolish(QWidget *widget);
// Sets a property the style sheet uses, and repolishes.
void setStyleProperty(QWidget *widget, const char *name, const QString &value);

} // namespace ui
} // namespace sm

#endif

#include "theme.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QGraphicsDropShadowEffect>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QStyle>
#include <QStyleFactory>
#include <QSvgRenderer>
#include <QtDebug>

// The theme's resources are in a static library, so they must be registered by hand, outside any namespace.
static void smInitThemeResource()
{
    Q_INIT_RESOURCE(theme);
}

namespace sm {
namespace ui {

namespace {

struct Theme
{
    bool loaded = false;
    QString textFamily = QStringLiteral("Segoe UI");
    QString headingFamily = QStringLiteral("Segoe UI");
    int headingWeight = 600; // CSS-style, 100 to 900
    int small = 9;
    int normal = 10;
    int large = 15;
    int display = 24;
    QHash<QString, QColor> colors;
    QList<QColor> chart;
    QHash<QString, QIcon> icons;
    Look look = Look::Colourful;
};

Theme &theme()
{
    static Theme t;
    return t;
}

QJsonObject readJson(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QJsonObject();
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError) {
        qWarning() << "Theme: can't read" << path << error.errorString();
        return QJsonObject();
    }
    return doc.object();
}

void applyJson(Theme &t, const QJsonObject &root)
{
    const QJsonObject fonts = root.value(QStringLiteral("fonts")).toObject();
    if (fonts.contains(QStringLiteral("text")))
        t.textFamily = fonts.value(QStringLiteral("text")).toString(t.textFamily);
    if (fonts.contains(QStringLiteral("heading")))
        t.headingFamily = fonts.value(QStringLiteral("heading")).toString(t.headingFamily);
    t.headingWeight = qBound(100, fonts.value(QStringLiteral("headingWeight")).toInt(t.headingWeight), 900);
    t.small = fonts.value(QStringLiteral("small")).toInt(t.small);
    t.normal = fonts.value(QStringLiteral("normal")).toInt(t.normal);
    t.large = fonts.value(QStringLiteral("large")).toInt(t.large);
    t.display = fonts.value(QStringLiteral("display")).toInt(t.display);
    const QJsonObject colors = root.value(QStringLiteral("colors")).toObject();
    for (auto it = colors.begin(); it != colors.end(); ++it) {
        const QColor c(it.value().toString());
        if (c.isValid())
            t.colors.insert(it.key(), c);
    }
    const QJsonArray chart = root.value(QStringLiteral("chart")).toArray();
    if (!chart.isEmpty()) {
        t.chart.clear();
        for (const QJsonValue &v : chart) {
            const QColor c(v.toString());
            if (c.isValid())
                t.chart.append(c);
        }
    }
}

void ensureLoaded()
{
    Theme &t = theme();
    if (t.loaded)
        return;
    smInitThemeResource();
    applyJson(t, readJson(QStringLiteral(":/theme/theme.json")));
    t.loaded = true;
}

QString readSheet(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(file.readAll());
}

// The style sheet for the current look, with the colours filled in.
QString styleSheet()
{
    QString qss = readSheet(QStringLiteral(":/theme/style.qss"));
    if (theme().look == Look::Colourful)
        qss += QLatin1Char('\n') + readSheet(QStringLiteral(":/theme/colourful.qss"));
    const QRegularExpression name(QStringLiteral("@([A-Za-z][A-Za-z0-9]*)"));
    QString out;
    int last = 0;
    QRegularExpressionMatchIterator it = name.globalMatch(qss);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += qss.mid(last, m.capturedStart() - last);
        const QColor c = themeColor(m.captured(1));
        out += c.name(c.alpha() < 255 ? QColor::HexArgb : QColor::HexRgb);
        last = m.capturedEnd();
    }
    out += qss.mid(last);
    return out;
}

bool hasPrefix(const QString &name, const char *prefix)
{
    const QString p = QString::fromLatin1(prefix);
    return name.startsWith(p) && (name.size() == p.size() || name.at(p.size()).isUpper() || name.at(p.size()).isDigit());
}

QPixmap renderSvg(const QByteArray &svg, int size, qreal ratio)
{
    QSvgRenderer renderer(svg);
    const int px = qRound(size * ratio);
    QPixmap pixmap(px, px);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    renderer.render(&painter);
    painter.end();
    pixmap.setDevicePixelRatio(ratio);
    return pixmap;
}

QByteArray iconSvg(const QString &name, const QColor &color)
{
    QFile file(QStringLiteral(":/icons/%1.svg").arg(name));
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "Theme: no icon" << name;
        return QByteArray();
    }
    QByteArray svg = file.readAll();
    svg.replace("currentColor", color.name().toLatin1());
    return svg;
}

QLabel *makeLabel(const QString &text, QWidget *parent, const char *role, FontStyle style, FontSize size)
{
    auto *label = new Label(text, parent);
    label->setTextFormat(Qt::PlainText);
    if (role)
        label->setProperty("role", QString::fromLatin1(role));
    label->setFont(themeFont(style, size));
    return label;
}

} // namespace

Label::Label(const QString &text, QWidget *parent)
    : QLabel(text, parent)
{
}

int Label::wrappedHeight() const
{
    // A label on a tab not shown keeps the width it was made with: until it is shown it asks for one line.
    if (!wordWrap() || !isVisible() || width() <= 0)
        return -1;
    return QLabel::heightForWidth(width());
}

bool Label::hasHeightForWidth() const
{
    return wordWrap() ? false : QLabel::hasHeightForWidth();
}

QSize Label::minimumSizeHint() const
{
    QSize size = QLabel::minimumSizeHint();
    size.setHeight(qMax(size.height(), wrappedHeight()));
    return size;
}

QSize Label::sizeHint() const
{
    QSize size = QLabel::sizeHint();
    const int height = wrappedHeight();
    if (height > 0)
        size.setHeight(height);
    return size;
}

void Label::resizeEvent(QResizeEvent *event)
{
    QLabel::resizeEvent(event);
    if (wordWrap() && event->size().width() != event->oldSize().width())
        updateGeometry();
}

void Label::showEvent(QShowEvent *event)
{
    QLabel::showEvent(event);
    if (wordWrap())
        updateGeometry();
}

void loadTheme(const QString &programDirectory)
{
    Theme &t = theme();
    t.loaded = false;
    t.colors.clear();
    t.icons.clear();
    ensureLoaded();
    QString dir = programDirectory;
    if (dir.isEmpty() && QCoreApplication::instance())
        dir = QCoreApplication::applicationDirPath();
    if (!dir.isEmpty()) {
        const QString overridePath = QDir(dir).filePath(QStringLiteral("theme.json"));
        if (QFile::exists(overridePath))
            applyJson(t, readJson(overridePath));
    }
    t.look = Look::Colourful;
    if (auto *app = qobject_cast<QApplication *>(QCoreApplication::instance())) {
        app->setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
        app->setFont(themeFont(FontStyle::Text, FontSize::Normal));
        app->setStyleSheet(styleSheet());
        app->setWindowIcon(appIcon());
    }
}

void setLook(Look look)
{
    ensureLoaded();
    Theme &t = theme();
    if (t.look == look)
        return;
    t.look = look;
    if (auto *app = qobject_cast<QApplication *>(QCoreApplication::instance())) {
        app->setStyleSheet(styleSheet());
        // Cards' shadows belong to the colourful style (addShadow).
        for (QWidget *w : QApplication::allWidgets()) {
            if (w->property("shadow").toBool() && w->graphicsEffect())
                w->graphicsEffect()->setEnabled(look == Look::Colourful);
        }
    }
}

Look currentLook()
{
    return theme().look;
}

QString sidebarIconColor(const QString &icon)
{
    if (theme().look == Look::Plain || icon.isEmpty())
        return QStringLiteral("sidebarText");
    return QStringLiteral("page") + icon.left(1).toUpper() + icon.mid(1);
}

QString headerIconColor()
{
    return theme().look == Look::Plain ? QStringLiteral("muted") : QStringLiteral("headerIcon");
}

QFont themeFont(FontStyle style, FontSize size)
{
    ensureLoaded();
    const Theme &t = theme();
    QFont font(style == FontStyle::Heading ? t.headingFamily : t.textFamily);
    const int points = size == FontSize::Small     ? t.small
                       : size == FontSize::Large   ? t.large
                       : size == FontSize::Display ? t.display
                                                   : t.normal;
    font.setPointSize(points);
    if (style == FontStyle::Heading) {
        // CSS weights to Qt's scale: 400 Normal, 500 Medium, 600 DemiBold, 700 Bold, 800 ExtraBold.
        const int w = t.headingWeight;
        font.setWeight(w >= 800 ? QFont::ExtraBold
                                : w >= 700 ? QFont::Bold
                                           : w >= 600 ? QFont::DemiBold : w >= 500 ? QFont::Medium : QFont::Normal);
    }
    return font;
}

QColor themeColor(const QString &name)
{
    ensureLoaded();
    const QColor c = theme().colors.value(name);
    if (!c.isValid()) {
        qWarning() << "Theme: no colour" << name;
        return QColor(Qt::black);
    }
    return c;
}

QList<QColor> chartColors()
{
    ensureLoaded();
    QList<QColor> colors = theme().chart;
    if (colors.isEmpty())
        colors << themeColor(QStringLiteral("primary"));
    return colors;
}

QIcon themeIcon(const QString &name, const QString &colorName)
{
    ensureLoaded();
    Theme &t = theme();
    const QString key = name + QLatin1Char('|') + colorName;
    auto it = t.icons.constFind(key);
    if (it != t.icons.constEnd())
        return it.value();
    const QByteArray svg = iconSvg(name, themeColor(colorName));
    QIcon icon;
    if (!svg.isEmpty()) {
        for (int size : {16, 20, 24, 32, 48})
            icon.addPixmap(renderSvg(svg, size, 1.0));
    }
    t.icons.insert(key, icon);
    return icon;
}

QPixmap themePixmap(const QString &name, int size, const QString &colorName)
{
    ensureLoaded();
    const QByteArray svg = iconSvg(name, themeColor(colorName));
    const qreal ratio = qApp ? qApp->devicePixelRatio() : 1.0;
    return svg.isEmpty() ? QPixmap() : renderSvg(svg, size, ratio);
}

QPixmap logoPixmap(int size)
{
    ensureLoaded();
    QFile file(QStringLiteral(":/icons/logo.svg"));
    if (!file.open(QIODevice::ReadOnly))
        return QPixmap();
    const qreal ratio = qApp ? qApp->devicePixelRatio() : 1.0;
    return renderSvg(file.readAll(), size, ratio);
}

QIcon appIcon()
{
    ensureLoaded();
    QFile file(QStringLiteral(":/icons/logo.svg"));
    if (!file.open(QIODevice::ReadOnly))
        return QIcon();
    const QByteArray svg = file.readAll();
    QIcon icon;
    for (int size : {16, 24, 32, 48, 64, 128, 256})
        icon.addPixmap(renderSvg(svg, size, 1.0));
    return icon;
}

QLabel *headingLabel(const QString &text, QWidget *parent)
{
    return makeLabel(text, parent, "heading", FontStyle::Heading, FontSize::Large);
}

QLabel *titleLabel(const QString &text, QWidget *parent)
{
    return makeLabel(text, parent, "title", FontStyle::Heading, FontSize::Normal);
}

QLabel *figureLabel(const QString &text, QWidget *parent)
{
    return makeLabel(text, parent, "figure", FontStyle::Heading, FontSize::Large);
}

QLabel *hintLabel(const QString &text, QWidget *parent)
{
    QLabel *label = makeLabel(text, parent, "hint", FontStyle::Text, FontSize::Small);
    label->setWordWrap(true);
    return label;
}

QLabel *plainLabel(const QString &text, QWidget *parent)
{
    return makeLabel(text, parent, nullptr, FontStyle::Text, FontSize::Normal);
}

QLabel *displayLabel(const QString &text, QWidget *parent)
{
    return makeLabel(text, parent, "display", FontStyle::Heading, FontSize::Display);
}

void addShadow(QWidget *card)
{
    ensureLoaded();
    auto *effect = new QGraphicsDropShadowEffect(card);
    effect->setBlurRadius(22);
    effect->setOffset(0, 3);
    effect->setColor(themeColor(QStringLiteral("shadow")));
    effect->setEnabled(theme().look == Look::Colourful);
    card->setGraphicsEffect(effect);
    card->setProperty("shadow", true);
}

QString buttonVariant(const QString &objectName)
{
    static const char *const danger[] = {"void", "delete", "remove", "reverse", "deactivate", "cancel", "writeOff",
                                          "discard", "erase"};
    static const char *const primary[] = {"new", "save", "add", "post", "activate", "signIn", "issue", "pay",
                                           "complete", "confirm", "create", "take", "apply", "unlock", "setUp",
                                           "finish", "receive", "record", "ok"};
    if (objectName == QLatin1String("savePdf") || objectName == QLatin1String("saveCsv"))
        return QString();
    for (const char *p : danger) {
        if (hasPrefix(objectName, p))
            return QStringLiteral("danger");
    }
    for (const char *p : primary) {
        if (hasPrefix(objectName, p))
            return QStringLiteral("primary");
    }
    return QString();
}

void applyButtonVariant(QPushButton *button)
{
    if (button->property("variantByHand").toBool())
        return;
    const QString variant = buttonVariant(button->objectName());
    if (button->property("variant").toString() != variant) {
        button->setProperty("variant", variant);
        repolish(button);
    }
}

void repolish(QWidget *widget)
{
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

void setStyleProperty(QWidget *widget, const char *name, const QString &value)
{
    if (widget->property(name).toString() == value)
        return;
    widget->setProperty(name, value);
    if (qstrcmp(name, "variant") == 0)
        widget->setProperty("variantByHand", true);
    repolish(widget);
}

} // namespace ui
} // namespace sm

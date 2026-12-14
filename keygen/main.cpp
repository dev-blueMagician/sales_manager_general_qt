#include "keygencli.h"
#include "keygenwindow.h"
#include "texts.h"

#include <QApplication>
#include <QCoreApplication>
#include <QStyleFactory>

int main(int argc, char *argv[])
{
    if (argc > 1) {
        QCoreApplication app(argc, argv);
        sm::Texts::load();
        QStringList arguments = app.arguments();
        arguments.removeFirst();
        return sm::runKeygenCommand(arguments);
    }
    QApplication app(argc, argv);
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    sm::Texts::load();
    sm::KeygenWindow window;
    window.show();
    return app.exec();
}

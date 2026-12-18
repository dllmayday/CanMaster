#include <QApplication>
#include <QStyleFactory>

#include "app/MainWindow.h"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("CanMaster"));
    QApplication::setOrganizationName(QStringLiteral("VirtualCanBus"));
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    MainWindow window;
    window.show();
    return app.exec();
}

#include <QApplication>

#include "app/MainWindow.h"
#include "app/UiTheme.h"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("CanMaster"));
    QApplication::setOrganizationName(QStringLiteral("VirtualCanBus"));

    UiTheme::apply(app);

    MainWindow window;
    window.show();
    return app.exec();
}

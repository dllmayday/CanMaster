#include <QApplication>
#include <QIcon>

#include "app/MainWindow.h"
#include "app/UiTheme.h"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("CanMaster"));
    QApplication::setOrganizationName(QStringLiteral("LAS"));
    app.setWindowIcon(QIcon(QStringLiteral(":/canmaster/logo.ico")));

    UiTheme::apply(app);

    MainWindow window;
    window.show();
    return app.exec();
}

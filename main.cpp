#include "weglvideowidget.h"
#include "wemainwindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    WeGLVideoWidget::configureGraphics();
    QApplication application(argc, argv);
    WeMainWindow mainWindow;
    mainWindow.show();
    if (application.arguments().size() > 1)
        mainWindow.openMediaWithPath(application.arguments().at(1));
    return QApplication::exec();
}

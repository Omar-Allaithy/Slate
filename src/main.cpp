#include "ui.h"

#include <QApplication>
#include <QFileInfo>
#include <QIcon>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Slate");
    app.setApplicationVersion(SLATE_VERSION);
    app.setDesktopFileName("slate-whiteboard");

    const QString iconPath = "/usr/share/icons/hicolor/scalable/apps/slate-whiteboard.svg";
    if (QFileInfo::exists(iconPath)) {
        app.setWindowIcon(QIcon(iconPath));
    }

    slate::SlateMainWindow win;
    win.show();
    return app.exec();
}

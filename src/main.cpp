#include "ui.h"

#include <QApplication>
#include <QFileInfo>
#include <QIcon>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Slate");
    app.setApplicationVersion(SLATE_VERSION);
    app.setDesktopFileName("slate-whiteboard");

    QIcon appIcon(":/icons/slate-whiteboard.svg");
    if (appIcon.isNull()) {
        const QString iconPath = "/usr/share/icons/hicolor/scalable/apps/slate-whiteboard.svg";
        if (QFileInfo::exists(iconPath)) appIcon = QIcon(iconPath);
    }
    if (!appIcon.isNull()) {
        app.setWindowIcon(appIcon);
    }

    slate::SlateMainWindow win;
    win.show();

    const QStringList args = app.arguments();
    if (args.size() > 1 && QFileInfo::exists(args[1])) {
        win.openFile(args[1]);
    }
    return app.exec();
}

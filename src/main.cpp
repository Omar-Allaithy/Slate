#include "ui.h"

#include <QApplication>
#include <QFileInfo>
#include <QIcon>
#include <QTimer>
#include <cstdio>
#ifdef __GLIBC__
#include <malloc.h>
#endif

int main(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        if (a == "--version" || a == "-v") {
            std::printf("Slate %s\n", SLATE_VERSION);
            return 0;
        }
        if (a == "--help" || a == "-h") {
            std::printf("Slate %s - Native C++20/Qt6 infinite whiteboard and PDF annotator\n"
                        "Usage: slate [file.slate|file.pdf]\n",
                        SLATE_VERSION);
            return 0;
        }
    }
#ifdef __GLIBC__
    mallopt(M_ARENA_MAX, 2);
    mallopt(M_TRIM_THRESHOLD, 128 * 1024);
#endif
    QCoreApplication::setAttribute(Qt::AA_CompressHighFrequencyEvents, false);
    QCoreApplication::setAttribute(Qt::AA_CompressTabletEvents, false);
    QApplication app(argc, argv);
    QApplication::setEffectEnabled(Qt::UI_AnimateMenu, false);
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
    if (win.prefs.value("start_maximized", true).toBool()) {
        QTimer::singleShot(0, &win, &QWidget::showMaximized);
    }

    const QStringList args = app.arguments();
    if (args.size() > 1 && QFileInfo::exists(args[1])) {
        win.openFile(args[1]);
    }
    return app.exec();
}

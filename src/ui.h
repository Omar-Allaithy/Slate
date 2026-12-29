#pragma once

#include "canvas.h"
#include "tablet_detector.h"
#include "theme.h"

#include <QMainWindow>
#include <QMap>
#include <QVariantMap>

class QLabel;
class QPropertyAnimation;
class QPushButton;
class QScrollBar;
class QShortcut;
class QSlider;
class QToolButton;

namespace slate {

class FloatingCard : public QWidget {
    Q_OBJECT
public:
    explicit FloatingCard(const ThemePalette& theme, double radius = 16.0, QWidget* parent = nullptr);
    void setTheme(const ThemePalette& theme);
    ThemePalette theme() const { return theme_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemePalette theme_;
    double radius_;
};

class SlateMainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit SlateMainWindow(QWidget* parent = nullptr);

    SlateCanvas* canvas = nullptr;
    QVariantMap prefs;
    ThemePalette theme;

    void selectTool(const QString& key, bool openDrawerIfSame = true);
    void openDrawer();
    void closeDrawer();
    void toggleBgPopover();
    void toggleTheme();
    void setZenMode(bool enabled);
    void openSettings();
    void openFile(const QString& path);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    void loadPrefs();
    void savePrefs();
    void applyTheme(bool updateCanvasBg = false);
    void applyDocDefaultsToCanvas();
    void relayout();
    void buildTopBars();
    void buildToolBar();
    void buildDrawer();
    void populateDrawer();
    void buildBgPopover();
    void rebuildBgPopoverContent();
    void buildImageBar();
    void rebuildImageBar();
    void buildZoomBar();
    void buildProgressPill();
    void showMenu();
    void syncToolButtons();
    void syncScrollBar();
    void selectPaletteColorIndex(int idx);
    void cycleToolColor();
    void updatePageHud(int cur, int total);
    void syncTabletWatcher();
    void executeTabletAction(const QString& actionKey, bool isToolToggle = false);

    // Actions
    void actionNewBoard();
    void actionOpenBoard();
    void actionSaveBoard(bool saveAs = false);
    void actionImportPdf();
    void actionInsertImage();
    void actionExportPdf();
    void actionExportPng();
    void actionExportSvg();
    void actionRemovePdf();
    bool maybeSaveChanges();
    void markDirty(bool dirty);

    QString currentFilePath_;
    bool isDirty_ = false;
    bool zenMode_ = false;
    bool drawerOpen_ = false;
    bool bgPopoverOpen_ = false;
    QString tempToolHighlight_;

    FloatingCard* leftPill_ = nullptr;
    FloatingCard* toolDock_ = nullptr;
    FloatingCard* rightPill_ = nullptr;
    FloatingCard* drawer_ = nullptr;
    FloatingCard* bgPopover_ = nullptr;
    FloatingCard* imageBar_ = nullptr;
    FloatingCard* zoomPill_ = nullptr;
    FloatingCard* progressPill_ = nullptr;
    QLabel* progressLbl_ = nullptr;
    QScrollBar* vScroll_ = nullptr;
    QLabel* zoomLbl_ = nullptr;
    QWidget* pageSep_ = nullptr;
    QToolButton* pagePrevBtn_ = nullptr;
    QLabel* pageHudLbl_ = nullptr;
    QToolButton* pageNextBtn_ = nullptr;
    QSlider* imgOpacitySlider_ = nullptr;
    QLabel* imgOpacityLbl_ = nullptr;
    QToolButton* themeBtn_ = nullptr;
    QToolButton* bgBtn_ = nullptr;
    QPropertyAnimation* drawerAnim_ = nullptr;
    QMap<QString, QToolButton*> toolButtons_;
    QVector<QShortcut*> canvasShortcuts_;
    TabletPadWatcher* padWatcher_ = nullptr;
    QString preToggleTool_ = "pen";
    bool syncingScroll_ = false;
};

}  // namespace slate

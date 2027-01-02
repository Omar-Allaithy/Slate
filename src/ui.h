#pragma once

#include "canvas.h"
#include "tablet_detector.h"
#include "theme.h"

#include <QCache>
#include <QHash>
#include <QIcon>
#include <QMainWindow>
#include <QMap>
#include <QTimer>
#include <QVariantMap>

class QBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPdfBookmarkModel;
class QPdfSearchModel;
class QPropertyAnimation;
class QPushButton;
class QScrollBar;
class QShortcut;
class QSlider;
class QStackedWidget;
class QTabBar;
class QToolButton;
class QTreeView;

namespace slate {

class SlateTitleBar : public QWidget {
    Q_OBJECT
public:
    explicit SlateTitleBar(const ThemePalette& theme, QWidget* parent = nullptr);
    void setTheme(const ThemePalette& theme);
    ThemePalette theme() const { return theme_; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    ThemePalette theme_;
    QPointF pressPos_;
    bool dragStarted_ = false;
};

struct SlateTabDoc {
    BoardState state;
    SlateCanvas::TabUndoState history;
    QString filePath;
    QString title = "Untitled 1";
    bool dirty = false;
    int currentPageIdx = 0;
};

class FloatingCard : public QWidget {
    Q_OBJECT
public:
    explicit FloatingCard(const ThemePalette& theme, double radius = 16.0, QWidget* parent = nullptr);
    void setTheme(const ThemePalette& theme);
    void setRadius(double r) { radius_ = r; update(); }
    void setSecondaryRibbon(bool on) { secondaryRibbon_ = on; update(); }
    ThemePalette theme() const { return theme_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    ThemePalette theme_;
    double radius_;
    bool secondaryRibbon_ = false;
};

class SlateMainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit SlateMainWindow(QWidget* parent = nullptr);
    ~SlateMainWindow() override;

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
    void togglePdfSidebar(int tabIdx = -1);
    bool isPdfSidebarVisible() const;
    void toggleFullscreen();
    void runAutoSaveTick();
    void activateFavoriteSlot(int idx);
    void pinCurrentToolAsFavorite();
    void cycleFavorites();
    int tabCount() const { return static_cast<int>(tabs_.size()); }
    int activeTabIndex() const { return activeTabIdx_; }
    int addNewTab(bool switchTo = true);
    bool switchToTab(int idx);
    bool closeTab(int idx);
    bool sendPdfPagesToTab(const QVector<int>& pageItemIndices, int targetTabIdx = -1);
    bool sendPngToTab(const QByteArray& pngBytes, const QSizeF& worldSize, int targetTabIdx = -1);
    QDialog* createExportOptionsDialog(SlateExportOptions::Format fmt, SlateExportOptions* optsTarget);
    bool promptExportOptions(SlateExportOptions::Format fmt, SlateExportOptions& optsOut);

protected:
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    void finishExitFullscreenRestore();
    void buildTitleBar(QWidget* shellParent);
    void syncTitleBarControls();
    void showTabsPopupMenu(QWidget* anchor);
    int titleBarTopOffset() const;
    Qt::Edges resizeEdgesAt(const QPoint& winPos) const;
    void loadPrefs();
    void savePrefs();
    void applyTheme(bool updateCanvasBg = false);
    void applyDocDefaultsToCanvas();
    void relayout();
    void buildTopBars();
    void buildToolBar();
    void syncToolBarOrientation();
    bool isToolPropsPinned() const;
    QString resolvedMainToolbarPos() const;
    QString resolvedToolPropsPos() const;
    void buildDrawer();
    void populateDrawer();
    void buildBgPopover();
    void rebuildBgPopoverContent();
    void buildImageBar();
    void rebuildImageBar();
    void buildZoomBar();
    void buildProgressPill();
    void buildFavoritesBar();
    void rebuildFavoritesBar();
    void buildDocTabBar();
    void rebuildDocTabBar();
    void saveActiveTabSnapshot();
    void loadTabIntoCanvas(int idx);
    QString deriveTabTitle(const SlateTabDoc& tab, int index) const;
    void buildSnipBar();
    void rebuildSnipBar();
    QVector<int> selectedPdfPageItemIndices() const;
    void promptSendPdfPages(const QVector<int>& pageIndices);
    void buildPdfSidebar();
    void updatePdfThumbGrid();
    void setPdfSidebarTab(int tabIdx);
    void syncPdfSidebarVisibility();
    void syncPdfModels(bool attach);
    void rebuildPdfThumbnails();
    std::pair<int, int> visibleThumbRowRange(int total) const;
    void queueVisibleThumbnails();
    void processNextThumbnailBatch();
    void syncPdfThumbSelection(int cur);
    const QIcon& pdfPlaceholderIcon();
    void ensurePdfOutlineModel();
    void ensurePdfSearchModel();
    void refreshPdfSearchResults(bool jumpToActive = false);
    void stepPdfSearchMatch(int delta);
    QString recoveryFilePath() const;
    void clearRecoveryFile() const;
    void addRecentFile(const QString& path);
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
    bool firstShowPending_ = true;
    bool wasMaximizedBeforeFs_ = true;
    bool pendingExitFullscreenRestore_ = false;
    QRect normalGeomBeforeFs_{80, 60, 1320, 820};
    QString tempToolHighlight_;

    FloatingCard* leftPill_ = nullptr;
    FloatingCard* toolDock_ = nullptr;
    FloatingCard* rightPill_ = nullptr;
    FloatingCard* drawer_ = nullptr;
    FloatingCard* bgPopover_ = nullptr;
    FloatingCard* imageBar_ = nullptr;
    FloatingCard* zoomPill_ = nullptr;
    FloatingCard* favoritesBar_ = nullptr;
    SlateTitleBar* titleBar_ = nullptr;
    QLabel* titleIconLbl_ = nullptr;
    QLabel* titleCaptionLbl_ = nullptr;
    QToolButton* titleNewTabBtn_ = nullptr;
    QToolButton* titleMinBtn_ = nullptr;
    QToolButton* titleMaxBtn_ = nullptr;
    QToolButton* titleCloseBtn_ = nullptr;
    QWidget* docTabBar_ = nullptr;
    FloatingCard* snipBar_ = nullptr;
    bool resizeEdgeCursorActive_ = false;
    FloatingCard* progressPill_ = nullptr;
    FloatingCard* backToPdfPill_ = nullptr;
    QPushButton* backToPdfBtn_ = nullptr;
    FloatingCard* pdfSidebar_ = nullptr;
    QPropertyAnimation* pdfSidebarAnim_ = nullptr;
    QPropertyAnimation* bgPopoverAnim_ = nullptr;
    int activeFavIdx_ = -1;
    QVector<SlateTabDoc> tabs_;
    int activeTabIdx_ = 0;
    QByteArray pendingSnipPng_;
    QSizeF pendingSnipWorldSize_;
    QPushButton* thumbSendBtn_ = nullptr;
    QLabel* progressLbl_ = nullptr;
    QScrollBar* vScroll_ = nullptr;
    QLabel* zoomLbl_ = nullptr;
    QWidget* leftPdfSep_ = nullptr;
    QToolButton* pdfBtn_ = nullptr;
    QWidget* leftTabSep_ = nullptr;
    QToolButton* tabsFsBtn_ = nullptr;
    QWidget* pageSep_ = nullptr;
    QToolButton* pagePrevBtn_ = nullptr;
    QLabel* pageHudLbl_ = nullptr;
    QToolButton* pageNextBtn_ = nullptr;
    QSlider* imgOpacitySlider_ = nullptr;
    QLabel* imgOpacityLbl_ = nullptr;
    QToolButton* themeBtn_ = nullptr;
    QToolButton* bgBtn_ = nullptr;
    QPropertyAnimation* drawerAnim_ = nullptr;
    QBoxLayout* toolDockLay_ = nullptr;
    QVector<QWidget*> toolDockSeps_;
    QMap<QString, QToolButton*> toolButtons_;
    QVector<QShortcut*> canvasShortcuts_;
    TabletPadWatcher* padWatcher_ = nullptr;
    QString preToggleTool_ = "pen";
    bool syncingScroll_ = false;

    // PDF Navigator Sidebar (Thumbnails, Outline, Search) + Auto-Save
    bool pdfSidebarOpen_ = false;
    int pdfSidebarTab_ = 0;
    bool syncingPdfSidebar_ = false;
    bool restoringTab_ = false;
    QToolButton* pdfTabBtns_[3] = {nullptr, nullptr, nullptr};
    QStackedWidget* pdfStack_ = nullptr;
    QListWidget* pdfThumbList_ = nullptr;
    QCache<int, QIcon> pdfThumbCache_{64};
    QIcon pdfPlaceholderIcon_;
    QVector<int> pendingThumbPages_;
    QTimer pdfThumbTimer_;
    QPdfBookmarkModel* pdfBookmarkModel_ = nullptr;
    QTreeView* pdfOutlineTree_ = nullptr;
    QLabel* pdfOutlineEmptyLbl_ = nullptr;
    QPdfSearchModel* pdfSearchModel_ = nullptr;
    QLineEdit* pdfSearchEdit_ = nullptr;
    QLabel* pdfSearchStatusLbl_ = nullptr;
    QListWidget* pdfSearchList_ = nullptr;
    int activeSearchIdx_ = -1;
    bool searchRefreshQueued_ = false;
    QTimer autoSaveTimer_;
};

}  // namespace slate

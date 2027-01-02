#pragma once

#include "models.h"
#include "theme.h"

#include <QCache>
#include <QColor>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QList>
#include <QPdfLink>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVector>
#include <QWidget>
#include <atomic>
#include <memory>

class QBuffer;
class QPdfDocument;
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
class QPdfLinkModel;
#endif
class QTextEdit;
class QVariantAnimation;

namespace slate {

struct TrailPoint {
    QPointF pos;
    qint64 timeMs = 0;
    bool breakBefore = false;
};

class SlateCanvas : public QWidget {
    Q_OBJECT

public:
    explicit SlateCanvas(const ThemePalette& theme, QWidget* parent = nullptr);
    ~SlateCanvas() override;

    void setTheme(const ThemePalette& theme, bool updateBg = false);
    ThemePalette theme() const { return theme_; }

    // Camera
    QPointF worldToScreen(const QPointF& w) const;
    QPointF screenToWorld(const QPointF& s) const;
    QRectF visibleWorldRect() const;
    void setZoom(double newZoom, const QPointF* anchorScreen = nullptr);
    void resetView();
    void updateToolCursor(bool force = false);
    void setTemporaryTool(const QString& tempKey);
    void markCursorDirty() { cursorDirty_ = true; }

    // Document & layout
    bool isPagedMode() const { return layoutMode == "continuous" || layoutMode == "fixed"; }
    bool hasPdf() const { return !lockedIds.isEmpty(); }
    void removePdf();
    QVector<std::shared_ptr<BoardItem>> pdfPageItems() const;
    void insertBlankPdfPageAfter(int idx);
    bool deletePdfPage(int idx);
    bool movePdfPage(int idx, int delta);
    QVector<QRectF> getPageRects() const;
    void addPage();
    void removeLastPage();
    void jumpToPage(int idx);
    void scrollBy(double dxScreen, double dyScreen);
    double idealViewCenterX() const;
    void setContentLeftInset(double insetPx, bool animate = true);
    bool isPdfOffCenter() const;
    void returnToPdfAtCurrentY(bool animate = true);
    void clampPdfOnlyPanOffset();
    void cancelCameraAnimation();

    // Editing & undo
    void pushUndo();
    void undo();
    void redo();
    void clearBoard();
    void resetForNewBoard();
    void releaseMemory();
    void deleteSelected();
    void selectAll();
    void clearSelection();
    void cancelActiveOrSelection();
    bool isEditingInline() const { return inlineEditor_ != nullptr; }
    void copySelected();
    bool hasInternalClipboard() const { return !clipboardItems_.isEmpty(); }
    void pasteClipboard();
    void duplicateSelected();
    void recolorSelected(const QString& colorHex);
    void rotateSelectedBy(double deltaDeg);
    void bringSelectedToFront();
    void sendSelectedToBack();
    void setSelectedImageOpacity(double opacity);
    double selectedImageOpacity() const;
    std::shared_ptr<BoardItem> singleSelectedImage() const;
    bool isImageCropActive() const { return cropActive_; }
    void startImageCrop();
    bool applyImageCrop();
    void cancelImageCrop();

    // Insert / Import / Export / Snip
    void insertImageBytes(const QByteArray& bytes, const QString& label = "Image");
    void insertImageFile(const QString& path);
    QByteArray renderWorldRegionToPng(const QRectF& worldRect, double scale = 2.0, bool includeBackground = true) const;
    QByteArray renderPdfPageItemToPng(int pageItemIdx, double scale = 1.75) const;
    bool importPdfNative(const QString& path, QString* errOut = nullptr);
    void importPdfAsync(const QString& path);
    void cancelAsyncTask();
    bool hasLivePdfDoc() const;
    QPdfDocument* pdfDocument() const { return pdfDoc_.get(); }
    void jumpToPdfLocation(int pdfPageIdx, const QPointF& ptLocation = QPointF());
    void setPdfSearchHighlights(int activePdfPage, const QRectF& activeRect,
                                const QHash<int, QList<QRectF>>& matchesByPage);
    void clearPdfSearchHighlights();
    bool followPdfLinkAtWorldPos(const QPointF& worldPos);
    bool hasPendingEditActivity() const {
        return activeStroke_ != nullptr || activeShape_ != nullptr || eraseInProgress_ || spacingActive_ || inlineEditor_ != nullptr;
    }
    QByteArray pdfBytes() const { return pdfBytes_; }
    bool exportPdf(const QString& path, QString* errOut = nullptr, const SlateExportOptions& opts = SlateExportOptions{});
    bool exportPng(const QString& path, QString* errOut = nullptr, const SlateExportOptions& opts = SlateExportOptions{});
    QImage renderExportPreview(const SlateExportOptions& opts, const QSize& maxPxSize,
                               int pageIdx = -1, QString* captionOut = nullptr,
                               int* pageCountOut = nullptr) const;

    struct UndoSnapshot {
        QVector<std::shared_ptr<BoardItem>> items;
        QSet<QString> lockedIds;
        QVector<double> pageOffsets;
        int pageCount = 1;
        int currentPageIdx = 0;
        QString layoutMode = "infinite";
    };

    struct TabUndoState {
        QVector<UndoSnapshot> undoStack;
        QVector<UndoSnapshot> redoStack;
    };

    // Serialization & tab state swapping
    BoardState snapshotState(bool includePdfBytes = true) const;
    void restoreState(const BoardState& state);
    TabUndoState snapshotUndoRedo() const;
    void restoreTabState(const BoardState& state, int restorePageIdx, const TabUndoState& hist);

    // Public state (mirrors Python SlateCanvas cleanly)
    QVector<std::shared_ptr<BoardItem>> items;
    QSet<QString> selectedIds;
    QSet<QString> lockedIds;
    QVector<double> pageOffsets;
    QString sourcePdfPath;
    int currentPageIdx = 0;

    QPointF offset{0.0, 0.0};
    double zoom = 1.0;

    QColor bgColor;
    QString bgPattern = "dots";
    QColor patternColor;
    int gridSpacing = 32;
    double gridOpacity = 0.22;

    QString mode = "board";           // board | pdf
    QString layoutMode = "infinite";  // infinite | continuous | fixed
    QString pageSize = "A4";
    QString pageOrientation = "portrait";
    int pageCount = 1;
    bool showPageBorders = true;
    bool allowPdfOnlyPanX = false;
    double contentLeftInset = 0.0;

    // Independent tool state
    QString tool = "pen";
    QString penKind = "pen";            // pen | highlighter
    QString lastInkPenKind = "pen";     // last non-highlighter pen kind
    QString shapeType = "rect";         // rect | ellipse | triangle | diamond | line | arrow | coord2d | coord3d
    QString selectMode = "rect";        // rect | lasso
    QString cursorStyle = "crosshair";  // crosshair | dot | ring | system
    QString strokeColor = "#F8FAFC";
    QString fillColor;
    double strokeWidth = 3.5;
    double strokeOpacity = 1.0;
    QString strokeStyle = "solid";
    QString highlighterColor = "#FDE047";
    double highlighterWidth = 36.0;
    double highlighterOpacity = 0.36;
    QString eraserMode = "whole";  // whole | partial
    double eraserRadius = 24.0;
    bool pressureSensitivity = true;
    bool tiltSensitivity = true;
    bool smoothInk = true;
    double strokeStabilizer = 0.0;  // 0.0..1.0 isotropic 2D One-Euro stabilization
    double pressureGamma = 1.0;      // <1.0 soft, 1.0 balanced, >1.0 firm
    bool inkPrediction = true;       // velocity lookahead tail while drawing
    bool shapeSnap = true;
    bool highlighterSnap = true;
    int laserFadeMs = 650;
    bool eraserFadePreview = true;
    bool autoSelectImage = true;
    bool tabletOverrideEnabled = true;
    bool rubberIsPenBtn2 = false;
    QStringList penBtnActions{"eraser", "pan", "undo"};
    QStringList penBtnModes{"hold", "hold", "hold"};
    QStringList penBtnActivations{"nib", "hover", "nib"};
    int noteColorIdx = 0;
    int noteFontSize = 15;
    int textSize = 22;
    bool textBold = false;
    QString textFont;

    // Static geometric recognizer (exposed for unit testing)
    static bool detectSnappedShape(const BoardItem& stroke, BoardItem& outShape);

signals:
    void zoomChanged(double zoom);
    void selectionChanged(int count);
    void boardModified();
    void canvasClicked();
    void temporaryToolChanged(const QString& tempKey);
    void tabletActionTriggered(const QString& actionKey, bool isToolToggle);
    void pdfDocumentAboutToClear();
    void pdfDocumentChanged();
    void pdfPagesChanged(int currentIdx, int totalPages);
    void scrollChanged();
    void imageInserted();
    void importProgress(int current, int total);
    void asyncTaskStarted(const QString& label);
    void asyncTaskFinished(bool ok, const QString& message);
    void inlineEditActive(bool active);
    void regionSnipped(const QByteArray& pngBytes, const QSizeF& worldSize);
    void imageCropModeChanged(bool active);

protected:
    void paintEvent(QPaintEvent* event) override;
    bool event(QEvent* event) override;
    void tabletEvent(QTabletEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* obj, QEvent* event) override;

private:
    enum class ResizeCorner { None, TopLeft, TopRight, BottomLeft, BottomRight, Top, Bottom, Left, Right, Rotate };

    void paintPatternInWorldRect(QPainter& p, const QRectF& rect, bool isPageSheet = false) const;
    void paintPatternWithConfig(QPainter& p, const QRectF& rect, const QString& pat,
                                const QColor& bg, int spacing, double op, bool isPageSheet,
                                const QColor& patColor = QColor()) const;
    void paintItem(QPainter& p, const BoardItem& it, bool isPreview = false, bool forExport = false) const;
    const QImage& resolveItemImage(const BoardItem& it, bool forExport) const;
    void loadPdfDocFromBytes(const QByteArray& bytes);
    void loadPdfDocFromFile(const QString& filePath);
    void clearPdfDoc(bool emitChanged = true);
    QPdfLink pdfLinkAtWorldPos(const QPointF& worldPos) const;
    bool activatePdfLink(const QPdfLink& link);
    void paintPdfSearchHighlights(QPainter& p, const QRectF& cullRect) const;
    void paintLayerOrderedItems(QPainter& p, const QVector<int>& indices, const QRectF& cullRect, bool forExport,
                                const QSet<QString>* skipIds = nullptr) const;
    void paintLayerOrderedState(QPainter& p, const BoardState& st, const QRectF& cullRect, bool forExport) const;
    void rebuildPageOffsets();
    void detachLockedItems();
    void markSpatialDirty() const { spatialDirty_ = true; invalidateStaticCache(); }
    void invalidateStaticCache() const;
    void beginCameraMotion();
    void endCameraMotion();
    void paintStaticScene(QPainter& p, const QSet<QString>* skipIds = nullptr) const;
    void applyCanvasWorldTransform(QPainter& p, bool withPageClip) const;
    void resetInkFilter(const QPointF& worldPos, double pressure, double tilt);
    StrokePoint filterInkSample(const QPointF& rawWorld, double rawPressure, double rawTilt);
    void updateInkPrediction();
    void ensureSpatialIndex() const;
    QVector<int> querySpatialIndices(const QRectF& worldRect) const;
    void paintStroke(QPainter& p, const BoardItem& it, double alphaMul = 1.0) const;
    void paintShape(QPainter& p, const BoardItem& it, double alphaMul = 1.0) const;
    void paintNote(QPainter& p, const BoardItem& it, double alphaMul = 1.0) const;
    void paintText(QPainter& p, const BoardItem& it, double alphaMul = 1.0) const;
    void paintTaperedTrail(QPainter& p, const QVector<TrailPoint>& trail, const QColor& baseColor,
                           double maxWidth, qint64 lifeMs, bool glow) const;
    void paintSelectionOverlay(QPainter& p) const;

    QRectF selectedBounds() const;
    std::shared_ptr<BoardItem> hitTest(const QPointF& worldPos, bool allowLocked = false) const;
    ResizeCorner hitTestSelectionHandle(const QPointF& screenPos) const;
    bool strokeHitsEraser(const BoardItem& it, const QPointF& worldPos, double radius) const;
    void applyEraserAt(const QPointF& worldPos);
    void applyPartialEraserAt(const QPointF& worldPos);
    void trySnapActiveStroke();
    void finishErase();
    void maybeExpandContinuousPages(double worldY);
    void updateCurrentPageFromScroll();
    QString effectiveTool() const;
    void handlePress(const QPointF& screenPos, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods, double pressure, bool isEraserTip, double tilt = 0.0);
    void handleMove(const QPointF& screenPos, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods, double pressure, bool isEraserTip, double tilt = 0.0);
    void handleRelease(const QPointF& screenPos);
    void startInlineEdit(const std::shared_ptr<BoardItem>& item, bool isNew = false);
    void commitInlineEdit(bool cancel = false);
    void syncInlineEditorGeometry();
    std::shared_ptr<BoardItem> activeCropImage() const;
    QPointF worldToCropUV(const BoardItem& img, const QPointF& worldPos) const;
    QPointF cropUVToScreen(const BoardItem& img, const QPointF& uv) const;
    ResizeCorner hitTestCropHandle(const QPointF& screenPos, bool* insideBodyOut = nullptr) const;
    void paintCropOverlay(QPainter& p) const;

    struct ResizeTarget {
        std::shared_ptr<BoardItem> live;
        std::shared_ptr<BoardItem> orig;
    };

    UndoSnapshot makeSnapshot() const;
    void applySnapshot(const UndoSnapshot& snap);
    void renderSceneForPdf(QPainter& p, const QRectF& worldRect, const BoardState& st,
                           bool drawBackground, bool drawPattern, bool isPageSheet) const;

    ThemePalette theme_;
    QVector<UndoSnapshot> undoStack_;
    QVector<UndoSnapshot> redoStack_;

    std::shared_ptr<BoardItem> activeStroke_;
    std::shared_ptr<BoardItem> activeShape_;

    struct OneEuroAxis {
        bool init = false;
        double xPrev = 0.0;
        double dxPrev = 0.0;
        void reset() { init = false; xPrev = 0.0; dxPrev = 0.0; }
        double filter(double x, double dt, double minCutoff, double beta, double dCutoff = 1.0) {
            if (!init) { init = true; xPrev = x; dxPrev = 0.0; return x; }
            const double clampedDt = std::clamp(dt, 0.004, 0.08);
            auto alpha = [](double t, double cutoff) {
                const double tau = 1.0 / (2.0 * 3.14159265358979323846 * std::max(0.1, cutoff));
                return 1.0 / (1.0 + tau / t);
            };
            const double dx = (x - xPrev) / clampedDt;
            const double edx = dxPrev + alpha(clampedDt, dCutoff) * (dx - dxPrev);
            dxPrev = edx;
            const double cutoff = minCutoff + beta * std::abs(edx);
            const double a = alpha(clampedDt, cutoff);
            xPrev = xPrev + a * (x - xPrev);
            return xPrev;
        }
    };
    struct OneEuroPoint2D {
        bool init = false;
        double xPrev = 0.0, yPrev = 0.0;
        double dxPrev = 0.0, dyPrev = 0.0;
        void reset() { init = false; xPrev = 0.0; yPrev = 0.0; dxPrev = 0.0; dyPrev = 0.0; }
        QPointF filter(const QPointF& pt, double dt, double minCutoff, double beta, double dCutoff = 1.0) {
            if (!init) {
                init = true;
                xPrev = pt.x(); yPrev = pt.y();
                dxPrev = 0.0; dyPrev = 0.0;
                return pt;
            }
            const double clampedDt = std::clamp(dt, 0.004, 0.08);
            auto alpha = [](double t, double cutoff) {
                const double tau = 1.0 / (2.0 * 3.14159265358979323846 * std::max(0.1, cutoff));
                return 1.0 / (1.0 + tau / t);
            };
            const double da = alpha(clampedDt, dCutoff);
            const double vx = (pt.x() - xPrev) / clampedDt;
            const double vy = (pt.y() - yPrev) / clampedDt;
            dxPrev = dxPrev + da * (vx - dxPrev);
            dyPrev = dyPrev + da * (vy - dyPrev);
            const double speed = std::hypot(dxPrev, dyPrev);
            const double a = alpha(clampedDt, minCutoff + beta * speed);
            xPrev = xPrev + a * (pt.x() - xPrev);
            yPrev = yPrev + a * (pt.y() - yPrev);
            return QPointF(xPrev, yPrev);
        }
    };
    OneEuroPoint2D filterPos2D_;
    OneEuroAxis filterPressure_, filterTilt_;
    qint64 filterLastMs_ = 0;
    QPointF prevFilteredWorld_;
    QPointF strokeVelWorldPerMs_;
    bool hasPredictedTip_ = false;
    StrokePoint predictedTip_;
    QRect activeStrokePrevDirtyRect_;

    mutable QPixmap staticSceneCache_;
    mutable int cachedSceneItems_ = -1;
    mutable QPointF cachedSceneOffset_;
    mutable double cachedSceneZoom_ = 0.0;
    mutable QColor cachedSceneBg_;
    mutable QString cachedScenePat_;
    mutable QString cachedSceneLayout_;
    mutable int cachedScenePages_ = -1;

    mutable QPixmap motionCache_;
    mutable QPixmap dragBackdropCache_;
    mutable QSet<QString> dragCacheIds_;
    mutable QPointF motionCacheOffset_;
    mutable double motionCacheZoom_ = 0.0;
    mutable int motionCacheItems_ = -1;
    mutable QColor motionCacheBg_;
    mutable QString motionCachePat_;
    mutable QString motionCacheLayout_;
    mutable int motionCachePages_ = -1;
    bool motionActive_ = false;
    QTimer motionSettleTimer_;
    qint64 lastZoomEventMs_ = -1000;
    QSet<QString> erasePendingIds_;
    bool eraseInProgress_ = false;
    bool eraseUndoPushed_ = false;
    QPointF eraseLastWorld_;

    bool panning_ = false;
    bool spaceHeld_ = false;
    QPointF panLastScreen_;

    bool draggingSelection_ = false;
    QPointF dragLastWorld_;
    bool dragUndoPushed_ = false;

    bool marqueeActive_ = false;
    QPointF marqueeStart_;
    QPointF marqueeEnd_;
    QPolygonF lassoPoints_;
    QVector<std::shared_ptr<BoardItem>> clipboardItems_;
    int pasteCount_ = 0;

    bool resizingSelection_ = false;
    ResizeCorner resizeCorner_ = ResizeCorner::None;
    QRectF resizeStartRect_;
    QVector<ResizeTarget> resizeStartItems_;
    bool resizeUndoPushed_ = false;
    QPointF rotatePivot_;
    double rotateStartAngleDeg_ = 0.0;
    double rotateCurrentDeltaDeg_ = 0.0;

    bool snipActive_ = false;
    QPointF snipStartScreen_;
    QPointF snipEndScreen_;

    bool cropActive_ = false;
    QString cropItemId_;
    QRectF cropNormRect_{0.0, 0.0, 1.0, 1.0};
    ResizeCorner cropDragHandle_ = ResizeCorner::None;
    bool cropDraggingInside_ = false;
    QPointF cropDragStartUV_;
    QRectF cropStartNormRect_;

    bool spacingActive_ = false;
    double spacerAnchorY_ = 0.0;
    double spacerDeltaY_ = 0.0;
    bool spacerUndoPushed_ = false;
    QVector<ResizeTarget> spacerDragTargets_;

    QTextEdit* inlineEditor_ = nullptr;
    std::shared_ptr<BoardItem> editingItem_;
    bool editingIsNew_ = false;

    // Phase B engine state: PDF LRU cache, spatial grid, One-Euro ink filter, async task flag
    QByteArray pdfBytes_;
    std::unique_ptr<QPdfDocument> pdfDoc_;
    std::unique_ptr<QBuffer> pdfDocBuffer_;
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    mutable std::unique_ptr<QPdfLinkModel> linkModel_;
#endif
    mutable QCache<QString, QImage> pdfTileCache_;
    QHash<int, QList<QRectF>> pdfSearchMatches_;
    int activeSearchPdfPage_ = -1;
    QRectF activeSearchRect_;
    bool linkHovered_ = false;
    QPdfLink pendingLinkPress_;
    QPointF pendingLinkScreenPos_;

    static constexpr double kSpatialCell = 512.0;
    mutable QHash<quint64, QVector<int>> spatialGrid_;
    mutable QVector<int> largeSpatialIndices_;
    mutable bool spatialDirty_ = true;

    std::atomic<bool> asyncCancel_{false};
    bool asyncRunning_ = false;

    QString tempTool_;
    Qt::MouseButtons prevTabletBtns_ = Qt::NoButton;
    Qt::MouseButtons prevMouseStylusBtns_ = Qt::NoButton;
    bool prevPhysicalEraser_ = false;
    bool hoverActivating_ = false;
    bool tabletActive_ = false;
    bool cursorDirty_ = true;
    QPointF hoverWorld_;
    bool showEraserCursor_ = false;

    QVector<TrailPoint> laserTrail_;
    QVector<TrailPoint> eraserTrail_;
    QElapsedTimer clock_;
    QTimer trailTimer_;
    QTimer snapTimer_;
    QPointF snapAnchorScreen_;
    double rainbowHue_ = 0.0;

    QVariantAnimation* camAnim_ = nullptr;
    QPointF camAnimStartOffset_;
    QPointF camAnimTargetOffset_;
    double camAnimStartInset_ = 0.0;
    double camAnimTargetInset_ = 0.0;
    bool camAnimLockPageIdx_ = false;
    QVariantAnimation* wheelAnim_ = nullptr;
    QPointF wheelAnimLastOffset_;
    QPointF wheelAnimTargetOffset_;
    bool gestureActive_ = false;
    bool twoFingerTouchActive_ = false;
    QPointF prevTouchMid_;
    double prevTouchSpan_ = 0.0;

    void smoothPanToOffset(const QPointF& targetOffset, int durationMs = 200,
                           double* targetInsetOverride = nullptr, bool lockPageIdx = false);
    double currentPdfWorldCenterX() const;
    double currentPdfWorldHalfWidth() const;
};

}  // namespace slate

#pragma once

#include "models.h"
#include "theme.h"

#include <QColor>
#include <QElapsedTimer>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVector>
#include <QWidget>
#include <memory>

class QLineEdit;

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

    void setTheme(const ThemePalette& theme, bool updateBg = false);
    ThemePalette theme() const { return theme_; }

    // Camera
    QPointF worldToScreen(const QPointF& w) const;
    QPointF screenToWorld(const QPointF& s) const;
    QRectF visibleWorldRect() const;
    void setZoom(double newZoom, const QPointF* anchorScreen = nullptr);
    void resetView();
    void updateToolCursor(bool force = false);
    void markCursorDirty() { cursorDirty_ = true; }

    // Document & layout
    bool isPagedMode() const { return layoutMode == "continuous" || layoutMode == "fixed"; }
    bool hasPdf() const { return !lockedIds.isEmpty(); }
    void removePdf();
    QVector<QRectF> getPageRects() const;
    void addPage();
    void removeLastPage();
    void jumpToPage(int idx);
    void scrollBy(double dxScreen, double dyScreen);

    // Editing & undo
    void pushUndo();
    void undo();
    void redo();
    void clearBoard();
    void deleteSelected();
    void copySelected();
    bool hasInternalClipboard() const { return !clipboardItems_.isEmpty(); }
    void pasteClipboard();
    void duplicateSelected();
    void recolorSelected(const QString& colorHex);
    void bringSelectedToFront();
    void sendSelectedToBack();
    void setSelectedImageOpacity(double opacity);
    double selectedImageOpacity() const;
    std::shared_ptr<BoardItem> singleSelectedImage() const;

    // Insert / Import / Export
    void insertImageBytes(const QByteArray& bytes, const QString& label = "Image");
    void insertImageFile(const QString& path);
    bool importPdfNative(const QString& path, QString* errOut = nullptr);
    bool exportPdf(const QString& path, QString* errOut = nullptr);
    bool exportPng(const QString& path, QString* errOut = nullptr);

    // Serialization
    BoardState snapshotState() const;
    void restoreState(const BoardState& state);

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
    int gridSpacing = 32;
    double gridOpacity = 0.22;

    QString mode = "board";           // board | pdf
    QString layoutMode = "infinite";  // infinite | continuous | fixed
    QString pageSize = "A4";
    QString pageOrientation = "portrait";
    int pageCount = 1;
    bool showPageBorders = true;

    // Independent tool state
    QString tool = "pen";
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
    bool smoothInk = true;
    bool shapeSnap = true;
    int laserFadeMs = 650;
    bool eraserFadePreview = true;
    bool autoSelectImage = true;
    int noteColorIdx = 0;
    int textSize = 22;
    bool textBold = false;

    // Static geometric recognizer (exposed for unit testing)
    static bool detectSnappedShape(const BoardItem& stroke, BoardItem& outShape);

signals:
    void zoomChanged(double zoom);
    void selectionChanged(int count);
    void boardModified();
    void canvasClicked();
    void temporaryToolChanged(const QString& tempKey);
    void pdfPagesChanged(int currentIdx, int totalPages);
    void scrollChanged();
    void imageInserted();
    void importProgress(int current, int total);

protected:
    void paintEvent(QPaintEvent* event) override;
    void tabletEvent(QTabletEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    enum class ResizeCorner { None, TopLeft, TopRight, BottomLeft, BottomRight, Top, Bottom, Left, Right };

    void paintPatternInWorldRect(QPainter& p, const QRectF& rect) const;
    void paintItem(QPainter& p, const BoardItem& it, bool isPreview = false) const;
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
    void handlePress(const QPointF& screenPos, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods, double pressure, bool isEraserTip);
    void handleMove(const QPointF& screenPos, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods, double pressure, bool isEraserTip);
    void handleRelease(const QPointF& screenPos);
    void startInlineEdit(const std::shared_ptr<BoardItem>& item);

    struct UndoSnapshot {
        QVector<std::shared_ptr<BoardItem>> items;
        QSet<QString> lockedIds;
        QVector<double> pageOffsets;
    };

    UndoSnapshot makeSnapshot() const;
    void applySnapshot(const UndoSnapshot& snap);
    void renderSceneForPdf(QPainter& p, const QRectF& worldRect, bool drawBackground) const;

    ThemePalette theme_;
    QVector<UndoSnapshot> undoStack_;
    QVector<UndoSnapshot> redoStack_;

    std::shared_ptr<BoardItem> activeStroke_;
    std::shared_ptr<BoardItem> activeShape_;
    QSet<QString> erasePendingIds_;
    bool eraseInProgress_ = false;
    bool eraseUndoPushed_ = false;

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
    QVector<std::pair<QString, std::shared_ptr<BoardItem>>> resizeStartItems_;
    bool resizeUndoPushed_ = false;

    QString tempTool_;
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
};

}  // namespace slate

#include "canvas.h"
#include "tablet_detector.h"

#include <QWindow>
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEnterEvent>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMetaObject>
#include <QMimeData>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfDocument>
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
#include <QPdfLinkModel>
#endif
#include <QPdfWriter>
#include <QPen>
#include <QPixmapCache>
#include <QPolygonF>
#include <QProcess>
#include <QStandardPaths>
#include <QTabletEvent>
#include <QTemporaryFile>
#include <QTextEdit>
#include <QThread>
#include <QTouchEvent>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#ifdef __GLIBC__
#include <malloc.h>
#endif

namespace slate {

static void trimProcessMemory() {
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}

static inline quint64 packCellKey(qint32 gx, qint32 gy) {
    return (static_cast<quint64>(static_cast<quint32>(gx)) << 32) | static_cast<quint32>(gy);
}

static double distPointToSegment(double px, double py, double x1, double y1, double x2, double y2) {
    const double dx = x2 - x1;
    const double dy = y2 - y1;
    const double lenSq = dx * dx + dy * dy;
    if (lenSq == 0.0) return std::hypot(px - x1, py - y1);
    const double t = std::clamp(((px - x1) * dx + (py - y1) * dy) / lenSq, 0.0, 1.0);
    return std::hypot(px - (x1 + t * dx), py - (y1 + t * dy));
}

static Qt::PenStyle toQtPenStyle(const QString& s) {
    if (s == "dashed") return Qt::DashLine;
    if (s == "dotted") return Qt::DotLine;
    return Qt::SolidLine;
}

SlateCanvas::SlateCanvas(const ThemePalette& theme, QWidget* parent)
    : QWidget(parent), theme_(theme), bgColor(theme.defaultCanvasBg), pdfTileCache_(32768) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAcceptDrops(true);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAttribute(Qt::WA_TabletTracking, true);
    setAttribute(Qt::WA_AcceptTouchEvents, true);

    strokeColor = theme.isDark ? "#F8FAFC" : "#0F172A";
    clock_.start();

    trailTimer_.setInterval(16);
    connect(&trailTimer_, &QTimer::timeout, this, [this]() {
        const qint64 now = clock_.elapsed();
        auto prune = [now](QVector<TrailPoint>& tr, qint64 life) {
            while (!tr.isEmpty() && (now - tr.first().timeMs) > life) tr.removeFirst();
        };
        prune(laserTrail_, laserFadeMs);
        prune(eraserTrail_, 240);
        if (laserTrail_.isEmpty() && eraserTrail_.isEmpty()) {
            trailTimer_.stop();
        }
        update();
    });

    snapTimer_.setSingleShot(true);
    snapTimer_.setInterval(380);
    connect(&snapTimer_, &QTimer::timeout, this, &SlateCanvas::trySnapActiveStroke);

    camAnim_ = new QVariantAnimation(this);
    camAnim_->setDuration(200);
    camAnim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(camAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
        const double t = val.toDouble();
        offset = camAnimStartOffset_ + (camAnimTargetOffset_ - camAnimStartOffset_) * t;
        contentLeftInset = camAnimStartInset_ + (camAnimTargetInset_ - camAnimStartInset_) * t;
        syncInlineEditorGeometry();
        if (!camAnimLockPageIdx_) updateCurrentPageFromScroll();
        emit scrollChanged();
        update();
    });
    connect(camAnim_, &QVariantAnimation::finished, this, [this]() {
        endCameraMotion();
    });

    motionSettleTimer_.setSingleShot(true);
    motionSettleTimer_.setInterval(110);
    connect(&motionSettleTimer_, &QTimer::timeout, this, &SlateCanvas::endCameraMotion);

    wheelAnim_ = new QVariantAnimation(this);
    wheelAnim_->setDuration(95);
    wheelAnim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(wheelAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
        const QPointF p = val.toPointF();
        const QPointF step = p - wheelAnimLastOffset_;
        wheelAnimLastOffset_ = p;
        offset += step;
        clampPdfOnlyPanOffset();
        syncInlineEditorGeometry();
        updateCurrentPageFromScroll();
        emit scrollChanged();
        update();
    });
}

SlateCanvas::~SlateCanvas() {
    asyncCancel_ = true;
    clearPdfDoc();
}

void SlateCanvas::clearPdfDoc(bool emitChanged) {
    const bool hadDoc = (pdfDoc_ != nullptr);
    pdfSearchMatches_.clear();
    pdfSearchMatches_.squeeze();
    activeSearchPdfPage_ = -1;
    activeSearchRect_ = QRectF();
    pendingLinkPress_ = QPdfLink{};
    linkHovered_ = false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    linkModel_.reset();
#endif
    if (hadDoc) emit pdfDocumentAboutToClear();
    pdfTileCache_.clear();
    if (pdfDoc_) {
        pdfDoc_->close();
        pdfDoc_.reset();
    }
    if (pdfDocBuffer_) {
        pdfDocBuffer_->close();
        pdfDocBuffer_.reset();
    }
    pdfBytes_.clear();
    pdfBytes_.squeeze();
    if (emitChanged && hadDoc) emit pdfDocumentChanged();
    invalidateStaticCache();
    QPixmapCache::clear();
    trimProcessMemory();
    if (hadDoc) {
        QTimer::singleShot(150, []() {
            QPixmapCache::clear();
            trimProcessMemory();
        });
    }
}

void SlateCanvas::loadPdfDocFromFile(const QString& filePath) {
    clearPdfDoc(false);
    if (filePath.isEmpty() || !QFileInfo::exists(filePath)) {
        emit pdfDocumentChanged();
        return;
    }
    pdfDoc_ = std::make_unique<QPdfDocument>();
    pdfDoc_->load(filePath);
    if (pdfDoc_->error() != QPdfDocument::Error::None || pdfDoc_->pageCount() <= 0) {
        pdfDoc_.reset();
    }
    emit pdfDocumentChanged();
}

void SlateCanvas::loadPdfDocFromBytes(const QByteArray& bytes) {
    clearPdfDoc(false);
    if (bytes.isEmpty()) {
        emit pdfDocumentChanged();
        return;
    }
    pdfBytes_ = bytes;
    pdfDocBuffer_ = std::make_unique<QBuffer>();
    pdfDocBuffer_->setData(pdfBytes_);
    pdfDocBuffer_->open(QIODevice::ReadOnly);
    pdfDoc_ = std::make_unique<QPdfDocument>();
    pdfDoc_->load(pdfDocBuffer_.get());
    if (pdfDoc_->error() != QPdfDocument::Error::None || pdfDoc_->pageCount() <= 0) {
        pdfDoc_.reset();
        pdfDocBuffer_.reset();
    }
    emit pdfDocumentChanged();
}

bool SlateCanvas::hasLivePdfDoc() const {
    return pdfDoc_ && pdfDoc_->pageCount() > 0;
}

void SlateCanvas::jumpToPdfLocation(int pdfPageIdx, const QPointF& ptLocation) {
    const auto pages = pdfPageItems();
    if (pages.isEmpty()) return;
    int targetCanvasIdx = -1;
    for (int i = 0; i < pages.size(); ++i) {
        if (pages[i] && pages[i]->pdfPageIndex == pdfPageIdx) {
            targetCanvasIdx = i;
            break;
        }
    }
    if (targetCanvasIdx < 0) {
        jumpToPage(std::clamp(pdfPageIdx, 0, static_cast<int>(pages.size()) - 1));
        return;
    }
    const auto& pg = pages[targetCanvasIdx];
    currentPageIdx = targetCanvasIdx;
    double localWorldY = 0.0;
    if (hasLivePdfDoc() && pdfPageIdx >= 0 && pdfPageIdx < pdfDoc_->pageCount() && ptLocation.y() > 0.0) {
        const QSizeF ptSize = pdfDoc_->pagePointSize(pdfPageIdx);
        const double sy = pg->h / std::max(1.0, ptSize.height());
        localWorldY = std::max(0.0, ptLocation.y() * sy - (height() * 0.28) / std::max(0.15, zoom));
    }
    const double targetX = idealViewCenterX() - (pg->x + pg->w * 0.5) * zoom;
    const QPointF targetOff(targetX, 88.0 - (pg->y + localWorldY) * zoom);
    emit pdfPagesChanged(currentPageIdx, static_cast<int>(pages.size()));
    smoothPanToOffset(targetOff, 200, nullptr, true);
}

void SlateCanvas::setPdfSearchHighlights(int activePdfPage, const QRectF& activeRect,
                                         const QHash<int, QList<QRectF>>& matchesByPage) {
    activeSearchPdfPage_ = activePdfPage;
    activeSearchRect_ = activeRect;
    pdfSearchMatches_ = matchesByPage;
    update();
}

void SlateCanvas::clearPdfSearchHighlights() {
    if (pdfSearchMatches_.isEmpty() && activeSearchPdfPage_ < 0) return;
    pdfSearchMatches_.clear();
    activeSearchPdfPage_ = -1;
    activeSearchRect_ = QRectF();
    update();
}

QPdfLink SlateCanvas::pdfLinkAtWorldPos(const QPointF& worldPos) const {
    if (!hasLivePdfDoc()) return QPdfLink{};
    for (const auto& pg : pdfPageItems()) {
        if (!pg || pg->pdfPageIndex < 0 || pg->pdfPageIndex >= pdfDoc_->pageCount()) continue;
        const QRectF wr(pg->x, pg->y, pg->w, pg->h);
        if (!wr.contains(worldPos)) continue;
        const QSizeF ptSize = pdfDoc_->pagePointSize(pg->pdfPageIndex);
        if (ptSize.width() <= 0.0 || ptSize.height() <= 0.0) continue;
        const QPointF pt((worldPos.x() - pg->x) * ptSize.width() / std::max(1.0, pg->w),
                         (worldPos.y() - pg->y) * ptSize.height() / std::max(1.0, pg->h));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        if (!linkModel_) linkModel_ = std::make_unique<QPdfLinkModel>();
        if (linkModel_->document() != pdfDoc_.get()) linkModel_->setDocument(pdfDoc_.get());
        if (linkModel_->page() != pg->pdfPageIndex) linkModel_->setPage(pg->pdfPageIndex);
        const QPdfLink link = linkModel_->linkAt(pt);
        if (link.isValid()) return link;
#else
        Q_UNUSED(pt);
#endif
    }
    return QPdfLink{};
}

bool SlateCanvas::activatePdfLink(const QPdfLink& link) {
    if (!link.isValid()) return false;
    if (link.url().isValid() && !link.url().isEmpty()) {
        QDesktopServices::openUrl(link.url());
        return true;
    }
    if (link.page() >= 0) {
        jumpToPdfLocation(link.page(), link.location());
        return true;
    }
    return false;
}

bool SlateCanvas::followPdfLinkAtWorldPos(const QPointF& worldPos) {
    return activatePdfLink(pdfLinkAtWorldPos(worldPos));
}

void SlateCanvas::ensureSpatialIndex() const {
    if (!spatialDirty_) return;
    spatialGrid_.clear();
    largeSpatialIndices_.clear();
    for (int idx = 0; idx < items.size(); ++idx) {
        const auto& it = items[idx];
        if (!it) continue;
        const QRectF r = it->boundingRect();
        if (r.isEmpty()) continue;
        const qint32 x0 = static_cast<qint32>(std::floor(r.left() / kSpatialCell));
        const qint32 x1 = static_cast<qint32>(std::floor(r.right() / kSpatialCell));
        const qint32 y0 = static_cast<qint32>(std::floor(r.top() / kSpatialCell));
        const qint32 y1 = static_cast<qint32>(std::floor(r.bottom() / kSpatialCell));
        const qint64 cells = static_cast<qint64>(x1 - x0 + 1) * static_cast<qint64>(y1 - y0 + 1);
        if (cells > 64) {
            largeSpatialIndices_.append(idx);
            continue;
        }
        for (qint32 gy = y0; gy <= y1; ++gy) {
            for (qint32 gx = x0; gx <= x1; ++gx) {
                spatialGrid_[packCellKey(gx, gy)].append(idx);
            }
        }
    }
    spatialDirty_ = false;
}

QVector<int> SlateCanvas::querySpatialIndices(const QRectF& worldRect) const {
    ensureSpatialIndex();
    QSet<int> seen;
    for (int idx : largeSpatialIndices_) seen.insert(idx);
    const qint32 x0 = static_cast<qint32>(std::floor(worldRect.left() / kSpatialCell));
    const qint32 x1 = static_cast<qint32>(std::floor(worldRect.right() / kSpatialCell));
    const qint32 y0 = static_cast<qint32>(std::floor(worldRect.top() / kSpatialCell));
    const qint32 y1 = static_cast<qint32>(std::floor(worldRect.bottom() / kSpatialCell));
    for (qint32 gy = y0; gy <= y1; ++gy) {
        for (qint32 gx = x0; gx <= x1; ++gx) {
            const auto it = spatialGrid_.constFind(packCellKey(gx, gy));
            if (it == spatialGrid_.cend()) continue;
            for (int idx : it.value()) seen.insert(idx);
        }
    }
    QVector<int> out;
    out.reserve(seen.size());
    for (int idx : seen) out.append(idx);
    std::sort(out.begin(), out.end());
    return out;
}

void SlateCanvas::setTheme(const ThemePalette& theme, bool updateBg) {
    theme_ = theme;
    if (updateBg) bgColor = theme.defaultCanvasBg;
    update();
}

QPointF SlateCanvas::worldToScreen(const QPointF& w) const {
    return QPointF(w.x() * zoom + offset.x(), w.y() * zoom + offset.y());
}

QPointF SlateCanvas::screenToWorld(const QPointF& s) const {
    return QPointF((s.x() - offset.x()) / zoom, (s.y() - offset.y()) / zoom);
}

QRectF SlateCanvas::visibleWorldRect() const {
    const QPointF tl = screenToWorld(QPointF(0, 0));
    const QPointF br = screenToWorld(QPointF(width(), height()));
    return QRectF(tl, br).normalized();
}

void SlateCanvas::setTemporaryTool(const QString& tempKey) {
    if (tempKey == tempTool_) return;
    tempTool_ = tempKey;
    showEraserCursor_ = (effectiveTool() == "eraser");
    updateToolCursor(true);
    emit temporaryToolChanged(tempTool_);
    update();
}

void SlateCanvas::updateToolCursor(bool force) {
    if (linkHovered_ && !panning_ && !activeStroke_ && !activeShape_ && !eraseInProgress_) {
        return;
    }
    const bool isOver = underMouse();
    const bool needForce = force || cursorDirty_;
    const QString et = effectiveTool();

    auto applyCursor = [&](const QCursor& cur) {
        if (needForce) unsetCursor();
        setCursor(cur);
        if (isOver) {
            if (auto* win = window()) {
                if (auto* wh = win->windowHandle()) {
                    wh->setCursor(cur);
                }
            }
            cursorDirty_ = false;
        } else {
            // Keep dirty until the pointer is actually over the canvas so Qt6/Wayland
            // re-applies the cursor to the window surface on re-entry.
            cursorDirty_ = true;
        }
    };

    if (et == "eraser") {
        applyCursor(Qt::BlankCursor);
        showEraserCursor_ = true;
        return;
    }
    showEraserCursor_ = false;
    if (et == "spacer") {
        applyCursor(Qt::SizeVerCursor);
        return;
    }
    if (et == "pan") {
        applyCursor(panning_ ? Qt::ClosedHandCursor : Qt::OpenHandCursor);
        return;
    }
    auto makePlusCursor = []() {
        constexpr int sz = 25;
        constexpr int dpr = 2;
        QPixmap pm(sz * dpr, sz * dpr);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, false);
        const int c = sz / 2;
        p.setPen(QPen(QColor(0, 0, 0, 195), 3.0, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(c - 8, c, c - 2, c);
        p.drawLine(c + 2, c, c + 8, c);
        p.drawLine(c, c - 8, c, c - 2);
        p.drawLine(c, c + 2, c, c + 8);
        p.setPen(QPen(QColor(255, 255, 255, 245), 1.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(c - 8, c, c - 2, c);
        p.drawLine(c + 2, c, c + 8, c);
        p.drawLine(c, c - 8, c, c - 2);
        p.drawLine(c, c + 2, c, c + 8);
        p.end();
        return QCursor(pm, c, c);
    };
    if (et == "pen" || et == "highlighter" || et == "rainbow") {
        if (cursorStyle == "system") {
            applyCursor(Qt::ArrowCursor);
            return;
        }
        if (cursorStyle == "crosshair") {
            applyCursor(makePlusCursor());
            return;
        }
        constexpr int sz = 28;
        constexpr int dpr = 2;
        QPixmap pm(sz * dpr, sz * dpr);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QPointF c(sz * 0.5, sz * 0.5);
        const QColor ink = (et == "highlighter") ? QColor(highlighterColor)
                           : (strokeColor.compare("rainbow", Qt::CaseInsensitive) == 0) ? QColor("#38BDF8")
                                                                                         : QColor(strokeColor);
        if (cursorStyle == "dot") {
            p.setPen(QPen(QColor(0, 0, 0, 180), 2.0));
            p.setBrush(ink);
            p.drawEllipse(c, 3.6, 3.6);
            p.setPen(QPen(QColor(255, 255, 255, 220), 0.9));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, 4.6, 4.6);
        } else {
            const double r = (et == "highlighter")
                                 ? std::clamp(highlighterWidth * zoom * 0.5, 6.0, 12.0)
                                 : std::clamp(strokeWidth * zoom * 0.5, 3.0, 10.0);
            p.setPen(QPen(QColor(0, 0, 0, 175), 2.4));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, r, r);

            p.setPen(QPen(QColor(255, 255, 255, 230), 1.2));
            p.drawEllipse(c, r, r);

            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawEllipse(c, std::min(3.0, std::max(1.8, r * 0.45)), std::min(3.0, std::max(1.8, r * 0.45)));
        }
        p.end();
        applyCursor(QCursor(pm, sz / 2, sz / 2));
        return;
    }
    if (et == "laser") {
        constexpr int sz = 24;
        constexpr int dpr = 2;
        QPixmap pm(sz * dpr, sz * dpr);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QPointF c(sz * 0.5, sz * 0.5);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(244, 63, 94, 85));
        p.drawEllipse(c, 9.0, 9.0);
        p.setBrush(QColor(255, 45, 85, 230));
        p.drawEllipse(c, 4.5, 4.5);
        p.setBrush(Qt::white);
        p.drawEllipse(c, 2.0, 2.0);
        p.end();
        applyCursor(QCursor(pm, sz / 2, sz / 2));
        return;
    }
    if (et == "shape" || et == "rect" || et == "ellipse" || et == "diamond" || et == "triangle" ||
        et == "line" || et == "arrow" || et == "coord2d" || et == "coord3d" || et == "note" || et == "text" || et == "snip") {
        applyCursor(makePlusCursor());
        return;
    }
    applyCursor(Qt::ArrowCursor);
}

void SlateCanvas::setZoom(double newZoom, const QPointF* anchorScreen) {
    cancelCameraAnimation();
    newZoom = std::clamp(newZoom, 0.15, 6.0);
    if (std::abs(newZoom - zoom) < 1e-4) return;
    const qint64 nowMs = clock_.elapsed();
    const bool rapidRepeat = (lastZoomEventMs_ >= 0 && (nowMs - lastZoomEventMs_) <= 220);
    lastZoomEventMs_ = nowMs;
    if (motionActive_ || gestureActive_ || twoFingerTouchActive_ || rapidRepeat) {
        beginCameraMotion();
    }
    const QPointF anchor = anchorScreen ? *anchorScreen : QPointF(idealViewCenterX(), height() * 0.5);
    const QPointF worldBefore = screenToWorld(anchor);
    zoom = newZoom;
    offset = QPointF(anchor.x() - worldBefore.x() * zoom, anchor.y() - worldBefore.y() * zoom);
    clampPdfOnlyPanOffset();
    updateToolCursor();
    syncInlineEditorGeometry();
    updateCurrentPageFromScroll();
    emit zoomChanged(zoom);
    emit scrollChanged();
    staticSceneCache_ = QPixmap();
    update();
}

void SlateCanvas::resetView() {
    cancelCameraAnimation();
    zoom = 1.0;
    if (isPagedMode()) {
        const auto rects = getPageRects();
        if (!rects.isEmpty()) {
            offset = QPointF(idealViewCenterX() - rects[0].center().x() * zoom, 92.0 - rects[0].top() * zoom);
        } else {
            offset = QPointF(idealViewCenterX(), height() * 0.5);
        }
    } else if (hasPdf() && !pageOffsets.isEmpty()) {
        offset = QPointF(idealViewCenterX() - currentPdfWorldCenterX() * zoom, 92.0 - (pageOffsets[0] - 500.0) * zoom);
    } else {
        offset = QPointF(idealViewCenterX(), height() * 0.5);
    }
    clampPdfOnlyPanOffset();
    syncInlineEditorGeometry();
    emit zoomChanged(zoom);
    emit scrollChanged();
    invalidateStaticCache();
    update();
}

QVector<QRectF> SlateCanvas::getPageRects() const {
    QVector<QRectF> out;
    const QSizeF sz = pageDimensions(pageSize, pageOrientation);
    const int count = std::max(1, pageCount);
    out.reserve(count);
    for (int i = 0; i < count; ++i) {
        const double top = i * (sz.height() + kPageGap);
        out.append(QRectF(-sz.width() * 0.5, top, sz.width(), sz.height()));
    }
    return out;
}

void SlateCanvas::addPage() {
    pushUndo();
    pageCount = std::max(1, pageCount) + 1;
    emit pdfPagesChanged(currentPageIdx, pageCount);
    emit scrollChanged();
    emit boardModified();
    update();
}

void SlateCanvas::removeLastPage() {
    if (pageCount <= 1) return;
    pushUndo();
    pageCount -= 1;
    currentPageIdx = std::min(currentPageIdx, pageCount - 1);
    emit pdfPagesChanged(currentPageIdx, pageCount);
    emit scrollChanged();
    emit boardModified();
    update();
}

void SlateCanvas::removePdf() {
    if (!hasPdf()) return;
    pushUndo();
    items.erase(std::remove_if(items.begin(), items.end(), [&](const auto& it) {
        return it && lockedIds.contains(it->id);
    }), items.end());
    lockedIds.clear();
    pageOffsets.clear();
    sourcePdfPath.clear();
    QHash<quint64, QVector<int>>().swap(spatialGrid_);
    largeSpatialIndices_.clear();
    largeSpatialIndices_.squeeze();
    clearPdfDoc();
    mode = "board";
    currentPageIdx = 0;
    selectedIds.clear();
    QHash<quint64, QVector<int>>().swap(spatialGrid_);
    largeSpatialIndices_.clear();
    largeSpatialIndices_.squeeze();
    markSpatialDirty();
    emit selectionChanged(0);
    emit pdfPagesChanged(0, isPagedMode() ? pageCount : 0);
    emit scrollChanged();
    emit boardModified();
    update();
}

QVector<std::shared_ptr<BoardItem>> SlateCanvas::pdfPageItems() const {
    QVector<std::shared_ptr<BoardItem>> out;
    for (const auto& it : items) {
        if (it && lockedIds.contains(it->id) && it->kind == BoardItem::Kind::Image) {
            out.append(it);
        }
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return a->y < b->y;
    });
    return out;
}

void SlateCanvas::detachLockedItems() {
    for (auto& it : items) {
        if (it && lockedIds.contains(it->id) && it.use_count() > 1) {
            it = it->clone();
        }
    }
}

void SlateCanvas::rebuildPageOffsets() {
    pageOffsets.clear();
    const auto pages = pdfPageItems();
    pageOffsets.reserve(pages.size());
    for (const auto& pg : pages) {
        pageOffsets.append(pg->y + pg->h * 0.5);
    }
}

void SlateCanvas::insertBlankPdfPageAfter(int idx) {
    const auto pagesBefore = pdfPageItems();
    if (pagesBefore.isEmpty()) return;
    const int after = std::clamp(idx, -1, static_cast<int>(pagesBefore.size()) - 1);
    const auto& refBefore = pagesBefore[std::max(0, after)];
    const QString refId = refBefore->id;
    const double newW = refBefore->w;
    const double newH = refBefore->h;
    const double newX = refBefore->x;
    const double newY = (after < 0) ? pagesBefore[0]->y : (refBefore->y + refBefore->h + kPageGap);
    const double shift = newH + kPageGap;

    pushUndo();
    detachLockedItems();

    for (const auto& it : items) {
        if (!it) continue;
        if (lockedIds.contains(it->id)) {
            if (it->y >= newY - kPageGap * 0.5) {
                it->translate(0.0, shift);
            }
        } else {
            const double cy = it->tightBounds().center().y();
            if (cy >= newY - kPageGap * 0.5) {
                it->translate(0.0, shift);
            }
        }
    }

    auto blank = std::make_shared<BoardItem>();
    blank->kind = BoardItem::Kind::Image;
    blank->x = newX;
    blank->y = newY;
    blank->w = newW;
    blank->h = newH;
    blank->opacity = 1.0;
    blank->pdfPageIndex = -1;

    int insertPos = -1;
    for (int i = 0; i < items.size(); ++i) {
        if (items[i] && items[i]->id == refId) {
            insertPos = i;
            break;
        }
    }
    if (insertPos >= 0 && after >= 0) insertPos += 1;
    else if (insertPos < 0) insertPos = 0;
    items.insert(insertPos, blank);
    lockedIds.insert(blank->id);

    rebuildPageOffsets();
    markSpatialDirty();
    currentPageIdx = after + 1;
    emit pdfPagesChanged(currentPageIdx, static_cast<int>(pageOffsets.size()));
    emit scrollChanged();
    emit boardModified();
    update();
}

bool SlateCanvas::deletePdfPage(int idx) {
    const auto pages = pdfPageItems();
    if (pages.size() <= 1 || idx < 0 || idx >= pages.size()) return false;

    const auto targetBefore = pages[idx];
    const QString targetId = targetBefore->id;
    const double targetY = targetBefore->y;
    const double topBand = targetBefore->y - kPageGap * 0.5;
    const double botBand = targetBefore->y + targetBefore->h + kPageGap * 0.5;
    const double shift = targetBefore->h + kPageGap;

    pushUndo();
    detachLockedItems();

    items.erase(std::remove_if(items.begin(), items.end(), [&](const auto& it) {
        if (!it) return true;
        if (it->id == targetId) return true;
        if (!lockedIds.contains(it->id)) {
            const double cy = it->tightBounds().center().y();
            if (cy >= topBand && cy <= botBand) return true;
        }
        return false;
    }), items.end());
    lockedIds.remove(targetId);

    for (const auto& it : items) {
        if (!it) continue;
        if (lockedIds.contains(it->id)) {
            if (it->y > targetY) it->translate(0.0, -shift);
        } else {
            if (it->tightBounds().center().y() > botBand) it->translate(0.0, -shift);
        }
    }

    selectedIds.clear();
    rebuildPageOffsets();
    markSpatialDirty();
    currentPageIdx = std::clamp(idx, 0, std::max(0, static_cast<int>(pageOffsets.size()) - 1));
    emit selectionChanged(0);
    emit pdfPagesChanged(currentPageIdx, static_cast<int>(pageOffsets.size()));
    emit scrollChanged();
    emit boardModified();
    update();
    return true;
}

bool SlateCanvas::movePdfPage(int idx, int delta) {
    const int other = idx + delta;
    const auto pagesCheck = pdfPageItems();
    if (idx < 0 || idx >= pagesCheck.size() || other < 0 || other >= pagesCheck.size() || idx == other) {
        return false;
    }

    const int topIdx = std::min(idx, other);
    const int botIdx = std::max(idx, other);
    // Support multi-step moves cleanly via adjacent swaps, or single step directly
    if (botIdx - topIdx > 1) {
        pushUndo();
        detachLockedItems();
        const int step = (other > idx) ? 1 : -1;
        // Temporarily perform adjacent swaps without extra undo pushes by applying directly
        int cur = idx;
        while (cur != other) {
            const auto curPages = pdfPageItems();
            const int aIdx = std::min(cur, cur + step);
            const int bIdx = std::max(cur, cur + step);
            const auto A = curPages[aIdx];
            const auto B = curPages[bIdx];
            const double topBandA = A->y - kPageGap * 0.5;
            const double botBandA = A->y + A->h + kPageGap * 0.5;
            const double topBandB = B->y - kPageGap * 0.5;
            const double botBandB = B->y + B->h + kPageGap * 0.5;
            const double shiftA = B->h + kPageGap;
            const double shiftB = -(A->h + kPageGap);
            for (const auto& it : items) {
                if (!it) continue;
                if (it == A) it->translate(0.0, shiftA);
                else if (it == B) it->translate(0.0, shiftB);
                else if (!lockedIds.contains(it->id)) {
                    const double cy = it->tightBounds().center().y();
                    if (cy >= topBandA && cy <= botBandA) it->translate(0.0, shiftA);
                    else if (cy >= topBandB && cy <= botBandB) it->translate(0.0, shiftB);
                }
            }
            cur += step;
        }
    } else {
        pushUndo();
        detachLockedItems();
        const auto pages = pdfPageItems();
        const auto A = pages[topIdx];
        const auto B = pages[botIdx];
        const double topBandA = A->y - kPageGap * 0.5;
        const double botBandA = A->y + A->h + kPageGap * 0.5;
        const double topBandB = B->y - kPageGap * 0.5;
        const double botBandB = B->y + B->h + kPageGap * 0.5;
        const double shiftA = B->h + kPageGap;
        const double shiftB = -(A->h + kPageGap);

        for (const auto& it : items) {
            if (!it) continue;
            if (it == A) it->translate(0.0, shiftA);
            else if (it == B) it->translate(0.0, shiftB);
            else if (!lockedIds.contains(it->id)) {
                const double cy = it->tightBounds().center().y();
                if (cy >= topBandA && cy <= botBandA) it->translate(0.0, shiftA);
                else if (cy >= topBandB && cy <= botBandB) it->translate(0.0, shiftB);
            }
        }
    }

    rebuildPageOffsets();
    markSpatialDirty();
    currentPageIdx = other;
    emit pdfPagesChanged(currentPageIdx, static_cast<int>(pageOffsets.size()));
    emit scrollChanged();
    emit boardModified();
    update();
    return true;
}

double SlateCanvas::idealViewCenterX() const {
    const double availW = std::max(80.0, static_cast<double>(width()) - contentLeftInset);
    return contentLeftInset + availW * 0.5;
}

double SlateCanvas::currentPdfWorldCenterX() const {
    const auto pages = pdfPageItems();
    if (pages.isEmpty()) return 0.0;
    const int idx = std::clamp(currentPageIdx, 0, static_cast<int>(pages.size()) - 1);
    const auto& pg = pages[idx];
    return pg ? (pg->x + pg->w * 0.5) : 0.0;
}

double SlateCanvas::currentPdfWorldHalfWidth() const {
    const auto pages = pdfPageItems();
    if (pages.isEmpty()) return 460.0;
    const int idx = std::clamp(currentPageIdx, 0, static_cast<int>(pages.size()) - 1);
    const auto& pg = pages[idx];
    return pg ? std::max(50.0, pg->w * 0.5) : 460.0;
}

void SlateCanvas::cancelCameraAnimation() {
    if (camAnim_ && camAnim_->state() == QAbstractAnimation::Running) camAnim_->stop();
    if (wheelAnim_ && wheelAnim_->state() == QAbstractAnimation::Running) wheelAnim_->stop();
}

void SlateCanvas::smoothPanToOffset(const QPointF& targetOffset, int durationMs, double* targetInsetOverride, bool lockPageIdx) {
    if (wheelAnim_ && wheelAnim_->state() == QAbstractAnimation::Running) wheelAnim_->stop();
    const double nextInset = targetInsetOverride ? *targetInsetOverride : contentLeftInset;
    if (!camAnim_ || !isVisible() || durationMs <= 0) {
        if (camAnim_) camAnim_->stop();
        camAnimLockPageIdx_ = false;
        contentLeftInset = nextInset;
        offset = targetOffset;
        syncInlineEditorGeometry();
        if (!lockPageIdx) updateCurrentPageFromScroll();
        emit scrollChanged();
        update();
        return;
    }
    camAnim_->stop();
    beginCameraMotion();
    camAnimLockPageIdx_ = lockPageIdx;
    camAnimStartOffset_ = offset;
    camAnimTargetOffset_ = targetOffset;
    camAnimStartInset_ = contentLeftInset;
    camAnimTargetInset_ = nextInset;
    camAnim_->setDuration(durationMs);
    camAnim_->setStartValue(0.0);
    camAnim_->setEndValue(1.0);
    camAnim_->start();
}

void SlateCanvas::clampPdfOnlyPanOffset() {
    if (allowPdfOnlyPanX) return;
    double worldCx = 0.0;
    double halfW = 0.0;
    if (hasPdf() && layoutMode != "infinite") {
        const auto pages = pdfPageItems();
        if (pages.isEmpty()) return;
        worldCx = currentPdfWorldCenterX();
        halfW = currentPdfWorldHalfWidth();
    } else if (!hasPdf() && isPagedMode()) {
        const auto rects = getPageRects();
        if (rects.isEmpty()) return;
        const QRectF& r = rects[std::clamp(currentPageIdx, 0, static_cast<int>(rects.size()) - 1)];
        worldCx = r.center().x();
        halfW = std::max(50.0, r.width() * 0.5);
    } else {
        return;
    }

    const double inset = camAnim_ && camAnim_->state() == QAbstractAnimation::Running
                             ? camAnimTargetInset_
                             : contentLeftInset;
    const double availL = inset + 16.0;
    const double availR = std::max(availL + 80.0, static_cast<double>(width()) - 16.0);
    const double availW = availR - availL;
    const double viewCenter = availL + availW * 0.5;
    const double scaledW = (halfW * 2.0) * zoom;

    if (scaledW <= availW) {
        offset.setX(viewCenter - worldCx * zoom);
    } else {
        const double maxOffX = availL - (worldCx - halfW) * zoom;
        const double minOffX = availR - (worldCx + halfW) * zoom;
        offset.setX(std::clamp(offset.x(), std::min(minOffX, maxOffX), std::max(minOffX, maxOffX)));
    }
}

void SlateCanvas::setContentLeftInset(double insetPx, bool animate) {
    insetPx = std::max(0.0, insetPx);
    const double prevTargetInset = (camAnim_ && camAnim_->state() == QAbstractAnimation::Running)
                                       ? camAnimTargetInset_
                                       : contentLeftInset;
    if (std::abs(insetPx - prevTargetInset) < 0.5) return;

    const QPointF baseOffset = (camAnim_ && camAnim_->state() == QAbstractAnimation::Running)
                                   ? camAnimTargetOffset_
                                   : offset;
    const double delta = insetPx - prevTargetInset;
    QPointF targetOff(baseOffset.x() + delta * 0.5, baseOffset.y());

    if (!allowPdfOnlyPanX && ((hasPdf() && layoutMode != "infinite") || (!hasPdf() && isPagedMode()))) {
        double worldCx = 0.0;
        double halfW = 0.0;
        if (hasPdf()) {
            worldCx = currentPdfWorldCenterX();
            halfW = currentPdfWorldHalfWidth();
        } else {
            const auto rects = getPageRects();
            if (!rects.isEmpty()) {
                const QRectF& r = rects[std::clamp(currentPageIdx, 0, static_cast<int>(rects.size()) - 1)];
                worldCx = r.center().x();
                halfW = std::max(50.0, r.width() * 0.5);
            }
        }
        const double availL = insetPx + 16.0;
        const double availR = std::max(availL + 80.0, static_cast<double>(width()) - 16.0);
        const double availW = availR - availL;
        const double viewCenter = availL + availW * 0.5;
        if ((halfW * 2.0) * zoom <= availW) {
            targetOff.setX(viewCenter - worldCx * zoom);
        } else {
            const double maxOffX = availL - (worldCx - halfW) * zoom;
            const double minOffX = availR - (worldCx + halfW) * zoom;
            targetOff.setX(std::clamp(targetOff.x(), std::min(minOffX, maxOffX), std::max(minOffX, maxOffX)));
        }
    }

    if (animate && isVisible()) {
        smoothPanToOffset(targetOff, 210, &insetPx);
    } else {
        contentLeftInset = insetPx;
        offset = targetOff;
        syncInlineEditorGeometry();
        emit scrollChanged();
        update();
    }
}

bool SlateCanvas::isPdfOffCenter() const {
    if (!hasPdf()) return false;
    const auto pages = pdfPageItems();
    if (pages.isEmpty()) return false;
    if (layoutMode != "infinite" && !allowPdfOnlyPanX) return false;
    const double idealX = idealViewCenterX() - currentPdfWorldCenterX() * zoom;
    const double thresh = std::max(140.0, std::min(width() * 0.24, currentPdfWorldHalfWidth() * 2.0 * zoom * 0.35));
    return std::abs(offset.x() - idealX) > thresh;
}

void SlateCanvas::returnToPdfAtCurrentY(bool animate) {
    if (!hasPdf()) return;
    const auto pages = pdfPageItems();
    if (pages.isEmpty()) return;
    const double targetX = idealViewCenterX() - currentPdfWorldCenterX() * zoom;
    double targetY = offset.y();
    const double minOffY = height() * 0.20 - (pages.last()->y + pages.last()->h) * zoom;
    const double maxOffY = height() * 0.80 - pages.first()->y * zoom;
    if (minOffY <= maxOffY) targetY = std::clamp(targetY, minOffY, maxOffY);
    smoothPanToOffset(QPointF(targetX, targetY), animate ? 220 : 0);
}

void SlateCanvas::jumpToPage(int idx) {
    if (hasPdf() && !pageOffsets.isEmpty()) {
        const auto pages = pdfPageItems();
        idx = std::clamp(idx, 0, static_cast<int>(pages.size()) - 1);
        currentPageIdx = idx;
        const QPointF targetOff(idealViewCenterX() - (pages[idx]->x + pages[idx]->w * 0.5) * zoom,
                                88.0 - pages[idx]->y * zoom);
        emit pdfPagesChanged(currentPageIdx, static_cast<int>(pages.size()));
        smoothPanToOffset(targetOff, 200, nullptr, true);
        return;
    } else if (isPagedMode()) {
        const auto rects = getPageRects();
        idx = std::clamp(idx, 0, static_cast<int>(rects.size()) - 1);
        currentPageIdx = idx;
        const QPointF targetOff(idealViewCenterX() - rects[idx].center().x() * zoom,
                                88.0 - rects[idx].top() * zoom);
        emit pdfPagesChanged(currentPageIdx, static_cast<int>(rects.size()));
        smoothPanToOffset(targetOff, 200, nullptr, true);
        return;
    }
    emit scrollChanged();
    update();
}

void SlateCanvas::scrollBy(double dxScreen, double dyScreen) {
    cancelCameraAnimation();
    beginCameraMotion();
    offset += QPointF(dxScreen, dyScreen);
    clampPdfOnlyPanOffset();
    syncInlineEditorGeometry();
    updateCurrentPageFromScroll();
    emit scrollChanged();
    update();
}

void SlateCanvas::updateCurrentPageFromScroll() {
    const double centerY = screenToWorld(QPointF(width() * 0.5, height() * 0.5)).y();
    if (hasPdf() && !pageOffsets.isEmpty()) {
        int best = 0;
        double bestDist = 1e18;
        for (int i = 0; i < pageOffsets.size(); ++i) {
            const double d = std::abs(pageOffsets[i] - centerY);
            if (d < bestDist) { bestDist = d; best = i; }
        }
        if (best != currentPageIdx) {
            currentPageIdx = best;
            emit pdfPagesChanged(currentPageIdx, static_cast<int>(pageOffsets.size()));
        }
    } else if (isPagedMode()) {
        const auto rects = getPageRects();
        int best = 0;
        double bestDist = 1e18;
        for (int i = 0; i < rects.size(); ++i) {
            const double d = std::abs(rects[i].center().y() - centerY);
            if (d < bestDist) { bestDist = d; best = i; }
        }
        if (best != currentPageIdx) {
            currentPageIdx = best;
            emit pdfPagesChanged(currentPageIdx, static_cast<int>(rects.size()));
        }
    }
}

SlateCanvas::UndoSnapshot SlateCanvas::makeSnapshot() const {
    UndoSnapshot snap;
    snap.items.reserve(items.size());
    for (const auto& it : items) {
        if (!it) continue;
        if (lockedIds.contains(it->id)) {
            snap.items.append(it);
        } else {
            snap.items.append(it->clone());
        }
    }
    snap.lockedIds = lockedIds;
    snap.pageOffsets = pageOffsets;
    snap.pageCount = pageCount;
    snap.currentPageIdx = currentPageIdx;
    snap.layoutMode = layoutMode;
    return snap;
}

void SlateCanvas::applySnapshot(const UndoSnapshot& snap) {
    items = snap.items;
    for (const auto& it : items) {
        if (it) it->invalidateGeometry();
    }
    lockedIds = snap.lockedIds;
    pageOffsets = snap.pageOffsets;
    pageCount = std::max(1, snap.pageCount);
    if (!snap.layoutMode.isEmpty()) layoutMode = snap.layoutMode;
    currentPageIdx = std::clamp(snap.currentPageIdx, 0,
                                std::max(0, (hasPdf() ? static_cast<int>(pageOffsets.size()) : pageCount) - 1));
    if (hasPdf() && !hasLivePdfDoc() && !sourcePdfPath.isEmpty() && QFileInfo::exists(sourcePdfPath)) {
        loadPdfDocFromFile(sourcePdfPath);
    }
    selectedIds.clear();
    QHash<quint64, QVector<int>>().swap(spatialGrid_);
    largeSpatialIndices_.clear();
    largeSpatialIndices_.squeeze();
    markSpatialDirty();
    emit selectionChanged(0);
    emit pdfPagesChanged(currentPageIdx, hasPdf() ? static_cast<int>(pageOffsets.size()) : (isPagedMode() ? pageCount : 0));
    emit scrollChanged();
    emit boardModified();
    update();
}

void SlateCanvas::pushUndo() {
    undoStack_.append(makeSnapshot());
    if (undoStack_.size() > 80) undoStack_.removeFirst();
    redoStack_.clear();
}

void SlateCanvas::undo() {
    if (undoStack_.isEmpty()) return;
    redoStack_.append(makeSnapshot());
    applySnapshot(undoStack_.takeLast());
}

void SlateCanvas::redo() {
    if (redoStack_.isEmpty()) return;
    undoStack_.append(makeSnapshot());
    applySnapshot(redoStack_.takeLast());
}

void SlateCanvas::clearBoard() {
    if (inlineEditor_) commitInlineEdit(true);
    if (items.isEmpty() && lockedIds.isEmpty()) return;
    pushUndo();
    items.clear();
    selectedIds.clear();
    lockedIds.clear();
    pageOffsets.clear();
    sourcePdfPath.clear();
    QHash<quint64, QVector<int>>().swap(spatialGrid_);
    largeSpatialIndices_.clear();
    largeSpatialIndices_.squeeze();
    clearPdfDoc();
    currentPageIdx = 0;
    markSpatialDirty();
    emit selectionChanged(0);
    emit pdfPagesChanged(0, isPagedMode() ? pageCount : 0);
    emit scrollChanged();
    emit boardModified();
    update();
}

void SlateCanvas::resetForNewBoard() {
    if (inlineEditor_) commitInlineEdit(true);
    snapTimer_.stop();
    trailTimer_.stop();
    cancelCameraAnimation();
    activeStroke_.reset();
    activeShape_.reset();
    undoStack_.clear();
    undoStack_.squeeze();
    redoStack_.clear();
    redoStack_.squeeze();
    clipboardItems_.clear();
    clipboardItems_.squeeze();
    items.clear();
    items.squeeze();
    selectedIds.clear();
    lockedIds.clear();
    pageOffsets.clear();
    pageOffsets.squeeze();
    sourcePdfPath.clear();
    QHash<quint64, QVector<int>>().swap(spatialGrid_);
    largeSpatialIndices_.clear();
    largeSpatialIndices_.squeeze();
    clearPdfDoc();
    currentPageIdx = 0;
    markSpatialDirty();
    emit selectionChanged(0);
    emit pdfPagesChanged(0, isPagedMode() ? pageCount : 0);
    emit scrollChanged();
    update();
    trimProcessMemory();
}

void SlateCanvas::releaseMemory() {
    invalidateStaticCache();
    pdfTileCache_.clear();
    QPixmapCache::clear();
    QHash<quint64, QVector<int>>().swap(spatialGrid_);
    largeSpatialIndices_.clear();
    largeSpatialIndices_.squeeze();
    spatialDirty_ = true;
    for (const auto& it : items) {
        if (it) {
            if (!it->imageBytes.isEmpty() || it->pdfPageIndex >= 0) {
                it->cachedImage = QImage();
            }
            it->cachedSplinePath = QPainterPath();
            it->pathDirty = true;
        }
    }
    trimProcessMemory();
}

void SlateCanvas::deleteSelected() {
    if (selectedIds.isEmpty()) return;
    pushUndo();
    items.erase(std::remove_if(items.begin(), items.end(), [&](const auto& it) {
        return it && selectedIds.contains(it->id) && !lockedIds.contains(it->id);
    }), items.end());
    selectedIds.clear();
    QHash<quint64, QVector<int>>().swap(spatialGrid_);
    largeSpatialIndices_.clear();
    largeSpatialIndices_.squeeze();
    markSpatialDirty();
    emit selectionChanged(0);
    emit boardModified();
    update();
}

void SlateCanvas::selectAll() {
    if (inlineEditor_) return;
    selectedIds.clear();
    for (const auto& it : items) {
        if (it && !lockedIds.contains(it->id)) selectedIds.insert(it->id);
    }
    if (!selectedIds.isEmpty() && tool != "select") {
        tool = "select";
        updateToolCursor(true);
        emit temporaryToolChanged(QString());
    }
    emit selectionChanged(static_cast<int>(selectedIds.size()));
    update();
}

void SlateCanvas::clearSelection() {
    if (cropActive_) cancelImageCrop();
    if (selectedIds.isEmpty()) return;
    selectedIds.clear();
    emit selectionChanged(0);
    update();
}

void SlateCanvas::cancelActiveOrSelection() {
    if (inlineEditor_) {
        commitInlineEdit(true);
        return;
    }
    if (cropActive_) {
        cancelImageCrop();
        return;
    }
    if (snipActive_) {
        snipActive_ = false;
        update();
        return;
    }
    bool cancelled = false;
    if (activeStroke_) {
        snapTimer_.stop();
        activeStroke_.reset();
        cancelled = true;
    }
    if (activeShape_) {
        activeShape_.reset();
        cancelled = true;
    }
    if (marqueeActive_) {
        marqueeActive_ = false;
        lassoPoints_.clear();
        cancelled = true;
    }
    if (cancelled) {
        update();
        return;
    }
    clearSelection();
}

void SlateCanvas::copySelected() {
    if (selectedIds.isEmpty()) return;
    clipboardItems_.clear();
    for (const auto& it : items) {
        if (it && selectedIds.contains(it->id) && !lockedIds.contains(it->id)) {
            clipboardItems_.append(it->clone());
        }
    }
    pasteCount_ = 0;
}

void SlateCanvas::pasteClipboard() {
    if (clipboardItems_.isEmpty()) return;
    pushUndo();
    ++pasteCount_;
    const double d = 24.0 * pasteCount_;
    selectedIds.clear();
    for (const auto& src : clipboardItems_) {
        if (!src) continue;
        auto cp = src->clone();
        cp->id = newId();
        cp->translate(d, d);
        items.append(cp);
        selectedIds.insert(cp->id);
    }
    tool = "select";
    updateToolCursor(true);
    markSpatialDirty();
    emit selectionChanged(static_cast<int>(selectedIds.size()));
    emit boardModified();
    update();
}

void SlateCanvas::duplicateSelected() {
    if (selectedIds.isEmpty()) return;
    copySelected();
    pasteClipboard();
}

void SlateCanvas::recolorSelected(const QString& colorHex) {
    if (selectedIds.isEmpty() || !QColor(colorHex).isValid()) return;
    bool changed = false;
    for (const auto& it : items) {
        if (!it || !selectedIds.contains(it->id) || lockedIds.contains(it->id)) continue;
        if (it->kind == BoardItem::Kind::Image) continue;
        if (!changed) { pushUndo(); changed = true; }
        if (it->kind == BoardItem::Kind::Note) {
            it->bgColor = colorHex;
            it->textColor = QColor(colorHex).lightness() > 140 ? "#1E293B" : "#F8FAFC";
        } else {
            it->color = colorHex;
        }
    }
    if (changed) {
        emit boardModified();
        update();
    }
}

void SlateCanvas::bringSelectedToFront() {
    if (selectedIds.isEmpty()) return;
    pushUndo();
    QVector<std::shared_ptr<BoardItem>> rest, moved;
    for (const auto& it : items) {
        if (it && selectedIds.contains(it->id)) moved.append(it);
        else rest.append(it);
    }
    items = rest + moved;
    markSpatialDirty();
    emit boardModified();
    update();
}

void SlateCanvas::sendSelectedToBack() {
    if (selectedIds.isEmpty()) return;
    pushUndo();
    QVector<std::shared_ptr<BoardItem>> locked, moved, rest;
    for (const auto& it : items) {
        if (!it) continue;
        if (lockedIds.contains(it->id)) locked.append(it);
        else if (selectedIds.contains(it->id)) moved.append(it);
        else rest.append(it);
    }
    items = locked + moved + rest;
    markSpatialDirty();
    emit boardModified();
    update();
}

std::shared_ptr<BoardItem> SlateCanvas::singleSelectedImage() const {
    if (selectedIds.size() != 1) return nullptr;
    const QString id = *selectedIds.begin();
    for (const auto& it : items) {
        if (it && it->id == id && it->kind == BoardItem::Kind::Image && !lockedIds.contains(id)) {
            return it;
        }
    }
    return nullptr;
}

double SlateCanvas::selectedImageOpacity() const {
    if (auto img = singleSelectedImage()) return img->opacity;
    return 1.0;
}

void SlateCanvas::setSelectedImageOpacity(double opacity) {
    if (auto img = singleSelectedImage()) {
        img->opacity = std::clamp(opacity, 0.05, 1.0);
        emit boardModified();
        update();
    }
}

void SlateCanvas::rotateSelectedBy(double deltaDeg) {
    if (selectedIds.isEmpty() || std::abs(deltaDeg) <= 1e-6) return;
    const QRectF wb = selectedBounds();
    if (wb.isEmpty()) return;
    const QPointF pivot = wb.center();
    pushUndo();
    for (const auto& it : items) {
        if (it && selectedIds.contains(it->id) && !lockedIds.contains(it->id)) {
            it->rotateAround(pivot, deltaDeg);
        }
    }
    markSpatialDirty();
    emit boardModified();
    update();
}

std::shared_ptr<BoardItem> SlateCanvas::activeCropImage() const {
    if (!cropActive_ || cropItemId_.isEmpty()) return nullptr;
    for (const auto& it : items) {
        if (it && it->id == cropItemId_ && it->kind == BoardItem::Kind::Image && !lockedIds.contains(it->id)) {
            return it;
        }
    }
    return nullptr;
}

QPointF SlateCanvas::worldToCropUV(const BoardItem& img, const QPointF& worldPos) const {
    QPointF local = worldPos;
    if (std::abs(img.rotation) > 1e-4) {
        const QPointF ctr = img.rotationCenter();
        QTransform inv;
        inv.translate(ctr.x(), ctr.y());
        inv.rotate(-img.rotation);
        inv.translate(-ctr.x(), -ctr.y());
        local = inv.map(worldPos);
    }
    const double w = std::max(1.0, img.w);
    const double h = std::max(1.0, img.h);
    return QPointF((local.x() - img.x) / w, (local.y() - img.y) / h);
}

QPointF SlateCanvas::cropUVToScreen(const BoardItem& img, const QPointF& uv) const {
    QPointF local(img.x + uv.x() * img.w, img.y + uv.y() * img.h);
    if (std::abs(img.rotation) > 1e-4) {
        const QPointF ctr = img.rotationCenter();
        QTransform xf;
        xf.translate(ctr.x(), ctr.y());
        xf.rotate(img.rotation);
        xf.translate(-ctr.x(), -ctr.y());
        local = xf.map(local);
    }
    return worldToScreen(local);
}

SlateCanvas::ResizeCorner SlateCanvas::hitTestCropHandle(const QPointF& screenPos, bool* insideBodyOut) const {
    if (insideBodyOut) *insideBodyOut = false;
    const auto img = activeCropImage();
    if (!img) return ResizeCorner::None;
    const QRectF r = cropNormRect_;
    const struct {
        QPointF uv;
        ResizeCorner corner;
    } handles[] = {
        {r.topLeft(), ResizeCorner::TopLeft},
        {r.topRight(), ResizeCorner::TopRight},
        {r.bottomLeft(), ResizeCorner::BottomLeft},
        {r.bottomRight(), ResizeCorner::BottomRight},
        {QPointF(r.center().x(), r.top()), ResizeCorner::Top},
        {QPointF(r.center().x(), r.bottom()), ResizeCorner::Bottom},
        {QPointF(r.left(), r.center().y()), ResizeCorner::Left},
        {QPointF(r.right(), r.center().y()), ResizeCorner::Right},
    };
    for (const auto& h : handles) {
        if (QLineF(screenPos, cropUVToScreen(*img, h.uv)).length() <= 14.0) {
            return h.corner;
        }
    }
    if (insideBodyOut) {
        const QPointF uv = worldToCropUV(*img, screenToWorld(screenPos));
        *insideBodyOut = r.contains(uv);
    }
    return ResizeCorner::None;
}

void SlateCanvas::startImageCrop() {
    auto img = singleSelectedImage();
    if (!img) return;
    if (img->ensureImage().isNull()) return;
    cropActive_ = true;
    cropItemId_ = img->id;
    cropNormRect_ = QRectF(0.0, 0.0, 1.0, 1.0);
    cropDragHandle_ = ResizeCorner::None;
    cropDraggingInside_ = false;
    emit imageCropModeChanged(true);
    update();
}

void SlateCanvas::cancelImageCrop() {
    if (!cropActive_) return;
    cropActive_ = false;
    cropItemId_.clear();
    cropDragHandle_ = ResizeCorner::None;
    cropDraggingInside_ = false;
    emit imageCropModeChanged(false);
    update();
}

bool SlateCanvas::applyImageCrop() {
    auto img = activeCropImage();
    if (!img) {
        cancelImageCrop();
        return false;
    }
    const QImage& src = img->ensureImage();
    if (src.isNull()) {
        cancelImageCrop();
        return false;
    }
    const QRectF uv = cropNormRect_.intersected(QRectF(0.0, 0.0, 1.0, 1.0));
    if (uv.width() <= 0.02 || uv.height() <= 0.02) {
        cancelImageCrop();
        return false;
    }
    const bool unchanged = (uv.left() < 0.004 && uv.top() < 0.004 &&
                            uv.width() > 0.992 && uv.height() > 0.992);
    if (unchanged) {
        cancelImageCrop();
        return true;
    }

    const int sx = std::clamp(qRound(uv.left() * src.width()), 0, src.width() - 1);
    const int sy = std::clamp(qRound(uv.top() * src.height()), 0, src.height() - 1);
    const int sw = std::clamp(qRound(uv.width() * src.width()), 1, src.width() - sx);
    const int sh = std::clamp(qRound(uv.height() * src.height()), 1, src.height() - sy);
    const QImage cropped = src.copy(sx, sy, sw, sh);
    QByteArray outBytes;
    {
        QBuffer buf(&outBytes);
        buf.open(QIODevice::WriteOnly);
        if (!cropped.save(&buf, "PNG") || outBytes.isEmpty()) {
            cancelImageCrop();
            return false;
        }
    }

    pushUndo();
    const double rx = static_cast<double>(sx) / src.width();
    const double ry = static_cast<double>(sy) / src.height();
    const double rw = static_cast<double>(sw) / src.width();
    const double rh = static_cast<double>(sh) / src.height();

    // Keep kept pixel patch anchored at the exact same world coordinates even when rotated
    const QPointF oldCenter = img->rotationCenter();
    const QPointF localSubCenter(img->x + (rx + rw * 0.5) * img->w,
                                 img->y + (ry + rh * 0.5) * img->h);
    QPointF worldSubCenter = localSubCenter;
    if (std::abs(img->rotation) > 1e-4) {
        QTransform xf;
        xf.translate(oldCenter.x(), oldCenter.y());
        xf.rotate(img->rotation);
        xf.translate(-oldCenter.x(), -oldCenter.y());
        worldSubCenter = xf.map(localSubCenter);
    }

    img->w = std::max(12.0, img->w * rw);
    img->h = std::max(12.0, img->h * rh);
    img->x = worldSubCenter.x() - img->w * 0.5;
    img->y = worldSubCenter.y() - img->h * 0.5;
    img->imageBytes = outBytes;
    img->cachedImage = cropped;
    img->invalidateGeometry();

    cropActive_ = false;
    cropItemId_.clear();
    cropDragHandle_ = ResizeCorner::None;
    cropDraggingInside_ = false;
    markSpatialDirty();
    emit imageCropModeChanged(false);
    emit boardModified();
    update();
    return true;
}

void SlateCanvas::insertImageBytes(const QByteArray& bytes, const QString&) {
    QImage img;
    if (!img.loadFromData(bytes)) return;
    pushUndo();
    double w = static_cast<double>(img.width());
    double h = static_cast<double>(img.height());
    const double maxDim = 540.0;
    if (w > maxDim || h > maxDim) {
        const double scale = maxDim / std::max(w, h);
        w *= scale;
        h *= scale;
    }
    const QPointF center = screenToWorld(QPointF(width() * 0.5, height() * 0.5));
    auto item = std::make_shared<BoardItem>();
    item->kind = BoardItem::Kind::Image;
    item->x = center.x() - w * 0.5;
    item->y = center.y() - h * 0.5;
    item->w = w;
    item->h = h;
    item->opacity = 1.0;
    item->imageBytes = bytes;
    item->cachedImage = img;
    items.append(item);
    markSpatialDirty();

    if (autoSelectImage) {
        selectedIds.clear();
        selectedIds.insert(item->id);
        tool = "select";
        updateToolCursor();
        emit selectionChanged(1);
        emit imageInserted();
    }
    emit boardModified();
    update();
}

void SlateCanvas::insertImageFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    insertImageBytes(f.readAll(), QFileInfo(path).fileName());
}

bool SlateCanvas::importPdfNative(const QString& path, QString* errOut) {
    QPdfDocument doc;
    if (doc.load(path) != QPdfDocument::Error::None || doc.pageCount() <= 0) {
        if (errOut) *errOut = "Could not open PDF document";
        return false;
    }

    pushUndo();
    if (!lockedIds.isEmpty()) {
        items.erase(std::remove_if(items.begin(), items.end(), [&](const auto& it) {
            return it && lockedIds.contains(it->id);
        }), items.end());
    }
    lockedIds.clear();
    pageOffsets.clear();
    selectedIds.clear();
    sourcePdfPath = QFileInfo(path).absoluteFilePath();
    mode = "board";

    double yCursor = 0.0;
    const int total = doc.pageCount();
    for (int i = 0; i < total; ++i) {
        const QSizeF ptSize = doc.pagePointSize(i);
        const double targetW = 920.0;
        const double scale = ptSize.width() > 0 ? (targetW / ptSize.width()) : 1.5;
        const int pxW = std::max(100, static_cast<int>(ptSize.width() * scale));
        const int pxH = std::max(100, static_cast<int>(ptSize.height() * scale));

        auto item = std::make_shared<BoardItem>();
        item->kind = BoardItem::Kind::Image;
        item->x = -pxW * 0.5;
        item->y = yCursor;
        item->w = pxW;
        item->h = pxH;
        item->opacity = 1.0;
        item->pdfPageIndex = i;

        items.append(item);
        lockedIds.insert(item->id);
        pageOffsets.append(yCursor + pxH * 0.5);
        yCursor += pxH + kPageGap;
    }

    markSpatialDirty();
    currentPageIdx = 0;
    if (!pageOffsets.isEmpty()) {
        zoom = std::clamp((width() - contentLeftInset - 120.0) / 960.0, 0.35, 1.4);
        offset = QPointF(idealViewCenterX(), 86.0);
    }
    loadPdfDocFromFile(sourcePdfPath);
    emit importProgress(total, total);
    emit pdfPagesChanged(0, total);
    emit zoomChanged(zoom);
    emit scrollChanged();
    emit boardModified();
    update();
    return true;
}

void SlateCanvas::cancelAsyncTask() {
    asyncCancel_ = true;
}

void SlateCanvas::importPdfAsync(const QString& path) {
    if (asyncRunning_) return;
    asyncCancel_ = false;
    asyncRunning_ = true;
    emit asyncTaskStarted(QStringLiteral("Loading PDF..."));

    auto* thread = QThread::create([this, path]() {
        QPdfDocument doc;
        doc.load(path);
        if (doc.error() != QPdfDocument::Error::None || doc.pageCount() <= 0) {
            QMetaObject::invokeMethod(this, [this]() {
                asyncRunning_ = false;
                emit asyncTaskFinished(false, QStringLiteral("Could not open PDF document"));
            }, Qt::QueuedConnection);
            return;
        }

        const int total = doc.pageCount();
        QVector<QSizeF> sizes;
        sizes.reserve(total);
        for (int i = 0; i < total; ++i) {
            if (asyncCancel_) {
                QMetaObject::invokeMethod(this, [this]() {
                    asyncRunning_ = false;
                    emit asyncTaskFinished(false, QStringLiteral("Cancelled"));
                }, Qt::QueuedConnection);
                return;
            }
            const QSizeF ptSize = doc.pagePointSize(i);
            const double targetW = 920.0;
            const double scale = ptSize.width() > 0 ? (targetW / ptSize.width()) : 1.5;
            sizes.append(QSizeF(std::max(100.0, ptSize.width() * scale),
                                std::max(100.0, ptSize.height() * scale)));
            if ((i & 15) == 0 || i + 1 == total) {
                QMetaObject::invokeMethod(this, [this, cur = i + 1, total]() {
                    emit importProgress(cur, total);
                }, Qt::QueuedConnection);
            }
        }
        doc.close();
        trimProcessMemory();

        QMetaObject::invokeMethod(this, [this, path, sizes]() {
            asyncRunning_ = false;
            pushUndo();
            if (!lockedIds.isEmpty()) {
                items.erase(std::remove_if(items.begin(), items.end(), [&](const auto& it) {
                    return it && lockedIds.contains(it->id);
                }), items.end());
            }
            lockedIds.clear();
            pageOffsets.clear();
            selectedIds.clear();
            sourcePdfPath = QFileInfo(path).absoluteFilePath();
            mode = "board";

            double yCursor = 0.0;
            const int total = sizes.size();
            for (int i = 0; i < total; ++i) {
                const double pxW = sizes[i].width();
                const double pxH = sizes[i].height();
                auto item = std::make_shared<BoardItem>();
                item->kind = BoardItem::Kind::Image;
                item->x = -pxW * 0.5;
                item->y = yCursor;
                item->w = pxW;
                item->h = pxH;
                item->opacity = 1.0;
                item->pdfPageIndex = i;
                items.append(item);
                lockedIds.insert(item->id);
                pageOffsets.append(yCursor + pxH * 0.5);
                yCursor += pxH + kPageGap;
            }
            markSpatialDirty();
            currentPageIdx = 0;
            if (!pageOffsets.isEmpty()) {
                zoom = std::clamp((width() - contentLeftInset - 120.0) / 960.0, 0.35, 1.4);
                offset = QPointF(idealViewCenterX(), 86.0);
            }
            loadPdfDocFromFile(sourcePdfPath);
            emit pdfPagesChanged(0, total);
            emit zoomChanged(zoom);
            emit scrollChanged();
            emit boardModified();
            update();
            emit asyncTaskFinished(true, QString());
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void SlateCanvas::renderSceneForPdf(QPainter& p, const QRectF& worldRect, const BoardState& st,
                                    bool drawBackground, bool drawPattern, bool isPageSheet) const {
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.setClipRect(worldRect);
    if (drawBackground) {
        p.fillRect(worldRect, QColor(st.bgColor));
    }
    if (drawPattern) {
        paintPatternWithConfig(p, worldRect, st.bgPattern,
                               QColor(drawBackground ? st.bgColor : QStringLiteral("#FFFFFF")),
                               st.gridSpacing, st.gridOpacity, isPageSheet,
                               st.patternColor.isEmpty() ? QColor() : QColor(st.patternColor));
    }
    const QRectF cull = worldRect.adjusted(-40, -40, 40, 40);
    paintLayerOrderedState(p, st, cull, true);
    p.restore();
}

bool SlateCanvas::exportPdf(const QString& path, QString* errOut, const SlateExportOptions& opts) {
    const bool exportingPdfDoc = hasPdf();
    const BoardState expState = prepareBoardForExport(snapshotState(false), opts);
    QVector<std::shared_ptr<BoardItem>> pageItems;
    QVector<QRectF> pages;
    if (exportingPdfDoc) {
        for (const auto& it : expState.items) {
            if (it && expState.lockedIds.contains(it->id) && it->kind == BoardItem::Kind::Image) {
                pageItems.append(it);
            }
        }
        std::sort(pageItems.begin(), pageItems.end(), [](const auto& a, const auto& b) {
            return a->y < b->y;
        });
        pages.reserve(pageItems.size());
        for (const auto& it : pageItems) pages.append(it->boundingRect());
    } else if (isPagedMode()) {
        pages = getPageRects();
    }

    // True vector PDF overlay export via qpdf (supports reordered, deleted, and inserted blank pages!)
    const QString qpdfBin = QStandardPaths::findExecutable("qpdf");
    QString overlaySourcePath;
    QTemporaryFile embeddedSrcTmp;
    if (exportingPdfDoc && !pdfBytes_.isEmpty()) {
        embeddedSrcTmp.setFileTemplate(QFileInfo(path).absolutePath() + "/.slate_src_XXXXXX.pdf");
        embeddedSrcTmp.setAutoRemove(true);
        if (embeddedSrcTmp.open()) {
            embeddedSrcTmp.write(pdfBytes_);
            embeddedSrcTmp.close();
            overlaySourcePath = embeddedSrcTmp.fileName();
        }
    } else if (exportingPdfDoc && !sourcePdfPath.isEmpty() && QFileInfo::exists(sourcePdfPath)) {
        overlaySourcePath = sourcePdfPath;
    }

    if (exportingPdfDoc && !overlaySourcePath.isEmpty() && !qpdfBin.isEmpty() && !pageItems.isEmpty()) {
        QPdfDocument srcDoc;
        if (srcDoc.load(overlaySourcePath) == QPdfDocument::Error::None && srcDoc.pageCount() > 0) {
            bool isIdentity = (pageItems.size() == srcDoc.pageCount());
            bool hasBlankPages = false;
            for (int i = 0; i < pageItems.size(); ++i) {
                const int pIdx = pageItems[i]->pdfPageIndex;
                if (pIdx < 0 || pIdx >= srcDoc.pageCount()) {
                    hasBlankPages = true;
                    isIdentity = false;
                } else if (pIdx != i) {
                    isIdentity = false;
                }
            }

            auto pagePointSizeFor = [&](int i) -> QSizeF {
                const int pIdx = pageItems[i]->pdfPageIndex;
                if (pIdx >= 0 && pIdx < srcDoc.pageCount()) return srcDoc.pagePointSize(pIdx);
                return QSizeF(pageItems[i]->w * 72.0 / 96.0, pageItems[i]->h * 72.0 / 96.0);
            };

            QString basePdfPath = overlaySourcePath;
            QTemporaryFile blankTmpFile;
            QTemporaryFile assembledTmpFile;
            bool baseReady = isIdentity;

            if (!isIdentity) {
                QString blankPdfPath;
                if (hasBlankPages) {
                    blankTmpFile.setFileTemplate(QFileInfo(path).absolutePath() + "/.slate_blanks_XXXXXX.pdf");
                    blankTmpFile.setAutoRemove(true);
                    if (blankTmpFile.open()) {
                        blankPdfPath = blankTmpFile.fileName();
                        blankTmpFile.close();
                        QPdfWriter bw(blankPdfPath);
                        bw.setResolution(72);
                        bw.setPageMargins(QMarginsF(0, 0, 0, 0));
                        bool firstBlank = true;
                        QPainter bp;
                        for (int i = 0; i < pageItems.size(); ++i) {
                            if (pageItems[i]->pdfPageIndex >= 0 && pageItems[i]->pdfPageIndex < srcDoc.pageCount()) continue;
                            bw.setPageSize(QPageSize(pagePointSizeFor(i), QPageSize::Point));
                            if (firstBlank) {
                                bp.begin(&bw);
                                firstBlank = false;
                            } else {
                                bw.newPage();
                            }
                            if (bp.isActive()) {
                                bp.fillRect(bw.pageLayout().paintRectPixels(bw.resolution()), Qt::white);
                            }
                        }
                        if (bp.isActive()) bp.end();
                    }
                }

                assembledTmpFile.setFileTemplate(QFileInfo(path).absolutePath() + "/.slate_base_XXXXXX.pdf");
                assembledTmpFile.setAutoRemove(true);
                if (assembledTmpFile.open()) {
                    basePdfPath = assembledTmpFile.fileName();
                    assembledTmpFile.close();

                    QStringList qArgs = {"--empty", "--pages"};
                    int blankCursor = 1;
                    for (int i = 0; i < pageItems.size(); ++i) {
                        const int pIdx = pageItems[i]->pdfPageIndex;
                        if (pIdx >= 0 && pIdx < srcDoc.pageCount()) {
                            qArgs << overlaySourcePath << QString::number(pIdx + 1);
                        } else if (!blankPdfPath.isEmpty()) {
                            qArgs << blankPdfPath << QString::number(blankCursor++);
                        }
                    }
                    qArgs << "--" << basePdfPath;
                    QProcess qAssemble;
                    qAssemble.start(qpdfBin, qArgs);
                    if (qAssemble.waitForFinished(120000) && qAssemble.exitCode() == 0 &&
                        QFileInfo::exists(basePdfPath) && QFileInfo(basePdfPath).size() > 0) {
                        baseReady = true;
                    }
                }
            }

            QTemporaryFile overlayFile;
            overlayFile.setFileTemplate(QFileInfo(path).absolutePath() + "/.slate_overlay_XXXXXX.pdf");
            overlayFile.setAutoRemove(true);
            if (baseReady && overlayFile.open()) {
                const QString overlayPath = overlayFile.fileName();
                overlayFile.close();

                QPdfWriter ow(overlayPath);
                ow.setResolution(150);
                ow.setPageMargins(QMarginsF(0, 0, 0, 0));
                ow.setPageSize(QPageSize(pagePointSizeFor(0), QPageSize::Point));

                QPainter op(&ow);
                if (op.isActive()) {
                    op.setRenderHint(QPainter::Antialiasing, true);
                    op.setRenderHint(QPainter::SmoothPixmapTransform, true);
                    for (int i = 0; i < pages.size(); ++i) {
                        if (i > 0) {
                            ow.setPageSize(QPageSize(pagePointSizeFor(i), QPageSize::Point));
                            ow.newPage();
                        }
                        const QRectF pr = pages[i];
                        const QRectF devRect = ow.pageLayout().paintRectPixels(ow.resolution());
                        op.save();
                        op.setClipRect(devRect);
                        const double sx = devRect.width() / std::max(1.0, pr.width());
                        const double sy = devRect.height() / std::max(1.0, pr.height());
                        op.translate(devRect.left(), devRect.top());
                        op.scale(sx, sy);
                        op.translate(-pr.left(), -pr.top());
                        op.setClipRect(pr, Qt::IntersectClip);
                        const QVector<int> ovIdx = querySpatialIndices(pr.adjusted(-20, -20, 20, 20));
                        for (int pass = 0; pass < 3; ++pass) {
                            for (int idx : ovIdx) {
                                if (idx < 0 || idx >= expState.items.size()) continue;
                                const auto& it = expState.items[idx];
                                if (!it || expState.lockedIds.contains(it->id)) continue;
                                const bool isImg = (it->kind == BoardItem::Kind::Image);
                                const bool isHl = (!isImg && it->kind == BoardItem::Kind::Stroke && it->penType == "highlighter");
                                if (pass == 0 && !isImg) continue;
                                if (pass == 1 && !isHl) continue;
                                if (pass == 2 && (isImg || isHl)) continue;
                                if (!it->boundingRect().intersects(pr.adjusted(-20, -20, 20, 20))) continue;
                                paintItem(op, *it, false, true);
                            }
                        }
                        op.restore();
                    }
                    op.end();

                    QProcess qpdf;
                    qpdf.start(qpdfBin, {basePdfPath, "--overlay", overlayPath, "--", path});
                    if (qpdf.waitForFinished(120000) && qpdf.exitCode() == 0 && QFileInfo::exists(path) && QFileInfo(path).size() > 0) {
                        return true;
                    }
                }
            }
        }
    }

    const QString gsBin = QStandardPaths::findExecutable("gs");
    QString rawPdfPath = path;
    QTemporaryFile tmpPdf;
    if (!gsBin.isEmpty()) {
        tmpPdf.setFileTemplate(QFileInfo(path).absolutePath() + "/.slate_export_XXXXXX.pdf");
        tmpPdf.setAutoRemove(true);
        if (tmpPdf.open()) {
            rawPdfPath = tmpPdf.fileName();
            tmpPdf.close();
        }
    }

    QPdfWriter writer(rawPdfPath);
    writer.setResolution(150);
    writer.setPageMargins(QMarginsF(0, 0, 0, 0));

    if (pages.isEmpty()) {
        QRectF bounds;
        bool first = true;
        for (const auto& it : expState.items) {
            if (!it) continue;
            const QRectF r = it->boundingRect();
            if (r.isEmpty()) continue;
            if (first) { bounds = r; first = false; }
            else bounds = bounds.united(r);
        }
        if (first) bounds = QRectF(-400, -300, 800, 600);
        pages.append(bounds.adjusted(-48, -48, 48, 48));
    }

    const auto firstSz = pages[0].size();
    writer.setPageSize(QPageSize(QSizeF(firstSz.width() * 72.0 / 96.0, firstSz.height() * 72.0 / 96.0),
                                 QPageSize::Point));

    QPainter p(&writer);
    if (!p.isActive()) {
        if (errOut) *errOut = "Could not open PDF writer";
        return false;
    }

    const bool drawBg = !exportingPdfDoc && opts.withBackground;
    const bool drawPat = !exportingPdfDoc && opts.withPattern && (expState.bgPattern != "none");
    for (int i = 0; i < pages.size(); ++i) {
        if (i > 0) {
            const auto sz = pages[i].size();
            writer.setPageSize(QPageSize(QSizeF(sz.width() * 72.0 / 96.0, sz.height() * 72.0 / 96.0),
                                         QPageSize::Point));
            writer.newPage();
        }
        const QRectF pr = pages[i];
        const QRectF devRect = writer.pageLayout().paintRectPixels(writer.resolution());
        p.save();
        const double sx = devRect.width() / std::max(1.0, pr.width());
        const double sy = devRect.height() / std::max(1.0, pr.height());
        p.translate(devRect.left(), devRect.top());
        p.scale(sx, sy);
        p.translate(-pr.left(), -pr.top());
        if (exportingPdfDoc) p.fillRect(pr, Qt::white);
        renderSceneForPdf(p, pr, expState, drawBg, drawPat, isPagedMode());
        p.restore();
    }
    p.end();

    // Compress embedded page bitmaps with Ghostscript (keeps vector strokes sharp, slashes file size ~10x)
    if (!gsBin.isEmpty() && rawPdfPath != path) {
        const QStringList args = {
            "-sDEVICE=pdfwrite",
            "-dCompatibilityLevel=1.5",
            "-dPDFSETTINGS=/ebook",
            "-dColorImageResolution=150",
            "-dGrayImageResolution=150",
            "-dDownsampleColorImages=true",
            "-dDownsampleGrayImages=true",
            "-dAutoRotatePages=/None",
            "-dNOPAUSE",
            "-dBATCH",
            "-dQUIET",
            QString("-sOutputFile=%1").arg(path),
            rawPdfPath,
        };
        QProcess gs;
        gs.start(gsBin, args);
        if (gs.waitForFinished(120000) && gs.exitCode() == 0 && QFileInfo::exists(path) && QFileInfo(path).size() > 0) {
            return true;
        }
        // Fallback: copy raw PDF if Ghostscript fails for any reason
        QFile::remove(path);
        if (!QFile::copy(rawPdfPath, path)) {
            if (errOut) *errOut = "Failed to finalize exported PDF";
            return false;
        }
    }
    return true;
}

bool SlateCanvas::exportPng(const QString& path, QString* errOut, const SlateExportOptions& opts) {
    const BoardState expState = prepareBoardForExport(snapshotState(false), opts);
    QRectF targetRect;
    bool first = true;
    if (hasPdf()) {
        for (const auto& it : expState.items) {
            if (!it || !expState.lockedIds.contains(it->id)) continue;
            const QRectF r = it->tightBounds();
            if (first) { targetRect = r; first = false; }
            else targetRect = targetRect.united(r);
        }
    } else if (isPagedMode()) {
        for (const auto& pr : getPageRects()) {
            if (first) { targetRect = pr; first = false; }
            else targetRect = targetRect.united(pr);
        }
    } else {
        for (const auto& it : expState.items) {
            if (!it) continue;
            const QRectF r = it->boundingRect();
            if (r.isEmpty()) continue;
            if (first) { targetRect = r; first = false; }
            else targetRect = targetRect.united(r);
        }
        if (!first) targetRect = targetRect.adjusted(-48.0, -48.0, 48.0, 48.0);
    }
    if (first || targetRect.isEmpty()) {
        targetRect = visibleWorldRect();
    }

    constexpr double kMaxPx = 8192.0;
    const double maxSide = std::max(1.0, std::max(targetRect.width(), targetRect.height()));
    const double scale = std::min(2.0, kMaxPx / maxSide);
    const int pxW = std::max(1, qRound(targetRect.width() * scale));
    const int pxH = std::max(1, qRound(targetRect.height() * scale));

    QImage img(pxW, pxH, QImage::Format_ARGB32_Premultiplied);
    if (img.isNull()) {
        if (errOut) *errOut = "Image too large to allocate PNG";
        return false;
    }
    const bool drawBg = !hasPdf() && opts.withBackground;
    const bool drawPat = !hasPdf() && opts.withPattern && (expState.bgPattern != "none");
    img.fill(hasPdf() ? Qt::white : (drawBg ? QColor(expState.bgColor) : Qt::transparent));
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.scale(scale, scale);
    p.translate(-targetRect.topLeft());
    renderSceneForPdf(p, targetRect, expState, drawBg, drawPat, isPagedMode());
    p.end();
    if (!img.save(path, "PNG")) {
        if (errOut) *errOut = "Failed to save PNG";
        return false;
    }
    return true;
}

QImage SlateCanvas::renderExportPreview(const SlateExportOptions& opts, const QSize& maxPxSize,
                                        int pageIdx, QString* captionOut, int* pageCountOut) const {
    const bool hasPdfDoc = hasPdf();
    const SlateExportOptions effectiveOpts = hasPdfDoc ? SlateExportOptions{} : opts;
    const BoardState expState = hasPdfDoc ? snapshotState(false) : prepareBoardForExport(snapshotState(false), effectiveOpts);

    QVector<QRectF> pages;
    if (hasPdfDoc) {
        QVector<std::shared_ptr<BoardItem>> pageItems;
        for (const auto& it : expState.items) {
            if (it && expState.lockedIds.contains(it->id) && it->kind == BoardItem::Kind::Image) {
                pageItems.append(it);
            }
        }
        std::sort(pageItems.begin(), pageItems.end(), [](const auto& a, const auto& b) {
            return a->y < b->y;
        });
        for (const auto& it : pageItems) pages.append(it->boundingRect());
    } else if (isPagedMode()) {
        pages = getPageRects();
    }

    QRectF targetRect;
    if (!pages.isEmpty()) {
        const int total = static_cast<int>(pages.size());
        const int idx = std::clamp((pageIdx >= 0) ? pageIdx : currentPageIdx, 0, total - 1);
        targetRect = pages[idx];
        if (pageCountOut) *pageCountOut = total;
        if (captionOut) {
            *captionOut = hasPdfDoc
                              ? QString("PDF Page %1 of %2").arg(idx + 1).arg(total)
                              : QString("Page %1 of %2 · %3").arg(idx + 1).arg(total).arg(pageSize);
        }
    } else {
        if (pageCountOut) *pageCountOut = 1;
        if (captionOut) *captionOut = "Canvas Preview";
        bool first = true;
        for (const auto& it : expState.items) {
            if (!it) continue;
            const QRectF r = it->boundingRect();
            if (r.isEmpty()) continue;
            if (first) { targetRect = r; first = false; }
            else targetRect = targetRect.united(r);
        }
        if (!first) {
            targetRect = targetRect.adjusted(-48.0, -48.0, 48.0, 48.0);
        } else {
            targetRect = visibleWorldRect();
            if (targetRect.isEmpty()) targetRect = QRectF(-400, -300, 800, 600);
        }
    }

    const double maxW = std::max(64, maxPxSize.width());
    const double maxH = std::max(64, maxPxSize.height());
    const double scale = std::min(maxW / std::max(1.0, targetRect.width()),
                                  maxH / std::max(1.0, targetRect.height()));
    const int pxW = std::max(1, qRound(targetRect.width() * scale));
    const int pxH = std::max(1, qRound(targetRect.height() * scale));

    QImage img(pxW, pxH, QImage::Format_ARGB32_Premultiplied);
    const bool drawBg = !hasPdfDoc && effectiveOpts.withBackground;
    const bool drawPat = !hasPdfDoc && effectiveOpts.withPattern && (expState.bgPattern != "none");

    if (hasPdfDoc) {
        img.fill(Qt::white);
    } else if (drawBg) {
        img.fill(QColor(expState.bgColor));
    } else {
        // Subtle checkerboard background so transparent export is immediately legible
        img.fill(Qt::transparent);
        QPainter cp(&img);
        const int tile = 10;
        const QColor c1 = theme_.isDark ? QColor("#282C3A") : QColor("#F1F5F9");
        const QColor c2 = theme_.isDark ? QColor("#1E222E") : QColor("#DCE4EE");
        for (int y = 0; y < pxH; y += tile) {
            for (int x = 0; x < pxW; x += tile) {
                const bool alt = (((x / tile) + (y / tile)) % 2) != 0;
                cp.fillRect(x, y, tile, tile, alt ? c2 : c1);
            }
        }
    }

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.save();
    p.scale(scale, scale);
    p.translate(-targetRect.topLeft());
    renderSceneForPdf(p, targetRect, expState, drawBg, drawPat, isPagedMode() || hasPdfDoc);
    p.restore();

    if (hasPdfDoc || drawBg || drawPat) {
        p.setPen(QPen(QColor(100, 116, 139, 90), 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(0.5, 0.5, pxW - 1.0, pxH - 1.0));
    }
    p.end();
    return img;
}

QByteArray SlateCanvas::renderWorldRegionToPng(const QRectF& worldRect, double scale, bool includeBackground) const {
    if (worldRect.isEmpty()) return {};
    constexpr double kMaxPx = 4096.0;
    const double maxSide = std::max(1.0, std::max(worldRect.width(), worldRect.height()));
    const double effScale = std::clamp(scale, 0.25, std::min(3.0, kMaxPx / maxSide));
    const int pxW = std::max(1, qRound(worldRect.width() * effScale));
    const int pxH = std::max(1, qRound(worldRect.height() * effScale));

    QImage img(pxW, pxH, QImage::Format_ARGB32_Premultiplied);
    if (img.isNull()) return {};

    // Light snapshot skips duplicating multi-hundred-MB source pdfBytes_ since pdfDoc_ is already live
    const BoardState st = snapshotState(false);
    const bool hasPdfDoc = hasPdf();
    const bool drawBg = !hasPdfDoc && includeBackground;
    const bool drawPat = !hasPdfDoc && includeBackground && (st.bgPattern != "none");
    img.fill(hasPdfDoc ? Qt::white : (drawBg ? QColor(st.bgColor) : Qt::transparent));

    {
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.scale(effScale, effScale);
        p.translate(-worldRect.topLeft());
        renderSceneForPdf(p, worldRect, st, drawBg, drawPat, isPagedMode() || hasPdfDoc);
    }

    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return out;
}

QByteArray SlateCanvas::renderPdfPageItemToPng(int pageItemIdx, double scale) const {
    const auto pages = pdfPageItems();
    if (pageItemIdx < 0 || pageItemIdx >= pages.size()) return {};
    const auto& pg = pages[pageItemIdx];
    if (!pg) return {};
    const QRectF pageWorld(pg->x, pg->y, pg->w, pg->h);
    return renderWorldRegionToPng(pageWorld, scale, true);
}

BoardState SlateCanvas::snapshotState(bool includePdfBytes) const {
    BoardState s;
    s.items = makeSnapshot().items;
    s.bgColor = bgColor.name();
    s.bgPattern = bgPattern;
    s.patternColor = patternColor.isValid() ? patternColor.name() : QString();
    s.gridSpacing = gridSpacing;
    s.gridOpacity = gridOpacity;
    s.mode = mode;
    s.layoutMode = layoutMode;
    s.pageSize = pageSize;
    s.pageOrientation = pageOrientation;
    s.pageCount = pageCount;
    s.showPageBorders = showPageBorders;
    s.pageOffsets = pageOffsets;
    s.lockedIds = lockedIds;
    s.sourcePdfPath = sourcePdfPath;
    if (includePdfBytes || sourcePdfPath.isEmpty() || !QFileInfo::exists(sourcePdfPath)) {
        s.pdfBytes = pdfBytes_;
    }
    s.camX = offset.x();
    s.camY = offset.y();
    s.zoom = zoom;
    return s;
}

SlateCanvas::TabUndoState SlateCanvas::snapshotUndoRedo() const {
    TabUndoState hist;
    hist.undoStack = undoStack_;
    hist.redoStack = redoStack_;
    return hist;
}

void SlateCanvas::restoreTabState(const BoardState& state, int restorePageIdx, const TabUndoState& hist) {
    if (cropActive_) cancelImageCrop();
    snipActive_ = false;
    restoreState(state);
    currentPageIdx = std::max(0, restorePageIdx);
    undoStack_ = hist.undoStack;
    redoStack_ = hist.redoStack;
    const int total = hasPdf() ? static_cast<int>(pageOffsets.size()) : (isPagedMode() ? pageCount : 0);
    emit pdfPagesChanged(currentPageIdx, total);
}

void SlateCanvas::restoreState(const BoardState& state) {
    items = state.items;
    for (const auto& it : items) {
        if (it) it->invalidateGeometry();
    }
    bgColor = QColor(state.bgColor);
    bgPattern = state.bgPattern;
    patternColor = state.patternColor.isEmpty() ? QColor() : QColor(state.patternColor);
    gridSpacing = state.gridSpacing;
    gridOpacity = state.gridOpacity;
    mode = state.mode;
    layoutMode = state.layoutMode;
    pageSize = state.pageSize;
    pageOrientation = state.pageOrientation;
    pageCount = std::max(1, state.pageCount);
    showPageBorders = state.showPageBorders;
    pageOffsets = state.pageOffsets;
    lockedIds = state.lockedIds;
    sourcePdfPath = state.sourcePdfPath;
    if (!state.pdfBytes.isEmpty()) {
        loadPdfDocFromBytes(state.pdfBytes);
    } else if (!sourcePdfPath.isEmpty() && QFileInfo::exists(sourcePdfPath)) {
        loadPdfDocFromFile(sourcePdfPath);
    } else {
        clearPdfDoc();
    }
    // Tag legacy v3 locked PDF pages with pageIndex when PDF source is recovered from disk
    if (hasLivePdfDoc() && state.pdfBytes.isEmpty()) {
        bool anyTagged = false;
        for (const auto& it : items) {
            if (it && lockedIds.contains(it->id) && it->pdfPageIndex >= 0) {
                anyTagged = true;
                break;
            }
        }
        if (!anyTagged) {
            int pg = 0;
            for (const auto& it : items) {
                if (it && lockedIds.contains(it->id) && it->kind == BoardItem::Kind::Image) {
                    if (pg < pdfDoc_->pageCount()) it->pdfPageIndex = pg;
                    ++pg;
                }
            }
        }
    }
    offset = QPointF(state.camX, state.camY);
    zoom = std::clamp(state.zoom, 0.15, 6.0);
    selectedIds.clear();
    undoStack_.clear();
    redoStack_.clear();
    markSpatialDirty();
    emit selectionChanged(0);
    emit zoomChanged(zoom);
    emit pdfPagesChanged(currentPageIdx, hasPdf() ? static_cast<int>(pageOffsets.size()) : (isPagedMode() ? pageCount : 0));
    emit scrollChanged();
    emit boardModified();
    update();
}

void SlateCanvas::paintPatternInWorldRect(QPainter& p, const QRectF& rect, bool isPageSheet) const {
    paintPatternWithConfig(p, rect, bgPattern, bgColor, gridSpacing, gridOpacity, isPageSheet, patternColor);
}

void SlateCanvas::paintPatternWithConfig(QPainter& p, const QRectF& rect, const QString& pat,
                                         const QColor& bg, int spacing, double op, bool isPageSheet,
                                         const QColor& patColor) const {
    if (pat == "none" || spacing <= 0) return;
    p.save();
    p.setClipRect(rect, Qt::IntersectClip);

    const bool bgIsLight = bg.lightness() > 140;
    QColor gc = patColor.isValid() ? patColor : (bgIsLight ? QColor(15, 23, 42) : QColor(255, 255, 255));
    gc.setAlphaF(std::clamp(op, 0.0, 1.0));
    const double step = std::max(12.0, static_cast<double>(spacing));
    const double startX = std::floor(rect.left() / step) * step;
    const double startY = std::floor(rect.top() / step) * step;

    if (pat == "dots") {
        p.setPen(Qt::NoPen);
        p.setBrush(gc);
        const double r = std::max(1.2, 1.7 / std::max(0.4, zoom * 0.8));
        for (double x = startX; x <= rect.right() + step; x += step) {
            for (double y = startY; y <= rect.bottom() + step; y += step) {
                p.drawEllipse(QPointF(x, y), r, r);
            }
        }
    } else if (pat == "grid" || pat == "wide_grid" || pat == "hybrid") {
        const double s = (pat == "wide_grid") ? step * 2.0 : step;
        const double sx0 = std::floor(rect.left() / s) * s;
        const double sy0 = std::floor(rect.top() / s) * s;
        p.setPen(QPen(gc, 1.0));
        for (double x = sx0; x <= rect.right() + s; x += s) p.drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        for (double y = sy0; y <= rect.bottom() + s; y += s) p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        if (pat == "hybrid") {
            QColor major = gc;
            major.setAlphaF(std::min(1.0, op * 1.9));
            p.setPen(QPen(major, 1.6));
            const double ms = s * 4.0;
            for (double x = std::floor(rect.left() / ms) * ms; x <= rect.right() + ms; x += ms)
                p.drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
            for (double y = std::floor(rect.top() / ms) * ms; y <= rect.bottom() + ms; y += ms)
                p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        }
    } else if (pat == "ruled") {
        p.setPen(QPen(gc, 1.1));
        for (double y = startY; y <= rect.bottom() + step; y += step) {
            p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        }
    } else if (pat == "margin_ruled") {
        p.setPen(QPen(gc, 1.05));
        const double topPad = isPageSheet ? (rect.top() + std::clamp(rect.height() * 0.075, 44.0, 82.0)) : startY;
        const double y0 = isPageSheet ? topPad : startY;
        for (double y = y0; y <= rect.bottom() - (isPageSheet ? 10.0 : 0.0); y += step) {
            p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        }
        const double marginX = isPageSheet
                                   ? (rect.left() + std::clamp(rect.width() * 0.13, 64.0, 120.0))
                                   : -300.0;
        if (marginX >= rect.left() && marginX <= rect.right()) {
            QColor marginCol(244, 63, 94);
            marginCol.setAlphaF(std::clamp(op * 1.55, 0.14, 0.72));
            p.setPen(QPen(marginCol, 1.5));
            p.drawLine(QPointF(marginX, rect.top()), QPointF(marginX, rect.bottom()));
        }
    } else if (pat == "cornell") {
        QColor major = gc;
        major.setAlphaF(std::clamp(op * 1.9, 0.18, 0.78));
        if (isPageSheet) {
            const double hdrY = rect.top() + std::clamp(rect.height() * 0.095, 58.0, 102.0);
            const double ftrY = rect.bottom() - std::clamp(rect.height() * 0.15, 92.0, 160.0);
            const double cueX = rect.left() + std::clamp(rect.width() * 0.28, 150.0, 260.0);
            p.setPen(QPen(gc, 1.0));
            for (double y = hdrY + step; y <= ftrY - 6.0; y += step) {
                p.drawLine(QPointF(cueX + 8.0, y), QPointF(rect.right() - 12.0, y));
            }
            for (double y = ftrY + step; y <= rect.bottom() - 10.0; y += step) {
                p.drawLine(QPointF(rect.left() + 12.0, y), QPointF(rect.right() - 12.0, y));
            }
            p.setPen(QPen(major, 1.7));
            p.drawLine(QPointF(rect.left(), hdrY), QPointF(rect.right(), hdrY));
            p.drawLine(QPointF(rect.left(), ftrY), QPointF(rect.right(), ftrY));
            p.drawLine(QPointF(cueX, hdrY), QPointF(cueX, ftrY));
        } else {
            p.setPen(QPen(gc, 1.0));
            for (double y = startY; y <= rect.bottom() + step; y += step) {
                p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
            }
            const double cueX = -180.0;
            if (cueX >= rect.left() && cueX <= rect.right()) {
                p.setPen(QPen(major, 1.7));
                p.drawLine(QPointF(cueX, rect.top()), QPointF(cueX, rect.bottom()));
            }
        }
    } else if (pat == "isometric") {
        p.setPen(QPen(gc, 1.0));
        const double dy = step * std::sqrt(3.0) * 0.5;
        for (double y = std::floor(rect.top() / dy) * dy; y <= rect.bottom() + dy; y += dy) {
            p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        }
        const double hSpan = rect.height() + step * 4.0;
        const double dx = hSpan / std::sqrt(3.0);
        for (double x = startX - dx; x <= rect.right() + dx; x += step) {
            p.drawLine(QPointF(x, rect.top()), QPointF(x + dx, rect.bottom()));
            p.drawLine(QPointF(x, rect.top()), QPointF(x - dx, rect.bottom()));
        }
    }
    p.restore();
}

void SlateCanvas::paintStroke(QPainter& p, const BoardItem& it, double alphaMul) const {
    if (it.points.size() < 2) return;
    p.save();
    const bool isHighlighter = (it.penType == "highlighter");
    const bool isFadingPreview = (alphaMul < 0.99);
    QColor col(it.color);
    col.setAlphaF(std::clamp(it.opacity * alphaMul, 0.0, 1.0));
    const Qt::PenCapStyle cap = isHighlighter ? Qt::FlatCap : Qt::RoundCap;
    const Qt::PenJoinStyle join = isHighlighter ? Qt::BevelJoin : Qt::RoundJoin;
    p.setBrush(Qt::NoBrush);

    auto tiltMul = [&](double tiltNorm, bool hl) -> double {
        if (!tiltSensitivity || tiltNorm <= 0.12) return 1.0;
        const double t = std::clamp((tiltNorm - 0.12) / 0.88, 0.0, 1.0);
        return hl ? (1.0 + 1.50 * std::pow(t, 1.1)) : (1.0 + 2.60 * std::pow(t, 1.15));
    };

    bool hasTilt = false;
    if (tiltSensitivity) {
        for (const auto& pt : it.points) {
            if (pt.tilt > 0.12) { hasTilt = true; break; }
        }
    }

    if (it.penType == "rainbow" && !isFadingPreview) {
        const QPainterPath& sp = it.ensureSplinePath(smoothInk);
        const auto polys = sp.toSubpathPolygons();
        const QPolygonF poly = polys.isEmpty() ? QPolygonF() : polys.first();
        if (poly.size() >= 2) {
            const double hueStep = 0.028 * std::max(1.0, static_cast<double>(it.points.size())) / std::max(2, static_cast<int>(poly.size()));
            for (int i = 1; i < poly.size(); ++i) {
                const double frac = static_cast<double>(i) / std::max(1, static_cast<int>(poly.size() - 1));
                const int srcIdx = std::clamp(qRound(frac * (it.points.size() - 1)), 0, static_cast<int>(it.points.size() - 1));
                const auto& pt = it.points[srcIdx];
                QColor rc = QColor::fromHsvF(std::fmod(i * hueStep, 1.0), 0.85, 1.0, it.opacity * alphaMul);
                const double pAdj = pressureSensitivity ? std::pow(std::clamp(pt.pressure, 0.0, 1.0), std::clamp(pressureGamma, 0.4, 2.2)) : 0.7;
                const double pMul = pressureSensitivity ? (0.40 + 0.90 * pAdj) : 1.0;
                const double w = std::max(1.0, it.width * pMul * tiltMul(pt.tilt, false));
                p.setPen(QPen(rc, w, Qt::SolidLine, cap, join));
                p.drawLine(poly[i - 1], poly[i]);
            }
        }
    } else if (it.style == "solid" && !isFadingPreview && it.hasVariableWidth(pressureSensitivity, tiltSensitivity)) {
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        p.drawPath(it.ensureRibbonPath(smoothInk, pressureSensitivity, tiltSensitivity, pressureGamma));
    } else {
        if (it.penType == "rainbow" && isFadingPreview) {
            QColor fadeCol(148, 163, 184);
            fadeCol.setAlphaF(std::clamp(it.opacity * alphaMul, 0.0, 1.0));
            p.setPen(QPen(fadeCol, it.width, toQtPenStyle(it.style), cap, join));
        } else {
            p.setPen(QPen(col, it.width, toQtPenStyle(it.style), cap, join));
        }
        p.drawPath(it.ensureSplinePath(smoothInk));
    }
    p.restore();
}

void SlateCanvas::paintShape(QPainter& p, const BoardItem& it, double alphaMul) const {
    p.save();
    if (std::abs(it.rotation) > 1e-4) {
        const QPointF rc = it.rotationCenter();
        p.translate(rc);
        p.rotate(it.rotation);
        p.translate(-rc);
    }
    QColor col(it.color);
    col.setAlphaF(std::clamp(it.opacity * alphaMul, 0.0, 1.0));
    p.setPen(QPen(col, it.width, toQtPenStyle(it.style), Qt::RoundCap, Qt::RoundJoin));
    if (!it.fillColor.isEmpty()) {
        QColor fc(it.fillColor);
        fc.setAlphaF(std::clamp(it.opacity * alphaMul, 0.0, 1.0));
        p.setBrush(fc);
    } else {
        p.setBrush(Qt::NoBrush);
    }

    const QRectF r(std::min(it.x1, it.x2), std::min(it.y1, it.y2),
                   std::abs(it.x2 - it.x1), std::abs(it.y2 - it.y1));

    if (it.shapeType == "rect") {
        p.setPen(QPen(col, it.width, toQtPenStyle(it.style), Qt::SquareCap, Qt::MiterJoin));
        p.drawRect(r);
    } else if (it.shapeType == "ellipse") {
        p.drawEllipse(r);
    } else if (it.shapeType == "diamond") {
        QPolygonF poly = {QPointF(r.center().x(), r.top()), QPointF(r.right(), r.center().y()),
                          QPointF(r.center().x(), r.bottom()), QPointF(r.left(), r.center().y())};
        p.drawPolygon(poly);
    } else if (it.shapeType == "triangle") {
        QPolygonF poly = {QPointF(r.center().x(), r.top()), QPointF(r.right(), r.bottom()), QPointF(r.left(), r.bottom())};
        p.drawPolygon(poly);
    } else if (it.shapeType == "line") {
        if (it.penType == "highlighter") {
            p.setPen(QPen(col, it.width, toQtPenStyle(it.style), Qt::FlatCap, Qt::BevelJoin));
        }
        p.drawLine(QPointF(it.x1, it.y1), QPointF(it.x2, it.y2));
    } else if (it.shapeType == "arrow") {
        p.drawLine(QPointF(it.x1, it.y1), QPointF(it.x2, it.y2));
        const double angle = std::atan2(it.y2 - it.y1, it.x2 - it.x1);
        const double head = std::max(8.5, it.width * 3.0);
        const QPointF p1(it.x2 - head * std::cos(angle - 0.38), it.y2 - head * std::sin(angle - 0.38));
        const QPointF p2(it.x2 - head * std::cos(angle + 0.38), it.y2 - head * std::sin(angle + 0.38));
        p.drawLine(QPointF(it.x2, it.y2), p1);
        p.drawLine(QPointF(it.x2, it.y2), p2);
    } else if (it.shapeType == "coord2d" || it.shapeType == "coord3d") {
        const double axisW = std::clamp(it.width * 0.65, 1.2, 2.2);
        QPen axisPen = p.pen();
        axisPen.setWidthF(axisW);
        p.setPen(axisPen);
        auto drawAxis = [&](QPointF a, QPointF b) {
            p.drawLine(a, b);
            const double len = std::hypot(b.x() - a.x(), b.y() - a.y());
            if (len < 6.0) return;
            const double ang = std::atan2(b.y() - a.y(), b.x() - a.x());
            const double head = 8.0 + axisW * 1.8;
            p.drawLine(b, QPointF(b.x() - head * std::cos(ang - 0.36), b.y() - head * std::sin(ang - 0.36)));
            p.drawLine(b, QPointF(b.x() - head * std::cos(ang + 0.36), b.y() - head * std::sin(ang + 0.36)));
        };
        const QPointF origin(it.x1, it.y1);
        if (it.shapeType == "coord2d") {
            const double rx = std::max(28.0, std::abs(it.x2 - it.x1));
            const double ry = std::max(28.0, std::abs(it.y2 - it.y1));
            drawAxis(origin, QPointF(it.x1 + rx, it.y1));
            drawAxis(origin, QPointF(it.x1 - rx, it.y1));
            drawAxis(origin, QPointF(it.x1, it.y1 - ry));
            drawAxis(origin, QPointF(it.x1, it.y1 + ry));
        } else {
            const double rx = std::max(28.0, std::abs(it.x2 - it.x1));
            const double ry = std::max(28.0, std::abs(it.y2 - it.y1));
            const double rz = std::max(24.0, 0.52 * std::hypot(rx, ry));
            const double zx = rz * 0.78;
            const double zy = rz * 0.62;
            drawAxis(origin, QPointF(it.x1 + rx, it.y1));
            drawAxis(origin, QPointF(it.x1 - rx, it.y1));
            drawAxis(origin, QPointF(it.x1, it.y1 - ry));
            drawAxis(origin, QPointF(it.x1, it.y1 + ry));
            drawAxis(origin, QPointF(it.x1 - zx, it.y1 + zy));
            drawAxis(origin, QPointF(it.x1 + zx, it.y1 - zy));
        }
    }
    p.restore();
}

void SlateCanvas::paintNote(QPainter& p, const BoardItem& it, double alphaMul) const {
    p.save();
    if (std::abs(it.rotation) > 1e-4) {
        const QPointF rc = it.rotationCenter();
        p.translate(rc);
        p.rotate(it.rotation);
        p.translate(-rc);
    }
    p.setOpacity(alphaMul);
    const QRectF r(it.x, it.y, it.w, it.h);
    // Soft shadow
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 42));
    p.drawRoundedRect(r.translated(0, 4), 10.0, 10.0);
    // Body
    p.setBrush(QColor(it.bgColor));
    p.drawRoundedRect(r, 10.0, 10.0);
    // Text
    p.setPen(QColor(it.textColor));
    QFont f = font();
    if (!it.fontFamily.isEmpty()) f.setFamily(it.fontFamily);
    f.setPointSize(it.fontSize);
    p.setFont(f);
    p.drawText(r.adjusted(14, 14, -14, -14), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, it.text);
    p.restore();
}

void SlateCanvas::paintText(QPainter& p, const BoardItem& it, double alphaMul) const {
    p.save();
    if (std::abs(it.rotation) > 1e-4) {
        const QPointF rc = it.rotationCenter();
        p.translate(rc);
        p.rotate(it.rotation);
        p.translate(-rc);
    }
    QColor col(it.color);
    col.setAlphaF(std::clamp(alphaMul, 0.0, 1.0));
    p.setPen(col);
    QFont f = font();
    if (!it.fontFamily.isEmpty()) f.setFamily(it.fontFamily);
    f.setPointSize(it.fontSize);
    f.setBold(it.bold);
    p.setFont(f);
    const QRectF r = it.unrotatedTightBounds();
    p.drawText(r, Qt::AlignLeft | Qt::AlignTop, it.text);
    p.restore();
}

const QImage& SlateCanvas::resolveItemImage(const BoardItem& it, bool forExport) const {
    if (it.pdfPageIndex >= 0 && pdfDoc_ && it.pdfPageIndex < pdfDoc_->pageCount()) {
        // Quantize width to discrete LOD buckets so zoom/pinch stays razor-sharp without bloating memory
        const double dpr = forExport ? 2.0 : std::clamp(zoom * devicePixelRatioF(), 0.45, 2.5);
        const int wantW = std::clamp(qRound(it.w * dpr), 360, 2100);
        int bucketW = 2100;
        for (int tier : {480, 920, 1440, 2100}) {
            if (wantW <= tier) { bucketW = tier; break; }
        }
        const int bucketH = std::max(100, qRound(it.h * (bucketW / std::max(1.0, it.w))));
        const QString key = QString("%1_%2").arg(it.pdfPageIndex).arg(bucketW);
        if (QImage* cached = pdfTileCache_.object(key)) {
            return *cached;
        }
        const QImage rendered = pdfDoc_->render(it.pdfPageIndex, QSize(bucketW, bucketH));
        if (!rendered.isNull()) {
            auto* pageImg = new QImage(bucketW, bucketH, QImage::Format_RGB32);
            pageImg->fill(Qt::white);
            {
                QPainter wp(pageImg);
                wp.drawImage(0, 0, rendered);
            }
            const int costKb = std::max(1, static_cast<int>(pageImg->sizeInBytes() / 1024));
            if (pdfTileCache_.insert(key, pageImg, costKb)) {
                return *pdfTileCache_.object(key);
            }
            it.cachedImage = *pageImg;
            delete pageImg;
            return it.cachedImage;
        }
    }
    return it.ensureImage();
}

void SlateCanvas::paintItem(QPainter& p, const BoardItem& it, bool isPreview, bool forExport) const {
    const double alphaMul = isPreview ? 0.25 : 1.0;
    switch (it.kind) {
        case BoardItem::Kind::Stroke: paintStroke(p, it, alphaMul); break;
        case BoardItem::Kind::Shape: paintShape(p, it, alphaMul); break;
        case BoardItem::Kind::Note: paintNote(p, it, alphaMul); break;
        case BoardItem::Kind::Text: paintText(p, it, alphaMul); break;
        case BoardItem::Kind::Image: {
            const QImage& img = resolveItemImage(it, forExport);
            p.save();
            if (std::abs(it.rotation) > 1e-4) {
                const QPointF rc = it.rotationCenter();
                p.translate(rc);
                p.rotate(it.rotation);
                p.translate(-rc);
            }
            p.setPen(Qt::NoPen);
            p.setBrush(Qt::NoBrush);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
            if (lockedIds.contains(it.id)) {
                p.setOpacity(1.0);
                p.fillRect(QRectF(it.x, it.y, it.w, it.h), Qt::white);
            }
            if (!img.isNull()) {
                p.setOpacity(std::clamp(it.opacity * alphaMul, 0.0, 1.0));
                p.drawImage(QRectF(it.x, it.y, it.w, it.h), img);
            }
            p.restore();
            break;
        }
    }
}

void SlateCanvas::paintTaperedTrail(QPainter& p, const QVector<TrailPoint>& trail, const QColor& baseColor,
                                    double maxWidth, qint64 lifeMs, bool glow) const {
    if (trail.isEmpty()) return;
    const qint64 now = clock_.elapsed();

    // Split into independent strokes so lifting the pen never bridges a line to the previous trail
    QVector<QVector<TrailPoint>> segments;
    for (const auto& pt : trail) {
        if (segments.isEmpty() || pt.breakBefore) segments.emplaceBack();
        segments.last().append(pt);
    }

    auto buildRibbon = [now, maxWidth, lifeMs](const QVector<TrailPoint>& seg, double widthScale) {
        QVector<QPointF> leftSide, rightSide;
        leftSide.reserve(seg.size());
        rightSide.reserve(seg.size());
        for (int i = 0; i < seg.size(); ++i) {
            const double age = std::clamp(1.0 - static_cast<double>(now - seg[i].timeMs) / lifeMs, 0.0, 1.0);
            const double halfW = maxWidth * widthScale * 0.5 * age * age;
            QPointF tan;
            if (seg.size() == 1) tan = QPointF(1, 0);
            else if (i == 0) tan = seg[1].pos - seg[0].pos;
            else if (i == seg.size() - 1) tan = seg[i].pos - seg[i - 1].pos;
            else tan = seg[i + 1].pos - seg[i - 1].pos;
            const double len = std::hypot(tan.x(), tan.y());
            const QPointF n = len > 1e-4 ? QPointF(-tan.y() / len, tan.x() / len) : QPointF(0, 0);
            leftSide.append(seg[i].pos + n * halfW);
            rightSide.append(seg[i].pos - n * halfW);
        }
        QPolygonF ribbon;
        for (const auto& pt : leftSide) ribbon.append(pt);
        for (int i = rightSide.size() - 1; i >= 0; --i) ribbon.append(rightSide[i]);
        return ribbon;
    };

    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);

    for (const auto& seg : segments) {
        if (seg.isEmpty()) continue;
        if (glow) {
            if (seg.size() >= 2) {
                p.setBrush(QColor(244, 63, 94, 52));
                p.drawPolygon(buildRibbon(seg, 2.4));

                p.setBrush(QColor(255, 45, 85, 165));
                p.drawPolygon(buildRibbon(seg, 1.2));

                p.setBrush(QColor(255, 241, 242, 245));
                p.drawPolygon(buildRibbon(seg, 0.42));
            }
            const QPointF tip = seg.last().pos;
            const double tipAge = std::clamp(1.0 - static_cast<double>(now - seg.last().timeMs) / lifeMs, 0.0, 1.0);
            if (tipAge > 0.05) {
                p.setBrush(QColor(244, 63, 94, static_cast<int>(80 * tipAge)));
                p.drawEllipse(tip, 15.0 * tipAge, 15.0 * tipAge);
                p.setBrush(QColor(255, 45, 85, static_cast<int>(220 * tipAge)));
                p.drawEllipse(tip, 7.2 * tipAge, 7.2 * tipAge);
                p.setBrush(QColor(255, 255, 255, static_cast<int>(255 * tipAge)));
                p.drawEllipse(tip, 3.4 * tipAge, 3.4 * tipAge);
            }
        } else if (seg.size() >= 2) {
            p.setBrush(baseColor);
            p.drawPolygon(buildRibbon(seg, 1.0));
        }
    }
    p.restore();
}

QRectF SlateCanvas::selectedBounds() const {
    bool first = true;
    double minX = 0.0, maxX = 0.0, minY = 0.0, maxY = 0.0;
    for (const auto& it : items) {
        if (!it || !selectedIds.contains(it->id) || lockedIds.contains(it->id)) continue;
        const QRectF r = it->tightBounds();
        if (r.isNull() && it->kind == BoardItem::Kind::Stroke) continue;
        if (first) {
            minX = r.left(); maxX = r.right();
            minY = r.top(); maxY = r.bottom();
            first = false;
        } else {
            minX = std::min(minX, r.left()); maxX = std::max(maxX, r.right());
            minY = std::min(minY, r.top()); maxY = std::max(maxY, r.bottom());
        }
    }
    if (first) return {};
    double w = maxX - minX;
    double h = maxY - minY;
    if (w < 4.0) {
        const double cx = (minX + maxX) * 0.5;
        minX = cx - 2.0; w = 4.0;
    }
    if (h < 4.0) {
        const double cy = (minY + maxY) * 0.5;
        minY = cy - 2.0; h = 4.0;
    }
    return QRectF(minX, minY, w, h);
}

void SlateCanvas::paintCropOverlay(QPainter& p) const {
    const auto img = activeCropImage();
    if (!img) return;
    p.save();
    const QPointF tl = cropUVToScreen(*img, cropNormRect_.topLeft());
    const QPointF tr = cropUVToScreen(*img, cropNormRect_.topRight());
    const QPointF br = cropUVToScreen(*img, cropNormRect_.bottomRight());
    const QPointF bl = cropUVToScreen(*img, cropNormRect_.bottomLeft());
    const QPolygonF cropPoly({tl, tr, br, bl});

    QPainterPath outer;
    outer.addRect(QRectF(rect()));
    QPainterPath hole;
    hole.addPolygon(cropPoly);
    outer = outer.subtracted(hole);
    p.fillPath(outer, QColor(0, 0, 0, 145));

    // Rule-of-thirds guides inside crop box
    p.setPen(QPen(QColor(255, 255, 255, 95), 1.0, Qt::DashLine));
    for (int i = 1; i <= 2; ++i) {
        const double f = i / 3.0;
        const QPointF vA = cropUVToScreen(*img, QPointF(cropNormRect_.left() + cropNormRect_.width() * f, cropNormRect_.top()));
        const QPointF vB = cropUVToScreen(*img, QPointF(cropNormRect_.left() + cropNormRect_.width() * f, cropNormRect_.bottom()));
        p.drawLine(vA, vB);
        const QPointF hA = cropUVToScreen(*img, QPointF(cropNormRect_.left(), cropNormRect_.top() + cropNormRect_.height() * f));
        const QPointF hB = cropUVToScreen(*img, QPointF(cropNormRect_.right(), cropNormRect_.top() + cropNormRect_.height() * f));
        p.drawLine(hA, hB);
    }

    p.setPen(QPen(theme_.accent, 2.0));
    p.setBrush(Qt::NoBrush);
    p.drawPolygon(cropPoly);

    p.setPen(QPen(theme_.accent, 1.8));
    p.setBrush(Qt::white);
    const QPointF uvPts[] = {
        cropNormRect_.topLeft(), cropNormRect_.topRight(),
        cropNormRect_.bottomLeft(), cropNormRect_.bottomRight(),
        QPointF(cropNormRect_.center().x(), cropNormRect_.top()),
        QPointF(cropNormRect_.center().x(), cropNormRect_.bottom()),
        QPointF(cropNormRect_.left(), cropNormRect_.center().y()),
        QPointF(cropNormRect_.right(), cropNormRect_.center().y()),
    };
    for (const auto& uv : uvPts) {
        p.drawEllipse(cropUVToScreen(*img, uv), 6.0, 6.0);
    }
    p.restore();
}

void SlateCanvas::paintSelectionOverlay(QPainter& p) const {
    if (cropActive_) {
        paintCropOverlay(p);
        return;
    }
    const QRectF wb = selectedBounds();
    if (wb.isEmpty()) return;
    p.save();
    // Subtle per-item outline when multiple items are selected
    if (selectedIds.size() > 1) {
        QColor sub = theme_.accent;
        sub.setAlpha(110);
        p.setPen(QPen(sub, 1.0, Qt::DotLine));
        p.setBrush(Qt::NoBrush);
        for (const auto& it : items) {
            if (!it || !selectedIds.contains(it->id) || lockedIds.contains(it->id)) continue;
            const QRectF wr = it->boundingRect();
            const QRectF sr(worldToScreen(wr.topLeft()), worldToScreen(wr.bottomRight()));
            p.drawRoundedRect(sr.adjusted(-2, -2, 2, 2), 4.0, 4.0);
        }
    }

    // Combined bounding box + 4 corner resize handles + top rotation handle
    const QRectF sr = QRectF(worldToScreen(wb.topLeft()), worldToScreen(wb.bottomRight())).adjusted(-4, -4, 4, 4);
    p.setPen(QPen(theme_.accent, 1.8, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(sr, 6.0, 6.0);

    // Stem & Rotate knob
    const double cx = sr.center().x();
    const double cy = sr.center().y();
    const QPointF rotStem(cx, sr.top() - 4.0);
    const QPointF rotKnob(cx, sr.top() - 28.0);
    p.setPen(QPen(theme_.accent, 1.6));
    p.drawLine(rotStem, rotKnob);

    p.setPen(QPen(theme_.accent, 1.8));
    p.setBrush(Qt::white);
    const QPointF corners[4] = {sr.topLeft(), sr.topRight(), sr.bottomLeft(), sr.bottomRight()};
    for (const auto& c : corners) {
        p.drawEllipse(c, 6.0, 6.0);
    }
    // 4 edge midpoint stretch handles (Top, Bottom, Left, Right)
    p.drawRoundedRect(QRectF(cx - 8.0, sr.top() - 4.0, 16.0, 8.0), 3.0, 3.0);
    p.drawRoundedRect(QRectF(cx - 8.0, sr.bottom() - 4.0, 16.0, 8.0), 3.0, 3.0);
    p.drawRoundedRect(QRectF(sr.left() - 4.0, cy - 8.0, 8.0, 16.0), 3.0, 3.0);
    p.drawRoundedRect(QRectF(sr.right() - 4.0, cy - 8.0, 8.0, 16.0), 3.0, 3.0);

    const bool activeRot = (resizingSelection_ && resizeCorner_ == ResizeCorner::Rotate);
    p.setPen(QPen(theme_.accent, 1.8));
    p.setBrush(activeRot ? theme_.accent : Qt::white);
    p.drawEllipse(rotKnob, 6.5, 6.5);
    if (activeRot) {
        const QString degText = QString("%1°").arg(qRound(rotateCurrentDeltaDeg_));
        const QRectF pill(rotKnob.x() - 26.0, rotKnob.y() - 32.0, 52.0, 22.0);
        p.setPen(Qt::NoPen);
        p.setBrush(theme_.accent);
        p.drawRoundedRect(pill, 11.0, 11.0);
        p.setPen(Qt::white);
        p.drawText(pill, Qt::AlignCenter, degText);
    }
    p.restore();
}

void SlateCanvas::paintPdfSearchHighlights(QPainter& p, const QRectF& cullRect) const {
    if (pdfSearchMatches_.isEmpty() || !hasLivePdfDoc()) return;
    p.save();
    for (const auto& pg : pdfPageItems()) {
        if (!pg || pg->pdfPageIndex < 0 || pg->pdfPageIndex >= pdfDoc_->pageCount()) continue;
        const QRectF pgRect(pg->x, pg->y, pg->w, pg->h);
        if (!pgRect.intersects(cullRect)) continue;
        const auto it = pdfSearchMatches_.constFind(pg->pdfPageIndex);
        if (it == pdfSearchMatches_.constEnd() || it.value().isEmpty()) continue;
        const QSizeF ptSize = pdfDoc_->pagePointSize(pg->pdfPageIndex);
        if (ptSize.width() <= 0.0 || ptSize.height() <= 0.0) continue;
        const double sx = pg->w / ptSize.width();
        const double sy = pg->h / ptSize.height();
        for (const QRectF& r : it.value()) {
            const QRectF wr(pg->x + r.x() * sx, pg->y + r.y() * sy, r.width() * sx, r.height() * sy);
            const bool isActive = (pg->pdfPageIndex == activeSearchPdfPage_ &&
                                   !activeSearchRect_.isEmpty() &&
                                   std::abs(r.x() - activeSearchRect_.x()) < 0.5 &&
                                   std::abs(r.y() - activeSearchRect_.y()) < 0.5);
            if (isActive) {
                p.setBrush(QColor(249, 115, 22, 115));
                p.setPen(QPen(QColor(234, 88, 12, 230), 1.6 / zoom));
            } else {
                p.setBrush(QColor(250, 204, 21, 90));
                p.setPen(Qt::NoPen);
            }
            p.drawRoundedRect(wr.adjusted(-1.5, -1.5, 1.5, 1.5), 2.5, 2.5);
        }
    }
    p.restore();
}

void SlateCanvas::paintLayerOrderedItems(QPainter& p, const QVector<int>& indices,
                                         const QRectF& cullRect, bool forExport,
                                         const QSet<QString>* skipIds) const {
    auto drawPass = [&](int pass) {
        for (int idx : indices) {
            if (idx < 0 || idx >= items.size()) continue;
            const auto& it = items[idx];
            if (!it || !it->boundingRect().intersects(cullRect)) continue;
            if (skipIds && skipIds->contains(it->id)) continue;
            const bool isLocked = lockedIds.contains(it->id);
            const bool isImg = (!isLocked && it->kind == BoardItem::Kind::Image);
            const bool isHl = (!isLocked && it->kind == BoardItem::Kind::Stroke && it->penType == "highlighter");
            if (pass == 0 && !isLocked) continue;
            if (pass == 1 && !isImg) continue;
            if (pass == 2 && !isHl) continue;
            if (pass == 3 && (isLocked || isImg || isHl)) continue;
            paintItem(p, *it, erasePendingIds_.contains(it->id), forExport);
        }
    };
    drawPass(0);
    if (!forExport) paintPdfSearchHighlights(p, cullRect);
    drawPass(1);
    drawPass(2);
    drawPass(3);
}

void SlateCanvas::paintLayerOrderedState(QPainter& p, const BoardState& st,
                                         const QRectF& cullRect, bool forExport) const {
    auto drawPass = [&](int pass) {
        for (const auto& it : st.items) {
            if (!it || !it->boundingRect().intersects(cullRect)) continue;
            const bool isLocked = st.lockedIds.contains(it->id);
            const bool isImg = (!isLocked && it->kind == BoardItem::Kind::Image);
            const bool isHl = (!isLocked && it->kind == BoardItem::Kind::Stroke && it->penType == "highlighter");
            if (pass == 0 && !isLocked) continue;
            if (pass == 1 && !isImg) continue;
            if (pass == 2 && !isHl) continue;
            if (pass == 3 && (isLocked || isImg || isHl)) continue;
            paintItem(p, *it, false, forExport);
        }
    };
    drawPass(0);
    drawPass(1);
    drawPass(2);
    drawPass(3);
}

void SlateCanvas::invalidateStaticCache() const {
    staticSceneCache_ = QPixmap();
    motionCache_ = QPixmap();
    dragBackdropCache_ = QPixmap();
    dragCacheIds_.clear();
}

void SlateCanvas::beginCameraMotion() {
    if (activeStroke_ || activeShape_ || eraseInProgress_ || width() <= 0 || height() <= 0) return;
    if (!isVisible()) return;
    const qreal dpr = devicePixelRatioF();
    const QSize targetPx(std::max(1, qRound(width() * dpr)), std::max(1, qRound(height() * dpr)));
    const bool validAnchor = !motionCache_.isNull() &&
                             motionCache_.size() == targetPx &&
                             qFuzzyCompare(motionCache_.devicePixelRatio(), dpr) &&
                             motionCacheItems_ == items.size() &&
                             motionCacheBg_ == bgColor &&
                             motionCachePat_ == bgPattern &&
                             motionCacheLayout_ == layoutMode &&
                             motionCachePages_ == pageCount;
    if (!validAnchor) {
        motionCache_ = QPixmap(targetPx);
        motionCache_.setDevicePixelRatio(dpr);
        QPainter cp(&motionCache_);
        cp.setRenderHint(QPainter::Antialiasing, true);
        cp.setRenderHint(QPainter::SmoothPixmapTransform, true);
        paintStaticScene(cp);
        cp.end();
        motionCacheOffset_ = offset;
        motionCacheZoom_ = zoom;
        motionCacheItems_ = items.size();
        motionCacheBg_ = bgColor;
        motionCachePat_ = bgPattern;
        motionCacheLayout_ = layoutMode;
        motionCachePages_ = pageCount;
    }
    motionActive_ = true;
    motionSettleTimer_.start(110);
}

void SlateCanvas::endCameraMotion() {
    motionSettleTimer_.stop();
    const bool wasActive = motionActive_ || !motionCache_.isNull();
    motionActive_ = false;
    motionCache_ = QPixmap();
    if (wasActive) update();
}

void SlateCanvas::applyCanvasWorldTransform(QPainter& p, bool withPageClip) const {
    p.translate(offset);
    p.scale(zoom, zoom);
    if (!withPageClip) return;
    const bool pdfOnly = hasPdf() && (layoutMode != "infinite");
    const bool paged = !hasPdf() && isPagedMode();
    if (pdfOnly) {
        QPainterPath pageClip;
        for (const auto& pg : pdfPageItems()) {
            pageClip.addRect(QRectF(pg->x, pg->y, pg->w, pg->h));
        }
        if (!pageClip.isEmpty()) p.setClipPath(pageClip);
    } else if (paged) {
        QPainterPath pageClip;
        for (const auto& pr : getPageRects()) {
            pageClip.addRect(pr);
        }
        if (!pageClip.isEmpty()) p.setClipPath(pageClip);
    }
}

void SlateCanvas::paintStaticScene(QPainter& p, const QSet<QString>* skipIds) const {
    const QRectF viewW = visibleWorldRect();
    const bool pdfOnly = hasPdf() && (layoutMode != "infinite");
    const bool paged = !hasPdf() && isPagedMode();

    p.save();
    if (pdfOnly) {
        // Focused PDF-only view: desk backdrop + clip strictly to PDF page sheets (no side space)
        p.fillRect(rect(), theme_.isDark ? QColor(11, 13, 18) : QColor(226, 232, 240));
        p.translate(offset);
        p.scale(zoom, zoom);
        QPainterPath pageClip;
        for (const auto& pg : pdfPageItems()) {
            const QRectF pr(pg->x, pg->y, pg->w, pg->h);
            if (pr.intersects(viewW.adjusted(-100, -100, 100, 100))) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(0, 0, 0, theme_.isDark ? 90 : 34));
                p.drawRoundedRect(pr.translated(0, 6), 4.0, 4.0);
            }
            pageClip.addRect(pr);
        }
        if (!pageClip.isEmpty()) p.setClipPath(pageClip, Qt::IntersectClip);
    } else if (paged) {
        // Desk backdrop around pages
        p.fillRect(rect(), theme_.isDark ? QColor(11, 13, 18) : QColor(226, 232, 240));
        p.translate(offset);
        p.scale(zoom, zoom);
        const auto pageRects = getPageRects();
        QPainterPath pageClip;
        for (const auto& pr : pageRects) {
            if (!pr.intersects(viewW.adjusted(-100, -100, 100, 100))) continue;
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, theme_.isDark ? 90 : 34));
            p.drawRoundedRect(pr.translated(0, 6), 4.0, 4.0);
            p.fillRect(pr, bgColor);
            paintPatternInWorldRect(p, pr, true);
            if (showPageBorders) {
                p.setPen(QPen(theme_.isDark ? QColor(255, 255, 255, 40) : QColor(15, 23, 42, 34), 1.4 / zoom));
                p.setBrush(Qt::NoBrush);
                p.drawRect(pr);
            }
            pageClip.addRect(pr);
        }
        // Clip all ink/shapes/notes to page sheets so nothing bleeds into inter-page gaps
        if (!pageClip.isEmpty()) p.setClipPath(pageClip, Qt::IntersectClip);
    } else {
        p.fillRect(rect(), bgColor);
        p.translate(offset);
        p.scale(zoom, zoom);
        paintPatternInWorldRect(p, viewW, false);
    }

    // Spatial grid viewport culling: O(visible) instead of O(all items), highlighter under solid ink
    QRectF cullRect = viewW.adjusted(-80, -80, 80, 80);
    if (p.hasClipping()) {
        const QRectF clipWorld = p.clipBoundingRect();
        if (!clipWorld.isEmpty()) {
            cullRect = cullRect.intersected(clipWorld.adjusted(-80, -80, 80, 80));
        }
    }
    paintLayerOrderedItems(p, querySpatialIndices(cullRect), cullRect, false, skipIds);
    p.restore();
}

void SlateCanvas::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const bool useDragCache = (draggingSelection_ || resizingSelection_) && !selectedIds.isEmpty() &&
                              !panning_ && !activeStroke_ && !activeShape_ && !eraseInProgress_ &&
                              width() > 0 && height() > 0;
    const bool useFastInkCache = !useDragCache &&
                                 (activeStroke_ != nullptr || activeShape_ != nullptr ||
                                  snipActive_ || marqueeActive_) &&
                                 !panning_ && !eraseInProgress_ &&
                                 laserTrail_.isEmpty() && eraserTrail_.isEmpty() && width() > 0 && height() > 0;
    const bool useMotionCache = !useDragCache && !useFastInkCache && motionActive_ && !motionCache_.isNull() &&
                                !activeStroke_ && !activeShape_ && !eraseInProgress_ &&
                                laserTrail_.isEmpty() && eraserTrail_.isEmpty() && width() > 0 && height() > 0;
    if (useDragCache) {
        const qreal dpr = devicePixelRatioF();
        const QSize targetPx(std::max(1, qRound(width() * dpr)), std::max(1, qRound(height() * dpr)));
        if (dragBackdropCache_.isNull() || dragBackdropCache_.size() != targetPx ||
            !qFuzzyCompare(dragBackdropCache_.devicePixelRatio(), dpr) ||
            dragCacheIds_ != selectedIds) {
            dragBackdropCache_ = QPixmap(targetPx);
            dragBackdropCache_.setDevicePixelRatio(dpr);
            QPainter cp(&dragBackdropCache_);
            cp.setRenderHint(QPainter::Antialiasing, true);
            cp.setRenderHint(QPainter::SmoothPixmapTransform, true);
            paintStaticScene(cp, &selectedIds);
            cp.end();
            dragCacheIds_ = selectedIds;
        }
        p.drawPixmap(0, 0, dragBackdropCache_);

        p.save();
        applyCanvasWorldTransform(p, true);
        const QRectF cull = visibleWorldRect().adjusted(-80, -80, 80, 80);
        for (const int pass : {1, 2, 3}) {
            for (const auto& it : items) {
                if (!it || !selectedIds.contains(it->id) || lockedIds.contains(it->id)) continue;
                if (!it->boundingRect().intersects(cull)) continue;
                const bool isImg = (it->kind == BoardItem::Kind::Image);
                const bool isHl = (it->kind == BoardItem::Kind::Stroke && it->penType == "highlighter");
                if (pass == 1 && !isImg) continue;
                if (pass == 2 && !isHl) continue;
                if (pass == 3 && (isImg || isHl)) continue;
                paintItem(p, *it, false, false);
            }
        }
        p.restore();
    } else if (useFastInkCache) {
        motionCache_ = QPixmap();
        motionActive_ = false;
        const qreal dpr = devicePixelRatioF();
        const QSize targetPx(std::max(1, qRound(width() * dpr)), std::max(1, qRound(height() * dpr)));
        const bool cacheValid = !staticSceneCache_.isNull() &&
                                staticSceneCache_.size() == targetPx &&
                                qFuzzyCompare(staticSceneCache_.devicePixelRatio(), dpr) &&
                                cachedSceneItems_ == items.size() &&
                                cachedSceneOffset_ == offset &&
                                qFuzzyCompare(cachedSceneZoom_, zoom) &&
                                cachedSceneBg_ == bgColor &&
                                cachedScenePat_ == bgPattern &&
                                cachedSceneLayout_ == layoutMode &&
                                cachedScenePages_ == pageCount;
        if (!cacheValid) {
            staticSceneCache_ = QPixmap(targetPx);
            staticSceneCache_.setDevicePixelRatio(dpr);
            QPainter cp(&staticSceneCache_);
            cp.setRenderHint(QPainter::Antialiasing, true);
            cp.setRenderHint(QPainter::SmoothPixmapTransform, true);
            paintStaticScene(cp);
            cp.end();
            cachedSceneItems_ = items.size();
            cachedSceneOffset_ = offset;
            cachedSceneZoom_ = zoom;
            cachedSceneBg_ = bgColor;
            cachedScenePat_ = bgPattern;
            cachedSceneLayout_ = layoutMode;
            cachedScenePages_ = pageCount;
        }
        p.drawPixmap(0, 0, staticSceneCache_);
    } else if (useMotionCache) {
        if (!staticSceneCache_.isNull()) staticSceneCache_ = QPixmap();
        const qreal dpr = devicePixelRatioF();
        const QSize targetPx(std::max(1, qRound(width() * dpr)), std::max(1, qRound(height() * dpr)));
        const double scaleRatio = (motionCacheZoom_ > 1e-6) ? (zoom / motionCacheZoom_) : 1.0;
        const QPointF trans = offset - motionCacheOffset_ * scaleRatio;
        const QRectF mappedRect(trans.x(), trans.y(), width() * scaleRatio, height() * scaleRatio);
        const QRectF overlap = QRectF(rect()).intersected(mappedRect);
        const double overlapRatio = (overlap.width() * overlap.height()) / std::max(1.0, static_cast<double>(width() * height()));

        const bool anchorUsable = (motionCache_.size() == targetPx) &&
                                  qFuzzyCompare(motionCache_.devicePixelRatio(), dpr) &&
                                  motionCacheItems_ == items.size() &&
                                  motionCacheBg_ == bgColor &&
                                  motionCachePat_ == bgPattern &&
                                  motionCacheLayout_ == layoutMode &&
                                  motionCachePages_ == pageCount &&
                                  scaleRatio >= 0.68 && scaleRatio <= 1.50 &&
                                  overlapRatio >= 0.25;
        if (!anchorUsable) {
            motionCache_ = QPixmap(targetPx);
            motionCache_.setDevicePixelRatio(dpr);
            QPainter cp(&motionCache_);
            cp.setRenderHint(QPainter::Antialiasing, true);
            cp.setRenderHint(QPainter::SmoothPixmapTransform, true);
            paintStaticScene(cp);
            cp.end();
            motionCacheOffset_ = offset;
            motionCacheZoom_ = zoom;
            motionCacheItems_ = items.size();
            motionCacheBg_ = bgColor;
            motionCachePat_ = bgPattern;
            motionCacheLayout_ = layoutMode;
            motionCachePages_ = pageCount;
            p.drawPixmap(0, 0, motionCache_);
        } else {
            p.save();
            p.translate(trans);
            p.scale(scaleRatio, scaleRatio);
            p.drawPixmap(0, 0, motionCache_);
            p.restore();

            const int cl = std::max(0, static_cast<int>(std::ceil(mappedRect.left())));
            const int ct = std::max(0, static_cast<int>(std::ceil(mappedRect.top())));
            const int cr = std::min(width() - 1, static_cast<int>(std::floor(mappedRect.right())) - 1);
            const int cb = std::min(height() - 1, static_cast<int>(std::floor(mappedRect.bottom())) - 1);
            const QRect innerCovered = (cr >= cl && cb >= ct) ? QRect(QPoint(cl, ct), QPoint(cr, cb)) : QRect();
            const QRegion uncovered = innerCovered.isEmpty() ? QRegion(rect()) : QRegion(rect()).subtracted(innerCovered);
            if (!uncovered.isEmpty()) {
                p.save();
                p.setClipRegion(uncovered);
                paintStaticScene(p);
                p.restore();
            }
        }
    } else {
        if (!staticSceneCache_.isNull()) staticSceneCache_ = QPixmap();
        paintStaticScene(p);
    }

    if (activeStroke_ || activeShape_) {
        p.save();
        applyCanvasWorldTransform(p, true);
        if (activeStroke_) {
            if (inkPrediction && smoothInk && hasPredictedTip_ && activeStroke_->points.size() >= 3) {
                BoardItem predStroke;
                predStroke.kind = BoardItem::Kind::Stroke;
                predStroke.penType = activeStroke_->penType;
                predStroke.color = activeStroke_->color;
                predStroke.width = activeStroke_->width;
                predStroke.opacity = activeStroke_->opacity;
                predStroke.style = activeStroke_->style;
                predStroke.points = activeStroke_->points;
                predStroke.points.append(predictedTip_);
                paintItem(p, predStroke, false, false);
            } else {
                paintItem(p, *activeStroke_, false, false);
            }
        }
        if (activeShape_) paintItem(p, *activeShape_, false, false);
        p.restore();
    }

    paintSelectionOverlay(p);

    if (marqueeActive_) {
        p.save();
        QColor fill = theme_.accent;
        fill.setAlpha(35);
        p.setPen(QPen(theme_.accent, 1.5, Qt::DashLine));
        p.setBrush(fill);
        if (selectMode == "lasso" && lassoPoints_.size() >= 2) {
            p.drawPolygon(lassoPoints_);
        } else {
            p.drawRect(QRectF(marqueeStart_, marqueeEnd_).normalized());
        }
        p.restore();
    }

    if (snipActive_) {
        p.save();
        const QRectF sr = QRectF(snipStartScreen_, snipEndScreen_).normalized();
        QPainterPath outer;
        outer.addRect(QRectF(rect()));
        QPainterPath hole;
        hole.addRect(sr);
        p.fillPath(outer.subtracted(hole), QColor(0, 0, 0, 115));
        p.setPen(QPen(theme_.accent, 2.0, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(sr);
        if (sr.width() >= 20.0 && sr.height() >= 20.0) {
            const int wPx = qRound(sr.width() / std::max(0.1, zoom));
            const int hPx = qRound(sr.height() / std::max(0.1, zoom));
            const QString szTag = QString("%1 x %2").arg(wPx).arg(hPx);
            const QRectF pill(sr.left(), std::max(6.0, sr.top() - 26.0), 86.0, 22.0);
            p.setPen(Qt::NoPen);
            p.setBrush(theme_.accent);
            p.drawRoundedRect(pill, 8.0, 8.0);
            p.setPen(Qt::white);
            p.drawText(pill, Qt::AlignCenter, szTag);
        }
        p.restore();
    }

    // Smooth tapered trails (screen space, zero beads)
    paintTaperedTrail(p, laserTrail_, QColor(244, 63, 94, 240), 10.0, laserFadeMs, true);
    paintTaperedTrail(p, eraserTrail_, theme_.isDark ? QColor(226, 232, 240, 170) : QColor(71, 85, 105, 160), 12.0, 240, false);

    if (showEraserCursor_ && effectiveTool() == "eraser") {
        p.save();
        const QPointF sc = worldToScreen(hoverWorld_);
        p.setPen(QPen(theme_.isDark ? QColor(255, 255, 255, 180) : QColor(15, 23, 42, 180), 1.4));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(sc, eraserRadius * zoom, eraserRadius * zoom);
        p.restore();
    }

    if (spacingActive_ || (effectiveTool() == "spacer" && underMouse())) {
        p.save();
        const double y0Screen = worldToScreen(QPointF(0.0, spacingActive_ ? spacerAnchorY_ : hoverWorld_.y())).y();
        const double y1Screen = worldToScreen(QPointF(0.0, spacingActive_ ? (spacerAnchorY_ + spacerDeltaY_) : hoverWorld_.y())).y();
        if (spacingActive_) {
            const double topY = std::min(y0Screen, y1Screen);
            const double hBand = std::abs(y1Screen - y0Screen);
            QColor band = theme_.accent;
            band.setAlpha(42);
            p.fillRect(QRectF(0.0, topY, width(), hBand), band);
            p.setPen(QPen(theme_.accent, 1.5, Qt::DashLine));
            p.drawLine(QPointF(0.0, y0Screen), QPointF(width(), y0Screen));
            p.drawLine(QPointF(0.0, y1Screen), QPointF(width(), y1Screen));
            const QString tag = QString("%1%2 px").arg(spacerDeltaY_ >= 0 ? "+" : "").arg(qRound(spacerDeltaY_));
            const QRectF pill(width() * 0.5 - 48.0, topY + hBand * 0.5 - 12.0, 96.0, 24.0);
            p.setPen(Qt::NoPen);
            p.setBrush(theme_.accent);
            p.drawRoundedRect(pill, 12.0, 12.0);
            p.setPen(Qt::white);
            p.drawText(pill, Qt::AlignCenter, tag);
        } else {
            QColor guide = theme_.accent;
            guide.setAlpha(185);
            p.setPen(QPen(guide, 1.5, Qt::DashLine));
            p.drawLine(QPointF(0.0, y0Screen), QPointF(width(), y0Screen));
        }
        p.restore();
    }
}

QString SlateCanvas::effectiveTool() const {
    if (!tempTool_.isEmpty()) return tempTool_;
    if (spaceHeld_) return "pan";
    if (tool == "pen" && penKind == "highlighter") return "highlighter";
    return tool;
}

std::shared_ptr<BoardItem> SlateCanvas::hitTest(const QPointF& worldPos, bool allowLocked) const {
    const QRectF probe(worldPos.x() - 28.0, worldPos.y() - 28.0, 56.0, 56.0);
    const auto candidates = querySpatialIndices(probe);
    for (int k = static_cast<int>(candidates.size()) - 1; k >= 0; --k) {
        const int i = candidates[k];
        if (i < 0 || i >= items.size()) continue;
        const auto& it = items[i];
        if (!it) continue;
        if (!allowLocked && lockedIds.contains(it->id)) continue;
        if (it->kind == BoardItem::Kind::Stroke) {
            if (strokeHitsEraser(*it, worldPos, std::max(10.0, it->width * 0.8))) return it;
        } else {
            QPointF localPos = worldPos;
            if (std::abs(it->rotation) > 1e-4) {
                const QPointF rc = it->rotationCenter();
                QTransform inv;
                inv.translate(rc.x(), rc.y());
                inv.rotate(-it->rotation);
                inv.translate(-rc.x(), -rc.y());
                localPos = inv.map(worldPos);
            }
            if (it->unrotatedTightBounds().adjusted(-6, -6, 6, 6).contains(localPos)) {
                return it;
            }
        }
    }
    return nullptr;
}

SlateCanvas::ResizeCorner SlateCanvas::hitTestSelectionHandle(const QPointF& screenPos) const {
    const QRectF wb = selectedBounds();
    if (wb.isEmpty()) return ResizeCorner::None;
    const QRectF sr = QRectF(worldToScreen(wb.topLeft()), worldToScreen(wb.bottomRight())).adjusted(-4, -4, 4, 4);
    const double r = 14.0;
    const double cx = sr.center().x();
    const double cy = sr.center().y();
    if (QLineF(screenPos, QPointF(cx, sr.top() - 28.0)).length() <= r) return ResizeCorner::Rotate;
    if (QLineF(screenPos, sr.topLeft()).length() <= r) return ResizeCorner::TopLeft;
    if (QLineF(screenPos, sr.topRight()).length() <= r) return ResizeCorner::TopRight;
    if (QLineF(screenPos, sr.bottomLeft()).length() <= r) return ResizeCorner::BottomLeft;
    if (QLineF(screenPos, sr.bottomRight()).length() <= r) return ResizeCorner::BottomRight;
    if (QLineF(screenPos, QPointF(cx, sr.top())).length() <= r) return ResizeCorner::Top;
    if (QLineF(screenPos, QPointF(cx, sr.bottom())).length() <= r) return ResizeCorner::Bottom;
    if (QLineF(screenPos, QPointF(sr.left(), cy)).length() <= r) return ResizeCorner::Left;
    if (QLineF(screenPos, QPointF(sr.right(), cy)).length() <= r) return ResizeCorner::Right;
    return ResizeCorner::None;
}

static bool shapeHitsEraser(const BoardItem& it, const QPointF& worldPos, double radius) {
    const double hitR = radius + it.width * 0.5;
    if (!it.boundingRect().adjusted(-hitR, -hitR, hitR, hitR).contains(worldPos)) return false;

    QPointF localPos = worldPos;
    if (std::abs(it.rotation) > 1e-4) {
        const QPointF rc = it.rotationCenter();
        QTransform inv;
        inv.translate(rc.x(), rc.y());
        inv.rotate(-it.rotation);
        inv.translate(-rc.x(), -rc.y());
        localPos = inv.map(worldPos);
    }
    const double px = localPos.x();
    const double py = localPos.y();
    auto hitSeg = [&](QPointF a, QPointF b) {
        return distPointToSegment(px, py, a.x(), a.y(), b.x(), b.y()) <= hitR;
    };

    if (it.shapeType == "line" || it.shapeType == "arrow") {
        return hitSeg(QPointF(it.x1, it.y1), QPointF(it.x2, it.y2));
    }
    const QRectF r(std::min(it.x1, it.x2), std::min(it.y1, it.y2),
                   std::abs(it.x2 - it.x1), std::abs(it.y2 - it.y1));
    if (!it.fillColor.isEmpty() && r.contains(localPos)) return true;

    if (it.shapeType == "rect") {
        return hitSeg(r.topLeft(), r.topRight()) || hitSeg(r.topRight(), r.bottomRight()) ||
               hitSeg(r.bottomRight(), r.bottomLeft()) || hitSeg(r.bottomLeft(), r.topLeft());
    }
    if (it.shapeType == "diamond") {
        const QPointF t(r.center().x(), r.top()), ri(r.right(), r.center().y());
        const QPointF b(r.center().x(), r.bottom()), l(r.left(), r.center().y());
        return hitSeg(t, ri) || hitSeg(ri, b) || hitSeg(b, l) || hitSeg(l, t);
    }
    if (it.shapeType == "triangle") {
        const QPointF t(r.center().x(), r.top()), br = r.bottomRight(), bl = r.bottomLeft();
        return hitSeg(t, br) || hitSeg(br, bl) || hitSeg(bl, t);
    }
    if (it.shapeType == "ellipse") {
        const double rx = std::max(1.0, r.width() * 0.5);
        const double ry = std::max(1.0, r.height() * 0.5);
        const double nx = (px - r.center().x()) / rx;
        const double ny = (py - r.center().y()) / ry;
        const double d = std::hypot(nx, ny);
        const double tol = hitR / std::min(rx, ry);
        return std::abs(d - 1.0) <= tol;
    }
    if (it.shapeType == "coord2d") {
        const double rx = std::max(28.0, std::abs(it.x2 - it.x1));
        const double ry = std::max(28.0, std::abs(it.y2 - it.y1));
        return hitSeg(QPointF(it.x1 - rx, it.y1), QPointF(it.x1 + rx, it.y1)) ||
               hitSeg(QPointF(it.x1, it.y1 - ry), QPointF(it.x1, it.y1 + ry));
    }
    if (it.shapeType == "coord3d") {
        const double rx = std::max(28.0, std::abs(it.x2 - it.x1));
        const double ry = std::max(28.0, std::abs(it.y2 - it.y1));
        const double rz = std::max(24.0, 0.52 * std::hypot(rx, ry));
        const double zx = rz * 0.78;
        const double zy = rz * 0.62;
        return hitSeg(QPointF(it.x1 - rx, it.y1), QPointF(it.x1 + rx, it.y1)) ||
               hitSeg(QPointF(it.x1, it.y1 - ry), QPointF(it.x1, it.y1 + ry)) ||
               hitSeg(QPointF(it.x1 - zx, it.y1 + zy), QPointF(it.x1 + zx, it.y1 - zy));
    }
    return it.boundingRect().adjusted(-hitR, -hitR, hitR, hitR).contains(worldPos);
}

bool SlateCanvas::strokeHitsEraser(const BoardItem& it, const QPointF& worldPos, double radius) const {
    if (it.points.isEmpty()) return false;
    if (!it.boundingRect().adjusted(-radius, -radius, radius, radius).contains(worldPos)) return false;
    if (it.points.size() == 1) {
        return std::hypot(worldPos.x() - it.points[0].x, worldPos.y() - it.points[0].y) <= radius;
    }
    for (int i = 1; i < it.points.size(); ++i) {
        if (distPointToSegment(worldPos.x(), worldPos.y(),
                               it.points[i - 1].x, it.points[i - 1].y,
                               it.points[i].x, it.points[i].y) <= radius + it.width * 0.4) {
            return true;
        }
    }
    return false;
}

bool SlateCanvas::detectSnappedShape(const BoardItem& stroke, BoardItem& outShape) {
    if (stroke.kind != BoardItem::Kind::Stroke || stroke.points.size() < 5) return false;
    const auto& pts = stroke.points;
    const QPointF first(pts.first().x, pts.first().y);
    const QPointF last(pts.last().x, pts.last().y);

    double minX = first.x(), maxX = first.x(), minY = first.y(), maxY = first.y();
    double pathLen = 0.0;
    for (int i = 0; i < pts.size(); ++i) {
        minX = std::min(minX, pts[i].x);
        maxX = std::max(maxX, pts[i].x);
        minY = std::min(minY, pts[i].y);
        maxY = std::max(maxY, pts[i].y);
        if (i > 0) pathLen += std::hypot(pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y);
    }
    const double w = maxX - minX;
    const double h = maxY - minY;
    const double diag = std::hypot(w, h);
    if (diag < 35.0 || pathLen < 35.0) return false;

    const double endDist = std::hypot(last.x() - first.x(), last.y() - first.y());

    // 1) Straight line (works for both Pen & Highlighter!)
    if (endDist >= 35.0 && pathLen <= endDist * 1.18) {
        double maxDev = 0.0;
        for (const auto& pt : pts) {
            maxDev = std::max(maxDev, distPointToSegment(pt.x, pt.y, first.x(), first.y(), last.x(), last.y()));
        }
        if (maxDev <= std::max(10.0, endDist * 0.075)) {
            outShape = BoardItem{};
            outShape.kind = BoardItem::Kind::Shape;
            outShape.shapeType = "line";
            outShape.x1 = first.x();
            outShape.y1 = first.y();
            outShape.x2 = last.x();
            outShape.y2 = last.y();
            outShape.color = stroke.color;
            outShape.width = stroke.width;
            outShape.opacity = stroke.opacity;
            outShape.style = stroke.style;
            return true;
        }
    }

    // Only recognize closed shapes for Pen / Rainbow (not Highlighter)
    if (stroke.penType == "highlighter") return false;
    if (std::min(w, h) < 28.0) return false;
    if (endDist > std::max(36.0, diag * 0.30)) return false;

    // Shoelace polygon area ratio relative to bounding box
    double area2 = 0.0;
    for (int i = 0; i < pts.size(); ++i) {
        const auto& a = pts[i];
        const auto& b = pts[(i + 1) % pts.size()];
        area2 += (a.x * b.y - b.x * a.y);
    }
    const double polyArea = std::abs(area2) * 0.5;
    const double bboxArea = std::max(1.0, w * h);
    const double areaRatio = polyArea / bboxArea;

    // Reject wild squiggles with low enclosed area
    if (areaRatio < 0.34) return false;

    const double cx = (minX + maxX) * 0.5;
    const double cy = (minY + maxY) * 0.5;
    const double rx = w * 0.5;
    const double ry = h * 0.5;

    // 2) Rectangle / Square (high edge adherence + high area fill ratio ~1.0)
    int nearEdge = 0;
    const double edgeTol = std::max(11.0, diag * 0.075);
    for (const auto& pt : pts) {
        const double d = std::min({std::abs(pt.x - minX), std::abs(pt.x - maxX),
                                   std::abs(pt.y - minY), std::abs(pt.y - maxY)});
        if (d <= edgeTol) ++nearEdge;
    }
    const double edgeFrac = static_cast<double>(nearEdge) / pts.size();
    if (areaRatio >= 0.80 && edgeFrac >= 0.84) {
        double x1 = minX, y1 = minY, x2 = maxX, y2 = maxY;
        if (std::abs(w - h) / std::max(w, h) <= 0.18) {
            const double side = (w + h) * 0.5;
            x1 = cx - side * 0.5; y1 = cy - side * 0.5;
            x2 = cx + side * 0.5; y2 = cy + side * 0.5;
        }
        outShape = BoardItem{};
        outShape.kind = BoardItem::Kind::Shape;
        outShape.shapeType = "rect";
        outShape.x1 = x1; outShape.y1 = y1; outShape.x2 = x2; outShape.y2 = y2;
        outShape.color = stroke.color; outShape.width = stroke.width;
        outShape.opacity = stroke.opacity; outShape.style = stroke.style;
        return true;
    }

    // 3) Triangle (area ratio near ~0.5, points hug the 3 canonical edges OR 3-corner hull)
    if (areaRatio >= 0.36 && areaRatio <= 0.66) {
        const QPointF tTop(cx, minY);
        const QPointF tR(maxX, maxY);
        const QPointF tL(minX, maxY);
        int nearTri = 0;
        const double triTol = std::max(14.0, diag * 0.10);
        for (const auto& pt : pts) {
            const double d = std::min({
                distPointToSegment(pt.x, pt.y, tTop.x(), tTop.y(), tR.x(), tR.y()),
                distPointToSegment(pt.x, pt.y, tR.x(), tR.y(), tL.x(), tL.y()),
                distPointToSegment(pt.x, pt.y, tL.x(), tL.y(), tTop.x(), tTop.y())
            });
            if (d <= triTol) ++nearTri;
        }
        if (static_cast<double>(nearTri) / pts.size() >= 0.78) {
            outShape = BoardItem{};
            outShape.kind = BoardItem::Kind::Shape;
            outShape.shapeType = "triangle";
            outShape.x1 = minX; outShape.y1 = minY; outShape.x2 = maxX; outShape.y2 = maxY;
            outShape.color = stroke.color; outShape.width = stroke.width;
            outShape.opacity = stroke.opacity; outShape.style = stroke.style;
            return true;
        }
    }

    // 4) Circle / Ellipse (normalized radial distance near 1.0 with low variance)
    double sumR = 0.0;
    QVector<double> radii;
    radii.reserve(pts.size());
    for (const auto& pt : pts) {
        const double nx = (pt.x - cx) / rx;
        const double ny = (pt.y - cy) / ry;
        const double rn = std::hypot(nx, ny);
        radii.append(rn);
        sumR += rn;
    }
    const double meanR = sumR / radii.size();
    double varSum = 0.0;
    for (double rn : radii) varSum += (rn - meanR) * (rn - meanR);
    const double stdR = std::sqrt(varSum / radii.size());
    if (meanR > 0.70 && (stdR / meanR) <= 0.16 && areaRatio >= 0.62 && areaRatio <= 0.88) {
        double x1 = minX, y1 = minY, x2 = maxX, y2 = maxY;
        if (std::abs(w - h) / std::max(w, h) <= 0.18) {
            const double d = (w + h) * 0.5;
            x1 = cx - d * 0.5; y1 = cy - d * 0.5;
            x2 = cx + d * 0.5; y2 = cy + d * 0.5;
        }
        outShape = BoardItem{};
        outShape.kind = BoardItem::Kind::Shape;
        outShape.shapeType = "ellipse";
        outShape.x1 = x1; outShape.y1 = y1; outShape.x2 = x2; outShape.y2 = y2;
        outShape.color = stroke.color; outShape.width = stroke.width;
        outShape.opacity = stroke.opacity; outShape.style = stroke.style;
        return true;
    }

    return false;
}

void SlateCanvas::resetInkFilter(const QPointF& worldPos, double pressure, double tilt) {
    filterPos2D_.reset();
    filterPressure_.reset();
    filterTilt_.reset();
    filterLastMs_ = clock_.elapsed();
    filterPos2D_.filter(worldPos, 0.016, 3.0, 0.03);
    filterPressure_.filter(pressure, 0.016, 8.0, 0.08);
    filterTilt_.filter(tilt, 0.016, 5.0, 0.05);
    prevFilteredWorld_ = worldPos;
    strokeVelWorldPerMs_ = QPointF(0.0, 0.0);
    hasPredictedTip_ = false;
    activeStrokePrevDirtyRect_ = QRect();
}

StrokePoint SlateCanvas::filterInkSample(const QPointF& rawWorld, double rawPressure, double rawTilt) {
    const qint64 nowMs = clock_.elapsed();
    const double dtMs = std::max(1.0, static_cast<double>(nowMs - filterLastMs_));
    const double dtSec = dtMs / 1000.0;
    filterLastMs_ = nowMs;

    const double stab = smoothInk ? std::clamp(strokeStabilizer, 0.0, 1.0) : 0.0;
    QPointF outWorld = rawWorld;
    double outP = rawPressure;
    double outT = rawTilt;

    if (stab > 0.01) {
        const double minCut = 6.0 - 4.8 * stab;   // 6.0 Hz (raw-like) .. 1.2 Hz (caligraphy smooth)
        const double beta = 0.055 - 0.045 * stab; // coupled 2D isotropic speed preserves straight diagonals
        outWorld = filterPos2D_.filter(rawWorld, dtSec, minCut, beta);
        outP = std::clamp(filterPressure_.filter(rawPressure, dtSec, 12.0, 0.25), 0.12, 1.0);
    }

    const QPointF instVel = (outWorld - prevFilteredWorld_) / std::max(4.0, dtMs);
    strokeVelWorldPerMs_ = strokeVelWorldPerMs_ * 0.45 + instVel * 0.55;
    prevFilteredWorld_ = outWorld;

    return {outWorld.x(), outWorld.y(), outP, outT};
}

void SlateCanvas::updateInkPrediction() {
    hasPredictedTip_ = false;
    if (!activeStroke_ || !inkPrediction || !smoothInk || activeStroke_->points.size() < 3) return;
    const auto& pts = activeStroke_->points;
    const int n = pts.size();
    const QPointF pPrev(pts[n - 3].x, pts[n - 3].y);
    const QPointF pMid(pts[n - 2].x, pts[n - 2].y);
    const QPointF pCur(pts[n - 1].x, pts[n - 1].y);

    const QPointF d1 = pMid - pPrev;
    const QPointF d2 = pCur - pMid;
    const double l1 = std::hypot(d1.x(), d1.y());
    const double l2 = std::hypot(d2.x(), d2.y());
    const double speed = std::hypot(strokeVelWorldPerMs_.x(), strokeVelWorldPerMs_.y());
    if (l1 < 0.8 || l2 < 0.8 || speed < 0.06) return;

    const double cosTurn = (d1.x() * d2.x() + d1.y() * d2.y()) / (l1 * l2);
    const double turnGain = std::clamp((cosTurn - 0.35) / 0.65, 0.0, 1.0);
    if (turnGain <= 0.05) return;

    const double horizonMs = 9.5 * turnGain;
    QPointF ext = strokeVelWorldPerMs_ * horizonMs;
    const double maxExt = 14.0 / std::max(0.25, zoom);
    const double extLen = std::hypot(ext.x(), ext.y());
    if (extLen < 0.6 / zoom) return;
    if (extLen > maxExt) ext *= (maxExt / extLen);

    predictedTip_ = {pCur.x() + ext.x(), pCur.y() + ext.y(),
                     std::max(0.15, pts[n - 1].pressure * 0.90), pts[n - 1].tilt};
    hasPredictedTip_ = true;
}

void SlateCanvas::trySnapActiveStroke() {
    if (!activeStroke_) return;
    const bool isHl = (activeStroke_->penType == "highlighter");
    if (isHl ? !highlighterSnap : !shapeSnap) return;
    BoardItem snapped;
    if (detectSnappedShape(*activeStroke_, snapped)) {
        if (isHl) snapped.penType = QStringLiteral("highlighter");
        activeShape_ = std::make_shared<BoardItem>(snapped);
        activeStroke_.reset();
        hasPredictedTip_ = false;
        activeStrokePrevDirtyRect_ = QRect();
        invalidateStaticCache();
        update();
    }
}

void SlateCanvas::applyPartialEraserAt(const QPointF& worldPos) {
    bool anyChanged = false;
    QVector<std::shared_ptr<BoardItem>> nextItems;
    nextItems.reserve(items.size() + 4);

    for (const auto& it : items) {
        if (!it || lockedIds.contains(it->id)) {
            nextItems.append(it);
            continue;
        }
        if (it->kind != BoardItem::Kind::Stroke) {
            const bool hit = (it->kind == BoardItem::Kind::Shape)
                                 ? shapeHitsEraser(*it, worldPos, eraserRadius)
                                 : it->boundingRect().adjusted(-eraserRadius * 0.5, -eraserRadius * 0.5,
                                                               eraserRadius * 0.5, eraserRadius * 0.5).contains(worldPos);
            if (hit) {
                if (!eraseUndoPushed_) { pushUndo(); eraseUndoPushed_ = true; }
                anyChanged = true;
            } else {
                nextItems.append(it);
            }
            continue;
        }

        const double hitR = eraserRadius + it->width * 0.4;
        if (!strokeHitsEraser(*it, worldPos, eraserRadius)) {
            nextItems.append(it);
            continue;
        }

        if (!eraseUndoPushed_) { pushUndo(); eraseUndoPushed_ = true; }
        anyChanged = true;

        // Densify any long segments that cross the eraser circle so sparse lines split cleanly
        QVector<StrokePoint> densePts;
        densePts.reserve(it->points.size() * 2);
        for (int i = 0; i < it->points.size(); ++i) {
            if (i > 0) {
                const auto& a = it->points[i - 1];
                const auto& b = it->points[i];
                const double segLen = std::hypot(b.x - a.x, b.y - a.y);
                const double step = std::max(4.0, hitR * 0.45);
                if (segLen > step && distPointToSegment(worldPos.x(), worldPos.y(), a.x, a.y, b.x, b.y) <= hitR) {
                    const int subs = static_cast<int>(std::ceil(segLen / step));
                    for (int s = 1; s < subs; ++s) {
                        const double t = static_cast<double>(s) / subs;
                        densePts.append({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                                         a.pressure + (b.pressure - a.pressure) * t});
                    }
                }
            }
            densePts.append(it->points[i]);
        }

        QVector<StrokePoint> currentRun;
        bool reusedOriginalId = false;
        auto flushRun = [&]() {
            if (currentRun.size() >= 2) {
                auto part = it->clone();
                if (reusedOriginalId) part->id = newId();
                reusedOriginalId = true;
                part->points = currentRun;
                part->invalidateGeometry();
                nextItems.append(part);
            }
            currentRun.clear();
        };

        for (const auto& pt : densePts) {
            const bool inside = std::hypot(pt.x - worldPos.x(), pt.y - worldPos.y()) <= hitR;
            if (inside) flushRun();
            else currentRun.append(pt);
        }
        flushRun();
    }

    if (anyChanged) {
        items = std::move(nextItems);
        markSpatialDirty();
        emit boardModified();
        update();
    }
}

void SlateCanvas::applyEraserAt(const QPointF& worldPos) {
    if (eraserMode == "partial") {
        applyPartialEraserAt(worldPos);
        return;
    }
    const double pad = eraserRadius + 24.0;
    const QRectF queryBox(worldPos.x() - pad, worldPos.y() - pad, pad * 2.0, pad * 2.0);
    const auto candidates = querySpatialIndices(queryBox);
    if (!eraserFadePreview) {
        QSet<QString> toDelete;
        for (int idx : candidates) {
            if (idx < 0 || idx >= items.size()) continue;
            const auto& it = items[idx];
            if (!it || lockedIds.contains(it->id)) continue;
            bool hit = false;
            if (it->kind == BoardItem::Kind::Stroke) {
                hit = strokeHitsEraser(*it, worldPos, eraserRadius);
            } else if (it->kind == BoardItem::Kind::Shape) {
                hit = shapeHitsEraser(*it, worldPos, eraserRadius);
            } else {
                hit = it->boundingRect().adjusted(-eraserRadius * 0.5, -eraserRadius * 0.5,
                                                  eraserRadius * 0.5, eraserRadius * 0.5).contains(worldPos);
            }
            if (hit) toDelete.insert(it->id);
        }
        if (!toDelete.isEmpty()) {
            pushUndo();
            items.erase(std::remove_if(items.begin(), items.end(), [&](const auto& it) {
                return it && toDelete.contains(it->id);
            }), items.end());
            markSpatialDirty();
            emit boardModified();
            update();
        }
        return;
    }
    bool changed = false;
    for (int idx : candidates) {
        if (idx < 0 || idx >= items.size()) continue;
        const auto& it = items[idx];
        if (!it || lockedIds.contains(it->id) || erasePendingIds_.contains(it->id)) continue;
        bool hit = false;
        if (it->kind == BoardItem::Kind::Stroke) {
            hit = strokeHitsEraser(*it, worldPos, eraserRadius);
        } else if (it->kind == BoardItem::Kind::Shape) {
            hit = shapeHitsEraser(*it, worldPos, eraserRadius);
        } else {
            hit = it->boundingRect().adjusted(-eraserRadius * 0.5, -eraserRadius * 0.5,
                                              eraserRadius * 0.5, eraserRadius * 0.5).contains(worldPos);
        }
        if (hit) { erasePendingIds_.insert(it->id); changed = true; }
    }
    if (changed) update();
}

void SlateCanvas::finishErase() {
    if (!erasePendingIds_.isEmpty()) {
        pushUndo();
        items.erase(std::remove_if(items.begin(), items.end(), [&](const auto& it) {
            return it && erasePendingIds_.contains(it->id);
        }), items.end());
        erasePendingIds_.clear();
        markSpatialDirty();
        emit boardModified();
    }
    eraseInProgress_ = false;
    update();
}

void SlateCanvas::maybeExpandContinuousPages(double worldY) {
    if (layoutMode != "continuous") return;
    const auto rects = getPageRects();
    if (rects.isEmpty()) return;
    if (worldY > rects.last().bottom() - 180.0) {
        pageCount += 1;
        emit pdfPagesChanged(currentPageIdx, pageCount);
        emit scrollChanged();
        update();
    }
}

void SlateCanvas::handlePress(const QPointF& screenPos, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods, double pressure, bool isEraserTip, double tilt) {
    if (inlineEditor_) {
        commitInlineEdit(false);
        setFocus();
        return;
    }
    setFocus();
    emit canvasClicked();
    const QPointF worldPos = screenToWorld(screenPos);
    hoverWorld_ = worldPos;

    auto insideAnyPage = [this](const QPointF& wp) {
        if (hasPdf()) {
            if (layoutMode == "infinite") return true;
            for (const auto& pg : pdfPageItems()) {
                if (QRectF(pg->x, pg->y, pg->w, pg->h).contains(wp)) return true;
            }
            return false;
        }
        if (!isPagedMode()) return true;
        for (const auto& pr : getPageRects()) {
            if (pr.contains(wp)) return true;
        }
        return false;
    };

    if (buttons & Qt::MiddleButton) {
        panning_ = true;
        panLastScreen_ = screenPos;
        beginCameraMotion();
        return;
    }

    const QString et = isEraserTip ? "eraser" : effectiveTool();
    pendingLinkPress_ = QPdfLink{};
    if ((buttons & Qt::LeftButton) && hasLivePdfDoc() && !isEraserTip) {
        if (mods.testFlag(Qt::ControlModifier)) {
            if (followPdfLinkAtWorldPos(worldPos)) return;
        } else if (et == "pan" || (et == "select" && !hitTest(worldPos, false))) {
            const QPdfLink link = pdfLinkAtWorldPos(worldPos);
            if (link.isValid()) {
                pendingLinkPress_ = link;
                pendingLinkScreenPos_ = screenPos;
            }
        }
    }
    if (et == "pan") {
        panning_ = true;
        panLastScreen_ = screenPos;
        beginCameraMotion();
        return;
    }
    if (et == "snip") {
        snipActive_ = true;
        snipStartScreen_ = screenPos;
        snipEndScreen_ = screenPos;
        update();
        return;
    }
    if (cropActive_) {
        if (auto cropImg = activeCropImage()) {
            bool insideBody = false;
            const auto ch = hitTestCropHandle(screenPos, &insideBody);
            if (ch != ResizeCorner::None || insideBody) {
                cropDragHandle_ = ch;
                cropDraggingInside_ = (ch == ResizeCorner::None && insideBody);
                cropDragStartUV_ = worldToCropUV(*cropImg, worldPos);
                cropStartNormRect_ = cropNormRect_;
                return;
            }
            cancelImageCrop();
        } else {
            cancelImageCrop();
        }
    }
    if (et == "laser") {
        laserTrail_.append({screenPos, clock_.elapsed(), true});
        if (!trailTimer_.isActive()) trailTimer_.start();
        update();
        return;
    }
    if (et == "eraser") {
        eraseInProgress_ = true;
        eraseUndoPushed_ = false;
        erasePendingIds_.clear();
        eraseLastWorld_ = worldPos;
        eraserTrail_.append({screenPos, clock_.elapsed(), true});
        if (!trailTimer_.isActive()) trailTimer_.start();
        applyEraserAt(worldPos);
        update();
        return;
    }
    if (et == "spacer") {
        spacingActive_ = true;
        spacerAnchorY_ = worldPos.y();
        spacerDeltaY_ = 0.0;
        spacerUndoPushed_ = false;
        spacerDragTargets_.clear();
        for (const auto& it : items) {
            if (!it || lockedIds.contains(it->id)) continue;
            const QRectF br = it->boundingRect();
            if (br.center().y() >= spacerAnchorY_ || br.top() >= spacerAnchorY_ - 4.0) {
                spacerDragTargets_.append({it, it->clone()});
            }
        }
        update();
        return;
    }
    if (et == "pen" || et == "highlighter" || et == "rainbow") {
        if (!insideAnyPage(worldPos)) return;
        endCameraMotion();
        const bool isRainbow = (et == "rainbow") ||
                               (et == "pen" && strokeColor.compare("rainbow", Qt::CaseInsensitive) == 0);
        const QString resolvedPenType = isRainbow ? QStringLiteral("rainbow")
                                        : (et == "highlighter") ? QStringLiteral("highlighter")
                                        : QStringLiteral("pen");
        activeStroke_ = std::make_shared<BoardItem>();
        activeStroke_->kind = BoardItem::Kind::Stroke;
        activeStroke_->penType = resolvedPenType;
        if (et == "highlighter") {
            activeStroke_->color = highlighterColor;
            activeStroke_->width = highlighterWidth;
            activeStroke_->opacity = highlighterOpacity;
            activeStroke_->style = "solid";
        } else {
            activeStroke_->color = isRainbow ? QStringLiteral("#38BDF8") : strokeColor;
            activeStroke_->width = strokeWidth;
            activeStroke_->opacity = strokeOpacity;
            activeStroke_->style = strokeStyle;
        }
        resetInkFilter(worldPos, pressure, tilt);
        activeStroke_->points.append({worldPos.x(), worldPos.y(), pressure, tilt});
        snapAnchorScreen_ = screenPos;
        if ((et == "highlighter" && highlighterSnap) || (et != "highlighter" && shapeSnap)) snapTimer_.start();
        update();
        return;
    }
    if (et == "shape" || et == "rect" || et == "ellipse" || et == "diamond" ||
        et == "triangle" || et == "line" || et == "arrow" || et == "coord2d" || et == "coord3d") {
        if (!insideAnyPage(worldPos)) return;
        activeShape_ = std::make_shared<BoardItem>();
        activeShape_->kind = BoardItem::Kind::Shape;
        activeShape_->shapeType = (et == "shape") ? shapeType : et;
        activeShape_->x1 = worldPos.x();
        activeShape_->y1 = worldPos.y();
        activeShape_->x2 = worldPos.x();
        activeShape_->y2 = worldPos.y();
        activeShape_->color = (strokeColor.compare("rainbow", Qt::CaseInsensitive) == 0)
                                  ? theme_.text.name()
                                  : strokeColor;
        activeShape_->fillColor = fillColor;
        activeShape_->width = strokeWidth;
        activeShape_->opacity = strokeOpacity;
        activeShape_->style = strokeStyle;
        update();
        return;
    }
    if (et == "note") {
        if (!insideAnyPage(worldPos)) return;
        pushUndo();
        const auto& pair = stickyColors()[noteColorIdx % stickyColors().size()];
        auto it = std::make_shared<BoardItem>();
        it->kind = BoardItem::Kind::Note;
        it->x = worldPos.x() - 105.0;
        it->y = worldPos.y() - 95.0;
        it->w = 210.0;
        it->h = 190.0;
        it->text = "";
        it->bgColor = pair.first;
        it->textColor = pair.second;
        it->fontSize = noteFontSize;
        items.append(it);
        markSpatialDirty();
        selectedIds = {it->id};
        emit selectionChanged(1);
        emit boardModified();
        update();
        startInlineEdit(it, true);
        return;
    }
    if (et == "text") {
        if (!insideAnyPage(worldPos)) return;
        auto it = std::make_shared<BoardItem>();
        it->kind = BoardItem::Kind::Text;
        it->x = worldPos.x();
        it->y = worldPos.y();
        it->text = "";
        it->color = (strokeColor.compare("rainbow", Qt::CaseInsensitive) == 0)
                        ? theme_.text.name()
                        : strokeColor;
        it->fontSize = textSize;
        it->bold = textBold;
        it->fontFamily = textFont;
        startInlineEdit(it, true);
        return;
    }

    // Select tool: check corner/edge resize handles for ANY selection (single or group) first
    const auto corner = hitTestSelectionHandle(screenPos);
    if (corner != ResizeCorner::None) {
        resizingSelection_ = true;
        resizeCorner_ = corner;
        resizeStartRect_ = selectedBounds();
        resizeStartItems_.clear();
        for (const auto& it : items) {
            if (it && selectedIds.contains(it->id) && !lockedIds.contains(it->id)) {
                resizeStartItems_.append({it, it->clone()});
            }
        }
        if (corner == ResizeCorner::Rotate) {
            rotatePivot_ = resizeStartRect_.center();
            rotateStartAngleDeg_ = std::atan2(worldPos.y() - rotatePivot_.y(), worldPos.x() - rotatePivot_.x()) * 180.0 / 3.14159265358979323846;
            rotateCurrentDeltaDeg_ = 0.0;
        }
        resizeUndoPushed_ = false;
        return;
    }

    // Shift+Click toggles hit item in/out of selection
    if (mods.testFlag(Qt::ShiftModifier)) {
        if (auto hit = hitTest(worldPos, false)) {
            if (selectedIds.contains(hit->id)) {
                selectedIds.remove(hit->id);
            } else {
                selectedIds.insert(hit->id);
            }
            emit selectionChanged(static_cast<int>(selectedIds.size()));
            update();
            return;
        }
    }

    // Move directly when dragging anywhere inside the existing selection box (great for hollow shapes & groups!)
    const QRectF selBox = selectedBounds();
    if (!selBox.isEmpty() && selBox.adjusted(-8, -8, 8, 8).contains(worldPos)) {
        draggingSelection_ = true;
        dragLastWorld_ = worldPos;
        dragUndoPushed_ = false;
        return;
    }

    auto hit = hitTest(worldPos, false);
    if (hit) {
        if (!selectedIds.contains(hit->id)) {
            selectedIds = {hit->id};
            emit selectionChanged(1);
        }
        draggingSelection_ = true;
        dragLastWorld_ = worldPos;
        dragUndoPushed_ = false;
    } else {
        selectedIds.clear();
        emit selectionChanged(0);
        marqueeActive_ = true;
        marqueeStart_ = screenPos;
        marqueeEnd_ = screenPos;
        lassoPoints_.clear();
        if (selectMode == "lasso") lassoPoints_.append(screenPos);
    }
    update();
}

void SlateCanvas::handleMove(const QPointF& screenPos, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods, double pressure, bool isEraserTip, double tilt) {
    const QPointF worldPos = screenToWorld(screenPos);
    hoverWorld_ = worldPos;

    if (panning_) {
        const QPointF delta = screenPos - panLastScreen_;
        panLastScreen_ = screenPos;
        scrollBy(delta.x(), delta.y());
        return;
    }
    if (cropActive_ && (cropDragHandle_ != ResizeCorner::None || cropDraggingInside_)) {
        if (auto cropImg = activeCropImage()) {
            const QPointF uv = worldToCropUV(*cropImg, worldPos);
            constexpr double kMinUV = 0.05;
            QRectF nr = cropStartNormRect_;
            if (cropDraggingInside_) {
                const double dx = uv.x() - cropDragStartUV_.x();
                const double dy = uv.y() - cropDragStartUV_.y();
                const double nx = std::clamp(nr.left() + dx, 0.0, 1.0 - nr.width());
                const double ny = std::clamp(nr.top() + dy, 0.0, 1.0 - nr.height());
                nr.moveTo(nx, ny);
            } else {
                const bool dragL = (cropDragHandle_ == ResizeCorner::Left || cropDragHandle_ == ResizeCorner::TopLeft || cropDragHandle_ == ResizeCorner::BottomLeft);
                const bool dragR = (cropDragHandle_ == ResizeCorner::Right || cropDragHandle_ == ResizeCorner::TopRight || cropDragHandle_ == ResizeCorner::BottomRight);
                const bool dragT = (cropDragHandle_ == ResizeCorner::Top || cropDragHandle_ == ResizeCorner::TopLeft || cropDragHandle_ == ResizeCorner::TopRight);
                const bool dragB = (cropDragHandle_ == ResizeCorner::Bottom || cropDragHandle_ == ResizeCorner::BottomLeft || cropDragHandle_ == ResizeCorner::BottomRight);
                if (dragL) nr.setLeft(std::clamp(uv.x(), 0.0, nr.right() - kMinUV));
                if (dragR) nr.setRight(std::clamp(uv.x(), nr.left() + kMinUV, 1.0));
                if (dragT) nr.setTop(std::clamp(uv.y(), 0.0, nr.bottom() - kMinUV));
                if (dragB) nr.setBottom(std::clamp(uv.y(), nr.top() + kMinUV, 1.0));
            }
            cropNormRect_ = nr;
            update();
            return;
        }
    }
    if (snipActive_) {
        snipEndScreen_ = screenPos;
        update();
        return;
    }
    if (resizingSelection_ && resizeCorner_ == ResizeCorner::Rotate && !resizeStartItems_.isEmpty()) {
        if (!resizeUndoPushed_) { pushUndo(); resizeUndoPushed_ = true; }
        const double curDeg = std::atan2(worldPos.y() - rotatePivot_.y(), worldPos.x() - rotatePivot_.x()) * 180.0 / 3.14159265358979323846;
        double delta = curDeg - rotateStartAngleDeg_;
        while (delta > 180.0) delta -= 360.0;
        while (delta <= -180.0) delta += 360.0;
        if (mods.testFlag(Qt::ShiftModifier)) {
            delta = std::round(delta / 15.0) * 15.0;
        }
        rotateCurrentDeltaDeg_ = delta;
        for (const auto& target : resizeStartItems_) {
            const auto& it = target.live;
            const auto& orig = target.orig;
            if (!it || !orig) continue;
            QImage keptImg = std::move(it->cachedImage);
            *it = *orig->clone();
            it->cachedImage = std::move(keptImg);
            it->rotateAround(rotatePivot_, delta);
        }
        emit boardModified();
        update();
        return;
    }
    if (resizingSelection_ && resizeCorner_ != ResizeCorner::None && !resizeStartItems_.isEmpty()) {
        if (!resizeUndoPushed_) { pushUndo(); resizeUndoPushed_ = true; }
        const QRectF r0 = resizeStartRect_;
        const double w0 = std::max(1.0, r0.width());
        const double h0 = std::max(1.0, r0.height());
        const double aspect = w0 / h0;
        const bool freeResize = mods.testFlag(Qt::ShiftModifier);

        QRectF r = r0;
        QPointF anchor;
        if (resizeCorner_ == ResizeCorner::BottomRight) {
            anchor = r0.topLeft();
            double nw = std::max(18.0, worldPos.x() - r0.left());
            double nh = freeResize ? std::max(18.0, worldPos.y() - r0.top()) : nw / aspect;
            r.setWidth(nw); r.setHeight(nh);
        } else if (resizeCorner_ == ResizeCorner::BottomLeft) {
            anchor = r0.topRight();
            double nw = std::max(18.0, r0.right() - worldPos.x());
            double nh = freeResize ? std::max(18.0, worldPos.y() - r0.top()) : nw / aspect;
            r.setLeft(r0.right() - nw); r.setHeight(nh);
        } else if (resizeCorner_ == ResizeCorner::TopRight) {
            anchor = r0.bottomLeft();
            double nw = std::max(18.0, worldPos.x() - r0.left());
            double nh = freeResize ? std::max(18.0, r0.bottom() - worldPos.y()) : nw / aspect;
            r.setWidth(nw); r.setTop(r0.bottom() - nh);
        } else if (resizeCorner_ == ResizeCorner::TopLeft) {
            anchor = r0.bottomRight();
            double nw = std::max(18.0, r0.right() - worldPos.x());
            double nh = freeResize ? std::max(18.0, r0.bottom() - worldPos.y()) : nw / aspect;
            r.setLeft(r0.right() - nw); r.setTop(r0.bottom() - nh);
        } else if (resizeCorner_ == ResizeCorner::Top) {
            anchor = QPointF(r0.center().x(), r0.bottom());
            double nh = std::max(18.0, r0.bottom() - worldPos.y());
            r.setTop(r0.bottom() - nh);
        } else if (resizeCorner_ == ResizeCorner::Bottom) {
            anchor = QPointF(r0.center().x(), r0.top());
            double nh = std::max(18.0, worldPos.y() - r0.top());
            r.setHeight(nh);
        } else if (resizeCorner_ == ResizeCorner::Left) {
            anchor = QPointF(r0.right(), r0.center().y());
            double nw = std::max(18.0, r0.right() - worldPos.x());
            r.setLeft(r0.right() - nw);
        } else if (resizeCorner_ == ResizeCorner::Right) {
            anchor = QPointF(r0.left(), r0.center().y());
            double nw = std::max(18.0, worldPos.x() - r0.left());
            r.setWidth(nw);
        }

        const double sx = std::max(0.05, r.width() / w0);
        const double sy = std::max(0.05, r.height() / h0);
        const double sAvg = (sx + sy) * 0.5;
        auto scaleX = [&](double x) { return anchor.x() + (x - anchor.x()) * sx; };
        auto scaleY = [&](double y) { return anchor.y() + (y - anchor.y()) * sy; };

        for (const auto& target : resizeStartItems_) {
            const auto& it = target.live;
            const auto& orig = target.orig;
            if (!it || !orig) continue;
            switch (it->kind) {
                case BoardItem::Kind::Stroke:
                    it->points.resize(orig->points.size());
                    for (int i = 0; i < orig->points.size(); ++i) {
                        it->points[i].x = scaleX(orig->points[i].x);
                        it->points[i].y = scaleY(orig->points[i].y);
                        it->points[i].pressure = orig->points[i].pressure;
                    }
                    it->width = std::max(0.8, orig->width * sAvg);
                    break;
                case BoardItem::Kind::Shape:
                    it->x1 = scaleX(orig->x1); it->y1 = scaleY(orig->y1);
                    it->x2 = scaleX(orig->x2); it->y2 = scaleY(orig->y2);
                    it->width = std::max(0.8, orig->width * sAvg);
                    break;
                case BoardItem::Kind::Note:
                case BoardItem::Kind::Image: {
                    const double nx1 = scaleX(orig->x);
                    const double ny1 = scaleY(orig->y);
                    const double nx2 = scaleX(orig->x + orig->w);
                    const double ny2 = scaleY(orig->y + orig->h);
                    it->x = std::min(nx1, nx2);
                    it->y = std::min(ny1, ny2);
                    it->w = std::max(18.0, std::abs(nx2 - nx1));
                    it->h = std::max(18.0, std::abs(ny2 - ny1));
                    break;
                }
                case BoardItem::Kind::Text:
                    it->x = scaleX(orig->x);
                    it->y = scaleY(orig->y);
                    it->fontSize = std::clamp(qRound(orig->fontSize * sAvg), 8, 240);
                    break;
            }
            it->invalidateGeometry();
        }
        emit boardModified();
        update();
        return;
    }
    if (draggingSelection_) {
        if (!dragUndoPushed_) { pushUndo(); dragUndoPushed_ = true; }
        const QPointF delta = worldPos - dragLastWorld_;
        dragLastWorld_ = worldPos;
        for (const auto& it : items) {
            if (it && selectedIds.contains(it->id) && !lockedIds.contains(it->id)) {
                it->translate(delta.x(), delta.y());
            }
        }
        emit boardModified();
        update();
        return;
    }
    if (marqueeActive_) {
        marqueeEnd_ = screenPos;
        if (selectMode == "lasso") lassoPoints_.append(screenPos);
        update();
        return;
    }
    if (activeStroke_) {
        if (hasPdf() && layoutMode != "infinite") {
            bool insidePage = false;
            for (const auto& pg : pdfPageItems()) {
                if (QRectF(pg->x, pg->y, pg->w, pg->h).contains(worldPos)) { insidePage = true; break; }
            }
            if (!insidePage) {
                if (activeStroke_->points.size() >= 2) {
                    pushUndo();
                    items.append(activeStroke_);
                    markSpatialDirty();
                    emit boardModified();
                }
                activeStroke_.reset();
                hasPredictedTip_ = false;
                activeStrokePrevDirtyRect_ = QRect();
                invalidateStaticCache();
                update();
                return;
            }
        } else if (!hasPdf() && isPagedMode()) {
            bool insidePage = false;
            for (const auto& pr : getPageRects()) {
                if (pr.contains(worldPos)) { insidePage = true; break; }
            }
            if (!insidePage) {
                // Split stroke cleanly at inter-page gap instead of bridging across dead space
                if (activeStroke_->points.size() >= 2) {
                    pushUndo();
                    items.append(activeStroke_);
                    markSpatialDirty();
                    emit boardModified();
                }
                activeStroke_.reset();
                hasPredictedTip_ = false;
                activeStrokePrevDirtyRect_ = QRect();
                invalidateStaticCache();
                maybeExpandContinuousPages(worldPos.y());
                update();
                return;
            }
        }
        const StrokePoint filtered = filterInkSample(worldPos, pressure, tilt);
        const auto& pts = activeStroke_->points;
        const double minDist = 0.45 / std::max(0.25, zoom);
        const double dLast = pts.isEmpty() ? 999.0 : std::hypot(filtered.x - pts.last().x, filtered.y - pts.last().y);
        const double dPres = pts.isEmpty() ? 1.0 : std::abs(filtered.pressure - pts.last().pressure);
        const double dTilt = pts.isEmpty() ? 1.0 : std::abs(filtered.tilt - pts.last().tilt);
        if (dLast >= minDist || dPres >= 0.03 || dTilt >= 0.03) {
            activeStroke_->points.append(filtered);
            activeStroke_->invalidateGeometry();
        }
        updateInkPrediction();

        const bool snapActive = (activeStroke_->penType == "highlighter") ? highlighterSnap : shapeSnap;
        if (snapActive && QLineF(screenPos, snapAnchorScreen_).length() > 4.5) {
            snapAnchorScreen_ = screenPos;
            snapTimer_.start();
        }
        maybeExpandContinuousPages(worldPos.y());

        if (!staticSceneCache_.isNull() && activeStroke_->points.size() >= 2) {
            QRectF tipWorld;
            const int startIdx = std::max(0, static_cast<int>(activeStroke_->points.size()) - 6);
            bool firstPt = true;
            for (int idx = startIdx; idx < activeStroke_->points.size(); ++idx) {
                const QPointF pt(activeStroke_->points[idx].x, activeStroke_->points[idx].y);
                tipWorld = firstPt ? QRectF(pt, QSizeF(1, 1)) : tipWorld.united(QRectF(pt, QSizeF(1, 1)));
                firstPt = false;
            }
            if (hasPredictedTip_) {
                tipWorld = tipWorld.united(QRectF(predictedTip_.x, predictedTip_.y, 1, 1));
            }
            const QPointF tl = worldToScreen(tipWorld.topLeft());
            const QPointF br = worldToScreen(tipWorld.bottomRight());
            const int pad = std::max(32, qRound((activeStroke_->width * 3.8 + 36.0) * zoom));
            QRect curDirty = QRectF(tl, br).normalized().toAlignedRect().adjusted(-pad, -pad, pad, pad);
            curDirty = curDirty.intersected(rect());
            QRect updateRegion = activeStrokePrevDirtyRect_.isValid() ? curDirty.united(activeStrokePrevDirtyRect_) : curDirty;
            activeStrokePrevDirtyRect_ = curDirty;
            update(updateRegion.intersected(rect()));
        } else {
            update();
        }
        return;
    }
    if (activeShape_) {
        activeShape_->x2 = worldPos.x();
        activeShape_->y2 = worldPos.y();
        if (mods.testFlag(Qt::ShiftModifier)) {
            const double dx = activeShape_->x2 - activeShape_->x1;
            const double dy = activeShape_->y2 - activeShape_->y1;
            const double m = std::max(std::abs(dx), std::abs(dy));
            activeShape_->x2 = activeShape_->x1 + std::copysign(m, dx);
            activeShape_->y2 = activeShape_->y1 + std::copysign(m, dy);
        }
        update();
        return;
    }
    if (eraseInProgress_ || (isEraserTip && (buttons & Qt::LeftButton))) {
        if (!eraseInProgress_) {
            eraseInProgress_ = true;
            eraseUndoPushed_ = false;
            erasePendingIds_.clear();
            eraseLastWorld_ = worldPos;
            eraserTrail_.append({screenPos, clock_.elapsed(), true});
        } else {
            eraserTrail_.append({screenPos, clock_.elapsed()});
        }
        if (!trailTimer_.isActive()) trailTimer_.start();
        const double dist = std::hypot(worldPos.x() - eraseLastWorld_.x(), worldPos.y() - eraseLastWorld_.y());
        const double step = std::max(6.0, eraserRadius * 0.45);
        const int steps = std::clamp(static_cast<int>(std::ceil(dist / step)), 1, 32);
        for (int s = 1; s <= steps; ++s) {
            const double t = static_cast<double>(s) / steps;
            applyEraserAt(eraseLastWorld_ + (worldPos - eraseLastWorld_) * t);
        }
        eraseLastWorld_ = worldPos;
        update();
        return;
    }
    if (effectiveTool() == "laser" && (buttons & Qt::LeftButton)) {
        laserTrail_.append({screenPos, clock_.elapsed()});
        if (!trailTimer_.isActive()) trailTimer_.start();
        update();
        return;
    }
    if (spacingActive_) {
        spacerDeltaY_ = worldPos.y() - spacerAnchorY_;
        if (!spacerUndoPushed_ && std::abs(spacerDeltaY_) >= 1.5) {
            pushUndo();
            spacerUndoPushed_ = true;
        }
        double maxBottom = -1e18;
        for (const auto& t : spacerDragTargets_) {
            if (!t.live || !t.orig) continue;
            QImage keptImg = std::move(t.live->cachedImage);
            *t.live = *t.orig->clone();
            t.live->cachedImage = std::move(keptImg);
            t.live->translate(0.0, spacerDeltaY_);
            maxBottom = std::max(maxBottom, t.live->boundingRect().bottom());
        }
        if (layoutMode == "continuous" && !hasPdf() && !spacerDragTargets_.isEmpty()) {
            maybeExpandContinuousPages(maxBottom);
        }
        invalidateStaticCache();
        emit boardModified();
        update();
        return;
    }
    if (showEraserCursor_ || effectiveTool() == "spacer") update();
    if (!buttons.testFlag(Qt::LeftButton) && !panning_ && !draggingSelection_ && !resizingSelection_ &&
        !marqueeActive_ && !activeStroke_ && !activeShape_ && !eraseInProgress_) {
        const QString et = effectiveTool();
        const bool overLink = hasLivePdfDoc() &&
                              (mods.testFlag(Qt::ControlModifier) || et == "pan" || (et == "select" && !hitTest(worldPos, false))) &&
                              pdfLinkAtWorldPos(worldPos).isValid();
        if (overLink != linkHovered_) {
            linkHovered_ = overLink;
            if (overLink) {
                setCursor(Qt::PointingHandCursor);
                if (underMouse()) {
                    if (auto* win = window()) {
                        if (auto* wh = win->windowHandle()) wh->setCursor(Qt::PointingHandCursor);
                    }
                }
            } else {
                updateToolCursor(true);
            }
        }
    }
}

void SlateCanvas::handleRelease(const QPointF& releasePos) {
    if (spacingActive_) {
        spacingActive_ = false;
        spacerDragTargets_.clear();
        markSpatialDirty();
        update();
        return;
    }
    if (pendingLinkPress_.isValid()) {
        const QPdfLink link = pendingLinkPress_;
        pendingLinkPress_ = QPdfLink{};
        if ((releasePos - pendingLinkScreenPos_).manhattanLength() <= 5.0) {
            panning_ = false;
            marqueeActive_ = false;
            lassoPoints_.clear();
            activatePdfLink(link);
            updateToolCursor(true);
            update();
            return;
        }
    }
    if (panning_) { panning_ = false; endCameraMotion(); updateToolCursor(); return; }
    if (cropActive_ && (cropDragHandle_ != ResizeCorner::None || cropDraggingInside_)) {
        cropDragHandle_ = ResizeCorner::None;
        cropDraggingInside_ = false;
        updateToolCursor();
        return;
    }
    if (snipActive_) {
        snipActive_ = false;
        const QRectF sr = QRectF(snipStartScreen_, snipEndScreen_).normalized();
        update();
        if (sr.width() >= 12.0 && sr.height() >= 12.0) {
            const QRectF wr(screenToWorld(sr.topLeft()), screenToWorld(sr.bottomRight()));
            const QByteArray png = renderWorldRegionToPng(wr, 2.0, true);
            if (!png.isEmpty()) {
                QImage clipImg;
                if (clipImg.loadFromData(png, "PNG")) {
                    if (auto* cb = QApplication::clipboard()) cb->setImage(clipImg);
                }
                emit regionSnipped(png, wr.size());
            }
        }
        updateToolCursor();
        return;
    }
    if (resizingSelection_) { resizingSelection_ = false; resizeCorner_ = ResizeCorner::None; rotateCurrentDeltaDeg_ = 0.0; resizeStartItems_.clear(); markSpatialDirty(); update(); updateToolCursor(); return; }
    if (draggingSelection_) { draggingSelection_ = false; markSpatialDirty(); update(); updateToolCursor(); return; }
    if (marqueeActive_) {
        marqueeActive_ = false;
        selectedIds.clear();
        constexpr double kMinCoverage = 0.80;
        if (selectMode == "lasso" && lassoPoints_.size() >= 3) {
            QPolygonF worldPoly;
            worldPoly.reserve(lassoPoints_.size());
            for (const auto& sp : lassoPoints_) worldPoly.append(screenToWorld(sp));
            for (const auto& it : items) {
                if (!it || lockedIds.contains(it->id)) continue;
                bool matched = false;
                if (it->kind == BoardItem::Kind::Stroke && !it->points.isEmpty()) {
                    int insideCount = 0;
                    for (const auto& pt : it->points) {
                        if (worldPoly.containsPoint(QPointF(pt.x, pt.y), Qt::OddEvenFill)) ++insideCount;
                    }
                    matched = (static_cast<double>(insideCount) / it->points.size()) >= kMinCoverage;
                } else {
                    const QRectF br = it->boundingRect();
                    if (!br.isEmpty()) {
                        int insideCount = 0;
                        constexpr int kGrid = 5;
                        for (int gy = 0; gy < kGrid; ++gy) {
                            const double y = br.top() + (gy + 0.5) * br.height() / kGrid;
                            for (int gx = 0; gx < kGrid; ++gx) {
                                const double x = br.left() + (gx + 0.5) * br.width() / kGrid;
                                if (worldPoly.containsPoint(QPointF(x, y), Qt::OddEvenFill)) ++insideCount;
                            }
                        }
                        matched = (static_cast<double>(insideCount) / (kGrid * kGrid)) >= kMinCoverage;
                    }
                }
                if (matched) selectedIds.insert(it->id);
            }
            lassoPoints_.clear();
        } else {
            const QRectF sr = QRectF(marqueeStart_, marqueeEnd_).normalized();
            const QRectF wr(screenToWorld(sr.topLeft()), screenToWorld(sr.bottomRight()));
            for (const auto& it : items) {
                if (!it || lockedIds.contains(it->id)) continue;
                bool matched = false;
                if (it->kind == BoardItem::Kind::Stroke && !it->points.isEmpty()) {
                    int insideCount = 0;
                    for (const auto& pt : it->points) {
                        if (wr.contains(QPointF(pt.x, pt.y))) ++insideCount;
                    }
                    matched = (static_cast<double>(insideCount) / it->points.size()) >= kMinCoverage;
                } else {
                    const QRectF br = it->boundingRect();
                    const double area = br.width() * br.height();
                    if (area > 0.0) {
                        const QRectF inter = br.intersected(wr);
                        const double interArea = inter.isEmpty() ? 0.0 : (inter.width() * inter.height());
                        matched = (interArea / area) >= kMinCoverage;
                    }
                }
                if (matched) selectedIds.insert(it->id);
            }
        }
        emit selectionChanged(static_cast<int>(selectedIds.size()));
        update();
        return;
    }
    if (activeStroke_) {
        snapTimer_.stop();
        hasPredictedTip_ = false;
        activeStrokePrevDirtyRect_ = QRect();
        const QPointF relWorld = screenToWorld(releasePos);
        if (!activeStroke_->points.isEmpty()) {
            const auto& last = activeStroke_->points.last();
            if (std::hypot(relWorld.x() - last.x, relWorld.y() - last.y) > (0.15 / std::max(0.25, zoom))) {
                activeStroke_->points.append({relWorld.x(), relWorld.y(), last.pressure, last.tilt});
                activeStroke_->invalidateGeometry();
            }
        }
        if (activeStroke_->points.size() >= 2) {
            pushUndo();
            items.append(activeStroke_);
            markSpatialDirty();
            emit boardModified();
        }
        activeStroke_.reset();
        invalidateStaticCache();
        update();
        return;
    }
    if (activeShape_) {
        pushUndo();
        if (activeShape_->shapeType == "line" && activeShape_->penType == "highlighter") {
            auto hl = std::make_shared<BoardItem>();
            hl->kind = BoardItem::Kind::Stroke;
            hl->penType = "highlighter";
            hl->color = activeShape_->color;
            hl->width = activeShape_->width;
            hl->opacity = activeShape_->opacity;
            hl->style = "solid";
            hl->points = {{activeShape_->x1, activeShape_->y1, 0.7, 0.0},
                          {activeShape_->x2, activeShape_->y2, 0.7, 0.0}};
            hl->invalidateGeometry();
            items.append(hl);
        } else if (activeShape_->shapeType == "coord2d" || activeShape_->shapeType == "coord3d") {
            const double axisW = std::clamp(activeShape_->width * 0.65, 1.2, 2.2);
            auto addArm = [&](double ax1, double ay1, double ax2, double ay2) {
                auto arm = std::make_shared<BoardItem>();
                arm->kind = BoardItem::Kind::Shape;
                arm->shapeType = "arrow";
                arm->x1 = ax1; arm->y1 = ay1;
                arm->x2 = ax2; arm->y2 = ay2;
                arm->color = activeShape_->color;
                arm->width = axisW;
                arm->opacity = activeShape_->opacity;
                arm->style = activeShape_->style;
                arm->invalidateGeometry();
                items.append(arm);
            };
            const double ox = activeShape_->x1;
            const double oy = activeShape_->y1;
            if (activeShape_->shapeType == "coord2d") {
                const double rx = std::max(28.0, std::abs(activeShape_->x2 - ox));
                const double ry = std::max(28.0, std::abs(activeShape_->y2 - oy));
                addArm(ox, oy, ox + rx, oy);
                addArm(ox, oy, ox - rx, oy);
                addArm(ox, oy, ox, oy - ry);
                addArm(ox, oy, ox, oy + ry);
            } else {
                const double rx = std::max(28.0, std::abs(activeShape_->x2 - ox));
                const double ry = std::max(28.0, std::abs(activeShape_->y2 - oy));
                const double rz = std::max(24.0, 0.52 * std::hypot(rx, ry));
                const double zx = rz * 0.78;
                const double zy = rz * 0.62;
                addArm(ox, oy, ox + rx, oy);
                addArm(ox, oy, ox - rx, oy);
                addArm(ox, oy, ox, oy - ry);
                addArm(ox, oy, ox, oy + ry);
                addArm(ox, oy, ox - zx, oy + zy);
                addArm(ox, oy, ox + zx, oy - zy);
            }
        } else {
            activeShape_->invalidateGeometry();
            items.append(activeShape_);
        }
        activeShape_.reset();
        markSpatialDirty();
        emit boardModified();
        update();
        return;
    }
    if (eraseInProgress_) {
        finishErase();
    }
}

void SlateCanvas::syncInlineEditorGeometry() {
    if (!inlineEditor_ || !editingItem_) return;
    QFont f = font();
    if (editingItem_->kind == BoardItem::Kind::Text && !editingItem_->fontFamily.isEmpty()) {
        f.setFamily(editingItem_->fontFamily);
    }
    const double scaledPt = std::max(8.0, editingItem_->fontSize * zoom);
    f.setPointSizeF(scaledPt);
    f.setBold(editingItem_->kind == BoardItem::Kind::Text && editingItem_->bold);
    inlineEditor_->setFont(f);

    if (editingItem_->kind == BoardItem::Kind::Note) {
        const QPointF tl = worldToScreen(QPointF(editingItem_->x + 10.0, editingItem_->y + 10.0));
        const int ew = std::max(80, qRound((editingItem_->w - 20.0) * zoom));
        const int eh = std::max(60, qRound((editingItem_->h - 20.0) * zoom));
        inlineEditor_->setGeometry(qRound(tl.x()), qRound(tl.y()), ew, eh);
    } else {
        const QPointF tl = worldToScreen(QPointF(editingItem_->x, editingItem_->y));
        const QFontMetricsF fm(f);
        const QString cur = inlineEditor_->toPlainText();
        const QRectF br = fm.boundingRect(QRectF(0, 0, 1e6, 1e6), Qt::AlignLeft | Qt::AlignTop,
                                          cur.isEmpty() ? QStringLiteral("Type here...") : cur);
        const int ew = std::max(180, qRound(br.width() + 44.0));
        const int eh = std::max(44, qRound(br.height() + 26.0));
        inlineEditor_->setGeometry(qRound(tl.x()), qRound(tl.y()), ew, eh);
    }
}

void SlateCanvas::startInlineEdit(const std::shared_ptr<BoardItem>& item, bool isNew) {
    if (!item || (item->kind != BoardItem::Kind::Note && item->kind != BoardItem::Kind::Text)) return;
    if (inlineEditor_) commitInlineEdit(false);

    editingItem_ = item;
    editingIsNew_ = isNew;

    inlineEditor_ = new QTextEdit(this);
    inlineEditor_->setAcceptRichText(false);
    inlineEditor_->setPlainText(item->text);
    inlineEditor_->setPlaceholderText(item->kind == BoardItem::Kind::Note ? "Write a note... (Ctrl+Enter to finish)"
                                                                         : "Type text... (Ctrl+Enter to finish)");

    if (item->kind == BoardItem::Kind::Note) {
        inlineEditor_->setStyleSheet(QString(
            "QTextEdit { background: %1; color: %2; border: 2px solid %3; border-radius: 6px; padding: 4px; }"
        ).arg(item->bgColor, item->textColor, theme_.accent.name()));
    } else {
        const QString bg = theme_.isDark ? "rgba(18,20,26,210)" : "rgba(255,255,255,220)";
        inlineEditor_->setStyleSheet(QString(
            "QTextEdit { background: %1; color: %2; border: 1.5px dashed %3; border-radius: 6px; padding: 4px; }"
        ).arg(bg, item->color, theme_.accent.name()));
    }

    syncInlineEditorGeometry();
    connect(inlineEditor_, &QTextEdit::textChanged, this, &SlateCanvas::syncInlineEditorGeometry);
    inlineEditor_->installEventFilter(this);
    emit inlineEditActive(true);
    inlineEditor_->show();
    inlineEditor_->raise();
    inlineEditor_->setFocus();
    if (!item->text.isEmpty()) inlineEditor_->selectAll();
}

void SlateCanvas::commitInlineEdit(bool cancel) {
    if (!inlineEditor_) return;
    QTextEdit* ed = inlineEditor_;
    auto item = editingItem_;
    const bool isNew = editingIsNew_;
    inlineEditor_ = nullptr;
    editingItem_.reset();
    editingIsNew_ = false;
    ed->removeEventFilter(this);
    ed->hide();
    ed->deleteLater();
    emit inlineEditActive(false);

    if (!item) { update(); return; }

    const QString txt = ed->toPlainText();
    const QString trimmed = txt.trimmed();

    if (item->kind == BoardItem::Kind::Text) {
        if (isNew) {
            if (!cancel && !trimmed.isEmpty()) {
                item->text = txt;
                item->invalidateGeometry();
                pushUndo();
                items.append(item);
                markSpatialDirty();
                emit boardModified();
            }
        } else if (!cancel) {
            if (trimmed.isEmpty()) {
                pushUndo();
                items.erase(std::remove_if(items.begin(), items.end(), [&](const auto& x) {
                    return x && x->id == item->id;
                }), items.end());
                selectedIds.remove(item->id);
                markSpatialDirty();
                emit selectionChanged(static_cast<int>(selectedIds.size()));
                emit boardModified();
            } else if (txt != item->text) {
                pushUndo();
                item->text = txt;
                item->invalidateGeometry();
                markSpatialDirty();
                emit boardModified();
            }
        }
    } else if (item->kind == BoardItem::Kind::Note) {
        if (cancel) {
            if (isNew && item->text.isEmpty()) {
                item->text = "Note";
                item->invalidateGeometry();
            }
        } else {
            const QString finalTxt = trimmed.isEmpty() ? QStringLiteral("Note") : txt;
            if (finalTxt != item->text) {
                if (!isNew) pushUndo();
                item->text = finalTxt;
                item->invalidateGeometry();
                markSpatialDirty();
                emit boardModified();
            }
        }
    }
    setFocus();
    updateToolCursor(true);
    update();
}

bool SlateCanvas::eventFilter(QObject* obj, QEvent* event) {
    if (obj == inlineEditor_) {
        if (event->type() == QEvent::KeyPress) {
            auto* ke = static_cast<QKeyEvent*>(event);
            if (ke->key() == Qt::Key_Escape) {
                commitInlineEdit(true);
                return true;
            }
            if ((ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) &&
                ke->modifiers().testFlag(Qt::ControlModifier)) {
                commitInlineEdit(false);
                return true;
            }
        } else if (event->type() == QEvent::FocusOut) {
            auto* fe = static_cast<QFocusEvent*>(event);
            if (fe->reason() != Qt::ActiveWindowFocusReason && fe->reason() != Qt::PopupFocusReason) {
                QTimer::singleShot(0, this, [this]() {
                    if (inlineEditor_ && !inlineEditor_->hasFocus()) commitInlineEdit(false);
                });
            }
        }
    }
    return QWidget::eventFilter(obj, event);
}

void SlateCanvas::tabletEvent(QTabletEvent* event) {
    const Qt::MouseButtons btns = event->buttons();
    const bool physicalEraser = (event->pointerType() == QPointingDevice::PointerType::Eraser);

    auto isToolAction = [](const QString& act) {
        return act == "eraser" || act == "pan" || act == "select" ||
               act == "pen" || act == "highlighter" || act == "laser" || act == "shape";
    };

    QString nextTemp;
    bool mappedPan = false;
    bool mappedEraser = false;
    bool anyMappedBtnDown = false;
    bool hoverActivate = false;

    if (tabletOverrideEnabled) {
        const struct {
            Qt::MouseButton flag;
            int idx;
            QString fallback;
        } btnMap[] = {
            {Qt::MiddleButton, 0, QStringLiteral("eraser")},
            {Qt::RightButton, 1, QStringLiteral("pan")},
            {Qt::BackButton, 2, QStringLiteral("undo")},
        };
        for (const auto& entry : btnMap) {
            const bool nowDown = btns.testFlag(entry.flag);
            const bool wasDown = prevTabletBtns_.testFlag(entry.flag);
            const QString act = (entry.idx < penBtnActions.size()) ? penBtnActions[entry.idx] : entry.fallback;
            const QString mode = (entry.idx < penBtnModes.size()) ? penBtnModes[entry.idx] : QStringLiteral("hold");
            if (act.isEmpty() || act == "none") continue;
            if (nowDown) anyMappedBtnDown = true;

            if (isToolAction(act)) {
                if (mode == "toggle") {
                    if (nowDown && !wasDown) emit tabletActionTriggered(act, true);
                } else if (nowDown && nextTemp.isEmpty()) {
                    nextTemp = act;
                    mappedPan = (act == "pan");
                    mappedEraser = (act == "eraser");
                    const QString defAct = (act == "pan") ? QStringLiteral("hover") : QStringLiteral("nib");
                    const QString activation = (entry.idx < penBtnActivations.size()) ? penBtnActivations[entry.idx] : defAct;
                    hoverActivate = (activation == "hover");
                }
            } else if (nowDown && !wasDown) {
                emit tabletActionTriggered(act, false);
            }
        }
    }

    const bool nowPhysicalEraser = (physicalEraser && !anyMappedBtnDown && event->type() != QEvent::TabletRelease);
    const bool wasPhysicalEraser = prevPhysicalEraser_;
    prevPhysicalEraser_ = nowPhysicalEraser;

    if (nowPhysicalEraser) {
        if (tabletOverrideEnabled && rubberIsPenBtn2) {
            const QString act = (1 < penBtnActions.size()) ? penBtnActions[1] : QStringLiteral("pan");
            const QString mode = (1 < penBtnModes.size()) ? penBtnModes[1] : QStringLiteral("hold");
            if (!act.isEmpty() && act != "none") {
                if (isToolAction(act)) {
                    if (mode == "toggle") {
                        if (!wasPhysicalEraser) emit tabletActionTriggered(act, true);
                    } else if (nextTemp.isEmpty()) {
                        nextTemp = act;
                        mappedPan = (act == "pan");
                        mappedEraser = (act == "eraser");
                        const QString defAct = (act == "pan") ? QStringLiteral("hover") : QStringLiteral("nib");
                        const QString activation = (1 < penBtnActivations.size()) ? penBtnActivations[1] : defAct;
                        hoverActivate = (activation == "hover");
                    }
                } else if (!wasPhysicalEraser) {
                    emit tabletActionTriggered(act, false);
                }
            }
        } else {
            nextTemp = "eraser";
            mappedEraser = true;
            mappedPan = false;
        }
    }
    prevTabletBtns_ = btns;

    if (nextTemp != tempTool_) {
        tempTool_ = nextTemp;
        updateToolCursor(true);
        emit temporaryToolChanged(tempTool_);
    } else if (cursorDirty_ || (underMouse() && cursor().shape() == Qt::ArrowCursor &&
                                  effectiveTool() != "select" && cursorStyle != "system")) {
        updateToolCursor(true);
    }

    const QPointF sp = event->position();
    const bool nibDown = (event->pressure() > 0.0) || btns.testFlag(Qt::LeftButton);
    const double pr = std::clamp(event->pressure(), 0.15, 1.0);
    const double tiltNorm = std::clamp(std::hypot(static_cast<double>(event->xTilt()), static_cast<double>(event->yTilt())) / 60.0, 0.0, 1.0);
    showEraserCursor_ = (effectiveTool() == "eraser");
    if (showEraserCursor_) hoverWorld_ = screenToWorld(sp);

    if (hoverActivating_ && (!hoverActivate || nextTemp.isEmpty())) {
        hoverActivating_ = false;
        if (!tabletActive_) handleRelease(sp);
    }

    if (event->type() == QEvent::TabletPress) {
        if (!nibDown) {
            if (hoverActivate && !nextTemp.isEmpty()) {
                hoverActivating_ = true;
                const bool panActive = mappedPan || (effectiveTool() == "pan");
                const bool eraserActive = mappedEraser || (effectiveTool() == "eraser");
                handlePress(sp, panActive ? Qt::MiddleButton : Qt::LeftButton, event->modifiers(), pr, eraserActive, tiltNorm);
            } else {
                update();
            }
            event->accept();
            return;
        }
        tabletActive_ = true;
        const bool panActive = mappedPan || (effectiveTool() == "pan");
        const bool eraserActive = mappedEraser || (effectiveTool() == "eraser");
        handlePress(sp, panActive ? Qt::MiddleButton : Qt::LeftButton, event->modifiers(), pr, eraserActive, tiltNorm);
        event->accept();
    } else if (event->type() == QEvent::TabletMove) {
        if (!tabletActive_ && hoverActivate && !nextTemp.isEmpty() && !hoverActivating_) {
            hoverActivating_ = true;
            const bool panActive = mappedPan || (effectiveTool() == "pan");
            const bool eraserActive = mappedEraser || (effectiveTool() == "eraser");
            handlePress(sp, panActive ? Qt::MiddleButton : Qt::LeftButton, event->modifiers(), pr, eraserActive, tiltNorm);
        }
        const bool activeDrag = (tabletActive_ && nibDown) || hoverActivating_;
        const Qt::MouseButtons moveBtns = activeDrag ? Qt::LeftButton : Qt::NoButton;
        const bool eraserActive = activeDrag && (mappedEraser || (effectiveTool() == "eraser"));
        handleMove(sp, moveBtns, event->modifiers(), pr, eraserActive, tiltNorm);
        event->accept();
    } else if (event->type() == QEvent::TabletRelease) {
        if (tabletActive_ || hoverActivating_) {
            tabletActive_ = false;
            hoverActivating_ = false;
            handleRelease(sp);
        } else {
            update();
        }
        event->accept();
    } else {
        event->ignore();
    }
}

bool SlateCanvas::event(QEvent* event) {
    if (event->type() == QEvent::NativeGesture) {
        auto* nge = static_cast<QNativeGestureEvent*>(event);
        const QPointF anchor = nge->position();
        if (nge->gestureType() == Qt::BeginNativeGesture) {
            cancelCameraAnimation();
            gestureActive_ = true;
            event->accept();
            return true;
        }
        if (nge->gestureType() == Qt::ZoomNativeGesture) {
            gestureActive_ = true;
            const double delta = std::clamp(nge->value(), -0.5, 0.5);
            const double factor = std::clamp(1.0 + delta, 0.65, 1.5);
            setZoom(zoom * factor, &anchor);
            event->accept();
            return true;
        }
        if (nge->gestureType() == Qt::PanNativeGesture) {
            gestureActive_ = true;
            const QPointF d = nge->delta();
            scrollBy(d.x(), d.y());
            event->accept();
            return true;
        }
        if (nge->gestureType() == Qt::EndNativeGesture) {
            gestureActive_ = false;
            endCameraMotion();
            event->accept();
            return true;
        }
    } else if (event->type() == QEvent::TouchBegin ||
               event->type() == QEvent::TouchUpdate ||
               event->type() == QEvent::TouchEnd ||
               event->type() == QEvent::TouchCancel) {
        auto* te = static_cast<QTouchEvent*>(event);
        const auto& pts = te->points();
        if (event->type() == QEvent::TouchEnd || event->type() == QEvent::TouchCancel || pts.size() < 2) {
            if (twoFingerTouchActive_) {
                twoFingerTouchActive_ = false;
                endCameraMotion();
                te->accept();
                return true;
            }
            if (tabletActive_) {
                te->accept();
                return true;
            }
        } else {
            // Two-finger pan & pinch zoom without interfering with stylus
            if (activeStroke_ && !tabletActive_) {
                activeStroke_.reset();
                update();
            }
            const QPointF p0 = pts[0].position();
            const QPointF p1 = pts[1].position();
            const QPointF mid = (p0 + p1) * 0.5;
            const double span = std::max(10.0, std::hypot(p1.x() - p0.x(), p1.y() - p0.y()));
            if (twoFingerTouchActive_) {
                const QPointF panDelta = mid - prevTouchMid_;
                scrollBy(panDelta.x(), panDelta.y());
                if (prevTouchSpan_ > 10.0 && std::abs(span - prevTouchSpan_) > 0.5) {
                    const double factor = std::clamp(span / prevTouchSpan_, 0.75, 1.35);
                    setZoom(zoom * factor, &mid);
                }
            }
            twoFingerTouchActive_ = true;
            prevTouchMid_ = mid;
            prevTouchSpan_ = span;
            te->accept();
            return true;
        }
    }
    return QWidget::event(event);
}

static bool isStylusMouseEvent(const QMouseEvent* event) {
    if (!event) return false;
    const auto* dev = event->pointingDevice();
    return dev && (dev->type() == QInputDevice::DeviceType::Stylus ||
                   dev->type() == QInputDevice::DeviceType::Puck);
}

void SlateCanvas::mousePressEvent(QMouseEvent* event) {
    if (tabletActive_ || twoFingerTouchActive_) return;
    if (event->source() != Qt::MouseEventNotSynthesized && !isStylusMouseEvent(event)) return;
    if (cursorDirty_) updateToolCursor(true);
    Qt::MouseButtons btns = event->buttons();
    bool mappedEraser = false;

    if (tabletOverrideEnabled && isStylusMouseEvent(event)) {
        auto isToolAction = [](const QString& act) {
            return act == "eraser" || act == "pan" || act == "select" ||
                   act == "pen" || act == "highlighter" || act == "laser";
        };
        const struct {
            Qt::MouseButton flag;
            int idx;
            QString fallback;
        } btnMap[] = {
            {Qt::MiddleButton, 0, QStringLiteral("eraser")},
            {Qt::RightButton, 1, QStringLiteral("pan")},
            {Qt::BackButton, 2, QStringLiteral("undo")},
        };
        QString nextTemp;
        bool mappedPan = false;
        bool hoverActivate = false;
        for (const auto& entry : btnMap) {
            const bool nowDown = btns.testFlag(entry.flag);
            const bool wasDown = prevMouseStylusBtns_.testFlag(entry.flag);
            const QString act = (entry.idx < penBtnActions.size()) ? penBtnActions[entry.idx] : entry.fallback;
            const QString mode = (entry.idx < penBtnModes.size()) ? penBtnModes[entry.idx] : QStringLiteral("hold");
            if (act.isEmpty() || act == "none") continue;
            if (isToolAction(act)) {
                if (mode == "toggle") {
                    if (nowDown && !wasDown) emit tabletActionTriggered(act, true);
                } else if (nowDown && nextTemp.isEmpty()) {
                    nextTemp = act;
                    mappedEraser = (act == "eraser");
                    mappedPan = (act == "pan");
                    const QString defAct = (act == "pan") ? QStringLiteral("hover") : QStringLiteral("nib");
                    const QString activation = (entry.idx < penBtnActivations.size()) ? penBtnActivations[entry.idx] : defAct;
                    hoverActivate = (activation == "hover");
                }
            } else if (nowDown && !wasDown) {
                emit tabletActionTriggered(act, false);
            }
        }
        prevMouseStylusBtns_ = event->buttons();
        setTemporaryTool(nextTemp);

        if (event->button() != Qt::LeftButton) {
            if (hoverActivate && !nextTemp.isEmpty()) {
                hoverActivating_ = true;
                handlePress(event->position(), (mappedPan || effectiveTool() == "pan") ? Qt::MiddleButton : Qt::LeftButton,
                            event->modifiers(), 0.7, mappedEraser || effectiveTool() == "eraser");
                event->accept();
                return;
            }
            hoverWorld_ = screenToWorld(event->position());
            showEraserCursor_ = (effectiveTool() == "eraser");
            update();
            event->accept();
            return;
        }
        btns = (mappedPan || effectiveTool() == "pan") ? Qt::MiddleButton : Qt::LeftButton;
        mappedEraser = mappedEraser || (effectiveTool() == "eraser");
    }
    handlePress(event->position(), btns, event->modifiers(), 0.7, mappedEraser);
}

void SlateCanvas::mouseMoveEvent(QMouseEvent* event) {
    if (tabletActive_ || twoFingerTouchActive_) return;
    if (event->source() != Qt::MouseEventNotSynthesized && !isStylusMouseEvent(event)) return;
    if (cursorDirty_ || (cursor().shape() == Qt::ArrowCursor &&
                         effectiveTool() != "select" && cursorStyle != "system")) {
        updateToolCursor(true);
    }
    const bool mappedEraser = (effectiveTool() == "eraser");
    showEraserCursor_ = mappedEraser;
    Qt::MouseButtons moveBtns = event->buttons();
    if (tabletOverrideEnabled && isStylusMouseEvent(event)) {
        moveBtns = (event->buttons().testFlag(Qt::LeftButton) || hoverActivating_) ? Qt::LeftButton : Qt::NoButton;
    }
    handleMove(event->position(), moveBtns, event->modifiers(), 0.7, mappedEraser && moveBtns.testFlag(Qt::LeftButton));
}

void SlateCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if (tabletActive_) return;
    const bool stylusOverride = tabletOverrideEnabled && isStylusMouseEvent(event);
    if (!prevMouseStylusBtns_.testFlag(Qt::NoButton) || event->buttons() == Qt::NoButton) {
        prevMouseStylusBtns_ = event->buttons();
        if (stylusOverride) {
            QString nextTemp;
            const struct {
                Qt::MouseButton flag;
                int idx;
                QString fallback;
            } btnMap[] = {
                {Qt::MiddleButton, 0, QStringLiteral("eraser")},
                {Qt::RightButton, 1, QStringLiteral("pan")},
                {Qt::BackButton, 2, QStringLiteral("undo")},
            };
            for (const auto& entry : btnMap) {
                if (!event->buttons().testFlag(entry.flag)) continue;
                const QString act = (entry.idx < penBtnActions.size()) ? penBtnActions[entry.idx] : entry.fallback;
                const QString mode = (entry.idx < penBtnModes.size()) ? penBtnModes[entry.idx] : QStringLiteral("hold");
                if (mode != "toggle" && (act == "eraser" || act == "pan" || act == "select" ||
                                         act == "pen" || act == "highlighter" || act == "laser" || act == "shape")) {
                    nextTemp = act;
                    break;
                }
            }
            setTemporaryTool(nextTemp);
        } else if (event->buttons() == Qt::NoButton && !tempTool_.isEmpty()) {
            setTemporaryTool(QString());
        }
    }
    if (stylusOverride && event->button() != Qt::LeftButton) {
        if (hoverActivating_) {
            hoverActivating_ = false;
            handleRelease(event->position());
            event->accept();
            return;
        }
        showEraserCursor_ = (effectiveTool() == "eraser");
        update();
        event->accept();
        return;
    }
    hoverActivating_ = false;
    handleRelease(event->position());
}

void SlateCanvas::mouseDoubleClickEvent(QMouseEvent* event) {
    auto hit = hitTest(screenToWorld(event->position()), false);
    if (hit && (hit->kind == BoardItem::Kind::Note || hit->kind == BoardItem::Kind::Text)) {
        startInlineEdit(hit);
    }
}

void SlateCanvas::wheelEvent(QWheelEvent* event) {
    const auto* dev = event->pointingDevice();
    // On Qt6 Wayland, physical mouse wheels ALWAYS report MouseEventNotSynthesized even if
    // phase != NoScrollPhase or pixelDelta is also populated; touchpads report TouchPad or
    // MouseEventSynthesizedBySystem (wl_pointer axis_source == finger/continuous).
    const bool isTrackPad = (dev && dev->type() == QInputDevice::DeviceType::TouchPad) ||
                            (event->source() != Qt::MouseEventNotSynthesized);

    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        const QPointF anchor = event->position();
        double factor = 1.0;
        if (isTrackPad && !event->pixelDelta().isNull()) {
            const double dy = std::clamp(static_cast<double>(event->pixelDelta().y()), -120.0, 120.0);
            factor = std::clamp(1.0 + dy * 0.005, 0.70, 1.40);
        } else if (!event->angleDelta().isNull()) {
            const double steps = event->angleDelta().y() / 120.0;
            factor = std::pow(1.12, steps);
        } else if (!event->pixelDelta().isNull()) {
            const double dy = std::clamp(static_cast<double>(event->pixelDelta().y()), -120.0, 120.0);
            factor = std::clamp(1.0 + dy * 0.008, 0.70, 1.40);
        }
        beginCameraMotion();
        setZoom(zoom * factor, &anchor);
        event->accept();
        return;
    }

    if (isTrackPad) {
        if (!event->pixelDelta().isNull()) {
            scrollBy(event->pixelDelta().x() * 1.6, event->pixelDelta().y() * 1.6);
        } else {
            const double mul = std::clamp(height() * 0.40, 320.0, 560.0) / 120.0;
            scrollBy(event->angleDelta().x() * mul, event->angleDelta().y() * mul);
        }
        event->accept();
        return;
    }

    // Physical mouse wheel: never get trapped in 15px compositor pixelDelta; scale by viewport height
    const double pxPerNotch = std::clamp(height() * 0.42, 340.0, 580.0);
    double dx = 0.0;
    double dy = 0.0;
    if (!event->angleDelta().isNull()) {
        const double mul = pxPerNotch / 120.0;
        dx = event->angleDelta().x() * mul;
        dy = event->angleDelta().y() * mul;
    } else if (!event->pixelDelta().isNull()) {
        dx = event->pixelDelta().x() * (pxPerNotch / 15.0);
        dy = event->pixelDelta().y() * (pxPerNotch / 15.0);
    }
    if (event->modifiers().testFlag(Qt::ShiftModifier) && std::abs(dx) < 0.1) {
        dx = dy;
        dy = 0.0;
    }
    scrollBy(dx, dy);
    event->accept();
}

void SlateCanvas::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    invalidateStaticCache();
    if (event->oldSize().width() > 0 && event->size().width() != event->oldSize().width()) {
        if (!allowPdfOnlyPanX && ((hasPdf() && layoutMode != "infinite") || (!hasPdf() && isPagedMode()))) {
            clampPdfOnlyPanOffset();
        }
    }
    syncInlineEditorGeometry();
}

void SlateCanvas::keyPressEvent(QKeyEvent* event) {
    if (inlineEditor_) {
        QWidget::keyPressEvent(event);
        return;
    }
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        spaceHeld_ = true;
        updateToolCursor();
    } else if (event->key() == Qt::Key_Escape) {
        cancelActiveOrSelection();
    } else if (cropActive_ && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        applyImageCrop();
    } else if (event->key() == Qt::Key_A && event->modifiers().testFlag(Qt::ControlModifier)) {
        selectAll();
    } else if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
        deleteSelected();
    } else {
        QWidget::keyPressEvent(event);
    }
}

void SlateCanvas::keyReleaseEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        spaceHeld_ = false;
        updateToolCursor();
    } else {
        QWidget::keyReleaseEvent(event);
    }
}

void SlateCanvas::enterEvent(QEnterEvent* event) {
    QWidget::enterEvent(event);
    updateToolCursor(true);
    QTimer::singleShot(0, this, [this]() {
        if (underMouse()) updateToolCursor(true);
    });
}

void SlateCanvas::leaveEvent(QEvent* event) {
    cursorDirty_ = true;
    QWidget::leaveEvent(event);
}

void SlateCanvas::focusInEvent(QFocusEvent* event) {
    QWidget::focusInEvent(event);
    updateToolCursor(true);
    QTimer::singleShot(0, this, [this]() {
        if (underMouse()) updateToolCursor(true);
    });
}

void SlateCanvas::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls() || event->mimeData()->hasImage()) event->acceptProposedAction();
}

void SlateCanvas::dropEvent(QDropEvent* event) {
    if (event->mimeData()->hasUrls()) {
        for (const auto& url : event->mimeData()->urls()) {
            const QString p = url.toLocalFile();
            if (p.endsWith(".pdf", Qt::CaseInsensitive)) {
                importPdfNative(p);
            } else if (p.endsWith(".png", Qt::CaseInsensitive) || p.endsWith(".jpg", Qt::CaseInsensitive) ||
                       p.endsWith(".jpeg", Qt::CaseInsensitive) || p.endsWith(".webp", Qt::CaseInsensitive)) {
                insertImageFile(p);
            }
        }
        event->acceptProposedAction();
    } else if (event->mimeData()->hasImage()) {
        const QImage img = qvariant_cast<QImage>(event->mimeData()->imageData());
        if (!img.isNull()) {
            QByteArray bytes;
            QBuffer buf(&bytes);
            buf.open(QIODevice::WriteOnly);
            img.save(&buf, "PNG");
            insertImageBytes(bytes);
            event->acceptProposedAction();
        }
    }
}

}  // namespace slate

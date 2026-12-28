#include "canvas.h"

#include <QApplication>
#include <QBuffer>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEnterEvent>
#include <QFileInfo>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfDocument>
#include <QPdfWriter>
#include <QPen>
#include <QPolygonF>
#include <QProcess>
#include <QStandardPaths>
#include <QTabletEvent>
#include <QTemporaryFile>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace slate {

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
    : QWidget(parent), theme_(theme), bgColor(theme.defaultCanvasBg) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAcceptDrops(true);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setAttribute(Qt::WA_TabletTracking, true);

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

void SlateCanvas::updateToolCursor() {
    cursorDirty_ = false;
    const QString et = effectiveTool();
    if (et == "eraser") {
        setCursor(Qt::BlankCursor);
        showEraserCursor_ = true;
        return;
    }
    showEraserCursor_ = false;
    if (et == "pan") {
        setCursor(panning_ ? Qt::ClosedHandCursor : Qt::OpenHandCursor);
        return;
    }
    if (et == "pen" || et == "highlighter" || et == "rainbow") {
        if (cursorStyle == "system") {
            setCursor(Qt::ArrowCursor);
            return;
        }
        if (cursorStyle == "crosshair") {
            setCursor(Qt::CrossCursor);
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
                           : (et == "rainbow")   ? QColor("#38BDF8")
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
        setCursor(QCursor(pm, sz / 2, sz / 2));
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
        setCursor(QCursor(pm, sz / 2, sz / 2));
        return;
    }
    if (et == "rect" || et == "ellipse" || et == "diamond" || et == "triangle" ||
        et == "line" || et == "arrow" || et == "note" || et == "text") {
        setCursor(Qt::CrossCursor);
        return;
    }
    setCursor(Qt::ArrowCursor);
}

void SlateCanvas::setZoom(double newZoom, const QPointF* anchorScreen) {
    newZoom = std::clamp(newZoom, 0.15, 6.0);
    if (std::abs(newZoom - zoom) < 1e-4) return;
    const QPointF anchor = anchorScreen ? *anchorScreen : QPointF(width() * 0.5, height() * 0.5);
    const QPointF worldBefore = screenToWorld(anchor);
    zoom = newZoom;
    offset = QPointF(anchor.x() - worldBefore.x() * zoom, anchor.y() - worldBefore.y() * zoom);
    updateToolCursor();
    emit zoomChanged(zoom);
    emit scrollChanged();
    update();
}

void SlateCanvas::resetView() {
    zoom = 1.0;
    if (isPagedMode()) {
        const auto rects = getPageRects();
        if (!rects.isEmpty()) {
            offset = QPointF(width() * 0.5 - rects[0].center().x() * zoom, 92.0 - rects[0].top() * zoom);
        } else {
            offset = QPointF(width() * 0.5, height() * 0.5);
        }
    } else if (hasPdf() && !pageOffsets.isEmpty()) {
        offset = QPointF(width() * 0.5, 92.0 - (pageOffsets[0] - 500.0) * zoom);
    } else {
        offset = QPointF(width() * 0.5, height() * 0.5);
    }
    emit zoomChanged(zoom);
    emit scrollChanged();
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
    pageCount = std::max(1, pageCount) + 1;
    emit pdfPagesChanged(currentPageIdx, pageCount);
    emit scrollChanged();
    emit boardModified();
    update();
}

void SlateCanvas::removeLastPage() {
    if (pageCount <= 1) return;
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
    mode = "board";
    currentPageIdx = 0;
    selectedIds.clear();
    emit selectionChanged(0);
    emit pdfPagesChanged(0, isPagedMode() ? pageCount : 0);
    emit scrollChanged();
    emit boardModified();
    update();
}

void SlateCanvas::jumpToPage(int idx) {
    if (hasPdf() && !pageOffsets.isEmpty()) {
        idx = std::clamp(idx, 0, static_cast<int>(pageOffsets.size()) - 1);
        currentPageIdx = idx;
        offset.setY(height() * 0.5 - pageOffsets[idx] * zoom);
        emit pdfPagesChanged(currentPageIdx, static_cast<int>(pageOffsets.size()));
    } else if (isPagedMode()) {
        const auto rects = getPageRects();
        idx = std::clamp(idx, 0, static_cast<int>(rects.size()) - 1);
        currentPageIdx = idx;
        offset = QPointF(width() * 0.5 - rects[idx].center().x() * zoom, 88.0 - rects[idx].top() * zoom);
        emit pdfPagesChanged(currentPageIdx, static_cast<int>(rects.size()));
    }
    emit scrollChanged();
    update();
}

void SlateCanvas::scrollBy(double dxScreen, double dyScreen) {
    offset += QPointF(dxScreen, dyScreen);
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
        if (it) snap.items.append(it->clone());
    }
    snap.lockedIds = lockedIds;
    snap.pageOffsets = pageOffsets;
    return snap;
}

void SlateCanvas::applySnapshot(const UndoSnapshot& snap) {
    items = snap.items;
    lockedIds = snap.lockedIds;
    pageOffsets = snap.pageOffsets;
    selectedIds.clear();
    emit selectionChanged(0);
    emit pdfPagesChanged(0, hasPdf() ? static_cast<int>(pageOffsets.size()) : (isPagedMode() ? pageCount : 0));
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
    if (items.isEmpty()) return;
    pushUndo();
    items.clear();
    selectedIds.clear();
    lockedIds.clear();
    pageOffsets.clear();
    currentPageIdx = 0;
    emit selectionChanged(0);
    emit pdfPagesChanged(0, 0);
    emit boardModified();
    update();
}

void SlateCanvas::deleteSelected() {
    if (selectedIds.isEmpty()) return;
    pushUndo();
    items.erase(std::remove_if(items.begin(), items.end(), [&](const auto& it) {
        return it && selectedIds.contains(it->id) && !lockedIds.contains(it->id);
    }), items.end());
    selectedIds.clear();
    emit selectionChanged(0);
    emit boardModified();
    update();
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
    const auto err = doc.load(path);
    if (err != QPdfDocument::Error::None || doc.pageCount() <= 0) {
        if (errOut) *errOut = "Could not open PDF document";
        return false;
    }

    pushUndo();
    // Replace any previously imported PDF pages while keeping user whiteboard drawings
    if (!lockedIds.isEmpty()) {
        items.erase(std::remove_if(items.begin(), items.end(), [&](const auto& it) {
            return it && lockedIds.contains(it->id);
        }), items.end());
    }
    lockedIds.clear();
    pageOffsets.clear();
    selectedIds.clear();
    mode = "board";

    double yCursor = 0.0;
    const int total = doc.pageCount();
    for (int i = 0; i < total; ++i) {
        const QSizeF ptSize = doc.pagePointSize(i);
        const double targetW = 920.0;
        const double scale = ptSize.width() > 0 ? (targetW / ptSize.width()) : 1.5;
        const int pxW = std::max(100, static_cast<int>(ptSize.width() * scale));
        const int pxH = std::max(100, static_cast<int>(ptSize.height() * scale));

        const QImage rendered = doc.render(i, QSize(pxW, pxH));
        QImage whitePage(pxW, pxH, QImage::Format_RGB32);
        whitePage.fill(Qt::white);
        {
            QPainter wp(&whitePage);
            wp.drawImage(0, 0, rendered);
        }
        QByteArray jpgBytes;
        QBuffer buf(&jpgBytes);
        buf.open(QIODevice::WriteOnly);
        whitePage.save(&buf, "JPEG", 92);

        auto item = std::make_shared<BoardItem>();
        item->kind = BoardItem::Kind::Image;
        item->x = -pxW * 0.5;
        item->y = yCursor;
        item->w = pxW;
        item->h = pxH;
        item->opacity = 1.0;
        item->imageBytes = jpgBytes;
        item->cachedImage = whitePage;

        items.append(item);
        lockedIds.insert(item->id);
        pageOffsets.append(yCursor + pxH * 0.5);
        yCursor += pxH + kPageGap;

        emit importProgress(i + 1, total);
        QApplication::processEvents();
    }

    currentPageIdx = 0;
    if (!pageOffsets.isEmpty()) {
        zoom = std::clamp((width() - 120.0) / 960.0, 0.35, 1.4);
        offset = QPointF(width() * 0.5, 86.0);
    }
    emit pdfPagesChanged(0, total);
    emit zoomChanged(zoom);
    emit scrollChanged();
    emit boardModified();
    update();
    return true;
}

void SlateCanvas::renderSceneForPdf(QPainter& p, const QRectF& worldRect, bool drawBackground) const {
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.setClipRect(worldRect);
    if (drawBackground) {
        p.fillRect(worldRect, bgColor);
        paintPatternInWorldRect(p, worldRect);
    }
    for (const auto& it : items) {
        if (!it) continue;
        if (!it->boundingRect().intersects(worldRect.adjusted(-40, -40, 40, 40))) continue;
        paintItem(p, *it, false);
    }
    p.restore();
}

bool SlateCanvas::exportPdf(const QString& path, QString* errOut) {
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

    QVector<QRectF> pages;
    const bool exportingPdfDoc = hasPdf();
    if (exportingPdfDoc) {
        for (const auto& it : items) {
            if (it && lockedIds.contains(it->id)) pages.append(it->boundingRect());
        }
    } else if (isPagedMode()) {
        pages = getPageRects();
    }
    if (pages.isEmpty()) {
        QRectF bounds;
        bool first = true;
        for (const auto& it : items) {
            if (!it) continue;
            if (first) { bounds = it->boundingRect(); first = false; }
            else bounds = bounds.united(it->boundingRect());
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

    const bool drawBg = !exportingPdfDoc;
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
        if (!drawBg) p.fillRect(pr, Qt::white);
        renderSceneForPdf(p, pr, drawBg);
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

bool SlateCanvas::exportPng(const QString& path, QString* errOut) {
    QImage img(size() * devicePixelRatioF(), QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(devicePixelRatioF());
    img.fill(bgColor);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.translate(offset);
    p.scale(zoom, zoom);
    renderSceneForPdf(p, visibleWorldRect(), true);
    p.end();
    if (!img.save(path, "PNG")) {
        if (errOut) *errOut = "Failed to save PNG";
        return false;
    }
    return true;
}

BoardState SlateCanvas::snapshotState() const {
    BoardState s;
    s.items = makeSnapshot().items;
    s.bgColor = bgColor.name();
    s.bgPattern = bgPattern;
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
    s.camX = offset.x();
    s.camY = offset.y();
    s.zoom = zoom;
    return s;
}

void SlateCanvas::restoreState(const BoardState& state) {
    items = state.items;
    bgColor = QColor(state.bgColor);
    bgPattern = state.bgPattern;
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
    offset = QPointF(state.camX, state.camY);
    zoom = std::clamp(state.zoom, 0.15, 6.0);
    selectedIds.clear();
    undoStack_.clear();
    redoStack_.clear();
    emit selectionChanged(0);
    emit zoomChanged(zoom);
    emit pdfPagesChanged(0, mode == "pdf" ? static_cast<int>(pageOffsets.size()) : pageCount);
    emit scrollChanged();
    emit boardModified();
    update();
}

void SlateCanvas::paintPatternInWorldRect(QPainter& p, const QRectF& rect) const {
    if (bgPattern == "none" || gridSpacing <= 0) return;
    p.save();
    p.setClipRect(rect);

    const bool bgIsLight = bgColor.lightness() > 140;
    QColor gc = bgIsLight ? QColor(15, 23, 42) : QColor(255, 255, 255);
    gc.setAlphaF(std::clamp(gridOpacity, 0.0, 1.0));
    const double step = std::max(12.0, static_cast<double>(gridSpacing));
    const double startX = std::floor(rect.left() / step) * step;
    const double startY = std::floor(rect.top() / step) * step;

    if (bgPattern == "dots") {
        p.setPen(Qt::NoPen);
        p.setBrush(gc);
        const double r = std::max(1.2, 1.7 / std::max(0.4, zoom * 0.8));
        for (double x = startX; x <= rect.right() + step; x += step) {
            for (double y = startY; y <= rect.bottom() + step; y += step) {
                p.drawEllipse(QPointF(x, y), r, r);
            }
        }
    } else if (bgPattern == "grid" || bgPattern == "wide_grid" || bgPattern == "hybrid") {
        const double s = (bgPattern == "wide_grid") ? step * 2.0 : step;
        const double sx0 = std::floor(rect.left() / s) * s;
        const double sy0 = std::floor(rect.top() / s) * s;
        p.setPen(QPen(gc, 1.0));
        for (double x = sx0; x <= rect.right() + s; x += s) p.drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        for (double y = sy0; y <= rect.bottom() + s; y += s) p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        if (bgPattern == "hybrid") {
            QColor major = gc;
            major.setAlphaF(std::min(1.0, gridOpacity * 1.9));
            p.setPen(QPen(major, 1.6));
            const double ms = s * 4.0;
            for (double x = std::floor(rect.left() / ms) * ms; x <= rect.right() + ms; x += ms)
                p.drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
            for (double y = std::floor(rect.top() / ms) * ms; y <= rect.bottom() + ms; y += ms)
                p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        }
    } else if (bgPattern == "ruled") {
        p.setPen(QPen(gc, 1.1));
        for (double y = startY; y <= rect.bottom() + step; y += step) {
            p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        }
    } else if (bgPattern == "isometric") {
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

    auto buildPath = [&]() {
        QPainterPath path;
        path.moveTo(it.points[0].x, it.points[0].y);
        if (smoothInk && it.points.size() >= 3) {
            for (int i = 1; i < it.points.size() - 1; ++i) {
                const QPointF mid((it.points[i].x + it.points[i + 1].x) * 0.5,
                                  (it.points[i].y + it.points[i + 1].y) * 0.5);
                path.quadTo(it.points[i].x, it.points[i].y, mid.x(), mid.y());
            }
            path.lineTo(it.points.last().x, it.points.last().y);
        } else {
            for (int i = 1; i < it.points.size(); ++i) {
                path.lineTo(it.points[i].x, it.points[i].y);
            }
        }
        return path;
    };

    if (it.penType == "rainbow" && !isFadingPreview) {
        for (int i = 1; i < it.points.size(); ++i) {
            QColor rc = QColor::fromHsvF(std::fmod(i * 0.028, 1.0), 0.85, 1.0, it.opacity * alphaMul);
            const double w = pressureSensitivity
                                 ? std::max(1.0, it.width * (0.6 + 0.8 * it.points[i].pressure))
                                 : it.width;
            p.setPen(QPen(rc, w, Qt::SolidLine, cap, join));
            p.drawLine(QPointF(it.points[i - 1].x, it.points[i - 1].y), QPointF(it.points[i].x, it.points[i].y));
        }
    } else if (isHighlighter || it.style != "solid" || isFadingPreview || !pressureSensitivity) {
        // Single unified path avoids double-blended dots/balls when translucent or previewing erase
        if (it.penType == "rainbow" && isFadingPreview) {
            QColor fadeCol(148, 163, 184);
            fadeCol.setAlphaF(std::clamp(it.opacity * alphaMul, 0.0, 1.0));
            p.setPen(QPen(fadeCol, it.width, toQtPenStyle(it.style), cap, join));
        } else {
            p.setPen(QPen(col, it.width, toQtPenStyle(it.style), cap, join));
        }
        p.drawPath(buildPath());
    } else {
        // Variable-pressure smooth segments (opaque solid ink)
        for (int i = 1; i < it.points.size(); ++i) {
            const double w = std::max(0.8, it.width * (0.45 + 0.85 * it.points[i].pressure));
            p.setPen(QPen(col, w, Qt::SolidLine, cap, join));
            p.drawLine(QPointF(it.points[i - 1].x, it.points[i - 1].y), QPointF(it.points[i].x, it.points[i].y));
        }
    }
    p.restore();
}

void SlateCanvas::paintShape(QPainter& p, const BoardItem& it, double alphaMul) const {
    p.save();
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
        p.drawRoundedRect(r, 8.0, 8.0);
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
        p.drawLine(QPointF(it.x1, it.y1), QPointF(it.x2, it.y2));
    } else if (it.shapeType == "arrow") {
        p.drawLine(QPointF(it.x1, it.y1), QPointF(it.x2, it.y2));
        const double angle = std::atan2(it.y2 - it.y1, it.x2 - it.x1);
        const double head = std::max(12.0, it.width * 4.2);
        const QPointF p1(it.x2 - head * std::cos(angle - 0.45), it.y2 - head * std::sin(angle - 0.45));
        const QPointF p2(it.x2 - head * std::cos(angle + 0.45), it.y2 - head * std::sin(angle + 0.45));
        p.drawLine(QPointF(it.x2, it.y2), p1);
        p.drawLine(QPointF(it.x2, it.y2), p2);
    }
    p.restore();
}

void SlateCanvas::paintNote(QPainter& p, const BoardItem& it, double alphaMul) const {
    p.save();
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
    f.setPointSize(it.fontSize);
    p.setFont(f);
    p.drawText(r.adjusted(14, 14, -14, -14), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, it.text);
    p.restore();
}

void SlateCanvas::paintText(QPainter& p, const BoardItem& it, double alphaMul) const {
    p.save();
    QColor col(it.color);
    col.setAlphaF(std::clamp(alphaMul, 0.0, 1.0));
    p.setPen(col);
    QFont f = font();
    f.setPointSize(it.fontSize);
    f.setBold(it.bold);
    p.setFont(f);
    const QRectF r = it.boundingRect();
    p.drawText(r, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, it.text);
    p.restore();
}

void SlateCanvas::paintItem(QPainter& p, const BoardItem& it, bool isPreview) const {
    const double alphaMul = isPreview ? 0.25 : 1.0;
    switch (it.kind) {
        case BoardItem::Kind::Stroke: paintStroke(p, it, alphaMul); break;
        case BoardItem::Kind::Shape: paintShape(p, it, alphaMul); break;
        case BoardItem::Kind::Note: paintNote(p, it, alphaMul); break;
        case BoardItem::Kind::Text: paintText(p, it, alphaMul); break;
        case BoardItem::Kind::Image: {
            const QImage& img = it.ensureImage();
            if (!img.isNull()) {
                p.save();
                // Explicit opaque pen/brush reset so QPdfWriter never leaks prior alpha
                p.setPen(Qt::NoPen);
                p.setBrush(Qt::NoBrush);
                p.setCompositionMode(QPainter::CompositionMode_SourceOver);
                if (lockedIds.contains(it.id)) {
                    // Always back locked PDF pages with solid white paper in dark & light themes
                    p.setOpacity(1.0);
                    p.fillRect(QRectF(it.x, it.y, it.w, it.h), Qt::white);
                }
                p.setOpacity(std::clamp(it.opacity * alphaMul, 0.0, 1.0));
                p.drawImage(QRectF(it.x, it.y, it.w, it.h), img);
                p.restore();
            }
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

void SlateCanvas::paintSelectionOverlay(QPainter& p) const {
    if (selectedIds.isEmpty()) return;
    p.save();
    for (const auto& it : items) {
        if (!it || !selectedIds.contains(it->id) || lockedIds.contains(it->id)) continue;
        const QRectF wr = it->boundingRect();
        const QRectF sr(worldToScreen(wr.topLeft()), worldToScreen(wr.bottomRight()));
        p.setPen(QPen(theme_.accent, 1.8, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(sr.adjusted(-4, -4, 4, 4), 6.0, 6.0);

        if (it->kind == BoardItem::Kind::Image && selectedIds.size() == 1) {
            p.setPen(QPen(theme_.accent, 1.8));
            p.setBrush(Qt::white);
            const QPointF corners[4] = {sr.topLeft(), sr.topRight(), sr.bottomLeft(), sr.bottomRight()};
            for (const auto& c : corners) {
                p.drawEllipse(c, 6.0, 6.0);
            }
        }
    }
    p.restore();
}

void SlateCanvas::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRectF viewW = visibleWorldRect();
    const bool paged = isPagedMode();

    if (paged) {
        // Desk backdrop around pages
        p.fillRect(rect(), theme_.isDark ? QColor(11, 13, 18) : QColor(226, 232, 240));
        p.save();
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
            paintPatternInWorldRect(p, pr);
            if (showPageBorders) {
                p.setPen(QPen(theme_.isDark ? QColor(255, 255, 255, 40) : QColor(15, 23, 42, 34), 1.4 / zoom));
                p.setBrush(Qt::NoBrush);
                p.drawRect(pr);
            }
            pageClip.addRect(pr);
        }
        // Clip all ink/shapes/notes to page sheets so nothing bleeds into inter-page gaps
        if (!pageClip.isEmpty()) p.setClipPath(pageClip);
    } else {
        p.fillRect(rect(), bgColor);
        p.save();
        p.translate(offset);
        p.scale(zoom, zoom);
        paintPatternInWorldRect(p, viewW);
    }

    // Spatial viewport culling: only draw visible items!
    const QRectF cullRect = viewW.adjusted(-80, -80, 80, 80);
    for (const auto& it : items) {
        if (!it) continue;
        if (!it->boundingRect().intersects(cullRect)) continue;
        paintItem(p, *it, erasePendingIds_.contains(it->id));
    }
    if (activeStroke_) paintItem(p, *activeStroke_, false);
    if (activeShape_) paintItem(p, *activeShape_, false);
    p.restore();

    paintSelectionOverlay(p);

    if (marqueeActive_) {
        p.save();
        QColor fill = theme_.accent;
        fill.setAlpha(35);
        p.setPen(QPen(theme_.accent, 1.3, Qt::DashLine));
        p.setBrush(fill);
        p.drawRect(QRectF(marqueeStart_, marqueeEnd_).normalized());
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
}

QString SlateCanvas::effectiveTool() const {
    if (!tempTool_.isEmpty()) return tempTool_;
    if (spaceHeld_) return "pan";
    return tool;
}

std::shared_ptr<BoardItem> SlateCanvas::hitTest(const QPointF& worldPos, bool allowLocked) const {
    for (int i = static_cast<int>(items.size()) - 1; i >= 0; --i) {
        const auto& it = items[i];
        if (!it) continue;
        if (!allowLocked && lockedIds.contains(it->id)) continue;
        if (it->kind == BoardItem::Kind::Stroke) {
            if (strokeHitsEraser(*it, worldPos, std::max(10.0, it->width * 0.8))) return it;
        } else if (it->boundingRect().adjusted(-6, -6, 6, 6).contains(worldPos)) {
            return it;
        }
    }
    return nullptr;
}

SlateCanvas::ResizeCorner SlateCanvas::hitTestImageHandle(const QPointF& screenPos, std::shared_ptr<BoardItem>& outItem) const {
    auto img = singleSelectedImage();
    if (!img) return ResizeCorner::None;
    const QRectF sr(worldToScreen(img->boundingRect().topLeft()), worldToScreen(img->boundingRect().bottomRight()));
    const double r = 13.0;
    if (QLineF(screenPos, sr.topLeft()).length() <= r) { outItem = img; return ResizeCorner::TopLeft; }
    if (QLineF(screenPos, sr.topRight()).length() <= r) { outItem = img; return ResizeCorner::TopRight; }
    if (QLineF(screenPos, sr.bottomLeft()).length() <= r) { outItem = img; return ResizeCorner::BottomLeft; }
    if (QLineF(screenPos, sr.bottomRight()).length() <= r) { outItem = img; return ResizeCorner::BottomRight; }
    return ResizeCorner::None;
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

void SlateCanvas::applyEraserAt(const QPointF& worldPos) {
    if (!eraserFadePreview) {
        QSet<QString> toDelete;
        for (const auto& it : items) {
            if (!it || lockedIds.contains(it->id)) continue;
            bool hit = false;
            if (it->kind == BoardItem::Kind::Stroke) {
                hit = strokeHitsEraser(*it, worldPos, eraserRadius);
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
            emit boardModified();
            update();
        }
        return;
    }
    bool changed = false;
    for (const auto& it : items) {
        if (!it || lockedIds.contains(it->id) || erasePendingIds_.contains(it->id)) continue;
        bool hit = false;
        if (it->kind == BoardItem::Kind::Stroke) {
            hit = strokeHitsEraser(*it, worldPos, eraserRadius);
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

void SlateCanvas::handlePress(const QPointF& screenPos, Qt::MouseButtons buttons, Qt::KeyboardModifiers, double pressure, bool isEraserTip) {
    setFocus();
    emit canvasClicked();
    const QPointF worldPos = screenToWorld(screenPos);
    hoverWorld_ = worldPos;

    if (buttons & Qt::MiddleButton) {
        panning_ = true;
        panLastScreen_ = screenPos;
        return;
    }

    const QString et = isEraserTip ? "eraser" : effectiveTool();
    if (et == "pan") {
        panning_ = true;
        panLastScreen_ = screenPos;
        return;
    }
    if (et == "laser") {
        laserTrail_.append({screenPos, clock_.elapsed(), true});
        if (!trailTimer_.isActive()) trailTimer_.start();
        update();
        return;
    }
    if (et == "eraser") {
        eraseInProgress_ = true;
        erasePendingIds_.clear();
        eraserTrail_.append({screenPos, clock_.elapsed(), true});
        if (!trailTimer_.isActive()) trailTimer_.start();
        applyEraserAt(worldPos);
        update();
        return;
    }
    if (et == "pen" || et == "highlighter" || et == "rainbow") {
        if (isPagedMode()) {
            bool insidePage = false;
            for (const auto& pr : getPageRects()) {
                if (pr.contains(worldPos)) { insidePage = true; break; }
            }
            if (!insidePage) return;
        }
        activeStroke_ = std::make_shared<BoardItem>();
        activeStroke_->kind = BoardItem::Kind::Stroke;
        activeStroke_->penType = et;
        if (et == "highlighter") {
            activeStroke_->color = highlighterColor;
            activeStroke_->width = highlighterWidth;
            activeStroke_->opacity = highlighterOpacity;
            activeStroke_->style = "solid";
        } else {
            activeStroke_->color = strokeColor;
            activeStroke_->width = strokeWidth;
            activeStroke_->opacity = strokeOpacity;
            activeStroke_->style = strokeStyle;
        }
        activeStroke_->points.append({worldPos.x(), worldPos.y(), pressure});
        update();
        return;
    }
    if (et == "rect" || et == "ellipse" || et == "diamond" || et == "triangle" || et == "line" || et == "arrow") {
        activeShape_ = std::make_shared<BoardItem>();
        activeShape_->kind = BoardItem::Kind::Shape;
        activeShape_->shapeType = et;
        activeShape_->x1 = worldPos.x();
        activeShape_->y1 = worldPos.y();
        activeShape_->x2 = worldPos.x();
        activeShape_->y2 = worldPos.y();
        activeShape_->color = strokeColor;
        activeShape_->fillColor = fillColor;
        activeShape_->width = strokeWidth;
        activeShape_->opacity = strokeOpacity;
        activeShape_->style = strokeStyle;
        update();
        return;
    }
    if (et == "note") {
        pushUndo();
        const auto& pair = stickyColors()[noteColorIdx % stickyColors().size()];
        auto it = std::make_shared<BoardItem>();
        it->kind = BoardItem::Kind::Note;
        it->x = worldPos.x() - 105.0;
        it->y = worldPos.y() - 95.0;
        it->w = 210.0;
        it->h = 190.0;
        it->text = "Note";
        it->bgColor = pair.first;
        it->textColor = pair.second;
        it->fontSize = 15;
        items.append(it);
        selectedIds = {it->id};
        emit selectionChanged(1);
        emit boardModified();
        startInlineEdit(it);
        update();
        return;
    }
    if (et == "text") {
        bool ok = false;
        const QString txt = QInputDialog::getMultiLineText(this, "Add Text", "Text:", "", &ok);
        if (ok && !txt.trimmed().isEmpty()) {
            pushUndo();
            auto it = std::make_shared<BoardItem>();
            it->kind = BoardItem::Kind::Text;
            it->x = worldPos.x();
            it->y = worldPos.y();
            it->text = txt;
            it->color = strokeColor;
            it->fontSize = textSize;
            it->bold = textBold;
            items.append(it);
            emit boardModified();
            update();
        }
        return;
    }

    // Select tool: check resize handle first
    std::shared_ptr<BoardItem> handleImg;
    const auto corner = hitTestImageHandle(screenPos, handleImg);
    if (corner != ResizeCorner::None && handleImg) {
        resizingImage_ = handleImg;
        resizeCorner_ = corner;
        resizeStartRect_ = handleImg->boundingRect();
        resizeUndoPushed_ = false;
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
    }
    update();
}

void SlateCanvas::handleMove(const QPointF& screenPos, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods, double pressure, bool isEraserTip) {
    const QPointF worldPos = screenToWorld(screenPos);
    hoverWorld_ = worldPos;

    if (panning_) {
        const QPointF delta = screenPos - panLastScreen_;
        panLastScreen_ = screenPos;
        scrollBy(delta.x(), delta.y());
        return;
    }
    if (resizingImage_ && resizeCorner_ != ResizeCorner::None) {
        if (!resizeUndoPushed_) { pushUndo(); resizeUndoPushed_ = true; }
        QRectF r = resizeStartRect_;
        const double aspect = resizeStartRect_.height() > 1e-3 ? resizeStartRect_.width() / resizeStartRect_.height() : 1.0;
        const bool freeResize = mods.testFlag(Qt::ShiftModifier);
        if (resizeCorner_ == ResizeCorner::BottomRight) {
            double nw = std::max(36.0, worldPos.x() - r.left());
            double nh = freeResize ? std::max(36.0, worldPos.y() - r.top()) : nw / aspect;
            r.setWidth(nw); r.setHeight(nh);
        } else if (resizeCorner_ == ResizeCorner::BottomLeft) {
            double nw = std::max(36.0, r.right() - worldPos.x());
            double nh = freeResize ? std::max(36.0, worldPos.y() - r.top()) : nw / aspect;
            r.setLeft(r.right() - nw); r.setHeight(nh);
        } else if (resizeCorner_ == ResizeCorner::TopRight) {
            double nw = std::max(36.0, worldPos.x() - r.left());
            double nh = freeResize ? std::max(36.0, r.bottom() - worldPos.y()) : nw / aspect;
            r.setWidth(nw); r.setTop(r.bottom() - nh);
        } else if (resizeCorner_ == ResizeCorner::TopLeft) {
            double nw = std::max(36.0, r.right() - worldPos.x());
            double nh = freeResize ? std::max(36.0, r.bottom() - worldPos.y()) : nw / aspect;
            r.setLeft(r.right() - nw); r.setTop(r.bottom() - nh);
        }
        resizingImage_->x = r.x();
        resizingImage_->y = r.y();
        resizingImage_->w = r.width();
        resizingImage_->h = r.height();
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
        update();
        return;
    }
    if (activeStroke_) {
        if (isPagedMode()) {
            bool insidePage = false;
            for (const auto& pr : getPageRects()) {
                if (pr.contains(worldPos)) { insidePage = true; break; }
            }
            if (!insidePage) {
                // Split stroke cleanly at inter-page gap instead of bridging across dead space
                if (activeStroke_->points.size() >= 2) {
                    pushUndo();
                    items.append(activeStroke_);
                    emit boardModified();
                }
                activeStroke_.reset();
                maybeExpandContinuousPages(worldPos.y());
                update();
                return;
            }
        }
        activeStroke_->points.append({worldPos.x(), worldPos.y(), pressure});
        maybeExpandContinuousPages(worldPos.y());
        update();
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
        eraserTrail_.append({screenPos, clock_.elapsed()});
        if (!trailTimer_.isActive()) trailTimer_.start();
        applyEraserAt(worldPos);
        update();
        return;
    }
    if (effectiveTool() == "laser" && (buttons & Qt::LeftButton)) {
        laserTrail_.append({screenPos, clock_.elapsed()});
        if (!trailTimer_.isActive()) trailTimer_.start();
        update();
        return;
    }
    if (showEraserCursor_) update();
}

void SlateCanvas::handleRelease(const QPointF&) {
    if (panning_) { panning_ = false; updateToolCursor(); return; }
    if (resizingImage_) { resizingImage_.reset(); resizeCorner_ = ResizeCorner::None; updateToolCursor(); return; }
    if (draggingSelection_) { draggingSelection_ = false; updateToolCursor(); return; }
    if (marqueeActive_) {
        marqueeActive_ = false;
        const QRectF sr = QRectF(marqueeStart_, marqueeEnd_).normalized();
        const QRectF wr(screenToWorld(sr.topLeft()), screenToWorld(sr.bottomRight()));
        selectedIds.clear();
        for (const auto& it : items) {
            if (it && !lockedIds.contains(it->id) && it->boundingRect().intersects(wr)) {
                selectedIds.insert(it->id);
            }
        }
        emit selectionChanged(static_cast<int>(selectedIds.size()));
        update();
        return;
    }
    if (activeStroke_) {
        if (activeStroke_->points.size() >= 2) {
            pushUndo();
            items.append(activeStroke_);
            emit boardModified();
        }
        activeStroke_.reset();
        update();
        return;
    }
    if (activeShape_) {
        pushUndo();
        items.append(activeShape_);
        activeShape_.reset();
        emit boardModified();
        update();
        return;
    }
    if (eraseInProgress_) {
        finishErase();
    }
}

void SlateCanvas::startInlineEdit(const std::shared_ptr<BoardItem>& item) {
    if (!item || (item->kind != BoardItem::Kind::Note && item->kind != BoardItem::Kind::Text)) return;
    bool ok = false;
    const QString txt = QInputDialog::getMultiLineText(this, "Edit Text", "Content:", item->text, &ok);
    if (ok) {
        pushUndo();
        item->text = txt;
        emit boardModified();
        update();
    }
}

void SlateCanvas::tabletEvent(QTabletEvent* event) {
    const Qt::MouseButtons btns = event->buttons();
    const bool middleHeld = btns.testFlag(Qt::MiddleButton);
    const bool eraserTip = !middleHeld && ((event->pointerType() == QPointingDevice::PointerType::Eraser) ||
                                           btns.testFlag(Qt::RightButton));
    const QString nextTemp = middleHeld ? "pan" : (eraserTip ? "eraser" : "");
    if (nextTemp != tempTool_) {
        tempTool_ = nextTemp;
        updateToolCursor();
        emit temporaryToolChanged(tempTool_);
    } else if (cursorDirty_) {
        updateToolCursor();
    }

    const QPointF sp = event->position();
    const double pr = std::clamp(event->pressure(), 0.15, 1.0);
    showEraserCursor_ = (effectiveTool() == "eraser");
    if (showEraserCursor_) hoverWorld_ = screenToWorld(sp);

    if (event->type() == QEvent::TabletPress) {
        tabletActive_ = true;
        handlePress(sp, middleHeld ? Qt::MiddleButton : Qt::LeftButton, event->modifiers(), pr, eraserTip);
        event->accept();
    } else if (event->type() == QEvent::TabletMove) {
        handleMove(sp, btns, event->modifiers(), pr, eraserTip);
        event->accept();
    } else if (event->type() == QEvent::TabletRelease) {
        tabletActive_ = false;
        handleRelease(sp);
        event->accept();
    } else {
        event->ignore();
    }
}

void SlateCanvas::mousePressEvent(QMouseEvent* event) {
    if (tabletActive_) return;
    handlePress(event->position(), event->buttons(), event->modifiers(), 0.7, false);
}

void SlateCanvas::mouseMoveEvent(QMouseEvent* event) {
    if (tabletActive_) return;
    if (cursorDirty_) updateToolCursor();
    showEraserCursor_ = (effectiveTool() == "eraser");
    handleMove(event->position(), event->buttons(), event->modifiers(), 0.7, false);
}

void SlateCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if (tabletActive_) return;
    handleRelease(event->position());
}

void SlateCanvas::mouseDoubleClickEvent(QMouseEvent* event) {
    auto hit = hitTest(screenToWorld(event->position()), false);
    if (hit && (hit->kind == BoardItem::Kind::Note || hit->kind == BoardItem::Kind::Text)) {
        startInlineEdit(hit);
    }
}

void SlateCanvas::wheelEvent(QWheelEvent* event) {
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        const double factor = event->angleDelta().y() > 0 ? 1.12 : (1.0 / 1.12);
        const QPointF anchor = event->position();
        setZoom(zoom * factor, &anchor);
        event->accept();
        return;
    }
    const QPointF px = event->pixelDelta().isNull()
                           ? QPointF(event->angleDelta().x() * 0.45, event->angleDelta().y() * 0.45)
                           : QPointF(event->pixelDelta());
    scrollBy(px.x(), px.y());
    event->accept();
}

void SlateCanvas::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        spaceHeld_ = true;
        updateToolCursor();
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
    updateToolCursor();
    QWidget::enterEvent(event);
}

void SlateCanvas::focusInEvent(QFocusEvent* event) {
    updateToolCursor();
    QWidget::focusInEvent(event);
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

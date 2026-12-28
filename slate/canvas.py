"""Infinite vector canvas engine for Slate Whiteboard."""

from __future__ import annotations

import math
import time
from typing import Any

from PyQt6.QtCore import QMarginsF, QPointF, QRectF, QSizeF, Qt, QTimer, pyqtSignal
from PyQt6.QtGui import (
    QColor,
    QFont,
    QImage,
    QKeyEvent,
    QMouseEvent,
    QPainter,
    QPainterPath,
    QPageLayout,
    QPageSize,
    QPdfWriter,
    QPen,
    QPixmap,
    QPointingDevice,
    QPolygonF,
    QTabletEvent,
    QWheelEvent,
)
from PyQt6.QtWidgets import QApplication, QTextEdit, QWidget

from .models import (
    BoardItem,
    ImageItem,
    ShapeItem,
    StickyNoteItem,
    StrokeItem,
    TextItem,
    clone_items,
)
from .theme import PAGE_GAP, STICKY_COLORS, ThemePalette, page_dimensions


def _dist_point_to_segment(px: float, py: float, x1: float, y1: float, x2: float, y2: float) -> float:
    dx, dy = x2 - x1, y2 - y1
    len_sq = dx * dx + dy * dy
    if len_sq == 0.0:
        return math.hypot(px - x1, py - y1)
    t = max(0.0, min(1.0, ((px - x1) * dx + (py - y1) * dy) / len_sq))
    return math.hypot(px - (x1 + t * dx), py - (y1 + t * dy))


class SlateCanvas(QWidget):
    """High-DPI infinite canvas supporting pens, stylus buttons, Excalidraw eraser, shapes, notes, text, images, and laser."""

    zoomChanged = pyqtSignal(float)
    selectionChanged = pyqtSignal(int)
    boardModified = pyqtSignal()
    canvasClicked = pyqtSignal()
    temporaryToolChanged = pyqtSignal(str)
    pdfPagesChanged = pyqtSignal(int, int)  # current_index, total_pages
    scrollChanged = pyqtSignal()
    imageInserted = pyqtSignal()

    def __init__(self, theme: ThemePalette, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.setMouseTracking(True)
        self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
        self.setAcceptDrops(True)
        self.setAttribute(Qt.WidgetAttribute.WA_OpaquePaintEvent, True)
        self.setAttribute(Qt.WidgetAttribute.WA_TabletTracking, True)

        self.theme = theme
        self.items: list[BoardItem] = []
        self.selected_ids: set[str] = set()
        self.clipboard_items: list[BoardItem] = []

        # Camera transform
        self.offset = QPointF(0.0, 0.0)
        self.zoom = 1.0

        # Background settings
        self.bg_color = QColor(theme.default_canvas_bg)
        self.bg_pattern = "dots"
        self.grid_spacing = 32
        self.grid_opacity = 0.22

        # Rnote-style document layout settings
        self.layout_mode = "infinite"  # "infinite" | "continuous" | "fixed"
        self.page_size = "A4"
        self.page_orientation = "portrait"
        self.page_count = 1
        self.show_page_borders = True

        # Active tool state
        self.tool = "pen"
        self.stroke_color = "#F8FAFC" if theme.is_dark else "#0F172A"
        self.fill_color = ""
        self.stroke_width = 3.5
        self.stroke_opacity = 1.0
        self.stroke_style = "solid"
        self.highlighter_color = "#FDE047"
        self.highlighter_width = 36.0
        self.highlighter_opacity = 0.36
        self.mode = "board"  # "board" | "pdf"
        self.page_offsets: list[float] = []  # world y centers for PDF pages
        self.current_page_idx = 0
        self.locked_ids: set[str] = set()  # PDF document pages stay locked while annotating
        self.eraser_radius = 24.0
        self.note_color_idx = 0
        self.text_size = 22
        self.text_bold = False

        # Undo / Redo
        self._undo_stack: list[list[BoardItem]] = []
        self._redo_stack: list[list[BoardItem]] = []

        # Interaction state
        self._active_stroke: StrokeItem | None = None
        self._active_shape: ShapeItem | None = None
        self._marquee_start: QPointF | None = None
        self._marquee_end: QPointF | None = None
        self._dragging_selection = False
        self._drag_last_world = QPointF()
        self._drag_snapshot_pushed = False
        self._resizing_handle: str | None = None  # "tl", "tr", "bl", "br"
        self._resize_item: BoardItem | None = None
        self._resize_origin_rect = QRectF()
        self._resize_aspect = 1.0
        self._panning = False
        self._space_held = False
        self._pan_last_screen = QPointF()
        self._cursor_screen = QPointF(-100, -100)

        # Tablet / stylus tracking
        self._tablet_mode: str | None = None  # None, "draw", "erase", "pan"
        self._hover_temp_eraser = False

        # Excalidraw-style fading eraser trail & preview-fade ids
        self._erasing = False
        self._pending_erase_ids: set[str] = set()
        self._eraser_trail: list[tuple[float, float, float]] = []  # world x, y, timestamp
        self._eraser_timer = QTimer(self)
        self._eraser_timer.setInterval(16)
        self._eraser_timer.timeout.connect(self._tick_eraser)

        # Laser fading trail
        self._laser_points: list[tuple[float, float, float]] = []
        self._laser_drawing = False
        self._laser_timer = QTimer(self)
        self._laser_timer.setInterval(16)
        self._laser_timer.timeout.connect(self._tick_laser)

        # Inline editor overlay
        self._editor: QTextEdit | None = None
        self._editing_item: StickyNoteItem | TextItem | None = None

    # ---------- Coordinate Helpers ----------
    def screen_to_world(self, p: QPointF) -> QPointF:
        return QPointF((p.x() - self.offset.x()) / self.zoom, (p.y() - self.offset.y()) / self.zoom)

    def world_to_screen(self, p: QPointF) -> QPointF:
        return QPointF(p.x() * self.zoom + self.offset.x(), p.y() * self.zoom + self.offset.y())

    def is_paged_mode(self) -> bool:
        return self.mode != "pdf" and self.layout_mode in ("fixed", "continuous")

    def get_page_rects(self) -> list[QRectF]:
        pw, ph = page_dimensions(self.page_size, self.page_orientation)
        rects: list[QRectF] = []
        y = 0.0
        for _ in range(max(1, self.page_count)):
            rects.append(QRectF(-pw / 2.0, y, pw, ph))
            y += ph + PAGE_GAP
        return rects

    def add_page(self) -> None:
        self.page_count += 1
        self.pdfPagesChanged.emit(self.current_page_idx, self.page_count)
        self.scrollChanged.emit()
        self.boardModified.emit()
        self.update()

    def remove_last_page(self) -> None:
        if self.page_count > 1:
            self.page_count -= 1
            if self.current_page_idx >= self.page_count:
                self.current_page_idx = self.page_count - 1
            self.pdfPagesChanged.emit(self.current_page_idx, self.page_count)
            self.scrollChanged.emit()
            self.boardModified.emit()
            self.update()

    def _maybe_expand_continuous_pages(self, world_y: float) -> None:
        if self.mode == "pdf" or self.layout_mode != "continuous":
            return
        pw, ph = page_dimensions(self.page_size, self.page_orientation)
        last_bottom = self.page_count * ph + max(0, self.page_count - 1) * PAGE_GAP
        if world_y > last_bottom - 140.0:
            self.page_count += 1
            self.pdfPagesChanged.emit(self.current_page_idx, self.page_count)
            self.scrollChanged.emit()

    def reset_view(self) -> None:
        self.zoom = 1.0
        if self.is_paged_mode():
            pw, ph = page_dimensions(self.page_size, self.page_orientation)
            # Fit page nicely with breathing room
            fit_z = min(1.0, (max(320.0, float(self.width()) - 80.0)) / pw)
            self.zoom = max(0.3, fit_z)
            self.offset = QPointF(self.width() / 2.0, 86.0)
            self.current_page_idx = 0
        else:
            self.offset = QPointF(self.width() / 2.0, self.height() / 2.0)
        self.zoomChanged.emit(self.zoom)
        self.scrollChanged.emit()
        self.update()

    def set_zoom(self, new_zoom: float, anchor_screen: QPointF | None = None) -> None:
        new_zoom = max(0.25 if self.mode == "pdf" else 0.15, min(6.0, new_zoom))
        if anchor_screen is None:
            anchor_screen = QPointF(self.width() / 2.0, self.height() / 2.0)
        world_before = self.screen_to_world(anchor_screen)
        self.zoom = new_zoom
        self.offset = QPointF(
            anchor_screen.x() - world_before.x() * self.zoom,
            anchor_screen.y() - world_before.y() * self.zoom,
        )
        if self.mode == "pdf" or self.is_paged_mode():
            self._clamp_pdf_camera()
            self._update_current_page_from_scroll()
        self.zoomChanged.emit(self.zoom)
        self.scrollChanged.emit()
        self.update()

    def set_theme(self, theme: ThemePalette, update_bg: bool = False) -> None:
        self.theme = theme
        if update_bg:
            self.bg_color = QColor(theme.default_canvas_bg)
        self.update()

    # ---------- History ----------
    def push_undo(self) -> None:
        self._undo_stack.append(clone_items(self.items))
        if len(self._undo_stack) > 80:
            self._undo_stack.pop(0)
        self._redo_stack.clear()
        self.boardModified.emit()

    def undo(self) -> None:
        self._commit_editor()
        if not self._undo_stack:
            return
        self._redo_stack.append(clone_items(self.items))
        self.items = self._undo_stack.pop()
        self.selected_ids.clear()
        self.selectionChanged.emit(0)
        self.boardModified.emit()
        self.update()

    def redo(self) -> None:
        self._commit_editor()
        if not self._redo_stack:
            return
        self._undo_stack.append(clone_items(self.items))
        self.items = self._redo_stack.pop()
        self.selected_ids.clear()
        self.selectionChanged.emit(0)
        self.boardModified.emit()
        self.update()

    def clear_board(self) -> None:
        self._commit_editor()
        if not self.items:
            return
        self.push_undo()
        self.items.clear()
        self.selected_ids.clear()
        self.selectionChanged.emit(0)
        self.update()

    def delete_selected(self) -> None:
        if not self.selected_ids:
            return
        self.push_undo()
        self.items = [it for it in self.items if it.id not in self.selected_ids]
        self.selected_ids.clear()
        self.selectionChanged.emit(0)
        self.update()

    def duplicate_selected(self) -> None:
        if not self.selected_ids:
            return
        sel = [it for it in self.items if it.id in self.selected_ids]
        self.push_undo()
        clones = clone_items(sel)
        self.selected_ids.clear()
        import uuid
        for c in clones:
            c.id = uuid.uuid4().hex[:12]
            c.translate(24, 24)
            self.items.append(c)
            self.selected_ids.add(c.id)
        self.selectionChanged.emit(len(self.selected_ids))
        self.update()

    def copy_selected(self) -> None:
        sel = [it for it in self.items if it.id in self.selected_ids]
        if sel:
            self.clipboard_items = clone_items(sel)

    def paste_clipboard(self) -> None:
        cb = QApplication.clipboard()
        if cb and cb.mimeData() and cb.mimeData().hasImage():
            img = cb.image()
            if not img.isNull():
                pm = QPixmap.fromImage(img)
                center = self.screen_to_world(QPointF(self.width() / 2.0, self.height() / 2.0))
                self.insert_pixmap(pm, center)
                return
        if not self.clipboard_items:
            return
        self.push_undo()
        clones = clone_items(self.clipboard_items)
        self.selected_ids.clear()
        import uuid
        for c in clones:
            c.id = uuid.uuid4().hex[:12]
            c.translate(28, 28)
            self.items.append(c)
            self.selected_ids.add(c.id)
        self.clipboard_items = clone_items(clones)
        self.selectionChanged.emit(len(self.selected_ids))
        self.update()

    def bring_forward(self) -> None:
        if not self.selected_ids:
            return
        self.push_undo()
        rest = [it for it in self.items if it.id not in self.selected_ids]
        sel = [it for it in self.items if it.id in self.selected_ids]
        self.items = rest + sel
        self.update()

    def send_backward(self) -> None:
        if not self.selected_ids:
            return
        self.push_undo()
        sel = [it for it in self.items if it.id in self.selected_ids]
        rest = [it for it in self.items if it.id not in self.selected_ids]
        self.items = sel + rest
        self.update()

    def insert_pixmap(self, pm: QPixmap, world_pos: QPointF | None = None) -> None:
        if pm.isNull():
            return
        if world_pos is None:
            world_pos = self.screen_to_world(QPointF(self.width() / 2.0, self.height() / 2.0))
        self.push_undo()
        item = ImageItem.from_pixmap(pm, world_pos)
        self.items.append(item)
        self.selected_ids = {item.id}
        self._maybe_expand_continuous_pages(item.bounding_rect().bottom())
        self.selectionChanged.emit(1)
        self.imageInserted.emit()
        self.update()

    def render_to_image(self) -> QImage:
        if not self.items:
            img = QImage(1280, 720, QImage.Format.Format_ARGB32)
            img.fill(self.bg_color)
            return img
        rect = self.items[0].bounding_rect()
        for it in self.items[1:]:
            rect = rect.united(it.bounding_rect())
        rect = rect.adjusted(-50, -50, 50, 50)
        w = max(200, min(6000, int(rect.width())))
        h = max(200, min(6000, int(rect.height())))
        img = QImage(w, h, QImage.Format.Format_ARGB32)
        img.fill(self.bg_color)
        p = QPainter(img)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        p.setRenderHint(QPainter.RenderHint.SmoothPixmapTransform)
        p.translate(-rect.left(), -rect.top())
        for it in self.items:
            self._paint_item(p, it)
        p.end()
        return img

    # ---------- Inline Editor ----------
    def _open_editor(self, item: StickyNoteItem | TextItem) -> None:
        self._commit_editor()
        self._editing_item = item
        ed = QTextEdit(self)
        ed.setPlainText(item.text)
        ed.setFrameShape(QTextEdit.Shape.NoFrame)
        screen_pos = self.world_to_screen(QPointF(item.x, item.y))
        if isinstance(item, StickyNoteItem):
            ed.setGeometry(
                int(screen_pos.x() + 10),
                int(screen_pos.y() + 10),
                max(120, int(item.w * self.zoom - 20)),
                max(90, int(item.h * self.zoom - 20)),
            )
            ed.setStyleSheet(
                f"QTextEdit {{ background: {item.bg_color}; color: {item.text_color}; "
                f"font-size: {max(10, int(item.font_size * self.zoom))}px; border: none; }}"
            )
        else:
            weight = "bold" if item.bold else "normal"
            ed.setGeometry(int(screen_pos.x()), int(screen_pos.y()), 280, max(60, int(item.font_size * 2.5 * self.zoom)))
            ed.setStyleSheet(
                f"QTextEdit {{ background: rgba(59, 130, 246, 0.08); color: {item.color}; "
                f"font-size: {max(10, int(item.font_size * self.zoom))}px; font-weight: {weight}; "
                f"border: 1.5px solid {self.theme.accent.name()}; border-radius: 6px; padding: 4px; }}"
            )
        ed.show()
        ed.setFocus()
        self._editor = ed
        self.update()

    def _commit_editor(self) -> None:
        if self._editor is None or self._editing_item is None:
            return
        text = self._editor.toPlainText()
        self._editing_item.text = text
        if isinstance(self._editing_item, TextItem) and not text.strip():
            self.items = [it for it in self.items if it.id != self._editing_item.id]
        self._editor.deleteLater()
        self._editor = None
        self._editing_item = None
        self.boardModified.emit()
        self.update()

    # ---------- Hit Testing & Excalidraw Eraser ----------
    def _hit_item_with_radius(self, world_pos: QPointF, radius: float, item: BoardItem) -> bool:
        if isinstance(item, StrokeItem):
            if not item.bounding_rect().adjusted(-radius, -radius, radius, radius).contains(world_pos):
                return False
            pts = item.points
            if len(pts) == 1:
                return math.hypot(world_pos.x() - pts[0][0], world_pos.y() - pts[0][1]) <= radius + item.width / 2
            for i in range(1, len(pts)):
                d = _dist_point_to_segment(world_pos.x(), world_pos.y(), pts[i - 1][0], pts[i - 1][1], pts[i][0], pts[i][1])
                if d <= radius + item.width / 2:
                    return True
            return False
        if isinstance(item, ShapeItem):
            if item.shape_type in ("line", "arrow"):
                return _dist_point_to_segment(world_pos.x(), world_pos.y(), item.x1, item.y1, item.x2, item.y2) <= radius + item.width / 2
            return item.bounding_rect().adjusted(-radius / 2, -radius / 2, radius / 2, radius / 2).contains(world_pos)
        return item.bounding_rect().adjusted(-radius / 3, -radius / 3, radius / 3, radius / 3).contains(world_pos)

    def _is_locked(self, item: BoardItem) -> bool:
        return item.id in self.locked_ids

    def _hit_item(self, world_pos: QPointF) -> BoardItem | None:
        tol = 8.0 / self.zoom
        for it in reversed(self.items):
            if self._is_locked(it):
                continue
            if self._hit_item_with_radius(world_pos, tol, it):
                return it
        return None

    def _begin_erase(self, screen_pos: QPointF) -> None:
        self._erasing = True
        self._pending_erase_ids.clear()
        wpos = self.screen_to_world(screen_pos)
        self._eraser_trail.append((wpos.x(), wpos.y(), time.monotonic()))
        if not self._eraser_timer.isActive():
            self._eraser_timer.start()
        self._mark_erase_at(wpos)
        self.update()

    def _extend_erase(self, screen_pos: QPointF) -> None:
        wpos = self.screen_to_world(screen_pos)
        self._eraser_trail.append((wpos.x(), wpos.y(), time.monotonic()))
        self._mark_erase_at(wpos)
        self.update()

    def _mark_erase_at(self, world_pos: QPointF) -> None:
        r = max(10.0, self.eraser_radius) / self.zoom
        for it in self.items:
            if it.id in self._pending_erase_ids or self._is_locked(it):
                continue
            if self._hit_item_with_radius(world_pos, r, it):
                self._pending_erase_ids.add(it.id)

    def _end_erase(self) -> None:
        self._erasing = False
        if self._pending_erase_ids:
            self.push_undo()
            self.items = [it for it in self.items if it.id not in self._pending_erase_ids]
            self.selected_ids -= self._pending_erase_ids
            self._pending_erase_ids.clear()
            self.selectionChanged.emit(len(self.selected_ids))
        if self.tool != "eraser":
            self.temporaryToolChanged.emit("")
        self.update()

    def _tick_eraser(self) -> None:
        now = time.monotonic()
        self._eraser_trail = [pt for pt in self._eraser_trail if now - pt[2] < 0.28]
        if not self._eraser_trail and not self._erasing:
            self._eraser_timer.stop()
        self.update()

    def _tick_laser(self) -> None:
        now = time.monotonic()
        self._laser_points = [pt for pt in self._laser_points if now - pt[2] < 1.15]
        if not self._laser_points and not self._laser_drawing:
            self._laser_timer.stop()
        self.update()

    def _paint_tapered_trail(
        self,
        p: QPainter,
        points: list[tuple[float, float, float]],
        max_age: float,
        max_width: float,
        color: QColor,
    ) -> None:
        """Render a seamless tapered ribbon polygon with zero overlapping cap beads."""
        if len(points) < 2:
            return
        now = time.monotonic()
        left_pts: list[QPointF] = []
        right_pts: list[QPointF] = []

        for i, (x, y, ts) in enumerate(points):
            age = now - ts
            t = max(0.0, 1.0 - age / max_age)
            if i == 0:
                tx, ty = points[1][0] - x, points[1][1] - y
            elif i == len(points) - 1:
                tx, ty = x - points[i - 1][0], y - points[i - 1][1]
            else:
                tx, ty = points[i + 1][0] - points[i - 1][0], points[i + 1][1] - points[i - 1][1]
            length = math.hypot(tx, ty)
            if length < 1e-4:
                nx, ny = 0.0, 0.0
            else:
                nx, ny = -ty / length, tx / length
            half_w = (max_width * t) / (2.0 * self.zoom)
            left_pts.append(QPointF(x + nx * half_w, y + ny * half_w))
            right_pts.append(QPointF(x - nx * half_w, y - ny * half_w))

        poly = QPolygonF(left_pts + list(reversed(right_pts)))
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(color)
        p.drawPolygon(poly)

    # ---------- Painting ----------
    def paintEvent(self, _) -> None:
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        p.setRenderHint(QPainter.RenderHint.SmoothPixmapTransform)

        if self.is_paged_mode():
            desk_bg = QColor("#0B0D12") if self.theme.is_dark else QColor("#E2E8F0")
            p.fillRect(self.rect(), desk_bg)
            p.save()
            p.translate(self.offset)
            p.scale(self.zoom, self.zoom)
            for pr in self.get_page_rects():
                # Soft paper drop shadow
                p.setPen(Qt.PenStyle.NoPen)
                p.setBrush(QColor(0, 0, 0, 52 if self.theme.is_dark else 26))
                p.drawRoundedRect(pr.translated(0, 6 / self.zoom), 4 / self.zoom, 4 / self.zoom)
                # Paper fill
                p.setBrush(self.bg_color)
                p.drawRect(pr)
                # Pattern clipped strictly inside page bounds
                p.save()
                p.setClipRect(pr)
                self._paint_pattern_in_world_rect(p, pr)
                p.restore()
                if self.show_page_borders:
                    bcol = QColor(255, 255, 255, 36) if self.theme.is_dark else QColor(15, 23, 42, 34)
                    p.setPen(QPen(bcol, 1.2 / self.zoom))
                    p.setBrush(Qt.BrushStyle.NoBrush)
                    p.drawRect(pr)
            p.restore()
        else:
            p.fillRect(self.rect(), self.bg_color)
            self._paint_background_pattern(p)

        p.save()
        p.translate(self.offset)
        p.scale(self.zoom, self.zoom)

        for it in self.items:
            if it.id in self._pending_erase_ids:
                p.save()
                p.setOpacity(0.22)
                self._paint_item(p, it)
                p.restore()
            else:
                self._paint_item(p, it)
            if it.id in self.selected_ids and it.id not in self._pending_erase_ids:
                r = it.bounding_rect().adjusted(-5, -5, 5, 5)
                p.setPen(QPen(self.theme.accent, 1.8 / self.zoom, Qt.PenStyle.DashLine))
                p.setBrush(Qt.BrushStyle.NoBrush)
                p.drawRoundedRect(r, 6 / self.zoom, 6 / self.zoom)
                if len(self.selected_ids) == 1 and isinstance(it, (ImageItem, StickyNoteItem, ShapeItem)):
                    hs = 8.5 / self.zoom
                    p.setPen(QPen(self.theme.accent, 1.8 / self.zoom))
                    p.setBrush(QColor("#FFFFFF"))
                    for pt in (r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()):
                        p.drawRoundedRect(QRectF(pt.x() - hs / 2, pt.y() - hs / 2, hs, hs), 2.5 / self.zoom, 2.5 / self.zoom)

        if self._active_stroke is not None:
            self._paint_stroke(p, self._active_stroke)
        if self._active_shape is not None:
            self._paint_shape(p, self._active_shape)

        if self._marquee_start is not None and self._marquee_end is not None:
            mr = QRectF(self._marquee_start, self._marquee_end).normalized()
            fill = QColor(self.theme.accent)
            fill.setAlpha(32)
            p.setPen(QPen(self.theme.accent, 1.5 / self.zoom))
            p.setBrush(fill)
            p.drawRect(mr)

        # Excalidraw-style smooth tapered eraser ribbon trail (zero beads!)
        if len(self._eraser_trail) >= 2:
            is_bg_dark = self.bg_color.lightnessF() < 0.5
            trail_col = QColor(226, 232, 240, 125) if is_bg_dark else QColor(100, 116, 139, 105)
            self._paint_tapered_trail(p, self._eraser_trail, 0.28, 12.0, trail_col)

        # Smooth tapered glowing laser pointer trail (zero beads!)
        if len(self._laser_points) >= 2:
            self._paint_tapered_trail(p, self._laser_points, 1.15, 11.0, QColor(244, 63, 94, 115))
            self._paint_tapered_trail(p, self._laser_points, 1.15, 4.2, QColor(255, 228, 230, 240))

        p.restore()

        # Subtle eraser ring cursor
        if self.tool == "eraser" and self._cursor_screen.x() >= 0:
            is_bg_dark = self.bg_color.lightnessF() < 0.5
            ring_col = QColor(241, 245, 249, 175) if is_bg_dark else QColor(15, 23, 42, 160)
            p.setPen(QPen(ring_col, 1.4))
            p.setBrush(QColor(ring_col.red(), ring_col.green(), ring_col.blue(), 18))
            p.drawEllipse(self._cursor_screen, 9.0, 9.0)

    def _paint_pattern_in_world_rect(self, p: QPainter, rect: QRectF) -> None:
        if self.bg_pattern == "none":
            return
        step = float(max(12, self.grid_spacing))
        if step * self.zoom < 6.0:
            return
        is_bg_dark = self.bg_color.lightnessF() < 0.5
        base = QColor(255, 255, 255) if is_bg_dark else QColor(15, 23, 42)
        alpha = int(max(0.05, min(0.85, self.grid_opacity)) * 255)
        col = QColor(base.red(), base.green(), base.blue(), alpha)
        major_col = QColor(base.red(), base.green(), base.blue(), min(255, int(alpha * 1.9)))

        if self.bg_pattern == "dots":
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(col)
            r = max(1.0, min(2.2, 1.5))
            x = rect.left() + step
            while x < rect.right():
                y = rect.top() + step
                while y < rect.bottom():
                    p.drawEllipse(QPointF(x, y), r, r)
                    y += step
                x += step
        elif self.bg_pattern in ("grid", "wide_grid", "hybrid"):
            gs = step * 1.8 if self.bg_pattern == "wide_grid" else step
            p.setPen(QPen(col, 1.0 / self.zoom))
            x = rect.left() + gs
            while x < rect.right():
                p.drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()))
                x += gs
            y = rect.top() + gs
            while y < rect.bottom():
                p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y))
                y += gs
            if self.bg_pattern == "hybrid":
                big = gs * 4.0
                p.setPen(QPen(major_col, 1.2 / self.zoom))
                x = rect.left() + big
                while x < rect.right():
                    p.drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()))
                    x += big
                y = rect.top() + big
                while y < rect.bottom():
                    p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y))
                    y += big
        elif self.bg_pattern == "ruled":
            p.setPen(QPen(col, 1.0 / self.zoom))
            y = rect.top() + step * 1.2
            while y < rect.bottom():
                p.drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y))
                y += step
        elif self.bg_pattern == "isometric":
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(col)
            dy = step * math.sin(math.radians(60))
            row = 0
            y = rect.top() + dy
            while y < rect.bottom():
                x_shift = (step / 2.0) if (row % 2) else 0.0
                x = rect.left() + x_shift + step * 0.5
                while x < rect.right():
                    p.drawEllipse(QPointF(x, y), 1.4, 1.4)
                    x += step
                y += dy
                row += 1

    def _paint_background_pattern(self, p: QPainter) -> None:
        if self.bg_pattern == "none":
            return
        spacing = self.grid_spacing * self.zoom
        if spacing < 8.0:
            return
        is_bg_dark = self.bg_color.lightnessF() < 0.5
        base = QColor(255, 255, 255) if is_bg_dark else QColor(15, 23, 42)
        alpha = int(max(0.05, min(0.85, self.grid_opacity)) * 255)
        col = QColor(base.red(), base.green(), base.blue(), alpha)
        major_col = QColor(base.red(), base.green(), base.blue(), min(255, int(alpha * 1.9)))

        w, h = self.width(), self.height()
        ox = self.offset.x() % spacing
        oy = self.offset.y() % spacing

        if self.bg_pattern == "dots":
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(col)
            r = max(1.0, min(2.4, 1.5 * self.zoom))
            x = ox
            while x < w:
                y = oy
                while y < h:
                    p.drawEllipse(QPointF(x, y), r, r)
                    y += spacing
                x += spacing
        elif self.bg_pattern in ("grid", "wide_grid", "hybrid"):
            step = spacing * 1.8 if self.bg_pattern == "wide_grid" else spacing
            ox2 = self.offset.x() % step
            oy2 = self.offset.y() % step
            p.setPen(QPen(col, 1.0))
            x = ox2
            while x < w:
                p.drawLine(QPointF(x, 0), QPointF(x, h))
                x += step
            y = oy2
            while y < h:
                p.drawLine(QPointF(0, y), QPointF(w, y))
                y += step
            if self.bg_pattern == "hybrid":
                big = step * 4.0
                p.setPen(QPen(major_col, 1.2))
                x = self.offset.x() % big
                while x < w:
                    p.drawLine(QPointF(x, 0), QPointF(x, h))
                    x += big
                y = self.offset.y() % big
                while y < h:
                    p.drawLine(QPointF(0, y), QPointF(w, y))
                    y += big
        elif self.bg_pattern == "ruled":
            p.setPen(QPen(col, 1.0))
            y = oy
            while y < h:
                p.drawLine(QPointF(0, y), QPointF(w, y))
                y += spacing
        elif self.bg_pattern == "isometric":
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(col)
            dy = spacing * math.sin(math.radians(60))
            row = int(-self.offset.y() / dy) - 2
            while row * dy + self.offset.y() < h + dy:
                yy = row * dy + self.offset.y()
                x_shift = (spacing / 2.0) if (row % 2) else 0.0
                x = (self.offset.x() + x_shift) % spacing - spacing
                while x < w + spacing:
                    p.drawEllipse(QPointF(x, yy), 1.4, 1.4)
                    x += spacing
                row += 1

    def _paint_item(self, p: QPainter, item: BoardItem) -> None:
        if isinstance(item, StrokeItem):
            self._paint_stroke(p, item)
        elif isinstance(item, ShapeItem):
            self._paint_shape(p, item)
        elif isinstance(item, StickyNoteItem):
            self._paint_note(p, item)
        elif isinstance(item, TextItem):
            self._paint_text(p, item)
        elif isinstance(item, ImageItem):
            pm = item.pixmap()
            if not pm.isNull():
                p.save()
                p.setCompositionMode(QPainter.CompositionMode.CompositionMode_SourceOver)
                # Explicit opaque brush/pen reset prevents Qt6 QPdfWriter from leaking prior pattern alpha
                p.setBrush(QColor(255, 255, 255, 255))
                p.setPen(QPen(QColor(255, 255, 255, 255), 1.0))
                p.setOpacity(p.opacity() * item.opacity)
                p.drawImage(QRectF(item.x, item.y, item.w, item.h), pm.toImage())
                p.restore()

    def _paint_stroke(self, p: QPainter, s: StrokeItem) -> None:
        pts = s.points
        if not pts:
            return
        p.save()
        p.setOpacity(p.opacity() * s.opacity)
        pen_style = Qt.PenStyle.DashLine if s.style == "dashed" else (Qt.PenStyle.DotLine if s.style == "dotted" else Qt.PenStyle.SolidLine)

        if len(pts) == 1:
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(QColor(s.color))
            p.drawEllipse(QPointF(pts[0][0], pts[0][1]), s.width / 2, s.width / 2)
            p.restore()
            return

        if s.pen_type == "rainbow":
            for i in range(1, len(pts)):
                hue = (i * 4) % 360
                col = QColor.fromHsv(hue, 220, 250)
                w = max(1.0, s.width * (0.55 + 0.7 * pts[i][2]))
                p.setPen(QPen(col, w, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin))
                p.drawLine(QPointF(pts[i - 1][0], pts[i - 1][1]), QPointF(pts[i][0], pts[i][1]))
            p.restore()
            return

        path = QPainterPath()
        path.moveTo(pts[0][0], pts[0][1])
        for i in range(1, len(pts) - 1):
            mx = (pts[i][0] + pts[i + 1][0]) / 2.0
            my = (pts[i][1] + pts[i + 1][1]) / 2.0
            path.quadTo(pts[i][0], pts[i][1], mx, my)
        path.lineTo(pts[-1][0], pts[-1][1])

        cap = Qt.PenCapStyle.FlatCap if s.pen_type == "highlighter" else Qt.PenCapStyle.RoundCap
        p.setPen(QPen(QColor(s.color), s.width, pen_style, cap, Qt.PenJoinStyle.RoundJoin))
        p.setBrush(Qt.BrushStyle.NoBrush)
        p.drawPath(path)
        p.restore()

    def _paint_shape(self, p: QPainter, sh: ShapeItem) -> None:
        p.save()
        p.setOpacity(p.opacity() * sh.opacity)
        pen_style = Qt.PenStyle.DashLine if sh.style == "dashed" else (Qt.PenStyle.DotLine if sh.style == "dotted" else Qt.PenStyle.SolidLine)
        p.setPen(QPen(QColor(sh.color), sh.width, pen_style, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin))
        p.setBrush(QColor(sh.fill_color) if sh.fill_color else Qt.BrushStyle.NoBrush)

        r = QRectF(QPointF(sh.x1, sh.y1), QPointF(sh.x2, sh.y2)).normalized()
        if sh.shape_type == "rect":
            p.drawRoundedRect(r, 8, 8)
        elif sh.shape_type == "ellipse":
            p.drawEllipse(r)
        elif sh.shape_type == "diamond":
            mx, my = r.center().x(), r.center().y()
            p.drawPolygon(QPolygonF([QPointF(mx, r.top()), QPointF(r.right(), my), QPointF(mx, r.bottom()), QPointF(r.left(), my)]))
        elif sh.shape_type == "triangle":
            p.drawPolygon(QPolygonF([QPointF(r.center().x(), r.top()), QPointF(r.right(), r.bottom()), QPointF(r.left(), r.bottom())]))
        elif sh.shape_type == "line":
            p.drawLine(QPointF(sh.x1, sh.y1), QPointF(sh.x2, sh.y2))
        elif sh.shape_type == "arrow":
            p.drawLine(QPointF(sh.x1, sh.y1), QPointF(sh.x2, sh.y2))
            angle = math.atan2(sh.y2 - sh.y1, sh.x2 - sh.x1)
            head = max(11.0, sh.width * 3.6)
            p1 = QPointF(sh.x2 - head * math.cos(angle - 0.45), sh.y2 - head * math.sin(angle - 0.45))
            p2 = QPointF(sh.x2 - head * math.cos(angle + 0.45), sh.y2 - head * math.sin(angle + 0.45))
            p.setPen(QPen(QColor(sh.color), sh.width, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin))
            p.drawLine(QPointF(sh.x2, sh.y2), p1)
            p.drawLine(QPointF(sh.x2, sh.y2), p2)
        p.restore()

    def _paint_note(self, p: QPainter, note: StickyNoteItem) -> None:
        r = QRectF(note.x, note.y, note.w, note.h)
        p.save()
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(QColor(0, 0, 0, 42))
        p.drawRoundedRect(r.translated(0, 5), 10, 10)
        p.setBrush(QColor(note.bg_color))
        p.setPen(QPen(QColor(0, 0, 0, 22), 1.0))
        p.drawRoundedRect(r, 10, 10)
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(QColor(255, 255, 255, 65))
        p.drawRoundedRect(QRectF(r.left() + 8, r.top() + 5, r.width() - 16, 6), 3, 3)
        p.setPen(QColor(note.text_color))
        f = QFont()
        f.setPointSize(note.font_size)
        p.setFont(f)
        p.drawText(r.adjusted(14, 16, -14, -12), Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignTop | Qt.TextFlag.TextWordWrap, note.text or "Double-click to edit...")
        p.restore()

    def _paint_text(self, p: QPainter, t: TextItem) -> None:
        if self._editing_item is t:
            return
        p.save()
        p.setPen(QColor(t.color))
        f = QFont()
        f.setPointSize(t.font_size)
        f.setBold(t.bold)
        p.setFont(f)
        p.drawText(t.bounding_rect(), Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignTop, t.text)
        p.restore()

    # ---------- Drawing Helpers ----------
    def _begin_stroke(self, screen_pos: QPointF, pressure: float) -> None:
        wpos = self.screen_to_world(screen_pos)
        if self.tool == "laser":
            self._laser_drawing = True
            self._laser_points.append((wpos.x(), wpos.y(), time.monotonic()))
            if not self._laser_timer.isActive():
                self._laser_timer.start()
            return
        if self.tool == "highlighter":
            self._active_stroke = StrokeItem(
                points=[(wpos.x(), wpos.y(), pressure)],
                color=self.highlighter_color,
                width=self.highlighter_width,
                opacity=self.highlighter_opacity,
                style="solid",
                pen_type="highlighter",
            )
        elif self.tool == "rainbow":
            self._active_stroke = StrokeItem(
                points=[(wpos.x(), wpos.y(), pressure)],
                color=self.stroke_color,
                width=self.stroke_width,
                opacity=self.stroke_opacity,
                style="solid",
                pen_type="rainbow",
            )
        else:
            self._active_stroke = StrokeItem(
                points=[(wpos.x(), wpos.y(), pressure)],
                color=self.stroke_color,
                width=self.stroke_width,
                opacity=self.stroke_opacity,
                style=self.stroke_style,
                pen_type="pen",
            )
        self.update()

    def _extend_stroke(self, screen_pos: QPointF, pressure: float) -> None:
        wpos = self.screen_to_world(screen_pos)
        if self.tool == "laser" and self._laser_drawing:
            self._laser_points.append((wpos.x(), wpos.y(), time.monotonic()))
            self.update()
            return
        if self._active_stroke is not None:
            self._active_stroke.points.append((wpos.x(), wpos.y(), pressure))
            self.update()

    def _end_stroke(self) -> None:
        if self.tool == "laser":
            self._laser_drawing = False
            return
        if self._active_stroke is not None:
            self.push_undo()
            self.items.append(self._active_stroke)
            if self._active_stroke.points:
                max_y = max(pt[1] for pt in self._active_stroke.points)
                self._maybe_expand_continuous_pages(max_y)
            self._active_stroke = None
            self.update()

    # ---------- Full Stylus / Pen & Barrel Button Support ----------
    def tabletEvent(self, event: QTabletEvent) -> None:
        spos = event.position()
        self._cursor_screen = spos
        pr = max(0.15, min(1.0, event.pressure()))
        is_eraser_tip = (event.pointerType() == QPointingDevice.PointerType.Eraser)
        btns = event.buttons()
        side_erase = bool(btns & Qt.MouseButton.RightButton)
        side_pan = bool(btns & Qt.MouseButton.MiddleButton) or bool(btns & Qt.MouseButton.BackButton)

        if event.type() == QTabletEvent.Type.TabletPress:
            self.canvasClicked.emit()
            self._commit_editor()
            if side_pan:
                self._tablet_mode = "pan"
                self._pan_last_screen = spos
                self.setCursor(Qt.CursorShape.ClosedHandCursor)
                event.accept()
                return
            if is_eraser_tip or side_erase or self.tool == "eraser":
                self._tablet_mode = "erase"
                if self.tool != "eraser" and not self._hover_temp_eraser:
                    self._hover_temp_eraser = True
                    self.temporaryToolChanged.emit("eraser")
                self._begin_erase(spos)
                event.accept()
                return
            if self.tool in ("pen", "highlighter", "rainbow", "laser"):
                self._tablet_mode = "draw"
                self._begin_stroke(spos, pr)
                event.accept()
                return
            # For select/shapes/notes/text, let Qt synthesize mouse events
            self._tablet_mode = None
            super().tabletEvent(event)
            return

        if event.type() == QTabletEvent.Type.TabletMove:
            if self._tablet_mode == "pan":
                self.offset += (spos - self._pan_last_screen)
                self._pan_last_screen = spos
                self.update()
                event.accept()
                return
            if self._tablet_mode == "erase":
                self._extend_erase(spos)
                event.accept()
                return
            if self._tablet_mode == "draw":
                self._extend_stroke(spos, pr)
                event.accept()
                return
            # Hovering with stylus button pressed or flipped to eraser tip -> zip pill immediately!
            if self._tablet_mode is None:
                want_eraser = (is_eraser_tip or side_erase) and (self.tool != "eraser")
                if want_eraser and not self._hover_temp_eraser:
                    self._hover_temp_eraser = True
                    self.temporaryToolChanged.emit("eraser")
                elif not want_eraser and self._hover_temp_eraser:
                    self._hover_temp_eraser = False
                    self.temporaryToolChanged.emit("")
            if self.tool == "eraser":
                self.update()
            super().tabletEvent(event)
            return

        if event.type() == QTabletEvent.Type.TabletLeaveProximity:
            if self._hover_temp_eraser:
                self._hover_temp_eraser = False
                self.temporaryToolChanged.emit("")
            event.accept()
            return

        if event.type() == QTabletEvent.Type.TabletRelease:
            mode = self._tablet_mode
            self._tablet_mode = None
            if mode == "pan":
                self.setCursor(Qt.CursorShape.CrossCursor)
                event.accept()
                return
            if mode == "erase":
                self._end_erase()
                # If button still held or eraser tip still facing canvas, keep pill on eraser
                if (is_eraser_tip or side_erase) and self.tool != "eraser":
                    self._hover_temp_eraser = True
                    self.temporaryToolChanged.emit("eraser")
                else:
                    self._hover_temp_eraser = False
                    if self.tool != "eraser":
                        self.temporaryToolChanged.emit("")
                event.accept()
                return
            if mode == "draw":
                self._end_stroke()
                event.accept()
                return
            super().tabletEvent(event)
            return

        super().tabletEvent(event)

    # ---------- Mouse Events ----------
    def mousePressEvent(self, event: QMouseEvent) -> None:
        if self._tablet_mode is not None:
            return
        self.canvasClicked.emit()
        self._commit_editor()
        spos = event.position()
        wpos = self.screen_to_world(spos)
        self._cursor_screen = spos

        if event.button() == Qt.MouseButton.MiddleButton or self._space_held or self.tool == "pan":
            self._panning = True
            self._pan_last_screen = spos
            self.setCursor(Qt.CursorShape.ClosedHandCursor)
            return

        # Right-click drag anywhere erases smoothly with Excalidraw trail
        if event.button() == Qt.MouseButton.RightButton:
            if self.tool != "eraser":
                self.temporaryToolChanged.emit("eraser")
            self._begin_erase(spos)
            return

        if event.button() != Qt.MouseButton.LeftButton:
            return

        if self.tool in ("pen", "highlighter", "rainbow", "laser"):
            self._begin_stroke(spos, 0.72)
        elif self.tool == "eraser":
            self._begin_erase(spos)
        elif self.tool in ("rect", "ellipse", "diamond", "triangle", "line", "arrow"):
            self._active_shape = ShapeItem(
                shape_type=self.tool,
                x1=wpos.x(),
                y1=wpos.y(),
                x2=wpos.x(),
                y2=wpos.y(),
                color=self.stroke_color,
                fill_color=self.fill_color,
                width=self.stroke_width,
                opacity=self.stroke_opacity,
                style=self.stroke_style,
            )
            self.update()
        elif self.tool == "note":
            bg, fg = STICKY_COLORS[self.note_color_idx % len(STICKY_COLORS)]
            self.note_color_idx = (self.note_color_idx + 1) % len(STICKY_COLORS)
            self.push_undo()
            note = StickyNoteItem(x=wpos.x() - 105, y=wpos.y() - 95, bg_color=bg, text_color=fg)
            self.items.append(note)
            self.selected_ids = {note.id}
            self.selectionChanged.emit(1)
            self._open_editor(note)
        elif self.tool == "text":
            self.push_undo()
            txt = TextItem(x=wpos.x(), y=wpos.y(), color=self.stroke_color, font_size=self.text_size, bold=self.text_bold)
            self.items.append(txt)
            self._open_editor(txt)
        elif self.tool == "select":
            handle_hit = self._hit_resize_handle(wpos)
            if handle_hit is not None:
                item, corner = handle_hit
                self.push_undo()
                self._resizing_handle = corner
                self._resize_item = item
                orig = item.bounding_rect()
                self._resize_origin_rect = QRectF(orig)
                self._resize_aspect = (orig.width() / orig.height()) if orig.height() > 1e-3 else 1.0
                return
            hit = self._hit_item(wpos)
            if hit is not None:
                if hit.id not in self.selected_ids:
                    if not (event.modifiers() & Qt.KeyboardModifier.ShiftModifier):
                        self.selected_ids.clear()
                    self.selected_ids.add(hit.id)
                    self.selectionChanged.emit(len(self.selected_ids))
                self._dragging_selection = True
                self._drag_last_world = wpos
                self._drag_snapshot_pushed = False
            else:
                self.selected_ids.clear()
                self.selectionChanged.emit(0)
                self._marquee_start = wpos
                self._marquee_end = wpos
            self.update()

    def mouseMoveEvent(self, event: QMouseEvent) -> None:
        if self._tablet_mode is not None:
            return
        spos = event.position()
        wpos = self.screen_to_world(spos)
        self._cursor_screen = spos

        if self._panning:
            self.offset += (spos - self._pan_last_screen)
            self._pan_last_screen = spos
            self.update()
            return

        if self._erasing:
            self._extend_erase(spos)
            return

        if event.buttons() & Qt.MouseButton.LeftButton:
            if self._resizing_handle is not None and self._resize_item is not None:
                self._apply_resize(wpos, bool(event.modifiers() & Qt.KeyboardModifier.ShiftModifier))
                self.update()
                return
            if self.tool in ("pen", "highlighter", "rainbow", "laser"):
                self._extend_stroke(spos, 0.72)
            elif self._active_shape is not None:
                wp = wpos
                if event.modifiers() & Qt.KeyboardModifier.ShiftModifier:
                    dx = wp.x() - self._active_shape.x1
                    dy = wp.y() - self._active_shape.y1
                    if self._active_shape.shape_type in ("line", "arrow"):
                        angle = round(math.atan2(dy, dx) / (math.pi / 4)) * (math.pi / 4)
                        dist = math.hypot(dx, dy)
                        wp = QPointF(self._active_shape.x1 + dist * math.cos(angle), self._active_shape.y1 + dist * math.sin(angle))
                    else:
                        side = max(abs(dx), abs(dy))
                        wp = QPointF(self._active_shape.x1 + math.copysign(side, dx or 1), self._active_shape.y1 + math.copysign(side, dy or 1))
                self._active_shape.x2 = wp.x()
                self._active_shape.y2 = wp.y()
                self.update()
            elif self._dragging_selection:
                if not self._drag_snapshot_pushed:
                    self.push_undo()
                    self._drag_snapshot_pushed = True
                delta = wpos - self._drag_last_world
                for it in self.items:
                    if it.id in self.selected_ids:
                        it.translate(delta.x(), delta.y())
                self._drag_last_world = wpos
                self.update()
            elif self._marquee_start is not None:
                self._marquee_end = wpos
                self.update()
        elif self.tool == "eraser":
            self.update()
        elif self.tool == "select":
            hh = self._hit_resize_handle(wpos)
            if hh is not None:
                _, corner = hh
                self.setCursor(Qt.CursorShape.SizeFDiagCursor if corner in ("tl", "br") else Qt.CursorShape.SizeBDiagCursor)
            else:
                self.setCursor(Qt.CursorShape.ArrowCursor)

    def mouseReleaseEvent(self, event: QMouseEvent) -> None:
        if self._tablet_mode is not None:
            return
        if self._panning:
            self._panning = False
            self.setCursor(Qt.CursorShape.OpenHandCursor if self.tool == "pan" else Qt.CursorShape.CrossCursor)
            return
        if self._erasing:
            self._end_erase()
            return
        if self._resizing_handle is not None:
            self._resizing_handle = None
            self._resize_item = None
            self.boardModified.emit()
            return
        if self.tool in ("pen", "highlighter", "rainbow", "laser"):
            self._end_stroke()
        elif self._active_shape is not None:
            self.push_undo()
            self.items.append(self._active_shape)
            self._maybe_expand_continuous_pages(max(self._active_shape.y1, self._active_shape.y2))
            self._active_shape = None
            self.update()
        elif self._dragging_selection:
            self._dragging_selection = False
            self._drag_snapshot_pushed = False
        elif self._marquee_start is not None and self._marquee_end is not None:
            mr = QRectF(self._marquee_start, self._marquee_end).normalized()
            self.selected_ids = {it.id for it in self.items if mr.intersects(it.bounding_rect())}
            self.selectionChanged.emit(len(self.selected_ids))
            self._marquee_start = None
            self._marquee_end = None
            self.update()

    def mouseDoubleClickEvent(self, event: QMouseEvent) -> None:
        wpos = self.screen_to_world(event.position())
        hit = self._hit_item(wpos)
        if isinstance(hit, (StickyNoteItem, TextItem)):
            self._open_editor(hit)

    def wheelEvent(self, event: QWheelEvent) -> None:
        if self.mode == "pdf" or self.is_paged_mode():
            # Ctrl+scroll (or pinch) zooms the document; plain wheel/trackpad scrolls document!
            if event.modifiers() & Qt.KeyboardModifier.ControlModifier:
                factor = 1.12 if event.angleDelta().y() > 0 else 1.0 / 1.12
                self.set_zoom(self.zoom * factor, event.position())
                return
            pd = event.pixelDelta()
            ad = event.angleDelta()
            dx = float(pd.x()) if not pd.isNull() else float(ad.x()) * 0.65
            dy = float(pd.y()) if not pd.isNull() else float(ad.y()) * 0.65
            self.offset += QPointF(dx, dy)
            self._clamp_pdf_camera()
            self._update_current_page_from_scroll()
            self.scrollChanged.emit()
            self.update()
            return
        factor = 1.12 if event.angleDelta().y() > 0 else 1.0 / 1.12
        self.set_zoom(self.zoom * factor, event.position())

    def pdf_doc_rect(self) -> QRectF:
        if self.is_paged_mode():
            rects = self.get_page_rects()
            r = rects[0]
            for pr in rects[1:]:
                r = r.united(pr)
            return r
        pages = [it.bounding_rect() for it in self.items if self._is_locked(it)]
        if not pages:
            return QRectF(-410, 0, 820, max(1.0, float(self.height())))
        r = pages[0]
        for pr in pages[1:]:
            r = r.united(pr)
        return r

    def _clamp_pdf_camera(self) -> None:
        doc = self.pdf_doc_rect()
        vw, vh = float(self.width()), float(self.height())
        doc_w_px = doc.width() * self.zoom
        doc_h_px = doc.height() * self.zoom
        margin_top = 86.0
        margin_bot = 90.0

        # Horizontal: lock dead-center when page fits; clamp inside document when zoomed in
        if doc_w_px + 32.0 <= vw:
            self.offset.setX(vw / 2.0 - doc.center().x() * self.zoom)
        else:
            min_ox = vw - 24.0 - doc.right() * self.zoom
            max_ox = 24.0 - doc.left() * self.zoom
            self.offset.setX(max(min_ox, min(max_ox, self.offset.x())))

        # Vertical: clamp between top of page 1 and bottom of last page
        max_oy = margin_top - doc.top() * self.zoom
        min_oy = vh - margin_bot - doc.bottom() * self.zoom
        if doc_h_px + margin_top + margin_bot <= vh:
            self.offset.setY(max_oy)
        else:
            self.offset.setY(max(min_oy, min(max_oy, self.offset.y())))

    def pdf_scroll_range(self) -> tuple[int, int, int]:
        """Return (current_scroll, max_scroll, page_step) in pixels for QScrollBar."""
        doc = self.pdf_doc_rect()
        vh = float(self.height())
        margin_top = 86.0
        margin_bot = 90.0
        max_oy = margin_top - doc.top() * self.zoom
        min_oy = vh - margin_bot - doc.bottom() * self.zoom
        total_range = max(0, int(round(max_oy - min_oy)))
        current = max(0, min(total_range, int(round(max_oy - self.offset.y()))))
        return current, total_range, max(100, int(vh))

    def set_pdf_scroll_value(self, value: int) -> None:
        doc = self.pdf_doc_rect()
        margin_top = 86.0
        max_oy = margin_top - doc.top() * self.zoom
        self.offset.setY(max_oy - float(value))
        self._clamp_pdf_camera()
        self._update_current_page_from_scroll()
        self.update()

    def _update_current_page_from_scroll(self) -> None:
        if self.is_paged_mode():
            rects = self.get_page_rects()
            if not rects:
                return
            center_y = self.screen_to_world(QPointF(self.width() / 2.0, self.height() / 2.0)).y()
            best_idx = min(range(len(rects)), key=lambda i: abs(rects[i].center().y() - center_y))
            if best_idx != self.current_page_idx:
                self.current_page_idx = best_idx
                self.pdfPagesChanged.emit(best_idx, len(rects))
            return
        if not self.page_offsets:
            return
        center_y = self.screen_to_world(QPointF(self.width() / 2.0, self.height() / 2.0)).y()
        best_idx = min(range(len(self.page_offsets)), key=lambda i: abs(self.page_offsets[i] - center_y))
        if best_idx != self.current_page_idx:
            self.current_page_idx = best_idx
            self.pdfPagesChanged.emit(best_idx, len(self.page_offsets))

    def keyPressEvent(self, event: QKeyEvent) -> None:
        if event.key() == Qt.Key.Key_Space and not event.isAutoRepeat():
            self._space_held = True
            self.setCursor(Qt.CursorShape.OpenHandCursor)
            return
        if event.key() in (Qt.Key.Key_Delete, Qt.Key.Key_Backspace):
            self.delete_selected()
            return
        super().keyPressEvent(event)

    def keyReleaseEvent(self, event: QKeyEvent) -> None:
        if event.key() == Qt.Key.Key_Space and not event.isAutoRepeat():
            self._space_held = False
            self.setCursor(Qt.CursorShape.ArrowCursor if self.tool == "select" else Qt.CursorShape.CrossCursor)
            return
        super().keyReleaseEvent(event)

    def dragEnterEvent(self, event) -> None:
        if event.mimeData().hasUrls() or event.mimeData().hasImage():
            event.acceptProposedAction()

    def dropEvent(self, event) -> None:
        md = event.mimeData()
        wpos = self.screen_to_world(event.position())
        if md.hasImage():
            img = md.imageData()
            if isinstance(img, QImage) and not img.isNull():
                self.insert_pixmap(QPixmap.fromImage(img), wpos)
                return
        if md.hasUrls():
            for url in md.urls():
                if url.isLocalFile():
                    pm = QPixmap(url.toLocalFile())
                    if not pm.isNull():
                        self.insert_pixmap(pm, wpos)
                        wpos += QPointF(30, 30)

    def _single_selected_resizable(self) -> BoardItem | None:
        if len(self.selected_ids) != 1:
            return None
        tid = next(iter(self.selected_ids))
        for it in self.items:
            if it.id == tid and isinstance(it, (ImageItem, StickyNoteItem, ShapeItem)):
                return it
        return None

    def _hit_resize_handle(self, wpos: QPointF) -> tuple[BoardItem, str] | None:
        it = self._single_selected_resizable()
        if it is None:
            return None
        r = it.bounding_rect().adjusted(-5, -5, 5, 5)
        tol = 10.0 / self.zoom
        for name, pt in (("tl", r.topLeft()), ("tr", r.topRight()), ("bl", r.bottomLeft()), ("br", r.bottomRight())):
            if math.hypot(wpos.x() - pt.x(), wpos.y() - pt.y()) <= tol:
                return it, name
        return None

    def _apply_resize(self, wpos: QPointF, shift_held: bool) -> None:
        it = self._resize_item
        orig = self._resize_origin_rect
        corner = self._resizing_handle
        if it is None or corner is None:
            return
        if corner == "br":
            ax, ay = orig.left(), orig.top()
            nw, nh = max(32.0, wpos.x() - ax), max(32.0, wpos.y() - ay)
            if isinstance(it, ImageItem) and not shift_held:
                nh = nw / self._resize_aspect
            nx, ny = ax, ay
        elif corner == "tl":
            ax, ay = orig.right(), orig.bottom()
            nw, nh = max(32.0, ax - wpos.x()), max(32.0, ay - wpos.y())
            if isinstance(it, ImageItem) and not shift_held:
                nh = nw / self._resize_aspect
            nx, ny = ax - nw, ay - nh
        elif corner == "tr":
            ax, ay = orig.left(), orig.bottom()
            nw, nh = max(32.0, wpos.x() - ax), max(32.0, ay - wpos.y())
            if isinstance(it, ImageItem) and not shift_held:
                nh = nw / self._resize_aspect
            nx, ny = ax, ay - nh
        else:
            ax, ay = orig.right(), orig.top()
            nw, nh = max(32.0, ax - wpos.x()), max(32.0, wpos.y() - ay)
            if isinstance(it, ImageItem) and not shift_held:
                nh = nw / self._resize_aspect
            nx, ny = ax - nw, ay

        if isinstance(it, (ImageItem, StickyNoteItem)):
            it.x, it.y, it.w, it.h = nx, ny, nw, nh
        elif isinstance(it, ShapeItem):
            it.x1, it.y1, it.x2, it.y2 = nx, ny, nx + nw, ny + nh

    def begin_pdf_import(self) -> float:
        self.push_undo()
        if self.items:
            return max(it.bounding_rect().bottom() for it in self.items) + 80.0
        return 0.0

    def append_pdf_page_b64(self, w: int, h: int, b64: str, y_cursor: float, jump_if_first: bool = False) -> float:
        target_w = 820.0
        scale = target_w / max(1.0, float(w))
        target_h = float(h) * scale
        item = ImageItem(
            x=-target_w / 2.0,
            y=y_cursor,
            w=target_w,
            h=target_h,
            opacity=1.0,
            data_b64=b64,
        )
        self.items.append(item)
        self.locked_ids.add(item.id)
        self.page_offsets.append(y_cursor + target_h / 2.0)
        idx = len(self.page_offsets) - 1
        if jump_if_first:
            self.jump_to_page(idx)
        else:
            self.pdfPagesChanged.emit(self.current_page_idx, len(self.page_offsets))
        self.scrollChanged.emit()
        self.update()
        return y_cursor + target_h + 44.0

    def import_pdf(self, pdf_path: str) -> int:
        import subprocess
        import tempfile
        from pathlib import Path
        with tempfile.TemporaryDirectory(prefix="slate_pdf_") as tmpdir:
            prefix = str(Path(tmpdir) / "page")
            res = subprocess.run(["pdftoppm", "-png", "-r", "150", pdf_path, prefix], capture_output=True)
            if res.returncode != 0:
                return 0
            pages = sorted(Path(tmpdir).glob("page-*.png"))
            if not pages:
                return 0
            self.push_undo()
            y_cursor = 0.0
            if self.items:
                bottom = max(it.bounding_rect().bottom() for it in self.items)
                y_cursor = bottom + 80.0
            new_offsets: list[float] = []
            for p_file in pages:
                pm = QPixmap(str(p_file))
                if pm.isNull():
                    continue
                target_w = 820.0
                scale = target_w / max(1.0, float(pm.width()))
                target_h = float(pm.height()) * scale
                item = ImageItem.from_pixmap(pm, QPointF(0.0, y_cursor + target_h / 2.0))
                item.w = target_w
                item.h = target_h
                item.x = -target_w / 2.0
                item.y = y_cursor
                self.items.append(item)
                new_offsets.append(y_cursor + target_h / 2.0)
                y_cursor += target_h + 44.0
            if new_offsets:
                self.page_offsets.extend(new_offsets)
                self.current_page_idx = len(self.page_offsets) - len(new_offsets)
                self.jump_to_page(self.current_page_idx)
                self.pdfPagesChanged.emit(self.current_page_idx, len(self.page_offsets))
                self.update()
            return len(new_offsets)

    def jump_to_page(self, idx: int) -> None:
        if self.is_paged_mode():
            rects = self.get_page_rects()
            if not rects:
                return
            idx = max(0, min(len(rects) - 1, idx))
            self.current_page_idx = idx
            pr = rects[idx]
            self.offset = QPointF(self.width() / 2.0 - pr.center().x() * self.zoom, 86.0 - pr.top() * self.zoom)
            self._clamp_pdf_camera()
            self.pdfPagesChanged.emit(idx, len(rects))
            self.scrollChanged.emit()
            self.update()
            return
        if not self.page_offsets:
            return
        idx = max(0, min(len(self.page_offsets) - 1, idx))
        self.current_page_idx = idx
        target_y = self.page_offsets[idx]
        self.offset = QPointF(self.width() / 2.0, self.height() / 2.0 - target_y * self.zoom)
        self._clamp_pdf_camera()
        self.pdfPagesChanged.emit(idx, len(self.page_offsets))
        self.scrollChanged.emit()
        self.update()

    def export_to_pdf(self, pdf_path: str) -> bool:
        """Export Fixed/Continuous pages or Infinite board to a clean multi-page PDF."""
        if self.is_paged_mode():
            rects = self.get_page_rects()
        elif self.mode == "pdf" and self.page_offsets:
            rects = [it.bounding_rect() for it in self.items if self._is_locked(it)]
        else:
            if not self.items:
                rects = [QRectF(-400, -300, 800, 600)]
            else:
                bb = self.items[0].bounding_rect()
                for it in self.items[1:]:
                    bb = bb.united(it.bounding_rect())
                rects = [bb.adjusted(-40, -40, 40, 40)]

        if not rects:
            return False

        writer = QPdfWriter(pdf_path)
        writer.setResolution(150)
        first = rects[0]
        # Convert 96-DPI world px to points (72 pt/in)
        pt_w = max(72.0, first.width() * 72.0 / 96.0)
        pt_h = max(72.0, first.height() * 72.0 / 96.0)
        layout = QPageLayout(
            QPageSize(QSizeF(pt_w, pt_h), QPageSize.Unit.Point),
            QPageLayout.Orientation.Portrait,
            QMarginsF(0, 0, 0, 0),
        )
        writer.setPageLayout(layout)

        p = QPainter(writer)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        p.setRenderHint(QPainter.RenderHint.SmoothPixmapTransform)

        for idx, pr in enumerate(rects):
            if idx > 0:
                writer.newPage()
            pw = float(writer.width())
            ph = float(writer.height())
            sx = pw / max(1.0, pr.width())
            sy = ph / max(1.0, pr.height())
            scale = min(sx, sy)
            p.save()
            p.setOpacity(1.0)
            p.setCompositionMode(QPainter.CompositionMode.CompositionMode_SourceOver)
            p.fillRect(QRectF(0, 0, pw, ph), self.bg_color)
            p.scale(scale, scale)
            p.translate(-pr.left(), -pr.top())
            p.setClipRect(pr)
            if self.is_paged_mode():
                self._paint_pattern_in_world_rect(p, pr)
            for it in self.items:
                if it.bounding_rect().intersects(pr):
                    p.setOpacity(1.0)
                    self._paint_item(p, it)
            p.restore()
        p.end()
        return True

    def to_dict(self) -> dict[str, Any]:
        return {
            "version": 3,
            "mode": self.mode,
            "layout_mode": self.layout_mode,
            "page_size": self.page_size,
            "page_orientation": self.page_orientation,
            "page_count": self.page_count,
            "show_page_borders": self.show_page_borders,
            "bg_color": self.bg_color.name(),
            "bg_pattern": self.bg_pattern,
            "grid_spacing": self.grid_spacing,
            "grid_opacity": self.grid_opacity,
            "camera": {"x": self.offset.x(), "y": self.offset.y(), "zoom": self.zoom},
            "page_offsets": self.page_offsets,
            "locked_ids": list(self.locked_ids),
            "items": [it.to_dict() for it in self.items],
        }

    def load_dict(self, data: dict[str, Any]) -> None:
        from .models import item_from_dict
        self._commit_editor()
        if "mode" in data:
            self.mode = str(data["mode"])
        if "layout_mode" in data:
            self.layout_mode = str(data["layout_mode"])
        if "page_size" in data:
            self.page_size = str(data["page_size"])
        if "page_orientation" in data:
            self.page_orientation = str(data["page_orientation"])
        if "page_count" in data:
            self.page_count = max(1, int(data["page_count"]))
        if "show_page_borders" in data:
            self.show_page_borders = bool(data["show_page_borders"])
        if "bg_color" in data:
            self.bg_color = QColor(data["bg_color"])
        if "bg_pattern" in data:
            self.bg_pattern = data["bg_pattern"]
        if "grid_spacing" in data:
            self.grid_spacing = int(data["grid_spacing"])
        if "grid_opacity" in data:
            self.grid_opacity = float(data["grid_opacity"])
        cam = data.get("camera")
        if isinstance(cam, dict):
            self.offset = QPointF(float(cam.get("x", self.width() / 2.0)), float(cam.get("y", self.height() / 2.0)))
            self.zoom = max(0.15, min(6.0, float(cam.get("zoom", 1.0))))
            self.zoomChanged.emit(self.zoom)
        self.page_offsets = [float(y) for y in data.get("page_offsets", [])]
        self.locked_ids = set(data.get("locked_ids", []))
        self.current_page_idx = 0
        self.pdfPagesChanged.emit(0, len(self.page_offsets) if self.mode == "pdf" else self.page_count)
        self.scrollChanged.emit()
        loaded: list[BoardItem] = []
        for raw in data.get("items", []):
            it = item_from_dict(raw)
            if it is not None:
                loaded.append(it)
        self.items = loaded
        self.selected_ids.clear()
        self._undo_stack.clear()
        self._redo_stack.clear()
        self.selectionChanged.emit(0)
        self.update()

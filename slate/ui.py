"""Modern Microsoft Whiteboard + Excalidraw UI for Slate."""

from __future__ import annotations

from datetime import datetime
import json
import math
from pathlib import Path
from typing import Callable

from PyQt6.QtCore import (
    QEasingCurve,
    QPointF,
    QPropertyAnimation,
    QRectF,
    Qt,
    pyqtSignal,
)
from PyQt6.QtGui import (
    QAction,
    QColor,
    QConicalGradient,
    QFont,
    QKeySequence,
    QLinearGradient,
    QPainter,
    QPainterPath,
    QPen,
    QPixmap,
    QPolygonF,
    QShortcut,
)
from PyQt6.QtWidgets import (
    QBoxLayout,
    QCheckBox,
    QColorDialog,
    QComboBox,
    QDialog,
    QFileDialog,
    QFormLayout,
    QFrame,
    QHBoxLayout,
    QLabel,
    QMainWindow,
    QMenu,
    QPushButton,
    QScrollBar,
    QSlider,
    QStackedWidget,
    QVBoxLayout,
    QWidget,
)

from .canvas import SlateCanvas
from .models import export_to_svg, load_slate_file, save_slate_file
from .pdf_worker import PdfImportWorker
from .settings_dialog import SlateSettingsDialog
from .theme import (
    ACCENT_PRESETS,
    BACKGROUND_PATTERNS,
    BG_PRESETS_DARK,
    BG_PRESETS_LIGHT,
    DARK_THEME,
    HIGHLIGHTER_SWATCHES,
    LAYOUT_MODES,
    LIGHT_THEME,
    PAGE_SIZES,
    PEN_SWATCHES_DARK,
    PEN_SWATCHES_LIGHT,
    STICKY_COLORS,
    ThemePalette,
    draw_floating_card,
    with_accent,
)

CONFIG_PATH = Path.home() / ".config" / "slate" / "config.json"


# ---------- Vector Icon Painter (sharp in both Light & Dark!) ----------
def paint_vector_icon(p: QPainter, name: str, rect: QRectF, color: QColor) -> None:
    p.save()
    p.setRenderHint(QPainter.RenderHint.Antialiasing)
    pen = QPen(color, 1.85, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin)
    p.setPen(pen)
    p.setBrush(Qt.BrushStyle.NoBrush)

    cx, cy = rect.center().x(), rect.center().y()
    s = min(rect.width(), rect.height()) * 0.38

    if name == "select":
        poly = QPolygonF([
            QPointF(cx - s * 0.65, cy - s * 0.85),
            QPointF(cx - s * 0.65, cy + s * 0.72),
            QPointF(cx - s * 0.16, cy + s * 0.28),
            QPointF(cx + s * 0.15, cy + s * 0.82),
            QPointF(cx + s * 0.38, cy + s * 0.68),
            QPointF(cx + s * 0.08, cy + s * 0.16),
            QPointF(cx + s * 0.68, cy + s * 0.12),
        ])
        p.drawPolygon(poly)
    elif name == "pan":
        p.drawRoundedRect(QRectF(cx - s * 0.55, cy - s * 0.25, s * 1.1, s * 0.95), 4, 4)
        for dx in (-0.42, -0.14, 0.14, 0.42):
            p.drawLine(QPointF(cx + s * dx, cy - s * 0.25), QPointF(cx + s * dx, cy - s * 0.78))
    elif name == "pen":
        path = QPainterPath()
        path.moveTo(cx - s * 0.75, cy + s * 0.75)
        path.lineTo(cx - s * 0.45, cy + s * 0.15)
        path.lineTo(cx + s * 0.42, cy - s * 0.72)
        path.lineTo(cx + s * 0.72, cy - s * 0.42)
        path.lineTo(cx - s * 0.15, cy + s * 0.45)
        path.closeSubpath()
        p.drawPath(path)
        p.drawLine(QPointF(cx + s * 0.18, cy - s * 0.48), QPointF(cx + s * 0.48, cy - s * 0.18))
    elif name == "highlighter":
        p.setPen(QPen(color, 1.85, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin))
        p.drawLine(QPointF(cx - s * 0.55, cy + s * 0.55), QPointF(cx + s * 0.45, cy - s * 0.45))
        hl = QColor("#FACC15")
        hl.setAlpha(185)
        p.setPen(QPen(hl, 5.5, Qt.PenStyle.SolidLine, Qt.PenCapStyle.FlatCap))
        p.drawLine(QPointF(cx - s * 0.78, cy + s * 0.78), QPointF(cx + s * 0.65, cy + s * 0.78))
    elif name == "rainbow":
        grad = QConicalGradient(QPointF(cx, cy), 90)
        for t, c in [(0, "#F43F5E"), (0.2, "#F59E0B"), (0.4, "#22C55E"), (0.6, "#38BDF8"), (0.8, "#A855F7"), (1, "#F43F5E")]:
            grad.setColorAt(t, QColor(c))
        p.setPen(QPen(grad, 3.0, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
        p.drawArc(QRectF(cx - s * 0.75, cy - s * 0.45, s * 1.5, s * 1.4), 0, 180 * 16)
        p.drawArc(QRectF(cx - s * 0.45, cy - s * 0.15, s * 0.9, s * 0.9), 0, 180 * 16)
    elif name == "laser":
        glow = QColor(244, 63, 94, 95)
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(glow)
        p.drawEllipse(QPointF(cx + s * 0.25, cy - s * 0.25), s * 0.55, s * 0.55)
        p.setBrush(QColor(244, 63, 94))
        p.drawEllipse(QPointF(cx + s * 0.25, cy - s * 0.25), s * 0.26, s * 0.26)
        p.setPen(QPen(QColor(244, 63, 94), 2.0, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
        p.drawLine(QPointF(cx - s * 0.72, cy + s * 0.65), QPointF(cx + s * 0.02, cy - s * 0.02))
    elif name == "eraser":
        # Sleek angled block eraser with subtle bevel + erase line underneath
        p.save()
        p.translate(cx, cy - s * 0.08)
        p.rotate(-38)
        body = QRectF(-s * 0.62, -s * 0.34, s * 1.24, s * 0.68)
        tip = QRectF(-s * 0.62, -s * 0.34, s * 0.44, s * 0.68)
        p.setPen(Qt.PenStyle.NoPen)
        tip_col = QColor(color)
        tip_col.setAlpha(70)
        p.setBrush(tip_col)
        p.drawRoundedRect(tip, 2.5, 2.5)
        p.setPen(QPen(color, 1.8, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin))
        p.setBrush(Qt.BrushStyle.NoBrush)
        p.drawRoundedRect(body, 3.0, 3.0)
        p.restore()
        p.setPen(QPen(color, 1.7, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
        p.drawLine(QPointF(cx - s * 0.08, cy + s * 0.72), QPointF(cx + s * 0.76, cy + s * 0.72))
    elif name == "rect":
        p.drawRoundedRect(QRectF(cx - s * 0.72, cy - s * 0.56, s * 1.44, s * 1.12), 3, 3)
    elif name == "ellipse":
        p.drawEllipse(QPointF(cx, cy), s * 0.72, s * 0.58)
    elif name == "diamond":
        p.drawPolygon(QPolygonF([QPointF(cx, cy - s * 0.76), QPointF(cx + s * 0.76, cy), QPointF(cx, cy + s * 0.76), QPointF(cx - s * 0.76, cy)]))
    elif name == "triangle":
        p.drawPolygon(QPolygonF([QPointF(cx, cy - s * 0.72), QPointF(cx + s * 0.76, cy + s * 0.64), QPointF(cx - s * 0.76, cy + s * 0.64)]))
    elif name == "line":
        p.drawLine(QPointF(cx - s * 0.72, cy + s * 0.62), QPointF(cx + s * 0.72, cy - s * 0.62))
    elif name == "arrow":
        p.drawLine(QPointF(cx - s * 0.72, cy + s * 0.55), QPointF(cx + s * 0.66, cy - s * 0.55))
        p.drawLine(QPointF(cx + s * 0.16, cy - s * 0.55), QPointF(cx + s * 0.66, cy - s * 0.55))
        p.drawLine(QPointF(cx + s * 0.66, cy - s * 0.55), QPointF(cx + s * 0.62, cy - s * 0.04))
    elif name == "note":
        p.drawRoundedRect(QRectF(cx - s * 0.68, cy - s * 0.68, s * 1.36, s * 1.36), 3, 3)
        p.drawLine(QPointF(cx - s * 0.36, cy - s * 0.18), QPointF(cx + s * 0.36, cy - s * 0.18))
        p.drawLine(QPointF(cx - s * 0.36, cy + s * 0.18), QPointF(cx + s * 0.16, cy + s * 0.18))
    elif name == "text":
        f = QFont()
        f.setPointSize(int(s * 1.35))
        f.setBold(True)
        p.setFont(f)
        p.drawText(rect, Qt.AlignmentFlag.AlignCenter, "T")
    elif name == "image":
        p.drawRoundedRect(QRectF(cx - s * 0.74, cy - s * 0.58, s * 1.48, s * 1.16), 3, 3)
        p.drawEllipse(QPointF(cx - s * 0.34, cy - s * 0.22), s * 0.14, s * 0.14)
        p.drawPolyline(QPolygonF([QPointF(cx - s * 0.62, cy + s * 0.42), QPointF(cx - s * 0.10, cy - s * 0.05), QPointF(cx + s * 0.22, cy + s * 0.24), QPointF(cx + s * 0.45, cy + s * 0.02), QPointF(cx + s * 0.66, cy + s * 0.42)]))
    elif name == "ruler":
        p.translate(cx, cy)
        p.rotate(-30)
        p.drawRoundedRect(QRectF(-s * 0.85, -s * 0.30, s * 1.7, s * 0.60), 2, 2)
        for x in (-0.45, -0.15, 0.15, 0.45):
            p.drawLine(QPointF(s * x, -s * 0.30), QPointF(s * x, -s * 0.06))
    elif name == "bg":
        p.drawRoundedRect(QRectF(cx - s * 0.72, cy - s * 0.72, s * 1.44, s * 1.44), 3, 3)
        for dx in (-0.34, 0.0, 0.34):
            for dy in (-0.34, 0.0, 0.34):
                p.setBrush(color)
                p.setPen(Qt.PenStyle.NoPen)
                p.drawEllipse(QPointF(cx + s * dx, cy + s * dy), 1.6, 1.6)
    elif name == "sun":
        p.drawEllipse(QPointF(cx, cy), s * 0.36, s * 0.36)
        for i in range(8):
            a = i * math.pi / 4
            p.drawLine(QPointF(cx + math.cos(a) * s * 0.54, cy + math.sin(a) * s * 0.54), QPointF(cx + math.cos(a) * s * 0.78, cy + math.sin(a) * s * 0.78))
    elif name == "moon":
        path = QPainterPath()
        path.addEllipse(QPointF(cx, cy), s * 0.68, s * 0.68)
        cut = QPainterPath()
        cut.addEllipse(QPointF(cx + s * 0.32, cy - s * 0.24), s * 0.55, s * 0.55)
        p.setBrush(color)
        p.setPen(Qt.PenStyle.NoPen)
        p.drawPath(path.subtracted(cut))
    elif name == "zen":
        for sx, sy in [(-1, -1), (1, -1), (-1, 1), (1, 1)]:
            p.drawLine(QPointF(cx + sx * s * 0.7, cy + sy * s * 0.7), QPointF(cx + sx * s * 0.28, cy + sy * s * 0.7))
            p.drawLine(QPointF(cx + sx * s * 0.7, cy + sy * s * 0.7), QPointF(cx + sx * s * 0.7, cy + sy * s * 0.28))
    elif name == "undo":
        p.drawArc(QRectF(cx - s * 0.55, cy - s * 0.35, s * 1.25, s * 1.15), -30 * 16, 200 * 16)
        p.drawPolyline(QPolygonF([QPointF(cx - s * 0.52, cy - s * 0.52), QPointF(cx - s * 0.68, cy - s * 0.08), QPointF(cx - s * 0.22, cy - s * 0.05)]))
    elif name == "redo":
        p.drawArc(QRectF(cx - s * 0.70, cy - s * 0.35, s * 1.25, s * 1.15), 10 * 16, 200 * 16)
        p.drawPolyline(QPolygonF([QPointF(cx + s * 0.52, cy - s * 0.52), QPointF(cx + s * 0.68, cy - s * 0.08), QPointF(cx + s * 0.22, cy - s * 0.05)]))
    elif name == "menu":
        for dy in (-0.48, 0.0, 0.48):
            p.drawLine(QPointF(cx - s * 0.65, cy + s * dy), QPointF(cx + s * 0.65, cy + s * dy))
    elif name == "plus":
        p.drawLine(QPointF(cx - s * 0.55, cy), QPointF(cx + s * 0.55, cy))
        p.drawLine(QPointF(cx, cy - s * 0.55), QPointF(cx, cy + s * 0.55))
    elif name == "minus":
        p.drawLine(QPointF(cx - s * 0.55, cy), QPointF(cx + s * 0.55, cy))
    elif name == "fullscreen":
        for sx, sy in [(-1, -1), (1, -1), (-1, 1), (1, 1)]:
            p.drawLine(QPointF(cx + sx * s * 0.68, cy + sy * s * 0.26), QPointF(cx + sx * s * 0.68, cy + sy * s * 0.68))
            p.drawLine(QPointF(cx + sx * s * 0.26, cy + sy * s * 0.68), QPointF(cx + sx * s * 0.68, cy + sy * s * 0.68))
    p.restore()


class FloatingCard(QWidget):
    def __init__(self, theme: ThemePalette, radius: float = 16.0, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.theme = theme
        self.radius = radius
        self.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground, True)

    def set_theme(self, theme: ThemePalette) -> None:
        self.theme = theme
        self.update()

    def paintEvent(self, _) -> None:
        p = QPainter(self)
        draw_floating_card(p, QRectF(self.rect()), self.theme, self.radius)


class IconBtn(QWidget):
    clicked = pyqtSignal()

    def __init__(
        self,
        icon_name: str,
        tooltip: str,
        theme: ThemePalette,
        size: int = 38,
        parent: QWidget | None = None,
        use_external_pill: bool = False,
    ) -> None:
        super().__init__(parent)
        self.icon_name = icon_name
        self.theme = theme
        self.checked = False
        self.use_external_pill = use_external_pill
        self._hovered = False
        self._pressed = False
        self.setFixedSize(size, size)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setToolTip(tooltip)

    def set_theme(self, theme: ThemePalette) -> None:
        self.theme = theme
        self.update()

    def setChecked(self, val: bool) -> None:
        self.checked = val
        self.update()

    def enterEvent(self, _) -> None:
        self._hovered = True
        self.update()

    def leaveEvent(self, _) -> None:
        self._hovered = False
        self._pressed = False
        self.update()

    def mousePressEvent(self, e) -> None:
        if e.button() == Qt.MouseButton.LeftButton:
            self._pressed = True
            self.update()

    def mouseReleaseEvent(self, e) -> None:
        was_pressed = self._pressed
        self._pressed = False
        self.update()
        if was_pressed and self.rect().contains(e.position().toPoint()):
            self.clicked.emit()

    def paintEvent(self, _) -> None:
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        r = QRectF(self.rect()).adjusted(2, 2, -2, -2)
        if self.checked:
            if not self.use_external_pill:
                p.setPen(Qt.PenStyle.NoPen)
                p.setBrush(self.theme.accent)
                p.drawRoundedRect(r, 10, 10)
            fg = self.theme.accent_text
        elif self._pressed:
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(self.theme.press_bg)
            p.drawRoundedRect(r, 10, 10)
            fg = self.theme.text
        elif self._hovered:
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(self.theme.hover_bg)
            p.drawRoundedRect(r, 10, 10)
            fg = self.theme.text
        else:
            fg = self.theme.text
        paint_vector_icon(p, self.icon_name, QRectF(self.rect()), fg)


class ColorDot(QWidget):
    clicked = pyqtSignal(str)

    def __init__(self, color_hex: str, theme: ThemePalette, is_picker: bool = False, is_none: bool = False, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.color_hex = color_hex
        self.theme = theme
        self.is_picker = is_picker
        self.is_none = is_none
        self.checked = False
        self._hovered = False
        self.setFixedSize(26, 26)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setToolTip("Custom Color" if is_picker else ("No Fill" if is_none else color_hex))

    def enterEvent(self, _) -> None:
        self._hovered = True
        self.update()

    def leaveEvent(self, _) -> None:
        self._hovered = False
        self.update()

    def mouseReleaseEvent(self, e) -> None:
        if e.button() == Qt.MouseButton.LeftButton and self.rect().contains(e.position().toPoint()):
            if self.is_picker:
                c = QColorDialog.getColor(QColor(self.color_hex or "#6366F1"), self, "Pick Color")
                if c.isValid():
                    self.color_hex = c.name()
                    self.clicked.emit(self.color_hex)
                    self.update()
            else:
                self.clicked.emit(self.color_hex)

    def paintEvent(self, _) -> None:
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        c = QPointF(self.width() / 2.0, self.height() / 2.0)

        if self.is_picker:
            grad = QConicalGradient(c, 90)
            for t, hx in [(0, "#F43F5E"), (0.2, "#F59E0B"), (0.4, "#22C55E"), (0.6, "#06B6D4"), (0.8, "#6366F1"), (1, "#F43F5E")]:
                grad.setColorAt(t, QColor(hx))
            p.setPen(QPen(grad, 2.3))
            p.setBrush(Qt.BrushStyle.NoBrush)
            p.drawEllipse(c, 10.5, 10.5)
            p.setPen(QPen(self.theme.card_border, 1.0))
            p.setBrush(QColor(self.color_hex or "#FFFFFF"))
            p.drawEllipse(c, 6.2, 6.2)
            return

        if self.checked:
            p.setPen(QPen(self.theme.accent, 2.2))
            p.setBrush(Qt.BrushStyle.NoBrush)
            p.drawEllipse(c, 11.2, 11.2)
        elif self._hovered:
            p.setPen(QPen(self.theme.text_muted, 1.4))
            p.setBrush(Qt.BrushStyle.NoBrush)
            p.drawEllipse(c, 10.8, 10.8)

        if self.is_none:
            p.setPen(QPen(self.theme.text_muted, 1.4))
            p.setBrush(Qt.BrushStyle.NoBrush)
            p.drawEllipse(c, 7.6, 7.6)
            p.setPen(QPen(QColor("#F43F5E"), 1.6))
            p.drawLine(QPointF(c.x() - 5, c.y() + 5), QPointF(c.x() + 5, c.y() - 5))
        else:
            p.setPen(QPen(self.theme.card_border, 1.0))
            p.setBrush(QColor(self.color_hex))
            p.drawEllipse(c, 8.0 if not self._hovered else 8.7, 8.0 if not self._hovered else 8.7)


class WidthChip(QWidget):
    clicked = pyqtSignal(float)

    def __init__(self, width_val: float, theme: ThemePalette, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.width_val = width_val
        self.theme = theme
        self.checked = False
        self._hovered = False
        self.setFixedSize(28, 26)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setToolTip(f"{int(width_val)} px")

    def enterEvent(self, _) -> None:
        self._hovered = True
        self.update()

    def leaveEvent(self, _) -> None:
        self._hovered = False
        self.update()

    def mouseReleaseEvent(self, e) -> None:
        if e.button() == Qt.MouseButton.LeftButton:
            self.clicked.emit(self.width_val)

    def paintEvent(self, _) -> None:
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        r = QRectF(self.rect()).adjusted(2, 2, -2, -2)
        if self.checked:
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(self.theme.accent)
            p.drawRoundedRect(r, 7, 7)
            fg = self.theme.accent_text
        elif self._hovered:
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(self.theme.hover_bg)
            p.drawRoundedRect(r, 7, 7)
            fg = self.theme.text
        else:
            fg = self.theme.text
        d = max(4.0, min(14.0, 2.5 + self.width_val * 0.55 if self.width_val > 12 else 2.6 + self.width_val * 1.1))
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(fg)
        p.drawEllipse(QPointF(self.width() / 2.0, self.height() / 2.0), d / 2.0, d / 2.0)


class StyleChip(QWidget):
    clicked = pyqtSignal(str)

    def __init__(self, style_name: str, theme: ThemePalette, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.style_name = style_name
        self.theme = theme
        self.checked = False
        self._hovered = False
        self.setFixedSize(30, 26)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setToolTip(style_name.title())

    def enterEvent(self, _) -> None:
        self._hovered = True
        self.update()

    def leaveEvent(self, _) -> None:
        self._hovered = False
        self.update()

    def mouseReleaseEvent(self, e) -> None:
        if e.button() == Qt.MouseButton.LeftButton:
            self.clicked.emit(self.style_name)

    def paintEvent(self, _) -> None:
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        r = QRectF(self.rect()).adjusted(2, 2, -2, -2)
        if self.checked:
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(self.theme.accent)
            p.drawRoundedRect(r, 7, 7)
            fg = self.theme.accent_text
        elif self._hovered:
            p.setPen(Qt.PenStyle.NoPen)
            p.setBrush(self.theme.hover_bg)
            p.drawRoundedRect(r, 7, 7)
            fg = self.theme.text
        else:
            fg = self.theme.text
        ps = Qt.PenStyle.DashLine if self.style_name == "dashed" else (Qt.PenStyle.DotLine if self.style_name == "dotted" else Qt.PenStyle.SolidLine)
        p.setPen(QPen(fg, 2.1, ps, Qt.PenCapStyle.RoundCap))
        cy = self.height() / 2.0
        p.drawLine(QPointF(7, cy), QPointF(self.width() - 7, cy))


class Separator(QWidget):
    def __init__(self, theme: ThemePalette, vertical: bool = True, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.theme = theme
        self.vertical = vertical
        if vertical:
            self.setFixedSize(1, 22)
        else:
            self.setFixedSize(22, 1)

    def set_vertical(self, vertical: bool) -> None:
        self.vertical = vertical
        if vertical:
            self.setFixedSize(1, 22)
        else:
            self.setFixedSize(22, 1)
        self.update()

    def paintEvent(self, _) -> None:
        p = QPainter(self)
        p.fillRect(self.rect(), self.theme.separator)


class PillSlider(QSlider):
    def __init__(self, theme: ThemePalette, parent: QWidget | None = None) -> None:
        super().__init__(Qt.Orientation.Horizontal, parent)
        self.theme = theme
        self.setFixedSize(88, 24)
        self.setCursor(Qt.CursorShape.PointingHandCursor)

    def paintEvent(self, _) -> None:
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        cy = self.height() / 2.0
        pad = 8.0
        tw = self.width() - 2 * pad
        th = 6.0
        tr = QRectF(pad, cy - th / 2.0, tw, th)
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(self.theme.separator)
        p.drawRoundedRect(tr, 3, 3)

        ratio = (self.value() - self.minimum()) / max(1, self.maximum() - self.minimum())
        tx = pad + ratio * tw
        grad = QLinearGradient(tr.left(), 0, tr.right(), 0)
        c0 = QColor(self.theme.accent)
        c0.setAlpha(65)
        grad.setColorAt(0.0, c0)
        grad.setColorAt(1.0, self.theme.accent)
        p.setBrush(grad)
        p.drawRoundedRect(QRectF(tr.left(), tr.top(), tx - tr.left(), th), 3, 3)

        p.setPen(QPen(self.theme.accent, 2.0))
        p.setBrush(Qt.GlobalColor.white)
        p.drawEllipse(QPointF(tx, cy), 6.2, 6.2)


# ---------- Document & Background Popover (Rnote + MS Whiteboard style) ----------
class BackgroundPopover(FloatingCard):
    changed = pyqtSignal()
    modeRequested = pyqtSignal(str)

    def __init__(self, canvas: SlateCanvas, theme: ThemePalette, parent: QWidget | None = None) -> None:
        super().__init__(theme, radius=16.0, parent=parent)
        self.canvas = canvas
        self.setFixedWidth(316)
        self._build()

    def _clear(self, lay) -> None:
        while lay.count():
            item = lay.takeAt(0)
            w = item.widget()
            if w is not None:
                w.hide()
                w.setParent(None)
                w.deleteLater()
            elif item.layout() is not None:
                sub = item.layout()
                self._clear(sub)
                sub.setParent(None)

    def _show_all(self, lay) -> None:
        for i in range(lay.count()):
            item = lay.itemAt(i)
            w = item.widget()
            if w is not None:
                w.show()
            elif item.layout() is not None:
                self._show_all(item.layout())

    def _build(self) -> None:
        old_geom = self.geometry()
        was_visible = self.isVisible()
        if self.layout() is not None:
            lay = self.layout()
            self._clear(lay)
        else:
            lay = QVBoxLayout(self)
        lay.setContentsMargins(16, 14, 16, 14)
        lay.setSpacing(8)

        title = QLabel("Document & Background")
        f = title.font()
        f.setBold(True)
        f.setPointSize(11)
        title.setFont(f)
        title.setStyleSheet(f"color: {self.theme.text.name()}; background: transparent;")
        lay.addWidget(title)

        def pill_btn(text: str, active: bool, cb) -> QPushButton:
            b = QPushButton(text)
            b.setCursor(Qt.CursorShape.PointingHandCursor)
            bg_c = self.theme.accent.name() if active else ("rgba(255,255,255,0.08)" if self.theme.is_dark else "rgba(15,23,42,0.06)")
            fg_c = "#FFFFFF" if active else self.theme.text.name()
            b.setStyleSheet(f"QPushButton {{ background: {bg_c}; color: {fg_c}; border: none; border-radius: 8px; padding: 5px 10px; font-size: 11px; font-weight: {'600' if active else '400'}; }}")
            b.clicked.connect(cb)
            return b

        def seg_container(buttons: list[QPushButton]) -> QWidget:
            wrap = QWidget()
            seg_bg = "rgba(255,255,255,0.05)" if self.theme.is_dark else "rgba(15,23,42,0.05)"
            wrap.setStyleSheet(f"QWidget {{ background: {seg_bg}; border-radius: 10px; }}")
            rl = QHBoxLayout(wrap)
            rl.setContentsMargins(3, 3, 3, 3)
            rl.setSpacing(3)
            for b in buttons:
                rl.addWidget(b, 1)
            return wrap

        # Mode switcher moved here from top-left
        mode_lbl = QLabel("Mode")
        mode_lbl.setStyleSheet(f"color: {self.theme.text_muted.name()}; font-size: 11px; background: transparent;")
        lay.addWidget(mode_lbl)
        lay.addWidget(seg_container([
            pill_btn("Whiteboard", self.canvas.mode != "pdf", lambda: self.modeRequested.emit("board")),
            pill_btn("PDF Annotate", self.canvas.mode == "pdf", lambda: self.modeRequested.emit("pdf")),
        ]))

        if self.canvas.mode != "pdf":
            mlbl = QLabel("Layout")
            mlbl.setStyleSheet(f"color: {self.theme.text_muted.name()}; font-size: 11px; background: transparent;")
            lay.addWidget(mlbl)
            lay.addWidget(seg_container([
                pill_btn("Infinite", self.canvas.layout_mode == "infinite", lambda: self._set_layout("infinite")),
                pill_btn("Continuous", self.canvas.layout_mode == "continuous", lambda: self._set_layout("continuous")),
                pill_btn("Fixed Pages", self.canvas.layout_mode == "fixed", lambda: self._set_layout("fixed")),
            ]))

            if self.canvas.layout_mode in ("fixed", "continuous"):
                slbl = QLabel("Page Format")
                slbl.setStyleSheet(f"color: {self.theme.text_muted.name()}; font-size: 11px; background: transparent;")
                lay.addWidget(slbl)
                sz_row = QHBoxLayout()
                sz_row.setSpacing(6)
                sz_cb = QComboBox()
                for key, label, _ in PAGE_SIZES:
                    sz_cb.addItem(label, key)
                si = sz_cb.findData(self.canvas.page_size)
                if si >= 0:
                    sz_cb.setCurrentIndex(si)
                bg_inp = "#252936" if self.theme.is_dark else "#F1F5F9"
                bd_inp = "rgba(255,255,255,0.14)" if self.theme.is_dark else "rgba(15,23,42,0.14)"
                sz_cb.setStyleSheet(f"QComboBox {{ background: {bg_inp}; color: {self.theme.text.name()}; border: 1px solid {bd_inp}; border-radius: 8px; padding: 5px 8px; font-size: 11px; }}")
                sz_cb.currentIndexChanged.connect(lambda: self._set_page_size(sz_cb.currentData()))
                sz_row.addWidget(sz_cb, 1)
                sz_row.addWidget(seg_container([
                    pill_btn("Portrait", self.canvas.page_orientation == "portrait", lambda: self._set_orientation("portrait")),
                    pill_btn("Land", self.canvas.page_orientation == "landscape", lambda: self._set_orientation("landscape")),
                ]))
                lay.addLayout(sz_row)

                borders_cb = QCheckBox("Show page borders")
                borders_cb.setChecked(self.canvas.show_page_borders)
                borders_cb.setStyleSheet(f"QCheckBox {{ color: {self.theme.text.name()}; font-size: 11px; background: transparent; }}")
                borders_cb.toggled.connect(lambda v: (setattr(self.canvas, "show_page_borders", v), self.canvas.update()))
                lay.addWidget(borders_cb)

        clbl = QLabel("Paper / Canvas Color")
        clbl.setStyleSheet(f"color: {self.theme.text_muted.name()}; font-size: 11px; background: transparent;")
        lay.addWidget(clbl)

        crow = QHBoxLayout()
        crow.setSpacing(6)
        presets = BG_PRESETS_DARK if self.theme.is_dark else BG_PRESETS_LIGHT
        for name, hx in presets:
            dot = ColorDot(hx, self.theme)
            dot.setToolTip(name)
            dot.checked = (self.canvas.bg_color.name().lower() == hx.lower())
            dot.clicked.connect(self._set_bg_color)
            crow.addWidget(dot)
        picker = ColorDot(self.canvas.bg_color.name(), self.theme, is_picker=True)
        picker.clicked.connect(self._set_bg_color)
        crow.addWidget(picker)
        crow.addStretch()
        lay.addLayout(crow)

        plbl = QLabel("Pattern")
        plbl.setStyleSheet(f"color: {self.theme.text_muted.name()}; font-size: 11px; background: transparent;")
        lay.addWidget(plbl)

        p_grid = QHBoxLayout()
        p_grid.setSpacing(4)
        p_row2 = QHBoxLayout()
        p_row2.setSpacing(4)
        for idx, (key, label) in enumerate(BACKGROUND_PATTERNS):
            btn = pill_btn(label, self.canvas.bg_pattern == key, lambda _, k=key: self._set_pattern(k))
            if idx < 4:
                p_grid.addWidget(btn)
            else:
                p_row2.addWidget(btn)
        p_row2.addStretch()
        lay.addLayout(p_grid)
        lay.addLayout(p_row2)

        slbl = QLabel(f"Grid Spacing: {self.canvas.grid_spacing} px")
        slbl.setStyleSheet(f"color: {self.theme.text_muted.name()}; font-size: 11px; background: transparent;")
        lay.addWidget(slbl)
        sp_slider = PillSlider(self.theme)
        sp_slider.setFixedWidth(280)
        sp_slider.setRange(16, 80)
        sp_slider.setValue(self.canvas.grid_spacing)
        sp_slider.valueChanged.connect(lambda v: (setattr(self.canvas, "grid_spacing", v), slbl.setText(f"Grid Spacing: {v} px"), self.canvas.update()))
        lay.addWidget(sp_slider)

        olbl = QLabel(f"Grid Opacity: {int(self.canvas.grid_opacity * 100)}%")
        olbl.setStyleSheet(f"color: {self.theme.text_muted.name()}; font-size: 11px; background: transparent;")
        lay.addWidget(olbl)
        op_slider = PillSlider(self.theme)
        op_slider.setFixedWidth(280)
        op_slider.setRange(5, 80)
        op_slider.setValue(int(self.canvas.grid_opacity * 100))
        op_slider.valueChanged.connect(lambda v: (setattr(self.canvas, "grid_opacity", v / 100.0), olbl.setText(f"Grid Opacity: {v}%"), self.canvas.update()))
        lay.addWidget(op_slider)

        if was_visible:
            self._show_all(lay)
        lay.invalidate()
        lay.activate()
        self.setMinimumHeight(0)
        self.setMaximumHeight(16777215)
        sh = lay.sizeHint()
        self.resize(self.width(), max(sh.height(), 120))
        if was_visible and self.parentWidget() is not None:
            dirty = old_geom.united(self.geometry()).adjusted(-12, -12, 12, 12)
            self.parentWidget().update(dirty)
            if hasattr(self.canvas, "update"):
                self.canvas.update(dirty)
        self.update()

    def _set_layout(self, key: str) -> None:
        self.canvas.layout_mode = key
        self.canvas.reset_view()
        self._build()
        self.adjustSize()
        self.changed.emit()

    def _set_page_size(self, key: str) -> None:
        self.canvas.page_size = key
        self.canvas.reset_view()
        self.changed.emit()

    def _set_orientation(self, o: str) -> None:
        self.canvas.page_orientation = o
        self.canvas.reset_view()
        self._build()
        self.changed.emit()

    def _set_bg_color(self, hx: str) -> None:
        self.canvas.bg_color = QColor(hx)
        self.canvas.update()
        self._build()
        self.changed.emit()

    def _set_pattern(self, key: str) -> None:
        self.canvas.bg_pattern = key
        self.canvas.update()
        self._build()
        self.changed.emit()

    def refresh(self, theme: ThemePalette) -> None:
        self.theme = theme
        self._build()
        self.adjustSize()
        self.update()


# ---------- Settings Dialog ----------
class SettingsDialog(QDialog):
    def __init__(self, prefs: dict, theme: ThemePalette, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.setWindowTitle("Slate Settings")
        self.setFixedWidth(360)
        self.prefs = prefs.copy()

        lay = QVBoxLayout(self)
        form = QFormLayout()
        form.setSpacing(12)

        self.dock_pos = QComboBox()
        for label, key in [("Bottom (Default)", "bottom"), ("Top", "top"), ("Left", "left"), ("Right", "right")]:
            self.dock_pos.addItem(label, key)
        idx = self.dock_pos.findData(prefs.get("dock_position", "bottom"))
        if idx >= 0:
            self.dock_pos.setCurrentIndex(idx)
        form.addRow("Toolbar Position", self.dock_pos)

        self.theme_cb = QComboBox()
        self.theme_cb.addItem("Dark", "dark")
        self.theme_cb.addItem("Light", "light")
        tidx = self.theme_cb.findData(prefs.get("theme", "dark"))
        if tidx >= 0:
            self.theme_cb.setCurrentIndex(tidx)
        form.addRow("Theme", self.theme_cb)

        # Accent color picker row
        self.accent_hex = prefs.get("accent_color", "#3B82F6")
        accent_row = QHBoxLayout()
        accent_row.setSpacing(6)
        self._accent_dots: list[ColorDot] = []
        for name, hx in ACCENT_PRESETS:
            d = ColorDot(hx, theme)
            d.setToolTip(name)
            d.checked = (self.accent_hex.lower() == hx.lower())
            d.clicked.connect(self._pick_accent)
            self._accent_dots.append(d)
            accent_row.addWidget(d)
        self._accent_picker = ColorDot(self.accent_hex, theme, is_picker=True)
        self._accent_picker.clicked.connect(self._pick_accent)
        accent_row.addWidget(self._accent_picker)
        accent_row.addStretch()
        accent_wrap = QWidget()
        accent_wrap.setLayout(accent_row)
        form.addRow("Accent Color", accent_wrap)

        # Editable Default Pen Palette
        default_pen_key = "pen_swatches_dark" if prefs.get("theme", "dark") == "dark" else "pen_swatches_light"
        fallback_pen = PEN_SWATCHES_DARK if prefs.get("theme", "dark") == "dark" else PEN_SWATCHES_LIGHT
        self.pen_palette = list(prefs.get(default_pen_key, fallback_pen))
        self._pen_key = default_pen_key
        pen_row = QHBoxLayout()
        pen_row.setSpacing(5)
        for idx, hx in enumerate(self.pen_palette):
            d = ColorDot(hx, theme)
            d.setToolTip(f"Pen color {idx + 1} (click to customize)")
            d.clicked.connect(lambda _, i=idx, dot=d: self._edit_palette_swatch(self.pen_palette, i, dot))
            pen_row.addWidget(d)
        pen_row.addStretch()
        pen_wrap = QWidget()
        pen_wrap.setLayout(pen_row)
        form.addRow("Pen Colors", pen_wrap)

        # Editable Default Highlighter Palette
        self.hl_palette = list(prefs.get("highlighter_swatches", HIGHLIGHTER_SWATCHES))
        hl_row = QHBoxLayout()
        hl_row.setSpacing(5)
        for idx, hx in enumerate(self.hl_palette):
            d = ColorDot(hx, theme)
            d.setToolTip(f"Highlighter color {idx + 1} (click to customize)")
            d.clicked.connect(lambda _, i=idx, dot=d: self._edit_palette_swatch(self.hl_palette, i, dot))
            hl_row.addWidget(d)
        hl_row.addStretch()
        hl_wrap = QWidget()
        hl_wrap.setLayout(hl_row)
        form.addRow("Highlighter Colors", hl_wrap)

        self.show_undo = QCheckBox("Show Undo / Redo pill")
        self.show_undo.setChecked(prefs.get("show_undo", True))
        form.addRow("", self.show_undo)

        self.show_zoom = QCheckBox("Show Zoom pill")
        self.show_zoom.setChecked(prefs.get("show_zoom", True))
        form.addRow("", self.show_zoom)

        self.start_zen = QCheckBox("Start in Zen Mode")
        self.start_zen.setChecked(prefs.get("start_zen", False))
        form.addRow("", self.start_zen)

        lay.addLayout(form)

        btns = QHBoxLayout()
        btns.addStretch()
        cancel = QPushButton("Cancel")
        ok = QPushButton("Apply")
        ok.setDefault(True)
        cancel.clicked.connect(self.reject)
        ok.clicked.connect(self._accept)
        btns.addWidget(cancel)
        btns.addWidget(ok)
        lay.addLayout(btns)

    def _pick_accent(self, hx: str) -> None:
        self.accent_hex = hx
        for d in self._accent_dots:
            d.checked = (d.color_hex.lower() == hx.lower())
            d.update()
        self._accent_picker.color_hex = hx
        self._accent_picker.update()

    def _edit_palette_swatch(self, target_list: list[str], idx: int, dot: ColorDot) -> None:
        c = QColorDialog.getColor(QColor(target_list[idx]), self, "Pick Default Color")
        if c.isValid():
            target_list[idx] = c.name().upper()
            dot.color_hex = target_list[idx]
            dot.setToolTip(target_list[idx])
            dot.update()

    def _accept(self) -> None:
        self.prefs["dock_position"] = self.dock_pos.currentData()
        self.prefs["theme"] = self.theme_cb.currentData()
        self.prefs["accent_color"] = self.accent_hex
        self.prefs[self._pen_key] = self.pen_palette
        self.prefs["highlighter_swatches"] = self.hl_palette
        self.prefs["show_undo"] = self.show_undo.isChecked()
        self.prefs["show_zoom"] = self.show_zoom.isChecked()
        self.prefs["start_zen"] = self.start_zen.isChecked()
        self.accept()


# ---------- Main Window ----------
TOOL_DEFS = [
    ("select", "Select / Move / Resize (S)"),
    ("pan", "Pan (M / Space)"),
    "sep",
    ("pen", "Pen (P) — click again for options"),
    ("highlighter", "Highlighter (H) — click again for options"),
    ("rainbow", "Rainbow Pen — click again for options"),
    ("laser", "Laser Pointer (K)"),
    ("eraser", "Eraser (E) — click again for options"),
    "sep",
    ("rect", "Rectangle (R)"),
    ("ellipse", "Ellipse (O)"),
    ("diamond", "Diamond (D)"),
    ("triangle", "Triangle"),
    ("line", "Line (L)"),
    ("arrow", "Arrow (A)"),
    "sep",
    ("note", "Sticky Note (N)"),
    ("text", "Text (T)"),
    ("image", "Insert Image (I)"),
]


class SlateMainWindow(QMainWindow):
    def __init__(self) -> None:
        super().__init__()
        self.setWindowTitle("Slate — Infinite Whiteboard")
        self.resize(1360, 860)

        self.prefs = self._load_prefs()
        base_theme = DARK_THEME if self.prefs.get("theme", "dark") == "dark" else LIGHT_THEME
        self.theme = with_accent(base_theme, self.prefs.get("accent_color", "#3B82F6"))
        self.zen_mode = False
        self.current_file: Path | None = None
        self.drawer_open = False
        self._pdf_worker: PdfImportWorker | None = None
        self._pdf_y_cursor = 0.0
        self._pdf_first_page = True

        # Central workspace container (no Home screen — opens straight into default mode)
        self.root = QWidget()
        self.setCentralWidget(self.root)

        self.canvas = SlateCanvas(self.theme, self.root)
        self.canvas.zoomChanged.connect(self._on_zoom_changed)
        self.canvas.canvasClicked.connect(self._on_canvas_clicked)
        self.canvas.temporaryToolChanged.connect(self._on_temp_tool_changed)
        self.canvas.pdfPagesChanged.connect(self._on_pdf_pages_changed)
        self.canvas.scrollChanged.connect(self._sync_pdf_scrollbar)
        self.canvas.imageInserted.connect(lambda: self._select_tool("select", open_drawer_if_same=False))
        self.canvas.selectionChanged.connect(self._update_image_bar)
        self._saved_board_bg = (QColor(self.canvas.bg_color), self.canvas.bg_pattern)

        # Document vertical scrollbar (shown only in PDF Mode when scrollable)
        self.pdf_scrollbar = QScrollBar(Qt.Orientation.Vertical, self.root)
        self.pdf_scrollbar.setStyleSheet(
            "QScrollBar:vertical { background: transparent; width: 10px; margin: 6px 2px 6px 0; }"
            "QScrollBar::handle:vertical { background: rgba(100, 116, 139, 0.45); min-height: 36px; border-radius: 4px; }"
            "QScrollBar::handle:vertical:hover { background: rgba(100, 116, 139, 0.72); }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }"
        )
        self.pdf_scrollbar.valueChanged.connect(self._on_pdf_scrollbar_moved)
        self.pdf_scrollbar.hide()
        self._syncing_scrollbar = False

        self._build_top_left()
        self._build_top_right()
        self._build_bottom_left()
        self._build_dock()
        self._build_drawer()
        self._build_image_bar()
        self._build_bg_popover()
        self._build_exit_zen()
        self._bind_shortcuts()

        self._select_tool("pen", open_drawer_if_same=False)
        self._apply_document_defaults()
        self._apply_theme(update_canvas_bg=False)
        self.canvas.reset_view()

        if self.prefs.get("start_zen", False):
            self.set_zen_mode(True)

    # ---------- Prefs ----------
    def _load_prefs(self) -> dict:
        defaults = {
            "theme": "dark",
            "accent_color": "#3B82F6",
            "dock_position": "bottom",
            "show_undo": True,
            "show_zoom": True,
            "start_zen": False,
            "default_mode": "board",
            "default_layout_mode": "infinite",
            "default_page_size": "A4",
            "default_page_orientation": "portrait",
            "default_bg_pattern": "dots",
            "default_bg_color": "",
            "default_grid_spacing": 32,
            "default_grid_opacity": 0.22,
            "default_show_page_borders": True,
        }
        try:
            if CONFIG_PATH.exists():
                defaults.update(json.loads(CONFIG_PATH.read_text()))
        except Exception:
            pass
        return defaults

    def _save_prefs(self) -> None:
        try:
            CONFIG_PATH.parent.mkdir(parents=True, exist_ok=True)
            CONFIG_PATH.write_text(json.dumps(self.prefs, indent=2))
        except Exception:
            pass

    # ---------- Build UI Pills ----------
    def _build_top_left(self) -> None:
        self.top_left = FloatingCard(self.theme, radius=15.0, parent=self.root)
        lay = QHBoxLayout(self.top_left)
        lay.setContentsMargins(9, 7, 12, 7)
        lay.setSpacing(4)

        self.menu_btn = IconBtn("menu", "Menu", self.theme, 34, self.top_left)
        self.menu_btn.clicked.connect(self._show_main_menu)
        lay.addWidget(self.menu_btn)

        self.tl_brand = QLabel("Slate")
        f = self.tl_brand.font()
        f.setBold(True)
        f.setPointSize(11)
        self.tl_brand.setFont(f)
        self.tl_brand.setStyleSheet(f"color: {self.theme.text.name()}; background: transparent; padding: 0 4px;")
        lay.addWidget(self.tl_brand)
        self.top_left.adjustSize()

        # Floating PDF / Page bar (shown in PDF Mode or Fixed/Continuous paged modes)
        self.pdf_bar = FloatingCard(self.theme, radius=14.0, parent=self.root)
        p_lay = QHBoxLayout(self.pdf_bar)
        p_lay.setContentsMargins(10, 6, 10, 6)
        p_lay.setSpacing(6)
        self.import_pdf_btn = QPushButton("Import PDF…")
        self.import_pdf_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.import_pdf_btn.clicked.connect(self._import_pdf)
        self.prev_page_btn = QPushButton("‹")
        self.prev_page_btn.setFixedWidth(26)
        self.prev_page_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.prev_page_btn.clicked.connect(lambda: self.canvas.jump_to_page(self.canvas.current_page_idx - 1))
        self.page_lbl = QLabel("No PDF")
        self.next_page_btn = QPushButton("›")
        self.next_page_btn.setFixedWidth(26)
        self.next_page_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.next_page_btn.clicked.connect(lambda: self.canvas.jump_to_page(self.canvas.current_page_idx + 1))
        self.cancel_pdf_btn = QPushButton("Cancel")
        self.cancel_pdf_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.cancel_pdf_btn.clicked.connect(self._cancel_pdf_import)
        self.cancel_pdf_btn.hide()
        p_lay.addWidget(self.import_pdf_btn)
        p_lay.addWidget(self.prev_page_btn)
        p_lay.addWidget(self.page_lbl)
        p_lay.addWidget(self.next_page_btn)
        self.add_page_btn = QPushButton("+ Page")
        self.add_page_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.add_page_btn.clicked.connect(self.canvas.add_page)
        self.export_pdf_btn = QPushButton("Export PDF")
        self.export_pdf_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.export_pdf_btn.clicked.connect(self._export_pdf)
        p_lay.addWidget(self.add_page_btn)
        p_lay.addWidget(self.export_pdf_btn)
        p_lay.addWidget(self.cancel_pdf_btn)
        self.pdf_bar.adjustSize()
        self.pdf_bar.hide()

    def _build_top_right(self) -> None:
        self.top_right = FloatingCard(self.theme, radius=15.0, parent=self.root)
        lay = QHBoxLayout(self.top_right)
        lay.setContentsMargins(9, 7, 9, 7)
        lay.setSpacing(4)

        self.bg_btn = IconBtn("bg", "Format Background", self.theme, 34, self.top_right)
        self.bg_btn.clicked.connect(self._toggle_bg_popover)
        lay.addWidget(self.bg_btn)

        self.tr_sep = Separator(self.theme, True, self.top_right)
        lay.addWidget(self.tr_sep)

        self.theme_btn = IconBtn("sun" if self.theme.is_dark else "moon", "Toggle Light / Dark", self.theme, 34, self.top_right)
        self.theme_btn.clicked.connect(self._toggle_theme)
        lay.addWidget(self.theme_btn)

        self.zen_btn = IconBtn("zen", "Zen Mode (Alt+Z)", self.theme, 34, self.top_right)
        self.zen_btn.clicked.connect(lambda: self.set_zen_mode(not self.zen_mode))
        lay.addWidget(self.zen_btn)

        self.fs_btn = IconBtn("fullscreen", "Fullscreen (F11)", self.theme, 34, self.top_right)
        self.fs_btn.clicked.connect(self._toggle_fullscreen)
        lay.addWidget(self.fs_btn)
        self.top_right.adjustSize()

    def _build_bottom_left(self) -> None:
        self.bottom_left = FloatingCard(self.theme, radius=14.0, parent=self.root)
        lay = QHBoxLayout(self.bottom_left)
        lay.setContentsMargins(8, 6, 8, 6)
        lay.setSpacing(2)

        self.zoom_out_btn = IconBtn("minus", "Zoom Out", self.theme, 30, self.bottom_left)
        self.zoom_out_btn.clicked.connect(lambda: self.canvas.set_zoom(self.canvas.zoom / 1.15))
        lay.addWidget(self.zoom_out_btn)

        self.zoom_lbl = QPushButton("100%")
        self.zoom_lbl.setCursor(Qt.CursorShape.PointingHandCursor)
        self.zoom_lbl.setToolTip("Click to reset zoom & center")
        self.zoom_lbl.clicked.connect(self.canvas.reset_view)
        self.zoom_lbl.setFixedWidth(54)
        lay.addWidget(self.zoom_lbl)

        self.zoom_in_btn = IconBtn("plus", "Zoom In", self.theme, 30, self.bottom_left)
        self.zoom_in_btn.clicked.connect(lambda: self.canvas.set_zoom(self.canvas.zoom * 1.15))
        lay.addWidget(self.zoom_in_btn)
        self.bottom_left.adjustSize()

    def _build_dock(self) -> None:
        self.dock = FloatingCard(self.theme, radius=17.0, parent=self.root)
        self.dock_layout = QBoxLayout(QBoxLayout.Direction.LeftToRight, self.dock)
        self.dock_layout.setContentsMargins(10, 8, 10, 8)
        self.dock_layout.setSpacing(3)

        self.tool_buttons: dict[str, IconBtn] = {}
        self.dock_seps: list[Separator] = []

        # Sliding highlight pill that zips across tools (e.g. pen -> eraser on stylus button)
        self.dock_pill = QWidget(self.dock)
        self.dock_pill.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents, True)
        self.dock_pill.setStyleSheet(f"background: {self.theme.accent.name()}; border-radius: 10px;")
        self.dock_pill.lower()
        self.dock_pill_anim = QPropertyAnimation(self.dock_pill, b"geometry", self)
        self.dock_pill_anim.setDuration(120)
        self.dock_pill_anim.setEasingCurve(QEasingCurve.Type.OutCubic)
        self.dock_pill_anim.valueChanged.connect(lambda _: self.dock.update())

        for entry in TOOL_DEFS:
            if entry == "sep":
                sep = Separator(self.theme, True, self.dock)
                self.dock_seps.append(sep)
                self.dock_layout.addWidget(sep)
            else:
                key, tip = entry
                btn = IconBtn(key, tip, self.theme, 38, self.dock, use_external_pill=True)
                if key == "image":
                    btn.clicked.connect(self._import_image)
                else:
                    btn.clicked.connect(lambda k=key: self._select_tool(k, open_drawer_if_same=True))
                self.tool_buttons[key] = btn
                self.dock_layout.addWidget(btn)

        # Undo / Redo right on the toolbar
        self.undo_sep = Separator(self.theme, True, self.dock)
        self.dock_seps.append(self.undo_sep)
        self.dock_layout.addWidget(self.undo_sep)
        self.undo_btn = IconBtn("undo", "Undo (Ctrl+Z)", self.theme, 36, self.dock)
        self.undo_btn.clicked.connect(self.canvas.undo)
        self.redo_btn = IconBtn("redo", "Redo (Ctrl+Shift+Z)", self.theme, 36, self.dock)
        self.redo_btn.clicked.connect(self.canvas.redo)
        self.dock_layout.addWidget(self.undo_btn)
        self.dock_layout.addWidget(self.redo_btn)

        self.dock.adjustSize()
        self.dock_pill.lower()

    def _build_image_bar(self) -> None:
        self.image_bar = FloatingCard(self.theme, radius=14.0, parent=self.root)
        lay = QHBoxLayout(self.image_bar)
        lay.setContentsMargins(14, 7, 12, 7)
        lay.setSpacing(8)
        self.img_op_lbl = QLabel("Image Opacity: 100%")
        self.img_op_slider = PillSlider(self.theme)
        self.img_op_slider.setRange(10, 100)
        self.img_op_slider.setValue(100)
        self.img_op_slider.valueChanged.connect(self._on_image_opacity_changed)
        self.img_front_btn = QPushButton("Front")
        self.img_front_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.img_front_btn.clicked.connect(self.canvas.bring_forward)
        self.img_back_btn = QPushButton("Back")
        self.img_back_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.img_back_btn.clicked.connect(self.canvas.send_backward)
        self.img_del_btn = QPushButton("Delete")
        self.img_del_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.img_del_btn.clicked.connect(self.canvas.delete_selected)
        lay.addWidget(self.img_op_lbl)
        lay.addWidget(self.img_op_slider)
        lay.addWidget(self.img_front_btn)
        lay.addWidget(self.img_back_btn)
        lay.addWidget(self.img_del_btn)
        self.image_bar.adjustSize()
        self.image_bar.hide()

    def _selected_image_item(self):
        from .models import ImageItem
        if len(self.canvas.selected_ids) != 1:
            return None
        tid = next(iter(self.canvas.selected_ids))
        for it in self.canvas.items:
            if it.id == tid and isinstance(it, ImageItem) and not self.canvas._is_locked(it):
                return it
        return None

    def _update_image_bar(self, *_) -> None:
        img = self._selected_image_item()
        if img is None or self.zen_mode:
            self.image_bar.hide()
            return
        pct = int(round(img.opacity * 100))
        self.img_op_slider.blockSignals(True)
        self.img_op_slider.setValue(pct)
        self.img_op_slider.blockSignals(False)
        self.img_op_lbl.setText(f"Opacity: {pct}%")
        self.image_bar.adjustSize()
        self._position_image_bar()
        self.image_bar.show()
        self.image_bar.raise_()

    def _on_image_opacity_changed(self, value: int) -> None:
        img = self._selected_image_item()
        if img is None:
            return
        img.opacity = max(0.1, min(1.0, value / 100.0))
        self.img_op_lbl.setText(f"Opacity: {value}%")
        self.canvas.update()

    def _position_image_bar(self) -> None:
        if not hasattr(self, "image_bar"):
            return
        w, h = self.root.width(), self.root.height()
        pos = self.prefs.get("dock_position", "bottom")
        dr = self.dock.geometry()
        bw, bh = self.image_bar.width(), self.image_bar.height()
        if pos == "top":
            self.image_bar.move(max(14, min(dr.center().x() - bw // 2, w - bw - 14)), dr.bottom() + 8)
        else:
            self.image_bar.move(max(14, min(dr.center().x() - bw // 2, w - bw - 14)), dr.top() - bh - 8)

    def _build_drawer(self) -> None:
        self.drawer = FloatingCard(self.theme, radius=15.0, parent=self.root)
        self.drawer_layout = QHBoxLayout(self.drawer)
        self.drawer_layout.setContentsMargins(14, 9, 14, 9)
        self.drawer_layout.setSpacing(8)
        self.drawer.hide()

        self.drawer_anim = QPropertyAnimation(self.drawer, b"geometry", self)
        self.drawer_anim.setDuration(180)
        self.drawer_anim.setEasingCurve(QEasingCurve.Type.OutCubic)
        self.drawer_anim.valueChanged.connect(lambda _: self.canvas.update())
        self.drawer_anim.finished.connect(self._on_drawer_anim_done)

    def _clear_drawer_widgets(self) -> None:
        while self.drawer_layout.count():
            item = self.drawer_layout.takeAt(0)
            w = item.widget()
            if w is not None:
                w.hide()
                w.setParent(None)
                w.deleteLater()
        self.drawer_layout.invalidate()

    def _refresh_drawer_checks(self) -> None:
        """Update active rings/highlights in place without rebuilding or flashing."""
        tool = self.canvas.tool
        for i in range(self.drawer_layout.count()):
            w = self.drawer_layout.itemAt(i).widget()
            if isinstance(w, ColorDot):
                if w.is_picker:
                    w.color_hex = self.canvas.highlighter_color if tool == "highlighter" else self.canvas.stroke_color
                    w.update()
                elif w.is_none:
                    w.checked = (self.canvas.fill_color == "")
                    w.update()
                elif tool == "highlighter":
                    w.checked = (w.color_hex.lower() == self.canvas.highlighter_color.lower())
                    w.update()
                elif tool == "note":
                    bg, _ = STICKY_COLORS[self.canvas.note_color_idx % len(STICKY_COLORS)]
                    w.checked = (w.color_hex.lower() == bg.lower())
                    w.update()
                elif tool in ("rect", "ellipse", "diamond", "triangle") and w.toolTip() == "Fill tint":
                    w.checked = (w.color_hex.lower() == self.canvas.fill_color.lower())
                    w.update()
                else:
                    w.checked = (w.color_hex.lower() == self.canvas.stroke_color.lower())
                    w.update()
            elif isinstance(w, WidthChip):
                if tool == "highlighter":
                    w.checked = abs(self.canvas.highlighter_width - w.width_val * 5.5) < 6
                elif tool == "eraser":
                    w.checked = abs(self.canvas.eraser_radius - w.width_val * 2.5) < 5
                else:
                    w.checked = abs(self.canvas.stroke_width - w.width_val) < 1.2
                w.update()
            elif isinstance(w, StyleChip):
                w.checked = (self.canvas.stroke_style == w.style_name)
                w.update()
        self.drawer.update()

    def _populate_drawer(self) -> None:
        self._clear_drawer_widgets()

        tool = self.canvas.tool
        if tool in ("pen", "rainbow"):
            swatches = self._pen_swatches()
            for hx in swatches:
                dot = ColorDot(hx, self.theme)
                dot.checked = (self.canvas.stroke_color.lower() == hx.lower())
                dot.clicked.connect(lambda c: self._set_stroke_color(c))
                self.drawer_layout.addWidget(dot)
            picker = ColorDot(self.canvas.stroke_color, self.theme, is_picker=True)
            picker.clicked.connect(lambda c: self._set_stroke_color(c))
            self.drawer_layout.addWidget(picker)
            self.drawer_layout.addWidget(Separator(self.theme, True))
            for wv in (2.0, 4.0, 7.0, 11.0):
                ch = WidthChip(wv, self.theme)
                ch.checked = abs(self.canvas.stroke_width - wv) < 1.2
                ch.clicked.connect(lambda v: self._set_stroke_width(v))
                self.drawer_layout.addWidget(ch)
            self.drawer_layout.addWidget(Separator(self.theme, True))
            for st in ("solid", "dashed", "dotted"):
                sc = StyleChip(st, self.theme)
                sc.checked = (self.canvas.stroke_style == st)
                sc.clicked.connect(lambda s: self._set_stroke_style(s))
                self.drawer_layout.addWidget(sc)
            self.drawer_layout.addWidget(Separator(self.theme, True))
            op = PillSlider(self.theme)
            op.setRange(15, 100)
            op.setValue(int(self.canvas.stroke_opacity * 100))
            op.setToolTip(f"Opacity: {op.value()}%")
            op.valueChanged.connect(lambda v, s=op: (setattr(self.canvas, "stroke_opacity", v / 100.0), s.setToolTip(f"Opacity: {v}%")))
            self.drawer_layout.addWidget(op)
        elif tool == "highlighter":
            for hx in self._hl_swatches():
                dot = ColorDot(hx, self.theme)
                dot.checked = (self.canvas.highlighter_color.lower() == hx.lower())
                dot.clicked.connect(lambda c: (setattr(self.canvas, "highlighter_color", c), self._refresh_drawer_checks()))
                self.drawer_layout.addWidget(dot)
            hl_picker = ColorDot(self.canvas.highlighter_color, self.theme, is_picker=True)
            hl_picker.clicked.connect(lambda c: (setattr(self.canvas, "highlighter_color", c), self._refresh_drawer_checks()))
            self.drawer_layout.addWidget(hl_picker)
            self.drawer_layout.addWidget(Separator(self.theme, True))
            for wv in (20.0, 32.0, 46.0, 64.0):
                ch = WidthChip(wv / 5.5, self.theme)
                ch.setToolTip(f"Highlighter size: {int(wv)} px")
                ch.checked = abs(self.canvas.highlighter_width - wv) < 6
                ch.clicked.connect(lambda _, size=wv: (setattr(self.canvas, "highlighter_width", size), self._refresh_drawer_checks()))
                self.drawer_layout.addWidget(ch)
        elif tool == "eraser":
            for rv in (12.0, 22.0, 36.0, 54.0):
                ch = WidthChip(rv / 2.5, self.theme)
                ch.setToolTip(f"Eraser size: {int(rv)} px")
                ch.checked = abs(self.canvas.eraser_radius - rv) < 5
                ch.clicked.connect(lambda _, r=rv: (setattr(self.canvas, "eraser_radius", r), self._refresh_drawer_checks()))
                self.drawer_layout.addWidget(ch)
        elif tool in ("rect", "ellipse", "diamond", "triangle", "line", "arrow"):
            swatches = (PEN_SWATCHES_DARK if self.theme.is_dark else PEN_SWATCHES_LIGHT)[:6]
            for hx in swatches:
                dot = ColorDot(hx, self.theme)
                dot.checked = (self.canvas.stroke_color.lower() == hx.lower())
                dot.clicked.connect(lambda c: self._set_stroke_color(c))
                self.drawer_layout.addWidget(dot)
            if tool not in ("line", "arrow"):
                self.drawer_layout.addWidget(Separator(self.theme, True))
                none_dot = ColorDot("", self.theme, is_none=True)
                none_dot.checked = (self.canvas.fill_color == "")
                none_dot.clicked.connect(lambda _: (setattr(self.canvas, "fill_color", ""), self._refresh_drawer_checks()))
                self.drawer_layout.addWidget(none_dot)
                for hx in ["#6366F128", "#F43F5E28", "#22C55E28", "#FACC1530"]:
                    fd = ColorDot(hx, self.theme)
                    fd.setToolTip("Fill tint")
                    fd.checked = (self.canvas.fill_color.lower() == hx.lower())
                    fd.clicked.connect(lambda c: (setattr(self.canvas, "fill_color", c), self._refresh_drawer_checks()))
                    self.drawer_layout.addWidget(fd)
            self.drawer_layout.addWidget(Separator(self.theme, True))
            for wv in (2.0, 4.0, 7.0):
                ch = WidthChip(wv, self.theme)
                ch.checked = abs(self.canvas.stroke_width - wv) < 1.2
                ch.clicked.connect(lambda v: self._set_stroke_width(v))
                self.drawer_layout.addWidget(ch)
            self.drawer_layout.addWidget(Separator(self.theme, True))
            for st in ("solid", "dashed", "dotted"):
                sc = StyleChip(st, self.theme)
                sc.checked = (self.canvas.stroke_style == st)
                sc.clicked.connect(lambda s: self._set_stroke_style(s))
                self.drawer_layout.addWidget(sc)
        elif tool == "note":
            for idx, (bg, _) in enumerate(STICKY_COLORS):
                dot = ColorDot(bg, self.theme)
                dot.checked = (self.canvas.note_color_idx == idx)
                dot.clicked.connect(lambda _, i=idx: (setattr(self.canvas, "note_color_idx", i), self._refresh_drawer_checks()))
                self.drawer_layout.addWidget(dot)
        elif tool == "text":
            swatches = (PEN_SWATCHES_DARK if self.theme.is_dark else PEN_SWATCHES_LIGHT)[:6]
            for hx in swatches:
                dot = ColorDot(hx, self.theme)
                dot.checked = (self.canvas.stroke_color.lower() == hx.lower())
                dot.clicked.connect(lambda c: self._set_stroke_color(c))
                self.drawer_layout.addWidget(dot)
            self.drawer_layout.addWidget(Separator(self.theme, True))
            for sz in (16, 22, 30, 42):
                b = QPushButton(str(sz))
                b.setCursor(Qt.CursorShape.PointingHandCursor)
                act = self.canvas.text_size == sz
                b.setStyleSheet(f"QPushButton {{ background: {self.theme.accent.name() if act else 'transparent'}; color: {'#fff' if act else self.theme.text.name()}; border: none; border-radius: 7px; padding: 3px 7px; font-size: 11px; }}")
                b.clicked.connect(lambda _, v=sz: (setattr(self.canvas, "text_size", v), self._populate_drawer()))
                self.drawer_layout.addWidget(b)
            bold_btn = QPushButton("B")
            bold_btn.setCursor(Qt.CursorShape.PointingHandCursor)
            act = self.canvas.text_bold
            bold_btn.setStyleSheet(f"QPushButton {{ background: {self.theme.accent.name() if act else 'transparent'}; color: {'#fff' if act else self.theme.text.name()}; border: none; border-radius: 7px; padding: 3px 9px; font-weight: bold; }}")
            bold_btn.clicked.connect(lambda: (setattr(self.canvas, "text_bold", not self.canvas.text_bold), self._populate_drawer()))
            self.drawer_layout.addWidget(bold_btn)

        # Ensure newly added children are explicitly shown when drawer is already visible
        for i in range(self.drawer_layout.count()):
            cw = self.drawer_layout.itemAt(i).widget()
            if cw is not None:
                cw.show()
        self.drawer_layout.invalidate()
        self.drawer_layout.activate()
        self.drawer.adjustSize()

    def _set_stroke_color(self, c: str) -> None:
        self.canvas.stroke_color = c
        self._refresh_drawer_checks()

    def _set_stroke_width(self, v: float) -> None:
        self.canvas.stroke_width = v
        self._refresh_drawer_checks()

    def _set_stroke_style(self, s: str) -> None:
        self.canvas.stroke_style = s
        self._refresh_drawer_checks()

    def _build_bg_popover(self) -> None:
        self.bg_popover = BackgroundPopover(self.canvas, self.theme, self.root)
        self.bg_popover.changed.connect(self._relayout)
        self.bg_popover.modeRequested.connect(self._set_mode)
        self.bg_popover.hide()

    def _build_exit_zen(self) -> None:
        self.exit_zen = FloatingCard(self.theme, radius=14.0, parent=self.root)
        lay = QHBoxLayout(self.exit_zen)
        lay.setContentsMargins(10, 6, 10, 6)
        self.exit_zen_btn = QPushButton("Exit Zen Mode")
        self.exit_zen_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.exit_zen_btn.clicked.connect(lambda: self.set_zen_mode(False))
        lay.addWidget(self.exit_zen_btn)
        self.exit_zen.adjustSize()
        self.exit_zen.hide()

    # ---------- Tool Selection & Animated Drawer ----------
    def _has_drawer(self, tool: str) -> bool:
        return tool in ("pen", "highlighter", "rainbow", "eraser", "rect", "ellipse", "diamond", "triangle", "line", "arrow", "note", "text")

    def _select_tool(self, key: str, open_drawer_if_same: bool = True) -> None:
        self.bg_popover.hide()
        same_tool = (self.canvas.tool == key)
        if same_tool and open_drawer_if_same:
            if self._has_drawer(key):
                self._toggle_drawer()
            return

        self.canvas.tool = key
        self._move_dock_pill(key, animate=True)

        if key == "pan":
            self.canvas.setCursor(Qt.CursorShape.OpenHandCursor)
        elif key == "select":
            self.canvas.setCursor(Qt.CursorShape.ArrowCursor)
        else:
            self.canvas.setCursor(Qt.CursorShape.CrossCursor)

        if self.drawer_open:
            if self._has_drawer(key):
                self._populate_drawer()
                self._reposition_drawer()
            else:
                self._close_drawer()

    def _move_dock_pill(self, key: str, animate: bool = True) -> None:
        btn = self.tool_buttons.get(key)
        if btn is None:
            return
        for k, b in self.tool_buttons.items():
            b.setChecked(k == key)
        target = btn.geometry().adjusted(2, 2, -2, -2)
        self.dock_pill.lower()
        self.dock_pill.show()
        self.dock_pill_anim.stop()
        if not animate or not self.dock_pill.geometry().isValid() or self.dock_pill.width() == 0:
            self.dock_pill.setGeometry(target)
        else:
            self.dock_pill_anim.setStartValue(self.dock_pill.geometry())
            self.dock_pill_anim.setEndValue(target)
            self.dock_pill_anim.start()
        self.dock.update()

    def _on_temp_tool_changed(self, temp_key: str) -> None:
        target_key = temp_key if temp_key else self.canvas.tool
        self._move_dock_pill(target_key, animate=True)

    def _drawer_target_rects(self) -> tuple[QRectF, QRectF]:
        dr = self.dock.geometry()
        sz = self.drawer.sizeHint()
        gap = 8
        pos = self.prefs.get("dock_position", "bottom")
        if pos == "top":
            x = max(14, min(dr.center().x() - sz.width() // 2, self.root.width() - sz.width() - 14))
            y = dr.bottom() + gap
            return QRectF(x, y, sz.width(), sz.height()), QRectF(x, y - 6, sz.width(), 0)
        elif pos == "left":
            x = dr.right() + gap
            y = max(14, min(dr.center().y() - sz.height() // 2, self.root.height() - sz.height() - 14))
            return QRectF(x, y, sz.width(), sz.height()), QRectF(x - 6, y, 0, sz.height())
        elif pos == "right":
            x = dr.left() - gap - sz.width()
            y = max(14, min(dr.center().y() - sz.height() // 2, self.root.height() - sz.height() - 14))
            return QRectF(x, y, sz.width(), sz.height()), QRectF(dr.left() - gap, y, 0, sz.height())
        else:
            x = max(14, min(dr.center().x() - sz.width() // 2, self.root.width() - sz.width() - 14))
            y = dr.top() - gap - sz.height()
            return QRectF(x, y, sz.width(), sz.height()), QRectF(x, dr.top() - gap, sz.width(), 0)

    def _toggle_drawer(self) -> None:
        if self.drawer_open:
            self._close_drawer()
        else:
            self._open_drawer()

    def _open_drawer(self) -> None:
        self._populate_drawer()
        self.drawer.adjustSize()
        open_r, closed_r = self._drawer_target_rects()
        self.drawer_open = True
        self.drawer_anim.stop()
        self.drawer.setGeometry(closed_r.toRect())
        self.drawer.show()
        self.drawer.raise_()
        self.drawer_anim.setStartValue(closed_r.toRect())
        self.drawer_anim.setEndValue(open_r.toRect())
        self.drawer_anim.start()

    def _close_drawer(self) -> None:
        if not self.drawer_open:
            return
        self.drawer_open = False
        _, closed_r = self._drawer_target_rects()
        self.drawer_anim.stop()
        self.drawer_anim.setStartValue(self.drawer.geometry())
        self.drawer_anim.setEndValue(closed_r.toRect())
        self.drawer_anim.start()

    def _reposition_drawer(self) -> None:
        if self.drawer_open:
            self.drawer_anim.stop()
            old_rect = self.drawer.geometry()
            self.drawer_layout.invalidate()
            self.drawer_layout.activate()
            sz = self.drawer_layout.sizeHint()
            self.drawer.resize(sz)
            open_r, _ = self._drawer_target_rects()
            self.drawer.setGeometry(open_r.toRect())
            self.drawer.raise_()
            # Repaint canvas directly so WA_OpaquePaintEvent clears any leftover translucent blob
            dirty = old_rect.united(open_r.toRect()).adjusted(-12, -12, 12, 12)
            self.canvas.update(dirty)
            self.root.update(dirty)

    def _on_drawer_anim_done(self) -> None:
        if not self.drawer_open:
            old_rect = self.drawer.geometry()
            self.drawer.hide()
            dirty = old_rect.adjusted(-12, -12, 12, 12)
            self.canvas.update(dirty)
            self.root.update(dirty)

    def _on_canvas_clicked(self) -> None:
        if self.bg_popover.isVisible():
            self.bg_popover.hide()

    # ---------- Theme & Layout ----------
    def _toggle_theme(self) -> None:
        base_theme = LIGHT_THEME if self.theme.is_dark else DARK_THEME
        self.theme = with_accent(base_theme, self.prefs.get("accent_color", "#3B82F6"))
        self.prefs["theme"] = "dark" if self.theme.is_dark else "light"
        self._save_prefs()
        # Flip default black/white ink so strokes remain visible
        if self.theme.is_dark and self.canvas.stroke_color.lower() in ("#0f172a", "#000000"):
            self.canvas.stroke_color = "#F8FAFC"
        elif not self.theme.is_dark and self.canvas.stroke_color.lower() in ("#f8fafc", "#ffffff"):
            self.canvas.stroke_color = "#0F172A"
        self._apply_theme(update_canvas_bg=True)

    def _apply_theme(self, update_canvas_bg: bool = False) -> None:
        self.canvas.set_theme(self.theme, update_bg=update_canvas_bg)
        for card in (self.top_left, self.top_right, self.bottom_left, self.dock, self.drawer, self.exit_zen, self.pdf_bar, self.image_bar):
            card.set_theme(self.theme)
        for btn in [self.menu_btn, self.undo_btn, self.redo_btn, self.bg_btn, self.theme_btn, self.zen_btn, self.fs_btn, self.zoom_out_btn, self.zoom_in_btn, *self.tool_buttons.values()]:
            btn.set_theme(self.theme)
        self.theme_btn.icon_name = "sun" if self.theme.is_dark else "moon"
        self.theme_btn.update()
        self.dock_pill.setStyleSheet(f"background: {self.theme.accent.name()}; border-radius: 10px;")
        self.tl_brand.setStyleSheet(f"color: {self.theme.text.name()}; background: transparent; padding: 0 6px;")
        self.zoom_lbl.setStyleSheet(f"QPushButton {{ color: {self.theme.text.name()}; background: transparent; border: none; font-size: 12px; font-weight: 600; }}")
        self.exit_zen_btn.setStyleSheet(f"QPushButton {{ color: {self.theme.text.name()}; background: transparent; border: none; font-size: 12px; padding: 2px 6px; }}")
        self._style_mode_buttons()
        self.bg_popover.refresh(self.theme)
        if self.drawer_open:
            self._populate_drawer()
        self._relayout()

    def _relayout(self) -> None:
        w, h = self.root.width(), self.root.height()
        m = 16
        self.canvas.setGeometry(0, 0, w, h)

        self.top_left.adjustSize()
        self.top_left.move(m, m)

        self.top_right.adjustSize()
        self.top_right.move(w - self.top_right.width() - m, m)

        self.bottom_left.adjustSize()
        self.bottom_left.move(m, h - self.bottom_left.height() - m)

        # Dock orientation & position
        pos = self.prefs.get("dock_position", "bottom")
        vertical = pos in ("left", "right")
        self.dock_layout.setDirection(QBoxLayout.Direction.TopToBottom if vertical else QBoxLayout.Direction.LeftToRight)
        for sep in self.dock_seps:
            sep.set_vertical(not vertical)
        self.dock.adjustSize()
        dw, dh = self.dock.width(), self.dock.height()
        if pos == "top":
            self.dock.move(max(self.top_left.geometry().right() + m, (w - dw) // 2), m)
        elif pos == "left":
            self.dock.move(m, max(self.top_left.geometry().bottom() + m, (h - dh) // 2))
        elif pos == "right":
            self.dock.move(w - dw - m, max(self.top_right.geometry().bottom() + m, (h - dh) // 2))
        else:
            self.dock.move(max(self.bottom_left.geometry().right() + m if self.bottom_left.isVisible() else m, (w - dw) // 2), h - dh - m)
        self.dock_layout.activate()
        self._move_dock_pill(self.canvas.tool, animate=False)

        # Visibility preferences
        show_undo = self.prefs.get("show_undo", True)
        self.undo_btn.setVisible(show_undo)
        self.redo_btn.setVisible(show_undo)
        self.undo_sep.setVisible(show_undo)
        self.dock.adjustSize()
        self._move_dock_pill(self.canvas.tool, animate=False)

        self.bottom_left.setVisible(self.prefs.get("show_zoom", True) and not self.zen_mode)

        show_page_bar = (self.canvas.mode == "pdf" or self.canvas.is_paged_mode()) and not self.zen_mode
        self.pdf_bar.setVisible(show_page_bar)
        if show_page_bar:
            is_pdf = (self.canvas.mode == "pdf")
            self.import_pdf_btn.setVisible(is_pdf)
            self.add_page_btn.setVisible(not is_pdf)
            self.pdf_bar.adjustSize()
            self.pdf_bar.move(m, self.top_left.geometry().bottom() + 8)
            self.pdf_scrollbar.setGeometry(w - 14, 72, 12, max(60, h - 144))
            self.pdf_scrollbar.raise_()
        self._sync_pdf_scrollbar()
        self._update_image_bar()

        self.exit_zen.adjustSize()
        self.exit_zen.move(w - self.exit_zen.width() - m, h - self.exit_zen.height() - m)

        if self.drawer_open:
            self._reposition_drawer()

        if self.bg_popover.isVisible():
            self.bg_popover.adjustSize()
            self.bg_popover.move(w - self.bg_popover.width() - m, self.top_right.geometry().bottom() + 8)

    def resizeEvent(self, e) -> None:
        super().resizeEvent(e)
        self._relayout()

    # ---------- Actions ----------
    def _toggle_bg_popover(self) -> None:
        if self.bg_popover.isVisible():
            self.bg_popover.hide()
        else:
            self._close_drawer()
            self.bg_popover.refresh(self.theme)
            self.bg_popover.adjustSize()
            self.bg_popover.move(self.root.width() - self.bg_popover.width() - 16, self.top_right.geometry().bottom() + 8)
            self.bg_popover.show()
            self.bg_popover.raise_()

    def set_zen_mode(self, enabled: bool) -> None:
        self.zen_mode = enabled
        self.top_left.setVisible(not enabled)
        self.top_right.setVisible(not enabled)
        self.dock.setVisible(not enabled)
        self.bottom_left.setVisible(not enabled and self.prefs.get("show_zoom", True))
        self.exit_zen.setVisible(enabled)
        if enabled:
            self.pdf_bar.hide()
            self.bg_popover.hide()
            self.image_bar.hide()
            self._close_drawer()
        self._relayout()

    def _toggle_fullscreen(self) -> None:
        if self.isFullScreen():
            self.showNormal()
        else:
            self.showFullScreen()

    def _on_zoom_changed(self, z: float) -> None:
        self.zoom_lbl.setText(f"{int(round(z * 100))}%")

    def _show_main_menu(self) -> None:
        menu = QMenu(self)
        menu.addAction("New Board", QKeySequence.StandardKey.New, self._new_board)
        menu.addAction("Open .slate…", QKeySequence.StandardKey.Open, self._open_board)
        menu.addAction("Save .slate…", QKeySequence.StandardKey.Save, self._save_board)
        menu.addSeparator()
        menu.addAction("Import PDF…", self._import_pdf)
        menu.addAction("Export PDF…", self._export_pdf)
        menu.addAction("Export PNG…", self._export_png)
        menu.addAction("Export SVG…", self._export_svg)
        menu.addSeparator()
        menu.addAction("Clear Board", self.canvas.clear_board)
        menu.addSeparator()
        menu.addAction("Settings…", self._open_settings)
        menu.addAction("Zen Mode", QKeySequence("Alt+Z"), lambda: self.set_zen_mode(not self.zen_mode))
        menu.addSeparator()
        menu.addAction("Quit", QKeySequence.StandardKey.Quit, self.close)
        menu.exec(self.top_left.mapToGlobal(QPointF(0, self.top_left.height() + 6).toPoint()))

    def _apply_document_defaults(self) -> None:
        self.canvas.mode = self.prefs.get("default_mode", "board")
        self.canvas.layout_mode = self.prefs.get("default_layout_mode", "infinite")
        self.canvas.page_size = self.prefs.get("default_page_size", "A4")
        self.canvas.page_orientation = self.prefs.get("default_page_orientation", "portrait")
        self.canvas.page_count = 1
        self.canvas.bg_pattern = self.prefs.get("default_bg_pattern", "dots")
        default_bg = self.prefs.get("default_bg_color", "")
        if default_bg and QColor(default_bg).isValid():
            self.canvas.bg_color = QColor(default_bg)
        elif self.canvas.mode == "pdf":
            self.canvas.bg_color = QColor("#F8F7F4")
        else:
            self.canvas.bg_color = QColor(self.theme.default_canvas_bg)
        self.canvas.grid_spacing = int(self.prefs.get("default_grid_spacing", 32))
        self.canvas.grid_opacity = float(self.prefs.get("default_grid_opacity", 0.22))
        self.canvas.show_page_borders = bool(self.prefs.get("default_show_page_borders", True))
        self._saved_board_bg = (QColor(self.canvas.bg_color), self.canvas.bg_pattern)

    def _open_settings(self) -> None:
        dlg = SlateSettingsDialog(self.prefs, self.theme, self)
        if dlg.exec() == QDialog.DialogCode.Accepted:
            old_theme_name = self.prefs.get("theme")
            self.prefs = dlg.prefs
            self._save_prefs()
            base_theme = DARK_THEME if self.prefs["theme"] == "dark" else LIGHT_THEME
            self.theme = with_accent(base_theme, self.prefs.get("accent_color", "#3B82F6"))
            self._apply_theme(update_canvas_bg=(old_theme_name != self.prefs["theme"]))

    def _new_board(self) -> None:
        self.canvas.items.clear()
        self.canvas.selected_ids.clear()
        self.canvas.page_offsets.clear()
        self.canvas.locked_ids.clear()
        self.canvas.current_page_idx = 0
        self.canvas._undo_stack.clear()
        self.canvas._redo_stack.clear()
        self._apply_document_defaults()
        self.current_file = None
        self._style_mode_buttons()
        self.canvas.reset_view()
        self._relayout()
        self.setWindowTitle("Slate — Infinite Whiteboard")

    def _export_pdf(self) -> None:
        path, _ = QFileDialog.getSaveFileName(self, "Export PDF", "document.pdf", "PDF File (*.pdf)")
        if not path:
            return
        if not path.lower().endswith(".pdf"):
            path += ".pdf"
        self.canvas.export_to_pdf(path)

    def _pen_swatches(self) -> list[str]:
        key = "pen_swatches_dark" if self.theme.is_dark else "pen_swatches_light"
        fallback = PEN_SWATCHES_DARK if self.theme.is_dark else PEN_SWATCHES_LIGHT
        return list(self.prefs.get(key, fallback))

    def _hl_swatches(self) -> list[str]:
        return list(self.prefs.get("highlighter_swatches", HIGHLIGHTER_SWATCHES))

    def _style_mode_buttons(self) -> None:
        pcss = f"QPushButton {{ background: {'rgba(255,255,255,0.08)' if self.theme.is_dark else 'rgba(15,23,42,0.07)'}; color: {self.theme.text.name()}; border: none; border-radius: 8px; padding: 4px 9px; font-size: 11px; font-weight: 600; }}"
        self.import_pdf_btn.setStyleSheet(pcss)
        self.prev_page_btn.setStyleSheet(pcss)
        self.next_page_btn.setStyleSheet(pcss)
        self.add_page_btn.setStyleSheet(pcss)
        self.export_pdf_btn.setStyleSheet(
            f"QPushButton {{ background: {self.theme.accent.name()}; color: #FFFFFF; border: none; "
            f"border-radius: 8px; padding: 4px 10px; font-size: 11px; font-weight: 600; }}"
        )
        self.cancel_pdf_btn.setStyleSheet(pcss)
        self.page_lbl.setStyleSheet(f"color: {self.theme.text_muted.name()}; font-size: 11px; background: transparent; padding: 0 4px;")
        self.img_op_lbl.setStyleSheet(f"color: {self.theme.text.name()}; font-size: 11px; font-weight: 600; background: transparent;")
        self.img_front_btn.setStyleSheet(pcss)
        self.img_back_btn.setStyleSheet(pcss)
        self.img_del_btn.setStyleSheet("QPushButton { background: rgba(244,63,94,0.18); color: #F43F5E; border: none; border-radius: 8px; padding: 4px 9px; font-size: 11px; font-weight: 600; }")

    def _set_mode(self, mode: str) -> None:
        if self.canvas.mode == mode:
            return
        if mode == "pdf":
            self._saved_board_bg = (QColor(self.canvas.bg_color), self.canvas.bg_pattern)
            self.canvas.mode = "pdf"
            self.canvas.bg_color = QColor("#F8F7F4")
            self.canvas.bg_pattern = "none"
        else:
            self.canvas.mode = "board"
            bg, pat = self._saved_board_bg
            self.canvas.bg_color = QColor(bg)
            self.canvas.bg_pattern = pat
        self._style_mode_buttons()
        if self.bg_popover.isVisible():
            self.bg_popover.refresh(self.theme)
        self.canvas.update()
        self._relayout()

    def _sync_pdf_scrollbar(self) -> None:
        if not hasattr(self, "pdf_scrollbar"):
            return
        active = (self.canvas.mode == "pdf" and bool(self.canvas.page_offsets)) or self.canvas.is_paged_mode()
        if not active or self.zen_mode:
            self.pdf_scrollbar.hide()
            return
        cur, max_val, page_step = self.canvas.pdf_scroll_range()
        if max_val <= 0:
            self.pdf_scrollbar.hide()
            return
        self._syncing_scrollbar = True
        self.pdf_scrollbar.setRange(0, max_val)
        self.pdf_scrollbar.setPageStep(page_step)
        self.pdf_scrollbar.setValue(cur)
        self._syncing_scrollbar = False
        self.pdf_scrollbar.show()
        self.pdf_scrollbar.raise_()

    def _on_pdf_scrollbar_moved(self, value: int) -> None:
        if self._syncing_scrollbar or (self.canvas.mode != "pdf" and not self.canvas.is_paged_mode()):
            return
        self.canvas.set_pdf_scroll_value(value)

    def _on_pdf_pages_changed(self, current_idx: int, total: int) -> None:
        if total <= 0:
            self.page_lbl.setText("No PDF")
        else:
            self.page_lbl.setText(f"Page {current_idx + 1} / {total}")
        self.pdf_bar.adjustSize()

    def _start_pdf_import(self, pdf_path: str) -> None:
        if self._pdf_worker is not None and self._pdf_worker.isRunning():
            return
        if self.canvas.mode != "pdf":
            self._set_mode("pdf")
        self._pdf_y_cursor = self.canvas.begin_pdf_import()
        self._pdf_first_page = True
        self.import_pdf_btn.setEnabled(False)
        self.cancel_pdf_btn.show()
        self.page_lbl.setText("Starting PDF…")
        self.pdf_bar.adjustSize()

        worker = PdfImportWorker(pdf_path, dpi=120, max_width=1400, parent=self)
        worker.pageReady.connect(self._on_pdf_page_ready)
        worker.progress.connect(self._on_pdf_progress)
        worker.finishedOk.connect(self._on_pdf_finished)
        worker.failed.connect(self._on_pdf_failed)
        self._pdf_worker = worker
        worker.start()

    def _on_pdf_page_ready(self, _page_num: int, w: int, h: int, b64: str) -> None:
        self._pdf_y_cursor = self.canvas.append_pdf_page_b64(w, h, b64, self._pdf_y_cursor, jump_if_first=self._pdf_first_page)
        self._pdf_first_page = False

    def _on_pdf_progress(self, done: int, total: int) -> None:
        self.page_lbl.setText(f"Loading {done}/{total}…")
        self.pdf_bar.adjustSize()

    def _on_pdf_finished(self, imported: int) -> None:
        self.import_pdf_btn.setEnabled(True)
        self.cancel_pdf_btn.hide()
        self._pdf_worker = None
        self._on_pdf_pages_changed(self.canvas.current_page_idx, len(self.canvas.page_offsets))

    def _on_pdf_failed(self, msg: str) -> None:
        self.import_pdf_btn.setEnabled(True)
        self.cancel_pdf_btn.hide()
        self._pdf_worker = None
        self.page_lbl.setText("PDF Error")
        self.page_lbl.setToolTip(msg)
        self.pdf_bar.adjustSize()

    def _cancel_pdf_import(self) -> None:
        if self._pdf_worker is not None and self._pdf_worker.isRunning():
            self._pdf_worker.cancel()

    def _import_pdf(self) -> None:
        path, _ = QFileDialog.getOpenFileName(self, "Import PDF for Annotation", "", "PDF Files (*.pdf)")
        if not path:
            return
        self._start_pdf_import(path)

    def _load_board_path(self, path: str) -> None:
        try:
            data = load_slate_file(path)
            self.canvas.load_dict(data)
            self._style_mode_buttons()
            self._relayout()
            self.current_file = Path(path)
            self.setWindowTitle(f"{self.current_file.name} — Slate")
        except Exception:
            pass

    def _open_board(self) -> None:
        path, _ = QFileDialog.getOpenFileName(self, "Open Slate Board", "", "Slate Board (*.slate *.json)")
        if path:
            self._load_board_path(path)

    def _save_board(self) -> None:
        path = str(self.current_file) if self.current_file else ""
        if not path:
            path, _ = QFileDialog.getSaveFileName(self, "Save Slate Board", "board.slate", "Slate Board (*.slate)")
        if not path:
            return
        if not path.endswith(".slate"):
            path += ".slate"
        save_slate_file(path, self.canvas.to_dict())
        self.current_file = Path(path)
        self.setWindowTitle(f"{self.current_file.name} — Slate")

    def _export_png(self) -> None:
        path, _ = QFileDialog.getSaveFileName(self, "Export PNG", "whiteboard.png", "PNG Image (*.png)")
        if path:
            self.canvas.render_to_image().save(path, "PNG")

    def _export_svg(self) -> None:
        path, _ = QFileDialog.getSaveFileName(self, "Export SVG", "whiteboard.svg", "SVG Image (*.svg)")
        if path:
            Path(path).write_text(export_to_svg(self.canvas.items, self.canvas.bg_color.name()))

    def _import_image(self) -> None:
        path, _ = QFileDialog.getOpenFileName(self, "Insert Image", "", "Images (*.png *.jpg *.jpeg *.webp *.svg *.bmp)")
        if path:
            pm = QPixmap(path)
            if not pm.isNull():
                self.canvas.insert_pixmap(pm)

    def _bind_shortcuts(self) -> None:
        bindings: list[tuple[str, Callable]] = [
            ("S", lambda: self._select_tool("select", False)),
            ("V", lambda: self._select_tool("select", False)),
            ("M", lambda: self._select_tool("pan", False)),
            ("P", lambda: self._select_tool("pen", False)),
            ("H", lambda: self._select_tool("highlighter", False)),
            ("K", lambda: self._select_tool("laser", False)),
            ("E", lambda: self._select_tool("eraser", False)),
            ("R", lambda: self._select_tool("rect", False)),
            ("O", lambda: self._select_tool("ellipse", False)),
            ("D", lambda: self._select_tool("diamond", False)),
            ("L", lambda: self._select_tool("line", False)),
            ("A", lambda: self._select_tool("arrow", False)),
            ("N", lambda: self._select_tool("note", False)),
            ("T", lambda: self._select_tool("text", False)),
            ("I", self._import_image),
            ("Alt+Z", lambda: self.set_zen_mode(not self.zen_mode)),
            ("F11", self._toggle_fullscreen),
            ("Escape", lambda: (self._close_drawer(), self.bg_popover.hide())),
            ("Ctrl+Z", self.canvas.undo),
            ("Ctrl+Shift+Z", self.canvas.redo),
            ("Ctrl+Y", self.canvas.redo),
            ("Ctrl+C", self.canvas.copy_selected),
            ("Ctrl+V", self.canvas.paste_clipboard),
            ("Ctrl+D", self.canvas.duplicate_selected),
            ("Ctrl+S", self._save_board),
            ("Ctrl+O", self._open_board),
            ("Ctrl+N", self._new_board),
            ("Ctrl+E", self._export_pdf),
            ("]", self.canvas.bring_forward),
            ("[", self.canvas.send_backward),
        ]
        for key, fn in bindings:
            sc = QShortcut(QKeySequence(key), self)
            sc.activated.connect(fn)
        # Quick color shortcuts 1-8
        for i in range(8):
            sc = QShortcut(QKeySequence(str(i + 1)), self)
            sc.activated.connect(lambda idx=i: self._quick_color(idx))

    def _quick_color(self, idx: int) -> None:
        if self.canvas.tool == "highlighter":
            swatches = self._hl_swatches()
            if 0 <= idx < len(swatches):
                self.canvas.highlighter_color = swatches[idx]
                if self.drawer_open:
                    self._refresh_drawer_checks()
            return
        swatches = self._pen_swatches()
        if 0 <= idx < len(swatches):
            self.canvas.stroke_color = swatches[idx]
            if self.drawer_open:
                self._refresh_drawer_checks()

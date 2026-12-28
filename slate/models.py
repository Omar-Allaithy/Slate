"""Vector data models, serialization, and SVG export for Slate Whiteboard."""

from __future__ import annotations

import base64
import copy
import gzip
import json
import math
import os
import uuid
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

from PyQt6.QtCore import QBuffer, QIODevice, QPointF, QRectF
from PyQt6.QtGui import QImage, QPixmap


def new_id() -> str:
    return uuid.uuid4().hex[:12]


@dataclass
class StrokeItem:
    id: str = field(default_factory=new_id)
    kind: str = "stroke"
    points: list[tuple[float, float, float]] = field(default_factory=list)  # x, y, pressure
    color: str = "#F8FAFC"
    width: float = 3.5
    opacity: float = 1.0
    style: str = "solid"  # solid, dashed, dotted
    pen_type: str = "pen"  # pen, marker, highlighter, rainbow

    def bounding_rect(self) -> QRectF:
        if not self.points:
            return QRectF()
        xs = [pt[0] for pt in self.points]
        ys = [pt[1] for pt in self.points]
        pad = max(6.0, self.width * 1.2)
        return QRectF(min(xs) - pad, min(ys) - pad, max(xs) - min(xs) + 2 * pad, max(ys) - min(ys) + 2 * pad)

    def translate(self, dx: float, dy: float) -> None:
        self.points = [(x + dx, y + dy, pr) for x, y, pr in self.points]

    def to_dict(self) -> dict[str, Any]:
        return {
            "id": self.id,
            "kind": self.kind,
            "points": self.points,
            "color": self.color,
            "width": self.width,
            "opacity": self.opacity,
            "style": self.style,
            "pen_type": self.pen_type,
        }

    @staticmethod
    def from_dict(d: dict[str, Any]) -> StrokeItem:
        return StrokeItem(
            id=d.get("id", new_id()),
            points=[(float(p[0]), float(p[1]), float(p[2]) if len(p) > 2 else 0.7) for p in d.get("points", [])],
            color=d.get("color", "#F8FAFC"),
            width=float(d.get("width", 3.5)),
            opacity=float(d.get("opacity", 1.0)),
            style=d.get("style", "solid"),
            pen_type=d.get("pen_type", "pen"),
        )


@dataclass
class ShapeItem:
    id: str = field(default_factory=new_id)
    kind: str = "shape"
    shape_type: str = "rect"  # rect, ellipse, diamond, triangle, line, arrow
    x1: float = 0.0
    y1: float = 0.0
    x2: float = 100.0
    y2: float = 100.0
    color: str = "#F8FAFC"
    fill_color: str = ""
    width: float = 3.0
    opacity: float = 1.0
    style: str = "solid"

    def bounding_rect(self) -> QRectF:
        pad = max(8.0, self.width * 1.5)
        left = min(self.x1, self.x2) - pad
        top = min(self.y1, self.y2) - pad
        return QRectF(left, top, abs(self.x2 - self.x1) + 2 * pad, abs(self.y2 - self.y1) + 2 * pad)

    def translate(self, dx: float, dy: float) -> None:
        self.x1 += dx
        self.y1 += dy
        self.x2 += dx
        self.y2 += dy

    def to_dict(self) -> dict[str, Any]:
        return self.__dict__.copy()

    @staticmethod
    def from_dict(d: dict[str, Any]) -> ShapeItem:
        return ShapeItem(
            id=d.get("id", new_id()),
            shape_type=d.get("shape_type", "rect"),
            x1=float(d.get("x1", 0)),
            y1=float(d.get("y1", 0)),
            x2=float(d.get("x2", 100)),
            y2=float(d.get("y2", 100)),
            color=d.get("color", "#F8FAFC"),
            fill_color=d.get("fill_color", ""),
            width=float(d.get("width", 3.0)),
            opacity=float(d.get("opacity", 1.0)),
            style=d.get("style", "solid"),
        )


@dataclass
class StickyNoteItem:
    id: str = field(default_factory=new_id)
    kind: str = "note"
    x: float = 0.0
    y: float = 0.0
    w: float = 210.0
    h: float = 190.0
    text: str = ""
    bg_color: str = "#FEF08A"
    text_color: str = "#713F12"
    font_size: int = 15

    def bounding_rect(self) -> QRectF:
        return QRectF(self.x, self.y, self.w, self.h)

    def translate(self, dx: float, dy: float) -> None:
        self.x += dx
        self.y += dy

    def to_dict(self) -> dict[str, Any]:
        return self.__dict__.copy()

    @staticmethod
    def from_dict(d: dict[str, Any]) -> StickyNoteItem:
        return StickyNoteItem(
            id=d.get("id", new_id()),
            x=float(d.get("x", 0)),
            y=float(d.get("y", 0)),
            w=float(d.get("w", 210)),
            h=float(d.get("h", 190)),
            text=d.get("text", ""),
            bg_color=d.get("bg_color", "#FEF08A"),
            text_color=d.get("text_color", "#713F12"),
            font_size=int(d.get("font_size", 15)),
        )


@dataclass
class TextItem:
    id: str = field(default_factory=new_id)
    kind: str = "text"
    x: float = 0.0
    y: float = 0.0
    text: str = ""
    color: str = "#F8FAFC"
    font_size: int = 22
    bold: bool = False

    def bounding_rect(self) -> QRectF:
        lines = self.text.split("\n") if self.text else [" "]
        max_len = max((len(line) for line in lines), default=1)
        w = max(60.0, max_len * self.font_size * 0.62 + 16)
        h = max(36.0, len(lines) * self.font_size * 1.42 + 12)
        return QRectF(self.x, self.y, w, h)

    def translate(self, dx: float, dy: float) -> None:
        self.x += dx
        self.y += dy

    def to_dict(self) -> dict[str, Any]:
        return self.__dict__.copy()

    @staticmethod
    def from_dict(d: dict[str, Any]) -> TextItem:
        return TextItem(
            id=d.get("id", new_id()),
            x=float(d.get("x", 0)),
            y=float(d.get("y", 0)),
            text=d.get("text", ""),
            color=d.get("color", "#F8FAFC"),
            font_size=int(d.get("font_size", 22)),
            bold=bool(d.get("bold", False)),
        )


@dataclass
class ImageItem:
    id: str = field(default_factory=new_id)
    kind: str = "image"
    x: float = 0.0
    y: float = 0.0
    w: float = 320.0
    h: float = 240.0
    opacity: float = 1.0
    data_b64: str = ""
    _pixmap_cache: QPixmap | None = field(default=None, repr=False, compare=False)

    def pixmap(self) -> QPixmap:
        if self._pixmap_cache is None and self.data_b64:
            raw = base64.b64decode(self.data_b64)
            pm = QPixmap()
            pm.loadFromData(raw)
            self._pixmap_cache = pm
        return self._pixmap_cache if self._pixmap_cache is not None else QPixmap()

    @staticmethod
    def from_pixmap(pm: QPixmap, pos: QPointF) -> ImageItem:
        buf = QBuffer()
        buf.open(QIODevice.OpenModeFlag.WriteOnly)
        pm.save(buf, "PNG")
        b64 = base64.b64encode(bytes(buf.data())).decode("ascii")
        w, h = float(pm.width()), float(pm.height())
        max_dim = 640.0
        if max(w, h) > max_dim:
            scale = max_dim / max(w, h)
            w *= scale
            h *= scale
        return ImageItem(x=pos.x() - w / 2, y=pos.y() - h / 2, w=w, h=h, data_b64=b64, _pixmap_cache=pm)

    def bounding_rect(self) -> QRectF:
        return QRectF(self.x, self.y, self.w, self.h)

    def translate(self, dx: float, dy: float) -> None:
        self.x += dx
        self.y += dy

    def to_dict(self) -> dict[str, Any]:
        return {
            "id": self.id,
            "kind": self.kind,
            "x": self.x,
            "y": self.y,
            "w": self.w,
            "h": self.h,
            "opacity": self.opacity,
            "data_b64": self.data_b64,
        }

    @staticmethod
    def from_dict(d: dict[str, Any]) -> ImageItem:
        return ImageItem(
            id=d.get("id", new_id()),
            x=float(d.get("x", 0)),
            y=float(d.get("y", 0)),
            w=float(d.get("w", 320)),
            h=float(d.get("h", 240)),
            opacity=float(d.get("opacity", 1.0)),
            data_b64=d.get("data_b64", ""),
        )


BoardItem = StrokeItem | ShapeItem | StickyNoteItem | TextItem | ImageItem


def clone_items(items: list[BoardItem]) -> list[BoardItem]:
    out: list[BoardItem] = []
    for item in items:
        if isinstance(item, ImageItem):
            out.append(
                ImageItem(
                    id=item.id,
                    x=item.x,
                    y=item.y,
                    w=item.w,
                    h=item.h,
                    opacity=item.opacity,
                    data_b64=item.data_b64,
                    _pixmap_cache=item._pixmap_cache,
                )
            )
        else:
            out.append(copy.deepcopy(item))
    return out


def item_from_dict(d: dict[str, Any]) -> BoardItem | None:
    if not isinstance(d, dict):
        return None
    kind = d.get("kind")
    try:
        if kind == "stroke":
            return StrokeItem.from_dict(d)
        if kind == "shape":
            return ShapeItem.from_dict(d)
        if kind == "note":
            return StickyNoteItem.from_dict(d)
        if kind == "text":
            return TextItem.from_dict(d)
        if kind == "image":
            return ImageItem.from_dict(d)
    except Exception:
        return None
    return None


SLATE_FORMAT_ID = "slate-whiteboard"
SLATE_SCHEMA_VERSION = 2


def save_slate_file(path: str | Path, payload: dict[str, Any]) -> None:
    """Atomically write a portable, lossless, gzip-compressed .slate archive."""
    target = Path(path)
    envelope = {
        "format": SLATE_FORMAT_ID,
        "schema_version": SLATE_SCHEMA_VERSION,
        **payload,
    }
    raw = json.dumps(envelope, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    tmp = target.with_suffix(target.suffix + ".tmp")
    with gzip.open(tmp, "wb", compresslevel=6) as f:
        f.write(raw)
    os.replace(tmp, target)


def load_slate_file(path: str | Path) -> dict[str, Any]:
    """Load both gzip-compressed .slate v2 and legacy plain JSON .slate v1 files."""
    raw_bytes = Path(path).read_bytes()
    if raw_bytes[:2] == b"\x1f\x8b":
        raw_bytes = gzip.decompress(raw_bytes)
    data = json.loads(raw_bytes.decode("utf-8"))
    if not isinstance(data, dict):
        raise ValueError("Invalid .slate file: root must be a JSON object")
    return data


def export_to_svg(items: list[BoardItem], bg_color: str) -> str:
    if not items:
        return f'<svg xmlns="http://www.w3.org/2000/svg" width="800" height="600"><rect width="100%" height="100%" fill="{bg_color}"/></svg>'
    rect = items[0].bounding_rect()
    for it in items[1:]:
        rect = rect.united(it.bounding_rect())
    rect = rect.adjusted(-40, -40, 40, 40)
    ox, oy = rect.left(), rect.top()
    w, h = max(1.0, rect.width()), max(1.0, rect.height())
    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w:.1f}" height="{h:.1f}" viewBox="0 0 {w:.1f} {h:.1f}">',
        f'  <rect width="100%" height="100%" fill="{bg_color}"/>',
    ]
    for it in items:
        if isinstance(it, StrokeItem) and len(it.points) >= 2:
            d_cmds = [f"M {it.points[0][0] - ox:.1f} {it.points[0][1] - oy:.1f}"]
            for x, y, _ in it.points[1:]:
                d_cmds.append(f"L {x - ox:.1f} {y - oy:.1f}")
            dash = ' stroke-dasharray="10,8"' if it.style == "dashed" else (' stroke-dasharray="2,8"' if it.style == "dotted" else "")
            parts.append(
                f'  <path d="{" ".join(d_cmds)}" fill="none" stroke="{it.color}" stroke-width="{it.width:.1f}" '
                f'stroke-linecap="round" stroke-linejoin="round" opacity="{it.opacity:.2f}"{dash}/>'
            )
        elif isinstance(it, ShapeItem):
            x1, y1, x2, y2 = it.x1 - ox, it.y1 - oy, it.x2 - ox, it.y2 - oy
            fill = it.fill_color if it.fill_color else "none"
            dash = ' stroke-dasharray="10,8"' if it.style == "dashed" else (' stroke-dasharray="2,8"' if it.style == "dotted" else "")
            if it.shape_type == "rect":
                parts.append(
                    f'  <rect x="{min(x1,x2):.1f}" y="{min(y1,y2):.1f}" width="{abs(x2-x1):.1f}" height="{abs(y2-y1):.1f}" '
                    f'rx="8" fill="{fill}" stroke="{it.color}" stroke-width="{it.width:.1f}" opacity="{it.opacity:.2f}"{dash}/>'
                )
            elif it.shape_type == "ellipse":
                parts.append(
                    f'  <ellipse cx="{(x1+x2)/2:.1f}" cy="{(y1+y2)/2:.1f}" rx="{abs(x2-x1)/2:.1f}" ry="{abs(y2-y1)/2:.1f}" '
                    f'fill="{fill}" stroke="{it.color}" stroke-width="{it.width:.1f}" opacity="{it.opacity:.2f}"{dash}/>'
                )
            elif it.shape_type in ("line", "arrow"):
                parts.append(
                    f'  <line x1="{x1:.1f}" y1="{y1:.1f}" x2="{x2:.1f}" y2="{y2:.1f}" stroke="{it.color}" '
                    f'stroke-width="{it.width:.1f}" stroke-linecap="round" opacity="{it.opacity:.2f}"{dash}/>'
                )
                if it.shape_type == "arrow":
                    angle = math.atan2(y2 - y1, x2 - x1)
                    head = max(10.0, it.width * 3.5)
                    ax1, ay1 = x2 - head * math.cos(angle - 0.45), y2 - head * math.sin(angle - 0.45)
                    ax2, ay2 = x2 - head * math.cos(angle + 0.45), y2 - head * math.sin(angle + 0.45)
                    parts.append(
                        f'  <polyline points="{ax1:.1f},{ay1:.1f} {x2:.1f},{y2:.1f} {ax2:.1f},{ay2:.1f}" fill="none" '
                        f'stroke="{it.color}" stroke-width="{it.width:.1f}" stroke-linecap="round" stroke-linejoin="round" opacity="{it.opacity:.2f}"/>'
                    )
            elif it.shape_type == "diamond":
                mx, my = (x1 + x2) / 2, (y1 + y2) / 2
                parts.append(
                    f'  <polygon points="{mx:.1f},{min(y1,y2):.1f} {max(x1,x2):.1f},{my:.1f} {mx:.1f},{max(y1,y2):.1f} {min(x1,x2):.1f},{my:.1f}" '
                    f'fill="{fill}" stroke="{it.color}" stroke-width="{it.width:.1f}" opacity="{it.opacity:.2f}"{dash}/>'
                )
            elif it.shape_type == "triangle":
                mx = (x1 + x2) / 2
                parts.append(
                    f'  <polygon points="{mx:.1f},{min(y1,y2):.1f} {max(x1,x2):.1f},{max(y1,y2):.1f} {min(x1,x2):.1f},{max(y1,y2):.1f}" '
                    f'fill="{fill}" stroke="{it.color}" stroke-width="{it.width:.1f}" opacity="{it.opacity:.2f}"{dash}/>'
                )
        elif isinstance(it, StickyNoteItem):
            esc = it.text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
            parts.append(
                f'  <rect x="{it.x - ox:.1f}" y="{it.y - oy:.1f}" width="{it.w:.1f}" height="{it.h:.1f}" rx="10" fill="{it.bg_color}"/>'
            )
            parts.append(
                f'  <text x="{it.x - ox + 16:.1f}" y="{it.y - oy + 32:.1f}" fill="{it.text_color}" font-size="{it.font_size}">{esc}</text>'
            )
        elif isinstance(it, TextItem):
            esc = it.text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
            weight = "bold" if it.bold else "normal"
            parts.append(
                f'  <text x="{it.x - ox:.1f}" y="{it.y - oy + it.font_size:.1f}" fill="{it.color}" '
                f'font-size="{it.font_size}" font-weight="{weight}">{esc}</text>'
            )
        elif isinstance(it, ImageItem) and it.data_b64:
            parts.append(
                f'  <image x="{it.x - ox:.1f}" y="{it.y - oy:.1f}" width="{it.w:.1f}" height="{it.h:.1f}" '
                f'opacity="{it.opacity:.2f}" href="data:image/png;base64,{it.data_b64}"/>'
            )
    parts.append("</svg>")
    return "\n".join(parts)

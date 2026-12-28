"""Design tokens and custom painting helpers for Slate Whiteboard."""

from dataclasses import dataclass, replace
from PyQt6.QtCore import QPointF, QRectF, Qt
from PyQt6.QtGui import QColor, QPainter, QPainterPath, QPen


ACCENT_PRESETS = [
    ("Ocean", "#3B82F6"),
    ("Emerald", "#10B981"),
    ("Amber", "#F59E0B"),
    ("Rose", "#F43F5E"),
    ("Cyan", "#06B6D4"),
    ("Graphite", "#64748B"),
]


def with_accent(theme: ThemePalette, accent_hex: str) -> ThemePalette:
    col = QColor(accent_hex)
    if not col.isValid():
        return theme
    hover = col.lighter(115) if theme.is_dark else col.darker(110)
    h_bg = QColor(col)
    h_bg.setAlpha(44 if theme.is_dark else 26)
    p_bg = QColor(col)
    p_bg.setAlpha(74 if theme.is_dark else 46)
    return replace(theme, accent=col, accent_hover=hover, hover_bg=h_bg, press_bg=p_bg)


@dataclass(frozen=True)
class ThemePalette:
    is_dark: bool
    card_bg: QColor
    card_border: QColor
    card_highlight: QColor
    shadow_color: QColor
    text: QColor
    text_muted: QColor
    hover_bg: QColor
    press_bg: QColor
    accent: QColor
    accent_hover: QColor
    accent_text: QColor
    separator: QColor
    default_canvas_bg: QColor
    grid_color: QColor


DARK_THEME = ThemePalette(
    is_dark=True,
    card_bg=QColor(26, 28, 36, 240),
    card_border=QColor(255, 255, 255, 28),
    card_highlight=QColor(255, 255, 255, 24),
    shadow_color=QColor(0, 0, 0, 95),
    text=QColor(241, 245, 249),
    text_muted=QColor(148, 163, 184),
    hover_bg=QColor(59, 130, 246, 40),
    press_bg=QColor(59, 130, 246, 70),
    accent=QColor(59, 130, 246),       # Ocean Blue-500 (no purple)
    accent_hover=QColor(96, 165, 250),
    accent_text=QColor(255, 255, 255),
    separator=QColor(255, 255, 255, 32),
    default_canvas_bg=QColor(18, 20, 26),
    grid_color=QColor(255, 255, 255, 28),
)

LIGHT_THEME = ThemePalette(
    is_dark=False,
    card_bg=QColor(255, 255, 255, 246),
    card_border=QColor(15, 23, 42, 26),
    card_highlight=QColor(255, 255, 255, 230),
    shadow_color=QColor(15, 23, 42, 28),
    text=QColor(15, 23, 42),
    text_muted=QColor(100, 116, 139),
    hover_bg=QColor(37, 99, 235, 24),
    press_bg=QColor(37, 99, 235, 44),
    accent=QColor(37, 99, 235),        # Ocean Blue-600 (no purple)
    accent_hover=QColor(59, 130, 246),
    accent_text=QColor(255, 255, 255),
    separator=QColor(15, 23, 42, 28),
    default_canvas_bg=QColor(248, 250, 252),
    grid_color=QColor(15, 23, 42, 28),
)

PEN_SWATCHES_DARK = [
    "#F8FAFC", "#F43F5E", "#FB923C", "#FACC15", "#4ADE80", "#38BDF8", "#A78BFA", "#F472B6"
]

PEN_SWATCHES_LIGHT = [
    "#0F172A", "#E11D48", "#EA580C", "#CA8A04", "#16A34A", "#0284C7", "#7C3AED", "#DB2777"
]

HIGHLIGHTER_SWATCHES = [
    "#FDE047", "#86EFAC", "#7DD3FC", "#F9A8D4", "#FDBA74", "#C4B5FD"
]

STICKY_COLORS = [
    ("#FEF08A", "#713F12"),  # Yellow
    ("#BBF7D0", "#14532D"),  # Mint
    ("#BAE6FD", "#0C4A6E"),  # Sky
    ("#FBCFE8", "#831843"),  # Pink
    ("#DDD6FE", "#4C1D95"),  # Lavender
    ("#FED7AA", "#7C2D12"),  # Peach
]

BG_PRESETS_LIGHT = [
    ("White", "#FFFFFF"),
    ("Paper", "#F8F7F4"),
    ("Slate", "#F1F5F9"),
    ("Mint", "#ECFDF5"),
    ("Sky", "#F0F9FF"),
    ("Cream", "#FEFCE8"),
]

BG_PRESETS_DARK = [
    ("Obsidian", "#12141A"),
    ("Charcoal", "#1E2028"),
    ("Midnight", "#0F172A"),
    ("Deep Slate", "#1A2234"),
    ("Forest", "#111D18"),
    ("OLED", "#000000"),
]

BACKGROUND_PATTERNS = [
    ("none", "Plain"),
    ("dots", "Dots"),
    ("grid", "Graph"),
    ("wide_grid", "Wide"),
    ("ruled", "Ruled"),
    ("isometric", "Isometric"),
    ("hybrid", "Blueprint"),
]

# Rnote-style document layout modes
LAYOUT_MODES = [
    ("infinite", "Infinite Canvas", "Expand freely in every direction"),
    ("continuous", "Continuous Pages", "Auto-adds a new page as you write down"),
    ("fixed", "Fixed Pages", "Structured book/homework pages"),
]

# Standard page sizes in world pixels (96 DPI equivalent scaled nicely)
PAGE_SIZES = [
    ("A4", "A4", (794.0, 1123.0)),
    ("A3", "A3", (1123.0, 1587.0)),
    ("A5", "A5", (559.0, 794.0)),
    ("Letter", "US Letter", (816.0, 1056.0)),
    ("Legal", "US Legal", (816.0, 1344.0)),
    ("16:9", "16:9 Slide", (1280.0, 720.0)),
    ("4:3", "4:3 Slide", (1024.0, 768.0)),
]

PAGE_GAP = 44.0


def page_dimensions(size_key: str, orientation: str = "portrait") -> tuple[float, float]:
    base = (794.0, 1123.0)
    for key, _, dims in PAGE_SIZES:
        if key == size_key:
            base = dims
            break
    w, h = base
    if orientation == "landscape":
        return (max(w, h), min(w, h))
    return (min(w, h), max(w, h))


def draw_floating_card(p: QPainter, rect: QRectF, theme: ThemePalette, radius: float = 16.0) -> None:
    """Paint a crisp frosted elevated pill with layered soft shadows."""
    p.save()
    p.setRenderHint(QPainter.RenderHint.Antialiasing)

    # Soft multi-layer ambient shadow
    for i in range(3):
        inset = i * 0.9 + 0.5
        s_color = QColor(theme.shadow_color)
        s_color.setAlpha(int(theme.shadow_color.alpha() * (0.28 + i * 0.25)))
        p.setPen(QPen(s_color, 1.0))
        p.setBrush(Qt.BrushStyle.NoBrush)
        p.drawRoundedRect(rect.adjusted(inset, inset, -inset, -inset), radius - i * 0.4, radius - i * 0.4)

    card_rect = rect.adjusted(2.5, 2.5, -2.5, -2.5)
    inner_r = max(4.0, radius - 2.0)

    # Main surface fill
    p.setPen(Qt.PenStyle.NoPen)
    p.setBrush(theme.card_bg)
    p.drawRoundedRect(card_rect, inner_r, inner_r)

    # Top specular edge highlight
    clip = QPainterPath()
    clip.addRoundedRect(card_rect, inner_r, inner_r)
    p.setClipPath(clip)
    p.setPen(QPen(theme.card_highlight, 1.0))
    p.drawLine(
        QPointF(card_rect.left() + inner_r, card_rect.top() + 0.7),
        QPointF(card_rect.right() - inner_r, card_rect.top() + 0.7),
    )
    p.setClipping(False)

    # Hairline border
    p.setPen(QPen(theme.card_border, 1.0))
    p.setBrush(Qt.BrushStyle.NoBrush)
    p.drawRoundedRect(card_rect, inner_r, inner_r)
    p.restore()

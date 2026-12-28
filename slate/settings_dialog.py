"""Refined modern Settings dialog for Slate with Document Defaults, Appearance, and Tool Palettes."""

from __future__ import annotations

from PyQt6.QtCore import QRectF, Qt, pyqtSignal
from PyQt6.QtGui import QColor, QConicalGradient, QFont, QPainter, QPen
from PyQt6.QtWidgets import (
    QCheckBox,
    QColorDialog,
    QComboBox,
    QDialog,
    QFormLayout,
    QHBoxLayout,
    QLabel,
    QPushButton,
    QSlider,
    QStackedWidget,
    QVBoxLayout,
    QWidget,
)

from .theme import (
    ACCENT_PRESETS,
    BACKGROUND_PATTERNS,
    BG_PRESETS_DARK,
    BG_PRESETS_LIGHT,
    HIGHLIGHTER_SWATCHES,
    LAYOUT_MODES,
    PAGE_SIZES,
    PEN_SWATCHES_DARK,
    PEN_SWATCHES_LIGHT,
    ThemePalette,
)


class _Swatch(QWidget):
    clicked = pyqtSignal(str)

    def __init__(self, color_hex: str, theme: ThemePalette, is_picker: bool = False, tooltip: str = "", parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.color_hex = color_hex
        self.theme = theme
        self.is_picker = is_picker
        self.checked = False
        self._hovered = False
        self.setFixedSize(28, 28)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setToolTip(tooltip or ("Custom Color" if is_picker else color_hex))

    def enterEvent(self, _) -> None:
        self._hovered = True
        self.update()

    def leaveEvent(self, _) -> None:
        self._hovered = False
        self.update()

    def mouseReleaseEvent(self, e) -> None:
        if e.button() == Qt.MouseButton.LeftButton and self.rect().contains(e.position().toPoint()):
            if self.is_picker:
                c = QColorDialog.getColor(QColor(self.color_hex or "#3B82F6"), self, "Pick Color")
                if c.isValid():
                    self.color_hex = c.name().upper()
                    self.setToolTip(self.color_hex)
                    self.clicked.emit(self.color_hex)
                    self.update()
            else:
                self.clicked.emit(self.color_hex)

    def paintEvent(self, _) -> None:
        p = QPainter(self)
        p.setRenderHint(QPainter.RenderHint.Antialiasing)
        cf = QRectF(self.rect()).center()
        if self.is_picker:
            grad = QConicalGradient(cf, 90)
            for t, hx in [(0, "#F43F5E"), (0.2, "#F59E0B"), (0.4, "#22C55E"), (0.6, "#06B6D4"), (0.8, "#3B82F6"), (1, "#F43F5E")]:
                grad.setColorAt(t, QColor(hx))
            p.setPen(QPen(grad, 2.3))
            p.setBrush(Qt.BrushStyle.NoBrush)
            p.drawEllipse(cf, 11.0, 11.0)
            p.setPen(QPen(self.theme.card_border, 1.0))
            p.setBrush(QColor(self.color_hex or "#FFFFFF"))
            p.drawEllipse(cf, 6.5, 6.5)
            return
        if self.checked:
            p.setPen(QPen(self.theme.accent, 2.2))
            p.setBrush(Qt.BrushStyle.NoBrush)
            p.drawEllipse(cf, 12.0, 12.0)
        elif self._hovered:
            p.setPen(QPen(self.theme.text_muted, 1.4))
            p.setBrush(Qt.BrushStyle.NoBrush)
            p.drawEllipse(cf, 11.5, 11.5)
        p.setPen(QPen(self.theme.card_border, 1.0))
        p.setBrush(QColor(self.color_hex))
        p.drawEllipse(cf, 8.6 if not self._hovered else 9.2, 8.6 if not self._hovered else 9.2)


class SlateSettingsDialog(QDialog):
    """Polished sidebar-tabbed Settings dialog for Slate."""

    def __init__(self, prefs: dict, theme: ThemePalette, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.setWindowTitle("Slate Settings")
        self.setFixedSize(640, 500)
        self.theme = theme
        self.prefs = prefs.copy()
        self._apply_dialog_style()

        outer = QHBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.setSpacing(0)

        # Left Navigation Sidebar
        sidebar = QWidget()
        sidebar.setFixedWidth(170)
        sb_bg = "#13151C" if theme.is_dark else "#EEF1F6"
        border_c = "rgba(255,255,255,0.09)" if theme.is_dark else "rgba(15,23,42,0.10)"
        sidebar.setStyleSheet(f"QWidget {{ background: {sb_bg}; border-right: 1px solid {border_c}; }}")
        sb_lay = QVBoxLayout(sidebar)
        sb_lay.setContentsMargins(14, 20, 14, 16)
        sb_lay.setSpacing(6)

        brand = QLabel("Settings")
        bf = brand.font()
        bf.setPointSize(13)
        bf.setBold(True)
        brand.setFont(bf)
        brand.setStyleSheet(f"color: {theme.text.name()}; border: none; padding: 2px 6px 10px 6px;")
        sb_lay.addWidget(brand)

        self._nav_btns: list[QPushButton] = []
        for idx, label in enumerate(["Document", "Appearance", "Tool Palettes"]):
            btn = QPushButton(label)
            btn.setCursor(Qt.CursorShape.PointingHandCursor)
            btn.clicked.connect(lambda _, i=idx: self._switch_tab(i))
            self._nav_btns.append(btn)
            sb_lay.addWidget(btn)
        sb_lay.addStretch()

        outer.addWidget(sidebar)

        # Right Content Area
        right = QWidget()
        right_lay = QVBoxLayout(right)
        right_lay.setContentsMargins(26, 22, 26, 18)
        right_lay.setSpacing(14)

        self.stack = QStackedWidget()
        self.stack.addWidget(self._build_document_tab())
        self.stack.addWidget(self._build_appearance_tab())
        self.stack.addWidget(self._build_tools_tab())
        right_lay.addWidget(self.stack, 1)

        # Footer buttons
        footer = QHBoxLayout()
        footer.addStretch()
        cancel = QPushButton("Cancel")
        cancel.setCursor(Qt.CursorShape.PointingHandCursor)
        cancel.setObjectName("ghostBtn")
        cancel.clicked.connect(self.reject)
        apply_btn = QPushButton("Apply")
        apply_btn.setDefault(True)
        apply_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        apply_btn.setObjectName("primaryBtn")
        apply_btn.clicked.connect(self._accept)
        footer.addWidget(cancel)
        footer.addWidget(apply_btn)
        right_lay.addLayout(footer)

        outer.addWidget(right, 1)
        self._switch_tab(0)

    def _apply_dialog_style(self) -> None:
        t = self.theme
        bg = "#191C24" if t.is_dark else "#FFFFFF"
        inp_bg = "#232734" if t.is_dark else "#F4F6FA"
        bd = "rgba(255,255,255,0.12)" if t.is_dark else "rgba(15,23,42,0.14)"
        ac = t.accent.name()
        self.setStyleSheet(
            f"QDialog {{ background: {bg}; color: {t.text.name()}; }}"
            f"QLabel {{ color: {t.text.name()}; background: transparent; border: none; }}"
            f"QComboBox {{ background: {inp_bg}; color: {t.text.name()}; border: 1px solid {bd}; "
            f"border-radius: 8px; padding: 6px 10px; min-height: 20px; }}"
            f"QComboBox::drop-down {{ border: none; width: 20px; }}"
            f"QComboBox QAbstractItemView {{ background: {inp_bg}; color: {t.text.name()}; border: 1px solid {bd}; "
            f"selection-background-color: {ac}; selection-color: #FFFFFF; }}"
            f"QCheckBox {{ color: {t.text.name()}; spacing: 8px; background: transparent; }}"
            f"QSlider::groove:horizontal {{ height: 5px; background: {bd}; border-radius: 2px; }}"
            f"QSlider::sub-page:horizontal {{ background: {ac}; border-radius: 2px; }}"
            f"QSlider::handle:horizontal {{ width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; "
            f"background: #FFFFFF; border: 2px solid {ac}; }}"
            f"QPushButton#primaryBtn {{ background: {ac}; color: #FFFFFF; border: none; border-radius: 8px; "
            f"padding: 7px 20px; font-weight: 600; }}"
            f"QPushButton#ghostBtn {{ background: transparent; color: {t.text_muted.name()}; border: 1px solid {bd}; "
            f"border-radius: 8px; padding: 7px 16px; }}"
        )

    def _switch_tab(self, idx: int) -> None:
        self.stack.setCurrentIndex(idx)
        ac = self.theme.accent.name()
        for i, btn in enumerate(self._nav_btns):
            if i == idx:
                btn.setStyleSheet(
                    f"QPushButton {{ text-align: left; background: {ac}; color: #FFFFFF; "
                    f"border: none; border-radius: 8px; padding: 8px 12px; font-weight: 600; font-size: 12px; }}"
                )
            else:
                btn.setStyleSheet(
                    f"QPushButton {{ text-align: left; background: transparent; color: {self.theme.text_muted.name()}; "
                    f"border: none; border-radius: 8px; padding: 8px 12px; font-size: 12px; }}"
                )

    def _section_title(self, text: str, subtitle: str = "") -> QWidget:
        w = QWidget()
        lay = QVBoxLayout(w)
        lay.setContentsMargins(0, 0, 0, 6)
        lay.setSpacing(2)
        t = QLabel(text)
        f = t.font()
        f.setPointSize(13)
        f.setBold(True)
        t.setFont(f)
        lay.addWidget(t)
        if subtitle:
            s = QLabel(subtitle)
            s.setStyleSheet(f"color: {self.theme.text_muted.name()}; font-size: 11px;")
            lay.addWidget(s)
        return w

    def _build_document_tab(self) -> QWidget:
        w = QWidget()
        lay = QVBoxLayout(w)
        lay.setContentsMargins(0, 0, 0, 0)
        lay.setSpacing(12)
        lay.addWidget(self._section_title("Document Defaults", "Applied when Slate opens a new board."))

        form = QFormLayout()
        form.setSpacing(11)
        form.setLabelAlignment(Qt.AlignmentFlag.AlignLeft)

        self.default_mode = QComboBox()
        self.default_mode.addItem("Whiteboard Mode", "board")
        self.default_mode.addItem("PDF Annotate Mode", "pdf")
        mi = self.default_mode.findData(self.prefs.get("default_mode", "board"))
        if mi >= 0:
            self.default_mode.setCurrentIndex(mi)
        form.addRow("Startup Mode", self.default_mode)

        self.layout_mode = QComboBox()
        for key, label, _ in LAYOUT_MODES:
            self.layout_mode.addItem(label, key)
        li = self.layout_mode.findData(self.prefs.get("default_layout_mode", "infinite"))
        if li >= 0:
            self.layout_mode.setCurrentIndex(li)
        form.addRow("Canvas Layout", self.layout_mode)

        self.page_size = QComboBox()
        for key, label, _ in PAGE_SIZES:
            self.page_size.addItem(label, key)
        pi = self.page_size.findData(self.prefs.get("default_page_size", "A4"))
        if pi >= 0:
            self.page_size.setCurrentIndex(pi)
        form.addRow("Page Size", self.page_size)

        self.page_orientation = QComboBox()
        self.page_orientation.addItem("Portrait", "portrait")
        self.page_orientation.addItem("Landscape", "landscape")
        oi = self.page_orientation.findData(self.prefs.get("default_page_orientation", "portrait"))
        if oi >= 0:
            self.page_orientation.setCurrentIndex(oi)
        form.addRow("Orientation", self.page_orientation)

        self.bg_pattern = QComboBox()
        for key, label in BACKGROUND_PATTERNS:
            self.bg_pattern.addItem(label, key)
        pati = self.bg_pattern.findData(self.prefs.get("default_bg_pattern", "dots"))
        if pati >= 0:
            self.bg_pattern.setCurrentIndex(pati)
        form.addRow("Default Pattern", self.bg_pattern)

        # Default Background Color swatches
        self.default_bg_hex = self.prefs.get("default_bg_color", "")
        bg_row = QHBoxLayout()
        bg_row.setSpacing(6)
        self._bg_dots: list[_Swatch] = []
        presets = BG_PRESETS_DARK if self.theme.is_dark else BG_PRESETS_LIGHT
        for label, hx in presets:
            d = _Swatch(hx, self.theme, tooltip=label)
            d.checked = (self.default_bg_hex.lower() == hx.lower())
            d.clicked.connect(self._pick_default_bg)
            self._bg_dots.append(d)
            bg_row.addWidget(d)
        self._bg_picker = _Swatch(self.default_bg_hex or self.theme.default_canvas_bg.name(), self.theme, is_picker=True)
        self._bg_picker.clicked.connect(self._pick_default_bg)
        bg_row.addWidget(self._bg_picker)
        bg_row.addStretch()
        bg_wrap = QWidget()
        bg_wrap.setLayout(bg_row)
        form.addRow("Default Paper", bg_wrap)

        self.grid_spacing_lbl = QLabel(f"Grid Spacing ({self.prefs.get('default_grid_spacing', 32)} px)")
        self.grid_spacing = QSlider(Qt.Orientation.Horizontal)
        self.grid_spacing.setRange(16, 80)
        self.grid_spacing.setValue(int(self.prefs.get("default_grid_spacing", 32)))
        self.grid_spacing.valueChanged.connect(lambda v: self.grid_spacing_lbl.setText(f"Grid Spacing ({v} px)"))
        form.addRow(self.grid_spacing_lbl, self.grid_spacing)

        self.grid_opacity_lbl = QLabel(f"Grid Opacity ({int(self.prefs.get('default_grid_opacity', 0.22) * 100)}%)")
        self.grid_opacity = QSlider(Qt.Orientation.Horizontal)
        self.grid_opacity.setRange(5, 80)
        self.grid_opacity.setValue(int(self.prefs.get("default_grid_opacity", 0.22) * 100))
        self.grid_opacity.valueChanged.connect(lambda v: self.grid_opacity_lbl.setText(f"Grid Opacity ({v}%)"))
        form.addRow(self.grid_opacity_lbl, self.grid_opacity)

        self.show_borders = QCheckBox("Show page borders in Fixed / Continuous modes")
        self.show_borders.setChecked(self.prefs.get("default_show_page_borders", True))
        form.addRow("", self.show_borders)

        lay.addLayout(form)
        lay.addStretch()
        return w

    def _build_appearance_tab(self) -> QWidget:
        w = QWidget()
        lay = QVBoxLayout(w)
        lay.setContentsMargins(0, 0, 0, 0)
        lay.setSpacing(12)
        lay.addWidget(self._section_title("Appearance", "Customize theme, accent color, and toolbar placement."))

        form = QFormLayout()
        form.setSpacing(12)
        form.setLabelAlignment(Qt.AlignmentFlag.AlignLeft)

        self.theme_cb = QComboBox()
        self.theme_cb.addItem("Dark", "dark")
        self.theme_cb.addItem("Light", "light")
        ti = self.theme_cb.findData(self.prefs.get("theme", "dark"))
        if ti >= 0:
            self.theme_cb.setCurrentIndex(ti)
        form.addRow("Theme", self.theme_cb)

        self.accent_hex = self.prefs.get("accent_color", "#3B82F6")
        ac_row = QHBoxLayout()
        ac_row.setSpacing(6)
        self._accent_dots: list[_Swatch] = []
        for name, hx in ACCENT_PRESETS:
            d = _Swatch(hx, self.theme, tooltip=name)
            d.checked = (self.accent_hex.lower() == hx.lower())
            d.clicked.connect(self._pick_accent)
            self._accent_dots.append(d)
            ac_row.addWidget(d)
        self._accent_picker = _Swatch(self.accent_hex, self.theme, is_picker=True)
        self._accent_picker.clicked.connect(self._pick_accent)
        ac_row.addWidget(self._accent_picker)
        ac_row.addStretch()
        ac_wrap = QWidget()
        ac_wrap.setLayout(ac_row)
        form.addRow("Accent Color", ac_wrap)

        self.dock_pos = QComboBox()
        for label, key in [("Bottom (Default)", "bottom"), ("Top", "top"), ("Left", "left"), ("Right", "right")]:
            self.dock_pos.addItem(label, key)
        di = self.dock_pos.findData(self.prefs.get("dock_position", "bottom"))
        if di >= 0:
            self.dock_pos.setCurrentIndex(di)
        form.addRow("Toolbar Position", self.dock_pos)

        self.show_undo = QCheckBox("Show Undo / Redo buttons")
        self.show_undo.setChecked(self.prefs.get("show_undo", True))
        form.addRow("", self.show_undo)

        self.show_zoom = QCheckBox("Show Zoom pill")
        self.show_zoom.setChecked(self.prefs.get("show_zoom", True))
        form.addRow("", self.show_zoom)

        self.start_zen = QCheckBox("Start in Zen Mode")
        self.start_zen.setChecked(self.prefs.get("start_zen", False))
        form.addRow("", self.start_zen)

        lay.addLayout(form)
        lay.addStretch()
        return w

    def _build_tools_tab(self) -> QWidget:
        w = QWidget()
        lay = QVBoxLayout(w)
        lay.setContentsMargins(0, 0, 0, 0)
        lay.setSpacing(14)
        lay.addWidget(self._section_title("Tool Palettes", "Click any color dot below to customize the default preset."))

        form = QFormLayout()
        form.setSpacing(14)
        form.setLabelAlignment(Qt.AlignmentFlag.AlignLeft)

        self._pen_key = "pen_swatches_dark" if self.prefs.get("theme", "dark") == "dark" else "pen_swatches_light"
        fallback_pen = PEN_SWATCHES_DARK if self.prefs.get("theme", "dark") == "dark" else PEN_SWATCHES_LIGHT
        self.pen_palette = list(self.prefs.get(self._pen_key, fallback_pen))

        pen_row = QHBoxLayout()
        pen_row.setSpacing(7)
        for idx, hx in enumerate(self.pen_palette):
            d = _Swatch(hx, self.theme, tooltip=f"Pen color {idx + 1} (click to edit)")
            d.clicked.connect(lambda _, i=idx, dot=d: self._edit_swatch(self.pen_palette, i, dot))
            pen_row.addWidget(d)
        pen_row.addStretch()
        pen_wrap = QWidget()
        pen_wrap.setLayout(pen_row)
        form.addRow("Pen Colors", pen_wrap)

        self.hl_palette = list(self.prefs.get("highlighter_swatches", HIGHLIGHTER_SWATCHES))
        hl_row = QHBoxLayout()
        hl_row.setSpacing(7)
        for idx, hx in enumerate(self.hl_palette):
            d = _Swatch(hx, self.theme, tooltip=f"Highlighter color {idx + 1} (click to edit)")
            d.clicked.connect(lambda _, i=idx, dot=d: self._edit_swatch(self.hl_palette, i, dot))
            hl_row.addWidget(d)
        hl_row.addStretch()
        hl_wrap = QWidget()
        hl_wrap.setLayout(hl_row)
        form.addRow("Highlighter", hl_wrap)

        lay.addLayout(form)

        reset_btn = QPushButton("Reset Palettes to Defaults")
        reset_btn.setObjectName("ghostBtn")
        reset_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        reset_btn.clicked.connect(self._reset_palettes)
        lay.addWidget(reset_btn, 0, Qt.AlignmentFlag.AlignLeft)
        lay.addStretch()
        return w

    def _pick_accent(self, hx: str) -> None:
        self.accent_hex = hx
        for d in self._accent_dots:
            d.checked = (d.color_hex.lower() == hx.lower())
            d.update()
        self._accent_picker.color_hex = hx
        self._accent_picker.update()

    def _pick_default_bg(self, hx: str) -> None:
        self.default_bg_hex = hx
        for d in self._bg_dots:
            d.checked = (d.color_hex.lower() == hx.lower())
            d.update()
        self._bg_picker.color_hex = hx
        self._bg_picker.update()

    def _edit_swatch(self, target_list: list[str], idx: int, dot: _Swatch) -> None:
        c = QColorDialog.getColor(QColor(target_list[idx]), self, "Pick Default Color")
        if c.isValid():
            target_list[idx] = c.name().upper()
            dot.color_hex = target_list[idx]
            dot.setToolTip(target_list[idx])
            dot.update()

    def _reset_palettes(self) -> None:
        defaults = PEN_SWATCHES_DARK if self._pen_key == "pen_swatches_dark" else PEN_SWATCHES_LIGHT
        self.pen_palette = list(defaults)
        self.hl_palette = list(HIGHLIGHTER_SWATCHES)
        self.stack.removeWidget(self.stack.widget(2))
        self.stack.addWidget(self._build_tools_tab())
        self.stack.setCurrentIndex(2)

    def _accept(self) -> None:
        # Document defaults
        self.prefs["default_mode"] = self.default_mode.currentData()
        self.prefs["default_layout_mode"] = self.layout_mode.currentData()
        self.prefs["default_page_size"] = self.page_size.currentData()
        self.prefs["default_page_orientation"] = self.page_orientation.currentData()
        self.prefs["default_bg_pattern"] = self.bg_pattern.currentData()
        self.prefs["default_bg_color"] = self.default_bg_hex
        self.prefs["default_grid_spacing"] = self.grid_spacing.value()
        self.prefs["default_grid_opacity"] = self.grid_opacity.value() / 100.0
        self.prefs["default_show_page_borders"] = self.show_borders.isChecked()
        # Appearance
        self.prefs["theme"] = self.theme_cb.currentData()
        self.prefs["accent_color"] = self.accent_hex
        self.prefs["dock_position"] = self.dock_pos.currentData()
        self.prefs["show_undo"] = self.show_undo.isChecked()
        self.prefs["show_zoom"] = self.show_zoom.isChecked()
        self.prefs["start_zen"] = self.start_zen.isChecked()
        # Palettes
        self.prefs[self._pen_key] = self.pen_palette
        self.prefs["highlighter_swatches"] = self.hl_palette
        self.accept()

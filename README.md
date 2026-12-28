<div align="center">

<img src="packaging/slate-whiteboard.svg" width="96" height="96" alt="Slate Logo" />

# Slate

**Modern infinite whiteboard & PDF annotator for Linux, inspired by Microsoft Whiteboard, Excalidraw, and Rnote.**

[![Release](https://img.shields.io/github/v/release/Omar-Allaithy/Slate?style=flat-square&color=3B82F6&label=release)](https://github.com/Omar-Allaithy/Slate/releases/latest)
[![Platform](https://img.shields.io/badge/platform-Linux%20(Qt6)-18181B?style=flat-square)](#requirements)
[![Python](https://img.shields.io/badge/python-3.10%2B-3776AB?style=flat-square)](#requirements)
[![License](https://img.shields.io/badge/license-GPL--3.0-10B981?style=flat-square)](LICENSE)

[**Download Latest Release**](https://github.com/Omar-Allaithy/Slate/releases/latest) · [Report Bug](https://github.com/Omar-Allaithy/Slate/issues/new?template=bug_report.md) · [Request Feature](https://github.com/Omar-Allaithy/Slate/issues/new?template=feature_request.md) · [Changelog](CHANGELOG.md)

</div>

---

## Preview

<p align="center">
  <img src="docs/screenshots/slate-dark.png" alt="Slate Dark Infinite Whiteboard with Pen Drawer" width="100%" />
</p>
<p align="center"><em>Dark infinite canvas with animated inline tool drawer, shapes, sticky notes, pressure ink, and highlighter.</em></p>

<table>
  <tr>
    <td width="58%" align="center">
      <img src="docs/screenshots/slate-light-pages.png" alt="Slate Light Theme Continuous A4 Pages" width="100%" />
      <br /><em>Light theme — Continuous A4 ruled pages with Document & Background popover</em>
    </td>
    <td width="42%" align="center">
      <img src="docs/screenshots/slate-settings.png" alt="Slate Tabbed Settings Dialog" width="100%" />
      <br /><em>Tabbed Settings — Document defaults, Appearance, and Tool Palettes</em>
    </td>
  </tr>
</table>

---

## Highlights

- **Rnote-Style Document & Layout Modes**
  - **Infinite Canvas** — unconstrained whiteboard for sketching and brainstorming.
  - **Continuous Pages** — starts with one page and auto-appends new pages as you write downwards.
  - **Fixed Pages** — structured multi-page homework/book mode with `+ Page` and page switcher.
  - **PDF Annotate Mode** — locked document viewer with smooth trackpad scrolling, synced scrollbar, and `Ctrl+Scroll` zoom.
  - Formats: `A4`, `A3`, `A5`, `US Letter`, `US Legal`, `16:9 Slide`, `4:3 Slide` (Portrait & Landscape).

- **Fluid Drawing & Illustration Tools**
  - **Pen (`P`)** — smooth quadratic Bézier ink with real stylus pressure sensitivity (`QTabletEvent`).
  - **Highlighter (`H`)** — wide translucent flat-cap strokes with independent palette & sizes (`20–64 px`).
  - **Rainbow Pen** — dynamic hue-cycling ink.
  - **Laser Pointer (`K`)** — glowing tapered ribbon trail that fades away automatically.
  - **Excalidraw-Style Eraser (`E`)** — smooth tapered ribbon trail, fade-preview on hit, single Undo step on release. Stylus eraser tip & barrel button automatically zip the toolbar pill to Eraser even while hovering.
  - **Shapes** — Rectangle (`R`), Ellipse (`O`), Diamond (`D`), Triangle, Line (`L`), Arrow (`A`) with `Shift` snapping.
  - **Sticky Notes (`N`) & Text (`T`)** — inline editing on double-click.
  - **Images (`I`)** — drag-and-drop, clipboard paste (`Ctrl+V`), corner resize handles with aspect-ratio lock (`Shift` for free resize), and live **Opacity slider** (`10–100%`).

- **Polished Modern UI**
  - Frosted elevated floating bars with crisp custom vector icons (zero broken icon themes).
  - **Animated Inline Tool Drawer** — click any active tool again to slide open its horizontal options strip directly from the toolbar.
  - **Document & Background Popover** — switch Mode, Layout, Page Format, Borders, Paper Color, Patterns (`Plain`, `Dots`, `Graph`, `Wide`, `Ruled`, `Isometric`, `Blueprint`), Grid Spacing, and Grid Opacity live.
  - **Customizable Tabbed Settings** — Dark/Light themes, Accent Color picker, movable Toolbar (`Bottom`/`Top`/`Left`/`Right`), Undo/Redo & Zoom toggles, and editable default Pen & Highlighter palettes.
  - **Zen Mode (`Alt+Z`)** & **Fullscreen (`F11`)**.

- **Lossless Portable Format & Export**
  - **`.slate` v3** — gzip-compressed atomic JSON archive with embedded images/PDF pages, camera state, layout mode, and locked page IDs (backward-compatible with v1/v2).
  - **Export PDF (`Ctrl+E`)** — crisp multi-page vector-safe PDF export preserving exact image opacity.
  - **Export PNG & SVG**.

---

## Download & Install

Grab prebuilt packages from the [**Releases**](https://github.com/Omar-Allaithy/Slate/releases/latest) page.

### Arch Linux / CachyOS (`.pkg.tar.zst`)
```bash
sudo pacman -U slate-whiteboard-1.0.0-1-any.pkg.tar.zst
```

### Universal Tarball (`.tar.gz`)
```bash
tar -xzf slate-1.0.0.tar.gz
cd slate-1.0.0
./install.sh
slate
```

### Requirements
- Python 3.10+
- PyQt6 (`python-pyqt6`)
- `poppler` (`pdftoppm` & `pdfinfo` for PDF import)

---

## Keyboard Shortcuts

| Key | Action |
|---|---|
| `S` / `V` | Select / Move / Resize |
| `M` / `Space` | Pan Canvas |
| `P` | Pen |
| `H` | Highlighter |
| `K` | Laser Pointer |
| `E` | Eraser |
| `R` / `O` / `D` / `L` / `A` | Shapes & Arrows |
| `N` / `T` / `I` | Sticky Note / Text / Image |
| `1`–`8` | Quick Color Presets |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / Redo |
| `Ctrl+S` / `Ctrl+O` | Save / Open `.slate` |
| `Ctrl+E` | Export PDF |
| `Alt+Z` / `F11` | Zen Mode / Fullscreen |

---

## Packaging from Source
```bash
# Arch package
cd packaging && makepkg -si

# AppImage (requires appimagetool)
./packaging/build_appimage.sh
```

---

## Contributing & Releases
See [CONTRIBUTING.md](CONTRIBUTING.md) for development workflow, versioning, and Git/GitHub release conventions, and [CHANGELOG.md](CHANGELOG.md) for release notes.

## License
[GPL-3.0-or-later](LICENSE)

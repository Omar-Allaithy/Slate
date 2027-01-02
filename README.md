<div align="center">

<img src="packaging/slate-whiteboard.svg" width="96" height="96" alt="Slate Logo" />

# Slate

**Native C++20 / Qt6 infinite whiteboard, multi-tab workspace, and PDF annotator for Linux.**

[![Release](https://img.shields.io/github/v/release/qntrch/Slate?style=flat-square&color=3B82F6&label=release)](https://github.com/qntrch/Slate/releases/latest)
[![Platform](https://img.shields.io/badge/platform-Linux%20(x86__64)-18181B?style=flat-square)](#download--install)
[![Stack](https://img.shields.io/badge/C%2B%2B20-Qt6-3776AB?style=flat-square)](#build-from-source)
[![Gear Lever](https://img.shields.io/badge/AppImage-Gear%20Lever%20Updatable-10B981?style=flat-square)](#appimage-auto-updatable)
[![License](https://img.shields.io/badge/license-GPL--3.0-10B981?style=flat-square)](LICENSE)

[**Download Latest Release**](https://github.com/qntrch/Slate/releases/latest) · [Report Bug](https://github.com/qntrch/Slate/issues/new?template=bug_report.md) · [Request Feature](https://github.com/qntrch/Slate/issues/new?template=feature_request.md) · [Changelog](CHANGELOG.md)

</div>

---

## Preview

<p align="center">
  <img src="docs/screenshots/slate-dark.png" alt="Slate v1.0 Dark Canvas with Multi-Tab Titlebar" width="100%" />
</p>
<p align="center"><em>Chrome-style tabbed title bar, fluid pressure/tilt ink, 3D coordinate axes, rotation handle, sticky notes, and quick favorite slots.</em></p>

<p align="center">
  <img src="docs/screenshots/slate-pdf-annotate.png" alt="Slate PDF Annotation, Navigator Sidebar & Multi-Tab Study" width="100%" />
</p>
<p align="center"><em>PDF Navigator sidebar (Thumbnails, Outline, Search), PDF-only focused layout, region snipping, and true vector overlay export.</em></p>

<table>
  <tr>
    <td width="56%" align="center">
      <img src="docs/screenshots/slate-light-pages.png" alt="Slate Light Theme Continuous Cornell Notes & Pinned Ribbon" width="100%" />
      <br /><em>Light theme — Continuous Cornell paper, 4-edge dockable toolbar + pinned properties ribbon, and selection rotation</em>
    </td>
    <td width="44%" align="center">
      <img src="docs/screenshots/slate-settings.png" alt="Slate 5-Tab Settings Dialog" width="100%" />
      <br /><em>5-tab Settings — Defaults, Workspace &amp; Tabs, Ink &amp; Tablet tuning, Palettes, and Stylus/Pad binding</em>
    </td>
  </tr>
</table>

---

## Features

### Writing Engine & Smart Tools
- **Pen (`P`) & Highlighter (`H`)**: Variable-width cubic Bézier ribbons (`QTabletEvent`) with configurable **Pressure Sensitivity** (`Soft / Balanced / Firm`), **Tilt Sensitivity** (up to `±60°`), predictive nib tip, isotropic 2D One-Euro stabilization (`0%` default), and solid/dashed/dotted styles + **Rainbow Ink**.
- **Quick Favorite Pen Slots Bar**: Pin up to 8 pen/highlighter presets along the bottom bar and cycle them via click or tablet button action.
- **Eraser (`E`)**: Whole-item or **Partial Mode** stroke slicing plus auto-switching on physical stylus eraser tail or barrel buttons.
- **Draw-and-Hold Shape Snapping**: Pause `380 ms` after drawing a stroke to snap into sharp rectangles, ellipses, triangles, lines, arrows, or straight highlighter lines.
- **Insert Vertical Space (`G`)**: Drag vertically to insert or collapse whitespace across all strokes, shapes, notes, and images below the guide line.

### Multi-Tab Workspace, Region Snip & Chrome Title Bar
- **Frameless Chrome-Style Title Bar & Document Tabs**: Built-in window controls, edge resize, and integrated board tabs (`Ctrl+T` new tab, `Ctrl+W` close, `Ctrl+Tab` / `Ctrl+1..9` switch) hidden cleanly on single boards by default (`Multi-tab` vs `Always` configurable in Settings), plus a fullscreen `Tabs ▾` popup switcher.
- **Low-RAM Tab Architecture**: Only the active tab keeps a live `QPdfDocument` and tile/thumbnail caches; inactive PDF tabs automatically unload heavy buffers and lazily reload on tab switch.
- **Region Snip Tool (`X`) & Page-to-Tab Capture**: Drag a box anywhere on a PDF or canvas to copy a crisp `2.0x` PNG to the clipboard and send it directly into another tab or a fresh centered scratchpad board. Right-click or multi-select thumbnails in the PDF Navigator sidebar to send full annotated pages across tabs.

### Shapes, Images, Notes & Transform Controls
- **Unified Shape Tool (`R`)**: Sharp-corner Rectangle/Square, Ellipse/Circle, Triangle, Diamond, Line, Arrow, interactive drag-to-size **2D & 3D Coordinate Axes**, and RGBA fill swatches.
- **Selection Rotation & 8-Handle Resize**: Drag corners/edges to resize (`Shift` for free aspect) or drag the top stem **Rotate** knob (`Shift` `15°` snapping + live degree readout), plus one-click `90°` rotate.
- **Inline Image Crop & Opacity (`I`)**: Drag-and-drop or insert images, adjust opacity (`10–100%`), or enter interactive **Crop** mode directly on the canvas with rule-of-thirds guides.
- **Inline Text (`T`) & Sticky Notes (`N`)**: Curated fonts, bold toggle, per-theme note palettes, and zoom-synced inline editing.

### PDF Annotation & Smart Exports (`Ctrl+E`)
- **PDF Navigator (`Ctrl+F`)**: Lazy-rendered thumbnail grid (multi-select ready), collapsible Outline/Bookmarks tree, full-text search with match stepping, and clickable internal/external links.
- **Paper Templates & Layout Modes**: Switch between **Infinite**, **Continuous**, **Fixed**, or **PDF Only** across `Plain`, `Dots`, `Graph`, `Wide`, `Ruled`, `Margin`, `Cornell`, `Isometric`, and `Blueprint` paper on `A5/A4/A3/B5/Letter/Legal/Tabloid/16:9/4:3/1:1 Square` and **Custom** page sizes.
- **Smart Vector Overlay & Contrast-Aware Export**: Preserves original PDF vectors via `qpdf` (with reordered, deleted, and blank pages), exports lossless `.slate` v4 PKZIP projects, full-fidelity **SVG**, high-DPI **PNG** (up to `8192 px`), and includes a live-preview print dialog that converts dark canvases to light paper while adapting only low-contrast ink.

---

## Download & Install

Grab prebuilt packages from [**Releases**](https://github.com/qntrch/Slate/releases/latest).

### AppImage (Universal Linux · Auto-Updatable)
Self-contained `Slate-1.0.0-x86_64.AppImage` bundles Qt6 (`Core`, `Gui`, `Widgets`, `Svg`, `Pdf`), Wayland & X11 plugins, and `qpdf` for vector PDF exports. Open with **[Gear Lever](https://github.com/mijorus/gearlever)** for automatic delta updates via `zsync`.

### Debian / Ubuntu (`.deb`)
```bash
sudo apt install ./slate-whiteboard_1.0.0_amd64.deb
```

### Fedora / RHEL (`.rpm`)
```bash
sudo dnf install ./slate-whiteboard-1.0.0-1.x86_64.rpm
```

### Arch Linux / CachyOS (`.pkg.tar.zst`)
```bash
sudo pacman -U slate-whiteboard-1.0.0-1-x86_64.pkg.tar.zst
```

### Universal Source Tarball (`.tar.gz`)
```bash
tar -xzf slate-whiteboard-1.0.0-source.tar.gz
cd slate-whiteboard-1.0.0
./install.sh
slate
```

---

## Build from Source
```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
ctest --test-dir build --output-on-failure
./build/slate
```

### Dependencies
- C++20 compiler (`g++` / `clang++`), `cmake`, `ninja`
- Qt6 (`qt6-base`, `qt6-svg`, `qt6-pdf` / `qt6-webengine` on Arch)
- `zlib` and `qpdf` (optional `ghostscript` for size-optimized PDF exports)

---

## Keyboard Shortcuts

| Key | Action |
|---|---|
| `S` / `V` | Select / Move / Resize / Rotate |
| `M` / `Space` | Pan Canvas |
| `P` / `H` / `K` / `E` | Pen / Highlighter / Laser / Eraser |
| `G` / `X` | Insert Vertical Space / Region Snip |
| `R` / `O` / `D` / `L` / `A` | Shapes, Circle, Diamond, Line, Arrow |
| `N` / `T` / `I` | Sticky Note / Text / Image |
| `1` – `8` | Quick Palette Color Switch |
| `Ctrl+T` / `Ctrl+W` | New Tab / Close Tab |
| `Ctrl+Tab` / `Ctrl+1..9` | Cycle or Jump Between Open Tabs |
| `Ctrl+F` | Open PDF Navigator Search |
| `Ctrl+A` / `Esc` | Select All / Clear Selection or Cancel |
| `Ctrl+C` / `Ctrl+X` / `Ctrl+V` / `Ctrl+D` | Copy / Cut / Paste / Duplicate |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / Redo |
| `Ctrl+S` / `Ctrl+O` | Save / Open `.slate` |
| `Ctrl+E` | Export PDF (Smart Preview Dialog) |
| `Alt+Z` / `F11` | Zen Mode / Fullscreen |

---

## License
[GPL-3.0-or-later](LICENSE)

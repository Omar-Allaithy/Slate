<div align="center">

<img src="packaging/slate-whiteboard.svg" width="96" height="96" alt="Slate Logo" />

# Slate

**Native C++20 / Qt6 infinite whiteboard and PDF annotator for Linux.**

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
  <img src="docs/screenshots/slate-dark.png" alt="Slate Dark Infinite Canvas" width="100%" />
</p>
<p align="center"><em>Dark infinite canvas with animated tool drawer, filled shapes, pressure-sensitive ink, highlighter, and sticky notes.</em></p>

<p align="center">
  <img src="docs/screenshots/slate-pdf-annotate.png" alt="Slate PDF Annotation and Page Management" width="100%" />
</p>
<p align="center"><em>PDF annotation in PDF Only mode with page management (+ Blank, reorder, delete), synced Page HUD, and vector export.</em></p>

<table>
  <tr>
    <td width="56%" align="center">
      <img src="docs/screenshots/slate-light-pages.png" alt="Slate Light Theme Continuous A4 Pages" width="100%" />
      <br /><em>Light theme — Continuous A4 ruled pages with 8-handle resize &amp; contextual selection bar</em>
    </td>
    <td width="44%" align="center">
      <img src="docs/screenshots/slate-settings.png" alt="Slate Tabbed Settings Dialog" width="100%" />
      <br /><em>5-tab Settings — Document defaults, Drawing &amp; Tools, Tablet &amp; Pen, Appearance, and Tool Palettes</em>
    </td>
  </tr>
</table>

---

## Features

### Drawing & Ink
- **Pen (`P`)**: Pressure-sensitive (`QTabletEvent`) smooth quadratic Bézier strokes with solid, dashed, and dotted styles plus opacity control.
- **Highlighter (`H`)**: Independent color palette and wide stroke presets (`20–64 px`) with flat caps and translucent rendering.
- **Rainbow Pen & Laser Pointer (`K`)**: Smooth tapered laser trail with configurable fade duration (`250–1500 ms`).
- **Eraser (`E`)**:
  - **Total Mode**: Deletes whole items with optional smooth fade preview.
  - **Partial Mode**: Slices only the touched portion of strokes cleanly, preserving colors and pressure.
  - Auto-switches on stylus eraser tip and barrel button.
- **Draw-and-Hold Shape Snapping**: Pause your stylus or mouse for `380 ms` at the end of a stroke to snap hand-drawn lines, circles/ellipses, squares/rectangles, and triangles into crisp vector shapes.

### Shapes, Coordinate Axes, Notes, Text & Images
- **Unified Shape Tool (`R`) & Dropdown**: All shapes grouped under one **Shapes** button that remembers your last-used shape and switches via dropdown (`R` / `O` / `D` / `L` / `A` or **Cycle Tool Color / Shape** button action):
  - **Vector Shapes**: Sharp-cornered Rectangle/Square, Circle/Ellipse, Triangle, Diamond, Line, and Arrow, with optional `Shift` aspect/angle lock and **Fill Color** swatches + custom RGBA picker.
  - **2D & 3D Coordinate Axes**: Interactive drag-to-size **2D Axes** (`+X / -X / +Y / -Y`) and **3D Axes** (`+X / -X / +Y / -Y / +Z / -Z`) from a shared origin, with individually erasable axis arms.
- **Graphics Tablet & Pen Customization**:
  - Auto-detects connected graphics tablets and express/stylus button counts via `sysfs` & `libwacom` (grayed out when disconnected).
  - Customize every pen and tablet express button with **Temporary (Hold)** or **Toggle (Press)** modes, per-button **Nib Down Only** vs **Hover & Nib** protection, **Cycle Tool Color / Shape**, **Bind Key** shortcut recorder, and a toggle to leave control to your tablet driver.
- **Inline Text (`T`) & Sticky Notes (`N`)**: Edit directly on the canvas at any zoom (`Ctrl+Enter` to commit, `Esc` to cancel) with customizable note colors, text sizes, and **Bold** toggle.
- **Images (`I`)**: Drag-and-drop or insert PNG/JPEG/WebP images with live opacity control (`10–100%`).

### Selection & Manipulation
- **Marquee & Freeform Lasso (`S` / `V`)**: Requires `>= 80%` item coverage so partial grazes are not accidentally selected.
- **Multi-Select & Hotkeys**: `Shift+Click` to toggle items, `Ctrl+A` to select all unlocked items, `Esc` to cancel/deselect, and `1–8` for quick palette color switching.
- **8-Handle Transform**: Drag anywhere inside the selection box to move; use corners to resize proportionally (`Shift` for free aspect) or edge midpoints to stretch freely.
- **Contextual Selection Bar**: Quick recolor swatches, Duplicate (`Ctrl+D`), Bring to Front, Send to Back, and Delete.

### PDF Annotation & Page Management
- **Background Loading & Zoom-Adaptive Rendering**: Large PDFs load asynchronously with a cancellable progress pill, and pages render on demand up to `3600 px` wide so zoomed-in text and math stay sharp.
- **Page Management**: Insert blank pages (`+ Blank`), reorder pages (`↑` / `↓`, moving annotations with their page), or delete individual pages (`Del Page`) from **Document & Background**.
- **Layout Modes**:
  - With a PDF loaded: switch between **Infinite** (write freely around pages) and **PDF Only** (focused document view with no side space).
  - Without a PDF: choose **Infinite**, **Continuous** (auto-expands as you write down), or **Fixed** (`+ Page` / `- Page`) across `A4`, `A3`, `A5`, `US Letter`, `US Legal`, `16:9`, and `4:3` formats.
- **Synced Page Navigation**: Bottom-left `Page X / N` HUD tracks both arrow navigation, zooming, and right-scrollbar dragging.
- **True Vector PDF Overlay Export (`Ctrl+E`)**: Preserves original PDF text and vectors via `qpdf` (including reordered, deleted, and inserted blank pages) and layers only your annotations on top.

### Native Engine, Format & UI
- **Fast C++20 / Qt6 Engine**: Uniform 512 px 2D spatial grid culling and cached item geometry for responsive panning and drawing on large boards.
- **`.slate` v4 Project Format**: Standard PKZIP archive storing `board.json`, binary images, and the embedded source PDF so projects stay portable and self-contained (backward-compatible with v1–v3 `.slate` files).
- **Full Exports**: Export full-board or paged **PNG** (up to `8192 px`), full-fidelity **SVG** (all shapes, strokes, multi-line text, and embedded images), and **PDF**.
- **Customizable Workspace**: Dark and Light themes, custom Accent Color, Top/Bottom toolbar dock, configurable Pen Cursors (`Plus/Crosshair`, `Dot`, `Ring`, `System`), exact `5%` zoom steps, Zen Mode (`Alt+Z`), and Fullscreen (`F11`).

---

## Download & Install

Grab prebuilt packages from [**Releases**](https://github.com/qntrch/Slate/releases/latest).

### AppImage (Auto-Updatable)
Download `Slate-0.7.0-x86_64.AppImage` and open it with **[Gear Lever](https://github.com/mijorus/gearlever)** (or any AppImageUpdate client).
Update metadata (`gh-releases-zsync|qntrch|Slate|latest|Slate-*-x86_64.AppImage.zsync`) is embedded directly in the AppImage so Gear Lever detects and installs new GitHub releases automatically.

### Arch Linux / CachyOS (`.pkg.tar.zst`)
```bash
sudo pacman -U slate-whiteboard-0.7.0-1-x86_64.pkg.tar.zst
```

### Universal Tarball (`.tar.gz`)
```bash
tar -xzf slate-0.7.0.tar.gz
cd slate-0.7.0
./install.sh
slate
```

---

## Build from Source
```bash
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
./build/slate
```

### Dependencies
- C++20 compiler (`g++` / `clang++`), `cmake`, `ninja`
- Qt6 (`qt6-base`, `qt6-svg`, `qt6-webengine` for `Qt6Pdf`)
- `zlib`
- `qpdf` (for vector PDF overlay export) and optional `ghostscript`

---

## Keyboard Shortcuts

| Key | Action |
|---|---|
| `S` / `V` | Select / Move / Resize |
| `M` / `Space` | Pan Canvas |
| `P` / `H` / `K` / `E` | Pen / Highlighter / Laser / Eraser |
| `R` / `O` / `D` / `L` / `A` | Shapes & Arrows |
| `N` / `T` / `I` | Sticky Note / Text / Image |
| `1` – `8` | Quick Palette Color Switch |
| `Ctrl+A` / `Esc` | Select All / Clear Selection |
| `Ctrl+C` / `Ctrl+X` / `Ctrl+V` / `Ctrl+D` | Copy / Cut / Paste / Duplicate |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / Redo |
| `Ctrl+S` / `Ctrl+O` | Save / Open `.slate` |
| `Ctrl+E` | Export PDF |
| `Alt+Z` / `F11` | Zen Mode / Fullscreen |

---

## License
[GPL-3.0-or-later](LICENSE)

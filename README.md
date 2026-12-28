<div align="center">

<img src="packaging/slate-whiteboard.svg" width="96" height="96" alt="Slate Logo" />

# Slate

**Native C++20 / Qt6 infinite whiteboard & PDF annotator for Linux, inspired by Microsoft Whiteboard, Excalidraw, and Rnote.**

[![Release](https://img.shields.io/github/v/release/Omar-Allaithy/Slate?style=flat-square&color=3B82F6&label=release)](https://github.com/Omar-Allaithy/Slate/releases/latest)
[![Platform](https://img.shields.io/badge/platform-Linux%20(x86__64)-18181B?style=flat-square)](#download--install)
[![Stack](https://img.shields.io/badge/C%2B%2B20-Qt6-3776AB?style=flat-square)](#build-from-source)
[![Gear Lever](https://img.shields.io/badge/AppImage-Gear%20Lever%20Updatable-10B981?style=flat-square)](#appimage-auto-updatable)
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

## Why v0.3.0 (Native C++20 Rewrite)?
- **Instant startup & silky frames** — compiled C++20 + Qt6 with **spatial viewport culling** (offscreen strokes skipped completely).
- **Native `Qt6Pdf` import** — renders PDF pages directly in-process with zero external `pdftoppm` subprocess lag.
- **Tiny native footprint** — ~183 KB Arch package, zero Python interpreter overhead.
- **Backward-compatible `.slate` v3** — opens boards saved in earlier Slate versions seamlessly.

---

## Highlights

- **Rnote-Style Document & Layout Modes**
  - **Infinite Canvas**, **Continuous Pages** (auto-expands downwards), **Fixed Pages** (`+ Page` / `- Page`), and locked **PDF Annotate Mode**.
  - Formats: `A4`, `A3`, `A5`, `US Letter`, `US Legal`, `16:9 Slide`, `4:3 Slide` (Portrait & Landscape).
- **Fluid Drawing & Illustration Tools**
  - **Pen (`P`)** — pressure-sensitive smooth ink (`QTabletEvent`).
  - **Highlighter (`H`)** — wide translucent flat-cap strokes with independent palette & sizes (`20–64 px`).
  - **Rainbow Pen**, **Laser Pointer (`K`)**, and **Excalidraw-Style Eraser (`E`)** with smooth tapered ribbon trails (auto-switches on stylus eraser tip & barrel button).
  - **Shapes** (`R`, `O`, `D`, Triangle, `L`, `A` with `Shift` snapping), **Sticky Notes (`N`)**, **Text (`T`)**, and **Images (`I`)** with aspect-locked corner resize (`Shift` for free resize) and live **Opacity slider (`10–100%`)**.
- **Polished Modern UI**
  - Frosted floating bars, animated inline tool drawer, Document & Background popover, Dark/Light themes, custom Accent Color picker, movable Toolbar (`Top`/`Bottom`), Zen Mode (`Alt+Z`), Fullscreen (`F11`).
- **Lossless Format & Export**
  - **`.slate` v3** (gzip-compressed atomic JSON via `zlib`), **Export PDF (`Ctrl+E`)** preserving exact image opacity, **Export PNG**, **Export SVG**.

---

## Download & Install

Grab prebuilt packages from [**Releases**](https://github.com/Omar-Allaithy/Slate/releases/latest).

### AppImage (Auto-Updatable)
Download `Slate-0.3.0-x86_64.AppImage` and open it with **[Gear Lever](https://github.com/mijorus/gearlever)** (or any AppImageUpdate client).
Update metadata (`gh-releases-zsync|Omar-Allaithy|Slate|latest|Slate-*-x86_64.AppImage.zsync`) is embedded directly in the AppImage so Gear Lever detects and installs new GitHub releases automatically.

### Arch Linux / CachyOS (`.pkg.tar.zst`)
```bash
sudo pacman -U slate-whiteboard-0.3.0-1-x86_64.pkg.tar.zst
```

### Universal Tarball (`.tar.gz`)
```bash
tar -xzf slate-0.3.0.tar.gz
cd slate-0.3.0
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

---

## Keyboard Shortcuts

| Key | Action |
|---|---|
| `S` / `V` | Select / Move / Resize |
| `M` / `Space` | Pan Canvas |
| `P` / `H` / `K` / `E` | Pen / Highlighter / Laser / Eraser |
| `R` / `O` / `D` / `L` / `A` | Shapes & Arrows |
| `N` / `T` / `I` | Sticky Note / Text / Image |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / Redo |
| `Ctrl+S` / `Ctrl+O` | Save / Open `.slate` |
| `Ctrl+E` | Export PDF |
| `Alt+Z` / `F11` | Zen Mode / Fullscreen |

---

## License
[GPL-3.0-or-later](LICENSE)

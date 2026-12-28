# Changelog

All notable changes to **Slate** are documented in this file.
Format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and [Semantic Versioning](https://semver.org/).

## [0.3.6] - 2026-12-28

### Added
- **Custom `.slate` project file icon:** Added folded charcoal document icon (`application-x-slate-board.svg`) with white stroke curve, blue dot, and `SLATE` badge for file managers and desktop.
- **Overhauled 4-tab Settings (`840×620`):** Added **Drawing & Tools** tab with Default Pen Width, Default Highlighter Width, Default Eraser Size, Laser Fade Time (`250–1500 ms`), Pressure Sensitivity, Smooth Ink (quadratic Bézier), Eraser Fade Preview (or instant delete), and Auto-select inserted image toggles. Added **Pen Cursor** selector (`Plus / Crosshair`, `Minimal Dot`, `Ink Ring`, `System Arrow`), Show scrollbar toggle, and Prompt to save toggle.

### Fixed
- **Smooth eraser fade preview:** Rendered fading strokes as a single unified `QPainterPath` so overlapping segments never produce dotted/beaded double-blending.
- **Laser & eraser trail split:** Separate strokes now break cleanly instead of drawing a bridging line to the previous fading trail.
- **Cursor persistence:** Added `enterEvent()` and `updateToolCursor()` across tool transitions so your chosen cursor never reverts to arrow or stays stuck on blank.
- **Undo after Remove PDF:** Undo/Redo snapshots now include `lockedIds` and `pageOffsets`, restoring locked PDF state and scrollbar cleanly.

## [0.3.5] - 2026-12-28

### Added
- **Direct `.slate` project opening:** Double-clicking a `.slate` file in Dolphin/file manager (or running `slate path/to/file.slate`) now opens that project directly in Slate.
- **Linux MIME type registration:** Added `packaging/slate-whiteboard.xml` (`application/x-slate-board`) and `MimeType=` in `slate-whiteboard.desktop`.
- **Zero caching:** Every board state lives strictly inside its `.slate` file; closing without saving discards all unsaved edits cleanly.

## [0.3.4] - 2026-12-28

### Fixed
- **PDF export size (10x–20x smaller):** Added automatic Ghostscript (`gs`) DCT/JPEG compression pass in `exportPdf()` (`-dPDFSETTINGS=/ebook`, 150 DPI images) so embedded PDF page bitmaps stay small while vector annotations remain razor-sharp. Falls back cleanly to raw `QPdfWriter` output if `gs` is absent.
- **Default Background Color preset:** Added **Background Color** swatch picker (plus `Custom...`) to **Settings → Document Defaults**, persisted in `QSettings` and applied automatically on startup and New Board.

## [0.3.3] - 2026-12-28

### Fixed
- **Popover & drawer stacking bug:** Added recursive `clearLayoutRecursive()` so switching layouts/patterns/colors cleanly removes all widgets inside nested `QHBoxLayout`s instead of stacking them on top of each other.
- **Unified Whiteboard + PDF workflow:** Removed separate Whiteboard/PDF Annotate mode switchers from the popover and Settings. Importing a PDF now places locked white-backed pages right on your normal canvas with an automatic vertical scrollbar — write freely beside or on top of the PDF, and **Export PDF** exports *only* the exact PDF pages and the annotations on top of them.
- **Remove PDF:** Added a **Remove PDF** button in the Document & Background popover (when a PDF is loaded) and in the Menu (with Undo support).
- **Unsaved changes prompt:** Added dirty tracking (`•` in window title) and a **Save / Discard / Cancel** dialog on window close, New Board, and Open Board.

## [0.3.2] - 2026-12-28

### Fixed
- **PDF dark-mode rendering:** Backed `Qt6Pdf` rendered pages with solid `#FFFFFF` paper (and painted white under locked PDF pages) so pages are never dark/translucent in dark mode.
- **Exact PDF mode export:** Exporting in PDF Annotate mode now outputs only the exact PDF pages and user annotations (no canvas background fill or pattern).
- **Stylus middle-click pan:** Fixed `tabletEvent()` hardcoding `Qt::LeftButton`; middle-click barrel button now pans the canvas cleanly and highlights Pan.
- **Glowing Laser Pointer:** Replaced plain red line with multi-layer tapered halo, bright crimson glow, hot white core, and glowing tip dot.
- **Paged-mode gap clipping:** In Fixed and Continuous modes, ink/shapes are clipped strictly to page sheets and dragging across inter-page gaps cleanly splits the stroke instead of writing in dead space.
- **Preset swatch circles:** Fixed broken/liney `2.5px` borders by using crisp integer `2px` borders and theme-aware unselected rings.
- **Light mode UI:** Applied uniform theme-aware styling across all floating pills, drawer, Document & Background popover, combo boxes, sliders, and icon colors.

## [0.3.1] - 2026-12-28

### Fixed
- Restored spacious `40×40` toolbar buttons with crisp group dividers and larger `22 px` vector icons.
- Eliminated brief stall when closing the tool drawer (`InCubic`, `120 ms`, no blocking canvas repaint before start).
- Fixed Settings dialog sizing and clipping across all tabs (`800×580`, generous margins, wide dropdowns).
- Replaced single-color pickers in **Settings → Tool Palettes** with full editable **Pen (8 swatches)** and **Highlighter (6 swatches)** palettes persisted in `QSettings` and wired live into the tool drawer.
- Installed native C++20/Qt6 binary directly to `~/.local/bin/slate` so normal desktop launches work cleanly.

## [0.3.0] - 2026-12-28

### Changed
- **Full native C++20 + Qt6 rewrite** replacing the Python/PyQt6 prototype for faster startup, lower memory usage, and native rendering performance.
- Replaced `pdftoppm` subprocess PDF import with in-process **`Qt6Pdf`** (`QPdfDocument`).
- Replaced pure-Python item loops with **spatial viewport culling** and cached `QImage` blitting in `SlateCanvas`.
- Embedded **`zsync` / Gear Lever update metadata** (`gh-releases-zsync|Omar-Allaithy|Slate|latest|Slate-*-x86_64.AppImage.zsync`) inside the AppImage.

### Added
- Native `CMakeLists.txt` build with `zlib`-backed `.slate` v3 gzip persistence (100% backward-compatible with v1/v2 Python boards).
- Prebuilt release artifacts: updatable `.AppImage` + `.zsync`, Arch Linux `x86_64` `.pkg.tar.zst`, and universal `.tar.gz`.

## [1.0.0] - 2026-12-28
- Initial Python/PyQt6 release (preserved on Git tag `v1.0.0`).

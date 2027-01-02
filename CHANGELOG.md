# Changelog

All notable changes to **Slate** are documented in this file.
Format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and [Semantic Versioning](https://semver.org/).

## [1.0.0] - 2027-01-02

### Added
- **Chrome-Style Custom Frameless Title Bar & Multi-Tab Workspace:** Integrated document tabs (`Ctrl+T`, `Ctrl+W`, `Ctrl+Tab`, `Ctrl+1..9`) directly into a custom frameless title bar (`SlateTitleBar`) with minimize, maximize/restore, close, edge resize, and a fullscreen tab switcher menu (`Tabs ▾`). Configurable visibility in Settings (`Only when 2+ tabs are open` default, or `Always visible`).
- **Low-RAM Multi-Tab PDF Engine:** Only the active tab retains a live `QPdfDocument` and tile/thumbnail caches; background tabs hold compact `BoardState` snapshots without duplicating disk PDFs and lazily reload on tab switch.
- **Region Snip Tool (`X`) & PDF Page Sender:** Drag a selection rectangle on any canvas or PDF page to copy crisp `2.0x` PNG output to clipboard and send directly to any open tab or a new scratchpad tab (`switch_tab_on_send` configurable in Settings). Multi-select pages in the PDF Navigator sidebar or Document popover to send full annotated pages across tabs.
- **Selection Rotation & 90° Action:** Interactive top-center rotation handle on all selections (`Shift` `15°` snap + degree readout pill), plus one-click `90°` rotate button and full `.slate` v4 & SVG `transform="rotate(...)"` persistence.
- **Inline Image Crop (`Crop`):** Interactive edge/corner crop overlay with rule-of-thirds guides, draggable selection frame, rotated-frame preservation, `Enter`/`Apply Crop`, and full Undo support.
- **Cross-Distro Linux Packaging & Metadata:** Full `linuxdeploy-plugin-qt` self-contained AppImage bundling (`Qt6Pdf`, `Qt6Svg`, Wayland/XCB plugins, `qpdf`), `AppStream` metainfo + multi-resolution hicolor icons, CMake CPack `.deb`/`.rpm`/`.tar.gz` targets, updated Arch `PKGBUILD`, and automated GitHub Actions CI & release workflows.

### Changed
- **Isotropic 2D Handwriting Stabilizer (`0%` Default):** Upgraded One-Euro smoothing to use coupled 2D speed (`hypot(vx, vy)`) across both axes so diagonal lines stay straight without XY phase wiggle, and defaulted `stroke_stabilizer` to `0%`.
- **Clean Snip & Drag Caching:** Separated `dragBackdropCache_` from moved/rotated selections and avoided redundant tab-bar rebuilds during pointer motion for silky dragging even on hi-res image + multi-tab PDF boards.

### Fixed
- **PDF Sidebar Scroll Thumbnails:** Fixed thumbnail viewport row probing across multi-column `IconMode` grids with scrollbar-ratio fallback so scrolled pages always render immediately without clicking first.
- **Tool Properties Drawer & Centered Snip Placement:** Suppressed empty drawer pill when switching to `Snip`, added missing `snip.svg` resource alias, and centered snipped images/pages on new scratchpad tabs.
- **4K/Large Board Export & Test Hardening:** Unified rotation persistence in `.slate` v4 image entries and verified aspect ratios across `A3`, `16:9`, `4:3`, `1:1 Square`, and custom page sizes plus stress RSS & frame latency (`31/31` unit & integration tests passing).

## [0.9.0] - 2027-01-02

### Added
- **Fluid Handwriting Engine:** Uncompressed high-rate digitizer/mouse capture, adaptive One-Euro jitter stabilization (`Stroke Stabilizer`), `Soft / Balanced / Firm` pressure response curves, corner-safe predictive nib tip, centripetal Catmull-Rom cubic Bézier curves, and smooth `WindingFill` variable-width ribbons.
- **On-Stroke & Pan/Zoom Viewport Caching:** Temporary RAM-only viewport snapshots eliminate background redraw cost while drawing and smooth out rapid pan/pinch-zoom frames before crisply settling.
- **PDF Navigator, Outline, Search & Hyperlinks:** Collapsible left sidebar with lazy-loaded PDF page thumbnails, document outline bookmarks, text search with match navigation, and clickable internal/external PDF links.
- **Note-Taking Workflow Tools:** Quick **Favorites Pen Slots** bar (with tablet **Cycle Favorite Pen** button), **Draw-and-Hold Straight Highlighter Snap**, **Insert Vertical Space (`G`)** tool, **Paper Templates**, and **Auto-Save + Crash Recovery** (`Restore` / `Discard`).
- **Smart Export Dialog with Live Preview:** Compact export modal with multi-page live preview, Print-friendly light paper conversion, contrast-aware ink adaptation (non-conflicting ink untouched), and PDF-only cleanup when exporting annotated PDFs.
- **4-Edge Dock & Pinned Tool Settings Ribbon:** Main toolbar docks on Top, Bottom, Left, or Right edge, with an optional always-visible secondary Tool Settings bar pinned on a separate non-conflicting edge.
- **Custom Slate Color Picker:** Replaced system color popups across the entire app with a unified dark/light themed SV plane + hue/alpha picker and hex editor.
- **Trackpad Gestures:** Native two-finger pinch-zoom and panning without interrupting active stylus writing.

### Changed
- **PDF & Heap Memory Optimization:** Disk-backed PDF loading, bounded `32 MB` tile LRU cache, `64`-item thumbnail cache with offscreen list pruning, Copy-on-Write locked PDF snapshots, and glibc heap trimming cut large-PDF RAM sharply and reclaim memory on board close.
- **Redesigned Settings & Secondary Bar Polish:** Card-grouped Settings tabs (`Canvas & Defaults`, `Workspace & Theme`, `Writing & Tools`, `Color Palettes`, `Tablet & Pen`), refined vertical/horizontal secondary ribbon proportions, vector-drawn stroke width dots, and themed scrollbars across sidebars and dialogs.

### Fixed
- **Crash & Layout Fixes:** Resolved constructor crash when launching directly into pinned tool settings mode, fixed fullscreen unmaximize window restore, centered initial paged/PDF boards on startup, repaired light/dark scrollbar styling, and matched mouse wheel scrolling speed on canvas and PDF views.

## [0.8.0] - 2026-12-30

### Added
- **Lucide Icon Set:** Replaced all toolbar, action, and UI icons with embedded Lucide SVGs, including a clean laser pointer dot icon and sharp rectangle geometry.
- **Per-Theme Background Defaults:** Separate **Dark Background** and **Light Background** canvas defaults in **Settings → Defaults**.
- **Per-Theme Pen Palettes:** Separate 8-swatch Pen palettes for Dark and Light mode in **Settings → Tool Palettes** (scrollable), dynamically applied across the Pen drawer, selection recolor bar, and color cycling.
- **Custom & Expanded Page Sizes:** Direct page size chip grid (`A4`, `A5`, `A3`, `B5`, `Letter`, `Legal`, `Tabloid`, `1:1 Square`, and `Custom` `Width × Height` spinboxes from `200–4000 px`) in **Document & Background** and matching defaults in **Settings → Defaults**. PDF boards remain isolated from page size changes.
- **Preset Text Tool Fonts:** Added curated font preset chips (`Sans`, `Serif`, `Mono`, `Comic`) persisted in `.slate` JSON and SVG export.

### Changed
- **Toolbar & Rainbow Ink Reorganization:** Reordered tools to `Select, Pan | Pen, Highlighter, Laser, Shapes, Eraser | Sticky Note, Text, Image | Undo, Redo` and moved Rainbow ink into the Pen drawer swatch picker.
- **Settings Cleanup:** Removed unnecessary section frames and renamed the **Document** tab / **Document Defaults** header to **Defaults** / **App Defaults**.

### Fixed
- **Theme & Background Persistence on Reopen:** Remembering Light mode no longer restores a dark background (legacy `default_bg_color` migrates automatically by lightness).
- **Custom Cursor Stability:** Fixed Wayland/Qt6 cursor resets back to the default system arrow after menus, popovers, images, or tool switches.
- **Default Page Size Sync:** Switching from Infinite to Continuous or Fixed applies the configured default page size from Settings.

## [0.7.0] - 2026-12-29

### Added
- **Unified Shape Tool & Dropdown:** Grouped all shapes into one **Shapes (`R`)** button with a dropdown picker, remembered active shape, and tablet/pen button support (**Shape Tool** + **Cycle Tool Color / Shape**).
- **2D & 3D Coordinate Axes:** Added **2D Axes** (`+X / -X / +Y / -Y`) and **3D Axes** (`+X / -X / +Y / -Y / +Z / -Z`) with interactive drag-to-size from the origin and individually erasable axis arms.
- **Exact 5% Zoom Steps:** Bottom-left `+` / `-` buttons and tablet/pen Zoom In / Zoom Out actions step in clean 5% increments.

### Fixed
- **Sharp Rectangles & Squares:** Removed rounded corners from preset and snapped rectangles/squares.
- **Exact Shape Eraser Hit-Testing:** Shape erasing now checks actual edges and segments rather than bounding boxes.
- **Shape Tool Cursor:** Kept the custom crosshair cursor active when selecting or switching to the Shape tool.

## [0.6.1] - 2026-12-29

### Added
- **Universal Tablet Express Key Binding:** Added per-button **Bind Key** shortcut recorder in **Settings → Tablet & Pen** for virtual-keyboard tablet drivers alongside automatic `BTN_0..BTN_9` support.

### Fixed
- **Automatic Stylus Mode Detection:** Automatically detects styluses whose second button reports Eraser mode (`BTN_TOOL_RUBBER` without `BTN_STYLUS2`) while preserving physical tail erasers.

## [0.6.0] - 2026-12-29

### Added
- **Graphics Tablet & Pen Button Customization:** Auto-detects connected tablets and button counts via `sysfs` & `libwacom` (grayed out when disconnected), with **Temporary (Hold)** vs **Toggle (Press)** modes, per-button **Nib Down Only** vs **Hover & Nib** protection, driver-passthrough toggle, and **Cycle Tool Color**.

### Fixed
- **Settings UI Polish:** Fixed Refresh button crash, crisp border rendering, and Pen Button 1/2 + Express Key 1–8 mappings.

## [0.5.2] - 2026-12-29

### Fixed
- **Document & Background Popover Cleanup:** Hides unused **Paper / Canvas Color**, **Pattern**, **Grid Spacing**, and **Grid Opacity** controls in **PDF Only** mode, and hides **Grid Spacing** and **Grid Opacity** whenever the active pattern is **Plain**.

## [0.5.1] - 2026-12-29

### Added
- **PDF-Only Layout Mode:** When a PDF is loaded, **Document & Background → Layout** shows **Infinite** (with side space) and **PDF Only** (focused PDF sheets with no side space). Non-PDF boards keep **Infinite**, **Continuous**, and **Fixed**.

### Fixed
- **Scrollbar & Zoom Page HUD Sync:** Dragging the right vertical scrollbar or zooming now updates `currentPageIdx`, the bottom-left `Page X / N` counter, and the **Document & Background** page indicator & `↑` / `↓` buttons in real time.
- **PDF Jump & Page-Up Viewport Alignment:** Moving a page up or jumping to a page aligns the top of the page cleanly into view.

## [0.5.0] - 2026-12-29

### Added
- **PDF Page Management:** Insert blank pages after the current page (`+ Blank`), reorder pages up/down (`↑` / `↓`, moving annotations along with their page), and delete individual pages (`Del Page`) in **Document & Background**, with full Undo/Redo and `qpdf` vector overlay export support.
- **Zoom-Adaptive PDF Engine & Async Loading:** Keeps original PDF loaded in memory and renders visible pages on demand up to 3600 px wide in an LRU tile cache; imports PDFs in a background thread with a cancellable progress pill.
- **`.slate` v4 PKZIP Archive Format:** Stores `board.json` alongside raw binary images and embedded source PDFs (eliminating Base64 bloat while keeping full backward compatibility with v1–v3 `.slate` files).
- **2D Spatial Grid & Cached Geometry:** Uniform 512 px spatial index and cached item bounds/splines for fast rendering, hit-testing, and erasing on large boards.
- **Inline Text & Sticky-Note Editor:** On-canvas zoom-scaled `QTextEdit` replacing modal `QInputDialog` popups, plus shape Fill Color swatches, Sticky Note color/size controls, Text size/Bold controls, `Page X / N` HUD, `1–8` color hotkeys, `Ctrl+A`, `Shift+Click`, and `Esc`.

### Fixed
- **Full SVG & PNG Export Fidelity:** PNG export captures the entire board/pages instead of clipping to the viewport; SVG export includes triangles, diamonds, arrowheads, rainbow strokes, dashed/dotted styles, bold/multi-line text, and embedded images.
- **Eraser & Resize Accuracy:** Fixed partial-eraser stroke cache invalidation, added fast-swipe interpolation, removed laggy input filtering, and eliminated stroke-padding resize drift.
- **App Menu & Window Icon:** Embedded the app icon in Qt resources and updated `install.sh` to generate multi-size PNGs and refresh KDE/GTK icon caches.

## [0.4.0] - 2026-12-28

### Added
- **Draw-and-Hold shape snapping:** Pause stylus `380 ms` to snap hand-drawn lines (Pen & Highlighter), circles/ellipses, squares/rectangles, and triangles into crisp shapes (`shape_snap` toggle in **Settings → Drawing & Tools**).
- **True vector PDF overlay export (`qpdf`):** Preserves original PDF pages untouched (selectable/searchable text, tiny file size, mixed Portrait/Landscape) and layers only your annotations on top. Falls back cleanly to Ghostscript export if the original PDF is missing.
- **Partial vs Total Eraser mode:** Choose `Total (delete whole stroke)` or `Partial (erase touched part)` in **Settings → Drawing & Tools**; partial mode densifies sparse lines, preserves colors/pressure, and skips locked PDF pages.
- **Full Select tool overhaul:**
  - Freeform **Lasso** + rectangular **Marquee** drawer on active Select button.
  - **≥ 80% coverage threshold** for both Marquee and Lasso so partial grazes aren't accidentally selected.
  - **Copy / Cut / Paste / Duplicate** (`Ctrl+C`, `Ctrl+X`, `Ctrl+V`, `Ctrl+D`) with cascading `(+24, +24)` paste offsets.
  - **Contextual Selection Bar** with quick recolor swatches, `+` custom color picker (auto-contrast text on sticky notes), `Dup`, Bring to Front, Send to Back, and Delete.
  - **Universal Move & 8-Handle Resize:** Drag anywhere inside the selection box (even hollow shapes/groups), resize proportionally with 4 corners (`Shift` for free aspect), and **stretch freely with 4 edge midpoint pills** (`Top`, `Bottom`, `Left`, `Right`) on **all** selections including images.

### Fixed
- **KDE Wayland cursor persistence:** `leaveEvent()` marks cursor dirty and `updateToolCursor(true)` calls `unsetCursor()` before `setCursor()`, forcing KWin to refresh custom cursors after menus, dialogs, popovers, and image inserts. Replaced `Qt::CrossCursor` with a crisp custom high-contrast Plus cursor.
- **Theme/background sync:** Toggling Light/Dark mode now updates the saved `default_bg_color` so reopening Slate never mixes light UI pills with a dark canvas.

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

# Changelog

All notable changes to **Slate** are documented in this file.
Format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and [Semantic Versioning](https://semver.org/).

## [1.0.0] - 2026-12-28

### Added
- Initial standalone **Slate** desktop application built with Python and PyQt6.
- **Rnote-style Document & Layout Modes**: Infinite Canvas, Continuous Pages (auto-expanding), Fixed Pages (`+ Page` & page switcher), and locked PDF Annotate mode.
- Standard page formats (`A4`, `A3`, `A5`, `US Letter`, `US Legal`, `16:9 Slide`, `4:3 Slide`) with Portrait/Landscape orientation and optional page borders.
- **Drawing Tools**: Pressure-sensitive Pen, independent Highlighter (fixed `0.36` opacity, `20–64 px` widths), Rainbow Pen, tapered Laser Pointer, Excalidraw-style tapered Eraser with fade preview and single-step undo.
- **Stylus Integration**: Barrel button & eraser tip hover detection automatically animates the toolbar highlight to Eraser.
- **Shapes, Sticky Notes, Text, and Images**: Drag-and-drop / paste images with aspect-locked corner resize (`Shift` for free resize) and live opacity slider (`10–100%`).
- **Animated Inline Tool Drawer** and **Document & Background Popover** (`Plain`, `Dots`, `Graph`, `Wide`, `Ruled`, `Isometric`, `Blueprint`).
- **Tabbed Settings Dialog**: Document defaults, Appearance (Dark/Light themes, custom Accent Color, movable toolbar), and editable default Pen & Highlighter palettes.
- **Async PDF Import** (`PdfImportWorker` via `pdftoppm`/`pdfinfo`) with progress indicator and Cancel button.
- **Lossless `.slate` v3 Format**: gzip-compressed atomic JSON archive (backward-compatible with v1/v2).
- **Exports**: Vector-safe PDF (`Ctrl+E`) with exact image opacity, PNG, and SVG.
- **Packaging**: Arch Linux `.pkg.tar.zst`, universal `.tar.gz`, and AppDir staging script (`packaging/build_appimage.sh`).

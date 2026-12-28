# Changelog

All notable changes to **Slate** are documented in this file.
Format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and [Semantic Versioning](https://semver.org/).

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

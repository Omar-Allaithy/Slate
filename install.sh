#!/usr/bin/env bash
set -euo pipefail

PREFIX="${PREFIX:-$HOME/.local}"
ROOT="$(cd "$(dirname "$0")" && pwd)"

echo "Building Slate C++20/Qt6..."
cmake -B "$ROOT/build-install" -S "$ROOT" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX"
cmake --build "$ROOT/build-install" -j"$(nproc)"
cmake --install "$ROOT/build-install"

# Keep desktop/icon/mime caches up to date so DE launchers always display the app icon
ICON_BASE="$PREFIX/share/icons/hicolor"
if command -v python3 >/dev/null 2>&1 && [[ -f "$ROOT/packaging/slate-whiteboard.svg" ]]; then
    python3 - "$ROOT/packaging/slate-whiteboard.svg" "$ICON_BASE" <<'PYEOF' || true
import os, sys
try:
    from PyQt6.QtGui import QImage, QPainter
    from PyQt6.QtSvg import QSvgRenderer
    from PyQt6.QtCore import Qt
    svg_path, icon_base = sys.argv[1], sys.argv[2]
    renderer = QSvgRenderer(svg_path)
    if renderer.isValid():
        for sz in (48, 64, 128, 256):
            out_dir = os.path.join(icon_base, f"{sz}x{sz}", "apps")
            os.makedirs(out_dir, exist_ok=True)
            img = QImage(sz, sz, QImage.Format.Format_ARGB32_Premultiplied)
            img.fill(Qt.GlobalColor.transparent)
            p = QPainter(img)
            p.setRenderHint(QPainter.RenderHint.Antialiasing, True)
            renderer.render(p)
            p.end()
            img.save(os.path.join(out_dir, "slate-whiteboard.png"), "PNG")
except Exception:
    pass
PYEOF
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1 && [[ -d "$ICON_BASE" ]]; then
    gtk-update-icon-cache -f -t "$ICON_BASE" >/dev/null 2>&1 || true
fi
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$PREFIX/share/applications" >/dev/null 2>&1 || true
fi
if command -v update-mime-database >/dev/null 2>&1; then
    update-mime-database "$PREFIX/share/mime" >/dev/null 2>&1 || true
fi
if command -v kbuildsycoca6 >/dev/null 2>&1; then
    kbuildsycoca6 --noincremental >/dev/null 2>&1 || true
fi

echo "Installed Slate to $PREFIX/bin/slate"

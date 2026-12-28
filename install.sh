#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
PREFIX="${PREFIX:-$HOME/.local}"
APP_DIR="$PREFIX/share/slate-whiteboard"

mkdir -p "$PREFIX/bin" "$APP_DIR" "$PREFIX/share/applications" "$PREFIX/share/icons/hicolor/scalable/apps"
rm -rf "$APP_DIR/slate"
cp -r "$ROOT/slate" "$APP_DIR/"
cp "$ROOT/packaging/slate-whiteboard.svg" "$PREFIX/share/icons/hicolor/scalable/apps/slate-whiteboard.svg"

cat > "$PREFIX/bin/slate" <<EOF
#!/usr/bin/env bash
export PYTHONPATH="$APP_DIR\${PYTHONPATH:+:\$PYTHONPATH}"
exec python3 -m slate.main "\$@"
EOF
chmod +x "$PREFIX/bin/slate"

sed "s|^Exec=.*|Exec=$PREFIX/bin/slate %f|" "$ROOT/packaging/slate-whiteboard.desktop" > "$PREFIX/share/applications/slate-whiteboard.desktop"
command -v update-desktop-database >/dev/null && update-desktop-database "$PREFIX/share/applications" || true
echo "Installed Slate to $PREFIX/bin/slate"

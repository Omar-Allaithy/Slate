#!/usr/bin/env bash
set -euo pipefail
# Builds a Slate AppImage once appimagetool is available in PATH.
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
APPDIR="$ROOT/build/Slate.AppDir"
mkdir -p "$ROOT/dist"
rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/lib/slate-whiteboard" "$APPDIR/usr/share/applications" "$APPDIR/usr/share/icons/hicolor/scalable/apps"

cp -r "$ROOT/slate" "$APPDIR/usr/lib/slate-whiteboard/"
cp "$ROOT/packaging/slate-whiteboard.desktop" "$APPDIR/slate-whiteboard.desktop"
cp "$ROOT/packaging/slate-whiteboard.desktop" "$APPDIR/usr/share/applications/slate-whiteboard.desktop"
cp "$ROOT/packaging/slate-whiteboard.svg" "$APPDIR/slate-whiteboard.svg"
cp "$ROOT/packaging/slate-whiteboard.svg" "$APPDIR/usr/share/icons/hicolor/scalable/apps/slate-whiteboard.svg"

cat > "$APPDIR/AppRun" <<'EOF'
#!/usr/bin/env bash
HERE="$(dirname "$(readlink -f "$0")")"
export PYTHONPATH="$HERE/usr/lib/slate-whiteboard${PYTHONPATH:+:$PYTHONPATH}"
exec python3 -m slate.main "$@"
EOF
chmod +x "$APPDIR/AppRun"

if ! command -v appimagetool >/dev/null; then
    echo "appimagetool not found. AppDir staged cleanly at: $APPDIR"
    echo "Install appimagetool and run: ARCH=x86_64 appimagetool \"$APPDIR\" \"$ROOT/dist/Slate-1.0.0-x86_64.AppImage\""
    exit 0
fi

ARCH=x86_64 appimagetool "$APPDIR" "$ROOT/dist/Slate-1.0.0-x86_64.AppImage"

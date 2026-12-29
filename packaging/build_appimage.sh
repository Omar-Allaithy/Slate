#!/usr/bin/env bash
set -euo pipefail

VERSION="0.6.0"
ARCH="x86_64"
REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
APPDIR="$REPO_ROOT/build/Slate.AppDir"
DIST="$REPO_ROOT/dist"
UPDATE_INFO="gh-releases-zsync|Omar-Allaithy|Slate|latest|Slate-*-${ARCH}.AppImage.zsync"
OUT_APPIMAGE="$DIST/Slate-${VERSION}-${ARCH}.AppImage"

mkdir -p "$DIST"

echo "1) Building native C++20/Qt6 Slate ${VERSION}..."
cmake -B "$REPO_ROOT/build-cpp" -S "$REPO_ROOT" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "$REPO_ROOT/build-cpp" -j"$(nproc)"

echo "2) Staging AppDir..."
rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/share/applications" "$APPDIR/usr/share/icons/hicolor/scalable/apps"
DESTDIR="$APPDIR" cmake --install "$REPO_ROOT/build-cpp"

cat > "$APPDIR/AppRun" <<'EOF'
#!/usr/bin/env bash
HERE="$(dirname "$(readlink -f "$0")")"
if [[ -d "$HERE/usr/lib" ]]; then
    export LD_LIBRARY_PATH="$HERE/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi
if [[ -d "$HERE/usr/plugins" ]]; then
    export QT_PLUGIN_PATH="$HERE/usr/plugins${QT_PLUGIN_PATH:+:$QT_PLUGIN_PATH}"
fi
exec "$HERE/usr/bin/slate" "$@"
EOF
chmod +x "$APPDIR/AppRun"

cp "$REPO_ROOT/packaging/slate-whiteboard.desktop" "$APPDIR/slate-whiteboard.desktop"
cp "$REPO_ROOT/packaging/slate-whiteboard.svg" "$APPDIR/slate-whiteboard.svg"
ln -sf "slate-whiteboard.svg" "$APPDIR/.DirIcon"

# Bundle Qt6 runtime & plugins when linuxdeploy is installed so AppImage is distro-portable
if command -v linuxdeploy >/dev/null 2>&1; then
    echo "2b) Bundling shared libraries via linuxdeploy..."
    if command -v qpdf >/dev/null 2>&1; then
        cp "$(command -v qpdf)" "$APPDIR/usr/bin/qpdf"
    fi
    EXTRA_QT_PLUGIN=""
    if command -v linuxdeploy-plugin-qt >/dev/null 2>&1; then
        EXTRA_QT_PLUGIN="--plugin qt"
    fi
    # shellcheck disable=SC2086
    linuxdeploy --appdir "$APPDIR" --executable "$APPDIR/usr/bin/slate" $EXTRA_QT_PLUGIN || true
fi

echo "3) Locating appimagetool..."
APPIMAGETOOL="${APPIMAGETOOL:-}"
if [[ -z "$APPIMAGETOOL" ]] && command -v appimagetool >/dev/null 2>&1; then
    APPIMAGETOOL="$(command -v appimagetool)"
fi

if [[ -n "$APPIMAGETOOL" ]]; then
    echo "4) Packing updatable AppImage with embedded Gear Lever / zsync update info..."
    echo "   UPDATE_INFO=$UPDATE_INFO"
    (cd "$DIST" && ARCH="$ARCH" "$APPIMAGETOOL" --updateinformation "$UPDATE_INFO" "$APPDIR" "$OUT_APPIMAGE")
    ls -lh "$DIST"/Slate-"${VERSION}"-"${ARCH}".AppImage*
else
    echo "appimagetool not found; AppDir staged cleanly at $APPDIR"
    exit 1
fi

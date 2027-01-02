#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
VERSION="${VERSION:-$(sed -n 's/^project(Slate VERSION \([0-9.]*\) .*/\1/p' "$REPO_ROOT/CMakeLists.txt" | head -n1)}"
VERSION="${VERSION:-1.0.0}"
ARCH="x86_64"
APPDIR="$REPO_ROOT/build/Slate.AppDir"
DIST="$REPO_ROOT/dist"
TOOLS_DIR="${SLATE_TOOLS_DIR:-$HOME/.cache/slate-tools}"
UPDATE_INFO="gh-releases-zsync|qntrch|Slate|latest|Slate-*-${ARCH}.AppImage.zsync"
OUT_APPIMAGE="$DIST/Slate-${VERSION}-${ARCH}.AppImage"

mkdir -p "$DIST" "$TOOLS_DIR"

echo "1) Building native C++20/Qt6 Slate ${VERSION}..."
cmake -B "$REPO_ROOT/build-cpp" -S "$REPO_ROOT" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "$REPO_ROOT/build-cpp" -j"$(nproc)"

echo "2) Staging AppDir..."
rm -rf "$APPDIR"
DESTDIR="$APPDIR" cmake --install "$REPO_ROOT/build-cpp"

# Ensure external qpdf binary is bundled for lossless PDF overlay exports across all distros
if command -v qpdf >/dev/null 2>&1; then
    mkdir -p "$APPDIR/usr/bin"
    cp "$(command -v qpdf)" "$APPDIR/usr/bin/qpdf"
    chmod +x "$APPDIR/usr/bin/qpdf"
fi

cp "$REPO_ROOT/packaging/slate-whiteboard.desktop" "$APPDIR/slate-whiteboard.desktop"
cp "$REPO_ROOT/packaging/icons/256x256/apps/slate-whiteboard.png" "$APPDIR/slate-whiteboard.png"
ln -sf "slate-whiteboard.png" "$APPDIR/.DirIcon"

# Locate or fetch linuxdeploy + linuxdeploy-plugin-qt + appimagetool (mandatory for universal AppImage!)
fetch_tool() {
    local name="$1"
    local url="$2"
    local dst="$TOOLS_DIR/$name"
    if [[ ! -x "$dst" ]]; then
        echo "   Downloading $name into $TOOLS_DIR..." >&2
        curl -fsSL -o "$dst" "$url"
        chmod +x "$dst"
    fi
    echo "$dst"
}

LINUXDEPLOY="${LINUXDEPLOY:-$(command -v linuxdeploy || true)}"
if [[ -z "$LINUXDEPLOY" ]]; then
    LINUXDEPLOY="$(fetch_tool "linuxdeploy-${ARCH}.AppImage" "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-${ARCH}.AppImage")"
fi

LINUXDEPLOY_QT="${LINUXDEPLOY_QT:-$(command -v linuxdeploy-plugin-qt || true)}"
if [[ -z "$LINUXDEPLOY_QT" ]]; then
    LINUXDEPLOY_QT="$(fetch_tool "linuxdeploy-plugin-qt-${ARCH}.AppImage" "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-${ARCH}.AppImage")"
fi

APPIMAGETOOL="${APPIMAGETOOL:-$(command -v appimagetool || true)}"
if [[ -z "$APPIMAGETOOL" && -x "$TOOLS_DIR/appimagetool" ]]; then
    APPIMAGETOOL="$TOOLS_DIR/appimagetool"
fi
if [[ -z "$APPIMAGETOOL" ]]; then
    APPIMAGETOOL="$(fetch_tool "appimagetool-${ARCH}.AppImage" "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-${ARCH}.AppImage")"
fi

# Add tools dir to PATH and extract AppImages when FUSE is unavailable (containers/CI)
DEPLOY_WORK="$(mktemp -d)"
trap 'rm -rf "$DEPLOY_WORK"' EXIT
extract_or_link() {
    local bin="$1"
    local cmd_name="$2"
    if [[ "$bin" == *.AppImage ]] || file "$bin" 2>/dev/null | grep -qi "AppImage"; then
        (cd "$DEPLOY_WORK" && "$bin" --appimage-extract >/dev/null && mv squashfs-root "dir_${cmd_name}")
        ln -sf "$DEPLOY_WORK/dir_${cmd_name}/AppRun" "$DEPLOY_WORK/$cmd_name"
    else
        ln -sf "$bin" "$DEPLOY_WORK/$cmd_name"
    fi
}
extract_or_link "$LINUXDEPLOY" "linuxdeploy"
extract_or_link "$LINUXDEPLOY_QT" "linuxdeploy-plugin-qt"
extract_or_link "$APPIMAGETOOL" "appimagetool"
export PATH="$DEPLOY_WORK:$PATH"

# Detect real QMAKE and Qt plugins dir
REAL_QMAKE="${QMAKE:-}"
if [[ -z "$REAL_QMAKE" ]]; then
    for qm in qmake6 qmake-qt6 qmake /usr/lib/qt6/bin/qmake /usr/lib/qt6/bin/qmake6; do
        if command -v "$qm" >/dev/null 2>&1; then
            REAL_QMAKE="$(command -v "$qm")"
            break
        fi
    done
fi
QT_PLUGINS_DIR=""
if [[ -n "$REAL_QMAKE" ]]; then
    QT_PLUGINS_DIR="$("$REAL_QMAKE" -query QT_INSTALL_PLUGINS 2>/dev/null || true)"
    QT_LIBS_DIR="$("$REAL_QMAKE" -query QT_INSTALL_LIBS 2>/dev/null || true)"
    if [[ -n "$QT_LIBS_DIR" && -d "$QT_LIBS_DIR" ]]; then
        export LD_LIBRARY_PATH="$QT_LIBS_DIR:${LD_LIBRARY_PATH:-}"
    fi
fi

# Create clean Qt plugins view omitting third-party KDE kimg_* codecs that break portability or bloat AppImage
if [[ -n "$REAL_QMAKE" && -n "$QT_PLUGINS_DIR" && -d "$QT_PLUGINS_DIR" ]]; then
    CLEAN_PLUGINS="$DEPLOY_WORK/qt_plugins"
    mkdir -p "$CLEAN_PLUGINS"
    for pdir in "$QT_PLUGINS_DIR"/*; do
        [[ -e "$pdir" ]] || continue
        bname="$(basename "$pdir")"
        if [[ "$bname" == "imageformats" ]]; then
            mkdir -p "$CLEAN_PLUGINS/imageformats"
            for so in "$pdir"/libq*.so; do
                [[ -e "$so" ]] && ln -sf "$so" "$CLEAN_PLUGINS/imageformats/$(basename "$so")"
            done
        elif [[ "$bname" == "platforms" || "$bname" == "iconengines" || "$bname" == "platforminputcontexts" || "$bname" == "xcbglintegrations" || "$bname" == wayland-* || "$bname" == "tls" || "$bname" == "styles" ]]; then
            mkdir -p "$CLEAN_PLUGINS/$bname"
            for so in "$pdir"/*.so; do
                [[ -e "$so" ]] || continue
                # Keep desktop/headless plugins lightweight & portable
                if [[ "$bname" == "platforms" && "$(basename "$so")" != libqxcb* && "$(basename "$so")" != libqwayland* && "$(basename "$so")" != libqoffscreen* ]]; then
                    continue
                fi
                ln -sf "$so" "$CLEAN_PLUGINS/$bname/$(basename "$so")"
            done
        fi
    done
    cat > "$DEPLOY_WORK/qmake" <<QMEOF
#!/usr/bin/env bash
if [[ "\${1:-}" == "-query" && -z "\${2:-}" ]]; then
    "$REAL_QMAKE" -query | sed "s|^QT_INSTALL_PLUGINS:.*|QT_INSTALL_PLUGINS:$CLEAN_PLUGINS|"
    exit 0
fi
if [[ "\${1:-}" == "-query" && "\${2:-}" == "QT_INSTALL_PLUGINS" ]]; then
    echo "$CLEAN_PLUGINS"
    exit 0
fi
exec "$REAL_QMAKE" "\$@"
QMEOF
    chmod +x "$DEPLOY_WORK/qmake"
    ln -sf "$DEPLOY_WORK/qmake" "$DEPLOY_WORK/qmake6"
    export QMAKE="$DEPLOY_WORK/qmake"
fi

echo "3) Bundling Qt6 (Core/Gui/Widgets/Svg/Pdf/Wayland/XCB) + qpdf libs via linuxdeploy..."
export EXTRA_QT_MODULES="svg;pdf"
PLAT_PLUGINS=()
for cand in libqxcb.so libqwayland.so libqwayland-generic.so libqwayland-egl.so libqoffscreen.so; do
    if [[ -n "$QT_PLUGINS_DIR" && -f "$QT_PLUGINS_DIR/platforms/$cand" ]]; then
        PLAT_PLUGINS+=("$cand")
    fi
done
if [[ ${#PLAT_PLUGINS[@]} -gt 0 ]]; then
    export EXTRA_PLATFORM_PLUGINS
    EXTRA_PLATFORM_PLUGINS="$(IFS=';'; echo "${PLAT_PLUGINS[*]}")"
fi
export NO_STRIP=1

# Bundle both slate and qpdf shared library deps cleanly
QPDF_ARG=""
if [[ -x "$APPDIR/usr/bin/qpdf" ]]; then
    QPDF_ARG="--executable=$APPDIR/usr/bin/qpdf"
fi
"$DEPLOY_WORK/linuxdeploy" \
    --appdir "$APPDIR" \
    --executable "$APPDIR/usr/bin/slate" \
    $QPDF_ARG \
    --desktop-file "$APPDIR/usr/share/applications/slate-whiteboard.desktop" \
    --icon-file "$REPO_ROOT/packaging/icons/256x256/apps/slate-whiteboard.png" \
    --plugin qt

# Verify QtPdf & QtSvg libraries actually made it inside AppDir
if ! find "$APPDIR/usr/lib" -maxdepth 2 -name "libQt6Pdf*" | grep -q .; then
    echo "ERROR: libQt6Pdf missing from AppDir after linuxdeploy!" >&2
    exit 1
fi

# Restore PNG .DirIcon (linuxdeploy may drop SVG symlinks) and write portable AppRun
cp "$REPO_ROOT/packaging/icons/256x256/apps/slate-whiteboard.png" "$APPDIR/slate-whiteboard.png"
rm -f "$APPDIR/.DirIcon" "$APPDIR/slate-whiteboard.svg"
ln -sf "slate-whiteboard.png" "$APPDIR/.DirIcon"
rm -f "$APPDIR/AppRun"
cat > "$APPDIR/AppRun" <<'EOF'
#!/usr/bin/env bash
HERE="$(dirname "$(readlink -f "$0")")"
export PATH="$HERE/usr/bin:${PATH:-}"
export LD_LIBRARY_PATH="$HERE/usr/lib:${LD_LIBRARY_PATH:-}"
export QT_PLUGIN_PATH="$HERE/usr/plugins"
export XDG_DATA_DIRS="$HERE/usr/share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
exec "$HERE/usr/bin/slate" "$@"
EOF
chmod +x "$APPDIR/AppRun"

echo "4) Packing updatable AppImage + zsync..."
rm -f "$OUT_APPIMAGE" "${OUT_APPIMAGE}.zsync"
(cd "$DIST" && ARCH="$ARCH" "$DEPLOY_WORK/appimagetool" --updateinformation "$UPDATE_INFO" "$APPDIR" "$OUT_APPIMAGE")
ls -lh "$OUT_APPIMAGE" "${OUT_APPIMAGE}.zsync"

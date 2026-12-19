#!/bin/bash
# Build SmartNVMe as an AppImage (manual Qt bundling, no linuxdeploy strip issues).
# Usage: ./packaging/build-appimage.sh [output-dir]
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$ROOT/dist}"
VERSION="$(sed -n 's/^project(smartnvme VERSION \([0-9.]*\).*/\1/p' "$ROOT/CMakeLists.txt")"
[ -n "$VERSION" ] || { echo "could not determine version from CMakeLists.txt" >&2; exit 1; }
BUILD="$ROOT/build"
APPDIR="$BUILD/AppDir"
LIB="$APPDIR/usr/lib"
PLUGINS="$APPDIR/usr/plugins"
TOOLS="$BUILD/appimage-tools"

# glibc/core system libs we deliberately leave to the host runtime.
EXCLUDE_RE='^(linux-vdso|ld-linux|libc\.so|libm\.so|libpthread|libdl|librt|libresolv|libnsl|libutil|libcrypt|libselinux|libsepol|libpcre|libz\.so|liblzma|libbz2|libuuid|libudev|libcap|libargon2|libgcc_s|libstdc\+\+)'

mkdir -p "$TOOLS"
fetch() {
    [ -x "$TOOLS/$2" ] || { curl -sLo "$TOOLS/$2" "$1" && chmod +x "$TOOLS/$2"; }
}
fetch https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage appimagetool

AI=( "$TOOLS/appimagetool" )
if ! fusermount3 --version >/dev/null 2>&1 && ! fusermount --version >/dev/null 2>&1; then
    # No FUSE here: run via self-extraction.
    export APPIMAGE_EXTRACT_AND_RUN=1
    AI=( "$TOOLS/appimagetool" --appimage-extract-and-run )
fi

# --- Build the app ---
cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$BUILD" -j"$(nproc)" >/dev/null

# --- Assemble AppDir ---
rm -rf "$APPDIR"
mkdir -p "$LIB" "$PLUGINS/platforms" "$PLUGINS/xcbglintegrations" \
         "$APPDIR/usr/bin" "$APPDIR/usr/share/icons/hicolor/256x256/apps" \
         "$APPDIR/usr/share/applications"
cp "$BUILD/smartnvme" "$APPDIR/usr/bin/"
cp "$ROOT/packaging/smartnvme.desktop" "$APPDIR/"
cp "$ROOT/packaging/smartnvme.desktop" "$APPDIR/usr/share/applications/"
cp "$ROOT/packaging/smartnvme.png" "$APPDIR/"
cp "$ROOT/packaging/smartnvme.png" "$APPDIR/usr/share/icons/hicolor/256x256/apps/"
ln -sf smartnvme.png "$APPDIR/.DirIcon"

# --- Bundle a library (and its un-bundled dependencies), recursively ---
declare -A SEEN
bundle_lib() { # path
    local src; src="$(readlink -f "$1")"
    [ -n "${SEEN[$src]:-}" ] && return 0
    SEEN[$src]=1
    case "$src" in
        /lib64/ld-*|*/libc.so*|*/libm.so*|*/libpthread*|*/libdl.so*|*/librt.so*) return 0 ;;
    esac
    local base; base="$(basename "$src")"
    if [[ "$base" =~ $EXCLUDE_RE ]]; then return 0; fi
    # Skip if the host copy is just a glibc-internal piece we don't ship.
    cp -a "$src" "$LIB/$base" 2>/dev/null || return 0
    patchelf --set-rpath '$ORIGIN' "$LIB/$base" 2>/dev/null || true
    local dep
    while read -r dep; do
        case "$dep" in
            /*) bundle_lib "$dep" ;;
        esac
    done < <(ldd "$src" 2>/dev/null | awk '{ if ($2 ~ /^\//) print $2; else print $1 }' | sort -u)
    # re-resolve deps against the bundled copy so we follow bundled rpaths too
    while read -r dep; do
        case "$dep" in
            "$LIB"/*) bundle_lib "$dep" ;;
        esac
    done < <(ldd "$LIB/$base" 2>/dev/null | awk '{print $3}' | sort -u)
}

# App binary + its Qt deps
bundle_lib "$APPDIR/usr/bin/smartnvme"
patchelf --set-rpath '$ORIGIN/../lib' "$APPDIR/usr/bin/smartnvme"

# xcb platform plugin + GL integrations + their deps
for plug in /usr/lib64/qt5/plugins/platforms/libqxcb.so \
            /usr/lib64/qt5/plugins/xcbglintegrations/libqxcb-egl-integration.so \
            /usr/lib64/qt5/plugins/xcbglintegrations/libqxcb-glx-integration.so; do
    [ -f "$plug" ] || continue
    dest="$PLUGINS/$(dirname "${plug#/usr/lib64/qt5/plugins/}")"
    mkdir -p "$dest"
    cp -a "$plug" "$dest/"
    bundle_lib "$plug"
done
# Plugins load deps from the app lib dir at runtime via rpath.
find "$PLUGINS" -name '*.so' -exec patchelf --set-rpath '$ORIGIN/../../../lib' {} \;

# --- AppRun ---
cat > "$APPDIR/AppRun" <<'EOF'
#!/bin/bash
SELF="$(readlink -f "$0")"
HERE="$(dirname "$SELF")"
export LD_LIBRARY_PATH="$HERE/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$HERE/usr/plugins"
export QML2_IMPORT_PATH="$HERE/usr/qml"
exec "$HERE/usr/bin/smartnvme" "$@"
EOF
chmod +x "$APPDIR/AppRun"

# --- Desktop integration niceties ---
mkdir -p "$APPDIR/usr/share/metainfo"

# --- Pack ---
mkdir -p "$OUT"
ARCH=x86_64 "${AI[@]}" "$APPDIR" "$OUT/SmartNVMe-${VERSION}-x86_64.AppImage"
chmod +x "$OUT/SmartNVMe-${VERSION}-x86_64.AppImage"
echo "Built: $OUT/SmartNVMe-${VERSION}-x86_64.AppImage"
#!/bin/sh
# Builds XScript_Studio-<version>-x86_64.AppImage with linuxdeploy + its Qt plugin.
#   make-appimage.sh [build-dir]        (build-dir: an existing Release build, default ./build-studio)
# Needs linuxdeploy and linuxdeploy-plugin-qt on the PATH (or LINUXDEPLOY=/path/to/linuxdeploy-x86_64.AppImage),
# with qmake6 from the Qt 6 you built with on the PATH (or QMAKE=/path/to/qmake6).
set -e
here="$(cd "$(dirname "$0")" && pwd)"
studio="$here/../.."
build="${1:-$studio/build-studio}"
ver="$(sed -n 's/.*XSTUDIO_VERSION *"\([^"]*\)".*/\1/p' "$studio/src/Version.h")"
ld="${LINUXDEPLOY:-linuxdeploy}"
[ -x "$build/XScriptStudio" ] || { echo "Build XScriptStudio first (no $build/XScriptStudio)" >&2; exit 1; }

app="$build/AppDir"
rm -rf "$app"
# the program looks for config/, xml/, data/, locale/ next to itself, so everything goes into usr/bin
cmake --install "$build" --prefix "$app/usr/bin"
mkdir -p "$app/usr/share/metainfo"

sed 's|^Exec=.*|Exec=XScriptStudio %f|' "$here/xscript-studio.desktop" > "$build/xscript-studio.desktop"
export VERSION="$ver" QMAKE="${QMAKE:-qmake6}"
cd "$build"
"$ld" --appdir "$app" --plugin qt \
  --executable "$app/usr/bin/XScriptStudio" \
  --desktop-file "$build/xscript-studio.desktop" \
  --icon-file "$studio/resources/xs-512.png" --icon-filename xscript-studio \
  --output appimage
echo "Done: $(ls "$build"/*.AppImage)"

#!/bin/sh
# Desktop integration for an XScript Studio folder: command, menu entry, icon and .xsproj file type.
#   integration.sh install <folder>    (default folder: the folder above this script)
#   integration.sh remove
# The .deb/.rpm run this for you; run it by hand (as root) for the tar.gz.  Without root use --user.
set -e
action="${1:-install}"; shift || true
user=0; [ "${1:-}" = "--user" ] && { user=1; shift; }
here="$(cd "$(dirname "$0")" && pwd)"
app="${1:-$(dirname "$here")}"

if [ "$user" = 1 ]; then
  bin="$HOME/.local/bin"; share="$HOME/.local/share"
else
  bin=/usr/bin; share=/usr/share
fi

case "$action" in
install)
  exe="$app/XScriptStudio"
  [ -x "$exe" ] || { echo "XScriptStudio not found in $app" >&2; exit 1; }
  mkdir -p "$bin" "$share/applications" "$share/mime/packages" "$share/icons/hicolor/512x512/apps" "$share/icons/hicolor/64x64/apps"
  ln -sf "$exe" "$bin/xscript-studio"
  sed "s|^Exec=.*|Exec=$exe %f|" "$app/integration/xscript-studio.desktop" > "$share/applications/xscript-studio.desktop"
  cp "$app/integration/xscript-studio-mime.xml" "$share/mime/packages/xscript-studio.xml"
  cp "$app/integration/xs-512.png" "$share/icons/hicolor/512x512/apps/xscript-studio.png"
  cp "$app/integration/xs-64.png"  "$share/icons/hicolor/64x64/apps/xscript-studio.png"
  ;;
remove)
  rm -f "$bin/xscript-studio" "$share/applications/xscript-studio.desktop" "$share/mime/packages/xscript-studio.xml" \
        "$share/icons/hicolor/512x512/apps/xscript-studio.png" "$share/icons/hicolor/64x64/apps/xscript-studio.png"
  ;;
*) echo "usage: $0 install|remove [--user] [folder]" >&2; exit 2;;
esac
# refresh the caches (all best effort)
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$share/applications" >/dev/null 2>&1 || true
command -v update-mime-database    >/dev/null 2>&1 && update-mime-database "$share/mime" >/dev/null 2>&1 || true
command -v gtk-update-icon-cache   >/dev/null 2>&1 && gtk-update-icon-cache -q -t "$share/icons/hicolor" >/dev/null 2>&1 || true
exit 0

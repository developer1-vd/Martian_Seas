#!/bin/sh
# Adds Martian Seas (both versions) to your applications menu, with its icon.
# Run it from the unzipped folder; run it again if you move the folder.
#   ./install-desktop-entry.sh            add the menu entries
#   ./install-desktop-entry.sh --remove   take them away again
set -e
here=$(cd "$(dirname "$0")" && pwd)
data="${XDG_DATA_HOME:-$HOME/.local/share}"
apps="$data/applications"
icons="$data/icons/hicolor/256x256/apps"

if [ "$1" = "--remove" ]; then
    rm -f "$apps/martian-seas.desktop" "$apps/martian-seas-vulkan.desktop" "$icons/martian-seas.png"
    echo "Removed Martian Seas from the applications menu."
    exit 0
fi

mkdir -p "$apps" "$icons"
cp "$here/assets/icon/martian_seas_256.png" "$icons/martian-seas.png"

entry() {  # file, name, program, comment
    cat > "$apps/$1" <<DESKTOP
[Desktop Entry]
Type=Application
Name=$2
Comment=$4
Exec="$here/$3"
Path=$here
Icon=martian-seas
Terminal=false
Categories=Game;ActionGame;
StartupWMClass=Martian Seas
DESKTOP
    chmod +x "$apps/$1"
}
entry martian-seas.desktop "Martian Seas" martian_seas "A shooter on the red planet"
entry martian-seas-vulkan.desktop "Martian Seas (Vulkan)" martian_seas_vk "A shooter on the red planet, drawn with Vulkan"

command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$apps" >/dev/null 2>&1 || true
command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q "$data/icons/hicolor" >/dev/null 2>&1 || true
echo "Added Martian Seas to the applications menu."

#!/usr/bin/env bash
# Installs FrameAwake for the current user on the Steam Frame (no root needed).
# Run from the unpacked package folder. Running it again updates in place.
set -euo pipefail

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEST="$HOME/.local/share/frameawake"
BIN="$HOME/.local/bin"
APPS="$HOME/.local/share/applications"
DESK="$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/Desktop")"
CONF="${XDG_CONFIG_HOME:-$HOME/.config}/frameawake"

# Close a running window first (it puts SteamVR back as it closes).
pkill -TERM -x frameawake 2>/dev/null || true
for _ in $(seq 1 50); do pgrep -x frameawake >/dev/null || break; sleep 0.1; done

mkdir -p "$DEST" "$BIN" "$APPS" "$DESK"
install -m 755 "$SRC/frameawake" "$DEST/frameawake.new" && mv -f "$DEST/frameawake.new" "$DEST/frameawake"
install -m 644 "$SRC/icon.png" "$DEST/icon.png"
install -m 755 "$SRC/uninstall.sh" "$SRC/update.sh" "$DEST/"
ln -sfn "$DEST/frameawake" "$BIN/frameawake"

entry="[Desktop Entry]
Type=Application
Name=FrameAwake
GenericName=Headset always worn
Comment=Keeps the Steam Frame awake when you take it off
Exec=$DEST/frameawake
Icon=$DEST/icon.png
StartupWMClass=FrameAwake
Terminal=false
Categories=Utility;
StartupNotify=false"
printf '%s\n' "$entry" > "$DESK/frameawake.desktop"
printf '%s\n' "$entry" > "$APPS/frameawake.desktop"
chmod +x "$DESK/frameawake.desktop"
command -v gio >/dev/null && gio set "$DESK/frameawake.desktop" metadata::trusted true 2>/dev/null || true

# Earlier version (software-vr-always-worn console script): take over its saved
# original SteamVR values so that turning FrameAwake off still restores them, then
# remove it.
OLD="$HOME/.local/share/software-vr-always-worn"
if [ -f "$OLD/state.json" ] && [ ! -f "$CONF/original.json" ]; then
  mkdir -p "$CONF"
  python3 - "$OLD/state.json" "$CONF" <<'PY'
import json, sys
old = json.load(open(sys.argv[1]))
orig = old.get("original", {})
out = {
    "settings_file": old.get("file", ""),
    "file_existed": old.get("file_existed", True),
    "turnOffScreensTimeout": orig.get("power.turnOffScreensTimeout", {"present": False}),
    "pauseCompositorOnStandby": orig.get("power.pauseCompositorOnStandby", {"present": False}),
}
json.dump(out, open(sys.argv[2] + "/original.json", "w"), indent=2)
json.dump({"enabled": True, "timeout_minutes": 0}, open(sys.argv[2] + "/config.json", "w"), indent=2)
PY
  echo "Settings taken over from software-vr-always-worn."
fi
rm -rf "$OLD"
rm -f "$DESK/software-vr-always-worn.desktop" "$APPS/software-vr-always-worn.desktop"

# With "Start with the headset" on, the service brings the settings back (it was
# stopped with the window above). Otherwise FrameAwake works only while its
# window is open, so SteamVR keeps its own behaviour until then.
UNIT_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
if [ -e "$UNIT_DIR/steamvr.service.wants/frameawake-autostart.service" ]; then
  "$DEST/frameawake" autostart on >/dev/null 2>&1 || true  # rewrites the unit for this version
else
  "$DEST/frameawake" release >/dev/null 2>&1 || true
fi

echo "FrameAwake installed: desktop shortcut and + menu, command: $BIN/frameawake"

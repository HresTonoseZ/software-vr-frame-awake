#!/usr/bin/env bash
# Removes FrameAwake: puts SteamVR's settings back as they were, then deletes the
# program, shortcuts and FrameAwake's own settings. Nothing else is touched.
set -uo pipefail

DEST="$HOME/.local/share/frameawake"
BIN="$HOME/.local/bin"
APPS="$HOME/.local/share/applications"
DESK="$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/Desktop")"
CONF="${XDG_CONFIG_HOME:-$HOME/.config}/frameawake"

# Close the window first (it puts SteamVR back as it closes).
pkill -TERM -x frameawake 2>/dev/null || true
for _ in $(seq 1 50); do pgrep -x frameawake >/dev/null || break; sleep 0.1; done

if [ -x "$DEST/frameawake" ]; then
  "$DEST/frameawake" autostart off >/dev/null 2>&1 || true
  if ! "$DEST/frameawake" restore >/dev/null 2>&1; then
    echo "Could not put SteamVR's settings back; FrameAwake was not removed." >&2
    exit 1
  fi
fi

rm -f "$DESK/frameawake.desktop" "$APPS/frameawake.desktop"
if [ -L "$BIN/frameawake" ] && [ "$(readlink "$BIN/frameawake")" = "$DEST/frameawake" ]; then
  rm -f "$BIN/frameawake"
fi
rm -rf "$DEST" "$CONF"

command -v notify-send >/dev/null && notify-send -i dialog-information "FrameAwake" "FrameAwake removed, SteamVR settings restored" 2>/dev/null || true
echo "FrameAwake removed, SteamVR settings restored."

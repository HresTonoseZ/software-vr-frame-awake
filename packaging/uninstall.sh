#!/usr/bin/env bash
# Removes FrameAwake: puts SteamVR's settings back as they were, then deletes the
# program, shortcuts and FrameAwake's own settings. Nothing else is touched.
set -uo pipefail

DEST="$HOME/.local/share/frameawake"
BIN="$HOME/.local/bin"
APPS="$HOME/.local/share/applications"
DESK="$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/Desktop")"
CONF="${XDG_CONFIG_HOME:-$HOME/.config}/frameawake"

if [ -x "$DEST/frameawake" ]; then
  if ! "$DEST/frameawake" restore >/dev/null 2>&1; then
    echo "Не удалось вернуть настройки SteamVR; FrameAwake не удалён." >&2
    exit 1
  fi
fi

rm -f "$DESK/frameawake.desktop" "$APPS/frameawake.desktop"
if [ -L "$BIN/frameawake" ] && [ "$(readlink "$BIN/frameawake")" = "$DEST/frameawake" ]; then
  rm -f "$BIN/frameawake"
fi
rm -rf "$DEST" "$CONF"

command -v notify-send >/dev/null && notify-send -i dialog-information "FrameAwake" "FrameAwake удалён, настройки SteamVR возвращены" 2>/dev/null || true
echo "FrameAwake удалён, настройки SteamVR возвращены."

#!/usr/bin/env bash
# Устанавливает утилиту на Steam Frame: копирует скрипт и кладёт ярлык на рабочий стол.
set -euo pipefail

APP="software-vr-always-worn"
APP_DIR="$HOME/.local/share/$APP"
SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DESK="$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/Desktop")"

mkdir -p "$APP_DIR" "$DESK" "$HOME/.local/share/applications"
install -m 755 "$SRC/always-worn.sh" "$APP_DIR/always-worn.sh"
# Пакет драйвера SteamVR (подключается только пунктом меню «Применить»).
rm -rf "$APP_DIR/pkg"; mkdir -p "$APP_DIR/pkg"
cp -r "$SRC/driver/always_worn" "$APP_DIR/pkg/always_worn"

entry="[Desktop Entry]
Type=Application
Name=Steam Frame: Always Worn
Comment=Шлем всегда считается надетым (повторный запуск — вернуть назад)
Exec=$APP_DIR/always-worn.sh
Icon=input-gaming
Terminal=true
Categories=Utility;"

printf '%s\n' "$entry" > "$DESK/$APP.desktop"
printf '%s\n' "$entry" > "$HOME/.local/share/applications/$APP.desktop"
chmod +x "$DESK/$APP.desktop"
# KDE Plasma помечает ярлык доверенным, иначе спрашивает при запуске.
command -v gio >/dev/null && gio set "$DESK/$APP.desktop" metadata::trusted true 2>/dev/null || true

echo "Установлено. Ярлык «Steam Frame: Always Worn» на рабочем столе."

#!/usr/bin/env bash
# software-vr-always-worn
# Steam Frame: шлем всегда «думает», что он надет (экран не гаснет, SteamVR не уходит в standby).
# Повторный запуск предлагает вернуть всё как было. Есть пункт удаления утилиты.

set -euo pipefail

APP="software-vr-always-worn"
APP_DIR="$HOME/.local/share/$APP"
STATE="$APP_DIR/state.json"
DESKTOP_FILE_NAME="$APP.desktop"

# Какие ключи меняем (секция.ключ = значение JSON).
# 86400 c = сутки до гашения экрана, когда датчик присутствия говорит «снят».
OVERRIDES='{
  "power.turnOffScreensTimeout": 86400,
  "power.pauseCompositorOnStandby": false
}'

say()  { printf '%s\n' "$*"; }
die()  { printf 'Ошибка: %s\n' "$*" >&2; pause_exit 1; }
pause_exit() {
  # Окно терминала с рабочего стола не должно закрываться мгновенно.
  if [ -t 0 ]; then read -rp "Нажмите Enter, чтобы закрыть..." _ || true; fi
  exit "${1:-0}"
}

PYTHON="${AW_PYTHON:-python3}"
command -v "$PYTHON" >/dev/null || die "нужен python3"

find_vrsettings() {
  local c
  for c in \
    "$HOME/.steam/steam/config/steamvr.vrsettings" \
    "$HOME/.local/share/Steam/config/steamvr.vrsettings" \
    "$HOME/.steam/root/config/steamvr.vrsettings"; do
    if [ -f "$c" ]; then readlink -f "$c"; return 0; fi
  done
  # Файла нет: создаём в стандартном месте конфигов Steam, если оно есть.
  for c in "$HOME/.steam/steam/config" "$HOME/.local/share/Steam/config"; do
    if [ -d "$c" ]; then readlink -f "$c/steamvr.vrsettings"; return 0; fi
  done
  return 1
}

steamvr_running() { pgrep -x vrserver >/dev/null 2>&1 || pgrep -x vrcompositor >/dev/null 2>&1; }

STEAMVR_WAS_STOPPED=0
stop_steamvr() {
  steamvr_running || return 0
  say "SteamVR запущен: он перезапишет настройки при выходе, поэтому его нужно остановить."
  read -rp "Остановить SteamVR сейчас? [Y/n] " a || a=n
  case "${a:-y}" in
    [nN]*) die "отменено: остановите SteamVR и запустите утилиту снова" ;;
  esac
  if systemctl --user list-unit-files steamvr.service >/dev/null 2>&1 \
     && systemctl --user stop steamvr.service 2>/dev/null; then :; else
    pkill -x vrmonitor 2>/dev/null || true
    pkill -x vrserver 2>/dev/null || true
  fi
  for _ in $(seq 1 20); do steamvr_running || break; sleep 0.5; done
  steamvr_running && die "SteamVR не остановился"
  STEAMVR_WAS_STOPPED=1
}

start_steamvr() {
  [ "$STEAMVR_WAS_STOPPED" = 1 ] || return 0
  if systemctl --user list-unit-files steamvr.service >/dev/null 2>&1; then
    systemctl --user start steamvr.service 2>/dev/null && { say "SteamVR запущен снова."; return 0; }
  fi
  say "Запустите SteamVR вручную."
}

# python-помощник: apply / revert / show
py() {
  "$PYTHON" - "$@" <<'PY'
import json, os, sys, tempfile, re

mode, path, state = sys.argv[1], sys.argv[2], sys.argv[3]

def load(p):
    if not os.path.exists(p):
        return {}
    with open(p, encoding="utf-8") as f:
        txt = f.read().strip()
    return json.loads(txt) if txt else {}

def save(p, data):
    d = os.path.dirname(p)
    os.makedirs(d, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=d, prefix=".aw-")
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=3)
        f.write("\n")
    if os.path.exists(p):
        os.chmod(tmp, os.stat(p).st_mode & 0o777)
    os.replace(tmp, p)

if mode == "apply":
    overrides = json.loads(os.environ["AW_OVERRIDES"])
    existed = os.path.exists(path)
    cfg = load(path)
    orig = {}
    for k, v in overrides.items():
        sec, key = k.split(".", 1)
        s = cfg.get(sec)
        if isinstance(s, dict) and key in s:
            orig[k] = {"present": True, "value": s[key]}
        else:
            orig[k] = {"present": False}
        cfg.setdefault(sec, {})[key] = v
    save(state, {"file": path, "file_existed": existed, "original": orig})
    save(path, cfg)

elif mode == "revert":
    st = load(state)
    path = st.get("file", path)
    cfg = load(path)
    for k, o in st.get("original", {}).items():
        sec, key = k.split(".", 1)
        s = cfg.get(sec)
        if o.get("present"):
            cfg.setdefault(sec, {})[key] = o["value"]
        elif isinstance(s, dict):
            s.pop(key, None)
            if not s:
                cfg.pop(sec, None)
    if not st.get("file_existed", True) and not cfg:
        if os.path.exists(path):
            os.remove(path)
    else:
        save(path, cfg)

elif mode == "show":
    print(f"Файл: {path}")
    cfg = load(path)
    print("Секция power:")
    print(json.dumps(cfg.get("power", {}), indent=2, ensure_ascii=False))
    pat = re.compile(r"presen|proxim|worn|standby|sleep", re.I)
    hits = []
    def walk(o, pre=""):
        if isinstance(o, dict):
            for k, v in o.items():
                walk(v, f"{pre}.{k}" if pre else k)
        elif pat.search(pre):
            hits.append(f"  {pre} = {json.dumps(o)}")
    walk(cfg)
    print("Ключи про датчик присутствия/сон:")
    print("\n".join(hits) if hits else "  (не найдено)")
PY
}

is_fixed() { [ -f "$STATE" ]; }

do_apply() {
  local f; f="$(find_vrsettings)" || die "не найден каталог конфигов Steam (~/.steam/steam/config)"
  stop_steamvr
  AW_OVERRIDES="$OVERRIDES" py apply "$f" "$STATE"
  say "Готово: шлем больше не гасит экран и не уходит в standby, когда его снимают."
  say "Изменён: $f (исходные значения сохранены)."
  start_steamvr
}

do_revert() {
  is_fixed || { say "Фикс не применён, возвращать нечего."; return 0; }
  local f; f="$(find_vrsettings || true)"
  stop_steamvr
  py revert "${f:-none}" "$STATE"
  rm -f "$STATE"
  rmdir "$APP_DIR" 2>/dev/null || true
  say "Готово: настройки SteamVR возвращены к исходным."
  start_steamvr
}

do_diagnose() {
  local f; f="$(find_vrsettings)" || die "не найден steamvr.vrsettings"
  py show "$f" "$STATE"
  if steamvr_running; then say "SteamVR: запущен"; else say "SteamVR: не запущен"; fi
  if is_fixed; then say "Фикс: применён"; else say "Фикс: не применён"; fi
}

do_uninstall() {
  read -rp "Удалить утилиту со шлема (настройки будут возвращены)? [y/N] " a || a=n
  case "$a" in [yY]*) ;; *) say "Отменено."; return 0 ;; esac
  is_fixed && do_revert
  local desk; desk="$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/Desktop")"
  rm -f "$desk/$DESKTOP_FILE_NAME" "$HOME/.local/share/applications/$DESKTOP_FILE_NAME"
  rm -rf "$APP_DIR"
  say "Утилита удалена. Следов не осталось."
}

main() {
  case "${1:-}" in
    apply)     do_apply; exit 0 ;;
    revert)    do_revert; exit 0 ;;
    diagnose)  do_diagnose; exit 0 ;;
    uninstall) do_uninstall; exit 0 ;;
    "") ;;
    *) say "Использование: $0 [apply|revert|diagnose|uninstall]"; exit 2 ;;
  esac

  say "=== Steam Frame: always worn ==="
  if is_fixed; then
    say "Сейчас: ФИКС ПРИМЕНЁН (шлем всегда считается надетым)."
    say "  1) Вернуть всё как было"
  else
    say "Сейчас: стандартное поведение (датчик присутствия работает)."
    say "  1) Применить фикс: шлем всегда надет"
  fi
  say "  2) Диагностика"
  say "  3) Удалить утилиту со шлема"
  say "  0) Выход"
  read -rp "Выбор: " c || c=0
  case "$c" in
    1) if is_fixed; then do_revert; else do_apply; fi ;;
    2) do_diagnose ;;
    3) do_uninstall ;;
    *) ;;
  esac
  pause_exit 0
}

main "$@"

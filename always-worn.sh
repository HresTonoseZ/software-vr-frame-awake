#!/usr/bin/env bash
# software-vr-always-worn
# Steam Frame: шлем не гасит экран и не ставит картинку на паузу, когда его снимают
# (датчик присутствия больше не усыпляет шлем).
# Повторный запуск предлагает вернуть всё как было. Есть пункт удаления утилиты.

set -euo pipefail

APP="software-vr-always-worn"
APP_DIR="$HOME/.local/share/$APP"
STATE="$APP_DIR/state.json"   # исходные значения настроек
DESKTOP_FILE_NAME="$APP.desktop"

# Какие ключи steamvr.vrsettings меняем (секция.ключ = значение JSON).
# По умолчанию SteamVR гасит экран через 5 с после того, как датчик сказал «снят».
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

openvrpaths_file() { echo "${XDG_CONFIG_HOME:-$HOME/.config}/openvr/openvrpaths.vrpath"; }

steam_config_dirs() {
  # Сначала каталоги из openvrpaths.vrpath (на Steam Frame это ~/.config/openvr/config),
  # потом стандартные каталоги Steam.
  local vrp; vrp="$(openvrpaths_file)"
  if [ -f "$vrp" ]; then
    "$PYTHON" -c 'import json,sys
try:
    print("\n".join(json.load(open(sys.argv[1])).get("config") or []))
except Exception:
    pass' "$vrp"
  fi
  printf '%s\n' "$HOME/.steam/steam/config" "$HOME/.local/share/Steam/config" "$HOME/.steam/root/config"
}

find_vrsettings() {
  local c
  while IFS= read -r c; do c="${c%$'\r'}"
    if [ -f "$c/steamvr.vrsettings" ]; then readlink -f "$c/steamvr.vrsettings"; return 0; fi
  done < <(steam_config_dirs)
  while IFS= read -r c; do c="${c%$'\r'}"
    if [ -d "$c" ]; then echo "$(readlink -f "$c")/steamvr.vrsettings"; return 0; fi
  done < <(steam_config_dirs)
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
  systemctl --user stop steamvr.service >/dev/null 2>&1 || true
  for _ in $(seq 1 20); do steamvr_running || break; sleep 0.5; done
  if steamvr_running; then
    pkill -x vrmonitor 2>/dev/null || true
    pkill -x vrserver 2>/dev/null || true
    for _ in $(seq 1 20); do steamvr_running || break; sleep 0.5; done
  fi
  steamvr_running && die "SteamVR не остановился"
  STEAMVR_WAS_STOPPED=1
}

start_steamvr() {
  [ "$STEAMVR_WAS_STOPPED" = 1 ] || return 0
  steamvr_running && { say "SteamVR запущен снова."; return 0; }
  if systemctl --user start steamvr.service >/dev/null 2>&1; then
    say "SteamVR запущен снова."
  else
    say "Запустите SteamVR вручную."
  fi
}

# python-помощник: apply / revert / show
py() {
  "$PYTHON" - "$@" <<'PY'
import json, os, sys, tempfile, re, glob

mode = sys.argv[1]
args = sys.argv[2:]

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
    path, state = args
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
    path, state = args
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
    path, home = args
    print(f"Настройки SteamVR: {path}")
    cfg = load(path)
    print("Секция power:")
    print(json.dumps(cfg.get("power", {}), indent=2, ensure_ascii=False))
    pat = re.compile(r"presen|prox|worn|standby|sleep", re.I)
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
    logs = []
    for p_ in ("/.steam/steam/logs/vrserver.txt", "/.local/share/Steam/logs/vrserver.txt"):
        logs += glob.glob(home + p_)
    lines = []
    for lp in sorted(set(os.path.realpath(l) for l in logs)):
        try:
            with open(lp, encoding="utf-8", errors="replace") as f:
                lines += [l.rstrip() for l in f
                          if re.search(r"entering standby|leaving standby|Set displays (on|off)", l)]
        except OSError:
            pass
    print("Последние события standby (лог vrserver):")
    print("\n".join("  " + l for l in lines[-8:]) if lines else "  (нет)")
PY
}

is_fixed() { [ -f "$STATE" ]; }

do_apply() {
  local f; f="$(find_vrsettings)" || die "не найден каталог настроек SteamVR"
  stop_steamvr
  AW_OVERRIDES="$OVERRIDES" py apply "$f" "$STATE"
  say "Готово: шлем больше не гасит экран и не ставит паузу, когда его снимают."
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
  local f; f="$(find_vrsettings || echo none)"
  py show "$f" "$HOME"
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
    say "Сейчас: ФИКС ПРИМЕНЁН (шлем не засыпает, когда его снимают)."
    say "  1) Вернуть всё как было"
  else
    say "Сейчас: стандартное поведение (экран гаснет через 5 с после снятия)."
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

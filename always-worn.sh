#!/usr/bin/env bash
# software-vr-always-worn
# Steam Frame: шлем всегда «думает», что он надет.
#  - основной способ: драйвер SteamVR always_worn держит вход шлема /proximity = true;
#  - запасной способ: настройки SteamVR (экран не гаснет, нет паузы в standby).
# Повторный запуск предлагает вернуть всё как было. Есть пункт удаления утилиты.

set -euo pipefail

APP="software-vr-always-worn"
APP_DIR="$HOME/.local/share/$APP"
STATE="$APP_DIR/state.json"          # запасной способ: исходные значения настроек
DRIVER_STATE="$APP_DIR/driver.state" # основной способ: путь зарегистрированного драйвера
DRIVER_DIR="$APP_DIR/always_worn"    # активная копия драйвера
DESKTOP_FILE_NAME="$APP.desktop"
SCRIPT_DIR="$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd)"

# Запасной способ: какие ключи меняем (секция.ключ = значение JSON).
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

steam_config_dirs() {
  # Сначала каталоги из openvrpaths.vrpath (на Steam Frame это ~/.config/openvr/config),
  # потом стандартные каталоги Steam.
  local vrp; vrp="${XDG_CONFIG_HOME:-$HOME/.config}/openvr/openvrpaths.vrpath"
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
  while read -r c; do
    if [ -f "$c/steamvr.vrsettings" ]; then readlink -f "$c/steamvr.vrsettings"; return 0; fi
  done < <(steam_config_dirs)
  while read -r c; do
    if [ -d "$c" ]; then echo "$(readlink -f "$c")/steamvr.vrsettings"; return 0; fi
  done < <(steam_config_dirs)
  return 1
}

openvrpaths_file() { echo "${XDG_CONFIG_HOME:-$HOME/.config}/openvr/openvrpaths.vrpath"; }

find_vrpathreg() {
  local c
  for c in \
    /opt/steamvr/bin/linuxarm64/vrpathreg \
    "$HOME/.steam/steam/steamapps/common/SteamVR/bin/linuxarm64/vrpathreg" \
    "$HOME/.local/share/Steam/steamapps/common/SteamVR/bin/linuxarm64/vrpathreg" \
    "$HOME/.steam/steam/steamapps/common/SteamVR/bin/linux64/vrpathreg"; do
    if [ -x "$c" ]; then echo "$c"; return 0; fi
  done
  return 1
}

steamvr_running() { pgrep -x vrserver >/dev/null 2>&1 || pgrep -x vrcompositor >/dev/null 2>&1; }

STEAMVR_WAS_STOPPED=0
stop_steamvr() {
  steamvr_running || return 0
  say "SteamVR запущен: его нужно перезапустить, чтобы изменения вступили в силу."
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

# python-помощник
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

# Регистрация драйвера прямо в openvrpaths.vrpath (если vrpathreg не найден).
elif mode in ("vrpath-add", "vrpath-remove"):
    path, drv = args
    cfg = load(path)
    if mode == "vrpath-add" and not cfg:
        sys.exit("нет " + path + ": запустите SteamVR хотя бы раз")
    lst = [d for d in (cfg.get("external_drivers") or []) if os.path.normpath(d) != os.path.normpath(drv)]
    if mode == "vrpath-add":
        lst.append(drv)
    if lst:
        cfg["external_drivers"] = lst
    else:
        cfg.pop("external_drivers", None)
    if cfg:
        save(path, cfg)

elif mode == "vrpath-has":
    path, drv = args
    lst = load(path).get("external_drivers") or []
    sys.exit(0 if any(os.path.normpath(d) == os.path.normpath(drv) for d in lst) else 1)

elif mode == "show":
    path, vrpath, home = args
    print(f"Настройки SteamVR: {path}")
    cfg = load(path)
    print("Секция power:")
    print(json.dumps(cfg.get("power", {}), indent=2, ensure_ascii=False))
    print("Секция driver_always_worn:", json.dumps(cfg.get("driver_always_worn", {}), ensure_ascii=False))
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
    print(f"Внешние драйверы ({vrpath}):")
    for d in load(vrpath).get("external_drivers") or []:
        print("  " + d)
    logs = []
    for pat_ in ("/.steam/steam/logs/vrserver*.txt", "/.local/share/Steam/logs/vrserver*.txt"):
        logs += glob.glob(home + pat_)
    lines = []
    for lp in sorted(set(os.path.realpath(l) for l in logs)):
        try:
            with open(lp, encoding="utf-8", errors="replace") as f:
                lines += [l.rstrip() for l in f if "always_worn" in l]
        except OSError:
            pass
    print("Лог vrserver (always_worn):")
    print("\n".join("  " + l for l in lines[-15:]) if lines else "  (нет строк: драйвер ещё не загружался)")
PY
}

settings_applied() { [ -f "$STATE" ]; }
driver_applied()   { [ -f "$DRIVER_STATE" ]; }
anything_applied() { settings_applied || driver_applied; }

driver_pkg() {
  local c
  for c in "$SCRIPT_DIR/driver/always_worn" "$APP_DIR/pkg/always_worn"; do
    if [ -f "$c/driver.vrdrivermanifest" ] && [ -f "$c/bin/linuxarm64/driver_always_worn.so" ]; then
      echo "$c"; return 0
    fi
  done
  return 1
}

# vrpathreg иногда пытается открыть vrmonitor:// — подменяем xdg-open заглушкой.
run_vrpathreg() {
  local reg="$1"; shift
  local stub; stub="$(mktemp -d)"
  printf '#!/bin/sh\nexit 0\n' > "$stub/xdg-open"; chmod +x "$stub/xdg-open"
  local rc=0
  XDG_CONFIG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}" \
  LD_LIBRARY_PATH="$(dirname "$reg")${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
  PATH="$stub:$PATH" "$reg" "$@" >/dev/null 2>&1 || rc=$?
  rm -rf "$stub"
  return $rc
}

register_driver() {
  local reg vrp; vrp="$(openvrpaths_file)"
  if reg="$(find_vrpathreg)"; then run_vrpathreg "$reg" adddriver "$DRIVER_DIR" || true; fi
  py vrpath-has "$vrp" "$DRIVER_DIR" || py vrpath-add "$vrp" "$DRIVER_DIR"
  py vrpath-has "$vrp" "$DRIVER_DIR"
}

unregister_driver() {
  local reg vrp; vrp="$(openvrpaths_file)"
  if reg="$(find_vrpathreg)"; then run_vrpathreg "$reg" removedriver "$DRIVER_DIR" || true; fi
  if py vrpath-has "$vrp" "$DRIVER_DIR"; then py vrpath-remove "$vrp" "$DRIVER_DIR"; fi
}

do_apply_driver() {
  local pkg; pkg="$(driver_pkg)" || die "не найден собранный драйвер (driver/always_worn/bin/linuxarm64/driver_always_worn.so)"
  stop_steamvr
  if [ "$(readlink -f "$pkg")" != "$(readlink -f "$DRIVER_DIR" 2>/dev/null || true)" ]; then
    rm -rf "$DRIVER_DIR"; mkdir -p "$APP_DIR"; cp -r "$pkg" "$DRIVER_DIR"
  fi
  if ! register_driver; then
    rm -rf "$DRIVER_DIR"; rmdir "$APP_DIR" 2>/dev/null || true
    die "не удалось зарегистрировать драйвер в SteamVR"
  fi
  echo "$DRIVER_DIR" > "$DRIVER_STATE"
  say "Готово: драйвер always_worn подключён. SteamVR будет всегда считать шлем надетым."
  start_steamvr
}

do_apply_settings() {
  local f; f="$(find_vrsettings)" || die "не найден каталог конфигов Steam (~/.steam/steam/config)"
  stop_steamvr
  AW_OVERRIDES="$OVERRIDES" py apply "$f" "$STATE"
  say "Готово: экран не гаснет и SteamVR не ставит паузу, когда шлем снимают."
  say "Изменён: $f (исходные значения сохранены)."
  start_steamvr
}

do_revert() {
  anything_applied || { say "Ничего не применено, возвращать нечего."; return 0; }
  stop_steamvr
  if driver_applied; then
    unregister_driver
    rm -rf "$DRIVER_DIR" "$DRIVER_STATE"
    say "Драйвер always_worn отключён и удалён."
  fi
  if settings_applied; then
    local f; f="$(find_vrsettings || true)"
    py revert "${f:-none}" "$STATE"
    rm -f "$STATE"
    say "Настройки SteamVR возвращены к исходным."
  fi
  rmdir "$APP_DIR" 2>/dev/null || true
  say "Готово: всё как было."
  start_steamvr
}

do_diagnose() {
  local f; f="$(find_vrsettings || echo none)"
  py show "$f" "$(openvrpaths_file)" "$HOME"
  say "vrpathreg: $(find_vrpathreg || echo 'не найден')"
  say "Пакет драйвера: $(driver_pkg || echo 'не найден')"
  if steamvr_running; then say "SteamVR: запущен"; else say "SteamVR: не запущен"; fi
  if driver_applied; then say "Драйвер: подключён"; else say "Драйвер: не подключён"; fi
  if settings_applied; then say "Запасной способ: применён"; else say "Запасной способ: не применён"; fi
}

do_uninstall() {
  read -rp "Удалить утилиту со шлема (всё будет возвращено как было)? [y/N] " a || a=n
  case "$a" in [yY]*) ;; *) say "Отменено."; return 0 ;; esac
  anything_applied && do_revert
  local desk; desk="$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/Desktop")"
  rm -f "$desk/$DESKTOP_FILE_NAME" "$HOME/.local/share/applications/$DESKTOP_FILE_NAME"
  rm -rf "$APP_DIR"
  say "Утилита удалена. Следов не осталось."
}

main() {
  case "${1:-}" in
    apply|apply-driver) do_apply_driver; exit 0 ;;
    apply-settings)     do_apply_settings; exit 0 ;;
    revert)             do_revert; exit 0 ;;
    diagnose)           do_diagnose; exit 0 ;;
    uninstall)          do_uninstall; exit 0 ;;
    "") ;;
    *) say "Использование: $0 [apply|apply-settings|revert|diagnose|uninstall]"; exit 2 ;;
  esac

  say "=== Steam Frame: always worn ==="
  if anything_applied; then
    driver_applied   && say "Сейчас: ПРИМЕНЁН драйвер always_worn (шлем всегда надет)."
    settings_applied && say "Сейчас: ПРИМЕНЁН запасной способ (настройки SteamVR)."
    say "  1) Вернуть всё как было"
    say "  3) Диагностика"
    say "  4) Удалить утилиту со шлема"
    say "  0) Выход"
    read -rp "Выбор: " c || c=0
    case "$c" in 1) do_revert ;; 3) do_diagnose ;; 4) do_uninstall ;; *) ;; esac
  else
    say "Сейчас: стандартное поведение (датчик присутствия работает)."
    say "  1) Применить: шлем всегда надет (драйвер, рекомендуется)"
    say "  2) Применить запасной способ (только настройки SteamVR)"
    say "  3) Диагностика"
    say "  4) Удалить утилиту со шлема"
    say "  0) Выход"
    read -rp "Выбор: " c || c=0
    case "$c" in 1) do_apply_driver ;; 2) do_apply_settings ;; 3) do_diagnose ;; 4) do_uninstall ;; *) ;; esac
  fi
  pause_exit 0
}

main "$@"

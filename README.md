# FrameAwake

Steam Frame остаётся включённым, когда его снимают: экраны не гаснут через 5 секунд, а картинка не ставится на паузу.
Можно выбрать, через сколько минут после снятия гасить экраны, или не гасить никогда.

- окно в стиле Steam Frame и FrameFX: крупные элементы, вибрация контроллеров, работает как панель из меню «+»;
- включается и выключается одним переключателем, без перезапуска SteamVR и без удаления;
- API для других программ: команды `frameawake ...` с ответом в JSON;
- при выключении и удалении настройки SteamVR возвращаются точно такими, какими были.

## Как это работает

SteamVR гасит экраны через `power.turnOffScreensTimeout` секунд после того, как датчик присутствия сообщил «шлем снят»
(по умолчанию 5), и ставит картинку на паузу (`power.pauseCompositorOnStandby`). FrameAwake меняет эти два ключа:

| Ключ | SteamVR | FrameAwake |
|---|---|---|
| `power.turnOffScreensTimeout` | `5` с | выбранное время (1–1440 мин) или «никогда» (1 год) |
| `power.pauseCompositorOnStandby` | `true` | `false` |

Пока SteamVR запущен, ключи меняются сразу через `IVRSettings` (из `libopenvr_api.so` самого SteamVR), и SteamVR сам
сохраняет их в `~/.config/openvr/config/steamvr.vrsettings`. Если SteamVR не запущен, FrameAwake правит этот файл,
и SteamVR прочитает его при запуске. Исходные значения хранятся в `~/.config/frameawake/original.json`,
пока FrameAwake включён.

Пробовали и отказались: свой драйвер SteamVR, пишущий `/proximity = true` во вход шлема (запись проходит, но standby
не отменяет), и ключ `proximity` в конфиге устройства (драйвер `cv` берёт его из кода, а не из файла).
Подробности в истории git.

## API

```bash
frameawake status                      # текущее состояние
frameawake enable | disable | toggle   # включить / выключить / переключить
frameawake set timeout 10              # гасить экраны через 10 минут после снятия (1-1440)
frameawake set timeout never           # никогда не гасить
frameawake apply                       # применить сохранённые настройки заново
frameawake restore                     # вернуть SteamVR как было и забыть состояние FrameAwake
frameawake version
```

Команда лежит в `~/.local/bin/frameawake`. Каждая печатает один JSON-объект (`--pretty` для отступов):

```json
{"ok":true,"name":"FrameAwake","version":"1.0.0","enabled":true,"timeout_minutes":0,"never":true,
 "steamvr_running":true,"screens_off_after_seconds":31536000.0,"pause_on_standby":false,"in_sync":true,
 "settings_file":"/home/steamos/.config/openvr/config/steamvr.vrsettings"}
```

- `timeout_minutes`: 0 = никогда; `screens_off_after_seconds` и `pause_on_standby`: что SteamVR использует сейчас.
- `in_sync`: SteamVR совпадает с выбранным в FrameAwake.
- Ошибка: `{"ok":false,"error":"..."}`, код выхода 1; неверные аргументы: код 2.

Окно само работает через этот API, поэтому изменения из других программ сразу видны в нём.

## Установка на шлем

Пакет собирается в GitHub Actions и лежит в ветке `builds`. С ПК по SSH:

```bash
gh run download -n frameawake-aarch64        # или git fetch origin builds
scp frameawake-aarch64.tar.gz steamos@frame:/tmp/
ssh steamos@frame 'tar -xzf /tmp/frameawake-aarch64.tar.gz -C /tmp && /tmp/frameawake/install.sh'
```

Установщик кладёт программу в `~/.local/share/frameawake`, ярлык на рабочий стол и в меню,
команду в `~/.local/bin`. Настройки старой версии (`software-vr-always-worn`) переносятся, а сама она удаляется.

Удаление: в окне «О программе» → «Удалить FrameAwake», или `~/.local/share/frameawake/uninstall.sh`.

## Сборка

```bash
TOOLCHAIN=cmake/aarch64-linux-gnu.cmake bash packaging/package.sh   # Debian x86 + crossbuild-essential-arm64
```

Снимок окна без дисплея (на шлеме): `frameawake --snapshot out.png [страница]`.

## Осторожно

Снятый шлем светит экранами: не оставляйте его линзами к солнцу, свет через линзы прожигает дисплеи.
Батарея садится быстрее. Через час без ввода Steam усыпляет шлем сам, это FrameAwake не меняет.

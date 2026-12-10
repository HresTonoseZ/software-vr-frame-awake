# software-vr-always-worn

Консольная утилита для **Steam Frame** (SteamOS, режим рабочего стола): шлем ведёт себя так, будто он всегда надет.
Когда его снимают или датчик присутствия срабатывает ложно, экран не гаснет и картинка не ставится на паузу.

Проверено на Steam Frame (декабрь 2026): со снятым шлемом экран больше не гаснет.

## Что меняется

В `~/.config/openvr/config/steamvr.vrsettings` (путь утилита берёт из `~/.config/openvr/openvrpaths.vrpath`):

| Ключ | По умолчанию | С фиксом |
|---|---|---|
| `power.turnOffScreensTimeout` | `5.0` с | `86400` с (сутки) |
| `power.pauseCompositorOnStandby` | `true` | `false` |

SteamVR уходит в standby через `turnOffScreensTimeout` секунд после того, как датчик сообщил «шлем снят».

Исходные значения (или то, что ключа не было) сохраняются в `~/.local/share/software-vr-always-worn/state.json`.
Откат возвращает ключи точно как были и удаляет `state.json`.
Перед правкой SteamVR останавливается (иначе он перезапишет файл при выходе), а потом запускается снова.

## Меню

| Запуск | Пункты |
|---|---|
| Фикс не применён | 1) применить · 2) диагностика · 3) удалить утилиту |
| Фикс применён | 1) вернуть всё как было · 2) диагностика · 3) удалить утилиту |

«Удалить» сначала возвращает настройки, потом удаляет утилиту и ярлыки.

## Установка на шлем

В Konsole на Steam Frame (режим рабочего стола):

```bash
git clone https://github.com/HresTonoseZ/software-vr-always-worn.git ~/software-vr-always-worn
~/software-vr-always-worn/install.sh
```

Или с ПК по SSH, без входа в GitHub на шлеме:

```bash
git archive --format=tar HEAD | ssh steamos@frame 'mkdir -p ~/software-vr-always-worn && tar -x -C ~/software-vr-always-worn && ~/software-vr-always-worn/install.sh'
```

На рабочем столе появится ярлык **Steam Frame: Always Worn**.

## Команды без меню

```bash
always-worn.sh apply      # применить
always-worn.sh revert     # вернуть
always-worn.sh diagnose   # настройки и последние события standby из лога vrserver
always-worn.sh uninstall  # вернуть и удалить утилиту
```

## Что пробовали и почему не подошло

- **Свой драйвер SteamVR, который пишет `/proximity = true` во вход шлема** (идея из [Frametop](https://github.com/Frametop/frametop), `pointer/driver/worn.h`).
  На SteamVR этого шлема запись проходила без ошибок каждые 3 секунды, но standby она не отменяла и не будила шлем.
  Удалено из проекта, код остался в истории git.
- **Ключ `proximity` в конфиге устройства** (`~/.config/openvr/config/cv/<serial>/config.json`).
  Родной драйвер `cv` содержит флаг `proximityEnable`, но берёт его из кода для модели «Steam Frame», а не из этого файла.
- `steamvr.proxThresholdMode` из стандартных настроек, судя по названию, это чувствительность датчика (ползунок в SteamOS 0.4.4+), а не выключатель.

## Риски и ограничения

- Снятый шлем светит экранами. **Не оставляйте его линзами к солнцу:** свет через линзы прожигает дисплеи. Батарея садится быстрее.
- Steam отдельно усыпляет шлем через час без ввода. Это не меняется.
- Обновление SteamVR может поменять ключи настроек.

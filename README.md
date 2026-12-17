# FrameAwake

[![Release](https://img.shields.io/github/v/release/HresTonoseZ/software-vr-frame-awake)](https://github.com/HresTonoseZ/software-vr-frame-awake/releases/latest)
[![Build](https://github.com/HresTonoseZ/software-vr-frame-awake/actions/workflows/build.yml/badge.svg)](https://github.com/HresTonoseZ/software-vr-frame-awake/actions/workflows/build.yml)

Keeps the **Steam Frame** awake when you take it off.

![FrameAwake](docs/home.png)

## About

The Steam Frame turns its screens off about 5 seconds after you take it off, or when the presence sensor gets it
wrong. FrameAwake lets you choose how long the screens stay on: from 1 minute to 2 hours, or always.

- Works on the headset and while **streaming from a PC**: the PC sees the headset worn too, so games do not pause
  and the image does not go dark. Nothing to set up on the PC.
- A Steam-style window with large controls and controller haptics. Open it from the **+** menu.
- **Start with the headset**: the window opens with your settings every time the headset starts.
- All settings are remembered between restarts.
- A JSON API, so other apps and scripts can control FrameAwake.
- Update, roll back and uninstall from the window. No root, and uninstalling leaves nothing behind. SteamVR's own
  settings are never changed.

The first time you turn FrameAwake on, SteamVR has to restart once (the window has a button for it).

Developer: **HresTonoseZ**

## Install

**On the headset:** switch to Desktop Mode, open **Konsole** and run

```bash
curl -fsSL https://raw.githubusercontent.com/HresTonoseZ/software-vr-frame-awake/main/packaging/get.sh | bash
```

**From a PC:** on the headset enable **Settings → System → Developer Mode** and SSH. Download the
[source code](https://github.com/HresTonoseZ/software-vr-frame-awake/archive/refs/heads/main.zip), double-click
**`Install.bat`** and enter the headset address (Enter = `frame.local`).

Both install the [latest release](https://github.com/HresTonoseZ/software-vr-frame-awake/releases/latest).
After that, open **FrameAwake** from the **+** menu.

- **Update:** About → Check for updates, or run `Install.bat` again. Your settings are kept.
- **Roll back:** About → Go back to the previous version (kept after each update).
- **Uninstall:** About → Uninstall, or run `Uninstall.bat` on the PC.

Every download is checked against the release's `.sha256`. An update puts the new version next to the old one and
switches over in one step, so a cut-off update leaves the old version working.

## Screenshots

| Developers | About |
|---|---|
| ![Developers](docs/developers.png) | ![About](docs/about.png) |

## API

```bash
frameawake status                    # current state
frameawake enable | disable | toggle
frameawake set timeout 10            # screens off 10 minutes after taking the headset off (1-1440)
frameawake set timeout never
frameawake autostart on | off        # start with the headset
frameawake apply | release           # apply the settings / SteamVR sees the real sensor (the window does this)
frameawake restore                   # SteamVR reads the sensor itself again; forget FrameAwake's state
frameawake restart-steamvr           # needed once after the first enable ("needs_steamvr_restart" in status)
frameawake update [--install]        # check releases for a newer version / install it
frameawake rollback                  # go back to the version before the last update
```

The command is `~/.local/bin/frameawake`. Every command prints one JSON object; add `--pretty` to indent it.
On an error it prints `{"ok":false,"error":"..."}` and exits with code 1. Bad usage exits with code 2.
An open window shows changes made through the API at once.

## How it works

SteamVR turns the screens off `power.turnOffScreensTimeout` seconds (5 by default) after the presence sensor reports
that the headset was taken off, and pauses the image. While streaming, the PC's SteamVR does the same from what the
headset reports. Changing that timeout on the headset does not help a PC, so FrameAwake changes what SteamVR sees
from the sensor instead:

1. When SteamVR starts, the headset driver runs `vrdevice_path prox_sensor` to find the sensor file
   (`/sys/bus/iio/devices/iio:deviceN/in_proximity_raw`) and then reads that file all the time.
2. A drop-in for `steamvr.service` puts FrameAwake's own `vrdevice_path` first in SteamVR's `PATH`. It answers
   with `$XDG_RUNTIME_DIR/frameawake-proximity` and passes every other question to the system's script. Only
   this needs the one SteamVR restart.
3. That link normally points at the real sensor, so SteamVR behaves exactly as without FrameAwake. While
   FrameAwake is on, a small watcher (`frameawake-presence.service`) replaces it with a file that reads "near".
   The watcher reads the real sensor itself (near at the headset's own `prox_far`, from its EEPROM); once the
   headset has been off for the time you chose, it points the link back at the real sensor. SteamVR, and the
   PC, then turn the screens off in their own way. Put the headset on and it is worn at once.

Turning FrameAwake off, closing its window or stopping the watcher points the link back at the real sensor.
FrameAwake 1.0 changed SteamVR's power settings; they are put back exactly as they were.

FrameAwake works while its window is open. **Start with the headset** adds a systemd user service that is bound to
`steamvr.service`: it opens the window with your settings when the headset starts. Closing the window turns
FrameAwake off until the next start.

## Files on the headset

| Path | What |
|---|---|
| `~/.local/share/frameawake/app/` | the program; an update replaces it as a whole |
| `~/.local/share/frameawake/app.previous/` | the version before the last update, for a rollback |
| `~/.local/share/frameawake/user/` | settings |
| `~/.local/share/applications/frameawake.desktop` | the **+** menu entry |
| `~/Desktop/FrameAwake.desktop` | desktop shortcut |
| `~/.local/bin/frameawake` | the API command |
| `~/.config/systemd/user/frameawake-autostart.service` | only with **Start with the headset** |
| `~/.local/share/frameawake/presence/vrdevice_path` | SteamVR's driver asks it for the presence sensor |
| `~/.config/systemd/user/steamvr.service.d/frameawake-presence.conf` | puts that script first in SteamVR's `PATH` |
| `$XDG_RUNTIME_DIR/frameawake-proximity` | the sensor as SteamVR reads it (RAM; after uninstall it points at the real sensor until reboot) |

Names: **FrameAwake** where you read it (window, menu, shortcut), `frameawake` for files, commands and services.
No root: the read-only system partition is never touched. Uninstalling removes all of the above.

## Repository

| Path | What |
|---|---|
| `src/` | core: config, what SteamVR sees from the sensor (`presence.cpp`), autostart, the API (`main.cpp`) |
| `panel/` | the window |
| `tools/` | `make_icon.py`: the icon, in one style with the other Frame apps' |
| `packaging/` | `get.sh`, `install.sh`, `uninstall.sh`, `update.sh`, `package.sh`, `deploy.ps1`, `build.ps1` |
| `tests/` | unit tests |
| `docs/` | screenshots |

CI builds and tests every push.

A version tag (`vX.Y.Z`, matching the version in the source) publishes a **release**. The installers and in-app
updates use the latest release.

Local builds:
- `bash packaging/package.sh` builds natively on aarch64.
- `packaging\build.ps1` builds with Docker.
- `packaging\deploy.ps1 -FromSource` builds this checkout on the headset, installs it and deletes the sources and
  the build (in `~/.cache`) afterwards, also when the build fails.

The scripts in `packaging/` are the same in FrameAwake, FrameFan, FrameFX and FrameHands apart from the app's names and
the part of `install.sh` marked as the app's own.

`frameawake --snapshot out.png [page]` renders the window without a display.

## The Frame apps

| App | What it does |
|---|---|
| [FrameAwake](https://github.com/HresTonoseZ/software-vr-frame-awake) | Keeps the headset awake when you take it off |
| [FrameFan](https://github.com/HresTonoseZ/software-vr-frame-fan) | Runs the fan your way, never below a safety floor |
| [FrameFX](https://github.com/HresTonoseZ/software-vr-frame-fx) | Sharpness, colour and levels for the whole image |
| [FrameHands](https://github.com/HresTonoseZ/software-vr-frame-hands) | Hand tracking with the headset's own cameras |

The same window, install, updates and JSON API in all four.

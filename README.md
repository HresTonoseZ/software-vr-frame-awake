# FrameAwake

[![Release](https://img.shields.io/github/v/release/HresTonoseZ/software-vr-frame-awake)](https://github.com/HresTonoseZ/software-vr-frame-awake/releases/latest)
[![Build](https://github.com/HresTonoseZ/software-vr-frame-awake/actions/workflows/build.yml/badge.svg)](https://github.com/HresTonoseZ/software-vr-frame-awake/actions/workflows/build.yml)

Keeps the **Steam Frame** awake when you take it off.

![FrameAwake](docs/home.png)

## About

The Steam Frame turns its screens off about 5 seconds after you take it off, or when the presence sensor gets it
wrong. FrameAwake lets you choose how long the screens stay on: from 1 minute to 2 hours, or always.

- A Steam-style window with large controls and controller haptics. Open it from the **+** menu.
- **Start with the headset**: the window opens with your settings every time the headset starts.
- All settings are remembered between restarts.
- A JSON API, so other apps and scripts can control FrameAwake.
- Update, roll back and uninstall from the window. No root, and uninstalling leaves nothing behind. SteamVR's own settings come back exactly as they were.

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
frameawake apply | release           # apply the settings / put SteamVR back (the window does this)
frameawake restore                   # put SteamVR back and forget FrameAwake's state
frameawake update [--install]        # check releases for a newer version / install it
frameawake rollback                  # go back to the version before the last update
```

The command is `~/.local/bin/frameawake`. Every command prints one JSON object; add `--pretty` to indent it.
On an error it prints `{"ok":false,"error":"..."}` and exits with code 1. Bad usage exits with code 2.
An open window shows changes made through the API at once.

## How it works

SteamVR turns the screens off `power.turnOffScreensTimeout` seconds (5 by default) after the presence sensor reports
that the headset was taken off. It also pauses the image (`power.pauseCompositorOnStandby`).

FrameAwake sets that timeout to your choice and the pause to `false`. It changes them live through SteamVR's own
`IVRSettings` and keeps the original values in `~/.local/share/frameawake/user/original.json` so it can put them back.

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

Names: **FrameAwake** where you read it (window, menu, shortcut), `frameawake` for files, commands and services.
No root: the read-only system partition is never touched. Uninstalling removes all of the above.

## Repository

| Path | What |
|---|---|
| `src/` | core: SteamVR settings, config, autostart, the API (`main.cpp`) |
| `panel/` | the window |
| `tools/` | `make_icon.py`: the icon, in one style with FrameAwake's, FrameFX's and FrameHands' |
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

The scripts in `packaging/` are the same in FrameAwake and FrameFX apart from the app's names and the part of
`install.sh` marked as the app's own.

`frameawake --snapshot out.png [page]` renders the window without a display.

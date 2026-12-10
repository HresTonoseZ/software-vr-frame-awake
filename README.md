# FrameAwake

Keeps the **Steam Frame awake when you take it off**: the screens stay on for as long as you choose, or never go dark.

![FrameAwake](docs/screenshot.png)

## Install

**From the headset:** in Desktop Mode open **Konsole** and run

```bash
curl -fsSL https://raw.githubusercontent.com/HresTonoseZ/software-vr-frame-awake/main/packaging/get.sh | bash
```

**From a PC:** on the headset enable **Settings → System → Developer Mode** and SSH, then double-click
**`Install.bat`** and enter the headset address (Enter = `frame.local`).

Open **FrameAwake** from the **+** menu.

## Use

- Pick how long after you take the headset off the screens turn off: 1 minute to 2 hours, or never.
- FrameAwake works while its window is open. Closing it puts SteamVR back, so the screens turn off as usual.
- **About** shows the version, checks GitHub for updates and uninstalls (or run **`Uninstall.bat`** on the PC).
  SteamVR's settings come back exactly as they were.

## API

```bash
frameawake status                    # current state
frameawake enable | disable | toggle
frameawake set timeout 10            # screens off 10 minutes after taking the headset off (1-1440)
frameawake set timeout never
frameawake apply | release           # apply the settings / put SteamVR back (the window does this)
frameawake restore                   # put SteamVR back and forget FrameAwake's state
frameawake update [--install]        # check GitHub for a newer build / install it
```

Every command prints one JSON object (`--pretty` to indent). Errors: `{"ok":false,"error":"..."}`, exit code 1;
bad usage: exit code 2. An open window shows API changes at once.

## How it works

SteamVR turns the screens off `power.turnOffScreensTimeout` seconds (5 by default) after the presence sensor reports
the headset was taken off, and pauses the image (`power.pauseCompositorOnStandby`). FrameAwake sets the timeout to
your choice and the pause to `false`, live through SteamVR's own `IVRSettings`, and keeps the original values in
`~/.config/frameawake/original.json` to put them back.

## Repository

| Path | What |
|---|---|
| `src/` | core: SteamVR settings, config, the API (`main.cpp`) |
| `panel/` | the window |
| `packaging/` | `get.sh`, `install.sh`, `uninstall.sh`, `update.sh`, `package.sh`, `deploy.ps1`, `build.ps1` |
| `tests/` | unit tests |

CI cross-compiles every push and publishes the package to the `builds` branch (used by the installers and updates).
Local builds: `bash packaging/package.sh` (aarch64) or `packaging\build.ps1` (Docker).
`frameawake --snapshot out.png [page]` renders the window without a display.

Developer: HresTonoseZ

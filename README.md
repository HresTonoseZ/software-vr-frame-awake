# FrameAwake

Keeps the **Steam Frame awake when you take it off**: the screens do not go dark after 5 seconds and the image is
not paused. Choose how long after taking the headset off the screens turn off (1 minute to 2 hours), or never.

- Steam-style window, the same look as FrameFX: big controls, controller haptics, drag to scroll, opens from the **+** menu
- Works while its window is open. Closing the window puts SteamVR back, so the screens turn off as usual
- JSON API for other programs (`frameawake ...`)
- Update from GitHub and uninstall from the **About** page; SteamVR's settings always come back exactly as they were

## How it works

SteamVR turns the screens off `power.turnOffScreensTimeout` seconds after the presence sensor reports the headset
was taken off (5 by default) and pauses the image (`power.pauseCompositorOnStandby`). FrameAwake changes these two keys:

| Key | SteamVR | FrameAwake |
|---|---|---|
| `power.turnOffScreensTimeout` | `5` s | the chosen time (1–1440 min) or never (1 year) |
| `power.pauseCompositorOnStandby` | `true` | `false` |

While SteamVR runs, the keys change at once through `IVRSettings` (SteamVR's own `libopenvr_api.so`); otherwise
FrameAwake edits `~/.config/openvr/config/steamvr.vrsettings`. The original values are kept in
`~/.config/frameawake/original.json` while FrameAwake's values are in place.

Tried and dropped: a SteamVR driver writing `/proximity = true` to the headset input (accepted, but standby still
happens) and a `proximity` key in the device config (the `cv` driver ignores it). See the git history.

## API

```bash
frameawake status                      # current state
frameawake enable | disable | toggle
frameawake set timeout 10              # screens off 10 minutes after taking the headset off (1-1440)
frameawake set timeout never
frameawake apply                       # apply the saved settings (the window does this when it opens)
frameawake release                     # put SteamVR back, keep the settings (the window does this when it closes)
frameawake restore                     # put SteamVR back and forget FrameAwake's state
frameawake update [--install]          # check GitHub for a newer build / install it
frameawake version
```

The command is `~/.local/bin/frameawake`. Every command prints one JSON object (`--pretty` to indent):

```json
{"ok":true,"name":"FrameAwake","version":"1.1.0","commit":"...","enabled":true,"timeout_minutes":0,"never":true,
 "active":true,"steamvr_running":true,"screens_off_after_seconds":31536000.0,"pause_on_standby":false,
 "in_sync":true,"settings_file":"/home/steamos/.config/openvr/config/steamvr.vrsettings"}
```

- `timeout_minutes`: 0 = never. `active`: FrameAwake's values are in SteamVR now.
- `screens_off_after_seconds`, `pause_on_standby`: what SteamVR uses right now.
- Errors: `{"ok":false,"error":"..."}` with exit code 1; bad usage: exit code 2.

The window uses this same API, so changes made by other programs show up in it at once.

## Install

On the headset, in Desktop Mode, open **Konsole** and run:

```bash
curl -fsSL https://raw.githubusercontent.com/HresTonoseZ/software-vr-frame-awake/main/packaging/get.sh | bash
```

Then open **FrameAwake** from the **+** menu or the desktop.

### From a PC

CI builds the package and publishes it to the `builds` branch. From a PC, over SSH:

```bash
gh run download -n frameawake-aarch64        # or: git fetch origin builds
scp frameawake-aarch64.tar.gz steamos@frame:/tmp/
ssh steamos@frame 'tar -xzf /tmp/frameawake-aarch64.tar.gz -C /tmp && /tmp/frameawake/install.sh'
```

The installer puts the program in `~/.local/share/frameawake`, shortcuts on the desktop and in the app menu, and the
command in `~/.local/bin`.

**Update** from the headset: About → Check for updates. It reads the `builds` branch, so the headset needs read access
to this repository (a public repository, or git credentials on the headset).

**Uninstall**: About → Uninstall, or `~/.local/share/frameawake/uninstall.sh`.

## Development

`frameawake --snapshot out.png [page]` renders the window without a display.
`bash packaging/package.sh` builds, tests and packages natively on aarch64.

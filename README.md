# Keychron Mouse Suite

[![Windows CI](https://github.com/mammadow/keychron-mouse-suite/actions/workflows/ci.yml/badge.svg)](https://github.com/mammadow/keychron-mouse-suite/actions/workflows/ci.yml)
[![Latest release](https://img.shields.io/github/v/release/mammadow/keychron-mouse-suite)](https://github.com/mammadow/keychron-mouse-suite/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

Battery level in the system tray and a full configurator for Keychron wireless mice. It runs on Windows 10 and 11 without an installer, a browser or an account.

[Download](#install) · [Supported mice](#supported-mice) · [First steps](#first-steps) · [Guides](#guides) · [Changelog](CHANGELOG.md)

<picture>
  <source media="(prefers-color-scheme: light)" srcset="docs/images/overview-light.png">
  <img alt="The configurator's Overview page with cards for sensitivity, battery, buttons, sensor, Auto-Switch, macros, Aim Lab, Cross-Screen and tools" src="docs/images/overview-dark.png">
</picture>

## What it does

- **Battery in the tray.** The icon is the percentage, and its color shows when to charge or unplug. The history window shows how long a charge lasts at each polling rate.
- **DPI, polling rate and sensor.** Five DPI stages, up to 8000 Hz, lift-off distance, Motion Sync, debounce, sleep and a Dynamic DPI curve.
- **Buttons and macros.** Remap buttons to keys, shortcuts, mouse actions or macros. Pick keys on an on-screen keyboard, and edit macros on a timeline.
- **Five onboard profiles.** Switch them from the tray or the command line, or let Auto-Switch change them when you open an app.
- **Careful writes.** Performance settings wait as drafts until you review them. Each value is read back after it is written, and profiles can be exported and restored.
- **Aim Lab.** Measure your wrist angle and aim bias, compare runs over time, and create a matching RawAccel curve.
- **Cross-Screen.** Share one mouse, keyboard and clipboard with another PC on your network.
- **Command line.** Read the battery and change settings from scripts, with JSON output.

The download contains three separate programs:

| Program | Purpose |
| --- | --- |
| `keychron-battery-tray.exe` | Tray icon, alerts, on-screen banner and Auto-Switch |
| `keychron-mouse-gui.exe` | Configurator |
| `keychron-battery.exe` | Command line |

## Install

**ZIP.** Download `keychron-mouse-suite-win64-v….zip` from the [latest release](https://github.com/mammadow/keychron-mouse-suite/releases/latest), extract it to a folder you want to keep, and run `keychron-battery-tray.exe`.

**Scoop.** With [Scoop](https://scoop.sh) installed, run:

```powershell
scoop install https://github.com/mammadow/keychron-mouse-suite/releases/latest/download/keychron-mouse-suite.json
```

You need 64-bit Windows 10 or 11. The programs are not code-signed, so Windows may show a warning the first time. Every release lists its checksums in `SHA256SUMS.txt`.

To update later, right-click the tray icon and choose **Check for updates**. To remove the suite, see [Uninstall](docs/data.md#uninstall).

## Supported mice

| Status | Models |
| --- | --- |
| Developed with | M7 8K with the Ultra-Link 8K receiver |
| Recognized, not tested on hardware | M1 8K, M3 8K, M4 8K, M6 8K, M5, M6, M6 SE, M7, Nape, M2 4K, M3 4K, M3 Mini 4K, M4 4K, M6 4K |

The untested models use the same protocol or a related one. Try the battery level first, because that only reads from the mouse. Export your profile before you change any settings. If your model works, or does not, please [open an issue](https://github.com/mammadow/keychron-mouse-suite/issues/new/choose).

The battery level also works for mice that report it through standard HID or Bluetooth LE.

## First steps

1. Run `keychron-battery-tray.exe`. The percentage appears in the tray. Windows may hide it behind the **^** arrow at first.
2. Right-click the icon and choose **Open configurator**.
3. Choose **Export** in the bottom left corner to save a backup of your mouse.
4. Change something, for example a DPI stage. Press **Ctrl+S** to review the change, then choose **Apply**.
5. To keep the tray running after a restart, turn on **Start with Windows** in its menu.

Press **Ctrl+K** in the configurator to search every page, setting and command.

## Screenshots

These show sample data.

| Buttons | Macros |
| --- | --- |
| ![Buttons page with the Back button selected on a picture of the mouse](docs/images/buttons.png) | ![Macro editor with a list of steps and a timeline of held keys](docs/images/macros.png) |
| **Battery history** | **Aim Lab history** |
| ![Battery history with a charge graph and hours per polling rate](docs/images/battery-history.png) | ![Aim Lab history with an accuracy chart and a table of runs](docs/images/aim-history.png) |

<details>
<summary>Tray menu</summary>
<br>
<picture>
  <source media="(prefers-color-scheme: light)" srcset="docs/images/tray-menu-light.png">
  <img alt="Tray menu with the battery level, DPI, polling rate, time left, profile, battery protection and alert settings" src="docs/images/tray-menu-dark.png" width="320">
</picture>
</details>

## Good to know

- Version 2.10.0 was checked on a real M7 8K for reading only. Writing settings was tested with a simulated mouse, and Cross-Screen has not been tested with two PCs yet. The [verification notes](docs/verification.md) have the details. Keep an exported backup of your profile.
- The suite cannot stop the mouse from charging. Battery protection tells you when to unplug it.
- Firmware updates are left out on purpose, because a failed one can disable a mouse or receiver.
- It collects no data. It goes online only when you choose **Check for updates**, and Cross-Screen uses only your local network. See [Files, privacy and uninstall](docs/data.md).

## Guides

| Guide | Contents |
| --- | --- |
| [Configurator](docs/configurator.md) | Every page, drafts and restore, macros, workspaces and shortcuts |
| [Tray](docs/tray.md) | Icon colors, menu, battery protection and resource use |
| [Command line](docs/cli.md) | Options, JSON output and commands for the running tray |
| [Files, privacy and uninstall](docs/data.md) | Where settings are stored, network use and how to remove everything |
| [Protocol notes](docs/protocol.md) | Device IDs and HID commands |

## Build from source

The suite is written in C17 with a small C++ part for drawing, and it uses only Windows libraries. With MinGW-w64 GCC, CMake and Ninja installed:

```powershell
cmake --preset release
cmake --build --preset release --parallel
ctest --preset release
```

The programs are written to `build\`. For Visual Studio, tests and the source layout, see [CONTRIBUTING.md](CONTRIBUTING.md).

## Contributing

Bug reports, test results from other models and pull requests are welcome. Start with [CONTRIBUTING.md](CONTRIBUTING.md). Report security problems as described in [SECURITY.md](SECURITY.md).

The protocol work builds on [csutcliff/keychron-battery-dkms](https://github.com/csutcliff/keychron-battery-dkms).

## License

[MIT](LICENSE). This is an independent project. It is not affiliated with or endorsed by Keychron.

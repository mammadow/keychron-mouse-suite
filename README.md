# Keychron Mouse Suite

[![Windows CI](https://github.com/mammadow/keychron-mouse-suite/actions/workflows/ci.yml/badge.svg)](https://github.com/mammadow/keychron-mouse-suite/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/mammadow/keychron-mouse-suite)](https://github.com/mammadow/keychron-mouse-suite/releases)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

Native Win32 utilities with a C17 core and a C++ Direct2D/DirectWrite renderer for Keychron wireless mice using the vendor HID protocol (verified with the Keychron Ultra-Link 8K receiver `VID 0x3434 / PID 0xD028` and Keychron M7 8K `0xD056`, USB interface `4`, Usage Page `0xFFC1`), with fallbacks for standard HID Battery Strength (`0x06`/`0x20`) and Bluetooth LE Battery Service (`0x180F`/`0x2A19`).

Built directly against Win32, ComCtl32 v6, Windows HID, Raw Input, and CfgMgr32 APIs (`hid.dll`, `cfgmgr32.dll`, `shell32.dll`, `gdi32.dll`, `advapi32.dll`, plus `ws2_32.dll`, `winmm.dll`, and `ole32.dll` in `keychron-mouse-gui.exe` for Cross-Screen, Sound Lab, and embedded WIC device visuals, lazy-loading `BluetoothApis.dll`, `winhttp.dll`, `bcrypt.dll`, `shcore.dll`, and `dwmapi.dll` on demand) with zero external runtime dependencies.

## Suite Components

| Binary | Role |
|---|---|
| `keychron-battery-tray.exe` | System tray battery monitor, OSD toast, hardware push monitor, Named Pipe IPC, Battery Protector, Assist |
| `keychron-mouse-gui.exe` | Overview dashboard and eight configuration pages, Dynamic DPI, Battery History, Macro Packs, 8000 Hz Tester, Aim Lab, Cross-Screen & Tools |
| `keychron-battery.exe` | Console/scripting CLI (`--raw`, `--json`, `--profile`, `--set-dpi`, `--set-rate`, `--rawaccel`, `--pipe-cmd`, `--watch`, `--list`) |

## Mouse Configurator & Aim Lab (`keychron-mouse-gui.exe`)

### Sidebar

Use **Ctrl+B** or the panel button at the top to switch between expanded and compact layouts. The suite remembers the layout after restart. Hover over an icon for its label. **Ctrl+1** through **Ctrl+8** open the specialist pages and **Ctrl+9** opens Overview.

- Open the workspace menu from any page. Choose a numbered workspace or **Customize workspace**. A linked workspace shows its profile number in the menu. Switching workspaces keeps your current page open.
- Select the device card to open battery history. Hover over it for firmware and connection details.
- Select **P1** through **P5** to switch onboard profiles and **Rename** to edit the current label. In compact mode, open the profile button to switch or rename.
- Refresh, theme, import and export stay in the bottom two rows in both layouts.

### Menus and dialogs

Every menu, message and dialog uses the same theme, accent, cards and buttons as the pages, in both the configurator and the tray. **Esc** closes a dialog, **Enter** presses the focused button and the arrow keys move through menus. The tray reads the saved theme from `%APPDATA%\KeychronMouseSuite\appearance.ini`. Windows still draws the file pickers.

### Dashboard and specialist pages

Open **Overview** with **Ctrl+9** or `--tab overview`. **Ctrl+K** searches pages, settings and commands. Use **Customize** to manage up to eight saved workspaces, change card visibility, choose colors and motion, or select a startup page. Choose **New** for a clean layout or **Duplicate** to copy the current cards. Both start unlinked. Drag cards to reorder them, or focus a card and use **Ctrl+Left/Right**. **Ctrl+Up/Down** cycles the workspace’s card sizes. Smart startup preserves the current mouse profile. A workspace can request a profile when selected manually. Auto-Switch takes priority. Exit an older tray and run the matching tray from this build before using profile links.

**Ctrl+S** opens Review changes. DPI, polling, sensor settings, angle, global debounce and sleep retain drafts by profile and work mode across launches. Check the destination and any conflicts after reconnecting. Use an individual Apply button on a page, or tick the changes you want in Review and choose **Apply**. **Discard** removes the ticked drafts. Button assignments, macros and per-key debounce use their own controls.

Batch writes run one at a time, and each one is read back. If a write fails, the profile changes or the mouse disconnects, the batch stops. **Last apply** then lists every setting as confirmed, not confirmed or not tried. The record is kept on disk, so it is still there if the app was closed halfway. Settings that were not confirmed stay in your drafts. Refresh and review them before trying again. Search for **Last apply** to open the list later.

**Import** opens **Compare and restore**, which lists each section of the file beside the value on the mouse. Tick the sections you want. **Add to drafts** stages the performance settings for review. **Restore** first saves a backup of the mouse, then writes one section at a time and reads each one back. It covers DPI, polling, sensor, debounce, sleep, angle, per-button debounce, pairing buttons, scroll guard, the Dynamic DPI curve, wireless enhancement, the battery light, and every button with its macro. Sections that the file or the mouse does not support say so. If a restore stops, import the same file again. Only the sections that still differ are ticked.

To copy performance settings, search for **Duplicate profile settings**, switch to the destination profile and run the command again. **Restore profile backup** reads the latest `before-P<profile>-mode<mode>.json` beside the battery history file. A later backup for that slot and mode replaces it. Export a separate JSON copy for long-term recovery.

The Dynamic DPI editor accepts numeric speed and gain as well as mouse dragging. Select a point and choose **Set point** before applying. In Macros, new steps go after the selected step, or to the end.

- **Keys**: pick from the list, or press the keyboard button beside it and click the key on the picture. Buttons has the same button for its primary, secondary and rapid-fire keys. The mouse sends key positions, so a key that types something else on your layout shows both characters.
- **Recording**: keys are recorded by position. Clicks and the wheel are recorded inside the step list. **Esc** stops, and keys still held down get their release.
- **Editing**: select one or more steps to drag, cut, copy, paste, duplicate or delete them. **Ctrl+Up/Down** moves them, and **Enter** or a double click changes a key, a mouse action or a delay. **Esc** cancels a drag. **Type text** turns a sentence into steps. **More** has a menu to set, scale, limit or remove delays.
- **Pairs**: the list marks keys that are never released or are released before they are pressed. **Fix keys without a pair** repairs them, and **Write to Mouse** offers it too.

Macros save themselves. Every macro keeps its own undo history until the app closes, and a deleted macro comes back with Undo.

**Aim history** charts completed runs that share a test, DPI, polling rate, sensor settings, connection and RawAccel setup. Select any run in the table to compare the others with it. The table says what was different in the rest. Runs saved by earlier versions are listed without a recorded setup.

In Cross-Screen, **Monitor layout** shows this PC’s displays to scale and the other computer beside them. Drag the other computer to a side, press an arrow key, or press **Space** for a menu. **Delete** turns edge crossing off. The highlighted sides are where the pointer leaves this PC. The other screen has a dashed outline until its size is known.

**Ctrl+P** simulates DPI on the DPI page, previews timing in Macros, and opens history in Aim or Tools. The hardware trial button stays disabled until a wired model and firmware have passed physical recovery tests. No device is qualified in this version. A pending trial record would contain the USB serial, device and profile details, and original and proposed DPI values in `dpi-trial-v1.bin` beside battery history. **Ctrl+F** finds actions in Buttons. In Macros, use **Ctrl+Z** and **Ctrl+Y** outside text fields to undo and redo. In Auto-Switch, rules run from top to bottom and the first match wins. **Ctrl+Up/Down** reorders the selected rule. A rule that an earlier one hides shows which row wins.

Each configuration page opens with a row of cards. Use Tab and Space to select one. Device readings in this row reflect the last read from the mouse. Edits stay in the controls below until applied.

| Page | What to try |
| --- | --- |
| DPI & Polling | Pick a stage and compare its horizontal sensitivity with the mouse, then open Preview DPI. |
| Sensor & Power | Adjust tracking and scroll behavior separately. Debounce, sleep and pairing have their own views. |
| Buttons | Select a physical control from the top row or the diagram. Left-click protection applies to both. |
| Macros | Record steps or pick keys on the keyboard picture, arrange them, then choose Preview timing to follow the sequence without sending input. |
| Aim Lab | Compare the calibration radar with past runs in Aim history. Driver & Export shows the current input DPI. |
| Auto-Switch | Manage rules and shortcuts, then check Activity for recent operations. |
| Cross-Screen | Arrange the other computer beside your displays. Manage connections and trusted computers. Clipboard & Files shows session transfer counts. |
| Tools | Open the input tester, battery history, DPI curve or presets from Diagnostics. Typing Test, Sound Lab and Sensor advice have their own cards. |

### Configuration features

Launch `keychron-mouse-gui.exe` directly or right-click the tray icon and choose **Open configurator**. All vendor HID reads and writes share the named bus mutex `Local\KeychronVendorHidIoMutex` so the tray and GUI never collide on the receiver pipe.

- **Profiles (`P1`–`P5`)**: switch active onboard profiles (`0x0E`), rename profiles locally (synced with the tray), import/export community profile JSON snapshots (`keychron-m7-8k-profile.json`) with optional `"name"`, `"author"`, `"description"`, and `"tags"` preview + Left-Click safety validation, or launch with `--tab <name|1-9>`, `--history`, `--dump-json`, `--version`, `--help`.
- **Multi-Protocol Auto-Detection**: supports `8k` (`0xB3`/`0xB5` M7 8K / M6 8K / M5), `kc_lite` (`0xB3`-only), `8k_nordic` (`0x00` report framing), and `4k` (`M2 / M3 / M3 Mini / M4 / M6 4K`).
- **DPI & Polling**: configure 1–5 active DPI stages (split X/Y or locked, ergonomic piecewise-linear slider with `Enter` commit, under-mouse physical LED color indicators, Game Presets, Dynamic DPI Curve modal, sensor preset reset; automatically falls back to `29950` on M7 8K firmware `v1.0.1` which rejects `30000`), independent wired/wireless polling rates (`125 Hz`–`8000 Hz` with LED dot indicators), and launch the **Live 8,000 Hz Polling Rate & Switch Bounce Tester** (`WM_INPUT` + QPC real-time sparkline, interval jitter, All Mice / Keychron-only filter, and 5-button `< 30 ms` chatter detection).
- **Performance & Power**: Lift-Off Distance (`0.7` / `1.0` / `2.0 mm`), Motion Sync, Angle Snap, Ripple Control, conditional Sensor Angle calibration (`-30..+30 deg`), `20K FPS` PAW3950 optical scan mode (with readback confirmation and header/card/tray badges), Scroll Enhancement (`Shift+Wheel` horizontal scroll & speed scaling), hardware/software Scroll Guard, Wireless Enhancement, Battery Indicator LED toggle, debounce time (`0–20 ms` plus per-key debounce), wireless sleep timer (`1–240 min`), Ultra-Link pair-key hold timing, Factory Reset, and the **Battery History...** discharge curve & per-rate endurance modal.
- **Buttons**: full remap matrix with mouse (including sustain horizontal scroll), keyboard (`HidUsage` + 8-bit Left/Right modifier flags), DPI, profile cycle, macro slot, and disabled bindings, plus **Left-Click lock** confirmation before overwriting Button 1 and arrow-key navigation across the schematic.
- **Macros & Packs**: live keyboard/mouse recorder, multi-select step editor with timeline, on-screen keyboard, Fixed Interval vs Recorded Delay transmission handling, short (`0x54`) and multi-chunk long (`0x71`/`0x72`) macro upload/readback (`0x64`), local macro library persistence, and shareable `keychron-macro-pack` JSON **Export Pack...** / **Import Pack...** workflows.
- **Aim Lab**: 8,000 Hz `WM_INPUT` 360-degree horizontal & directional sweep trainer that measures wrist-tilt angle, polar bias/skew, speed curve fit, blind A/B testing, asynchronous signed RawAccel v1.7.0 `settings.json` generation and `writer.exe` deployment scoped strictly to Keychron M7 8K / Ultra-Link 8K hardware IDs (`HID\VID_3434&PID_D028&MI_00`, `HID\VID_3434&PID_D056&MI_00`), plus **live read-only kernel verification** (`IOCTL_RA_GET_VERSION` + `IOCTL_RA_READ` on `\\.\rawaccel`, **Verify Live** button, and post-Apply/Reset readback confirming the driver actually latched the curve).
- **Auto-Switch (Keychron Assist)**: bind up to 32 `.exe` applications (picked from live open windows or browsed) to specific onboard mouse profiles with optional fallback profile restoration and Quick Launch shortcuts; rules run in `keychron-battery-tray.exe` via `EVENT_SYSTEM_FOREGROUND` at `0%` idle CPU even after the GUI is closed.
- **Cross-Screen (LAN KVM & Transfer)**: starts lazily when opening Tab 7 — UDP `47470` peer discovery, TCP `47471` PIN pairing with PBKDF2-HMAC-SHA256 (`20,000` iters) & mutual challenge-response authentication, post-auth Encrypt-then-MAC framing, edge-crossing mouse/keyboard forwarding (with optional `Ctrl` hold), clipboard sync (up to 4 MB), Mark-of-the-Web file transfer, and trusted-peer management.
- **Tools Hub**: Key & Mouse Sound Lab (built-in acoustic schemes + custom `.wav`), Device Doctor & Capability Map, and a Typing Speed Test.
- **Keyboard Shortcuts & Accessibility**: `Ctrl+1`–`Ctrl+9` and `Ctrl+Tab`/`Ctrl+Shift+Tab` switch tabs; `Tab`/`Shift+Tab` and arrow keys navigate all controls cleanly in Dark or Light mode with 2x supersampled anti-aliased controls.

## Battery Tray & Protector (`keychron-battery-tray.exe`)

### Tray Icon States

| Display | Meaning |
|---|---|
| `45` (White / Charcoal) | Normal live reading matching Windows dark / light taskbar theme |
| `25` (Yellow / Amber) | Recommended charge window reached (`<= 25%` Longevity / `<= 20%` Balanced) |
| `12` (Red) | Critical low battery (`<=` your low-battery alert threshold) |
| `45` (Green) | Charging below the recommended ceiling (or calibrating to `100%`), polls every `2m` |
| `80` (Cyan / Azure) | Recommended max charge ceiling reached (`>= 80%` / `>= 90%`) — unplug to protect battery |
| `45` (Muted gray) | Mouse asleep (`KC_HID_TIMEOUT`); keeps last known percentage until movement wakes it |
| `--` / `!` | Initial startup check (`--`) or device disconnected / I/O error (`!`) |

### Tray CPU & RAM Footprint

Measured live on Windows x64 (`keychron-battery-tray.exe`, Ultra-Link 8K `2.4GHz` session):

| Metric | Measured Footprint | Notes |
|---|---:|---|
| **Idle CPU** | **`0.00%`** (`0.00 ms` / 2s) | Blocked on `GetMessageW` + `WaitForMultipleObjects`; zero timer/busy loops |
| **Startup CPU** | **`~47 ms`** (`46.9 ms`) | Cold launch, initial HID poll, paired PID lookup, and first `HICON` render |
| **Private RAM** | **`~4.6 MB`** (`4.57 MB`) | Actual per-process private memory commit |
| **Working Set** | **`~12.7 MB`** (`12.66 MB`) | Includes shared Windows `SHELL32.dll` / `GDI32` / `CfgMgr32` pages |
| **Handles & GDI** | **`128` handles** | `17` GDI objects / `9` USER objects (`16`-slot MRU icon cache caps GDI growth) |
| **Loaded DLLs** | **`29` DLLs** | Uses `CfgMgr32`; avoids `SETUPAPI.dll`, `CRYPT32.dll`, lazy-loads `BluetoothApis.dll`, `winhttp.dll`, `bcrypt.dll` |

### Tray Features

- **Native Windows 11 typography**: renders `Segoe UI Variable Text` Regular at `0.75×` tray icon size (`12 DIPs`, falling back to `Segoe UI` on Windows 10) into a `16`-slot MRU in-memory `CreateIconIndirect` `HICON` cache (zero temp `.ico` files, bounded GDI handles).
- **Charging & Battery Protector (Charge Cycle Manager)**: decodes byte `20` charging status (`0x80`), polls every `2m` while charging, and helps extend Li-ion lifespan with:
  - **Recommended charge bands**: `Longest battery life (25–80%)` (default), `Balanced (20–90%)`, or `Off`. Turns the tray number yellow/amber at the plug-in floor (`25%`) and cyan/blue with an unplug notification at the ceiling (`80%`). *(Neither Keychron mouse firmware nor standard Windows USB ports expose a software VBUS cutoff without disconnecting data, so capping uses visual/toast alerts.)*
  - **Laptop battery guard**: uses `GetSystemPowerStatus` and `PBT_APMPOWERSTATUSCHANGE` to warn earlier when charging the mouse drains a low laptop battery (`<= 25%` while mouse `>= 50%`) and reminds you at `80%`.
  - **Calibration cycle manager**: tracks cumulative `%` charged (with trickle-wobble deadband) and calendar days in Registry; recommends a `100%` fuel-gauge calibration every `10` equivalent cycles or `90` days quarterly (`>= 1` cycle used; `180`-day max idle fallback), lifting the `80%` alert until `100%` is reached and resetting counters automatically.
- **Active drain estimator & persistent discharge log**: tracks discharging usage across connected intervals and records a bounded `512`-sample CSV ring log under `%APPDATA%\KeychronMouseSuite\battery_history.csv` for **Battery History & Endurance** curve analysis.
- **Translucent OSD toast & Named Pipe IPC**: optional non-activating **32-bit premultiplied ARGB** OSD pill (**On-screen banner** in the tray menu, with four positions and a preview) featuring a soft Gaussian drop shadow, subtle ambient LED glow, fringe-free 2x supersampled grayscale text (`1600 DPI`, `2000 Hz`), compact stage micro-dots, and 60 fps glide with zero-blink rapid clicks (driven by an overlapped `MI_04` monitor thread at `0%` idle CPU), plus local-only Named Pipe commands on `\\.\pipe\KeychronMouseSuiteIPC` (reporting `"dpi_led"`, `"rate_led"`, `"fps20k"`, and `"rawaccel"` in `status`).
- **Event-driven wakeups & instant exit**: uses `WM_POWERBROADCAST` resume, `GUID_CONSOLE_DISPLAY_STATE` Modern Standby wake (60s cooldown), VID-filtered `WM_DEVICECHANGE` hotplug (`1.5s` settle on USB unplug), on-demand Raw Input mouse wake (`VID_3434` only — ignores touchpads and other mice, and scales prolonged sleep backoff up to your **Check battery** interval while armed), `TaskbarCreated` recovery, and `CancelIoEx` cancellation on quit.
- **Per-Monitor V2 DPI & theme aware**: adapts live to `WM_DPICHANGED`, `WM_DISPLAYCHANGE`, and `ImmersiveColorSet` (`SystemUsesLightTheme`).
- **Persisted state & native self-update**: stores tray settings and Battery Protector counters under `HKCU\Software\KeychronMouseSuite`, GUI/Aim Lab configs (`m7_config.json`, `m7_aim_calib.json`, `rawaccel_m7_settings.json`) under `%APPDATA%\KeychronMouseSuite`, and auto-start under `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\KeychronMouseSuite` (with automatic one-time migration from `KeychronBatteryTray`). Clicking **Check for updates** lazy-loads `winhttp.dll` + `bcrypt.dll`, validates the release URL and SHA-256 digest, and runs a native `--apply-update` atomic binary swap inside the install directory without spawning `cmd.exe`.

### Tray Menu

Run `.\build\keychron-battery-tray.exe` (CLI target overrides `--vid`, `--pid`, `--interface` take runtime precedence and are preserved when enabling startup).

- **Left-click**: refresh battery reading immediately.
- **Right-click** opens a menu drawn in the theme and accent chosen in the configurator:
  - The top rows show the link and reading time, the mouse and its charge, DPI and polling rate, and the time left at the current drain.
  - **Open configurator** opens `keychron-mouse-gui.exe`. **Refresh now** reads the mouse again.
  - **Profile** switches between `P1` and `P5` by name, turns **Switch by app** on or off, and opens the rules with **Edit rules...**. Profiles cannot be switched over Bluetooth.
  - **On-screen banner** turns the banner on or off, sets its position and shows a preview.
  - **Device** detects the mouse automatically or always uses the one you pick.
  - **RawAccel** appears when the driver is installed. Select it to open Aim Lab.
  - **Battery history...** opens the charge graph.
  - **Battery protection** sets the charge range (`Longest battery life 25–80%`, `Balanced 20–90%` or `Off`), the laptop battery warning and calibration. **Charge to 100% next time** starts a calibration, **Remind me in 14 days** postpones a due one and **Mark as calibrated** resets the counters.
  - **Alerts** sets the low battery level (`Off`, `10%`, `15%` or `20%`) and the full charge message.
  - **Check battery** sets how often the tray reads the mouse (`5`, `15`, `30` or `60` minutes).
  - **Start with Windows**, **Check for updates** (downloads from GitHub Releases, verifies the SHA-256 and restarts the tray), **Copy diagnostics** (copies JSON status) and **Quit**.

## CLI Tool (`keychron-battery.exe`)

```powershell
.\build\keychron-battery.exe             # auto-detect -> "Battery: 43% (2.4GHz)"
.\build\keychron-battery.exe --watch 2   # poll every 2s until Ctrl+C
.\build\keychron-battery.exe --profile 2        # switch to onboard Profile 2 and print status
.\build\keychron-battery.exe --set-dpi 1600     # update active DPI stage value
.\build\keychron-battery.exe --set-rate 4000    # switch active link polling rate
.\build\keychron-battery.exe --rawaccel         # inspect live RawAccel kernel driver status
.\build\keychron-battery.exe --rawaccel --json  # JSON RawAccel status + Aim Lab match check
.\build\keychron-battery.exe --pipe-cmd status  # query running tray via local Named Pipe IPC
.\build\keychron-battery.exe --raw              # bare integer percentage (e.g. 43)
.\build\keychron-battery.exe --json      # structured JSON for scripts
.\build\keychron-battery.exe --list      # list detected Keychron HID interfaces
.\build\keychron-battery.exe --list --json
.\build\keychron-battery.exe --pid 0xd028 --interface 4 --debug
```

Sample `--json` output:

```json
{"ok":true,"vid":"0x3434","pid":"0xd028","interface":4,"protocol":"8k","product":"Keychron M7 8K","paired_pid":"0xd056","link":"2.4GHz","profile":1,"dpi":1600,"polling_hz":2000,"battery":45,"charging":false}
```

| Flag | Description |
|---|---|
| `--list` | List Keychron HID interfaces and exit |
| `--watch [seconds]` | Poll continuously (`1–3600s`, default `5s`) until `Ctrl+C` |
| `--profile <1-5>` | Switch active onboard profile (`1–5`) before reporting status |
| `--set-dpi <50-30000>` | Update active DPI stage value (`step 50`; M7 8K FW `v1.0.1` falls back to `29950` for `30000`) |
| `--set-dpi-stage <1-5>` | Switch active DPI stage index (`1–5`) |
| `--set-rate <hz>` | Set active polling rate (`125`, `250`, `500`, `1000`, `2000`, `4000`, `8000`) |
| `--pipe-cmd <command>` | Send `status`, `refresh`, `profile`, `dpi`, `dpi_stage`, `rate`, `assist`, or `osd` over `\\.\pipe\KeychronMouseSuiteIPC` |
| `--rawaccel` | Inspect live RawAccel kernel driver status, active curve, and Aim Lab match (works with `--json`) |
| `--vid <hex\|dec>` | Vendor ID (default: `0x3434`) |
| `--pid <hex\|dec>` | Product ID (auto-detects if omitted) |
| `--interface <n>` | USB interface number `0–255` (auto-detects if omitted) |
| `--timeout <ms>` | Per-attempt HID response timeout (`100–10000`, default `1500`) |
| `--raw` | Print bare percentage integer only |
| `--json` | Structured JSON output (compatible with query, `--watch`, and `--list`) |
| `--debug` | Print raw HID caps, transport method, and packet bytes to stderr |
| `--version`, `-v` | Print version and exit |
| `--help`, `-h` | Show usage help |

## Download & Install

Grab the latest `keychron-mouse-suite-win64-v*.zip` from [GitHub Releases](https://github.com/mammadow/keychron-mouse-suite/releases) (built by CI with `SHA256SUMS.txt`), extract it, and run `keychron-battery-tray.exe` or `keychron-mouse-gui.exe`.

Or install directly via [Scoop](https://scoop.sh) using the auto-generated release manifest (populated with each release's exact SHA-256):

```powershell
scoop install https://github.com/mammadow/keychron-mouse-suite/releases/latest/download/keychron-mouse-suite.json
```

> **Upgrading from v1.x (`keychron-battery-tray`)**: Existing v1.6.2 tray builds cannot auto-update across the repository rename because the updater enforces the `mammadow/keychron-battery-tray` download prefix. Download `v2.0.0` once manually (or reinstall via Scoop); your Registry preferences, Battery Protector cycle counters, startup entry, M7 config, and Aim Lab data migrate automatically into `KeychronMouseSuite` on first launch.

## Build & Test (MinGW-W64 or MSVC)

Install both C and C++ compilers with the Windows headers and import libraries for Direct2D and DirectWrite.

### MinGW-W64 + Ninja (CMake Presets)

```powershell
cmake --preset release
cmake --build --preset release --parallel
ctest --preset release --verbose
```

### Visual Studio / MSVC (CMake Preset or x64 Native Tools Command Prompt)

```powershell
# From an initialized MSVC x64 Developer Shell (Launch-VsDevShell.ps1 -Arch amd64):
cmake --preset msvc-release
cmake --build --preset msvc-release --parallel
ctest --preset msvc-release --verbose
```

## Layout

| Path | Purpose |
|---|---|
| `src/` | Pure C17 protocol/math (`protocol`, `m7_protocol`, `glyph_blit`, `aim_calib`, `cross_proto`) + Win32 implementation (`hid_win`, `m7_hid_win`, `aim_rawaccel_win`, `cross_win`, `osd_win`, `icon_render`, `settings_win`, `updater_win`, `gui_storage_win`, `popup_win`, `theme_core`, `gui_theme`, `gui_dialogs`, `gui_sidebar`, `gui_studio`, `gui_drafts`, `gui_trial`, `gui_render_win`, `gui_main`, `gui_dyn_dpi`, `gui_hz_tester`, `gui_batt_history`, `gui_tab_*`, `tray_main`, `cli_main`) |
| `assets/` | PerMonitorV2 DPI & `longPathAware` manifests (`app.manifest`, `gui.manifest`), icons (`app.ico`, `gui.ico`), version template (`version.h.in`, `version_info.rc`), and binary `.rc` files |
| `tests/` | CTest suites (`test_core.c`, `test_win.c`) |
| `packaging/scoop/`, `packaging/winget/` | Scoop (`keychron-mouse-suite.json`) and WinGet v1.6.0 (`mammadow.KeychronMouseSuite.*.yaml`) manifest templates |
| `.github/` | MinGW (Release/Debug) + MSVC CI, release automation, Dependabot, and issue/PR templates |
| `CONTRIBUTING.md`, `SECURITY.md` | Contributor architecture/build guide and security/update policy |
| `legacy/` | Original Python scripts (`keychron_battery.py`, `keychron_battery_tray_native.pyw`, `requirements.txt`) |

## Protocol Notes

Based on Keychron's vendor HID protocol documented in [csutcliff/keychron-battery-dkms](https://github.com/csutcliff/keychron-battery-dkms) and live hardware captures on Keychron M7 8K (`0xD056`) + Ultra-Link 8K (`0xD028`, `MI_04`, `UsagePage 0xFFC1`):

- **Battery status (`0xB3 0x06` → `0xB4 0x06`)**: send a zero-padded `64`-byte report (`WriteFile` / `HidD_SetFeature`) starting with `[0xB3, 0x06]`; decode byte `20` (`0x80` = charging, `0x7F` = `0–100%`) as well as active profile, DPI stage/value, and polling Hz telemetry.
- **Paired mouse lookup (`0xB5 0x03` → `0xB6/0xB5 0x03`)**: query the Ultra-Link 8K receiver (`0xD028`) for up to `3` paired slots at offset `3` (stride `5`: little-endian `VID`, `PID`, link state). Built-in PIDs: `0xD037` (`Keychron M3 Mini 4K`), `0xD03C` (`Keychron M3 4K`), `0xD040` (`Keychron M4 4K`), `0xD041` (`Keychron M3 Mini 4K Metal`), `0xD045` (`Keychron M2 4K`), `0xD046` (`Keychron M6 4K`), `0xD048` (`Keychron M5`), `0xD049` (`Keychron M6 8K`), `0xD056` (`Keychron M7 8K`).
- **M7 8K configurator (`0xB3` / `0xB4` / `0xB5` / `0xB6`)**: profile select (`0x0E`), sleep (`0x0A`), pair keys (`0x0B`), factory reset (`0x0F`), battery indicator LED (`0x26`), DPI (`0x40` / `0x48`–`0x49`), polling rate (`0x41` / `0x4A`–`0x4B`), sensor/LOD/angle/debounce (`0x42`/`0x43`), extension features (`0x47`, `0x4C`–`0x4D`), Dynamic DPI curve/speed (`0x4E`–`0x4F`, `0xAA`), Scroll Guard (`0x5A`, `0x6A`), button map (`0x52`/`0x62`), and short (`0x54`) / multi-chunk long (`0x71`/`0x72`) macros + readback (`0x64`), serialized across tray and GUI via `Local\KeychronVendorHidIoMutex`. *(Vendor DFU firmware flashing `0xB2` is intentionally omitted to avoid bricking mice without official bootloader recovery images.)*

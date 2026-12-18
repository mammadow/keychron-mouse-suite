# Changelog

All notable changes to **Keychron Mouse Suite** are documented in this file.

## [2.3.0] - 2026-12-18

### Added
- **Translucent On-Screen Display (OSD) & Hardware Push Monitor (`src/osd_win.c`, `src/tray_main.c`)**: added a click-through, non-activating layered Win32 OSD toast (`WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE`) with lazy-loaded Win11 rounded corners (`dwmapi.dll` via `LOAD_LIBRARY_SEARCH_SYSTEM32` + `CreateRoundRectRgn` Win10 fallback) and smooth fade animation. Shows brief status pills on Assist auto-switches, tray/IPC profile switches, and hardware button changes detected via a zero-idle-CPU overlapped `MI_04` push monitor thread (`kc_parse_monitor_packet`), toggleable via **Profile -> Show OSD banner on switches** (`OsdEnabled`).
- **Battery Discharge History & Endurance Curve (`src/gui_batt_history.c`, `src/protocol.c`, `src/settings_win.c`)**: added an atomic bounded `512`-sample CSV ring log (`%APPDATA%\KeychronMouseSuite\battery_history.csv`), per-polling-rate drain analytics across `1000 Hz`, `2000 Hz`, `4000 Hz`, `8000 Hz`, and `8000 Hz + 20K`, and a dark/light themed modal chart displaying current metrics, 0–100% discharge polyline, rate-by-rate endurance bars, CSV export, and history reset (via Tab 2 **Battery History...**, Tray **Battery Protector -> Battery history & endurance...**, or `keychron-mouse-gui.exe --history`).
- **Multi-Protocol Support (`8k`, `kc_lite`, `8k_nordic`, `4k`)**: extended `protocol`, `m7_protocol`, `hid_win`, and `m7_hid_win` to auto-detect and read/write `kc_lite` (`0xB3`-only 63B), `8k_nordic` (`0x00` Report ID, `0xA1-sum`, `cmd=4` sensor/system + `cmd=10` save), and `4k` (`M2/M3/M3 Mini/M4/M6 4K`, unified `cmd=4` + `cmd=1` power + `cmd=64` receiver ID mapping + `cmd=10` save) alongside M7 8K (`0xB3`/`0xB5`), surfacing `"protocol"` in CLI/GUI/IPC JSON and non-8K badges in the GUI header.
- **External Trigger CLI Flags & Local-Only Named Pipe IPC (`src/cli_main.c`, `src/tray_main.c`)**: added `--set-dpi <50-30000>`, `--set-dpi-stage <1-5>`, `--set-rate <hz>`, and `--pipe-cmd <command>` to `keychron-battery.exe`, backed by an overlapped byte-mode Named Pipe server (`\\.\pipe\KeychronMouseSuiteIPC`, `PIPE_REJECT_REMOTE_CLIENTS | FILE_FLAG_FIRST_PIPE_INSTANCE`, `TokenUser`-only DACL) supporting `status`, `refresh`, `profile`, `dpi`, `dpi_stage`, `rate`, `assist`, and `osd`.
- **Community Profile Metadata, Standalone Macro Packs & WinGet Manifests**: added optional `"name"`, `"author"`, `"description"`, and `"tags"` metadata to profile JSON export/import with import confirmation preview, added standalone `keychron-macro-pack` export/import (**Export Pack...** / **Import Pack...**) on Tab 4, and added WinGet schema v1.6.0 portable YAML templates under `packaging/winget/` plus automated release packaging in `.github/workflows/release.yml`.

## [2.2.0] - 2026-12-17

### Added
- **App-Specific Profile Auto-Switching (Keychron Assist)**: added a new **Auto-Switch** tab (`Ctrl+6`, `--tab assist`) with a 32-rule executable editor, live running-window picker (`EnumWindows`), `.exe` browser, global enable toggle, and fallback profile behavior. `keychron-battery-tray.exe` runs `SetWinEventHook(EVENT_SYSTEM_FOREGROUND)` with a `250 ms` debounce (`0%` idle CPU) and switches onboard mouse profiles in the background even when the GUI is closed.
- **Live 8,000 Hz Polling Rate & Switch Bounce Tester**: added a real-time `WM_INPUT` + QPC modal launcher from the DPI & Polling tab displaying live/peak/average polling Hz, interval jitter (`ms`), a scaled sparkline chart, an All Mice / Keychron-only input toggle, and a 5-button `< 30 ms` switch chatter detector.
- **Zero-Overhead Live Telemetry & Tray Profile Switcher**: `0xB4 0x06` battery polls now also decode active profile (`P1`–`P5`), DPI, and polling Hz (`kc_parse_status_telemetry`), feeding a new **Profile** tray submenu (with custom profile labels and Assist toggle), a second tooltip line (`P# · DPI · Hz`), extended **Copy diagnostics** JSON, and CLI JSON output (`profile`, `dpi`, `polling_hz`).
- **CLI Profile Switching & GUI Deep-Linking**: added `keychron-battery.exe --profile <1-5>` (composable with `--json`) and `keychron-mouse-gui.exe --tab <name|1-6>` with single-instance window activation and tab switching (`WM_APP_SELECT_TAB`).
- **Sensor Angle Tunability & Hardware Parity**: added `kc_m7_build_angle_set_req` (`0x42` bytes `9..11`) and conditional Tab 2 Sensor Angle controls (`-30..+30 deg`) when `angle_support` is reported by firmware, sustain-scroll binding decoding (`0x4000FF`/`0x400001`), Keychron Launcher factory-reset sequencing (`setDebounce(8)` -> `reset(all)` -> `2500 ms` settle -> restore Left Click Lock), and expanded `kc_model_name_for_pid()` across 9 verified Keychron mouse PIDs (`0xD037`, `0xD03C`, `0xD040`, `0xD041`, `0xD045`, `0xD046`, `0xD048`, `0xD049`, `0xD056`).
- **Repository Health & Governance**: added structured GitHub issue/PR templates, Dependabot config, `CONTRIBUTING.md`, and `SECURITY.md`.

### Security & Hardening
- Applied `SetSearchPathMode(BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE | BASE_SEARCH_PATH_PERMANENT)` and `SetDllDirectoryW(L"")` consistently across all three executables (`keychron-battery-tray.exe`, `keychron-mouse-gui.exe`, `keychron-battery.exe`), and extracted atomic `%APPDATA%\KeychronMouseSuite\m7_config.json` storage into `settings_win` without pulling `comdlg32.dll` into the tray or CLI binaries.

## [2.1.1] - 2026-12-16

### Fixes
- Guarded `WM_SETREDRAW` anti-flicker wrapping in `kc_toggle_subclass_proc` with `IsWindowVisible(hwnd)` so hidden toggles (`Wired USB` / `Wireless 2.4G` on unified-rate firmware, independent Y-axis DPI when unsupported, and Button modifier checkboxes for non-Keyboard actions) are never accidentally made visible by `BM_SETCHECK` or `WM_ENABLE`.
- Gated the Polling Rate card subtitle (`Wired & 2.4G Stages` vs `Up to 8000 Hz`) on `report_rate_separate_support`.
- Centered the checked radio button inner indicator cleanly (`kc_scale(app, 5)` inset).
- Bound CLI version assertion in `tests/test_win.c` to generated `KC_APP_VERSION`.

## [2.1.0] - 2026-12-16

### Security & Updater
- Replaced `cmd.exe` / `%TEMP%` self-update staging with a native Win32 `--apply-update` / `--cleanup-update` helper staged inside `<install_dir>\.kc_upd_<pid>_<rand64>` using `BCryptGenRandom`, `OpenProcess(SYNCHRONIZE)` parent wait, atomic NTFS rename-aside backups (`*.old`), and reparse-point/junction-safe directory deletion.
- Added strict GitHub Release URL prefix/character allowlist checks (`kc_validate_release_url`), recursive Scoop manifest parsing requiring nested `"architecture" -> "64bit"`, TLS 1.2/1.3 enforcement, immediate `kc_updater_cancel_active_http()` cancellation on tray shutdown, and hardened WinHTTP error handling.
- Hardened Win32 DLL search paths (`SetSearchPathMode` / `SetDefaultDllDirectories` at startup) and `SearchPathW` lookup for `writer.exe` (`%PATH%` only, avoiding CWD DLL/EXE planting), plus `OFN_NOCHANGEDIR` across file dialogs.
- Enabled PE exploit mitigations across all MinGW and MSVC targets (`DYNAMICBASE`, `NXCOMPAT`, `HIGHENTROPYVA`, `TSAWARE`, MSVC `/guard:cf`) with `<trustInfo asInvoker>` and `<longPathAware>` manifests, while maintaining zero external runtime DLL dependencies.

### HID, Protocol & Firmware Correctness
- Serialized vendor HID transfers with cancellable `kc_hid_lock_vendor_bus_ex` that aborts safely if acquisition is cancelled/interrupted instead of proceeding unlocked, and fixed `CM_Get_Parent`/`CM_Get_Device_IDW` buffer bounds, `MI_XX` boundary parsing, and vendor usage-page `< 0xFF00` filtering.
- Improved standard HID battery scaling (`int64_t` / `HidP_GetScaledUsageValue` with streaming enumeration) and BLE GATT handling (`BLUETOOTH_GATT_FLAG_FORCE_READ_FROM_DEVICE` fallback + wired-USB preemption).
- Fixed M7 protocol edge cases: `base_config` angle decoding (`>= 128U`) and field clamping, `kc_m7_sort_dpi_stages` index tracking across all 3 work modes, `kc_m7_prepare_macro_for_tx` aliasing safety, macro body zero-padding and modifier decoding, `kc_m7_build_pair_keys_set_req` command byte (`0x09`), and M7/Aim JSON parsers rejecting non-finite numbers, exponent bombs, control characters, and trailing data.
- Hardened `m7_hid_win` overlapped I/O (`WAIT_FAILED` guard, zeroed RX buffers, exact length validation, and `stop_event` abort handling) and removed dead keys-read commands.

### 8,000 Hz Aim Lab & RawAccel Integration
- Extracted 8000 Hz Raw Input wrist-swipe and EMA ballistic flick trackers (`kc_aim_swipe_tracker_*`, `kc_aim_flick_tracker_*`) into pure testable C (`aim_calib.c/.h`) and expanded `writer_path` to `780` UTF-8 bytes.
- Scaled arena cursor sensitivity by monitor DPI, debounced window reactivation clicks, guaranteed clean modal window/cursor/Raw Input teardown, aligned `RAWINPUT` buffers via union, and checked `RegisterRawInputDevices` return values.
- Moved `writer.exe` Apply & Reset execution off the UI thread onto the worker queue (`KC_JOB_RA_APPLY`, `KC_JOB_RA_RESET`), disabled `Apply to RawAccel` until a valid calibration and driver exist, and re-probed driver status on Refresh and Tab 5 entry.

### GUI, Theme, DPI & Accessibility
- Replaced blocking `Sleep` delays in the worker thread with `stop_event`-interruptible waits, widened shutdown worker join to `8s` with queued payload draining, and deferred `WM_DEVICECHANGE` hotplug refreshes that arrive while busy.
- Eliminated toggle/button repaint flicker via `WM_SETREDRAW` batching and double-buffered header profile pills, DPI/Polling stage pills, and macro lists; fixed Dark/Light mode stage contrast, `TBM_GETCHANNELRECT` trackbar geometry, and card/button layout geometry down to `1020x760`.
- Added full `WS_TABSTOP` / `WS_EX_CONTROLPARENT` / `IsDialogMessageW` keyboard navigation (including arrow-key mouse schematic selection), crisp focus rings, accessible control labels, and GUI `--version` / `--help` flags.
- Preserved truncated UTF-8/UTF-16 strings cleanly instead of blanking on buffer limits, and fixed atomic macro step capacity checks, footer commit flushing across tab/selection changes, and Game Burst category defaults.

### Build, CI & Tests
- Updated `.github/workflows/ci.yml` with explicit `permissions`, `concurrency`, and native PowerShell `vswhere.exe` + `Launch-VsDevShell.ps1` (removing the deprecated `ilammy/msvc-dev-cmd@v1` Node action), and added `msvc-release` preset to `CMakePresets.json`.
- Expanded `tests/test_core.c` and `tests/test_win.c` with regression coverage for protocol/JSON/manifest hardening, 8000 Hz Aim trackers, SHA-256 verification, Registry settings migration, UTF-8/16 truncation, high-DPI icon rendering, and `keychron-battery.exe` CLI subprocess validation.

## [2.0.1] - 2026-12-06
- Redesigned custom high-contrast `gui.ico` application icon and improved GUI visual polish, header pills, and pair-key controls.

## [2.0.0] - 2026-11-29
- Introduced the native 5-tab `keychron-mouse-gui.exe` M7 8K Configurator and 8,000 Hz Raw Input Aim Lab with RawAccel v1.7.0 integration alongside `keychron-battery-tray.exe` and `keychron-battery.exe`.

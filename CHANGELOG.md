# Changelog

All notable changes to **Keychron Mouse Suite** are documented in this file.

## [2.10.2] - 2026-12-23

### Added
- **Battery history**: choose the last 24 hours, 3, 7, 14, 30 or 90 days, 6 months or all readings. The chart has time labels, and a dashed line marks pauses without readings.

### Changed
- The battery history keeps 4096 readings instead of 512, usually several months.

### Fixed
- The battery chart covering only a few days. Every step through the polling rates was stored as a reading of its own, which pushed out the older ones. Such steps now share one reading, and existing histories are tidied up the same way. Readings that were already pushed out cannot be restored.

### Verified
- MinGW Debug, MinGW Release and MSVC Release built without warnings and passed all four test programs. The same programs also ran under AddressSanitizer without a report.
- The history window was tested with a simulated mouse and made-up histories from a few minutes to seven months, in every time range and theme, and at 200% scaling. Details are in the [verification notes](docs/verification.md).

## [2.10.1] - 2026-12-23

If you use Cross-Screen, update both computers and pair them once more.

### Added
- A message on screen when a profile, DPI or polling rate change that you asked the tray for did not work, with the reason. It appears even when the on-screen banner is turned off.
- The configurator asks before it closes when macros, profile names or app rules could not be saved, and saves them when Windows shuts down.
- Test programs for Cross-Screen, with two simulated computers, and for the tray, with a simulated mouse.

### Changed
- When Auto-Switch reaches an app with a rule, it applies that profile even if you changed the profile on the mouse since the last switch.
- Cross-Screen: **Pause** returns to your own computer from anywhere. The pointer does not cross while you hold a mouse button. Automatic clipboard sharing skips text that a password manager marks as private.

### Fixed
- Settings files that are damaged or in use when the app starts being replaced by empty ones. This could lose the whole macro library. A damaged file is now kept beside the new one, and a file in use is left alone.
- Cross-Screen pairings being lost after every restart, and changing a setting overwriting the stored keys.
- Cross-Screen keys and mouse buttons staying pressed on one of the computers, and its shortcuts not working while you control the other one.
- Cross-Screen blocking the pointer while it sends a file, and reporting refused or failed files as sent.
- Cross-Screen not noticing a lost connection, not offering a new PIN after the other computer removed the pairing, and staying connected after you removed it here.
- Profile files limiting the sensor angle to 30°. They now restore the full range of 90° in both directions.
- Long text missing from the on-screen banner at display scaling of 200% and more.
- `keychron-battery` cutting off its output at the first letter outside the English alphabet, for example in a folder name.

### Verified
- MinGW Debug, MinGW Release and MSVC Release built without warnings and passed all four test programs. The same programs and 14 interface suites also ran under AddressSanitizer without a report.
- The interface and the tray were tested with a simulated mouse. No settings were written to a physical one, and Cross-Screen was not tested with two physical PCs. Details are in the [verification notes](docs/verification.md).

## [2.10.0] - 2026-12-22

### Added
- **On-screen keyboard** for choosing keys, in Macros and Buttons. Click a key, or press it and then Enter. It covers every key the mouse can send, including F13 to F24, and shows what a key types on your layout when that differs.
- **New macro editor**: select several steps to cut, copy, paste, duplicate, drag or delete them, and double-click a step to change it. A timeline shows how long each key and button is held. **Type text** turns a sentence into steps, and delays can be set, scaled, limited or removed together. Ctrl+Up/Down moves steps from the keyboard.
- **Compare and restore** for profile files. Pick sections, and each one is written and read back on its own. It covers performance settings, Dynamic DPI curves, scroll guard, wireless enhancement, the battery light, pairing buttons, per-button debounce, buttons and macros. An interrupted restore can continue from the same file.
- **Review changes**: performance edits stay as drafts across restarts until you apply or discard them. **Last apply** records every setting as confirmed, not confirmed or not tried, and survives a crash or disconnect.
- **Overview** dashboard with searchable settings, saved workspaces, optional profile links with Auto-Switch priority and startup preferences. It scrolls when the window is small. `--tab overview` opens it, and the original eight page numbers stay the same.
- **Monitor layout** in Cross-Screen, drawn to scale. Drag the other computer to a side, or use the arrow keys, a menu or the Edge list. The page also shows the connection, what is shared and the last event. A screen that has not reported its size is marked **Size unknown**.
- **Aim Lab history** with an accuracy chart, averages for the same setup, comparisons by test type and DPI, and the mouse and RawAccel settings of each run.
- DPI simulation, a live DPI comparison, numeric Dynamic DPI curve editing, button action search, rule reordering in Auto-Switch, and a history of device operations.

### Changed
- Redesigned the sidebar, all eight pages, every popup, message and drop-down list, and the tray menu in one style. They follow the theme, accent, display scaling and high contrast. Ctrl+B toggles a compact sidebar.
- The tray menu shows current values beside each submenu and uses plainer names: **Battery protection**, **Check battery**, **On-screen banner**, **Open configurator** and **Start with Windows**.
- Macros save themselves, so the Save Library button is gone. Every macro has its own undo history, and a deleted macro can be brought back. Playback & Bind says in words what the button will do and what it replaces.
- Macro recording includes mouse clicks and the wheel inside the step list, starts after the selected step and releases held keys when it stops. Keys without a pair are marked and can be repaired in one step.
- Auto-Switch marks a rule that never runs because an earlier rule matches the same app, and reports the result of each switch.
- Named every field, list and slider for screen readers. High contrast outlines all buttons and cards.
- Device writes check the target and read the values back, with USB serial checks where available.
- The configurator now builds with a C++ rendering bridge beside the C17 core.

### Fixed
- Macro recording and Capture Key choosing the wrong key on keyboard layouts other than US.
- A refresh from the mouse clearing the selected macro steps, a half-typed macro name and unsaved sensor edits.
- Reading a button making a second copy of a macro that is already saved.
- The tray dropping pending update, banner and refresh messages each time Auto-Switch changed profile.
- Battery estimates for 20K FPS use at any polling rate being labelled `8000 Hz + 20K`, and rates below 1000 Hz being labelled `1000 Hz`.
- Polling rates listed in another order being reported as different.
- The Aim Lab radar being hard to read in the light theme, and the battery chart and DPI comparison using two nearly identical blues with the Ocean accent.
- Out-of-range theme or accent values in saved settings, clipped labels and uneven spacing.

### Verified
- MinGW Release, MinGW Debug and MSVC Release (`/W4 /WX`) built without warnings, and both test suites passed in each.
- The interface was tested on a hidden desktop with a simulated mouse. Compare and restore, batch apply and the new macro editor have not been exercised on a physical mouse yet. Restore saves a backup of the mouse before it writes.
- The timed DPI trial stays disabled until it has passed physical recovery tests. Cross-Screen was not tested with a second PC. Details are in the [verification notes](docs/verification.md).

## [2.9.0] - 2026-12-20

### Added & Changed
- **Smoked Titanium Liquid Glass GUI Icon (`assets/gui.ico`)**: Refreshed multi-resolution application icon matching the redesigned desktop suite.
- **Calm Studio GUI Redesign (`src/gui_theme.h`, `src/gui_theme.c`, `src/gui_main.c`, `src/gui_state.h`, Tabs 1–8)**:
  - Introduced left-sidebar navigation rail (`224 px`), streamlined `58 px` header, Dark & warm alabaster Light themes, and seamless composite-rendered segmented pill sub-tabs (`page_seg_track` composited directly inside `KC_BTN_SEG`'s 2× AA buffer, removing square corner ears across all 7 sub-tabbed views).
  - Added floating per-pixel-alpha pill toast (`KeychronGuiToastWnd`) with SDF capsule mask and symmetric shadow.
- **Interactive Keychron M7 8K Buttons Diagram (`src/gui_tab_keys.c`)**:
  - Preserved the real M7 8K photo and strictly its 8 physical buttons with a 5-pass region-clipped 3-row Scroll Wheel stack, centered `ExtCreatePen` wheel badge with per-part highlighting, and smooth cubic Bezier leader line when clamped vertically at narrow widths.
  - Defaults to an empty selection on open/tab switch with Left-Click Lock enabled (`left_click_lock: 1` persisted in `m7_config.json`), inline `"Unlock Left-Click configuration"` toggle synced with Tab 2, and unified protection against both self-lockout and removing the last Left Click binding on secondary buttons.

### Fixed
- **Cross-Screen (`src/gui_tab_cross.c`)**: Auto-committed Crossing controls (`IDC_XSCR_KBM_CHK`, `IDC_XSCR_CTRL_CHK`, `IDC_XSCR_EDGE_CB`) via `kc_t7_save_cfg_from_ui` so edits persist across sub-tab switches and `WM_APP_CROSS_UPDATE`.
- **Narrow `1080×720` Layouts (`src/gui_tab_perf.c`, `src/gui_tab_keys.c`, `src/gui_tab_aim.c`)**: Dynamic DPI stage count subtitle, aligned `34 px` hero DPI stepper, compact bottom DPI buttons, second-row Wired/Wireless polling tabs when narrow, unconditional `MoveWindow` for conditional controls, clean 2-line `20K FPS Competitive` copy, `32 px` `IDC_PERF_LOCK_HINT` height, `"Scroll Enhancements:"` label, toast feedback on `Lock Left Click` / `Apply Scroll Settings`, symmetric Tab 3 card margins with `Capture Key...` on its own row, and dynamic Aim Lab banner height with `78 px` stats box.
- **Tab 4, 6, & 8 State Bugs (`src/gui_tab_macros.c`, `src/gui_tab_assist.c`, `src/gui_tab_tools.c`)**: Stopped macro recording, flushed footer, and updated status text when switching Tab 4 sub-tabs; removed 1-frame `Start Tray` flicker on Quick Launch; added `suppressing_sync` guards and `"Game Presets (DPI)"` reset to Tab 0 DPI sub-tab on Tab 8.
- **Toast Lifecycle, Focus & Capture (`src/gui_main.c`, `src/gui_theme.c`, `src/gui_tab_keys.c`)**: Added `kc_gui_toast_can_show` / `kc_gui_toast_current_alpha` / lightweight position-only & alpha-only `UpdateLayeredWindow` updates, hid toasts on minimize/deactivate/disable/Aim Arena, re-rendered on `WM_SETTINGCHANGE`, released slider mouse capture on disable, handled `VK_SPACE` / `VK_RETURN` on the Tab 3 schematic safely, removed duplicate `kc_gui_cross_sync`, and recovered hidden focus across tab/sub-tab switches.
- **Repo-Wide `cppcheck` Cleanups (`src/cli_main.c`, `src/cross_win.c`, `src/aim_calib.c`, `tests/test_core.c`)**: Guarded `list_interfaces` loops against null `calloc`, added fail-closed `if (!pl)` check before MAC verification, removed redundant `selected_prof_idx`/`selected_input_dpi` assignments, and replaced `sqrt(-1.0)` with `nan("")`.

### Verified
- MinGW Release, MinGW Debug, and MSVC Release (`/W4 /WX`) builds clean (0 errors, 0 warnings); `ctest` passed **2/2** (`core_tests`, `win_icon_tests`) in both Release builds; 30-file `cppcheck` reported **0 errors and 0 warnings**; live `1080×720` / `1220×780` GUI sweep passed (Dark & Light, GDI delta = 1).

## [2.8.7] - 2026-12-20

### Added
- **Real-Time iOS 27 Liquid Glass OSD Transparency (`src/osd_win.h`, `src/osd_win.c`)**:
  - Applied `SetWindowDisplayAffinity(..., WDA_EXCLUDEFROMCAPTURE)` (`0x11`) so `BitBlt(..., SRCCOPY)` reads live underlying desktop content through the active pill without self-capture or cursor flicker, with `memcmp`-gated 60 fps glide and 30 fps live hold refresh (`0%` idle CPU/GPU, `0 bytes` idle backdrop RAM freed on `kc_osd_hide`).
  - Upgraded optics to iOS 27 continuous-curvature quartic (`n = 4`) Apple squircle SDF (`kc_osd_sdf_squircle`), meniscus edge refraction with Cauchy RGB dispersion, content-aware variance-adaptive frosted blur, Beer-Lambert crystal absorption, opposing-corner dual-lobe GGX specular rims, 5-tap Gaussian optical text halo, and feather-light inset drop shadow.
  - Added theme-matched recessed LED bezel oval (smoked black in dark mode, pearl white with cool-slate unlit dots and luminous white-LED ice bloom in light mode) with balanced vertical spacing, plus `kc_osd_refresh_backdrop`.
  - Removed unused `font_title_1x`/`font_sub_1x` handles so the dedicated `cap_dc`/`cap_bmp` stays within the `<= 10` active / `8` idle GDI handle budget.

### Tests
- Verified `WDA_EXCLUDEFROMCAPTURE` live-refresh safety, quartic squircle geometry, theme-matched LED bezel contrast, and GDI handle bounds in `tests/test_win.c`.

## [2.8.6] - 2026-12-20

### Added
- **iOS 26 Liquid Glass OSD Optics (`src/osd_win.h`, `src/osd_win.c`)**:
  - One-shot desktop backdrop capture reusing the existing `surf_dc` (`0` extra GDI handles, `0` extra DLLs, `0%` idle CPU/GPU, `0 bytes` idle backdrop RAM freed on `kc_osd_hide`).
  - Fast `O(N)` 2-pass separable sliding-window frosted blur (`r = 5, 4`), curved-bevel Snell's Law inward edge refraction using analytic SDF normals (`bevel_w = 12 px`, `refract_px = 8 px`), subtle prismatic RGB chromatic dispersion (`0.86 / 1.00 / 1.14`), `+18%` vibrancy boost, and adaptive interior luminance contrast protection (`0.34..0.64` dark / `0.38..0.68` light).
  - Convex upper dome sheen and dual directional specular liquid rim caustics (top-left key arc + bottom-right bounce + inner glass thickness highlight), with crisp `v2.8.5` smoked/frosted glass fallback if capture is unavailable.
  - Added `kc_osd_apply_backdrop` for deterministic synthetic-backdrop rendering and testing, while keeping the OSD visible in screenshots and preventing self-capture via cached-rect reuse and `GetWindowRect` disjointness.

### Tests
- Expanded `keychron_win_tests` with deterministic smoked-glass fallback, uniform per-circle diffuser bleed, striped/black/white Liquid Glass premultiplied BGRA, dual directional rim luminance, adaptive contrast, dimension-mismatch guard, and zero-idle-RAM `kc_osd_hide` checks.

## [2.8.5] - 2026-12-20

### Changed
- **Smoked & Frosted Glass OSD Transparency (`src/osd_win.c`)**:
  - Added per-pixel translucency to the OSD pill body (`~73%` dark smoked glass / `~79%` light frosted glass) with a subtle overhead glass gradient, inner top sheen, and a luminous top-lit chamfered glass rim (`RGB(145,148,165)` → `RGB(74,76,90)` dark; white → `RGB(186,190,204)` light).
  - Knocked out the diffused drop shadow underneath the pill interior (`1 - cov`) so lowering opacity reveals no dark shadow seam behind the glass.
  - Slightly inset unlit LED cutouts (`~82%` alpha) while keeping all text and glowing lit LEDs at crisp `100%` opacity with boosted dark-mode subtitle brightness for effortless readability over bright or textured wallpapers.

### Tests
- Added an explicit smoked/frosted glass alpha check (`160 <= a <= 225`) in `keychron_win_tests`.

## [2.8.4] - 2026-12-20

### Fixed
- **Smooth Radial Glow Behind M7 8K Photo (`src/gui_tab_keys.c`)**: replaced the flat hard-edged dark-mode `Ellipse()` backdrop with a per-pixel cubic-falloff elliptical radial studio glow fading cleanly to `0%` inside the panel.
- **Auto-Switch (`Application Rules` & `Quick Launch`) Overlaps (`src/gui_tab_assist.c`)**: fixed `lv_h`/`ql_h` upward clamping that pushed both ListViews underneath the editor rows at default height (`760 px`), added flex width calculation for `Executable (.exe)` / `Running App` / `Refresh`, right-anchored Quick Launch buttons cleanly, and subtracted `SM_CXVSCROLL` from ListView column widths.
- **GUI Resize Smearing & Multi-Tab Layout Polish (`src/gui_main.c`, `src/gui_tab_perf.c`, `src/gui_tab_keys.c`, `src/gui_tab_macros.c`, `src/gui_tab_aim.c`, `src/gui_tab_cross.c`, `src/gui_tab_tools.c`)**:
  - Added `CS_HREDRAW | CS_VREDRAW` to `KC_PAGE_WND_CLASS` and `KC_GUI_WND_CLASS`, updated `kc_gui_layout` to compute card rectangles before issuing a single `RedrawWindow(..., RDW_INVALIDATE | RDW_ALLCHILDREN)` on the active page, and scaled nav tab widths proportionally on narrow windows.
  - Fixed Tab 2 `Battery LED` / `Apply Extras` horizontal overlap and tightened bottom card vertical spacing; prevented Tab 1 bottom overflow and capped tall-window button voids.
  - Scaled Tab 3 schematic/callout widths, Tab 4/5 left panels, Tab 5 button splits, Tab 7 IP/Connect row spacing, ListView scrollbar widths, and all HiDPI `kc_scale()` floor clamps across every tab.

## [2.8.3] - 2026-12-20

### Changed
- **Uniform Per-Circle Bleed, Smooth Lit LEDs & Tighter OSD Pill (`src/osd_win.c`)**:
  - Replaced the per-pixel gradient bleed across unlit circles with a single uniform light-pipe bleed color computed once per unlit circle from normalized slot distance (`0.26` dark / `0.15` light for adjacent, `0.03` / `0.015` two slots away, capped at `0.34` / `0.20`), matching the Keychron M7 8K hardware diffuser and eliminating the split tint on `4000 Hz`.
  - Removed the pinpoint center hotspot speck from lit circles so every active LED renders as a smooth, evenly glowing lens.
  - Tightened the centered 3-row pill from `126×68 px` (`pad_h = 18`) down to `104×64 px` (`pad_h = 14`), cutting excess left/right void while preserving identical zero-jitter width across `400`–`5000 DPI` and `125`–`8000 Hz`.

### Tests
- Updated `keychron_win_tests` OSD assertions to validate the tighter `<= 112×64 px` geometry and confirm uniform bleed across each adjacent unlit circle (`|left - right| <= 5`).

## [2.8.2] - 2026-12-20

### Changed
- **Centered 3-Row Hardware LED OSD & Diffuser Light Bleed (`src/osd_win.c`, `src/tray_main.c`)**:
  - Stacked DPI and Polling Rate toasts into a balanced centered 3-row layout (`126×68 px` min pill): **value + unit** on Row 1, **LED cutout strip** on Row 2, and **profile/context** on Row 3 (`P1 · 2000 Hz` / `P1 · 1600 DPI`). Eliminates side-by-side crowding and locks pill width across `400`–`5000 DPI` for zero horizontal jitter.
  - Switched active DPI stage indicators to **uniform `6×6 px` circles** matching the physical round cutouts under the Keychron M7 8K and the 3-LED polling strip.
  - Added a two-pass physical **diffuser light-bleed shader**: unlit circles pick up bounded directional cubic falloff tint from every nearby lit LED (e.g., `4000 Hz` middle slot catches white on the left and red on the right without looking lit), while lit circles gain a wider soft bloom (`4.5 px`), subtle dark-mode center diode hotspot, and crisp `RGB(148, 148, 162)` ring for near-white LEDs in light mode.
  - Profile, Assist, and generic notices keep the existing 2-row layout with the slim left orange accent bar.

### Tests
- Updated `keychron_win_tests` OSD checks to assert uniform circles (`!strip_pill_active`), `126×68 px` geometry, dark-mode optical bleed gradient (`slot 1` blue > `slot 0` blue + `10`), zero width jitter across `400`/`1600`/`3200`/`5000 DPI`, `4000 Hz` (`0x05`) premultiplied invariants, and 32-render GDI handle stability.

## [2.8.1] - 2026-12-20

### Changed
- **Unified Under-Mouse LED Strip in OSD (`src/osd_win.h/.c`, `src/tray_main.c`)**:
  - Replaced the duplicate left vertical bar + monochrome micro-dots on DPI and Polling Rate toasts with a single hardware-faithful LED strip inline on Line 2 matching the physical LEDs under the Keychron M7 8K.
  - **DPI strip**: renders all active stages (`1–5`) with unlit slots as recessed `5×5 px` dots and the active stage as an elongated `13×5 px` pure-color lit pill with soft `+2 px` bloom and localized ambient glow; drops redundant `"Stage X"` text.
  - **Polling Rate strip**: renders the exact 3 physical LED slots (`slot 0` White/Cyan, `slot 1` Blue, `slot 2` Red) as `6×6 px` circles with bitmask lighting (`125`–`8000 Hz`), light-mode ring for near-white LEDs, and glow-count normalization so `8000 Hz` (3 lit LEDs) never over-brightens; drops redundant `"Polling Rate ·"` prefix.
  - Profile, Assist, and generic notices continue using the slim left orange accent bar.

### Tests
- Expanded `keychron_win_tests` OSD assertions to cover the unified DPI strip (`strip_count == 5`, `strip_lit_mask`, `led_count == 0`, snug width `< 185 px`), the 3-LED polling strip (`2000 Hz` mask `0x03`, `8000 Hz` mask `0x07`), strict premultiplied BGRA invariants, zero-blink rapid switching, and 32-render GDI handle stability.

## [2.8.0] - 2026-12-20

### Changed
- **OSD Toast Visual & Animation Rebuild (`src/osd_win.h/.c`, `src/settings_win.h/.c`, `src/tray_main.c`)**:
  - Replaced `SetLayeredWindowAttributes` + DWM corner clip with a cached **32-bit premultiplied ARGB `UpdateLayeredWindow`** surface rendered via analytic SDFs: true anti-aliased rounded pill, soft diffused Gaussian drop shadow, hairline border, faint top edge sheen in dark mode, and localized ambient radial glow tinted by the active LED color behind the single left indicator bar.
  - Replaced `CLEARTYPE_QUALITY` text with **2x supersampled grayscale anti-aliased text** (`ANTIALIASED_QUALITY`) for zero subpixel color fringing on translucent surfaces; added bold numeric + baseline-aligned muted unit pairing (`1600` `DPI`, `2000` `Hz`) and snug content-fitted width (`min_w = 118 px` instead of `200 px`).
  - Replaced linear `30 ms` fade with **60 fps (`16 ms`) cubic ease-out fade + 6 px directional glide-in**, one-shot `0%` CPU hold timer, and **zero-blink in-place updates** when rapidly clicking DPI/Polling buttons while the toast is visible.
  - Added compact monochrome **stage progress micro-dots** (`• • ▬ • •`) for DPI stage switches (replacing `"Stage X"` text when stage count > 1).
  - Added Registry-persisted **4-position OSD placement** (`Bottom Center`, `Top Center`, `Top Right`, `Bottom Right` via `OsdPosition`) in a new Tray **OSD Banner** submenu under **Profile**, including **Preview OSD**.

### Tests
- Linked `src/osd_win.c` into `keychron_win_tests` and added tests for `osd_position` persistence/clamping, premultiplied BGRA invariants (`r, g, b <= a`), snug pill width, shadow/LED/text presence, rapid-click zero-blink behavior, and 32-render GDI handle stability.

## [2.7.0] - 2026-12-20

### Added
- **Live RawAccel Kernel Verification (`src/aim_calib.h/.c`, `src/aim_rawaccel_win.h/.c`)**: replaced the handle-only `CreateFileW("\\\\.\\rawaccel")` check with read-only `DeviceIoControl` queries (`IOCTL_RA_GET_VERSION` + `IOCTL_RA_READ`, zero writes) and a pure-C, offset-based RawAccel `v1.7.x` binary blob parser (`kc_ra_parse_driver_blob`) + curve matcher (`kc_ra_live_matches_aim`). Accurately distinguishes `NOT INSTALLED`, `UNSUPPORTED_VER`, `EMPTY` (cleared after reboot), `BYPASSED_M7`, `IDENTITY_1TO1`, and `ACTIVE` (matching vs differing from Aim Lab), with multi-profile name resolution, device-scope checks, `input_dpi` normalization, and finite-value/bounds validation.
- **Aim Lab Live Status Banner & `Verify Live` Button (`src/gui_state.h`, `src/gui_tab_aim.c`, `src/gui_main.c`)**: replaced the static status text in Card 3 with an owner-drawn 2x-AA live verification banner displaying exact kernel version, state, scope, accel mode, rotation, Output DPI / effective sens, and Y/X, L/R, U/D ratios. Dragging the Strength slider updates the match status live, `Verify Live` re-queries kernel memory on demand, and `Apply to RawAccel` / `Reset 1:1` worker jobs read back and confirm the new state inside `rawaccel.sys`.
- **CLI `--rawaccel` Flag (`src/cli_main.c`)**: added `keychron-battery --rawaccel` (human-readable and `--json`) to inspect live RawAccel kernel state, active curve parameters, `writer.exe` path, and Aim Lab target match.
- **Tray Menu, Diagnostics & IPC (`src/tray_main.c`)**: added a clickable `RawAccel: ...` status item in the tray menu when the driver is installed (opens Aim Lab via `--tab aim`), structured `"rawaccel"` metadata in **Copy diagnostics**, and `"rawaccel"` state string in Named Pipe IPC `status`.

### Tests
- Added 10 pure-C RawAccel v1.7.x binary blob parser & curve-matcher test cases in `tests/test_core.c` (empty, M7-only calibrated, 1:1 identity, global classic accel, M7 bypassed, multi-profile lookup, explicit M7 disable, mixed devices, `input_dpi` normalization + smoothing, and malformed/truncated/version/oversized/NaN rejection).
- Added live read-only IOCTL probe smoke test and `--rawaccel` CLI subprocess tests in `tests/test_win.c`.

## [2.6.0] - 2026-12-20

### Security
- **Cross-Screen LAN KVM v2 Protocol (`src/cross_proto.h/.c`, `src/cross_win.c`)**: upgraded pairing to PBKDF2-HMAC-SHA256 (`20,000` iterations) with fail-closed `BCryptGenRandom` entropy and unbiased 6-digit PINs; enforced a strict mutual challenge-response state machine with 5-attempt lockout, `peer_id`-keyed trusted peers, and `1 KiB` pre-auth payload cap; added post-auth Encrypt-then-MAC (`tx_seq`/`rx_seq`) framing; wiped sensitive buffers via `kc_secure_zero()`; replaced raw `token_hex` in UI snapshots with SHA-256 fingerprints; sanitized UDP beacon fields and filenames (blocking device names including `CLOCK$`, `CONIN$`, `CONOUT$`, `COM0–9`/`LPT0–9`, superscripts); added reparse-point checks and `:Zone.Identifier` MotW streams on received files; and fixed `rx_file`/`peer_sock` thread ownership and safe teardown.
- **IPC, Updater, Storage & RawAccel Hardening (`src/tray_main.c`, `src/cli_main.c`, `src/updater_win.c`, `src/settings_win.c`, `src/aim_rawaccel_win.c`, `src/protocol.c`)**:
  - Replaced blocking `FlushFileBuffers(pipe)` with overlapped cumulative-deadline I/O on both tray server and CLI client, tightened the Named Pipe DACL to `FILE_GENERIC_READ | FILE_GENERIC_WRITE`, and attached a Medium-Integrity mandatory label SACL (`NO_WRITE_UP`). Removed `MSGFLT_ALLOW` for `WM_APP_REMOTE_REFRESH` / `WM_APP_RELOAD_CONFIG`.
  - Fixed WinHTTP cancel handle UAF in `updater_win.c` (request-only cancel under lock), enforced `System32` CWD and allowlisted archive extraction (`keychron-battery-tray.exe`, `keychron-battery.exe`, `keychron-mouse-gui.exe`, `README.md`, `LICENSE`), tightened `.kc_upd_*` hex validation, verified self-path in `--apply-update`, avoided `SetFileAttributesW` on reparse points, and restricted `kc_validate_release_url` to `[A-Za-z0-9._/-]`.
  - Validated local drive `%APPDATA%` paths, switched atomic writes to `PID+TID+seq` + `CREATE_NEW | FILE_FLAG_OPEN_REPARSE_POINT` with partial-write loops, failed closed on history mutex acquisition failure, and hardened `writer.exe` command invocation.
  - Fixed `cap == 1` OOB NUL writes in UTF conversion helpers (`gui_storage_win.c`, `aim_rawaccel_win.c`), past-the-end pointer UB and `\uXXXX` + UTF-16 surrogate pair decoding across JSON scanners (`protocol.c`, `m7_protocol.c`, `aim_calib.c`, `cross_proto.c`).
- **Build, Manifest & CI Hardening (`CMakeLists.txt`, `assets/cli.manifest`, `assets/cli.rc`, `.github/workflows/{ci,release}.yml`)**: added UTF-8 `cli.manifest`, MinGW `-fstack-protector-strong` (statically linked `-lssp` for zero external DLLs), `-ftrivial-auto-var-init=zero`, `-D_FORTIFY_SOURCE=2`, `-Wnull-dereference -Winit-self -Wold-style-definition -Wvla`, MSVC `/GS /sdl /TSAWARE /DEPENDENTLOADFLAG:0x800 /OPT:REF /OPT:ICF`, CI PE `0x8160` + zero-external-DLL gate, release tag-vs-CMake version assertion, and Scoop/manifest XML checks. Removed unused `windowscodecs` link library.

### Fixed
- **4K / Nordic Protocol & HID Fixes (`src/m7_protocol.c`, `src/hid_win.c`, `src/m7_hid_win.c`)**: fixed `kc_4k_build_recv_req` / `kc_match_n4k` packet matching, remapped all 3 `active_stage[0..2]` entries in `kc_m7_sort_polling_stages`, indexed `wm` in 4K/Nordic packet builders, clamped signed `kc_nordic_parse_sensor_resp` angle (`>= 128U` to `[-90, 90]`), guarded `kc_m7_dyn_dpi_eval` denominators + `isfinite`, staged `next` base config before 4K/Nordic writes, auto-probed protocol in `kc_m7_hid_set_profile`, invalidated cached sessions on target mismatch, propagated `KC_HID_CANCELLED`, and rejected unsupported 4K/Nordic ops cleanly.
- **GUI GDI, Modal Safety, Worker Race & Game Presets (`src/gui_*.c`, `src/osd_win.c`)**: restored pens before `DeleteObject` in Dynamic DPI canvas and fixed stuck mouse capture; added `modal_depth` reentrancy guard and `WM_QUIT` propagation across all 5 modals (re-enabling owner before `DestroyWindow`); cleared `app->busy` inside `WM_APP_JOB_DONE` after applying state; implemented `KC_JOB_APPLY_PRESET` so Game Presets write DPI, polling rate, LOD, and Motion Sync to hardware; reverted Tab 2 toggles if job enqueue fails; fixed `WM_DPICHANGED` redraw; stopped Sound Lab playback on destroy and ignored key auto-repeat; added `CreateCompatibleBitmap` NULL checks; fixed `SetWindowRgn` / `aa2x` leaks and DPI lookup in `osd_win.c`.

### Performance
- **Lazy Cross-Screen & Startup Optimization (`src/gui_main.c`, `src/gui_tab_*.c`, `src/gui_theme.c`, `src/osd_win.c`)**: started Cross-Screen LAN discovery/timers lazily when opening Tab 7 (eliminating idle background threads/sockets/wakeups at startup), moved `CreateMutexW` before COM/PNG initialization, dropped eager startup app enumeration and WAV generation, skipped redundant polar radar repaints during `TB_THUMBTRACK`, used a single one-shot hold timer in `osd_win.c`, replaced `aa2x` DIB blits in `osd_win.c` with `SetDIBitsToDevice`, reused `th->br_card` in card rendering, and switched CLI `--list` to single-pass discovery.

### Tests
- Expanded `tests/test_core.c` and `tests/test_win.c` for Cross-Screen v2 crypto/auth/framing/sanitization, URL validation, 4K/Nordic protocol fixes, Dynamic DPI duplicate knots, CSV NULL guard, `\uXXXX` surrogate pairs, `cap == 1` UTF canary, GUI CLI flags, and 64-render GDI handle stability.

## [2.5.0] - 2026-12-20

### Changed
- **Keychron Launcher Visual Rebuild (`src/gui_theme.c`, `src/gui_main.c`, `src/gui_tab_aim.c`)**: replaced the cold blue-slate dark palette with a calm matte charcoal theme (`#141416` canvas, `#1D1D21` cards, `#101012` header, `#25252A` tiles, restrained `#FF6B3A` accent) and a matching neutral alabaster light theme; adopted `Segoe UI Variable Text` on Windows 11 (with automatic `Segoe UI` fallback); softened card header tints, section bars, and dividers; removed the full-width orange header stripe; and harmonized Aim Lab arena/radar dark surfaces.
- **Official Keychron M7 8K Device Visuals (`assets/m7_device.png`, `assets/gui.rc`, `src/gui_theme.c/.h`, `src/gui_main.c`, `src/gui_tab_keys.c`, `src/gui_tab_tools.c`)**: embedded a cropped `226×400` RGBA official Keychron M7 8K studio render decoded once via inbox Windows WIC (`windowscodecs.dll` + `ole32.dll`, linked into `keychron-mouse-gui.exe` only) and composited with a pure-C bilinear premultiplied-alpha blitter (`kc_theme_blit_rgba`) into the Header bar thumbnail, Tab 3 interactive Buttons layout (with calibrated official 8-button anchors, 2x-AA callout pills, and clickable photo hotspots), and Tab 8 Device Doctor.
- **Single-Indicator OSD Toast & Exact LED Colors (`src/osd_win.c`, `src/tray_main.c`)**: rebuilt the OSD with 2x supersampling, matte charcoal/alabaster surfaces, and a single left pure-color LED pill stack (removing the duplicate right capsule, white-washout rim/glint, and `"LED: ..."` subtitle text). Raised steady-state OSD alpha from `242` to `250` so Keychron Launcher yellow (`#FFD12E`) renders accurately (`#FACD2D` composited) instead of pale cream. Simplified tray tooltip and menu telemetry lines (`P1 · 1600 DPI · 2000 Hz`) while preserving `"dpi_led"` / `"rate_led"` in Named Pipe IPC JSON.
- **Tab 1 DPI & Polling Tile Redesign (`src/gui_tab_perf.c`)**: removed redundant top neon stripes, bottom black capsules, and `"Blue"` / `"W+B+R"` color text (eliminating 4x LED duplication). DPI stage cards now show a single crisp 2x-AA vertical color pill on the left with clean neutral selection borders; Polling slot cards show a single row of 1–3 crisp pure-color dots underneath. Softened the `20K FPS Scan Mode (higher battery use)` label to regular weight.
- **Tab 2, Tab 7 & Tab 8 Polish (`src/gui_tab_perf.c`, `src/gui_tab_cross.c`, `src/gui_tab_tools.c`)**: streamlined sensor and Scroll/Wireless Extras labels with zero clipping (`Enhanced Scroll`, `Shift+Wheel H.`, `SW Scroll Guard`, `HW Scroll Guard`, `RF Boost`, `Battery LED`), shortened Cross-Screen idle status text, rewrote Device Doctor telemetry into readable lines beside the M7 8K preview, and brightened untyped text in the Typing Speed Test.

## [2.4.1] - 2026-12-20

### Fixed
- **Windows Startup Detection, `StartupApproved`, Relocation & Long Paths (`src/settings_win.h`, `src/settings_win.c`, `tests/test_win.c`)**:
  - Added `kc_autostart_is_enabled_at`, `kc_autostart_set_at`, and `kc_autostart_migrate_at` to accurately inspect and clear Task Manager `StartupApproved\Run` disable flags when checking or enabling Run at Windows startup.
  - Switched executable path matching to case-insensitive normalized `CompareStringOrdinal`, and auto-healed moved/missing startup entries on launch without hijacking another existing installation.
  - Replaced fixed `MAX_PATH` buffers with dynamic allocation up to `32,768` characters and rejected embedded quotes to prevent command-line quote injection.
  - Added PID-isolated Registry tests covering all startup edge cases.

## [2.4.0] - 2026-12-19

### Added
- **Under-Mouse Physical LED Color Indicators (`src/m7_protocol.c`, `src/osd_win.c`, `src/gui_tab_perf.c`, `src/tray_main.c`)**: added exact Keychron Launcher LED dot palettes (`kc_m7_dpi_stage_led`, `kc_m7_polling_led_for_hz`) and multi-dot OSD toast support (`kc_osd_show_leds`). Active DPI and polling LED colors now appear in Tab 1 pills and card subtitles, the tray tooltip and popup menu, OSD banners, and Named Pipe IPC `status` JSON (`"dpi_led"`, `"rate_led"`).
- **Dynamic DPI Curves, Scroll Guard, Launcher Parity & Game Presets (`src/gui_dyn_dpi.c`, `src/gui_tab_perf.c`, `src/gui_tab_assist.c`)**: added the Dynamic DPI / acceleration curve modal (`0x4E`/`0x4F`/`0xAA` with `Custom`, `Classic`, `Natural`, and `Jump` 5-point presets), hardware & software Scroll Guard (`0x5A`/`0x6A`), Scroll Enhancement (speed scaling + `Shift+Wheel` horizontal scroll), Wireless Enhancement (`0x47`), Battery Indicator LED toggle (`0x26`), built-in Game Presets, and Quick Launch shortcuts on the Auto-Switch tab.
- **Cross-Screen LAN KVM & Transfer (`src/cross_proto.c`, `src/cross_win.c`, `src/gui_tab_cross.c`)**: added the **Cross-Screen** tab (`Ctrl+7`, `--tab cross`) with UDP `47470` peer discovery, TCP `47471` PIN pairing and FIPS 180-4 SHA-256 / RFC 2104 HMAC-SHA256 challenge-response authentication, edge-crossing mouse/keyboard forwarding (with optional `Ctrl` hold), clipboard sync (up to 4 MB), file transfer, and trusted-peer management.
- **Tools Hub (`src/gui_tab_tools.c`)**: added the **Tools** tab (`Ctrl+8`, `--tab tools`) featuring Key & Mouse Sound Lab (built-in acoustic schemes + custom `.wav`), Device Doctor & Capability Map, and a built-in Typing Speed Test.
- **2x Supersampled UI & Ergonomic DPI Slider (`src/gui_theme.c`, `src/m7_protocol.c`)**: added `kc_theme_aa2x_*` 2x supersampled top-down 32-bit DIB rendering for rounded pills, checkboxes, radios, icons, and sliders, plus piecewise-linear DPI slider mapping (`kc_m7_dpi_to_slider` / `kc_m7_slider_to_dpi`) for fine low-DPI precision across `50–30000 DPI`.

### Fixed
- **M7 8K 30,000 DPI Firmware Cap Fallback (`src/m7_hid_win.c`, `src/gui_main.c`, `src/cli_main.c`)**: Keychron M7 8K firmware `v1.0.1` has an off-by-one check (`dpi < 30000`) that acknowledges `0x00` while silently dropping `30000` DPI stages. `kc_m7_hid_set_dpi` now reads back base config after requesting `>= 30000` and falls back to `29950` (`0x74FE`) only when the mouse fails to latch `30000`, surfacing explicit notes in the GUI status bar and CLI `--set-dpi 30000` `stderr`.
- **Custom Toggle Visibility & 20K FPS Status Feedback (`src/gui_theme.c`, `src/gui_tab_perf.c`, `src/gui_main.c`, `src/tray_main.c`)**: replaced `WM_SETREDRAW(FALSE)` wrapping in `kc_toggle_subclass_proc` with per-control `kc_toggle_state_t` (`KC_TOG_STATE_PROP`) so checkboxes remain visible during clicks and modal dialogs; guarded radio-group walks with `GetClassNameW == L"BUTTON"`; added readback confirmation for `20K FPS` toggles; clarified the checkbox label (`PAW3950 20K FPS Scan Mode`); and surfaced active `20K FPS` status in the GUI header, Polling card subtitle, tray tooltip/menu, and IPC `status` JSON (`"fps20k"`).
- **DPI Edit Input Polish (`src/gui_tab_perf.c`)**: added `ES_AUTOHSCROLL`, `EM_SETLIMITTEXT(5)`, and `Enter` (`IDOK`) commit handling for `IDC_DPI_EDIT` and `IDC_DPI_Y_EDIT`.

### Build & Tests
- Linked `ws2_32` and `winmm` into `keychron-mouse-gui` for Cross-Screen networking and Sound Lab audio playback.
- Expanded `tests/test_core.c` with coverage for LED colors, OSD/IPC formatting, v2.4.0 Launcher parity, ergonomic DPI slider mapping, `29950`/`30000` DPI encoding/sorting, and `fps20k` sensor/base-config contracts.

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

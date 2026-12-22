# Contributing

Thank you for helping. Bug reports, test results from other mouse models and pull requests are all useful.

## Report a problem or test a mouse

Open an [issue](https://github.com/mammadow/keychron-mouse-suite/issues/new/choose) and add the output of **Copy diagnostics** from the tray menu. For a mouse that is not recognized, add the output of these commands too:

```powershell
.\keychron-battery.exe --list
.\keychron-battery.exe --json --debug
```

They only read from the mouse. Security problems go through [SECURITY.md](SECURITY.md).

## Build and test

You need CMake, Ninja, and a C and C++ compiler with the Windows headers. CI uses MSYS2 UCRT64 with `mingw-w64-ucrt-x86_64-{gcc,cmake,ninja}`, and Visual Studio.

```powershell
cmake --preset release
cmake --build --preset release --parallel
ctest --preset release --output-on-failure
```

Use `debug` instead of `release` for a debug build. In a Visual Studio x64 Developer Shell, use `msvc-release`.

Close a running tray and configurator from the same folder first, because Windows locks programs that are in use.

`tests/gui_smoke.ps1` opens every page of the built configurator with a separate settings folder. Close other copies of the configurator before you run it.

## Source layout

| Path | Contents |
| --- | --- |
| `src/` | The three programs and their libraries, see below |
| `tests/` | `test_core.c` (logic), `test_win.c` (Windows code) and the interface test |
| `assets/` | Icons, manifests, version information and the mouse picture |
| `packaging/` | Scoop and WinGet manifests |
| `docs/` | Guides and screenshots |
| `legacy/` | The original Python scripts |

| Part | Files | Rules |
| --- | --- | --- |
| `keychron_pure` | `protocol`, `m7_protocol`, `cross_proto`, `aim_calib`, `glyph_blit`, `gui_drafts`, `gui_trial`, `macro_edit`, `key_board` | Plain C17 without `<windows.h>`. New logic belongs here with a test in `test_core.c`. |
| `keychron_win` | `hid_win`, `m7_hid_win`, `aim_rawaccel_win`, `settings_win`, `updater_win`, `icon_render` | Windows access. Do not link `comdlg32.dll`, so that the tray and command line stay small. |
| `keychron_ui` | `theme_core`, `popup_win` | Theme, menus, messages and dialogs shared by the tray and the configurator |
| Programs | `tray_main`, `osd_win`, `cli_main`, `gui_*`, `cross_win` | `gui_render_win.cpp` is the only C++ file. It draws with Direct2D and DirectWrite. |

## Rules for code

- All builds must finish without warnings. They use strict warning levels and treat warnings as errors. Fix a warning instead of hiding it.
- Use only libraries that are part of Windows. A release must not need `libgcc`, `libstdc++`, `libwinpthread` or a similar DLL.
- Keep the protection flags of the programs (`DllCharacteristics` is `0x8160` with MinGW and `0xC160` with MSVC) and the locked DLL search path in every program.
- Take the mutex `Local\KeychronVendorHidIoMutex` for every exchange with the mouse, and read a value back after writing it.
- Do not add firmware updates (`0xB2`).
- Give new controls a name for screen readers and check them with the keyboard, in both themes and in high contrast.

## Pull requests

Keep one topic per pull request. Describe what you tested, and say if you could not test on a real mouse. Add a line to [CHANGELOG.md](CHANGELOG.md) for anything a user would notice, and update the matching page in `docs/`. Screenshots must not show computer names, network addresses or personal paths.

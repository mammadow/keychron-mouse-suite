# Contributing to Keychron Mouse Suite

Thank you for helping improve Keychron Mouse Suite.

## Architecture Split

Keep platform-independent logic separated from Win32 I/O so `keychron_core_tests` stays fast and portable:

- `keychron_pure` (`src/protocol.c`, `src/m7_protocol.c`, `src/glyph_blit.c`, `src/aim_calib.c`): pure C17 packet encoders/decoders, JSON serializers, glyph blitter, and Aim Lab / polling math. No `<windows.h>`.
- `keychron_win` (`src/hid_win.c`, `src/m7_hid_win.c`, `src/aim_rawaccel_win.c`, `src/settings_win.c`, `src/updater_win.c`, `src/icon_render.c`): Win32 HID overlapped I/O, RawAccel deployment, Registry/AppData config, self-updater, and GDI tray icons. Do not link `comdlg32.dll` here so tray and CLI stay minimal.
- Applications (`src/tray_main.c`, `src/cli_main.c`, `src/gui_*.c`): thin UI and CLI entrypoints sharing `Local\KeychronVendorHidIoMutex`.

## Build & Test

From an MSYS2 UCRT64 shell or with `mingw-w64-ucrt-x86_64-{gcc,cmake,ninja}` on `PATH`:

```powershell
cmake --preset release
cmake --build --preset release --parallel
ctest --preset release --output-on-failure --verbose

cmake --preset debug
cmake --build --preset debug --parallel
ctest --preset debug --output-on-failure --verbose
```

For MSVC x64 Release (inside a Visual Studio Developer Shell):

```powershell
cmake --preset msvc-release
cmake --build --preset msvc-release --parallel
ctest --preset msvc-release --output-on-failure --verbose
```

All builds compile with strict warnings (`-Wall -Wextra -Wpedantic -Wconversion` on GCC; `/W4` on MSVC). Fix every warning rather than suppressing it.

## Binary & Security Constraints

- Zero non-Windows runtime DLLs (`libgcc`, `libwinpthread`, `libstdc++`, etc.).
- Keep PE exploit mitigations intact (`DllCharacteristics` `0x8160`: `DYNAMICBASE`, `NXCOMPAT`, `HIGHENTROPYVA`, `TSAWARE`).
- Maintain safe DLL search paths (`SetSearchPathMode` + `SetDllDirectoryW(L"")`) in every executable entrypoint.
- Avoid adding firmware DFU flashing (`0xB2`) without official bootloader recovery safeguards.

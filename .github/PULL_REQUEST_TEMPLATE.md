## Summary
<!-- Describe what changed and why. -->

## Verification Checklist
- [ ] `cmake --preset release && cmake --build --preset release && ctest --preset release` passes with 0 warnings
- [ ] `cmake --preset debug && cmake --build --preset debug && ctest --preset debug` passes with 0 warnings
- [ ] `msvc-release` preset builds cleanly and passes `ctest`
- [ ] `objdump -p build/*.exe` shows `DllCharacteristics 00008160` and zero non-Windows DLL dependencies (`comdlg32.dll` is not linked by tray or CLI)
- [ ] Tested on live Keychron hardware if HID protocol or device I/O changed

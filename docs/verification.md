# Verification of version 2.10

This page lists what was tested before the release, how, and what is still open. The open items are under [Still to verify on hardware](#still-to-verify-on-hardware).

No changes were applied to a physical mouse during these checks.

| Build | core_tests | win_icon_tests | cross_tests | tray_tests |
| --- | --- | --- | --- | --- |
| MinGW Debug | Passed | Passed | Passed | Passed |
| MinGW Release (portable package) | Passed | Passed | Passed | Passed |
| MSVC Release | Passed | Passed | Passed | Passed |

The MinGW release UI was launched twice with a separate application data folder. The first launch selected the 400 DPI preset and returned to Overview. The second launch displayed 400 in the DPI editor and one pending change. The connected mouse reported 1600 DPI. The test did not exercise Apply. The final build recovered the 400 DPI draft with one pending change.

## Version 2.10.2

These checks cover the battery history changes listed under 2.10.2 in the [changelog](../CHANGELOG.md). No physical mouse was written to.

- `core_tests` covers readings that share one entry, histories written by an older version, the time label steps and the longest possible line. `win_icon_tests` writes, reads and extends a full history of 4096 readings.
- The history window was opened with made-up histories: seven months, nine days, a few minutes, none, one that ended 40 hours ago, and a malformed file. Each one was shown in all eight time ranges.
- It was reviewed in the dark and light themes, in a simulated black high contrast theme, and at 150 and 200% scaling. Window and drawing handles stayed flat while switching ranges.
- The test programs and the history window ran under AddressSanitizer without a report. All interface suites passed with the simulated mouse.

## Version 2.10.1

These checks cover the changes listed under 2.10.1 in the [changelog](../CHANGELOG.md). No physical mouse was written to and no second PC was used.

- All source files were checked with cppcheck, clang-tidy, the GCC analyzer and MSVC `/analyze`, and the risky parts were read by hand.
- `cross_tests` runs two copies of the real Cross-Screen engine over the loopback address. It covers pairing, restarts, removed pairings, crossing, held keys, broken connections, the clipboard and files. Input, hooks and the clipboard are replaced, so it does not show how two real desktops behave.
- `tray_tests` runs the real tray code with a simulated mouse. It covers Auto-Switch, failed changes and a settings file that is damaged or in use.
- `win_icon_tests` also checks that unreadable settings files are never replaced.
- Each fix for Cross-Screen and the tray was undone once to confirm that a test fails without it.
- The configurator was started with damaged files and with files in use, on a hidden desktop. Every original file was still there afterward.
- The test programs and 14 interface suites also ran under AddressSanitizer without a report. The parsers for profile, library, macro pack and Cross-Screen files were fuzzed.
- Banner text was drawn in memory at 100 to 500% scaling. It was not checked on a high-resolution screen.

## Version 2.10.0, last round

These checks cover the restore, Last apply, macro, Aim Lab, Cross-Screen and accessibility work. The interface tests used a hidden desktop and separate copies of the settings folder. Every test that wrote settings used a simulated mouse, so nothing was written to a real one.

- All three builds finished without warnings and passed both suites. Static analysis of the changed C files found nothing that needs fixing.
- The package was built from a clean folder. Each file in the extracted ZIP matched its source by SHA-256. The programs have the same hardening flags as a release and need no extra runtime files.
- `tests/gui_smoke.ps1` passed against the extracted copy, with only its paths changed. It covered 90 page activations at 100, 125, 150 and 200% scaling.
- The simulated mouse lost its connection, ignored a write, reported a wrong value and changed profile during a batch. Each time the batch stopped, and the report listed the right settings as confirmed, not confirmed and not tried. Drafts stayed until a later read confirmed them.
- A restore of 13 sections was stopped at the fifth write. Importing the file again wrote only the nine that were left.
- The macro editor was tested with about 120 checks: adding, dragging, copying, typing, recording keys and clicks, undo in each macro, a deleted macro coming back, saving without a button, preview timing, and writing to and reading from the simulated mouse.
- The on-screen keyboard was tested in Macros and Buttons with the mouse, the keyboard and a screen reader press. A core test confirms that it holds every key the mouse can send and that the arrow keys reach all of them. A keyboard layout with other characters was simulated.
- The monitor layout was tested with one and three displays and with a simulated second computer. All four sides and Off worked from the keyboard. Dragging and canceling worked with the mouse. No second PC was involved.
- Windows accessibility names were read from every control that Tab can reach on all pages and dialogs. None were missing. Tab reached every control in the dialogs, and Esc closed them.
- All pages were reviewed in the dark and light themes, in a simulated black high contrast theme, and at 100, 150 and 200% scaling.
- Settings from the older version were opened in this one, then in the older program, then in this one again. The original files were unchanged.
- Object counts stayed flat over 13 rounds of opening every page and dialog and switching theme. The window answered 455 to 695 ms after launch in three warm starts.

## Interface checks

- Reviewed the running GUI at 150% scale. After the visual fixes, repeated the 88-view capture, keyboard activation and preview checks. The dashboard search and Review changes controls both measured 51 physical pixels high. Rebuilt and reran both suites in each configuration.

- Captured 22 views in dark mode at 1080 × 720 and the same 22 in light mode at 1380 × 880 with both expanded and compact sidebars, for 88 captures. Checked page visibility and target control visibility for the secondary views. Captures cover Overview, all eight specialist pages, subpages, one selected button and a DPI draft.
- In a separate app data folder, opened Macros, collapsed the sidebar and used the workspace menu to switch from Everyday to Gaming. Verified the same page stayed visible, Gaming and compact mode survived a restart, and expanding the sidebar restored the five individual slot buttons. The test used unlinked workspaces and did not change onboard profiles.
- Selected the second button and confirmed that Right Click appeared in the editor. Created a test macro, added a delay and checked zero, one, zero and one steps across creation, editing, Undo and Redo. Starting preview from Playback returned to the steps list.
- Ran core checks for mismatched bindings, changed macro events, missing payloads and local macro names. These use synthetic profile data.

- The macro GUI check changed a selected delay from 50 to 245 ms. Undo and Redo each retained one timeline step. In the Dynamic DPI editor, gain 99 displayed a validation warning and gain 19 displayed 1.19×. The connected firmware lacked hardware Dynamic DPI support.
- Automated tests cover legacy polling-only imports, duplicate or mistyped fields, future versions, oversized arrays, metadata, partial mappings, curve reference output and changes to unrelated sensor fields.
- Copied synthetic settings created by the original build into an isolated directory. Verified the original configuration hash across launch, loading a prior preview draft, a deliberately truncated workspace and rollback to the original executable. The damaged workspace triggered a close warning and retained its original bytes. The pending draft also retained its original bytes. A separate read-only workspace test produced a close warning and left both files intact.

## Popups, dialogs and menus

- MinGW Debug, MinGW Release and MSVC Release built without warnings. Both suites passed in all three builds after the popup redesign.
- A copy of `tests/gui_smoke.ps1` ran against the MinGW Release build on a separate hidden desktop. All 90 page activations, the preview gate and Escape passed. The copy differs only in the executable path, the data folder and how it starts the process.
- Reviewed captures of the dialogs in dark Tangerine and light Mint with isolated synthetic data at 150% scaling. Also reviewed Overview and four specialist pages at the minimum window size with the compact sidebar.
- Reviewed the tray menu, its submenus and messages through a test host that calls the same menu code. The full tray program was not started because an older copy was already running.
- Reviewed the aim arena in a test build that does not lock the pointer. No complete calibration run was made.
- Not checked: file pickers, spoken screen reader output and the tray update prompt with a real release. No settings were written to a mouse.

## Performance

Measured release executables from commit `484f68f` and this working tree on the same Windows machine. Timings include process creation, GUI discovery, minimizing the window and a synchronous message. These are process starts with normal Windows caching. They do not measure cold disk starts or completed device reads.

| Measurement | Original | Preview |
| --- | ---: | ---: |
| Five alternating starts, ms | 565, 659, 667, 623, 644 | 698, 685, 678, 699, 713 |
| Median alternating start | 644 ms | 698 ms |
| Median of separate five-launch runs | 689 ms | 789 ms |
| Private memory after idle | 6,172 KiB | 13,516 KiB |
| Working set after idle | 19,796 KiB | 31,516 KiB |
| CPU time over 60 seconds minimized | 0 ms | 0 ms |
| Handles after 10 and 110 page switches | 245 → 245 | 295 → 295 |
| GDI objects after 10 and 110 switches | 86 → 86 | 91 → 91 |

The separate runs showed a 14.5% startup increase, prompting the alternating test. Its median increase was 8.4%. The first rendering configuration used 60,580 KiB of idle private memory. The packaged version uses the Direct2D software target for the small GDI-backed dashboard cards. This reduced private memory by about 78% compared with that first configuration. Windows did not report measurable idle CPU growth in the final sample.

## Trial recovery and accessibility

- Core tests use synthetic targets to check missing and changed serials, firmware, link, protocol, mode, profile and unexpected DPI values. They cover countdown boundaries, Keep, failed and successful revert decisions, and the decision to prompt after loading an interrupted record.
- The GUI writes a versioned local recovery record before submitting a trial. Its 15-second countdown starts after readback. A fresh read verifies Keep. Revert requires the same wired target and proposed settings, and restart recovery requires a new explicit choice. No model or firmware is currently qualified. No hardware trial has been run.
- The Windows check in `tests/gui_smoke.ps1` reads accessibility names, checks enabled state and actual keyboard focus, invokes all nine navigation buttons and verifies page visibility in both sidebar layouts. It sends simulated DPI changes of 96, 120, 144 and 192, then returns to 96. It checks that a hardware trial cannot start on an unqualified device and that Escape closes the preview. It uses isolated application data and does not apply settings.
- The final GUI passed after closing the older instance. Repeated the run using Space key messages on each focused navigation control. All 90 page activations passed across five DPI passes and two sidebar layouts. The preview gate and Escape checks passed on both runs. Both automated suites passed again in all three builds.
- Captured all 88 views again from the final executable at native 150% scaling. The dark views measured 1620 × 1080 physical pixels and the light views measured 2070 × 1320. The review used a synthetic macro name and a staged DPI value.
- Tested the final GUI, the baseline build and the final GUI again on the same isolated synthetic library containing 32 macros with 200 delays each. The macro counts, event counts, last delay and custom profile name survived. Both launches of the final GUI displayed the 400 DPI draft and one pending change. Its file hash remained unchanged throughout rollback. Compact mode persisted.
- A separate final minimized run measured 6,392 KiB private memory and 20,292 KiB working set after 60 seconds, with no measurable CPU increase. After 10 and 110 page switches, both samples had 255 handles, 89 GDI objects and 371 USER objects. This run started hidden and was minimized directly, so memory figures can differ from earlier runs with initialized graphics resources.
- The simulation exercises layout code at scaled window sizes. It cannot verify actual monitor transitions, visual clipping in every control, spoken screen reader output or system high contrast. The earlier startup measurements predate the trial controls and accessibility fixes.

## Still to verify on hardware

- Verify individual and batch writes against a recorded baseline. Compare every group, button and macro after restore. Interrupt between groups, reconnect and check that no stale edit is applied automatically.
- Exercise profile changes during edits and writes, overlapping Auto-Switch rules, old tray compatibility, sleep, wake, wired and receiver links, two identical devices and re-pairing.
- Keep hardware DPI trials disabled. Verify timed revert, cancellation, Keep and restart recovery on a dedicated, uniquely identifiable wired mouse before qualifying its model and firmware. Check the original and proposed settings independently after each interruption.
- Test Cross-Screen on two physical PCs. Listen to every page with a screen reader, use a real high contrast theme, and move the window between monitors with different scaling.
- Repeat migration with additional real user libraries and measure true cold starts on lower-powered systems.
- Block release on wrong-target writes, silent loss of drafts, inaccessible core actions or failure of left-click protection.

## Scope

Overview uses a card grid and saved layouts. All eight specialist pages use the new section cards and native Win32 controls. Persistent review covers six performance groups. Compare and restore covers every section that the profile file and the mouse both support, and it writes only the sections you tick. The latest backup for each slot and work mode is replaceable. Keep an independent profile export before testing writes.


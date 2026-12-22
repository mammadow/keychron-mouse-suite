# Configurator

Start `keychron-mouse-gui.exe`, or right-click the tray icon and choose **Open configurator**. The configurator and the tray can run at the same time.

[Pages](#pages) · [Review and apply](#review-and-apply) · [Backup and restore](#backup-and-restore) · [Macros](#macros) · [Auto-Switch](#auto-switch) · [Aim Lab](#aim-lab) · [Cross-Screen](#cross-screen) · [Workspaces](#workspaces-and-overview) · [Shortcuts](#shortcuts)

## Pages

| Page | What it is for |
| --- | --- |
| **Overview** | Current settings on cards, search and pending changes |
| **DPI & Polling** | DPI stages, polling rate, game presets and the Dynamic DPI curve |
| **Sensor & Power** | Lift-off distance, Motion Sync, scrolling, debounce, sleep, pairing and factory reset |
| **Buttons** | What each button does |
| **Macros** | Record, edit and store macros |
| **Aim Lab** | Measure your aim and create a RawAccel curve |
| **Auto-Switch** | Profiles per app and quick launch shortcuts |
| **Cross-Screen** | Share the mouse, keyboard, clipboard and files with another PC |
| **Tools** | Input tester, battery history, device details, typing test and sounds |

The cards at the top of a page switch between its sections. They show the values that were last read from the mouse. Your edits stay in the controls below until you apply them.

The sidebar shows the mouse and its battery, and the five onboard profiles. Click the device card for the battery history, **P1** to **P5** to switch profiles, and **Rename** to name the current one. The names are stored on your PC and the tray shows them too.

The **battery history** shows the charge over the last 24 hours, 3, 7, 14, 30 or 90 days, 6 months or everything recorded, and how long a full charge lasts at each polling rate. A dashed line marks a pause without readings, for example while the PC was off. The tray records the readings, so it must be running.

### DPI & Polling

![DPI page with five stages and a slider for the selected stage](images/dpi.png)

- One to five stages from 50 to 30000 DPI in steps of 50, with a separate value for the vertical axis if you want one. M7 8K firmware 1.0.1 does not accept 30000, so the suite uses 29950 there.
- Polling rates from 125 to 8000 Hz, set separately for cable and wireless.
- **Preview DPI** shows how far the pointer moves at each value without changing the mouse. The timed trial on the mouse itself is disabled in this version.
- **Dynamic Curve** raises the DPI as the mouse moves faster. Drag the points, or type a speed and gain and choose **Set point**.
- The **input tester** shows the real polling rate, its jitter and switch bounce. Open it from Tools.

### Sensor & Power

- Lift-off distance of 0.7, 1.0 or 2.0 mm, Motion Sync, Angle Snapping, Ripple Control and reverse scrolling.
- 20K FPS mode is on the DPI page. The sensor scans faster and the battery drains faster.
- Sensor angle from −90° to +90° on mice that support it.
- Debounce from 0 to 20 ms, for all buttons or for each one.
- Sleep after 1 to 240 minutes, stronger wireless mode and the battery light.
- Scroll boost, horizontal scrolling with **Shift** and the wheel, and a scroll guard that ignores accidental reversals.

### Buttons

![Buttons page with the Back button selected](images/buttons.png)

Select a button at the top or on the picture, then choose what it does: a mouse action, a key or shortcut, media keys, DPI, polling rate, profile, a macro, rapid fire, or nothing. **Ctrl+F** searches all actions.

The left button is locked, so you cannot remove your only left click by accident. Tick **Allow left-click remapping** to change it.

## Review and apply

Changes to DPI, polling rate, sensor, angle, debounce and sleep wait as drafts. They belong to one profile and connection type, and they are still there after a restart.

1. Press **Ctrl+S** or choose **Review changes**. The list shows each old and new value, and marks settings that changed on the mouse since you edited them.
2. Tick what you want and choose **Apply**. **Discard** removes the ticked drafts.

You can also use the **Apply** button on a page. Buttons, macros and debounce for single buttons are not drafts. Their own buttons write them directly.

Settings are written one at a time, and each value is read back. If a write fails, the profile changes or the mouse disconnects, writing stops. **Last apply** then lists every setting as confirmed, not confirmed or not tried. It is kept on disk, so it is still there if the app was closed halfway. Settings that were not confirmed stay in your drafts.

## Backup and restore

**Export** saves the active profile as a JSON file with an optional name, author, description and tags. **Import** opens **Compare and restore**, which shows each section of the file next to the value on the mouse.

- **Add to drafts** puts the performance settings into your drafts for review.
- **Restore** first saves a backup of the mouse. It then writes the ticked sections one by one and reads each one back.

A file can hold DPI, polling rate, sensor, debounce, sleep, angle, pairing buttons, scroll guard, the Dynamic DPI curve, wireless mode, the battery light, and all buttons with their macros. If a restore stops, import the same file again. Only the sections that still differ are ticked.

To copy the performance settings to another profile, press **Ctrl+K** and search for **Duplicate profile settings**. Switch to the other profile and run it again. **Restore profile backup** brings back the latest automatic backup for that profile. The next one replaces it, so export a file for anything you want to keep.

## Macros

![Macro editor with a list of steps and a timeline](images/macros.png)

You can save up to 32 macros with up to 200 steps each. They save themselves. Choose **Write to Mouse** to store one in a button.

- **Record** captures keys, clicks and the wheel with their timing. Click and scroll inside the step list. **Esc** stops. Keys that are still held down get their release.
- **Add steps** from the lists below, or click the keyboard button and choose the key on a picture. New steps go after the selected one.
- **Edit** one or more steps: drag, cut, copy, paste, duplicate or delete them. A double-click or **Enter** changes a key, mouse action or delay.
- **Type text** turns a sentence into steps. The **More** menu sets, scales, limits or removes delays.
- **Preview timing** plays the timeline on screen without sending any input.
- Keys that are never released, or released before they are pressed, are marked. **Fix keys without a pair** repairs them.

![On-screen keyboard for choosing a key](images/keyboard.png)

A mouse sends key positions, not letters. If a key types something else on your keyboard layout, the picture and the lists show both characters.

Each macro has its own undo history until you close the app. **Undo** also brings back a deleted macro. **Export** and **Import File** share macros as a JSON file.

## Auto-Switch

Choose an app and the profile it should use. You can have up to 32 rules. They run from top to bottom and the first match wins. **Ctrl+Up** and **Ctrl+Down** move a rule. A rule that never runs, because an earlier one matches the same app, is marked.

**Restore default when leaving a matched app** returns to the default profile. The rules run in the tray, so it must be running. They keep working after you close the configurator. If you change the profile on the mouse, it stays until you open another app that has a rule or a default profile.

The page also holds up to 12 shortcuts for apps and web addresses.

## Aim Lab

1. Choose **Start Calibration** and follow the targets. Aim Lab measures the angle of your wrist, the difference between directions and how fast you move.
2. Run the **Blind A/B Test**. It mixes your current and your corrected settings at random and shows which one was more accurate.
3. If the correction helps, choose **Apply to RawAccel**. This needs the [RawAccel](https://github.com/RawAccelOfficial/rawaccel) driver, version 1.7. By default the curve affects only the Keychron mouse and not your touchpad.

![Aim Lab history with an accuracy chart and a table of runs](images/aim-history.png)

**Aim history** compares runs with the same test, DPI, polling rate, sensor settings, connection and RawAccel setup. Select a run to compare the others with it.

## Cross-Screen

Cross-Screen moves your pointer and keyboard to another Windows PC on the same network. Both PCs need the suite. It was tested with two simulated PCs, but not with two physical ones yet.

1. Open the **Cross-Screen** page on both PCs. The network part starts only when this page is opened.
2. Choose the other computer from the list, or enter its address, and choose **Connect**.
3. Enter the 6-digit PIN that the other PC shows. Later connections use the stored key, also after a restart. To pair again, remove the computer from the list on one of them.
4. Under **Monitor layout**, drag the other computer to the side where it stands. You can also use the arrow keys. **Delete** turns edge crossing off.

Move the pointer over that edge to control the other PC. The pointer does not cross while you hold a mouse button. **Hold Ctrl to Cross** prevents accidental crossings. **Ctrl+Alt+S** jumps to the other PC, **Ctrl+Alt+Esc** or **Pause** returns, and **Ctrl+Alt+C** sends the clipboard.

It transfers up to 4 MB of clipboard content and files up to 512 MB. Automatic clipboard sharing skips text that a password manager marks as private. Received files go to `Downloads\KeychronCross`. Windows treats them as files from another computer and may warn before opening them.

If the PCs do not find each other, allow the app through the Windows firewall for private networks. It uses UDP port 47470 and TCP port 47471.

## Workspaces and Overview

A workspace is a saved arrangement of the Overview page. Choose **Customize** to create up to eight, hide cards, pick a color, set the start page or turn off motion. A workspace can also ask for a mouse profile when you select it. Auto-Switch takes priority over it.

Drag cards to reorder them, or use **Ctrl+Left** and **Ctrl+Right**. **Ctrl+Up** and **Ctrl+Down** change their size.

Every page, menu and dialog follows the theme, accent color, display scaling and Windows high contrast settings. All controls work with the keyboard and have names for screen readers.

## Shortcuts

| Keys | Action |
| --- | --- |
| **Ctrl+1** to **Ctrl+8** | Open a page in the order of the sidebar |
| **Ctrl+9** | Overview |
| **Ctrl+Tab**, **Ctrl+Shift+Tab** | Next or previous page |
| **Ctrl+K** | Search pages, settings and commands |
| **Ctrl+S** | Review changes |
| **Ctrl+B** | Compact or full sidebar |
| **Ctrl+F** | Buttons: find an action |
| **Ctrl+P** | DPI: preview. Macros: preview timing. Aim Lab: history. Tools: device activity. |
| **Ctrl+Z**, **Ctrl+Y** | Macros: undo and redo |
| **Ctrl+X**, **Ctrl+C**, **Ctrl+V**, **Ctrl+D** | Macros: cut, copy, paste and duplicate steps |
| **Ctrl+Up**, **Ctrl+Down** | Move the selected step or rule |
| **Esc** | Close a dialog, stop recording or cancel a drag |

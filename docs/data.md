# Files, privacy and uninstall

## Privacy

The suite has no telemetry, account or advertising. Settings and history stay on your PC.

It uses the network in two cases:

- **Check for updates** in the tray menu downloads the latest release from this repository on GitHub. The tray never checks by itself.
- **Cross-Screen** looks for other computers on your local network and connects to the ones you pair. It starts when you open its page.

Aim Lab can open the RawAccel download page in your browser when you ask for it.

**Copy diagnostics** in the tray and `--json` contain the mouse model, connection, profile, DPI, polling rate and battery. Exported profiles contain the settings of the mouse and any name, author or description you enter. An exported macro contains every key in it, so do not share one that types a password.

## Where settings are stored

| Place | Contents |
| --- | --- |
| The mouse | DPI, polling rate, sensor settings, buttons and written macros for each onboard profile |
| `%APPDATA%\KeychronMouseSuite` | Everything in the table below |
| `HKCU\Software\KeychronMouseSuite` | Tray settings and battery protection counters |
| `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` | The `KeychronMouseSuite` value, if **Start with Windows** is on |
| `Downloads\KeychronCross` | Files received through Cross-Screen |

| File | Contents |
| --- | --- |
| `m7_config.json` | Profile names, macros, Auto-Switch rules and quick launch shortcuts |
| `battery_history.csv` | The last 4096 battery readings, usually several months |
| `workspace-v4.bin`, `sidebar-v1.bin`, `appearance.ini` | Workspaces, sidebar and theme |
| `before-P….json` | Automatic backups made before a restore |
| `aim-runs-v2.bin`, `m7_aim_calib.json`, `rawaccel_m7_settings.json` | Aim Lab history, calibration and the RawAccel curve |
| `cross_config.json` | Cross-Screen settings, the ID of this computer and paired computers |

Some of these appear only after you use the feature. Drafts and the record of the last apply are stored in the same folder.

If a file is damaged, the app keeps it as `<name>.unreadable-1` and starts a new one. If another program is using a file, the app leaves it alone and tells you that changes are not saved.

 Keep `cross_config.json` private, because it holds the keys of your paired computers.

## Uninstall

1. In the tray menu, turn off **Start with Windows** and choose **Quit**.
2. Delete the folder with the programs. With Scoop, run `scoop uninstall keychron-mouse-suite`.
3. To remove your settings as well, delete `%APPDATA%\KeychronMouseSuite` and this registry key:

```powershell
Remove-Item 'HKCU:\Software\KeychronMouseSuite' -Recurse
```

The settings on the mouse stay as they are. To undo those first, use the factory reset on the **Sensor & Power** page. A curve that you applied to RawAccel also stays active until you choose **Reset 1:1** in Aim Lab.

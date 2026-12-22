# Tray

`keychron-battery-tray.exe` shows the battery level in the system tray. It also sends alerts, shows the on-screen banner and runs Auto-Switch, so keep it running if you use those.

[Icon](#icon) · [Menu](#menu) · [Battery protection](#battery-protection) · [Banner](#on-screen-banner) · [Updates](#updates) · [Resource use](#resource-use)

## Icon

![Tray icons on a dark and a light taskbar: normal, time to charge, low, charging, time to unplug and asleep](images/tray-icons.png)

From left to right:

| Color | Meaning |
| --- | --- |
| White or black | Normal reading. The color follows the Windows taskbar theme. |
| Yellow | The mouse reached the lower end of the charge range you chose (25% or 20%). |
| Red | The battery is at or below your low battery alert. |
| Green | Charging. |
| Blue | The mouse reached the upper end of the charge range (80% or 90%). Unplug it. |
| Gray | The mouse is asleep. The last known level stays until it wakes. |

`--` means the first reading is not in yet. `!` means the mouse is disconnected or could not be read.

**Left-click** reads the battery again. **Right-click** opens the menu.

## Menu

The menu uses the theme and accent color you chose in the configurator.

| Item | What it does |
| --- | --- |
| Top rows | Connection and time of the last reading, battery, DPI, polling rate, and the time left at the current drain |
| **Open configurator** | Starts `keychron-mouse-gui.exe` |
| **Refresh now** | Reads the mouse again |
| **Profile** | Switches between P1 and P5, turns **Switch by app** on or off, and opens its rules. Profiles cannot be switched over Bluetooth. |
| **On-screen banner** | Turns the banner on or off, sets its position and shows a preview |
| **Device** | Finds the mouse automatically, or always uses the one you pick |
| **RawAccel** | Appears when the RawAccel driver is installed. Opens Aim Lab. |
| **Battery history** | Opens the charge graph for a period from the last 24 hours to everything recorded |
| **Battery protection** | Sets the charge range, the laptop battery warning and calibration |
| **Alerts** | Sets the low battery level (off, 10%, 15% or 20%) and the message for a full charge |
| **Check battery** | Reads the mouse every 5, 15, 30 or 60 minutes |
| **Start with Windows** | Starts the tray when you sign in |
| **Check for updates** | Looks for a new version on GitHub |
| **Copy diagnostics** | Copies the current status as JSON, which helps in a bug report |
| **Quit** | Closes the tray |

While the mouse charges, it is read every 2 minutes. The tray also reads it when Windows resumes, the display wakes, a device is plugged in or removed, or a sleeping mouse moves.

## Battery protection

Lithium batteries last longer when they stay away from very high and very low levels. Choose a range:

- **Longest battery life**, 25% to 80% (default)
- **Balanced**, 20% to 90%
- **Off**

The icon and a notification tell you when to plug in and when to unplug. The suite cannot stop the charging itself, because neither the mouse nor a normal USB port offers a way to do that without losing the data connection.

**Laptop battery warning.** On a laptop that runs on its own battery, the tray warns you when the mouse is taking charge the laptop needs. This happens when the laptop is at 25% or less and the mouse is at 50% or more.

**Calibration.** A full charge now and then keeps the percentage accurate. The tray suggests one after 10 full cycles or 90 days. **Charge to 100% next time** pauses the upper limit until the mouse is full. **Remind me in 14 days** postpones it, and **Mark as calibrated** resets the counters.

## On-screen banner

A small banner appears for a moment when the DPI, polling rate or profile changes, for example from a button on the mouse. It never takes the keyboard focus. Choose one of four positions in the menu.

## Updates

The tray does not look for updates by itself. **Check for updates** contacts GitHub, downloads the new version and compares its SHA-256 checksum. It then replaces the three programs and restarts. Your settings stay as they are.

Versions 1.x were called `keychron-battery-tray` and cannot update themselves to this name. Download the current ZIP once. Your settings move over the first time you start it.

## Resource use

Version 2.10.0, measured on 64-bit Windows 11 with an M7 8K on the Ultra-Link 8K receiver:

| | |
| --- | --- |
| Processor time while idle | 0 ms in 20 seconds |
| Private memory | 6.8 MB |
| Working set, including shared Windows code | 26.5 MB |
| Program size | 0.3 MB |

The tray waits for events from Windows and the mouse instead of running in a loop.

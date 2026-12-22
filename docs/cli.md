# Command line

`keychron-battery.exe` reads the mouse once and prints the result. Run it from the folder where you extracted the suite. If you installed with Scoop, the command is `keychron-battery`.

```powershell
.\keychron-battery.exe                   # Battery: 43% (2.4GHz)
.\keychron-battery.exe --raw             # 43
.\keychron-battery.exe --json            # everything, for scripts
.\keychron-battery.exe --watch 60        # read every 60 seconds until Ctrl+C
.\keychron-battery.exe --profile 2       # switch to profile 2
.\keychron-battery.exe --set-dpi 1600    # change the active DPI stage to 1600
.\keychron-battery.exe --set-rate 4000   # change the polling rate
```

`--profile`, `--set-dpi`, `--set-dpi-stage` and `--set-rate` change the mouse. The other options only read.

## Options

| Option | Description |
| --- | --- |
| `--list` | List Keychron HID interfaces and exit |
| `--watch [seconds]` | Read again every 1 to 3600 seconds (default 5) until **Ctrl+C** |
| `--profile <1-5>` | Switch the onboard profile |
| `--set-dpi <50-30000>` | Set the active DPI stage, in steps of 50 |
| `--set-dpi-stage <1-5>` | Switch to another DPI stage |
| `--set-rate <hz>` | Set the polling rate: 125, 250, 500, 1000, 2000, 4000 or 8000 |
| `--pipe-cmd <command>` | Send a command to the running tray, see [below](#talk-to-the-running-tray) |
| `--rawaccel` | Show the state of the RawAccel driver and whether it matches Aim Lab |
| `--vid <hex\|dec>` | Vendor ID (default `0x3434`) |
| `--pid <hex\|dec>` | Product ID (found automatically) |
| `--interface <n>` | USB interface, 0 to 255 (found automatically) |
| `--timeout <ms>` | Time to wait for each answer, 100 to 10000 (default 1500) |
| `--raw` | Print only the percentage |
| `--json` | Print JSON. Works with a normal reading, `--watch`, `--list` and `--rawaccel`. |
| `--debug` | Print the HID details and packets to stderr |
| `--version`, `-v` | Print the version |
| `--help`, `-h` | Print the help |

M7 8K firmware 1.0.1 does not accept 30000 DPI. The suite uses 29950 there.

The exit code is `0` on success, `1` when the mouse could not be read or changed, and `2` for a wrong option.

## JSON output

```json
{"ok":true,"vid":"0x3434","pid":"0xd028","interface":4,"protocol":"8k","product":"Keychron M7 8K","paired_pid":"0xd056","link":"2.4GHz","profile":1,"dpi":1600,"polling_hz":2000,"battery":45,"charging":false}
```

In PowerShell:

```powershell
$mouse = .\keychron-battery.exe --json | ConvertFrom-Json
if ($mouse.ok -and $mouse.battery -lt 20) { "Charge the mouse: $($mouse.battery)%" }
```

## Talk to the running tray

The tray accepts commands from programs that run under your Windows account on the same PC. Put commands with a space in quotes.

```powershell
.\keychron-battery.exe --pipe-cmd status
.\keychron-battery.exe --pipe-cmd "profile 2"
.\keychron-battery.exe --pipe-cmd "assist toggle"
```

| Command | Effect |
| --- | --- |
| `status` | Current battery, link, profile, DPI, polling rate, Auto-Switch and banner state |
| `refresh` | Read the mouse again |
| `profile <1-5>` | Switch the profile |
| `dpi <50-30000>` | Set the active DPI stage |
| `dpi_stage <1-5>` | Switch the DPI stage |
| `rate <hz>` | Set the polling rate |
| `assist <on\|off\|toggle>` | Turn Auto-Switch on or off |
| `osd test` | Show the on-screen banner |

Other programs can open `\\.\pipe\KeychronMouseSuiteIPC` directly. Send one command as a line of text and read one line of JSON.

## Configurator options

```powershell
.\keychron-mouse-gui.exe --tab macros
```

| Option | Description |
| --- | --- |
| `--tab <page>` | Open a page: `overview`, `dpi`, `perf`, `keys`, `macros`, `aim`, `assist`, `cross` or `tools`. Numbers 1 to 9 match the **Ctrl** shortcuts. |
| `--history` | Open the battery history |
| `--dump-json` | Print the settings of the connected mouse as JSON |
| `--version`, `--help` | Show the version or the help |

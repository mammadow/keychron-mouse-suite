# Protocol notes

These notes are for people who work on the code or on other tools for these mice. They are based on [csutcliff/keychron-battery-dkms](https://github.com/csutcliff/keychron-battery-dkms) and on live captures from an M7 8K (`0xD056`) with an Ultra-Link 8K receiver (`0xD028`). Everything else is untested on hardware.

## Devices

All devices use vendor ID `0x3434`. The Ultra-Link 8K receiver uses USB interface `4`, usage page `0xFFC1`.

| Product ID | Name | Protocol |
| --- | --- | --- |
| `0xD028` | Ultra-Link 8K receiver | `8k` |
| `0xD056` | M7 8K | `8k` |
| `0xD054` | M1 8K | `8k` |
| `0xD050` | M3 8K | `8k` |
| `0xD053` | M4 8K | `8k` |
| `0xD049` | M6 8K | `8k` |
| `0xD048`, `0xD068` | M5 | `8k` |
| `0xD064` | M6 | `8k` |
| `0xD067` | M6 SE | `8k` |
| `0xD069` | M7 | `8k` |
| `0xD06A` | Nape | `8k` |
| `0xD045` | M2 4K | `4k` |
| `0xD03C` | M3 4K | `4k` |
| `0xD037` | M3 Mini 4K | `4k` |
| `0xD041` | M3 Mini 4K Metal | `4k` |
| `0xD040` | M4 4K | `4k` |
| `0xD046` | M6 4K | `4k` |

The protocol column is the first guess by product ID. The program also knows two variants:

- `kc_lite` uses only the `0xB3` report.
- `8k_nordic` uses report ID `0x00` and a different checksum.

The table is `kc_model_name_for_pid` in [`src/protocol.c`](../src/protocol.c). Mice that are not in it can still report their level through the standard HID battery usage (`0x06`/`0x20`) or the Bluetooth LE battery service (`0x180F`/`0x2A19`).

## Battery and status

Send a 64-byte report filled with zeros that starts with `B3 06`. The answer starts with `B4 06`. Byte `20` holds the battery: bit `0x80` means charging and the lower seven bits are the percentage. The same answer has the active profile, DPI stage and value, and polling rate.

## Paired mouse

Send `B5 03` to the receiver. The answer lists up to three slots from offset `3`. Each slot takes five bytes: vendor ID and product ID, both little-endian, and the link state.

## Settings

| Command | Purpose |
| --- | --- |
| `0x0A` | Sleep time |
| `0x0B` | Pairing buttons |
| `0x0E` | Select a profile |
| `0x0F` | Factory reset |
| `0x26` | Battery light |
| `0x40`, `0x48`, `0x49` | DPI |
| `0x41`, `0x4A`, `0x4B` | Polling rate |
| `0x42`, `0x43` | Sensor, lift-off distance, angle and debounce |
| `0x47`, `0x4C`, `0x4D` | Extra features |
| `0x4E`, `0x4F`, `0xAA` | Dynamic DPI curve and speed |
| `0x52`, `0x62` | Button map |
| `0x54` | Short macro |
| `0x71`, `0x72` | Long macro in several parts |
| `0x64` | Read a macro back |
| `0x5A`, `0x6A` | Scroll guard |

Reports use the IDs `0xB3` to `0xB6`. The packet builders and parsers are in [`src/m7_protocol.c`](../src/m7_protocol.c), and the tests in [`tests/test_core.c`](../tests/test_core.c) show the expected bytes.

Firmware updates use report `0xB2`. The suite does not implement them, because a failed update without an official recovery image can disable a mouse or receiver.

## Sharing the device

The receiver answers one request at a time. Every program in the suite takes the mutex `Local\KeychronVendorHidIoMutex` before it reads or writes. Use the same mutex if your tool runs beside the suite.

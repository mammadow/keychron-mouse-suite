# Security Policy

## Supported Versions

| Version | Supported |
|---|---|
| `2.2.x` | Yes |
| `< 2.2.0` | Upgrade to latest release |

## Reporting a Vulnerability

If you discover a security issue in Keychron Mouse Suite (for example in the GitHub release self-updater, DLL search paths, IPC handling, or HID/JSON parsers), please report it privately via [GitHub Private Vulnerability Reporting](https://github.com/mammadow/keychron-mouse-suite/security/advisories/new) instead of opening a public issue.

## Design Safeguards

- **Self-updater**: enforces HTTPS downloads exclusively from `https://github.com/mammadow/keychron-mouse-suite/releases/download/`, TLS 1.2/1.3, SHA-256 verification via `bcrypt.dll`, random staging directories inside the install folder, reparse-point-safe cleanup, and native Win32 binary swap (`--apply-update`) without spawning `cmd.exe`.
- **Binary hardening**: built with ASLR, `HIGHENTROPYVA`, DEP/NX, Terminal Server aware flags, and locked DLL search paths (`SetSearchPathMode`, `SetDllDirectoryW(L"")`, `%PATH%`-only `SearchPathW` for `writer.exe`).
- **Hardware safety**: onboard firmware flashing (`0xB2`) is intentionally omitted because failed vendor DFU writes without official recovery images can brick wireless receivers or mice.

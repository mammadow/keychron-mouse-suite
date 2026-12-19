# Security Policy

## Supported Versions

| Version | Supported |
|---|---|
| `2.6.x` | Yes |
| `< 2.6.0` | Upgrade to latest release |

## Reporting a Vulnerability

If you discover a security issue in Keychron Mouse Suite (for example in Cross-Screen LAN KVM, the GitHub release self-updater, DLL search paths, IPC handling, or HID/JSON parsers), please report it privately via [GitHub Private Vulnerability Reporting](https://github.com/mammadow/keychron-mouse-suite/security/advisories/new) instead of opening a public issue.

## Design Safeguards

- **Cross-Screen LAN KVM (v2 protocol)**: uses fail-closed `BCryptGenRandom` entropy, unbiased 6-digit PIN pairing with PBKDF2-HMAC-SHA256 (`20,000` iterations), mutual challenge-response authentication with 5-attempt lockout, post-auth Encrypt-then-MAC with monotonic sequence numbers, `1 KiB` pre-auth payload cap, strict filename/device-name sanitization, reparse-point checks, and `:Zone.Identifier` Mark-of-the-Web on received files. The engine starts lazily only when the user opens the Cross-Screen tab.
- **Named Pipe IPC**: `\\.\pipe\KeychronMouseSuiteIPC` uses `PIPE_REJECT_REMOTE_CLIENTS`, user-only `FILE_GENERIC_READ | FILE_GENERIC_WRITE` DACL, a Medium-Integrity mandatory label SACL (`NO_WRITE_UP`), and overlapped I/O with strict cumulative deadlines (no blocking `FlushFileBuffers`).
- **Self-updater**: enforces HTTPS downloads exclusively from `https://github.com/mammadow/keychron-mouse-suite/releases/download/` (strict `[A-Za-z0-9._/-]` path allowlist), TLS 1.2/1.3, SHA-256 verification via `bcrypt.dll`, random staging directories inside the install folder, `System32` CWD + allowlisted file extraction for `tar.exe`, reparse-point-safe cleanup, and native Win32 binary swap (`--apply-update`) without spawning `cmd.exe`.
- **Binary hardening**: built with ASLR, `HIGHENTROPYVA`, DEP/NX, Terminal Server aware flags (`0x8160` MinGW / `0xC160` MSVC), stack protector (`-fstack-protector-strong` statically linked / `/GS /sdl`), zero-initialized locals (`-ftrivial-auto-var-init=zero`), `-D_FORTIFY_SOURCE=2`, Control Flow Guard (`/guard:cf` on MSVC), `/DEPENDENTLOADFLAG:0x800`, and locked DLL search paths (`SetSearchPathMode`, `SetDllDirectoryW(L"")`, `%PATH%`-only `SearchPathW` for `writer.exe`).
- **Hardware safety**: onboard firmware flashing (`0xB2`) is intentionally omitted because failed vendor DFU writes without official recovery images can brick wireless receivers or mice.

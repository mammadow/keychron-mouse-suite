# Security Policy

## Supported versions

Only the [latest release](https://github.com/mammadow/keychron-mouse-suite/releases/latest) gets security fixes. Please update before you report a problem. In the tray menu, choose **Check for updates**.

## Report a vulnerability

Please do not describe a security problem in a public issue.

Use [private vulnerability reporting](https://github.com/mammadow/keychron-mouse-suite/security/advisories/new) on GitHub. If that page is not available to you, open an issue that only asks for a private contact, without any details.

Useful reports name the version, the part of the suite and the steps to repeat the problem. Areas of special interest are Cross-Screen, the updater, DLL search paths, the named pipe, and the parsers for HID reports and JSON files.

## Safeguards

**Cross-Screen**
- It starts only when you open its page.
- Pairing uses a random 6-digit PIN with PBKDF2-HMAC-SHA256 (20,000 iterations), a mutual challenge and a lockout after five attempts. Random numbers come from `BCryptGenRandom`, and pairing stops if that fails.
- After pairing, every message is encrypted and authenticated, and has a sequence number that must increase. Before pairing, a message can hold at most 1 KiB.
- File and device names are cleaned, links in the target path are rejected, and received files are marked as coming from another computer.

**Named pipe**
- `\\.\pipe\KeychronMouseSuiteIPC` accepts only local programs of the same Windows user at medium integrity or higher. Reads and writes have a strict time limit.

**Updater**
- It downloads only over HTTPS from the releases of this repository and checks the SHA-256 value from the release manifest.
- It unpacks an allowed list of files into a random folder inside the install folder, and replaces the programs without starting a command shell.

**Programs**
- All builds use ASLR with high entropy, DEP, stack protection and zero-initialized local variables. MSVC builds add Control Flow Guard.
- DLLs are loaded only from the Windows system folder.

**Mouse**
- Firmware updates (`0xB2`) are not implemented, because a failed one can disable a mouse or receiver.

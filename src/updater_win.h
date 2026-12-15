#ifndef KEYCHRON_UPDATER_WIN_H
#define KEYCHRON_UPDATER_WIN_H

#include "protocol.h"

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

#define KC_UPDATE_MANIFEST_URL \
    L"https://github.com/mammadow/keychron-mouse-suite/releases/latest/download/keychron-mouse-suite.json"
#define KC_UPDATE_LEGACY_MANIFEST_URL \
    L"https://github.com/mammadow/keychron-mouse-suite/releases/latest/download/keychron-battery-tray.json"

typedef struct kc_update_check_result {
    bool ok;
    bool update_available;
    kc_release_info_t release;
    wchar_t error[192];
} kc_update_check_result_t;

typedef struct kc_update_install_result {
    bool ok;
    wchar_t helper_exe[MAX_PATH];
    wchar_t install_dir[MAX_PATH];
    wchar_t work_dir[MAX_PATH];
    wchar_t error[192];
} kc_update_install_result_t;

/** Compute lowercase SHA-256 hex digest of a local file using lazy-loaded bcrypt.dll. */
bool kc_updater_sha256_file(const wchar_t *path, char out_hex[65]);

/** Query latest release manifest over HTTPS and compare against current_ver_str. */
kc_update_check_result_t kc_updater_check_latest(const char *current_ver_str, HANDLE stop_event);

/** Cancel any in-flight WinHTTP update check or download immediately on shutdown. */
void kc_updater_cancel_active_http(void);

/**
 * Download the release zip over HTTPS, verify its SHA-256 digest, and extract
 * executables into a high-entropy staging directory inside the install folder.
 */
kc_update_install_result_t kc_updater_prepare_install(const kc_release_info_t *release,
                                                      HANDLE stop_event);

/** Launch the staged helper with --apply-update to atomically replace binaries once this process exits. */
bool kc_updater_launch_apply_helper(const kc_update_install_result_t *prepared, DWORD parent_pid);

/** Execute the --apply-update helper step: wait for parent PID exit, swap binaries, and relaunch tray. */
int kc_updater_run_apply_mode(DWORD parent_pid, const wchar_t *install_dir, const wchar_t *work_dir);

/** Clean up any leftover *.old backup binaries and validated staging directory inside install_dir. */
void kc_updater_cleanup_stale(const wchar_t *install_dir, const wchar_t *specific_work_dir);

/** Delete a staging directory safely without following NTFS junctions or reparse points. */
void kc_updater_cleanup_dir(const wchar_t *work_dir);

#endif /* KEYCHRON_UPDATER_WIN_H */

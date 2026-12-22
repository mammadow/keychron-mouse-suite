#ifndef KEYCHRON_SETTINGS_WIN_H
#define KEYCHRON_SETTINGS_WIN_H

#include "m7_protocol.h"
#include "protocol.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct kc_tray_settings {
    uint32_t poll_minutes;
    uint8_t low_alert_pct;
    bool notify_full;
    bool osd_enabled;
    uint16_t target_pid;
    int32_t target_interface;
    uint8_t osd_position;
} kc_tray_settings_t;

void kc_settings_load(kc_tray_settings_t *out);
void kc_settings_save(const kc_tray_settings_t *s);
void kc_settings_load_migrating(const wchar_t *primary_subkey,
                                const wchar_t *legacy_subkey,
                                kc_tray_settings_t *out);
void kc_settings_load_at(const wchar_t *subkey, kc_tray_settings_t *out);
void kc_settings_save_at(const wchar_t *subkey, const kc_tray_settings_t *s);

/** Load/save Battery Protector & calibration counters under HKCU\Software\KeychronMouseSuite (with fallback migration from KeychronBatteryTray). */
void kc_protector_load(kc_protector_persist_t *out, uint64_t now_unix);
void kc_protector_save(const kc_protector_persist_t *p);

/** Load Battery Protector from primary_subkey, falling back per-value to legacy_subkey and migrating. */
void kc_protector_load_migrating(const wchar_t *primary_subkey,
                                 const wchar_t *legacy_subkey,
                                 kc_protector_persist_t *out,
                                 uint64_t now_unix);

/** Testable subkey-parameterized variants of kc_protector_load / kc_protector_save. */
void kc_protector_load_at(const wchar_t *subkey, kc_protector_persist_t *out, uint64_t now_unix);
void kc_protector_save_at(const wchar_t *subkey, const kc_protector_persist_t *p);

bool kc_autostart_is_enabled(void);
bool kc_autostart_set(bool enable, uint16_t vid, uint16_t pid, int interface_num);
void kc_autostart_migrate_legacy_if_needed(uint16_t vid, uint16_t pid, int interface_num);

/** Testable subkey- and executable-parameterized variants of Windows startup registration. */
bool kc_autostart_is_enabled_at(const wchar_t *run_subkey,
                                const wchar_t *approved_subkey,
                                const wchar_t *exe_path);
bool kc_autostart_set_at(const wchar_t *run_subkey,
                         const wchar_t *approved_subkey,
                         const wchar_t *exe_path,
                         bool enable,
                         uint16_t vid,
                         uint16_t pid,
                         int interface_num);
void kc_autostart_migrate_at(const wchar_t *run_subkey,
                             const wchar_t *approved_subkey,
                             const wchar_t *exe_path,
                             uint16_t vid,
                             uint16_t pid,
                             int interface_num);

/** What reading a local file found. */
typedef enum kc_file_state {
    KC_FILE_OK = 0,
    KC_FILE_MISSING,
    KC_FILE_BUSY, /* It exists, but another program holds it or it may not be read. */
    KC_FILE_BAD   /* It exists, but it is empty, too large or not in the expected format. */
} kc_file_state_t;

/** Read a whole file into a new buffer with a zero byte after it. Waits a moment for a file that is briefly locked. */
kc_file_state_t kc_read_file_w(const wchar_t *path, size_t max_bytes, char **out_buf, size_t *out_len);

/** Write UTF-8 payload atomically using a temporary file and Write-Through rename. */
bool kc_write_file_atomic_w(const wchar_t *path, const char *data, size_t len);

/** Look chosen in the configurator, shared with the tray so its menus and messages match. */
typedef struct kc_appearance {
    unsigned theme;  /* 0 follow Windows, 1 light, 2 dark */
    unsigned accent; /* 0 Tangerine, 1 Ocean, 2 Mint, 3 Iris */
} kc_appearance_t;
/** Fill out with the saved look, or with defaults when there is none. */
void kc_appearance_load_win(kc_appearance_t *out);
/** Save the look. Skips the write when nothing changed. */
bool kc_appearance_save_win(const kc_appearance_t *look);

/** Load/save shared M7 library, profile names & Assist app rules under %APPDATA%\KeychronMouseSuite\m7_config.json (with legacy migration). */
bool kc_m7_config_load_win(kc_m7_macro_library_t *out_lib);
/** Like kc_m7_config_load_win, but tells a new library (KC_FILE_MISSING) from one that could not be read. */
kc_file_state_t kc_m7_config_read_win(kc_m7_macro_library_t *out_lib);
/** Fails instead of writing over a library file this program has not been able to read. */
bool kc_m7_config_save_win(const kc_m7_macro_library_t *lib);

/** Load/record/clear battery discharge CSV ring buffer under %APPDATA%\KeychronMouseSuite\battery_history.csv. */
bool kc_batt_history_get_path_win(wchar_t *out_path, size_t cap, bool create_dir);
size_t kc_batt_history_load_win(kc_batt_sample_t *out_samples, size_t cap);
bool kc_batt_history_record_win(const kc_batt_sample_t *sample);
bool kc_batt_history_clear_win(void);

#endif /* KEYCHRON_SETTINGS_WIN_H */

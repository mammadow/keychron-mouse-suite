#ifndef KEYCHRON_AIM_RAWACCEL_WIN_H
#define KEYCHRON_AIM_RAWACCEL_WIN_H

#include "aim_calib.h"
#include "settings_win.h"

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct kc_ra_status {
    bool driver_installed;
    bool writer_found;
    wchar_t writer_path[MAX_PATH];
    kc_ra_live_info_t live;
} kc_ra_status_t;

void kc_ra_probe_driver_live(kc_ra_live_info_t *out);
void kc_ra_probe_status(const char *saved_writer_utf8, kc_ra_status_t *out);
size_t kc_ra_collect_keychron_devices(kc_ra_device_entry_t *out, size_t max_out);

bool kc_ra_save_settings_file(const wchar_t *path,
                              const kc_ra_profile_fields_t *cfg,
                              bool m7_only);
bool kc_ra_write_default_settings_file(const kc_ra_profile_fields_t *cfg,
                                       bool m7_only,
                                       wchar_t out_path[MAX_PATH]);
bool kc_ra_apply_via_writer(const wchar_t *writer_path,
                            const wchar_t *json_path,
                            wchar_t err[192]);

bool kc_aim_load_persist(kc_aim_persist_t *out);
/** Like kc_aim_load_persist, but tells "nothing saved yet" (KC_FILE_MISSING) from a file that could not be read. */
kc_file_state_t kc_aim_read_persist(kc_aim_persist_t *out);
/** Fails instead of writing over a file this program has not been able to read. */
bool kc_aim_save_persist(const kc_aim_persist_t *st);

#endif /* KEYCHRON_AIM_RAWACCEL_WIN_H */

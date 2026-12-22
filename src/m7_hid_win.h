#ifndef KEYCHRON_M7_HID_WIN_H
#define KEYCHRON_M7_HID_WIN_H

#include "hid_win.h"
#include "m7_protocol.h"

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct kc_m7_hid {
    kc_hid_device_info_t dev_info;
    bool connected;
    uint8_t work_mode; /* 0 = USB wired, 1 = 2.4GHz Ultra-Link */
    bool proto_detected;
    kc_mouse_proto_t proto;
    kc_m7_base_config_t cached_base;
    kc_m7_features_t cached_features;
    uint16_t target_vid;
    uint16_t target_pid;
    int target_interface;
    HANDLE io_event;
    HANDLE cancel_event;
    const wchar_t *required_serial;
    DWORD transaction_thread; /* GUI worker already holds the shared vendor mutex. */
} kc_m7_hid_t;

typedef struct kc_m7_full_state {
    bool online;
    kc_hid_link_t link;
    kc_mouse_proto_t proto;
    uint16_t paired_vid;
    uint16_t paired_pid;
    bool paired_connected;
    wchar_t usb_serial[128];
    char mouse_fw[24];
    char dongle_fw[24];
    kc_m7_device_info_t dev_info;
    kc_m7_features_t features;
    kc_m7_profile_snapshot_t snap;
    kc_m7_dyn_dpi_t dyn_dpi;
    kc_m7_scroll_guard_t scroll_guard;
    bool wireless_enhance;
    bool has_curve, has_scroll, has_enhance;
    bool has_indication;
    bool batt_indication;
    wchar_t last_error[192];
} kc_m7_full_state_t;

void kc_m7_hid_init(kc_m7_hid_t *dev, HANDLE cancel_event);
void kc_m7_hid_set_target(kc_m7_hid_t *dev, uint16_t vid, uint16_t pid, int interface_num);
void kc_m7_hid_close(kc_m7_hid_t *dev);

kc_hid_status_t kc_m7_hid_read_all(kc_m7_hid_t *dev, kc_m7_full_state_t *out);

kc_hid_status_t kc_m7_hid_set_profile(kc_m7_hid_t *dev, uint8_t prof_idx, uint8_t prof_count, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_set_dpi(kc_m7_hid_t *dev, const kc_m7_dpi_config_t *dpi, bool xy_mode, uint16_t fw_ver, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_set_polling(kc_m7_hid_t *dev, const kc_m7_polling_config_t *poll, bool separate_mode, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_set_sensor(kc_m7_hid_t *dev, const kc_m7_sensor_config_t *sensor, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_set_angle(kc_m7_hid_t *dev, bool enable, int8_t angle_deg, bool lod_level_support, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_set_debounce(kc_m7_hid_t *dev, uint8_t ms, int key_idx, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_set_sleep(kc_m7_hid_t *dev, uint8_t minutes, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_set_pair_keys(kc_m7_hid_t *dev, uint8_t mask, uint8_t hold_sec, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_set_key(kc_m7_hid_t *dev, const kc_m7_key_binding_t *binding, wchar_t err[192]);

kc_hid_status_t kc_m7_hid_set_dyn_dpi(kc_m7_hid_t *dev, const kc_m7_dyn_dpi_t *cfg, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_get_live_speed(kc_m7_hid_t *dev, uint16_t *out_speed_x10, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_set_scroll_guard(kc_m7_hid_t *dev, uint8_t profile, const kc_m7_scroll_guard_t *cfg, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_set_wireless_enhance(kc_m7_hid_t *dev, bool enabled, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_set_indication(kc_m7_hid_t *dev, bool enabled, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_read_macro(kc_m7_hid_t *dev, uint8_t btn_idx, kc_m7_macro_t *out_macro, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_write_macro(kc_m7_hid_t *dev, uint8_t btn_idx, const kc_m7_macro_t *macro, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_reset(kc_m7_hid_t *dev, bool factory_all, uint8_t prof_idx, uint8_t flags1, uint8_t flags2, wchar_t err[192]);
kc_hid_status_t kc_m7_hid_apply_snapshot(kc_m7_hid_t *dev,
                                         const kc_m7_profile_snapshot_t *snap,
                                         const kc_m7_features_t *feat,
                                         uint16_t fw_ver,
                                         wchar_t err[192]);

#endif /* KEYCHRON_M7_HID_WIN_H */

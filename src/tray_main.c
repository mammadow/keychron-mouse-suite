#include "aim_rawaccel_win.h"
#include "hid_win.h"
#include "icon_render.h"
#include "m7_hid_win.h"
#include "osd_win.h"
#include "popup_win.h"
#include "protocol.h"
#include "settings_win.h"
#include "updater_win.h"
#include "version.h"

#include <dbt.h>
#include <hidsdi.h>
#include <shellapi.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define WM_TRAY_CALLBACK           (WM_USER + 11)
#define WM_APP_POLL_RESULT         (WM_APP + 1)
#define WM_APP_UPDATE_CHECK_DONE   (WM_APP + 2)
#define WM_APP_UPDATE_INSTALL_DONE (WM_APP + 3)
#define WM_APP_REMOTE_REFRESH      (WM_APP + 4)
#define WM_APP_RELOAD_CONFIG       (WM_APP + 5)
#define WM_APP_ASSIST_FAIL         (WM_APP + 6)
#define WM_APP_OSD_NOTIFY          (WM_APP + 7)
#define WM_APP_IPC_ASSIST          (WM_APP + 8)
#define WM_APP_TRAY_SYNC           (WM_APP + 21)
#define WM_APP_SELECT_TAB          (WM_APP + 22)
#define WM_APP_OPEN_HISTORY        (WM_APP + 23)

#define IDI_APP_ICON          101U
#define TRAY_ICON_UID         1U
#define TIMER_RESUME_REFRESH  1U
#define TIMER_USB_REFRESH     2U
#define TIMER_INPUT_WAKE      3U
#define TIMER_TRAY_RETRY      4U
#define TIMER_ASSIST_SWITCH   5U

#define KC_RAW_CACHE_CAP      8U
#define KC_GUI_WND_CLASS      L"KeychronMouseGuiWnd"

#define IDM_STATUS            1001U
#define IDM_REFRESH           1002U
#define IDM_AUTOSTART         1003U
#define IDM_QUIT              1004U
#define IDM_COPY_DIAG         1006U
#define IDM_STATUS_EST        1007U
#define IDM_CHECK_UPDATES     1008U
#define IDM_CONFIGURE_MOUSE   1009U
#define IDM_STATUS_TELEM      1010U
#define IDM_RAWACCEL_STATUS   1011U

#define KC_WIDE2(x)           L##x
#define KC_WIDE(x)            KC_WIDE2(x)

#define IDM_POLL_5            1101U
#define IDM_POLL_15           1102U
#define IDM_POLL_30           1103U
#define IDM_POLL_60           1104U

#define IDM_ALERT_OFF         1201U
#define IDM_ALERT_10          1202U
#define IDM_ALERT_15          1203U
#define IDM_ALERT_20          1204U
#define IDM_ALERT_FULL        1205U

#define IDM_DEV_AUTO          1300U
#define KC_MENU_DEV_MAX       16U

#define IDM_PROT_INFO2        1402U
#define IDM_PROT_LONGEVITY    1410U
#define IDM_PROT_BALANCED     1411U
#define IDM_PROT_OFF          1412U
#define IDM_PROT_LAPTOP_GUARD 1413U
#define IDM_PROT_CAL_TOGGLE   1420U
#define IDM_PROT_CAL_SNOOZE   1421U
#define IDM_PROT_CAL_RESET    1422U
#define IDM_PROT_HISTORY      1423U

#define IDM_PROF_0            1500U /* 1500..1504 */
#define IDM_ASSIST_TOGGLE     1510U
#define IDM_ASSIST_MANAGE     1511U
#define IDM_OSD_TOGGLE        1512U
#define IDM_OSD_POS_BC        1513U
#define IDM_OSD_POS_TC        1514U
#define IDM_OSD_POS_TR        1515U
#define IDM_OSD_POS_BR        1516U
#define IDM_OSD_PREVIEW       1517U

#define KC_IPC_PIPE_NAME      L"\\\\.\\pipe\\KeychronMouseSuiteIPC"

#define KC_DISPLAY_WAKE_COOLDOWN_MS 60000ULL

/* GUID_CONSOLE_DISPLAY_STATE from winnt.h without requiring <initguid.h>. */
static const GUID KC_GUID_CONSOLE_DISPLAY_STATE = {
    0x6fe69556U, 0x704aU, 0x47a0U, {0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47}
};

typedef struct kc_raw_dev_entry {
    HANDLE hdevice;
    bool is_match;
} kc_raw_dev_entry_t;

typedef enum kc_upd_ui_state {
    KC_UPD_IDLE = 0,
    KC_UPD_CHECKING = 1,
    KC_UPD_INSTALLING = 2
} kc_upd_ui_state_t;

typedef enum kc_osd_announce_kind {
    KC_OSD_NONE = 0,
    KC_OSD_PROFILE,
    KC_OSD_DPI,
    KC_OSD_POLL
} kc_osd_announce_kind_t;

typedef struct kc_tray_app {
    HINSTANCE hinst;
    HWND hwnd;
    kc_gui_theme_t theme;
    COLORREF accent; /* Copy of theme.accent that worker threads may read. */
    HANDLE mutex;
    HDEVNOTIFY dev_notify;
    HPOWERNOTIFY power_notify;
    UINT wm_taskbar_created;

    HANDLE worker_thread;
    HANDLE wake_event;
    HANDLE stop_event;
    CRITICAL_SECTION state_lock;

    uint16_t target_vid;
    uint16_t target_pid;
    int target_interface;

    kc_tray_settings_t settings;
    kc_protector_persist_t prot_persist;
    kc_protector_runtime_t prot_rt;
    bool prot_dirty;
    bool has_sys_battery;
    bool on_laptop_battery;
    uint8_t laptop_pct;

    kc_hid_session_t hid_session;
    uint32_t session_epoch;
    kc_poll_state_t poll_state;
    kc_icon_cache_t icon_cache;

    bool tray_added;
    uint8_t tray_retry_count;
    bool refresh_in_flight;
    bool pending_refresh;
    bool cli_target_override;
    kc_hid_status_t last_status;
    SYSTEMTIME last_reading_time;
    bool has_reading_time;
    wchar_t device_product[128];

    char last_glyph[8];
    wchar_t last_tip[128];
    HICON last_hicon;
    int icon_size;
    int last_icon_size;
    bool light_taskbar;
    bool last_light_taskbar;
    kc_icon_tone_t last_tone;

    bool raw_watch_armed;
    kc_raw_dev_entry_t raw_cache[KC_RAW_CACHE_CAP];
    size_t raw_cache_count;
    size_t raw_cache_next_evict;

    int modal_depth;
    kc_upd_ui_state_t update_ui_state;
    HANDLE update_thread;

    char profile_names[KC_M7_MAX_PROFILES][KC_M7_PROFILE_NAME_CAP];
    bool config_loaded, config_unread; /* unread: the file could not be read, try again later */
    kc_m7_assist_config_t assist;
    HWINEVENTHOOK fg_hook;
    wchar_t pending_fg_exe[KC_M7_APP_EXE_CAP];
    char last_fg_exe[KC_M7_APP_EXE_CAP];
    int assist_last_target;
    ULONGLONG assist_switch_ms; /* when Auto-Switch last asked for a profile */
    int pending_profile_switch;
    bool pending_profile_is_manual;
    bool pending_profile_notify_gui;
    int pending_dpi_set;
    int pending_dpi_stage_set;
    int pending_rate_set;
    kc_osd_announce_kind_t pending_osd_kind;
    bool pending_gui_sync;

    kc_osd_t osd;
    kc_m7_scroll_enhance_t scroll_enhance;
    HHOOK scroll_hook;
    ULONGLONG last_scroll_ms;
    int8_t last_scroll_dir;
    bool scroll_guard_tripped;
    HANDLE monitor_thread;
    HANDLE monitor_rearm_event;
    HANDLE ipc_thread;
} kc_tray_app_t;

typedef struct kc_osd_msg {
    wchar_t title[96];
    wchar_t subtitle[128];
    COLORREF accent;
    COLORREF led_colors[KC_OSD_MAX_LEDS];
    uint8_t led_count;
    uint8_t stage_idx;
    uint8_t stage_count;
    COLORREF strip_colors[KC_OSD_MAX_STAGES];
    uint8_t strip_count;
    uint8_t strip_lit_mask;
    bool strip_pill_active;
} kc_osd_msg_t;

static COLORREF kc_rgb24_to_colorref(uint32_t rgb) {
    return RGB((rgb >> 16) & 0xFFU, (rgb >> 8) & 0xFFU, rgb & 0xFFU);
}

static kc_tray_app_t g_app;

static void kc_set_raw_mouse_watch(kc_tray_app_t *app, bool enable);

static void kc_parse_tray_args(kc_tray_app_t *app) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        return;
    }

    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--vid") == 0 && i + 1 < argc) {
            uint16_t v = 0U;
            if (kc_parse_u16_w(argv[++i], &v)) {
                app->target_vid = v;
                app->cli_target_override = true;
            }
        } else if (wcscmp(argv[i], L"--pid") == 0 && i + 1 < argc) {
            uint16_t p = 0U;
            if (kc_parse_u16_w(argv[++i], &p)) {
                app->target_pid = p;
                app->cli_target_override = true;
            }
        } else if (wcscmp(argv[i], L"--interface") == 0 && i + 1 < argc) {
            int iface = -1;
            if (kc_parse_int_range_w(argv[++i], 0, 255, &iface)) {
                app->target_interface = iface;
                app->cli_target_override = true;
            }
        }
    }
    LocalFree(argv);
}

static void kc_escape_menu_amp(const wchar_t *src, wchar_t *dst, size_t cap) {
    if (!dst || cap == 0U) return;
    if (!src) {
        dst[0] = L'\0';
        return;
    }
    size_t j = 0U;
    for (size_t i = 0U; src[i] != L'\0' && j + 1U < cap; ++i) {
        if (src[i] == L'&') {
            if (j + 2U >= cap) break;
            dst[j++] = L'&';
            dst[j++] = L'&';
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = L'\0';
}

static const wchar_t *kc_device_label(const kc_tray_app_t *app) {
    return (app->device_product[0] != L'\0' && wcscmp(app->device_product, L"?") != 0)
        ? app->device_product : L"Keychron mouse";
}

static uint64_t kc_unix_now_sec(void) {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER uli;
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    if (uli.QuadPart < 116444736000000000ULL) {
        return 0ULL;
    }
    return (uint64_t)((uli.QuadPart - 116444736000000000ULL) / 10000000ULL);
}

static void kc_refresh_host_power(kc_tray_app_t *app) {
    if (!app) {
        return;
    }
    SYSTEM_POWER_STATUS sps;
    if (!GetSystemPowerStatus(&sps)) {
        app->has_sys_battery = false;
        app->on_laptop_battery = false;
        app->laptop_pct = 100U;
        return;
    }
    bool no_batt = (sps.BatteryFlag == 255U) || ((sps.BatteryFlag & 128U) != 0U);
    app->has_sys_battery = !no_batt;
    app->on_laptop_battery = !no_batt && (sps.ACLineStatus == 0U);
    app->laptop_pct = (sps.BatteryLifePercent <= 100U) ? (uint8_t)sps.BatteryLifePercent : 100U;
}

static kc_icon_tone_t kc_visual_to_tone(kc_battery_visual_t vis) {
    switch (vis) {
        case KC_VIS_LOW:          return KC_TONE_LOW;
        case KC_VIS_CHARGING:     return KC_TONE_CHARGING;
        case KC_VIS_STALE:        return KC_TONE_STALE;
        case KC_VIS_CHARGE_SOON:  return KC_TONE_CHARGE_SOON;
        case KC_VIS_CHARGE_LIMIT: return KC_TONE_CHARGE_LIMIT;
        default:                  return KC_TONE_NORMAL;
    }
}

typedef enum kc_toast_kind {
    KC_TOAST_NONE = 0,
    KC_TOAST_CAL_COMPLETE,
    KC_TOAST_LOW,
    KC_TOAST_CHARGE_LIMIT,
    KC_TOAST_LAPTOP_GUARD,
    KC_TOAST_CHARGE_SOON,
    KC_TOAST_FULL,
    KC_TOAST_CAL_DUE
} kc_toast_kind_t;

static void kc_rollback_toast(kc_tray_app_t *app, kc_toast_kind_t toast) {
    switch (toast) {
        case KC_TOAST_CAL_COMPLETE:
            app->prot_rt.pending_cal_complete = true;
            break;
        case KC_TOAST_LOW:
            app->poll_state.low_battery_notified = false;
            break;
        case KC_TOAST_CHARGE_LIMIT:
            app->prot_rt.charge_limit_notified = false;
            break;
        case KC_TOAST_LAPTOP_GUARD:
            app->prot_rt.laptop_guard_notified = false;
            break;
        case KC_TOAST_CHARGE_SOON:
            app->prot_rt.charge_soon_notified = false;
            break;
        case KC_TOAST_FULL:
            app->poll_state.full_battery_notified = false;
            break;
        case KC_TOAST_CAL_DUE:
            app->prot_rt.cal_due_notified = false;
            break;
        default:
            break;
    }
}

static void kc_fill_toast_info(const kc_tray_app_t *app,
                               kc_toast_kind_t toast,
                               uint64_t now_unix,
                               NOTIFYICONDATAW *nid) {
    const wchar_t *name = kc_device_label(app);
    uint8_t min_p = 0U;
    uint8_t max_p = 100U;
    kc_protector_bounds(app->prot_persist.mode, &min_p, &max_p);

    if (toast == KC_TOAST_CAL_COMPLETE) {
        nid->dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
        wcsncpy(nid->szInfoTitle, L"Battery Calibration Complete", 63);
        if (app->prot_persist.mode != (uint8_t)KC_PROT_OFF) {
            _snwprintf(nid->szInfo, 255,
                       L"%ls reached 100%% and reset cycle counters. Unplug mouse (%u%% limit resumed).",
                       name, (unsigned)max_p);
        } else {
            _snwprintf(nid->szInfo, 255, L"%ls calibrated cleanly to 100%%.", name);
        }
    } else if (toast == KC_TOAST_LOW) {
        nid->dwInfoFlags = NIIF_WARNING | NIIF_RESPECT_QUIET_TIME;
        wcsncpy(nid->szInfoTitle, L"Keychron Mouse Battery Low", 63);
        _snwprintf(nid->szInfo, 255, L"%ls battery is at %u%%.",
                   name, (unsigned)app->poll_state.last_pct);
    } else if (toast == KC_TOAST_CHARGE_LIMIT) {
        nid->dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
        if (app->on_laptop_battery) {
            _snwprintf(nid->szInfoTitle, 63, L"Unplug Mouse (%u%% Limit)", (unsigned)max_p);
            _snwprintf(nid->szInfo, 255,
                       L"%ls reached %u%%. Unplug USB cable to extend mouse battery lifespan and save laptop battery.",
                       name, (unsigned)app->poll_state.last_pct);
        } else {
            _snwprintf(nid->szInfoTitle, 63, L"Recommended %u%% Limit Reached", (unsigned)max_p);
            _snwprintf(nid->szInfo, 255,
                       L"%ls is at %u%%. Unplug USB cable to maximize battery lifespan.",
                       name, (unsigned)app->poll_state.last_pct);
        }
    } else if (toast == KC_TOAST_LAPTOP_GUARD) {
        nid->dwInfoFlags = NIIF_WARNING | NIIF_RESPECT_QUIET_TIME;
        wcsncpy(nid->szInfoTitle, L"Laptop Battery Guard", 63);
        _snwprintf(nid->szInfo, 255,
                   L"Laptop battery is at %u%% while %ls is already %u%%. Consider unplugging mouse cable.",
                   (unsigned)app->laptop_pct, name, (unsigned)app->poll_state.last_pct);
    } else if (toast == KC_TOAST_CHARGE_SOON) {
        bool cal_due = kc_protector_is_cal_due(&app->prot_persist, now_unix, NULL, NULL);
        nid->dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
        wcsncpy(nid->szInfoTitle, L"Good Time to Charge Mouse", 63);
        if (cal_due) {
            _snwprintf(nid->szInfo, 255,
                       L"%ls is at %u%% (recommended >=%u%%). Periodic 100%% calibration is also due.",
                       name, (unsigned)app->poll_state.last_pct, (unsigned)min_p);
        } else {
            _snwprintf(nid->szInfo, 255,
                       L"%ls is at %u%% (recommended charge point <=%u%%).",
                       name, (unsigned)app->poll_state.last_pct, (unsigned)min_p);
        }
    } else if (toast == KC_TOAST_FULL) {
        nid->dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
        wcsncpy(nid->szInfoTitle, L"Keychron Mouse Charged", 63);
        _snwprintf(nid->szInfo, 255, L"%ls battery is fully charged (100%%).", name);
    } else if (toast == KC_TOAST_CAL_DUE) {
        uint32_t days = 0U, cyc_x10 = 0U;
        kc_protector_is_cal_due(&app->prot_persist, now_unix, &days, &cyc_x10);
        nid->dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
        wcsncpy(nid->szInfoTitle, L"Battery Calibration Recommended", 63);
        _snwprintf(nid->szInfo, 255,
                   L"%ls: %u.%u cycles / %u days since last 100%% calibration. In the tray menu, choose Battery protection, then Charge to 100%% next time.",
                   name, (unsigned)(cyc_x10 / 10U), (unsigned)(cyc_x10 % 10U), (unsigned)days);
    }
    nid->szInfoTitle[63] = L'\0';
    nid->szInfo[255] = L'\0';
}

static void kc_append_note(wchar_t *out, size_t cap, const wchar_t *note) {
    size_t used = wcslen(out);
    if (note[0] != L'\0' && used + 1U < cap) {
        _snwprintf(out + used, cap - used, L"%ls%ls", used > 0U ? L", " : L"", note);
        out[cap - 1U] = L'\0';
    }
}

/* Connection, charge state and reading time: "2.4 GHz, charging, 14:05". */
static void kc_status_detail(const kc_tray_app_t *app, wchar_t out[96]) {
    wchar_t at[24] = L"";
    out[0] = L'\0';
    if (app->has_reading_time) {
        _snwprintf(at, 24, L"%02u:%02u", (unsigned)app->last_reading_time.wHour,
                   (unsigned)app->last_reading_time.wMinute);
        at[23] = L'\0';
    }
    if (!app->poll_state.has_reading) {
        wcscpy(out, L"checking...");
        if (app->poll_state.consecutive_failures > 0U) {
            wcsncpy(out, kc_hid_status_text_w(app->last_status), 95);
            out[95] = L'\0';
        }
        return;
    }
    if (app->poll_state.consecutive_failures > 0U) {
        if (app->last_status == KC_HID_TIMEOUT) {
            _snwprintf(out, 96, at[0] != L'\0' ? L"asleep, last %ls" : L"asleep", at);
        } else {
            wcsncpy(out, kc_hid_status_text_w(app->last_status), 95);
        }
        out[95] = L'\0';
        return;
    }

    const kc_protector_persist_t *prot = &app->prot_persist;
    bool guarded = prot->mode != (uint8_t)KC_PROT_OFF;
    uint8_t min_p = 0U, max_p = 100U, pct = app->poll_state.last_pct;
    kc_protector_bounds(prot->mode, &min_p, &max_p);
    kc_append_note(out, 96, kc_hid_link_label_w(app->hid_session.active_link));
    if (app->poll_state.last_charging) {
        if (guarded && prot->calibrating) {
            kc_append_note(out, 96, L"calibrating to 100%");
        } else if (guarded && pct >= max_p) {
            kc_append_note(out, 96, app->on_laptop_battery ? L"unplug (laptop battery)" : L"unplug (limit reached)");
        } else {
            kc_append_note(out, 96, L"charging");
        }
    } else if (guarded && min_p > 0U && pct <= min_p &&
               !(app->settings.low_alert_pct > 0U && pct <= app->settings.low_alert_pct)) {
        kc_append_note(out, 96, L"charge soon");
    }
    kc_append_note(out, 96, at);
}

static void kc_format_status_line(const kc_tray_app_t *app, wchar_t out_line[128]) {
    wchar_t detail[96];
    kc_status_detail(app, detail);
    if (!app->poll_state.has_reading) {
        _snwprintf(out_line, 128, L"%ls: %ls", kc_device_label(app), detail);
    } else if (detail[0] != L'\0') {
        _snwprintf(out_line, 128, L"%ls: %u%% (%ls)", kc_device_label(app), (unsigned)app->poll_state.last_pct, detail);
    } else {
        _snwprintf(out_line, 128, L"%ls: %u%%", kc_device_label(app), (unsigned)app->poll_state.last_pct);
    }
    out_line[127] = L'\0';
}

static void kc_build_display_state(kc_tray_app_t *app,
                                   uint64_t now_unix,
                                   char out_glyph[8],
                                   wchar_t out_tip[128],
                                   kc_icon_tone_t *out_tone,
                                   kc_toast_kind_t *out_toast) {
    *out_tone = KC_TONE_NORMAL;
    *out_toast = KC_TOAST_NONE;

    if (app->poll_state.has_reading) {
        bool is_sleeping = (app->poll_state.consecutive_failures > 0U &&
                            app->last_status == KC_HID_TIMEOUT);
        bool err_glyph = !is_sleeping && kc_should_show_error_glyph(&app->poll_state);
        if (err_glyph) {
            strncpy(out_glyph, "!", 8);
        } else {
            snprintf(out_glyph, 8, "%u", (unsigned)app->poll_state.last_pct);
            kc_battery_visual_t vis = kc_compute_battery_visual(
                &app->poll_state, &app->prot_persist, app->settings.low_alert_pct);
            *out_tone = kc_visual_to_tone(vis);
        }

        if (app->poll_state.consecutive_failures == 0U) {
            bool cal_done = app->prot_rt.pending_cal_complete;
            if (cal_done) {
                app->prot_rt.pending_cal_complete = false;
                *out_toast = KC_TOAST_CAL_COMPLETE;
            }
            if (*out_toast == KC_TOAST_NONE &&
                kc_check_low_battery_alert(&app->poll_state, app->settings.low_alert_pct)) {
                *out_toast = KC_TOAST_LOW;
            }
            if (*out_toast == KC_TOAST_NONE &&
                kc_check_charge_limit_alert(&app->poll_state, &app->prot_persist, &app->prot_rt)) {
                *out_toast = KC_TOAST_CHARGE_LIMIT;
            }
            if (*out_toast == KC_TOAST_NONE &&
                kc_check_laptop_guard_alert(&app->poll_state, &app->prot_persist, &app->prot_rt,
                                            app->has_sys_battery, app->on_laptop_battery, app->laptop_pct)) {
                *out_toast = KC_TOAST_LAPTOP_GUARD;
            }
            if (*out_toast == KC_TOAST_NONE &&
                kc_check_charge_soon_alert(&app->poll_state, &app->prot_persist, &app->prot_rt,
                                           app->settings.low_alert_pct)) {
                *out_toast = KC_TOAST_CHARGE_SOON;
            }
            if (*out_toast == KC_TOAST_NONE && !cal_done &&
                kc_check_full_battery_alert(&app->poll_state, app->settings.notify_full)) {
                *out_toast = KC_TOAST_FULL;
            }
            if (*out_toast == KC_TOAST_NONE &&
                kc_check_cal_due_alert(&app->poll_state, &app->prot_persist, &app->prot_rt, now_unix)) {
                *out_toast = KC_TOAST_CAL_DUE;
            }
        }
    } else if (app->poll_state.consecutive_failures > 0U) {
        strncpy(out_glyph, "!", 8);
    } else {
        strncpy(out_glyph, "--", 8);
    }

    kc_format_status_line(app, out_tip);
    if (app->poll_state.has_reading &&
        app->poll_state.consecutive_failures == 0U &&
        app->hid_session.telemetry.valid) {
        size_t len = wcslen(out_tip);
        if (len + 16U < 127U) {
            const kc_mouse_telemetry_t *t = &app->hid_session.telemetry;
            if (t->polling_hz > 0U) {
                _snwprintf(out_tip + len, 128U - len, L"\nP%u \x00B7 %u DPI \x00B7 %u Hz",
                           (unsigned)t->profile_current + 1U,
                           (unsigned)t->dpi_value,
                           (unsigned)t->polling_hz);
            } else {
                _snwprintf(out_tip + len, 128U - len, L"\nP%u \x00B7 %u DPI",
                           (unsigned)t->profile_current + 1U,
                           (unsigned)t->dpi_value);
            }
            out_tip[127] = L'\0';
            if (t->fps20k) {
                len = wcslen(out_tip);
                if (len + 8U < 128U) {
                    wcsncat(out_tip, L" \x00B7 20K", 127U - len);
                }
            }
        }
    }
    out_tip[127] = L'\0';
    out_glyph[7] = '\0';
}

static void kc_sync_tray_icon(kc_tray_app_t *app, bool force_add) {
    char glyph[8];
    wchar_t tip[128];
    kc_icon_tone_t tone = KC_TONE_NORMAL;
    kc_toast_kind_t toast = KC_TOAST_NONE;
    uint64_t now_unix = kc_unix_now_sec();

    kc_refresh_host_power(app);
    kc_build_display_state(app, now_unix, glyph, tip, &tone, &toast);
    bool want_toast = (toast != KC_TOAST_NONE);

    HICON hicon = kc_icon_cache_get(
        &app->icon_cache, glyph, app->icon_size, app->light_taskbar, tone);
    if (!hicon) {
        app->last_hicon = NULL;
        kc_rollback_toast(app, toast);
        return;
    }

    bool icon_changed = (hicon != app->last_hicon) ||
                        (tone != app->last_tone) ||
                        (app->icon_size != app->last_icon_size) ||
                        (app->light_taskbar != app->last_light_taskbar) ||
                        (strcmp(glyph, app->last_glyph) != 0);
    bool tip_changed = (wcscmp(tip, app->last_tip) != 0);

    if (!force_add && app->tray_added && !icon_changed && !tip_changed && !want_toast) {
        return;
    }

    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = app->hwnd;
    nid.uID = TRAY_ICON_UID;
    nid.uCallbackMessage = WM_TRAY_CALLBACK;
    nid.hIcon = hicon;
    wcsncpy(nid.szTip, tip, 127);
    nid.szTip[127] = L'\0';

    if (want_toast) {
        kc_fill_toast_info(app, toast, now_unix, &nid);
    }

    if (force_add || !app->tray_added) {
        nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        if (want_toast) {
            nid.uFlags |= NIF_INFO;
        }
        if (Shell_NotifyIconW(NIM_ADD, &nid)) {
            app->tray_added = true;
            app->tray_retry_count = 0U;
            KillTimer(app->hwnd, TIMER_TRAY_RETRY);
        } else {
            kc_rollback_toast(app, toast);
            if (app->tray_retry_count < 15U) {
                app->tray_retry_count++;
                SetTimer(app->hwnd, TIMER_TRAY_RETRY, 2000U, NULL);
            }
            return;
        }
    } else {
        nid.uFlags = NIF_SHOWTIP;
        if (icon_changed) {
            nid.uFlags |= NIF_ICON;
        }
        if (tip_changed) {
            nid.uFlags |= NIF_TIP;
        }
        if (want_toast) {
            nid.uFlags |= NIF_INFO;
        }
        if (!Shell_NotifyIconW(NIM_MODIFY, &nid)) {
            /* Explorer restart or shell notification reset dropped our icon; re-register. */
            app->tray_added = false;
            nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
            if (want_toast) {
                nid.uFlags |= NIF_INFO;
            }
            if (Shell_NotifyIconW(NIM_ADD, &nid)) {
                app->tray_added = true;
                app->tray_retry_count = 0U;
                KillTimer(app->hwnd, TIMER_TRAY_RETRY);
            } else {
                kc_rollback_toast(app, toast);
                if (app->tray_retry_count < 15U) {
                    app->tray_retry_count++;
                    SetTimer(app->hwnd, TIMER_TRAY_RETRY, 2000U, NULL);
                }
                return;
            }
        }
    }

    app->last_hicon = hicon;
    app->last_tone = tone;
    app->last_icon_size = app->icon_size;
    app->last_light_taskbar = app->light_taskbar;
    strncpy(app->last_glyph, glyph, sizeof(app->last_glyph) - 1);
    app->last_glyph[sizeof(app->last_glyph) - 1] = '\0';
    wcsncpy(app->last_tip, tip, 127);
    app->last_tip[127] = L'\0';
}

static void kc_show_custom_balloon(kc_tray_app_t *app,
                                   DWORD info_flags,
                                   const wchar_t *title,
                                   const wchar_t *body) {
    if (!app || !app->hwnd) {
        return;
    }
    const char *fallback_glyph = app->last_glyph[0] ? app->last_glyph : "--";
    HICON hicon = kc_icon_cache_get(
        &app->icon_cache, fallback_glyph, app->icon_size, app->light_taskbar, app->last_tone);
    app->last_hicon = hicon;

    NOTIFYICONDATAW nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = app->hwnd;
    nid.uID = TRAY_ICON_UID;
    nid.uCallbackMessage = WM_TRAY_CALLBACK;
    nid.hIcon = hicon;
    wcsncpy(nid.szTip, app->last_tip[0] ? app->last_tip : L"Keychron Mouse Suite", 127);
    nid.szTip[127] = L'\0';
    nid.dwInfoFlags = info_flags | NIIF_RESPECT_QUIET_TIME;
    wcsncpy(nid.szInfoTitle, title ? title : L"Keychron Mouse Suite", 63);
    nid.szInfoTitle[63] = L'\0';
    wcsncpy(nid.szInfo, body ? body : L"", 255);
    nid.szInfo[255] = L'\0';

    if (app->tray_added) {
        nid.uFlags = NIF_INFO | NIF_SHOWTIP;
        if (Shell_NotifyIconW(NIM_MODIFY, &nid)) {
            return;
        }
        app->tray_added = false;
    }
    if (nid.hIcon) {
        nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP | NIF_INFO;
        if (Shell_NotifyIconW(NIM_ADD, &nid)) {
            app->tray_added = true;
        }
    }
}

static DWORD WINAPI kc_update_check_proc(LPVOID param) {
    kc_tray_app_t *app = (kc_tray_app_t *)param;
    kc_update_check_result_t res = kc_updater_check_latest(KC_APP_VERSION, app->stop_event);
    kc_update_check_result_t *heap_res =
        (kc_update_check_result_t *)calloc(1, sizeof(kc_update_check_result_t));
    if (!heap_res) {
        PostMessageW(app->hwnd, WM_APP_UPDATE_CHECK_DONE, 0, 0);
        return 0;
    }
    *heap_res = res;
    if (!PostMessageW(app->hwnd, WM_APP_UPDATE_CHECK_DONE, 0, (LPARAM)heap_res)) {
        free(heap_res);
    }
    return 0;
}

static DWORD WINAPI kc_update_install_proc(LPVOID param) {
    kc_release_info_t *rel_in = (kc_release_info_t *)param;
    kc_release_info_t rel = *rel_in;
    free(rel_in);

    kc_update_install_result_t res = kc_updater_prepare_install(&rel, g_app.stop_event);
    kc_update_install_result_t *heap_res =
        (kc_update_install_result_t *)calloc(1, sizeof(kc_update_install_result_t));
    if (!heap_res) {
        if (res.ok) {
            kc_updater_cleanup_dir(res.work_dir);
        }
        PostMessageW(g_app.hwnd, WM_APP_UPDATE_INSTALL_DONE, 0, 0);
        return 0;
    }
    *heap_res = res;
    if (!PostMessageW(g_app.hwnd, WM_APP_UPDATE_INSTALL_DONE, 0, (LPARAM)heap_res)) {
        if (heap_res->ok) {
            kc_updater_cleanup_dir(heap_res->work_dir);
        }
        free(heap_res);
    }
    return 0;
}

/* Use the look chosen in the configurator. Skipped while a menu or message still uses the brushes. */
static void kc_tray_refresh_theme(kc_tray_app_t *app) {
    if (app->modal_depth > 0) {
        return;
    }
    kc_appearance_t look;
    kc_appearance_load_win(&look);
    kc_theme_init(&app->theme, look.theme == 0U ? kc_theme_system_is_dark() : look.theme == 2U);
    kc_theme_apply_accent(&app->theme, look.accent);
    app->accent = app->theme.accent;
}

static void kc_show_update_msgbox(kc_tray_app_t *app,
                                  HWND hwnd,
                                  const wchar_t *text,
                                  const wchar_t *title,
                                  UINT flags) {
    kc_tray_refresh_theme(app);
    app->modal_depth++;
    SetForegroundWindow(hwnd);
    kc_pop_message(hwnd, text, title, flags);
    if (app->modal_depth > 0) {
        app->modal_depth--;
    }
}

static void kc_start_update_check(kc_tray_app_t *app) {
    if (!app || app->update_ui_state != KC_UPD_IDLE) {
        return;
    }
    if (app->update_thread) {
        CloseHandle(app->update_thread);
        app->update_thread = NULL;
    }
    app->update_ui_state = KC_UPD_CHECKING;
    HANDLE th = CreateThread(NULL, 0, kc_update_check_proc, app, 0, NULL);
    if (!th) {
        app->update_ui_state = KC_UPD_IDLE;
        kc_show_update_msgbox(app, app->hwnd,
                              L"Could not start update background worker.",
                              L"Could not check for updates",
                              MB_OK | MB_ICONWARNING);
        return;
    }
    app->update_thread = th;
}

static void kc_launch_mouse_gui(kc_tray_app_t *app, const wchar_t *extra_args) {
    wchar_t exe_dir[MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL, exe_dir, MAX_PATH);
    if (len == 0U || len >= MAX_PATH) {
        kc_show_update_msgbox(app, app->hwnd,
                              L"Could not locate tray executable directory.",
                              L"Configurator not started", MB_OK | MB_ICONERROR);
        return;
    }
    wchar_t *slash = wcsrchr(exe_dir, L'\\');
    if (!slash) {
        return;
    }
    *slash = L'\0';

    wchar_t gui_exe[MAX_PATH];
    int gn = _snwprintf(gui_exe, MAX_PATH, L"%ls\\keychron-mouse-gui.exe", exe_dir);
    if (gn <= 0 || gn >= MAX_PATH) {
        return;
    }
    gui_exe[MAX_PATH - 1U] = L'\0';

    DWORD attrs = GetFileAttributesW(gui_exe);
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0U) {
        kc_show_update_msgbox(
            app, app->hwnd,
            L"Could not find keychron-mouse-gui.exe next to keychron-battery-tray.exe.",
            L"Configurator not found", MB_OK | MB_ICONWARNING);
        return;
    }

    wchar_t cmd[MAX_PATH + 64];
    int cn = 0;
    if (extra_args && extra_args[0] != L'\0') {
        cn = _snwprintf(cmd, MAX_PATH + 64, L"\"%ls\" %ls", gui_exe, extra_args);
    } else {
        cn = _snwprintf(cmd, MAX_PATH + 64, L"\"%ls\"", gui_exe);
    }
    if (cn <= 0 || cn >= MAX_PATH + 64) {
        return;
    }
    cmd[MAX_PATH + 63U] = L'\0';

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    memset(&pi, 0, sizeof(pi));
    if (!CreateProcessW(gui_exe, cmd, NULL, NULL, FALSE, 0U, NULL, exe_dir, &si, &pi)) {
        kc_show_update_msgbox(
            app, app->hwnd,
            L"Failed to start keychron-mouse-gui.exe.",
            L"Configurator not started", MB_OK | MB_ICONERROR);
        return;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

static VOID CALLBACK kc_fg_event_proc(HWINEVENTHOOK hook,
                                       DWORD event,
                                       HWND hwnd,
                                       LONG id_object,
                                       LONG id_child,
                                       DWORD event_thread,
                                       DWORD event_time) {
    (void)hook;
    (void)id_child;
    (void)event_thread;
    (void)event_time;
    if (event != EVENT_SYSTEM_FOREGROUND || id_object != OBJID_WINDOW || !hwnd || !g_app.hwnd) {
        return;
    }
    DWORD pid = 0U;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0U || pid == GetCurrentProcessId()) {
        return;
    }
    HANDLE hproc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hproc) {
        return;
    }
    wchar_t full_path[MAX_PATH];
    DWORD plen = MAX_PATH;
    bool got = QueryFullProcessImageNameW(hproc, 0U, full_path, &plen) != FALSE;
    CloseHandle(hproc);
    if (!got || plen == 0U) {
        return;
    }
    full_path[MAX_PATH - 1U] = L'\0';
    const wchar_t *base = wcsrchr(full_path, L'\\');
    const wchar_t *name = base ? (base + 1) : full_path;
    if (name[0] == L'\0') {
        return;
    }
    wcsncpy(g_app.pending_fg_exe, name, KC_M7_APP_EXE_CAP - 1U);
    g_app.pending_fg_exe[KC_M7_APP_EXE_CAP - 1U] = L'\0';
    SetTimer(g_app.hwnd, TIMER_ASSIST_SWITCH, 250U, NULL);
}

static void kc_tray_update_fg_hook(kc_tray_app_t *app) {
    if (!app) {
        return;
    }
    bool want = app->assist.enabled && app->hwnd != NULL &&
                WaitForSingleObject(app->stop_event, 0) != WAIT_OBJECT_0;
    if (want && !app->fg_hook) {
        app->fg_hook = SetWinEventHook(
            EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
            NULL, kc_fg_event_proc, 0U, 0U,
            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    } else if (!want && app->fg_hook) {
        UnhookWinEvent(app->fg_hook);
        app->fg_hook = NULL;
        if (app->hwnd) {
            KillTimer(app->hwnd, TIMER_ASSIST_SWITCH);
        }
    }
}

#define KC_SCROLL_EXTRA_MAGIC ((ULONG_PTR)0x4B435343U)

static LRESULT CALLBACK kc_scroll_ll_proc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && (wParam == WM_MOUSEWHEEL || wParam == WM_MOUSEHWHEEL)) {
        const MSLLHOOKSTRUCT *ms = (const MSLLHOOKSTRUCT *)lParam;
        if (ms && ms->dwExtraInfo != KC_SCROLL_EXTRA_MAGIC && (ms->flags & LLMHF_INJECTED) == 0U) {
            kc_m7_scroll_enhance_t cfg = g_app.scroll_enhance;
            int16_t delta = (int16_t)HIWORD(ms->mouseData);

            if (cfg.sw_scroll_guard && wParam == WM_MOUSEWHEEL && delta != 0) {
                ULONGLONG now = GetTickCount64();
                int8_t dir = (delta > 0) ? 1 : -1;
                uint16_t win_ms = (cfg.guard_window_ms >= 50U && cfg.guard_window_ms <= 2000U)
                    ? cfg.guard_window_ms : 500U;
                if (g_app.last_scroll_dir != 0 && dir != g_app.last_scroll_dir &&
                    (now - g_app.last_scroll_ms) <= (ULONGLONG)win_ms && !g_app.scroll_guard_tripped) {
                    g_app.scroll_guard_tripped = true;
                    return 1;
                }
                g_app.scroll_guard_tripped = false;
                g_app.last_scroll_dir = dir;
                g_app.last_scroll_ms = now;
            }

            if (cfg.enabled && delta != 0) {
                bool shift_down = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                bool want_hscroll = (wParam == WM_MOUSEHWHEEL) ||
                                    (cfg.shift_hscroll && shift_down && wParam == WM_MOUSEWHEEL);
                uint8_t sp = (cfg.speed_x10 >= 10U && cfg.speed_x10 <= 50U) ? cfg.speed_x10 : 10U;
                if (sp > 10U || (want_hscroll && wParam == WM_MOUSEWHEEL)) {
                    int32_t scaled = ((int32_t)delta * (int32_t)sp) / 10;
                    if (want_hscroll && wParam == WM_MOUSEWHEEL) {
                        scaled = -scaled;
                    }
                    INPUT inp;
                    memset(&inp, 0, sizeof(inp));
                    inp.type = INPUT_MOUSE;
                    inp.mi.dwFlags = want_hscroll ? MOUSEEVENTF_HWHEEL : MOUSEEVENTF_WHEEL;
                    inp.mi.mouseData = (DWORD)scaled;
                    inp.mi.dwExtraInfo = KC_SCROLL_EXTRA_MAGIC;
                    SendInput(1U, &inp, sizeof(INPUT));
                    return 1;
                }
            }
        }
    }
    return CallNextHookEx(g_app.scroll_hook, nCode, wParam, lParam);
}

static void kc_tray_update_scroll_hook(kc_tray_app_t *app) {
    if (!app) {
        return;
    }
    bool want = (app->scroll_enhance.enabled || app->scroll_enhance.sw_scroll_guard) &&
                app->hwnd != NULL &&
                WaitForSingleObject(app->stop_event, 0) != WAIT_OBJECT_0;
    if (want && !app->scroll_hook) {
        app->last_scroll_dir = 0;
        app->last_scroll_ms = 0U;
        app->scroll_guard_tripped = false;
        app->scroll_hook = SetWindowsHookExW(WH_MOUSE_LL, kc_scroll_ll_proc, GetModuleHandleW(NULL), 0U);
    } else if (!want && app->scroll_hook) {
        UnhookWindowsHookEx(app->scroll_hook);
        app->scroll_hook = NULL;
        app->last_scroll_dir = 0;
        app->scroll_guard_tripped = false;
    }
}

static void kc_tray_reload_m7_config(kc_tray_app_t *app) {
    if (!app) {
        return;
    }
    kc_m7_macro_library_t *lib = (kc_m7_macro_library_t *)calloc(1U, sizeof(kc_m7_macro_library_t));
    if (!lib) {
        return;
    }
    kc_file_state_t state = kc_m7_config_read_win(lib);
    app->config_unread = state == KC_FILE_BUSY || state == KC_FILE_BAD;
    if (app->config_unread && app->config_loaded) {
        free(lib); /* Keep the names and rules in use instead of falling back to defaults. */
        return;
    }
    app->config_loaded = true;
    EnterCriticalSection(&app->state_lock);
    for (size_t i = 0U; i < KC_M7_MAX_PROFILES; ++i) {
        snprintf(app->profile_names[i], KC_M7_PROFILE_NAME_CAP, "%s", lib->profile_names[i]);
    }
    app->assist = lib->assist;
    app->scroll_enhance = lib->scroll_enhance;
    LeaveCriticalSection(&app->state_lock);
    free(lib);
    EnterCriticalSection(&app->state_lock);
    app->assist_last_target = -1;
    LeaveCriticalSection(&app->state_lock);
    app->last_fg_exe[0] = '\0';
    kc_tray_update_fg_hook(app);
    kc_tray_update_scroll_hook(app);
}

static void kc_tray_post_osd(kc_tray_app_t *app, const wchar_t *title, const wchar_t *subtitle, COLORREF accent, bool force);

static bool kc_tray_save_assist_enabled(kc_tray_app_t *app, bool enabled) {
    kc_m7_macro_library_t *lib = (kc_m7_macro_library_t *)calloc(1U, sizeof(kc_m7_macro_library_t));
    if (!lib) {
        return false;
    }
    /* The file also holds the macros and app rules, so save it only when all of it was read. */
    kc_file_state_t state = kc_m7_config_read_win(lib);
    lib->assist.enabled = enabled;
    if ((state != KC_FILE_OK && state != KC_FILE_MISSING) || !kc_m7_config_save_win(lib)) {
        free(lib);
        kc_tray_post_osd(app, L"Auto-Switch not changed", L"The settings file could not be read or saved.",
                         app->theme.warning, true);
        return false;
    }
    EnterCriticalSection(&app->state_lock);
    app->assist = lib->assist;
    LeaveCriticalSection(&app->state_lock);
    free(lib);

    EnterCriticalSection(&app->state_lock);
    app->assist_last_target = -1;
    LeaveCriticalSection(&app->state_lock);
    app->last_fg_exe[0] = '\0';
    kc_tray_update_fg_hook(app);

    HWND gui = FindWindowW(KC_GUI_WND_CLASS, NULL);
    if (gui) {
        PostMessageW(gui, WM_APP_TRAY_SYNC, 0, 0);
    }
    return true;
}

static void kc_tray_post_osd_ex(kc_tray_app_t *app,
                                  const wchar_t *title,
                                  const wchar_t *subtitle,
                                  COLORREF accent,
                                  const COLORREF *led_cols,
                                  uint8_t led_count,
                                  uint8_t stage_idx,
                                  uint8_t stage_count,
                                  bool force) {
    if (!app || !app->hwnd || !title || title[0] == L'\0') {
        return;
    }
    if (!force) {
        EnterCriticalSection(&app->state_lock);
        bool osd_en = app->settings.osd_enabled;
        LeaveCriticalSection(&app->state_lock);
        if (!osd_en) {
            return;
        }
    }
    kc_osd_msg_t *msg = (kc_osd_msg_t *)calloc(1U, sizeof(kc_osd_msg_t));
    if (!msg) {
        return;
    }
    wcsncpy(msg->title, title, 95U);
    msg->title[95U] = L'\0';
    if (subtitle && subtitle[0] != L'\0') {
        wcsncpy(msg->subtitle, subtitle, 127U);
        msg->subtitle[127U] = L'\0';
    }
    msg->accent = accent;
    if (led_cols && led_count > 0U) {
        uint8_t n = (led_count <= KC_OSD_MAX_LEDS) ? led_count : (uint8_t)KC_OSD_MAX_LEDS;
        msg->led_count = n;
        for (uint8_t i = 0U; i < n; ++i) {
            msg->led_colors[i] = led_cols[i];
        }
    }
    if (stage_count > 1U && stage_count <= KC_OSD_MAX_STAGES && stage_idx < stage_count) {
        msg->stage_idx = stage_idx;
        msg->stage_count = stage_count;
    }
    if (!PostMessageW(app->hwnd, WM_APP_OSD_NOTIFY, 0, (LPARAM)msg)) {
        free(msg);
    }
}

static void kc_tray_post_osd_strip(kc_tray_app_t *app,
                                     const wchar_t *title,
                                     const wchar_t *subtitle,
                                     const COLORREF *slot_cols,
                                     uint8_t slot_count,
                                     uint8_t lit_mask,
                                     bool elongate_lit,
                                     bool force) {
    if (!app || !app->hwnd || !title || title[0] == L'\0' || !slot_cols || slot_count == 0U) {
        return;
    }
    if (!force) {
        EnterCriticalSection(&app->state_lock);
        bool osd_en = app->settings.osd_enabled;
        LeaveCriticalSection(&app->state_lock);
        if (!osd_en) {
            return;
        }
    }
    kc_osd_msg_t *msg = (kc_osd_msg_t *)calloc(1U, sizeof(kc_osd_msg_t));
    if (!msg) {
        return;
    }
    wcsncpy(msg->title, title, 95U);
    msg->title[95U] = L'\0';
    if (subtitle && subtitle[0] != L'\0') {
        wcsncpy(msg->subtitle, subtitle, 127U);
        msg->subtitle[127U] = L'\0';
    }
    uint8_t n = (slot_count <= KC_OSD_MAX_STAGES) ? slot_count : (uint8_t)KC_OSD_MAX_STAGES;
    msg->strip_count = n;
    msg->strip_lit_mask = (uint8_t)(lit_mask & ((1U << (unsigned)n) - 1U));
    msg->strip_pill_active = elongate_lit;
    COLORREF first_lit = RGB(255, 107, 58);
    bool found_lit = false;
    for (uint8_t i = 0U; i < n; ++i) {
        msg->strip_colors[i] = slot_cols[i];
        if (!found_lit && ((msg->strip_lit_mask & (uint8_t)(1U << (unsigned)i)) != 0U)) {
            first_lit = slot_cols[i];
            found_lit = true;
        }
    }
    msg->accent = first_lit;
    if (!PostMessageW(app->hwnd, WM_APP_OSD_NOTIFY, 0, (LPARAM)msg)) {
        free(msg);
    }
}

static void kc_tray_post_osd_leds(kc_tray_app_t *app,
                                    const wchar_t *title,
                                    const wchar_t *subtitle,
                                    COLORREF accent,
                                    const COLORREF *led_cols,
                                    uint8_t led_count,
                                    bool force) {
    kc_tray_post_osd_ex(app, title, subtitle, accent, led_cols, led_count, 0U, 0U, force);
}

static void kc_tray_post_osd(kc_tray_app_t *app,
                               const wchar_t *title,
                               const wchar_t *subtitle,
                               COLORREF accent,
                               bool force) {
    kc_tray_post_osd_ex(app, title, subtitle, accent, NULL, 0U, 0U, 0U, force);
}

static void kc_tray_post_osd_dpi(kc_tray_app_t *app,
                                   uint8_t dpi_stage,
                                   uint8_t dpi_stage_count,
                                   uint16_t dpi_val,
                                   uint8_t prof,
                                   uint32_t hz,
                                   bool force) {
    uint8_t sc = (dpi_stage_count >= 1U && dpi_stage_count <= KC_OSD_MAX_STAGES)
        ? dpi_stage_count : 1U;
    uint8_t idx = (dpi_stage < sc) ? dpi_stage : 0U;

    kc_m7_led_info_t led;
    kc_m7_dpi_stage_led(dpi_stage, &led);
    COLORREF slots[KC_OSD_MAX_STAGES];
    memset(slots, 0, sizeof(slots));
    slots[idx] = kc_rgb24_to_colorref(led.rgb[0]);

    wchar_t title[96];
    if (dpi_val > 0U) {
        _snwprintf(title, 96, L"%u DPI", (unsigned)dpi_val);
    } else {
        _snwprintf(title, 96, L"DPI Stage %u", (unsigned)dpi_stage + 1U);
    }
    title[95] = L'\0';

    wchar_t sub[128];
    if (hz > 0U) {
        _snwprintf(sub, 128, L"P%u \x00B7 %u Hz", (unsigned)prof + 1U, (unsigned)hz);
    } else {
        _snwprintf(sub, 128, L"P%u", (unsigned)prof + 1U);
    }
    sub[127] = L'\0';
    kc_tray_post_osd_strip(app, title, sub, slots, sc,
                           (uint8_t)(1U << (unsigned)idx), false, force);
}

static void kc_tray_post_osd_preview(kc_tray_app_t *app) {
    bool valid = false;
    uint8_t stg = 2U;
    uint8_t stg_cnt = 5U;
    uint16_t dpi = 1600U;
    uint8_t prof = 0U;
    uint32_t hz = 2000U;
    EnterCriticalSection(&app->state_lock);
    if (app->hid_session.telemetry.valid) {
        const kc_mouse_telemetry_t *t = &app->hid_session.telemetry;
        valid = true;
        stg = (t->dpi_stage < KC_M7_MAX_DPI_STAGES) ? t->dpi_stage : 0U;
        stg_cnt = (t->dpi_stage_count >= 1U && t->dpi_stage_count <= KC_M7_MAX_DPI_STAGES)
            ? t->dpi_stage_count : 5U;
        dpi = (t->dpi_value > 0U) ? t->dpi_value : 1600U;
        prof = (t->profile_current < KC_M7_MAX_PROFILES) ? t->profile_current : 0U;
        hz = (t->polling_hz > 0U) ? t->polling_hz : 2000U;
    }
    LeaveCriticalSection(&app->state_lock);
    (void)valid;
    kc_tray_post_osd_dpi(app, stg, stg_cnt, dpi, prof, hz, true);
}

static void kc_tray_post_osd_poll(kc_tray_app_t *app,
                                    uint32_t hz,
                                    uint16_t dpi_val,
                                    uint8_t prof,
                                    bool force) {
    COLORREF slots[3] = {
        RGB(255, 255, 255),
        RGB(0, 96, 255),
        RGB(255, 0, 0)
    };
    uint8_t lit_mask = 0x01U;
    switch (hz) {
        case 125U:  lit_mask = 0x01U; break;
        case 250U:  lit_mask = 0x01U; slots[0] = RGB(114, 180, 228); break;
        case 500U:  lit_mask = 0x02U; break;
        case 1000U: lit_mask = 0x04U; break;
        case 2000U: lit_mask = 0x03U; break;
        case 4000U: lit_mask = 0x05U; break;
        case 8000U: lit_mask = 0x07U; break;
        default:    lit_mask = 0x01U; break;
    }

    wchar_t title[96];
    if (hz > 0U) {
        _snwprintf(title, 96, L"%u Hz", (unsigned)hz);
    } else {
        _snwprintf(title, 96, L"Polling Rate");
    }
    title[95] = L'\0';

    wchar_t sub[128];
    if (dpi_val > 0U) {
        _snwprintf(sub, 128, L"P%u \x00B7 %u DPI", (unsigned)prof + 1U, (unsigned)dpi_val);
    } else {
        _snwprintf(sub, 128, L"P%u", (unsigned)prof + 1U);
    }
    sub[127] = L'\0';
    kc_tray_post_osd_strip(app, title, sub, slots, 3U, lit_mask, false, force);
}

static void kc_tray_post_osd_profile(kc_tray_app_t *app,
                                       uint8_t prof,
                                       const char pname[KC_M7_PROFILE_NAME_CAP],
                                       uint16_t dpi_val,
                                       uint32_t hz,
                                       uint8_t pct,
                                       bool has_pct,
                                       const wchar_t *prefix,
                                       bool force) {
    wchar_t pn_w[KC_M7_PROFILE_NAME_CAP] = L"";
    if (!pname || MultiByteToWideChar(CP_UTF8, 0, pname, -1, pn_w, KC_M7_PROFILE_NAME_CAP) <= 0 ||
        pn_w[0] == L'\0') {
        _snwprintf(pn_w, KC_M7_PROFILE_NAME_CAP, L"Profile %u", (unsigned)prof + 1U);
    }
    pn_w[KC_M7_PROFILE_NAME_CAP - 1U] = L'\0';

    wchar_t title[96];
    if (prefix && prefix[0] != L'\0') {
        _snwprintf(title, 96, L"%ls \x00B7 P%u %ls", prefix, (unsigned)prof + 1U, pn_w);
    } else {
        _snwprintf(title, 96, L"P%u \x00B7 %ls", (unsigned)prof + 1U, pn_w);
    }
    title[95] = L'\0';

    wchar_t sub[128] = L"";
    if (dpi_val > 0U && hz > 0U && has_pct) {
        _snwprintf(sub, 128, L"%u DPI \x00B7 %u Hz \x00B7 %u%%",
                   (unsigned)dpi_val, (unsigned)hz, (unsigned)pct);
    } else if (dpi_val > 0U && hz > 0U) {
        _snwprintf(sub, 128, L"%u DPI \x00B7 %u Hz", (unsigned)dpi_val, (unsigned)hz);
    } else if (has_pct) {
        _snwprintf(sub, 128, L"Battery %u%%", (unsigned)pct);
    }
    sub[127] = L'\0';
    kc_tray_post_osd(app, title, sub, app->accent, force);
}

/** Tell the user why a change they asked for did not reach the mouse, even with the banner turned off. */
static void kc_tray_post_failure(kc_tray_app_t *app, const wchar_t *title, kc_hid_status_t status, const wchar_t *detail) {
    if (status == KC_HID_CANCELLED) {
        return; /* The app is closing. */
    }
    const wchar_t *why = status == KC_HID_TIMEOUT     ? L"The mouse did not answer. Move it to wake it up."
                         : status == KC_HID_NOT_FOUND ? L"No mouse is connected."
                         : detail && detail[0]        ? detail
                                                      : kc_hid_status_text_w(status);
    kc_tray_post_osd(app, title, why, app->theme.warning, true);
}

static void kc_tray_queue_profile_switch(kc_tray_app_t *app, int target_prof, bool is_manual, bool notify_gui) {
    if (!app || target_prof < 0 || target_prof >= (int)KC_M7_MAX_PROFILES) {
        return;
    }
    EnterCriticalSection(&app->state_lock);
    app->pending_profile_switch = target_prof;
    app->pending_profile_is_manual = is_manual;
    app->pending_profile_notify_gui = notify_gui;
    app->pending_osd_kind = KC_OSD_PROFILE;
    SetEvent(app->wake_event);
    LeaveCriticalSection(&app->state_lock);
}

static void kc_request_refresh(kc_tray_app_t *app, bool reset_cache) {
    EnterCriticalSection(&app->state_lock);
    if (reset_cache) {
        kc_hid_session_invalidate(&app->hid_session);
        app->session_epoch++;
    }
    if (app->refresh_in_flight) {
        app->pending_refresh = true;
    } else {
        SetEvent(app->wake_event);
    }
    LeaveCriticalSection(&app->state_lock);
}

static DWORD WINAPI kc_worker_proc(LPVOID param) {
    kc_tray_app_t *app = (kc_tray_app_t *)param;
    HANDLE waits[2] = {app->stop_event, app->wake_event};
    kc_m7_hid_t m7_hid;
    kc_m7_hid_init(&m7_hid, app->stop_event);

    while (WaitForSingleObject(app->stop_event, 0) != WAIT_OBJECT_0) {
        EnterCriticalSection(&app->state_lock);
        ResetEvent(app->wake_event);
        int prof_req = app->pending_profile_switch;
        bool prof_manual = app->pending_profile_is_manual;
        bool prof_notify_gui = app->pending_profile_notify_gui;
        int dpi_req = app->pending_dpi_set;
        int dpi_stg_req = app->pending_dpi_stage_set;
        int rate_req = app->pending_rate_set;
        kc_osd_announce_kind_t osd_kind = app->pending_osd_kind;
        bool notify_gui_after = app->pending_gui_sync;
        app->pending_profile_switch = -1;
        app->pending_dpi_set = 0;
        app->pending_dpi_stage_set = -1;
        app->pending_rate_set = 0;
        app->pending_osd_kind = KC_OSD_NONE;
        app->pending_gui_sync = false;
        uint16_t p_vid = app->target_vid;
        uint16_t p_pid = app->target_pid;
        int p_iface = app->target_interface;
        uint8_t p_cnt = (app->hid_session.telemetry.valid &&
                         app->hid_session.telemetry.profile_count >= 1U &&
                         app->hid_session.telemetry.profile_count <= KC_M7_MAX_PROFILES)
            ? app->hid_session.telemetry.profile_count : KC_M7_MAX_PROFILES;
        LeaveCriticalSection(&app->state_lock);

        if (prof_req >= 0 && prof_req < (int)KC_M7_MAX_PROFILES) {
            kc_m7_hid_set_target(&m7_hid, p_vid, p_pid, p_iface);
            wchar_t perr[192] = L"";
            kc_hid_status_t pst = kc_m7_hid_set_profile(
                &m7_hid, (uint8_t)prof_req, p_cnt, perr);
            if (pst == KC_HID_CANCELLED) {
                break;
            }
            if (pst == KC_HID_OK) {
                if (WaitForSingleObject(app->stop_event, 60U) == WAIT_OBJECT_0) {
                    break;
                }
                if (prof_notify_gui) {
                    HWND gui = FindWindowW(KC_GUI_WND_CLASS, NULL);
                    if (gui) {
                        PostMessageW(gui, WM_APP_TRAY_SYNC, 0, 0);
                    }
                }
            } else {
                osd_kind = KC_OSD_NONE;
                PostMessageW(app->hwnd, WM_APP_ASSIST_FAIL, 0, 0);
                if (prof_manual) {
                    kc_tray_post_failure(app, L"Profile not changed", pst, perr);
                }
            }
        }

        if (dpi_req > 0 || dpi_stg_req >= 0 || rate_req > 0) {
            kc_m7_hid_set_target(&m7_hid, p_vid, p_pid, p_iface);
            kc_m7_full_state_t *fst = (kc_m7_full_state_t *)calloc(1U, sizeof(kc_m7_full_state_t));
            if (fst) {
                kc_hid_status_t wst = kc_m7_hid_read_all(&m7_hid, fst);
                if (wst != KC_HID_OK) {
                    kc_tray_post_failure(app, rate_req > 0 ? L"Polling rate not changed" : L"DPI not changed", wst, NULL);
                } else {
                    bool changed = false;
                    bool dpi_changed = false;
                    bool rate_changed = false;
                    wchar_t herr[192] = L"";
                    if (dpi_stg_req >= (int)fst->snap.base.dpi.stage_count) {
                        wchar_t why[64];
                        _snwprintf(why, 64, L"This profile has %u DPI stages.", (unsigned)fst->snap.base.dpi.stage_count);
                        why[63] = L'\0';
                        kc_tray_post_osd(app, L"DPI not changed", why, app->theme.warning, true);
                    } else if (dpi_stg_req >= 0) {
                        for (size_t w = 0U; w < 3U; ++w) {
                            fst->snap.base.dpi.active_stage[w] = (uint8_t)dpi_stg_req;
                            fst->snap.base.dpi.stage_y[w] = (uint8_t)dpi_stg_req;
                        }
                        wst = kc_m7_hid_set_dpi(&m7_hid, &fst->snap.base.dpi,
                                                fst->features.dpi_separate_support,
                                                fst->dev_info.version, herr);
                        if (wst == KC_HID_OK) {
                            changed = true;
                            dpi_changed = true;
                        } else {
                            kc_tray_post_failure(app, L"DPI not changed", wst, herr);
                        }
                    }
                    if (dpi_req >= 50 && dpi_req <= 30000) {
                        uint8_t wm = (m7_hid.work_mode < 3U) ? m7_hid.work_mode : 0U;
                        uint8_t stg = fst->snap.base.dpi.active_stage[wm];
                        if (stg >= fst->snap.base.dpi.stage_count) stg = 0U;
                        fst->snap.base.dpi.values[stg] = (uint16_t)dpi_req;
                        fst->snap.base.dpi.values_y[stg] = (uint16_t)dpi_req;
                        wst = kc_m7_hid_set_dpi(&m7_hid, &fst->snap.base.dpi,
                                                fst->features.dpi_separate_support,
                                                fst->dev_info.version, herr);
                        if (wst == KC_HID_OK) {
                            changed = true;
                            dpi_changed = true;
                        } else {
                            kc_tray_post_failure(app, L"DPI not changed", wst, herr);
                        }
                    }
                    if (rate_req > 0) {
                        uint8_t code = 0U;
                        if (kc_m7_polling_code_for_hz((uint32_t)rate_req, &code)) {
                            kc_m7_polling_config_t *pc = &fst->snap.base.polling;
                            bool sep = fst->features.report_rate_separate_support;
                            bool is_wl = (m7_hid.work_mode == 1U);
                            uint8_t *cnt_p = sep ? (is_wl ? &pc->wireless_count : &pc->wired_count) : &pc->stage_count;
                            uint8_t *act_p = sep ? (is_wl ? &pc->wireless_active : &pc->wired_active) : &pc->active_stage[m7_hid.work_mode < 3U ? m7_hid.work_mode : 0U];
                            uint8_t *codes = sep ? (is_wl ? pc->wireless_codes : pc->wired_codes) : pc->stage_codes;
                            int found = -1;
                            for (uint8_t k = 0U; k < *cnt_p && k < KC_M7_MAX_POLL_STAGES; ++k) {
                                if (codes[k] == code) {
                                    found = (int)k;
                                    break;
                                }
                            }
                            if (found < 0) {
                                if (*cnt_p < KC_M7_MAX_POLL_STAGES) {
                                    found = (int)((*cnt_p)++);
                                } else {
                                    found = (*act_p < *cnt_p) ? (int)*act_p : 0;
                                }
                                codes[found] = code;
                            }
                            *act_p = (uint8_t)found;
                            if (!sep) {
                                for (size_t w = 0U; w < 3U; ++w) {
                                    pc->active_stage[w] = (uint8_t)found;
                                }
                            }
                            wst = kc_m7_hid_set_polling(&m7_hid, pc, sep, herr);
                            if (wst == KC_HID_OK) {
                                changed = true;
                                rate_changed = true;
                            } else {
                                kc_tray_post_failure(app, L"Polling rate not changed", wst, herr);
                            }
                        }
                    }
                    if (changed) {
                        if (rate_changed && !dpi_changed) {
                            osd_kind = KC_OSD_POLL;
                        } else if (dpi_changed) {
                            osd_kind = KC_OSD_DPI;
                        }
                        notify_gui_after = true;
                    }
                }
                free(fst);
            }
        }

        EnterCriticalSection(&app->state_lock);
        app->refresh_in_flight = true;
        app->pending_refresh = false;
        uint32_t start_epoch = app->session_epoch;
        kc_hid_session_t local_session = app->hid_session;
        uint16_t vid = app->target_vid;
        uint16_t pid = app->target_pid;
        int iface = app->target_interface;
        bool in_backoff = (app->poll_state.consecutive_failures > 0U);
        LeaveCriticalSection(&app->state_lock);

        uint32_t retries = in_backoff ? 1U : 2U;
        uint32_t timeout_ms = in_backoff ? 1000U : 1500U;

        uint8_t pct = 0;
        bool charging = false;
        kc_hid_status_t st = kc_hid_query_battery(
            &local_session, vid, pid, iface, retries, timeout_ms,
            app->stop_event, false, NULL, &pct, &charging);

        if (st == KC_HID_CANCELLED) {
            break;
        }

        EnterCriticalSection(&app->state_lock);
        bool rearm_mon = false;
        if (app->session_epoch == start_epoch) {
            if (_wcsicmp(app->hid_session.cached_path, local_session.cached_path) != 0 ||
                app->hid_session.active_link != local_session.active_link ||
                app->hid_session.active_proto != local_session.active_proto) {
                rearm_mon = true;
            }
            app->hid_session = local_session;
            if (local_session.has_info) {
                wcsncpy(app->device_product, local_session.cached_info.product, 127);
                app->device_product[127] = L'\0';
            }
        } else {
            kc_hid_session_invalidate(&app->hid_session);
            rearm_mon = true;
        }
        app->refresh_in_flight = false;
        bool rerun_now = app->pending_refresh || (app->pending_profile_switch >= 0) ||
                         (app->pending_dpi_set > 0) || (app->pending_dpi_stage_set >= 0) ||
                         (app->pending_rate_set > 0);
        app->pending_refresh = false;
        bool epoch_match = (app->session_epoch == start_epoch);
        uint8_t osd_prof = 0U;
        uint8_t osd_dpi_stage = 0U;
        uint8_t osd_dpi_stage_cnt = 0U;
        char osd_pname[KC_M7_PROFILE_NAME_CAP] = "";
        uint16_t osd_dpi = 0U;
        uint32_t osd_hz = 0U;
        kc_osd_announce_kind_t do_osd_kind = KC_OSD_NONE;
        kc_batt_sample_t hist_sample;
        memset(&hist_sample, 0, sizeof(hist_sample));
        bool do_hist = false;

        if (epoch_match) {
            app->last_status = st;
            if (st == KC_HID_OK) {
                uint64_t now_s = kc_unix_now_sec();
                GetLocalTime(&app->last_reading_time);
                app->has_reading_time = true;
                kc_poll_state_record_success(&app->poll_state, pct, charging, GetTickCount64());
                bool cal_completed = false;
                if (kc_protector_record_sample(
                        &app->prot_persist, &app->prot_rt, pct, charging, now_s,
                        &cal_completed)) {
                    app->prot_dirty = true;
                }
                if (cal_completed) {
                    app->poll_state.full_battery_notified = true;
                }
                hist_sample.unix_sec = now_s;
                hist_sample.pct = pct;
                hist_sample.charging = charging;
                hist_sample.polling_hz = local_session.telemetry.valid
                    ? (uint16_t)local_session.telemetry.polling_hz : 0U;
                hist_sample.fps20k = local_session.telemetry.valid && local_session.telemetry.fps20k;
                hist_sample.link = (uint8_t)local_session.active_link;
                do_hist = (now_s > 0ULL);

                if (osd_kind != KC_OSD_NONE && local_session.telemetry.valid) {
                    osd_prof = (local_session.telemetry.profile_current < KC_M7_MAX_PROFILES)
                        ? local_session.telemetry.profile_current : 0U;
                    osd_dpi_stage = (local_session.telemetry.dpi_stage < KC_M7_MAX_DPI_STAGES)
                        ? local_session.telemetry.dpi_stage : 0U;
                    osd_dpi_stage_cnt = (local_session.telemetry.dpi_stage_count <= KC_M7_MAX_DPI_STAGES)
                        ? local_session.telemetry.dpi_stage_count : 0U;
                    snprintf(osd_pname, sizeof(osd_pname), "%s", app->profile_names[osd_prof]);
                    osd_dpi = local_session.telemetry.dpi_value;
                    osd_hz = local_session.telemetry.polling_hz;
                    do_osd_kind = osd_kind;
                }
            } else {
                kc_poll_state_record_failure(&app->poll_state);
            }
        }
        uint32_t normal_ms = app->settings.poll_minutes * 60U * 1000U;
        uint32_t wait_ms = kc_next_wait_ms_for_wake(
            &app->poll_state, normal_ms, app->raw_watch_armed);
        LeaveCriticalSection(&app->state_lock);

        if (rearm_mon && app->monitor_rearm_event) {
            SetEvent(app->monitor_rearm_event);
        }
        if (do_hist) {
            (void)kc_batt_history_record_win(&hist_sample);
        }
        if (do_osd_kind == KC_OSD_DPI) {
            kc_tray_post_osd_dpi(app, osd_dpi_stage, osd_dpi_stage_cnt, osd_dpi, osd_prof, osd_hz, false);
        } else if (do_osd_kind == KC_OSD_POLL) {
            kc_tray_post_osd_poll(app, osd_hz, osd_dpi, osd_prof, false);
        } else if (do_osd_kind == KC_OSD_PROFILE) {
            kc_tray_post_osd_profile(app, osd_prof, osd_pname, osd_dpi, osd_hz, pct, true, NULL, false);
        }
        if (!prof_manual && prof_req >= 0 && prof_req < (int)KC_M7_MAX_PROFILES) {
            HWND gui = FindWindowW(KC_GUI_WND_CLASS, NULL);
            bool valid = epoch_match && st == KC_HID_OK && local_session.telemetry.valid;
            if (gui) PostMessageW(gui, WM_APP + 49, (WPARAM)prof_req,
                                  valid ? (LPARAM)local_session.telemetry.profile_current + 1 : 0);
        }
        if (notify_gui_after && st == KC_HID_OK) {
            HWND gui = FindWindowW(KC_GUI_WND_CLASS, NULL);
            if (gui) {
                PostMessageW(gui, WM_APP_TRAY_SYNC, 0, 0);
            }
        }

        if (epoch_match) {
            PostMessageW(app->hwnd, WM_APP_POLL_RESULT, (WPARAM)start_epoch, (LPARAM)st);
        }

        if (rerun_now) {
            continue;
        }
        DWORD wres = WaitForMultipleObjects(2, waits, FALSE, wait_ms);
        if (wres == WAIT_OBJECT_0) {
            break;
        }
    }
    kc_m7_hid_close(&m7_hid);
    return 0;
}

static DWORD WINAPI kc_monitor_proc(LPVOID param) {
    kc_tray_app_t *app = (kc_tray_app_t *)param;
    HANDLE io_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!io_ev) {
        return 1;
    }

    HANDLE hdev = INVALID_HANDLE_VALUE;
    wchar_t open_path[KC_HID_PATH_CAP] = L"";
    uint16_t in_len = KEYCHRON_REPORT_SIZE;
    kc_mouse_proto_t active_proto = KC_PROTO_8K;
    bool has_last_trig = false;
    uint8_t last_trig_dpi = 0U;
    uint8_t last_trig_poll = 0U;
    uint8_t last_trig_prof = 0U;
    ULONGLONG last_trig_ms = 0ULL;

    while (WaitForSingleObject(app->stop_event, 0) != WAIT_OBJECT_0) {
        EnterCriticalSection(&app->state_lock);
        wchar_t want_path[KC_HID_PATH_CAP] = L"";
        if (app->hid_session.has_info &&
            app->hid_session.active_link != KC_LINK_BLE &&
            app->hid_session.cached_path[0] != L'\0') {
            wcsncpy(want_path, app->hid_session.cached_path, KC_HID_PATH_CAP - 1U);
            want_path[KC_HID_PATH_CAP - 1U] = L'\0';
            in_len = kc_clamp_report_len(app->hid_session.cached_info.input_report_len);
            active_proto = app->hid_session.active_proto;
        }
        ResetEvent(app->monitor_rearm_event);
        LeaveCriticalSection(&app->state_lock);

        if (want_path[0] == L'\0') {
            if (hdev != INVALID_HANDLE_VALUE) {
                CloseHandle(hdev);
                hdev = INVALID_HANDLE_VALUE;
                open_path[0] = L'\0';
            }
            HANDLE w[2] = {app->stop_event, app->monitor_rearm_event};
            DWORD wr = WaitForMultipleObjects(2, w, FALSE, INFINITE);
            if (wr == WAIT_OBJECT_0) {
                break;
            }
            continue;
        }

        if (hdev != INVALID_HANDLE_VALUE && _wcsicmp(open_path, want_path) != 0) {
            CloseHandle(hdev);
            hdev = INVALID_HANDLE_VALUE;
            open_path[0] = L'\0';
        }

        if (hdev == INVALID_HANDLE_VALUE) {
            hdev = CreateFileW(want_path, GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE,
                               NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
            if (hdev == INVALID_HANDLE_VALUE) {
                HANDLE w[2] = {app->stop_event, app->monitor_rearm_event};
                if (WaitForMultipleObjects(2, w, FALSE, 3000U) == WAIT_OBJECT_0) {
                    break;
                }
                continue;
            }
            wcsncpy(open_path, want_path, KC_HID_PATH_CAP - 1U);
            open_path[KC_HID_PATH_CAP - 1U] = L'\0';
        }

        uint8_t rx[KC_HID_MAX_REPORT];
        memset(rx, 0, sizeof(rx));
        OVERLAPPED ov;
        memset(&ov, 0, sizeof(ov));
        ResetEvent(io_ev);
        ov.hEvent = io_ev;

        DWORD rd = 0U;
        BOOL ok = ReadFile(hdev, rx, (DWORD)in_len, &rd, &ov);
        if (!ok) {
            DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                HANDLE w[3] = {app->stop_event, app->monitor_rearm_event, io_ev};
                DWORD wr = WaitForMultipleObjects(3, w, FALSE, INFINITE);
                if (wr == WAIT_OBJECT_0) {
                    CancelIoEx(hdev, &ov);
                    GetOverlappedResult(hdev, &ov, &rd, TRUE);
                    break;
                }
                if (wr == WAIT_OBJECT_0 + 1U) {
                    CancelIoEx(hdev, &ov);
                    GetOverlappedResult(hdev, &ov, &rd, TRUE);
                    continue;
                }
                if (wr != WAIT_OBJECT_0 + 2U || !GetOverlappedResult(hdev, &ov, &rd, FALSE)) {
                    CloseHandle(hdev);
                    hdev = INVALID_HANDLE_VALUE;
                    open_path[0] = L'\0';
                    HANDLE w2[2] = {app->stop_event, app->monitor_rearm_event};
                    if (WaitForMultipleObjects(2, w2, FALSE, 2000U) == WAIT_OBJECT_0) {
                        break;
                    }
                    continue;
                }
            } else {
                CloseHandle(hdev);
                hdev = INVALID_HANDLE_VALUE;
                open_path[0] = L'\0';
                HANDLE w2[2] = {app->stop_event, app->monitor_rearm_event};
                if (WaitForMultipleObjects(2, w2, FALSE, 3000U) == WAIT_OBJECT_0) {
                    break;
                }
                continue;
            }
        }

        kc_monitor_event_t ev;
        if (rd > 0U && kc_parse_monitor_packet(rx, (size_t)rd, active_proto, &ev)) {
            ULONGLONG now_ms = GetTickCount64();
            EnterCriticalSection(&app->state_lock);
            if (app->hid_session.telemetry.valid) {
                const kc_mouse_telemetry_t *t = &app->hid_session.telemetry;
                bool prof_chg = ev.has_profile && (ev.profile_current != t->profile_current);
                bool dpi_chg = ev.has_base && (ev.dpi_stage != t->dpi_stage);
                bool poll_chg = ev.has_base && (ev.poll_stage != t->poll_stage);
                kc_osd_announce_kind_t kind = prof_chg ? KC_OSD_PROFILE
                    : (dpi_chg ? KC_OSD_DPI : (poll_chg ? KC_OSD_POLL : KC_OSD_NONE));
                if (kind != KC_OSD_NONE) {
                    uint8_t eff_dpi = ev.has_base ? ev.dpi_stage : t->dpi_stage;
                    uint8_t eff_poll = ev.has_base ? ev.poll_stage : t->poll_stage;
                    uint8_t eff_prof = ev.has_profile ? ev.profile_current : t->profile_current;
                    bool dup = has_last_trig &&
                               eff_dpi == last_trig_dpi &&
                               eff_poll == last_trig_poll &&
                               eff_prof == last_trig_prof &&
                               (now_ms - last_trig_ms < 400ULL);
                    if (!dup) {
                        has_last_trig = true;
                        last_trig_dpi = eff_dpi;
                        last_trig_poll = eff_poll;
                        last_trig_prof = eff_prof;
                        last_trig_ms = now_ms;
                        app->pending_osd_kind = kind;
                        app->pending_gui_sync = true;
                        app->pending_refresh = true;
                        if (!app->refresh_in_flight) {
                            SetEvent(app->wake_event);
                        }
                    }
                }
            }
            LeaveCriticalSection(&app->state_lock);
        }
    }

    if (hdev != INVALID_HANDLE_VALUE) {
        CloseHandle(hdev);
    }
    CloseHandle(io_ev);
    return 0;
}

static bool kc_ipc_create_user_acl(SECURITY_DESCRIPTOR *sd, PACL *out_dacl, PACL *out_sacl) {
    *out_dacl = NULL;
    *out_sacl = NULL;
    if (!InitializeSecurityDescriptor(sd, SECURITY_DESCRIPTOR_REVISION)) {
        return false;
    }
    HANDLE tok = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
        return false;
    }
    uint8_t tbuf[128];
    DWORD tsz = 0U;
    BOOL ok = GetTokenInformation(tok, TokenUser, tbuf, sizeof(tbuf), &tsz);
    CloseHandle(tok);
    if (!ok) {
        return false;
    }
    const TOKEN_USER *tu = (const TOKEN_USER *)tbuf;
    if (!tu->User.Sid || !IsValidSid(tu->User.Sid)) {
        return false;
    }
    DWORD dacl_sz = (DWORD)(sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) - sizeof(DWORD) + GetLengthSid(tu->User.Sid));
    PACL dacl = (PACL)LocalAlloc(LPTR, dacl_sz);
    if (!dacl) {
        return false;
    }
    if (!InitializeAcl(dacl, dacl_sz, ACL_REVISION) ||
        !AddAccessAllowedAce(dacl, ACL_REVISION, FILE_GENERIC_READ | FILE_GENERIC_WRITE, tu->User.Sid) ||
        !SetSecurityDescriptorDacl(sd, TRUE, dacl, FALSE)) {
        LocalFree(dacl);
        return false;
    }

    SID_IDENTIFIER_AUTHORITY ml_auth = { {0, 0, 0, 0, 0, 16} }; /* SECURITY_MANDATORY_LABEL_AUTHORITY */
    PSID med_sid = NULL;
    if (!AllocateAndInitializeSid(&ml_auth, 1, 0x00002000U /* SECURITY_MANDATORY_MEDIUM_RID */,
                                  0, 0, 0, 0, 0, 0, 0, &med_sid)) {
        LocalFree(dacl);
        return false;
    }
    DWORD sacl_sz = (DWORD)(sizeof(ACL) + sizeof(SYSTEM_MANDATORY_LABEL_ACE) - sizeof(DWORD) + GetLengthSid(med_sid));
    PACL sacl = (PACL)LocalAlloc(LPTR, sacl_sz);
    if (!sacl ||
        !InitializeAcl(sacl, sacl_sz, ACL_REVISION) ||
        !AddMandatoryAce(sacl, ACL_REVISION, 0, SYSTEM_MANDATORY_LABEL_NO_WRITE_UP, med_sid) ||
        !SetSecurityDescriptorSacl(sd, TRUE, sacl, FALSE)) {
        FreeSid(med_sid);
        if (sacl) LocalFree(sacl);
        LocalFree(dacl);
        return false;
    }
    FreeSid(med_sid);
    *out_dacl = dacl;
    *out_sacl = sacl;
    return true;
}

static void kc_ipc_handle_line(kc_tray_app_t *app, const char *req_line, char *resp, size_t resp_cap) {
    kc_ipc_cmd_t cmd;
    if (!kc_ipc_parse_command(req_line, &cmd)) {
        snprintf(resp, resp_cap, "{\"ok\":false,\"error\":\"invalid command\"}\n");
        return;
    }

    switch (cmd.kind) {
        case KC_IPC_STATUS: {
            bool online = false, chg = false, assist_en = false, osd_en = false, telem_v = false, fps20k = false;
            uint8_t pct = 0U, prof = 0U, dpi_stg = 0U;
            uint16_t dpi = 0U;
            uint32_t hz = 0U;
            kc_hid_link_t link = KC_LINK_UNKNOWN;
            kc_mouse_proto_t proto = KC_PROTO_8K;
            EnterCriticalSection(&app->state_lock);
            online = app->poll_state.has_reading && app->poll_state.consecutive_failures == 0U;
            pct = app->poll_state.last_pct;
            chg = app->poll_state.last_charging;
            link = app->hid_session.active_link;
            proto = app->hid_session.active_proto;
            assist_en = app->assist.enabled;
            osd_en = app->settings.osd_enabled;
            if (app->hid_session.telemetry.valid) {
                telem_v = true;
                prof = app->hid_session.telemetry.profile_current;
                dpi_stg = app->hid_session.telemetry.dpi_stage;
                dpi = app->hid_session.telemetry.dpi_value;
                hz = app->hid_session.telemetry.polling_hz;
                fps20k = app->hid_session.telemetry.fps20k;
            }
            LeaveCriticalSection(&app->state_lock);
            const char *dpi_led_s = "";
            const char *rate_led_s = "";
            if (telem_v) {
                kc_m7_led_info_t dled;
                kc_m7_dpi_stage_led(dpi_stg, &dled);
                dpi_led_s = dled.name ? dled.name : "";
                if (hz > 0U) {
                    kc_m7_led_info_t pled;
                    kc_m7_polling_led_for_hz(hz, &pled);
                    rate_led_s = pled.name ? pled.name : "";
                }
            }
            kc_ra_live_info_t ra_live;
            kc_ra_probe_driver_live(&ra_live);
            const char *ra_state_s = ra_live.driver_installed
                ? kc_ra_driver_state_name(ra_live.state)
                : "none";
            snprintf(resp, resp_cap,
                     "{\"ok\":true,\"online\":%s,\"battery\":%u,\"charging\":%s,\"link\":\"%s\","
                     "\"protocol\":\"%s\",\"profile\":%u,\"dpi\":%u,\"dpi_led\":\"%s\","
                     "\"rate\":%u,\"rate_led\":\"%s\",\"fps20k\":%s,\"assist\":%s,\"osd\":%s,"
                     "\"rawaccel\":\"%s\"}\n",
                     online ? "true" : "false", (unsigned)pct, chg ? "true" : "false",
                     kc_hid_link_label_a(link), kc_proto_name(proto),
                     telem_v ? (unsigned)prof + 1U : 0U, (unsigned)dpi, dpi_led_s,
                     (unsigned)hz, rate_led_s, fps20k ? "true" : "false",
                     assist_en ? "true" : "false", osd_en ? "true" : "false",
                     ra_state_s);
            break;
        }
        case KC_IPC_REFRESH:
            kc_request_refresh(app, false);
            snprintf(resp, resp_cap, "{\"ok\":true,\"queued\":\"refresh\"}\n");
            break;
        case KC_IPC_PROFILE:
            EnterCriticalSection(&app->state_lock);
            app->assist_last_target = cmd.int_arg - 1;
            LeaveCriticalSection(&app->state_lock);
            kc_tray_queue_profile_switch(app, cmd.int_arg - 1, true, true);
            snprintf(resp, resp_cap, "{\"ok\":true,\"profile\":%d}\n", cmd.int_arg);
            break;
        case KC_IPC_DPI:
            EnterCriticalSection(&app->state_lock);
            app->pending_dpi_set = cmd.int_arg;
            SetEvent(app->wake_event);
            LeaveCriticalSection(&app->state_lock);
            snprintf(resp, resp_cap, "{\"ok\":true,\"dpi\":%d}\n", cmd.int_arg);
            break;
        case KC_IPC_DPI_STAGE:
            EnterCriticalSection(&app->state_lock);
            app->pending_dpi_stage_set = cmd.int_arg - 1;
            SetEvent(app->wake_event);
            LeaveCriticalSection(&app->state_lock);
            snprintf(resp, resp_cap, "{\"ok\":true,\"dpi_stage\":%d}\n", cmd.int_arg);
            break;
        case KC_IPC_RATE:
            EnterCriticalSection(&app->state_lock);
            app->pending_rate_set = cmd.int_arg;
            SetEvent(app->wake_event);
            LeaveCriticalSection(&app->state_lock);
            snprintf(resp, resp_cap, "{\"ok\":true,\"rate\":%d}\n", cmd.int_arg);
            break;
        case KC_IPC_ASSIST:
            PostMessageW(app->hwnd, WM_APP_IPC_ASSIST, (WPARAM)cmd.int_arg, 0);
            snprintf(resp, resp_cap, "{\"ok\":true,\"assist\":%d}\n", cmd.int_arg);
            break;
        case KC_IPC_OSD: {
            wchar_t t_w[96] = L"";
            wchar_t s_w[128] = L"";
            MultiByteToWideChar(CP_UTF8, 0, cmd.text1, -1, t_w, 96);
            t_w[95] = L'\0';
            if (cmd.text2[0] != '\0') {
                MultiByteToWideChar(CP_UTF8, 0, cmd.text2, -1, s_w, 128);
                s_w[127] = L'\0';
            }
            COLORREF leds[KC_OSD_MAX_LEDS] = {0U, 0U, 0U};
            uint8_t nleds = (cmd.led_count <= KC_OSD_MAX_LEDS) ? cmd.led_count : (uint8_t)KC_OSD_MAX_LEDS;
            for (uint8_t i = 0U; i < nleds; ++i) {
                leds[i] = kc_rgb24_to_colorref(cmd.led_rgb[i]);
            }
            COLORREF acc = (nleds > 0U) ? leds[0] : app->accent;
            kc_tray_post_osd_leds(app, t_w, s_w, acc, leds, nleds, true);
            snprintf(resp, resp_cap, "{\"ok\":true}\n");
            break;
        }
        default:
            snprintf(resp, resp_cap, "{\"ok\":false,\"error\":\"unsupported command\"}\n");
            break;
    }
}

static DWORD WINAPI kc_ipc_proc(LPVOID param) {
    kc_tray_app_t *app = (kc_tray_app_t *)param;
    SECURITY_DESCRIPTOR sd;
    PACL dacl = NULL;
    PACL sacl = NULL;
    if (!kc_ipc_create_user_acl(&sd, &dacl, &sacl)) {
        return 1;
    }
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = &sd;
    sa.bInheritHandle = FALSE;

    HANDLE pipe = CreateNamedPipeW(
        KC_IPC_PIPE_NAME,
        PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        1U,
        1024U,
        512U,
        0U,
        &sa);
    LocalFree(dacl);
    LocalFree(sacl);
    if (pipe == INVALID_HANDLE_VALUE) {
        return 1;
    }

    HANDLE io_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!io_ev) {
        CloseHandle(pipe);
        return 1;
    }

    while (WaitForSingleObject(app->stop_event, 0) != WAIT_OBJECT_0) {
        OVERLAPPED ov;
        memset(&ov, 0, sizeof(ov));
        ResetEvent(io_ev);
        ov.hEvent = io_ev;

        BOOL connected = ConnectNamedPipe(pipe, &ov);
        if (!connected) {
            DWORD err = GetLastError();
            if (err == ERROR_IO_PENDING) {
                HANDLE w[2] = {app->stop_event, io_ev};
                DWORD wr = WaitForMultipleObjects(2, w, FALSE, INFINITE);
                if (wr != WAIT_OBJECT_0 + 1U) {
                    CancelIoEx(pipe, &ov);
                    DWORD dummy = 0U;
                    GetOverlappedResult(pipe, &ov, &dummy, TRUE);
                    break;
                }
                DWORD dummy = 0U;
                connected = GetOverlappedResult(pipe, &ov, &dummy, FALSE);
            } else if (err == ERROR_PIPE_CONNECTED) {
                connected = TRUE;
            }
        }
        if (!connected) {
            DisconnectNamedPipe(pipe);
            WaitForSingleObject(app->stop_event, 50U);
            continue;
        }

        char req[512];
        memset(req, 0, sizeof(req));
        size_t total_rd = 0U;
        bool rok = true;
        ULONGLONG deadline = GetTickCount64() + 2000ULL;
        while (total_rd < sizeof(req) - 1U) {
            ULONGLONG now = GetTickCount64();
            if (now >= deadline) {
                rok = false;
                break;
            }
            DWORD rem_ms = (DWORD)(deadline - now);
            OVERLAPPED rov;
            memset(&rov, 0, sizeof(rov));
            ResetEvent(io_ev);
            rov.hEvent = io_ev;
            DWORD rd = 0U;
            BOOL ok_chunk = ReadFile(pipe, req + total_rd, (DWORD)(sizeof(req) - 1U - total_rd), &rd, &rov);
            if (!ok_chunk && GetLastError() == ERROR_IO_PENDING) {
                HANDLE w[2] = {app->stop_event, io_ev};
                if (WaitForMultipleObjects(2, w, FALSE, rem_ms) == WAIT_OBJECT_0 + 1U) {
                    ok_chunk = GetOverlappedResult(pipe, &rov, &rd, FALSE);
                } else {
                    CancelIoEx(pipe, &rov);
                    GetOverlappedResult(pipe, &rov, &rd, TRUE);
                    ok_chunk = FALSE;
                }
            }
            if (!ok_chunk) {
                DWORD rerr = GetLastError();
                if (rerr == ERROR_BROKEN_PIPE && total_rd > 0U) {
                    break;
                }
                rok = false;
                break;
            }
            if (rd == 0U) {
                break;
            }
            total_rd += (size_t)rd;
            if (memchr(req, '\n', total_rd) != NULL) {
                break;
            }
        }
        if (rok && total_rd > 0U) {
            req[total_rd] = '\0';
            char resp[512];
            kc_ipc_handle_line(app, req, resp, sizeof(resp));
            DWORD rlen = (DWORD)strlen(resp);
            OVERLAPPED wov;
            memset(&wov, 0, sizeof(wov));
            ResetEvent(io_ev);
            wov.hEvent = io_ev;
            DWORD wr_bytes = 0U;
            if (!WriteFile(pipe, resp, rlen, &wr_bytes, &wov) &&
                GetLastError() == ERROR_IO_PENDING) {
                HANDLE w[2] = {app->stop_event, io_ev};
                if (WaitForMultipleObjects(2, w, FALSE, 1000U) == WAIT_OBJECT_0 + 1U) {
                    GetOverlappedResult(pipe, &wov, &wr_bytes, FALSE);
                } else {
                    CancelIoEx(pipe, &wov);
                    GetOverlappedResult(pipe, &wov, &wr_bytes, TRUE);
                }
            }
        }
        DisconnectNamedPipe(pipe);
    }

    CloseHandle(io_ev);
    CloseHandle(pipe);
    return 0;
}

static UINT kc_poll_menu_id(uint32_t poll_minutes) {
    switch (poll_minutes) {
        case 5U:  return IDM_POLL_5;
        case 15U: return IDM_POLL_15;
        case 60U: return IDM_POLL_60;
        default:  return IDM_POLL_30;
    }
}

static UINT kc_alert_menu_id(uint8_t low_pct) {
    switch (low_pct) {
        case 0U:  return IDM_ALERT_OFF;
        case 10U: return IDM_ALERT_10;
        case 20U: return IDM_ALERT_20;
        default:  return IDM_ALERT_15;
    }
}

typedef struct kc_menu_dev_entry {
    uint16_t pid;
    int interface_number;
} kc_menu_dev_entry_t;

static void kc_populate_device_submenu(kc_tray_app_t *app,
                                       HMENU dev_sub,
                                       kc_menu_dev_entry_t out_devs[KC_MENU_DEV_MAX],
                                       size_t *out_count) {
    *out_count = 0U;

    EnterCriticalSection(&app->state_lock);
    uint16_t vid = app->target_vid;
    uint16_t cur_pid = app->target_pid;
    int cur_iface = app->target_interface;
    bool cli_override = app->cli_target_override;
    bool has_cached = app->hid_session.has_info;
    uint16_t cached_pid = app->hid_session.cached_info.pid;
    int cached_iface = app->hid_session.cached_info.interface_number;
    wchar_t cached_name[128];
    wcsncpy(cached_name, app->device_product, 127);
    cached_name[127] = L'\0';
    LeaveCriticalSection(&app->state_lock);

    /* Labels are collected first: the checked row is only known once every device has been seen. */
    wchar_t labels[KC_MENU_DEV_MAX][200];

    kc_hid_device_info_t list[32];
    size_t found = kc_hid_list_devices(vid, list, sizeof(list) / sizeof(list[0]));
    size_t limit = found < (sizeof(list) / sizeof(list[0])) ? found : (sizeof(list) / sizeof(list[0]));

    UINT checked_id = IDM_DEV_AUTO;
    bool matched_cur = (cur_pid == 0U && cur_iface < 0);

    for (size_t i = 0; i < limit && *out_count < KC_MENU_DEV_MAX; ++i) {
        kc_hid_candidate_t cand = {
            .vid = list[i].vid,
            .pid = list[i].pid,
            .usage_page = list[i].usage_page,
            .usage = list[i].usage,
            .interface_number = list[i].interface_number,
        };
        if (kc_score_candidate(&cand, vid, 0U, -1) < 0) {
            continue;
        }

        bool dup = false;
        for (size_t j = 0; j < *out_count; ++j) {
            if (out_devs[j].pid == list[i].pid &&
                out_devs[j].interface_number == list[i].interface_number) {
                dup = true;
                break;
            }
        }
        if (dup) {
            continue;
        }

        const wchar_t *base_name = (list[i].product[0] != L'\0' && wcscmp(list[i].product, L"?") != 0)
            ? list[i].product
            : L"Keychron HID";
        if (has_cached && cached_name[0] != L'\0' &&
            list[i].pid == cached_pid && list[i].interface_number == cached_iface) {
            base_name = cached_name;
        }

        wchar_t raw_label[160];
        if (list[i].interface_number >= 0) {
            _snwprintf(raw_label, 160, L"%.80ls\t%04X \x00B7 MI_%02d",
                       base_name, (unsigned)list[i].pid, list[i].interface_number);
        } else {
            _snwprintf(raw_label, 160, L"%.80ls\t%04X", base_name, (unsigned)list[i].pid);
        }
        raw_label[159] = L'\0';
        kc_escape_menu_amp(raw_label, labels[*out_count], sizeof(labels[0]) / sizeof(labels[0][0]));

        UINT item_id = IDM_DEV_AUTO + 1U + (UINT)(*out_count);
        out_devs[*out_count].pid = list[i].pid;
        out_devs[*out_count].interface_number = list[i].interface_number;
        (*out_count)++;

        if ((cur_pid == 0U || list[i].pid == cur_pid) &&
            (cur_iface < 0 || list[i].interface_number == cur_iface) &&
            (cur_pid != 0U || cur_iface >= 0) &&
            !matched_cur) {
            checked_id = item_id;
            matched_cur = true;
        }
    }

    if (!matched_cur && (cur_pid != 0U || cur_iface >= 0) && *out_count < KC_MENU_DEV_MAX) {
        wchar_t *offline_label = labels[*out_count];
        if (cur_pid != 0U && cur_iface >= 0) {
            _snwprintf(offline_label, 160, L"Saved device %04X, MI_%02d\tOffline",
                       (unsigned)cur_pid, cur_iface);
        } else if (cur_pid != 0U) {
            _snwprintf(offline_label, 160, L"Saved device %04X\tOffline", (unsigned)cur_pid);
        } else {
            _snwprintf(offline_label, 160, L"Saved interface MI_%02d\tOffline", cur_iface);
        }
        offline_label[159] = L'\0';
        UINT item_id = IDM_DEV_AUTO + 1U + (UINT)(*out_count);
        out_devs[*out_count].pid = cur_pid;
        out_devs[*out_count].interface_number = cur_iface;
        (*out_count)++;
        checked_id = item_id;
    }

    unsigned state = KC_MENU_RADIO | (cli_override ? KC_MENU_GRAYED : 0U);
    kc_menu_item(dev_sub, IDM_DEV_AUTO, L"Detect automatically", KC_GLYPH_NONE,
                 state | (checked_id == IDM_DEV_AUTO ? KC_MENU_CHECKED : 0U));
    if (*out_count > 0U) {
        kc_menu_section(dev_sub, L"ALWAYS USE");
    }
    for (size_t i = 0U; i < *out_count; ++i) {
        UINT id = IDM_DEV_AUTO + 1U + (UINT)i;
        kc_menu_item(dev_sub, id, labels[i], KC_GLYPH_NONE, state | (checked_id == id ? KC_MENU_CHECKED : 0U));
    }
    if (cli_override) {
        kc_menu_line(dev_sub);
        kc_menu_section(dev_sub, L"Set by command-line options");
    }
}

static void kc_copy_diagnostics(kc_tray_app_t *app) {
    char prod_utf8[512] = "";
    char prod_esc[1024] = "";
    char status_utf8[256] = "";
    char status_esc[512] = "";
    char link_str[16] = "";

    EnterCriticalSection(&app->state_lock);
    wchar_t prod_w[128];
    wcsncpy(prod_w, kc_device_label(app), 127);
    prod_w[127] = L'\0';
    wchar_t status_w[128];
    wcsncpy(status_w, kc_hid_status_text_w(app->last_status), 127);
    status_w[127] = L'\0';
    uint16_t vid = app->hid_session.has_info ? app->hid_session.cached_info.vid : app->target_vid;
    uint16_t pid = app->hid_session.has_info ? app->hid_session.cached_info.pid : app->target_pid;
    int iface = app->hid_session.has_info ? app->hid_session.cached_info.interface_number : app->target_interface;
    uint16_t paired_pid = app->hid_session.paired_pid;
    kc_hid_link_t link = app->hid_session.active_link;
    bool has_reading = app->poll_state.has_reading;
    uint8_t pct = app->poll_state.last_pct;
    bool charging = app->poll_state.last_charging;
    uint32_t fails = app->poll_state.consecutive_failures;
    bool raw_armed = app->raw_watch_armed;
    uint32_t rate_x10 = 0U, hours_x10 = 0U;
    bool has_est = kc_estimate_drain(&app->poll_state, &rate_x10, &hours_x10);
    kc_protector_persist_t prot = app->prot_persist;
    kc_mouse_telemetry_t telem = app->hid_session.telemetry;
    bool assist_en = app->assist.enabled;
    uint8_t assist_rules = app->assist.rule_count;
    bool has_sys_batt = app->has_sys_battery;
    bool on_batt = app->on_laptop_battery;
    uint8_t lap_pct = app->laptop_pct;
    LeaveCriticalSection(&app->state_lock);

    uint64_t now_unix = kc_unix_now_sec();
    uint32_t cal_days = 0U, cal_cyc_x10 = 0U;
    bool cal_due = kc_protector_is_cal_due(&prot, now_unix, &cal_days, &cal_cyc_x10);

    if (WideCharToMultiByte(CP_UTF8, 0, prod_w, -1, prod_utf8, sizeof(prod_utf8), NULL, NULL) <= 0) {
        prod_utf8[0] = '\0';
    }
    if (WideCharToMultiByte(CP_UTF8, 0, status_w, -1, status_utf8, sizeof(status_utf8), NULL, NULL) <= 0) {
        status_utf8[0] = '\0';
    }
    kc_json_escape(prod_utf8, prod_esc, sizeof(prod_esc));
    kc_json_escape(status_utf8, status_esc, sizeof(status_esc));
    const char *link_a = kc_hid_link_label_a(link);
    snprintf(link_str, sizeof(link_str), "%s", link_a[0] ? link_a : "unknown");

    char paired_buf[40] = "";
    if (paired_pid != 0U) {
        snprintf(paired_buf, sizeof(paired_buf), ",\"paired_pid\":\"0x%04x\"", (unsigned)paired_pid);
    }
    char est_buf[80] = "";
    if (has_est) {
        snprintf(est_buf, sizeof(est_buf),
                 ",\"drain_pct_per_hr\":%u.%u,\"est_hours\":%u.%u",
                 (unsigned)(rate_x10 / 10U), (unsigned)(rate_x10 % 10U),
                 (unsigned)(hours_x10 / 10U), (unsigned)(hours_x10 % 10U));
    }
    const char *prot_mode_s = (prot.mode == (uint8_t)KC_PROT_OFF) ? "off" :
                              (prot.mode == (uint8_t)KC_PROT_BALANCED) ? "balanced" : "longevity";
    char host_buf[64] = "";
    if (has_sys_batt) {
        snprintf(host_buf, sizeof(host_buf),
                 ",\"laptop_on_battery\":%s,\"laptop_pct\":%u",
                 on_batt ? "true" : "false", (unsigned)lap_pct);
    }

    char telem_buf[96] = "";
    if (telem.valid) {
        snprintf(telem_buf, sizeof(telem_buf),
                 ",\"profile\":%u,\"dpi\":%u,\"polling_hz\":%u",
                 (unsigned)telem.profile_current + 1U,
                 (unsigned)telem.dpi_value,
                 (unsigned)telem.polling_hz);
    }

    kc_ra_live_info_t ra_live;
    kc_ra_probe_driver_live(&ra_live);
    char ra_buf[320];
    if (!ra_live.driver_installed) {
        snprintf(ra_buf, sizeof(ra_buf),
                 ",\"rawaccel\":{\"installed\":false,\"state\":\"not_installed\"}");
    } else {
        char ra_ver[32] = "";
        if (ra_live.has_version) {
            snprintf(ra_ver, sizeof(ra_ver), "%d.%d.%d",
                     (int)ra_live.ver_major, (int)ra_live.ver_minor, (int)ra_live.ver_patch);
        }
        const char *ra_scope = (!ra_live.live_read_ok || ra_live.profile_count == 0U) ? "none"
                             : (ra_live.state == KC_RA_DRV_BYPASSED_M7) ? "bypassed"
                             : (ra_live.m7_only_scope ? "m7_only"
                                : (ra_live.default_disabled ? "custom_devices" : "global"));
        snprintf(ra_buf, sizeof(ra_buf),
                 ",\"rawaccel\":{\"installed\":true,\"version\":\"%s\",\"state\":\"%s\","
                 "\"active_for_m7\":%s,\"rotation_deg\":%.2f,\"output_dpi\":%.1f,"
                 "\"accel\":\"%s\",\"scope\":\"%s\"}",
                 ra_ver,
                 kc_ra_driver_state_name(ra_live.state),
                 (ra_live.state == KC_RA_DRV_ACTIVE) ? "true" : "false",
                 ra_live.cfg.rotation_deg,
                 ra_live.cfg.output_dpi,
                 kc_ra_accel_mode_name(ra_live.accel_x_mode),
                 ra_scope);
    }

    char json[2560];
    int jn = snprintf(json, sizeof(json),
                      "{\"version\":\"%s\",\"vid\":\"0x%04x\",\"pid\":\"0x%04x\",\"interface\":%d,"
                      "\"link\":\"%s\",\"product\":\"%s\"%s,\"has_reading\":%s,\"battery\":%u,"
                      "\"charging\":%s,\"status\":\"%s\",\"failures\":%u,\"raw_wake_armed\":%s%s%s,"
                      "\"protector_mode\":\"%s\",\"calibrating\":%s,\"cycles\":%u.%u,"
                      "\"days_since_cal\":%u,\"cal_due\":%s,\"assist_enabled\":%s,\"assist_rules\":%u%s%s}",
                      KC_APP_VERSION, (unsigned)vid, (unsigned)pid, iface,
                      link_str, prod_esc, paired_buf,
                      has_reading ? "true" : "false", (unsigned)pct,
                      charging ? "true" : "false", status_esc, (unsigned)fails,
                      raw_armed ? "true" : "false", est_buf, telem_buf,
                      prot_mode_s, prot.calibrating ? "true" : "false",
                      (unsigned)(cal_cyc_x10 / 10U), (unsigned)(cal_cyc_x10 % 10U),
                      (unsigned)cal_days, cal_due ? "true" : "false",
                      assist_en ? "true" : "false", (unsigned)assist_rules, host_buf, ra_buf);
    if (jn <= 0 || (size_t)jn >= sizeof(json)) {
        return;
    }

    int wchars = MultiByteToWideChar(CP_UTF8, 0, json, -1, NULL, 0);
    if (wchars <= 0) {
        return;
    }
    HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)wchars * sizeof(wchar_t));
    if (!hmem) {
        return;
    }
    wchar_t *dst = (wchar_t *)GlobalLock(hmem);
    if (!dst) {
        GlobalFree(hmem);
        return;
    }
    MultiByteToWideChar(CP_UTF8, 0, json, -1, dst, wchars);
    GlobalUnlock(hmem);

    if (!OpenClipboard(app->hwnd)) {
        GlobalFree(hmem);
        return;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, hmem)) {
        CloseClipboard();
        GlobalFree(hmem);
        return;
    }
    CloseClipboard();
}

static void kc_add_protector_menu(HMENU menu, const kc_tray_app_t *app, const kc_protector_persist_t *prot,
                                  bool at_limit, uint64_t now_unix) {
    uint8_t min_p = 0U, max_p = 100U;
    kc_protector_bounds(prot->mode, &min_p, &max_p);
    uint32_t days = 0U, cyc_x10 = 0U;
    bool cal_due = kc_protector_is_cal_due(prot, now_unix, &days, &cyc_x10);
    bool off = prot->mode == (uint8_t)KC_PROT_OFF;

    wchar_t title[64], info[96];
    if (off) {
        wcscpy(title, L"Battery pro&tection\tOff");
    } else if (prot->calibrating) {
        wcscpy(title, L"Battery pro&tection\tCalibrating");
    } else if (at_limit) {
        wcscpy(title, L"Battery pro&tection\tUnplug now");
    } else if (cal_due) {
        wcscpy(title, L"Battery pro&tection\tCalibration due");
    } else {
        _snwprintf(title, 64, L"Battery pro&tection\t%u\x2013%u%%", (unsigned)min_p, (unsigned)max_p);
    }
    title[63] = L'\0';
    HMENU sub = kc_menu_sub(menu, title, KC_GLYPH_PROTECT);
    if (!sub) {
        return;
    }

    kc_menu_section(sub, L"KEEP THE CHARGE BETWEEN");
    static const struct {
        UINT id;
        uint8_t mode;
        const wchar_t *text;
    } modes[] = {{IDM_PROT_LONGEVITY, (uint8_t)KC_PROT_LONGEVITY, L"Longest battery life\t25\x2013" L"80%"},
                 {IDM_PROT_BALANCED, (uint8_t)KC_PROT_BALANCED, L"Balanced\t20\x2013" L"90%"},
                 {IDM_PROT_OFF, (uint8_t)KC_PROT_OFF, L"Off"}};
    for (size_t i = 0U; i < sizeof(modes) / sizeof(modes[0]); ++i) {
        kc_menu_item(sub, modes[i].id, modes[i].text, KC_GLYPH_NONE,
                     KC_MENU_RADIO | (prot->mode == modes[i].mode ? KC_MENU_CHECKED : 0U));
    }
    kc_menu_line(sub);
    wchar_t guard[80] = L"Warn when the laptop battery is low";
    if (app->has_sys_battery) {
        _snwprintf(guard, 80, L"Warn when the laptop battery is low\t%u%%", (unsigned)app->laptop_pct);
        guard[79] = L'\0';
    }
    kc_menu_item(sub, IDM_PROT_LAPTOP_GUARD, guard, KC_GLYPH_NONE,
                 (prot->laptop_guard ? KC_MENU_CHECKED : 0U) | (off ? KC_MENU_GRAYED : 0U));

    kc_menu_section(sub, L"CALIBRATION");
    _snwprintf(info, 96, L"%u.%u of %u cycles, %u of %u days", (unsigned)(cyc_x10 / 10U), (unsigned)(cyc_x10 % 10U),
               (unsigned)(KC_CAL_CYCLE_TARGET_PCT / 100U), (unsigned)days, (unsigned)KC_CAL_INTERVAL_DAYS);
    info[95] = L'\0';
    kc_menu_item(sub, IDM_PROT_INFO2, info, KC_GLYPH_NONE, KC_MENU_INFO);
    kc_menu_item(sub, IDM_PROT_CAL_TOGGLE,
                 prot->calibrating ? L"Charging to 100%\tClick to cancel" : L"Charge to 100% next time",
                 KC_GLYPH_NONE, (prot->calibrating ? KC_MENU_CHECKED : 0U) | (off ? KC_MENU_GRAYED : 0U));
    _snwprintf(info, 96, L"Remind me in %u days", (unsigned)KC_CAL_SNOOZE_DAYS);
    info[95] = L'\0';
    kc_menu_item(sub, IDM_PROT_CAL_SNOOZE, info, KC_GLYPH_NONE,
                 cal_due && !prot->calibrating ? 0U : KC_MENU_GRAYED);
    kc_menu_item(sub, IDM_PROT_CAL_RESET, L"Mark as calibrated", KC_GLYPH_NONE, 0U);
}

static void kc_profile_label(const char *name_u8, uint8_t slot, wchar_t *out, size_t cap) {
    wchar_t name[KC_M7_PROFILE_NAME_CAP] = L"";
    if (MultiByteToWideChar(CP_UTF8, 0, name_u8, -1, name, KC_M7_PROFILE_NAME_CAP) <= 0 || name[0] == L'\0') {
        _snwprintf(name, KC_M7_PROFILE_NAME_CAP, L"Profile %u", (unsigned)slot + 1U);
    }
    name[KC_M7_PROFILE_NAME_CAP - 1U] = L'\0';
    kc_escape_menu_amp(name, out, cap);
}

/* Describe the RawAccel driver. Returns false when it is not installed. */
static bool kc_rawaccel_label(wchar_t out[96]) {
    kc_ra_live_info_t live;
    kc_ra_probe_driver_live(&live);
    if (!live.driver_installed) {
        return false;
    }
    switch (live.state) {
        case KC_RA_DRV_ACTIVE:
            if (live.accel_x_mode != KC_RA_ACCEL_NOACCEL) {
                _snwprintf(out, 96, L"RawAccel\t%hs", kc_ra_accel_mode_name(live.accel_x_mode));
            } else {
                _snwprintf(out, 96, L"RawAccel\t%+.2f\u00B0", live.cfg.rotation_deg);
            }
            break;
        case KC_RA_DRV_EMPTY:         wcscpy(out, L"RawAccel\tNot applied"); break;
        case KC_RA_DRV_IDENTITY_1TO1: wcscpy(out, L"RawAccel\t1:1"); break;
        case KC_RA_DRV_BYPASSED_M7:   wcscpy(out, L"RawAccel\tSkips this mouse"); break;
        default:                      wcscpy(out, L"RawAccel\tInstalled"); break;
    }
    out[95] = L'\0';
    return true;
}

static void kc_show_context_menu(kc_tray_app_t *app) {
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }
    kc_tray_refresh_theme(app);

    wchar_t detail[96], device[200], est_line[96] = L"", text[200];
    char pnames[KC_M7_MAX_PROFILES][KC_M7_PROFILE_NAME_CAP];
    uint32_t rate_x10 = 0U, hours_x10 = 0U;

    EnterCriticalSection(&app->state_lock);
    kc_refresh_host_power(app);
    uint32_t poll_minutes = app->settings.poll_minutes;
    uint8_t low_pct = app->settings.low_alert_pct;
    bool notify_full = app->settings.notify_full;
    bool osd_en = app->settings.osd_enabled;
    uint8_t osd_pos = app->settings.osd_position;
    kc_mouse_telemetry_t telem = app->hid_session.telemetry;
    bool fresh = app->poll_state.has_reading && app->poll_state.consecutive_failures == 0U;
    bool has_telem = telem.valid && fresh;
    bool is_ble = app->hid_session.active_link == KC_LINK_BLE;
    memcpy(pnames, app->profile_names, sizeof(pnames));
    bool assist_en = app->assist.enabled;
    unsigned rule_count = (unsigned)app->assist.rule_count;
    kc_protector_persist_t prot = app->prot_persist;
    uint8_t min_p = 0U, max_p = 100U;
    kc_protector_bounds(prot.mode, &min_p, &max_p);
    bool at_limit = prot.mode != (uint8_t)KC_PROT_OFF && !prot.calibrating && fresh &&
                    app->poll_state.last_charging && app->poll_state.last_pct >= max_p;
    kc_status_detail(app, detail);
    detail[0] = (wchar_t)(uintptr_t)CharUpperW((LPWSTR)(uintptr_t)detail[0]);
    wchar_t name[128];
    wcsncpy(name, kc_device_label(app), 127);
    name[127] = L'\0';
    bool charging = app->poll_state.last_charging && fresh;
    if (app->poll_state.has_reading) {
        size_t used = wcslen(name);
        _snwprintf(name + used, 128U - used, L"\t%u%%", (unsigned)app->poll_state.last_pct);
        name[127] = L'\0';
    }
    if (kc_estimate_drain(&app->poll_state, &rate_x10, &hours_x10)) {
        if (hours_x10 >= 100U) {
            _snwprintf(est_line, 96, L"About %u h left\t%u.%u%%/h", (unsigned)((hours_x10 + 5U) / 10U),
                       (unsigned)(rate_x10 / 10U), (unsigned)(rate_x10 % 10U));
        } else {
            _snwprintf(est_line, 96, L"About %u.%u h left\t%u.%u%%/h", (unsigned)(hours_x10 / 10U),
                       (unsigned)(hours_x10 % 10U), (unsigned)(rate_x10 / 10U), (unsigned)(rate_x10 % 10U));
        }
        est_line[95] = L'\0';
    }
    LeaveCriticalSection(&app->state_lock);

    /* Status */
    kc_menu_section(menu, detail);
    kc_escape_menu_amp(name, device, sizeof(device) / sizeof(device[0]));
    kc_menu_item(menu, IDM_STATUS, device, charging ? KC_GLYPH_BOLT : KC_GLYPH_BATTERY, KC_MENU_INFO);
    uint8_t slots = has_telem && telem.profile_count >= 1U && telem.profile_count <= KC_M7_MAX_PROFILES
        ? telem.profile_count : KC_M7_MAX_PROFILES;
    uint8_t slot = has_telem && telem.profile_current < slots ? telem.profile_current : 0U;
    if (has_telem) {
        if (telem.polling_hz > 0U) {
            _snwprintf(text, 200, L"%u DPI\t%u Hz%ls", (unsigned)telem.dpi_value, (unsigned)telem.polling_hz,
                       telem.fps20k ? L" \x00B7 20K" : L"");
        } else {
            _snwprintf(text, 200, L"%u DPI%ls", (unsigned)telem.dpi_value, telem.fps20k ? L"\t20K" : L"");
        }
        text[199] = L'\0';
        kc_menu_item(menu, IDM_STATUS_TELEM, text, KC_GLYPH_SPEED, KC_MENU_INFO);
    }
    if (est_line[0] != L'\0') {
        kc_menu_item(menu, IDM_STATUS_EST, est_line, KC_GLYPH_CLOCK, KC_MENU_INFO);
    }
    kc_menu_line(menu);
    kc_menu_item(menu, IDM_CONFIGURE_MOUSE, L"&Open configurator", KC_GLYPH_SETTINGS, 0U);
    kc_menu_item(menu, IDM_REFRESH, L"&Refresh now", KC_GLYPH_REFRESH, 0U);

    /* Mouse */
    kc_menu_section(menu, L"MOUSE");
    wchar_t label[2U * KC_M7_PROFILE_NAME_CAP];
    if (has_telem) {
        kc_profile_label(pnames[slot], slot, label, sizeof(label) / sizeof(label[0]));
        _snwprintf(text, 200, L"&Profile\t%.24ls%ls", label, assist_en ? L" \x00B7 Auto" : L"");
    } else {
        _snwprintf(text, 200, L"&Profile%ls", assist_en ? L"\tAuto" : L"");
    }
    text[199] = L'\0';
    HMENU prof_sub = kc_menu_sub(menu, text, KC_GLYPH_MOUSE);
    if (prof_sub) {
        for (uint8_t i = 0U; i < slots; ++i) {
            kc_profile_label(pnames[i], i, label, sizeof(label) / sizeof(label[0]));
            _snwprintf(text, 200, L"%ls\tP%u", label, (unsigned)i + 1U);
            text[199] = L'\0';
            kc_menu_item(prof_sub, IDM_PROF_0 + i, text, KC_GLYPH_NONE,
                         KC_MENU_RADIO | (has_telem && !is_ble && i == slot ? KC_MENU_CHECKED : 0U) |
                             (is_ble ? KC_MENU_GRAYED : 0U));
        }
        if (is_ble) {
            kc_menu_section(prof_sub, L"Not available over Bluetooth");
        }
        kc_menu_line(prof_sub);
        _snwprintf(text, 200, rule_count == 1U ? L"Switch by app\t%u rule" : L"Switch by app\t%u rules", rule_count);
        text[199] = L'\0';
        kc_menu_item(prof_sub, IDM_ASSIST_TOGGLE, text, KC_GLYPH_NONE, assist_en ? KC_MENU_CHECKED : 0U);
        kc_menu_item(prof_sub, IDM_ASSIST_MANAGE, L"Edit rules...", KC_GLYPH_EDIT, 0U);
    }
    static const wchar_t *const positions[] = {L"Bottom center", L"Top center", L"Top right", L"Bottom right"};
    _snwprintf(text, 200, L"On-screen &banner\t%ls", osd_en ? positions[osd_pos <= 3U ? osd_pos : 0U] : L"Off");
    text[199] = L'\0';
    HMENU osd_sub = kc_menu_sub(menu, text, KC_GLYPH_VIEW);
    if (osd_sub) {
        kc_menu_item(osd_sub, IDM_OSD_TOGGLE, L"Show when settings change", KC_GLYPH_NONE, osd_en ? KC_MENU_CHECKED : 0U);
        kc_menu_section(osd_sub, L"POSITION");
        for (UINT i = 0U; i < 4U; ++i) {
            kc_menu_item(osd_sub, IDM_OSD_POS_BC + i, positions[i], KC_GLYPH_NONE,
                         KC_MENU_RADIO | ((osd_pos <= 3U ? osd_pos : 0U) == i ? KC_MENU_CHECKED : 0U));
        }
        kc_menu_line(osd_sub);
        kc_menu_item(osd_sub, IDM_OSD_PREVIEW, L"Preview", KC_GLYPH_VIEW, 0U);
    }
    kc_menu_dev_entry_t devs[KC_MENU_DEV_MAX];
    size_t dev_count = 0U;
    HMENU dev_sub = kc_menu_sub(menu, L"&Device", KC_GLYPH_DEVICES);
    if (dev_sub) {
        kc_populate_device_submenu(app, dev_sub, devs, &dev_count);
    }
    if (kc_rawaccel_label(text)) {
        kc_menu_item(menu, IDM_RAWACCEL_STATUS, text, KC_GLYPH_CURVE, 0U);
    }

    /* Battery */
    kc_menu_section(menu, L"BATTERY");
    kc_menu_item(menu, IDM_PROT_HISTORY, L"Battery &history...", KC_GLYPH_HISTORY, 0U);
    kc_add_protector_menu(menu, app, &prot, at_limit, kc_unix_now_sec());
    if (low_pct > 0U) {
        _snwprintf(text, 200, L"&Alerts\tBelow %u%%", (unsigned)low_pct);
    } else {
        _snwprintf(text, 200, L"&Alerts\t%ls", notify_full ? L"When full" : L"Off");
    }
    text[199] = L'\0';
    HMENU alert_sub = kc_menu_sub(menu, text, KC_GLYPH_BELL);
    if (alert_sub) {
        kc_menu_section(alert_sub, L"LOW BATTERY");
        static const struct {
            UINT id;
            const wchar_t *text;
        } levels[] = {{IDM_ALERT_OFF, L"Off"},
                      {IDM_ALERT_10, L"Below 10%"},
                      {IDM_ALERT_15, L"Below 15%"},
                      {IDM_ALERT_20, L"Below 20%"}};
        for (size_t i = 0U; i < sizeof(levels) / sizeof(levels[0]); ++i) {
            kc_menu_item(alert_sub, levels[i].id, levels[i].text, KC_GLYPH_NONE,
                         KC_MENU_RADIO | (kc_alert_menu_id(low_pct) == levels[i].id ? KC_MENU_CHECKED : 0U));
        }
        kc_menu_line(alert_sub);
        kc_menu_item(alert_sub, IDM_ALERT_FULL, L"Tell me when fully charged", KC_GLYPH_NONE,
                     notify_full ? KC_MENU_CHECKED : 0U);
    }
    _snwprintf(text, 200, L"&Check battery\tEvery %u min", (unsigned)poll_minutes);
    text[199] = L'\0';
    HMENU poll_sub = kc_menu_sub(menu, text, KC_GLYPH_CLOCK);
    if (poll_sub) {
        static const UINT mins[] = {5U, 15U, 30U, 60U};
        for (UINT i = 0U; i < 4U; ++i) {
            _snwprintf(text, 200, L"Every %u minutes", mins[i]);
            text[199] = L'\0';
            kc_menu_item(poll_sub, IDM_POLL_5 + i, text, KC_GLYPH_NONE,
                         KC_MENU_RADIO | (kc_poll_menu_id(poll_minutes) == IDM_POLL_5 + i ? KC_MENU_CHECKED : 0U));
        }
    }

    /* App */
    kc_menu_section(menu, L"KEYCHRON MOUSE SUITE " KC_WIDE(KC_APP_VERSION));
    kc_menu_item(menu, IDM_AUTOSTART, L"Start with &Windows", KC_GLYPH_POWER, kc_autostart_is_enabled() ? KC_MENU_CHECKED : 0U);
    if (app->update_ui_state == KC_UPD_IDLE) {
        kc_menu_item(menu, IDM_CHECK_UPDATES, L"Check for &updates", KC_GLYPH_DOWNLOAD, 0U);
    } else {
        kc_menu_item(menu, IDM_CHECK_UPDATES,
                     app->update_ui_state == KC_UPD_CHECKING ? L"Checking for updates..." : L"Downloading update...",
                     KC_GLYPH_DOWNLOAD, KC_MENU_GRAYED);
    }
    kc_menu_item(menu, IDM_COPY_DIAG, L"Copy dia&gnostics", KC_GLYPH_COPY, 0U);
    kc_menu_line(menu);
    kc_menu_item(menu, IDM_QUIT, L"&Quit", KC_GLYPH_EXIT, 0U);

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(app->hwnd);
    app->modal_depth++;
    UINT cmd = kc_menu_run(app->hwnd, menu, TPM_RIGHTALIGN | TPM_BOTTOMALIGN, pt.x, pt.y, NULL);
    if (app->modal_depth > 0) {
        app->modal_depth--;
    }
    PostMessageW(app->hwnd, WM_NULL, 0, 0);

    if (cmd >= IDM_DEV_AUTO && cmd <= IDM_DEV_AUTO + (UINT)dev_count) {
        if (!app->cli_target_override) {
            uint16_t new_pid = 0U;
            int new_iface = -1;
            if (cmd > IDM_DEV_AUTO) {
                size_t idx = (size_t)(cmd - IDM_DEV_AUTO - 1U);
                new_pid = devs[idx].pid;
                new_iface = devs[idx].interface_number;
            }
            EnterCriticalSection(&app->state_lock);
            app->target_pid = new_pid;
            app->target_interface = new_iface;
            app->settings.target_pid = new_pid;
            app->settings.target_interface = (int32_t)new_iface;
            kc_settings_save(&app->settings);
            app->device_product[0] = L'\0';
            app->has_reading_time = false;
            kc_poll_state_init(&app->poll_state);
            kc_protector_runtime_reset_session(&app->prot_rt);
            app->raw_cache_count = 0U;
            app->raw_cache_next_evict = 0U;
            kc_sync_tray_icon(app, false);
            LeaveCriticalSection(&app->state_lock);
            kc_set_raw_mouse_watch(app, false);
            if (kc_autostart_is_enabled()) {
                kc_autostart_set(true, app->target_vid,
                                 app->cli_target_override ? app->target_pid : 0U,
                                 app->cli_target_override ? app->target_interface : -1);
            }
            kc_request_refresh(app, true);
        }
        return;
    }

    if (cmd >= IDM_PROF_0 && cmd < IDM_PROF_0 + KC_M7_MAX_PROFILES) {
        int p = (int)(cmd - IDM_PROF_0);
        EnterCriticalSection(&app->state_lock);
        app->assist_last_target = p;
        LeaveCriticalSection(&app->state_lock);
        kc_tray_queue_profile_switch(app, p, true, true);
        return;
    }

    switch (cmd) {
        case IDM_ASSIST_TOGGLE:
            (void)kc_tray_save_assist_enabled(app, !app->assist.enabled);
            break;
        case IDM_ASSIST_MANAGE:
            kc_launch_mouse_gui(app, L"--tab assist");
            break;
        case IDM_OSD_TOGGLE: {
            EnterCriticalSection(&app->state_lock);
            app->settings.osd_enabled = !app->settings.osd_enabled;
            kc_tray_settings_t snap = app->settings;
            bool now_osd = snap.osd_enabled;
            LeaveCriticalSection(&app->state_lock);
            kc_settings_save(&snap);
            if (now_osd) {
                kc_tray_post_osd_preview(app);
            }
            break;
        }
        case IDM_OSD_POS_BC:
        case IDM_OSD_POS_TC:
        case IDM_OSD_POS_TR:
        case IDM_OSD_POS_BR: {
            uint8_t new_pos = (uint8_t)(cmd - IDM_OSD_POS_BC);
            EnterCriticalSection(&app->state_lock);
            app->settings.osd_position = new_pos;
            kc_tray_settings_t snap = app->settings;
            LeaveCriticalSection(&app->state_lock);
            kc_settings_save(&snap);
            kc_osd_set_position(&app->osd, (kc_osd_pos_t)new_pos);
            kc_tray_post_osd_preview(app);
            break;
        }
        case IDM_OSD_PREVIEW:
            kc_tray_post_osd_preview(app);
            break;
        case IDM_PROT_HISTORY:
            kc_launch_mouse_gui(app, L"--history");
            break;
        case IDM_PROT_LONGEVITY:
        case IDM_PROT_BALANCED:
        case IDM_PROT_OFF: {
            uint8_t new_mode = (cmd == IDM_PROT_OFF) ? (uint8_t)KC_PROT_OFF :
                               (cmd == IDM_PROT_BALANCED) ? (uint8_t)KC_PROT_BALANCED :
                               (uint8_t)KC_PROT_LONGEVITY;
            EnterCriticalSection(&app->state_lock);
            app->prot_persist.mode = new_mode;
            if (new_mode == (uint8_t)KC_PROT_OFF) {
                app->prot_persist.calibrating = false;
            }
            app->prot_rt.charge_soon_notified = false;
            app->prot_rt.charge_limit_notified = false;
            app->prot_dirty = false;
            kc_protector_save(&app->prot_persist);
            kc_sync_tray_icon(app, false);
            LeaveCriticalSection(&app->state_lock);
            break;
        }
        case IDM_PROT_LAPTOP_GUARD:
            EnterCriticalSection(&app->state_lock);
            app->prot_persist.laptop_guard = !app->prot_persist.laptop_guard;
            app->prot_rt.laptop_guard_notified = false;
            app->prot_dirty = false;
            kc_protector_save(&app->prot_persist);
            kc_sync_tray_icon(app, false);
            LeaveCriticalSection(&app->state_lock);
            break;
        case IDM_PROT_CAL_TOGGLE:
            EnterCriticalSection(&app->state_lock);
            kc_protector_set_calibrating(&app->prot_persist, &app->prot_rt,
                                         !app->prot_persist.calibrating);
            app->prot_dirty = false;
            kc_protector_save(&app->prot_persist);
            kc_sync_tray_icon(app, false);
            LeaveCriticalSection(&app->state_lock);
            break;
        case IDM_PROT_CAL_SNOOZE:
            EnterCriticalSection(&app->state_lock);
            kc_protector_snooze_calibration(&app->prot_persist, &app->prot_rt, kc_unix_now_sec());
            app->prot_dirty = false;
            kc_protector_save(&app->prot_persist);
            kc_sync_tray_icon(app, false);
            LeaveCriticalSection(&app->state_lock);
            break;
        case IDM_PROT_CAL_RESET:
            EnterCriticalSection(&app->state_lock);
            kc_protector_reset_calibration(&app->prot_persist, &app->prot_rt, kc_unix_now_sec());
            app->prot_dirty = false;
            kc_protector_save(&app->prot_persist);
            kc_sync_tray_icon(app, false);
            LeaveCriticalSection(&app->state_lock);
            break;
        case IDM_REFRESH:
            EnterCriticalSection(&app->state_lock);
            app->hid_session.next_fallback_probe_ms = 0ULL;
            LeaveCriticalSection(&app->state_lock);
            kc_request_refresh(app, false);
            break;
        case IDM_CONFIGURE_MOUSE:
            kc_launch_mouse_gui(app, NULL);
            break;
        case IDM_RAWACCEL_STATUS:
            kc_launch_mouse_gui(app, L"--tab aim");
            break;
        case IDM_COPY_DIAG:
            kc_copy_diagnostics(app);
            break;
        case IDM_CHECK_UPDATES:
            kc_start_update_check(app);
            break;
        case IDM_AUTOSTART:
            if (!kc_autostart_set(!kc_autostart_is_enabled(),
                                  app->target_vid,
                                  app->cli_target_override ? app->target_pid : 0U,
                                  app->cli_target_override ? app->target_interface : -1)) {
                kc_show_update_msgbox(app, app->hwnd,
                                      L"Windows did not accept the startup setting. Your organization or a security tool may block it.",
                                      L"Startup setting not changed", MB_OK | MB_ICONWARNING);
            }
            break;
        case IDM_POLL_5:
        case IDM_POLL_15:
        case IDM_POLL_30:
        case IDM_POLL_60: {
            uint32_t mins = (cmd == IDM_POLL_5) ? 5U :
                            (cmd == IDM_POLL_15) ? 15U :
                            (cmd == IDM_POLL_60) ? 60U : 30U;
            EnterCriticalSection(&app->state_lock);
            app->settings.poll_minutes = mins;
            kc_settings_save(&app->settings);
            LeaveCriticalSection(&app->state_lock);
            kc_request_refresh(app, false);
            break;
        }
        case IDM_ALERT_OFF:
        case IDM_ALERT_10:
        case IDM_ALERT_15:
        case IDM_ALERT_20: {
            uint8_t pct = (cmd == IDM_ALERT_OFF) ? 0U :
                          (cmd == IDM_ALERT_10) ? 10U :
                          (cmd == IDM_ALERT_20) ? 20U : 15U;
            EnterCriticalSection(&app->state_lock);
            app->settings.low_alert_pct = pct;
            app->poll_state.low_battery_notified = false;
            kc_settings_save(&app->settings);
            kc_sync_tray_icon(app, false);
            LeaveCriticalSection(&app->state_lock);
            break;
        }
        case IDM_ALERT_FULL:
            EnterCriticalSection(&app->state_lock);
            app->settings.notify_full = !app->settings.notify_full;
            app->poll_state.full_battery_notified = false;
            kc_settings_save(&app->settings);
            kc_sync_tray_icon(app, false);
            LeaveCriticalSection(&app->state_lock);
            break;
        case IDM_QUIT:
            DestroyWindow(app->hwnd);
            break;
        default:
            break;
    }
}

static bool kc_is_relevant_hid_event(const kc_tray_app_t *app, LPARAM lparam) {
    const DEV_BROADCAST_HDR *hdr = (const DEV_BROADCAST_HDR *)lparam;
    if (!hdr || hdr->dbch_devicetype != DBT_DEVTYP_DEVICEINTERFACE) {
        return false;
    }
    const DEV_BROADCAST_DEVICEINTERFACE_W *dbi =
        (const DEV_BROADCAST_DEVICEINTERFACE_W *)lparam;
    if (dbi->dbcc_size <= offsetof(DEV_BROADCAST_DEVICEINTERFACE_W, dbcc_name)) {
        return true;
    }
    return kc_path_might_match_vid_w(dbi->dbcc_name, app->target_vid);
}

static void kc_set_raw_mouse_watch(kc_tray_app_t *app, bool enable) {
    if (!app || !app->hwnd) {
        return;
    }
    EnterCriticalSection(&app->state_lock);
    bool already = (app->raw_watch_armed == enable);
    LeaveCriticalSection(&app->state_lock);
    if (already) {
        return;
    }

    RAWINPUTDEVICE rid;
    memset(&rid, 0, sizeof(rid));
    rid.usUsagePage = 0x01U; /* HID_USAGE_PAGE_GENERIC */
    rid.usUsage = 0x02U;     /* HID_USAGE_GENERIC_MOUSE */
    rid.dwFlags = enable ? RIDEV_INPUTSINK : RIDEV_REMOVE;
    rid.hwndTarget = enable ? app->hwnd : NULL;

    if (RegisterRawInputDevices(&rid, 1U, sizeof(rid))) {
        EnterCriticalSection(&app->state_lock);
        app->raw_watch_armed = enable;
        if (enable) {
            app->raw_cache_count = 0U;
            app->raw_cache_next_evict = 0U;
        }
        LeaveCriticalSection(&app->state_lock);
    }
}

static bool kc_raw_device_is_keychron(kc_tray_app_t *app, HANDLE hdev) {
    if (!hdev) {
        return false;
    }
    for (size_t i = 0; i < app->raw_cache_count; ++i) {
        if (app->raw_cache[i].hdevice == hdev) {
            return app->raw_cache[i].is_match;
        }
    }

    wchar_t dev_name[512];
    UINT chars = (UINT)(sizeof(dev_name) / sizeof(dev_name[0]));
    memset(dev_name, 0, sizeof(dev_name));
    bool matched = false;
    if (GetRawInputDeviceInfoW(hdev, RIDI_DEVICENAME, dev_name, &chars) != (UINT)-1) {
        matched = kc_raw_path_matches_target_w(dev_name, app->target_vid, app->target_pid);
    }

    if (app->raw_cache_count < KC_RAW_CACHE_CAP) {
        app->raw_cache[app->raw_cache_count].hdevice = hdev;
        app->raw_cache[app->raw_cache_count].is_match = matched;
        app->raw_cache_count++;
    } else {
        size_t slot = app->raw_cache_next_evict % KC_RAW_CACHE_CAP;
        app->raw_cache[slot].hdevice = hdev;
        app->raw_cache[slot].is_match = matched;
        app->raw_cache_next_evict = (slot + 1U) % KC_RAW_CACHE_CAP;
    }
    return matched;
}

static void kc_handle_raw_input(kc_tray_app_t *app, HRAWINPUT hraw) {
    if (!app->raw_watch_armed) {
        return;
    }
    RAWINPUTHEADER hdr;
    UINT sz = sizeof(hdr);
    if (GetRawInputData(hraw, RID_HEADER, &hdr, &sz, sizeof(hdr)) != sizeof(hdr)) {
        return;
    }
    if (hdr.dwType != RIM_TYPEMOUSE) {
        return;
    }
    if (kc_raw_device_is_keychron(app, hdr.hDevice)) {
        /* Disarm immediately so high-polling mice don't flood WM_INPUT once awake. */
        kc_set_raw_mouse_watch(app, false);
        SetTimer(app->hwnd, TIMER_INPUT_WAKE, 250U, NULL);
    }
}

static LRESULT CALLBACK kc_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    kc_tray_app_t *app = &g_app;
    LRESULT drawn = 0;
    if (kc_menu_message(msg, wparam, lparam, &drawn)) {
        return drawn;
    }

    if (msg != 0U && msg == app->wm_taskbar_created) {
        app->tray_added = false;
        EnterCriticalSection(&app->state_lock);
        app->icon_size = kc_query_tray_icon_size(hwnd);
        app->light_taskbar = kc_is_taskbar_light();
        kc_sync_tray_icon(app, true);
        LeaveCriticalSection(&app->state_lock);
        return 0;
    }

    switch (msg) {
        case WM_TRAY_CALLBACK:
            if (app->modal_depth > 0) {
                return 0;
            }
            if (lparam == WM_LBUTTONUP) {
                EnterCriticalSection(&app->state_lock);
                app->hid_session.next_fallback_probe_ms = 0ULL;
                LeaveCriticalSection(&app->state_lock);
                kc_request_refresh(app, false);
            } else if (lparam == WM_RBUTTONUP) {
                kc_show_context_menu(app);
            }
            return 0;

        case WM_APP_REMOTE_REFRESH:
            EnterCriticalSection(&app->state_lock);
            app->hid_session.next_fallback_probe_ms = 0ULL;
            LeaveCriticalSection(&app->state_lock);
            kc_request_refresh(app, false);
            return 0;

        case WM_APP + 46: {
            /* Expose only whether a foreground rule owns the active profile. */
            EnterCriticalSection(&app->state_lock);
            kc_m7_assist_config_t rules = app->assist;
            rules.restore_default = false;
            uint8_t slot = 0;
            bool matched = rules.enabled && kc_m7_assist_match_exe(&rules, app->last_fg_exe, &slot);
            LeaveCriticalSection(&app->state_lock);
            return matched ? (LRESULT)slot + 1 : 100;
        }
        case WM_APP_RELOAD_CONFIG:
            kc_tray_refresh_theme(app);
            kc_tray_reload_m7_config(app);
            kc_request_refresh(app, false);
            return 0;

        case WM_APP_ASSIST_FAIL:
            EnterCriticalSection(&app->state_lock);
            app->assist_last_target = -1;
            LeaveCriticalSection(&app->state_lock);
            app->last_fg_exe[0] = '\0';
            return 0;

        case WM_APP_OSD_NOTIFY: {
            kc_osd_msg_t *osd_msg = (kc_osd_msg_t *)lparam;
            if (osd_msg) {
                if (osd_msg->strip_count > 0U) {
                    kc_osd_show_strip(&app->osd, osd_msg->title, osd_msg->subtitle,
                                      osd_msg->strip_colors, osd_msg->strip_count,
                                      osd_msg->strip_lit_mask, osd_msg->strip_pill_active);
                } else {
                    kc_osd_show_ex(&app->osd, osd_msg->title, osd_msg->subtitle,
                                   osd_msg->accent, osd_msg->led_colors, osd_msg->led_count,
                                   osd_msg->stage_idx, osd_msg->stage_count);
                }
                free(osd_msg);
            }
            return 0;
        }

        case WM_APP_IPC_ASSIST: {
            bool target_en = (wparam == 2U) ? !app->assist.enabled : (wparam != 0U);
            if (kc_tray_save_assist_enabled(app, target_en)) {
                kc_tray_post_osd(app,
                                 target_en ? L"Auto-Switch on" : L"Auto-Switch off",
                                 target_en ? L"Profiles follow the app you use" : L"Profiles change only when you pick one",
                                 app->accent, false);
            }
            return 0;
        }

        case WM_APP_UPDATE_CHECK_DONE: {
            kc_update_check_result_t *heap_res = (kc_update_check_result_t *)lparam;
            if (app->update_thread) {
                CloseHandle(app->update_thread);
                app->update_thread = NULL;
            }
            app->update_ui_state = KC_UPD_IDLE;
            if (!heap_res) {
                return 0;
            }
            kc_update_check_result_t res = *heap_res;
            free(heap_res);

            if (!res.ok) {
                kc_show_update_msgbox(app, hwnd, res.error, L"Could not check for updates",
                                      MB_OK | MB_ICONWARNING);
                return 0;
            }
            if (!res.update_available) {
                kc_show_update_msgbox(
                    app, hwnd,
                    L"Version " KC_WIDE(KC_APP_VERSION) L" is the latest version.",
                    L"You are up to date",
                    MB_OK | MB_ICONINFORMATION);
                return 0;
            }

            wchar_t ver_w[32] = L"";
            MultiByteToWideChar(CP_UTF8, 0, res.release.version_str, -1, ver_w, 32);
            wchar_t prompt[320];
            _snwprintf(prompt, 320,
                       L"Version %ls is ready to download. You have %ls.\n\n"
                       L"The download is checked against its published SHA-256 hash before it is installed.",
                       ver_w, KC_WIDE(KC_APP_VERSION));
            prompt[319] = L'\0';

            kc_tray_refresh_theme(app);
            app->modal_depth++;
            SetForegroundWindow(hwnd);
            bool install = kc_pop_confirm(hwnd, KC_TONE_INFO, L"Update available", prompt, L"Install update", L"Not now");
            if (app->modal_depth > 0) {
                app->modal_depth--;
            }
            if (install && IsWindow(hwnd) &&
                WaitForSingleObject(app->stop_event, 0) != WAIT_OBJECT_0) {
                kc_release_info_t *rel_arg =
                    (kc_release_info_t *)calloc(1, sizeof(kc_release_info_t));
                if (!rel_arg) {
                    kc_show_update_msgbox(app, hwnd, L"Out of memory.",
                                          L"Update not installed", MB_OK | MB_ICONERROR);
                    return 0;
                }
                *rel_arg = res.release;
                app->update_ui_state = KC_UPD_INSTALLING;
                HANDLE th = CreateThread(NULL, 0, kc_update_install_proc, rel_arg, 0, NULL);
                if (!th) {
                    free(rel_arg);
                    app->update_ui_state = KC_UPD_IDLE;
                    kc_show_update_msgbox(app, hwnd, L"Could not start download worker.",
                                          L"Update not installed", MB_OK | MB_ICONERROR);
                    return 0;
                }
                app->update_thread = th;
                kc_show_custom_balloon(app, NIIF_INFO, L"Downloading Update",
                                       L"Downloading and verifying SHA-256 checksum...");
            }
            return 0;
        }

        case WM_APP_UPDATE_INSTALL_DONE: {
            kc_update_install_result_t *heap_res = (kc_update_install_result_t *)lparam;
            if (app->update_thread) {
                CloseHandle(app->update_thread);
                app->update_thread = NULL;
            }
            app->update_ui_state = KC_UPD_IDLE;
            if (!heap_res) {
                return 0;
            }
            kc_update_install_result_t res = *heap_res;
            free(heap_res);

            if (!res.ok) {
                kc_show_update_msgbox(app, hwnd, res.error, L"Update not installed",
                                      MB_OK | MB_ICONERROR);
                return 0;
            }
            /* Politely close Configurator GUI if open; atomic rename-aside also protects running EXEs. */
            HWND gui_hwnd = FindWindowW(KC_GUI_WND_CLASS, NULL);
            if (gui_hwnd) {
                PostMessageW(gui_hwnd, WM_CLOSE, 0, 0);
                for (int w = 0; w < 10 && IsWindow(gui_hwnd); ++w) {
                    Sleep(50U);
                }
            }
            if (!kc_updater_launch_apply_helper(&res, GetCurrentProcessId())) {
                kc_updater_cleanup_dir(res.work_dir);
                kc_show_update_msgbox(app, hwnd,
                                      L"Could not launch update installer helper.",
                                      L"Update not installed", MB_OK | MB_ICONERROR);
                return 0;
            }
            DestroyWindow(hwnd);
            return 0;
        }

        case WM_APP_POLL_RESULT: {
            bool arm_raw_watch = false;
            bool save_prot = false;
            kc_protector_persist_t prot_snap;
            memset(&prot_snap, 0, sizeof(prot_snap));

            EnterCriticalSection(&app->state_lock);
            uint32_t msg_epoch = (uint32_t)wparam;
            if (msg_epoch == app->session_epoch) {
                kc_hid_status_t st = (kc_hid_status_t)lparam;
                if (st != KC_HID_OK && st != KC_HID_NOT_FOUND &&
                    app->poll_state.consecutive_failures > 0U) {
                    arm_raw_watch = true;
                }
                kc_sync_tray_icon(app, false);
                if (app->prot_dirty) {
                    app->prot_dirty = false;
                    prot_snap = app->prot_persist;
                    save_prot = true;
                }
            }
            LeaveCriticalSection(&app->state_lock);
            if (save_prot) {
                kc_protector_save(&prot_snap);
            }
            if (app->config_unread) {
                kc_tray_reload_m7_config(app);
            }
            kc_set_raw_mouse_watch(app, arm_raw_watch);
            return 0;
        }

        case WM_INPUT:
            kc_handle_raw_input(app, (HRAWINPUT)lparam);
            return DefWindowProcW(hwnd, msg, wparam, lparam);

        case WM_POWERBROADCAST:
            if (wparam == PBT_APMSUSPEND) {
                EnterCriticalSection(&app->state_lock);
                app->poll_state.drain_gap_tainted = true;
                LeaveCriticalSection(&app->state_lock);
            } else if (wparam == PBT_APMRESUMEAUTOMATIC || wparam == PBT_APMRESUMESUSPEND) {
                EnterCriticalSection(&app->state_lock);
                app->poll_state.drain_gap_tainted = true;
                LeaveCriticalSection(&app->state_lock);
                SetTimer(hwnd, TIMER_RESUME_REFRESH, 1500U, NULL);
            } else if (wparam == PBT_POWERSETTINGCHANGE && lparam != 0) {
                const POWERBROADCAST_SETTING *pbs = (const POWERBROADCAST_SETTING *)lparam;
                if (IsEqualGUID(&pbs->PowerSetting, &KC_GUID_CONSOLE_DISPLAY_STATE) &&
                    pbs->DataLength >= sizeof(DWORD)) {
                    DWORD disp_state = 0U;
                    memcpy(&disp_state, pbs->Data, sizeof(disp_state));
                    EnterCriticalSection(&app->state_lock);
                    if (disp_state == 0U) {
                        app->poll_state.drain_gap_tainted = true;
                    }
                    bool stale = (disp_state != 0U) && (!app->poll_state.has_reading ||
                        ((GetTickCount64() - app->poll_state.last_success_ms) >= KC_DISPLAY_WAKE_COOLDOWN_MS));
                    LeaveCriticalSection(&app->state_lock);
                    if (stale) {
                        SetTimer(hwnd, TIMER_RESUME_REFRESH, 1500U, NULL);
                    }
                }
            }
            if (wparam == PBT_APMPOWERSTATUSCHANGE) {
                EnterCriticalSection(&app->state_lock);
                kc_refresh_host_power(app);
                kc_sync_tray_icon(app, false);
                LeaveCriticalSection(&app->state_lock);
            }
            return TRUE;

        case WM_DEVICECHANGE:
            if (wparam == DBT_DEVICEARRIVAL || wparam == DBT_DEVICEREMOVECOMPLETE) {
                EnterCriticalSection(&app->state_lock);
                app->raw_cache_count = 0U;
                app->raw_cache_next_evict = 0U;
                bool relevant = kc_is_relevant_hid_event(app, lparam);
                bool was_usb = (app->hid_session.active_link == KC_LINK_USB);
                LeaveCriticalSection(&app->state_lock);
                if (relevant) {
                    UINT delay_ms = (wparam == DBT_DEVICEREMOVECOMPLETE && was_usb) ? 1500U : 500U;
                    SetTimer(hwnd, TIMER_USB_REFRESH, delay_ms, NULL);
                }
            }
            return TRUE;

        case WM_TIMER:
            if (wparam == TIMER_RESUME_REFRESH ||
                wparam == TIMER_USB_REFRESH ||
                wparam == TIMER_INPUT_WAKE) {
                KillTimer(hwnd, wparam);
                if (wparam == TIMER_RESUME_REFRESH) {
                    EnterCriticalSection(&app->state_lock);
                    app->hid_session.next_fallback_probe_ms = 0ULL;
                    LeaveCriticalSection(&app->state_lock);
                }
                kc_request_refresh(app, wparam == TIMER_USB_REFRESH || wparam == TIMER_RESUME_REFRESH);
            } else if (wparam == TIMER_TRAY_RETRY) {
                KillTimer(hwnd, wparam);
                EnterCriticalSection(&app->state_lock);
                kc_sync_tray_icon(app, true);
                LeaveCriticalSection(&app->state_lock);
            } else if (wparam == TIMER_ASSIST_SWITCH) {
                KillTimer(hwnd, TIMER_ASSIST_SWITCH);
                if (!app->assist.enabled || app->pending_fg_exe[0] == L'\0') {
                    return 0;
                }
                char fg_u8[KC_M7_APP_EXE_CAP] = "";
                if (WideCharToMultiByte(CP_UTF8, 0, app->pending_fg_exe, -1,
                                        fg_u8, KC_M7_APP_EXE_CAP, NULL, NULL) <= 0) {
                    return 0;
                }
                fg_u8[KC_M7_APP_EXE_CAP - 1U] = '\0';
                char fg_norm[KC_M7_APP_EXE_CAP];
                kc_m7_assist_normalize_exe(fg_u8, fg_norm, sizeof(fg_norm));
                if (fg_norm[0] == '\0' || kc_m7_assist_is_ignored_exe(fg_norm)) {
                    return 0;
                }
                EnterCriticalSection(&app->state_lock);
                int prev_target = app->assist_last_target;
                bool is_ble = (app->hid_session.active_link == KC_LINK_BLE);
                bool telem_valid = app->hid_session.telemetry.valid;
                uint8_t cur_prof = app->hid_session.telemetry.profile_current;
                bool settling = GetTickCount64() - app->assist_switch_ms < 3000ULL;
                kc_m7_assist_config_t cfg_copy = app->assist;
                LeaveCriticalSection(&app->state_lock);
                if (app->last_fg_exe[0] != '\0' && _stricmp(app->last_fg_exe, fg_norm) == 0 &&
                    prev_target >= 0) {
                    return 0;
                }
                snprintf(app->last_fg_exe, sizeof(app->last_fg_exe), "%s", fg_norm);
                if (is_ble) {
                    return 0;
                }

                uint8_t target_prof = 0U;
                if (kc_m7_assist_match_exe(&cfg_copy, fg_norm, &target_prof)) {
                    HWND observer=FindWindowW(KC_GUI_WND_CLASS,NULL);
                    if (observer) {
                        unsigned matched=0;
                        for (unsigned i=0;i<cfg_copy.rule_count && i<KC_M7_MAX_APP_RULES;i++) {
                            char exe[KC_M7_APP_EXE_CAP];
                            kc_m7_assist_normalize_exe(cfg_copy.rules[i].exe_name,exe,sizeof(exe));
                            if (cfg_copy.rules[i].enabled && !_stricmp(fg_norm,exe)) {matched=i+1; break;}
                        }
                        PostMessageW(observer,WM_APP+48,(WPARAM)matched,(LPARAM)target_prof);
                    }
                    bool wanted = kc_m7_assist_needs_switch(prev_target, telem_valid ? (int)cur_prof : -1,
                                                            target_prof, settling);
                    if (observer && !wanted && telem_valid && cur_prof == target_prof)
                        PostMessageW(observer, WM_APP + 49, target_prof, (LPARAM)cur_prof + 1);
                    EnterCriticalSection(&app->state_lock);
                    app->assist_last_target = (int)target_prof;
                    if (wanted) {
                        app->assist_switch_ms = GetTickCount64();
                    }
                    LeaveCriticalSection(&app->state_lock);
                    if (wanted) {
                        kc_tray_queue_profile_switch(app, (int)target_prof, false, true);
                    }
                }
            }
            return 0;

        case WM_SETTINGCHANGE:
            if (lparam != 0 && wcscmp((const wchar_t *)lparam, L"ImmersiveColorSet") != 0) {
                return 0;
            }
            EnterCriticalSection(&app->state_lock);
            app->icon_size = kc_query_tray_icon_size(hwnd);
            app->light_taskbar = kc_is_taskbar_light();
            kc_sync_tray_icon(app, false);
            LeaveCriticalSection(&app->state_lock);
            return 0;

        case WM_DPICHANGED: {
            UINT new_dpi = HIWORD(wparam);
            int sz = (new_dpi != 0U)
                ? GetSystemMetricsForDpi(SM_CXSMICON, new_dpi)
                : kc_query_tray_icon_size(hwnd);
            EnterCriticalSection(&app->state_lock);
            app->icon_size = (sz > 0) ? sz : 16;
            app->light_taskbar = kc_is_taskbar_light();
            kc_sync_tray_icon(app, false);
            LeaveCriticalSection(&app->state_lock);
            return 0;
        }

        case WM_DISPLAYCHANGE:
            EnterCriticalSection(&app->state_lock);
            app->icon_size = kc_query_tray_icon_size(hwnd);
            app->light_taskbar = kc_is_taskbar_light();
            kc_sync_tray_icon(app, false);
            LeaveCriticalSection(&app->state_lock);
            return 0;

        case WM_ENDSESSION:
            if (wparam) {
                DestroyWindow(hwnd);
            }
            return 0;

        case WM_DESTROY:
            KillTimer(hwnd, TIMER_RESUME_REFRESH);
            KillTimer(hwnd, TIMER_USB_REFRESH);
            KillTimer(hwnd, TIMER_INPUT_WAKE);
            KillTimer(hwnd, TIMER_TRAY_RETRY);
            KillTimer(hwnd, TIMER_ASSIST_SWITCH);
            {
                MSG qmsg;
                while (PeekMessageW(&qmsg, hwnd, WM_APP_UPDATE_CHECK_DONE, WM_APP_OSD_NOTIFY, PM_REMOVE)) {
                    if (qmsg.message == WM_APP_UPDATE_CHECK_DONE && qmsg.lParam) {
                        free((void *)qmsg.lParam);
                    } else if (qmsg.message == WM_APP_UPDATE_INSTALL_DONE && qmsg.lParam) {
                        kc_update_install_result_t *res = (kc_update_install_result_t *)qmsg.lParam;
                        if (res->ok) {
                            kc_updater_cleanup_dir(res->work_dir);
                        }
                        free(res);
                    } else if (qmsg.message == WM_APP_OSD_NOTIFY && qmsg.lParam) {
                        free((void *)qmsg.lParam);
                    }
                }
            }
            if (app->fg_hook) {
                UnhookWinEvent(app->fg_hook);
                app->fg_hook = NULL;
            }
            if (app->scroll_hook) {
                UnhookWindowsHookEx(app->scroll_hook);
                app->scroll_hook = NULL;
            }
            kc_set_raw_mouse_watch(app, false);
            EnterCriticalSection(&app->state_lock);
            if (app->prot_dirty) {
                app->prot_dirty = false;
                kc_protector_persist_t snap = app->prot_persist;
                LeaveCriticalSection(&app->state_lock);
                kc_protector_save(&snap);
            } else {
                LeaveCriticalSection(&app->state_lock);
            }
            if (app->tray_added) {
                NOTIFYICONDATAW nid;
                memset(&nid, 0, sizeof(nid));
                nid.cbSize = sizeof(nid);
                nid.hWnd = hwnd;
                nid.uID = TRAY_ICON_UID;
                Shell_NotifyIconW(NIM_DELETE, &nid);
                app->tray_added = false;
            }
            SetEvent(app->stop_event);
            kc_updater_cancel_active_http();
            PostQuitMessage(0);
            return 0;

        default:
            return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE hprev, PWSTR cmdline, int show) {
    (void)hprev;
    (void)cmdline;
    (void)show;

    SetSearchPathMode(BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE | BASE_SEARCH_PATH_PERMANENT);
    SetDllDirectoryW(L"");

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    wchar_t cleanup_work_dir[MAX_PATH] = L"";
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            if (wcscmp(argv[i], L"--apply-update") == 0 && i + 3 < argc) {
                DWORD parent_pid = (DWORD)_wcstoui64(argv[i + 1], NULL, 10);
                wchar_t idir[MAX_PATH], wdir[MAX_PATH];
                wcsncpy(idir, argv[i + 2], MAX_PATH - 1U);
                idir[MAX_PATH - 1U] = L'\0';
                wcsncpy(wdir, argv[i + 3], MAX_PATH - 1U);
                wdir[MAX_PATH - 1U] = L'\0';
                LocalFree(argv);
                return kc_updater_run_apply_mode(parent_pid, idir, wdir);
            } else if (wcscmp(argv[i], L"--cleanup-update") == 0 && i + 1 < argc) {
                wcsncpy(cleanup_work_dir, argv[i + 1], MAX_PATH - 1U);
                cleanup_work_dir[MAX_PATH - 1U] = L'\0';
            }
        }
        LocalFree(argv);
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    memset(&g_app, 0, sizeof(g_app));
    g_app.hinst = hinst;
    g_app.mutex = CreateMutexW(NULL, FALSE, L"Local\\KeychronBatteryTrayMutex");
    if (!g_app.mutex) {
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"KeychronBatteryTrayWindow", NULL);
        if (existing) {
            PostMessageW(existing, WM_APP_REMOTE_REFRESH, 0, 0);
        }
        CloseHandle(g_app.mutex);
        return 0;
    }

    {
        wchar_t exe_dir[MAX_PATH];
        DWORD elen = GetModuleFileNameW(NULL, exe_dir, MAX_PATH);
        if (elen > 0U && elen < MAX_PATH) {
            wchar_t *sl = wcsrchr(exe_dir, L'\\');
            if (sl) {
                *sl = L'\0';
                kc_updater_cleanup_stale(exe_dir, cleanup_work_dir[0] ? cleanup_work_dir : NULL);
            }
        }
    }

    kc_settings_load(&g_app.settings);
    kc_protector_load(&g_app.prot_persist, kc_unix_now_sec());
    kc_protector_runtime_init(&g_app.prot_rt);
    kc_refresh_host_power(&g_app);
    g_app.target_vid = KEYCHRON_VID;
    g_app.target_pid = g_app.settings.target_pid;
    g_app.target_interface = (int)g_app.settings.target_interface;
    kc_parse_tray_args(&g_app);
    kc_autostart_migrate_legacy_if_needed(
        g_app.target_vid,
        g_app.cli_target_override ? g_app.target_pid : 0U,
        g_app.cli_target_override ? g_app.target_interface : -1);

    InitializeCriticalSection(&g_app.state_lock);
    g_app.assist_last_target = -1;
    g_app.pending_profile_switch = -1;
    g_app.pending_dpi_stage_set = -1;
    kc_hid_session_init(&g_app.hid_session);
    kc_poll_state_init(&g_app.poll_state);
    kc_icon_cache_init(&g_app.icon_cache);

    g_app.wake_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_app.stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_app.monitor_rearm_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!g_app.wake_event || !g_app.stop_event || !g_app.monitor_rearm_event) {
        if (g_app.wake_event) CloseHandle(g_app.wake_event);
        if (g_app.stop_event) CloseHandle(g_app.stop_event);
        if (g_app.monitor_rearm_event) CloseHandle(g_app.monitor_rearm_event);
        DeleteCriticalSection(&g_app.state_lock);
        CloseHandle(g_app.mutex);
        return 1;
    }

    g_app.wm_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    kc_pop_init(hinst, &g_app.theme);
    kc_tray_refresh_theme(&g_app);

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = kc_wnd_proc;
    wc.hInstance = hinst;
    wc.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hIconSm = (HICON)LoadImageW(
        hinst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR | LR_SHARED);
    if (!wc.hIconSm) {
        wc.hIconSm = wc.hIcon;
    }
    wc.lpszClassName = L"KeychronBatteryTrayWindow";

    if (!RegisterClassExW(&wc)) {
        CloseHandle(g_app.wake_event);
        CloseHandle(g_app.stop_event);
        CloseHandle(g_app.monitor_rearm_event);
        DeleteCriticalSection(&g_app.state_lock);
        CloseHandle(g_app.mutex);
        return 1;
    }

    g_app.hwnd = CreateWindowExW(
        0,
        wc.lpszClassName,
        L"Keychron Mouse Suite",
        WS_POPUP,
        0, 0, 0, 0,
        NULL,
        NULL,
        hinst,
        NULL);
    if (!g_app.hwnd) {
        UnregisterClassW(wc.lpszClassName, hinst);
        CloseHandle(g_app.wake_event);
        CloseHandle(g_app.stop_event);
        CloseHandle(g_app.monitor_rearm_event);
        DeleteCriticalSection(&g_app.state_lock);
        CloseHandle(g_app.mutex);
        return 1;
    }

    (void)kc_osd_create(&g_app.osd, hinst);
    kc_osd_set_position(&g_app.osd, (kc_osd_pos_t)g_app.settings.osd_position);

    ChangeWindowMessageFilterEx(g_app.hwnd, g_app.wm_taskbar_created, MSGFLT_ALLOW, NULL);

    kc_tray_reload_m7_config(&g_app);

    GUID hid_guid;
    HidD_GetHidGuid(&hid_guid);
    DEV_BROADCAST_DEVICEINTERFACE_W dbi;
    memset(&dbi, 0, sizeof(dbi));
    dbi.dbcc_size = sizeof(dbi);
    dbi.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    dbi.dbcc_classguid = hid_guid;
    g_app.dev_notify = RegisterDeviceNotificationW(g_app.hwnd, &dbi, DEVICE_NOTIFY_WINDOW_HANDLE);
    g_app.power_notify = RegisterPowerSettingNotification(
        g_app.hwnd, &KC_GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);

    g_app.icon_size = kc_query_tray_icon_size(g_app.hwnd);
    g_app.light_taskbar = kc_is_taskbar_light();
    kc_sync_tray_icon(&g_app, true);

    g_app.worker_thread = CreateThread(NULL, 0, kc_worker_proc, &g_app, 0, NULL);
    if (!g_app.worker_thread) {
        EnterCriticalSection(&g_app.state_lock);
        g_app.poll_state.consecutive_failures = 1U;
        g_app.last_status = KC_HID_IO_ERROR;
        kc_sync_tray_icon(&g_app, false);
        LeaveCriticalSection(&g_app.state_lock);
    }
    g_app.monitor_thread = CreateThread(NULL, 0, kc_monitor_proc, &g_app, 0, NULL);
    g_app.ipc_thread = CreateThread(NULL, 0, kc_ipc_proc, &g_app, 0, NULL);

    MSG msg;
    BOOL ret;
    while ((ret = GetMessageW(&msg, NULL, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    SetEvent(g_app.stop_event);
    kc_updater_cancel_active_http();
    bool upd_done = true;
    bool wrk_done = true;
    bool mon_done = true;
    bool ipc_done = true;
    if (g_app.update_thread) {
        upd_done = (WaitForSingleObject(g_app.update_thread, 8000U) == WAIT_OBJECT_0);
        if (upd_done) {
            CloseHandle(g_app.update_thread);
            g_app.update_thread = NULL;
        }
    }
    if (g_app.worker_thread) {
        wrk_done = (WaitForSingleObject(g_app.worker_thread, 8000U) == WAIT_OBJECT_0);
        if (wrk_done) {
            CloseHandle(g_app.worker_thread);
            g_app.worker_thread = NULL;
        }
    }
    if (g_app.monitor_thread) {
        mon_done = (WaitForSingleObject(g_app.monitor_thread, 3000U) == WAIT_OBJECT_0);
        if (mon_done) {
            CloseHandle(g_app.monitor_thread);
            g_app.monitor_thread = NULL;
        }
    }
    if (g_app.ipc_thread) {
        ipc_done = (WaitForSingleObject(g_app.ipc_thread, 3000U) == WAIT_OBJECT_0);
        if (ipc_done) {
            CloseHandle(g_app.ipc_thread);
            g_app.ipc_thread = NULL;
        }
    }
    while (PeekMessageW(&msg, NULL, WM_APP_UPDATE_CHECK_DONE, WM_APP_OSD_NOTIFY, PM_REMOVE)) {
        if (msg.message == WM_APP_UPDATE_CHECK_DONE && msg.lParam) {
            free((void *)msg.lParam);
        } else if (msg.message == WM_APP_UPDATE_INSTALL_DONE && msg.lParam) {
            kc_update_install_result_t *res = (kc_update_install_result_t *)msg.lParam;
            if (res->ok) {
                kc_updater_cleanup_dir(res->work_dir);
            }
            free(res);
        } else if (msg.message == WM_APP_OSD_NOTIFY && msg.lParam) {
            free((void *)msg.lParam);
        }
    }
    kc_osd_destroy(&g_app.osd);
    if (g_app.power_notify) {
        UnregisterPowerSettingNotification(g_app.power_notify);
    }
    if (g_app.dev_notify) {
        UnregisterDeviceNotification(g_app.dev_notify);
    }

    kc_icon_cache_destroy(&g_app.icon_cache);
    UnregisterClassW(wc.lpszClassName, hinst);
    if (upd_done && wrk_done && mon_done && ipc_done) {
        CloseHandle(g_app.wake_event);
        CloseHandle(g_app.stop_event);
        CloseHandle(g_app.monitor_rearm_event);
        DeleteCriticalSection(&g_app.state_lock);
    }
    CloseHandle(g_app.mutex);
    return 0;
}

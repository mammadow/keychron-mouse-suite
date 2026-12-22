#ifndef KEYCHRON_GUI_STATE_H
#define KEYCHRON_GUI_STATE_H

#include "aim_rawaccel_win.h"
#include "cross_win.h"
#include "gui_storage_win.h"
#include "gui_theme.h"
#include "m7_hid_win.h"
#include "popup_win.h"

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <stdbool.h>
#include <stdint.h>

#define WM_APP_JOB_DONE          (WM_APP + 20)
#define WM_APP_TRAY_SYNC         (WM_APP + 21)
#define WM_APP_SELECT_TAB        (WM_APP + 22)
#define WM_APP_OPEN_HISTORY      (WM_APP + 23)
#define WM_APP_CROSS_UPDATE      (WM_APP + 24)
#define WM_APP_TRAY_RELOAD_CONFIG (WM_APP + 5)
#define KC_TRAY_WND_CLASS        L"KeychronBatteryTrayWindow"
#define TIMER_HOTPLUG            10U
#define TIMER_TOAST              12U
#define KC_GUI_TAB_COUNT         9

#define IDC_HDR_PROF_BASE 110 /* 110..114 */
#define IDC_HDR_RENAME    115
#define IDC_HDR_REFRESH   116
#define IDC_HDR_IMPORT    117
#define IDC_HDR_EXPORT    118
#define IDC_HDR_THEME     119
#define IDC_NAV_TAB_0     120 /* 120..128 */

/* Tab 1: DPI & Polling */
#define IDC_DPI_COUNT     200
#define IDC_DPI_STAGE_0   201 /* 201..205 */
#define IDC_DPI_SLIDER    206
#define IDC_DPI_EDIT      207
#define IDC_DPI_SUB       208
#define IDC_DPI_ADD       209
#define IDC_DPI_XY_CHK    210
#define IDC_DPI_Y_SLIDER  211
#define IDC_DPI_Y_EDIT    212
#define IDC_DPI_APPLY     213
#define IDC_DPI_RESET     214
#define IDC_DPI_PRESET_0  215 /* 215..218 */
#define IDC_DPI_PRESETS   219

#define IDC_POLL_COUNT    220
#define IDC_POLL_STAGE_0  221 /* 221..226 */
#define IDC_POLL_HZ_CB    227
#define IDC_POLL_TAB_USB  228
#define IDC_POLL_TAB_WL   229
#define IDC_POLL_20K_CHK  230
#define IDC_POLL_APPLY    231
#define IDC_POLL_RESET    232
#define IDC_POLL_TEST     233
#define IDC_DPI_DYNCURVE  234
#define IDC_SEG_T1_DPI    240
#define IDC_SEG_T1_POLL   241
#define IDC_POLL_CHART    242
#define IDC_POLL_MODE_STD 243
#define IDC_POLL_MODE_20K 244

/* Tab 2: Performance & Power */
#define IDC_LOD_07        300
#define IDC_LOD_10        301
#define IDC_LOD_20        302
#define IDC_CHK_MOTION    303
#define IDC_CHK_ANGLE     304
#define IDC_CHK_RIPPLE    305
#define IDC_CHK_SCROLLREV 306
#define IDC_SENSOR_APPLY  307
#define IDC_CHK_LEFTLOCK  308
#define IDC_WIN_MOUSE_BTN 309

#define IDC_DEB_SLIDER    310
#define IDC_DEB_EDIT      311
#define IDC_DEB_APPLY     312
#define IDC_DEB_KEY_0     313 /* 313..317 */
#define IDC_DEB_KEY_APPLY 318

#define IDC_SLEEP_SLIDER  320
#define IDC_SLEEP_EDIT    321
#define IDC_SLEEP_APPLY   322
#define IDC_PAIR_CHK_0    323 /* 323..327 */
#define IDC_PAIR_APPLY    328
#define IDC_FACTORY_RESET 329
#define IDC_ANGLE_LBL     330
#define IDC_ANGLE_EDIT    331
#define IDC_ANGLE_APPLY   332
#define IDC_BATT_HIST_BTN 333
#define IDC_SCR_ENH_CHK   334
#define IDC_SCR_SPD_CB    335
#define IDC_SCR_SHIFT_H   336
#define IDC_SCR_SW_GUARD  337
#define IDC_SCR_HW_GUARD  338
#define IDC_SCR_WL_ENH    339
#define IDC_SCR_BATT_LED  340
#define IDC_SCR_APPLY     341
#define IDC_SCR_GUARD_LBL 342
#define IDC_SEG_T2_SENS   350
#define IDC_SEG_T2_DEB    351
#define IDC_SEG_T2_PWR    352
#define IDC_SEG_T2_PAIR   353
#define IDC_PERF_LOCK_HINT 354
#define IDC_PERF_FACTORY_DESC 943

/* Tab 3: Buttons */
#define IDC_KEY_SCHEMATIC 400
#define IDC_KEY_LIST      401
#define IDC_KEY_CAT_CB    402
#define IDC_KEY_OPT1_CB   403
#define IDC_KEY_OPT2_CB   404
#define IDC_KEY_MOD_0     405 /* 405..412 LCtrl/LShift/LAlt/LWin/RCtrl/RShift/RAlt/RWin */
#define IDC_KEY_CAPTURE   413
#define IDC_KEY_GAME_RATE 414
#define IDC_KEY_GAME_CNT  415
#define IDC_KEY_LBL1      416
#define IDC_KEY_LBL2      417
#define IDC_KEY_LBL3      418
#define IDC_KEY_APPLY     419
#define IDC_KEY_RESET_ALL 420
#define IDC_KEY_LOAD_MAC  421
#define IDC_KEY_EDIT_MAC  422
#define IDC_KEY_CURRENT   423
#define IDC_KEY_PICK1     424 /* choose the first or second key on a keyboard */
#define IDC_KEY_PICK2     425
#define IDC_KEY_LOCK_HINT   430
#define IDC_KEY_UNLOCK_LEFT 431

/* Tab 4: Macros */
#define IDC_MAC_LIST      500
#define IDC_MAC_NEW       501
#define IDC_MAC_RENAME    502
#define IDC_MAC_DELETE    503
#define IDC_MAC_IMP_BTN   504
#define IDC_MAC_NAME_ED   505
#define IDC_MAC_IMP_CB    506

#define IDC_MAC_STEPS     510
#define IDC_MAC_KEY_CB    511
#define IDC_MAC_KACT_CB   512
#define IDC_MAC_ADD_KEY   513
#define IDC_MAC_MBTN_CB   514
#define IDC_MAC_MACT_CB   515
#define IDC_MAC_ADD_MOU   516
#define IDC_MAC_DLY_ED    517
#define IDC_MAC_ADD_DLY   518
#define IDC_MAC_RECORD    519
#define IDC_MAC_UP        520
#define IDC_MAC_DOWN      521
#define IDC_MAC_DEL_STEP  522
#define IDC_MAC_CLR_STEP  523

#define IDC_MAC_LOOP_CB   525
#define IDC_MAC_LCNT_ED   526
#define IDC_MAC_DMODE_CB  527
#define IDC_MAC_FDLY_ED   528
#define IDC_MAC_TGT_CB    529
#define IDC_MAC_WRITE_DEV 531
#define IDC_MAC_EXP_PACK  532
#define IDC_MAC_IMP_PACK  533
#define IDC_MAC_UNDO      534
#define IDC_MAC_REDO      535
#define IDC_MAC_DUP       536
#define IDC_MAC_MORE      537
#define IDC_MAC_TIMELINE  538
#define IDC_MAC_SUMMARY   539
#define IDC_SEG_T4_STEPS  540
#define IDC_SEG_T4_PLAY   541
#define IDC_MAC_EDIT      542
#define IDC_MAC_CUT       543
#define IDC_MAC_COPY      544
#define IDC_MAC_PASTE     545
#define IDC_MAC_DUP_STEP  546
#define IDC_MAC_ALL       547
#define IDC_MAC_TEXT      548
#define IDC_MAC_DELAYS    549
#define IDC_MAC_FIX       550
#define IDC_MAC_PICK      551 /* choose the key on a keyboard */
#define IDC_MAC_LAST      IDC_MAC_PICK
#define IDC_MAC_PREVIEW   4401 /* the Preview timing tile */

/* Tab 5: Aim Lab (Calibration, Polar Bias Analyzer & RawAccel) */
#define IDC_AIM_POLAR_CHART 600
#define IDC_AIM_STATS_LBL   601
#define IDC_AIM_START_CALIB 602
#define IDC_AIM_START_AB    603
#define IDC_AIM_CLEAR       604
#define IDC_AIM_STRENGTH_SL 605
#define IDC_AIM_STRENGTH_VAL 606
#define IDC_AIM_ROT_ONLY    607
#define IDC_AIM_M7_ONLY     608
#define IDC_AIM_PARAMS_ED   609
#define IDC_AIM_AB_LBL      610
#define IDC_AIM_RA_STATUS   611
#define IDC_AIM_RA_APPLY    612
#define IDC_AIM_RA_EXPORT   613
#define IDC_AIM_RA_RESET    614
#define IDC_AIM_RA_BROWSE   615
#define IDC_AIM_RA_GET      616
#define IDC_AIM_RA_VERIFY   617
#define IDC_SEG_T5_CALIB    620
#define IDC_SEG_T5_DRV      621

/* Tab 6: Auto-Switch (Keychron Assist) */
#define IDC_AST_ENABLE      700
#define IDC_AST_DEF_PROF    701
#define IDC_AST_RESTORE     702
#define IDC_AST_TRAY_LBL    703
#define IDC_AST_START_TRAY  704
#define IDC_AST_LIST        705
#define IDC_AST_EXE_ED      706
#define IDC_AST_BROWSE      707
#define IDC_AST_RUNNING_CB  708
#define IDC_AST_REF_APPS    709
#define IDC_AST_RULE_PROF   710
#define IDC_AST_ADD         711
#define IDC_AST_TOGGLE      712
#define IDC_AST_REMOVE      713
#define IDC_AST_DEF_LBL     714
#define IDC_AST_EXE_LBL     715
#define IDC_AST_RUN_LBL     716
#define IDC_AST_PROF_LBL    717
#define IDC_AST_QL_LIST     718
#define IDC_AST_QL_NAME     719
#define IDC_AST_QL_TARGET   720
#define IDC_AST_QL_BROWSE   721
#define IDC_AST_QL_ADD      722
#define IDC_AST_QL_LAUNCH   723
#define IDC_AST_QL_REMOVE   724
#define IDC_AST_QL_NLBL     725
#define IDC_AST_QL_TLBL     726
#define IDC_SEG_T6_RULES    730
#define IDC_SEG_T6_QL       731

/* Tab 7: Cross-Screen LAN KVM & Transfer */
#define IDC_XSCR_DIAGRAM    750
#define IDC_XSCR_STATUS_LBL 751
#define IDC_XSCR_PAIR_LBL   752
#define IDC_XSCR_PIN_ED     753
#define IDC_XSCR_PAIR_OK    754
#define IDC_XSCR_PAIR_NO    755
#define IDC_XSCR_PEERS_LV   756
#define IDC_XSCR_IP_ED      757
#define IDC_XSCR_PORT_ED    758
#define IDC_XSCR_CONNECT_BTN 759
#define IDC_XSCR_DISCONN_BTN 760
#define IDC_XSCR_KBM_CHK    761
#define IDC_XSCR_EDGE_CB    762
#define IDC_XSCR_CTRL_CHK   763
#define IDC_XSCR_CLIP_CHK   764
#define IDC_XSCR_ACLIP_CHK  765
#define IDC_XSCR_FILE_CHK   766
#define IDC_XSCR_APPLY_CFG  767
#define IDC_XSCR_SEND_CLIP  768
#define IDC_XSCR_SEND_FILE  769
#define IDC_XSCR_OPEN_RX    770
#define IDC_XSCR_TRUST_LV   771
#define IDC_XSCR_TRUST_DEL  772
#define IDC_XSCR_TRUST_CLR  773
#define IDC_XSCR_TOGGLE_REM 774
#define IDC_XSCR_DROP_LBL   775
#define IDC_XSCR_HOTKEY_LBL 776
#define IDC_XSCR_DIR_LBL    777
#define IDC_XSCR_IP_LBL     778
#define IDC_SEG_T7_CONN     780
#define IDC_SEG_T7_XFER     781
#define IDC_SEG_T7_TRUST    782

/* Tab 8: Tools Hub (Sound Lab, Typing Test, Device Doctor) */
#define IDC_TLS_SND_ENABLE  800
#define IDC_TLS_SND_SCHEME  801
#define IDC_TLS_SND_TEST    802
#define IDC_TLS_SND_CUSTOM  803
#define IDC_TLS_SND_INFO    804
#define IDC_TLS_SND_SCHEME_LBL 805
#define IDC_TLS_TYP_PROMPT  810
#define IDC_TLS_TYP_INPUT   811
#define IDC_TLS_TYP_RESTART 812
#define IDC_TLS_TYP_MODE    813
#define IDC_TLS_TYP_STATS   814
#define IDC_TLS_DOC_SUMMARY 820
#define IDC_TLS_DOC_HZ      821
#define IDC_TLS_DOC_BATT    822
#define IDC_TLS_DOC_DYNDPI  823
#define IDC_TLS_DOC_PRESETS 824
#define IDC_TLS_DOC_PREVIEW 825
#define IDC_SEG_T8_DIAG     830
#define IDC_SEG_T8_TYPE     831
#define IDC_SEG_T8_SND      832
#define IDR_M7_DEVICE_PNG   201U

typedef enum kc_job_kind {
    KC_JOB_READ_ALL = 0,
    KC_JOB_SWITCH_PROFILE,
    KC_JOB_SET_DPI,
    KC_JOB_SET_POLLING,
    KC_JOB_SET_SENSOR,
    KC_JOB_SET_ANGLE,
    KC_JOB_SET_DEBOUNCE,
    KC_JOB_SET_PERKEY_DEB,
    KC_JOB_SET_SLEEP,
    KC_JOB_SET_PAIR_KEYS,
    KC_JOB_SET_KEY,
    KC_JOB_READ_MACRO,
    KC_JOB_WRITE_MACRO,
    KC_JOB_RESET,
    KC_JOB_RA_APPLY,
    KC_JOB_RA_RESET,
    KC_JOB_SET_DYN_DPI,
    KC_JOB_SET_SCROLL_GUARD,
    KC_JOB_SET_WIRELESS_ENH,
    KC_JOB_SET_INDICATION
} kc_job_kind_t;

typedef struct kc_gui_job {
    kc_job_kind_t kind;
    bool guarded, backup, trial;
    uint32_t revision; /* draft revision this write carries, 0 when it is not a draft */
    wchar_t required_serial[128];
    char expected_fw[24];
    kc_m7_base_config_t expected;
    uint16_t expected_pid, expected_vid;
    kc_mouse_proto_t expected_proto;
    kc_hid_link_t expected_link;
    kc_m7_profile_snapshot_t baseline;
    kc_m7_dyn_dpi_t original_curve;
    kc_m7_scroll_guard_t original_scroll;
    bool original_enhance, original_led;
    uint8_t u8_arg;
    uint8_t u8_arg2;
    int8_t i8_arg;
    bool bool_arg;
    kc_m7_dpi_config_t dpi;
    kc_m7_polling_config_t poll;
    kc_m7_sensor_config_t sensor;
    kc_m7_dyn_dpi_t dyn_dpi;
    kc_m7_scroll_guard_t scroll_guard;
    uint8_t key_debounce[KC_M7_MAX_DEBOUNCE_KEYS];
    kc_m7_key_binding_t binding;
    kc_m7_macro_t macro;
    kc_m7_profile_snapshot_t snap;
    kc_m7_features_t features;
    uint16_t fw_ver;
    kc_ra_profile_fields_t ra_cfg;
    bool ra_m7_only;
    wchar_t ra_writer[MAX_PATH];
} kc_gui_job_t;

typedef struct kc_gui_job_result {
    kc_job_kind_t kind;
    kc_hid_status_t status;
    uint8_t u8_arg;
    bool attempted; /* the write reached the mouse, so its outcome matters even when it failed */
    bool has_state;
    kc_m7_full_state_t state;
    bool has_macro;
    kc_m7_macro_t macro;
    wchar_t message[192];
} kc_gui_job_result_t;

typedef enum kc_toast_kind {
    KC_TOAST_INFO = 0,
    KC_TOAST_OK,
    KC_TOAST_WARN
} kc_toast_kind_t;

typedef struct kc_gui_app {
    HINSTANCE hinst;
    HWND hwnd;
    HANDLE instance_mutex;
    HDEVNOTIFY dev_notify;
    UINT dpi;

    HFONT font_ui;
    HFONT font_small;
    HFONT font_bold;
    HFONT font_section;
    HFONT font_title;
    HFONT font_mono;
    kc_gui_theme_t theme;

    HWND nav_tabs[KC_GUI_TAB_COUNT];
    HWND prof_btns[KC_M7_MAX_PROFILES];
    HWND btn_rename;
    HWND btn_refresh;
    HWND btn_import;
    HWND btn_export;
    bool sidebar_compact;
    HWND sidebar_tips;
    wchar_t sidebar_tip_text[256];
    HWND btn_theme;
    HWND tab_pages[KC_GUI_TAB_COUNT];
    kc_gui_card_t page_cards[KC_GUI_TAB_COUNT][8];
    int page_card_count[KC_GUI_TAB_COUNT];

    int subtab_perf;
    int subtab_sensor;
    int subtab_macros;
    int subtab_aim;
    int subtab_assist;
    uint64_t transfer_counts[3];
    int subtab_cross;
    int subtab_tools;
    HWND toast_hwnd;
    wchar_t toast_text[192];
    kc_toast_kind_t toast_kind;
    ULONGLONG toast_until_ms;
    bool toast_visible;
    int toast_w;
    int toast_h;
    int toast_sh_pad;
    int active_tab;
    int modal_depth;
    wchar_t status_text[256];

    /* Worker thread & queue */
    CRITICAL_SECTION q_lock;
    HANDLE q_event;
    HANDLE stop_event;
    HANDLE worker_thread;
    bool busy;
    kc_gui_job_t pending_job;
    SYSTEMTIME last_read;
    ULONGLONG read_tick;
    bool has_pending_job;
    bool pending_hotplug_refresh;
    kc_m7_hid_t hid;

    /* Current mouse state + drafts */
    kc_m7_full_state_t dev;
    kc_m7_dpi_config_t dpi_draft;
    kc_m7_polling_config_t poll_draft;
    kc_m7_sensor_config_t sensor_draft;
    uint8_t debounce_draft, sleep_draft;
    uint8_t selected_dpi_stage;
    uint8_t selected_poll_stage;
    bool poll_wireless_tab;
    bool suppressing_sync;

    /* Tab 3 (Buttons) state */
    int selected_btn_slot;
    int hover_btn_slot;
    bool capturing_key;
    uint8_t captured_hid;
    uint8_t captured_mod;

    /* Tab 4 (Macros) state */
    kc_m7_macro_library_t library;
    bool library_unread;  /* its file was in use at startup */
    bool library_unsaved; /* the last change is not on disk */
    int selected_macro_idx;
    bool recording_macro;

    /* Tab 5 (Aim Lab) state */
    kc_aim_persist_t aim;
    kc_ra_status_t ra_status;

    /* Tab 7 (Cross-Screen) & Tab 8 (Tools) state */
    kc_cross_engine_t *cross;
    bool cross_hotkeys_on;
    bool tools_sound_enabled;
    int tools_sound_scheme;
    wchar_t tools_custom_wav[MAX_PATH];

    /* Decoded official M7 8K studio PNG (premultiplied BGRA) */
    uint32_t *device_img_px;
    int device_img_w;
    int device_img_h;
} kc_gui_app_t;

static inline int kc_scale(const kc_gui_app_t *app, int px) {
    UINT d = (app && app->dpi > 0U) ? app->dpi : 96U;
    return MulDiv(px, (int)d, 96);
}

static inline UINT kc_gui_resolve_vk(WPARAM vk, LPARAM lparam) {
    if (vk == VK_SHIFT) {
        UINT sc = (UINT)((lparam >> 16) & 0xFFU);
        UINT ex = MapVirtualKeyW(sc, MAPVK_VSC_TO_VK_EX);
        return (ex == VK_RSHIFT) ? (UINT)VK_RSHIFT : (UINT)VK_LSHIFT;
    }
    if (vk == VK_CONTROL) {
        return ((lparam & (1 << 24)) != 0) ? (UINT)VK_RCONTROL : (UINT)VK_LCONTROL;
    }
    if (vk == VK_MENU) {
        return ((lparam & (1 << 24)) != 0) ? (UINT)VK_RMENU : (UINT)VK_LMENU;
    }
    return (UINT)vk;
}

bool kc_gui_left_click_is_locked(const kc_gui_app_t *app);
bool kc_gui_confirm_left_click_change(kc_gui_app_t *app, uint8_t hw_index, bool keeps_left_click);

void kc_gui_show_toast(kc_gui_app_t *app, kc_toast_kind_t kind, const wchar_t *text);
void kc_gui_hide_toast(kc_gui_app_t *app);
void kc_gui_set_status(kc_gui_app_t *app, const wchar_t *text);
/** Save the library and tell the user when that fails. */
bool kc_gui_store_library(kc_gui_app_t *app);
/** The same without a message. Closing the app asks about a change that is still not saved. */
bool kc_gui_try_store_library(kc_gui_app_t *app);
bool kc_gui_enqueue_job(kc_gui_app_t *app, const kc_gui_job_t *job, const wchar_t *status_msg);
int kc_sections_layout(kc_gui_app_t *app, int page, int width);
void kc_sections_keys_sync(kc_gui_app_t *app);
int kc_section_caption(const kc_gui_app_t *app, int id, wchar_t detail[64]);
void kc_gui_sync_all_tabs(kc_gui_app_t *app);
void kc_gui_switch_tab(kc_gui_app_t *app, int tab_idx);
void kc_gui_recover_hidden_focus(const kc_gui_app_t *app);
void kc_gui_notify_tray_reload(void);
void kc_gui_open_hz_tester(kc_gui_app_t *app);
void kc_gui_open_batt_history(kc_gui_app_t *app);

/* Tab 1 (index 0) and Tab 2 (index 1) */
bool kc_confirm_low_debounce(HWND owner, uint8_t ms);
bool kc_gui_perf_create_pages(kc_gui_app_t *app);
void kc_gui_perf_layout(kc_gui_app_t *app, const RECT *page_rc);
void kc_gui_perf_sync(kc_gui_app_t *app);
bool kc_gui_perf_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl);
bool kc_gui_perf_handle_scroll(kc_gui_app_t *app, HWND bar);
bool kc_gui_perf_handle_drawitem(kc_gui_app_t *app, const DRAWITEMSTRUCT *dis);

/* Tab 3 (index 2): Buttons */
bool kc_gui_keys_create_page(kc_gui_app_t *app);
void kc_gui_keys_layout(kc_gui_app_t *app, const RECT *page_rc);
void kc_gui_keys_sync(kc_gui_app_t *app);
bool kc_gui_keys_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl);
bool kc_gui_keys_handle_notify(kc_gui_app_t *app, const NMHDR *nm);
bool kc_gui_keys_handle_drawitem(kc_gui_app_t *app, const DRAWITEMSTRUCT *dis);
bool kc_gui_keys_handle_keycapture(kc_gui_app_t *app, UINT vk, LPARAM lparam);

/* Tab 4 (index 3): Macros */
bool kc_gui_macros_create_page(kc_gui_app_t *app);
void kc_gui_macros_layout(kc_gui_app_t *app, const RECT *page_rc);
void kc_gui_macros_sync(kc_gui_app_t *app);
bool kc_gui_macros_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl);
bool kc_gui_macros_handle_notify(kc_gui_app_t *app, NMHDR *nm);
bool kc_gui_macros_handle_drawitem(kc_gui_app_t *app, const DRAWITEMSTRUCT *dis);
void kc_gui_macros_on_dpi_changed(const kc_gui_app_t *app);
bool kc_gui_macros_handle_record_key(kc_gui_app_t *app, UINT msg, WPARAM vk, LPARAM lparam);
void kc_gui_macros_on_device_macro_loaded(kc_gui_app_t *app, const kc_m7_macro_t *macro);
/** Preview, autosave and redraw timers of this page (4340 to 4342). */
void kc_gui_macros_timer(kc_gui_app_t *app, WPARAM id);
/** End a recording and release keys that are still down. NULL reports how many steps were recorded. */
void kc_gui_macros_stop_recording(kc_gui_app_t *app, const wchar_t *status);
/** Second line of the tiles at the top of the page. */
void kc_gui_macros_caption(const kc_gui_app_t *app, int id, wchar_t detail[64]);
COLORREF kc_gui_macro_step_color(const kc_gui_app_t *app, int row, int column);
void kc_gui_macro_action(kc_gui_app_t *app, WPARAM key);
void kc_gui_macros_flush_footer(kc_gui_app_t *app);

/* Tab 5 (index 4): Aim Lab */
bool kc_gui_aim_create_page(kc_gui_app_t *app);
void kc_gui_aim_layout(kc_gui_app_t *app, const RECT *page_rc);
void kc_gui_aim_sync(kc_gui_app_t *app);
bool kc_gui_aim_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl);
bool kc_gui_aim_handle_scroll(kc_gui_app_t *app, HWND bar, WORD sb_code);
bool kc_gui_aim_handle_drawitem(kc_gui_app_t *app, const DRAWITEMSTRUCT *dis);

/* Tab 6 (index 5): Auto-Switch */
bool kc_gui_assist_create_page(kc_gui_app_t *app);
void kc_gui_assist_layout(kc_gui_app_t *app, const RECT *page_rc);
void kc_gui_assist_sync(kc_gui_app_t *app);
void kc_assist_move_rule(kc_gui_app_t *app,int delta);
bool kc_gui_assist_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl);
bool kc_gui_assist_handle_notify(kc_gui_app_t *app, const NMHDR *nm);
void kc_gui_assist_refresh_running_apps(const kc_gui_app_t *app);

/* Tab 1 Dynamic DPI Modal */
bool kc_gui_open_dyn_dpi_dialog(kc_gui_app_t *app);

/* Tab 7 (index 6): Cross-Screen */
bool kc_gui_cross_create_page(kc_gui_app_t *app);
void kc_gui_cross_layout(kc_gui_app_t *app, const RECT *page_rc);
void kc_gui_cross_sync(kc_gui_app_t *app);
bool kc_gui_cross_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl);
bool kc_gui_cross_handle_notify(kc_gui_app_t *app, const NMHDR *nm);
bool kc_gui_cross_handle_drawitem(kc_gui_app_t *app, const DRAWITEMSTRUCT *dis);
void kc_gui_cross_handle_drop(kc_gui_app_t *app, HDROP hdrop);
/** Cross at this side (kc_cross_dir_t, 0 = off) and save it. */
void kc_gui_cross_set_edge(kc_gui_app_t *app, unsigned edge);

typedef struct {
    unsigned edge;          /* kc_cross_dir_t */
    int remote_w, remote_h; /* 0 = the other computer has not told us */
    wchar_t name[64];       /* empty while there is no other computer */
    bool connected, sharing, active_remote;
} kc_screen_map_state;

/** Monitor layout on the Cross-Screen page (gui_screen_map.c). */
HWND kc_screen_map_create(kc_gui_app_t *app, HWND parent, int id);
void kc_screen_map_sync(const kc_screen_map_state *state);
void kc_screen_map_menu(kc_gui_app_t *app);
void kc_screen_map_draw(const kc_gui_app_t *app, const DRAWITEMSTRUCT *dis);

/* Tab 8 (index 7): Tools Hub */
bool kc_gui_tools_create_page(kc_gui_app_t *app);
void kc_gui_tools_layout(kc_gui_app_t *app, const RECT *page_rc);
void kc_gui_tools_sync(kc_gui_app_t *app);
bool kc_gui_tools_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl);
bool kc_gui_tools_handle_drawitem(kc_gui_app_t *app, const DRAWITEMSTRUCT *dis);
void kc_gui_tools_on_global_key(kc_gui_app_t *app, WPARAM vk);
void kc_gui_tools_stop_sound(void);

#endif /* KEYCHRON_GUI_STATE_H */

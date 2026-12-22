#ifndef KEYCHRON_M7_PROTOCOL_H
#define KEYCHRON_M7_PROTOCOL_H

#include "protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KC_M7_PID                  0xD056U
#define KC_M7_BUTTON_COUNT         8U
#define KC_M7_MAX_PROFILES         5U
#define KC_M7_MAX_DPI_STAGES       5U
#define KC_M7_MAX_POLL_STAGES      6U
#define KC_M7_MAX_DEBOUNCE_KEYS    10U
#define KC_M7_MAX_MACRO_EVENTS     200U
#define KC_M7_MAX_MACROS           32U
#define KC_M7_MACRO_NAME_CAP       48U
#define KC_M7_PROFILE_NAME_CAP     32U
#define KC_M7_MAX_MACRO_CHUNKS     16U
#define KC_M7_MAX_APP_RULES        32U
#define KC_M7_APP_EXE_CAP          64U

#define KC_M7_ACK_ID               0xE4U
#define KC_M7_CMD_DEV_INFO         0x02U
#define KC_M7_CMD_FW_VERSION       0x04U
#define KC_M7_CMD_BASE_CONFIG      0x06U
#define KC_M7_CMD_SLEEP            0x0AU
#define KC_M7_CMD_PAIR_KEYS        0x0BU
#define KC_M7_CMD_PROFILE          0x0EU
#define KC_M7_CMD_RESET            0x0FU
#define KC_M7_CMD_INDICATION       0x26U
#define KC_M7_CMD_DPI_SIMPLE       0x40U
#define KC_M7_CMD_POLLING_UNIFIED  0x41U
#define KC_M7_CMD_SENSOR           0x42U
#define KC_M7_CMD_DEBOUNCE         0x43U
#define KC_M7_CMD_EXT_SINGLE       0x47U
#define KC_M7_CMD_DPI_XY_WRITE     0x48U
#define KC_M7_CMD_DPI_XY_READ      0x49U
#define KC_M7_CMD_POLLING_SEP_WR   0x4AU
#define KC_M7_CMD_POLLING_SEP_RD   0x4BU
#define KC_M7_CMD_EXT_BATCH_WR     0x4CU
#define KC_M7_CMD_EXT_BATCH_RD     0x4DU
#define KC_M7_CMD_DYN_DPI_SET      0x4EU
#define KC_M7_CMD_DYN_DPI_GET      0x4FU
#define KC_M7_CMD_KEY_WRITE        0x52U
#define KC_M7_CMD_MACRO_WRITE      0x54U
#define KC_M7_CMD_SCROLL_GUARD_SET 0x5AU
#define KC_M7_CMD_KEY_READ         0x62U
#define KC_M7_CMD_MACRO_READ       0x64U
#define KC_M7_CMD_SCROLL_GUARD_GET 0x6AU
#define KC_M7_CMD_LONG_CHUNK       0x71U
#define KC_M7_CMD_LONG_ACK         0x72U
#define KC_M7_CMD_DYN_SPEED_GET    0xAAU

typedef enum kc_m7_ext_id {
    KC_M7_EXT_LOD = 1,
    KC_M7_EXT_RIPPLE_CONTROL = 2,
    KC_M7_EXT_ANGLE_SNAP = 3,
    KC_M7_EXT_MOTION_SYNC = 4,
    KC_M7_EXT_LIFT_INDICATOR = 5,
    KC_M7_EXT_SCROLL_DIR = 6,
    KC_M7_EXT_GAMING_MODE = 7,
    KC_M7_EXT_FPS20K = 8,
    KC_M7_EXT_ANGLE_TUNE_EN = 9,
    KC_M7_EXT_ANGLE_TUNE = 10,
    KC_M7_EXT_PRESET_LOD = 11,
    KC_M7_EXT_SENSOR_MODE = 12,
    KC_M7_EXT_WAKEUP_SOURCES = 13,
    KC_M7_EXT_AUTO_RF_POWER = 14,
    KC_M7_EXT_KEYSCAN_RATE = 15,
    KC_M7_EXT_LIFT_GUARD = 16,
    KC_M7_EXT_WIRELESS_ENHANCE = 17
} kc_m7_ext_id_t;

typedef enum kc_m7_fun_key {
    KC_M7_FUN_DEFAULT = 0,
    KC_M7_FUN_MOUSE = 1,
    KC_M7_FUN_KEYBOARD = 2,
    KC_M7_FUN_MEDIA = 3,
    KC_M7_FUN_MACRO = 4,
    KC_M7_FUN_DPI = 5,
    KC_M7_FUN_LIGHT = 6,
    KC_M7_FUN_GAME = 7,
    KC_M7_FUN_SHORTCUT = 8,
    KC_M7_FUN_DISABLE = 9,
    KC_M7_FUN_PROFILE = 10,
    KC_M7_FUN_FN = 11,
    KC_M7_FUN_POLLING_RATE = 13,
    KC_M7_FUN_CUSTOM = 15
} kc_m7_fun_key_t;

typedef enum kc_m7_basic_mouse {
    KC_M7_MOUSE_LEFT = 0x010000U,
    KC_M7_MOUSE_RIGHT = 0x020000U,
    KC_M7_MOUSE_MIDDLE = 0x040000U,
    KC_M7_MOUSE_BACKWARD = 0x080000U,
    KC_M7_MOUSE_FORWARD = 0x100000U,
    KC_M7_MOUSE_LEFT_DOUBLE = 0x800000U,
    KC_M7_MOUSE_SCROLL_UP = 0x000200U,
    KC_M7_MOUSE_SCROLL_DOWN = 0x00FE00U,
    KC_M7_MOUSE_SCROLL_LEFT = 0x0000FEU,
    KC_M7_MOUSE_SCROLL_RIGHT = 0x000002U,
    KC_M7_MOUSE_SCROLL_LEFT_SUSTAIN = 0x4000FFU,
    KC_M7_MOUSE_SCROLL_RIGHT_SUSTAIN = 0x400001U
} kc_m7_basic_mouse_t;

typedef enum kc_m7_loop_op {
    KC_M7_LOOP_CYCLE = 1,
    KC_M7_LOOP_NEXT = 2,
    KC_M7_LOOP_PREV = 3
} kc_m7_loop_op_t;

typedef enum kc_m7_game_type {
    KC_M7_GAME_MOUSE = 1,
    KC_M7_GAME_KEYBOARD = 2
} kc_m7_game_type_t;

typedef enum kc_m7_lod {
    KC_M7_LOD_1_0_MM = 1,
    KC_M7_LOD_2_0_MM = 2,
    KC_M7_LOD_0_7_MM = 3
} kc_m7_lod_t;

typedef enum kc_m7_macro_ev_kind {
    KC_M7_MEV_DELAY = 0,
    KC_M7_MEV_KEY = 1,
    KC_M7_MEV_MOUSE_BTN = 2,
    KC_M7_MEV_MOUSE_SCROLL = 3
} kc_m7_macro_ev_kind_t;

typedef enum kc_m7_macro_loop_mode {
    KC_M7_MLOOP_COUNT = 0,
    KC_M7_MLOOP_HOLD = 1,
    KC_M7_MLOOP_TOGGLE = 2,
    KC_M7_MLOOP_DOUBLE_PRESS = 3
} kc_m7_macro_loop_mode_t;

typedef struct kc_m7_button_desc {
    uint8_t hw_index;
    const char *id;
    const char *label;
    const char *default_label;
    uint16_t x_milli;
    uint16_t y_milli;
    int dir; /* 0=left, 1=right, 2=up, 3=down */
} kc_m7_button_desc_t;

typedef struct kc_m7_named_u32 {
    uint32_t value;
    const char *id;
    const char *label;
} kc_m7_named_u32_t;

typedef struct kc_m7_hid_key_desc {
    uint8_t hid_code;
    const char *qmk_code;
    const char *label;
} kc_m7_hid_key_desc_t;

typedef struct kc_m7_device_info {
    uint16_t version;
    uint16_t vid;
    uint16_t pid;
    char fr_version[24];
    uint8_t work_mode;
    uint8_t feature_flags[5];
} kc_m7_device_info_t;

typedef struct kc_m7_features {
    bool scroll_support;
    bool debounce_support;
    bool max_and_step_support;
    bool polling_gears_support;
    bool profile_support;
    bool rouse_origin_support;
    bool fps20k_support;
    bool sleep_support;
    bool pair_key_support;
    bool angle_support;
    bool scroll_sustain_support;
    bool dpi_separate_support;
    bool report_rate_separate_support;
    bool report_rate_7level_support;
    bool lod_level_support;
    bool trigger_sense_support;
    bool custom_key_support;
    bool motor_support;
    bool dynamic_dpi_support;
    bool scroll_guard_support;
    bool wireless_enhancement_support;
} kc_m7_features_t;

#define KC_M7_DYN_DPI_POINTS 5U

typedef enum kc_m7_dyn_dpi_mode {
    KC_M7_DYN_CUSTOM = 0,
    KC_M7_DYN_CLASSIC = 1,
    KC_M7_DYN_NATURAL = 2,
    KC_M7_DYN_JUMP = 3
} kc_m7_dyn_dpi_mode_t;

typedef struct kc_m7_dyn_point {
    uint16_t speed; /* 0..200 */
    uint8_t gain;   /* 0..56 (16 = 1.0x, 56 = 3.5x) */
} kc_m7_dyn_point_t;

typedef struct kc_m7_dyn_dpi {
    uint8_t profile;
    bool enabled;
    uint8_t mode;
    uint8_t point_count;
    kc_m7_dyn_point_t points[KC_M7_DYN_DPI_POINTS];
} kc_m7_dyn_dpi_t;

typedef struct kc_m7_scroll_guard {
    bool enabled;
    uint16_t window_ms;
} kc_m7_scroll_guard_t;

typedef struct kc_m7_game_preset {
    const char *name;
    uint16_t dpi_stages[KC_M7_MAX_DPI_STAGES];
    uint8_t active_dpi_stage;
    uint32_t polling_hz;
    uint8_t lod;
    bool motion_sync;
    uint8_t debounce_ms;
} kc_m7_game_preset_t;

typedef struct kc_m7_dpi_config {
    uint8_t active_stage[3];
    uint8_t stage_y[3];
    uint8_t stage_count;
    uint16_t values[KC_M7_MAX_DPI_STAGES];
    uint16_t values_y[KC_M7_MAX_DPI_STAGES];
    bool xy_independent[KC_M7_MAX_DPI_STAGES];
    uint16_t max_dpi;
    uint16_t step_dpi;
} kc_m7_dpi_config_t;

typedef struct kc_m7_polling_config {
    uint8_t active_stage[3];
    uint8_t stage_count;
    uint8_t stage_codes[KC_M7_MAX_POLL_STAGES];
    bool has_separate;
    uint8_t wired_active;
    uint8_t wired_count;
    uint8_t wired_codes[KC_M7_MAX_POLL_STAGES];
    uint8_t wireless_active;
    uint8_t wireless_count;
    uint8_t wireless_codes[KC_M7_MAX_POLL_STAGES];
} kc_m7_polling_config_t;

typedef struct kc_m7_sensor_config {
    uint8_t lod;       /* kc_m7_lod_t: 3=0.7mm, 1=1.0mm, 2=2.0mm */
    bool ripple;
    bool angle_snap;
    bool motion_sync;
    bool scroll_reverse;
    bool fps20k;
    int8_t angle;
    uint8_t lod_level;
    uint8_t lod_count;
} kc_m7_sensor_config_t;

typedef struct kc_m7_base_config {
    uint8_t profile_current;
    uint8_t profile_count;
    uint8_t active_work_mode; /* 0=USB, 1=2.4G, 2=BT */
    kc_m7_dpi_config_t dpi;
    kc_m7_polling_config_t polling;
    kc_m7_sensor_config_t sensor;
    uint8_t debounce_ms;
    uint8_t key_debounce_ms[KC_M7_MAX_DEBOUNCE_KEYS];
    uint8_t sleep_minutes;
    uint8_t battery_pct;
    bool charging;
    uint8_t raw_feat1;
    uint8_t raw_feat2;
    uint8_t raw_feat3;
} kc_m7_base_config_t;

typedef struct kc_m7_key_binding {
    uint8_t button_index;
    uint8_t fun_type;      /* kc_m7_fun_key_t */
    uint32_t mouse_code;   /* EFunKey.Mouse or EFunKey.ShortCut */
    uint8_t modifiers;     /* EFunKey.Keyboard bitmask */
    uint8_t kb_keys[2];    /* up to 2 HID keycodes */
    uint16_t media_code;   /* EFunKey.Media */
    uint8_t loop_op;       /* EFunKey.Dpi / PollingRate (1..3) */
    uint8_t target_profile;/* EFunKey.Profile (0..4) */
    uint8_t game_type;     /* 1=mouse, 2=keyboard */
    uint8_t game_key;      /* mouse bit or HID key */
    uint16_t game_rate_ms;
    uint16_t game_count;
} kc_m7_key_binding_t;

typedef struct kc_m7_macro_event {
    uint8_t kind;          /* kc_m7_macro_ev_kind_t */
    bool press;            /* true=press, false=release (for key/mouse) */
    uint16_t value;        /* HID code, mouse mask (1,2,4,8,16), scroll (1=up,0=down), or delay ms */
} kc_m7_macro_event_t;

typedef struct kc_m7_macro {
    char name[KC_M7_MACRO_NAME_CAP];
    uint8_t loop_mode;     /* kc_m7_macro_loop_mode_t (0..3) */
    uint16_t loop_count;   /* 1..100 */
    uint16_t fixed_delay_ms; /* 0 = keep event delays; >0 = uniform override */
    uint16_t event_count;
    kc_m7_macro_event_t events[KC_M7_MAX_MACRO_EVENTS];
} kc_m7_macro_t;

typedef struct kc_m7_app_rule {
    char exe_name[KC_M7_APP_EXE_CAP];
    uint8_t profile_index;
    bool enabled;
} kc_m7_app_rule_t;

typedef struct kc_m7_assist_config {
    bool enabled;
    uint8_t default_profile;
    bool restore_default;
    uint8_t rule_count;
    kc_m7_app_rule_t rules[KC_M7_MAX_APP_RULES];
} kc_m7_assist_config_t;

#define KC_M7_MAX_QUICK_LAUNCH 12U

typedef struct kc_m7_scroll_enhance {
    bool enabled;
    uint8_t speed_x10;      /* 10..50 (1.0x..5.0x) */
    bool shift_hscroll;
    bool sw_scroll_guard;
    uint16_t guard_window_ms;
} kc_m7_scroll_enhance_t;

typedef struct kc_m7_quick_launch {
    char name[40];
    char target[256];
    bool is_url;
} kc_m7_quick_launch_t;

typedef struct kc_m7_macro_library {
    uint8_t count;
    kc_m7_macro_t macros[KC_M7_MAX_MACROS];
    char profile_names[KC_M7_MAX_PROFILES][KC_M7_PROFILE_NAME_CAP];
    bool left_click_lock;
    kc_m7_assist_config_t assist;
    kc_m7_scroll_enhance_t scroll_enhance;
    uint8_t quick_launch_count;
    kc_m7_quick_launch_t quick_launch[KC_M7_MAX_QUICK_LAUNCH];
} kc_m7_macro_library_t;

typedef struct kc_m7_pair_keys {
    bool supported;
    uint8_t mask;      /* bits 0..4: Left, Middle, Right, Forward, Backward */
    uint8_t hold_sec;
} kc_m7_pair_keys_t;

typedef struct kc_m7_profile_snapshot {
    kc_m7_base_config_t base;
    kc_m7_pair_keys_t pair_keys;
    kc_m7_key_binding_t keys[KC_M7_BUTTON_COUNT];
    bool has_macro[KC_M7_BUTTON_COUNT];
    kc_m7_macro_t macros[KC_M7_BUTTON_COUNT];
    char meta_name[64];
    char meta_author[48];
    char meta_desc[160];
    char meta_tags[64];
    /* Import coverage, independent of the defaults used by legacy decoders. */
    unsigned import_groups;
    bool imported, complete_mapping, complete_per_key, complete_pair;
    uint16_t source_pid;
    uint32_t captured_utc;
    uint8_t source_mode, capability_bytes[3];
    bool source_mapping_unavailable;
    /* Optional settings, when the mouse or the file has them. */
    bool has_curve, has_scroll, has_enhance, has_led, led, wireless_enhance;
    kc_m7_dyn_dpi_t curve;
    kc_m7_scroll_guard_t scroll;
} kc_m7_profile_snapshot_t;

typedef struct kc_m7_macro_pack {
    char name[64];
    char author[48];
    char description[160];
    uint8_t count;
    kc_m7_macro_t macros[KC_M7_MAX_MACROS];
} kc_m7_macro_pack_t;

/* Lookup tables & formatters */
const kc_m7_button_desc_t *kc_m7_buttons(size_t *out_count);
int kc_m7_button_slot_for_index(uint8_t hw_index);
const kc_m7_button_desc_t *kc_m7_find_button(uint8_t hw_index);

#define KC_M7_MAX_LED_DOTS 3U

typedef struct kc_m7_led_info {
    uint8_t count;                      /* 1..3 physical under-mouse LEDs */
    uint32_t rgb[KC_M7_MAX_LED_DOTS];   /* 0xRRGGBB per LED dot (Keychron Launcher exact hex) */
    const char *name;                   /* Full name, e.g. "White + Blue + Red" */
    const char *short_name;             /* Compact pill label, e.g. "W+B+R" */
} kc_m7_led_info_t;

void kc_m7_dpi_stage_led(uint8_t stage_idx, kc_m7_led_info_t *out);
void kc_m7_polling_led_for_hz(uint32_t hz, kc_m7_led_info_t *out);

uint32_t kc_m7_polling_hz_for_code(uint8_t code);
bool kc_m7_polling_code_for_hz(uint32_t hz, uint8_t *out_code);

const kc_m7_hid_key_desc_t *kc_m7_hid_keys(size_t *out_count);
const char *kc_m7_hid_name(uint8_t hid_code);
uint8_t kc_m7_vk_to_hid(uint32_t vk, bool extended);

const kc_m7_named_u32_t *kc_m7_basic_mouse_actions(size_t *out_count);
const kc_m7_named_u32_t *kc_m7_media_actions(size_t *out_count);
const kc_m7_named_u32_t *kc_m7_shortcut_actions(size_t *out_count);
const kc_m7_named_u32_t *kc_m7_game_mouse_keys(size_t *out_count);

void kc_m7_format_modifiers(uint8_t mod_mask, char *out, size_t cap);
void kc_m7_format_binding(const kc_m7_key_binding_t *binding, char *out, size_t cap);

/* ACK parser (0xB4/0xB6 0xE4 <status> <cmd>) */
bool kc_m7_parse_ack(const uint8_t *buf, size_t len, uint8_t *out_status, uint8_t *out_cmd);

/* Request builders (64-byte Windows reports: buf[0]=report_id, buf[1..63]=payload) */
size_t kc_m7_build_device_info_req(uint8_t *buf, size_t cap, uint8_t work_mode);
size_t kc_m7_build_fw_version_req(uint8_t *buf, size_t cap, uint8_t work_mode);
size_t kc_m7_build_base_config_req(uint8_t *buf, size_t cap);
size_t kc_m7_build_dpi_set_req(uint8_t *buf, size_t cap, const kc_m7_dpi_config_t *dpi, uint8_t work_mode);
size_t kc_m7_build_dpi_xy_get_req(uint8_t *buf, size_t cap);
size_t kc_m7_build_dpi_xy_set_req(uint8_t *buf, size_t cap, const kc_m7_dpi_config_t *dpi, uint16_t fw_protocol_ver);
size_t kc_m7_build_polling_set_req(uint8_t *buf, size_t cap, const kc_m7_polling_config_t *poll, uint8_t work_mode);
size_t kc_m7_build_polling_sep_get_req(uint8_t *buf, size_t cap);
size_t kc_m7_build_polling_sep_set_req(uint8_t *buf, size_t cap, const kc_m7_polling_config_t *poll);
size_t kc_m7_build_sensor_set_req(uint8_t *buf, size_t cap, const kc_m7_sensor_config_t *sensor);
size_t kc_m7_build_angle_set_req(uint8_t *buf, size_t cap, bool enable, int8_t angle_deg, bool lod_level_support);
size_t kc_m7_build_debounce_set_req(uint8_t *buf, size_t cap, uint8_t debounce_ms, int key_idx);
size_t kc_m7_build_sleep_get_req(uint8_t *buf, size_t cap);
size_t kc_m7_build_sleep_set_req(uint8_t *buf, size_t cap, uint8_t minutes);
size_t kc_m7_build_pair_keys_get_req(uint8_t *buf, size_t cap);
size_t kc_m7_build_pair_keys_set_req(uint8_t *buf, size_t cap, uint8_t mask, uint8_t hold_sec);
size_t kc_m7_build_profile_set_req(uint8_t *buf, size_t cap, uint8_t prof_idx, uint8_t prof_count);
size_t kc_m7_build_reset_req(uint8_t *buf, size_t cap, bool factory_all, uint8_t prof_idx, uint8_t flags1, uint8_t flags2);
size_t kc_m7_build_key_get_req(uint8_t *buf, size_t cap, uint8_t btn_idx);
size_t kc_m7_build_key_set_req(uint8_t *buf, size_t cap, const kc_m7_key_binding_t *binding);
size_t kc_m7_build_macro_get_req(uint8_t *buf, size_t cap, uint8_t btn_idx);

/* Dynamic DPI / Acceleration Curve, Scroll Guard, Extension & Battery Indicator */
void kc_m7_dyn_dpi_preset(uint8_t mode, kc_m7_dyn_dpi_t *out);
double kc_m7_dyn_dpi_eval(const kc_m7_dyn_dpi_t *cfg, double speed);
size_t kc_m7_build_dyn_dpi_get_req(uint8_t *buf, size_t cap, uint8_t profile);
bool kc_m7_parse_dyn_dpi_resp(const uint8_t *buf, size_t len, kc_m7_dyn_dpi_t *out);
size_t kc_m7_build_dyn_dpi_set_req(uint8_t *buf, size_t cap, const kc_m7_dyn_dpi_t *cfg);
size_t kc_m7_build_dyn_speed_get_req(uint8_t *buf, size_t cap);
bool kc_m7_parse_dyn_speed_resp(const uint8_t *buf, size_t len, uint16_t *out_speed_x10);

size_t kc_m7_build_scroll_guard_get_req(uint8_t *buf, size_t cap, uint8_t profile);
bool kc_m7_parse_scroll_guard_resp(const uint8_t *buf, size_t len, kc_m7_scroll_guard_t *out);
size_t kc_m7_build_scroll_guard_set_req(uint8_t *buf, size_t cap, uint8_t profile, const kc_m7_scroll_guard_t *cfg);

size_t kc_m7_build_ext_get_req(uint8_t *buf, size_t cap, uint8_t ext_id);
size_t kc_m7_build_ext_set_req(uint8_t *buf, size_t cap, uint8_t ext_id, bool enabled);
bool kc_m7_parse_ext_resp(const uint8_t *buf, size_t len, uint8_t ext_id, bool *out_enabled);

size_t kc_m7_build_indication_get_req(uint8_t *buf, size_t cap);
size_t kc_m7_build_indication_set_req(uint8_t *buf, size_t cap, bool enabled);
bool kc_m7_parse_indication_resp(const uint8_t *buf, size_t len, bool *out_enabled);

const kc_m7_game_preset_t *kc_m7_game_presets(size_t *out_count);

/* Response parsers */
bool kc_m7_parse_device_info_resp(const uint8_t *buf, size_t len, kc_m7_device_info_t *out);
bool kc_m7_parse_fw_version_resp(const uint8_t *buf, size_t len, char *out_ver, size_t cap);
bool kc_m7_parse_base_config_resp(const uint8_t *buf, size_t len, kc_m7_base_config_t *out);
void kc_m7_resolve_features(const kc_m7_device_info_t *info, const kc_m7_base_config_t *base, kc_m7_features_t *out);
bool kc_m7_parse_dpi_xy_resp(const uint8_t *buf, size_t len, kc_m7_dpi_config_t *io_dpi, uint16_t fw_protocol_ver);
bool kc_m7_parse_polling_sep_resp(const uint8_t *buf, size_t len, kc_m7_polling_config_t *io_poll);
bool kc_m7_parse_sleep_resp(const uint8_t *buf, size_t len, uint8_t fallback_min, uint8_t *out_min);
bool kc_m7_parse_pair_keys_resp(const uint8_t *buf, size_t len, kc_m7_pair_keys_t *out);
bool kc_m7_parse_key_resp(const uint8_t *buf, size_t len, kc_m7_key_binding_t *out);

/* Sorting & validation helpers */
void kc_m7_sort_dpi_stages(kc_m7_dpi_config_t *dpi, uint8_t work_mode);
void kc_m7_sort_polling_stages(kc_m7_polling_config_t *poll, uint8_t work_mode, bool separate_tab);
size_t kc_m7_popcount_u8(uint8_t v);

/* Macro wire encoding/decoding (short <=62B direct 0xB3, long >62B chunked 0x71) */
bool kc_m7_prepare_macro_for_tx(const kc_m7_macro_t *src, kc_m7_macro_t *dst);
size_t kc_m7_encode_macro_raw(uint8_t btn_idx, const kc_m7_macro_t *macro, uint8_t *out_raw, size_t raw_cap);
size_t kc_m7_build_macro_packets(uint8_t btn_idx,
                                 const kc_m7_macro_t *macro,
                                 uint8_t out_pkts[][KEYCHRON_REPORT_SIZE],
                                 size_t max_pkts);
bool kc_m7_decode_macro_body(const uint8_t *body, size_t body_len, kc_m7_macro_t *out_macro);

/* Local library & profile JSON serialization/parsing */
void kc_m7_macro_library_init(kc_m7_macro_library_t *lib);
void kc_m7_profile_snapshot_init(kc_m7_profile_snapshot_t *snap);

/* App-specific auto-switching (Keychron Assist) helpers */
void kc_m7_assist_normalize_exe(const char *src, char *dst, size_t cap);
bool kc_m7_assist_is_ignored_exe(const char *exe_name);
/** Index of the earlier enabled rule that wins for the same app, or -1 when this rule can take effect. */
int kc_m7_assist_covered_by(const kc_m7_assist_config_t *cfg, int index);
bool kc_m7_assist_match_exe(const kc_m7_assist_config_t *cfg, const char *exe_name, uint8_t *out_profile);
/**
 * Whether Auto-Switch has to ask the mouse for a profile. last_target is the last one asked for (-1 for none)
 * and current the one the mouse reported (-1 when unknown). That report is ignored while settling, because it
 * can be older than the last request.
 */
bool kc_m7_assist_needs_switch(int last_target, int current, uint8_t target, bool settling);

/* Multi-protocol adapters (kc_lite, 8k_nordic, 4k) */
void kc_m7_adapt_req_for_proto(uint8_t *buf, size_t len, kc_mouse_proto_t proto);
void kc_n4k_finalize_pkt(uint8_t pkt[64], uint8_t work_mode);
bool kc_n4k_verify_checksum(const uint8_t pkt[64]);
size_t kc_n4k_build_fw_req(uint8_t pkt[64], uint8_t work_mode);
bool kc_n4k_parse_fw_resp(const uint8_t pkt[64], char *out_ver, size_t cap);
size_t kc_n4k_build_save_req(uint8_t pkt[64], uint8_t work_mode);
size_t kc_n4k_build_power_req(uint8_t pkt[64], uint8_t work_mode);
bool kc_4k_parse_power_resp(const uint8_t pkt[64], uint8_t *out_pct, bool *out_chg, uint8_t *out_prof, uint8_t *out_rate_max);
size_t kc_4k_build_recv_req(uint8_t pkt[64]);
bool kc_4k_parse_recv_resp(const uint8_t pkt[64], uint16_t *out_pid, bool *out_conn);
size_t kc_4k_build_base_get_req(uint8_t pkt[64], uint8_t work_mode);
bool kc_4k_parse_base_resp(const uint8_t pkt[64], kc_m7_base_config_t *out);
size_t kc_4k_build_base_set_req(uint8_t pkt[64], uint8_t work_mode, const kc_m7_base_config_t *cfg);

bool kc_nordic_parse_power_resp(const uint8_t pkt[64],
                                uint16_t *out_vid,
                                uint16_t *out_pid,
                                bool *out_conn,
                                uint8_t *out_pct,
                                bool *out_chg,
                                uint8_t *out_prof,
                                uint8_t *out_dpi_idx,
                                uint16_t *out_dpi_x,
                                uint8_t *out_rate_max);
size_t kc_nordic_build_sensor_get_req(uint8_t pkt[64], uint8_t work_mode);
bool kc_nordic_parse_sensor_resp(const uint8_t pkt[64], kc_m7_base_config_t *io_cfg);
size_t kc_nordic_build_sensor_set_req(uint8_t pkt[64], uint8_t work_mode, const kc_m7_base_config_t *cfg);
size_t kc_nordic_build_system_get_req(uint8_t pkt[64], uint8_t work_mode);
bool kc_nordic_parse_system_resp(const uint8_t pkt[64], bool sep_rates, kc_m7_base_config_t *io_cfg);
size_t kc_nordic_build_system_set_req(uint8_t pkt[64], uint8_t work_mode, bool sep_rates, const kc_m7_base_config_t *cfg);

size_t kc_n4k_build_profile_set_req(uint8_t pkt[64], uint8_t work_mode, bool is_nordic, uint8_t prof_idx);
size_t kc_n4k_build_reset_req(uint8_t pkt[64], uint8_t work_mode, bool factory_all, uint8_t section_mask, uint8_t sub);

bool kc_m7_profile_to_json(const kc_m7_profile_snapshot_t *snap, char *out, size_t cap, size_t *out_len);
bool kc_m7_profile_from_json(const char *json, size_t len, kc_m7_profile_snapshot_t *out);

void kc_m7_macro_pack_init(kc_m7_macro_pack_t *pack);
bool kc_m7_macro_pack_to_json(const kc_m7_macro_pack_t *pack, char *out, size_t cap, size_t *out_len);
bool kc_m7_macro_pack_from_json(const char *json, size_t len, kc_m7_macro_pack_t *out);

bool kc_m7_library_to_json(const kc_m7_macro_library_t *lib, char *out, size_t cap, size_t *out_len);
bool kc_m7_library_from_json(const char *json, size_t len, kc_m7_macro_library_t *out);

#define KC_M7_DPI_SLIDER_MAX 1000U

/** Map DPI value to ergonomic piecewise-linear slider position in [0, KC_M7_DPI_SLIDER_MAX]. */
uint16_t kc_m7_dpi_to_slider(uint16_t dpi, uint16_t min_dpi, uint16_t max_dpi);

/** Map ergonomic slider position in [0, KC_M7_DPI_SLIDER_MAX] back to step-snapped DPI. */
uint16_t kc_m7_slider_to_dpi(uint16_t pos, uint16_t min_dpi, uint16_t max_dpi, uint16_t step_dpi);

#endif /* KEYCHRON_M7_PROTOCOL_H */

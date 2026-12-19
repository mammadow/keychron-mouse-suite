#ifndef KEYCHRON_AIM_CALIB_H
#define KEYCHRON_AIM_CALIB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KC_AIM_SECTORS         16U
#define KC_AIM_CALIB_TRIALS    32U
#define KC_AIM_MAX_SWIPES      32U
#define KC_AIM_MAX_FLICKS      128U
#define KC_AIM_AB_TRIALS       24U
#define KC_AIM_MAX_RA_DEVICES  8U
#define KC_AIM_PI              3.14159265358979323846

typedef struct kc_aim_swipe {
    double dx;
    double dy;
    double angle_deg;
} kc_aim_swipe_t;

typedef struct kc_aim_flick {
    double target_angle_deg;
    double target_dist_px;
    double primary_ratio;      /* primary radial travel / target_dist_px */
    double lateral_err_deg;    /* signed angular error (+ = clockwise in screen coords) */
    double total_time_ms;
    double correction_time_ms; /* time from primary flick endpoint to click hit */
    uint32_t clicks_needed;
    double peak_speed_cps;     /* raw counts/sec peak */
} kc_aim_flick_t;

typedef struct kc_aim_params {
    double rotation_deg;
    double gain_right;
    double gain_left;
    double gain_down;
    double gain_up;
} kc_aim_params_t;

typedef struct kc_ra_profile_fields {
    double output_dpi;
    double yx_ratio;
    double lr_ratio;
    double ud_ratio;
    double rotation_deg;
} kc_ra_profile_fields_t;

typedef struct kc_aim_transform {
    kc_ra_profile_fields_t cfg;
    double cos_rot;
    double sin_rot;
    double carry_x;
    double carry_y;
} kc_aim_transform_t;

typedef struct kc_aim_analysis {
    bool valid;
    uint32_t swipe_count;
    uint32_t flick_count;
    double swipe_tilt_deg;
    double flick_lateral_deg;
    double mean_time_ms;
    double mean_corr_ms;
    double mean_abs_err_pct;
    double first_shot_acc_pct;
    uint32_t sector_count[KC_AIM_SECTORS];
    double sector_ratio[KC_AIM_SECTORS];
    double sector_time_ms[KC_AIM_SECTORS];
    double sector_corr_ms[KC_AIM_SECTORS];
    kc_aim_params_t fitted;
} kc_aim_analysis_t;

typedef struct kc_aim_ab_trial_spec {
    double angle_deg;
    bool use_calibrated;
} kc_aim_ab_trial_spec_t;

typedef struct kc_aim_ab_summary {
    bool valid;
    uint32_t baseline_count;
    uint32_t calib_count;
    double base_time_ms;
    double cal_time_ms;
    double base_corr_ms;
    double cal_corr_ms;
    double base_err_pct;
    double cal_err_pct;
    double base_acc_pct;
    double cal_acc_pct;
    double time_delta_ms;
    double time_delta_pct;
    double err_delta_pct;
    int verdict; /* 1 = calibrated better, -1 = baseline better, 0 = inconclusive */
} kc_aim_ab_summary_t;

typedef struct kc_ra_device_entry {
    char name[128];
    char id[200];
} kc_ra_device_entry_t;

typedef struct kc_aim_persist {
    kc_aim_analysis_t analysis;
    kc_aim_ab_summary_t ab;
    uint8_t strength_pct; /* 0..100 */
    bool rotation_only;
    bool m7_only;
    char writer_path[780];
} kc_aim_persist_t;

/* RawAccel v1.7.x kernel IOCTL binary layout sizes (x64 default alignment). */
#define KC_RA_V17_BASE_SIZE     40U
#define KC_RA_V17_MOD_SIZE      5184U
#define KC_RA_V17_DEV_SIZE      1456U
#define KC_RA_MAX_PROFILES      64U
#define KC_RA_MAX_DEVICES       256U
#define KC_RA_MAX_BLOB_BYTES    (1024U * 1024U)

typedef enum kc_ra_accel_mode {
    KC_RA_ACCEL_CLASSIC = 0,
    KC_RA_ACCEL_JUMP = 1,
    KC_RA_ACCEL_NATURAL = 2,
    KC_RA_ACCEL_SYNCHRONOUS = 3,
    KC_RA_ACCEL_POWER = 4,
    KC_RA_ACCEL_LOOKUP = 5,
    KC_RA_ACCEL_NOACCEL = 6,
    KC_RA_ACCEL_UNKNOWN = 7
} kc_ra_accel_mode_t;

typedef enum kc_ra_driver_state {
    KC_RA_DRV_NOT_INSTALLED = 0,
    KC_RA_DRV_UNSUPPORTED_VER,
    KC_RA_DRV_EMPTY,
    KC_RA_DRV_BYPASSED_M7,
    KC_RA_DRV_IDENTITY_1TO1,
    KC_RA_DRV_ACTIVE
} kc_ra_driver_state_t;

typedef struct kc_ra_live_info {
    bool driver_installed;
    bool has_version;
    int32_t ver_major;
    int32_t ver_minor;
    int32_t ver_patch;
    bool live_read_ok;
    kc_ra_driver_state_t state;
    uint32_t profile_count;
    uint32_t device_count;
    uint32_t m7_enabled_devices;
    uint32_t other_enabled_devices;
    bool default_disabled;
    bool m7_only_scope;
    bool whole_accel;
    bool clamp_speed;
    bool has_output_smoothing;
    kc_ra_accel_mode_t accel_x_mode;
    kc_ra_accel_mode_t accel_y_mode;
    int32_t input_dpi;
    double effective_sens_mult;
    double snap_deg;
    kc_ra_profile_fields_t cfg;
    char profile_name[128];
} kc_ra_live_info_t;

const char *kc_ra_accel_mode_name(kc_ra_accel_mode_t mode);
const char *kc_ra_driver_state_name(kc_ra_driver_state_t state);
bool kc_ra_is_identity_cfg(const kc_ra_profile_fields_t *cfg);
bool kc_ra_parse_driver_blob(const uint8_t *buf,
                             size_t len,
                             int32_t ver_major,
                             int32_t ver_minor,
                             int32_t ver_patch,
                             kc_ra_live_info_t *out);
bool kc_ra_live_matches_aim(const kc_ra_live_info_t *live,
                            const kc_ra_profile_fields_t *target,
                            bool target_m7_only);

void kc_aim_params_init(kc_aim_params_t *p);
void kc_aim_persist_init(kc_aim_persist_t *st);

void kc_aim_params_to_rawaccel(const kc_aim_params_t *p,
                               uint8_t strength_pct,
                               bool rotation_only,
                               kc_ra_profile_fields_t *out);

void kc_aim_transform_init(kc_aim_transform_t *tf, const kc_ra_profile_fields_t *cfg);
void kc_aim_transform_reset_carry(kc_aim_transform_t *tf);
void kc_aim_transform_apply(kc_aim_transform_t *tf, double dx, double dy, double *out_dx, double *out_dy);

bool kc_aim_analyze(const kc_aim_swipe_t *swipes,
                    size_t n_swipes,
                    const kc_aim_flick_t *flicks,
                    size_t n_flicks,
                    kc_aim_analysis_t *out);

void kc_aim_generate_calib_angles(uint32_t seed, double out_angles[KC_AIM_CALIB_TRIALS]);
void kc_aim_generate_ab_schedule(uint32_t seed, kc_aim_ab_trial_spec_t out_sched[KC_AIM_AB_TRIALS]);

bool kc_aim_ab_summarize(const kc_aim_ab_trial_spec_t *sched,
                         const kc_aim_flick_t *results,
                         size_t count,
                         kc_aim_ab_summary_t *out);

typedef struct kc_aim_swipe_tracker {
    double dx;
    double dy;
    double rev_dx;
    int sign;
    double last_ms;
    bool has_last;
} kc_aim_swipe_tracker_t;

typedef struct kc_aim_flick_tracker {
    double ema_rad_speed;
    double peak_ema_speed;
    double ema_cps;
    double peak_cps;
    double prev_proj_px;
    double max_proj_px;
    double last_ms;
    bool has_last;
    double decel_start_ms;
    bool decel_active;
    bool primary_locked;
    double primary_proj_px;
    double primary_px_x;
    double primary_px_y;
    double primary_time_ms;
} kc_aim_flick_tracker_t;

void kc_aim_swipe_tracker_reset(kc_aim_swipe_tracker_t *tr);
bool kc_aim_swipe_tracker_feed(kc_aim_swipe_tracker_t *tr,
                                 double raw_dx,
                                 double raw_dy,
                                 double now_ms,
                                 double min_counts,
                                 kc_aim_swipe_t *out_swipe);
bool kc_aim_swipe_tracker_flush(kc_aim_swipe_tracker_t *tr,
                                  double min_counts,
                                  kc_aim_swipe_t *out_swipe);

void kc_aim_flick_tracker_reset(kc_aim_flick_tracker_t *tr, double spawn_ms);
void kc_aim_flick_tracker_feed(kc_aim_flick_tracker_t *tr,
                               double raw_dx,
                               double raw_dy,
                               double cur_x,
                               double cur_y,
                               double center_x,
                               double center_y,
                               double target_angle_deg,
                               double target_dist_px,
                               double now_ms,
                               double spawn_ms);

bool kc_aim_rawaccel_to_json(const kc_ra_profile_fields_t *cfg,
                             const char *profile_name,
                             bool target_devices_only,
                             const kc_ra_device_entry_t *devices,
                             size_t device_count,
                             char *out,
                             size_t cap,
                             size_t *out_len);

bool kc_aim_persist_to_json(const kc_aim_persist_t *st, char *out, size_t cap, size_t *out_len);
bool kc_aim_persist_from_json(const char *json, size_t len, kc_aim_persist_t *out);

#define KC_HZ_HIST_LEN         120U
#define KC_HZ_BTN_COUNT        5U
#define KC_HZ_BOUNCE_THRESH_MS 30.0

typedef struct kc_hz_meter {
    uint32_t bucket_counts[4];
    double bucket_ms[4];
    uint8_t bucket_idx;
    uint8_t bucket_filled;
    uint32_t cur_bucket_count;
    double cur_bucket_start_ms;

    double hist_hz[KC_HZ_HIST_LEN];
    size_t hist_count;
    size_t hist_head;

    double current_hz;
    double peak_hz;
    double avg_active_hz;
    double active_hz_sum;
    uint64_t active_ticks;

    double min_dt_ms;
    double max_dt_ms;
    double dt_mean_ms;
    double dt_m2;
    uint64_t dt_count;
    uint64_t total_moves;
    bool has_last_move;
    double last_move_ms;

    uint32_t click_count[KC_HZ_BTN_COUNT];
    uint32_t bounce_count[KC_HZ_BTN_COUNT];
    double min_click_dt_ms[KC_HZ_BTN_COUNT];
    double last_click_dt_ms[KC_HZ_BTN_COUNT];
    double last_click_ms[KC_HZ_BTN_COUNT];
    bool has_last_click[KC_HZ_BTN_COUNT];
} kc_hz_meter_t;

void kc_hz_meter_init(kc_hz_meter_t *m, double now_ms);
void kc_hz_meter_record_move(kc_hz_meter_t *m, double now_ms);
void kc_hz_meter_record_click(kc_hz_meter_t *m, uint8_t btn_idx, double now_ms);
void kc_hz_meter_tick(kc_hz_meter_t *m, double now_ms);
double kc_hz_meter_jitter_ms(const kc_hz_meter_t *m);

#endif /* KEYCHRON_AIM_CALIB_H */

#include "aim_calib.h"
#include "protocol.h"

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static double kc_clamp_d(double v, double lo, double hi, double def) {
    if (!isfinite(v)) return def;
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static double kc_sanitize_d(double v, double lo, double hi, double def) {
    return kc_clamp_d(v, lo, hi, def);
}

static void kc_sort_doubles(double *arr, size_t n) {
    for (size_t i = 0U; i + 1U < n; ++i) {
        for (size_t k = i + 1U; k < n; ++k) {
            if (arr[k] < arr[i]) {
                double tmp = arr[i];
                arr[i] = arr[k];
                arr[k] = tmp;
            }
        }
    }
}

static double kc_median_sorted(const double *sorted, size_t n) {
    if (!sorted || n == 0U) {
        return 0.0;
    }
    if ((n & 1U) != 0U) {
        return sorted[n / 2U];
    }
    return 0.5 * (sorted[n / 2U - 1U] + sorted[n / 2U]);
}

static uint32_t kc_xorshift32(uint32_t *state) {
    uint32_t x = *state;
    if (x == 0U) {
        x = 0x6D2B79F5U;
    }
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

void kc_aim_params_init(kc_aim_params_t *p) {
    if (!p) return;
    p->rotation_deg = 0.0;
    p->gain_right = 1.0;
    p->gain_left = 1.0;
    p->gain_down = 1.0;
    p->gain_up = 1.0;
}

void kc_aim_persist_init(kc_aim_persist_t *st) {
    if (!st) return;
    memset(st, 0, sizeof(*st));
    for (size_t i = 0U; i < KC_AIM_SECTORS; ++i) {
        st->analysis.sector_ratio[i] = 1.0;
    }
    kc_aim_params_init(&st->analysis.fitted);
    st->strength_pct = 60U;
    st->rotation_only = false;
    st->m7_only = true;
}

void kc_aim_params_to_rawaccel(const kc_aim_params_t *p,
                               uint8_t strength_pct,
                               bool rotation_only,
                               kc_ra_profile_fields_t *out) {
    if (!out) return;

    kc_aim_params_t def;
    kc_aim_params_init(&def);
    if (!p) p = &def;

    uint8_t clamped_pct = (strength_pct <= 100U) ? strength_pct : 100U;
    double s = (double)clamped_pct / 100.0;
    double rot = kc_clamp_d(p->rotation_deg, -25.0, 25.0, 0.0) * s;

    if (rotation_only || s <= 0.0) {
        out->output_dpi = 1000.0;
        out->yx_ratio = 1.0;
        out->lr_ratio = 1.0;
        out->ud_ratio = 1.0;
        out->rotation_deg = rot;
        return;
    }

    double gR = exp(s * log(kc_clamp_d(p->gain_right, 0.75, 1.35, 1.0)));
    double gL = exp(s * log(kc_clamp_d(p->gain_left,  0.75, 1.35, 1.0)));
    double gD = exp(s * log(kc_clamp_d(p->gain_down,  0.75, 1.35, 1.0)));
    double gU = exp(s * log(kc_clamp_d(p->gain_up,    0.75, 1.35, 1.0)));

    double hmean = sqrt(gR * gL);
    if (hmean > 0.0 && isfinite(hmean)) {
        gR /= hmean;
        gL /= hmean;
        gD /= hmean;
        gU /= hmean;
    }

    out->output_dpi = 1000.0 * gR;
    out->yx_ratio = gD / gR;
    out->lr_ratio = gL / gR;
    out->ud_ratio = gU / gD;
    out->rotation_deg = rot;
}

void kc_aim_transform_init(kc_aim_transform_t *tf, const kc_ra_profile_fields_t *cfg) {
    if (!tf) return;
    if (cfg) {
        tf->cfg.output_dpi = kc_sanitize_d(cfg->output_dpi, 50.0, 100000.0, 1000.0);
        tf->cfg.yx_ratio = kc_sanitize_d(cfg->yx_ratio, 0.25, 4.0, 1.0);
        tf->cfg.lr_ratio = kc_sanitize_d(cfg->lr_ratio, 0.25, 4.0, 1.0);
        tf->cfg.ud_ratio = kc_sanitize_d(cfg->ud_ratio, 0.25, 4.0, 1.0);
        tf->cfg.rotation_deg = kc_sanitize_d(cfg->rotation_deg, -45.0, 45.0, 0.0);
    } else {
        tf->cfg.output_dpi = 1000.0;
        tf->cfg.yx_ratio = 1.0;
        tf->cfg.lr_ratio = 1.0;
        tf->cfg.ud_ratio = 1.0;
        tf->cfg.rotation_deg = 0.0;
    }
    double rad = tf->cfg.rotation_deg * KC_AIM_PI / 180.0;
    tf->cos_rot = cos(rad);
    tf->sin_rot = sin(rad);
    tf->carry_x = 0.0;
    tf->carry_y = 0.0;
}

void kc_aim_transform_reset_carry(kc_aim_transform_t *tf) {
    if (!tf) return;
    tf->carry_x = 0.0;
    tf->carry_y = 0.0;
}

void kc_aim_transform_apply(kc_aim_transform_t *tf, double dx, double dy, double *out_dx, double *out_dy) {
    if (!tf || !out_dx || !out_dy) return;
    if (!isfinite(dx) || !isfinite(dy)) {
        *out_dx = 0.0;
        *out_dy = 0.0;
        return;
    }

    double rx = dx * tf->cos_rot - dy * tf->sin_rot;
    double ry = dx * tf->sin_rot + dy * tf->cos_rot;

    double adj = tf->cfg.output_dpi / 1000.0;
    rx *= adj;
    ry *= adj * tf->cfg.yx_ratio;

    if (rx < 0.0) rx *= tf->cfg.lr_ratio;
    if (ry < 0.0) ry *= tf->cfg.ud_ratio;

    double cx = rx + tf->carry_x;
    double cy = ry + tf->carry_y;
    if (isfinite(cx) && isfinite(cy) && fabs(cx) < 1e9 && fabs(cy) < 1e9) {
        long ix = (long)cx;
        long iy = (long)cy;
        double rem_x = cx - (double)ix;
        double rem_y = cy - (double)iy;
        if (fabs(rem_x) < 1.0 && fabs(rem_y) < 1.0) {
            tf->carry_x = rem_x;
            tf->carry_y = rem_y;
            *out_dx = (double)ix;
            *out_dy = (double)iy;
            return;
        }
    }
    *out_dx = isfinite(rx) ? rx : 0.0;
    *out_dy = isfinite(ry) ? ry : 0.0;
}

bool kc_aim_analyze(const kc_aim_swipe_t *swipes,
                    size_t n_swipes,
                    const kc_aim_flick_t *flicks,
                    size_t n_flicks,
                    kc_aim_analysis_t *out) {
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    for (size_t i = 0U; i < KC_AIM_SECTORS; ++i) {
        out->sector_ratio[i] = 1.0;
    }
    kc_aim_params_init(&out->fitted);

    if ((!swipes || n_swipes == 0U) && (!flicks || n_flicks == 0U)) {
        return false;
    }

    if (n_swipes > KC_AIM_MAX_SWIPES) n_swipes = KC_AIM_MAX_SWIPES;
    if (n_flicks > KC_AIM_MAX_FLICKS) n_flicks = KC_AIM_MAX_FLICKS;

    double swipe_angles[KC_AIM_MAX_SWIPES];
    size_t valid_swipes = 0U;
    if (swipes) {
        for (size_t i = 0U; i < n_swipes; ++i) {
            double ang = swipes[i].angle_deg;
            if (isfinite(ang) && fabs(ang) <= 35.0) {
                swipe_angles[valid_swipes++] = ang;
            }
        }
    }
    out->swipe_count = (uint32_t)valid_swipes;
    if (valid_swipes > 0U) {
        kc_sort_doubles(swipe_angles, valid_swipes);
        out->swipe_tilt_deg = kc_median_sorted(swipe_angles, valid_swipes);
    }

    double lat_errs[KC_AIM_MAX_FLICKS];
    size_t valid_flicks = 0U;
    double sum_t = 0.0;
    double sum_c = 0.0;
    double sum_abs_err = 0.0;
    uint32_t first_hits = 0U;

    double wR = 0.0, wL = 0.0, wD = 0.0, wU = 0.0;
    double logR = 0.0, logL = 0.0, logD = 0.0, logU = 0.0;
    double sum_ratio_sec[KC_AIM_SECTORS] = {0};
    double sum_time_sec[KC_AIM_SECTORS] = {0};
    double sum_corr_sec[KC_AIM_SECTORS] = {0};

    if (flicks) {
        for (size_t i = 0U; i < n_flicks; ++i) {
            const kc_aim_flick_t *f = &flicks[i];
            if (!isfinite(f->target_angle_deg) || !isfinite(f->primary_ratio) ||
                !isfinite(f->lateral_err_deg) || !isfinite(f->total_time_ms) ||
                !isfinite(f->correction_time_ms)) {
                continue;
            }

            double deg = fmod(f->target_angle_deg, 360.0);
            if (deg < 0.0) deg += 360.0;
            size_t sec = (size_t)((int)floor((deg + 11.25) / 22.5) % (int)KC_AIM_SECTORS);

            double pr = kc_clamp_d(f->primary_ratio, 0.50, 1.80, 1.0);
            double tm = (f->total_time_ms >= 0.0) ? f->total_time_ms : 0.0;
            double cm = (f->correction_time_ms >= 0.0) ? f->correction_time_ms : 0.0;

            out->sector_count[sec]++;
            sum_ratio_sec[sec] += pr;
            sum_time_sec[sec] += tm;
            sum_corr_sec[sec] += cm;

            sum_t += tm;
            sum_c += cm;
            sum_abs_err += fabs(pr - 1.0) * 100.0;
            if (f->clicks_needed == 1U) {
                first_hits++;
            }

            lat_errs[valid_flicks++] = kc_clamp_d(f->lateral_err_deg, -35.0, 35.0, 0.0);

            /* Ridge-regularized cosine-squared directional log-gain fit */
            double r_fit = kc_clamp_d(pr, 0.65, 1.50, 1.0);
            double lg = log(1.0 / r_fit);
            double rad = deg * KC_AIM_PI / 180.0;
            double ux = cos(rad);
            double uy = sin(rad);
            double wx = ux * ux;
            double wy = uy * uy;

            if (ux >= 0.0) {
                wR += wx;
                logR += wx * lg;
            } else {
                wL += wx;
                logL += wx * lg;
            }
            if (uy >= 0.0) {
                wD += wy;
                logD += wy * lg;
            } else {
                wU += wy;
                logU += wy * lg;
            }
        }
    }

    out->flick_count = (uint32_t)valid_flicks;
    if (valid_flicks > 0U) {
        double dn = (double)valid_flicks;
        out->mean_time_ms = sum_t / dn;
        out->mean_corr_ms = sum_c / dn;
        out->mean_abs_err_pct = sum_abs_err / dn;
        out->first_shot_acc_pct = 100.0 * (double)first_hits / dn;

        kc_sort_doubles(lat_errs, valid_flicks);
        out->flick_lateral_deg = kc_median_sorted(lat_errs, valid_flicks);

        for (size_t s = 0U; s < KC_AIM_SECTORS; ++s) {
            if (out->sector_count[s] > 0U) {
                double sc = (double)out->sector_count[s];
                out->sector_ratio[s] = sum_ratio_sec[s] / sc;
                out->sector_time_ms[s] = sum_time_sec[s] / sc;
                out->sector_corr_ms[s] = sum_corr_sec[s] / sc;
            }
        }

        const double lambda = 2.0;
        double gR = kc_clamp_d(exp(logR / (wR + lambda)), 0.75, 1.35, 1.0);
        double gL = kc_clamp_d(exp(logL / (wL + lambda)), 0.75, 1.35, 1.0);
        double gD = kc_clamp_d(exp(logD / (wD + lambda)), 0.75, 1.35, 1.0);
        double gU = kc_clamp_d(exp(logU / (wU + lambda)), 0.75, 1.35, 1.0);

        double hmean = sqrt(gR * gL);
        if (hmean > 0.0 && isfinite(hmean)) {
            gR = kc_clamp_d(gR / hmean, 0.75, 1.35, 1.0);
            gL = kc_clamp_d(gL / hmean, 0.75, 1.35, 1.0);
            gD = kc_clamp_d(gD / hmean, 0.75, 1.35, 1.0);
            gU = kc_clamp_d(gU / hmean, 0.75, 1.35, 1.0);
        }

        out->fitted.gain_right = gR;
        out->fitted.gain_left = gL;
        out->fitted.gain_down = gD;
        out->fitted.gain_up = gU;
    }

    if (valid_swipes >= 3U) {
        out->fitted.rotation_deg = kc_clamp_d(-out->swipe_tilt_deg, -25.0, 25.0, 0.0);
    } else if (valid_flicks >= 8U) {
        out->fitted.rotation_deg = kc_clamp_d(-out->flick_lateral_deg, -25.0, 25.0, 0.0);
    }

    out->valid = (valid_swipes >= 3U || valid_flicks >= 8U);
    return out->valid;
}

void kc_aim_generate_calib_angles(uint32_t seed, double out_angles[KC_AIM_CALIB_TRIALS]) {
    if (!out_angles) return;
    uint32_t rng = seed ? seed : 0x12345678U;
    for (size_t round = 0U; round < 2U; ++round) {
        size_t base = round * KC_AIM_SECTORS;
        for (size_t i = 0U; i < KC_AIM_SECTORS; ++i) {
            out_angles[base + i] = (double)i * 22.5;
        }
        for (size_t i = KC_AIM_SECTORS - 1U; i > 0U; --i) {
            size_t swap_idx = (size_t)(kc_xorshift32(&rng) % (uint32_t)(i + 1U));
            double tmp = out_angles[base + i];
            out_angles[base + i] = out_angles[base + swap_idx];
            out_angles[base + swap_idx] = tmp;
        }
    }
}

void kc_aim_generate_ab_schedule(uint32_t seed, kc_aim_ab_trial_spec_t out_sched[KC_AIM_AB_TRIALS]) {
    if (!out_sched) return;
    uint32_t rng = seed ? seed : 0x9E3779B9U;

    double angles[KC_AIM_AB_TRIALS / 2U];
    for (size_t i = 0U; i < KC_AIM_AB_TRIALS / 2U; ++i) {
        angles[i] = (double)i * 30.0;
    }
    for (size_t i = (KC_AIM_AB_TRIALS / 2U) - 1U; i > 0U; --i) {
        size_t swap_idx = (size_t)(kc_xorshift32(&rng) % (uint32_t)(i + 1U));
        double tmp = angles[i];
        angles[i] = angles[swap_idx];
        angles[swap_idx] = tmp;
    }

    for (size_t i = 0U; i < KC_AIM_AB_TRIALS / 2U; ++i) {
        bool cal_first = (kc_xorshift32(&rng) & 1U) != 0U;
        out_sched[2U * i].angle_deg = angles[i];
        out_sched[2U * i].use_calibrated = cal_first;
        out_sched[2U * i + 1U].angle_deg = angles[i];
        out_sched[2U * i + 1U].use_calibrated = !cal_first;
    }
}

bool kc_aim_ab_summarize(const kc_aim_ab_trial_spec_t *sched,
                         const kc_aim_flick_t *results,
                         size_t count,
                         kc_aim_ab_summary_t *out) {
    if (!sched || !results || !out || count == 0U) {
        return false;
    }
    memset(out, 0, sizeof(*out));

    double b_time = 0.0, c_time = 0.0;
    double b_corr = 0.0, c_corr = 0.0;
    double b_err = 0.0, c_err = 0.0;
    uint32_t b_hit = 0U, c_hit = 0U;

    for (size_t i = 0U; i < count; ++i) {
        if (!isfinite(results[i].total_time_ms) ||
            !isfinite(results[i].correction_time_ms) ||
            !isfinite(results[i].primary_ratio)) {
            continue;
        }
        double tm = (results[i].total_time_ms >= 0.0) ? results[i].total_time_ms : 0.0;
        double cm = (results[i].correction_time_ms >= 0.0) ? results[i].correction_time_ms : 0.0;
        double pr = kc_clamp_d(results[i].primary_ratio, 0.50, 1.80, 1.0);
        double ae = fabs(pr - 1.0) * 100.0;
        uint32_t hit1 = (results[i].clicks_needed == 1U) ? 1U : 0U;

        if (sched[i].use_calibrated) {
            out->calib_count++;
            c_time += tm;
            c_corr += cm;
            c_err += ae;
            c_hit += hit1;
        } else {
            out->baseline_count++;
            b_time += tm;
            b_corr += cm;
            b_err += ae;
            b_hit += hit1;
        }
    }

    if (out->baseline_count == 0U || out->calib_count == 0U) {
        return false;
    }

    double nb = (double)out->baseline_count;
    double nc = (double)out->calib_count;

    out->base_time_ms = b_time / nb;
    out->cal_time_ms = c_time / nc;
    out->base_corr_ms = b_corr / nb;
    out->cal_corr_ms = c_corr / nc;
    out->base_err_pct = b_err / nb;
    out->cal_err_pct = c_err / nc;
    out->base_acc_pct = 100.0 * (double)b_hit / nb;
    out->cal_acc_pct = 100.0 * (double)c_hit / nc;

    out->time_delta_ms = out->cal_time_ms - out->base_time_ms;
    out->time_delta_pct = (out->base_time_ms > 1.0)
        ? (100.0 * out->time_delta_ms / out->base_time_ms) : 0.0;
    out->err_delta_pct = out->cal_err_pct - out->base_err_pct;

    if ((out->time_delta_ms <= -12.0 && out->err_delta_pct <= 1.5) ||
        (out->err_delta_pct <= -2.0 && out->time_delta_ms <= 8.0)) {
        out->verdict = 1;
    } else if ((out->time_delta_ms >= 12.0 && out->err_delta_pct >= -1.5) ||
               (out->err_delta_pct >= 2.0 && out->time_delta_ms >= -8.0)) {
        out->verdict = -1;
    } else {
        out->verdict = 0;
    }

    out->valid = true;
    return true;
}

/* ---- Pure 8000 Hz-Safe Ballistic & Swipe Trackers ---- */

static bool kc_build_swipe_record(double dx, double dy, kc_aim_swipe_t *out) {
    if (!out || fabs(dx) < 1.0) {
        return false;
    }
    double sx = (dx >= 0.0) ? dx : -dx;
    double sy = (dx >= 0.0) ? dy : -dy;
    double ang = atan2(sy, sx) * 180.0 / KC_AIM_PI;
    if (!isfinite(ang) || fabs(ang) > 35.0) {
        return false;
    }
    out->dx = dx;
    out->dy = dy;
    out->angle_deg = ang;
    return true;
}

void kc_aim_swipe_tracker_reset(kc_aim_swipe_tracker_t *tr) {
    if (!tr) return;
    memset(tr, 0, sizeof(*tr));
}

bool kc_aim_swipe_tracker_flush(kc_aim_swipe_tracker_t *tr,
                                  double min_counts,
                                  kc_aim_swipe_t *out_swipe) {
    if (!tr) return false;
    bool ok = false;
    if (fabs(tr->dx) >= min_counts && out_swipe) {
        ok = kc_build_swipe_record(tr->dx, tr->dy, out_swipe);
    }
    tr->dx = 0.0;
    tr->dy = 0.0;
    tr->rev_dx = 0.0;
    tr->sign = 0;
    return ok;
}

bool kc_aim_swipe_tracker_feed(kc_aim_swipe_tracker_t *tr,
                                 double raw_dx,
                                 double raw_dy,
                                 double now_ms,
                                 double min_counts,
                                 kc_aim_swipe_t *out_swipe) {
    if (!tr || !isfinite(raw_dx) || !isfinite(raw_dy) || !isfinite(now_ms)) {
        return false;
    }
    if (raw_dx == 0.0 && raw_dy == 0.0) {
        return false;
    }

    bool committed = false;
    double idle_ms = tr->has_last ? (now_ms - tr->last_ms) : 0.0;
    if (idle_ms > 110.0 && fabs(tr->dx) >= min_counts) {
        committed = kc_aim_swipe_tracker_flush(tr, min_counts, out_swipe);
    }

    int cur_sign = (raw_dx > 0.0) ? 1 : ((raw_dx < 0.0) ? -1 : 0);
    double rev_thresh = (min_counts * 0.12 > 12.0) ? (min_counts * 0.12) : 12.0;

    if (tr->sign != 0 && cur_sign != 0 && cur_sign != tr->sign && fabs(tr->dx) >= min_counts) {
        tr->rev_dx += fabs(raw_dx);
        if (tr->rev_dx >= rev_thresh) {
            if (!committed) {
                committed = kc_aim_swipe_tracker_flush(tr, min_counts, out_swipe);
            } else {
                tr->dx = 0.0;
                tr->dy = 0.0;
                tr->rev_dx = 0.0;
                tr->sign = 0;
            }
        }
    } else if (cur_sign == tr->sign) {
        tr->rev_dx = 0.0;
    }

    if (tr->sign == 0 && cur_sign != 0) {
        tr->sign = cur_sign;
    }
    if (cur_sign == 0 || cur_sign == tr->sign || fabs(tr->dx) < min_counts) {
        tr->dx += raw_dx;
        tr->dy += raw_dy;
    }
    tr->last_ms = now_ms;
    tr->has_last = true;
    return committed;
}

void kc_aim_flick_tracker_reset(kc_aim_flick_tracker_t *tr, double spawn_ms) {
    if (!tr) return;
    memset(tr, 0, sizeof(*tr));
    tr->last_ms = isfinite(spawn_ms) ? spawn_ms : 0.0;
    tr->has_last = false;
}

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
                               double spawn_ms) {
    if (!tr || tr->primary_locked) {
        return;
    }
    if (!isfinite(raw_dx) || !isfinite(raw_dy) || !isfinite(cur_x) || !isfinite(cur_y) ||
        !isfinite(center_x) || !isfinite(center_y) || !isfinite(target_angle_deg) ||
        !isfinite(target_dist_px) || !isfinite(now_ms) || !isfinite(spawn_ms) ||
        target_dist_px <= 1.0) {
        return;
    }

    double dt_s = tr->has_last ? ((now_ms - tr->last_ms) / 1000.0) : 0.001;
    if (dt_s < 0.000125) dt_s = 0.000125;
    if (dt_s > 0.25) dt_s = 0.25;

    /* 12 ms EMA smooths 4000-8000 Hz 1-count integer quantization without lagging human flicks. */
    double alpha = 1.0 - exp(-dt_s / 0.012);
    double inst_cps = hypot(raw_dx, raw_dy) / dt_s;
    tr->ema_cps = tr->has_last ? (tr->ema_cps + alpha * (inst_cps - tr->ema_cps)) : inst_cps;
    if (tr->ema_cps > tr->peak_cps) {
        tr->peak_cps = tr->ema_cps;
    }

    double rad = target_angle_deg * KC_AIM_PI / 180.0;
    double ux = cos(rad);
    double uy = sin(rad);
    double proj = (cur_x - center_x) * ux + (cur_y - center_y) * uy;

    double inst_rad_speed = tr->has_last ? ((proj - tr->prev_proj_px) / dt_s) : 0.0;
    tr->ema_rad_speed = tr->has_last
        ? (tr->ema_rad_speed + alpha * (inst_rad_speed - tr->ema_rad_speed))
        : inst_rad_speed;
    if (tr->ema_rad_speed > tr->peak_ema_speed) {
        tr->peak_ema_speed = tr->ema_rad_speed;
    }
    if (proj > tr->max_proj_px) {
        tr->max_proj_px = proj;
    }

    if (tr->has_last &&
        proj >= 0.35 * target_dist_px &&
        tr->peak_ema_speed > 50.0) {
        bool decel_now = (tr->ema_rad_speed < 0.15 * tr->peak_ema_speed) ||
                         (tr->max_proj_px - proj >= 2.5);
        bool sharp_reverse = (tr->max_proj_px - proj >= 6.0);
        if (decel_now) {
            if (!tr->decel_active) {
                tr->decel_active = true;
                tr->decel_start_ms = now_ms;
            }
            if (sharp_reverse || (now_ms - tr->decel_start_ms >= 15.0)) {
                tr->primary_locked = true;
                tr->primary_proj_px = proj;
                tr->primary_px_x = cur_x;
                tr->primary_px_y = cur_y;
                tr->primary_time_ms = (now_ms >= spawn_ms) ? (now_ms - spawn_ms) : 0.0;
            }
        } else {
            tr->decel_active = false;
        }
    }

    tr->prev_proj_px = proj;
    tr->last_ms = now_ms;
    tr->has_last = true;
}

/* ---- Bounded JSON formatting helpers ---- */

typedef struct kc_ajbuf {
    char *buf;
    size_t cap;
    size_t len;
    bool overflow;
} kc_ajbuf_t;

static void kc_ajb_raw(kc_ajbuf_t *jb, const char *s) {
    if (!jb || jb->overflow || !s) return;
    size_t slen = strlen(s);
    if (jb->len + slen >= jb->cap) {
        jb->overflow = true;
        return;
    }
    memcpy(jb->buf + jb->len, s, slen);
    jb->len += slen;
    jb->buf[jb->len] = '\0';
}

static void kc_ajb_fmt(kc_ajbuf_t *jb, const char *fmt, ...) {
    if (!jb || jb->overflow) return;
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof(tmp)) {
        jb->overflow = true;
        return;
    }
    kc_ajb_raw(jb, tmp);
}

static void kc_ajb_str(kc_ajbuf_t *jb, const char *s) {
    if (!jb || jb->overflow) return;
    if (jb->len + 2U >= jb->cap) {
        jb->overflow = true;
        return;
    }
    size_t rem = jb->cap - jb->len - 2U;
    jb->buf[jb->len++] = '"';
    size_t needed = kc_json_escape(s ? s : "", jb->buf + jb->len, rem);
    if (needed >= rem) {
        jb->overflow = true;
        jb->buf[jb->len] = '\0';
        return;
    }
    jb->len += needed;
    jb->buf[jb->len++] = '"';
    jb->buf[jb->len] = '\0';
}

static void kc_ajb_write_accel_args(kc_ajbuf_t *jb) {
    kc_ajb_raw(jb,
        "{\n"
        "        \"mode\": \"noaccel\",\n"
        "        \"Gain / Velocity\": true,\n"
        "        \"inputOffset\": 0.0,\n"
        "        \"outputOffset\": 0.0,\n"
        "        \"acceleration\": 0.005,\n"
        "        \"decayRate\": 0.1,\n"
        "        \"gamma\": 1.0,\n"
        "        \"motivity\": 1.5,\n"
        "        \"exponentClassic\": 2.0,\n"
        "        \"scale\": 1.0,\n"
        "        \"exponentPower\": 0.05,\n"
        "        \"limit\": 1.5,\n"
        "        \"syncSpeed\": 5.0,\n"
        "        \"smooth\": 0.5,\n"
        "        \"Cap / Jump\": { \"x\": 15.0, \"y\": 1.5 },\n"
        "        \"Cap mode\": \"output\",\n"
        "        \"data\": []\n"
        "      }");
}

static void kc_ajb_write_dev_config(kc_ajbuf_t *jb, bool disable_flag) {
    kc_ajb_raw(jb, "{\n    \"disable\": ");
    kc_ajb_raw(jb, disable_flag ? "true" : "false");
    kc_ajb_raw(jb,
        ",\n"
        "    \"Use constant time interval based on polling rate\": false,\n"
        "    \"DPI (normalizes input speed unit: counts/ms -> in/s)\": 0,\n"
        "    \"Polling rate Hz (keep at 0 for automatic adjustment)\": 0\n"
        "  }");
}

bool kc_aim_rawaccel_to_json(const kc_ra_profile_fields_t *cfg,
                             const char *profile_name,
                             bool target_devices_only,
                             const kc_ra_device_entry_t *devices,
                             size_t device_count,
                             char *out,
                             size_t cap,
                             size_t *out_len) {
    if (!cfg || !out || cap < 512U) {
        return false;
    }
    const char *pname = (profile_name && profile_name[0] != '\0') ? profile_name : "Keychron M7 8K Calibrated";
    bool scoped = (target_devices_only && devices && device_count > 0U);

    kc_ajbuf_t jb = {out, cap, 0U, false};
    out[0] = '\0';

    kc_ajb_raw(&jb,
        "{\n"
        "  \"### Accel modes ###\": \"classic | jump | natural | synchronous | power | lut | noaccel\",\n"
        "  \"### Cap modes ###\": \"in_out | input | output\",\n"
        "  \"version\": \"1.7.0\",\n"
        "  \"defaultDeviceConfig\": ");
    kc_ajb_write_dev_config(&jb, scoped);

    kc_ajb_raw(&jb, ",\n  \"profiles\": [\n    {\n      \"name\": ");
    kc_ajb_str(&jb, pname);
    kc_ajb_raw(&jb,
        ",\n      \"Stretches domain for horizontal vs vertical inputs\": { \"x\": 1.0, \"y\": 1.0 },\n"
        "      \"Stretches accel range for horizontal vs vertical inputs\": { \"x\": 1.0, \"y\": 1.0 },\n"
        "      \"Whole or horizontal accel parameters\": ");
    kc_ajb_write_accel_args(&jb);
    kc_ajb_raw(&jb, ",\n      \"Vertical accel parameters\": ");
    kc_ajb_write_accel_args(&jb);
    kc_ajb_raw(&jb,
        ",\n      \"Input speed calculation parameters\": {\n"
        "        \"Whole/combined accel (set false for 'by component' mode)\": true,\n"
        "        \"lpNorm\": 2.0,\n"
        "        \"Time in ms after which an input is weighted at half its original value.\": 0.0,\n"
        "        \"Time in ms after which scale is weighted at half its original value.\": 0.0,\n"
        "        \"Time in ms after which an output is weighted at half its original value.\": 0.0\n"
        "      },\n");
    double out_dpi = kc_sanitize_d(cfg->output_dpi, 50.0, 100000.0, 1000.0);
    double yx = kc_sanitize_d(cfg->yx_ratio, 0.25, 4.0, 1.0);
    double lr = kc_sanitize_d(cfg->lr_ratio, 0.25, 4.0, 1.0);
    double ud = kc_sanitize_d(cfg->ud_ratio, 0.25, 4.0, 1.0);
    double rot = kc_sanitize_d(cfg->rotation_deg, -45.0, 45.0, 0.0);

    kc_ajb_fmt(&jb, "      \"Output DPI\": %.4f,\n", out_dpi);
    kc_ajb_fmt(&jb, "      \"Y/X output DPI ratio (vertical sens multiplier)\": %.6f,\n", yx);
    kc_ajb_fmt(&jb, "      \"L/R output DPI ratio (left sens multiplier)\": %.6f,\n", lr);
    kc_ajb_fmt(&jb, "      \"U/D output DPI ratio (up sens multiplier)\": %.6f,\n", ud);
    kc_ajb_fmt(&jb, "      \"Degrees of rotation\": %.4f,\n", rot);
    kc_ajb_raw(&jb,
        "      \"Degrees of angle snapping\": 0.0,\n"
        "      \"Input Speed Cap\": 0.0\n"
        "    }\n"
        "  ],\n"
        "  \"devices\": [");

    if (scoped) {
        for (size_t i = 0U; i < device_count; ++i) {
            if (i > 0U) kc_ajb_raw(&jb, ",");
            kc_ajb_raw(&jb, "\n    {\n      \"name\": ");
            kc_ajb_str(&jb, devices[i].name);
            kc_ajb_raw(&jb, ",\n      \"profile\": ");
            kc_ajb_str(&jb, pname);
            kc_ajb_raw(&jb, ",\n      \"id\": ");
            kc_ajb_str(&jb, devices[i].id);
            kc_ajb_raw(&jb,
                ",\n      \"config\": {\n"
                "        \"disable\": false,\n"
                "        \"Use constant time interval based on polling rate\": false,\n"
                "        \"DPI (normalizes input speed unit: counts/ms -> in/s)\": 0,\n"
                "        \"Polling rate Hz (keep at 0 for automatic adjustment)\": 0\n"
                "      }\n    }");
        }
        kc_ajb_raw(&jb, "\n  ");
    }
    kc_ajb_raw(&jb, "]\n}\n");

    if (jb.overflow) {
        return false;
    }
    if (out_len) {
        *out_len = jb.len;
    }
    return true;
}

/* ---- Persist JSON codec ---- */

bool kc_aim_persist_to_json(const kc_aim_persist_t *st, char *out, size_t cap, size_t *out_len) {
    if (!st || !out || cap < 256U) {
        return false;
    }
    kc_ajbuf_t jb = {out, cap, 0U, false};
    out[0] = '\0';

    kc_ajb_raw(&jb, "{\"format\":\"keychron-m7-aim-calib\",\"version\":1");
    kc_ajb_fmt(&jb, ",\"strength_pct\":%u", (unsigned)st->strength_pct);
    kc_ajb_fmt(&jb, ",\"rotation_only\":%u", st->rotation_only ? 1U : 0U);
    kc_ajb_fmt(&jb, ",\"m7_only\":%u", st->m7_only ? 1U : 0U);
    kc_ajb_raw(&jb, ",\"writer_path\":");
    kc_ajb_str(&jb, st->writer_path);

    const kc_aim_analysis_t *a = &st->analysis;
    kc_ajb_raw(&jb, ",\"analysis\":{");
    kc_ajb_fmt(&jb, "\"valid\":%u", a->valid ? 1U : 0U);
    kc_ajb_fmt(&jb, ",\"swipe_count\":%u", (unsigned)a->swipe_count);
    kc_ajb_fmt(&jb, ",\"flick_count\":%u", (unsigned)a->flick_count);
    kc_ajb_fmt(&jb, ",\"swipe_tilt_deg\":%.4f", kc_sanitize_d(a->swipe_tilt_deg, -45.0, 45.0, 0.0));
    kc_ajb_fmt(&jb, ",\"flick_lateral_deg\":%.4f", kc_sanitize_d(a->flick_lateral_deg, -45.0, 45.0, 0.0));
    kc_ajb_fmt(&jb, ",\"mean_time_ms\":%.2f", kc_sanitize_d(a->mean_time_ms, 0.0, 60000.0, 0.0));
    kc_ajb_fmt(&jb, ",\"mean_corr_ms\":%.2f", kc_sanitize_d(a->mean_corr_ms, 0.0, 60000.0, 0.0));
    kc_ajb_fmt(&jb, ",\"mean_abs_err_pct\":%.2f", kc_sanitize_d(a->mean_abs_err_pct, 0.0, 200.0, 0.0));
    kc_ajb_fmt(&jb, ",\"first_shot_acc_pct\":%.2f", kc_sanitize_d(a->first_shot_acc_pct, 0.0, 100.0, 0.0));
    kc_ajb_fmt(&jb, ",\"rotation_deg\":%.4f", kc_sanitize_d(a->fitted.rotation_deg, -25.0, 25.0, 0.0));
    kc_ajb_fmt(&jb, ",\"gain_right\":%.5f", kc_sanitize_d(a->fitted.gain_right, 0.75, 1.35, 1.0));
    kc_ajb_fmt(&jb, ",\"gain_left\":%.5f", kc_sanitize_d(a->fitted.gain_left, 0.75, 1.35, 1.0));
    kc_ajb_fmt(&jb, ",\"gain_down\":%.5f", kc_sanitize_d(a->fitted.gain_down, 0.75, 1.35, 1.0));
    kc_ajb_fmt(&jb, ",\"gain_up\":%.5f", kc_sanitize_d(a->fitted.gain_up, 0.75, 1.35, 1.0));

    kc_ajb_raw(&jb, ",\"sector_count\":[");
    for (size_t i = 0U; i < KC_AIM_SECTORS; ++i) {
        if (i > 0U) kc_ajb_raw(&jb, ",");
        kc_ajb_fmt(&jb, "%u", (unsigned)a->sector_count[i]);
    }
    kc_ajb_raw(&jb, "],\"sector_ratio\":[");
    for (size_t i = 0U; i < KC_AIM_SECTORS; ++i) {
        if (i > 0U) kc_ajb_raw(&jb, ",");
        kc_ajb_fmt(&jb, "%.4f", kc_sanitize_d(a->sector_ratio[i], 0.4, 2.0, 1.0));
    }
    kc_ajb_raw(&jb, "],\"sector_time_ms\":[");
    for (size_t i = 0U; i < KC_AIM_SECTORS; ++i) {
        if (i > 0U) kc_ajb_raw(&jb, ",");
        kc_ajb_fmt(&jb, "%.2f", kc_sanitize_d(a->sector_time_ms[i], 0.0, 60000.0, 0.0));
    }
    kc_ajb_raw(&jb, "],\"sector_corr_ms\":[");
    for (size_t i = 0U; i < KC_AIM_SECTORS; ++i) {
        if (i > 0U) kc_ajb_raw(&jb, ",");
        kc_ajb_fmt(&jb, "%.2f", kc_sanitize_d(a->sector_corr_ms[i], 0.0, 60000.0, 0.0));
    }
    kc_ajb_raw(&jb, "]}");

    const kc_aim_ab_summary_t *ab = &st->ab;
    kc_ajb_raw(&jb, ",\"ab\":{");
    kc_ajb_fmt(&jb, "\"valid\":%u", ab->valid ? 1U : 0U);
    kc_ajb_fmt(&jb, ",\"baseline_count\":%u", (unsigned)ab->baseline_count);
    kc_ajb_fmt(&jb, ",\"calib_count\":%u", (unsigned)ab->calib_count);
    kc_ajb_fmt(&jb, ",\"base_time_ms\":%.2f", kc_sanitize_d(ab->base_time_ms, 0.0, 60000.0, 0.0));
    kc_ajb_fmt(&jb, ",\"cal_time_ms\":%.2f", kc_sanitize_d(ab->cal_time_ms, 0.0, 60000.0, 0.0));
    kc_ajb_fmt(&jb, ",\"base_corr_ms\":%.2f", kc_sanitize_d(ab->base_corr_ms, 0.0, 60000.0, 0.0));
    kc_ajb_fmt(&jb, ",\"cal_corr_ms\":%.2f", kc_sanitize_d(ab->cal_corr_ms, 0.0, 60000.0, 0.0));
    kc_ajb_fmt(&jb, ",\"base_err_pct\":%.2f", kc_sanitize_d(ab->base_err_pct, 0.0, 200.0, 0.0));
    kc_ajb_fmt(&jb, ",\"cal_err_pct\":%.2f", kc_sanitize_d(ab->cal_err_pct, 0.0, 200.0, 0.0));
    kc_ajb_fmt(&jb, ",\"base_acc_pct\":%.2f", kc_sanitize_d(ab->base_acc_pct, 0.0, 100.0, 0.0));
    kc_ajb_fmt(&jb, ",\"cal_acc_pct\":%.2f", kc_sanitize_d(ab->cal_acc_pct, 0.0, 100.0, 0.0));
    kc_ajb_fmt(&jb, ",\"time_delta_ms\":%.2f", kc_sanitize_d(ab->time_delta_ms, -60000.0, 60000.0, 0.0));
    kc_ajb_fmt(&jb, ",\"time_delta_pct\":%.2f", kc_sanitize_d(ab->time_delta_pct, -1000.0, 1000.0, 0.0));
    kc_ajb_fmt(&jb, ",\"err_delta_pct\":%.2f", kc_sanitize_d(ab->err_delta_pct, -200.0, 200.0, 0.0));
    kc_ajb_fmt(&jb, ",\"verdict\":%d", ab->verdict);
    kc_ajb_raw(&jb, "}}\n");

    if (jb.overflow) {
        return false;
    }
    if (out_len) {
        *out_len = jb.len;
    }
    return true;
}

/* ---- Bounded JSON scanner for persist ---- */

typedef struct kc_ajscan {
    const char *p;
    const char *end;
} kc_ajscan_t;

static void kc_ajs_ws(kc_ajscan_t *js) {
    while (js->p < js->end &&
           (*js->p == ' ' || *js->p == '\t' || *js->p == '\r' || *js->p == '\n')) {
        js->p++;
    }
}

static bool kc_ajs_consume(kc_ajscan_t *js, char ch) {
    kc_ajs_ws(js);
    if (js->p < js->end && *js->p == ch) {
        js->p++;
        return true;
    }
    return false;
}

static bool kc_ajs_string(kc_ajscan_t *js, char *out, size_t cap) {
    if (!kc_ajs_consume(js, '"')) return false;
    size_t pos = 0U;
    while (js->p < js->end) {
        unsigned char uc = (unsigned char)*js->p++;
        char c = (char)uc;
        if (c == '"') {
            if (out && cap > 0U) {
                out[pos < cap ? pos : cap - 1U] = '\0';
            }
            return true;
        }
        if (uc < 0x20U) return false;
        if (c == '\\') {
            if (js->p >= js->end) return false;
            char esc = *js->p++;
            switch (esc) {
                case '"': c = '"'; break;
                case '\\': c = '\\'; break;
                case '/': c = '/'; break;
                case 'b': c = '\b'; break;
                case 'f': c = '\f'; break;
                case 'n': c = '\n'; break;
                case 'r': c = '\r'; break;
                case 't': c = '\t'; break;
                case 'u': {
                    if ((size_t)(js->end - js->p) < 4U) return false;
                    uint32_t code = 0U;
                    for (int k = 0; k < 4; ++k) {
                        char h = js->p[k];
                        code <<= 4;
                        if (h >= '0' && h <= '9') code |= (uint32_t)(h - '0');
                        else if (h >= 'a' && h <= 'f') code |= (uint32_t)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') code |= (uint32_t)(h - 'A' + 10);
                        else return false;
                    }
                    js->p += 4;
                    if (code >= 0xD800U && code <= 0xDBFFU) {
                        if ((size_t)(js->end - js->p) >= 6U && js->p[0] == '\\' && js->p[1] == 'u') {
                            uint32_t low = 0U;
                            bool ok_low = true;
                            for (int k = 0; k < 4; ++k) {
                                char h = js->p[2 + k];
                                low <<= 4;
                                if (h >= '0' && h <= '9') low |= (uint32_t)(h - '0');
                                else if (h >= 'a' && h <= 'f') low |= (uint32_t)(h - 'a' + 10);
                                else if (h >= 'A' && h <= 'F') low |= (uint32_t)(h - 'A' + 10);
                                else { ok_low = false; break; }
                            }
                            if (ok_low && low >= 0xDC00U && low <= 0xDFFFU) {
                                js->p += 6;
                                code = 0x10000U + (((code - 0xD800U) << 10) | (low - 0xDC00U));
                            } else {
                                code = 0xFFFDU;
                            }
                        } else {
                            code = 0xFFFDU;
                        }
                    } else if (code >= 0xDC00U && code <= 0xDFFFU) {
                        code = 0xFFFDU;
                    }
                    if (code == 0U) return false;
                    char u8[4];
                    size_t ulen = 0U;
                    if (code < 0x80U) {
                        u8[0] = (char)code; ulen = 1U;
                    } else if (code < 0x800U) {
                        u8[0] = (char)(0xC0U | (code >> 6));
                        u8[1] = (char)(0x80U | (code & 0x3FU)); ulen = 2U;
                    } else if (code < 0x10000U) {
                        u8[0] = (char)(0xE0U | (code >> 12));
                        u8[1] = (char)(0x80U | ((code >> 6) & 0x3FU));
                        u8[2] = (char)(0x80U | (code & 0x3FU)); ulen = 3U;
                    } else {
                        u8[0] = (char)(0xF0U | (code >> 18));
                        u8[1] = (char)(0x80U | ((code >> 12) & 0x3FU));
                        u8[2] = (char)(0x80U | ((code >> 6) & 0x3FU));
                        u8[3] = (char)(0x80U | (code & 0x3FU)); ulen = 4U;
                    }
                    if (out && pos + ulen < cap) {
                        memcpy(out + pos, u8, ulen);
                        pos += ulen;
                    }
                    continue;
                }
                default: return false;
            }
        }
        if (out && pos + 1U < cap) {
            out[pos++] = c;
        }
    }
    return false;
}

static bool kc_ajs_double(kc_ajscan_t *js, double *out) {
    kc_ajs_ws(js);
    const char *save = js->p;
    if (js->p >= js->end) return false;
    if (*js->p == '-') js->p++;
    if (js->p >= js->end || !isdigit((unsigned char)*js->p)) {
        js->p = save;
        return false;
    }
    while (js->p < js->end && isdigit((unsigned char)*js->p)) js->p++;
    if (js->p < js->end && *js->p == '.') {
        js->p++;
        if (js->p >= js->end || !isdigit((unsigned char)*js->p)) {
            js->p = save;
            return false;
        }
        while (js->p < js->end && isdigit((unsigned char)*js->p)) js->p++;
    }
    if (js->p < js->end && (*js->p == 'e' || *js->p == 'E')) {
        js->p++;
        if (js->p < js->end && (*js->p == '+' || *js->p == '-')) js->p++;
        if (js->p >= js->end || !isdigit((unsigned char)*js->p)) {
            js->p = save;
            return false;
        }
        while (js->p < js->end && isdigit((unsigned char)*js->p)) js->p++;
    }
    size_t tok_len = (size_t)(js->p - save);
    if (tok_len == 0U || tok_len >= 64U) {
        js->p = save;
        return false;
    }
    char buf[64];
    memcpy(buf, save, tok_len);
    buf[tok_len] = '\0';
    char *ep = NULL;
    double v = strtod(buf, &ep);
    if (!ep || ep != buf + tok_len || !isfinite(v)) {
        js->p = save;
        return false;
    }
    if (out) *out = v;
    return true;
}

static bool kc_ajs_bool_or_num(kc_ajscan_t *js, bool *out) {
    kc_ajs_ws(js);
    if (js->p + 4 <= js->end && memcmp(js->p, "true", 4) == 0) {
        js->p += 4;
        if (out) *out = true;
        return true;
    }
    if (js->p + 5 <= js->end && memcmp(js->p, "false", 5) == 0) {
        js->p += 5;
        if (out) *out = false;
        return true;
    }
    double v = 0.0;
    if (kc_ajs_double(js, &v)) {
        if (out) *out = (v != 0.0);
        return true;
    }
    return false;
}

static bool kc_ajs_skip(kc_ajscan_t *js, int depth) {
    if (depth > 16) return false;
    kc_ajs_ws(js);
    if (js->p >= js->end) return false;
    char c = *js->p;
    if (c == '"') return kc_ajs_string(js, NULL, 0U);
    if (c == '{') {
        js->p++;
        if (kc_ajs_consume(js, '}')) return true;
        for (;;) {
            if (!kc_ajs_string(js, NULL, 0U) || !kc_ajs_consume(js, ':') || !kc_ajs_skip(js, depth + 1)) {
                return false;
            }
            if (kc_ajs_consume(js, '}')) return true;
            if (!kc_ajs_consume(js, ',')) return false;
        }
    }
    if (c == '[') {
        js->p++;
        if (kc_ajs_consume(js, ']')) return true;
        for (;;) {
            if (!kc_ajs_skip(js, depth + 1)) return false;
            if (kc_ajs_consume(js, ']')) return true;
            if (!kc_ajs_consume(js, ',')) return false;
        }
    }
    if (c == '-' || isdigit((unsigned char)c)) {
        double dummy = 0.0;
        return kc_ajs_double(js, &dummy);
    }
    if (js->p + 4 <= js->end && memcmp(js->p, "true", 4) == 0) { js->p += 4; return true; }
    if (js->p + 5 <= js->end && memcmp(js->p, "false", 5) == 0) { js->p += 5; return true; }
    if (js->p + 4 <= js->end && memcmp(js->p, "null", 4) == 0) { js->p += 4; return true; }
    return false;
}

static bool kc_ajs_double_array(kc_ajscan_t *js, double *arr, size_t max_n, size_t *out_n) {
    if (!kc_ajs_consume(js, '[')) return false;
    size_t n = 0U;
    if (kc_ajs_consume(js, ']')) {
        if (out_n) *out_n = 0U;
        return true;
    }
    for (;;) {
        double v = 0.0;
        if (!kc_ajs_double(js, &v)) return false;
        if (n < max_n) arr[n] = v;
        n++;
        if (kc_ajs_consume(js, ']')) {
            if (out_n) *out_n = (n < max_n) ? n : max_n;
            return true;
        }
        if (!kc_ajs_consume(js, ',')) return false;
    }
}

static bool kc_ajs_parse_analysis(kc_ajscan_t *js, kc_aim_analysis_t *a) {
    if (!kc_ajs_consume(js, '{')) return false;
    if (kc_ajs_consume(js, '}')) return true;
    for (;;) {
        char k[40];
        if (!kc_ajs_string(js, k, sizeof(k)) || !kc_ajs_consume(js, ':')) return false;
        if (strcmp(k, "sector_count") == 0) {
            double tmp[KC_AIM_SECTORS];
            size_t cnt = 0U;
            if (!kc_ajs_double_array(js, tmp, KC_AIM_SECTORS, &cnt)) return false;
            for (size_t i = 0U; i < cnt; ++i) a->sector_count[i] = (uint32_t)kc_clamp_d(tmp[i], 0.0, 1e6, 0.0);
        } else if (strcmp(k, "sector_ratio") == 0) {
            double tmp[KC_AIM_SECTORS];
            size_t cnt = 0U;
            if (!kc_ajs_double_array(js, tmp, KC_AIM_SECTORS, &cnt)) return false;
            for (size_t i = 0U; i < cnt; ++i) a->sector_ratio[i] = kc_clamp_d(tmp[i], 0.4, 2.0, 1.0);
        } else if (strcmp(k, "sector_time_ms") == 0) {
            double tmp[KC_AIM_SECTORS];
            size_t cnt = 0U;
            if (!kc_ajs_double_array(js, tmp, KC_AIM_SECTORS, &cnt)) return false;
            for (size_t i = 0U; i < cnt; ++i) a->sector_time_ms[i] = kc_clamp_d(tmp[i], 0.0, 60000.0, 0.0);
        } else if (strcmp(k, "sector_corr_ms") == 0) {
            double tmp[KC_AIM_SECTORS];
            size_t cnt = 0U;
            if (!kc_ajs_double_array(js, tmp, KC_AIM_SECTORS, &cnt)) return false;
            for (size_t i = 0U; i < cnt; ++i) a->sector_corr_ms[i] = kc_clamp_d(tmp[i], 0.0, 60000.0, 0.0);
        } else if (strcmp(k, "valid") == 0) {
            if (!kc_ajs_bool_or_num(js, &a->valid)) return false;
        } else {
            double v = 0.0;
            if (!kc_ajs_double(js, &v)) {
                if (!kc_ajs_skip(js, 1)) return false;
            }
            else if (strcmp(k, "swipe_count") == 0) a->swipe_count = (uint32_t)kc_clamp_d(v, 0.0, 1e6, 0.0);
            else if (strcmp(k, "flick_count") == 0) a->flick_count = (uint32_t)kc_clamp_d(v, 0.0, 1e6, 0.0);
            else if (strcmp(k, "swipe_tilt_deg") == 0) a->swipe_tilt_deg = kc_clamp_d(v, -45.0, 45.0, 0.0);
            else if (strcmp(k, "flick_lateral_deg") == 0) a->flick_lateral_deg = kc_clamp_d(v, -45.0, 45.0, 0.0);
            else if (strcmp(k, "mean_time_ms") == 0) a->mean_time_ms = kc_clamp_d(v, 0.0, 60000.0, 0.0);
            else if (strcmp(k, "mean_corr_ms") == 0) a->mean_corr_ms = kc_clamp_d(v, 0.0, 60000.0, 0.0);
            else if (strcmp(k, "mean_abs_err_pct") == 0) a->mean_abs_err_pct = kc_clamp_d(v, 0.0, 200.0, 0.0);
            else if (strcmp(k, "first_shot_acc_pct") == 0) a->first_shot_acc_pct = kc_clamp_d(v, 0.0, 100.0, 0.0);
            else if (strcmp(k, "rotation_deg") == 0) a->fitted.rotation_deg = kc_clamp_d(v, -25.0, 25.0, 0.0);
            else if (strcmp(k, "gain_right") == 0) a->fitted.gain_right = kc_clamp_d(v, 0.75, 1.35, 1.0);
            else if (strcmp(k, "gain_left") == 0) a->fitted.gain_left = kc_clamp_d(v, 0.75, 1.35, 1.0);
            else if (strcmp(k, "gain_down") == 0) a->fitted.gain_down = kc_clamp_d(v, 0.75, 1.35, 1.0);
            else if (strcmp(k, "gain_up") == 0) a->fitted.gain_up = kc_clamp_d(v, 0.75, 1.35, 1.0);
        }
        if (kc_ajs_consume(js, '}')) return true;
        if (!kc_ajs_consume(js, ',')) return false;
    }
}

static bool kc_ajs_parse_ab(kc_ajscan_t *js, kc_aim_ab_summary_t *ab) {
    if (!kc_ajs_consume(js, '{')) return false;
    if (kc_ajs_consume(js, '}')) return true;
    for (;;) {
        char k[40];
        if (!kc_ajs_string(js, k, sizeof(k)) || !kc_ajs_consume(js, ':')) return false;
        if (strcmp(k, "valid") == 0) {
            if (!kc_ajs_bool_or_num(js, &ab->valid)) return false;
        } else {
            double v = 0.0;
            if (!kc_ajs_double(js, &v)) {
                if (!kc_ajs_skip(js, 1)) return false;
            }
            else if (strcmp(k, "baseline_count") == 0) ab->baseline_count = (uint32_t)kc_clamp_d(v, 0.0, 1e6, 0.0);
            else if (strcmp(k, "calib_count") == 0) ab->calib_count = (uint32_t)kc_clamp_d(v, 0.0, 1e6, 0.0);
            else if (strcmp(k, "base_time_ms") == 0) ab->base_time_ms = kc_clamp_d(v, 0.0, 60000.0, 0.0);
            else if (strcmp(k, "cal_time_ms") == 0) ab->cal_time_ms = kc_clamp_d(v, 0.0, 60000.0, 0.0);
            else if (strcmp(k, "base_corr_ms") == 0) ab->base_corr_ms = kc_clamp_d(v, 0.0, 60000.0, 0.0);
            else if (strcmp(k, "cal_corr_ms") == 0) ab->cal_corr_ms = kc_clamp_d(v, 0.0, 60000.0, 0.0);
            else if (strcmp(k, "base_err_pct") == 0) ab->base_err_pct = kc_clamp_d(v, 0.0, 200.0, 0.0);
            else if (strcmp(k, "cal_err_pct") == 0) ab->cal_err_pct = kc_clamp_d(v, 0.0, 200.0, 0.0);
            else if (strcmp(k, "base_acc_pct") == 0) ab->base_acc_pct = kc_clamp_d(v, 0.0, 100.0, 0.0);
            else if (strcmp(k, "cal_acc_pct") == 0) ab->cal_acc_pct = kc_clamp_d(v, 0.0, 100.0, 0.0);
            else if (strcmp(k, "time_delta_ms") == 0) ab->time_delta_ms = kc_clamp_d(v, -60000.0, 60000.0, 0.0);
            else if (strcmp(k, "time_delta_pct") == 0) ab->time_delta_pct = kc_clamp_d(v, -1000.0, 1000.0, 0.0);
            else if (strcmp(k, "err_delta_pct") == 0) ab->err_delta_pct = kc_clamp_d(v, -200.0, 200.0, 0.0);
            else if (strcmp(k, "verdict") == 0) ab->verdict = (v > 0.5) ? 1 : ((v < -0.5) ? -1 : 0);
        }

        if (kc_ajs_consume(js, '}')) return true;
        if (!kc_ajs_consume(js, ',')) return false;
    }
}

bool kc_aim_persist_from_json(const char *json, size_t len, kc_aim_persist_t *out) {
    if (!json || !out || len < 2U) {
        return false;
    }
    kc_aim_persist_init(out);
    kc_ajscan_t js = {json, json + len};
    if (!kc_ajs_consume(&js, '{')) return false;
    if (kc_ajs_consume(&js, '}')) return false;

    bool has_format = false;
    for (;;) {
        char k[40];
        if (!kc_ajs_string(&js, k, sizeof(k)) || !kc_ajs_consume(&js, ':')) return false;
        if (strcmp(k, "format") == 0) {
            char fmt[64];
            if (!kc_ajs_string(&js, fmt, sizeof(fmt))) return false;
            if (strcmp(fmt, "keychron-m7-aim-calib") != 0) return false;
            has_format = true;
        } else if (strcmp(k, "writer_path") == 0) {
            if (!kc_ajs_string(&js, out->writer_path, sizeof(out->writer_path))) return false;
        } else if (strcmp(k, "analysis") == 0) {
            if (!kc_ajs_parse_analysis(&js, &out->analysis)) return false;
        } else if (strcmp(k, "ab") == 0) {
            if (!kc_ajs_parse_ab(&js, &out->ab)) return false;
        } else if (strcmp(k, "rotation_only") == 0) {
            if (!kc_ajs_bool_or_num(&js, &out->rotation_only)) return false;
        } else if (strcmp(k, "m7_only") == 0) {
            if (!kc_ajs_bool_or_num(&js, &out->m7_only)) return false;
        } else {
            double v = 0.0;
            if (!kc_ajs_double(&js, &v)) {
                if (!kc_ajs_skip(&js, 1)) return false;
            } else if (strcmp(k, "strength_pct") == 0) {
                out->strength_pct = (uint8_t)kc_clamp_d(v, 0.0, 100.0, 60.0);
            }
        }
        if (kc_ajs_consume(&js, '}')) {
            kc_ajs_ws(&js);
            return has_format && (js.p == js.end);
        }
        if (!kc_ajs_consume(&js, ',')) {
            return false;
        }
    }
}

void kc_hz_meter_init(kc_hz_meter_t *m, double now_ms) {
    if (!m) {
        return;
    }
    memset(m, 0, sizeof(*m));
    m->cur_bucket_start_ms = isfinite(now_ms) ? now_ms : 0.0;
}

void kc_hz_meter_record_move(kc_hz_meter_t *m, double now_ms) {
    if (!m || !isfinite(now_ms)) {
        return;
    }
    m->cur_bucket_count++;
    m->total_moves++;
    if (m->has_last_move) {
        double dt = now_ms - m->last_move_ms;
        if (dt > 0.0 && dt < 20.0) {
            m->dt_count++;
            double delta = dt - m->dt_mean_ms;
            m->dt_mean_ms += delta / (double)m->dt_count;
            double delta2 = dt - m->dt_mean_ms;
            m->dt_m2 += delta * delta2;
            if (m->dt_count == 1ULL || dt < m->min_dt_ms) {
                m->min_dt_ms = dt;
            }
            if (dt > m->max_dt_ms) {
                m->max_dt_ms = dt;
            }
        }
    }
    m->last_move_ms = now_ms;
    m->has_last_move = true;
}

void kc_hz_meter_record_click(kc_hz_meter_t *m, uint8_t btn_idx, double now_ms) {
    if (!m || btn_idx >= KC_HZ_BTN_COUNT || !isfinite(now_ms)) {
        return;
    }
    m->click_count[btn_idx]++;
    if (m->has_last_click[btn_idx]) {
        double dt = now_ms - m->last_click_ms[btn_idx];
        if (dt > 0.0) {
            m->last_click_dt_ms[btn_idx] = dt;
            if (m->min_click_dt_ms[btn_idx] <= 0.0 || dt < m->min_click_dt_ms[btn_idx]) {
                m->min_click_dt_ms[btn_idx] = dt;
            }
            if (dt < KC_HZ_BOUNCE_THRESH_MS) {
                m->bounce_count[btn_idx]++;
            }
        }
    }
    m->last_click_ms[btn_idx] = now_ms;
    m->has_last_click[btn_idx] = true;
}

void kc_hz_meter_tick(kc_hz_meter_t *m, double now_ms) {
    if (!m || !isfinite(now_ms)) {
        return;
    }
    double dt = now_ms - m->cur_bucket_start_ms;
    if (dt < 10.0) dt = 10.0;
    if (dt > 250.0) dt = 250.0;

    m->bucket_counts[m->bucket_idx] = m->cur_bucket_count;
    m->bucket_ms[m->bucket_idx] = dt;
    m->bucket_idx = (uint8_t)((m->bucket_idx + 1U) & 3U);
    if (m->bucket_filled < 4U) {
        m->bucket_filled++;
    }
    m->cur_bucket_count = 0U;
    m->cur_bucket_start_ms = now_ms;

    uint64_t sum_cnt = 0ULL;
    double sum_ms = 0.0;
    for (uint8_t i = 0U; i < m->bucket_filled; ++i) {
        sum_cnt += m->bucket_counts[i];
        sum_ms += m->bucket_ms[i];
    }
    double hz = (sum_ms > 0.0) ? ((double)sum_cnt * 1000.0 / sum_ms) : 0.0;
    m->current_hz = hz;
    if (hz > m->peak_hz) {
        m->peak_hz = hz;
    }
    if (hz > 0.0) {
        m->active_hz_sum += hz;
        m->active_ticks++;
        m->avg_active_hz = m->active_hz_sum / (double)m->active_ticks;
    }

    m->hist_hz[m->hist_head] = hz;
    m->hist_head = (m->hist_head + 1U) % KC_HZ_HIST_LEN;
    if (m->hist_count < KC_HZ_HIST_LEN) {
        m->hist_count++;
    }
}

double kc_hz_meter_jitter_ms(const kc_hz_meter_t *m) {
    if (!m || m->dt_count < 2ULL) {
        return 0.0;
    }
    double var = m->dt_m2 / (double)(m->dt_count - 1ULL);
    return (var > 0.0) ? sqrt(var) : 0.0;
}

/* ---- RawAccel v1.7.x kernel IOCTL binary blob parser ---- */

static uint32_t kc_ra_rd_u32(const uint8_t *p) {
    uint32_t v = 0U;
    memcpy(&v, p, sizeof(v));
    return v;
}

static int32_t kc_ra_rd_i32(const uint8_t *p) {
    int32_t v = 0;
    memcpy(&v, p, sizeof(v));
    return v;
}

static double kc_ra_rd_f64(const uint8_t *p) {
    double v = 0.0;
    memcpy(&v, p, sizeof(v));
    return v;
}

static void kc_ra_utf16le_to_ascii(const uint8_t *src, size_t max_u16, char *dst, size_t dst_cap) {
    if (!dst || dst_cap == 0U) {
        return;
    }
    size_t out_i = 0U;
    for (size_t i = 0U; i < max_u16 && out_i + 1U < dst_cap; ++i) {
        uint16_t ch = (uint16_t)((uint16_t)src[i * 2U] | ((uint16_t)src[i * 2U + 1U] << 8));
        if (ch == 0U) {
            break;
        }
        if (ch >= 0x20U && ch <= 0x7EU) {
            dst[out_i++] = (char)ch;
        } else {
            dst[out_i++] = '?';
        }
    }
    dst[out_i] = '\0';
}

static bool kc_ra_substr_ci_ascii(const char *hay, const char *needle) {
    if (!hay || !needle || !needle[0]) {
        return false;
    }
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p != '\0'; ++p) {
        size_t k = 0U;
        while (k < nlen && p[k] != '\0' &&
               tolower((unsigned char)p[k]) == tolower((unsigned char)needle[k])) {
            ++k;
        }
        if (k == nlen) {
            return true;
        }
    }
    return false;
}

static bool kc_ra_is_keychron_hwid_ascii(const char *id) {
    if (!id || !kc_ra_substr_ci_ascii(id, "VID_3434")) {
        return false;
    }
    static const char *const k_pids[] = {
        "PID_D028", "PID_D056", "PID_D048", "PID_D049", "PID_D025", "PID_D026", "PID_D027"
    };
    for (size_t i = 0U; i < sizeof(k_pids) / sizeof(k_pids[0]); ++i) {
        if (kc_ra_substr_ci_ascii(id, k_pids[i])) {
            return true;
        }
    }
    return false;
}

static bool kc_ra_utf16le_name_eq(const uint8_t *a, const uint8_t *b, size_t max_u16) {
    for (size_t i = 0U; i < max_u16; ++i) {
        uint16_t ca = (uint16_t)((uint16_t)a[i * 2U] | ((uint16_t)a[i * 2U + 1U] << 8));
        uint16_t cb = (uint16_t)((uint16_t)b[i * 2U] | ((uint16_t)b[i * 2U + 1U] << 8));
        if (ca != cb) {
            return false;
        }
        if (ca == 0U) {
            return true;
        }
    }
    return true;
}

static kc_ra_accel_mode_t kc_ra_decode_accel_mode(int32_t raw) {
    if (raw >= 0 && raw <= 6) {
        return (kc_ra_accel_mode_t)raw;
    }
    return KC_RA_ACCEL_UNKNOWN;
}

const char *kc_ra_accel_mode_name(kc_ra_accel_mode_t mode) {
    switch (mode) {
        case KC_RA_ACCEL_CLASSIC:     return "classic";
        case KC_RA_ACCEL_JUMP:        return "jump";
        case KC_RA_ACCEL_NATURAL:     return "natural";
        case KC_RA_ACCEL_SYNCHRONOUS: return "synchronous";
        case KC_RA_ACCEL_POWER:       return "power";
        case KC_RA_ACCEL_LOOKUP:      return "lut";
        case KC_RA_ACCEL_NOACCEL:     return "noaccel";
        default:                      return "unknown";
    }
}

const char *kc_ra_driver_state_name(kc_ra_driver_state_t state) {
    switch (state) {
        case KC_RA_DRV_NOT_INSTALLED:   return "not_installed";
        case KC_RA_DRV_UNSUPPORTED_VER: return "unsupported";
        case KC_RA_DRV_EMPTY:           return "empty";
        case KC_RA_DRV_BYPASSED_M7:     return "bypassed";
        case KC_RA_DRV_IDENTITY_1TO1:   return "identity";
        case KC_RA_DRV_ACTIVE:          return "active";
        default:                        return "unsupported";
    }
}

bool kc_ra_is_identity_cfg(const kc_ra_profile_fields_t *cfg) {
    if (!cfg) {
        return true;
    }
    return fabs(cfg->output_dpi - 1000.0) < 0.5 &&
           fabs(cfg->yx_ratio - 1.0) < 1e-4 &&
           fabs(cfg->lr_ratio - 1.0) < 1e-4 &&
           fabs(cfg->ud_ratio - 1.0) < 1e-4 &&
           fabs(cfg->rotation_deg) < 1e-3;
}

bool kc_ra_parse_driver_blob(const uint8_t *buf,
                             size_t len,
                             int32_t ver_major,
                             int32_t ver_minor,
                             int32_t ver_patch,
                             kc_ra_live_info_t *out) {
    if (!out) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->driver_installed = true;
    out->has_version = true;
    out->ver_major = ver_major;
    out->ver_minor = ver_minor;
    out->ver_patch = ver_patch;
    out->state = KC_RA_DRV_UNSUPPORTED_VER;
    out->accel_x_mode = KC_RA_ACCEL_UNKNOWN;
    out->accel_y_mode = KC_RA_ACCEL_UNKNOWN;
    out->effective_sens_mult = 1.0;
    out->cfg.output_dpi = 1000.0;
    out->cfg.yx_ratio = 1.0;
    out->cfg.lr_ratio = 1.0;
    out->cfg.ud_ratio = 1.0;
    out->cfg.rotation_deg = 0.0;

    if (ver_major != 1 || ver_minor != 7 || !buf || len < KC_RA_V17_BASE_SIZE) {
        return false;
    }

    uint8_t default_disable = buf[0];
    int32_t default_dpi = kc_ra_rd_i32(buf + 4U);
    uint32_t mod_cnt = kc_ra_rd_u32(buf + 32U);
    uint32_t dev_cnt = kc_ra_rd_u32(buf + 36U);

    if (mod_cnt > KC_RA_MAX_PROFILES || dev_cnt > KC_RA_MAX_DEVICES) {
        return false;
    }

    size_t expected = KC_RA_V17_BASE_SIZE +
                      (size_t)mod_cnt * KC_RA_V17_MOD_SIZE +
                      (size_t)dev_cnt * KC_RA_V17_DEV_SIZE;
    if (expected > KC_RA_MAX_BLOB_BYTES || len != expected) {
        return false;
    }

    out->default_disabled = (default_disable != 0U);
    out->profile_count = mod_cnt;
    out->device_count = dev_cnt;

    if (mod_cnt == 0U) {
        if (dev_cnt != 0U) {
            return false;
        }
        out->live_read_ok = true;
        out->state = KC_RA_DRV_EMPTY;
        out->accel_x_mode = KC_RA_ACCEL_NOACCEL;
        out->accel_y_mode = KC_RA_ACCEL_NOACCEL;
        out->whole_accel = true;
        return true;
    }

    bool found_m7_en = false;
    uint32_t m7_disabled_devices = 0U;
    uint32_t matched_prof_idx = 0U;
    int32_t matched_input_dpi = default_dpi;

    const uint8_t *mods_base = buf + KC_RA_V17_BASE_SIZE;
    const uint8_t *devs_base = mods_base + (size_t)mod_cnt * KC_RA_V17_MOD_SIZE;

    for (uint32_t d = 0U; d < dev_cnt; ++d) {
        const uint8_t *dev_ptr = devs_base + (size_t)d * KC_RA_V17_DEV_SIZE;
        char dev_id[208];
        kc_ra_utf16le_to_ascii(dev_ptr + 1024U, 200U, dev_id, sizeof(dev_id));
        bool dev_dis = (dev_ptr[1424U] != 0U);
        int32_t dev_dpi = kc_ra_rd_i32(dev_ptr + 1428U);

        if (kc_ra_is_keychron_hwid_ascii(dev_id)) {
            if (!dev_dis) {
                out->m7_enabled_devices++;
                if (!found_m7_en) {
                    found_m7_en = true;
                    matched_input_dpi = dev_dpi;
                    matched_prof_idx = 0U;
                    const uint8_t *prof_name_u16 = dev_ptr + 512U;
                    if (prof_name_u16[0] != 0U || prof_name_u16[1] != 0U) {
                        for (uint32_t p = 0U; p < mod_cnt; ++p) {
                            const uint8_t *mod_ptr = mods_base + (size_t)p * KC_RA_V17_MOD_SIZE;
                            if (kc_ra_utf16le_name_eq(prof_name_u16, mod_ptr, 256U)) {
                                matched_prof_idx = p;
                                break;
                            }
                        }
                    }
                }
            } else {
                m7_disabled_devices++;
            }
        } else if (!dev_dis) {
            out->other_enabled_devices++;
        }
    }

    bool m7_effective = false;
    uint32_t selected_prof_idx = 0U;
    int32_t selected_input_dpi = default_dpi;
    if (found_m7_en) {
        m7_effective = true;
        selected_prof_idx = matched_prof_idx;
        selected_input_dpi = matched_input_dpi;
        out->m7_only_scope = (out->default_disabled && out->other_enabled_devices == 0U);
    } else if (m7_disabled_devices > 0U || out->default_disabled) {
        m7_effective = false;
        selected_prof_idx = 0U;
        selected_input_dpi = default_dpi;
        out->m7_only_scope = false;
    } else {
        m7_effective = true;
        selected_prof_idx = 0U;
        selected_input_dpi = default_dpi;
        out->m7_only_scope = false;
    }

    const uint8_t *mp = mods_base + (size_t)selected_prof_idx * KC_RA_V17_MOD_SIZE;
    kc_ra_utf16le_to_ascii(mp, 256U, out->profile_name, sizeof(out->profile_name));

    kc_ra_accel_mode_t ax_mode = kc_ra_decode_accel_mode(kc_ra_rd_i32(mp + 544U));
    kc_ra_accel_mode_t ay_mode = kc_ra_decode_accel_mode(kc_ra_rd_i32(mp + 2728U));
    bool whole = (mp[4912U] != 0U);
    double out_smooth = kc_ra_rd_f64(mp + 4944U);
    double output_dpi = kc_ra_rd_f64(mp + 4952U);
    double yx_ratio = kc_ra_rd_f64(mp + 4960U);
    double lr_ratio = kc_ra_rd_f64(mp + 4968U);
    double ud_ratio = kc_ra_rd_f64(mp + 4976U);
    double rot_deg = kc_ra_rd_f64(mp + 4984U);
    double snap_deg = kc_ra_rd_f64(mp + 4992U);
    double speed_min = kc_ra_rd_f64(mp + 5000U);
    double speed_max = kc_ra_rd_f64(mp + 5008U);

    if (!isfinite(out_smooth) || !isfinite(output_dpi) || !isfinite(yx_ratio) ||
        !isfinite(lr_ratio) || !isfinite(ud_ratio) || !isfinite(rot_deg) ||
        !isfinite(snap_deg) || !isfinite(speed_min) || !isfinite(speed_max)) {
        return false;
    }

    out->accel_x_mode = ax_mode;
    out->accel_y_mode = ay_mode;
    out->whole_accel = whole;
    out->input_dpi = selected_input_dpi;
    out->cfg.output_dpi = output_dpi;
    out->cfg.yx_ratio = yx_ratio;
    out->cfg.lr_ratio = lr_ratio;
    out->cfg.ud_ratio = ud_ratio;
    out->cfg.rotation_deg = rot_deg;
    out->snap_deg = snap_deg;
    out->clamp_speed = (speed_max > 0.0 && speed_min <= speed_max);
    out->has_output_smoothing = (out_smooth > 1e-6);
    out->effective_sens_mult = (output_dpi / 1000.0) *
        ((selected_input_dpi > 0) ? (1000.0 / (double)selected_input_dpi) : 1.0);
    out->live_read_ok = true;

    if (!m7_effective) {
        out->state = KC_RA_DRV_BYPASSED_M7;
    } else if (ax_mode == KC_RA_ACCEL_NOACCEL &&
               (whole || ay_mode == KC_RA_ACCEL_NOACCEL) &&
               !out->clamp_speed &&
               !out->has_output_smoothing &&
               fabs(snap_deg) < 1e-3 &&
               fabs(out->effective_sens_mult - 1.0) < 1e-4 &&
               fabs(yx_ratio - 1.0) < 1e-4 &&
               fabs(lr_ratio - 1.0) < 1e-4 &&
               fabs(ud_ratio - 1.0) < 1e-4 &&
               fabs(rot_deg) < 1e-3) {
        out->state = KC_RA_DRV_IDENTITY_1TO1;
    } else {
        out->state = KC_RA_DRV_ACTIVE;
    }
    return true;
}

bool kc_ra_live_matches_aim(const kc_ra_live_info_t *live,
                            const kc_ra_profile_fields_t *target,
                            bool target_m7_only) {
    if (!live || !target || !live->live_read_ok || live->state != KC_RA_DRV_ACTIVE) {
        return false;
    }
    if (kc_ra_is_identity_cfg(target)) {
        return false;
    }
    if (live->accel_x_mode != KC_RA_ACCEL_NOACCEL ||
        (!live->whole_accel && live->accel_y_mode != KC_RA_ACCEL_NOACCEL)) {
        return false;
    }
    if (live->clamp_speed || live->has_output_smoothing || fabs(live->snap_deg) >= 1e-3) {
        return false;
    }
    if (live->m7_only_scope != target_m7_only) {
        return false;
    }
    if (target_m7_only) {
        if (live->m7_enabled_devices == 0U || !live->default_disabled || live->other_enabled_devices > 0U) {
            return false;
        }
    } else if (live->default_disabled) {
        return false;
    }
    return fabs(live->effective_sens_mult - (target->output_dpi / 1000.0)) < 0.002 &&
           fabs(live->cfg.yx_ratio - target->yx_ratio) < 0.001 &&
           fabs(live->cfg.lr_ratio - target->lr_ratio) < 0.001 &&
           fabs(live->cfg.ud_ratio - target->ud_ratio) < 0.001 &&
           fabs(live->cfg.rotation_deg - target->rotation_deg) < 0.02;
}

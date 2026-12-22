#include "protocol.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

static wchar_t kc_towupper_ascii(wchar_t ch) {
    if (ch >= L'a' && ch <= L'z') {
        return (wchar_t)(ch - (L'a' - L'A'));
    }
    return ch;
}

static int kc_hex_val(wchar_t ch) {
    if (ch >= L'0' && ch <= L'9') {
        return ch - L'0';
    }
    ch = kc_towupper_ascii(ch);
    if (ch >= L'A' && ch <= L'F') {
        return 10 + (ch - L'A');
    }
    return -1;
}

static size_t kc_build_cmd_report(uint8_t *buf,
                                  size_t buf_cap,
                                  uint16_t report_len,
                                  uint8_t report_id,
                                  uint8_t cmd) {
    size_t target = (report_len >= 2U) ? (size_t)report_len : KEYCHRON_REPORT_SIZE;
    if (!buf || buf_cap < target || target < 2U) {
        return 0;
    }
    memset(buf, 0, target);
    buf[0] = report_id;
    buf[1] = cmd;
    return target;
}

size_t kc_build_status_report(uint8_t *buf, size_t buf_cap, uint16_t report_len) {
    return kc_build_cmd_report(buf, buf_cap, report_len,
                               KEYCHRON_REPORT_ID_CMD, KEYCHRON_CMD_STATUS);
}

size_t kc_build_recv_state_report(uint8_t *buf, size_t buf_cap, uint16_t report_len) {
    return kc_build_cmd_report(buf, buf_cap, report_len,
                               KEYCHRON_REPORT_ID_INFO, KEYCHRON_CMD_RECV_STATE);
}

bool kc_parse_recv_state_response(const uint8_t *buf,
                                  size_t len,
                                  uint16_t *out_vid,
                                  uint16_t *out_pid,
                                  bool *out_connected) {
    if (!buf || len < KEYCHRON_RECV_SLOTS_OFFSET + KEYCHRON_RECV_SLOT_STRIDE) {
        return false;
    }
    if ((buf[0] != KEYCHRON_REPORT_ID_INFO && buf[0] != KEYCHRON_REPORT_ID_INFO_RESP) ||
        buf[1] != KEYCHRON_CMD_RECV_STATE) {
        return false;
    }

    bool have_any = false;
    uint16_t first_vid = 0U;
    uint16_t first_pid = 0U;

    for (size_t slot = 0U; slot < KEYCHRON_RECV_MAX_SLOTS; ++slot) {
        size_t off = KEYCHRON_RECV_SLOTS_OFFSET + slot * KEYCHRON_RECV_SLOT_STRIDE;
        if (off + KEYCHRON_RECV_SLOT_STRIDE > len) {
            break;
        }
        uint16_t svid = (uint16_t)((uint16_t)buf[off] | ((uint16_t)buf[off + 1U] << 8));
        uint16_t spid = (uint16_t)((uint16_t)buf[off + 2U] | ((uint16_t)buf[off + 3U] << 8));
        bool conn = (buf[off + 4U] != 0U);
        if (svid == 0U || spid == 0U) {
            continue;
        }
        if (!have_any) {
            have_any = true;
            first_vid = svid;
            first_pid = spid;
        }
        if (conn) {
            if (out_vid) *out_vid = svid;
            if (out_pid) *out_pid = spid;
            if (out_connected) *out_connected = true;
            return true;
        }
    }

    if (!have_any) {
        return false;
    }
    if (out_vid) *out_vid = first_vid;
    if (out_pid) *out_pid = first_pid;
    if (out_connected) *out_connected = false;
    return true;
}

const char *kc_proto_name(kc_mouse_proto_t proto) {
    switch (proto) {
        case KC_PROTO_KC_LITE:   return "kc_lite";
        case KC_PROTO_8K_NORDIC: return "8k_nordic";
        case KC_PROTO_4K:        return "4k";
        default:                 return "8k";
    }
}

kc_mouse_proto_t kc_guess_proto_for_pid(uint16_t pid, uint16_t usage_page) {
    switch (pid) {
        case 0xD037U:
        case 0xD03CU:
        case 0xD040U:
        case 0xD041U:
        case 0xD045U:
        case 0xD046U:
            return KC_PROTO_4K;
        default:
            (void)usage_page;
            return KC_PROTO_8K;
    }
}

const char *kc_model_name_for_pid(uint16_t pid) {
    switch (pid) {
        case 0xD037U: return "Keychron M3 Mini 4K";
        case 0xD03CU: return "Keychron M3 4K";
        case 0xD040U: return "Keychron M4 4K";
        case 0xD041U: return "Keychron M3 Mini 4K Metal";
        case 0xD045U: return "Keychron M2 4K";
        case 0xD046U: return "Keychron M6 4K";
        case 0xD048U: return "Keychron M5";
        case 0xD049U: return "Keychron M6 8K";
        case 0xD050U: return "Keychron M3 8K";
        case 0xD053U: return "Keychron M4 8K";
        case 0xD054U: return "Keychron M1 8K";
        case 0xD056U: return "Keychron M7 8K";
        case 0xD064U: return "Keychron M6";
        case 0xD067U: return "Keychron M6 SE";
        case 0xD068U: return "Keychron M5";
        case 0xD069U: return "Keychron M7";
        case 0xD06AU: return "Keychron Nape";
        default:      return NULL;
    }
}

bool kc_parse_battery_status(const uint8_t *buf,
                             size_t len,
                             uint8_t *out_pct,
                             bool *out_charging) {
    if (!buf || !out_pct || len <= KEYCHRON_BATTERY_OFFSET) {
        return false;
    }
    if (buf[0] != KEYCHRON_REPORT_ID_RESP || buf[1] != KEYCHRON_CMD_STATUS) {
        return false;
    }
    uint8_t raw = buf[KEYCHRON_BATTERY_OFFSET];
    uint8_t pct = (uint8_t)(raw & KEYCHRON_BATTERY_LEVEL);
    if (pct > 100U) {
        return false;
    }
    *out_pct = pct;
    if (out_charging) {
        *out_charging = (raw & KEYCHRON_BATTERY_CHARGING) != 0U;
    }
    return true;
}

bool kc_parse_status_telemetry(const uint8_t *buf,
                               size_t len,
                               uint8_t work_mode,
                               kc_mouse_telemetry_t *out) {
    static const uint32_t k_hz_tbl[7] = {125U, 500U, 1000U, 2000U, 4000U, 8000U, 250U};
    if (!out) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    if (!buf || len < 63U) {
        return false;
    }
    if (buf[0] != KEYCHRON_REPORT_ID_RESP || buf[1] != KEYCHRON_CMD_STATUS) {
        return false;
    }

    const uint8_t *r = buf + 1;
    uint8_t wm = (work_mode < 3U) ? work_mode : 0U;

    out->profile_current = (r[1] < 5U) ? r[1] : 0U;
    out->profile_count = (r[50] >= 1U && r[50] <= 5U) ? r[50] : 5U;
    out->dpi_stage_count = (r[16] >= 1U && r[16] <= 5U) ? r[16] : 5U;
    out->poll_stage_count = (r[49] >= 1U && r[49] <= 6U) ? r[49] : 6U;

    uint8_t ds = (uint8_t)(r[2U + wm] & 0x0FU);
    uint8_t ps = (uint8_t)((r[2U + wm] >> 4) & 0x0FU);
    out->dpi_stage = (ds < out->dpi_stage_count) ? ds : 0U;
    out->poll_stage = (ps < out->poll_stage_count) ? ps : 0U;

    uint16_t raw_dpi = (uint16_t)((uint16_t)r[5U + 2U * out->dpi_stage] |
                                  ((uint16_t)r[6U + 2U * out->dpi_stage] << 8));
    out->dpi_value = (raw_dpi >= 50U && raw_dpi <= 30000U) ? raw_dpi : 0U;

    uint8_t pcode = r[43U + out->poll_stage];
    out->polling_hz = (pcode < 7U) ? k_hz_tbl[pcode] : 0U;
    out->fps20k = (r[52] & 1U) != 0U;

    out->valid = (out->dpi_value >= 50U && out->polling_hz > 0U);
    if (!out->valid) {
        memset(out, 0, sizeof(*out));
        return false;
    }
    return true;
}

bool kc_parse_battery_response(const uint8_t *buf, size_t len, uint8_t *out_pct) {
    return kc_parse_battery_status(buf, len, out_pct, NULL);
}

int kc_extract_mi_from_path_w(const wchar_t *path) {
    if (!path) {
        return -1;
    }
    for (size_t i = 0; path[i] != L'\0'; ++i) {
        if ((path[i] == L'&' || path[i] == L'\\' || path[i] == L'#') &&
            kc_towupper_ascii(path[i + 1]) == L'M' &&
            kc_towupper_ascii(path[i + 2]) == L'I' &&
            path[i + 3] == L'_') {
            int hi = kc_hex_val(path[i + 4]);
            if (hi >= 0) {
                int lo = kc_hex_val(path[i + 5]);
                if (lo >= 0) {
                    wchar_t next = path[i + 6];
                    if (next == L'\0' || next == L'&' || next == L'#' || next == L'\\') {
                        return (hi << 4) | lo;
                    }
                }
            }
        }
    }
    return -1;
}

static bool kc_find_hex_tag_u16_w(const wchar_t *path, const char *tag3, uint16_t *out_val) {
    if (!path || !tag3) {
        return false;
    }
    wchar_t t0 = (wchar_t)(unsigned char)tag3[0];
    wchar_t t1 = (wchar_t)(unsigned char)tag3[1];
    wchar_t t2 = (wchar_t)(unsigned char)tag3[2];

    for (size_t i = 0; path[i] != L'\0'; ++i) {
        bool at_boundary = (i == 0U || path[i - 1U] == L'&' || path[i - 1U] == L'_' ||
                            path[i - 1U] == L'#' || path[i - 1U] == L'\\');
        if (at_boundary &&
            kc_towupper_ascii(path[i]) == t0 &&
            kc_towupper_ascii(path[i + 1]) == t1 &&
            kc_towupper_ascii(path[i + 2]) == t2 &&
            (path[i + 3] == L'_' || path[i + 3] == L'&')) {
            uint32_t acc = 0U;
            size_t digits = 0U;
            size_t k = i + 4U;
            while (digits < 8U) {
                int hv = kc_hex_val(path[k]);
                if (hv < 0) {
                    break;
                }
                acc = (acc << 4) | (uint32_t)hv;
                digits++;
                k++;
            }
            wchar_t term = path[k];
            if (digits >= 4U &&
                (term == L'\0' || term == L'&' || term == L'_' || term == L'#' || term == L'\\')) {
                *out_val = (uint16_t)(acc & 0xFFFFU);
                return true;
            }
        }
    }
    return false;
}

bool kc_path_might_match_vid_w(const wchar_t *path, uint16_t filter_vid) {
    if (!path || filter_vid == 0U) {
        return true;
    }
    uint16_t found_vid = 0U;
    if (!kc_find_hex_tag_u16_w(path, "VID", &found_vid)) {
        return true;
    }
    return found_vid == filter_vid;
}

bool kc_raw_path_matches_target_w(const wchar_t *path,
                                  uint16_t target_vid,
                                  uint16_t target_pid) {
    if (!path || !path[0]) {
        return false;
    }
    uint16_t found_vid = 0U;
    if (!kc_find_hex_tag_u16_w(path, "VID", &found_vid)) {
        return false;
    }
    if (target_vid != 0U && found_vid != target_vid) {
        return false;
    }
    if (target_pid != 0U) {
        uint16_t found_pid = 0U;
        if (!kc_find_hex_tag_u16_w(path, "PID", &found_pid) || found_pid != target_pid) {
            return false;
        }
    }
    return true;
}

bool kc_contains_ascii_ci_w(const wchar_t *haystack, const char *needle) {
    if (!haystack || !needle || !needle[0]) {
        return false;
    }
    size_t nlen = strlen(needle);
    for (size_t i = 0; haystack[i] != L'\0'; ++i) {
        size_t j = 0;
        while (j < nlen && haystack[i + j] != L'\0') {
            wchar_t hc = kc_towupper_ascii(haystack[i + j]);
            wchar_t nc = kc_towupper_ascii((wchar_t)(unsigned char)needle[j]);
            if (hc != nc) {
                break;
            }
            ++j;
        }
        if (j == nlen) {
            return true;
        }
    }
    return false;
}

uint16_t kc_clamp_report_len(uint16_t reported) {
    if (reported < 2U) {
        return KEYCHRON_REPORT_SIZE;
    }
    if (reported > KEYCHRON_MAX_REPORT_SIZE) {
        return KEYCHRON_MAX_REPORT_SIZE;
    }
    return reported;
}

uint32_t kc_clamp_poll_minutes(uint32_t minutes) {
    switch (minutes) {
        case 5U:
        case 15U:
        case 30U:
        case 60U:
            return minutes;
        default:
            return 30U;
    }
}

uint8_t kc_clamp_low_alert(uint32_t pct) {
    switch (pct) {
        case 0U:
        case 10U:
        case 15U:
        case 20U:
            return (uint8_t)pct;
        default:
            return (uint8_t)KEYCHRON_LOW_BATTERY_PCT;
    }
}

int kc_score_candidate(const kc_hid_candidate_t *cand,
                       uint16_t preferred_vid,
                       uint16_t preferred_pid,
                       int preferred_interface) {
    if (!cand) {
        return -1;
    }
    if (preferred_vid != 0U && cand->vid != preferred_vid) {
        return -1;
    }
    if (preferred_pid != 0U && cand->pid != preferred_pid) {
        return -1;
    }
    if (preferred_interface >= 0 && cand->interface_number != preferred_interface) {
        return -1;
    }

    /* When caller pinned exact interface and PID, allow it directly. */
    if (preferred_pid != 0U && preferred_interface >= 0) {
        return (cand->usage_page >= 0xFF00U) ? 1000 : 500;
    }

    /* Auto-detection must strictly inspect vendor-defined usage pages (>= 0xFF00). */
    if (cand->usage_page < 0xFF00U) {
        return -1;
    }

    int score = 10;
    if (cand->usage_page == KEYCHRON_VENDOR_USAGE_PAGE) {
        score += 1000;
    } else {
        score += 200;
        if (cand->usage_page != KEYCHRON_VIA_USAGE_PAGE) {
            score += 100;
        }
    }
    if (cand->interface_number == KEYCHRON_DEFAULT_INTERFACE) {
        score += 300;
    }
    /* Prefer direct wired mouse over receiver dongle when both are connected. */
    if (preferred_pid == 0U && cand->pid != 0U && cand->pid != KEYCHRON_RECEIVER_PID) {
        score += 50;
    }
    return score;
}

void kc_poll_state_init(kc_poll_state_t *st) {
    if (!st) {
        return;
    }
    memset(st, 0, sizeof(*st));
}

void kc_poll_state_record_success(kc_poll_state_t *st,
                                  uint8_t pct,
                                  bool charging,
                                  uint64_t now_ms) {
    if (!st) {
        return;
    }
    if (charging) {
        st->has_drain_anchor = false;
        st->drain_anchor_pct = pct;
        st->active_drain_ms = 0ULL;
        st->drain_gap_tainted = false;
    } else if (!st->has_drain_anchor || st->last_charging || pct > st->drain_anchor_pct) {
        st->has_drain_anchor = true;
        st->drain_anchor_pct = pct;
        st->active_drain_ms = 0ULL;
        st->drain_gap_tainted = false;
    } else if (st->has_reading) {
        if (now_ms >= st->last_success_ms) {
            uint64_t dt = now_ms - st->last_success_ms;
            if (!st->drain_gap_tainted && dt <= KEYCHRON_DRAIN_MAX_GAP_MS) {
                st->active_drain_ms += dt;
            } else if (pct < st->last_pct) {
                /* Exclude drops that happened while disconnected or asleep > max gap. */
                uint8_t lost_offline = (uint8_t)(st->last_pct - pct);
                st->drain_anchor_pct = (st->drain_anchor_pct >= lost_offline)
                    ? (uint8_t)(st->drain_anchor_pct - lost_offline)
                    : pct;
            }
        } else if (pct < st->last_pct) {
            uint8_t lost_offline = (uint8_t)(st->last_pct - pct);
            st->drain_anchor_pct = (st->drain_anchor_pct >= lost_offline)
                ? (uint8_t)(st->drain_anchor_pct - lost_offline)
                : pct;
        }
        st->drain_gap_tainted = false;
    }

    st->has_reading = true;
    st->last_pct = pct;
    st->last_charging = charging;
    st->last_success_ms = now_ms;
    st->consecutive_failures = 0;
}

void kc_poll_state_record_failure(kc_poll_state_t *st) {
    if (!st) {
        return;
    }
    if (st->consecutive_failures < UINT32_MAX) {
        st->consecutive_failures++;
    }
    /* Exclude sleep/disconnect gaps from active drain-rate accumulation. */
    st->drain_gap_tainted = true;
}

uint32_t kc_next_wait_ms_for(const kc_poll_state_t *st, uint32_t normal_interval_ms) {
    static const uint32_t k_backoff_ms[] = {
        30U * 1000U,
        60U * 1000U,
        120U * 1000U,
        300U * 1000U,
    };
    if (normal_interval_ms < 10000U) {
        normal_interval_ms = 10000U;
    }
    if (!st || st->consecutive_failures == 0U) {
        if (st && st->has_reading && st->last_charging &&
            normal_interval_ms > KEYCHRON_CHARGING_POLL_MS) {
            return KEYCHRON_CHARGING_POLL_MS;
        }
        return normal_interval_ms;
    }
    size_t idx = (size_t)(st->consecutive_failures - 1U);
    size_t max_idx = (sizeof(k_backoff_ms) / sizeof(k_backoff_ms[0])) - 1U;
    if (idx > max_idx) {
        idx = max_idx;
    }
    return k_backoff_ms[idx];
}

uint32_t kc_next_wait_ms_for_wake(const kc_poll_state_t *st,
                                   uint32_t normal_interval_ms,
                                   bool raw_wake_armed) {
    uint32_t base = kc_next_wait_ms_for(st, normal_interval_ms);
    if (!raw_wake_armed || !st || st->consecutive_failures < 5U) {
        return base;
    }
    if (normal_interval_ms < 10000U) {
        normal_interval_ms = 10000U;
    }
    return (normal_interval_ms > base) ? normal_interval_ms : base;
}

uint32_t kc_next_wait_ms(const kc_poll_state_t *st) {
    return kc_next_wait_ms_for(st, KEYCHRON_POLL_INTERVAL_MS);
}

bool kc_should_show_error_glyph(const kc_poll_state_t *st) {
    if (!st) {
        return true;
    }
    if (!st->has_reading) {
        return st->consecutive_failures > 0U;
    }
    return st->consecutive_failures > KEYCHRON_STALE_GRACE_MAX;
}

bool kc_check_low_battery_alert(kc_poll_state_t *st, uint8_t threshold_pct) {
    if (!st || threshold_pct == 0U || !st->has_reading || st->consecutive_failures > 0U) {
        return false;
    }
    if ((unsigned)st->last_pct >= (unsigned)threshold_pct + KEYCHRON_LOW_BATTERY_HYST) {
        st->low_battery_notified = false;
        return false;
    }
    if (st->last_charging) {
        return false;
    }
    if (st->last_pct <= threshold_pct && !st->low_battery_notified) {
        st->low_battery_notified = true;
        return true;
    }
    return false;
}

bool kc_check_full_battery_alert(kc_poll_state_t *st, bool enabled) {
    if (!st || !enabled || !st->has_reading || st->consecutive_failures > 0U) {
        return false;
    }
    if (st->last_pct <= (uint8_t)(100U - KEYCHRON_LOW_BATTERY_HYST)) {
        st->full_battery_notified = false;
        return false;
    }
    if (st->last_charging && st->last_pct == 100U && !st->full_battery_notified) {
        st->full_battery_notified = true;
        return true;
    }
    return false;
}

bool kc_estimate_drain(const kc_poll_state_t *st,
                       uint32_t *out_rate_pct_x10,
                       uint32_t *out_hours_x10) {
    if (!st || !st->has_reading || st->last_charging || !st->has_drain_anchor ||
        st->active_drain_ms < KEYCHRON_DRAIN_MIN_SPAN_MS) {
        return false;
    }
    if (st->drain_anchor_pct <= st->last_pct) {
        return false;
    }
    uint32_t drop = (uint32_t)(st->drain_anchor_pct - st->last_pct);
    if (drop < 2U) {
        return false;
    }

    uint64_t num_rate = (uint64_t)drop * 36000000ULL + (st->active_drain_ms / 2ULL);
    uint64_t rate_x10 = num_rate / st->active_drain_ms;
    if (rate_x10 < 1ULL || rate_x10 > 500ULL) {
        return false;
    }

    uint64_t denom_ms = (uint64_t)drop * 360000ULL;
    uint64_t rem_hours_x10 = ((uint64_t)st->last_pct * st->active_drain_ms + (denom_ms / 2ULL)) / denom_ms;

    if (out_rate_pct_x10) {
        *out_rate_pct_x10 = (uint32_t)rate_x10;
    }
    if (out_hours_x10) {
        *out_hours_x10 = (uint32_t)rem_hours_x10;
    }
    return true;
}

bool kc_parse_u16_w(const wchar_t *arg, uint16_t *out) {
    if (!arg || !out || !arg[0] || iswspace((wint_t)arg[0]) ||
        arg[0] == L'-' || arg[0] == L'+') {
        return false;
    }
    int base = (arg[0] == L'0' && (arg[1] == L'x' || arg[1] == L'X')) ? 16 : 10;
    if (base == 16 && arg[2] == L'\0') {
        return false;
    }
    errno = 0;
    wchar_t *end = NULL;
    unsigned long val = wcstoul(arg, &end, base);
    if (errno == ERANGE || !end || end == arg || *end != L'\0' || val > 0xFFFFUL) {
        return false;
    }
    *out = (uint16_t)val;
    return true;
}

bool kc_parse_int_range_w(const wchar_t *arg, int min_val, int max_val, int *out) {
    if (!arg || !out || !arg[0] || iswspace((wint_t)arg[0]) || arg[0] == L'+') {
        return false;
    }
    int base = 10;
    if (arg[0] == L'0' && (arg[1] == L'x' || arg[1] == L'X')) {
        if (arg[2] == L'\0') {
            return false;
        }
        base = 16;
    }
    errno = 0;
    wchar_t *end = NULL;
    long val = wcstol(arg, &end, base);
    if (errno == ERANGE || !end || end == arg || *end != L'\0' ||
        val < (long)min_val || val > (long)max_val) {
        return false;
    }
    *out = (int)val;
    return true;
}

size_t kc_json_escape(const char *src, char *dst, size_t dst_cap) {
    if (!src) {
        src = "";
    }
    size_t out_idx = 0U;
    size_t written = 0U;
    bool trunc = false;
    for (const unsigned char *p = (const unsigned char *)src; *p != '\0'; ++p) {
        unsigned char c = *p;
        char seq[7];
        size_t seq_len = 0U;
        if (c == '"' || c == '\\') {
            seq[0] = '\\';
            seq[1] = (char)c;
            seq_len = 2U;
        } else if (c == '\b') {
            memcpy(seq, "\\b", 2);
            seq_len = 2U;
        } else if (c == '\f') {
            memcpy(seq, "\\f", 2);
            seq_len = 2U;
        } else if (c == '\n') {
            memcpy(seq, "\\n", 2);
            seq_len = 2U;
        } else if (c == '\r') {
            memcpy(seq, "\\r", 2);
            seq_len = 2U;
        } else if (c == '\t') {
            memcpy(seq, "\\t", 2);
            seq_len = 2U;
        } else if (c < 0x20U) {
            snprintf(seq, sizeof(seq), "\\u%04x", (unsigned)c);
            seq_len = 6U;
        } else {
            seq[0] = (char)c;
            seq_len = 1U;
        }

        if (!trunc && dst && dst_cap > 0U) {
            size_t extra_bytes = 0U;
            if (c >= 0xC0U && seq_len == 1U) {
                /* Keep multi-byte UTF-8 sequences whole so truncation never splits codepoints. */
                size_t seq_bytes = ((c & 0xE0U) == 0xC0U) ? 2U
                    : (((c & 0xF0U) == 0xE0U) ? 3U
                    : (((c & 0xF8U) == 0xF0U) ? 4U : 1U));
                size_t rem_src = 1U;
                while (rem_src < seq_bytes && (p[rem_src] & 0xC0U) == 0x80U) {
                    rem_src++;
                }
                extra_bytes = (rem_src == seq_bytes) ? (seq_bytes - 1U) : 0U;
            }
            size_t avail = (dst_cap - 1U) - written;
            if (seq_len + extra_bytes <= avail) {
                memcpy(dst + written, seq, seq_len);
                written += seq_len;
            } else {
                trunc = true;
            }
        }
        out_idx += seq_len;
    }
    if (dst && dst_cap > 0U) {
        dst[written] = '\0';
    }
    return out_idx;
}

void kc_protector_persist_init(kc_protector_persist_t *p, uint64_t now_unix) {
    if (!p) {
        return;
    }
    memset(p, 0, sizeof(*p));
    p->mode = (uint8_t)KC_PROT_LONGEVITY;
    p->laptop_guard = true;
    p->last_cal_unix = now_unix;
}

uint8_t kc_clamp_protector_mode(uint32_t raw_mode) {
    switch (raw_mode) {
        case KC_PROT_OFF:       return (uint8_t)KC_PROT_OFF;
        case KC_PROT_BALANCED:  return (uint8_t)KC_PROT_BALANCED;
        default:                return (uint8_t)KC_PROT_LONGEVITY;
    }
}

void kc_protector_bounds(uint8_t mode, uint8_t *out_min_pct, uint8_t *out_max_pct) {
    uint8_t min_p = 0U;
    uint8_t max_p = 100U;
    if (mode == (uint8_t)KC_PROT_LONGEVITY) {
        min_p = (uint8_t)KC_PROT_LONGEVITY_MIN_PCT;
        max_p = (uint8_t)KC_PROT_LONGEVITY_MAX_PCT;
    } else if (mode == (uint8_t)KC_PROT_BALANCED) {
        min_p = (uint8_t)KC_PROT_BALANCED_MIN_PCT;
        max_p = (uint8_t)KC_PROT_BALANCED_MAX_PCT;
    }
    if (out_min_pct) *out_min_pct = min_p;
    if (out_max_pct) *out_max_pct = max_p;
}

void kc_protector_runtime_init(kc_protector_runtime_t *rt) {
    if (!rt) {
        return;
    }
    memset(rt, 0, sizeof(*rt));
}

void kc_protector_runtime_reset_session(kc_protector_runtime_t *rt) {
    if (!rt) {
        return;
    }
    rt->has_prev_pct = false;
    rt->prev_pct = 0U;
    rt->charge_soon_notified = false;
    rt->charge_limit_notified = false;
    rt->laptop_guard_notified = false;
    rt->pending_cal_complete = false;
}

bool kc_protector_record_sample(kc_protector_persist_t *p,
                                kc_protector_runtime_t *rt,
                                uint8_t pct,
                                bool charging,
                                uint64_t now_unix,
                                bool *out_cal_completed) {
    if (out_cal_completed) {
        *out_cal_completed = false;
    }
    if (!p || !rt || pct > 100U) {
        return false;
    }

    bool dirty = false;
    if (now_unix > 0ULL && p->last_cal_unix == 0ULL) {
        p->last_cal_unix = now_unix;
        dirty = true;
    }

    if (!rt->has_prev_pct) {
        rt->has_prev_pct = true;
        rt->prev_pct = pct;
    } else if (charging) {
        if (pct > rt->prev_pct) {
            uint32_t delta = (uint32_t)(pct - rt->prev_pct);
            uint32_t cap = UINT32_MAX - delta;
            p->cum_charged_pct = (p->cum_charged_pct <= cap)
                ? (p->cum_charged_pct + delta)
                : UINT32_MAX;
            rt->prev_pct = pct;
            dirty = true;
        } else if ((uint32_t)(rt->prev_pct - pct) >= 2U) {
            /* Require >= 2% drop while plugged in so 1% trickle wobble never inflates cycles. */
            rt->prev_pct = pct;
        }
    } else {
        rt->prev_pct = pct;
    }

    if (p->calibrating && charging && pct == 100U) {
        p->calibrating = false;
        p->cum_charged_pct = 0U;
        if (now_unix > 0ULL) {
            p->last_cal_unix = now_unix;
        }
        p->cal_snooze_until = 0ULL;
        rt->cal_due_notified = false;
        rt->charge_limit_notified = true;
        rt->pending_cal_complete = true;
        if (out_cal_completed) {
            *out_cal_completed = true;
        }
        dirty = true;
    }

    return dirty;
}

bool kc_protector_is_cal_due(const kc_protector_persist_t *p,
                             uint64_t now_unix,
                             uint32_t *out_days,
                             uint32_t *out_cycles_x10) {
    if (!p) {
        if (out_days) *out_days = 0U;
        if (out_cycles_x10) *out_cycles_x10 = 0U;
        return false;
    }

    uint64_t elapsed_sec = (now_unix > p->last_cal_unix && p->last_cal_unix > 0ULL)
        ? (now_unix - p->last_cal_unix)
        : 0ULL;
    uint64_t days64 = elapsed_sec / 86400ULL;
    uint32_t days = (days64 > (uint64_t)UINT32_MAX) ? UINT32_MAX : (uint32_t)days64;
    uint32_t cycles_x10 = (p->cum_charged_pct <= UINT32_MAX - 5U)
        ? ((p->cum_charged_pct + 5U) / 10U)
        : (p->cum_charged_pct / 10U);

    if (out_days) *out_days = days;
    if (out_cycles_x10) *out_cycles_x10 = cycles_x10;

    if (p->mode == (uint8_t)KC_PROT_OFF || p->calibrating) {
        return false;
    }
    if (p->cal_snooze_until > 0ULL && now_unix < p->cal_snooze_until) {
        return false;
    }
    bool cycle_due = (p->cum_charged_pct >= KC_CAL_CYCLE_TARGET_PCT);
    bool days_due = (days >= KC_CAL_INTERVAL_DAYS &&
                     p->cum_charged_pct >= KC_CAL_MIN_DAYS_CYCLES_PCT) ||
                    (days >= KC_CAL_MAX_IDLE_DAYS);
    return cycle_due || days_due;
}

bool kc_protector_set_calibrating(kc_protector_persist_t *p,
                                  kc_protector_runtime_t *rt,
                                  bool enable) {
    if (!p) {
        return false;
    }
    if (enable && p->mode == (uint8_t)KC_PROT_OFF) {
        return false;
    }
    bool changed = (p->calibrating != enable);
    p->calibrating = enable;
    if (rt) {
        rt->pending_cal_complete = false;
        rt->charge_limit_notified = false;
        if (enable) {
            rt->cal_due_notified = true;
        }
    }
    return changed;
}

void kc_protector_snooze_calibration(kc_protector_persist_t *p,
                                     kc_protector_runtime_t *rt,
                                     uint64_t now_unix) {
    if (!p) {
        return;
    }
    p->cal_snooze_until = now_unix + (uint64_t)KC_CAL_SNOOZE_DAYS * 86400ULL;
    if (rt) {
        rt->cal_due_notified = false;
    }
}

void kc_protector_reset_calibration(kc_protector_persist_t *p,
                                    kc_protector_runtime_t *rt,
                                    uint64_t now_unix) {
    if (!p) {
        return;
    }
    p->calibrating = false;
    p->cum_charged_pct = 0U;
    p->last_cal_unix = now_unix;
    p->cal_snooze_until = 0ULL;
    if (rt) {
        rt->cal_due_notified = false;
        rt->pending_cal_complete = false;
        rt->charge_limit_notified = false;
    }
}

kc_battery_visual_t kc_compute_battery_visual(const kc_poll_state_t *poll,
                                              const kc_protector_persist_t *p,
                                              uint8_t low_alert_pct) {
    if (!poll || !poll->has_reading) {
        return KC_VIS_NORMAL;
    }
    if (poll->consecutive_failures > 0U) {
        return KC_VIS_STALE;
    }

    uint8_t min_p = 0U;
    uint8_t max_p = 100U;
    if (p) {
        kc_protector_bounds(p->mode, &min_p, &max_p);
    }

    if (poll->last_charging) {
        if (p && p->mode != (uint8_t)KC_PROT_OFF && !p->calibrating &&
            poll->last_pct >= max_p) {
            return KC_VIS_CHARGE_LIMIT;
        }
        return KC_VIS_CHARGING;
    }

    if (low_alert_pct > 0U && poll->last_pct <= low_alert_pct) {
        return KC_VIS_LOW;
    }
    if (p && p->mode != (uint8_t)KC_PROT_OFF && min_p > 0U && poll->last_pct <= min_p) {
        return KC_VIS_CHARGE_SOON;
    }
    return KC_VIS_NORMAL;
}

bool kc_check_charge_soon_alert(const kc_poll_state_t *poll,
                                const kc_protector_persist_t *p,
                                kc_protector_runtime_t *rt,
                                uint8_t low_alert_pct) {
    if (!poll || !p || !rt || p->mode == (uint8_t)KC_PROT_OFF ||
        !poll->has_reading || poll->consecutive_failures > 0U) {
        return false;
    }
    uint8_t min_p = 0U;
    kc_protector_bounds(p->mode, &min_p, NULL);
    if (min_p == 0U) {
        return false;
    }
    if ((unsigned)poll->last_pct >= (unsigned)min_p + KC_PROT_HYST_PCT) {
        rt->charge_soon_notified = false;
        return false;
    }
    if (poll->last_charging) {
        return false;
    }
    if (poll->last_pct <= min_p) {
        /* Urgent critical low alert takes precedence at <= low_alert_pct. */
        if (low_alert_pct > 0U && poll->last_pct <= low_alert_pct) {
            return false;
        }
        if (!rt->charge_soon_notified) {
            rt->charge_soon_notified = true;
            return true;
        }
    }
    return false;
}

bool kc_check_charge_limit_alert(const kc_poll_state_t *poll,
                                 const kc_protector_persist_t *p,
                                 kc_protector_runtime_t *rt) {
    if (!poll || !p || !rt || p->mode == (uint8_t)KC_PROT_OFF || p->calibrating ||
        !poll->has_reading || poll->consecutive_failures > 0U) {
        return false;
    }
    uint8_t max_p = 100U;
    kc_protector_bounds(p->mode, NULL, &max_p);
    if (poll->last_pct <= (uint8_t)(max_p - KC_PROT_HYST_PCT)) {
        rt->charge_limit_notified = false;
        return false;
    }
    if (poll->last_charging && poll->last_pct >= max_p && !rt->charge_limit_notified) {
        rt->charge_limit_notified = true;
        return true;
    }
    return false;
}

bool kc_check_laptop_guard_alert(const kc_poll_state_t *poll,
                                 const kc_protector_persist_t *p,
                                 kc_protector_runtime_t *rt,
                                 bool has_sys_battery,
                                 bool on_laptop_battery,
                                 uint8_t laptop_pct) {
    if (!poll || !p || !rt || p->mode == (uint8_t)KC_PROT_OFF ||
        !p->laptop_guard || p->calibrating || !has_sys_battery ||
        !poll->has_reading || poll->consecutive_failures > 0U) {
        return false;
    }
    if (!on_laptop_battery || !poll->last_charging) {
        if (!on_laptop_battery || laptop_pct >= (uint8_t)(KC_LAPTOP_GUARD_PCT + KC_PROT_HYST_PCT)) {
            rt->laptop_guard_notified = false;
        }
        return false;
    }
    if (laptop_pct <= KC_LAPTOP_GUARD_PCT && poll->last_pct >= KC_LAPTOP_GUARD_MOUSE_MIN) {
        if (!rt->laptop_guard_notified) {
            rt->laptop_guard_notified = true;
            return true;
        }
    }
    return false;
}

bool kc_check_cal_due_alert(const kc_poll_state_t *poll,
                            const kc_protector_persist_t *p,
                            kc_protector_runtime_t *rt,
                            uint64_t now_unix) {
    if (!poll || !p || !rt || !poll->has_reading || poll->consecutive_failures > 0U) {
        return false;
    }
    if (!kc_protector_is_cal_due(p, now_unix, NULL, NULL)) {
        return false;
    }
    if (!rt->cal_due_notified) {
        rt->cal_due_notified = true;
        return true;
    }
    return false;
}

static bool kc_parse_u32_part(const char **p_cur, uint32_t *out_val) {
    const char *p = *p_cur;
    if (!p || *p < '0' || *p > '9') {
        return false;
    }
    uint64_t acc = 0ULL;
    while (*p >= '0' && *p <= '9') {
        acc = acc * 10ULL + (uint64_t)(*p - '0');
        if (acc > 999999ULL) {
            return false;
        }
        p++;
    }
    *out_val = (uint32_t)acc;
    *p_cur = p;
    return true;
}

bool kc_parse_semver(const char *s, kc_semver_t *out) {
    if (!s || !out) {
        return false;
    }
    if (*s == 'v' || *s == 'V') {
        s++;
    }
    uint32_t maj = 0U, min = 0U, pat = 0U;
    if (!kc_parse_u32_part(&s, &maj) || *s != '.') {
        return false;
    }
    s++;
    if (!kc_parse_u32_part(&s, &min) || *s != '.') {
        return false;
    }
    s++;
    if (!kc_parse_u32_part(&s, &pat) || *s != '\0') {
        return false;
    }
    out->major = maj;
    out->minor = min;
    out->patch = pat;
    return true;
}

int kc_compare_semver(kc_semver_t a, kc_semver_t b) {
    if (a.major != b.major) return (a.major < b.major) ? -1 : 1;
    if (a.minor != b.minor) return (a.minor < b.minor) ? -1 : 1;
    if (a.patch != b.patch) return (a.patch < b.patch) ? -1 : 1;
    return 0;
}

static bool kc_is_hex64(const char *s, char out_lower[65]) {
    if (!s || strlen(s) != 64U) {
        return false;
    }
    for (size_t i = 0; i < 64U; ++i) {
        char c = s[i];
        if (c >= '0' && c <= '9') {
            out_lower[i] = c;
        } else if (c >= 'a' && c <= 'f') {
            out_lower[i] = c;
        } else if (c >= 'A' && c <= 'F') {
            out_lower[i] = (char)(c + ('a' - 'A'));
        } else {
            return false;
        }
    }
    out_lower[64] = '\0';
    return true;
}

bool kc_validate_release_url(const char *url) {
    if (!url || url[0] == '\0') {
        return false;
    }
    size_t pfx_len = strlen(KC_RELEASE_URL_PREFIX);
    size_t vlen = strlen(url);
    if (vlen <= pfx_len + 4U || vlen >= 512U) {
        return false;
    }
    if (strncmp(url, KC_RELEASE_URL_PREFIX, pfx_len) != 0) {
        return false;
    }
    if (strcmp(url + vlen - 4U, ".zip") != 0) {
        return false;
    }
    const char *rest = url + pfx_len;
    for (size_t i = 0; rest[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)rest[i];
        bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                       (c >= '0' && c <= '9') || c == '.' || c == '_' ||
                       c == '-' || c == '/';
        if (!allowed) {
            return false;
        }
        if (rest[i] == '.' && rest[i + 1] == '.') {
            char prev = (i == 0U) ? '/' : rest[i - 1U];
            char next = rest[i + 2U];
            if ((prev == '/' || i == 0U) && (next == '/' || next == '\0')) {
                return false;
            }
        }
    }
    return true;
}

typedef struct kc_manifest_scan {
    const char *p;
    const char *end;
} kc_manifest_scan_t;

static void kc_ms_ws(kc_manifest_scan_t *ms) {
    while (ms->p < ms->end &&
           (*ms->p == ' ' || *ms->p == '\t' || *ms->p == '\r' || *ms->p == '\n')) {
        ms->p++;
    }
}

static bool kc_ms_consume(kc_manifest_scan_t *ms, char ch) {
    kc_ms_ws(ms);
    if (ms->p < ms->end && *ms->p == ch) {
        ms->p++;
        return true;
    }
    return false;
}

static bool kc_ms_read_string(kc_manifest_scan_t *ms, char *dst, size_t cap, bool *out_truncated) {
    if (out_truncated) {
        *out_truncated = false;
    }
    if (!kc_ms_consume(ms, '"')) {
        return false;
    }
    size_t out_n = 0U;
    bool truncated = false;
    while (ms->p < ms->end) {
        unsigned char uc = (unsigned char)*ms->p++;
        if (uc == '"') {
            if (dst && cap > 0U) {
                dst[(out_n < cap) ? out_n : (cap - 1U)] = '\0';
            }
            if (out_truncated) {
                *out_truncated = truncated;
            }
            return true;
        }
        if (uc < 0x20U) {
            return false;
        }
        char decoded = (char)uc;
        if (uc == '\\') {
            if (ms->p >= ms->end) {
                return false;
            }
            char esc = *ms->p++;
            switch (esc) {
                case '"':  decoded = '"'; break;
                case '\\': decoded = '\\'; break;
                case '/':  decoded = '/'; break;
                case 'b':  decoded = '\b'; break;
                case 'f':  decoded = '\f'; break;
                case 'n':  decoded = '\n'; break;
                case 'r':  decoded = '\r'; break;
                case 't':  decoded = '\t'; break;
                case 'u': {
                    if ((size_t)(ms->end - ms->p) < 4U) {
                        return false;
                    }
                    uint32_t code = 0U;
                    for (int k = 0; k < 4; ++k) {
                        char h = ms->p[k];
                        code <<= 4;
                        if (h >= '0' && h <= '9') code |= (uint32_t)(h - '0');
                        else if (h >= 'a' && h <= 'f') code |= (uint32_t)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') code |= (uint32_t)(h - 'A' + 10);
                        else return false;
                    }
                    ms->p += 4;
                    if (code >= 0xD800U && code <= 0xDBFFU) {
                        if ((size_t)(ms->end - ms->p) >= 6U && ms->p[0] == '\\' && ms->p[1] == 'u') {
                            uint32_t low = 0U;
                            bool ok_low = true;
                            for (int k = 0; k < 4; ++k) {
                                char h = ms->p[2 + k];
                                low <<= 4;
                                if (h >= '0' && h <= '9') low |= (uint32_t)(h - '0');
                                else if (h >= 'a' && h <= 'f') low |= (uint32_t)(h - 'a' + 10);
                                else if (h >= 'A' && h <= 'F') low |= (uint32_t)(h - 'A' + 10);
                                else { ok_low = false; break; }
                            }
                            if (ok_low && low >= 0xDC00U && low <= 0xDFFFU) {
                                ms->p += 6;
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
                    if (code == 0U) {
                        return false;
                    }
                    char u8[4];
                    size_t ulen = 0U;
                    if (code < 0x80U) {
                        u8[0] = (char)code;
                        ulen = 1U;
                    } else if (code < 0x800U) {
                        u8[0] = (char)(0xC0U | (code >> 6));
                        u8[1] = (char)(0x80U | (code & 0x3FU));
                        ulen = 2U;
                    } else if (code < 0x10000U) {
                        u8[0] = (char)(0xE0U | (code >> 12));
                        u8[1] = (char)(0x80U | ((code >> 6) & 0x3FU));
                        u8[2] = (char)(0x80U | (code & 0x3FU));
                        ulen = 3U;
                    } else {
                        u8[0] = (char)(0xF0U | (code >> 18));
                        u8[1] = (char)(0x80U | ((code >> 12) & 0x3FU));
                        u8[2] = (char)(0x80U | ((code >> 6) & 0x3FU));
                        u8[3] = (char)(0x80U | (code & 0x3FU));
                        ulen = 4U;
                    }
                    if (dst && cap > 0U) {
                        if (out_n + ulen < cap) {
                            memcpy(dst + out_n, u8, ulen);
                            out_n += ulen;
                        } else {
                            truncated = true;
                        }
                    }
                    continue;
                }
                default:
                    return false;
            }
        }
        if (dst && cap > 0U) {
            if (out_n + 1U < cap) {
                dst[out_n++] = decoded;
            } else {
                truncated = true;
            }
        }
    }
    return false;
}

static bool kc_ms_skip_value(kc_manifest_scan_t *ms, int depth) {
    if (depth > 16) {
        return false;
    }
    kc_ms_ws(ms);
    if (ms->p >= ms->end) {
        return false;
    }
    char c = *ms->p;
    if (c == '"') {
        return kc_ms_read_string(ms, NULL, 0U, NULL);
    }
    if (c == '{') {
        ms->p++;
        if (kc_ms_consume(ms, '}')) return true;
        for (;;) {
            if (!kc_ms_read_string(ms, NULL, 0U, NULL) ||
                !kc_ms_consume(ms, ':') ||
                !kc_ms_skip_value(ms, depth + 1)) {
                return false;
            }
            if (kc_ms_consume(ms, '}')) return true;
            if (!kc_ms_consume(ms, ',')) return false;
        }
    }
    if (c == '[') {
        ms->p++;
        if (kc_ms_consume(ms, ']')) return true;
        for (;;) {
            if (!kc_ms_skip_value(ms, depth + 1)) {
                return false;
            }
            if (kc_ms_consume(ms, ']')) return true;
            if (!kc_ms_consume(ms, ',')) return false;
        }
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        if (c == '-') ms->p++;
        if (ms->p >= ms->end || *ms->p < '0' || *ms->p > '9') return false;
        while (ms->p < ms->end && *ms->p >= '0' && *ms->p <= '9') ms->p++;
        if (ms->p < ms->end && *ms->p == '.') {
            ms->p++;
            if (ms->p >= ms->end || *ms->p < '0' || *ms->p > '9') return false;
            while (ms->p < ms->end && *ms->p >= '0' && *ms->p <= '9') ms->p++;
        }
        if (ms->p < ms->end && (*ms->p == 'e' || *ms->p == 'E')) {
            ms->p++;
            if (ms->p < ms->end && (*ms->p == '+' || *ms->p == '-')) ms->p++;
            if (ms->p >= ms->end || *ms->p < '0' || *ms->p > '9') return false;
            while (ms->p < ms->end && *ms->p >= '0' && *ms->p <= '9') ms->p++;
        }
        return true;
    }
    if ((size_t)(ms->end - ms->p) >= 4U && memcmp(ms->p, "true", 4) == 0) {
        ms->p += 4;
        return true;
    }
    if ((size_t)(ms->end - ms->p) >= 5U && memcmp(ms->p, "false", 5) == 0) {
        ms->p += 5;
        return true;
    }
    if ((size_t)(ms->end - ms->p) >= 4U && memcmp(ms->p, "null", 4) == 0) {
        ms->p += 4;
        return true;
    }
    return false;
}

static bool kc_ms_parse_64bit_obj(kc_manifest_scan_t *ms,
                                  kc_release_info_t *tmp,
                                  bool *has_url,
                                  bool *has_hash) {
    if (!kc_ms_consume(ms, '{')) {
        return false;
    }
    if (kc_ms_consume(ms, '}')) {
        return true;
    }
    for (;;) {
        char key[64];
        bool key_trunc = false;
        if (!kc_ms_read_string(ms, key, sizeof(key), &key_trunc) || !kc_ms_consume(ms, ':')) {
            return false;
        }
        kc_ms_ws(ms);
        if (!key_trunc && ms->p < ms->end && *ms->p == '"' &&
            (strcmp(key, "url") == 0 || strcmp(key, "hash") == 0)) {
            char val[512];
            bool val_trunc = false;
            if (!kc_ms_read_string(ms, val, sizeof(val), &val_trunc)) {
                return false;
            }
            if (!val_trunc && strcmp(key, "url") == 0 && !*has_url) {
                if (kc_validate_release_url(val)) {
                    snprintf(tmp->download_url, sizeof(tmp->download_url), "%s", val);
                    *has_url = true;
                }
            } else if (!val_trunc && strcmp(key, "hash") == 0 && !*has_hash) {
                char norm[65];
                if (kc_is_hex64(val, norm)) {
                    memcpy(tmp->sha256_hex, norm, 65U);
                    *has_hash = true;
                }
            }
        } else {
            if (!kc_ms_skip_value(ms, 2)) {
                return false;
            }
        }
        if (kc_ms_consume(ms, '}')) {
            return true;
        }
        if (!kc_ms_consume(ms, ',')) {
            return false;
        }
    }
}

static bool kc_ms_parse_arch_obj(kc_manifest_scan_t *ms,
                                 kc_release_info_t *tmp,
                                 bool *has_url,
                                 bool *has_hash) {
    if (!kc_ms_consume(ms, '{')) {
        return false;
    }
    if (kc_ms_consume(ms, '}')) {
        return true;
    }
    for (;;) {
        char key[64];
        bool key_trunc = false;
        if (!kc_ms_read_string(ms, key, sizeof(key), &key_trunc) || !kc_ms_consume(ms, ':')) {
            return false;
        }
        if (!key_trunc && strcmp(key, "64bit") == 0) {
            if (!kc_ms_parse_64bit_obj(ms, tmp, has_url, has_hash)) {
                return false;
            }
        } else {
            if (!kc_ms_skip_value(ms, 2)) {
                return false;
            }
        }
        if (kc_ms_consume(ms, '}')) {
            return true;
        }
        if (!kc_ms_consume(ms, ',')) {
            return false;
        }
    }
}

bool kc_parse_scoop_manifest(const char *json, size_t len, kc_release_info_t *out) {
    if (!json || !out || len < 2U) {
        return false;
    }
    kc_release_info_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    bool has_ver = false;
    bool has_arch = false;
    bool has_arch_url = false;
    bool has_arch_hash = false;
    bool has_root_url = false;
    bool has_root_hash = false;
    char root_url[512] = "";
    char root_hash[65] = "";

    kc_manifest_scan_t ms = {json, json + len};
    if (!kc_ms_consume(&ms, '{')) {
        return false;
    }
    if (kc_ms_consume(&ms, '}')) {
        return false;
    }
    for (;;) {
        char key[64];
        bool key_trunc = false;
        if (!kc_ms_read_string(&ms, key, sizeof(key), &key_trunc) || !kc_ms_consume(&ms, ':')) {
            return false;
        }
        kc_ms_ws(&ms);
        if (!key_trunc && strcmp(key, "architecture") == 0) {
            has_arch = true;
            if (!kc_ms_parse_arch_obj(&ms, &tmp, &has_arch_url, &has_arch_hash)) {
                return false;
            }
        } else if (!key_trunc && ms.p < ms.end && *ms.p == '"' &&
                   (strcmp(key, "version") == 0 || strcmp(key, "url") == 0 || strcmp(key, "hash") == 0)) {
            char val[512];
            bool val_trunc = false;
            if (!kc_ms_read_string(&ms, val, sizeof(val), &val_trunc)) {
                return false;
            }
            if (!val_trunc && strcmp(key, "version") == 0 && !has_ver) {
                kc_semver_t sv;
                if (kc_parse_semver(val, &sv)) {
                    tmp.version = sv;
                    snprintf(tmp.version_str, sizeof(tmp.version_str), "%u.%u.%u",
                             (unsigned)sv.major, (unsigned)sv.minor, (unsigned)sv.patch);
                    has_ver = true;
                }
            } else if (!val_trunc && strcmp(key, "url") == 0 && !has_root_url) {
                if (kc_validate_release_url(val)) {
                    snprintf(root_url, sizeof(root_url), "%s", val);
                    has_root_url = true;
                }
            } else if (!val_trunc && strcmp(key, "hash") == 0 && !has_root_hash) {
                if (kc_is_hex64(val, root_hash)) {
                    has_root_hash = true;
                }
            }
        } else {
            if (!kc_ms_skip_value(&ms, 1)) {
                return false;
            }
        }
        if (kc_ms_consume(&ms, '}')) {
            break;
        }
        if (!kc_ms_consume(&ms, ',')) {
            return false;
        }
    }
    kc_ms_ws(&ms);
    if (ms.p != ms.end) {
        return false;
    }
    if (!has_ver) {
        return false;
    }
    if (has_arch) {
        if (!has_arch_url || !has_arch_hash) {
            return false;
        }
        *out = tmp;
        return true;
    }
    if (has_root_url && has_root_hash) {
        snprintf(tmp.download_url, sizeof(tmp.download_url), "%s", root_url);
        memcpy(tmp.sha256_hex, root_hash, 65U);
        *out = tmp;
        return true;
    }
    return false;
}

bool kc_parse_monitor_packet(const uint8_t *buf, size_t len, kc_mouse_proto_t proto, kc_monitor_event_t *out) {
    if (!buf || !out || len < 3U) {
        return false;
    }
    memset(out, 0, sizeof(*out));

    if (proto == KC_PROTO_8K || proto == KC_PROTO_KC_LITE) {
        if (buf[0] != KEYCHRON_REPORT_ID_RESP && buf[0] != KEYCHRON_REPORT_ID_INFO_RESP) {
            return false;
        }
        const uint8_t *r = buf + 1;
        size_t rlen = len - 1U;
        if (proto == KC_PROTO_8K && r[0] == 226U && rlen >= 8U) {
            out->has_base = true;
            out->charging = (r[3] != 0U);
            if (r[4] <= 100U) {
                out->has_power = true;
                out->battery_pct = r[4];
            }
            out->dpi_stage = r[5];
            out->poll_stage = r[6];
            out->dpi_stage_count = r[7];
            return true;
        }
        if (proto == KC_PROTO_KC_LITE && r[0] == 231U && r[1] == 2U && rlen >= 9U) {
            out->has_base = true;
            out->charging = (r[4] != 0U);
            if (r[5] <= 100U) {
                out->has_power = true;
                out->battery_pct = r[5];
            }
            out->dpi_stage = r[6];
            out->poll_stage = r[7];
            out->dpi_stage_count = r[8];
            return true;
        }
        if (r[0] == 229U && rlen >= 2U) {
            out->has_profile = true;
            out->profile_current = (r[1] < 5U) ? r[1] : 0U;
            return true;
        }
        return false;
    }

    const uint8_t *p = buf;
    size_t plen = len;
    if (plen == 65U && p[0] == 0U) {
        p++;
        plen--;
    }
    if (plen < 28U) {
        return false;
    }
    if ((p[0] == 1U || p[0] == 65U) && p[3] == 1U) {
        if (proto == KC_PROTO_4K && (p[2] == 140U || p[2] == 142U)) {
            out->has_base = true;
            out->charging = (p[5] != 0U);
            if (p[6] <= 100U) {
                out->has_power = true;
                out->battery_pct = p[6];
            }
            out->dpi_stage = p[8];
            out->poll_stage = (p[9] > 0U) ? (uint8_t)(p[9] - 1U) : 0U;
            return true;
        }
        if (proto == KC_PROTO_8K_NORDIC && (p[2] == 140U || p[2] == 153U)) {
            out->has_base = true;
            out->has_profile = true;
            out->charging = (p[10] != 0U && p[10] != 3U);
            if (p[11] <= 100U) {
                out->has_power = true;
                out->battery_pct = p[11];
            }
            out->profile_current = (p[12] < 5U) ? p[12] : 0U;
            out->dpi_stage = p[13];
            out->poll_stage = p[27];
            return true;
        }
    }
    return false;
}

bool kc_batt_history_should_record(const kc_batt_sample_t *last, const kc_batt_sample_t *cur) {
    if (!cur || cur->unix_sec == 0ULL || cur->pct > 100U) {
        return false;
    }
    if (!last) {
        return true;
    }
    if (cur->pct != last->pct ||
        cur->charging != last->charging ||
        cur->polling_hz != last->polling_hz ||
        cur->fps20k != last->fps20k ||
        cur->link != last->link) {
        return true;
    }
    return (cur->unix_sec > last->unix_sec) && ((cur->unix_sec - last->unix_sec) >= 1800ULL);
}

size_t kc_batt_history_append(kc_batt_sample_t *ring, size_t count, size_t cap, const kc_batt_sample_t *sample) {
    if (!ring || cap == 0U || !sample || sample->pct > 100U) {
        return count;
    }
    if (count > 0U && count <= cap) {
        kc_batt_sample_t *last = &ring[count - 1U];
        if (sample->pct == last->pct && sample->charging == last->charging && sample->link == last->link &&
            sample->unix_sec >= last->unix_sec && sample->unix_sec - last->unix_sec < KC_BATT_HIST_MERGE_S) {
            last->polling_hz = sample->polling_hz;
            last->fps20k = sample->fps20k;
            return count;
        }
    }
    if (count < cap) {
        ring[count] = *sample;
        return count + 1U;
    }
    memmove(ring, ring + 1, (cap - 1U) * sizeof(kc_batt_sample_t));
    ring[cap - 1U] = *sample;
    return cap;
}

static bool kc_csv_parse_u64(const char **p, uint64_t *out) {
    const char *s = *p;
    if (!s || *s < '0' || *s > '9') {
        return false;
    }
    uint64_t v = 0ULL;
    while (*s >= '0' && *s <= '9') {
        uint64_t d = (uint64_t)(*s - '0');
        if (v > (UINT64_MAX - d) / 10ULL) {
            return false;
        }
        v = v * 10ULL + d;
        s++;
    }
    *p = s;
    *out = v;
    return true;
}

size_t kc_batt_history_parse_csv(const char *csv, size_t len, kc_batt_sample_t *out, size_t cap) {
    if (!csv || !out || cap == 0U || len == 0U) {
        return 0U;
    }
    size_t count = 0U;
    const char *p = csv;
    const char *end = csv + len;
    while (p < end) {
        const char *eol = p;
        while (eol < end && *eol != '\n' && *eol != '\r') {
            eol++;
        }
        size_t llen = (size_t)(eol - p);
        if (llen > 0U && llen < 128U) {
            char line[128];
            memcpy(line, p, llen);
            line[llen] = '\0';
            if (line[0] >= '0' && line[0] <= '9') {
                const char *q = line;
                uint64_t ux = 0ULL, pct = 0ULL, chg = 0ULL, hz = 0ULL, f20 = 0ULL, lnk = 0ULL;
                if (kc_csv_parse_u64(&q, &ux) && *q == ',') {
                    q++;
                    if (kc_csv_parse_u64(&q, &pct) && *q == ',') {
                        q++;
                        if (kc_csv_parse_u64(&q, &chg) && *q == ',') {
                            q++;
                            if (kc_csv_parse_u64(&q, &hz) && *q == ',') {
                                q++;
                                if (kc_csv_parse_u64(&q, &f20) && *q == ',') {
                                    q++;
                                    if (kc_csv_parse_u64(&q, &lnk) && *q == '\0' && pct <= 100ULL && hz <= 16000ULL &&
                                        ux <= 253402300799ULL) { /* year 9999 */
                                        kc_batt_sample_t smp;
                                        smp.unix_sec = ux;
                                        smp.pct = (uint8_t)pct;
                                        smp.charging = (chg != 0ULL);
                                        smp.polling_hz = (uint16_t)hz;
                                        smp.fps20k = (f20 != 0ULL);
                                        smp.link = (uint8_t)(lnk & 0xFFU);
                                        count = kc_batt_history_append(out, count, cap, &smp);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        p = eol;
        while (p < end && (*p == '\r' || *p == '\n')) {
            p++;
        }
    }
    return count;
}

bool kc_batt_history_format_csv(const kc_batt_sample_t *samples, size_t count, char *out, size_t cap, size_t *out_len) {
    if (!out || cap < 64U || (count > 0U && !samples)) {
        return false;
    }
    static const char k_hdr[] = "unix_sec,pct,charging,polling_hz,fps20k,link\n";
    size_t pos = strlen(k_hdr);
    if (pos >= cap) {
        return false;
    }
    memcpy(out, k_hdr, pos);
    for (size_t i = 0U; i < count; ++i) {
        char row[96];
        int n = snprintf(row, sizeof(row), "%llu,%u,%u,%u,%u,%u\n",
                         (unsigned long long)samples[i].unix_sec,
                         (unsigned)samples[i].pct,
                         samples[i].charging ? 1U : 0U,
                         (unsigned)samples[i].polling_hz,
                         samples[i].fps20k ? 1U : 0U,
                         (unsigned)samples[i].link);
        if (n <= 0 || (size_t)n >= sizeof(row) || pos + (size_t)n >= cap) {
            return false;
        }
        memcpy(out + pos, row, (size_t)n);
        pos += (size_t)n;
    }
    out[pos] = '\0';
    if (out_len) {
        *out_len = pos;
    }
    return true;
}

static size_t kc_endurance_bucket_for_sample(uint16_t hz, bool fps20k) {
    if (fps20k) return 4U;
    if (hz >= 8000U) return 3U;
    if (hz >= 4000U) return 2U;
    if (hz >= 2000U) return 1U;
    return 0U;
}

void kc_batt_history_analyze(const kc_batt_sample_t *samples, size_t count, uint8_t current_pct, kc_batt_endurance_t *out) {
    static const char *k_labels[KC_ENDURANCE_BUCKETS] = {
        "Up to 1000 Hz", "2000 Hz", "4000 Hz", "8000 Hz", "With 20K FPS"
    };
    static const uint16_t k_hzs[KC_ENDURANCE_BUCKETS] = {1000U, 2000U, 4000U, 8000U, 8000U};
    static const bool k_f20[KC_ENDURANCE_BUCKETS] = {false, false, false, false, true};
    static const double k_scale[KC_ENDURANCE_BUCKETS] = {1.00, 1.35, 1.95, 2.85, 3.65};

    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->sample_count = count;
    out->latest_pct = (current_pct <= 100U) ? current_pct : 0U;
    out->latest_hz = 1000U;
    if (samples && count > 0U) {
        out->latest_pct = (samples[count - 1U].pct <= 100U) ? samples[count - 1U].pct : out->latest_pct;
        out->latest_charging = samples[count - 1U].charging;
        if (samples[count - 1U].polling_hz > 0U) {
            out->latest_hz = samples[count - 1U].polling_hz;
        }
        out->latest_fps20k = samples[count - 1U].fps20k;
    }

    double b_drop[KC_ENDURANCE_BUCKETS] = {0.0};
    double b_sec[KC_ENDURANCE_BUCKETS] = {0.0};
    double tot_drop = 0.0;
    double tot_sec = 0.0;

    if (samples && count >= 2U) {
        for (size_t i = 1U; i < count; ++i) {
            const kc_batt_sample_t *a = &samples[i - 1U];
            const kc_batt_sample_t *b = &samples[i];
            if (a->charging || b->charging || b->unix_sec <= a->unix_sec) {
                continue;
            }
            uint64_t dt = b->unix_sec - a->unix_sec;
            if (dt > KC_BATT_HIST_GAP_S) {
                continue;
            }
            double dsec = (double)dt;
            double drop = (b->pct <= a->pct) ? (double)(a->pct - b->pct) : 0.0;
            size_t bi = kc_endurance_bucket_for_sample(a->polling_hz, a->fps20k);
            b_drop[bi] += drop;
            b_sec[bi] += dsec;
            tot_drop += drop;
            tot_sec += dsec;
        }
    }

    out->total_active_mins = (uint32_t)(tot_sec / 60.0 + 0.5);
    if (tot_sec >= 900.0 && tot_drop >= 1.0) {
        out->has_overall_rate = true;
        out->overall_pct_per_hr = tot_drop / (tot_sec / 3600.0);
        if (out->overall_pct_per_hr > 0.01) {
            out->overall_rem_hours = (double)out->latest_pct / out->overall_pct_per_hr;
        }
    }

    double base_1k = 1.15; /* Typical PAW3950 1000 Hz reference rate (%/h) when unmeasured */
    size_t lbi = kc_endurance_bucket_for_sample(out->latest_hz, out->latest_fps20k);
    if (out->has_overall_rate) {
        double w_sum = 0.0;
        for (size_t i = 0U; i < KC_ENDURANCE_BUCKETS; ++i) {
            w_sum += b_sec[i] * k_scale[i];
        }
        if (w_sum > 0.0) {
            double cand = (tot_drop * 3600.0) / w_sum;
            if (cand >= 0.15 && cand <= 25.0) {
                base_1k = cand;
            } else {
                base_1k = out->overall_pct_per_hr / k_scale[lbi];
            }
        }
    }

    for (size_t i = 0U; i < KC_ENDURANCE_BUCKETS; ++i) {
        out->buckets[i].label = k_labels[i];
        out->buckets[i].ref_hz = k_hzs[i];
        out->buckets[i].ref_fps20k = k_f20[i];
        out->buckets[i].active_mins = (uint32_t)(b_sec[i] / 60.0 + 0.5);
        if (b_sec[i] >= 900.0 && b_drop[i] >= 1.0) {
            out->buckets[i].measured = true;
            out->buckets[i].drain_pct_per_hr = b_drop[i] / (b_sec[i] / 3600.0);
        } else {
            out->buckets[i].measured = false;
            out->buckets[i].drain_pct_per_hr = base_1k * k_scale[i];
        }
        if (out->buckets[i].drain_pct_per_hr > 0.01) {
            out->buckets[i].full_hours = 100.0 / out->buckets[i].drain_pct_per_hr;
            out->buckets[i].rem_hours = (double)out->latest_pct / out->buckets[i].drain_pct_per_hr;
        }
    }
}

uint64_t kc_batt_history_tick_step(uint64_t span_sec, uint32_t max_ticks) {
    static const uint32_t k_minutes[] = {5U, 10U, 15U, 30U, 60U, 120U, 180U, 360U, 720U,
                                         1440U, 2880U, 5760U, 10080U, 20160U, 40320U};
    if (max_ticks == 0U) {
        max_ticks = 1U;
    }
    uint64_t step = 0ULL;
    for (size_t i = 0U; i < sizeof(k_minutes) / sizeof(k_minutes[0]); ++i) {
        step = (uint64_t)k_minutes[i] * 60ULL;
        if (span_sec / step <= max_ticks) {
            return step;
        }
    }
    while (span_sec / step > max_ticks) {
        step *= 2ULL;
    }
    return step;
}

static bool kc_ipc_ieq_n(const char *a, const char *b, size_t n) {
    for (size_t i = 0U; i < n; ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + ('a' - 'A'));
        if (ca != cb) return false;
    }
    return true;
}

static bool kc_ipc_parse_i32_exact(const char *s, int32_t min_v, int32_t max_v, int32_t *out) {
    if (!s || !s[0] || !out) {
        return false;
    }
    char *ep = NULL;
    errno = 0;
    long v = strtol(s, &ep, 10);
    if (errno == ERANGE || !ep || *ep != '\0' || v < (long)min_v || v > (long)max_v) {
        return false;
    }
    *out = (int32_t)v;
    return true;
}

static int kc_ipc_hex_digit(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F') return 10 + (ch - 'A');
    return -1;
}

static bool kc_ipc_parse_led_list(const char *s, uint32_t out_rgb[3], uint8_t *out_count) {
    if (!s || !s[0] || !out_rgb || !out_count) {
        return false;
    }
    uint32_t cols[3] = {0U, 0U, 0U};
    uint8_t cnt = 0U;
    const char *p = s;
    while (*p != '\0') {
        if (cnt >= 3U || *p != '#') {
            return false;
        }
        p++;
        uint32_t val = 0U;
        for (int i = 0; i < 6; ++i) {
            int d = kc_ipc_hex_digit(p[i]);
            if (d < 0) {
                return false;
            }
            val = (val << 4) | (uint32_t)d;
        }
        p += 6;
        cols[cnt++] = val;
        if (*p == ',') {
            p++;
            if (*p == '\0') {
                return false;
            }
        } else if (*p != '\0') {
            return false;
        }
    }
    if (cnt == 0U) {
        return false;
    }
    for (uint8_t i = 0U; i < cnt; ++i) {
        out_rgb[i] = cols[i];
    }
    *out_count = cnt;
    return true;
}

bool kc_ipc_parse_command(const char *line, kc_ipc_cmd_t *out) {
    if (!line || !out) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    const char *s = line;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    size_t slen = strlen(s);
    while (slen > 0U && (s[slen - 1U] == ' ' || s[slen - 1U] == '\t' ||
                         s[slen - 1U] == '\r' || s[slen - 1U] == '\n')) {
        slen--;
    }
    if (slen == 0U || slen >= 256U) {
        return false;
    }
    char buf[256];
    memcpy(buf, s, slen);
    buf[slen] = '\0';

    char *sp = buf;
    while (*sp != '\0' && *sp != ' ' && *sp != '\t') sp++;
    size_t vlen = (size_t)(sp - buf);
    const char *arg = sp;
    while (*arg == ' ' || *arg == '\t') arg++;

    if (vlen == 6U && kc_ipc_ieq_n(buf, "status", 6U) && arg[0] == '\0') {
        out->kind = KC_IPC_STATUS;
        return true;
    }
    if (vlen == 7U && kc_ipc_ieq_n(buf, "refresh", 7U) && arg[0] == '\0') {
        out->kind = KC_IPC_REFRESH;
        return true;
    }
    if (vlen == 7U && kc_ipc_ieq_n(buf, "profile", 7U)) {
        if (!kc_ipc_parse_i32_exact(arg, 1, 5, &out->int_arg)) return false;
        out->kind = KC_IPC_PROFILE;
        return true;
    }
    if (vlen == 3U && kc_ipc_ieq_n(buf, "dpi", 3U)) {
        if (!kc_ipc_parse_i32_exact(arg, 50, 30000, &out->int_arg)) return false;
        out->kind = KC_IPC_DPI;
        return true;
    }
    if (vlen == 9U && kc_ipc_ieq_n(buf, "dpi_stage", 9U)) {
        if (!kc_ipc_parse_i32_exact(arg, 1, 5, &out->int_arg)) return false;
        out->kind = KC_IPC_DPI_STAGE;
        return true;
    }
    if (vlen == 4U && kc_ipc_ieq_n(buf, "rate", 4U)) {
        int32_t hz = 0;
        if (!kc_ipc_parse_i32_exact(arg, 125, 8000, &hz)) return false;
        if (hz != 125 && hz != 250 && hz != 500 && hz != 1000 &&
            hz != 2000 && hz != 4000 && hz != 8000) {
            return false;
        }
        out->kind = KC_IPC_RATE;
        out->int_arg = hz;
        return true;
    }
    if (vlen == 6U && kc_ipc_ieq_n(buf, "assist", 6U)) {
        if (strlen(arg) == 2U && kc_ipc_ieq_n(arg, "on", 2U)) out->int_arg = 1;
        else if (strlen(arg) == 3U && kc_ipc_ieq_n(arg, "off", 3U)) out->int_arg = 0;
        else if (strlen(arg) == 6U && kc_ipc_ieq_n(arg, "toggle", 6U)) out->int_arg = 2;
        else return false;
        out->kind = KC_IPC_ASSIST;
        return true;
    }
    if (vlen == 3U && kc_ipc_ieq_n(buf, "osd", 3U)) {
        if (arg[0] == '\0' || (strlen(arg) == 4U && kc_ipc_ieq_n(arg, "test", 4U))) {
            snprintf(out->text1, sizeof(out->text1), "Keychron Mouse Suite");
            snprintf(out->text2, sizeof(out->text2), "OSD Ready");
            out->kind = KC_IPC_OSD;
            return true;
        }
        const char *bar = strchr(arg, '|');
        if (bar) {
            size_t t1len = (size_t)(bar - arg);
            if (t1len == 0U) return false;
            if (t1len >= sizeof(out->text1)) t1len = sizeof(out->text1) - 1U;
            memcpy(out->text1, arg, t1len);
            out->text1[t1len] = '\0';
            const char *sub_start = bar + 1;
            const char *bar2 = strchr(sub_start, '|');
            size_t t2len = 0U;
            if (bar2 && kc_ipc_parse_led_list(bar2 + 1, out->led_rgb, &out->led_count)) {
                t2len = (size_t)(bar2 - sub_start);
            } else {
                t2len = strlen(sub_start);
            }
            if (t2len >= sizeof(out->text2)) t2len = sizeof(out->text2) - 1U;
            memcpy(out->text2, sub_start, t2len);
            out->text2[t2len] = '\0';
        } else {
            size_t t1len = strlen(arg);
            if (t1len >= sizeof(out->text1)) t1len = sizeof(out->text1) - 1U;
            memcpy(out->text1, arg, t1len);
            out->text1[t1len] = '\0';
            out->text2[0] = '\0';
        }
        out->kind = KC_IPC_OSD;
        return true;
    }
    return false;
}

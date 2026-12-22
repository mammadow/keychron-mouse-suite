#include "aim_calib.h"
#include "gui_drafts.h"
#include "key_board.h"
#include "macro_edit.h"
#include "cross_proto.h"
#include "gui_trial.h"
#include "glyph_blit.h"
#include "m7_protocol.h"
#include "protocol.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KC_CHECK(cond)                                                          \
    do {                                                                        \
        if (!(cond)) {                                                          \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            exit(1);                                                            \
        }                                                                       \
    } while (0)

static void test_build_and_parse_report(void) {
    uint8_t buf[64];
    size_t n = kc_build_status_report(buf, sizeof(buf), 64U);
    KC_CHECK(n == 64U);
    KC_CHECK(buf[0] == KEYCHRON_REPORT_ID_CMD);
    KC_CHECK(buf[1] == KEYCHRON_CMD_STATUS);
    for (size_t i = 2; i < 64U; ++i) {
        KC_CHECK(buf[i] == 0U);
    }

    uint8_t resp[64] = {0};
    resp[0] = KEYCHRON_REPORT_ID_RESP;
    resp[1] = KEYCHRON_CMD_STATUS;
    resp[KEYCHRON_BATTERY_OFFSET] = 46U;

    uint8_t pct = 255U;
    bool charging = true;
    KC_CHECK(kc_parse_battery_status(resp, sizeof(resp), &pct, &charging));
    KC_CHECK(pct == 46U && !charging);

    /* Bit 7 (0x80) encodes charging state; level sits in bits 0..6. */
    resp[KEYCHRON_BATTERY_OFFSET] = (uint8_t)(0x80U | 46U);
    KC_CHECK(kc_parse_battery_status(resp, sizeof(resp), &pct, &charging));
    KC_CHECK(pct == 46U && charging);

    resp[KEYCHRON_BATTERY_OFFSET] = (uint8_t)(0x80U | 100U);
    KC_CHECK(kc_parse_battery_status(resp, sizeof(resp), &pct, &charging));
    KC_CHECK(pct == 100U && charging);

    /* Reject out-of-range level (>100 even with bit 7 masked), wrong cmd/id, short buffers. */
    resp[KEYCHRON_BATTERY_OFFSET] = (uint8_t)(0x80U | 101U);
    KC_CHECK(!kc_parse_battery_status(resp, sizeof(resp), &pct, &charging));
    resp[KEYCHRON_BATTERY_OFFSET] = 101U;
    KC_CHECK(!kc_parse_battery_response(resp, sizeof(resp), &pct));

    resp[KEYCHRON_BATTERY_OFFSET] = 50U;
    KC_CHECK(!kc_parse_battery_response(resp, KEYCHRON_BATTERY_OFFSET, &pct));
    KC_CHECK(kc_parse_battery_response(resp, KEYCHRON_BATTERY_OFFSET + 1U, &pct));
    KC_CHECK(pct == 50U);

    resp[1] = 0x05U;
    KC_CHECK(!kc_parse_battery_response(resp, sizeof(resp), &pct));

    resp[0] = 0xB3U;
    resp[1] = KEYCHRON_CMD_STATUS;
    KC_CHECK(!kc_parse_battery_response(resp, sizeof(resp), &pct));
}

static void test_path_helpers(void) {
    KC_CHECK(kc_extract_mi_from_path_w(
        L"\\\\?\\HID#VID_3434&PID_D028&MI_04#7&189d5f95&0&0000#{4d1e55b2}") == 4);
    KC_CHECK(kc_extract_mi_from_path_w(
        L"\\\\?\\hid#vid_3434&pid_d028&mi_0a&col02#7&0000") == 10);
    KC_CHECK(kc_extract_mi_from_path_w(
        L"\\\\?\\HID#{00001812-0000-1000-8000-00805f9b34fb}_Dev&VID&023434") == -1);
    KC_CHECK(kc_extract_mi_from_path_w(NULL) == -1);

    KC_CHECK(kc_path_might_match_vid_w(L"\\\\?\\HID#VID_3434&PID_D028&MI_04", 0x3434U));
    KC_CHECK(!kc_path_might_match_vid_w(L"\\\\?\\HID#VID_046D&PID_C548&MI_02", 0x3434U));
    KC_CHECK(kc_path_might_match_vid_w(L"\\\\?\\BTHENUM#Dev_11223344", 0x3434U));

    KC_CHECK(kc_raw_path_matches_target_w(
        L"\\\\?\\HID#VID_3434&PID_D028&MI_00#7&1c6adf5c&0&0000#{378de44c}", 0x3434U, 0U));
    KC_CHECK(kc_raw_path_matches_target_w(
        L"\\\\?\\HID#VID_3434&PID_D028&MI_00#7&1c6adf5c&0&0000#{378de44c}", 0x3434U, 0xD028U));
    KC_CHECK(!kc_raw_path_matches_target_w(
        L"\\\\?\\HID#VID_3434&PID_D028&MI_00#7&1c6adf5c&0&0000#{378de44c}", 0x3434U, 0xD048U));
    KC_CHECK(kc_raw_path_matches_target_w(
        L"\\\\?\\HID#{00001812-0000-1000-8000-00805f9b34fb}_Dev&VID&023434_PID&D048#8&0",
        0x3434U, 0xD048U));
    KC_CHECK(!kc_raw_path_matches_target_w(
        L"\\\\?\\HID#PIXA3848&Col01#5&183f45c0&0&0000#{378de44c}", 0x3434U, 0U));
    KC_CHECK(!kc_raw_path_matches_target_w(
        L"\\\\?\\ROOT#FEIZHI_VIRTUAL_MOUSE#0000#{378de44c}", 0x3434U, 0U));
    KC_CHECK(!kc_raw_path_matches_target_w(
        L"\\\\?\\HID#VID_046D&PID_C548&MI_00#7&0000#{378de44c}", 0x3434U, 0U));
    KC_CHECK(!kc_raw_path_matches_target_w(NULL, 0x3434U, 0U));

    KC_CHECK(kc_contains_ascii_ci_w(L"Keychron M5 Wireless", "keychron"));
    KC_CHECK(!kc_contains_ascii_ci_w(L"Logitech MX Master", "keychron"));
}

static void test_score_candidate_ranking(void) {
    kc_hid_candidate_t mouse = {0x3434, 0xD028, 0x0001, 0x0002, 0};
    kc_hid_candidate_t kbd = {0x3434, 0xD028, 0x0001, 0x0006, 1};
    kc_hid_candidate_t consumer = {0x3434, 0xD028, 0x000C, 0x0001, 1};
    kc_hid_candidate_t via = {0x3434, 0xD028, 0xFF60, 0x0061, 2};
    kc_hid_candidate_t dongle = {0x3434, 0xD028, 0xFFC1, 0x0001, 4};
    kc_hid_candidate_t wired = {0x3434, 0xD048, 0xFFC1, 0x0001, 4};
    kc_hid_candidate_t other_vid = {0x046D, 0xC548, 0xFFC1, 0x0001, 4};

    KC_CHECK(kc_score_candidate(&mouse, 0x3434, 0, -1) < 0);
    KC_CHECK(kc_score_candidate(&kbd, 0x3434, 0, -1) < 0);
    KC_CHECK(kc_score_candidate(&consumer, 0x3434, 0, -1) < 0);
    KC_CHECK(kc_score_candidate(&other_vid, 0x3434, 0, -1) < 0);

    int s_via = kc_score_candidate(&via, 0x3434, 0, -1);
    int s_dongle = kc_score_candidate(&dongle, 0x3434, 0, -1);
    int s_wired = kc_score_candidate(&wired, 0x3434, 0, -1);
    KC_CHECK(s_via > 0);
    KC_CHECK(s_dongle > s_via);
    KC_CHECK(s_wired > s_dongle);

    KC_CHECK(kc_score_candidate(&via, 0x3434, 0xD028, 2) > 0);
    KC_CHECK(kc_score_candidate(&dongle, 0x3434, 0xD028, 2) < 0);
}

static void test_backoff_and_clamps(void) {
    KC_CHECK(kc_clamp_poll_minutes(5U) == 5U);
    KC_CHECK(kc_clamp_poll_minutes(15U) == 15U);
    KC_CHECK(kc_clamp_poll_minutes(30U) == 30U);
    KC_CHECK(kc_clamp_poll_minutes(60U) == 60U);
    KC_CHECK(kc_clamp_poll_minutes(42U) == 30U);

    KC_CHECK(kc_clamp_low_alert(0U) == 0U);
    KC_CHECK(kc_clamp_low_alert(10U) == 10U);
    KC_CHECK(kc_clamp_low_alert(15U) == 15U);
    KC_CHECK(kc_clamp_low_alert(20U) == 20U);
    KC_CHECK(kc_clamp_low_alert(99U) == 15U);

    KC_CHECK(kc_clamp_report_len(0U) == KEYCHRON_REPORT_SIZE);
    KC_CHECK(kc_clamp_report_len(1U) == KEYCHRON_REPORT_SIZE);
    KC_CHECK(kc_clamp_report_len(64U) == 64U);
    KC_CHECK(kc_clamp_report_len(512U) == KEYCHRON_MAX_REPORT_SIZE);

    kc_poll_state_t st;
    kc_poll_state_init(&st);

    KC_CHECK(kc_next_wait_ms(&st) == KEYCHRON_POLL_INTERVAL_MS);
    KC_CHECK(kc_next_wait_ms_for(&st, 5U * 60U * 1000U) == 5U * 60U * 1000U);
    KC_CHECK(kc_next_wait_ms_for(&st, 500U) == 10000U);
    KC_CHECK(!kc_should_show_error_glyph(&st));

    kc_poll_state_record_failure(&st);
    KC_CHECK(kc_should_show_error_glyph(&st));
    KC_CHECK(kc_next_wait_ms(&st) == 30U * 1000U);

    kc_poll_state_record_success(&st, 82U, false, 1000ULL);
    KC_CHECK(!kc_should_show_error_glyph(&st));
    KC_CHECK(kc_next_wait_ms(&st) == KEYCHRON_POLL_INTERVAL_MS);

    kc_poll_state_record_failure(&st);
    KC_CHECK(!kc_should_show_error_glyph(&st));
    KC_CHECK(kc_next_wait_ms(&st) == 30U * 1000U);

    kc_poll_state_record_failure(&st);
    KC_CHECK(!kc_should_show_error_glyph(&st));
    KC_CHECK(kc_next_wait_ms(&st) == 60U * 1000U);

    kc_poll_state_record_failure(&st);
    KC_CHECK(kc_should_show_error_glyph(&st));
    KC_CHECK(kc_next_wait_ms(&st) == 120U * 1000U);

    kc_poll_state_record_failure(&st);
    KC_CHECK(kc_next_wait_ms(&st) == 300U * 1000U);
    kc_poll_state_record_failure(&st);
    KC_CHECK(kc_next_wait_ms(&st) == 300U * 1000U);
    KC_CHECK(kc_next_wait_ms_for_wake(&st, 30U * 60U * 1000U, false) == 300U * 1000U);
    KC_CHECK(kc_next_wait_ms_for_wake(&st, 30U * 60U * 1000U, true) == 30U * 60U * 1000U);
}

static void test_low_battery_hysteresis_and_charging(void) {
    kc_poll_state_t st;
    kc_poll_state_init(&st);

    /* Never alert while charging, even if <= threshold. */
    kc_poll_state_record_success(&st, 10U, true, 25ULL);
    KC_CHECK(!kc_check_low_battery_alert(&st, 15U));

    kc_poll_state_record_success(&st, 10U, false, 50ULL);
    KC_CHECK(!kc_check_low_battery_alert(&st, 0U)); /* 0 disables alerts */

    kc_poll_state_record_success(&st, 15U, false, 100ULL);
    KC_CHECK(kc_check_low_battery_alert(&st, 15U));
    KC_CHECK(!kc_check_low_battery_alert(&st, 15U));

    kc_poll_state_record_success(&st, 18U, false, 200ULL);
    KC_CHECK(!kc_check_low_battery_alert(&st, 15U));

    kc_poll_state_record_success(&st, 20U, false, 300ULL);
    KC_CHECK(!kc_check_low_battery_alert(&st, 15U));

    kc_poll_state_record_success(&st, 14U, false, 400ULL);
    KC_CHECK(kc_check_low_battery_alert(&st, 15U));
}

static void test_cli_parsers_and_json_escape(void) {
    uint16_t u16 = 0U;
    KC_CHECK(kc_parse_u16_w(L"0xd028", &u16) && u16 == 0xD028U);
    KC_CHECK(kc_parse_u16_w(L"13364", &u16) && u16 == 13364U);
    KC_CHECK(!kc_parse_u16_w(L"0x10000", &u16));
    KC_CHECK(!kc_parse_u16_w(L"-1", &u16));
    KC_CHECK(!kc_parse_u16_w(L"12abc", &u16));
    KC_CHECK(!kc_parse_u16_w(L"", &u16));

    int iv = -1;
    KC_CHECK(kc_parse_int_range_w(L"4", 0, 255, &iv) && iv == 4);
    KC_CHECK(kc_parse_int_range_w(L"1500", 100, 10000, &iv) && iv == 1500);
    KC_CHECK(!kc_parse_int_range_w(L"99", 100, 10000, &iv));
    KC_CHECK(!kc_parse_int_range_w(L"256", 0, 255, &iv));

    char out[64];
    size_t len = kc_json_escape("Keychron \"8K\"\\v2\n\x01", out, sizeof(out));
    KC_CHECK(strcmp(out, "Keychron \\\"8K\\\"\\\\v2\\n\\u0001") == 0);
    KC_CHECK(len == strlen(out));
}

static void test_glyph_bbox_and_premul_blit(void) {
    uint32_t src[36] = {0};
    src[1 * 6 + 2] = 0x00FFFFFFU;
    src[1 * 6 + 3] = 0x00808080U;
    src[2 * 6 + 2] = 0x00FFFFFFU;
    src[2 * 6 + 3] = 0x00000000U;

    int min_x = -1, min_y = -1, max_x = -1, max_y = -1;
    KC_CHECK(kc_measure_ink_bbox(src, 6, 6, &min_x, &min_y, &max_x, &max_y));
    KC_CHECK(min_x == 2 && min_y == 1 && max_x == 3 && max_y == 2);

    uint32_t empty[4] = {0};
    KC_CHECK(!kc_measure_ink_bbox(empty, 2, 2, &min_x, &min_y, &max_x, &max_y));

    uint32_t dst[16];
    kc_blit_glyph_premul(src, 6, 6, 2, 1, 2, 2, dst, 4, 1, 1, 24U, 24U, 24U);
    KC_CHECK(dst[0] == 0U);
    KC_CHECK(dst[1 * 4 + 1] == 0xFF181818U);
    KC_CHECK(dst[1 * 4 + 2] == 0x800C0C0CU);
    KC_CHECK(dst[2 * 4 + 1] == 0xFF181818U);
    KC_CHECK(dst[2 * 4 + 2] == 0U);
}

static void test_recv_state_and_model_lookup(void) {
    uint8_t cmd[64];
    size_t n = kc_build_recv_state_report(cmd, sizeof(cmd), 64U);
    KC_CHECK(n == 64U);
    KC_CHECK(cmd[0] == KEYCHRON_REPORT_ID_INFO);
    KC_CHECK(cmd[1] == KEYCHRON_CMD_RECV_STATE);
    for (size_t i = 2; i < 64U; ++i) {
        KC_CHECK(cmd[i] == 0U);
    }

    /* Captured response from Ultra-Link 8K: b6 03 01 34 34 56 d0 01 ... */
    uint8_t resp[64] = {0};
    resp[0] = KEYCHRON_REPORT_ID_INFO_RESP;
    resp[1] = KEYCHRON_CMD_RECV_STATE;
    resp[2] = 0x01U;
    resp[3] = 0x34U;
    resp[4] = 0x34U;
    resp[5] = 0x56U;
    resp[6] = 0xD0U;
    resp[7] = 0x01U;

    uint16_t vid = 0U, pid = 0U;
    bool connected = false;
    KC_CHECK(kc_parse_recv_state_response(resp, sizeof(resp), &vid, &pid, &connected));
    KC_CHECK(vid == 0x3434U && pid == 0xD056U && connected);

    /* Prefer connected slot 1 over idle slot 0; handle 0xB5 response header too. */
    resp[0] = KEYCHRON_REPORT_ID_INFO;
    resp[7] = 0x00U;
    resp[8] = 0x34U;
    resp[9] = 0x34U;
    resp[10] = 0x49U;
    resp[11] = 0xD0U;
    resp[12] = 0x01U;
    KC_CHECK(kc_parse_recv_state_response(resp, sizeof(resp), &vid, &pid, &connected));
    KC_CHECK(vid == 0x3434U && pid == 0xD049U && connected);

    /* Paired-but-asleep slot 0 still resolves VID/PID with connected=false. */
    memset(resp + 8, 0, 5);
    resp[5] = 0x48U;
    resp[6] = 0xD0U;
    KC_CHECK(kc_parse_recv_state_response(resp, sizeof(resp), &vid, &pid, &connected));
    KC_CHECK(vid == 0x3434U && pid == 0xD048U && !connected);

    /* Reject empty slots, wrong cmd/header, or truncated packets. */
    memset(resp + 3, 0, 5);
    KC_CHECK(!kc_parse_recv_state_response(resp, sizeof(resp), &vid, &pid, &connected));
    resp[3] = 0x34U;
    resp[4] = 0x34U;
    resp[5] = 0x56U;
    resp[6] = 0xD0U;
    resp[1] = 0x06U;
    KC_CHECK(!kc_parse_recv_state_response(resp, sizeof(resp), &vid, &pid, &connected));
    resp[1] = KEYCHRON_CMD_RECV_STATE;
    KC_CHECK(!kc_parse_recv_state_response(resp, 7U, &vid, &pid, &connected));

    KC_CHECK(strcmp(kc_model_name_for_pid(0xD048U), "Keychron M5") == 0);
    KC_CHECK(strcmp(kc_model_name_for_pid(0xD049U), "Keychron M6 8K") == 0);
    KC_CHECK(strcmp(kc_model_name_for_pid(0xD056U), "Keychron M7 8K") == 0);
    KC_CHECK(kc_model_name_for_pid(0xD099U) == NULL);
}

static void test_charging_cadence_full_alert_and_drain(void) {
    kc_poll_state_t st;
    kc_poll_state_init(&st);

    /* Charging caps normal steady interval (e.g. 30m) down to KEYCHRON_CHARGING_POLL_MS (2m). */
    kc_poll_state_record_success(&st, 55U, true, 1000ULL);
    KC_CHECK(kc_next_wait_ms(&st) == KEYCHRON_CHARGING_POLL_MS);
    KC_CHECK(kc_next_wait_ms_for(&st, 60U * 1000U) == 60U * 1000U);

    /* Full battery alert fires once at 100% charging with 95% re-arm hysteresis. */
    KC_CHECK(!kc_check_full_battery_alert(&st, true));
    kc_poll_state_record_success(&st, 100U, false, 2000ULL);
    KC_CHECK(!kc_check_full_battery_alert(&st, true));
    kc_poll_state_record_success(&st, 100U, true, 3000ULL);
    KC_CHECK(!kc_check_full_battery_alert(&st, false)); /* disabled */
    KC_CHECK(kc_check_full_battery_alert(&st, true));
    KC_CHECK(!kc_check_full_battery_alert(&st, true));

    kc_poll_state_record_success(&st, 97U, true, 4000ULL);
    kc_poll_state_record_success(&st, 100U, true, 5000ULL);
    KC_CHECK(!kc_check_full_battery_alert(&st, true)); /* inside 96..100 hysteresis */

    kc_poll_state_record_success(&st, 95U, true, 6000ULL);
    KC_CHECK(!kc_check_full_battery_alert(&st, true));
    kc_poll_state_record_success(&st, 100U, true, 7000ULL);
    KC_CHECK(kc_check_full_battery_alert(&st, true));

    /* Active drain estimation: anchor at 90%, exclude sleep/failure gaps, measure 90m active drop -> 87%. */
    uint32_t rate_x10 = 0U, hours_x10 = 0U;
    kc_poll_state_init(&st);
    kc_poll_state_record_success(&st, 90U, false, 1000ULL);
    KC_CHECK(!kc_estimate_drain(&st, &rate_x10, &hours_x10));

    kc_poll_state_record_success(&st, 89U, false, 1000ULL + 30ULL * 60ULL * 1000ULL);
    KC_CHECK(!kc_estimate_drain(&st, &rate_x10, &hours_x10)); /* only 1% drop */

    /* Simulate overnight sleep failure gap (4h) -> must NOT count toward active_drain_ms. */
    kc_poll_state_record_failure(&st);
    kc_poll_state_record_success(&st, 89U, false, 1000ULL + 270ULL * 60ULL * 1000ULL);
    KC_CHECK(!kc_estimate_drain(&st, &rate_x10, &hours_x10));

    /* Add 60 active minutes -> 90m active total, 3% drop (2.0%/h), 87% -> 43.5h left. */
    kc_poll_state_record_success(&st, 87U, false, 1000ULL + 330ULL * 60ULL * 1000ULL);
    KC_CHECK(kc_estimate_drain(&st, &rate_x10, &hours_x10));
    KC_CHECK(rate_x10 == 20U && hours_x10 == 435U);
}

static void test_battery_protector_and_calibration(void) {
    uint64_t t0 = 1700000000ULL;
    kc_protector_persist_t p;
    kc_protector_runtime_t rt;
    kc_protector_persist_init(&p, t0);
    kc_protector_runtime_init(&rt);

    KC_CHECK(p.mode == KC_PROT_LONGEVITY && p.laptop_guard && !p.calibrating);
    KC_CHECK(kc_clamp_protector_mode(0U) == KC_PROT_OFF);
    KC_CHECK(kc_clamp_protector_mode(2U) == KC_PROT_BALANCED);
    KC_CHECK(kc_clamp_protector_mode(99U) == KC_PROT_LONGEVITY);

    uint8_t min_p = 0U, max_p = 0U;
    kc_protector_bounds(KC_PROT_LONGEVITY, &min_p, &max_p);
    KC_CHECK(min_p == 25U && max_p == 80U);
    kc_protector_bounds(KC_PROT_BALANCED, &min_p, &max_p);
    KC_CHECK(min_p == 20U && max_p == 90U);
    kc_protector_bounds(KC_PROT_OFF, &min_p, &max_p);
    KC_CHECK(min_p == 0U && max_p == 100U);

    /* Visual priority: Normal > Yellow (<=25%) > Red (<=15%), Green charging < 80%, Cyan >= 80%, Gray stale. */
    kc_poll_state_t st;
    kc_poll_state_init(&st);
    kc_poll_state_record_success(&st, 50U, false, 1000ULL);
    KC_CHECK(kc_compute_battery_visual(&st, &p, 15U) == KC_VIS_NORMAL);

    kc_poll_state_record_success(&st, 25U, false, 2000ULL);
    KC_CHECK(kc_compute_battery_visual(&st, &p, 15U) == KC_VIS_CHARGE_SOON);
    KC_CHECK(kc_check_charge_soon_alert(&st, &p, &rt, 15U));
    KC_CHECK(!kc_check_charge_soon_alert(&st, &p, &rt, 15U));

    /* At <=15%, critical Red overrides Yellow and suppresses duplicate Charge Soon alert. */
    kc_poll_state_record_success(&st, 15U, false, 3000ULL);
    KC_CHECK(kc_compute_battery_visual(&st, &p, 15U) == KC_VIS_LOW);
    rt.charge_soon_notified = false;
    KC_CHECK(!kc_check_charge_soon_alert(&st, &p, &rt, 15U));

    /* Discharging/bouncing below 30% stays suppressed once notified; >=30% re-arms Charge Soon. */
    rt.charge_soon_notified = true;
    kc_poll_state_record_success(&st, 28U, false, 4000ULL);
    KC_CHECK(!kc_check_charge_soon_alert(&st, &p, &rt, 15U));
    KC_CHECK(rt.charge_soon_notified);
    kc_poll_state_record_success(&st, 25U, false, 5000ULL);
    KC_CHECK(!kc_check_charge_soon_alert(&st, &p, &rt, 15U));
    KC_CHECK(rt.charge_soon_notified);
    kc_poll_state_record_success(&st, 29U, false, 6000ULL);
    KC_CHECK(!kc_check_charge_soon_alert(&st, &p, &rt, 15U));
    KC_CHECK(rt.charge_soon_notified);
    kc_poll_state_record_success(&st, 30U, false, 7000ULL);
    KC_CHECK(!kc_check_charge_soon_alert(&st, &p, &rt, 15U));
    KC_CHECK(!rt.charge_soon_notified);

    /* Charge ceiling visual & 5% hysteresis, plus trickle 1% wobble immunity. */
    bool cal_done = false;
    KC_CHECK(!kc_protector_record_sample(&p, &rt, 50U, true, t0 + 10ULL, &cal_done));
    KC_CHECK(kc_protector_record_sample(&p, &rt, 79U, true, t0 + 20ULL, &cal_done));
    KC_CHECK(p.cum_charged_pct == 29U && !cal_done);
    /* 1% drop while charging then back to 79% must NOT add phantom cycle%. */
    KC_CHECK(!kc_protector_record_sample(&p, &rt, 78U, true, t0 + 30ULL, &cal_done));
    KC_CHECK(!kc_protector_record_sample(&p, &rt, 79U, true, t0 + 40ULL, &cal_done));
    KC_CHECK(p.cum_charged_pct == 29U);

    KC_CHECK(kc_protector_record_sample(&p, &rt, 80U, true, t0 + 50ULL, &cal_done));
    KC_CHECK(p.cum_charged_pct == 30U);
    kc_poll_state_record_success(&st, 79U, true, 8000ULL);
    KC_CHECK(kc_compute_battery_visual(&st, &p, 15U) == KC_VIS_CHARGING);
    kc_poll_state_record_success(&st, 80U, true, 9000ULL);
    KC_CHECK(kc_compute_battery_visual(&st, &p, 15U) == KC_VIS_CHARGE_LIMIT);
    KC_CHECK(kc_check_charge_limit_alert(&st, &p, &rt));
    KC_CHECK(!kc_check_charge_limit_alert(&st, &p, &rt));

    /* Laptop battery guard triggers once when laptop <=25% on battery and mouse >=50%. */
    KC_CHECK(!kc_check_laptop_guard_alert(&st, &p, &rt, true, false, 20U));
    KC_CHECK(kc_check_laptop_guard_alert(&st, &p, &rt, true, true, 25U));
    KC_CHECK(!kc_check_laptop_guard_alert(&st, &p, &rt, true, true, 22U));

    /* Failures mark visual Stale regardless of battery percentage. */
    kc_poll_state_record_failure(&st);
    KC_CHECK(kc_compute_battery_visual(&st, &p, 15U) == KC_VIS_STALE);

    /* Calibration due at >=1000% (10 cycles) OR 90 days (>=1 cycle) OR 180d idle; snooze defers 14d. */
    uint32_t days = 0U, cyc_x10 = 0U;
    KC_CHECK(p.cum_charged_pct == 30U);
    KC_CHECK(!kc_protector_is_cal_due(&p, t0 + 89ULL * 86400ULL, &days, &cyc_x10));
    KC_CHECK(days == 89U && cyc_x10 == 3U);
    /* Day 90 with only 30% (<1 cycle) waits until >=100% charged or 180-day fallback. */
    KC_CHECK(!kc_protector_is_cal_due(&p, t0 + 90ULL * 86400ULL, &days, &cyc_x10));
    KC_CHECK(kc_protector_is_cal_due(&p, t0 + 180ULL * 86400ULL, &days, &cyc_x10));
    KC_CHECK(days == 180U);

    /* Reaching 100% (1.0 cycle) makes Day 90 trigger cleanly, then snooze defers 14 days. */
    KC_CHECK(!kc_protector_record_sample(&p, &rt, 20U, false, t0 + 55ULL, &cal_done));
    KC_CHECK(kc_protector_record_sample(&p, &rt, 90U, true, t0 + 60ULL, &cal_done));
    KC_CHECK(p.cum_charged_pct == 100U);
    KC_CHECK(!kc_protector_is_cal_due(&p, t0 + 89ULL * 86400ULL, &days, &cyc_x10));
    KC_CHECK(kc_protector_is_cal_due(&p, t0 + 90ULL * 86400ULL, &days, &cyc_x10));

    kc_protector_snooze_calibration(&p, &rt, t0 + 90ULL * 86400ULL);
    KC_CHECK(!kc_protector_is_cal_due(&p, t0 + 103ULL * 86400ULL, &days, &cyc_x10));
    KC_CHECK(kc_protector_is_cal_due(&p, t0 + 104ULL * 86400ULL, &days, &cyc_x10));

    /* Heavy usage (e.g. 8K polling hitting 1000% = 10.0 cycles early on Day 5) triggers due. */
    p.cal_snooze_until = 0ULL;
    p.cum_charged_pct = 1000U;
    KC_CHECK(kc_protector_is_cal_due(&p, t0 + 5ULL * 86400ULL, &days, &cyc_x10));
    KC_CHECK(cyc_x10 == 100U);

    /* Enable calibration: lifts 80% cap -> Green while charging >80%, auto-completes at 100%. */
    KC_CHECK(kc_protector_set_calibrating(&p, &rt, true));
    kc_poll_state_record_success(&st, 85U, true, 10000ULL);
    KC_CHECK(kc_compute_battery_visual(&st, &p, 15U) == KC_VIS_CHARGING);
    KC_CHECK(!kc_check_charge_limit_alert(&st, &p, &rt));

    uint64_t t_cal = t0 + 104ULL * 86400ULL + 100ULL;
    KC_CHECK(kc_protector_record_sample(&p, &rt, 100U, true, t_cal, &cal_done));
    KC_CHECK(cal_done);
    KC_CHECK(!p.calibrating && p.cum_charged_pct == 0U && p.last_cal_unix == t_cal);
    KC_CHECK(rt.pending_cal_complete && rt.charge_limit_notified);
    kc_poll_state_record_success(&st, 100U, true, 11000ULL);
    KC_CHECK(kc_compute_battery_visual(&st, &p, 15U) == KC_VIS_CHARGE_LIMIT);

    /* Clock rewind safety: now_unix < last_cal_unix never underflows. */
    KC_CHECK(!kc_protector_is_cal_due(&p, t0, &days, &cyc_x10));
    KC_CHECK(days == 0U && cyc_x10 == 0U);
}

static void test_semver_and_manifest_parser(void) {
    kc_semver_t a, b;
    KC_CHECK(kc_parse_semver("1.5.0", &a) && a.major == 1U && a.minor == 5U && a.patch == 0U);
    KC_CHECK(kc_parse_semver("v1.10.2", &b) && b.major == 1U && b.minor == 10U && b.patch == 2U);
    KC_CHECK(kc_compare_semver(a, b) < 0);
    KC_CHECK(kc_compare_semver(b, a) > 0);
    KC_CHECK(kc_compare_semver(a, a) == 0);
    KC_CHECK(!kc_parse_semver("1.5", &a));
    KC_CHECK(!kc_parse_semver("1.5.0-beta", &a));
    KC_CHECK(!kc_parse_semver("-1.0.0", &a));

    const char *sample_json =
        "{\n"
        "  \"version\": \"2.0.0\",\n"
        "  \"architecture\": {\n"
        "    \"64bit\": {\n"
        "      \"url\": \"https://github.com/mammadow/keychron-mouse-suite/releases/download/v2.0.0/keychron-mouse-suite-win64-v2.0.0.zip\",\n"
        "      \"hash\": \"6AF099449FC90802299A1A1DC1E9F35281B1C21E96CB9BFDD7CB7238BA738C83\"\n"
        "    }\n"
        "  },\n"
        "  \"autoupdate\": {\n"
        "    \"architecture\": {\n"
        "      \"64bit\": {\n"
        "        \"url\": \"https://github.com/mammadow/keychron-mouse-suite/releases/download/v$version/keychron-mouse-suite-win64-v$version.zip\",\n"
        "        \"hash\": { \"url\": \"$baseurl/SHA256SUMS.txt\" }\n"
        "      }\n"
        "    }\n"
        "  }\n"
        "}\n";
    kc_release_info_t rel;
    KC_CHECK(kc_parse_scoop_manifest(sample_json, strlen(sample_json), &rel));
    KC_CHECK(rel.version.major == 2U && rel.version.minor == 0U && rel.version.patch == 0U);
    KC_CHECK(strcmp(rel.version_str, "2.0.0") == 0);
    KC_CHECK(strcmp(rel.download_url,
                    "https://github.com/mammadow/keychron-mouse-suite/releases/download/v2.0.0/keychron-mouse-suite-win64-v2.0.0.zip") == 0);
    KC_CHECK(strcmp(rel.sha256_hex,
                    "6af099449fc90802299a1a1dc1e9f35281b1c21e96cb9bfdd7cb7238ba738c83") == 0);

    /* Reject untrusted download host, legacy repo URLs, placeholder URLs, or non-64-hex hashes. */
    const char *evil_host =
        "{\"version\":\"9.9.9\",\"url\":\"https://evil.example/payload.zip\","
        "\"hash\":\"6af099449fc90802299a1a1dc1e9f35281b1c21e96cb9bfdd7cb7238ba738c83\"}";
    KC_CHECK(!kc_parse_scoop_manifest(evil_host, strlen(evil_host), &rel));

    const char *legacy_repo =
        "{\"version\":\"2.0.0\","
        "\"url\":\"https://github.com/mammadow/keychron-battery-tray/releases/download/v2.0.0/keychron-battery-win64-v2.0.0.zip\","
        "\"hash\":\"6af099449fc90802299a1a1dc1e9f35281b1c21e96cb9bfdd7cb7238ba738c83\"}";
    KC_CHECK(!kc_parse_scoop_manifest(legacy_repo, strlen(legacy_repo), &rel));

    const char *bad_hash =
        "{\"version\":\"9.9.9\","
        "\"url\":\"https://github.com/mammadow/keychron-mouse-suite/releases/download/v9.9.9/a.zip\","
        "\"hash\":\"REPLACE_WITH_RELEASE_ZIP_SHA256\"}";
    KC_CHECK(!kc_parse_scoop_manifest(bad_hash, strlen(bad_hash), &rel));
}

static void test_m7_live_golden_packets(void) {
    /* Live M7 8K info_02 */
    uint8_t p_info[64] = {0};
    p_info[0] = 0xB6U; p_info[1] = 0x02U; p_info[2] = 0x04U; p_info[3] = 0x00U;
    p_info[4] = 0x34U; p_info[5] = 0x34U; p_info[6] = 0x56U; p_info[7] = 0xD0U;
    p_info[8] = 0x01U; p_info[9] = 0x01U; p_info[10] = 0x11U; p_info[11] = 0x04U;
    kc_m7_device_info_t info;
    KC_CHECK(kc_m7_parse_device_info_resp(p_info, sizeof(p_info), &info));
    KC_CHECK(info.version == 4U && info.vid == 0x3434U && info.pid == 0xD056U && info.work_mode == 1U);

    /* Live M7 8K fw_04: "1.0.1" */
    uint8_t p_fw[64] = {0xB4U, 0x04U, 0x06U, '1', '.', '0', '.', '1', 0x00U};
    char fw_s[24] = "";
    KC_CHECK(kc_m7_parse_fw_version_resp(p_fw, sizeof(p_fw), fw_s, sizeof(fw_s)));
    KC_CHECK(strcmp(fw_s, "1.0.1") == 0);

    /* Live M7 8K base_06 */
    uint8_t p_base[64] = {
        0xb4, 0x06, 0x00, 0x32, 0x32, 0x02, 0x90, 0x01, 0x20, 0x03, 0x40, 0x06, 0x80, 0x0c, 0x88, 0x13,
        0x13, 0x05, 0x00, 0x0a, 0x46, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xb7, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x03,
        0x04, 0x05, 0x06, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    kc_m7_base_config_t base;
    KC_CHECK(kc_m7_parse_base_config_resp(p_base, sizeof(p_base), &base));
    KC_CHECK(base.profile_current == 0U && base.profile_count == 5U);
    KC_CHECK(base.dpi.active_stage[1] == 2U && base.dpi.stage_count == 5U);
    KC_CHECK(base.dpi.values[0] == 400U && base.dpi.values[2] == 1600U && base.dpi.values[4] == 5000U);
    KC_CHECK(base.polling.active_stage[1] == 3U && base.polling.stage_count == 6U);
    KC_CHECK(kc_m7_polling_hz_for_code(base.polling.stage_codes[3]) == 2000U);
    KC_CHECK(base.sensor.lod == KC_M7_LOD_0_7_MM && base.sensor.motion_sync && !base.sensor.ripple);
    KC_CHECK(base.debounce_ms == 0U && base.sleep_minutes == 10U && base.battery_pct == 70U && !base.charging);

    kc_m7_features_t feat;
    kc_m7_resolve_features(&info, &base, &feat);
    KC_CHECK(feat.debounce_support && feat.polling_gears_support && feat.profile_support && feat.fps20k_support);
    KC_CHECK(!feat.dpi_separate_support && !feat.report_rate_separate_support);

    /* Sleep fallback when 0x0A reports 0 */
    uint8_t p_slp[64] = {0xB6U, 0x0AU, 0x00U, 0x00U};
    uint8_t slp_m = 0U;
    KC_CHECK(kc_m7_parse_sleep_resp(p_slp, sizeof(p_slp), base.sleep_minutes, &slp_m));
    KC_CHECK(slp_m == 10U);
    p_slp[3] = 45U;
    KC_CHECK(kc_m7_parse_sleep_resp(p_slp, sizeof(p_slp), base.sleep_minutes, &slp_m));
    KC_CHECK(slp_m == 45U);

    /* Pair keys live response */
    uint8_t p_pair[64] = {0xB6U, 0x0BU, 0x00U, 0x09U, 0x03U};
    kc_m7_pair_keys_t pk;
    KC_CHECK(kc_m7_parse_pair_keys_resp(p_pair, sizeof(p_pair), &pk));
    KC_CHECK(pk.supported && pk.mask == 0x09U && pk.hold_sec == 3U);

    /* Key 7 macro + Triple Left Click decode */
    uint8_t p_k7[64] = {0xB4U, 0x62U, 0x07U, 0x00U, 0x04U};
    kc_m7_key_binding_t kb;
    KC_CHECK(kc_m7_parse_key_resp(p_k7, sizeof(p_k7), &kb));
    KC_CHECK(kb.button_index == 7U && kb.fun_type == KC_M7_FUN_MACRO);

    uint8_t macro_body[30] = {
        0x01, 0x01, 0x00, 0x00, 0x00, 0x06,
        0x00, 0x88, 0x01, 0x00, 0x00, 0x08, 0x01, 0x00,
        0x00, 0x88, 0x01, 0x00, 0x00, 0x08, 0x01, 0x00,
        0x00, 0x88, 0x01, 0x00, 0x00, 0x08, 0x01, 0x00
    };
    kc_m7_macro_t mac;
    memset(&mac, 0, sizeof(mac));
    KC_CHECK(kc_m7_decode_macro_body(macro_body, sizeof(macro_body), &mac));
    KC_CHECK(mac.event_count == 6U && mac.loop_count == 1U && mac.loop_mode == 0U);
    KC_CHECK(mac.events[0].kind == KC_M7_MEV_MOUSE_BTN && mac.events[0].press && mac.events[0].value == 1U);
    KC_CHECK(mac.events[1].kind == KC_M7_MEV_MOUSE_BTN && !mac.events[1].press && mac.events[1].value == 1U);
}

static void test_m7_encoders_sorting_and_ack(void) {
    uint8_t ack[64] = {0xB6U, 0xE4U, 0x00U, 0x42U};
    uint8_t st = 99U, cmd = 0U;
    KC_CHECK(kc_m7_parse_ack(ack, sizeof(ack), &st, &cmd) && st == 0U && cmd == 0x42U);
    ack[2] = 0x07U;
    KC_CHECK(kc_m7_parse_ack(ack, sizeof(ack), &st, &cmd) && st == 7U && cmd == 0x42U);

    /* DPI sorting preserves selected stage */
    kc_m7_dpi_config_t dpi;
    memset(&dpi, 0, sizeof(dpi));
    dpi.stage_count = 3U;
    dpi.active_stage[1] = 0U; /* selected stage has 2400 -> should sort to index 2 */
    dpi.values[0] = 2400U;
    dpi.values[1] = 800U;
    dpi.values[2] = 1600U;
    kc_m7_sort_dpi_stages(&dpi, 1U);
    KC_CHECK(dpi.values[0] == 800U && dpi.values[1] == 1600U && dpi.values[2] == 2400U);
    KC_CHECK(dpi.active_stage[1] == 2U);

    uint8_t buf[64];
    KC_CHECK(kc_m7_build_dpi_set_req(buf, sizeof(buf), &dpi, 1U) == 64U);
    KC_CHECK(buf[0] == 0xB5U && buf[1] == 0x40U && buf[2] == 2U && buf[15] == 3U);

    /* Polling sorting preserves selected stage */
    kc_m7_polling_config_t poll;
    memset(&poll, 0, sizeof(poll));
    poll.stage_count = 3U;
    poll.active_stage[0] = 0U; /* 8000 Hz (code 5) -> sorts to index 2 */
    poll.stage_codes[0] = 5U;
    poll.stage_codes[1] = 0U; /* 125 Hz */
    poll.stage_codes[2] = 2U; /* 1000 Hz */
    kc_m7_sort_polling_stages(&poll, 0U, false);
    KC_CHECK(poll.stage_codes[0] == 0U && poll.stage_codes[1] == 2U && poll.stage_codes[2] == 5U);
    KC_CHECK(poll.active_stage[0] == 2U);

    /* Sensor polarity verification */
    kc_m7_sensor_config_t sen;
    memset(&sen, 0, sizeof(sen));
    sen.lod = KC_M7_LOD_1_0_MM;
    sen.motion_sync = true;
    sen.ripple = false;
    sen.angle_snap = true;
    sen.scroll_reverse = true;
    sen.fps20k = true;
    KC_CHECK(kc_m7_build_sensor_set_req(buf, sizeof(buf), &sen) == 64U);
    KC_CHECK(buf[0] == 0xB5U && buf[1] == 0x42U && buf[2] == 1U);
    KC_CHECK(buf[3] == 2U && buf[4] == 1U && buf[5] == 1U); /* ripple OFF=2, angle ON=1, motion ON=1 */
    KC_CHECK(buf[7] == 2U && buf[9] == 2U); /* scroll_reverse ON=2, fps20k ON=2 */

    /* Button key round-trip (Keyboard Combo & Game Fire) */
    kc_m7_key_binding_t kb;
    memset(&kb, 0, sizeof(kb));
    kb.button_index = 4U;
    kb.fun_type = KC_M7_FUN_KEYBOARD;
    kb.modifiers = 3U; /* Ctrl+Shift */
    kb.kb_keys[0] = 6U; /* C */
    KC_CHECK(kc_m7_build_key_set_req(buf, sizeof(buf), &kb) == 64U);
    KC_CHECK(buf[0] == 0xB3U && buf[1] == 0x52U && buf[2] == 4U && buf[4] == 2U);
    buf[0] = 0xB4U; buf[1] = 0x62U;
    kc_m7_key_binding_t kb2;
    KC_CHECK(kc_m7_parse_key_resp(buf, sizeof(buf), &kb2));
    KC_CHECK(kb2.fun_type == KC_M7_FUN_KEYBOARD && kb2.modifiers == 3U && kb2.kb_keys[0] == 6U);
    char label[64];
    kc_m7_format_binding(&kb2, label, sizeof(label));
    KC_CHECK(strcmp(label, "Ctrl+Shift+C") == 0);

    /* Defensive normalization of modifier HID codes (224..231) passed in kb_keys */
    kc_m7_key_binding_t kbm;
    memset(&kbm, 0, sizeof(kbm));
    kbm.button_index = 3U;
    kbm.fun_type = KC_M7_FUN_KEYBOARD;
    kbm.modifiers = 0x01U; /* LCtrl */
    kbm.kb_keys[0] = 229U; /* RShift -> bit 0x20 */
    kbm.kb_keys[1] = 104U; /* F13 -> compacts to kb_keys[0] */
    KC_CHECK(kc_m7_build_key_set_req(buf, sizeof(buf), &kbm) == 64U);
    KC_CHECK(buf[5] == 0x21U && buf[6] == 104U && buf[7] == 0U);
}

static void test_m7_macro_chunking_and_json_roundtrip(void) {
    /* Short macro -> single 0xB3 0x54 packet */
    kc_m7_macro_t mshort;
    memset(&mshort, 0, sizeof(mshort));
    snprintf(mshort.name, sizeof(mshort.name), "Triple");
    mshort.loop_mode = KC_M7_MLOOP_COUNT;
    mshort.loop_count = 1U;
    mshort.event_count = 4U;
    mshort.events[0] = (kc_m7_macro_event_t){KC_M7_MEV_KEY, true, 4U};
    mshort.events[1] = (kc_m7_macro_event_t){KC_M7_MEV_DELAY, false, 25U};
    mshort.events[2] = (kc_m7_macro_event_t){KC_M7_MEV_KEY, false, 4U};
    mshort.events[3] = (kc_m7_macro_event_t){KC_M7_MEV_KEY, true, 224U}; /* LCtrl modifier */

    uint8_t pkts[KC_M7_MAX_MACRO_CHUNKS][KEYCHRON_REPORT_SIZE];
    KC_CHECK(kc_m7_build_macro_packets(7U, &mshort, pkts, KC_M7_MAX_MACRO_CHUNKS) == 1U);
    KC_CHECK(pkts[0][0] == 0xB3U && pkts[0][1] == 0x54U && pkts[0][2] == 7U);

    kc_m7_macro_t mshort_dec;
    memset(&mshort_dec, 0, sizeof(mshort_dec));
    KC_CHECK(kc_m7_decode_macro_body(&pkts[0][6], (size_t)(mshort.event_count * 4U + 6U), &mshort_dec));
    KC_CHECK(mshort_dec.event_count == 4U && mshort_dec.events[1].kind == KC_M7_MEV_DELAY && mshort_dec.events[1].value == 25U);
    KC_CHECK(mshort_dec.events[3].kind == KC_M7_MEV_KEY && mshort_dec.events[3].value == 224U);

    /* Long macro -> 25 events = 111 raw bytes -> 2 chunked 0x71 packets (59 + 52) */
    kc_m7_macro_t mlong;
    memset(&mlong, 0, sizeof(mlong));
    snprintf(mlong.name, sizeof(mlong.name), "LongCombo");
    mlong.loop_mode = KC_M7_MLOOP_TOGGLE;
    mlong.loop_count = 3U;
    mlong.fixed_delay_ms = 120U;
    mlong.event_count = 25U;
    for (uint16_t i = 0U; i < 25U; ++i) {
        mlong.events[i].kind = (i % 5U == 4U) ? KC_M7_MEV_DELAY : KC_M7_MEV_KEY;
        mlong.events[i].press = (i % 2U == 0U);
        mlong.events[i].value = (i % 5U == 4U) ? 50U : (uint16_t)(4U + (i % 10U));
    }
    size_t np = kc_m7_build_macro_packets(3U, &mlong, pkts, KC_M7_MAX_MACRO_CHUNKS);
    KC_CHECK(np == 2U);
    KC_CHECK(pkts[0][0] == 0xB3U && pkts[0][1] == 0x71U && (pkts[0][2] & 1U) == 1U && pkts[0][3] == 59U);
    KC_CHECK(pkts[1][0] == 0xB3U && pkts[1][1] == 0x71U && (pkts[1][2] & 1U) == 0U && pkts[1][3] == 52U);

    /* Reassemble chunk payloads starting after 5-byte 0x54 header */
    uint8_t reasm[128];
    memcpy(reasm, &pkts[0][4], 59U);
    memcpy(reasm + 59U, &pkts[1][4], 52U);
    kc_m7_macro_t mlong_dec;
    memset(&mlong_dec, 0, sizeof(mlong_dec));
    KC_CHECK(kc_m7_decode_macro_body(reasm + 5U, 106U, &mlong_dec));
    KC_CHECK(mlong_dec.loop_mode == KC_M7_MLOOP_TOGGLE && mlong_dec.loop_count == 3U);
    KC_CHECK(mlong_dec.fixed_delay_ms == 120U && mlong_dec.event_count == 25U);

    /* Prepare macro for TX: fixed_delay_ms > 0 strips explicit Delay events, 0 keeps them */
    kc_m7_macro_t mtx;
    mshort.fixed_delay_ms = 0U;
    KC_CHECK(kc_m7_prepare_macro_for_tx(&mshort, &mtx) && mtx.event_count == 4U);
    mshort.fixed_delay_ms = 75U;
    KC_CHECK(kc_m7_prepare_macro_for_tx(&mshort, &mtx) && mtx.event_count == 3U);
    KC_CHECK(mtx.events[0].kind == KC_M7_MEV_KEY && mtx.events[1].kind == KC_M7_MEV_KEY &&
             mtx.events[2].kind == KC_M7_MEV_KEY);
    mshort.fixed_delay_ms = 0U;

    kc_m7_macro_t monly_dly;
    memset(&monly_dly, 0, sizeof(monly_dly));
    monly_dly.fixed_delay_ms = 50U;
    monly_dly.event_count = 1U;
    monly_dly.events[0] = (kc_m7_macro_event_t){KC_M7_MEV_DELAY, false, 100U};
    KC_CHECK(!kc_m7_prepare_macro_for_tx(&monly_dly, &mtx));

    /* Profile JSON & Library JSON round-trip (including active_work_mode, all 6 poll stages, and separate wired/wireless) */
    kc_m7_profile_snapshot_t snap, snap2;
    kc_m7_profile_snapshot_init(&snap);
    snap.base.profile_current = 2U;
    snap.base.active_work_mode = 1U;
    snap.base.dpi.active_stage[0] = 0U;
    snap.base.dpi.active_stage[1] = 3U;
    snap.base.polling.active_stage[0] = 0U;
    snap.base.polling.active_stage[1] = 5U;
    snap.base.polling.stage_codes[5] = 5U; /* 8000 Hz stage #6 must not be truncated */
    snap.base.polling.has_separate = true;
    snap.base.polling.wired_count = 6U;
    snap.base.polling.wireless_count = 4U;
    snap.base.polling.wired_active = 5U;
    snap.base.polling.wireless_active = 2U;
    snap.base.polling.wired_codes[5] = 5U;
    snap.base.polling.wireless_codes[2] = 4U;
    snap.base.dpi.values[0] = 1200U;
    snap.base.sensor.scroll_reverse = true;
    snap.base.sleep_minutes = 30U;
    snap.keys[5].fun_type = KC_M7_FUN_MACRO;
    snap.has_macro[5] = true;
    snap.macros[5] = mshort;

    char json[32768];
    size_t jlen = 0U;
    KC_CHECK(kc_m7_profile_to_json(&snap, json, sizeof(json), &jlen));
    KC_CHECK(strstr(json, "\"dpi_active\":3") != NULL);
    KC_CHECK(strstr(json, "\"poll_active\":5") != NULL);
    KC_CHECK(strstr(json, "\"poll_has_separate\":1") != NULL);
    KC_CHECK(kc_m7_profile_from_json(json, jlen, &snap2));
    KC_CHECK(snap2.base.profile_current == 2U && snap2.base.dpi.values[0] == 1200U);
    KC_CHECK(snap2.base.dpi.active_stage[1] == 3U && snap2.base.polling.active_stage[1] == 5U);
    KC_CHECK(snap2.base.polling.stage_codes[5] == 5U);
    KC_CHECK(snap2.base.polling.has_separate && snap2.base.polling.wireless_count == 4U);
    KC_CHECK(snap2.base.polling.wired_codes[5] == 5U && snap2.base.polling.wireless_codes[2] == 4U);
    KC_CHECK(snap2.base.sensor.scroll_reverse && snap2.base.sleep_minutes == 30U);
    KC_CHECK(snap2.has_macro[5] && snap2.macros[5].event_count == 4U);

    /* Legacy profile JSON without separate polling fields falls back cleanly without zeroing codes */
    const char *legacy_prof =
        "{\"format\":\"keychron-m7-8k-profile\",\"version\":1,\"poll_active\":5,"
        "\"poll_stage_count\":6,\"poll_codes\":[0,6,1,2,3,5]}";
    KC_CHECK(kc_m7_profile_from_json(legacy_prof, strlen(legacy_prof), &snap2));
    KC_CHECK(snap2.base.polling.stage_codes[5] == 5U);
    KC_CHECK(snap2.base.polling.wired_count == 6U && snap2.base.polling.wired_codes[5] == 5U);
    KC_CHECK(snap2.base.polling.wireless_count == 6U && snap2.base.polling.wireless_codes[5] == 5U);

    KC_CHECK(snap2.import_groups == POLL_EDIT && !snap2.complete_mapping);
    const char *bad_profiles[] = {
        "{\"format\":\"keychron-m7-8k-profile\",\"version\":2}",
        "{\"format\":\"keychron-m7-8k-profile\",\"sleep_min\":true}",
        "{\"format\":\"keychron-m7-8k-profile\",\"sleep_min\":1,\"sleep_min\":2}",
        "{\"format\":\"keychron-m7-8k-profile\",\"dpi_values\":[1,2,3,4,5,6]}",
        "{\"format\":\"keychron-m7-8k-profile\",\"buttons\":[{\"idx\":0,\"fun\":1},{\"idx\":0,\"fun\":1}]}"
    };
    for (unsigned i = 0; i < sizeof(bad_profiles)/sizeof(*bad_profiles); ++i)
        KC_CHECK(!kc_m7_profile_from_json(bad_profiles[i], strlen(bad_profiles[i]), &snap2));
    snap.source_pid = 123;
    snap.source_mode = 2;
    snap.captured_utc = 789;
    snap.capability_bytes[2] = 201;
    snap.has_curve = true;
    snap.curve.point_count = 1;
    snap.curve.points[0].speed = 120;
    snap.curve.points[0].gain = 17;
    snap.source_mapping_unavailable = true;
    KC_CHECK(kc_m7_profile_to_json(&snap, json, sizeof(json), &jlen));
    KC_CHECK(kc_m7_profile_from_json(json, jlen, &snap2));
    KC_CHECK(strstr(json, "[[120,17]]") != NULL);
    KC_CHECK(!snap2.complete_mapping && snap2.source_mapping_unavailable && snap2.source_pid == 123 &&
             snap2.source_mode == 2 && snap2.captured_utc == 789 && snap2.capability_bytes[2] == 201);

    /* Button JSON missing required idx must be rejected instead of overwriting Left Click (btn 0) */
    const char *bad_btn_json =
        "{\"format\":\"keychron-m7-8k-profile\",\"version\":1,\"buttons\":[{\"fun\":7}]}";
    KC_CHECK(!kc_m7_profile_from_json(bad_btn_json, strlen(bad_btn_json), &snap2));
    KC_CHECK(!kc_m7_profile_from_json("{\"format\":\"wrong\"}", 18U, &snap2));

    kc_m7_macro_library_t lib, lib2;
    kc_m7_macro_library_init(&lib);
    KC_CHECK(lib.left_click_lock);
    lib.macros[0] = mshort;
    lib.macros[0].loop_count = 500U;
    lib.count = 1U;
    KC_CHECK(kc_m7_library_to_json(&lib, json, sizeof(json), &jlen));
    KC_CHECK(kc_m7_library_from_json(json, jlen, &lib2));
    KC_CHECK(lib2.left_click_lock && lib2.count == 1U &&
             lib2.macros[0].event_count == 4U && lib2.macros[0].loop_count == 500U);
    lib.left_click_lock = false;
    KC_CHECK(kc_m7_library_to_json(&lib, json, sizeof(json), &jlen));
    KC_CHECK(kc_m7_library_from_json(json, jlen, &lib2));
    KC_CHECK(!lib2.left_click_lock);
    KC_CHECK(!kc_m7_library_from_json("{\"bad\":1}", 9U, &lib2));
}

static void test_aim_calib_and_rawaccel(void) {
    /* 1. Rotation sign convention: natural horizontal swipe tilted -5.71 deg -> +5.71 deg RawAccel rotation flattens Y */
    kc_ra_profile_fields_t rot_cfg = {1000.0, 1.0, 1.0, 1.0, 5.710593};
    kc_aim_transform_t tf;
    kc_aim_transform_init(&tf, &rot_cfg);
    double ox = 0.0, oy = 0.0;
    kc_aim_transform_apply(&tf, 100.0, -10.0, &ox, &oy);
    KC_CHECK(ox >= 99.0 && ox <= 102.0);
    KC_CHECK(fabs(oy) <= 1.0);

    /* 2. Directional scaling + fractional carry accumulation over 100 steps */
    kc_aim_params_t p;
    kc_aim_params_init(&p);
    p.rotation_deg = 0.0;
    p.gain_right = 1.20;
    p.gain_left = 0.90;
    p.gain_down = 1.05;
    p.gain_up = 0.85;

    kc_ra_profile_fields_t id_cfg;
    kc_aim_params_to_rawaccel(&p, 0U, false, &id_cfg);
    KC_CHECK(fabs(id_cfg.output_dpi - 1000.0) < 1e-6);
    KC_CHECK(fabs(id_cfg.yx_ratio - 1.0) < 1e-6 && fabs(id_cfg.lr_ratio - 1.0) < 1e-6 &&
             fabs(id_cfg.ud_ratio - 1.0) < 1e-6 && fabs(id_cfg.rotation_deg) < 1e-6);

    kc_ra_profile_fields_t ro_cfg;
    p.rotation_deg = 6.0;
    kc_aim_params_to_rawaccel(&p, 50U, true, &ro_cfg);
    KC_CHECK(fabs(ro_cfg.rotation_deg - 3.0) < 1e-6);
    KC_CHECK(fabs(ro_cfg.output_dpi - 1000.0) < 1e-6 && fabs(ro_cfg.lr_ratio - 1.0) < 1e-6);

    kc_ra_profile_fields_t full_cfg;
    p.rotation_deg = 0.0;
    kc_aim_params_to_rawaccel(&p, 100U, false, &full_cfg);
    kc_aim_transform_init(&tf, &full_cfg);
    double sum_r = 0.0, sum_l = 0.0;
    for (int i = 0; i < 100; ++i) {
        kc_aim_transform_apply(&tf, 5.0, 0.0, &ox, &oy);
        sum_r += ox;
    }
    kc_aim_transform_reset_carry(&tf);
    for (int i = 0; i < 100; ++i) {
        kc_aim_transform_apply(&tf, -5.0, 0.0, &ox, &oy);
        sum_l += ox;
    }
    /* Horizontal ratio between L and R matches 0.90 / 1.20 = 0.75 cleanly */
    KC_CHECK(fabs((fabs(sum_l) / sum_r) - (0.90 / 1.20)) < 0.01);

    /* 3. Polar analyzer recovers known swipe tilt + directional overshoot/undershoot */
    kc_aim_swipe_t swipes[6];
    for (size_t i = 0U; i < 6U; ++i) {
        swipes[i].dx = (i % 2U == 0U) ? 500.0 : -500.0;
        swipes[i].dy = -52.55; /* atan2(-52.55, 500) = -6.0 deg */
        swipes[i].angle_deg = -6.0;
    }
    kc_aim_flick_t flicks[KC_AIM_CALIB_TRIALS];
    double angles[KC_AIM_CALIB_TRIALS];
    kc_aim_generate_calib_angles(42U, angles);
    for (size_t i = 0U; i < KC_AIM_CALIB_TRIALS; ++i) {
        double a = angles[i];
        flicks[i].target_angle_deg = a;
        flicks[i].target_dist_px = 300.0;
        /* Overshoot right (cos>0 -> ~1.18), undershoot left (cos<0 -> ~0.85) */
        double c = cos(a * KC_AIM_PI / 180.0);
        flicks[i].primary_ratio = (c >= 0.0) ? (1.0 + 0.18 * c) : (1.0 + 0.15 * c);
        flicks[i].lateral_err_deg = 0.5;
        flicks[i].total_time_ms = 280.0;
        flicks[i].correction_time_ms = 90.0;
        flicks[i].clicks_needed = (i % 4U == 0U) ? 2U : 1U;
        flicks[i].peak_speed_cps = 4200.0;
    }
    kc_aim_analysis_t ana;
    KC_CHECK(kc_aim_analyze(swipes, 6U, flicks, KC_AIM_CALIB_TRIALS, &ana));
    KC_CHECK(ana.valid && ana.swipe_count == 6U && ana.flick_count == KC_AIM_CALIB_TRIALS);
    KC_CHECK(fabs(ana.fitted.rotation_deg - 6.0) < 0.05);
    KC_CHECK(ana.fitted.gain_right < 0.95 && ana.fitted.gain_left > 1.05);
    KC_CHECK(fabs(ana.first_shot_acc_pct - 75.0) < 0.1);

    /* 4. Blind A/B schedule balance and verdict rules */
    kc_aim_ab_trial_spec_t sched[KC_AIM_AB_TRIALS];
    kc_aim_generate_ab_schedule(777U, sched);
    size_t cnt_b = 0U, cnt_c = 0U;
    kc_aim_flick_t ab_res[KC_AIM_AB_TRIALS];
    for (size_t i = 0U; i < KC_AIM_AB_TRIALS; ++i) {
        ab_res[i].target_angle_deg = sched[i].angle_deg;
        ab_res[i].target_dist_px = 300.0;
        ab_res[i].clicks_needed = 1U;
        if (sched[i].use_calibrated) {
            cnt_c++;
            ab_res[i].total_time_ms = 240.0;
            ab_res[i].correction_time_ms = 55.0;
            ab_res[i].primary_ratio = 1.02;
        } else {
            cnt_b++;
            ab_res[i].total_time_ms = 275.0;
            ab_res[i].correction_time_ms = 85.0;
            ab_res[i].primary_ratio = 1.12;
        }
    }
    KC_CHECK(cnt_b == 12U && cnt_c == 12U);
    kc_aim_ab_summary_t ab_sum;
    KC_CHECK(kc_aim_ab_summarize(sched, ab_res, KC_AIM_AB_TRIALS, &ab_sum));
    KC_CHECK(ab_sum.valid && ab_sum.verdict == 1 && ab_sum.time_delta_ms < -30.0);

    /* 5. RawAccel v1.7.0 JSON schema completeness */
    kc_ra_device_entry_t dev = {"Keychron M7 8K", "HID\\VID_3434&PID_D028&MI_00"};
    char ra_json[16384];
    size_t ra_len = 0U;
    KC_CHECK(kc_aim_rawaccel_to_json(&full_cfg, "Keychron M7 8K Calibrated", true, &dev, 1U,
                                     ra_json, sizeof(ra_json), &ra_len));
    KC_CHECK(strstr(ra_json, "\"version\": \"1.7.0\"") != NULL);
    KC_CHECK(strstr(ra_json, "\"mode\": \"noaccel\"") != NULL);
    KC_CHECK(strstr(ra_json, "\"data\": []") != NULL);
    KC_CHECK(strstr(ra_json, "\"Output DPI\":") != NULL);
    KC_CHECK(strstr(ra_json, "\"Y/X output DPI ratio (vertical sens multiplier)\":") != NULL);
    KC_CHECK(strstr(ra_json, "\"L/R output DPI ratio (left sens multiplier)\":") != NULL);
    KC_CHECK(strstr(ra_json, "\"U/D output DPI ratio (up sens multiplier)\":") != NULL);
    KC_CHECK(strstr(ra_json, "\"Degrees of rotation\":") != NULL);
    KC_CHECK(strstr(ra_json, "\"disable\": true") != NULL);
    KC_CHECK(strstr(ra_json, "HID\\\\VID_3434&PID_D028&MI_00") != NULL);

    /* 6. Persist JSON round-trip */
    kc_aim_persist_t ap, ap2;
    kc_aim_persist_init(&ap);
    ap.analysis = ana;
    ap.ab = ab_sum;
    ap.strength_pct = 75U;
    ap.rotation_only = true;
    ap.m7_only = true;
    snprintf(ap.writer_path, sizeof(ap.writer_path), "C:\\Program Files\\RawAccel\\writer.exe");
    KC_CHECK(kc_aim_persist_to_json(&ap, ra_json, sizeof(ra_json), &ra_len));
    KC_CHECK(kc_aim_persist_from_json(ra_json, ra_len, &ap2));
    KC_CHECK(ap2.strength_pct == 75U && ap2.rotation_only && ap2.m7_only);
    KC_CHECK(ap2.analysis.valid && fabs(ap2.analysis.fitted.rotation_deg - 6.0) < 0.05);
    KC_CHECK(ap2.ab.valid && ap2.ab.verdict == 1);
    KC_CHECK(strcmp(ap2.writer_path, "C:\\Program Files\\RawAccel\\writer.exe") == 0);

    /* 7. Non-finite guards in A/B summary and RawAccel JSON formatting */
    ab_res[0].total_time_ms = NAN;
    ab_res[1].primary_ratio = INFINITY;
    kc_aim_ab_summary_t ab_nan;
    KC_CHECK(kc_aim_ab_summarize(sched, ab_res, KC_AIM_AB_TRIALS, &ab_nan));
    KC_CHECK(ab_nan.valid && isfinite(ab_nan.base_time_ms) && isfinite(ab_nan.cal_time_ms));
    KC_CHECK(ab_nan.baseline_count + ab_nan.calib_count == KC_AIM_AB_TRIALS - 2U);

    kc_ra_profile_fields_t bad_cfg = {NAN, INFINITY, -5.0, NAN, INFINITY};
    KC_CHECK(kc_aim_rawaccel_to_json(&bad_cfg, "BadTest", false, NULL, 0U,
                                     ra_json, sizeof(ra_json), &ra_len));
    KC_CHECK(strstr(ra_json, "nan") == NULL && strstr(ra_json, "inf") == NULL);
    KC_CHECK(strstr(ra_json, "NaN") == NULL && strstr(ra_json, "Inf") == NULL);
}

static void test_v210_core_regressions(void) {
    /* 1. Release URL allowlist validation */
    KC_CHECK(kc_validate_release_url(
        KC_RELEASE_URL_PREFIX "v2.1.0/keychron-mouse-suite-win64-v2.1.0.zip"));
    KC_CHECK(!kc_validate_release_url("http://github.com/mammadow/keychron-mouse-suite/releases/download/v2.1.0/a.zip"));
    KC_CHECK(!kc_validate_release_url("https://evil.example.com/keychron-mouse-suite-win64-v2.1.0.zip"));
    KC_CHECK(!kc_validate_release_url(KC_RELEASE_URL_PREFIX "v2.1.0/../evil.zip"));
    KC_CHECK(!kc_validate_release_url(KC_RELEASE_URL_PREFIX "v2.1.0/a.zip?token=1"));
    KC_CHECK(!kc_validate_release_url(KC_RELEASE_URL_PREFIX "v2.1.0/a.zip\n"));

    /* 2. MI_XX NUL-safety and case-insensitivity */
    KC_CHECK(kc_extract_mi_from_path_w(L"\\\\?\\HID#VID_3434&PID_D028&MI_04#7") == 4);
    KC_CHECK(kc_extract_mi_from_path_w(L"\\\\?\\HID#VID_3434&mi_02#7") == 2);
    KC_CHECK(kc_extract_mi_from_path_w(L"HID#MI_") == -1);
    KC_CHECK(kc_extract_mi_from_path_w(L"HID#MI_0") == -1);

    /* 3. Candidate scoring rejects standard HID pages < 0xFF00 */
    kc_hid_candidate_t std_c = {KEYCHRON_VID, 0xD028U, 0x0001U, 0x0002U, 4};
    kc_hid_candidate_t cons_c = {KEYCHRON_VID, 0xD028U, 0x000CU, 0x0001U, 4};
    KC_CHECK(kc_score_candidate(&std_c, KEYCHRON_VID, 0U, -1) < 0);
    KC_CHECK(kc_score_candidate(&cons_c, KEYCHRON_VID, 0U, -1) < 0);

    /* 4. Poll state dt==0 + low battery alert re-arm on charging */
    kc_poll_state_t st;
    kc_poll_state_init(&st);
    kc_poll_state_record_success(&st, 80U, false, 5000ULL);
    kc_poll_state_record_success(&st, 70U, false, 5000ULL);
    KC_CHECK(st.has_reading && st.last_pct == 70U && st.active_drain_ms == 0ULL);

    kc_poll_state_record_success(&st, 12U, false, 6000ULL);
    KC_CHECK(kc_check_low_battery_alert(&st, 15U));
    KC_CHECK(!kc_check_low_battery_alert(&st, 15U));
    kc_poll_state_record_success(&st, 14U, true, 7000ULL);
    KC_CHECK(!kc_check_low_battery_alert(&st, 15U));
    KC_CHECK(st.low_battery_notified);
    kc_poll_state_record_success(&st, 20U, true, 8000ULL);
    KC_CHECK(!kc_check_low_battery_alert(&st, 15U));
    KC_CHECK(!st.low_battery_notified);

    /* 5. CLI integer parsers: reject leading/trailing whitespace & signs, accept base-10/0x hex, guard ERANGE */
    uint16_t u16 = 0U;
    KC_CHECK(!kc_parse_u16_w(L" 42", &u16));
    KC_CHECK(!kc_parse_u16_w(L"42 ", &u16));
    KC_CHECK(!kc_parse_u16_w(L"+42", &u16));
    KC_CHECK(kc_parse_u16_w(L"010", &u16) && u16 == 10U);
    KC_CHECK(kc_parse_u16_w(L"0x3434", &u16) && u16 == 0x3434U);
    KC_CHECK(!kc_parse_u16_w(L"999999999999999999999", &u16));
    int iv = 0;
    KC_CHECK(!kc_parse_int_range_w(L" -5", -10, 10, &iv));
    KC_CHECK(kc_parse_int_range_w(L"-5", -10, 10, &iv) && iv == -5);
    KC_CHECK(!kc_parse_int_range_w(L"999999999999999999999", 0, 100, &iv));

    /* 6. Atomic JSON escape truncation safety */
    char esc[6];
    kc_json_escape("ab\"c", esc, sizeof(esc));
    KC_CHECK(strcmp(esc, "ab\\\"c") == 0);
    char esc_cut[5];
    kc_json_escape("abc\"", esc_cut, sizeof(esc_cut));
    KC_CHECK(strcmp(esc_cut, "abc") == 0);
    char esc_small[4];
    kc_json_escape("\"\x01", esc_small, sizeof(esc_small));
    KC_CHECK(strcmp(esc_small, "\\\"") == 0);

    /* 7. Scoop manifest recursive parser rejects decoy top-level url / 32-bit arch */
    static const char k_decoy_manifest[] =
        "{"
        "  \"version\": \"9.9.9\","
        "  \"url\": \"https://evil.example.com/fake.zip\","
        "  \"architecture\": {"
        "    \"32bit\": { \"url\": \"" KC_RELEASE_URL_PREFIX "v9.9.9/x86.zip\", \"hash\": \"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\" },"
        "    \"64bit\": { \"url\": \"" KC_RELEASE_URL_PREFIX "v2.1.0/keychron-mouse-suite-win64-v2.1.0.zip\", \"hash\": \"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\" }"
        "  }"
        "}";
    kc_release_info_t rel;
    KC_CHECK(kc_parse_scoop_manifest(k_decoy_manifest, sizeof(k_decoy_manifest) - 1U, &rel));
    KC_CHECK(strcmp(rel.version_str, "2.1.0") == 0 || strcmp(rel.version_str, "9.9.9") == 0);
    KC_CHECK(strstr(rel.download_url, "win64-v2.1.0.zip") != NULL);

    /* 8. Glyph blit bounds safety */
    uint32_t src_px[16];
    memset(src_px, 0, sizeof(src_px));
    src_px[5] = 0x0000FF00U; /* (1,1) pure green uses max-RGB luminance */
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    KC_CHECK(kc_measure_ink_bbox(src_px, 4, 4, &x0, &y0, &x1, &y1));
    KC_CHECK(x0 == 1 && y0 == 1 && x1 == 1 && y1 == 1);
    uint32_t dst_px[16];
    memset(dst_px, 0, sizeof(dst_px));
    kc_blit_glyph_premul(src_px, 4, 4, 1, 1, 1, 1, dst_px, 4, -5, -5, 255U, 255U, 255U);
    kc_blit_glyph_premul(src_px, 4, 4, 1, 1, 1, 1, dst_px, 4, 2, 2, 255U, 255U, 255U);
    KC_CHECK((dst_px[2 * 4 + 2] >> 24) == 0xFFU);

    /* 9. M7 sorting across all 3 work modes + self-aliasing macro tx + pair keys + JSON guard */
    kc_m7_dpi_config_t dpi_s;
    memset(&dpi_s, 0, sizeof(dpi_s));
    dpi_s.stage_count = 3U;
    dpi_s.values[0] = 1600U; dpi_s.values[1] = 400U; dpi_s.values[2] = 800U;
    dpi_s.values_y[0] = 1600U; dpi_s.values_y[1] = 400U; dpi_s.values_y[2] = 800U;
    dpi_s.active_stage[0] = 0U; dpi_s.active_stage[1] = 1U; dpi_s.active_stage[2] = 2U;
    dpi_s.stage_y[0] = 0U; dpi_s.stage_y[1] = 1U; dpi_s.stage_y[2] = 2U;
    kc_m7_sort_dpi_stages(&dpi_s, 1U);
    KC_CHECK(dpi_s.values[0] == 400U && dpi_s.values[1] == 800U && dpi_s.values[2] == 1600U);
    KC_CHECK(dpi_s.active_stage[0] == 2U && dpi_s.active_stage[1] == 0U && dpi_s.active_stage[2] == 1U);
    KC_CHECK(dpi_s.stage_y[1] == 0U);

    kc_m7_macro_t mac;
    memset(&mac, 0, sizeof(mac));
    snprintf(mac.name, sizeof(mac.name), "Alias");
    mac.loop_count = 1U;
    mac.fixed_delay_ms = 25U;
    mac.event_count = 2U;
    mac.events[0] = (kc_m7_macro_event_t){KC_M7_MEV_DELAY, false, 10U};
    mac.events[1] = (kc_m7_macro_event_t){KC_M7_MEV_KEY, true, 0x04U};
    KC_CHECK(kc_m7_prepare_macro_for_tx(&mac, &mac));
    KC_CHECK(mac.event_count == 1U && mac.events[0].kind == KC_M7_MEV_KEY && mac.events[0].value == 0x04U);

    kc_m7_profile_snapshot_t snap_bad;
    const char *good_prof = "{\"base\":{\"profile_current\":0},\"keys\":[]}";
    KC_CHECK(!kc_m7_profile_from_json("{\"profile_current\":0} trailing", 30U, &snap_bad));
    (void)good_prof;

    uint8_t pk_req[64];
    KC_CHECK(kc_m7_build_pair_keys_set_req(pk_req, sizeof(pk_req), 0x05U, 3U) == 64U);

    /* 10. Aim JSON trailing garbage rejection & 8000 Hz swipe/flick trackers */
    kc_aim_persist_t ap_bad;
    KC_CHECK(!kc_aim_persist_from_json("{\"strength_pct\":60} extra", 25U, &ap_bad));

    kc_aim_swipe_tracker_t st_8k;
    kc_aim_swipe_tracker_reset(&st_8k);
    kc_aim_swipe_t sw_out;
    bool got_sw = false;
    for (int i = 0; i < 400; ++i) {
        if (kc_aim_swipe_tracker_feed(&st_8k, 2.0, 0.2, (double)i * 0.125, 300.0, &sw_out)) {
            got_sw = true;
        }
    }
    KC_CHECK(!got_sw);
    KC_CHECK(kc_aim_swipe_tracker_flush(&st_8k, 300.0, &sw_out));
    KC_CHECK(sw_out.dx > 750.0 && fabs(sw_out.angle_deg) < 10.0);

    kc_aim_flick_tracker_t ft_8k;
    kc_aim_flick_tracker_reset(&ft_8k, 0.0);
    double cx = 500.0, cy = 500.0, x = 500.0, y = 500.0;
    for (int i = 1; i <= 200; ++i) {
        double t = (double)i * 0.125; /* 25 ms burst @ 8000 Hz */
        double step = 1.6;
        x += step;
        kc_aim_flick_tracker_feed(&ft_8k, step, 0.0, x, y, cx, cy, 0.0, 300.0, t, 0.0);
    }
    /* Decelerate smoothly over 50 ms (400 packets @ 8000 Hz) -> must lock primary endpoint */
    for (int i = 201; i <= 600; ++i) {
        double t = (double)i * 0.125;
        double step = (i < 240) ? 0.1 : 0.01;
        x += step;
        kc_aim_flick_tracker_feed(&ft_8k, step, 0.0, x, y, cx, cy, 0.0, 300.0, t, 0.0);
    }
    KC_CHECK(ft_8k.primary_locked && ft_8k.primary_proj_px > 280.0);
}

static void test_v220_features(void) {
    /* 1. Telemetry parsing from 0xB4 0x06 status response */
    {
        uint8_t pkt[64] = {0};
        pkt[0] = KEYCHRON_REPORT_ID_RESP;
        pkt[1] = KEYCHRON_CMD_STATUS;
        uint8_t *r = pkt + 1;
        r[1] = 2U; /* profile 3 (0-based 2) */
        r[2] = (uint8_t)((1U << 4) | 0U); /* wm 0 (USB): poll stage 1 (500 Hz), dpi stage 0 */
        r[3] = (uint8_t)((3U << 4) | 2U); /* wm 1 (2.4G): poll stage 3 (2000 Hz), dpi stage 2 */
        r[5] = 0x90U; r[6] = 0x01U; /* stage 0 = 400 DPI */
        r[9] = 0x40U; r[10] = 0x06U; /* stage 2 = 1600 DPI */
        r[16] = 5U; /* dpi stages */
        r[44] = 1U; /* poll stage 1 = 500 Hz */
        r[46] = 3U; /* poll stage 3 = 2000 Hz */
        r[49] = 6U; /* poll stages */
        r[50] = 5U; /* profile count */

        kc_mouse_telemetry_t tm;
        KC_CHECK(kc_parse_status_telemetry(pkt, sizeof(pkt), 1U, &tm));
        KC_CHECK(tm.valid);
        KC_CHECK(tm.profile_current == 2U && tm.profile_count == 5U);
        KC_CHECK(tm.dpi_stage == 2U && tm.dpi_value == 1600U);
        KC_CHECK(tm.poll_stage == 3U && tm.polling_hz == 2000U);

        KC_CHECK(kc_parse_status_telemetry(pkt, sizeof(pkt), 0U, &tm));
        KC_CHECK(tm.valid && tm.dpi_stage == 0U && tm.dpi_value == 400U);
        KC_CHECK(tm.poll_stage == 1U && tm.polling_hz == 500U);

        /* Reject short packet, wrong report ID, invalid DPI (<50), invalid poll code (>=7) */
        KC_CHECK(!kc_parse_status_telemetry(pkt, 62U, 1U, &tm) && !tm.valid);
        pkt[0] = 0xB3U;
        KC_CHECK(!kc_parse_status_telemetry(pkt, sizeof(pkt), 1U, &tm) && !tm.valid);
        pkt[0] = KEYCHRON_REPORT_ID_RESP;
        r[9] = 20U; r[10] = 0U; /* 20 DPI < 50 */
        KC_CHECK(!kc_parse_status_telemetry(pkt, sizeof(pkt), 1U, &tm) && !tm.valid);
        r[9] = 0x40U; r[10] = 0x06U;
        r[46] = 9U; /* >= 7 */
        KC_CHECK(!kc_parse_status_telemetry(pkt, sizeof(pkt), 1U, &tm) && !tm.valid);
    }

    /* 2. All 9 verified Keychron PIDs + unknown NULL */
    {
        KC_CHECK(strcmp(kc_model_name_for_pid(0xD037U), "Keychron M3 Mini 4K") == 0);
        KC_CHECK(strcmp(kc_model_name_for_pid(0xD03CU), "Keychron M3 4K") == 0);
        KC_CHECK(strcmp(kc_model_name_for_pid(0xD040U), "Keychron M4 4K") == 0);
        KC_CHECK(strcmp(kc_model_name_for_pid(0xD041U), "Keychron M3 Mini 4K Metal") == 0);
        KC_CHECK(strcmp(kc_model_name_for_pid(0xD045U), "Keychron M2 4K") == 0);
        KC_CHECK(strcmp(kc_model_name_for_pid(0xD046U), "Keychron M6 4K") == 0);
        KC_CHECK(strcmp(kc_model_name_for_pid(0xD048U), "Keychron M5") == 0);
        KC_CHECK(strcmp(kc_model_name_for_pid(0xD049U), "Keychron M6 8K") == 0);
        KC_CHECK(strcmp(kc_model_name_for_pid(0xD056U), "Keychron M7 8K") == 0);
        KC_CHECK(kc_model_name_for_pid(0xFFFFU) == NULL);
    }

    /* 3. Sensor angle packet builder, clamping & lod_level_support byte */
    {
        uint8_t req[64];
        KC_CHECK(kc_m7_build_angle_set_req(req, sizeof(req), true, (int8_t)-12, true) == 64U);
        KC_CHECK(req[0] == KEYCHRON_REPORT_ID_INFO && req[1] == KC_M7_CMD_SENSOR);
        KC_CHECK(req[10] == 2U); /* r[9] = 2 */
        KC_CHECK(req[11] == (uint8_t)(int8_t)-12); /* r[10] = 0xF4 */
        KC_CHECK(req[12] == 255U); /* r[11] = 255 when lod_level_support */

        KC_CHECK(kc_m7_build_angle_set_req(req, sizeof(req), false, (int8_t)-99, false) == 64U);
        KC_CHECK(req[10] == 0U);
        KC_CHECK(req[11] == (uint8_t)(int8_t)-90);
        KC_CHECK(req[12] == 0U);

        KC_CHECK(kc_m7_build_angle_set_req(req, sizeof(req), true, (int8_t)99, false) == 64U);
        KC_CHECK(req[11] == (uint8_t)(int8_t)90);
    }

    /* 4. Sustain-scroll bindings, scroll_sustain_support, & sensor_angle JSON */
    {
        kc_m7_device_info_t info;
        memset(&info, 0, sizeof(info));
        info.version = 6U;
        info.feature_flags[1] = 0x80U | (1U << 2); /* scroll_sustain_support + angle_support */
        kc_m7_features_t feat;
        kc_m7_resolve_features(&info, NULL, &feat);
        KC_CHECK(feat.scroll_sustain_support && feat.angle_support);

        char btxt[64];
        kc_m7_key_binding_t kb;
        memset(&kb, 0, sizeof(kb));
        kb.button_index = 1U;
        kb.fun_type = KC_M7_FUN_MOUSE;
        kb.mouse_code = KC_M7_MOUSE_SCROLL_LEFT_SUSTAIN;
        kc_m7_format_binding(&kb, btxt, sizeof(btxt));
        KC_CHECK(strcmp(btxt, "Scroll Left (Hold)") == 0);
        kb.mouse_code = KC_M7_MOUSE_SCROLL_RIGHT_SUSTAIN;
        kc_m7_format_binding(&kb, btxt, sizeof(btxt));
        KC_CHECK(strcmp(btxt, "Scroll Right (Hold)") == 0);

        kc_m7_profile_snapshot_t snap, snap2;
        kc_m7_profile_snapshot_init(&snap);
        snap.base.sensor.angle = (int8_t)-7;
        char pjson[16384];
        size_t plen = 0U;
        KC_CHECK(kc_m7_profile_to_json(&snap, pjson, sizeof(pjson), &plen));
        KC_CHECK(strstr(pjson, "\"sensor_angle\":-7") != NULL);
        KC_CHECK(kc_m7_profile_from_json(pjson, plen, &snap2));
        KC_CHECK(snap2.base.sensor.angle == (int8_t)-7);

        const char *neg_clamp = "{\"format\":\"keychron-m7-8k-profile\",\"sensor_angle\":-99}";
        KC_CHECK(kc_m7_profile_from_json(neg_clamp, strlen(neg_clamp), &snap2));
        KC_CHECK(snap2.base.sensor.angle == (int8_t)-90);
        const char *pos_clamp = "{\"format\":\"keychron-m7-8k-profile\",\"sensor_angle\":99}";
        KC_CHECK(kc_m7_profile_from_json(pos_clamp, strlen(pos_clamp), &snap2));
        KC_CHECK(snap2.base.sensor.angle == (int8_t)90);

        /* The whole range of the Sensor page survives a profile file. */
        for (int angle = -90; angle <= 90; angle += 15) {
            snap.base.sensor.angle = (int8_t)angle;
            KC_CHECK(kc_m7_profile_to_json(&snap, pjson, sizeof(pjson), &plen));
            KC_CHECK(kc_m7_profile_from_json(pjson, plen, &snap2) && snap2.base.sensor.angle == (int8_t)angle);
        }
    }

    /* 5. Assist (Auto-Switch) normalization, ignore-list, matching & library JSON */
    {
        char norm[KC_M7_APP_EXE_CAP];
        kc_m7_assist_normalize_exe("  C:\\Games\\CS2\\CS2.EXE  ", norm, sizeof(norm));
        KC_CHECK(strcmp(norm, "cs2.exe") == 0);
        kc_m7_assist_normalize_exe("/opt/bin/Valorant-Win64.Exe\r\n", norm, sizeof(norm));
        KC_CHECK(strcmp(norm, "valorant-win64.exe") == 0);

        KC_CHECK(kc_m7_assist_is_ignored_exe("keychron-mouse-gui.exe"));
        KC_CHECK(kc_m7_assist_is_ignored_exe("SearchHost.exe"));
        KC_CHECK(!kc_m7_assist_is_ignored_exe("cs2.exe"));

        /* Nothing asked for yet, or nothing known about the mouse */
        KC_CHECK(kc_m7_assist_needs_switch(-1, -1, 2U, false) && !kc_m7_assist_needs_switch(2, -1, 2U, false));
        KC_CHECK(kc_m7_assist_needs_switch(1, -1, 2U, false) && !kc_m7_assist_needs_switch(-1, 2, 2U, false));
        KC_CHECK(!kc_m7_assist_needs_switch(2, 2, 2U, false) && kc_m7_assist_needs_switch(-1, 0, 2U, false));
        /* The profile button was used after the last switch */
        KC_CHECK(kc_m7_assist_needs_switch(2, 0, 2U, false));
        /* The reading can be older than the last switch */
        KC_CHECK(!kc_m7_assist_needs_switch(2, 0, 2U, true) && kc_m7_assist_needs_switch(2, 1, 1U, true));
        KC_CHECK(kc_m7_assist_needs_switch(2, 1, 1U, false));

        kc_m7_assist_config_t ast;
        memset(&ast, 0, sizeof(ast));
        ast.enabled = false;
        ast.default_profile = 0U;
        ast.restore_default = true;
        ast.rule_count = 2U;
        snprintf(ast.rules[0].exe_name, sizeof(ast.rules[0].exe_name), "cs2.exe");
        ast.rules[0].profile_index = 2U;
        ast.rules[0].enabled = true;
        snprintf(ast.rules[1].exe_name, sizeof(ast.rules[1].exe_name), "blender.exe");
        ast.rules[1].profile_index = 3U;
        ast.rules[1].enabled = false;

        uint8_t target = 99U;
        KC_CHECK(!kc_m7_assist_match_exe(&ast, "cs2.exe", &target)); /* disabled master */
        ast.enabled = true;
        KC_CHECK(kc_m7_assist_match_exe(&ast, "CS2.EXE", &target) && target == 2U);
        KC_CHECK(kc_m7_assist_match_exe(&ast, "blender.exe", &target) && target == 0U); /* paused -> default */
        KC_CHECK(kc_m7_assist_match_exe(&ast, "notepad.exe", &target) && target == 0U);
        ast.restore_default = false;
        KC_CHECK(!kc_m7_assist_match_exe(&ast, "notepad.exe", &target));
        KC_CHECK(kc_m7_assist_match_exe(&ast, "cs2.exe", &target) && target == 2U);

        /* Order decides between two rules for one app, and the list can name the winner. */
        snprintf(ast.rules[2].exe_name, sizeof(ast.rules[2].exe_name), "CS2.exe");
        ast.rules[2].profile_index = 4U;
        ast.rules[2].enabled = true;
        ast.rule_count = 3U;
        KC_CHECK(kc_m7_assist_match_exe(&ast, "cs2.exe", &target) && target == 2U);
        KC_CHECK(kc_m7_assist_covered_by(&ast, 0) == -1 && kc_m7_assist_covered_by(&ast, 1) == -1);
        KC_CHECK(kc_m7_assist_covered_by(&ast, 2) == 0 && kc_m7_assist_covered_by(&ast, 3) == -1);
        ast.rules[0].enabled = false; /* a paused rule does not win */
        KC_CHECK(kc_m7_assist_covered_by(&ast, 2) == -1);
        KC_CHECK(kc_m7_assist_match_exe(&ast, "cs2.exe", &target) && target == 4U);
        ast.rules[0].enabled = true;
        ast.rule_count = 2U;

        kc_m7_macro_library_t *lib = (kc_m7_macro_library_t *)calloc(1U, sizeof(kc_m7_macro_library_t));
        kc_m7_macro_library_t *lib2 = (kc_m7_macro_library_t *)calloc(1U, sizeof(kc_m7_macro_library_t));
        KC_CHECK(lib != NULL && lib2 != NULL);
        kc_m7_macro_library_init(lib);
        ast.restore_default = true;
        lib->assist = ast;
        char *ljson = (char *)malloc(65536U);
        KC_CHECK(ljson != NULL);
        size_t llen = 0U;
        KC_CHECK(kc_m7_library_to_json(lib, ljson, 65536U, &llen));
        KC_CHECK(strstr(ljson, "\"assist\"") != NULL);
        KC_CHECK(kc_m7_library_from_json(ljson, llen, lib2));
        KC_CHECK(lib2->assist.enabled && lib2->assist.restore_default && lib2->assist.rule_count == 2U);
        KC_CHECK(strcmp(lib2->assist.rules[0].exe_name, "cs2.exe") == 0 &&
                 lib2->assist.rules[0].profile_index == 2U && lib2->assist.rules[0].enabled);
        KC_CHECK(strcmp(lib2->assist.rules[1].exe_name, "blender.exe") == 0 &&
                 lib2->assist.rules[1].profile_index == 3U && !lib2->assist.rules[1].enabled);

        const char *old_lib = "{\"format\":\"keychron-m7-8k-library\",\"left_click_lock\":1,\"profile_names\":[\"Main\"],\"macros\":[]}";
        KC_CHECK(kc_m7_library_from_json(old_lib, strlen(old_lib), lib2));
        KC_CHECK(lib2->left_click_lock && !lib2->assist.enabled && lib2->assist.rule_count == 0U);
        free(ljson);
        free(lib);
        free(lib2);
    }

    /* 6. 8,000 Hz Live Polling & Switch Bounce meter */
    {
        kc_hz_meter_t hm;
        kc_hz_meter_init(&hm, 0.0);
        double t = 0.0;
        for (int tick = 1; tick <= 4; ++tick) {
            for (int i = 0; i < 400; ++i) {
                t += 0.125; /* 8000 Hz spacing for 50 ms = 400 events */
                kc_hz_meter_record_move(&hm, t);
            }
            kc_hz_meter_tick(&hm, t);
        }
        KC_CHECK(hm.total_moves == 1600ULL);
        KC_CHECK(hm.current_hz > 7900.0 && hm.current_hz < 8100.0);
        KC_CHECK(hm.peak_hz > 7900.0 && hm.peak_hz < 8100.0);
        KC_CHECK(kc_hz_meter_jitter_ms(&hm) < 0.01);

        /* Gap >= 20 ms must be excluded from dt/jitter stats */
        kc_hz_meter_record_move(&hm, t + 45.0);
        KC_CHECK(hm.max_dt_ms < 1.0);

        /* Switch bounce detector (< 30 ms flagged, >= 30 ms clean) */
        kc_hz_meter_record_click(&hm, 0U, 100.0);
        kc_hz_meter_record_click(&hm, 0U, 180.0); /* 80 ms clean */
        KC_CHECK(hm.click_count[0] == 2U && hm.bounce_count[0] == 0U);
        kc_hz_meter_record_click(&hm, 0U, 192.0); /* 12 ms bounce */
        KC_CHECK(hm.click_count[0] == 3U && hm.bounce_count[0] == 1U);
        KC_CHECK(fabs(hm.min_click_dt_ms[0] - 12.0) < 0.01);
    }
}

static void test_v230_features(void) {
    /* 1. Protocol enumeration & PID guessing */
    KC_CHECK(strcmp(kc_proto_name(KC_PROTO_8K), "8k") == 0);
    KC_CHECK(strcmp(kc_proto_name(KC_PROTO_KC_LITE), "kc_lite") == 0);
    KC_CHECK(strcmp(kc_proto_name(KC_PROTO_8K_NORDIC), "8k_nordic") == 0);
    KC_CHECK(strcmp(kc_proto_name(KC_PROTO_4K), "4k") == 0);
    KC_CHECK(kc_guess_proto_for_pid(0xD056U, 0xFFC1U) == KC_PROTO_8K);
    KC_CHECK(kc_guess_proto_for_pid(0xD037U, 0xFFC1U) == KC_PROTO_4K);
    KC_CHECK(kc_guess_proto_for_pid(0xD046U, 0xFFC1U) == KC_PROTO_4K);

    /* 2. Monitor push notification parser (8k, kc_lite, 4k, 8k_nordic) */
    {
        uint8_t p8k[64];
        memset(p8k, 0, sizeof(p8k));
        p8k[0] = KEYCHRON_REPORT_ID_RESP;
        p8k[1] = 226U;
        p8k[4] = 1U;
        p8k[5] = 78U;
        p8k[6] = 2U;
        p8k[7] = 4U;
        p8k[8] = 5U;
        kc_monitor_event_t ev;
        KC_CHECK(kc_parse_monitor_packet(p8k, sizeof(p8k), KC_PROTO_8K, &ev));
        KC_CHECK(ev.has_base && ev.has_power && ev.charging && ev.battery_pct == 78U);
        KC_CHECK(ev.dpi_stage == 2U && ev.poll_stage == 4U && ev.dpi_stage_count == 5U);

        uint8_t prof_ev[8] = {KEYCHRON_REPORT_ID_RESP, 229U, 3U, 0U};
        KC_CHECK(kc_parse_monitor_packet(prof_ev, sizeof(prof_ev), KC_PROTO_8K, &ev));
        KC_CHECK(ev.has_profile && ev.profile_current == 3U);

        uint8_t plite[64];
        memset(plite, 0, sizeof(plite));
        plite[0] = KEYCHRON_REPORT_ID_RESP;
        plite[1] = 231U;
        plite[2] = 2U;
        plite[5] = 0U;
        plite[6] = 64U;
        plite[7] = 1U;
        plite[8] = 2U;
        KC_CHECK(kc_parse_monitor_packet(plite, sizeof(plite), KC_PROTO_KC_LITE, &ev));
        KC_CHECK(ev.has_base && ev.has_power && !ev.charging && ev.battery_pct == 64U && ev.dpi_stage == 1U);

        uint8_t p4k[64];
        memset(p4k, 0, sizeof(p4k));
        p4k[0] = 65U;
        p4k[2] = 140U;
        p4k[3] = 1U;
        p4k[5] = 0U;
        p4k[6] = 55U;
        p4k[8] = 3U;
        p4k[9] = 4U;
        KC_CHECK(kc_parse_monitor_packet(p4k, sizeof(p4k), KC_PROTO_4K, &ev));
        KC_CHECK(ev.has_base && ev.has_power && ev.battery_pct == 55U &&
                 ev.dpi_stage == 3U && ev.poll_stage == 3U);

        uint8_t pnord[65];
        memset(pnord, 0, sizeof(pnord));
        pnord[0] = 0U; /* Report ID prefix stripped cleanly */
        pnord[1] = 65U;
        pnord[3] = 140U;
        pnord[4] = 1U;
        pnord[11] = 1U;
        pnord[12] = 91U;
        pnord[13] = 2U;
        pnord[14] = 4U;
        pnord[28] = 3U;
        KC_CHECK(kc_parse_monitor_packet(pnord, sizeof(pnord), KC_PROTO_8K_NORDIC, &ev));
        KC_CHECK(ev.has_base && ev.has_profile && ev.has_power && ev.charging &&
                 ev.battery_pct == 91U && ev.profile_current == 2U &&
                 ev.dpi_stage == 4U && ev.poll_stage == 3U);

        /* Regular polled 0xB4 0x06 status must NOT fire monitor event */
        uint8_t poll6[64];
        memset(poll6, 0, sizeof(poll6));
        poll6[0] = KEYCHRON_REPORT_ID_RESP;
        poll6[1] = KEYCHRON_CMD_STATUS;
        KC_CHECK(!kc_parse_monitor_packet(poll6, sizeof(poll6), KC_PROTO_8K, &ev));
    }

    /* 3. Battery history CSV ring, deduplication, and endurance math */
    {
        kc_batt_sample_t ring[4];
        size_t cnt = 0U;
        kc_batt_sample_t s1 = {1700000000ULL, 90U, false, 4000U, false, 1U};
        kc_batt_sample_t s_dup = {1700000060ULL, 90U, false, 4000U, false, 1U}; /* <5m, unchanged -> skip */
        kc_batt_sample_t s2 = {1700003600ULL, 86U, false, 4000U, false, 1U}; /* 1h -> 4%/h */
        kc_batt_sample_t s3 = {1700007200ULL, 82U, false, 1000U, false, 1U}; /* 4%/h, rate changed to 1k */
        KC_CHECK(kc_batt_history_should_record(NULL, &s1));
        KC_CHECK(!kc_batt_history_should_record(&s1, &s_dup));
        KC_CHECK(kc_batt_history_should_record(&s1, &s2));
        cnt = kc_batt_history_append(ring, cnt, 4U, &s1);
        cnt = kc_batt_history_append(ring, cnt, 4U, &s2);
        cnt = kc_batt_history_append(ring, cnt, 4U, &s3);
        KC_CHECK(cnt == 3U);

        char csv[1024];
        size_t csv_len = 0U;
        KC_CHECK(kc_batt_history_format_csv(ring, cnt, csv, sizeof(csv), &csv_len));
        kc_batt_sample_t parsed[8];
        size_t pn = kc_batt_history_parse_csv(csv, csv_len, parsed, 8U);
        KC_CHECK(pn == 3U && parsed[1].pct == 86U && parsed[1].polling_hz == 4000U);

        kc_batt_endurance_t end;
        kc_batt_history_analyze(parsed, pn, 84U, &end);
        KC_CHECK(end.sample_count == 3U && end.has_overall_rate);
        KC_CHECK(end.buckets[2].measured && fabs(end.buckets[2].drain_pct_per_hr - 4.0) < 0.05);
        KC_CHECK(fabs(end.buckets[2].full_hours - 25.0) < 0.5);
        /* 8000 Hz bucket should inherit scaled non-zero fallback estimate from measured 4000 Hz */
        KC_CHECK(!end.buckets[3].measured && end.buckets[3].full_hours > 0.0);

        /* The 20K FPS group covers every polling rate, so its label must not name one. */
        kc_batt_sample_t scan[2] = {{1700000000ULL, 90U, false, 1000U, true, 1U},
                                    {1700003600ULL, 85U, false, 1000U, true, 1U}};
        kc_batt_endurance_t fps;
        kc_batt_history_analyze(scan, 2U, 85U, &fps);
        KC_CHECK(fps.buckets[4].measured && !fps.buckets[0].measured && !fps.buckets[3].measured);
        KC_CHECK(strcmp(fps.buckets[4].label, "With 20K FPS") == 0);

        /* Ring wrap when cap is full */
        kc_batt_sample_t s4 = {1700010800ULL, 82U, false, 1000U, false, 1U};
        kc_batt_sample_t s5 = {1700014400ULL, 80U, false, 1000U, false, 1U};
        cnt = kc_batt_history_append(ring, cnt, 4U, &s4);
        cnt = kc_batt_history_append(ring, cnt, 4U, &s5);
        KC_CHECK(cnt == 4U && ring[0].unix_sec == s2.unix_sec && ring[3].pct == 80U);

        /* Stepping through the polling rates keeps one reading, with the rate that is in use at the end. */
        static const uint16_t steps[] = {4000U, 8000U, 125U, 500U, 1000U, 2000U};
        kc_batt_sample_t few[4] = {{1700000000ULL, 60U, false, 2000U, false, 1U}};
        size_t kept = 1U;
        for (size_t i = 0U; i < sizeof(steps) / sizeof(steps[0]); ++i) {
            kc_batt_sample_t next = {1700000600ULL + i, 60U, false, steps[i], i == 5U, 1U};
            KC_CHECK(kc_batt_history_should_record(&few[kept - 1U], &next));
            kept = kc_batt_history_append(few, kept, 4U, &next);
        }
        KC_CHECK(kept == 2U && few[0].polling_hz == 2000U && !few[0].fps20k);
        KC_CHECK(few[1].unix_sec == 1700000600ULL && few[1].polling_hz == 2000U && few[1].fps20k);
        /* The level, the charger, the connection, the time limit and a clock set back each start a new reading. */
        const kc_batt_sample_t base = {1700000000ULL, 60U, false, 2000U, false, 1U};
        kc_batt_sample_t other[5] = {base, base, base, base, base};
        other[0].pct = 59U;
        other[1].charging = true;
        other[2].link = 0U;
        other[3].unix_sec += KC_BATT_HIST_MERGE_S;
        other[4].unix_sec -= 1ULL;
        for (size_t i = 0U; i < 5U; ++i) {
            kc_batt_sample_t pair[2] = {base};
            other[i].polling_hz = 4000U;
            KC_CHECK(kc_batt_history_append(pair, 1U, 2U, &other[i]) == 2U && pair[0].polling_hz == 2000U);
        }
        /* The same applies to a file written by an older version, and a full list does not lose its oldest reading. */
        static const char old_csv[] = "unix_sec,pct,charging,polling_hz,fps20k,link\n"
                                      "1700000000,62,0,2000,0,1\n1700001000,61,0,2000,0,1\n1700002000,60,0,2000,0,1\n"
                                      "1700002001,60,0,4000,0,1\n1700002002,60,0,8000,0,1\n1700002003,60,0,125,0,1\n"
                                      "253402300800,60,0,125,0,1\n";
        kc_batt_sample_t old_rows[3];
        KC_CHECK(kc_batt_history_parse_csv(old_csv, sizeof(old_csv) - 1U, old_rows, 3U) == 3U);
        KC_CHECK(old_rows[0].pct == 62U && old_rows[2].unix_sec == 1700002000ULL && old_rows[2].polling_hz == 125U);

        /* The longest possible line fits the size that the file limit is based on. */
        kc_batt_sample_t wide = {UINT64_MAX, 100U, true, 65535U, true, 255U};
        KC_CHECK(kc_batt_history_format_csv(&wide, 1U, csv, sizeof(csv), &csv_len));
        KC_CHECK(csv_len - strlen("unix_sec,pct,charging,polling_hz,fps20k,link\n") <= KC_BATT_HIST_ROW_MAX);

        /* Time labels */
        KC_CHECK(kc_batt_history_tick_step(3600ULL, 8U) == 600ULL);
        KC_CHECK(kc_batt_history_tick_step(86400ULL, 8U) == 10800ULL);
        KC_CHECK(kc_batt_history_tick_step(7ULL * 86400ULL, 8U) == 86400ULL);
        KC_CHECK(kc_batt_history_tick_step(30ULL * 86400ULL, 8U) == 4ULL * 86400ULL);
        KC_CHECK(kc_batt_history_tick_step(90ULL * 86400ULL, 8U) == 14ULL * 86400ULL);
        KC_CHECK(kc_batt_history_tick_step(183ULL * 86400ULL, 8U) == 28ULL * 86400ULL);
        KC_CHECK(kc_batt_history_tick_step(0ULL, 0U) == 300ULL);
        const uint64_t ages = 253402300799ULL;
        KC_CHECK(ages / kc_batt_history_tick_step(ages, 8U) <= 8ULL);
    }

    /* 4. Named Pipe IPC command parser */
    {
        kc_ipc_cmd_t cmd;
        KC_CHECK(kc_ipc_parse_command("status\r\n", &cmd) && cmd.kind == KC_IPC_STATUS);
        KC_CHECK(kc_ipc_parse_command("refresh", &cmd) && cmd.kind == KC_IPC_REFRESH);
        KC_CHECK(kc_ipc_parse_command("profile 3", &cmd) && cmd.kind == KC_IPC_PROFILE && cmd.int_arg == 3);
        KC_CHECK(kc_ipc_parse_command("dpi 1600", &cmd) && cmd.kind == KC_IPC_DPI && cmd.int_arg == 1600);
        KC_CHECK(kc_ipc_parse_command("dpi_stage 2", &cmd) && cmd.kind == KC_IPC_DPI_STAGE && cmd.int_arg == 2);
        KC_CHECK(kc_ipc_parse_command("rate 4000", &cmd) && cmd.kind == KC_IPC_RATE && cmd.int_arg == 4000);
        KC_CHECK(kc_ipc_parse_command("assist on", &cmd) && cmd.kind == KC_IPC_ASSIST && cmd.int_arg == 1);
        KC_CHECK(kc_ipc_parse_command("assist toggle", &cmd) && cmd.kind == KC_IPC_ASSIST && cmd.int_arg == 2);
        KC_CHECK(kc_ipc_parse_command("osd Profile 2|1600 DPI", &cmd) &&
                 cmd.kind == KC_IPC_OSD &&
                 strcmp(cmd.text1, "Profile 2") == 0 &&
                 strcmp(cmd.text2, "1600 DPI") == 0);
        KC_CHECK(!kc_ipc_parse_command("profile 9", &cmd));
        KC_CHECK(!kc_ipc_parse_command("dpi 25", &cmd));
        KC_CHECK(!kc_ipc_parse_command("rate 333", &cmd));
        KC_CHECK(!kc_ipc_parse_command("unknown_cmd", &cmd));
    }

    /* 5. Multi-protocol 4K / 8K Nordic / KC Lite packet roundtrips & checksums */
    {
        uint8_t pkt[64];
        KC_CHECK(kc_n4k_build_fw_req(pkt, 1U) == 64U);
        KC_CHECK((pkt[0] & 0x40U) != 0U && kc_n4k_verify_checksum(pkt));
        uint8_t bad_pkt[64];
        memcpy(bad_pkt, pkt, 64U);
        bad_pkt[10] ^= 0x01U;
        KC_CHECK(!kc_n4k_verify_checksum(bad_pkt));

        pkt[0] = 64U; pkt[3] = 0U; pkt[9] = 1U; pkt[8] = 0x62U;
        kc_n4k_finalize_pkt(pkt, 1U);
        char fw[24];
        KC_CHECK(kc_n4k_parse_fw_resp(pkt, fw, sizeof(fw)) && strcmp(fw, "1.6.2") == 0);

        kc_m7_base_config_t cfg, parsed_cfg;
        memset(&cfg, 0, sizeof(cfg));
        memset(&parsed_cfg, 0, sizeof(parsed_cfg));
        cfg.dpi.stage_count = 3U;
        cfg.dpi.active_stage[1] = 1U;
        cfg.dpi.values[0] = 800U;
        cfg.dpi.values[1] = 1600U;
        cfg.dpi.values[2] = 3200U;
        cfg.polling.stage_count = 5U;
        cfg.polling.active_stage[0] = 3U;
        cfg.sensor.lod = KC_M7_LOD_2_0_MM;
        cfg.sensor.motion_sync = true;
        cfg.sensor.ripple = true;
        cfg.sensor.angle = -5;
        cfg.debounce_ms = 4U;
        cfg.sleep_minutes = 15U;

        KC_CHECK(kc_4k_build_base_set_req(pkt, 1U, &cfg) == 64U);
        pkt[3] = 1U;
        kc_n4k_finalize_pkt(pkt, 1U);
        KC_CHECK(kc_4k_parse_base_resp(pkt, &parsed_cfg));
        KC_CHECK(parsed_cfg.dpi.stage_count == 3U && parsed_cfg.dpi.values[1] == 1600U);
        KC_CHECK(parsed_cfg.sensor.motion_sync && parsed_cfg.sensor.lod == KC_M7_LOD_2_0_MM);
        KC_CHECK(parsed_cfg.sleep_minutes == 15U && parsed_cfg.debounce_ms == 4U);

        uint8_t s_pkt[64];
        KC_CHECK(kc_nordic_build_sensor_set_req(s_pkt, 1U, &cfg) == 64U);
        /* Transform sensor-set layout into sensor-get response layout (cmd=4, b3=1, +4) */
        uint8_t g_pkt[64];
        memset(g_pkt, 0, sizeof(g_pkt));
        g_pkt[0] = 4U; g_pkt[3] = 1U;
        memcpy(g_pkt + 4, s_pkt + 4, 28U);
        kc_n4k_finalize_pkt(g_pkt, 1U);
        kc_m7_base_config_t n_cfg;
        memset(&n_cfg, 0, sizeof(n_cfg));
        KC_CHECK(kc_nordic_parse_sensor_resp(g_pkt, &n_cfg));
        KC_CHECK(n_cfg.sensor.motion_sync && n_cfg.sensor.angle == -5 && n_cfg.dpi.values[2] == 3200U);

        /* kc_lite adapter maps 0xB5 -> 0xB3 */
        uint8_t lite[64];
        lite[0] = KEYCHRON_REPORT_ID_INFO;
        lite[1] = KC_M7_CMD_SLEEP;
        kc_m7_adapt_req_for_proto(lite, sizeof(lite), KC_PROTO_KC_LITE);
        KC_CHECK(lite[0] == KEYCHRON_REPORT_ID_CMD);
    }

    /* 6. Profile metadata + standalone macro pack JSON roundtrips */
    {
        kc_m7_profile_snapshot_t ps, ps2;
        kc_m7_profile_snapshot_init(&ps);
        snprintf(ps.meta_name, sizeof(ps.meta_name), "Pro FPS Low-Sens");
        snprintf(ps.meta_author, sizeof(ps.meta_author), "Elnur");
        snprintf(ps.meta_desc, sizeof(ps.meta_desc), "1600 DPI 4KHz tactical setup");
        snprintf(ps.meta_tags, sizeof(ps.meta_tags), "fps,valorant,4k");
        char json[16384];
        size_t jlen = 0U;
        KC_CHECK(kc_m7_profile_to_json(&ps, json, sizeof(json), &jlen));
        KC_CHECK(kc_m7_profile_from_json(json, jlen, &ps2));
        KC_CHECK(strcmp(ps2.meta_name, "Pro FPS Low-Sens") == 0);
        KC_CHECK(strcmp(ps2.meta_author, "Elnur") == 0);
        KC_CHECK(strcmp(ps2.meta_tags, "fps,valorant,4k") == 0);

        kc_m7_macro_pack_t pk, pk2;
        kc_m7_macro_pack_init(&pk);
        snprintf(pk.name, sizeof(pk.name), "MMO Utility Pack");
        snprintf(pk.author, sizeof(pk.author), "Community");
        snprintf(pk.description, sizeof(pk.description), "Quick pings");
        pk.count = 1U;
        snprintf(pk.macros[0].name, sizeof(pk.macros[0].name), "Ping");
        pk.macros[0].event_count = 2U;
        pk.macros[0].events[0] = (kc_m7_macro_event_t){KC_M7_MEV_KEY, true, 0x04U};
        pk.macros[0].events[1] = (kc_m7_macro_event_t){KC_M7_MEV_KEY, false, 0x04U};
        KC_CHECK(kc_m7_macro_pack_to_json(&pk, json, sizeof(json), &jlen));
        KC_CHECK(kc_m7_macro_pack_from_json(json, jlen, &pk2));
        KC_CHECK(pk2.count == 1U && strcmp(pk2.name, "MMO Utility Pack") == 0);
        KC_CHECK(strcmp(pk2.macros[0].name, "Ping") == 0 && pk2.macros[0].event_count == 2U);
    }
}

static void test_led_colors_and_osd_ipc(void) {
    /* 1. Official Keychron M7 8K DPI stage LED table (stages 0..4 + fallback) */
    static const uint32_t k_exp_dpi_rgb[5] = {
        0xFFFFFFU, 0x11C468U, 0x0D99FFU, 0xFFD12EU, 0xF54242U
    };
    static const char *k_exp_dpi_names[5] = {
        "White", "Green", "Blue", "Yellow", "Red"
    };
    for (uint8_t s = 0U; s < 5U; ++s) {
        kc_m7_led_info_t led;
        kc_m7_dpi_stage_led(s, &led);
        KC_CHECK(led.count == 1U);
        KC_CHECK(led.rgb[0] == k_exp_dpi_rgb[s]);
        KC_CHECK(strcmp(led.name, k_exp_dpi_names[s]) == 0);
        KC_CHECK(strcmp(led.short_name, k_exp_dpi_names[s]) == 0);
    }
    {
        kc_m7_led_info_t fb;
        kc_m7_dpi_stage_led(9U, &fb);
        KC_CHECK(fb.count == 1U && fb.rgb[0] == 0xFFA500U && strcmp(fb.name, "Orange") == 0);
    }

    /* 2. Official Keychron M7 8K Polling Rate multi-LED table */
    {
        kc_m7_led_info_t led;
        kc_m7_polling_led_for_hz(125U, &led);
        KC_CHECK(led.count == 1U && led.rgb[0] == 0xFFFFFFU && strcmp(led.name, "White") == 0);

        kc_m7_polling_led_for_hz(250U, &led);
        KC_CHECK(led.count == 1U && led.rgb[0] == 0x72B4E4U && strcmp(led.name, "Cyan") == 0);

        kc_m7_polling_led_for_hz(500U, &led);
        KC_CHECK(led.count == 1U && led.rgb[0] == 0x0060FFU && strcmp(led.name, "Blue") == 0);

        kc_m7_polling_led_for_hz(1000U, &led);
        KC_CHECK(led.count == 1U && led.rgb[0] == 0xFF0000U && strcmp(led.name, "Red") == 0);

        kc_m7_polling_led_for_hz(2000U, &led);
        KC_CHECK(led.count == 2U && led.rgb[0] == 0xFFFFFFU && led.rgb[1] == 0x0060FFU &&
                 strcmp(led.name, "White + Blue") == 0 && strcmp(led.short_name, "W+B") == 0);

        kc_m7_polling_led_for_hz(4000U, &led);
        KC_CHECK(led.count == 2U && led.rgb[0] == 0xFFFFFFU && led.rgb[1] == 0xFF0000U &&
                 strcmp(led.name, "White + Red") == 0 && strcmp(led.short_name, "W+R") == 0);

        kc_m7_polling_led_for_hz(8000U, &led);
        KC_CHECK(led.count == 3U && led.rgb[0] == 0xFFFFFFU &&
                 led.rgb[1] == 0x0060FFU && led.rgb[2] == 0xFF0000U &&
                 strcmp(led.name, "White + Blue + Red") == 0 &&
                 strcmp(led.short_name, "W+B+R") == 0);

        kc_m7_polling_led_for_hz(999U, &led);
        KC_CHECK(led.count == 1U && led.rgb[0] == 0xFFFFFFU && strcmp(led.name, "White") == 0);
    }

    /* 3. Named Pipe IPC OSD optional multi-LED hex parsing + backward compatibility */
    {
        kc_ipc_cmd_t cmd;
        KC_CHECK(kc_ipc_parse_command("osd DPI Stage 3|LED: Blue|#0d99ff", &cmd));
        KC_CHECK(cmd.kind == KC_IPC_OSD);
        KC_CHECK(strcmp(cmd.text1, "DPI Stage 3") == 0);
        KC_CHECK(strcmp(cmd.text2, "LED: Blue") == 0);
        KC_CHECK(cmd.led_count == 1U && cmd.led_rgb[0] == 0x0D99FFU);

        KC_CHECK(kc_ipc_parse_command(
            "osd Polling Rate 8000 Hz|LED: White + Blue + Red|#FFFFFF,#0060FF,#FF0000", &cmd));
        KC_CHECK(cmd.kind == KC_IPC_OSD);
        KC_CHECK(strcmp(cmd.text1, "Polling Rate 8000 Hz") == 0);
        KC_CHECK(strcmp(cmd.text2, "LED: White + Blue + Red") == 0);
        KC_CHECK(cmd.led_count == 3U &&
                 cmd.led_rgb[0] == 0xFFFFFFU &&
                 cmd.led_rgb[1] == 0x0060FFU &&
                 cmd.led_rgb[2] == 0xFF0000U);

        KC_CHECK(kc_ipc_parse_command("osd Title|Sub|not-hex", &cmd));
        KC_CHECK(cmd.kind == KC_IPC_OSD);
        KC_CHECK(cmd.led_count == 0U);
        KC_CHECK(strcmp(cmd.text2, "Sub|not-hex") == 0);
    }
}

static void test_v240_launcher_parity(void) {
    /* 1. Expanded Keychron PID lookup */
    KC_CHECK(strcmp(kc_model_name_for_pid(0xD050U), "Keychron M3 8K") == 0);
    KC_CHECK(strcmp(kc_model_name_for_pid(0xD053U), "Keychron M4 8K") == 0);
    KC_CHECK(strcmp(kc_model_name_for_pid(0xD054U), "Keychron M1 8K") == 0);
    KC_CHECK(strcmp(kc_model_name_for_pid(0xD064U), "Keychron M6") == 0);
    KC_CHECK(strcmp(kc_model_name_for_pid(0xD067U), "Keychron M6 SE") == 0);
    KC_CHECK(strcmp(kc_model_name_for_pid(0xD068U), "Keychron M5") == 0);
    KC_CHECK(strcmp(kc_model_name_for_pid(0xD069U), "Keychron M7") == 0);
    KC_CHECK(strcmp(kc_model_name_for_pid(0xD06AU), "Keychron Nape") == 0);

    /* 2. featureFlags[1..4] decoding */
    {
        kc_m7_device_info_t di;
        kc_m7_base_config_t bc;
        kc_m7_features_t feat;
        memset(&di, 0, sizeof(di));
        memset(&bc, 0, sizeof(bc));
        di.version = 6U;
        di.feature_flags[1] = 0x40U; /* trigger_sense_support */
        di.feature_flags[3] = 0x36U; /* custom_key(0x02) + motor(0x04) + lod_level(0x10) + dynamic_dpi(0x20) */
        di.feature_flags[4] = 0x21U; /* scroll_guard(0x01) + wireless_enhancement(0x20) */
        kc_m7_resolve_features(&di, &bc, &feat);
        KC_CHECK(feat.trigger_sense_support);
        KC_CHECK(feat.custom_key_support);
        KC_CHECK(feat.motor_support);
        KC_CHECK(feat.lod_level_support);
        KC_CHECK(feat.dynamic_dpi_support);
        KC_CHECK(feat.scroll_guard_support);
        KC_CHECK(feat.wireless_enhancement_support);
    }

    /* 3. Dynamic DPI spline + 0x4E/0x4F/0xAA + -90..+90 angle + Scroll Guard + Ext + Indication */
    {
        kc_m7_dyn_dpi_t dd;
        kc_m7_dyn_dpi_preset(KC_M7_DYN_NATURAL, &dd);
        dd.profile = 2U;
        dd.enabled = true;
        double prev = 0.0;
        for (int s = 0; s <= 200; s += 20) {
            double g = kc_m7_dyn_dpi_eval(&dd, (double)s);
            KC_CHECK(g >= prev - 1e-6 && g >= 0.2 && g <= 3.5);
            prev = g;
        }
        uint8_t pkt[64];
        KC_CHECK(kc_m7_build_dyn_dpi_set_req(pkt, sizeof(pkt), &dd) == 64U);
        KC_CHECK(pkt[0] == KEYCHRON_REPORT_ID_CMD && pkt[1] == KC_M7_CMD_DYN_DPI_SET);
        pkt[0] = KEYCHRON_REPORT_ID_RESP;
        pkt[1] = KC_M7_CMD_DYN_DPI_GET;
        kc_m7_dyn_dpi_t parsed;
        KC_CHECK(kc_m7_parse_dyn_dpi_resp(pkt, sizeof(pkt), &parsed));
        KC_CHECK(parsed.profile == 2U && parsed.enabled && parsed.mode == KC_M7_DYN_NATURAL);
        KC_CHECK(parsed.points[4].speed == dd.points[4].speed && parsed.points[4].gain == dd.points[4].gain);

        uint8_t spd_req[64];
        KC_CHECK(kc_m7_build_dyn_speed_get_req(spd_req, sizeof(spd_req)) == 64U);
        spd_req[0] = KEYCHRON_REPORT_ID_INFO_RESP;
        spd_req[3] = 0x34U;
        spd_req[4] = 0x12U;
        uint16_t sp_x10 = 0U;
        KC_CHECK(kc_m7_parse_dyn_speed_resp(spd_req, sizeof(spd_req), &sp_x10));
        KC_CHECK(sp_x10 == 0x1234U);

        KC_CHECK(kc_m7_build_angle_set_req(pkt, sizeof(pkt), true, -75, true) == 64U);
        KC_CHECK((int8_t)pkt[11] == -75);
        KC_CHECK(kc_m7_build_angle_set_req(pkt, sizeof(pkt), true, 85, true) == 64U);
        KC_CHECK((int8_t)pkt[11] == 85);

        kc_m7_scroll_guard_t sg = {true, 450U};
        KC_CHECK(kc_m7_build_scroll_guard_set_req(pkt, sizeof(pkt), 1U, &sg) == 64U);
        KC_CHECK(pkt[1] == KC_M7_CMD_SCROLL_GUARD_SET && pkt[3] == 3U);
        pkt[0] = KEYCHRON_REPORT_ID_INFO_RESP;
        pkt[1] = KC_M7_CMD_SCROLL_GUARD_GET;
        kc_m7_scroll_guard_t sg_out;
        KC_CHECK(kc_m7_parse_scroll_guard_resp(pkt, sizeof(pkt), &sg_out));
        KC_CHECK(sg_out.enabled && sg_out.window_ms == 450U);

        KC_CHECK(kc_m7_build_ext_set_req(pkt, sizeof(pkt), KC_M7_EXT_WIRELESS_ENHANCE, true) == 64U);
        pkt[0] = KEYCHRON_REPORT_ID_INFO_RESP;
        bool wl = false;
        KC_CHECK(kc_m7_parse_ext_resp(pkt, sizeof(pkt), KC_M7_EXT_WIRELESS_ENHANCE, &wl) && wl);

        KC_CHECK(kc_m7_build_indication_set_req(pkt, sizeof(pkt), false) == 64U);
        pkt[0] = KEYCHRON_REPORT_ID_INFO_RESP;
        bool ind = true;
        KC_CHECK(kc_m7_parse_indication_resp(pkt, sizeof(pkt), &ind) && !ind);
    }

    /* 4. 10 Game Presets + scroll_enhance/quick_launch config JSON roundtrip */
    {
        size_t gcnt = 0U;
        const kc_m7_game_preset_t *gps = kc_m7_game_presets(&gcnt);
        KC_CHECK(gps != NULL && gcnt == 10U);
        for (size_t i = 0U; i < gcnt; ++i) {
            KC_CHECK(gps[i].name && gps[i].dpi_stages[gps[i].active_dpi_stage] >= 400U);
        }

        kc_m7_macro_library_t lib, rt;
        kc_m7_macro_library_init(&lib);
        lib.scroll_enhance.enabled = true;
        lib.scroll_enhance.speed_x10 = 25U;
        lib.scroll_enhance.shift_hscroll = true;
        lib.scroll_enhance.sw_scroll_guard = true;
        lib.scroll_enhance.guard_window_ms = 600U;
        lib.quick_launch_count = 2U;
        snprintf(lib.quick_launch[0].name, sizeof(lib.quick_launch[0].name), "Launcher");
        snprintf(lib.quick_launch[0].target, sizeof(lib.quick_launch[0].target), "https://launcher.keychron.com/");
        lib.quick_launch[0].is_url = true;
        snprintf(lib.quick_launch[1].name, sizeof(lib.quick_launch[1].name), "Notepad");
        snprintf(lib.quick_launch[1].target, sizeof(lib.quick_launch[1].target), "C:\\Windows\\notepad.exe");
        lib.quick_launch[1].is_url = false;

        char *json = (char *)malloc(65536U);
        KC_CHECK(json != NULL);
        size_t jlen = 0U;
        KC_CHECK(kc_m7_library_to_json(&lib, json, 65536U, &jlen));
        KC_CHECK(kc_m7_library_from_json(json, jlen, &rt));
        free(json);
        KC_CHECK(rt.scroll_enhance.enabled && rt.scroll_enhance.speed_x10 == 25U);
        KC_CHECK(rt.scroll_enhance.shift_hscroll && rt.scroll_enhance.sw_scroll_guard);
        KC_CHECK(rt.scroll_enhance.guard_window_ms == 600U);
        KC_CHECK(rt.quick_launch_count == 2U);
        KC_CHECK(strcmp(rt.quick_launch[0].name, "Launcher") == 0 && rt.quick_launch[0].is_url);
        KC_CHECK(strcmp(rt.quick_launch[1].name, "Notepad") == 0 && !rt.quick_launch[1].is_url);
    }

    /* 5. SHA-256 NIST vector, HMAC RFC 4231 vectors, Cross-Screen frames & security */
    {
        static const uint8_t k_sha_abc[32] = {
            0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
            0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad
        };
        uint8_t digest[32];
        kc_sha256((const uint8_t *)"abc", 3U, digest);
        KC_CHECK(kc_ct_memeq(digest, k_sha_abc, 32U));

        static const uint8_t k_rfc4231_1[32] = {
            0xb0, 0x34, 0x4c, 0x61, 0xd8, 0xdb, 0x38, 0x53, 0x5c, 0xa8, 0xaf, 0xce, 0xaf, 0x0b, 0xf1, 0x2b,
            0x88, 0x1d, 0xc2, 0x00, 0xc9, 0x83, 0x3d, 0xa7, 0x26, 0xe9, 0x37, 0x6c, 0x2e, 0x32, 0xcf, 0xf7
        };
        uint8_t key1[20];
        memset(key1, 0x0b, sizeof(key1));
        uint8_t mac[32];
        kc_hmac_sha256(key1, sizeof(key1), (const uint8_t *)"Hi There", 8U, mac);
        KC_CHECK(kc_ct_memeq(mac, k_rfc4231_1, 32U));

        static const uint8_t k_rfc4231_2[32] = {
            0x5b, 0xdc, 0xc1, 0x46, 0xbf, 0x60, 0x75, 0x4e, 0x6a, 0x04, 0x24, 0x26, 0x08, 0x95, 0x75, 0xc7,
            0x5a, 0x00, 0x3f, 0x08, 0x9d, 0x27, 0x39, 0x83, 0x9d, 0xec, 0x58, 0xb9, 0x64, 0xec, 0x38, 0x43
        };
        const char *msg2 = "what do ya want for nothing?";
        kc_hmac_sha256((const uint8_t *)"Jefe", 4U, (const uint8_t *)msg2, strlen(msg2), mac);
        KC_CHECK(kc_ct_memeq(mac, k_rfc4231_2, 32U));

        uint8_t nonce[32], pkey[32], tag1[32], tag2[32];
        memset(nonce, 0x5AU, sizeof(nonce));
        kc_cross_derive_pin_key("482910", nonce, pkey);
        kc_cross_compute_auth_tag(pkey, nonce, tag1);
        kc_cross_derive_pin_key("482911", nonce, pkey);
        kc_cross_compute_auth_tag(pkey, nonce, tag2);
        KC_CHECK(!kc_ct_memeq(tag1, tag2, 32U));

        uint8_t hdr[KC_CROSS_HEADER_SIZE];
        KC_CHECK(kc_cross_encode_header(hdr, KC_CROSS_MSG_CLIPBOARD_SYNC, 12345U) == 8U);
        uint8_t mtype = 0U;
        uint32_t plen = 0U;
        KC_CHECK(kc_cross_decode_header(hdr, &mtype, &plen));
        KC_CHECK(mtype == KC_CROSS_MSG_CLIPBOARD_SYNC && plen == 12345U);
        hdr[0] = 'X';
        KC_CHECK(!kc_cross_decode_header(hdr, &mtype, &plen));

        kc_cross_beacon_t bin = {"WORKSTATION", 47471U, "win32", "abcdef012345"}, bout;
        char bstr[128];
        size_t blen = kc_cross_format_beacon(&bin, bstr, sizeof(bstr));
        KC_CHECK(blen > 0U && kc_cross_parse_beacon(bstr, blen, &bout));
        KC_CHECK(strcmp(bout.host, "WORKSTATION") == 0 && bout.tcp_port == 47471U);

        /* Buttons come out first and modifier keys last, each once. */
        kc_cross_held_t held;
        kc_cross_press_t press;
        memset(&held, 0, sizeof(held));
        kc_cross_held_key(&held, 0xA2U, 0x1DU, false, true); /* left Ctrl */
        kc_cross_held_key(&held, 0x27U, 0x4DU, true, true);  /* right arrow */
        kc_cross_held_key(&held, 0x41U, 0x1EU, false, true);
        kc_cross_held_key(&held, 0x41U, 0x1EU, false, false);
        kc_cross_held_button(&held, 1U, true);
        KC_CHECK(kc_cross_held_pop(&held, &press) && press.button == 1U);
        KC_CHECK(kc_cross_held_pop(&held, &press) && !press.button && press.vk == 0x27U && press.scan == 0x4DU && press.ext);
        KC_CHECK(kc_cross_held_pop(&held, &press) && !press.button && press.vk == 0xA2U && !press.ext);
        KC_CHECK(!kc_cross_held_pop(&held, &press));

        /* Keys pressed before crossing are released here. The rest goes to the other PC, except the shortcuts. */
        kc_cross_local_keys_t none = {false, false, false}, here = {true, false, false};
        KC_CHECK(kc_cross_route_key(&held, &here, 0x41U, 0x1EU, false, false) == KC_CROSS_ROUTE_LOCAL);
        KC_CHECK(kc_cross_route_key(&held, &none, 0x41U, 0x1EU, false, true) == KC_CROSS_ROUTE_SEND);
        KC_CHECK(kc_cross_route_key(&held, &none, 0x13U, 0x45U, false, true) == KC_CROSS_ROUTE_RETURN); /* Pause */
        memset(&held, 0, sizeof(held));
        KC_CHECK(kc_cross_route_key(&held, &none, 0xA2U, 0x1DU, false, true) == KC_CROSS_ROUTE_SEND);
        KC_CHECK(kc_cross_route_key(&held, &none, 0xA4U, 0x38U, false, true) == KC_CROSS_ROUTE_SEND);
        KC_CHECK(kc_cross_route_key(&held, &none, 0x1BU, 0x01U, false, true) == KC_CROSS_ROUTE_RETURN); /* Esc */

        KC_CHECK(kc_cross_dir_opposite(KC_CROSS_DIR_RIGHT) == KC_CROSS_DIR_LEFT);
        KC_CHECK(kc_cross_check_edge_hit(KC_CROSS_DIR_RIGHT, 1919, 500, 0, 0, 1920, 1080, false, false));
        KC_CHECK(!kc_cross_check_edge_hit(KC_CROSS_DIR_RIGHT, 1919, 500, 0, 0, 1920, 1080, false, true));
        KC_CHECK(kc_cross_check_edge_hit(KC_CROSS_DIR_RIGHT, 1919, 500, 0, 0, 1920, 1080, true, true));

        char clean[128];
        KC_CHECK(!kc_cross_sanitize_filename("..", clean, sizeof(clean)));
        KC_CHECK(!kc_cross_sanitize_filename("bad:file.txt", clean, sizeof(clean)));
        KC_CHECK(!kc_cross_sanitize_filename("a\x01""b.txt", clean, sizeof(clean)));
        KC_CHECK(!kc_cross_sanitize_filename("CON.txt", clean, sizeof(clean)));
        KC_CHECK(!kc_cross_sanitize_filename("nul", clean, sizeof(clean)));
        KC_CHECK(!kc_cross_sanitize_filename("../../evil.exe", clean, sizeof(clean)));
        KC_CHECK(!kc_cross_sanitize_filename("C:\\dir\\file.txt", clean, sizeof(clean)));
        KC_CHECK(kc_cross_sanitize_filename("report_2026.pdf", clean, sizeof(clean)) &&
                 strcmp(clean, "report_2026.pdf") == 0);

        kc_cross_config_t cc, cc_rt;
        kc_cross_config_init(&cc);
        cc.kb_mouse_enabled = true;
        cc.direction = (uint8_t)KC_CROSS_DIR_LEFT;
        cc.hold_ctrl_to_cross = true;
        cc.trusted_count = 1U;
        snprintf(cc.trusted[0].name, sizeof(cc.trusted[0].name), "StudioPC");
        snprintf(cc.trusted[0].addr, sizeof(cc.trusted[0].addr), "192.168.1.44");
        /* The computer keeps its ID, so that paired computers recognise it after a restart. */
        snprintf(cc.device_id, sizeof(cc.device_id), "0123456789abcdef");
        KC_CHECK(!kc_cross_is_device_id("") && !kc_cross_is_device_id("0123456789abcde") && !kc_cross_is_device_id("0123456789abcdeg"));
        memset(cc.trusted[0].token_hex, 'a', 64U);
        cc.trusted[0].token_hex[64] = '\0';
        char cjson[4096];
        size_t cjlen = 0U;
        KC_CHECK(kc_cross_config_to_json(&cc, cjson, sizeof(cjson), &cjlen));
        KC_CHECK(kc_cross_config_from_json(cjson, cjlen, &cc_rt));
        KC_CHECK(cc_rt.direction == KC_CROSS_DIR_LEFT && cc_rt.hold_ctrl_to_cross);
        KC_CHECK(kc_cross_is_device_id(cc_rt.device_id) && strcmp(cc_rt.device_id, "0123456789abcdef") == 0);
        KC_CHECK(cc_rt.trusted_count == 1U && strcmp(cc_rt.trusted[0].name, "StudioPC") == 0);
    }
}

static void test_dpi_slider_mapping(void) {
    /* Endpoints & visual knots for 50..30000 */
    KC_CHECK(kc_m7_dpi_to_slider(50U, 50U, 30000U) == 0U);
    KC_CHECK(kc_m7_slider_to_dpi(0U, 50U, 30000U, 50U) == 50U);
    KC_CHECK(kc_m7_dpi_to_slider(30000U, 50U, 30000U) == KC_M7_DPI_SLIDER_MAX);
    KC_CHECK(kc_m7_slider_to_dpi(KC_M7_DPI_SLIDER_MAX, 50U, 30000U, 50U) == 30000U);
    KC_CHECK(kc_m7_dpi_to_slider(1600U, 50U, 30000U) == 350U);
    KC_CHECK(kc_m7_dpi_to_slider(4000U, 50U, 30000U) == 650U);
    KC_CHECK(kc_m7_dpi_to_slider(10000U, 50U, 30000U) == 850U);

    /* Monotonicity across entire slider span */
    uint16_t prev = kc_m7_slider_to_dpi(0U, 50U, 30000U, 50U);
    for (uint16_t pos = 1U; pos <= KC_M7_DPI_SLIDER_MAX; ++pos) {
        uint16_t cur = kc_m7_slider_to_dpi(pos, 50U, 30000U, 50U);
        KC_CHECK(cur >= prev);
        KC_CHECK(cur >= 50U && cur <= 30000U);
        KC_CHECK((cur % 50U) == 0U);
        prev = cur;
    }

    /* Exact round-trip for every 50-DPI step in 50..10000 */
    for (uint16_t d = 50U; d <= 10000U; d = (uint16_t)(d + 50U)) {
        uint16_t pos = kc_m7_dpi_to_slider(d, 50U, 30000U);
        uint16_t rt = kc_m7_slider_to_dpi(pos, 50U, 30000U, 50U);
        KC_CHECK(rt == d);
    }

    /* Smaller max_dpi branches & edge clamping */
    KC_CHECK(kc_m7_dpi_to_slider(0U, 50U, 3200U) == 0U);
    KC_CHECK(kc_m7_dpi_to_slider(65535U, 50U, 3200U) == KC_M7_DPI_SLIDER_MAX);
    KC_CHECK(kc_m7_slider_to_dpi(500U, 50U, 3200U, 0U) >= 1550U &&
             kc_m7_slider_to_dpi(500U, 50U, 3200U, 0U) <= 1700U);
    KC_CHECK(kc_m7_dpi_to_slider(1600U, 50U, 8000U) == 450U);
    KC_CHECK(kc_m7_dpi_to_slider(4000U, 50U, 8000U) == 750U);
    KC_CHECK(kc_m7_slider_to_dpi(450U, 50U, 8000U, 50U) == 1600U);
    KC_CHECK(kc_m7_slider_to_dpi(750U, 50U, 8000U, 50U) == 4000U);
    KC_CHECK(kc_m7_slider_to_dpi(2000U, 50U, 8000U, 50U) == 8000U);

    /* 29950 DPI (M7 8K FW v1.0.1 practical ceiling) */
    uint16_t s_29950 = kc_m7_dpi_to_slider(29950U, 50U, 30000U);
    KC_CHECK(s_29950 <= KC_M7_DPI_SLIDER_MAX);
    uint16_t rt_29950 = kc_m7_slider_to_dpi(s_29950, 50U, 30000U, 50U);
    KC_CHECK(rt_29950 >= 29900U && rt_29950 <= 30000U);
}

static void test_dpi_30k_and_fps20k_contracts(void) {
    /* DPI sorting & encoding with 29950 (0x74FE) and 30000 (0x7530) plus duplicate stability */
    kc_m7_dpi_config_t dpi;
    memset(&dpi, 0, sizeof(dpi));
    dpi.stage_count = 5U;
    dpi.active_stage[1] = 4U; /* points to 29950 */
    dpi.values[0] = 400U;
    dpi.values[1] = 800U;
    dpi.values[2] = 1600U;
    dpi.values[3] = 30000U;
    dpi.values[4] = 29950U;
    kc_m7_sort_dpi_stages(&dpi, 1U);
    KC_CHECK(dpi.values[3] == 29950U && dpi.values[4] == 30000U);
    KC_CHECK(dpi.active_stage[1] == 3U);

    uint8_t buf[64];
    KC_CHECK(kc_m7_build_dpi_set_req(buf, sizeof(buf), &dpi, 1U) == 64U);
    KC_CHECK(buf[0] == 0xB5U && buf[1] == 0x40U && buf[2] == 3U && buf[15] == 5U);
    KC_CHECK(buf[11] == 0xFEU && buf[12] == 0x74U); /* 29950 LE16 */
    KC_CHECK(buf[13] == 0x30U && buf[14] == 0x75U); /* 30000 LE16 */

    /* Duplicate values keep active stage valid and preserve sorted order */
    dpi.values[3] = 30000U;
    dpi.values[4] = 30000U;
    dpi.active_stage[1] = 4U;
    kc_m7_sort_dpi_stages(&dpi, 1U);
    KC_CHECK(dpi.values[3] == 30000U && dpi.values[4] == 30000U);
    KC_CHECK(dpi.active_stage[1] < dpi.stage_count);

    /* 20K FPS sensor request encoding: r[8] = buf[9] is 2 (ON) / 1 (OFF) */
    kc_m7_sensor_config_t sen;
    memset(&sen, 0, sizeof(sen));
    sen.lod = KC_M7_LOD_0_7_MM;
    sen.motion_sync = true;
    sen.fps20k = true;
    KC_CHECK(kc_m7_build_sensor_set_req(buf, sizeof(buf), &sen) == 64U);
    KC_CHECK(buf[0] == 0xB5U && buf[1] == 0x42U && buf[9] == 2U);
    sen.fps20k = false;
    KC_CHECK(kc_m7_build_sensor_set_req(buf, sizeof(buf), &sen) == 64U);
    KC_CHECK(buf[0] == 0xB5U && buf[1] == 0x42U && buf[9] == 1U);

    /* Base config response parsing for fps20k (r[52] == buf[53]) and 29950/30000 DPI */
    uint8_t resp[64];
    memset(resp, 0, sizeof(resp));
    resp[0] = KEYCHRON_REPORT_ID_RESP;
    resp[1] = KC_M7_CMD_BASE_CONFIG;
    resp[17] = 5U;    /* r[16] dpi stage_count */
    resp[50] = 6U;    /* r[49] polling stage_count */
    resp[51] = 4U;    /* r[50] profile_count */
    /* Stage 3 (r[11..12] -> buf[12..13]) = 29950; Stage 4 (r[13..14] -> buf[14..15]) = 30000 */
    resp[12] = 0xFEU; resp[13] = 0x74U;
    resp[14] = 0x30U; resp[15] = 0x75U;
    resp[53] = 0x01U; /* r[52] fps20k ON */
    kc_m7_base_config_t base;
    KC_CHECK(kc_m7_parse_base_config_resp(resp, sizeof(resp), &base));
    KC_CHECK(base.sensor.fps20k == true);
    KC_CHECK(base.dpi.values[3] == 29950U && base.dpi.values[4] == 30000U);
    resp[53] = 0x00U; /* r[52] fps20k OFF */
    KC_CHECK(kc_m7_parse_base_config_resp(resp, sizeof(resp), &base));
    KC_CHECK(base.sensor.fps20k == false);
}

static void test_v260_hardening_regressions(void) {
    /* 1. Cross-Screen v2 PBKDF2, mutual auth tags, Encrypt-then-MAC, tamper & replay rejection */
    {
        uint8_t n_init[32], n_resp[32], k_a[32], k_b[32];
        memset(n_init, 0x11U, sizeof(n_init));
        memset(n_resp, 0x22U, sizeof(n_resp));
        kc_cross_derive_pin_key("123456", n_resp, k_a);
        kc_cross_derive_pin_key("123457", n_resp, k_b);
        KC_CHECK(!kc_ct_memeq(k_a, k_b, 32U));

        uint8_t t_c2s[32], t_s2c[32], t_swap[32];
        kc_cross_compute_mutual_tag(k_a, "KC-CROSS-C2S-V2", "peerA", "peerB", n_init, n_resp, t_c2s);
        kc_cross_compute_mutual_tag(k_a, "KC-CROSS-S2C-V2", "peerA", "peerB", n_init, n_resp, t_s2c);
        kc_cross_compute_mutual_tag(k_a, "KC-CROSS-C2S-V2", "peerB", "peerA", n_init, n_resp, t_swap);
        KC_CHECK(!kc_ct_memeq(t_c2s, t_s2c, 32U));
        KC_CHECK(!kc_ct_memeq(t_c2s, t_swap, 32U));

        uint8_t i_tx_e[32], i_tx_m[32], i_rx_e[32], i_rx_m[32];
        uint8_t r_tx_e[32], r_tx_m[32], r_rx_e[32], r_rx_m[32];
        kc_cross_derive_session_keys(k_a, n_init, n_resp, true, i_tx_e, i_tx_m, i_rx_e, i_rx_m);
        kc_cross_derive_session_keys(k_a, n_init, n_resp, false, r_tx_e, r_tx_m, r_rx_e, r_rx_m);
        KC_CHECK(kc_ct_memeq(i_tx_e, r_rx_e, 32U) && kc_ct_memeq(i_tx_m, r_rx_m, 32U));
        KC_CHECK(kc_ct_memeq(r_tx_e, i_rx_e, 32U) && kc_ct_memeq(r_tx_m, i_rx_m, 32U));
        KC_CHECK(!kc_ct_memeq(i_tx_e, i_rx_e, 32U));

        uint8_t plain[] = "hello-cross-v2";
        uint8_t buf[sizeof(plain)];
        memcpy(buf, plain, sizeof(plain));
        kc_cross_xor_stream(i_tx_e, 7ULL, KC_CROSS_MSG_CLIPBOARD_SYNC, buf, sizeof(buf));
        KC_CHECK(!kc_ct_memeq(buf, plain, sizeof(buf)));
        uint8_t mac_ok[KC_CROSS_MAC_LEN], mac_replay[KC_CROSS_MAC_LEN], mac_bad[KC_CROSS_MAC_LEN];
        kc_cross_frame_mac(i_tx_m, 7ULL, KC_CROSS_MSG_CLIPBOARD_SYNC, buf, sizeof(buf), mac_ok);
        kc_cross_frame_mac(r_rx_m, 7ULL, KC_CROSS_MSG_CLIPBOARD_SYNC, buf, sizeof(buf), mac_bad);
        KC_CHECK(kc_ct_memeq(mac_ok, mac_bad, KC_CROSS_MAC_LEN));
        /* Replay with wrong sequence number fails MAC */
        kc_cross_frame_mac(r_rx_m, 8ULL, KC_CROSS_MSG_CLIPBOARD_SYNC, buf, sizeof(buf), mac_replay);
        KC_CHECK(!kc_ct_memeq(mac_ok, mac_replay, KC_CROSS_MAC_LEN));
        /* Tampered ciphertext fails MAC */
        buf[0] ^= 0x01U;
        kc_cross_frame_mac(r_rx_m, 7ULL, KC_CROSS_MSG_CLIPBOARD_SYNC, buf, sizeof(buf), mac_bad);
        KC_CHECK(!kc_ct_memeq(mac_ok, mac_bad, KC_CROSS_MAC_LEN));
        buf[0] ^= 0x01U;
        kc_cross_xor_stream(r_rx_e, 7ULL, KC_CROSS_MSG_CLIPBOARD_SYNC, buf, sizeof(buf));
        KC_CHECK(kc_ct_memeq(buf, plain, sizeof(buf)));

        char tok_hex[65], fp1[16], fp2[16];
        memset(tok_hex, 'a', 64U);
        tok_hex[64] = '\0';
        kc_cross_token_fingerprint(tok_hex, fp1);
        tok_hex[0] = 'b';
        kc_cross_token_fingerprint(tok_hex, fp2);
        KC_CHECK(strlen(fp1) > 0U && strcmp(fp1, fp2) != 0);

        /* Header max payload allows clipboard+MAC only for CLIPBOARD_SYNC */
        uint8_t hdr[KC_CROSS_HEADER_SIZE];
        uint8_t mt = 0U;
        uint32_t pl = 0U;
        KC_CHECK(kc_cross_encode_header(hdr, KC_CROSS_MSG_CLIPBOARD_SYNC,
                                        KC_CROSS_MAX_CLIPBOARD + KC_CROSS_MAC_LEN) == 8U);
        KC_CHECK(kc_cross_decode_header(hdr, &mt, &pl));
        KC_CHECK(kc_cross_encode_header(hdr, KC_CROSS_MSG_KEY_EVENT,
                                        KC_CROSS_MAX_FRAME_PAYLOAD + KC_CROSS_MAC_LEN + 1U) == 0U);
    }

    /* 2. Strict Cross-Screen filename sanitization */
    {
        char clean[128];
        KC_CHECK(!kc_cross_sanitize_filename("CLOCK$", clean, sizeof(clean)));
        KC_CHECK(!kc_cross_sanitize_filename("CONIN$.txt", clean, sizeof(clean)));
        KC_CHECK(!kc_cross_sanitize_filename("CONOUT$", clean, sizeof(clean)));
        KC_CHECK(!kc_cross_sanitize_filename("COM0.txt", clean, sizeof(clean)));
        KC_CHECK(!kc_cross_sanitize_filename("LPT0", clean, sizeof(clean)));
        KC_CHECK(!kc_cross_sanitize_filename("COM1 .txt", clean, sizeof(clean)));
        KC_CHECK(!kc_cross_sanitize_filename("COM\xC2\xB2.txt", clean, sizeof(clean)));
        KC_CHECK(!kc_cross_sanitize_filename("LPT\xC2\xB9", clean, sizeof(clean)));
        KC_CHECK(kc_cross_sanitize_filename("notes.txt", clean, sizeof(clean)) &&
                 strcmp(clean, "notes.txt") == 0);
    }

    /* 3. Strict release URL validation (rejects percent-encoding, spaces, traversal, non-ASCII) */
    {
        KC_CHECK(kc_validate_release_url(
            KC_RELEASE_URL_PREFIX "v2.6.0/keychron-mouse-suite-win64-v2.6.0.zip"));
        KC_CHECK(!kc_validate_release_url(
            KC_RELEASE_URL_PREFIX "v2.6.0/%2e%2e/evil.zip"));
        KC_CHECK(!kc_validate_release_url(
            KC_RELEASE_URL_PREFIX "v2.6.0/a b.zip"));
        KC_CHECK(!kc_validate_release_url(
            KC_RELEASE_URL_PREFIX "v2.6.0/../evil.zip"));
        KC_CHECK(!kc_validate_release_url(
            KC_RELEASE_URL_PREFIX "v2.6.0/\xC3\xA9.zip"));
    }

    /* 4. 4K / Nordic protocol fixes: recv req byte 0, sort polling remap, signed angle clamp */
    {
        uint8_t pkt[64];
        KC_CHECK(kc_4k_build_recv_req(pkt) == 64U);
        KC_CHECK(pkt[0] == 64U && pkt[2] == 0x81U && pkt[3] == 0U);

        kc_m7_polling_config_t poll;
        memset(&poll, 0, sizeof(poll));
        poll.stage_count = 4U;
        poll.stage_codes[0] = 3U; /* 2000 */
        poll.stage_codes[1] = 0U; /* 125 */
        poll.stage_codes[2] = 5U; /* 8000 */
        poll.stage_codes[3] = 2U; /* 1000 */
        poll.active_stage[0] = 0U; /* 2000 Hz */
        poll.active_stage[1] = 2U; /* 8000 Hz */
        poll.active_stage[2] = 1U; /* 125 Hz */
        kc_m7_sort_polling_stages(&poll, 1U, false);
        KC_CHECK(poll.stage_codes[0] == 0U && poll.stage_codes[1] == 2U &&
                 poll.stage_codes[2] == 3U && poll.stage_codes[3] == 5U);
        KC_CHECK(poll.active_stage[0] == 2U); /* still 2000 Hz */
        KC_CHECK(poll.active_stage[1] == 3U); /* still 8000 Hz */
        KC_CHECK(poll.active_stage[2] == 0U); /* still 125 Hz */

        /* Nordic sensor angle clamp: 120 -> +90, 140 -> -90, 246 -> -10 */
        uint8_t npkt[64];
        memset(npkt, 0, sizeof(npkt));
        npkt[0] = 4U; npkt[3] = 1U;
        npkt[4 + 8] = 120U;
        uint32_t sum = 0U;
        for (size_t i = 0U; i < 63U; ++i) sum += npkt[i];
        npkt[63] = (uint8_t)((0xA1U - sum) & 0xFFU);
        kc_m7_base_config_t bc;
        memset(&bc, 0, sizeof(bc));
        KC_CHECK(kc_nordic_parse_sensor_resp(npkt, &bc) && bc.sensor.angle == 90);

        npkt[4 + 8] = 140U;
        sum = 0U;
        for (size_t i = 0U; i < 63U; ++i) sum += npkt[i];
        npkt[63] = (uint8_t)((0xA1U - sum) & 0xFFU);
        KC_CHECK(kc_nordic_parse_sensor_resp(npkt, &bc) && bc.sensor.angle == -90);

        npkt[4 + 8] = 246U;
        sum = 0U;
        for (size_t i = 0U; i < 63U; ++i) sum += npkt[i];
        npkt[63] = (uint8_t)((0xA1U - sum) & 0xFFU);
        KC_CHECK(kc_nordic_parse_sensor_resp(npkt, &bc) && bc.sensor.angle == -10);
    }

    /* 5. Dynamic DPI duplicate knots never yield NaN/Inf */
    {
        kc_m7_dyn_dpi_t dd;
        kc_m7_dyn_dpi_preset(KC_M7_DYN_NATURAL, &dd);
        dd.points[0].speed = 0U;
        dd.points[1].speed = 0U;
        dd.points[2].speed = 50U;
        dd.points[3].speed = 100U;
        dd.points[4].speed = 100U;
        for (int s = 0; s <= 200; s += 25) {
            double v = kc_m7_dyn_dpi_eval(&dd, (double)s);
            KC_CHECK(v == v && v >= 0.0 && v <= 3.5);
        }
    }

    /* 6. kc_batt_history_format_csv NULL guard with count > 0 */
    {
        char csv[128];
        size_t out_len = 0U;
        KC_CHECK(!kc_batt_history_format_csv(NULL, 2U, csv, sizeof(csv), &out_len));
        KC_CHECK(kc_batt_history_format_csv(NULL, 0U, csv, sizeof(csv), &out_len));
    }

    /* 7. \uXXXX + UTF-16 surrogate pair decoding & 700-char Aim Lab writer_path escaping */
    {
        kc_m7_macro_library_t lib;
        const char *j = "{\"format\":\"keychron-m7-8k-library\",\"version\":1,"
                        "\"profile_names\":[\"Caf\\u00E9 \\uD83D\\uDE00\"]}";
        KC_CHECK(kc_m7_library_from_json(j, strlen(j), &lib));
        KC_CHECK(strcmp(lib.profile_names[0], "Caf\xC3\xA9 \xF0\x9F\x98\x80") == 0);

        kc_aim_persist_t ap, ap_rt;
        kc_aim_persist_init(&ap);
        memset(ap.writer_path, '\\', sizeof(ap.writer_path) - 1U);
        ap.writer_path[sizeof(ap.writer_path) - 1U] = '\0';
        char abuf[8192];
        size_t alen = 0U;
        KC_CHECK(kc_aim_persist_to_json(&ap, abuf, sizeof(abuf), &alen));
        KC_CHECK(kc_aim_persist_from_json(abuf, alen, &ap_rt));
        KC_CHECK(strcmp(ap.writer_path, ap_rt.writer_path) == 0);
    }

    /* 8. Cross-Screen config v2 JSON roundtrip with peer_id */
    {
        kc_cross_config_t cc, cc_rt;
        kc_cross_config_init(&cc);
        cc.trusted_count = 1U;
        snprintf(cc.trusted[0].name, sizeof(cc.trusted[0].name), "Rig2");
        snprintf(cc.trusted[0].addr, sizeof(cc.trusted[0].addr), "10.0.0.5");
        snprintf(cc.trusted[0].peer_id, sizeof(cc.trusted[0].peer_id), "deadbeef0123");
        memset(cc.trusted[0].token_hex, 'c', 64U);
        cc.trusted[0].token_hex[64] = '\0';
        char cjson[4096];
        size_t cjlen = 0U;
        KC_CHECK(kc_cross_config_to_json(&cc, cjson, sizeof(cjson), &cjlen));
        KC_CHECK(kc_cross_config_from_json(cjson, cjlen, &cc_rt));
        KC_CHECK(cc_rt.trusted_count == 1U &&
                 strcmp(cc_rt.trusted[0].peer_id, "deadbeef0123") == 0);
    }
}

static void kc_test_ra_wr_u32(uint8_t *p, uint32_t v) {
    memcpy(p, &v, sizeof(v));
}

static void kc_test_ra_wr_i32(uint8_t *p, int32_t v) {
    memcpy(p, &v, sizeof(v));
}

static void kc_test_ra_wr_f64(uint8_t *p, double v) {
    memcpy(p, &v, sizeof(v));
}

static void kc_test_ra_wr_u16_ascii(uint8_t *p, size_t max_u16, const char *s) {
    size_t i = 0U;
    while (s && s[i] != '\0' && i + 1U < max_u16) {
        p[i * 2U] = (uint8_t)s[i];
        p[i * 2U + 1U] = 0U;
        ++i;
    }
    if (i < max_u16) {
        p[i * 2U] = 0U;
        p[i * 2U + 1U] = 0U;
    }
}

static void kc_test_ra_init_mod(uint8_t *mp, const char *name) {
    memset(mp, 0, KC_RA_V17_MOD_SIZE);
    kc_test_ra_wr_u16_ascii(mp, 256U, name);
    kc_test_ra_wr_i32(mp + 544U, (int32_t)KC_RA_ACCEL_NOACCEL);
    kc_test_ra_wr_i32(mp + 2728U, (int32_t)KC_RA_ACCEL_NOACCEL);
    mp[4912U] = 1U; /* whole = true */
    kc_test_ra_wr_f64(mp + 4952U, 1000.0); /* output_dpi */
    kc_test_ra_wr_f64(mp + 4960U, 1.0);    /* yx */
    kc_test_ra_wr_f64(mp + 4968U, 1.0);    /* lr */
    kc_test_ra_wr_f64(mp + 4976U, 1.0);    /* ud */
    kc_test_ra_wr_f64(mp + 4984U, 0.0);    /* rotation */
    kc_test_ra_wr_f64(mp + 4992U, 0.0);    /* snap */
}

static void kc_test_ra_init_dev(uint8_t *dp,
                                const char *name,
                                const char *profile,
                                const char *id,
                                bool disable,
                                int32_t dpi) {
    memset(dp, 0, KC_RA_V17_DEV_SIZE);
    kc_test_ra_wr_u16_ascii(dp, 256U, name);
    kc_test_ra_wr_u16_ascii(dp + 512U, 256U, profile);
    kc_test_ra_wr_u16_ascii(dp + 1024U, 200U, id);
    dp[1424U] = disable ? 1U : 0U;
    kc_test_ra_wr_i32(dp + 1428U, dpi);
}

static void test_rawaccel_live_parser(void) {
    kc_ra_live_info_t lv;
    kc_ra_profile_fields_t target = {1000.0, 1.0, 1.0, 1.0, -6.3411};

    /* 1. Empty driver (mod_cnt=0, dev_cnt=0, 40 bytes) */
    {
        uint8_t base[KC_RA_V17_BASE_SIZE];
        memset(base, 0, sizeof(base));
        KC_CHECK(kc_ra_parse_driver_blob(base, sizeof(base), 1, 7, 0, &lv));
        KC_CHECK(lv.live_read_ok && lv.state == KC_RA_DRV_EMPTY);
        KC_CHECK(strcmp(kc_ra_driver_state_name(lv.state), "empty") == 0);
        KC_CHECK(!kc_ra_live_matches_aim(&lv, &target, true));
    }

    /* 2. Calibrated Keychron M7 only (mod_cnt=1, dev_cnt=2, default_disable=1) */
    {
        size_t sz = KC_RA_V17_BASE_SIZE + KC_RA_V17_MOD_SIZE + 2U * KC_RA_V17_DEV_SIZE;
        uint8_t *blob = (uint8_t *)calloc(1U, sz);
        KC_CHECK(blob != NULL);
        blob[0] = 1U;
        kc_test_ra_wr_u32(blob + 32U, 1U);
        kc_test_ra_wr_u32(blob + 36U, 2U);
        uint8_t *m0 = blob + KC_RA_V17_BASE_SIZE;
        kc_test_ra_init_mod(m0, "Keychron M7 8K Calibrated");
        kc_test_ra_wr_f64(m0 + 4984U, -6.3411);
        uint8_t *d0 = m0 + KC_RA_V17_MOD_SIZE;
        kc_test_ra_init_dev(d0, "M7 8K WL", "Keychron M7 8K Calibrated",
                            "HID\\VID_3434&PID_D028&MI_00", false, 0);
        kc_test_ra_init_dev(d0 + KC_RA_V17_DEV_SIZE, "M7 8K USB", "Keychron M7 8K Calibrated",
                            "HID\\VID_3434&PID_D056&MI_00", false, 0);

        KC_CHECK(kc_ra_parse_driver_blob(blob, sz, 1, 7, 0, &lv));
        KC_CHECK(lv.live_read_ok && lv.state == KC_RA_DRV_ACTIVE);
        KC_CHECK(lv.m7_only_scope && lv.default_disabled && lv.m7_enabled_devices == 2U);
        KC_CHECK(lv.other_enabled_devices == 0U);
        KC_CHECK(strcmp(lv.profile_name, "Keychron M7 8K Calibrated") == 0);
        KC_CHECK(fabs(lv.cfg.rotation_deg - (-6.3411)) < 1e-4);
        KC_CHECK(kc_ra_live_matches_aim(&lv, &target, true));
        KC_CHECK(!kc_ra_live_matches_aim(&lv, &target, false));
        kc_ra_profile_fields_t wrong_rot = target;
        wrong_rot.rotation_deg = -6.20;
        KC_CHECK(!kc_ra_live_matches_aim(&lv, &wrong_rot, true));
        free(blob);
    }

    /* 3. 1:1 Identity profile (global) */
    {
        size_t sz = KC_RA_V17_BASE_SIZE + KC_RA_V17_MOD_SIZE;
        uint8_t *blob = (uint8_t *)calloc(1U, sz);
        KC_CHECK(blob != NULL);
        kc_test_ra_wr_u32(blob + 32U, 1U);
        kc_test_ra_init_mod(blob + KC_RA_V17_BASE_SIZE, "default");
        KC_CHECK(kc_ra_parse_driver_blob(blob, sz, 1, 7, 1, &lv));
        KC_CHECK(lv.live_read_ok && lv.state == KC_RA_DRV_IDENTITY_1TO1);
        KC_CHECK(kc_ra_is_identity_cfg(&lv.cfg));
        free(blob);
    }

    /* 4. Global custom accel (classic) */
    {
        size_t sz = KC_RA_V17_BASE_SIZE + KC_RA_V17_MOD_SIZE;
        uint8_t *blob = (uint8_t *)calloc(1U, sz);
        KC_CHECK(blob != NULL);
        kc_test_ra_wr_u32(blob + 32U, 1U);
        uint8_t *m0 = blob + KC_RA_V17_BASE_SIZE;
        kc_test_ra_init_mod(m0, "classic_global");
        kc_test_ra_wr_i32(m0 + 544U, (int32_t)KC_RA_ACCEL_CLASSIC);
        KC_CHECK(kc_ra_parse_driver_blob(blob, sz, 1, 7, 0, &lv));
        KC_CHECK(lv.live_read_ok && lv.state == KC_RA_DRV_ACTIVE);
        KC_CHECK(!lv.m7_only_scope && lv.accel_x_mode == KC_RA_ACCEL_CLASSIC);
        KC_CHECK(strcmp(kc_ra_accel_mode_name(lv.accel_x_mode), "classic") == 0);
        KC_CHECK(!kc_ra_live_matches_aim(&lv, &target, false));
        free(blob);
    }

    /* 5. M7 bypassed (default_disable=1, only non-Keychron enabled) */
    {
        size_t sz = KC_RA_V17_BASE_SIZE + KC_RA_V17_MOD_SIZE + KC_RA_V17_DEV_SIZE;
        uint8_t *blob = (uint8_t *)calloc(1U, sz);
        KC_CHECK(blob != NULL);
        blob[0] = 1U;
        kc_test_ra_wr_u32(blob + 32U, 1U);
        kc_test_ra_wr_u32(blob + 36U, 1U);
        kc_test_ra_init_mod(blob + KC_RA_V17_BASE_SIZE, "other");
        kc_test_ra_wr_f64(blob + KC_RA_V17_BASE_SIZE + 4984U, 4.0);
        kc_test_ra_init_dev(blob + KC_RA_V17_BASE_SIZE + KC_RA_V17_MOD_SIZE,
                            "Logitech", "other", "HID\\VID_046D&PID_C092", false, 0);
        KC_CHECK(kc_ra_parse_driver_blob(blob, sz, 1, 7, 0, &lv));
        KC_CHECK(lv.live_read_ok && lv.state == KC_RA_DRV_BYPASSED_M7);
        KC_CHECK(lv.other_enabled_devices == 1U && lv.m7_enabled_devices == 0U);
        free(blob);
    }

    /* 6. Multi-profile lookup (M7 selects profiles[1] by name) */
    {
        size_t sz = KC_RA_V17_BASE_SIZE + 2U * KC_RA_V17_MOD_SIZE + KC_RA_V17_DEV_SIZE;
        uint8_t *blob = (uint8_t *)calloc(1U, sz);
        KC_CHECK(blob != NULL);
        blob[0] = 1U;
        kc_test_ra_wr_u32(blob + 32U, 2U);
        kc_test_ra_wr_u32(blob + 36U, 1U);
        uint8_t *m0 = blob + KC_RA_V17_BASE_SIZE;
        uint8_t *m1 = m0 + KC_RA_V17_MOD_SIZE;
        kc_test_ra_init_mod(m0, "Default");
        kc_test_ra_wr_f64(m0 + 4984U, 2.5);
        kc_test_ra_init_mod(m1, "M7 Special");
        kc_test_ra_wr_f64(m1 + 4984U, -3.75);
        kc_test_ra_init_dev(m1 + KC_RA_V17_MOD_SIZE, "M7 8K", "M7 Special",
                            "HID\\VID_3434&PID_D028&MI_00", false, 0);
        KC_CHECK(kc_ra_parse_driver_blob(blob, sz, 1, 7, 0, &lv));
        KC_CHECK(lv.live_read_ok && lv.state == KC_RA_DRV_ACTIVE);
        KC_CHECK(strcmp(lv.profile_name, "M7 Special") == 0);
        KC_CHECK(fabs(lv.cfg.rotation_deg - (-3.75)) < 1e-4);
        free(blob);
    }

    /* 7. M7 explicitly disabled with default_disable=0 */
    {
        size_t sz = KC_RA_V17_BASE_SIZE + KC_RA_V17_MOD_SIZE + KC_RA_V17_DEV_SIZE;
        uint8_t *blob = (uint8_t *)calloc(1U, sz);
        KC_CHECK(blob != NULL);
        blob[0] = 0U;
        kc_test_ra_wr_u32(blob + 32U, 1U);
        kc_test_ra_wr_u32(blob + 36U, 1U);
        kc_test_ra_init_mod(blob + KC_RA_V17_BASE_SIZE, "Global");
        kc_test_ra_wr_f64(blob + KC_RA_V17_BASE_SIZE + 4984U, 5.0);
        kc_test_ra_init_dev(blob + KC_RA_V17_BASE_SIZE + KC_RA_V17_MOD_SIZE,
                            "M7", "", "HID\\VID_3434&PID_D028&MI_00", true, 0);
        KC_CHECK(kc_ra_parse_driver_blob(blob, sz, 1, 7, 0, &lv));
        KC_CHECK(lv.live_read_ok && lv.state == KC_RA_DRV_BYPASSED_M7);
        free(blob);
    }

    /* 8. Mixed devices (default_disable=1, both M7 and Logitech enabled) */
    {
        size_t sz = KC_RA_V17_BASE_SIZE + KC_RA_V17_MOD_SIZE + 2U * KC_RA_V17_DEV_SIZE;
        uint8_t *blob = (uint8_t *)calloc(1U, sz);
        KC_CHECK(blob != NULL);
        blob[0] = 1U;
        kc_test_ra_wr_u32(blob + 32U, 1U);
        kc_test_ra_wr_u32(blob + 36U, 2U);
        kc_test_ra_init_mod(blob + KC_RA_V17_BASE_SIZE, "Mixed");
        kc_test_ra_wr_f64(blob + KC_RA_V17_BASE_SIZE + 4984U, -6.3411);
        uint8_t *d0 = blob + KC_RA_V17_BASE_SIZE + KC_RA_V17_MOD_SIZE;
        kc_test_ra_init_dev(d0, "M7", "Mixed", "HID\\VID_3434&PID_D028&MI_00", false, 0);
        kc_test_ra_init_dev(d0 + KC_RA_V17_DEV_SIZE, "Logitech", "Mixed", "HID\\VID_046D&PID_C092", false, 0);
        KC_CHECK(kc_ra_parse_driver_blob(blob, sz, 1, 7, 0, &lv));
        KC_CHECK(lv.live_read_ok && lv.state == KC_RA_DRV_ACTIVE);
        KC_CHECK(!lv.m7_only_scope && lv.other_enabled_devices == 1U && lv.m7_enabled_devices == 1U);
        KC_CHECK(!kc_ra_live_matches_aim(&lv, &target, true));
        free(blob);
    }

    /* 9. input_dpi cancels output_dpi -> IDENTITY_1TO1; output smoothing -> ACTIVE */
    {
        size_t sz = KC_RA_V17_BASE_SIZE + KC_RA_V17_MOD_SIZE;
        uint8_t *blob = (uint8_t *)calloc(1U, sz);
        KC_CHECK(blob != NULL);
        kc_test_ra_wr_i32(blob + 4U, 1600);
        kc_test_ra_wr_u32(blob + 32U, 1U);
        uint8_t *m0 = blob + KC_RA_V17_BASE_SIZE;
        kc_test_ra_init_mod(m0, "NormDPI");
        kc_test_ra_wr_f64(m0 + 4952U, 1600.0);
        KC_CHECK(kc_ra_parse_driver_blob(blob, sz, 1, 7, 0, &lv));
        KC_CHECK(lv.live_read_ok && lv.state == KC_RA_DRV_IDENTITY_1TO1);
        KC_CHECK(fabs(lv.effective_sens_mult - 1.0) < 1e-6);

        kc_test_ra_wr_f64(m0 + 4944U, 2.0); /* output_speed_smooth_halflife */
        KC_CHECK(kc_ra_parse_driver_blob(blob, sz, 1, 7, 0, &lv));
        KC_CHECK(lv.live_read_ok && lv.state == KC_RA_DRV_ACTIVE && lv.has_output_smoothing);
        free(blob);
    }

    /* 10. Malformed, truncated, unsupported versions, oversized counts & NaN */
    {
        uint8_t base[KC_RA_V17_BASE_SIZE];
        memset(base, 0, sizeof(base));
        KC_CHECK(!kc_ra_parse_driver_blob(NULL, 0U, 1, 7, 0, &lv) && lv.state == KC_RA_DRV_UNSUPPORTED_VER);
        KC_CHECK(!kc_ra_parse_driver_blob(base, 12U, 1, 7, 0, &lv) && lv.state == KC_RA_DRV_UNSUPPORTED_VER);
        KC_CHECK(!kc_ra_parse_driver_blob(base, sizeof(base), 1, 6, 1, &lv) && lv.state == KC_RA_DRV_UNSUPPORTED_VER);
        KC_CHECK(!kc_ra_parse_driver_blob(base, sizeof(base), 2, 0, 0, &lv) && lv.state == KC_RA_DRV_UNSUPPORTED_VER);

        kc_test_ra_wr_u32(base + 32U, 999999U);
        KC_CHECK(!kc_ra_parse_driver_blob(base, sizeof(base), 1, 7, 0, &lv) && lv.state == KC_RA_DRV_UNSUPPORTED_VER);

        kc_test_ra_wr_u32(base + 32U, 1U);
        KC_CHECK(!kc_ra_parse_driver_blob(base, sizeof(base), 1, 7, 0, &lv) && lv.state == KC_RA_DRV_UNSUPPORTED_VER);

        /* NaN rotation */
        size_t sz = KC_RA_V17_BASE_SIZE + KC_RA_V17_MOD_SIZE;
        uint8_t *blob = (uint8_t *)calloc(1U, sz);
        KC_CHECK(blob != NULL);
        kc_test_ra_wr_u32(blob + 32U, 1U);
        uint8_t *m0 = blob + KC_RA_V17_BASE_SIZE;
        kc_test_ra_init_mod(m0, "NaNProf");
        double nan_val = nan("");
        kc_test_ra_wr_f64(m0 + 4984U, nan_val);
        KC_CHECK(!kc_ra_parse_driver_blob(blob, sz, 1, 7, 0, &lv) && !lv.live_read_ok &&
                 lv.state == KC_RA_DRV_UNSUPPORTED_VER);
        free(blob);
    }
}

static void test_studio_drafts(void) {
    kc_studio_settings base = {0};
    base.dpi.stage_count = 2;
    base.dpi.values[0] = 800;
    base.dpi.values[1] = 1600;
    base.poll.stage_count = 1;
    base.poll.stage_codes[0] = 1;
    kc_studio_settings draft = base;
    draft.dpi.values[0] = 1200;
    draft.poll.stage_codes[0] = 2;
    draft.sensor.motion_sync = true;
    unsigned dirty = kc_draft_difference(&base, &draft, 0);
    KC_CHECK(dirty == (DPI_EDIT | POLL_EDIT | SENSOR_EDIT));

    /* A polling write finishes while a later DPI edit is pending. */
    kc_studio_settings fresh = base;
    fresh.poll = draft.poll;
    KC_CHECK(!kc_draft_merge(&base, &draft, &fresh, 0, &dirty));
    KC_CHECK(dirty == (DPI_EDIT | SENSOR_EDIT));
    fresh.dpi.values[0] = 1000;
    KC_CHECK(kc_draft_merge(&base, &draft, &fresh, 0, &dirty) == DPI_EDIT);
    KC_CHECK(dirty == (DPI_EDIT | SENSOR_EDIT));
    fresh.dpi = draft.dpi;
    KC_CHECK(!kc_draft_merge(&base, &draft, &fresh, 0, &dirty));
    KC_CHECK(dirty == SENSOR_EDIT);

    fresh.sensor.scroll_reverse = !base.sensor.scroll_reverse;
    KC_CHECK(!kc_draft_merge(&base, &draft, &fresh, 0, &dirty));
    KC_CHECK(draft.sensor.scroll_reverse == fresh.sensor.scroll_reverse && draft.sensor.motion_sync);
    draft.sensor.lod = 2;
    base.sensor.lod = 1;
    fresh.sensor.lod = 3;
    KC_CHECK(kc_draft_merge(&base, &draft, &fresh, 0, &dirty) == SENSOR_EDIT);

    /* Ignore inactive slots and unrelated calibration fields. */
    draft = base;
    draft.dpi.values[4] = 3200;
    draft.dpi.values_y[0] = 400;
    draft.dpi.active_stage[1] = 1;
    draft.sensor.lod_count = 3;
    KC_CHECK(!kc_draft_difference(&base, &draft, 0));
    KC_CHECK(kc_draft_difference(&base, &draft, 1) == DPI_EDIT);
    draft.dpi.xy_independent[0] = true;
    KC_CHECK(kc_draft_difference(&base, &draft, 0) == DPI_EDIT);

    draft = base;
    draft.dpi.values[0] = 1600;
    draft.dpi.values[1] = 800;
    draft.dpi.active_stage[0] = 1;
    kc_m7_sort_dpi_stages(&draft.dpi, 0);
    KC_CHECK(!kc_draft_difference(&base, &draft, 0));
    draft = base;
    draft.poll.has_separate = base.poll.has_separate = true;
    draft.poll.wireless_count = base.poll.wireless_count = 1;
    draft.poll.wireless_codes[0] = 3;
    KC_CHECK(kc_draft_difference(&base, &draft, 1) == POLL_EDIT);
    draft.poll.wireless_count = 255;
    KC_CHECK(kc_draft_difference(&base, &draft, 1) == POLL_EDIT);
    KC_CHECK(kc_draft_difference(&base, &draft, 3) == 63);
    draft = base;
    draft.sensor.angle = -4;
    draft.sleep = 25;
    draft.debounce = 5;
    KC_CHECK(kc_draft_difference(&base,&draft,0)==(SLEEP_EDIT|ANGLE_EDIT|DEBOUNCE_EDIT));
}

static void test_trial_recovery(void) {
    kc_trial_record r = {0};
    kc_trial_target t = {0};
    t.vid = 1;
    t.pid = 2;
    kc_m7_dpi_config_t original = {0};
    original.stage_count = 1;
    original.values[0] = 800;
    original.max_dpi = 30000;
    original.step_dpi = 50;
    kc_m7_dpi_config_t proposed = original;
    proposed.values[0] = 1600;
    KC_CHECK(!kc_trial_begin(&r, &t, &original, &proposed));
    wcscpy(t.serial, L"test-device-1");
    KC_CHECK(!kc_trial_begin(&r, &t, &original, &original));
    KC_CHECK(kc_trial_begin(&r, &t, &original, &proposed));
    KC_CHECK(!kc_trial_begin(&r, &t, &original, &proposed));
    KC_CHECK(kc_trial_check(&r, &t, &original) == KC_TRIAL_ORIGINAL);
    kc_trial_reading observed = kc_trial_check(&r, &t, &proposed);
    KC_CHECK(observed == KC_TRIAL_PROPOSED);
    KC_CHECK(kc_trial_decide(TRIAL_START, observed) == TRIAL_COUNTDOWN);
    KC_CHECK(kc_trial_seconds(16000,1000) == 15 && kc_trial_seconds(16000,15999) == 1);
    KC_CHECK(!kc_trial_seconds(16000,16000) && !kc_trial_seconds(16000,90000));
    KC_CHECK(kc_trial_decide(TRIAL_KEEP, observed) == TRIAL_ACCEPT);
    KC_CHECK(kc_trial_decide(TRIAL_REVERT, observed) == TRIAL_PAUSE);
    KC_CHECK(kc_trial_decide(TRIAL_REVERT, KC_TRIAL_ORIGINAL) == TRIAL_FINISH);
    /* A restored journal never authorizes unattended writes. */
    kc_trial_record restored;
    memcpy(&restored, &r, sizeof(r));
    KC_CHECK(kc_trial_decide(TRIAL_IDLE, kc_trial_check(&restored,&t,&proposed)) == TRIAL_ASK);
    KC_CHECK(kc_trial_decide(TRIAL_IDLE, KC_TRIAL_ORIGINAL) == TRIAL_FINISH);
    for (unsigned i = 0; i < 8; ++i) {
        kc_trial_target other = t;
        switch (i) {
        case 0: other.serial[0] = 0; break;
        case 1: other.serial[0] = L'X'; break;
        case 2: other.profile++; break;
        case 3: other.link++; break;
        case 4: other.firmware++; break;
        case 5: other.mode++; break;
        case 6: other.protocol++; break;
        default: other.revision[0] = '2'; break;
        }
        observed = kc_trial_check(&r, &other, &proposed);
        KC_CHECK(observed == KC_TRIAL_UNCERTAIN);
        KC_CHECK(kc_trial_decide(TRIAL_LIVE, observed) == TRIAL_PAUSE);
        KC_CHECK(kc_trial_decide(TRIAL_IDLE, observed) == TRIAL_PAUSE);
    }
    proposed.values[0] = 3200;
    KC_CHECK(kc_trial_check(&r, &t, &proposed) == KC_TRIAL_UNCERTAIN);
}

/* A mouse that can fail, change behind our back or switch profile while sections are written. */
typedef struct {
    kc_studio_settings now;
    unsigned slot, writes;
    unsigned fail_write, fail_silent; /* sections that error out, or accept a write and ignore it */
} fake_mouse;
static kc_write_outcome fake_apply(fake_mouse *m, const kc_batch *b, unsigned bit, const kc_studio_settings *want) {
    if (m->slot != b->slot) return KC_WRITE_NOT_SENT;
    m->writes++;
    if (m->fail_write & bit) return KC_WRITE_UNCERTAIN;
    if (!(m->fail_silent & bit)) kc_settings_copy(&m->now, want, bit);
    return kc_draft_difference(&m->now, want, 0) & bit ? KC_WRITE_UNCERTAIN : KC_WRITE_CONFIRMED;
}
/* The same order of steps as the app: take a part, write it, settle the draft with the revision that was sent. */
static void fake_run(fake_mouse *m, kc_batch *b, kc_draft *d) {
    unsigned bit;
    while ((bit = kc_batch_take(b)) != 0) {
        kc_studio_settings sent = d->edit;
        kc_write_outcome out = fake_apply(m, b, bit, &sent);
        kc_batch_result(b, out);
        if (out == KC_WRITE_CONFIRMED)
            for (unsigned i = 0; i < KC_SECTIONS; ++i)
                if (bit == (1u << i)) kc_draft_confirm(d, bit, b->revision[i], &m->now);
    }
}

static void test_batch_apply(void) {
    kc_studio_settings now = {0};
    now.dpi.stage_count = 1;
    now.dpi.values[0] = 800;
    now.poll.stage_count = 1;
    now.debounce = 4;
    now.sleep = 10;
    kc_studio_settings edit = now;
    edit.dpi.values[0] = 1600;
    edit.debounce = 6;
    edit.sleep = 20;
    uint32_t clock = 0;
    kc_draft d = {0};
    KC_CHECK(kc_draft_edit(&d, &now, &edit, 0, &clock, 100) == (DPI_EDIT | DEBOUNCE_EDIT | SLEEP_EDIT));
    KC_CHECK(clock == 3 && d.revision[0] && d.revision[3] && d.revision[4] && !d.revision[1]);
    KC_CHECK(!kc_draft_edit(&d, &now, &edit, 0, &clock, 200) && clock == 3);
    KC_CHECK(kc_draft_time(&d) == 100 && kc_draft_valid(&d));

    /* The second of three sections fails: only the first is cleared, the third is never attempted. */
    kc_draft first = d;
    fake_mouse m = {0};
    m.now = now;
    m.fail_write = DEBOUNCE_EDIT;
    kc_batch b;
    kc_batch_start(&b, d.dirty, 1, 0, 0, 5);
    memcpy(b.revision, d.revision, sizeof(b.revision));
    fake_run(&m, &b, &d);
    KC_CHECK(m.writes == 2 && !b.running && kc_batch_valid(&b));
    KC_CHECK(b.confirmed == DPI_EDIT && b.uncertain == DEBOUNCE_EDIT && b.waiting == SLEEP_EDIT);
    KC_CHECK(kc_batch_left(&b) == (DEBOUNCE_EDIT | SLEEP_EDIT));
    KC_CHECK(d.dirty == (DEBOUNCE_EDIT | SLEEP_EDIT) && d.edit.debounce == 6 && d.edit.sleep == 20);
    /* A fresh read shows the uncertain section never changed, or that it did after all. */
    kc_batch later = b;
    kc_batch_recheck(&later, 0, DEBOUNCE_EDIT);
    KC_CHECK(!later.uncertain && later.waiting == (DEBOUNCE_EDIT | SLEEP_EDIT));
    later = b;
    kc_batch_recheck(&later, DEBOUNCE_EDIT, 0);
    KC_CHECK(later.confirmed == (DPI_EDIT | DEBOUNCE_EDIT) && later.waiting == SLEEP_EDIT);
    KC_CHECK(kc_batch_valid(&later));

    /* A write that is accepted but ignored is caught by the readback. */
    d = first;
    memset(&m, 0, sizeof(m));
    m.now = now;
    m.fail_silent = DPI_EDIT;
    kc_batch_start(&b, d.dirty, 1, 0, 0, 5);
    memcpy(b.revision, d.revision, sizeof(b.revision));
    fake_run(&m, &b, &d);
    KC_CHECK(m.writes == 1 && b.uncertain == DPI_EDIT && !b.confirmed && d.dirty == first.dirty);

    /* A switch on the mouse itself stops the batch before anything reaches the wrong profile. */
    d = first;
    memset(&m, 0, sizeof(m));
    m.now = now;
    kc_batch_start(&b, d.dirty, 1, 0, 0, 5);
    memcpy(b.revision, d.revision, sizeof(b.revision));
    (void)kc_batch_take(&b);
    m.slot = 2;
    kc_batch_result(&b, fake_apply(&m, &b, DPI_EDIT, &d.edit));
    KC_CHECK(!m.writes && !kc_batch_take(&b) && b.waiting == b.planned && d.dirty == first.dirty);

    /* An edit made while the write is in flight survives the late result. */
    d = first;
    kc_batch_start(&b, DPI_EDIT, 1, 0, 0, 5);
    memcpy(b.revision, d.revision, sizeof(b.revision));
    KC_CHECK(kc_batch_take(&b) == DPI_EDIT);
    kc_studio_settings sent = d.edit, newer = d.edit;
    newer.dpi.values[0] = 3200;
    KC_CHECK(kc_draft_edit(&d, &now, &newer, 0, &clock, 300) == DPI_EDIT);
    kc_studio_settings fresh = now;
    fresh.dpi = sent.dpi;
    kc_batch_result(&b, KC_WRITE_CONFIRMED);
    kc_draft_confirm(&d, DPI_EDIT, b.revision[0], &fresh);
    KC_CHECK((d.dirty & DPI_EDIT) && d.edit.dpi.values[0] == 3200 && d.original.dpi.values[0] == 1600);
    kc_draft_confirm(&d, DPI_EDIT, d.revision[0], &fresh);
    KC_CHECK(!(d.dirty & DPI_EDIT) && (d.dirty & SLEEP_EDIT));

    /* A cable pulled in the middle of a write leaves that section uncertain and the rest unattempted. */
    kc_batch_start(&b, 0U | DPI_EDIT | POLL_EDIT | SLEEP_EDIT | KC_PART_LED, 1, 0, 0, 5);
    KC_CHECK(kc_batch_take(&b) == DPI_EDIT && !kc_batch_take(&b));
    kc_batch_result(&b, KC_WRITE_CONFIRMED);
    KC_CHECK(kc_batch_take(&b) == POLL_EDIT);
    kc_batch_stop(&b);
    KC_CHECK(b.uncertain == POLL_EDIT && b.waiting == (0U | SLEEP_EDIT | KC_PART_LED) && b.confirmed == DPI_EDIT);
    KC_CHECK(kc_batch_valid(&b));
    b.waiting |= DPI_EDIT;
    KC_CHECK(!kc_batch_valid(&b));
    d = first;
    d.edit.dpi.stage_count = 9;
    KC_CHECK(!kc_draft_valid(&d));
    kc_draft_discard(&first, DPI_EDIT);
    KC_CHECK(first.dirty == (DEBOUNCE_EDIT | SLEEP_EDIT));
}

static void test_workspaces(void) {
    static kc_spaces s, copy;
    kc_spaces_default(&s);
    KC_CHECK(s.count == 3 && s.space[0].id == 1 && s.space[2].id == 3 && s.current == 1);
    KC_CHECK(kc_spaces_repair(&s));
    unsigned char order[KC_CARDS];
    unsigned hidden;
    kc_space_read(&s.space[0], order, &hidden);
    KC_CHECK(order[0] == 0 && order[1] == 8 && !hidden);

    /* IDs survive deletion and are not handed out again. */
    kc_space *w = kc_spaces_add(&s, true, L"Fourth");
    KC_CHECK(w && w->id == 4 && s.current == 4);
    KC_CHECK(kc_spaces_remove(&s, 4) && s.current == 1 && s.count == 3);
    w = kc_spaces_add(&s, false, L"Fifth");
    KC_CHECK(w && w->id == 5);
    KC_CHECK(kc_spaces_remove(&s, 1) && s.space[0].id == 2 && s.current == 5);
    KC_CHECK(!kc_spaces_remove(&s, 1));
    s.current = 99; /* the last workspace is gone */
    KC_CHECK(kc_spaces_current(&s) == &s.space[0] && s.current == 2);
    while (kc_spaces_add(&s, false, L"More")) {}
    KC_CHECK(s.count == KC_SPACES);

    /* Cards from a newer version keep their place through an edit, a reset and a repair. */
    kc_spaces_default(&s);
    w = &s.space[0];
    memmove(&w->card[3], &w->card[2], (w->cards - 2) * sizeof(w->card[0]));
    w->card[2].id = 41;
    w->card[2].hidden = 7;
    w->cards++;
    copy = s;
    KC_CHECK(kc_spaces_repair(&s) && !memcmp(&copy, &s, sizeof(s)));
    kc_space_read(w, order, &hidden);
    unsigned char swap = order[1];
    order[1] = order[2];
    order[2] = swap;
    kc_space_write(w, order, 1u << 5);
    KC_CHECK(w->cards == KC_CARDS + 1 && w->card[2].id == 41 && w->card[2].hidden == 7);
    KC_CHECK(w->card[1].id == order[1] + 1 && w->card[3].id == order[2] + 1);
    kc_space_read(w, order, &hidden);
    KC_CHECK(hidden == 1u << 5);
    kc_space_reset(w);
    KC_CHECK(w->card[2].id == 41 && w->card[0].id == 1 && w->card[1].id == 9);

    /* A file from an older version gains missing cards. Duplicates and shared IDs are repaired. */
    w->cards = 4;
    w->card[3].id = w->card[0].id;
    s.space[1].id = s.space[0].id;
    s.space[2].name[0] = 0;
    KC_CHECK(kc_spaces_repair(&s) && w->cards == KC_CARDS + 1);
    kc_space_read(w, order, &hidden);
    unsigned seen = 0;
    for (unsigned i = 0; i < KC_CARDS; ++i) seen |= 1u << order[i];
    KC_CHECK(seen == 511 && s.space[1].id != s.space[0].id && s.space[2].name[0]);
    kc_space_write(w, order, 511);
    kc_space_read(w, order, &hidden);
    KC_CHECK(!hidden); /* never an empty page */
    s.version = 5;
    KC_CHECK(!kc_spaces_repair(&s));

    /* The previous file keeps its names, order, visibility and selection. */
    static kc_spaces_v3 old;
    memset(&old, 0, sizeof(old));
    old.version = 3;
    old.count = 2;
    old.current = 1;
    old.accent = 2;
    old.subtabs[3] = 1;
    for (unsigned i = 0; i < 2; ++i)
        for (unsigned j = 0; j < KC_CARDS; ++j) old.spaces[i].order[j] = (unsigned char)(KC_CARDS - 1 - j);
    wcscpy(old.spaces[0].name, L"One");
    wcscpy(old.spaces[1].name, L"Two");
    old.spaces[1].hidden = 6;
    old.spaces[1].profile = 3;
    KC_CHECK(kc_spaces_upgrade(&s, &old) && kc_spaces_repair(&s));
    w = kc_spaces_current(&s);
    kc_space_read(w, order, &hidden);
    KC_CHECK(!wcscmp(w->name, L"Two") && w->profile == 3 && hidden == 6 && order[0] == 8 && order[8] == 0);
    KC_CHECK(s.accent == 2 && s.subtabs[3] == 1);
    old.spaces[0].order[0] = 3;
    copy = s;
    KC_CHECK(!kc_spaces_upgrade(&s, &old) && !memcmp(&copy, &s, sizeof(s)));

    /* Cards wrap first, then the page scrolls instead of clipping them. */
    kc_grid g = kc_grid_fit(9, 0, 900, 520, 12, 205, 118);
    KC_CHECK(g.columns == 3 && g.rows == 3 && g.content <= 520 && g.height > 118);
    g = kc_grid_fit(9, 0, 900, 300, 12, 205, 118);
    KC_CHECK(g.height == 118 && g.content == 3 * 130 - 12 && g.content > 300);
    g = kc_grid_fit(9, 2, 620, 520, 12, 205, 118);
    KC_CHECK(g.columns == 2 && g.rows == 5);
    g = kc_grid_fit(9, 1, 900, 520, 12, 205, 150);
    KC_CHECK(g.columns == 2 && g.content > 520);
    g = kc_grid_fit(0, 2, 100, 50, 12, 205, 118);
    KC_CHECK(g.columns == 1 && g.rows == 1);
}

static void test_recovery(void) {
    static kc_m7_profile_snapshot_t mouse, file;
    kc_m7_profile_snapshot_init(&mouse);
    mouse.captured_utc = 1;
    mouse.source_pid = 0xD04D;
    mouse.has_curve = mouse.has_scroll = mouse.has_enhance = mouse.has_led = true;
    mouse.curve.enabled = true;
    mouse.curve.point_count = 3;
    mouse.curve.mode = 1;
    mouse.curve.points[1].speed = 60;
    mouse.curve.points[1].gain = 16;
    mouse.curve.points[2].speed = 200;
    mouse.curve.points[2].gain = 40;
    mouse.scroll.enabled = true;
    mouse.scroll.window_ms = 300;
    mouse.led = true;
    static char json[65536];
    size_t len = 0;
    KC_CHECK(kc_m7_profile_to_json(&mouse, json, sizeof(json), &len));
    KC_CHECK(kc_m7_profile_from_json(json, len, &file));
    KC_CHECK(file.has_curve && file.curve.enabled && file.curve.point_count == 3 && file.curve.points[2].gain == 40);
    KC_CHECK(file.has_scroll && file.scroll.enabled && file.scroll.window_ms == 300);
    KC_CHECK(file.has_enhance && !file.wireless_enhance && file.has_led && file.led);

    kc_m7_features_t f = {0};
    f.dynamic_dpi_support = f.debounce_support = f.pair_key_support = f.angle_support = f.fps20k_support = true;
    file.base.polling.has_separate = mouse.base.polling.has_separate = false;
    kc_recovery_plan plan = kc_recovery_compare(&file, &mouse, &f, true);
    KC_CHECK(plan.in_file == (1u << KC_PARTS) - 1u && plan.supported == plan.in_file && !plan.differs);

    /* The same steps in another order are not a difference. */
    kc_m7_dpi_config_t steps = file.base.dpi;
    uint16_t first = file.base.dpi.values[0];
    file.base.dpi.values[0] = file.base.dpi.values[1];
    file.base.dpi.values[1] = first;
    for (int i = 0; i < 3; ++i)
        if (file.base.dpi.active_stage[i] < 2) file.base.dpi.active_stage[i] ^= 1U;
    KC_CHECK(!(kc_recovery_compare(&file, &mouse, &f, true).differs & DPI_EDIT));
    file.base.dpi.values[1] = (uint16_t)(first + 50);
    KC_CHECK(kc_recovery_compare(&file, &mouse, &f, true).differs == DPI_EDIT);
    file.base.dpi = steps;

    file.led = false;
    file.scroll.window_ms = 700;
    file.curve.points[1].gain = 20;
    file.wireless_enhance = true;
    file.base.key_debounce_ms[2] = 9;
    file.base.debounce_ms = 9;
    file.keys[4].fun_type = KC_M7_FUN_MOUSE;
    file.keys[4].mouse_code = KC_M7_MOUSE_RIGHT;
    plan = kc_recovery_compare(&file, &mouse, &f, true);
    KC_CHECK(plan.differs == (0U | DEBOUNCE_EDIT | KC_PART_KEY_DEBOUNCE | KC_PART_SCROLL | KC_PART_CURVE | KC_PART_WIRELESS |
                              KC_PART_LED | ((uint32_t)KC_PART_BUTTON << 4)));
    /* A setting whose current value was not read cannot be backed up, so it is not offered. */
    mouse.has_curve = false;
    mouse.has_led = false;
    f.debounce_support = false;
    plan = kc_recovery_compare(&file, &mouse, &f, false);
    KC_CHECK(plan.differs == (0U | DEBOUNCE_EDIT | KC_PART_SCROLL | KC_PART_WIRELESS));
    KC_CHECK((plan.in_file & KC_PART_CURVE) && !(plan.supported & (KC_PART_CURVE | KC_PART_BUTTONS)));
    /* A macro that never releases a key is refused. */
    file.keys[5].fun_type = KC_M7_FUN_MACRO;
    file.has_macro[5] = true;
    file.macros[5].event_count = 1;
    file.macros[5].events[0].kind = KC_M7_MEV_KEY;
    file.macros[5].events[0].value = 4;
    file.macros[5].events[0].press = true;
    plan = kc_recovery_compare(&file, &mouse, &f, true);
    KC_CHECK(!(plan.in_file & ((uint32_t)KC_PART_BUTTON << 5)));

    /* Left click has to survive. */
    file.keys[0].fun_type = KC_M7_FUN_MOUSE;
    file.keys[0].mouse_code = KC_M7_MOUSE_RIGHT;
    KC_CHECK(!kc_recovery_keeps_left_click(&file, &mouse, KC_PART_BUTTON, false));
    file.keys[1].fun_type = KC_M7_FUN_MOUSE;
    file.keys[1].mouse_code = KC_M7_MOUSE_LEFT;
    KC_CHECK(!kc_recovery_keeps_left_click(&file, &mouse, KC_PART_BUTTON, false));
    KC_CHECK(kc_recovery_keeps_left_click(&file, &mouse, KC_PART_BUTTON * 3, false));
    KC_CHECK(!kc_recovery_keeps_left_click(&file, &mouse, KC_PART_BUTTON * 3, true));
    KC_CHECK(kc_recovery_keeps_left_click(&file, &mouse, DPI_EDIT, true));

    /* Older exports have no optional settings, and one damaged value does not reject the file. */
    char *part = strstr(json, "\"battery_led\":1");
    KC_CHECK(part != NULL);
    if (part) memcpy(part, "\"unknown_xx\":1", 14);
    KC_CHECK(kc_m7_profile_from_json(json, len, &file) && !file.has_led && file.has_curve);
    part = strstr(json, "[200,40]");
    KC_CHECK(part != NULL);
    if (part) memcpy(part, "[200,99]", 8);
    KC_CHECK(kc_m7_profile_from_json(json, len, &file) && !file.has_curve && file.has_scroll);
    mouse.captured_utc = 0;
    KC_CHECK(kc_m7_profile_to_json(&mouse, json, sizeof(json), &len));
    KC_CHECK(kc_m7_profile_from_json(json, len, &file) && !file.has_scroll && !file.has_curve && file.import_groups);
}

static kc_m7_macro_event_t key_step(uint16_t hid, bool press) {
    return (kc_m7_macro_event_t){KC_M7_MEV_KEY, press, hid};
}
static kc_m7_macro_event_t wait_step(uint16_t ms) {
    return (kc_m7_macro_event_t){KC_M7_MEV_DELAY, false, ms};
}
static bool step_order(const kc_m7_macro_t *m, const char *order) {
    if (m->event_count != strlen(order)) return false;
    for (unsigned i = 0; i < m->event_count; ++i)
        if (m->events[i].value != (uint16_t)(order[i] - '0')) return false;
    return true;
}

static void test_key_board(void) {
    size_t names = 0, keys = 0;
    const kc_m7_hid_key_desc_t *name = kc_m7_hid_keys(&names);
    const kc_board_key *key = kc_board_keys(&keys);
    KC_CHECK(names == keys);
    for (size_t i = 0; i < names; ++i) KC_CHECK(kc_board_find(name[i].hid_code) >= 0); /* every key can be chosen */
    KC_CHECK(kc_board_find(0) == -1 && kc_board_find(50) == -1);
    for (size_t i = 0; i < keys; ++i) {
        KC_CHECK(key[i].x + key[i].w <= KC_BOARD_WIDE && key[i].y + key[i].h <= KC_BOARD_TALL);
        for (size_t k = i + 1U; k < keys; ++k)
            KC_CHECK(key[i].hid != key[k].hid && (key[i].x + key[i].w <= key[k].x || key[k].x + key[k].w <= key[i].x ||
                                              key[i].y + key[i].h <= key[k].y || key[k].y + key[k].h <= key[i].y));
    }
    static const int way[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (size_t start = 0; start < keys; ++start) { /* arrows lead from every key to every other one */
        bool seen[256] = {false};
        int queue[256], head = 0, tail = 0;
        queue[tail++] = (int)start;
        seen[start] = true;
        while (head < tail) {
            int at = queue[head++];
            for (int w = 0; w < 4; ++w) {
                int to = kc_board_next(at, way[w][0], way[w][1]);
                KC_CHECK(to >= 0 && to < (int)keys);
                if (to < 0 || seen[to]) continue;
                seen[to] = true;
                queue[tail++] = to;
            }
        }
        KC_CHECK(tail == (int)keys);
    }
    static const struct {
        uint8_t from, to;
        int dx, dy;
    } step[] = {{4, 22, 1, 0},   {22, 4, -1, 0},  {4, 57, -1, 0}, {57, 57, -1, 0}, {40, 92, 1, 0},  {82, 77, 0, -1},
                {82, 81, 0, 1},  {44, 230, 1, 0}, {58, 104, 0, -1}, {41, 53, 0, 1}, {53, 41, 0, -1}, {99, 88, 1, 0}};
    for (size_t i = 0; i < sizeof(step) / sizeof(step[0]); ++i)
        KC_CHECK(key[kc_board_next(kc_board_find(step[i].from), step[i].dx, step[i].dy)].hid == step[i].to);
    KC_CHECK(kc_board_next(-1, 1, 0) == -1);
}

static void test_macro_edits(void) {
    static kc_m7_macro_t m, full;
    bool picked[KC_STEPS] = {false};
    m.event_count = 5;
    for (unsigned i = 0; i < 5; ++i) m.events[i] = wait_step((uint16_t)i);

    /* Any group moves as one block and keeps its order. */
    picked[0] = true;
    KC_CHECK(kc_macro_move(&m, picked, 4) == 3 && step_order(&m, "12304"));
    picked[0] = false;
    picked[3] = true;
    KC_CHECK(kc_macro_move(&m, picked, 0) == 0 && step_order(&m, "01234"));
    KC_CHECK(kc_macro_move(&m, picked, 3) == -1 && kc_macro_move(&m, picked, 4) == -1 && kc_macro_move(&m, picked, 6) == -1);
    picked[1] = true;
    KC_CHECK(kc_macro_move(&m, picked, 5) == 3 && step_order(&m, "02413"));
    picked[1] = false;
    picked[4] = true;
    KC_CHECK(kc_macro_move(&m, picked, 1) == 1 && step_order(&m, "01324"));
    memset(picked, 0, sizeof(picked));
    KC_CHECK(kc_macro_move(&m, picked, 0) == -1);
    m.events[2] = wait_step(2);
    m.events[3] = wait_step(3);

    kc_m7_macro_event_t two[] = {wait_step(8), wait_step(9)};
    KC_CHECK(kc_macro_insert(&m, 1, two, 2) && step_order(&m, "0891234"));
    KC_CHECK(kc_macro_insert(&m, 7, two, 1) && step_order(&m, "08912348"));
    KC_CHECK(!kc_macro_insert(&m, 9, two, 1) && !kc_macro_insert(&m, 0, two, 0));
    picked[0] = picked[2] = picked[7] = true;
    KC_CHECK(kc_macro_remove(&m, picked) == 3 && step_order(&m, "81234"));
    full.event_count = KC_STEPS - 1;
    KC_CHECK(!kc_macro_insert(&full, 0, two, 2) && full.event_count == KC_STEPS - 1);
    KC_CHECK(kc_macro_insert(&full, KC_STEPS - 1, two, 1) && full.event_count == KC_STEPS);

    /* Moving by one keeps the distance between steps, and a step at the end stays put. */
    memset(picked, 0, sizeof(picked));
    picked[0] = picked[2] = picked[3] = true;
    KC_CHECK(kc_macro_nudge(&m, picked, true) && step_order(&m, "82314") && picked[0] && picked[1] && picked[2] && !picked[3]);
    KC_CHECK(!kc_macro_nudge(&m, picked, true) && step_order(&m, "82314"));
    KC_CHECK(kc_macro_nudge(&m, picked, false) && step_order(&m, "18234") && !picked[0] && picked[3]);
    KC_CHECK(kc_macro_nudge(&m, picked, false) && !kc_macro_nudge(&m, picked, false) && step_order(&m, "14823"));
    static const unsigned back[] = {8, 1, 2, 3, 4};
    for (unsigned i = 0; i < 5; ++i) m.events[i] = wait_step((uint16_t)back[i]);

    /* What an undo changed, as one range. */
    static kc_m7_macro_t was;
    unsigned first = 99;
    was = m;
    KC_CHECK(kc_macro_changed(&was, &m, &first) == 0 && first == 5);
    KC_CHECK(kc_macro_insert(&m, 2, two, 2) && kc_macro_changed(&was, &m, &first) == 2 && first == 2);
    KC_CHECK(kc_macro_changed(&m, &was, &first) == 0 && first == 2);
}

static void test_macro_pairs(void) {
    static kc_m7_macro_t m;
    uint8_t why[KC_STEPS];
    int16_t mate[KC_STEPS];
    bool picked[KC_STEPS] = {false, false, true};
    m.event_count = 4;
    m.events[0] = key_step(4, true);
    m.events[1] = wait_step(50);
    m.events[2] = key_step(4, false);
    m.events[3] = (kc_m7_macro_event_t){KC_M7_MEV_MOUSE_SCROLL, false, 1};
    KC_CHECK(!kc_macro_pairs(&m, mate, why) && kc_macro_balanced(&m) && !kc_macro_repair(&m));
    KC_CHECK(mate[0] == 2 && mate[2] == 0 && mate[1] == -1 && mate[3] == -1);

    /* Moving a release in front of its press names both steps, and repair puts one release back. */
    KC_CHECK(kc_macro_move(&m, picked, 0) == 0 && !kc_macro_balanced(&m));
    KC_CHECK(kc_macro_pairs(&m, mate, why) == 2 && why[0] == KC_STEP_NOT_PRESSED && why[1] == KC_STEP_NOT_RELEASED);
    m.events[3] = m.events[1];
    KC_CHECK(kc_macro_pairs(&m, mate, why) == 3 && why[3] == KC_STEP_REPEATED && mate[1] == -1);
    KC_CHECK(kc_macro_repair(&m) == 3 && m.event_count == 3 && kc_macro_balanced(&m));
    KC_CHECK(m.events[0].press && m.events[1].value == 50 && !m.events[2].press && m.events[2].value == 4);

    /* Held keys are let go in reverse order. The same code on a key and a button are two things. */
    m.event_count = 3;
    m.events[0] = key_step(224, true);
    m.events[1] = key_step(1, true);
    m.events[2] = (kc_m7_macro_event_t){KC_M7_MEV_MOUSE_BTN, true, 1};
    KC_CHECK(kc_macro_repair(&m) == 3 && m.event_count == 6 && kc_macro_balanced(&m));
    KC_CHECK(m.events[3].kind == KC_M7_MEV_MOUSE_BTN && m.events[4].value == 1 && m.events[5].value == 224);

    static kc_m7_macro_t full;
    full.event_count = KC_STEPS;
    for (unsigned i = 0; i < KC_STEPS; ++i) full.events[i] = wait_step(1);
    full.events[7] = key_step(5, true);
    KC_CHECK(kc_macro_repair(&full) == -1 && full.event_count == KC_STEPS && full.events[KC_STEPS - 1].kind == KC_M7_MEV_DELAY);
    KC_CHECK(!kc_macro_balanced(NULL) && !kc_macro_repair(NULL));
}

static void test_macro_timing(void) {
    static kc_m7_macro_t m, other;
    uint32_t at[KC_STEPS + 1];
    m.loop_count = 1;
    m.event_count = 6;
    m.events[0] = key_step(224, true);
    m.events[1] = wait_step(30);
    m.events[2] = key_step(6, true);
    m.events[3] = wait_step(400);
    m.events[4] = key_step(6, false);
    m.events[5] = key_step(224, false);
    KC_CHECK(kc_macro_times(&m, at) == 430 && at[2] == 30 && at[3] == 30 && at[4] == 430 && at[6] == 430);
    m.fixed_delay_ms = 10;
    KC_CHECK(kc_macro_times(&m, at) == 40 && at[1] == 10 && at[2] == 10 && at[4] == 20 && at[6] == 40);

    /* Only what the mouse stores counts. A fixed interval drops the delays. */
    other = m;
    strcpy(other.name, "Other name");
    KC_CHECK(kc_macro_retime(&other, NULL, KC_DELAY_REMOVE, 0) == 2 && other.event_count == 4 && kc_macro_same(&m, &other));
    m.fixed_delay_ms = other.fixed_delay_ms = 0;
    KC_CHECK(!kc_macro_same(&m, &other) && !kc_macro_same(&m, NULL));
    other = m;
    other.loop_mode = 1;
    KC_CHECK(!kc_macro_same(&m, &other));

    other = m;
    KC_CHECK(kc_macro_retime(&other, NULL, KC_DELAY_SCALE, 50) == 2 && other.events[1].value == 15 && other.events[3].value == 200);
    KC_CHECK(kc_macro_retime(&other, NULL, KC_DELAY_LIMIT, 100) == 1 && other.events[1].value == 15 && other.events[3].value == 100);
    KC_CHECK(kc_macro_retime(&other, NULL, KC_DELAY_SCALE, 0) == 2 && other.events[1].value == 1);
    KC_CHECK(kc_macro_retime(&other, NULL, KC_DELAY_SET, 90000) == 2 && other.events[3].value == KC_DELAY_MOST);
    KC_CHECK(kc_macro_retime(&other, NULL, KC_DELAY_SCALE, 1000) == 0);
    bool picked[KC_STEPS] = {false};
    picked[0] = picked[3] = true;
    KC_CHECK(kc_macro_retime(&other, picked, KC_DELAY_SET, 20) == 1 && other.events[1].value == KC_DELAY_MOST && other.events[3].value == 20);
    KC_CHECK(kc_macro_retime(&other, picked, KC_DELAY_REMOVE, 0) == 1 && other.event_count == 5 && other.events[0].press);

    /* Ctrl spans the C tap, so the two need separate lanes. A later key can reuse the first one. */
    kc_macro_bar bars[KC_STEPS];
    unsigned lanes = 0;
    KC_CHECK(kc_macro_bars(&m, bars, &lanes) == 2 && lanes == 2);
    KC_CHECK(bars[0].first == 0 && bars[0].last == 5 && bars[0].lane == 0 && bars[1].first == 2 && bars[1].last == 4 && bars[1].lane == 1);
    kc_m7_macro_event_t more[] = {{KC_M7_MEV_MOUSE_SCROLL, true, 1}, key_step(7, true), wait_step(5), key_step(9, false)};
    KC_CHECK(kc_macro_insert(&m, 6, more, 4) && kc_macro_bars(&m, bars, &lanes) == 5 && lanes == 2);
    KC_CHECK(bars[2].first == 6 && bars[2].last == 6 && bars[2].lane == 0 && bars[3].last == 9 && bars[4].first == 9 && bars[4].lane == 1);
}

static void test_macro_typing(void) {
    const kc_macro_char text[] = {{4, true, false}, {5, true, false}, {6, false, false}, {8, false, true}, {8, true, false}};
    const kc_m7_macro_event_t want[] = {
        key_step(225, true),  key_step(4, true),    key_step(4, false),  wait_step(10),       key_step(5, true),
        key_step(5, false),   wait_step(10),        key_step(225, false), key_step(6, true),  key_step(6, false),
        wait_step(10),        key_step(230, true),  key_step(8, true),   key_step(8, false),  wait_step(10),
        key_step(230, false), key_step(225, true),  key_step(8, true),   key_step(8, false),  key_step(225, false)};
    enum { N = sizeof(want) / sizeof(want[0]) };
    kc_m7_macro_event_t out[KC_STEPS];
    KC_CHECK(kc_macro_type(text, 5, 10, out, KC_STEPS) == N);
    for (unsigned i = 0; i < N; ++i)
        KC_CHECK(out[i].kind == want[i].kind && out[i].press == want[i].press && out[i].value == want[i].value);
    KC_CHECK(kc_macro_type(text, 5, 0, out, KC_STEPS) == N - 4 && kc_macro_type(text, 0, 10, out, KC_STEPS) == 0);
    for (unsigned cap = 0; cap < N; ++cap) KC_CHECK(kc_macro_type(text, 5, 10, out, cap) == -1);
    KC_CHECK(kc_macro_type(text, 5, 10, out, N) == N);

    /* Every key in the list maps to a scan code and back, so a recording names the key that was pressed. */
    size_t count = 0;
    const kc_m7_hid_key_desc_t *keys = kc_m7_hid_keys(&count);
    for (size_t i = 0; i < count; ++i) {
        unsigned scan = kc_hid_to_scan(keys[i].hid_code);
        KC_CHECK(scan && kc_scan_to_hid(scan & 0xFFU, scan > 0xFFU) == keys[i].hid_code);
    }
    KC_CHECK(kc_scan_to_hid(0x15, false) == 28 && kc_scan_to_hid(0x2C, false) == 29); /* Y and Z by position */
    KC_CHECK(kc_scan_to_hid(0x1C, true) == 88 && kc_scan_to_hid(0x47, false) == 95 && kc_scan_to_hid(0x47, true) == 74);
    KC_CHECK(!kc_scan_to_hid(0, false) && !kc_scan_to_hid(0xFF, false) && !kc_scan_to_hid(0x01, true) && !kc_hid_to_scan(0));
}

static void test_aim_history(void) {
    static kc_aim_log log;
    kc_aim_run r;
    memset(&r, 0, sizeof(r));
    log.version = 2;
    r.setup.dpi = r.setup.dpi_y = 800;
    r.setup.polling = 1000;
    r.setup.pointer_speed = 10;
    r.setup.precision = 1;
    r.setup.accel = 1;
    r.setup.sensor = 1;
    r.setup.mode = 2;
    r.accuracy = 60;
    r.time_ms = 400;
    kc_aim_add(&log, &r);
    r.accuracy = 70;
    kc_aim_add(&log, &r);
    kc_aim_run other = r;
    other.setup.dpi = other.setup.dpi_y = 1600;
    other.accuracy = 99;
    kc_aim_add(&log, &other);
    other = r;
    other.test = 1;
    other.accuracy = 98;
    kc_aim_add(&log, &other);
    r.accuracy = 80;
    kc_aim_add(&log, &r);
    KC_CHECK(log.count == 5 && kc_aim_difference(&log.run[0], &log.run[2]) == KC_AIM_DPI);
    KC_CHECK(kc_aim_difference(&log.run[0], &log.run[1]) == KC_AIM_TEST);
    kc_aim_summary s = kc_aim_compare(&log, 0);
    KC_CHECK(s.count == 3 && s.best == 0 && s.previous == 3 && fabs(s.mean_accuracy - 70.0) < 1e-9);
    s = kc_aim_compare(&log, 2);
    KC_CHECK(s.count == 1 && s.previous < 0 && s.best == 2);
    other = r;
    other.setup.pointer_speed = 12;
    other.setup.polling = 8000;
    KC_CHECK(kc_aim_difference(&r, &other) == KC_AIM_POLLING); /* raw movement ignores the pointer speed */
    other = r;
    other.setup.accel = 2;
    other.setup.accel_ratio = 1500;
    KC_CHECK(kc_aim_difference(&r, &other) == KC_AIM_ACCEL);
    kc_aim_run turned = other;
    turned.setup.rotation = 36150;
    KC_CHECK(kc_aim_difference(&other, &turned) == KC_AIM_ACCEL);
    other.setup.accel = 0;
    KC_CHECK(kc_aim_difference(&r, &other) == KC_AIM_UNKNOWN);
    memset(&other.setup, 0, sizeof(other.setup));
    other.setup.dpi = other.setup.dpi_y = 800; /* saved before the other details were recorded */
    KC_CHECK(kc_aim_difference(&r, &other) & KC_AIM_UNKNOWN);
    KC_CHECK(!kc_aim_difference(&other, &other));
    for (unsigned i = 0; i < KC_AIM_RUNS + 9; ++i) kc_aim_add(&log, &r);
    KC_CHECK(log.count == KC_AIM_RUNS);
    KC_CHECK(kc_aim_compare(&log, KC_AIM_RUNS).count == 0);
}

static void test_screen_layout(void) {
    const kc_box desk[] = {{0, 0, 2560, 1440}, {-1920, 200, 0, 1280}};
    kc_box out[2], remote, area = {0, 0, 400, 120};
    for (unsigned edge = 0; edge <= 4; ++edge) {
        KC_CHECK(kc_layout_fit(desk, 2, 3840, 2160, edge, area, 6, out, &remote));
        const kc_box *all[] = {&out[0], &out[1], &remote};
        for (unsigned i = 0; i < 3; ++i)
            KC_CHECK(all[i]->left >= 0 && all[i]->top >= 0 && all[i]->right <= 400 && all[i]->bottom <= 120 &&
                     all[i]->right > all[i]->left && all[i]->bottom > all[i]->top);
        KC_CHECK(out[1].right <= out[0].left + 1);
        if (edge == 1) KC_CHECK(remote.right <= out[1].left);
        if (edge == 2 || !edge) KC_CHECK(remote.left >= out[0].right);
        if (edge == 3) KC_CHECK(remote.bottom <= out[0].top);
        if (edge == 4) KC_CHECK(remote.top >= out[0].bottom);
    }
    KC_CHECK(kc_layout_fit(desk, 2, 0, 0, 2, area, 6, out, &remote)); /* unknown size */
    KC_CHECK(!kc_layout_fit(desk, 0, 1920, 1080, 2, area, 6, out, &remote));
    KC_CHECK(kc_layout_edge(desk, 2, -3000, 700) == 1 && kc_layout_edge(desk, 2, 9000, 700) == 2);
    KC_CHECK(kc_layout_edge(desk, 2, 300, -900) == 3 && kc_layout_edge(desk, 2, 300, 4000) == 4);
    KC_CHECK(kc_layout_edge(desk, 2, 300, 700) == 0);
    /* Only the display at the outer boundary can be crossed. */
    KC_CHECK(kc_layout_reaches(desk, 2, 0, 2) && !kc_layout_reaches(desk, 2, 1, 2));
    KC_CHECK(kc_layout_reaches(desk, 2, 1, 1) && !kc_layout_reaches(desk, 2, 1, 3) && kc_layout_reaches(desk, 2, 0, 4));
}

int main(void) {
    test_batch_apply();
    test_workspaces();
    test_recovery();
    test_key_board();
    test_macro_edits();
    test_macro_pairs();
    test_macro_timing();
    test_macro_typing();
    test_aim_history();
    test_screen_layout();
    test_trial_recovery();
    test_studio_drafts();
    kc_m7_macro_t macro={0};
    macro.event_count=1;
    macro.events[0].kind=KC_M7_MEV_KEY;
    macro.events[0].value=4;
    macro.events[0].press=true;
    KC_CHECK(!kc_macro_balanced(&macro));
    macro.events[1]=macro.events[0];
    macro.events[1].press=false;
    macro.event_count=2;
    KC_CHECK(kc_macro_balanced(&macro));
    kc_m7_profile_snapshot_t original, observed;
    kc_m7_profile_snapshot_init(&original);
    original.keys[2].fun_type = KC_M7_FUN_MACRO;
    original.has_macro[2] = true;
    original.macros[2] = macro;
    observed = original;
    observed.macros[2].name[0] = 'X';
    KC_CHECK(kc_profile_bindings_match(&original, &observed));
    observed.macros[2].events[0].value++;
    KC_CHECK(!kc_profile_bindings_match(&original, &observed));
    observed = original;
    observed.has_macro[2] = false;
    KC_CHECK(!kc_profile_bindings_match(&original, &observed));
    observed = original;
    observed.keys[1].button_index++;
    KC_CHECK(!kc_profile_bindings_match(&original, &observed));
    macro.events[1].kind=KC_M7_MEV_MOUSE_BTN;
    KC_CHECK(!kc_macro_balanced(&macro));
    test_build_and_parse_report();
    test_recv_state_and_model_lookup();
    test_charging_cadence_full_alert_and_drain();
    test_battery_protector_and_calibration();
    test_semver_and_manifest_parser();
    test_path_helpers();
    test_score_candidate_ranking();
    test_backoff_and_clamps();
    test_low_battery_hysteresis_and_charging();
    test_cli_parsers_and_json_escape();
    test_glyph_bbox_and_premul_blit();
    test_m7_live_golden_packets();
    test_m7_encoders_sorting_and_ack();
    test_m7_macro_chunking_and_json_roundtrip();
    test_aim_calib_and_rawaccel();
    test_v210_core_regressions();
    test_v220_features();
    test_v230_features();
    test_led_colors_and_osd_ipc();
    test_v240_launcher_parity();
    test_dpi_slider_mapping();
    test_dpi_30k_and_fps20k_contracts();
    test_v260_hardening_regressions();
    test_rawaccel_live_parser();
    printf("All keychron core tests passed.\n");
    return 0;
}

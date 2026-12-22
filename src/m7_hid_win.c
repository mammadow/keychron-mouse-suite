#include "m7_hid_win.h"

#include <hidsdi.h>
#include <stdio.h>
#include <string.h>

#define KC_M7_TIMEOUT_MS 1000U
#define KC_M7_RETRIES    3U

static void kc_m7_set_err(wchar_t err[192], const wchar_t *msg) {
    if (!err) {
        return;
    }
    wcsncpy(err, msg ? msg : L"HID error", 191);
    err[191] = L'\0';
}

static bool kc_m7_is_cancelled(const kc_m7_hid_t *dev) {
    return dev && dev->cancel_event &&
           WaitForSingleObject(dev->cancel_event, 0) == WAIT_OBJECT_0;
}

static bool kc_m7_ov_write(HANDLE h, const uint8_t *buf, DWORD len, HANDLE io_ev, HANDLE cancel_ev) {
    ResetEvent(io_ev);
    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    ov.hEvent = io_ev;

    DWORD wr = 0U;
    if (WriteFile(h, buf, len, &wr, &ov)) {
        return wr == len;
    }
    if (GetLastError() != ERROR_IO_PENDING) {
        return false;
    }
    HANDLE waits[2] = {io_ev, cancel_ev};
    DWORD nw = cancel_ev ? 2U : 1U;
    DWORD wres = WaitForMultipleObjects(nw, waits, FALSE, 500U);
    if (wres == WAIT_OBJECT_0) {
        return GetOverlappedResult(h, &ov, &wr, FALSE) && wr == len;
    }
    CancelIoEx(h, &ov);
    GetOverlappedResult(h, &ov, &wr, TRUE);
    return false;
}

static int kc_m7_ov_read(HANDLE h,
                         uint8_t *buf,
                         DWORD len,
                         DWORD timeout_ms,
                         HANDLE io_ev,
                         HANDLE cancel_ev,
                         DWORD *out_bytes) {
    *out_bytes = 0U;
    ResetEvent(io_ev);
    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    ov.hEvent = io_ev;

    DWORD rd = 0U;
    if (ReadFile(h, buf, len, &rd, &ov)) {
        *out_bytes = rd;
        return 0;
    }
    if (GetLastError() != ERROR_IO_PENDING) {
        return -1;
    }
    HANDLE waits[2] = {io_ev, cancel_ev};
    DWORD nw = cancel_ev ? 2U : 1U;
    DWORD wres = WaitForMultipleObjects(nw, waits, FALSE, timeout_ms);
    if (wres == WAIT_OBJECT_0) {
        if (GetOverlappedResult(h, &ov, &rd, FALSE)) {
            *out_bytes = rd;
            return 0;
        }
        return -1;
    }
    CancelIoEx(h, &ov);
    if (GetOverlappedResult(h, &ov, &rd, TRUE) && rd > 0U) {
        *out_bytes = rd;
        return 0;
    }
    if (wres == WAIT_OBJECT_0 + 1U) {
        return -2;
    }
    return (wres == WAIT_TIMEOUT) ? 1 : -1;
}

void kc_m7_hid_init(kc_m7_hid_t *dev, HANDLE cancel_event) {
    if (!dev) {
        return;
    }
    memset(dev, 0, sizeof(*dev));
    dev->target_vid = KEYCHRON_VID;
    dev->target_pid = 0U;
    dev->target_interface = -1;
    dev->cancel_event = cancel_event;
    dev->io_event = CreateEventW(NULL, TRUE, FALSE, NULL);
}

void kc_m7_hid_set_target(kc_m7_hid_t *dev, uint16_t vid, uint16_t pid, int interface_num) {
    if (!dev) {
        return;
    }
    uint16_t nv = (vid != 0U) ? vid : KEYCHRON_VID;
    int ni = (interface_num >= 0 && interface_num <= 255) ? interface_num : -1;
    if (dev->target_vid != nv || dev->target_pid != pid || dev->target_interface != ni) {
        dev->target_vid = nv;
        dev->target_pid = pid;
        dev->target_interface = ni;
        dev->connected = false;
        dev->proto_detected = false;
        dev->proto = KC_PROTO_8K;
    }
}

void kc_m7_hid_close(kc_m7_hid_t *dev) {
    if (!dev) {
        return;
    }
    if (dev->io_event) {
        CloseHandle(dev->io_event);
        dev->io_event = NULL;
    }
    dev->connected = false;
}

static bool kc_m7_ensure_event(kc_m7_hid_t *dev) {
    if (!dev) {
        return false;
    }
    if (!dev->io_event) {
        dev->io_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    }
    return dev->io_event != NULL;
}

static HANDLE kc_m7_open_device(kc_m7_hid_t *dev, kc_hid_status_t *out_st) {
    *out_st = KC_HID_OK;
    uint16_t tv = (dev->target_vid != 0U) ? dev->target_vid : KEYCHRON_VID;
    uint16_t tp = dev->target_pid;
    int ti = dev->target_interface;
    if (!dev->connected || dev->dev_info.path[0] == L'\0') {
        if (!kc_hid_find_best_device(tv, tp, ti, &dev->dev_info)) {
            *out_st = KC_HID_NOT_FOUND;
            return INVALID_HANDLE_VALUE;
        }
        dev->connected = true;
        dev->work_mode = (dev->dev_info.pid == KEYCHRON_RECEIVER_PID) ? 1U : 0U;
        dev->proto_detected = false;
        dev->proto = KC_PROTO_8K;
    }

    HANDLE h = CreateFileW(dev->dev_info.path,
                           GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL,
                           OPEN_EXISTING,
                           FILE_FLAG_OVERLAPPED,
                           NULL);
    if (h == INVALID_HANDLE_VALUE) {
        /* Refresh discovery once in case USB/dongle path changed. */
        dev->connected = false;
        dev->proto_detected = false;
        dev->proto = KC_PROTO_8K;
        memset(&dev->cached_base, 0, sizeof(dev->cached_base));
        if (!kc_hid_find_best_device(tv, tp, ti, &dev->dev_info)) {
            *out_st = KC_HID_NOT_FOUND;
            return INVALID_HANDLE_VALUE;
        }
        h = CreateFileW(dev->dev_info.path,
                        GENERIC_READ | GENERIC_WRITE,
                        FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL,
                        OPEN_EXISTING,
                        FILE_FLAG_OVERLAPPED,
                        NULL);
        if (h == INVALID_HANDLE_VALUE) {
            *out_st = KC_HID_OPEN_FAILED;
            return INVALID_HANDLE_VALUE;
        }
        dev->connected = true;
        dev->work_mode = (dev->dev_info.pid == KEYCHRON_RECEIVER_PID) ? 1U : 0U;
    }
    if (dev->required_serial) {
        wchar_t serial[128] = {0};
        if (!HidD_GetSerialNumberString(h, serial, sizeof(serial)) || serial[127] ||
            !serial[0] || wcscmp(serial, dev->required_serial)) {
            CloseHandle(h);
            *out_st = KC_HID_OPEN_FAILED;
            return INVALID_HANDLE_VALUE;
        }
    }
    return h;
}

typedef enum kc_pkt_match {
    KC_PKT_IGNORE = 0,
    KC_PKT_OK = 1,
    KC_PKT_ERR = 2
} kc_pkt_match_t;

typedef kc_pkt_match_t (*kc_m7_matcher_fn)(const uint8_t *buf, size_t len, void *ctx);
typedef void (*kc_m7_reset_attempt_fn)(void *ctx);

static kc_hid_status_t kc_m7_transact_unlocked(kc_m7_hid_t *dev,
                                               HANDLE h,
                                               const uint8_t *tx,
                                               size_t tx_len,
                                               kc_m7_matcher_fn matcher,
                                               kc_m7_reset_attempt_fn reset_cb,
                                               void *ctx,
                                               uint8_t *out_rx,
                                               size_t rx_cap,
                                               size_t *out_rx_len,
                                               uint8_t *out_ack_status,
                                               uint32_t retries) {
    if (!dev || !tx || !matcher || !kc_m7_ensure_event(dev)) {
        return KC_HID_IO_ERROR;
    }
    if (out_rx_len) {
        *out_rx_len = 0U;
    }
    if (out_rx && rx_cap > 0U) {
        memset(out_rx, 0, rx_cap);
    }
    if (out_ack_status) {
        *out_ack_status = 0U;
    }

    uint16_t in_len = kc_clamp_report_len(dev->dev_info.input_report_len);
    uint16_t out_len = kc_clamp_report_len(dev->dev_info.output_report_len);
    uint8_t tx_buf[KC_HID_MAX_REPORT];
    uint8_t rx_buf[KC_HID_MAX_REPORT];
    memset(tx_buf, 0, sizeof(tx_buf));
    if (tx_len > sizeof(tx_buf) || tx_len > (size_t)out_len) {
        return KC_HID_IO_ERROR;
    }
    memcpy(tx_buf, tx, tx_len);
    kc_m7_adapt_req_for_proto(tx_buf, tx_len, dev->proto);

    kc_hid_status_t final_st = KC_HID_TIMEOUT;

    for (uint32_t attempt = 0U; attempt < retries; ++attempt) {
        if (kc_m7_is_cancelled(dev)) {
            final_st = KC_HID_CANCELLED;
            break;
        }
        if (reset_cb) {
            reset_cb(ctx);
        }
        HidD_FlushQueue(h);
        if (!kc_m7_ov_write(h, tx_buf, (DWORD)out_len, dev->io_event, dev->cancel_event)) {
            final_st = kc_m7_is_cancelled(dev) ? KC_HID_CANCELLED : KC_HID_IO_ERROR;
            break;
        }

        ULONGLONG deadline = GetTickCount64() + KC_M7_TIMEOUT_MS;
        for (;;) {
            if (kc_m7_is_cancelled(dev)) {
                final_st = KC_HID_CANCELLED;
                break;
            }
            ULONGLONG now = GetTickCount64();
            if (now >= deadline) {
                final_st = KC_HID_TIMEOUT;
                break;
            }
            ULONGLONG rem = deadline - now;
            DWORD slice = (rem > 250ULL) ? 250U : (DWORD)rem;
            DWORD rd = 0U;
            int rres = kc_m7_ov_read(h, rx_buf, (DWORD)in_len, slice, dev->io_event, dev->cancel_event, &rd);
            if (rres == -2) {
                final_st = KC_HID_CANCELLED;
                break;
            }
            if (rres == -1) {
                final_st = KC_HID_IO_ERROR;
                break;
            }
            if (rres == 1) {
                continue;
            }
            kc_pkt_match_t m = matcher(rx_buf, (size_t)rd, ctx);
            if (m == KC_PKT_OK) {
                if (out_rx && rx_cap > 0U) {
                    size_t cpy = ((size_t)rd < rx_cap) ? (size_t)rd : rx_cap;
                    memset(out_rx, 0, rx_cap);
                    memcpy(out_rx, rx_buf, cpy);
                    if (out_rx_len) {
                        *out_rx_len = cpy;
                    }
                } else if (out_rx_len) {
                    *out_rx_len = (size_t)rd;
                }
                final_st = KC_HID_OK;
                break;
            }
            if (m == KC_PKT_ERR) {
                if (out_ack_status && rd >= 3U) {
                    *out_ack_status = rx_buf[2];
                }
                final_st = KC_HID_IO_ERROR;
                break;
            }
        }

        if (final_st == KC_HID_OK || final_st == KC_HID_CANCELLED || final_st == KC_HID_IO_ERROR) {
            break;
        }
        if (attempt + 1U < retries) {
            if (dev->cancel_event) {
                if (WaitForSingleObject(dev->cancel_event, 60U) == WAIT_OBJECT_0) {
                    final_st = KC_HID_CANCELLED;
                    break;
                }
            } else {
                Sleep(60U);
            }
        }
    }

    return final_st;
}

static kc_hid_status_t kc_m7_transact_handle(kc_m7_hid_t *dev,
                                             HANDLE h,
                                             const uint8_t *tx,
                                             size_t tx_len,
                                             kc_m7_matcher_fn matcher,
                                             kc_m7_reset_attempt_fn reset_cb,
                                             void *ctx,
                                             uint8_t *out_rx,
                                             size_t rx_cap,
                                             size_t *out_rx_len,
                                             uint8_t *out_ack_status,
                                             uint32_t retries) {
    kc_hid_status_t lock_st = KC_HID_OK;
    if (dev && dev->transaction_thread == GetCurrentThreadId())
        return kc_m7_transact_unlocked(dev, h, tx, tx_len, matcher, reset_cb, ctx, out_rx, rx_cap,
                                       out_rx_len, out_ack_status, retries);
    HANDLE bus_mtx = kc_hid_lock_vendor_bus_ex(3000U, dev ? dev->cancel_event : NULL, &lock_st);
    if (!bus_mtx) {
        return lock_st;
    }
    kc_hid_status_t final_st = kc_m7_transact_unlocked(
        dev, h, tx, tx_len, matcher, reset_cb, ctx, out_rx, rx_cap, out_rx_len, out_ack_status, retries);
    kc_hid_unlock_vendor_bus(bus_mtx);
    return final_st;
}

typedef struct kc_cmd_match_ctx {
    uint8_t cmd;
    uint8_t alt_cmd; /* 0 = unused */
    bool accept_e4_ok;
    bool reject_e4_err;
    bool allow_cmd_echo;
    int8_t sub_idx; /* >= 0 filters buf[2] == sub_idx on cmd packet */
} kc_cmd_match_ctx_t;

static bool kc_cmd_matches(const kc_cmd_match_ctx_t *ctx, uint8_t op) {
    return op == ctx->cmd || (ctx->alt_cmd != 0U && op == ctx->alt_cmd);
}

static kc_pkt_match_t kc_match_standard(const uint8_t *buf, size_t len, void *raw_ctx) {
    const kc_cmd_match_ctx_t *ctx = (const kc_cmd_match_ctx_t *)raw_ctx;
    if (!buf || len < 3U) {
        return KC_PKT_IGNORE;
    }
    uint8_t status = 0U, ack_cmd = 0U;
    if (kc_m7_parse_ack(buf, len, &status, &ack_cmd) && kc_cmd_matches(ctx, ack_cmd)) {
        if (status == 0U && ctx->accept_e4_ok) {
            return KC_PKT_OK;
        }
        if (status != 0U && ctx->reject_e4_err) {
            return KC_PKT_ERR;
        }
        return KC_PKT_IGNORE;
    }
    if ((buf[0] == KEYCHRON_REPORT_ID_RESP || buf[0] == KEYCHRON_REPORT_ID_INFO_RESP) &&
        kc_cmd_matches(ctx, buf[1]) && ctx->allow_cmd_echo) {
        if (ctx->sub_idx >= 0 && (len < 3U || (int)buf[2] != ctx->sub_idx)) {
            return KC_PKT_IGNORE;
        }
        return KC_PKT_OK;
    }
    return KC_PKT_IGNORE;
}

static kc_hid_status_t kc_m7_send_cmd_alt(kc_m7_hid_t *dev,
                                          const uint8_t *tx,
                                          size_t tx_len,
                                          uint8_t expect_cmd,
                                          uint8_t alt_cmd,
                                          bool accept_e4_ack,
                                          bool allow_cmd_echo,
                                          int8_t sub_idx,
                                          uint8_t *out_rx,
                                          size_t rx_cap,
                                          wchar_t err[192],
                                          const wchar_t *op_label) {
    if (!dev || !tx || tx_len == 0U) {
        kc_m7_set_err(err, L"Invalid M7 command parameters.");
        return KC_HID_IO_ERROR;
    }
    kc_hid_status_t st = KC_HID_IO_ERROR;
    uint8_t ack_st = 0U;
    for (int pass = 0; pass < 2; ++pass) {
        bool was_connected = dev->connected;
        HANDLE h = kc_m7_open_device(dev, &st);
        if (h == INVALID_HANDLE_VALUE) {
            kc_m7_set_err(err, kc_hid_status_text_w(st));
            return st;
        }
        kc_cmd_match_ctx_t ctx = {expect_cmd, alt_cmd, accept_e4_ack, true, allow_cmd_echo, sub_idx};
        ack_st = 0U;
        st = kc_m7_transact_handle(dev, h, tx, tx_len, kc_match_standard, NULL, &ctx,
                                   out_rx, rx_cap, NULL, &ack_st, KC_M7_RETRIES);
        CloseHandle(h);
        if (st == KC_HID_OK || st == KC_HID_CANCELLED || ack_st != 0U) {
            break;
        }
        dev->connected = false;
        if (pass == 0 && was_connected && (st == KC_HID_IO_ERROR || st == KC_HID_TIMEOUT)) {
            continue;
        }
        break;
    }
    if (st == KC_HID_OK && err) {
        err[0] = L'\0';
    } else if (st != KC_HID_OK && err) {
        if (ack_st != 0U) {
            _snwprintf(err, 192, L"%ls rejected by mouse (status 0x%02X).",
                       op_label ? op_label : L"Command", (unsigned)ack_st);
            err[191] = L'\0';
        } else {
            _snwprintf(err, 192, L"%ls failed: %ls",
                       op_label ? op_label : L"Command", kc_hid_status_text_w(st));
            err[191] = L'\0';
        }
    }
    return st;
}

static kc_hid_status_t kc_m7_send_cmd_once(kc_m7_hid_t *dev,
                                           const uint8_t *tx,
                                           size_t tx_len,
                                           uint8_t expect_cmd,
                                           bool accept_e4_ack,
                                           bool allow_cmd_echo,
                                           int8_t sub_idx,
                                           uint8_t *out_rx,
                                           size_t rx_cap,
                                           wchar_t err[192],
                                           const wchar_t *op_label);

typedef struct kc_n4k_match_ctx {
    uint8_t cmd;
    int b3;
    uint8_t payload[64];
    bool ok;
} kc_n4k_match_ctx_t;

static kc_pkt_match_t kc_match_n4k(const uint8_t *buf, size_t len, void *raw_ctx) {
    kc_n4k_match_ctx_t *ctx = (kc_n4k_match_ctx_t *)raw_ctx;
    if (!buf || !ctx || (len != 64U && len != 65U)) {
        return KC_PKT_IGNORE;
    }
    const uint8_t *p = (len == 65U && buf[0] == 0x00U) ? (buf + 1U) : buf;
    if (!kc_n4k_verify_checksum(p)) {
        return KC_PKT_IGNORE;
    }
    uint8_t expect_op = (ctx->cmd >= 64U) ? ctx->cmd : (ctx->cmd & 0x3FU);
    uint8_t got_op = (ctx->cmd >= 64U) ? p[0] : (p[0] & 0x3FU);
    if (got_op != expect_op) {
        return KC_PKT_IGNORE;
    }
    if (ctx->b3 >= 0 && (int)p[3] != ctx->b3) {
        return KC_PKT_IGNORE;
    }
    memcpy(ctx->payload, p, 64U);
    ctx->ok = true;
    return KC_PKT_OK;
}

static kc_hid_status_t kc_n4k_transact_handle(kc_m7_hid_t *dev,
                                              HANDLE h,
                                              const uint8_t pkt[64],
                                              uint8_t expect_cmd,
                                              int expect_b3,
                                              uint8_t out_pkt[64],
                                              uint32_t retries) {
    if (!dev || !pkt || !kc_m7_ensure_event(dev)) {
        return KC_HID_IO_ERROR;
    }
    uint16_t out_len = kc_clamp_report_len(dev->dev_info.output_report_len);
    if (out_len != 64U && out_len != 65U) {
        return KC_HID_IO_ERROR;
    }
    uint8_t frame[KC_HID_MAX_REPORT];
    size_t flen = (size_t)out_len;
    memset(frame, 0, sizeof(frame));
    if (flen == 65U) {
        frame[0] = 0x00U;
        memcpy(frame + 1, pkt, 64U);
    } else {
        memcpy(frame, pkt, 64U);
    }

    kc_n4k_match_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.cmd = expect_cmd;
    ctx.b3 = expect_b3;

    kc_hid_status_t st = kc_m7_transact_handle(dev, h, frame, flen, kc_match_n4k, NULL, &ctx,
                                               NULL, 0U, NULL, NULL, retries);
    if (st == KC_HID_OK && ctx.ok && out_pkt) {
        memcpy(out_pkt, ctx.payload, 64U);
    } else if (st == KC_HID_OK && !ctx.ok) {
        st = KC_HID_IO_ERROR;
    }
    return st;
}

static kc_hid_status_t kc_n4k_send_and_save(kc_m7_hid_t *dev,
                                            const uint8_t pkt[64],
                                            uint8_t expect_cmd,
                                            int expect_b3,
                                            wchar_t err[192],
                                            const wchar_t *op_label) {
    kc_hid_status_t st = KC_HID_IO_ERROR;
    for (int pass = 0; pass < 2; ++pass) {
        bool was_conn = dev->connected;
        HANDLE h = kc_m7_open_device(dev, &st);
        if (h == INVALID_HANDLE_VALUE) {
            kc_m7_set_err(err, kc_hid_status_text_w(st));
            return st;
        }
        uint8_t ack_pkt[64];
        st = kc_n4k_transact_handle(dev, h, pkt, expect_cmd, expect_b3, ack_pkt, KC_M7_RETRIES);
        if (st == KC_HID_OK) {
            uint8_t save_pkt[64];
            kc_n4k_build_save_req(save_pkt, dev->work_mode);
            (void)kc_n4k_transact_handle(dev, h, save_pkt, 10U, 1, NULL, 2U);
        }
        CloseHandle(h);
        if (st == KC_HID_OK || st == KC_HID_CANCELLED) {
            break;
        }
        dev->connected = false;
        if (pass == 0 && was_conn && (st == KC_HID_IO_ERROR || st == KC_HID_TIMEOUT)) {
            continue;
        }
        break;
    }
    if (st == KC_HID_OK && err) {
        err[0] = L'\0';
    } else if (st != KC_HID_OK && err) {
        _snwprintf(err, 192, L"%ls failed: %ls",
                   op_label ? op_label : L"Command", kc_hid_status_text_w(st));
        err[191] = L'\0';
    } else if (err) {
        err[0] = L'\0';
    }
    return st;
}

static bool kc_n4k_fw_at_least(const char *ver, uint32_t want_maj, uint32_t want_min) {
    kc_semver_t sv;
    if (!ver || !kc_parse_semver(ver, &sv)) {
        return false;
    }
    return (sv.major > want_maj) || (sv.major == want_maj && sv.minor >= want_min);
}

static kc_hid_status_t kc_n4k_read_all_on_handle(kc_m7_hid_t *dev, HANDLE h, kc_m7_full_state_t *out) {
    uint8_t tx[64];
    uint8_t rx[64];
    kc_hid_status_t st = KC_HID_TIMEOUT;

    kc_n4k_build_fw_req(tx, dev->work_mode);
    st = kc_n4k_transact_handle(dev, h, tx, 0U, 0, rx, 2U);
    if (st != KC_HID_OK) {
        return st;
    }
    (void)kc_n4k_parse_fw_resp(rx, out->mouse_fw, sizeof(out->mouse_fw));
    out->dev_info.vid = dev->dev_info.vid;
    out->dev_info.pid = dev->dev_info.pid;

    if (out->link == KC_LINK_24G) {
        kc_n4k_build_fw_req(tx, 0U);
        if (kc_n4k_transact_handle(dev, h, tx, 0U, 0, rx, 2U) == KC_HID_OK) {
            (void)kc_n4k_parse_fw_resp(rx, out->dongle_fw, sizeof(out->dongle_fw));
        }
    }

    kc_n4k_build_power_req(tx, dev->work_mode);
    st = kc_n4k_transact_handle(dev, h, tx, 1U, 1, rx, KC_M7_RETRIES);
    if (st != KC_HID_OK) {
        return st;
    }

    uint16_t nvid = (uint16_t)(((uint16_t)rx[7] << 8U) | rx[6]);
    uint8_t pct = 0U, prof = 0U, rate_max = 4U;
    bool chg = false, conn = false;
    uint16_t npid = 0U;
    bool looks_nordic = (nvid == KEYCHRON_VID);
    if (!looks_nordic) {
        uint8_t probe_tx[64];
        uint8_t probe_rx[64];
        kc_nordic_build_system_get_req(probe_tx, dev->work_mode);
        if (kc_n4k_transact_handle(dev, h, probe_tx, 4U, 3, probe_rx, 1U) == KC_HID_OK) {
            looks_nordic = true;
        }
    }
    if (looks_nordic &&
        kc_nordic_parse_power_resp(rx, &nvid, &npid, &conn, &pct, &chg, &prof, NULL, NULL, &rate_max)) {
        dev->proto = KC_PROTO_8K_NORDIC;
        dev->proto_detected = true;
        out->proto = KC_PROTO_8K_NORDIC;
        out->paired_vid = nvid ? nvid : dev->dev_info.vid;
        out->paired_pid = npid ? npid : dev->dev_info.pid;
        out->paired_connected = conn || (out->link == KC_LINK_USB);
    } else if (kc_4k_parse_power_resp(rx, &pct, &chg, &prof, &rate_max)) {
        dev->proto = KC_PROTO_4K;
        dev->proto_detected = true;
        out->proto = KC_PROTO_4K;
        out->paired_vid = dev->dev_info.vid;
        out->paired_pid = dev->dev_info.pid;
        out->paired_connected = (out->link == KC_LINK_USB);
        if (out->link == KC_LINK_24G) {
            kc_4k_build_recv_req(tx);
            if (kc_n4k_transact_handle(dev, h, tx, 64U, 0, rx, 2U) == KC_HID_OK) {
                uint16_t rpid = 0U;
                bool rconn = false;
                if (kc_4k_parse_recv_resp(rx, &rpid, &rconn)) {
                    out->paired_vid = KEYCHRON_VID;
                    if (rpid != 0U) out->paired_pid = rpid;
                    out->paired_connected = rconn;
                }
            }
        }
    } else {
        return KC_HID_IO_ERROR;
    }

    out->snap.base.battery_pct = pct;
    out->snap.base.charging = chg;
    out->snap.base.profile_current = prof;
    out->snap.base.profile_count = KC_M7_MAX_PROFILES;
    out->snap.base.active_work_mode = dev->work_mode;

    if (dev->proto == KC_PROTO_8K_NORDIC) {
        out->features.polling_gears_support = true;
        out->features.profile_support = true;
        out->features.sleep_support = true;
        out->features.fps20k_support = true;
        out->features.angle_support = true;
        out->features.dpi_separate_support = true;
        out->features.report_rate_separate_support = kc_n4k_fw_at_least(out->mouse_fw, 1U, 6U);

        kc_nordic_build_sensor_get_req(tx, dev->work_mode);
        st = kc_n4k_transact_handle(dev, h, tx, 4U, 1, rx, KC_M7_RETRIES);
        if (st != KC_HID_OK || !kc_nordic_parse_sensor_resp(rx, &out->snap.base)) {
            return (st == KC_HID_OK) ? KC_HID_IO_ERROR : st;
        }
        kc_nordic_build_system_get_req(tx, dev->work_mode);
        st = kc_n4k_transact_handle(dev, h, tx, 4U, 3, rx, KC_M7_RETRIES);
        if (st != KC_HID_OK ||
            !kc_nordic_parse_system_resp(rx, out->features.report_rate_separate_support, &out->snap.base)) {
            return (st == KC_HID_OK) ? KC_HID_IO_ERROR : st;
        }
    } else {
        out->features.profile_support = true;
        out->features.sleep_support = true;
        kc_4k_build_base_get_req(tx, dev->work_mode);
        st = kc_n4k_transact_handle(dev, h, tx, 4U, 1, rx, KC_M7_RETRIES);
        if (st != KC_HID_OK || !kc_4k_parse_base_resp(rx, &out->snap.base)) {
            return (st == KC_HID_OK) ? KC_HID_IO_ERROR : st;
        }
        if (rate_max >= 5U) {
            out->snap.base.polling.stage_count = 6U;
        }
    }

    dev->cached_base = out->snap.base;
    dev->cached_features = out->features;
    return KC_HID_OK;
}

static kc_hid_status_t kc_m7_send_cmd_once(kc_m7_hid_t *dev,
                                           const uint8_t *tx,
                                           size_t tx_len,
                                           uint8_t expect_cmd,
                                           bool accept_e4_ack,
                                           bool allow_cmd_echo,
                                           int8_t sub_idx,
                                           uint8_t *out_rx,
                                           size_t rx_cap,
                                           wchar_t err[192],
                                           const wchar_t *op_label) {
    return kc_m7_send_cmd_alt(dev, tx, tx_len, expect_cmd, 0U, accept_e4_ack, allow_cmd_echo,
                              sub_idx, out_rx, rx_cap, err, op_label);
}

/* Multi-packet macro read accumulator */
typedef struct kc_macro_rx_ctx {
    uint8_t raw[64U + (size_t)KC_M7_MAX_MACRO_EVENTS * 4U];
    size_t len;
    uint8_t expected_btn;
    uint8_t next_seq;
    bool is_short;
    bool overflowed;
} kc_macro_rx_ctx_t;

static void kc_macro_rx_reset_attempt(void *raw_ctx) {
    kc_macro_rx_ctx_t *ctx = (kc_macro_rx_ctx_t *)raw_ctx;
    if (!ctx) return;
    ctx->len = 0U;
    ctx->next_seq = 0U;
    ctx->is_short = false;
    ctx->overflowed = false;
}

static kc_pkt_match_t kc_match_macro_read(const uint8_t *buf, size_t len, void *raw_ctx) {
    kc_macro_rx_ctx_t *ctx = (kc_macro_rx_ctx_t *)raw_ctx;
    if (!buf || len < 4U ||
        (buf[0] != KEYCHRON_REPORT_ID_RESP && buf[0] != KEYCHRON_REPORT_ID_INFO_RESP)) {
        return KC_PKT_IGNORE;
    }
    uint8_t ack_st = 0U, ack_cmd = 0U;
    if (kc_m7_parse_ack(buf, len, &ack_st, &ack_cmd) && ack_cmd == KC_M7_CMD_MACRO_READ && ack_st != 0U) {
        return KC_PKT_ERR;
    }
    if (len < 6U) {
        return KC_PKT_IGNORE;
    }
    const uint8_t *r = buf + 1;
    if (r[0] == KC_M7_CMD_MACRO_READ) {
        if (r[1] != ctx->expected_btn) {
            return KC_PKT_IGNORE;
        }
        uint16_t body_len = (uint16_t)((uint16_t)r[3] | ((uint16_t)r[4] << 8));
        size_t avail = (len > 6U) ? (len - 6U) : 0U;
        if ((size_t)body_len > sizeof(ctx->raw)) {
            return KC_PKT_ERR;
        }
        size_t cpy = ((size_t)body_len < avail) ? (size_t)body_len : avail;
        memcpy(ctx->raw, &r[5], cpy);
        ctx->len = cpy;
        ctx->is_short = true;
        return KC_PKT_OK;
    }
    if (r[0] == KC_M7_CMD_LONG_CHUNK || r[0] == KC_M7_CMD_LONG_ACK) {
        uint8_t seq = (uint8_t)((r[1] >> 2) & 0x3FU);
        if (seq == 0U && ctx->next_seq == 0U) {
            ctx->len = 0U;
            ctx->overflowed = false;
        } else if (seq != ctx->next_seq) {
            return KC_PKT_ERR;
        }
        ctx->next_seq++;
        bool more = (r[1] & 1U) != 0U;
        size_t chunk_len = r[2];
        if (chunk_len > len - 4U) {
            return KC_PKT_ERR;
        }
        if (ctx->len + chunk_len > sizeof(ctx->raw)) {
            ctx->overflowed = true;
            return KC_PKT_ERR;
        }
        memcpy(ctx->raw + ctx->len, &r[3], chunk_len);
        ctx->len += chunk_len;
        ctx->is_short = false;
        return more ? KC_PKT_IGNORE : KC_PKT_OK;
    }
    return KC_PKT_IGNORE;
}

static kc_hid_status_t kc_m7_read_macro_on_handle(kc_m7_hid_t *dev,
                                                  HANDLE h,
                                                  uint8_t btn_idx,
                                                  kc_m7_macro_t *out_macro,
                                                  wchar_t err[192]) {
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    kc_m7_build_macro_get_req(tx, sizeof(tx), btn_idx);

    kc_macro_rx_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.expected_btn = btn_idx;
    uint8_t ack_st = 0U;
    kc_hid_status_t st = kc_m7_transact_handle(dev, h, tx, sizeof(tx),
                                               kc_match_macro_read, kc_macro_rx_reset_attempt, &ctx,
                                               NULL, 0U, NULL, &ack_st, KC_M7_RETRIES);
    if (st != KC_HID_OK || ctx.overflowed) {
        if (st == KC_HID_OK) st = KC_HID_IO_ERROR;
        kc_m7_set_err(err, ack_st ? L"Button has no macro stored." : kc_hid_status_text_w(st));
        return st;
    }
    const uint8_t *body = ctx.raw;
    size_t body_len = ctx.len;
    if (!ctx.is_short && body_len >= 6U &&
        (body[0] == KC_M7_CMD_MACRO_READ || body[0] == KC_M7_CMD_MACRO_WRITE)) {
        body += 5U;
        body_len -= 5U;
    }
    if (!kc_m7_decode_macro_body(body, body_len, out_macro)) {
        kc_m7_set_err(err, L"Invalid or empty macro payload from mouse.");
        return KC_HID_IO_ERROR;
    }
    if (out_macro->name[0] == '\0') {
        const kc_m7_button_desc_t *bd = kc_m7_find_button(btn_idx);
        snprintf(out_macro->name, sizeof(out_macro->name), "Mouse Macro (%s)",
                 bd ? bd->label : "Btn");
    }
    return KC_HID_OK;
}

kc_hid_status_t kc_m7_hid_read_all(kc_m7_hid_t *dev, kc_m7_full_state_t *out) {
    if (!dev || !out) {
        return KC_HID_IO_ERROR;
    }
    memset(out, 0, sizeof(*out));
    kc_m7_profile_snapshot_init(&out->snap);

    kc_hid_status_t st = KC_HID_OK;
    HANDLE h = kc_m7_open_device(dev, &st);
    if (h == INVALID_HANDLE_VALUE) {
        out->online = false;
        kc_m7_set_err(out->last_error, kc_hid_status_text_w(st));
        return st;
    }

    uint8_t tx[KEYCHRON_REPORT_SIZE];
    uint8_t rx[KC_HID_MAX_REPORT];
    size_t rx_len = 0U;
    uint8_t ack_st = 0U;

    out->link = (dev->dev_info.pid == KEYCHRON_RECEIVER_PID) ? KC_LINK_24G : KC_LINK_USB;
    if (out->link == KC_LINK_USB &&
        !HidD_GetSerialNumberString(h, out->usb_serial, sizeof(out->usb_serial)))
        out->usb_serial[0] = 0;
    dev->work_mode = (out->link == KC_LINK_24G) ? 1U : 0U;

    kc_mouse_proto_t guess = dev->proto_detected
        ? dev->proto
        : kc_guess_proto_for_pid(dev->dev_info.pid, dev->dev_info.usage_page);
    bool prefer_n4k = (guess == KC_PROTO_4K || guess == KC_PROTO_8K_NORDIC);
    if (prefer_n4k) {
        st = kc_n4k_read_all_on_handle(dev, h, out);
        CloseHandle(h);
        if (st == KC_HID_OK) {
            out->online = true;
            out->last_error[0] = L'\0';
        } else {
            dev->connected = false;
            out->online = false;
            kc_m7_set_err(out->last_error, kc_hid_status_text_w(st));
        }
        return st;
    }

    /* 1. Receiver state if connected via 2.4GHz Ultra-Link 8K */
    if (out->link == KC_LINK_24G) {
        kc_build_recv_state_report(tx, sizeof(tx), KEYCHRON_REPORT_SIZE);
        kc_cmd_match_ctx_t m3 = {KEYCHRON_CMD_RECV_STATE, 0U, false, true, true, -1};
        kc_hid_status_t r_st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m3,
                                                     rx, sizeof(rx), &rx_len, &ack_st, 2U);
        if (r_st == KC_HID_CANCELLED) {
            CloseHandle(h);
            return KC_HID_CANCELLED;
        }
        if (r_st == KC_HID_OK) {
            kc_parse_recv_state_response(rx, rx_len,
                                         &out->paired_vid, &out->paired_pid,
                                         &out->paired_connected);
        }
    } else {
        out->paired_vid = dev->dev_info.vid;
        out->paired_pid = dev->dev_info.pid;
        out->paired_connected = true;
    }

    /* 2. Device info & protocol version */
    kc_m7_build_device_info_req(tx, sizeof(tx), dev->work_mode);
    kc_cmd_match_ctx_t m2 = {KC_M7_CMD_DEV_INFO, 0U, false, true, true, -1};
    st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m2,
                               rx, sizeof(rx), &rx_len, &ack_st, KC_M7_RETRIES);
    if (st != KC_HID_OK || !kc_m7_parse_device_info_resp(rx, rx_len, &out->dev_info)) {
        uint16_t ol = kc_clamp_report_len(dev->dev_info.output_report_len);
        if ((st == KC_HID_TIMEOUT || (st == KC_HID_IO_ERROR && ack_st == 0U)) &&
            (ol == 64U || ol == 65U)) {
            kc_hid_status_t nst = kc_n4k_read_all_on_handle(dev, h, out);
            if (nst == KC_HID_OK) {
                CloseHandle(h);
                out->online = true;
                out->last_error[0] = L'\0';
                return KC_HID_OK;
            }
            if (nst == KC_HID_CANCELLED) {
                st = KC_HID_CANCELLED;
            }
        }
        CloseHandle(h);
        if (st == KC_HID_OK) st = KC_HID_IO_ERROR;
        dev->connected = false;
        out->online = false;
        kc_m7_set_err(out->last_error,
                      (st == KC_HID_TIMEOUT) ? L"Mouse asleep or unreachable (move mouse and click Refresh)."
                                             : kc_hid_status_text_w(st));
        return st;
    }

    /* 3. Firmware ASCII strings (mouse + dongle if wireless) */
    kc_m7_build_fw_version_req(tx, sizeof(tx), dev->work_mode);
    kc_cmd_match_ctx_t m4 = {KC_M7_CMD_FW_VERSION, 0U, false, true, true, -1};
    kc_hid_status_t opt_st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m4,
                                                   rx, sizeof(rx), &rx_len, &ack_st, 2U);
    if (opt_st == KC_HID_CANCELLED) {
        CloseHandle(h);
        return KC_HID_CANCELLED;
    }
    if (opt_st == KC_HID_OK) {
        kc_m7_parse_fw_version_resp(rx, rx_len, out->mouse_fw, sizeof(out->mouse_fw));
    }
    if (out->link == KC_LINK_24G) {
        kc_m7_build_fw_version_req(tx, sizeof(tx), 0U);
        opt_st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m4,
                                       rx, sizeof(rx), &rx_len, &ack_st, 2U);
        if (opt_st == KC_HID_CANCELLED) {
            CloseHandle(h);
            return KC_HID_CANCELLED;
        }
        if (opt_st == KC_HID_OK) {
            kc_m7_parse_fw_version_resp(rx, rx_len, out->dongle_fw, sizeof(out->dongle_fw));
        }
    }

    /* 4. Base config (profile, DPI, polling, sensor, debounce, sleep, battery) */
    kc_m7_build_base_config_req(tx, sizeof(tx));
    kc_cmd_match_ctx_t m6 = {KC_M7_CMD_BASE_CONFIG, 0U, false, true, true, -1};
    st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m6,
                               rx, sizeof(rx), &rx_len, &ack_st, KC_M7_RETRIES);
    if (st != KC_HID_OK || !kc_m7_parse_base_config_resp(rx, rx_len, &out->snap.base)) {
        CloseHandle(h);
        if (st == KC_HID_OK) st = KC_HID_IO_ERROR;
        dev->connected = false;
        out->online = false;
        kc_m7_set_err(out->last_error, kc_hid_status_text_w(st));
        return st;
    }
    out->snap.base.active_work_mode = dev->work_mode;
    kc_m7_resolve_features(&out->dev_info, &out->snap.base, &out->features);

    /* 5. Sleep timer */
    kc_m7_build_sleep_get_req(tx, sizeof(tx));
    kc_cmd_match_ctx_t m0a = {KC_M7_CMD_SLEEP, 0U, false, true, true, -1};
    opt_st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m0a,
                                   rx, sizeof(rx), &rx_len, &ack_st, 2U);
    if (opt_st == KC_HID_CANCELLED || (opt_st == KC_HID_IO_ERROR && ack_st == 0U)) {
        CloseHandle(h);
        dev->connected = false;
        out->online = false;
        kc_m7_set_err(out->last_error, kc_hid_status_text_w(opt_st));
        return opt_st;
    }
    if (opt_st == KC_HID_OK) {
        kc_m7_parse_sleep_resp(rx, rx_len,
                               out->snap.base.sleep_minutes,
                               &out->snap.base.sleep_minutes);
    }

    /* 6. Pair keys */
    kc_m7_build_pair_keys_get_req(tx, sizeof(tx));
    kc_cmd_match_ctx_t m0b = {KC_M7_CMD_PAIR_KEYS, 0U, false, true, true, -1};
    opt_st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m0b,
                                   rx, sizeof(rx), &rx_len, &ack_st, 2U);
    if (opt_st == KC_HID_CANCELLED || (opt_st == KC_HID_IO_ERROR && ack_st == 0U)) {
        CloseHandle(h);
        dev->connected = false;
        out->online = false;
        kc_m7_set_err(out->last_error, kc_hid_status_text_w(opt_st));
        return opt_st;
    }
    if (opt_st == KC_HID_OK && kc_m7_parse_pair_keys_resp(rx, rx_len, &out->snap.pair_keys)) {
        out->features.pair_key_support = true;
    }

    /* 7. Optional separate DPI X/Y and separate polling rate */
    if (out->features.dpi_separate_support) {
        kc_m7_build_dpi_xy_get_req(tx, sizeof(tx));
        kc_cmd_match_ctx_t m49 = {KC_M7_CMD_DPI_XY_READ, 0U, false, true, true, -1};
        opt_st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m49,
                                       rx, sizeof(rx), &rx_len, &ack_st, 2U);
        if (opt_st == KC_HID_CANCELLED || (opt_st == KC_HID_IO_ERROR && ack_st == 0U)) {
            CloseHandle(h);
            dev->connected = false;
            out->online = false;
            kc_m7_set_err(out->last_error, kc_hid_status_text_w(opt_st));
            return opt_st;
        }
        if (opt_st == KC_HID_OK) {
            kc_m7_parse_dpi_xy_resp(rx, rx_len, &out->snap.base.dpi, out->dev_info.version);
        }
    }
    if (out->features.report_rate_separate_support) {
        kc_m7_build_polling_sep_get_req(tx, sizeof(tx));
        kc_cmd_match_ctx_t m4b = {KC_M7_CMD_POLLING_SEP_RD, 0U, false, true, true, -1};
        opt_st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m4b,
                                       rx, sizeof(rx), &rx_len, &ack_st, 2U);
        if (opt_st == KC_HID_CANCELLED || (opt_st == KC_HID_IO_ERROR && ack_st == 0U)) {
            CloseHandle(h);
            dev->connected = false;
            out->online = false;
            kc_m7_set_err(out->last_error, kc_hid_status_text_w(opt_st));
            return opt_st;
        }
        if (opt_st == KC_HID_OK) {
            kc_m7_parse_polling_sep_resp(rx, rx_len, &out->snap.base.polling);
        }
    }

    /* 8. All 8 button assignments (+ inline macros if assigned) */
    size_t btn_cnt = 0U;
    const kc_m7_button_desc_t *btns = kc_m7_buttons(&btn_cnt);
    for (size_t i = 0U; i < btn_cnt; ++i) {
        uint8_t idx = btns[i].hw_index;
        kc_m7_build_key_get_req(tx, sizeof(tx), idx);
        kc_cmd_match_ctx_t m62 = {KC_M7_CMD_KEY_READ, 0U, false, true, true, (int8_t)idx};
        opt_st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m62,
                                       rx, sizeof(rx), &rx_len, &ack_st, 2U);
        if (opt_st == KC_HID_CANCELLED || (opt_st == KC_HID_IO_ERROR && ack_st == 0U)) {
            CloseHandle(h);
            dev->connected = false;
            out->online = false;
            kc_m7_set_err(out->last_error, kc_hid_status_text_w(opt_st));
            return opt_st;
        }
        if (opt_st == KC_HID_OK && kc_m7_parse_key_resp(rx, rx_len, &out->snap.keys[i])) {
            if (out->snap.keys[i].fun_type == KC_M7_FUN_MACRO) {
                wchar_t merr[192];
                kc_hid_status_t mst = kc_m7_read_macro_on_handle(dev, h, idx, &out->snap.macros[i], merr);
                if (mst == KC_HID_CANCELLED) {
                    CloseHandle(h);
                    out->online = false;
                    kc_m7_set_err(out->last_error, kc_hid_status_text_w(mst));
                    return mst;
                }
                if (mst == KC_HID_OK) {
                    out->snap.has_macro[i] = true;
                }
            }
        } else {
            out->snap.source_mapping_unavailable = true;
        }
    }

    /* 8b. Optional Launcher/Firmware features: Dynamic DPI, Scroll Guard, RF Enhance, Battery LED */
    kc_m7_dyn_dpi_preset(0U, &out->dyn_dpi);
    memset(&out->scroll_guard, 0, sizeof(out->scroll_guard));
    out->wireless_enhance = false;
    out->has_indication = false;
    out->batt_indication = true;

    if (out->features.dynamic_dpi_support) {
        kc_m7_build_dyn_dpi_get_req(tx, sizeof(tx), out->snap.base.profile_current);
        kc_cmd_match_ctx_t m4f = {KC_M7_CMD_DYN_DPI_GET, 0U, false, true, true, -1};
        opt_st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m4f,
                                       rx, sizeof(rx), &rx_len, &ack_st, 2U);
        if (opt_st == KC_HID_CANCELLED || (opt_st == KC_HID_IO_ERROR && ack_st == 0U)) {
            CloseHandle(h);
            dev->connected = false;
            out->online = false;
            kc_m7_set_err(out->last_error, kc_hid_status_text_w(opt_st));
            return opt_st;
        }
        if (opt_st == KC_HID_OK) {
            out->has_curve = kc_m7_parse_dyn_dpi_resp(rx, rx_len, &out->dyn_dpi);
        }
    }
    if (out->features.scroll_guard_support) {
        kc_m7_build_scroll_guard_get_req(tx, sizeof(tx), out->snap.base.profile_current);
        kc_cmd_match_ctx_t m6a = {KC_M7_CMD_SCROLL_GUARD_GET, 0U, false, true, true, -1};
        opt_st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m6a,
                                       rx, sizeof(rx), &rx_len, &ack_st, 2U);
        if (opt_st == KC_HID_CANCELLED || (opt_st == KC_HID_IO_ERROR && ack_st == 0U)) {
            CloseHandle(h);
            dev->connected = false;
            out->online = false;
            kc_m7_set_err(out->last_error, kc_hid_status_text_w(opt_st));
            return opt_st;
        }
        if (opt_st == KC_HID_OK) {
            out->has_scroll = kc_m7_parse_scroll_guard_resp(rx, rx_len, &out->scroll_guard);
        }
    }
    if (out->features.wireless_enhancement_support) {
        kc_m7_build_ext_get_req(tx, sizeof(tx), KC_M7_EXT_WIRELESS_ENHANCE);
        kc_cmd_match_ctx_t m47 = {KC_M7_CMD_EXT_SINGLE, 0U, false, true, true, -1};
        opt_st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m47,
                                       rx, sizeof(rx), &rx_len, &ack_st, 2U);
        if (opt_st == KC_HID_CANCELLED || (opt_st == KC_HID_IO_ERROR && ack_st == 0U)) {
            CloseHandle(h);
            dev->connected = false;
            out->online = false;
            kc_m7_set_err(out->last_error, kc_hid_status_text_w(opt_st));
            return opt_st;
        }
        if (opt_st == KC_HID_OK) {
            out->has_enhance = kc_m7_parse_ext_resp(rx, rx_len, KC_M7_EXT_WIRELESS_ENHANCE, &out->wireless_enhance);
        }
    }
    if (out->dev_info.version >= 6U) {
        kc_m7_build_indication_get_req(tx, sizeof(tx));
        kc_cmd_match_ctx_t m26 = {KC_M7_CMD_INDICATION, 0U, false, true, true, -1};
        opt_st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &m26,
                                       rx, sizeof(rx), &rx_len, &ack_st, 2U);
        if (opt_st == KC_HID_CANCELLED || (opt_st == KC_HID_IO_ERROR && ack_st == 0U)) {
            CloseHandle(h);
            dev->connected = false;
            out->online = false;
            kc_m7_set_err(out->last_error, kc_hid_status_text_w(opt_st));
            return opt_st;
        }
        if (opt_st == KC_HID_OK && kc_m7_parse_indication_resp(rx, rx_len, &out->batt_indication)) {
            out->has_indication = true;
        }
    }

    CloseHandle(h);
    dev->proto = (kc_guess_proto_for_pid(out->paired_pid, dev->dev_info.usage_page) == KC_PROTO_KC_LITE)
        ? KC_PROTO_KC_LITE : KC_PROTO_8K;
    dev->proto_detected = true;
    out->proto = dev->proto;
    dev->cached_base = out->snap.base;
    dev->cached_features = out->features;
    out->online = true;
    out->last_error[0] = L'\0';
    return KC_HID_OK;
}

kc_hid_status_t kc_m7_hid_set_profile(kc_m7_hid_t *dev, uint8_t prof_idx, uint8_t prof_count, wchar_t err[192]) {
    if (!dev) {
        return KC_HID_IO_ERROR;
    }
    if (!dev->proto_detected) {
        kc_hid_status_t ost = KC_HID_OK;
        HANDLE h = kc_m7_open_device(dev, &ost);
        if (h == INVALID_HANDLE_VALUE) {
            kc_m7_set_err(err, kc_hid_status_text_w(ost));
            return ost;
        }
        CloseHandle(h);
        dev->proto = kc_guess_proto_for_pid(dev->dev_info.pid, dev->dev_info.usage_page);
        dev->proto_detected = true;
    }
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        uint8_t pkt[64] = {0};
        bool is_nordic = (dev->proto == KC_PROTO_8K_NORDIC);
        kc_n4k_build_profile_set_req(pkt, dev->work_mode, is_nordic, prof_idx);
        return kc_n4k_send_and_save(dev, pkt, 2U, is_nordic ? 2 : 1, err, L"Switch profile");
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    if (kc_m7_build_profile_set_req(tx, sizeof(tx), prof_idx, prof_count) == 0U) {
        kc_m7_set_err(err, L"Invalid profile switch parameters.");
        return KC_HID_IO_ERROR;
    }

    kc_hid_status_t st = KC_HID_IO_ERROR;
    uint8_t ack_st = 0U;
    for (int pass = 0; pass < 2; ++pass) {
        bool was_connected = dev->connected;
        HANDLE h = kc_m7_open_device(dev, &st);
        if (h == INVALID_HANDLE_VALUE) {
            kc_m7_set_err(err, kc_hid_status_text_w(st));
            return st;
        }
        kc_cmd_match_ctx_t ctx = {KC_M7_CMD_PROFILE, 0U, true, true, false, -1};
        ack_st = 0U;
        st = kc_m7_transact_handle(dev, h, tx, sizeof(tx), kc_match_standard, NULL, &ctx,
                                   NULL, 0U, NULL, &ack_st, KC_M7_RETRIES);
        if (st != KC_HID_OK && ack_st == 0x08U) {
            /* M7 firmware returns status 0x08 when asked to switch to the already-active profile. */
            uint8_t btx[KEYCHRON_REPORT_SIZE];
            uint8_t brx[KC_HID_MAX_REPORT];
            size_t brx_len = 0U;
            kc_cmd_match_ctx_t bctx = {KC_M7_CMD_BASE_CONFIG, 0U, false, true, true, -1};
            kc_m7_base_config_t base;
            if (kc_m7_build_base_config_req(btx, sizeof(btx)) > 0U &&
                kc_m7_transact_handle(dev, h, btx, sizeof(btx), kc_match_standard, NULL, &bctx,
                                      brx, sizeof(brx), &brx_len, NULL, 2U) == KC_HID_OK &&
                kc_m7_parse_base_config_resp(brx, brx_len, &base) &&
                base.profile_current == prof_idx) {
                st = KC_HID_OK;
                ack_st = 0U;
            }
        }
        CloseHandle(h);
        if (st == KC_HID_OK || st == KC_HID_CANCELLED || ack_st != 0U) {
            break;
        }
        dev->connected = false;
        if (pass == 0 && was_connected && (st == KC_HID_IO_ERROR || st == KC_HID_TIMEOUT)) {
            continue;
        }
        break;
    }

    if (st == KC_HID_OK) {
        if (err) err[0] = L'\0';
    } else if (err) {
        if (ack_st != 0U) {
            _snwprintf(err, 192, L"Switch profile rejected by mouse (status 0x%02X).",
                       (unsigned)ack_st);
            err[191] = L'\0';
        } else {
            _snwprintf(err, 192, L"Switch profile failed: %ls", kc_hid_status_text_w(st));
            err[191] = L'\0';
        }
    }
    return st;
}

kc_hid_status_t kc_m7_hid_set_dpi(kc_m7_hid_t *dev,
                                  const kc_m7_dpi_config_t *dpi,
                                  bool xy_mode,
                                  uint16_t fw_ver,
                                  wchar_t err[192]) {
    if (!dev || !dpi) {
        kc_m7_set_err(err, L"Invalid DPI configuration.");
        return KC_HID_IO_ERROR;
    }
    if (!dev->connected) {
        kc_hid_status_t ost = KC_HID_OK;
        HANDLE h = kc_m7_open_device(dev, &ost);
        if (h == INVALID_HANDLE_VALUE) {
            kc_m7_set_err(err, kc_hid_status_text_w(ost));
            return ost;
        }
        CloseHandle(h);
    }
    kc_m7_dpi_config_t sorted = *dpi;
    kc_m7_sort_dpi_stages(&sorted, dev->work_mode);
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        kc_m7_base_config_t next = dev->cached_base;
        next.dpi = sorted;
        uint8_t pkt[64] = {0};
        kc_hid_status_t st;
        if (dev->proto == KC_PROTO_8K_NORDIC) {
            kc_nordic_build_sensor_set_req(pkt, dev->work_mode, &next);
            st = kc_n4k_send_and_save(dev, pkt, 4U, 2, err, L"Save DPI");
        } else {
            kc_4k_build_base_set_req(pkt, dev->work_mode, &next);
            st = kc_n4k_send_and_save(dev, pkt, 4U, 2, err, L"Save DPI");
        }
        if (st == KC_HID_OK) {
            dev->cached_base = next;
        }
        return st;
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    if (xy_mode) {
        if (kc_m7_build_dpi_xy_set_req(tx, sizeof(tx), &sorted, fw_ver) == 0U) {
            return KC_HID_IO_ERROR;
        }
        return kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_DPI_XY_WRITE, true, false, -1,
                                   NULL, 0U, err, L"Save DPI");
    }
    if (kc_m7_build_dpi_set_req(tx, sizeof(tx), &sorted, dev->work_mode) == 0U) {
        return KC_HID_IO_ERROR;
    }
    kc_hid_status_t st = kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_DPI_SIMPLE, true, true, -1,
                                             NULL, 0U, err, L"Save DPI");
    if (st != KC_HID_OK) {
        return st;
    }
    uint8_t cnt = (sorted.stage_count <= KC_M7_MAX_DPI_STAGES) ? sorted.stage_count : KC_M7_MAX_DPI_STAGES;
    unsigned req_30k_cnt = 0U;
    for (uint8_t i = 0U; i < cnt; ++i) {
        if (sorted.values[i] >= 30000U) {
            req_30k_cnt++;
        }
    }
    if (req_30k_cnt > 0U) {
        /* M7 8K firmware v1.0.1 has an off-by-one check (dpi < 30000) that acks 0x00
         * while silently dropping stages >= 30000. Verify via base config readback and
         * fall back to 29950 only if the mouse failed to latch 30000. */
        kc_hid_status_t ost = KC_HID_OK;
        HANDLE h = kc_m7_open_device(dev, &ost);
        if (h != INVALID_HANDLE_VALUE) {
            uint8_t btx[KEYCHRON_REPORT_SIZE];
            uint8_t brx[KC_HID_MAX_REPORT];
            size_t brx_len = 0U;
            memset(brx, 0, sizeof(brx));
            kc_cmd_match_ctx_t bctx = {KC_M7_CMD_BASE_CONFIG, 0U, false, true, true, -1};
            kc_m7_base_config_t base;
            memset(&base, 0, sizeof(base));
            bool read_ok = (kc_m7_build_base_config_req(btx, sizeof(btx)) > 0U &&
                            kc_m7_transact_handle(dev, h, btx, sizeof(btx), kc_match_standard, NULL, &bctx,
                                                  brx, sizeof(brx), &brx_len, NULL, 2U) == KC_HID_OK &&
                            kc_m7_parse_base_config_resp(brx, brx_len, &base));
            CloseHandle(h);
            if (read_ok) {
                uint8_t rcnt = (base.dpi.stage_count <= KC_M7_MAX_DPI_STAGES)
                    ? base.dpi.stage_count : KC_M7_MAX_DPI_STAGES;
                unsigned got_30k_cnt = 0U;
                for (uint8_t i = 0U; i < rcnt; ++i) {
                    if (base.dpi.values[i] >= 30000U) {
                        got_30k_cnt++;
                    }
                }
                if (got_30k_cnt < req_30k_cnt) {
                    for (uint8_t i = 0U; i < KC_M7_MAX_DPI_STAGES; ++i) {
                        if (sorted.values[i] >= 30000U) {
                            sorted.values[i] = 29950U;
                        }
                        if (sorted.values_y[i] >= 30000U) {
                            sorted.values_y[i] = 29950U;
                        }
                    }
                    kc_m7_sort_dpi_stages(&sorted, dev->work_mode);
                    if (kc_m7_build_dpi_set_req(tx, sizeof(tx), &sorted, dev->work_mode) == 0U) {
                        return KC_HID_IO_ERROR;
                    }
                    st = kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_DPI_SIMPLE, true, true, -1,
                                             NULL, 0U, err, L"Save DPI");
                    if (st == KC_HID_OK && err) {
                        kc_m7_set_err(err, L"M7 8K firmware caps DPI at 29950 (rejects 30000); applied 29950 DPI.");
                    }
                }
            }
        }
    }
    return st;
}

kc_hid_status_t kc_m7_hid_set_polling(kc_m7_hid_t *dev,
                                      const kc_m7_polling_config_t *poll,
                                      bool separate_mode,
                                      wchar_t err[192]) {
    if (!dev || !poll) {
        kc_m7_set_err(err, L"Invalid polling rate configuration.");
        return KC_HID_IO_ERROR;
    }
    if (!dev->connected) {
        kc_hid_status_t ost = KC_HID_OK;
        HANDLE h = kc_m7_open_device(dev, &ost);
        if (h == INVALID_HANDLE_VALUE) {
            kc_m7_set_err(err, kc_hid_status_text_w(ost));
            return ost;
        }
        CloseHandle(h);
    }
    kc_m7_polling_config_t sorted = *poll;
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        if (separate_mode) {
            kc_m7_sort_polling_stages(&sorted, 0U, true);
            kc_m7_sort_polling_stages(&sorted, 1U, true);
        } else {
            kc_m7_sort_polling_stages(&sorted, dev->work_mode, false);
        }
        kc_m7_base_config_t next = dev->cached_base;
        next.polling = sorted;
        uint8_t pkt[64] = {0};
        kc_hid_status_t st;
        if (dev->proto == KC_PROTO_8K_NORDIC) {
            kc_nordic_build_system_set_req(pkt, dev->work_mode, separate_mode, &next);
            st = kc_n4k_send_and_save(dev, pkt, 4U, 4, err, L"Save Polling Rate");
        } else {
            kc_4k_build_base_set_req(pkt, dev->work_mode, &next);
            st = kc_n4k_send_and_save(dev, pkt, 4U, 2, err, L"Save Polling Rate");
        }
        if (st == KC_HID_OK) {
            dev->cached_base = next;
        }
        return st;
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    if (separate_mode) {
        kc_m7_sort_polling_stages(&sorted, 0U, true);
        kc_m7_sort_polling_stages(&sorted, 1U, true);
        if (kc_m7_build_polling_sep_set_req(tx, sizeof(tx), &sorted) == 0U) {
            return KC_HID_IO_ERROR;
        }
        return kc_m7_send_cmd_alt(dev, tx, sizeof(tx), KC_M7_CMD_POLLING_SEP_WR, KC_M7_CMD_POLLING_UNIFIED,
                                  true, true, -1, NULL, 0U, err, L"Save Polling Rate");
    }
    kc_m7_sort_polling_stages(&sorted, dev->work_mode, false);
    if (kc_m7_build_polling_set_req(tx, sizeof(tx), &sorted, dev->work_mode) == 0U) {
        return KC_HID_IO_ERROR;
    }
    return kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_POLLING_UNIFIED, true, true, -1,
                               NULL, 0U, err, L"Save Polling Rate");
}

kc_hid_status_t kc_m7_hid_set_sensor(kc_m7_hid_t *dev, const kc_m7_sensor_config_t *sensor, wchar_t err[192]) {
    if (!dev || !sensor) {
        kc_m7_set_err(err, L"Invalid sensor configuration.");
        return KC_HID_IO_ERROR;
    }
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        bool old_scroll = dev->cached_base.sensor.scroll_reverse;
        kc_m7_base_config_t next = dev->cached_base;
        next.sensor = *sensor;
        uint8_t pkt[64] = {0};
        kc_hid_status_t st;
        if (dev->proto == KC_PROTO_8K_NORDIC) {
            if (old_scroll != sensor->scroll_reverse) {
                kc_nordic_build_system_set_req(pkt, dev->work_mode,
                                               dev->cached_features.report_rate_separate_support,
                                               &next);
                kc_hid_status_t sst = kc_n4k_send_and_save(dev, pkt, 4U, 4, err, L"Save Scroll Setting");
                if (sst != KC_HID_OK) return sst;
                dev->cached_base.sensor.scroll_reverse = sensor->scroll_reverse;
            }
            kc_nordic_build_sensor_set_req(pkt, dev->work_mode, &next);
            st = kc_n4k_send_and_save(dev, pkt, 4U, 2, err, L"Save Sensor Settings");
        } else {
            kc_4k_build_base_set_req(pkt, dev->work_mode, &next);
            st = kc_n4k_send_and_save(dev, pkt, 4U, 2, err, L"Save Sensor Settings");
        }
        if (st == KC_HID_OK) {
            dev->cached_base = next;
        }
        return st;
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    if (kc_m7_build_sensor_set_req(tx, sizeof(tx), sensor) == 0U) {
        kc_m7_set_err(err, L"Invalid sensor configuration.");
        return KC_HID_IO_ERROR;
    }
    return kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_SENSOR, true, false, -1,
                               NULL, 0U, err, L"Save Sensor Settings");
}

kc_hid_status_t kc_m7_hid_set_angle(kc_m7_hid_t *dev,
                                    bool enable,
                                    int8_t angle_deg,
                                    bool lod_level_support,
                                    wchar_t err[192]) {
    if (!dev) {
        return KC_HID_IO_ERROR;
    }
    if (dev->proto == KC_PROTO_8K_NORDIC) {
        kc_m7_base_config_t next = dev->cached_base;
        next.sensor.angle = enable ? angle_deg : 0;
        uint8_t pkt[64] = {0};
        kc_nordic_build_sensor_set_req(pkt, dev->work_mode, &next);
        kc_hid_status_t st = kc_n4k_send_and_save(dev, pkt, 4U, 2, err, L"Save Sensor Angle");
        if (st == KC_HID_OK) {
            dev->cached_base = next;
        }
        return st;
    }
    if (dev->proto == KC_PROTO_4K) {
        if (err) err[0] = L'\0';
        return KC_HID_OK;
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    if (kc_m7_build_angle_set_req(tx, sizeof(tx), enable, angle_deg, lod_level_support) == 0U) {
        kc_m7_set_err(err, L"Invalid sensor angle parameters.");
        return KC_HID_IO_ERROR;
    }
    return kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_SENSOR, true, false, -1,
                               NULL, 0U, err, L"Save Sensor Angle");
}

kc_hid_status_t kc_m7_hid_set_debounce(kc_m7_hid_t *dev, uint8_t ms, int key_idx, wchar_t err[192]) {
    if (!dev) {
        return KC_HID_IO_ERROR;
    }
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        if (key_idx < 0) {
            kc_m7_base_config_t next = dev->cached_base;
            next.debounce_ms = ms;
            uint8_t pkt[64] = {0};
            kc_hid_status_t st;
            if (dev->proto == KC_PROTO_8K_NORDIC) {
                kc_nordic_build_system_set_req(pkt, dev->work_mode,
                                               dev->cached_features.report_rate_separate_support,
                                               &next);
                st = kc_n4k_send_and_save(dev, pkt, 4U, 4, err, L"Save Debounce");
            } else {
                kc_4k_build_base_set_req(pkt, dev->work_mode, &next);
                st = kc_n4k_send_and_save(dev, pkt, 4U, 2, err, L"Save Debounce");
            }
            if (st == KC_HID_OK) {
                dev->cached_base = next;
            }
            return st;
        }
        if (err) err[0] = L'\0';
        return KC_HID_OK;
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    if (kc_m7_build_debounce_set_req(tx, sizeof(tx), ms, key_idx) == 0U) {
        return KC_HID_IO_ERROR;
    }
    return kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_DEBOUNCE, true, false, -1,
                               NULL, 0U, err, L"Save Debounce");
}

kc_hid_status_t kc_m7_hid_set_sleep(kc_m7_hid_t *dev, uint8_t minutes, wchar_t err[192]) {
    if (!dev) {
        return KC_HID_IO_ERROR;
    }
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        kc_m7_base_config_t next = dev->cached_base;
        next.sleep_minutes = minutes;
        uint8_t pkt[64] = {0};
        kc_hid_status_t st;
        if (dev->proto == KC_PROTO_8K_NORDIC) {
            kc_nordic_build_system_set_req(pkt, dev->work_mode,
                                           dev->cached_features.report_rate_separate_support,
                                           &next);
            st = kc_n4k_send_and_save(dev, pkt, 4U, 4, err, L"Save Sleep Timer");
        } else {
            kc_4k_build_base_set_req(pkt, dev->work_mode, &next);
            st = kc_n4k_send_and_save(dev, pkt, 4U, 2, err, L"Save Sleep Timer");
        }
        if (st == KC_HID_OK) {
            dev->cached_base = next;
        }
        return st;
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    if (kc_m7_build_sleep_set_req(tx, sizeof(tx), minutes) == 0U) {
        return KC_HID_IO_ERROR;
    }
    return kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_SLEEP, true, false, -1,
                               NULL, 0U, err, L"Save Sleep Timer");
}

kc_hid_status_t kc_m7_hid_set_pair_keys(kc_m7_hid_t *dev, uint8_t mask, uint8_t hold_sec, wchar_t err[192]) {
    if (!dev) {
        return KC_HID_IO_ERROR;
    }
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        kc_m7_set_err(err, L"Pair key combo is not supported on this protocol.");
        return KC_HID_IO_ERROR;
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    if (kc_m7_build_pair_keys_set_req(tx, sizeof(tx), mask, hold_sec) == 0U) {
        return KC_HID_IO_ERROR;
    }
    return kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_PAIR_KEYS, true, true, -1,
                               NULL, 0U, err, L"Save Pair Keys");
}

kc_hid_status_t kc_m7_hid_set_key(kc_m7_hid_t *dev, const kc_m7_key_binding_t *binding, wchar_t err[192]) {
    if (!dev) {
        return KC_HID_IO_ERROR;
    }
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        kc_m7_set_err(err, L"Button remapping is not supported on this protocol.");
        return KC_HID_IO_ERROR;
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    if (!binding || kc_m7_build_key_set_req(tx, sizeof(tx), binding) == 0U) {
        kc_m7_set_err(err, L"Invalid button binding.");
        return KC_HID_IO_ERROR;
    }
    return kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_KEY_WRITE, true, false, -1,
                               NULL, 0U, err, L"Save Button");
}

kc_hid_status_t kc_m7_hid_read_macro(kc_m7_hid_t *dev, uint8_t btn_idx, kc_m7_macro_t *out_macro, wchar_t err[192]) {
    if (!dev || !out_macro) {
        return KC_HID_IO_ERROR;
    }
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        kc_m7_set_err(err, L"Reading onboard macros is not supported on this protocol.");
        return KC_HID_IO_ERROR;
    }
    kc_hid_status_t st = KC_HID_OK;
    HANDLE h = kc_m7_open_device(dev, &st);
    if (h == INVALID_HANDLE_VALUE) {
        kc_m7_set_err(err, kc_hid_status_text_w(st));
        return st;
    }
    st = kc_m7_read_macro_on_handle(dev, h, btn_idx, out_macro, err);
    CloseHandle(h);
    return st;
}

static kc_pkt_match_t kc_match_macro_write_short(const uint8_t *buf, size_t len, void *ctx) {
    (void)ctx;
    if (!buf || len < 4U) {
        return KC_PKT_IGNORE;
    }
    uint8_t st = 0U, cmd = 0U;
    if (kc_m7_parse_ack(buf, len, &st, &cmd)) {
        if (cmd == KC_M7_CMD_MACRO_WRITE || cmd == KC_M7_CMD_LONG_CHUNK) {
            return (st == 0U) ? KC_PKT_OK : KC_PKT_ERR;
        }
    }
    if (buf[0] == KEYCHRON_REPORT_ID_RESP && buf[1] == KC_M7_CMD_MACRO_WRITE) {
        return KC_PKT_OK;
    }
    return KC_PKT_IGNORE;
}

static kc_pkt_match_t kc_match_long_ack(const uint8_t *buf, size_t len, void *ctx) {
    (void)ctx;
    if (!buf || len < 3U) {
        return KC_PKT_IGNORE;
    }
    if ((buf[0] == KEYCHRON_REPORT_ID_RESP || buf[0] == KEYCHRON_REPORT_ID_INFO_RESP) &&
        buf[1] == KC_M7_CMD_LONG_ACK) {
        return KC_PKT_OK;
    }
    uint8_t st = 0U, cmd = 0U;
    if (kc_m7_parse_ack(buf, len, &st, &cmd)) {
        if (cmd == KC_M7_CMD_LONG_CHUNK || cmd == KC_M7_CMD_MACRO_WRITE) {
            return (st == 0U) ? KC_PKT_OK : KC_PKT_ERR;
        }
        if (st != 0U) {
            return KC_PKT_ERR;
        }
    }
    return KC_PKT_IGNORE;
}

kc_hid_status_t kc_m7_hid_write_macro(kc_m7_hid_t *dev, uint8_t btn_idx, const kc_m7_macro_t *macro, wchar_t err[192]) {
    if (!dev || !macro || macro->event_count == 0U || macro->event_count > KC_M7_MAX_MACRO_EVENTS) {
        kc_m7_set_err(err, L"Macro must contain 1..200 actions.");
        return KC_HID_IO_ERROR;
    }
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        kc_m7_set_err(err, L"Writing onboard macros is not supported on this protocol.");
        return KC_HID_IO_ERROR;
    }
    uint8_t pkts[KC_M7_MAX_MACRO_CHUNKS][KEYCHRON_REPORT_SIZE];
    size_t n_pkts = kc_m7_build_macro_packets(btn_idx, macro, pkts, KC_M7_MAX_MACRO_CHUNKS);
    if (n_pkts == 0U) {
        kc_m7_set_err(err, L"Macro exceeds packet limit.");
        return KC_HID_IO_ERROR;
    }

    kc_hid_status_t st = KC_HID_OK;
    HANDLE h = kc_m7_open_device(dev, &st);
    if (h == INVALID_HANDLE_VALUE) {
        kc_m7_set_err(err, kc_hid_status_text_w(st));
        return st;
    }

    uint8_t ack_st = 0U;
    if (n_pkts == 1U) {
        st = kc_m7_transact_handle(dev, h, pkts[0], KEYCHRON_REPORT_SIZE,
                                   kc_match_macro_write_short, NULL, NULL,
                                   NULL, 0U, NULL, &ack_st, KC_M7_RETRIES);
    } else {
        kc_hid_status_t lock_st = KC_HID_OK;
        bool owned = dev->transaction_thread == GetCurrentThreadId();
        HANDLE bus_mtx = owned ? NULL : kc_hid_lock_vendor_bus_ex(5000U, dev->cancel_event, &lock_st);
        if (!owned && !bus_mtx) {
            CloseHandle(h);
            kc_m7_set_err(err, kc_hid_status_text_w(lock_st));
            return lock_st;
        }
        for (size_t i = 0U; i < n_pkts; ++i) {
            st = kc_m7_transact_unlocked(dev, h, pkts[i], KEYCHRON_REPORT_SIZE,
                                         kc_match_long_ack, NULL, NULL,
                                         NULL, 0U, NULL, &ack_st, KC_M7_RETRIES);
            if (st != KC_HID_OK) {
                break;
            }
        }
        kc_hid_unlock_vendor_bus(bus_mtx);
    }
    CloseHandle(h);
    if (st != KC_HID_OK) {
        if (ack_st == 0U) {
            dev->connected = false;
        }
        kc_m7_set_err(err, ack_st ? L"Macro rejected by mouse firmware." : kc_hid_status_text_w(st));
    }
    return st;
}

kc_hid_status_t kc_m7_hid_reset(kc_m7_hid_t *dev,
                                bool factory_all,
                                uint8_t prof_idx,
                                uint8_t flags1,
                                uint8_t flags2,
                                wchar_t err[192]) {
    if (!dev) {
        return KC_HID_IO_ERROR;
    }
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        uint8_t pkt[64];
        kc_n4k_build_reset_req(pkt, dev->work_mode, factory_all,
                               factory_all ? 0xFFU : flags1,
                               factory_all ? 0U : prof_idx);
        return kc_n4k_send_and_save(dev, pkt, 9U, -1, err,
                                    factory_all ? L"Factory reset" : L"Reset section");
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    kc_m7_build_reset_req(tx, sizeof(tx), factory_all, prof_idx, flags1, flags2);
    return kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_RESET, true, false, -1,
                               NULL, 0U, err, factory_all ? L"Factory reset" : L"Reset section");
}

kc_hid_status_t kc_m7_hid_apply_snapshot(kc_m7_hid_t *dev,
                                         const kc_m7_profile_snapshot_t *snap,
                                         const kc_m7_features_t *feat,
                                         uint16_t fw_ver,
                                         wchar_t err[192]) {
    if (!dev || !snap || !feat) {
        return KC_HID_IO_ERROR;
    }
    kc_hid_status_t st = kc_m7_hid_set_dpi(dev, &snap->base.dpi, feat->dpi_separate_support, fw_ver, err);
    if (st != KC_HID_OK) return st;

    st = kc_m7_hid_set_polling(dev, &snap->base.polling, feat->report_rate_separate_support, err);
    if (st != KC_HID_OK) return st;

    st = kc_m7_hid_set_sensor(dev, &snap->base.sensor, err);
    if (st != KC_HID_OK) return st;

    if (feat->angle_support) {
        st = kc_m7_hid_set_angle(dev, snap->base.sensor.angle != 0,
                                 snap->base.sensor.angle, feat->lod_level_support, err);
        if (st != KC_HID_OK) return st;
    }

    st = kc_m7_hid_set_debounce(dev, snap->base.debounce_ms, -1, err);
    if (st != KC_HID_OK) return st;

    if (feat->debounce_support) {
        for (int k = 0; k < 5; ++k) {
            st = kc_m7_hid_set_debounce(dev, snap->base.key_debounce_ms[k], k, err);
            if (st != KC_HID_OK) return st;
        }
    }

    st = kc_m7_hid_set_sleep(dev, snap->base.sleep_minutes, err);
    if (st != KC_HID_OK) return st;

    if (feat->pair_key_support && snap->pair_keys.mask != 0U) {
        st = kc_m7_hid_set_pair_keys(dev, snap->pair_keys.mask, snap->pair_keys.hold_sec, err);
        if (st != KC_HID_OK) return st;
    }

    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        return KC_HID_OK;
    }

    for (size_t i = 0U; i < KC_M7_BUTTON_COUNT; ++i) {
        if (snap->keys[i].fun_type == KC_M7_FUN_MACRO) {
            if (snap->has_macro[i] && snap->macros[i].event_count > 0U) {
                kc_m7_macro_t prepared;
                if (kc_m7_prepare_macro_for_tx(&snap->macros[i], &prepared)) {
                    st = kc_m7_hid_write_macro(dev, snap->keys[i].button_index, &prepared, err);
                    if (st != KC_HID_OK) return st;
                }
            }
        } else {
            st = kc_m7_hid_set_key(dev, &snap->keys[i], err);
            if (st != KC_HID_OK) return st;
        }
    }
    return KC_HID_OK;
}

kc_hid_status_t kc_m7_hid_set_dyn_dpi(kc_m7_hid_t *dev, const kc_m7_dyn_dpi_t *cfg, wchar_t err[192]) {
    if (!dev || !cfg) {
        kc_m7_set_err(err, L"Invalid Dynamic DPI configuration.");
        return KC_HID_IO_ERROR;
    }
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        kc_m7_set_err(err, L"Dynamic DPI is not supported on this protocol.");
        return KC_HID_IO_ERROR;
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    if (kc_m7_build_dyn_dpi_set_req(tx, sizeof(tx), cfg) == 0U) {
        kc_m7_set_err(err, L"Invalid Dynamic DPI parameters.");
        return KC_HID_IO_ERROR;
    }
    return kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_DYN_DPI_SET, true, true, -1,
                               NULL, 0U, err, L"Save Dynamic DPI");
}

kc_hid_status_t kc_m7_hid_get_live_speed(kc_m7_hid_t *dev, uint16_t *out_speed_x10, wchar_t err[192]) {
    if (!dev || !out_speed_x10) {
        return KC_HID_IO_ERROR;
    }
    *out_speed_x10 = 0U;
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        kc_m7_set_err(err, L"Live speed telemetry is not supported on this protocol.");
        return KC_HID_IO_ERROR;
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    uint8_t rx[KEYCHRON_REPORT_SIZE];
    memset(rx, 0, sizeof(rx));
    if (kc_m7_build_dyn_speed_get_req(tx, sizeof(tx)) == 0U) {
        return KC_HID_IO_ERROR;
    }
    kc_hid_status_t st = kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_DYN_SPEED_GET, false, true, -1,
                                             rx, sizeof(rx), err, L"Read Live Speed");
    if (st != KC_HID_OK) {
        return st;
    }
    if (!kc_m7_parse_dyn_speed_resp(rx, sizeof(rx), out_speed_x10)) {
        kc_m7_set_err(err, L"Unexpected Dynamic DPI speed response.");
        return KC_HID_IO_ERROR;
    }
    return KC_HID_OK;
}

kc_hid_status_t kc_m7_hid_set_scroll_guard(kc_m7_hid_t *dev, uint8_t profile,
                                           const kc_m7_scroll_guard_t *cfg, wchar_t err[192]) {
    if (!dev || !cfg) {
        kc_m7_set_err(err, L"Invalid Scroll Guard configuration.");
        return KC_HID_IO_ERROR;
    }
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        kc_m7_set_err(err, L"Hardware Scroll Guard is not supported on this protocol.");
        return KC_HID_IO_ERROR;
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    if (kc_m7_build_scroll_guard_set_req(tx, sizeof(tx), profile, cfg) == 0U) {
        kc_m7_set_err(err, L"Invalid Scroll Guard parameters.");
        return KC_HID_IO_ERROR;
    }
    return kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_SCROLL_GUARD_SET, true, true, -1,
                               NULL, 0U, err, L"Save Scroll Guard");
}

kc_hid_status_t kc_m7_hid_set_wireless_enhance(kc_m7_hid_t *dev, bool enabled, wchar_t err[192]) {
    if (!dev) {
        return KC_HID_IO_ERROR;
    }
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        kc_m7_set_err(err, L"Wireless Enhancement is not supported on this protocol.");
        return KC_HID_IO_ERROR;
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    if (kc_m7_build_ext_set_req(tx, sizeof(tx), KC_M7_EXT_WIRELESS_ENHANCE, enabled) == 0U) {
        return KC_HID_IO_ERROR;
    }
    return kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_EXT_SINGLE, true, true, -1,
                               NULL, 0U, err, L"Save Wireless Enhancement");
}

kc_hid_status_t kc_m7_hid_set_indication(kc_m7_hid_t *dev, bool enabled, wchar_t err[192]) {
    if (!dev) {
        return KC_HID_IO_ERROR;
    }
    if (dev->proto == KC_PROTO_4K || dev->proto == KC_PROTO_8K_NORDIC) {
        kc_m7_set_err(err, L"Battery Indicator LED setting is not supported on this protocol.");
        return KC_HID_IO_ERROR;
    }
    uint8_t tx[KEYCHRON_REPORT_SIZE];
    if (kc_m7_build_indication_set_req(tx, sizeof(tx), enabled) == 0U) {
        return KC_HID_IO_ERROR;
    }
    return kc_m7_send_cmd_once(dev, tx, sizeof(tx), KC_M7_CMD_INDICATION, true, true, -1,
                               NULL, 0U, err, L"Save Battery Indicator LED");
}

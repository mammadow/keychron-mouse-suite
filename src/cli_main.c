#include "aim_rawaccel_win.h"
#include "hid_win.h"
#include "m7_hid_win.h"
#include "protocol.h"
#include "version.h"

#include <locale.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

static SRWLOCK g_cli_stop_lock = SRWLOCK_INIT;
static HANDLE g_cli_stop_event = NULL;

static BOOL WINAPI kc_cli_ctrl_handler(DWORD ctrl_type) {
    switch (ctrl_type) {
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
        case CTRL_CLOSE_EVENT:
            AcquireSRWLockShared(&g_cli_stop_lock);
            if (g_cli_stop_event) {
                SetEvent(g_cli_stop_event);
            }
            ReleaseSRWLockShared(&g_cli_stop_lock);
            return TRUE;
        default:
            return FALSE;
    }
}

static void print_usage(void) {
    wprintf(L"Usage: keychron-battery [OPTIONS]\n\n"
            L"Options:\n"
            L"  --list                 List Keychron HID interfaces and exit\n"
            L"  --watch [seconds]      Poll continuously (1-3600s, default: 5) until Ctrl+C\n"
            L"  --profile <1-5>        Switch active onboard profile (1-5)\n"
            L"  --set-dpi <50-30000>   Set active DPI stage value (step 50)\n"
            L"  --set-dpi-stage <1-5>  Switch active DPI stage index (1-5)\n"
            L"  --set-rate <hz>        Set polling rate (125, 250, 500, 1000, 2000, 4000, 8000)\n"
            L"  --pipe-cmd <command>   Send command to running tray Named Pipe IPC server\n"
            L"  --rawaccel             Inspect live RawAccel kernel driver status (works with --json)\n"
            L"  --vid <hex|dec>        Vendor ID (default: 0x3434)\n"
            L"  --pid <hex|dec>        Product ID (auto-detects vendor interface if omitted)\n"
            L"  --interface <n>        USB interface number (auto-detects if omitted)\n"
            L"  --timeout <ms>         Per-attempt response timeout (100-10000, default: 1500)\n"
            L"  --raw                  Print bare percentage integer (e.g. 46)\n"
            L"  --json                 Output structured JSON (works with query, --watch, or --list)\n"
            L"  --debug                Print raw HID caps, send method, and response bytes\n"
            L"  --version, -v          Print version and exit\n"
            L"  --help, -h             Show this help message\n");
}

static void wide_to_utf8(const wchar_t *wstr, char *out, size_t out_cap) {
    if (!out || out_cap == 0U) {
        return;
    }
    if (out_cap == 1U || !wstr || !wstr[0]) {
        out[0] = '\0';
        return;
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, out, (int)out_cap, NULL, NULL);
    if (n > 0) {
        out[out_cap - 1U] = '\0';
        return;
    }
    if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        size_t wlen = wcslen(wstr);
        while (wlen > 0U) {
            if (wstr[wlen - 1U] >= 0xD800U && wstr[wlen - 1U] <= 0xDBFFU) {
                wlen--;
                if (wlen == 0U) break;
            }
            int u = WideCharToMultiByte(CP_UTF8, 0, wstr, (int)wlen, out, (int)(out_cap - 1U), NULL, NULL);
            if (u > 0) {
                out[u] = '\0';
                return;
            }
            wlen--;
        }
    }
    out[0] = '\0';
}

static void list_interfaces(uint16_t vid, bool json_mode) {
    size_t cap = 64U;
    kc_hid_device_info_t *list = (kc_hid_device_info_t *)calloc(cap, sizeof(kc_hid_device_info_t));
    size_t limit = 0U;
    if (list) {
        size_t found = kc_hid_list_devices(vid, list, cap);
        if (found > cap && found <= 1024U) {
            kc_hid_device_info_t *bigger = (kc_hid_device_info_t *)calloc(found, sizeof(kc_hid_device_info_t));
            if (bigger) {
                free(list);
                list = bigger;
                cap = found;
                found = kc_hid_list_devices(vid, list, cap);
            }
        }
        limit = (found < cap) ? found : cap;
    }

    if (json_mode) {
        printf("[");
        for (size_t i = 0; list && i < limit; ++i) {
            char prod_utf8[512];
            char prod_esc[1024];
            wide_to_utf8(list[i].product, prod_utf8, sizeof(prod_utf8));
            kc_json_escape(prod_utf8, prod_esc, sizeof(prod_esc));
            printf("%s{\"vid\":\"0x%04x\",\"pid\":\"0x%04x\",\"interface\":%d,"
                   "\"usage_page\":\"0x%04x\",\"usage\":\"0x%04x\",\"product\":\"%s\"}",
                   (i > 0U) ? "," : "",
                   list[i].vid,
                   list[i].pid,
                   list[i].interface_number,
                   list[i].usage_page,
                   list[i].usage,
                   prod_esc);
        }
        printf("]\n");
        free(list);
        return;
    }

    if (limit == 0U) {
        wprintf(L"No Keychron HID devices found for VID 0x%04x.\n", vid);
        free(list);
        return;
    }

    wprintf(L"%-8ls%-11ls%-12ls%-8ls%ls\n",
            L"PID", L"Interface", L"UsagePage", L"Usage", L"Product");
    for (size_t i = 0; list && i < limit; ++i) {
        wprintf(L"0x%04x  %-11d0x%04x      0x%04x  %ls\n",
                list[i].pid,
                list[i].interface_number,
                list[i].usage_page,
                list[i].usage,
                list[i].product);
    }
    free(list);
}

static void kc_cli_print_reading(const kc_hid_session_t *session,
                                 uint16_t vid,
                                 uint16_t pid,
                                 int interface_num,
                                 uint8_t pct,
                                 bool charging,
                                 bool raw_mode,
                                 bool json_mode,
                                 bool watch_mode) {
    if (json_mode) {
        char prod_utf8[512] = "";
        char prod_esc[1024] = "";
        uint16_t out_vid = session->has_info ? session->cached_info.vid : vid;
        uint16_t out_pid = session->has_info ? session->cached_info.pid : pid;
        int out_iface = session->has_info ? session->cached_info.interface_number : interface_num;
        if (session->has_info) {
            wide_to_utf8(session->cached_info.product, prod_utf8, sizeof(prod_utf8));
            kc_json_escape(prod_utf8, prod_esc, sizeof(prod_esc));
        }
        char paired_field[48] = "";
        if (session->paired_pid != 0U) {
            snprintf(paired_field, sizeof(paired_field), ",\"paired_pid\":\"0x%04x\"",
                     (unsigned)session->paired_pid);
        }
        char link_field[32] = "";
        const char *link_a = kc_hid_link_label_a(session->active_link);
        if (link_a[0] != '\0') {
            snprintf(link_field, sizeof(link_field), ",\"link\":\"%s\"", link_a);
        }
        char telem_field[96] = "";
        if (session->telemetry.valid) {
            snprintf(telem_field, sizeof(telem_field),
                     ",\"profile\":%u,\"dpi\":%u,\"polling_hz\":%u",
                     (unsigned)session->telemetry.profile_current + 1U,
                     (unsigned)session->telemetry.dpi_value,
                     (unsigned)session->telemetry.polling_hz);
        }
        printf("{\"ok\":true,\"vid\":\"0x%04x\",\"pid\":\"0x%04x\",\"interface\":%d,"
               "\"protocol\":\"%s\",\"product\":\"%s\"%s%s%s,\"battery\":%u,\"charging\":%s}\n",
               out_vid, out_pid, out_iface, kc_proto_name(session->active_proto),
               prod_esc, paired_field, link_field, telem_field,
               (unsigned)pct, charging ? "true" : "false");
        fflush(stdout);
    } else if (raw_mode) {
        wprintf(L"%u\n", (unsigned)pct);
        fflush(stdout);
    } else {
        const char *link = kc_hid_link_label_a(session->active_link);
        wchar_t suffix[48] = L"";
        if (link[0] != '\0' && charging) {
            _snwprintf(suffix, 48, L" (%hs, charging)", link);
        } else if (link[0] != '\0') {
            _snwprintf(suffix, 48, L" (%hs)", link);
        } else if (charging) {
            _snwprintf(suffix, 48, L" (charging)");
        }
        suffix[47] = L'\0';
        if (watch_mode) {
            SYSTEMTIME lt;
            GetLocalTime(&lt);
            wprintf(L"[%02u:%02u:%02u] Battery: %u%%%ls\n",
                    (unsigned)lt.wHour, (unsigned)lt.wMinute, (unsigned)lt.wSecond,
                    (unsigned)pct, suffix);
            fflush(stdout);
        } else {
            wprintf(L"Battery: %u%%%ls\n", (unsigned)pct, suffix);
        }
    }
}

static void kc_cli_print_status_error(kc_hid_status_t st, bool json_mode, bool watch_mode) {
    if (json_mode) {
        char err_utf8[128];
        char err_esc[256];
        wide_to_utf8(kc_hid_status_text_w(st), err_utf8, sizeof(err_utf8));
        kc_json_escape(err_utf8, err_esc, sizeof(err_esc));
        printf("{\"ok\":false,\"error\":\"%s\"}\n", err_esc);
        fflush(stdout);
    } else if (watch_mode) {
        SYSTEMTIME lt;
        GetLocalTime(&lt);
        fwprintf(stderr, L"[%02u:%02u:%02u] Error: %ls\n",
                 (unsigned)lt.wHour, (unsigned)lt.wMinute, (unsigned)lt.wSecond,
                 kc_hid_status_text_w(st));
        fflush(stderr);
    } else {
        fwprintf(stderr, L"Error: %ls\n", kc_hid_status_text_w(st));
    }
}

static int kc_cli_run_once(kc_hid_session_t *session,
                           uint16_t vid,
                           uint16_t pid,
                           int interface_num,
                           int timeout_ms,
                           HANDLE cancel_event,
                           bool debug,
                           bool raw_mode,
                           bool json_mode,
                           bool watch_mode) {
    uint8_t pct = 0;
    bool charging = false;
    kc_hid_status_t st = kc_hid_query_battery(
        session, vid, pid, interface_num, watch_mode ? 2U : 3U, (uint32_t)timeout_ms,
        cancel_event, debug, stderr, &pct, &charging);
    if (st == KC_HID_CANCELLED) {
        return -1;
    }
    if (st != KC_HID_OK) {
        kc_cli_print_status_error(st, json_mode, watch_mode);
        return 1;
    }
    kc_cli_print_reading(session, vid, pid, interface_num, pct, charging,
                         raw_mode, json_mode, watch_mode);
    return 0;
}

static void kc_cli_notify_tray_and_gui(void) {
    HWND tray = FindWindowW(L"KeychronBatteryTrayWindow", NULL);
    if (tray) {
        PostMessageW(tray, WM_APP + 4 /* WM_APP_REMOTE_REFRESH */, 0, 0);
    }
    HWND gui = FindWindowW(L"KeychronMouseGuiWnd", NULL);
    if (gui) {
        PostMessageW(gui, WM_APP + 21 /* WM_APP_TRAY_SYNC */, 0, 0);
    }
}

static int kc_cli_send_pipe_cmd(const wchar_t *wcmd, bool json_mode) {
    char cmd_u8[512];
    wide_to_utf8(wcmd, cmd_u8, sizeof(cmd_u8));
    kc_ipc_cmd_t parsed;
    if (!kc_ipc_parse_command(cmd_u8, &parsed)) {
        if (json_mode) {
            printf("{\"ok\":false,\"error\":\"invalid pipe command\"}\n");
        } else {
            fwprintf(stderr, L"Invalid pipe command: %ls\n", wcmd);
        }
        return 2;
    }

    char tx[520];
    int tlen = snprintf(tx, sizeof(tx), "%s\n", cmd_u8);
    if (tlen <= 0 || (size_t)tlen >= sizeof(tx)) {
        if (json_mode) {
            printf("{\"ok\":false,\"error\":\"command too long\"}\n");
        } else {
            fwprintf(stderr, L"Error: pipe command too long.\n");
        }
        return 2;
    }

    const wchar_t *pipe_name = L"\\\\.\\pipe\\KeychronMouseSuiteIPC";
    HANDLE pipe = CreateFileW(pipe_name, GENERIC_READ | GENERIC_WRITE, 0U, NULL,
                              OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (pipe == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY) {
        if (WaitNamedPipeW(pipe_name, 2000U)) {
            pipe = CreateFileW(pipe_name, GENERIC_READ | GENERIC_WRITE, 0U, NULL,
                               OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        }
    }
    if (pipe == INVALID_HANDLE_VALUE) {
        if (json_mode) {
            printf("{\"ok\":false,\"error\":\"tray pipe unavailable\"}\n");
        } else {
            fwprintf(stderr, L"Error: keychron-battery-tray IPC pipe unavailable.\n");
        }
        return 1;
    }

    HANDLE io_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!io_ev) {
        CloseHandle(pipe);
        if (json_mode) {
            printf("{\"ok\":false,\"error\":\"event allocation failed\"}\n");
        } else {
            fwprintf(stderr, L"Error: failed creating IPC event.\n");
        }
        return 1;
    }

    OVERLAPPED wov;
    memset(&wov, 0, sizeof(wov));
    wov.hEvent = io_ev;
    DWORD wr = 0U;
    BOOL wok = WriteFile(pipe, tx, (DWORD)tlen, &wr, &wov);
    if (!wok && GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(io_ev, 3000U) == WAIT_OBJECT_0) {
            wok = GetOverlappedResult(pipe, &wov, &wr, FALSE);
        } else {
            CancelIoEx(pipe, &wov);
            GetOverlappedResult(pipe, &wov, &wr, TRUE);
        }
    }
    wok = wok && (wr == (DWORD)tlen);

    char rx[1024];
    memset(rx, 0, sizeof(rx));
    size_t total_rd = 0U;
    bool rok = wok;
    ULONGLONG deadline = GetTickCount64() + 3000ULL;
    while (rok && total_rd < sizeof(rx) - 1U) {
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
        BOOL ok_chunk = ReadFile(pipe, rx + total_rd, (DWORD)(sizeof(rx) - 1U - total_rd), &rd, &rov);
        if (!ok_chunk && GetLastError() == ERROR_IO_PENDING) {
            if (WaitForSingleObject(io_ev, rem_ms) == WAIT_OBJECT_0) {
                ok_chunk = GetOverlappedResult(pipe, &rov, &rd, FALSE);
            } else {
                CancelIoEx(pipe, &rov);
                GetOverlappedResult(pipe, &rov, &rd, TRUE);
                ok_chunk = FALSE;
            }
        }
        if (!ok_chunk) {
            if (GetLastError() == ERROR_BROKEN_PIPE && total_rd > 0U) {
                break;
            }
            rok = false;
            break;
        }
        if (rd == 0U) {
            break;
        }
        total_rd += (size_t)rd;
        if (memchr(rx, '\n', total_rd) != NULL) {
            break;
        }
    }
    CloseHandle(io_ev);
    CloseHandle(pipe);
    if (!rok || total_rd == 0U) {
        if (json_mode) {
            printf("{\"ok\":false,\"error\":\"pipe i/o failed\"}\n");
        } else {
            fwprintf(stderr, L"Error: failed reading IPC response.\n");
        }
        return 1;
    }
    rx[total_rd] = '\0';
    printf("%s", rx);
    if (rx[total_rd - 1U] != '\n') {
        printf("\n");
    }
    return (strstr(rx, "\"ok\":true") != NULL) ? 0 : 1;
}

static int kc_cli_print_rawaccel(bool json_mode) {
    kc_aim_persist_t aim;
    bool has_aim = kc_aim_load_persist(&aim) && aim.analysis.valid;

    kc_ra_status_t st;
    kc_ra_probe_status(aim.writer_path, &st);
    const kc_ra_live_info_t *lv = &st.live;

    kc_ra_profile_fields_t target;
    memset(&target, 0, sizeof(target));
    bool matches_aim = false;
    if (has_aim) {
        kc_aim_params_to_rawaccel(&aim.analysis.fitted, aim.strength_pct, aim.rotation_only, &target);
        matches_aim = kc_ra_live_matches_aim(lv, &target, aim.m7_only);
    }

    const char *scope_s = "none";
    if (lv->live_read_ok && lv->profile_count > 0U) {
        if (lv->state == KC_RA_DRV_BYPASSED_M7) {
            scope_s = "bypassed";
        } else if (lv->m7_only_scope) {
            scope_s = "m7_only";
        } else if (lv->default_disabled) {
            scope_s = "custom_devices";
        } else {
            scope_s = "global";
        }
    }
    bool active_for_m7 = (lv->state == KC_RA_DRV_ACTIVE);
    bool is_id = (lv->state == KC_RA_DRV_IDENTITY_1TO1);

    char ver_s[32] = "";
    if (lv->has_version) {
        snprintf(ver_s, sizeof(ver_s), "%d.%d.%d",
                 (int)lv->ver_major, (int)lv->ver_minor, (int)lv->ver_patch);
    }

    if (json_mode) {
        char prof_esc[256];
        char writer_u8[MAX_PATH * 3];
        char writer_esc[MAX_PATH * 3 + 64];
        kc_json_escape(lv->profile_name, prof_esc, sizeof(prof_esc));
        wide_to_utf8(st.writer_found ? st.writer_path : L"", writer_u8, sizeof(writer_u8));
        kc_json_escape(writer_u8, writer_esc, sizeof(writer_esc));
        printf("{\"ok\":true,\"driver_installed\":%s,\"version\":\"%s\",\"live_supported\":%s,"
               "\"state\":\"%s\",\"active_for_m7\":%s,\"is_identity_1to1\":%s,"
               "\"matches_aim_lab\":%s,\"profile_count\":%u,\"device_count\":%u,"
               "\"scope\":\"%s\",\"accel_mode\":\"%s\",\"profile_name\":\"%s\","
               "\"rotation_deg\":%.4f,\"output_dpi\":%.4f,\"input_dpi\":%d,"
               "\"effective_sens_mult\":%.6f,\"yx_ratio\":%.6f,\"lr_ratio\":%.6f,\"ud_ratio\":%.6f,"
               "\"writer_found\":%s,\"writer_path\":\"%s\"}\n",
               lv->driver_installed ? "true" : "false",
               ver_s,
               lv->live_read_ok ? "true" : "false",
               kc_ra_driver_state_name(lv->state),
               active_for_m7 ? "true" : "false",
               is_id ? "true" : "false",
               matches_aim ? "true" : "false",
               (unsigned)lv->profile_count,
               (unsigned)lv->device_count,
               scope_s,
               kc_ra_accel_mode_name(lv->accel_x_mode),
               prof_esc,
               lv->cfg.rotation_deg,
               lv->cfg.output_dpi,
               (int)lv->input_dpi,
               lv->effective_sens_mult,
               lv->cfg.yx_ratio,
               lv->cfg.lr_ratio,
               lv->cfg.ud_ratio,
               st.writer_found ? "true" : "false",
               writer_esc);
        fflush(stdout);
        return 0;
    }

    if (!lv->driver_installed) {
        wprintf(L"RawAccel Driver: Not installed\n");
    } else if (lv->has_version) {
        wprintf(L"RawAccel Driver: Installed (v%d.%d.%d)\n",
                (int)lv->ver_major, (int)lv->ver_minor, (int)lv->ver_patch);
    } else {
        wprintf(L"RawAccel Driver: Installed (version query failed)\n");
    }

    switch (lv->state) {
        case KC_RA_DRV_NOT_INSTALLED:
            wprintf(L"Status:          Not installed\n");
            break;
        case KC_RA_DRV_UNSUPPORTED_VER:
            wprintf(L"Status:          Live check unsupported (requires v1.7.x)\n");
            break;
        case KC_RA_DRV_EMPTY:
            wprintf(L"Status:          Not applied (driver empty, 1:1 raw)\n");
            break;
        case KC_RA_DRV_BYPASSED_M7:
            wprintf(L"Status:          Bypassed for Keychron M7 (1:1 raw)\n");
            break;
        case KC_RA_DRV_IDENTITY_1TO1:
            wprintf(L"Status:          Identity 1:1 profile (1:1 raw)\n");
            break;
        case KC_RA_DRV_ACTIVE:
            wprintf(L"Status:          %ls\n",
                    matches_aim ? L"ACTIVE (Matches Aim Lab)"
                                : (has_aim ? L"ACTIVE (Differs from Aim Lab)" : L"ACTIVE (Custom profile)"));
            break;
    }

    if (lv->live_read_ok && lv->profile_count > 0U) {
        wprintf(L"Scope:           %hs (%u profile(s), %u device(s))\n",
                scope_s, (unsigned)lv->profile_count, (unsigned)lv->device_count);
        if (lv->profile_name[0] != '\0') {
            wprintf(L"Profile:         %hs\n", lv->profile_name);
        }
        wprintf(L"Parameters:      %hs%ls | Rot %+.2f deg | DPI %.1f (Sens %.3fx) | Y/X %.4f | L/R %.4f | U/D %.4f\n",
                kc_ra_accel_mode_name(lv->accel_x_mode),
                lv->whole_accel ? L"" : L" (by-comp)",
                lv->cfg.rotation_deg,
                lv->cfg.output_dpi,
                lv->effective_sens_mult,
                lv->cfg.yx_ratio,
                lv->cfg.lr_ratio,
                lv->cfg.ud_ratio);
    }
    wprintf(L"Writer:          %ls\n", st.writer_found ? st.writer_path : L"Not found");
    if (has_aim) {
        wprintf(L"Aim Lab Target:  Rot %+.2f deg | DPI %.1f | Y/X %.4f | L/R %.4f | U/D %.4f | %ls | Match: %ls\n",
                target.rotation_deg, target.output_dpi,
                target.yx_ratio, target.lr_ratio, target.ud_ratio,
                aim.m7_only ? L"M7 only" : L"Global",
                matches_aim ? L"YES" : L"NO");
    }
    fflush(stdout);
    return 0;
}

int wmain(int argc, wchar_t **argv) {
    SetSearchPathMode(BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE | BASE_SEARCH_PATH_PERMANENT);
    SetDllDirectoryW(L"");
    /* Without this, printing stops at the first letter outside ASCII in a name or path. */
    (void)setlocale(LC_CTYPE, ".UTF8");

    bool do_list = false;
    bool do_rawaccel = false;
    bool watch_mode = false;
    int watch_sec = 5;
    int set_profile = -1;
    int set_dpi = 0;
    int set_dpi_stage = -1;
    int set_rate = 0;
    const wchar_t *pipe_cmd = NULL;
    bool debug = false;
    bool raw_mode = false;
    bool json_mode = false;
    uint16_t vid = KEYCHRON_VID;
    uint16_t pid = 0U;
    int interface_num = -1;
    int timeout_ms = 1500;

    for (int i = 1; i < argc; ++i) {
        const wchar_t *arg = argv[i];
        if (wcscmp(arg, L"--list") == 0) {
            do_list = true;
        } else if (wcscmp(arg, L"--watch") == 0) {
            watch_mode = true;
            if (i + 1 < argc &&
                (argv[i + 1][0] != L'-' || (argv[i + 1][1] >= L'0' && argv[i + 1][1] <= L'9'))) {
                if (!kc_parse_int_range_w(argv[++i], 1, 3600, &watch_sec)) {
                    fwprintf(stderr, L"Invalid --watch interval (expected 1-3600 seconds): %ls\n", argv[i]);
                    return 2;
                }
            }
        } else if (wcscmp(arg, L"--debug") == 0) {
            debug = true;
        } else if (wcscmp(arg, L"--raw") == 0) {
            raw_mode = true;
        } else if (wcscmp(arg, L"--json") == 0) {
            json_mode = true;
        } else if (wcscmp(arg, L"--version") == 0 || wcscmp(arg, L"-v") == 0) {
            printf("keychron-battery %s\n", KC_APP_VERSION);
            return 0;
        } else if (wcscmp(arg, L"--help") == 0 || wcscmp(arg, L"-h") == 0) {
            print_usage();
            return 0;
        } else if (wcscmp(arg, L"--vid") == 0 && i + 1 < argc) {
            if (!kc_parse_u16_w(argv[++i], &vid)) {
                fwprintf(stderr, L"Invalid --vid value: %ls\n", argv[i]);
                return 2;
            }
        } else if (wcscmp(arg, L"--pid") == 0 && i + 1 < argc) {
            if (!kc_parse_u16_w(argv[++i], &pid)) {
                fwprintf(stderr, L"Invalid --pid value: %ls\n", argv[i]);
                return 2;
            }
        } else if (wcscmp(arg, L"--interface") == 0 && i + 1 < argc) {
            if (!kc_parse_int_range_w(argv[++i], 0, 255, &interface_num)) {
                fwprintf(stderr, L"Invalid --interface value: %ls\n", argv[i]);
                return 2;
            }
        } else if (wcscmp(arg, L"--timeout") == 0 && i + 1 < argc) {
            if (!kc_parse_int_range_w(argv[++i], 100, 10000, &timeout_ms)) {
                fwprintf(stderr, L"Invalid --timeout value (expected 100-10000): %ls\n", argv[i]);
                return 2;
            }
        } else if (wcscmp(arg, L"--profile") == 0 && i + 1 < argc) {
            if (!kc_parse_int_range_w(argv[++i], 1, 5, &set_profile)) {
                fwprintf(stderr, L"Invalid --profile value (expected 1-5): %ls\n", argv[i]);
                return 2;
            }
        } else if (wcscmp(arg, L"--set-dpi") == 0 && i + 1 < argc) {
            if (!kc_parse_int_range_w(argv[++i], 50, 30000, &set_dpi)) {
                fwprintf(stderr, L"Invalid --set-dpi value (expected 50-30000): %ls\n", argv[i]);
                return 2;
            }
        } else if (wcscmp(arg, L"--set-dpi-stage") == 0 && i + 1 < argc) {
            if (!kc_parse_int_range_w(argv[++i], 1, 5, &set_dpi_stage)) {
                fwprintf(stderr, L"Invalid --set-dpi-stage value (expected 1-5): %ls\n", argv[i]);
                return 2;
            }
        } else if (wcscmp(arg, L"--set-rate") == 0 && i + 1 < argc) {
            uint8_t dummy_code = 0U;
            if (!kc_parse_int_range_w(argv[++i], 125, 8000, &set_rate) ||
                !kc_m7_polling_code_for_hz((uint32_t)set_rate, &dummy_code)) {
                fwprintf(stderr, L"Invalid --set-rate value (use 125/250/500/1000/2000/4000/8000): %ls\n", argv[i]);
                return 2;
            }
        } else if (wcscmp(arg, L"--pipe-cmd") == 0 && i + 1 < argc) {
            pipe_cmd = argv[++i];
        } else if (wcscmp(arg, L"--rawaccel") == 0) {
            do_rawaccel = true;
        } else {
            fwprintf(stderr, L"Unknown or incomplete argument: %ls\n", arg);
            print_usage();
            return 2;
        }
    }

    if (pipe_cmd) {
        return kc_cli_send_pipe_cmd(pipe_cmd, json_mode);
    }
    if (do_list && watch_mode) {
        fwprintf(stderr, L"--list and --watch cannot be combined.\n");
        return 2;
    }
    if (raw_mode && (json_mode || do_list)) {
        fwprintf(stderr, L"--raw cannot be combined with --json or --list.\n");
        return 2;
    }
    bool has_writes = (set_profile >= 1 || set_dpi > 0 || set_dpi_stage >= 1 || set_rate > 0);
    if (do_rawaccel && (do_list || watch_mode || raw_mode || has_writes)) {
        fwprintf(stderr, L"--rawaccel cannot be combined with --list, --watch, --raw, or write options.\n");
        return 2;
    }
    if (has_writes && (do_list || watch_mode)) {
        fwprintf(stderr, L"Configuration write options cannot be combined with --list or --watch.\n");
        return 2;
    }
    if (do_rawaccel) {
        return kc_cli_print_rawaccel(json_mode);
    }
    if (!do_list && vid == 0U) {
        fwprintf(stderr, L"--vid 0 can only be used with --list.\n");
        return 2;
    }

    if (do_list) {
        list_interfaces(vid, json_mode);
        return 0;
    }

    kc_hid_session_t session;
    kc_hid_session_init(&session);

    if (has_writes) {
        kc_m7_hid_t m7;
        kc_m7_hid_init(&m7, NULL);
        kc_m7_hid_set_target(&m7, vid, pid, interface_num);
        wchar_t err[192] = L"";

        if (set_profile >= 1) {
            kc_hid_status_t pst = kc_m7_hid_set_profile(
                &m7, (uint8_t)(set_profile - 1), KC_M7_MAX_PROFILES, err);
            if (pst != KC_HID_OK) {
                kc_m7_hid_close(&m7);
                if (json_mode) {
                    char err_u8[256], err_esc[512];
                    wide_to_utf8(err[0] ? err : kc_hid_status_text_w(pst), err_u8, sizeof(err_u8));
                    kc_json_escape(err_u8, err_esc, sizeof(err_esc));
                    printf("{\"ok\":false,\"error\":\"%s\"}\n", err_esc);
                } else {
                    fwprintf(stderr, L"Error: %ls\n", err[0] ? err : kc_hid_status_text_w(pst));
                }
                return 1;
            }
            if (set_dpi > 0 || set_dpi_stage >= 1 || set_rate > 0) {
                Sleep(60U);
            }
        }

        if (set_dpi > 0 || set_dpi_stage >= 1 || set_rate > 0) {
            kc_m7_full_state_t *fst = (kc_m7_full_state_t *)calloc(1U, sizeof(kc_m7_full_state_t));
            kc_hid_status_t fst_st = fst ? kc_m7_hid_read_all(&m7, fst) : KC_HID_IO_ERROR;
            if (!fst || fst_st != KC_HID_OK) {
                const wchar_t *msg = (fst && fst->last_error[0]) ? fst->last_error : kc_hid_status_text_w(fst_st);
                if (json_mode) {
                    char err_u8[256], err_esc[512];
                    wide_to_utf8(msg, err_u8, sizeof(err_u8));
                    kc_json_escape(err_u8, err_esc, sizeof(err_esc));
                    printf("{\"ok\":false,\"error\":\"%s\"}\n", err_esc);
                } else {
                    fwprintf(stderr, L"Error: %ls\n", msg);
                }
                free(fst);
                kc_m7_hid_close(&m7);
                return 1;
            }

            kc_hid_status_t wst = KC_HID_OK;
            if (set_dpi_stage >= 1) {
                uint8_t stg = (uint8_t)(set_dpi_stage - 1);
                if (stg >= fst->snap.base.dpi.stage_count) stg = (uint8_t)(fst->snap.base.dpi.stage_count - 1U);
                for (size_t w = 0U; w < 3U; ++w) {
                    fst->snap.base.dpi.active_stage[w] = stg;
                    fst->snap.base.dpi.stage_y[w] = stg;
                }
            }
            if (set_dpi > 0) {
                uint8_t wm = (m7.work_mode < 3U) ? m7.work_mode : 0U;
                uint8_t stg = fst->snap.base.dpi.active_stage[wm];
                if (stg >= fst->snap.base.dpi.stage_count) stg = 0U;
                fst->snap.base.dpi.values[stg] = (uint16_t)set_dpi;
                fst->snap.base.dpi.values_y[stg] = (uint16_t)set_dpi;
            }
            if (set_dpi > 0 || set_dpi_stage >= 1) {
                wst = kc_m7_hid_set_dpi(&m7, &fst->snap.base.dpi,
                                        fst->features.dpi_separate_support,
                                        fst->dev_info.version, err);
            }
            if (wst == KC_HID_OK && set_rate > 0) {
                uint8_t code = 0U;
                kc_m7_polling_code_for_hz((uint32_t)set_rate, &code);
                kc_m7_polling_config_t *pc = &fst->snap.base.polling;
                bool sep = fst->features.report_rate_separate_support;
                bool is_wl = (m7.work_mode == 1U);
                uint8_t *cnt_p = sep ? (is_wl ? &pc->wireless_count : &pc->wired_count) : &pc->stage_count;
                uint8_t *act_p = sep ? (is_wl ? &pc->wireless_active : &pc->wired_active) : &pc->active_stage[m7.work_mode < 3U ? m7.work_mode : 0U];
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
                wst = kc_m7_hid_set_polling(&m7, pc, sep, err);
            }
            free(fst);
            if (wst != KC_HID_OK) {
                kc_m7_hid_close(&m7);
                if (json_mode) {
                    char err_u8[256], err_esc[512];
                    wide_to_utf8(err[0] ? err : kc_hid_status_text_w(wst), err_u8, sizeof(err_u8));
                    kc_json_escape(err_u8, err_esc, sizeof(err_esc));
                    printf("{\"ok\":false,\"error\":\"%s\"}\n", err_esc);
                } else {
                    fwprintf(stderr, L"Error: %ls\n", err[0] ? err : kc_hid_status_text_w(wst));
                }
                return 1;
            }
        }

        kc_m7_hid_close(&m7);
        kc_cli_notify_tray_and_gui();
        Sleep(50U);
        int rc = kc_cli_run_once(
            &session, vid, pid, interface_num, timeout_ms, NULL,
            debug, raw_mode, json_mode, false);
        if (rc == 0 && set_dpi >= 30000 && !json_mode && !raw_mode &&
            session.telemetry.valid && session.telemetry.dpi_value == 29950U) {
            fwprintf(stderr, L"Note: M7 8K firmware caps DPI at 29950 (rejects 30000); applied 29950 DPI.\n");
        }
        return (rc == 0) ? 0 : 1;
    }

    if (!watch_mode) {
        int rc = kc_cli_run_once(
            &session, vid, pid, interface_num, timeout_ms, NULL,
            debug, raw_mode, json_mode, false);
        return (rc == 0) ? 0 : 1;
    }

    HANDLE stop_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!stop_ev) {
        return 1;
    }
    g_cli_stop_event = stop_ev;
    SetConsoleCtrlHandler(kc_cli_ctrl_handler, TRUE);

    for (;;) {
        int rc = kc_cli_run_once(
            &session, vid, pid, interface_num, timeout_ms, stop_ev,
            debug, raw_mode, json_mode, true);
        if (rc < 0) {
            break;
        }
        if (WaitForSingleObject(stop_ev, (DWORD)watch_sec * 1000U) == WAIT_OBJECT_0) {
            break;
        }
    }

    SetConsoleCtrlHandler(kc_cli_ctrl_handler, FALSE);
    AcquireSRWLockExclusive(&g_cli_stop_lock);
    g_cli_stop_event = NULL;
    ReleaseSRWLockExclusive(&g_cli_stop_lock);
    CloseHandle(stop_ev);
    return 0;
}

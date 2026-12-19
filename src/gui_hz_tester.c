#include "gui_state.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KC_HZ_WND_CLASS   L"KeychronHzTesterWnd"
#define KC_HZ_TIMER_ID    55U
#define KC_HZ_RAW_CAP     8U

#define IDC_HZ_FILTER_BTN 801
#define IDC_HZ_RESET_BTN  802
#define IDC_HZ_CLOSE_BTN  803

typedef struct kc_hz_raw_cache_entry {
    HANDLE hdev;
    bool is_kc;
} kc_hz_raw_cache_entry_t;

typedef struct kc_hz_dlg_state {
    kc_gui_app_t *app;
    HWND hwnd;
    HWND btn_filter;
    HWND btn_reset;
    HWND btn_close;

    LARGE_INTEGER qpf;
    LARGE_INTEGER qpc_origin;
    kc_hz_meter_t meter;

    bool raw_registered;
    bool raw_failed;
    bool keychron_only;
    bool done;

    kc_hz_raw_cache_entry_t raw_cache[KC_HZ_RAW_CAP];
    size_t raw_cache_count;
    size_t raw_cache_evict;
} kc_hz_dlg_state_t;

static double kc_hz_now_ms(const kc_hz_dlg_state_t *st) {
    if (!st || st->qpf.QuadPart <= 0) {
        return 0.0;
    }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (now.QuadPart <= st->qpc_origin.QuadPart) {
        return 0.0;
    }
    return 1000.0 * (double)(now.QuadPart - st->qpc_origin.QuadPart) / (double)st->qpf.QuadPart;
}

static bool kc_hz_is_keychron_dev(kc_hz_dlg_state_t *st, HANDLE hdev) {
    if (!hdev) {
        return false;
    }
    for (size_t i = 0U; i < st->raw_cache_count; ++i) {
        if (st->raw_cache[i].hdev == hdev) {
            return st->raw_cache[i].is_kc;
        }
    }
    wchar_t name[512];
    UINT chars = (UINT)(sizeof(name) / sizeof(name[0]));
    memset(name, 0, sizeof(name));
    bool match = false;
    if (GetRawInputDeviceInfoW(hdev, RIDI_DEVICENAME, name, &chars) != (UINT)-1) {
        match = kc_raw_path_matches_target_w(name, KEYCHRON_VID, 0U);
    }
    if (st->raw_cache_count < KC_HZ_RAW_CAP) {
        st->raw_cache[st->raw_cache_count].hdev = hdev;
        st->raw_cache[st->raw_cache_count].is_kc = match;
        st->raw_cache_count++;
    } else {
        size_t slot = st->raw_cache_evict % KC_HZ_RAW_CAP;
        st->raw_cache[slot].hdev = hdev;
        st->raw_cache[slot].is_kc = match;
        st->raw_cache_evict = (slot + 1U) % KC_HZ_RAW_CAP;
    }
    return match;
}

static void kc_hz_draw_metric_tile(const kc_gui_app_t *app,
                                   HDC hdc,
                                   const RECT *rc,
                                   const wchar_t *label,
                                   const wchar_t *val,
                                   const wchar_t *sub,
                                   COLORREF val_col) {
    const kc_gui_theme_t *th = &app->theme;
    HBRUSH br = CreateSolidBrush(th->bg_card);
    HPEN pen = CreatePen(PS_SOLID, 1, th->border_card);
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, pen);
    RoundRect(hdc, rc->left, rc->top, rc->right, rc->bottom, kc_scale(app, 8), kc_scale(app, 8));
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(br);
    DeleteObject(pen);

    int px = rc->left + kc_scale(app, 12);
    int rx = rc->right - kc_scale(app, 10);
    SetBkMode(hdc, TRANSPARENT);

    HFONT of = (HFONT)SelectObject(hdc, app->font_small);
    SetTextColor(hdc, th->text_muted);
    RECT lrc = {px, rc->top + kc_scale(app, 8), rx, rc->top + kc_scale(app, 24)};
    DrawTextW(hdc, label, -1, &lrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(hdc, app->font_title);
    SetTextColor(hdc, val_col);
    RECT vrc = {px, rc->top + kc_scale(app, 24), rx, rc->top + kc_scale(app, 52)};
    DrawTextW(hdc, val, -1, &vrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(hdc, app->font_small);
    SetTextColor(hdc, th->text_secondary);
    RECT src = {px, rc->top + kc_scale(app, 52), rx, rc->bottom - kc_scale(app, 6)};
    DrawTextW(hdc, sub, -1, &src, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(hdc, of);
}

static void kc_hz_paint(kc_hz_dlg_state_t *st, HDC hdc, int w, int h) {
    if (!st || !st->app || w <= 16 || h <= 16) {
        return;
    }
    const kc_gui_app_t *app = st->app;
    const kc_gui_theme_t *th = &app->theme;

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    if (!mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return;
    }
    HGDIOBJ obmp = SelectObject(mem, bmp);

    RECT full = {0, 0, w, h};
    FillRect(mem, &full, th->br_canvas);

    int m = kc_scale(app, 14);
    int gap = kc_scale(app, 10);
    int inner_w = w - 2 * m;

    /* Top 4 Metric Tiles */
    int tile_h = kc_scale(app, 74);
    int tile_w = (inner_w - 3 * gap) / 4;
    double jit_ms = kc_hz_meter_jitter_ms(&st->meter);

    wchar_t v_live[32], s_live[48];
    wchar_t v_peak[32], s_peak[48];
    wchar_t v_avg[32], s_avg[48];
    wchar_t v_jit[32], s_jit[48];

    _snwprintf(v_live, 32, L"%.0f Hz", st->meter.current_hz);
    _snwprintf(s_live, 48, L"Moves: %llu", (unsigned long long)st->meter.total_moves);
    _snwprintf(v_peak, 32, L"%.0f Hz", st->meter.peak_hz);
    wcsncpy(s_peak, st->keychron_only ? L"Filter: Keychron only" : L"Filter: All mice", 47);
    _snwprintf(v_avg, 32, L"%.0f Hz", st->meter.avg_active_hz);
    _snwprintf(s_avg, 48, L"Mean dt: %.2f ms", st->meter.dt_count ? st->meter.dt_mean_ms : 0.0);
    if (st->meter.dt_count >= 2ULL) {
        _snwprintf(v_jit, 32, L"\x00B1%.2f ms", jit_ms);
        _snwprintf(s_jit, 48, L"Min %.2f / Max %.2f", st->meter.min_dt_ms, st->meter.max_dt_ms);
    } else {
        wcsncpy(v_jit, L"-- ms", 31);
        wcsncpy(s_jit, L"Move mouse continuously", 47);
    }
    v_live[31] = L'\0'; s_live[47] = L'\0';
    v_peak[31] = L'\0'; s_peak[47] = L'\0';
    v_avg[31] = L'\0';  s_avg[47] = L'\0';
    v_jit[31] = L'\0';  s_jit[47] = L'\0';

    RECT tr0 = {m, m, m + tile_w, m + tile_h};
    RECT tr1 = {tr0.right + gap, m, tr0.right + gap + tile_w, m + tile_h};
    RECT tr2 = {tr1.right + gap, m, tr1.right + gap + tile_w, m + tile_h};
    RECT tr3 = {tr2.right + gap, m, m + inner_w, m + tile_h};

    kc_hz_draw_metric_tile(app, mem, &tr0, L"LIVE POLLING RATE", v_live, s_live, th->accent);
    kc_hz_draw_metric_tile(app, mem, &tr1, L"PEAK MEASURED", v_peak, s_peak, th->text_primary);
    kc_hz_draw_metric_tile(app, mem, &tr2, L"AVG ACTIVE HZ", v_avg, s_avg, th->info);
    kc_hz_draw_metric_tile(app, mem, &tr3, L"INTERVAL JITTER", v_jit, s_jit,
                           (jit_ms > 0.35) ? th->warning : th->success);

    /* Middle Live Polling Sparkline Card */
    int chart_y = m + tile_h + gap;
    int foot_h = kc_scale(app, 36);
    int bnc_h = kc_scale(app, 118);
    int chart_h = h - chart_y - gap - bnc_h - gap - foot_h - m;
    if (chart_h < kc_scale(app, 140)) chart_h = kc_scale(app, 140);

    kc_gui_card_t c_chart;
    memset(&c_chart, 0, sizeof(c_chart));
    c_chart.rc = (RECT){m, chart_y, m + inner_w, chart_y + chart_h};
    wcsncpy(c_chart.title, L"Real-Time Polling Rate Timeline (WM_INPUT + QPC)", 95);
    wcsncpy(c_chart.subtitle, L"Move briskly in circles", 63);
    kc_theme_draw_card(mem, app, &c_chart);

    int px0 = c_chart.rc.left + kc_scale(app, 54);
    int py0 = c_chart.rc.top + kc_scale(app, 52);
    int px1 = c_chart.rc.right - kc_scale(app, 18);
    int py1 = c_chart.rc.bottom - kc_scale(app, 16);
    int pw = px1 - px0;
    int ph = py1 - py0;
    if (pw > 40 && ph > 40) {
        double max_hz = 1000.0;
        if (st->meter.peak_hz > 4200.0) max_hz = 8500.0;
        else if (st->meter.peak_hz > 2200.0) max_hz = 4500.0;
        else if (st->meter.peak_hz > 1100.0) max_hz = 2500.0;
        else if (st->meter.peak_hz > 550.0) max_hz = 1200.0;

        RECT plot_bg = {px0, py0, px1, py1};
        HBRUSH pbr = CreateSolidBrush(th->bg_input);
        FillRect(mem, &plot_bg, pbr);
        DeleteObject(pbr);

        static const int k_guides[5] = {125, 1000, 2000, 4000, 8000};
        SetBkMode(mem, TRANSPARENT);
        HFONT of = (HFONT)SelectObject(mem, app->font_small);
        SetTextColor(mem, th->text_muted);
        HPEN gpen = CreatePen(PS_DOT, 1, th->border_card);
        HGDIOBJ op = SelectObject(mem, gpen);
        for (int g = 0; g < 5; ++g) {
            if ((double)k_guides[g] > max_hz) continue;
            int gy = py1 - (int)((double)ph * ((double)k_guides[g] / max_hz));
            MoveToEx(mem, px0, gy, NULL);
            LineTo(mem, px1, gy);
            wchar_t glbl[16];
            _snwprintf(glbl, 16, L"%d", k_guides[g]);
            RECT grc = {c_chart.rc.left + kc_scale(app, 6), gy - kc_scale(app, 8),
                        px0 - kc_scale(app, 6), gy + kc_scale(app, 8)};
            DrawTextW(mem, glbl, -1, &grc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        SelectObject(mem, op);
        DeleteObject(gpen);
        SelectObject(mem, of);

        HPEN bpen = CreatePen(PS_SOLID, 1, th->border_ctrl);
        HGDIOBJ ob = SelectObject(mem, GetStockObject(NULL_BRUSH));
        op = SelectObject(mem, bpen);
        Rectangle(mem, px0, py0, px1, py1);
        SelectObject(mem, op);
        SelectObject(mem, ob);
        DeleteObject(bpen);

        if (st->meter.hist_count >= 2U) {
            size_t n = st->meter.hist_count;
            size_t start = (st->meter.hist_head + KC_HZ_HIST_LEN - n) % KC_HZ_HIST_LEN;
            POINT pts[KC_HZ_HIST_LEN];
            for (size_t i = 0U; i < n; ++i) {
                size_t idx = (start + i) % KC_HZ_HIST_LEN;
                double v = st->meter.hist_hz[idx];
                if (v < 0.0) v = 0.0;
                if (v > max_hz) v = max_hz;
                int x = px0 + (int)((double)(pw - 2) * (double)i / (double)(KC_HZ_HIST_LEN - 1U)) + 1;
                int y = py1 - 1 - (int)((double)(ph - 2) * (v / max_hz));
                pts[i].x = x;
                pts[i].y = y;
            }
            int lpw = kc_scale(app, 2);
            if (lpw < 2) lpw = 2;
            HPEN lpen = CreatePen(PS_SOLID, lpw, th->accent);
            op = SelectObject(mem, lpen);
            Polyline(mem, pts, (int)n);
            SelectObject(mem, op);
            DeleteObject(lpen);
        }
    }

    /* Bottom Switch Bounce / Double-Click Check Card */
    int bnc_y = chart_y + chart_h + gap;
    kc_gui_card_t c_bnc;
    memset(&c_bnc, 0, sizeof(c_bnc));
    c_bnc.rc = (RECT){m, bnc_y, m + inner_w, bnc_y + bnc_h};
    wcsncpy(c_bnc.title, L"Switch Bounce & Double-Click Health Check", 95);
    wcsncpy(c_bnc.subtitle, L"Flags accidental < 30 ms switch chatter", 63);
    kc_theme_draw_card(mem, app, &c_bnc);

    static const wchar_t *k_bnames[KC_HZ_BTN_COUNT] = {
        L"Left (LMB)", L"Right (RMB)", L"Middle (MMB)", L"Back (MB4)", L"Forward (MB5)"
    };
    int bx0 = c_bnc.rc.left + kc_scale(app, 14);
    int by0 = c_bnc.rc.top + kc_scale(app, 48);
    int bcol_gap = kc_scale(app, 8);
    int bcol_w = ((inner_w - kc_scale(app, 28)) - 4 * bcol_gap) / 5;
    int bcol_h = c_bnc.rc.bottom - kc_scale(app, 10) - by0;
    for (int i = 0; i < (int)KC_HZ_BTN_COUNT; ++i) {
        RECT cell = {bx0 + i * (bcol_w + bcol_gap), by0, bx0 + i * (bcol_w + bcol_gap) + bcol_w, by0 + bcol_h};
        bool has_bnc = st->meter.bounce_count[i] > 0U;
        HBRUSH cbr = CreateSolidBrush(th->bg_card_alt);
        HPEN cpen = CreatePen(PS_SOLID, 1, has_bnc ? th->danger_border : th->border_ctrl);
        HGDIOBJ ob = SelectObject(mem, cbr);
        HGDIOBJ op = SelectObject(mem, cpen);
        RoundRect(mem, cell.left, cell.top, cell.right, cell.bottom, kc_scale(app, 6), kc_scale(app, 6));
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(cbr);
        DeleteObject(cpen);

        SetBkMode(mem, TRANSPARENT);
        HFONT of = (HFONT)SelectObject(mem, app->font_small);
        SetTextColor(mem, th->text_primary);
        RECT t1 = {cell.left + 4, cell.top + kc_scale(app, 4), cell.right - 4, cell.top + kc_scale(app, 20)};
        DrawTextW(mem, k_bnames[i], -1, &t1, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        wchar_t t2txt[32];
        if (st->meter.min_click_dt_ms[i] > 0.0) {
            _snwprintf(t2txt, 32, L"%u clks \x00B7 %.0f ms",
                       (unsigned)st->meter.click_count[i], st->meter.min_click_dt_ms[i]);
        } else {
            _snwprintf(t2txt, 32, L"%u clks", (unsigned)st->meter.click_count[i]);
        }
        t2txt[31] = L'\0';
        SetTextColor(mem, th->text_secondary);
        RECT t2 = {cell.left + 4, cell.top + kc_scale(app, 20), cell.right - 4, cell.top + kc_scale(app, 36)};
        DrawTextW(mem, t2txt, -1, &t2, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        wchar_t t3txt[24];
        if (has_bnc) {
            _snwprintf(t3txt, 24, L"%u BOUNCE!", (unsigned)st->meter.bounce_count[i]);
            SetTextColor(mem, th->danger_text);
        } else if (st->meter.click_count[i] > 0U) {
            wcsncpy(t3txt, L"Clean", 23);
            SetTextColor(mem, th->success);
        } else {
            wcsncpy(t3txt, L"Ready", 23);
            SetTextColor(mem, th->text_muted);
        }
        t3txt[23] = L'\0';
        RECT t3 = {cell.left + 4, cell.top + kc_scale(app, 34), cell.right - 4, cell.bottom - kc_scale(app, 2)};
        DrawTextW(mem, t3txt, -1, &t3, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(mem, of);
    }

    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, obmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

static void kc_hz_layout(kc_hz_dlg_state_t *st, int w, int h) {
    if (!st || !st->app) return;
    const kc_gui_app_t *app = st->app;
    int m = kc_scale(app, 14);
    int bh = kc_scale(app, 30);
    int y = h - m - bh;
    MoveWindow(st->btn_filter, m, y, kc_scale(app, 196), bh, TRUE);
    int rw = kc_scale(app, 118);
    int cw = kc_scale(app, 98);
    MoveWindow(st->btn_close, w - m - cw, y, cw, bh, TRUE);
    MoveWindow(st->btn_reset, w - m - cw - kc_scale(app, 8) - rw, y, rw, bh, TRUE);
}

static LRESULT CALLBACK kc_hz_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    kc_hz_dlg_state_t *st = (kc_hz_dlg_state_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CREATE: {
            const CREATESTRUCTW *cs = (const CREATESTRUCTW *)lparam;
            st = cs ? (kc_hz_dlg_state_t *)cs->lpCreateParams : NULL;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)st);
            if (st) {
                st->hwnd = hwnd;
                RAWINPUTDEVICE rid;
                rid.usUsagePage = 0x01U;
                rid.usUsage = 0x02U;
                rid.dwFlags = RIDEV_INPUTSINK;
                rid.hwndTarget = hwnd;
                if (RegisterRawInputDevices(&rid, 1U, (UINT)sizeof(rid))) {
                    st->raw_registered = true;
                } else {
                    st->raw_failed = true;
                }
                SetTimer(hwnd, KC_HZ_TIMER_ID, 50U, NULL);
            }
            return 0;
        }
        case WM_SIZE:
            kc_hz_layout(st, LOWORD(lparam), HIWORD(lparam));
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT crc;
            GetClientRect(hwnd, &crc);
            kc_hz_paint(st, hdc, crc.right - crc.left, crc.bottom - crc.top);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DRAWITEM:
            if (st && st->app && kc_theme_draw_button(st->app, (const DRAWITEMSTRUCT *)lparam)) {
                return TRUE;
            }
            break;
        case WM_TIMER:
            if (st && wparam == KC_HZ_TIMER_ID) {
                kc_hz_meter_tick(&st->meter, kc_hz_now_ms(st));
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            break;
        case WM_INPUT:
            if (st) {
                UINT sz = 0U;
                GetRawInputData((HRAWINPUT)lparam, RID_INPUT, NULL, &sz, (UINT)sizeof(RAWINPUTHEADER));
                if (sz > 0U && sz <= 256U) {
                    union {
                        RAWINPUT ri;
                        BYTE bytes[256];
                    } rb;
                    if (GetRawInputData((HRAWINPUT)lparam, RID_INPUT, rb.bytes, &sz,
                                        (UINT)sizeof(RAWINPUTHEADER)) == sz &&
                        rb.ri.header.dwType == RIM_TYPEMOUSE) {
                        if (st->keychron_only && !kc_hz_is_keychron_dev(st, rb.ri.header.hDevice)) {
                            return DefWindowProcW(hwnd, msg, wparam, lparam);
                        }
                        const RAWMOUSE *rm = &rb.ri.data.mouse;
                        if ((rm->usFlags & MOUSE_MOVE_ABSOLUTE) == 0U) {
                            double now_ms = kc_hz_now_ms(st);
                            if (rm->lLastX != 0 || rm->lLastY != 0) {
                                kc_hz_meter_record_move(&st->meter, now_ms);
                            }
                            if ((rm->usButtonFlags & RI_MOUSE_LEFT_BUTTON_DOWN) != 0U) {
                                kc_hz_meter_record_click(&st->meter, 0U, now_ms);
                            }
                            if ((rm->usButtonFlags & RI_MOUSE_RIGHT_BUTTON_DOWN) != 0U) {
                                kc_hz_meter_record_click(&st->meter, 1U, now_ms);
                            }
                            if ((rm->usButtonFlags & RI_MOUSE_MIDDLE_BUTTON_DOWN) != 0U) {
                                kc_hz_meter_record_click(&st->meter, 2U, now_ms);
                            }
                            if ((rm->usButtonFlags & RI_MOUSE_BUTTON_4_DOWN) != 0U) {
                                kc_hz_meter_record_click(&st->meter, 3U, now_ms);
                            }
                            if ((rm->usButtonFlags & RI_MOUSE_BUTTON_5_DOWN) != 0U) {
                                kc_hz_meter_record_click(&st->meter, 4U, now_ms);
                            }
                        }
                    }
                }
            }
            return DefWindowProcW(hwnd, msg, wparam, lparam);
        case WM_COMMAND:
            if (st && HIWORD(wparam) == BN_CLICKED) {
                WORD id = LOWORD(wparam);
                if (id == IDC_HZ_FILTER_BTN) {
                    st->keychron_only = !st->keychron_only;
                    SetWindowTextW(st->btn_filter,
                                   st->keychron_only ? L"Input: Keychron Only" : L"Input: All Mice");
                    kc_hz_meter_init(&st->meter, kc_hz_now_ms(st));
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (id == IDC_HZ_RESET_BTN) {
                    kc_hz_meter_init(&st->meter, kc_hz_now_ms(st));
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (id == IDC_HZ_CLOSE_BTN || id == IDCANCEL) {
                    st->done = true;
                    DestroyWindow(hwnd);
                    return 0;
                }
            }
            break;
        case WM_CLOSE:
            if (st) st->done = true;
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (st) {
                KillTimer(hwnd, KC_HZ_TIMER_ID);
                if (st->raw_registered) {
                    RAWINPUTDEVICE rid;
                    rid.usUsagePage = 0x01U;
                    rid.usUsage = 0x02U;
                    rid.dwFlags = RIDEV_REMOVE;
                    rid.hwndTarget = NULL;
                    RegisterRawInputDevices(&rid, 1U, (UINT)sizeof(rid));
                    st->raw_registered = false;
                }
                st->done = true;
                st->hwnd = NULL;
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

void kc_gui_open_hz_tester(kc_gui_app_t *app) {
    if (!app || !app->hwnd || app->modal_depth > 0) {
        return;
    }
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    if (!GetClassInfoExW(app->hinst, KC_HZ_WND_CLASS, &wc)) {
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = kc_hz_wnd_proc;
        wc.hInstance = app->hinst;
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.lpszClassName = KC_HZ_WND_CLASS;
        if (!RegisterClassExW(&wc)) {
            return;
        }
    }

    kc_hz_dlg_state_t *st = (kc_hz_dlg_state_t *)calloc(1U, sizeof(kc_hz_dlg_state_t));
    if (!st) {
        return;
    }
    st->app = app;
    QueryPerformanceFrequency(&st->qpf);
    QueryPerformanceCounter(&st->qpc_origin);
    kc_hz_meter_init(&st->meter, 0.0);

    UINT d = (app->dpi > 0U) ? app->dpi : 96U;
    RECT wrc = {0, 0, kc_scale(app, 700), kc_scale(app, 500)};
    if (!AdjustWindowRectExForDpi(&wrc, WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                                  FALSE, WS_EX_DLGMODALFRAME, d)) {
        AdjustWindowRectEx(&wrc, WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                           FALSE, WS_EX_DLGMODALFRAME);
    }
    int dlg_w = wrc.right - wrc.left;
    int dlg_h = wrc.bottom - wrc.top;
    RECT prc = {0, 0, 0, 0};
    GetWindowRect(app->hwnd, &prc);
    int x = prc.left + ((prc.right - prc.left) - dlg_w) / 2;
    int y = prc.top + ((prc.bottom - prc.top) - dlg_h) / 2;
    HMONITOR hmon = MonitorFromWindow(app->hwnd, MONITOR_DEFAULTTONEAREST);
    if (hmon) {
        MONITORINFO mi;
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hmon, &mi)) {
            if (x + dlg_w > mi.rcWork.right) x = mi.rcWork.right - dlg_w;
            if (y + dlg_h > mi.rcWork.bottom) y = mi.rcWork.bottom - dlg_h;
            if (x < mi.rcWork.left) x = mi.rcWork.left;
            if (y < mi.rcWork.top) y = mi.rcWork.top;
        }
    }

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, KC_HZ_WND_CLASS,
        L"Live 8,000 Hz Polling Rate & Switch Bounce Tester",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
        x, y, dlg_w, dlg_h, app->hwnd, NULL, app->hinst, st);
    if (!dlg) {
        free(st);
        return;
    }
    kc_theme_apply_window_chrome(dlg, &app->theme);

    st->btn_filter = CreateWindowExW(0, L"BUTTON", L"Input: All Mice",
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                     0, 0, 180, 30, dlg, (HMENU)(UINT_PTR)IDC_HZ_FILTER_BTN, app->hinst, NULL);
    st->btn_reset = CreateWindowExW(0, L"BUTTON", L"Reset Stats",
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                    0, 0, 118, 30, dlg, (HMENU)(UINT_PTR)IDC_HZ_RESET_BTN, app->hinst, NULL);
    st->btn_close = CreateWindowExW(0, L"BUTTON", L"Close",
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                    0, 0, 98, 30, dlg, (HMENU)(UINT_PTR)IDC_HZ_CLOSE_BTN, app->hinst, NULL);
    SendMessageW(st->btn_filter, WM_SETFONT, (WPARAM)app->font_ui, TRUE);
    SendMessageW(st->btn_reset, WM_SETFONT, (WPARAM)app->font_ui, TRUE);
    SendMessageW(st->btn_close, WM_SETFONT, (WPARAM)app->font_bold, TRUE);
    kc_theme_attach_button(st->btn_filter, app, KC_BTN_SECONDARY);
    kc_theme_attach_button(st->btn_reset, app, KC_BTN_SECONDARY);
    kc_theme_attach_button(st->btn_close, app, KC_BTN_PRIMARY);

    RECT crc;
    GetClientRect(dlg, &crc);
    kc_hz_layout(st, crc.right - crc.left, crc.bottom - crc.top);

    app->modal_depth++;
    EnableWindow(app->hwnd, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);
    SetFocus(st->btn_close);

    MSG msg;
    while (!st->done && st->hwnd && IsWindow(st->hwnd)) {
        BOOL gm = GetMessageW(&msg, NULL, 0, 0);
        if (gm == 0) {
            PostQuitMessage((int)msg.wParam);
            break;
        }
        if (gm < 0) {
            break;
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(app->hwnd, TRUE);
    SetForegroundWindow(app->hwnd);
    if (IsWindow(dlg)) {
        DestroyWindow(dlg);
    }
    app->modal_depth--;
    if (st->raw_failed) {
        MessageBoxW(app->hwnd,
                    L"Could not register Raw Input (WM_INPUT) for polling rate measurement.",
                    L"Raw Input Error", MB_OK | MB_ICONWARNING);
    }
    free(st);
}

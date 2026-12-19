#include "gui_state.h"
#include "settings_win.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KC_BH_CLS        L"KeychronBattHistoryDlg"
#define IDC_BH_EXPORT    1101
#define IDC_BH_CLEAR     1102
#define IDC_BH_CLOSE     1103

typedef struct kc_bh_state {
    kc_gui_app_t *app;
    kc_batt_sample_t *samples;
    size_t sample_count;
    kc_batt_endurance_t stats;
    bool done;
} kc_bh_state_t;

static void kc_bh_reload(kc_bh_state_t *st) {
    if (!st || !st->samples) {
        return;
    }
    st->sample_count = kc_batt_history_load_win(st->samples, KC_BATT_HIST_MAX);
    uint8_t cur_pct = st->app->dev.online ? st->app->dev.snap.base.battery_pct
                    : ((st->sample_count > 0U) ? st->samples[st->sample_count - 1U].pct : 0U);
    kc_batt_history_analyze(st->samples, st->sample_count, cur_pct, &st->stats);
    if (st->sample_count > 0U && st->app->dev.online) {
        st->stats.latest_charging = st->app->dev.snap.base.charging;
    }
}

static void kc_bh_format_unix_local(uint64_t unix_sec, wchar_t *out, size_t cap) {
    if (!out || cap == 0U) {
        return;
    }
    if (unix_sec == 0ULL) {
        wcsncpy(out, L"-", cap - 1U);
        out[cap - 1U] = L'\0';
        return;
    }
    ULARGE_INTEGER uli;
    uli.QuadPart = unix_sec * 10000000ULL + 116444736000000000ULL;
    FILETIME ft_utc, ft_loc;
    ft_utc.dwLowDateTime = uli.LowPart;
    ft_utc.dwHighDateTime = uli.HighPart;
    SYSTEMTIME st;
    if (FileTimeToLocalFileTime(&ft_utc, &ft_loc) && FileTimeToSystemTime(&ft_loc, &st)) {
        _snwprintf(out, cap, L"%02u/%02u %02u:%02u",
                   (unsigned)st.wMonth, (unsigned)st.wDay,
                   (unsigned)st.wHour, (unsigned)st.wMinute);
    } else {
        wcsncpy(out, L"-", cap - 1U);
    }
    out[cap - 1U] = L'\0';
}

static void kc_bh_draw_panel(HDC hdc,
                             const kc_gui_app_t *app,
                             const RECT *rc,
                             COLORREF bg,
                             COLORREF border) {
    HBRUSH br = CreateSolidBrush(bg);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, pen);
    RoundRect(hdc, rc->left, rc->top, rc->right, rc->bottom, kc_scale(app, 8), kc_scale(app, 8));
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

static void kc_bh_paint(HWND hwnd, kc_bh_state_t *st, HDC hdc) {
    const kc_gui_app_t *app = st->app;
    const kc_gui_theme_t *th = &app->theme;
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) {
        return;
    }

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    if (!mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return;
    }
    HGDIOBJ obmp = SelectObject(mem, bmp);
    FillRect(mem, &rc, th->br_canvas);
    SetBkMode(mem, TRANSPARENT);

    int m = kc_scale(app, 16);
    int cw = w - 2 * m;

    /* 1. Top 4 summary tiles */
    int tile_y = kc_scale(app, 14);
    int tile_h = kc_scale(app, 74);
    int gap = kc_scale(app, 10);
    int tile_w = (cw - 3 * gap) / 4;

    wchar_t t_val[4][48];
    wchar_t t_sub[4][48];
    COLORREF t_col[4] = {th->text_primary, th->accent, th->success, th->info};

    if (st->sample_count > 0U || app->dev.online) {
        _snwprintf(t_val[0], 48, L"%u%%", (unsigned)st->stats.latest_pct);
        if (st->stats.latest_charging) {
            wcsncpy(t_sub[0], L"Charging", 47);
            t_col[0] = th->info;
        } else {
            wcsncpy(t_sub[0], L"Discharging", 47);
            t_col[0] = (st->stats.latest_pct >= 25U) ? th->success : th->warning;
        }
    } else {
        wcsncpy(t_val[0], L"--", 47);
        wcsncpy(t_sub[0], L"Offline", 47);
    }

    if (st->stats.has_overall_rate) {
        _snwprintf(t_val[1], 48, L"%.1f%%/h", st->stats.overall_pct_per_hr);
        _snwprintf(t_sub[1], 48, L"Across %u active min", (unsigned)st->stats.total_active_mins);
        if (st->stats.latest_charging) {
            wcsncpy(t_val[2], L"Charging", 47);
            wcsncpy(t_sub[2], L"Drain paused", 47);
            t_col[2] = th->info;
        } else {
            _snwprintf(t_val[2], 48, L"~%.1f h", st->stats.overall_rem_hours);
            _snwprintf(t_sub[2], 48, L"From %u%% battery", (unsigned)st->stats.latest_pct);
        }
    } else {
        wcsncpy(t_val[1], L"--", 47);
        wcsncpy(t_sub[1], L"Needs active drain", 47);
        wcsncpy(t_val[2], L"--", 47);
        wcsncpy(t_sub[2], L"Collecting samples...", 47);
    }

    _snwprintf(t_val[3], 48, L"%u", (unsigned)st->sample_count);
    if (st->sample_count >= 2U &&
        st->samples[st->sample_count - 1U].unix_sec > st->samples[0].unix_sec) {
        uint64_t span_m = (st->samples[st->sample_count - 1U].unix_sec - st->samples[0].unix_sec) / 60ULL;
        if (span_m >= 60ULL) {
            _snwprintf(t_sub[3], 48, L"Window %lluh %llum", span_m / 60ULL, span_m % 60ULL);
        } else {
            _snwprintf(t_sub[3], 48, L"Window %llum (max 512)", span_m);
        }
    } else {
        wcsncpy(t_sub[3], L"Ring max 512 samples", 47);
    }

    static const wchar_t *k_tile_hdr[4] = {
        L"CURRENT BATTERY", L"AVG DRAIN RATE", L"EST. REMAINING", L"LOGGED SAMPLES"
    };
    for (int i = 0; i < 4; ++i) {
        t_val[i][47] = L'\0';
        t_sub[i][47] = L'\0';
        RECT tr = {m + i * (tile_w + gap), tile_y, m + i * (tile_w + gap) + tile_w, tile_y + tile_h};
        kc_bh_draw_panel(mem, app, &tr, th->bg_card, th->border_card);

        HFONT of = (HFONT)SelectObject(mem, app->font_small);
        SetTextColor(mem, th->text_muted);
        RECT hr = {tr.left + kc_scale(app, 12), tr.top + kc_scale(app, 8),
                   tr.right - kc_scale(app, 10), tr.top + kc_scale(app, 24)};
        DrawTextW(mem, k_tile_hdr[i], -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        SelectObject(mem, app->font_title);
        SetTextColor(mem, t_col[i]);
        RECT vr = {tr.left + kc_scale(app, 12), tr.top + kc_scale(app, 24),
                   tr.right - kc_scale(app, 10), tr.top + kc_scale(app, 52)};
        DrawTextW(mem, t_val[i], -1, &vr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        SelectObject(mem, app->font_small);
        SetTextColor(mem, th->text_secondary);
        RECT sr = {tr.left + kc_scale(app, 12), tr.top + kc_scale(app, 51),
                   tr.right - kc_scale(app, 10), tr.bottom - kc_scale(app, 6)};
        DrawTextW(mem, t_sub[i], -1, &sr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(mem, of);
    }

    /* 2. Discharge polyline card */
    int chart_y = tile_y + tile_h + kc_scale(app, 10);
    int chart_h = kc_scale(app, 200);
    RECT chart_card = {m, chart_y, m + cw, chart_y + chart_h};
    kc_bh_draw_panel(mem, app, &chart_card, th->bg_card, th->border_card);

    HFONT of = (HFONT)SelectObject(mem, app->font_section);
    SetTextColor(mem, th->text_primary);
    RECT ct_rc = {chart_card.left + kc_scale(app, 16), chart_card.top + kc_scale(app, 10),
                  chart_card.right - kc_scale(app, 16), chart_card.top + kc_scale(app, 32)};
    DrawTextW(mem, L"Discharge Curve (0% \x2013 100%)", -1, &ct_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(mem, app->font_small);
    SetTextColor(mem, th->text_muted);
    DrawTextW(mem, L"Orange = Discharging  \x00B7  Blue = Charging", -1, &ct_rc,
              DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    RECT plot = {
        chart_card.left + kc_scale(app, 50),
        chart_card.top + kc_scale(app, 42),
        chart_card.right - kc_scale(app, 20),
        chart_card.bottom - kc_scale(app, 28)
    };
    HPEN gpen = CreatePen(PS_SOLID, 1, th->border_card);
    HGDIOBJ op = SelectObject(mem, gpen);
    for (int p = 0; p <= 4; ++p) {
        int gy = plot.top + ((plot.bottom - plot.top) * p) / 4;
        MoveToEx(mem, plot.left, gy, NULL);
        LineTo(mem, plot.right, gy);
        wchar_t ylbl[8];
        _snwprintf(ylbl, 8, L"%d%%", 100 - p * 25);
        RECT yrc = {chart_card.left + kc_scale(app, 8), gy - kc_scale(app, 8),
                    plot.left - kc_scale(app, 6), gy + kc_scale(app, 8)};
        SetTextColor(mem, th->text_muted);
        DrawTextW(mem, ylbl, -1, &yrc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(mem, op);
    DeleteObject(gpen);

    if (st->sample_count >= 2U) {
        uint64_t t0 = st->samples[0].unix_sec;
        uint64_t t1 = st->samples[st->sample_count - 1U].unix_sec;
        uint64_t span = (t1 > t0) ? (t1 - t0) : 1ULL;
        int pw = plot.right - plot.left;
        int ph = plot.bottom - plot.top;

        HPEN d_pen = CreatePen(PS_SOLID, kc_scale(app, 2), th->accent);
        HPEN c_pen = CreatePen(PS_SOLID, kc_scale(app, 2), th->info);
        COLORREF fill_col = kc_theme_blend(th->accent, th->bg_card, 16);
        HBRUSH fbr = CreateSolidBrush(fill_col);
        HPEN npen = CreatePen(PS_NULL, 0, fill_col);
        for (size_t i = 0U; i < st->sample_count; ++i) {
            uint64_t dt = (st->samples[i].unix_sec >= t0) ? (st->samples[i].unix_sec - t0) : 0ULL;
            int px = (t1 > t0)
                ? (plot.left + (int)(((double)dt / (double)span) * (double)pw))
                : (plot.left + (int)((i * (size_t)pw) / (st->sample_count - 1U)));
            int py = plot.bottom - (int)(((int)st->samples[i].pct * ph) / 100);
            if (i > 0U) {
                uint64_t dt0 = (st->samples[i - 1U].unix_sec >= t0) ? (st->samples[i - 1U].unix_sec - t0) : 0ULL;
                int px0 = (t1 > t0)
                    ? (plot.left + (int)(((double)dt0 / (double)span) * (double)pw))
                    : (plot.left + (int)(((i - 1U) * (size_t)pw) / (st->sample_count - 1U)));
                int py0 = plot.bottom - (int)(((int)st->samples[i - 1U].pct * ph) / 100);
                POINT quad[4] = {{px0, py0}, {px, py}, {px, plot.bottom}, {px0, plot.bottom}};
                HGDIOBJ ob_q = SelectObject(mem, fbr);
                HGDIOBJ op_q = SelectObject(mem, npen);
                Polygon(mem, quad, 4);
                SelectObject(mem, ob_q);
                SelectObject(mem, op_q);
                HPEN prev_p = (HPEN)SelectObject(mem, st->samples[i].charging ? c_pen : d_pen);
                MoveToEx(mem, px0, py0, NULL);
                LineTo(mem, px, py);
                SelectObject(mem, prev_p);
            }
            if (st->sample_count <= 48U) {
                int r = kc_scale(app, 3);
                COLORREF dc = st->samples[i].charging ? th->info : th->accent;
                HBRUSH dbr = CreateSolidBrush(dc);
                HPEN dpn = CreatePen(PS_SOLID, 1, th->bg_card);
                HGDIOBJ ob_d = SelectObject(mem, dbr);
                HGDIOBJ op_d = SelectObject(mem, dpn);
                Ellipse(mem, px - r, py - r, px + r + 1, py + r + 1);
                SelectObject(mem, ob_d);
                SelectObject(mem, op_d);
                DeleteObject(dbr);
                DeleteObject(dpn);
            }
        }
        DeleteObject(fbr);
        DeleteObject(npen);
        DeleteObject(d_pen);
        DeleteObject(c_pen);

        wchar_t t_start[32], t_end[32];
        kc_bh_format_unix_local(t0, t_start, 32);
        kc_bh_format_unix_local(t1, t_end, 32);
        SetTextColor(mem, th->text_muted);
        RECT xrc = {plot.left, plot.bottom + kc_scale(app, 4), plot.right, chart_card.bottom - kc_scale(app, 4)};
        DrawTextW(mem, t_start, -1, &xrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        DrawTextW(mem, t_end, -1, &xrc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    } else {
        SetTextColor(mem, th->text_muted);
        DrawTextW(mem, L"Leave the tray running to collect discharge history points.",
                  -1, &plot, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    /* 3. Endurance by polling rate */
    int end_y = chart_y + chart_h + kc_scale(app, 10);
    int end_h = kc_scale(app, 154);
    RECT end_card = {m, end_y, m + cw, end_y + end_h};
    kc_bh_draw_panel(mem, app, &end_card, th->bg_card, th->border_card);

    SelectObject(mem, app->font_section);
    SetTextColor(mem, th->text_primary);
    RECT et_rc = {end_card.left + kc_scale(app, 16), end_card.top + kc_scale(app, 8),
                  end_card.right - kc_scale(app, 16), end_card.top + kc_scale(app, 30)};
    DrawTextW(mem, L"Endurance by Polling Rate", -1, &et_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    double max_full = 10.0;
    for (size_t i = 0U; i < KC_ENDURANCE_BUCKETS; ++i) {
        if (st->stats.buckets[i].full_hours > max_full) {
            max_full = st->stats.buckets[i].full_hours;
        }
    }

    SelectObject(mem, app->font_small);
    int row_y0 = end_card.top + kc_scale(app, 34);
    int row_h = kc_scale(app, 22);
    int lbl_w = kc_scale(app, 128);
    int stat_w = kc_scale(app, 210);
    int bar_x = end_card.left + kc_scale(app, 16) + lbl_w;
    int bar_w = (end_card.right - kc_scale(app, 16) - stat_w - kc_scale(app, 10)) - bar_x;
    if (bar_w < 80) bar_w = 80;

    for (size_t i = 0U; i < KC_ENDURANCE_BUCKETS; ++i) {
        const kc_endurance_bucket_t *b = &st->stats.buckets[i];
        int ry = row_y0 + (int)i * row_h;
        wchar_t blbl[48];
        kc_gui_utf8_to_wide(b->label, blbl, 48);
        uint8_t wm = app->dev.snap.base.active_work_mode < 3U ? app->dev.snap.base.active_work_mode : 0U;
        bool sep = app->dev.features.report_rate_separate_support;
        uint8_t p_act = sep ? (wm == 1U ? app->dev.snap.base.polling.wireless_active
                                        : app->dev.snap.base.polling.wired_active)
                            : app->dev.snap.base.polling.active_stage[wm];
        uint8_t p_code = (p_act < KC_M7_MAX_POLL_STAGES)
            ? (sep ? (wm == 1U ? app->dev.snap.base.polling.wireless_codes[p_act]
                                : app->dev.snap.base.polling.wired_codes[p_act])
                   : app->dev.snap.base.polling.stage_codes[p_act])
            : 255U;
        bool is_active = app->dev.online &&
                         p_code < 7U &&
                         kc_m7_polling_hz_for_code(p_code) == (uint32_t)b->ref_hz &&
                         (app->dev.snap.base.sensor.fps20k == b->ref_fps20k);

        RECT lrc = {end_card.left + kc_scale(app, 16), ry, bar_x - kc_scale(app, 8), ry + row_h - kc_scale(app, 2)};
        SetTextColor(mem, is_active ? th->accent : th->text_primary);
        DrawTextW(mem, blbl, -1, &lrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        RECT track = {bar_x, ry + kc_scale(app, 5), bar_x + bar_w, ry + row_h - kc_scale(app, 7)};
        int bar_rad = track.bottom - track.top;
        HBRUSH tbr = CreateSolidBrush(th->bg_input);
        HPEN tpen = CreatePen(PS_SOLID, 1, th->border_card);
        HGDIOBJ ob_t = SelectObject(mem, tbr);
        HGDIOBJ op_t = SelectObject(mem, tpen);
        RoundRect(mem, track.left, track.top, track.right, track.bottom, bar_rad, bar_rad);
        SelectObject(mem, ob_t);
        SelectObject(mem, op_t);
        DeleteObject(tbr);
        DeleteObject(tpen);

        if (b->full_hours > 0.0) {
            int fw = (int)((b->full_hours / max_full) * (double)bar_w);
            if (fw < bar_rad) fw = bar_rad;
            if (fw > bar_w) fw = bar_w;
            COLORREF fcol = b->measured ? (is_active ? th->accent : th->success) : th->text_muted;
            HBRUSH fbr = CreateSolidBrush(fcol);
            HPEN fpen = CreatePen(PS_SOLID, 1, fcol);
            ob_t = SelectObject(mem, fbr);
            op_t = SelectObject(mem, fpen);
            RoundRect(mem, track.left, track.top, track.left + fw, track.bottom, bar_rad, bar_rad);
            SelectObject(mem, ob_t);
            SelectObject(mem, op_t);
            DeleteObject(fbr);
            DeleteObject(fpen);
        }

        wchar_t val_w[64];
        if (b->measured) {
            _snwprintf(val_w, 64, L"%.1f%%/h  \x00B7  ~%.1fh full",
                       b->drain_pct_per_hr, b->full_hours);
        } else if (b->full_hours > 0.0) {
            _snwprintf(val_w, 64, L"Est. ~%.0fh full (unmeasured)", b->full_hours);
        } else {
            wcsncpy(val_w, L"No drain baseline yet", 63);
        }
        val_w[63] = L'\0';
        RECT vrc = {bar_x + bar_w + kc_scale(app, 10), ry, end_card.right - kc_scale(app, 14), ry + row_h - kc_scale(app, 2)};
        SetTextColor(mem, b->measured ? th->text_secondary : th->text_muted);
        DrawTextW(mem, val_w, -1, &vrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

    SelectObject(mem, of);
    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, obmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

static LRESULT CALLBACK kc_bh_dlg_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    kc_bh_state_t *st = (kc_bh_state_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CREATE: {
            const CREATESTRUCTW *cs = (const CREATESTRUCTW *)lparam;
            st = (kc_bh_state_t *)(cs ? cs->lpCreateParams : NULL);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)st);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st && hdc) {
                kc_bh_paint(hwnd, st, hdc);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DRAWITEM:
            if (st && st->app && lparam && kc_theme_draw_button(st->app, (const DRAWITEMSTRUCT *)lparam)) {
                return TRUE;
            }
            return FALSE;
        case WM_COMMAND: {
            WORD id = LOWORD(wparam);
            if (!st) break;
            if (id == IDC_BH_EXPORT) {
                if (kc_gui_export_batt_csv_dialog(hwnd, st->samples, st->sample_count)) {
                    kc_gui_set_status(st->app, L"Battery history exported to CSV.");
                }
                return 0;
            }
            if (id == IDC_BH_CLEAR) {
                if (MessageBoxW(hwnd,
                                L"Clear all recorded battery discharge history samples from %APPDATA%?",
                                L"Clear Battery History",
                                MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES) {
                    (void)kc_batt_history_clear_win();
                    kc_bh_reload(st);
                    InvalidateRect(hwnd, NULL, FALSE);
                    kc_gui_set_status(st->app, L"Battery discharge history cleared.");
                }
                return 0;
            }
            if (id == IDC_BH_CLOSE || id == IDCANCEL) {
                st->done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (st) st->done = true;
            DestroyWindow(hwnd);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

void kc_gui_open_batt_history(kc_gui_app_t *app) {
    if (!app || !app->hwnd || app->modal_depth > 0) {
        return;
    }
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    if (!GetClassInfoExW(app->hinst, KC_BH_CLS, &wc)) {
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = kc_bh_dlg_proc;
        wc.hInstance = app->hinst;
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.lpszClassName = KC_BH_CLS;
        if (!RegisterClassExW(&wc)) {
            return;
        }
    }

    kc_bh_state_t st;
    memset(&st, 0, sizeof(st));
    st.app = app;
    st.samples = (kc_batt_sample_t *)calloc(KC_BATT_HIST_MAX, sizeof(kc_batt_sample_t));
    if (!st.samples) {
        return;
    }
    kc_bh_reload(&st);

    UINT d = (app->dpi > 0U) ? app->dpi : 96U;
    RECT wrc = {0, 0, kc_scale(app, 720), kc_scale(app, 520)};
    if (!AdjustWindowRectExForDpi(&wrc, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME, d)) {
        AdjustWindowRectEx(&wrc, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    }
    int dw = wrc.right - wrc.left;
    int dh = wrc.bottom - wrc.top;
    RECT prc;
    GetWindowRect(app->hwnd, &prc);
    int x = prc.left + ((prc.right - prc.left) - dw) / 2;
    int y = prc.top + ((prc.bottom - prc.top) - dh) / 2;
    HMONITOR hm = MonitorFromWindow(app->hwnd, MONITOR_DEFAULTTONEAREST);
    if (hm) {
        MONITORINFO mi;
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hm, &mi)) {
            if (x + dw > mi.rcWork.right) x = mi.rcWork.right - dw;
            if (y + dh > mi.rcWork.bottom) y = mi.rcWork.bottom - dh;
            if (x < mi.rcWork.left) x = mi.rcWork.left;
            if (y < mi.rcWork.top) y = mi.rcWork.top;
        }
    }

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, KC_BH_CLS,
        L"Battery Discharge History & Endurance",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
        x, y, dw, dh, app->hwnd, NULL, app->hinst, &st);
    if (!dlg) {
        free(st.samples);
        return;
    }
    kc_theme_apply_window_chrome(dlg, &app->theme);

    RECT dcrc;
    GetClientRect(dlg, &dcrc);
    int cm = kc_scale(app, 16);
    int btn_y = dcrc.bottom - kc_scale(app, 44);
    int btn_h = kc_scale(app, 30);

    HWND b_exp = CreateWindowExW(0, L"BUTTON", L"Export CSV...",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                 cm, btn_y, kc_scale(app, 130), btn_h,
                                 dlg, (HMENU)(UINT_PTR)IDC_BH_EXPORT, app->hinst, NULL);
    HWND b_clr = CreateWindowExW(0, L"BUTTON", L"Clear History",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                 cm + kc_scale(app, 140), btn_y, kc_scale(app, 130), btn_h,
                                 dlg, (HMENU)(UINT_PTR)IDC_BH_CLEAR, app->hinst, NULL);
    HWND b_cls = CreateWindowExW(0, L"BUTTON", L"Close",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                 dcrc.right - cm - kc_scale(app, 108), btn_y, kc_scale(app, 108), btn_h,
                                 dlg, (HMENU)(UINT_PTR)IDC_BH_CLOSE, app->hinst, NULL);

    SendMessageW(b_exp, WM_SETFONT, (WPARAM)app->font_ui, TRUE);
    SendMessageW(b_clr, WM_SETFONT, (WPARAM)app->font_ui, TRUE);
    SendMessageW(b_cls, WM_SETFONT, (WPARAM)app->font_bold, TRUE);
    kc_theme_attach_button(b_exp, app, KC_BTN_SECONDARY);
    kc_theme_attach_button(b_clr, app, KC_BTN_DANGER);
    kc_theme_attach_button(b_cls, app, KC_BTN_PRIMARY);

    app->modal_depth++;
    EnableWindow(app->hwnd, FALSE);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);

    MSG msg;
    while (!st.done) {
        BOOL gm = GetMessageW(&msg, NULL, 0, 0);
        if (gm == 0) {
            PostQuitMessage((int)msg.wParam);
            break;
        }
        if (gm < 0) {
            break;
        }
        if (msg.hwnd == dlg || IsChild(dlg, msg.hwnd)) {
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
                SendMessageW(dlg, WM_CLOSE, 0, 0);
                continue;
            }
            if (IsDialogMessageW(dlg, &msg)) {
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    EnableWindow(app->hwnd, TRUE);
    SetForegroundWindow(app->hwnd);
    if (IsWindow(dlg)) {
        DestroyWindow(dlg);
    }
    app->modal_depth--;
    free(st.samples);
}

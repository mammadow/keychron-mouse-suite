#include "gui_dialogs.h"
#include "settings_win.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { IDC_BH_EXPORT = 1101, IDC_BH_CLEAR = 1102 };

/* Layout in 96-DPI units. */
enum {
    BH_W = 720,
    BH_IN = BH_W - 2 * KC_POP_PAD,
    BH_TILE_H = 78,
    BH_CHART_Y = KC_POP_HEADER + BH_TILE_H + 12,
    BH_CHART_H = 192,
    BH_RATE_Y = BH_CHART_Y + BH_CHART_H + 12,
    BH_ROW = 23,
    BH_RATE_H = 44 + (int)KC_ENDURANCE_BUCKETS * BH_ROW + 9,
    BH_BTN_Y = BH_RATE_Y + BH_RATE_H + 12,
    BH_H = BH_BTN_Y + 32 + 16
};

typedef struct kc_bh_state {
    kc_gui_app_t *app;
    kc_batt_sample_t *samples;
    size_t sample_count;
    kc_batt_endurance_t stats;
    kc_gui_card_t card[2];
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

static void kc_bh_draw_tiles(const kc_gui_app_t *app, HDC dc, const kc_bh_state_t *st) {
    const kc_gui_theme_t *th = &app->theme;
    const kc_batt_endurance_t *s = &st->stats;
    static const wchar_t *const labels[4] = {L"Battery now", L"Average drain", L"Time left", L"Samples"};
    wchar_t value[4][32] = {L"\u2013", L"\u2013", L"\u2013", L"0"}, detail[4][48] = {L"No reading yet"};
    COLORREF color[4] = {th->text_primary, th->text_primary, th->text_primary, th->text_primary};

    if (st->sample_count > 0U || app->dev.online) {
        swprintf(value[0], 32, L"%u%%", (unsigned)s->latest_pct);
        wcscpy(detail[0], s->latest_charging ? L"Charging" : L"On battery");
        color[0] = s->latest_charging ? kc_theme_second_accent(th) : s->latest_pct >= 25U ? th->success : th->warning;
    }
    if (s->has_overall_rate) {
        swprintf(value[1], 32, L"%.1f%%/h", s->overall_pct_per_hr);
        swprintf(detail[1], 48, L"Over %u active min", (unsigned)s->total_active_mins);
    } else {
        wcscpy(detail[1], L"Needs time on battery");
    }
    if (s->latest_charging) {
        wcscpy(detail[2], L"Paused while charging");
    } else if (s->has_overall_rate) {
        swprintf(value[2], 32, L"%.1f h", s->overall_rem_hours);
        swprintf(detail[2], 48, L"Estimated from %u%%", (unsigned)s->latest_pct);
        color[2] = th->accent;
    } else {
        wcscpy(detail[2], L"Collecting samples");
    }
    swprintf(value[3], 32, L"%u", (unsigned)st->sample_count);
    swprintf(detail[3], 48, L"Keeps the last %u", (unsigned)KC_BATT_HIST_MAX);
    if (st->sample_count >= 2U && st->samples[st->sample_count - 1U].unix_sec > st->samples[0].unix_sec) {
        unsigned long long mins =
            (unsigned long long)((st->samples[st->sample_count - 1U].unix_sec - st->samples[0].unix_sec) / 60ULL);
        if (mins >= 2880ULL)
            swprintf(detail[3], 48, L"Over %llu days", mins / 1440ULL);
        else if (mins >= 60ULL)
            swprintf(detail[3], 48, L"Over %llu h %llu min", mins / 60ULL, mins % 60ULL);
        else
            swprintf(detail[3], 48, L"Over %llu min", mins);
    }
    int w = (BH_IN - 36) / 4;
    for (int i = 0; i < 4; i++)
        kc_dialog_metric(app, dc, KC_POP_PAD + i * (w + 12), KC_POP_HEADER, w, BH_TILE_H, labels[i], value[i],
                         detail[i], color[i]);
}

/* Colored dot plus label, laid out from the right edge. Returns the new right edge. */
static int kc_bh_legend(const kc_gui_app_t *app, HDC dc, int right, int y, const wchar_t *text, COLORREF color) {
    HGDIOBJ old = SelectObject(dc, kc_pop_font(app->dpi, KC_FONT_SMALL));
    SIZE size = {0, 0};
    GetTextExtentPoint32W(dc, text, (int)wcslen(text), &size);
    int line = kc_scale(app, 18), dot = kc_scale(app, 8);
    RECT r = {right - size.cx, y, right, y + line};
    SetTextColor(dc, app->theme.text_muted);
    DrawTextW(dc, text, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
    SelectObject(dc, old);
    RECT d = {r.left - kc_scale(app, 6) - dot, y + (line - dot) / 2, r.left - kc_scale(app, 6), y + (line + dot) / 2};
    kc_pop_fill_round(dc, &d, dot / 2, app->theme.bg_card, color, color);
    return d.left - kc_scale(app, 14);
}

static void kc_bh_draw_chart(const kc_gui_app_t *app, HDC dc, const kc_bh_state_t *st) {
    const kc_gui_theme_t *th = &app->theme;
    const RECT card = st->card[0].rc;
    COLORREF charge = kc_theme_second_accent(th);
    int right = kc_bh_legend(app, dc, card.right - kc_scale(app, 18), card.top + kc_scale(app, 12), L"Charging", charge);
    (void)kc_bh_legend(app, dc, right, card.top + kc_scale(app, 12), L"On battery", th->accent);

    RECT plot = {card.left + kc_scale(app, 54), card.top + kc_scale(app, 46), card.right - kc_scale(app, 20),
                 card.bottom - kc_scale(app, 30)};
    int pw = plot.right - plot.left, ph = plot.bottom - plot.top;
    HPEN grid = CreatePen(PS_SOLID, 1, th->border_card);
    HGDIOBJ old_pen = SelectObject(dc, grid);
    HGDIOBJ old_font = SelectObject(dc, kc_pop_font(app->dpi, KC_FONT_SMALL));
    SetTextColor(dc, th->text_muted);
    for (int p = 0; p <= 4; ++p) {
        int y = plot.top + (ph * p) / 4;
        MoveToEx(dc, plot.left, y, NULL);
        LineTo(dc, plot.right, y);
        wchar_t label[8];
        swprintf(label, 8, L"%d%%", 100 - p * 25);
        RECT r = {card.left, y - kc_scale(app, 8), plot.left - kc_scale(app, 8), y + kc_scale(app, 8)};
        DrawTextW(dc, label, -1, &r, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(dc, old_pen);
    DeleteObject(grid);

    if (st->sample_count < 2U) {
        RECT hint = {plot.left, plot.top + ph / 4, plot.right, plot.top + ph / 2}; /* Between two grid lines. */
        DrawTextW(dc, L"Keep the tray app running to record battery history.", -1, &hint,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, old_font);
        return;
    }
    uint64_t t0 = st->samples[0].unix_sec, t1 = st->samples[st->sample_count - 1U].unix_sec;
    double span = t1 > t0 ? (double)(t1 - t0) : 1.0;
    /* Draw at twice the size over the grid, then shrink for smooth lines. */
    int s = 2, dot = kc_scale(app, 3) * s;
    HDC big = CreateCompatibleDC(dc);
    int pad = kc_scale(app, 5), w = pw + 2 * pad, h = ph + 2 * pad;
    HBITMAP bitmap = CreateCompatibleBitmap(dc, w * s, h * s);
    if (big && bitmap) {
        HGDIOBJ old = SelectObject(big, bitmap);
        SetStretchBltMode(big, COLORONCOLOR);
        StretchBlt(big, 0, 0, w * s, h * s, dc, plot.left - pad, plot.top - pad, w, h, SRCCOPY);
        HGDIOBJ none = GetStockObject(NULL_PEN);
        HPEN pen[2] = {CreatePen(PS_SOLID, kc_scale(app, 2) * s, th->accent),
                       CreatePen(PS_SOLID, kc_scale(app, 2) * s, charge)};
        HBRUSH fill[2] = {CreateSolidBrush(kc_theme_blend(th->accent, th->bg_card, 16)),
                          CreateSolidBrush(kc_theme_blend(charge, th->bg_card, 16))};
        HBRUSH mark[2] = {CreateSolidBrush(th->accent), CreateSolidBrush(charge)};
        HGDIOBJ keep_pen = SelectObject(big, none), keep_brush = SelectObject(big, fill[0]);
        for (int pass = 0; pass < 3; pass++) {
            if (pass == 2 && st->sample_count > 48U) break;
            POINT prev = {0, 0};
            for (size_t i = 0U; i < st->sample_count; ++i) {
                const kc_batt_sample_t *v = &st->samples[i];
                double part = t1 > t0 ? (v->unix_sec > t0 ? (double)(v->unix_sec - t0) / span : 0.0)
                                      : (double)i / (double)(st->sample_count - 1U);
                int pct = v->pct > 100U ? 100 : v->pct, kind = v->charging ? 1 : 0;
                POINT p = {(pad + (int)(part * pw)) * s, (pad + ph - pct * ph / 100) * s};
                if (pass == 0 && i) {
                    POINT quad[4] = {prev, p, {p.x, (pad + ph) * s}, {prev.x, (pad + ph) * s}};
                    SelectObject(big, fill[kind]);
                    Polygon(big, quad, 4);
                } else if (pass == 1 && i) {
                    SelectObject(big, pen[kind]);
                    MoveToEx(big, prev.x, prev.y, NULL);
                    LineTo(big, p.x, p.y);
                } else if (pass == 2) {
                    SelectObject(big, none);
                    SelectObject(big, mark[kind]);
                    Ellipse(big, p.x - dot, p.y - dot, p.x + dot + 1, p.y + dot + 1);
                }
                prev = p;
            }
        }
        SelectObject(big, keep_pen);
        SelectObject(big, keep_brush);
        for (int i = 0; i < 2; i++) {
            DeleteObject(pen[i]);
            DeleteObject(fill[i]);
            DeleteObject(mark[i]);
        }
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, NULL);
        StretchBlt(dc, plot.left - pad, plot.top - pad, w, h, big, 0, 0, w * s, h * s, SRCCOPY);
        SelectObject(big, old);
    }
    if (bitmap) DeleteObject(bitmap);
    if (big) DeleteDC(big);

    wchar_t from[32], to[32];
    kc_bh_format_unix_local(t0, from, 32);
    kc_bh_format_unix_local(t1, to, 32);
    RECT axis = {plot.left, plot.bottom + kc_scale(app, 6), plot.right, card.bottom - kc_scale(app, 6)};
    DrawTextW(dc, from, -1, &axis, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    DrawTextW(dc, to, -1, &axis, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, old_font);
}

/* Polling rate and scan mode in use now, or 0 Hz when the mouse is offline. */
static uint32_t kc_bh_active_hz(const kc_gui_app_t *app) {
    if (!app->dev.online) return 0U;
    const kc_m7_polling_config_t *p = &app->dev.snap.base.polling;
    uint8_t mode = app->dev.snap.base.active_work_mode < 3U ? app->dev.snap.base.active_work_mode : 0U;
    bool split = app->dev.features.report_rate_separate_support;
    uint8_t stage = !split ? p->active_stage[mode] : mode == 1U ? p->wireless_active : p->wired_active;
    if (stage >= KC_M7_MAX_POLL_STAGES) return 0U;
    uint8_t code = !split ? p->stage_codes[stage] : mode == 1U ? p->wireless_codes[stage] : p->wired_codes[stage];
    return code < 7U ? kc_m7_polling_hz_for_code(code) : 0U;
}

static void kc_bh_draw_rates(const kc_gui_app_t *app, HDC dc, const kc_bh_state_t *st) {
    const kc_gui_theme_t *th = &app->theme;
    double longest = 10.0;
    for (size_t i = 0U; i < KC_ENDURANCE_BUCKETS; ++i)
        if (st->stats.buckets[i].full_hours > longest) longest = st->stats.buckets[i].full_hours;
    uint32_t active_hz = kc_bh_active_hz(app);
    int left = KC_POP_PAD + 18, bar_x = left + 132, bar_w = 316, text_x = bar_x + bar_w + 14;
    int text_w = BH_W - KC_POP_PAD - 18 - text_x;
    for (size_t i = 0U; i < KC_ENDURANCE_BUCKETS; ++i) {
        const kc_endurance_bucket_t *b = &st->stats.buckets[i];
        int y = BH_RATE_Y + 42 + (int)i * BH_ROW;
        bool active = active_hz && active_hz == (uint32_t)b->ref_hz && app->dev.snap.base.sensor.fps20k == b->ref_fps20k;
        wchar_t label[48], value[64] = L"No data yet";
        kc_gui_utf8_to_wide(b->label, label, 48);
        kc_dialog_text(app, dc, left, y, 126, BH_ROW, label, active ? KC_FONT_BOLD : KC_FONT_UI,
                       active ? th->accent : th->text_primary, DT_LEFT);
        RECT track = {kc_scale(app, bar_x), kc_scale(app, y + 8), kc_scale(app, bar_x + bar_w), kc_scale(app, y + 16)};
        int radius = (track.bottom - track.top) / 2;
        kc_pop_fill_round(dc, &track, radius, th->bg_card, th->bg_card_alt, th->bg_card_alt);
        if (b->full_hours > 0.0) {
            int w = (int)(b->full_hours / longest * (track.right - track.left));
            if (w < 2 * radius) w = 2 * radius;
            if (w < track.right - track.left) track.right = track.left + w;
            COLORREF ink = !b->measured ? kc_theme_blend(th->text_muted, th->bg_card, 60) : active ? th->accent : th->success;
            kc_pop_fill_round(dc, &track, radius, th->bg_card, ink, ink);
        }
        if (b->measured)
            swprintf(value, 64, L"%.0f h  \u00B7  %.1f%%/h", b->full_hours, b->drain_pct_per_hr);
        else if (b->full_hours > 0.0)
            swprintf(value, 64, L"about %.0f h", b->full_hours);
        kc_dialog_text(app, dc, text_x, y, text_w, BH_ROW, value, KC_FONT_SMALL,
                       b->measured ? th->text_secondary : th->text_muted, DT_LEFT);
    }
}

static void kc_bh_draw(kc_gui_app_t *app, HDC dc, void *state) {
    const kc_bh_state_t *st = (const kc_bh_state_t *)state;
    SetBkMode(dc, TRANSPARENT);
    kc_bh_draw_tiles(app, dc, st);
    kc_bh_draw_chart(app, dc, st);
    kc_bh_draw_rates(app, dc, st);
}

static INT_PTR CALLBACK kc_bh_proc(HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam) {
    kc_bh_state_t *st = (kc_bh_state_t *)GetWindowLongPtrW(dlg, DWLP_USER);
    INT_PTR ret = 0;
    if (msg == WM_INITDIALOG) {
        st = (kc_bh_state_t *)lparam;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)st);
        kc_gui_app_t *app = st->app;
        st->card[0] = kc_dialog_card(app, KC_POP_PAD, BH_CHART_Y, BH_IN, BH_CHART_H, L"Charge over time", NULL);
        st->card[1] = kc_dialog_card(app, KC_POP_PAD, BH_RATE_Y, BH_IN, BH_RATE_H, L"Full charge lasts",
                                     L"Gray bars are estimates");
        kc_dialog_button(app, dlg, L"Export CSV...", KC_POP_PAD, BH_BTN_Y, 128, 32, IDC_BH_EXPORT, KC_BTN_SECONDARY);
        kc_dialog_button(app, dlg, L"Clear history...", KC_POP_PAD + 136, BH_BTN_Y, 136, 32, IDC_BH_CLEAR, KC_BTN_DANGER);
        HWND close = kc_dialog_button(app, dlg, L"Close", BH_W - KC_POP_PAD - 108, BH_BTN_Y, 108, 32, IDCANCEL,
                                      KC_BTN_PRIMARY);
        EnableWindow(GetDlgItem(dlg, IDC_BH_EXPORT), st->sample_count > 0U);
        EnableWindow(GetDlgItem(dlg, IDC_BH_CLEAR), st->sample_count > 0U);
        kc_dialog_place(app, dlg, BH_W, BH_H);
        SetFocus(close);
        return FALSE;
    }
    if (!st) return FALSE;
    if (kc_dialog_base(st->app, dlg, msg, wparam, lparam, &ret)) return ret;
    if (msg == WM_PAINT) {
        kc_dialog_paint_with(st->app, dlg, KC_GLYPH_BATTERY, L"Recorded on this PC while the tray app runs", st->card, 2,
                             kc_bh_draw, st);
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(wparam) == IDCANCEL)) {
        EndDialog(dlg, 0);
        return TRUE;
    }
    if (msg != WM_COMMAND || HIWORD(wparam) != BN_CLICKED) return FALSE;
    if (LOWORD(wparam) == IDC_BH_EXPORT) {
        if (kc_gui_export_batt_csv_dialog(dlg, st->samples, st->sample_count))
            kc_gui_set_status(st->app, L"Battery history exported to CSV.");
        return TRUE;
    }
    if (LOWORD(wparam) == IDC_BH_CLEAR) {
        if (!kc_pop_confirm(dlg, KC_TONE_DANGER, L"Clear battery history?",
                            L"Every recorded sample is deleted from this PC. This cannot be undone.", L"Clear history",
                            L"Keep history"))
            return TRUE;
        if (kc_batt_history_clear_win())
            kc_gui_set_status(st->app, L"Battery history cleared.");
        else
            kc_pop_message(dlg, L"The history file could not be deleted. Close other apps that use it, then try again.",
                           L"History not cleared", MB_OK | MB_ICONWARNING);
        kc_bh_reload(st);
        EnableWindow(GetDlgItem(dlg, IDC_BH_EXPORT), st->sample_count > 0U);
        EnableWindow(GetDlgItem(dlg, IDC_BH_CLEAR), st->sample_count > 0U);
        SetFocus(GetDlgItem(dlg, IDCANCEL));
        InvalidateRect(dlg, NULL, FALSE);
        return TRUE;
    }
    return FALSE;
}

void kc_gui_open_batt_history(kc_gui_app_t *app) {
    if (!app || !app->hwnd || app->modal_depth > 0) return;
    kc_bh_state_t st;
    memset(&st, 0, sizeof(st));
    st.app = app;
    st.samples = (kc_batt_sample_t *)calloc(KC_BATT_HIST_MAX, sizeof(kc_batt_sample_t));
    if (!st.samples) return;
    kc_bh_reload(&st);
    kc_dialog_run(app, L"Battery history", kc_bh_proc, &st);
    free(st.samples);
}

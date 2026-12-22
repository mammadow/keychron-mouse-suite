#include "gui_dialogs.h"
#include "settings_win.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { IDC_BH_EXPORT = 1101, IDC_BH_CLEAR = 1102, IDC_BH_RANGE = 1103 };

/* Layout in 96-DPI units. */
enum {
    BH_W = 720,
    BH_IN = BH_W - 2 * KC_POP_PAD,
    BH_TILE_H = 78,
    BH_CHART_Y = KC_POP_HEADER + BH_TILE_H + 12,
    BH_CHART_H = 192,
    BH_RANGE_W = 136,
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
    uint64_t now;
    kc_gui_card_t card[2];
} kc_bh_state_t;

static const struct {
    const wchar_t *text;
    uint32_t days; /* 0 = everything */
} kc_bh_ranges[] = {{L"All readings", 0U}, {L"Last 6 months", 183U}, {L"Last 90 days", 90U}, {L"Last 30 days", 30U},
                    {L"Last 14 days", 14U}, {L"Last 7 days", 7U},    {L"Last 3 days", 3U},   {L"Last 24 hours", 1U}};
static int kc_bh_range; /* Kept while the app runs. */

static void kc_bh_reload(kc_bh_state_t *st) {
    if (!st || !st->samples) {
        return;
    }
    st->sample_count = kc_batt_history_load_win(st->samples, KC_BATT_HIST_MAX);
    st->now = (uint64_t)time(NULL);
    uint8_t cur_pct = st->app->dev.online ? st->app->dev.snap.base.battery_pct
                    : ((st->sample_count > 0U) ? st->samples[st->sample_count - 1U].pct : 0U);
    kc_batt_history_analyze(st->samples, st->sample_count, cur_pct, &st->stats);
    if (st->sample_count > 0U && st->app->dev.online) {
        st->stats.latest_charging = st->app->dev.snap.base.charging;
    }
}

/* Seconds since 1970 between UTC and local wall time, with the clock change that applied on that date. */
static uint64_t kc_bh_shift(uint64_t sec, bool to_local) {
    ULARGE_INTEGER v;
    v.QuadPart = sec * 10000000ULL + 116444736000000000ULL;
    FILETIME ft = {v.LowPart, v.HighPart};
    SYSTEMTIME from, to;
    if (!FileTimeToSystemTime(&ft, &from) ||
        !(to_local ? SystemTimeToTzSpecificLocalTime(NULL, &from, &to) : TzSpecificLocalTimeToSystemTime(NULL, &from, &to)) ||
        !SystemTimeToFileTime(&to, &ft))
        return sec;
    v.LowPart = ft.dwLowDateTime;
    v.HighPart = ft.dwHighDateTime;
    return (v.QuadPart - 116444736000000000ULL) / 10000000ULL;
}

/* First and last second on the time axis. */
static void kc_bh_window(const kc_bh_state_t *st, uint64_t *from, uint64_t *to) {
    uint64_t length = kc_bh_ranges[kc_bh_range].days * 86400ULL;
    *to = st->now;
    *from = st->now > length ? st->now - length : 0ULL;
    if (length || !st->sample_count) return;
    *from = *to = st->samples[0].unix_sec;
    for (size_t i = 1U; i < st->sample_count; ++i) {
        uint64_t t = st->samples[i].unix_sec;
        if (t < *from) *from = t;
        if (t > *to) *to = t;
    }
    if (*to < 3600ULL) *to = 3600ULL;
    if (*to - *from < 3600ULL) *from = *to - 3600ULL; /* Readings a few minutes apart should not fill the chart. */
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
        if (s->total_active_mins >= 600U)
            swprintf(detail[1], 48, L"Over %u active hours", (unsigned)((s->total_active_mins + 30U) / 60U));
        else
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
            swprintf(detail[3], 48, L"Over %llu days", (mins + 720ULL) / 1440ULL);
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

static void kc_bh_fill(HDC dc, const RECT *rc, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, rc, (HBRUSH)GetStockObject(DC_BRUSH));
}

/* Colored dot or dash plus label, laid out from the right edge. Returns the new right edge. */
static int kc_bh_legend(const kc_gui_app_t *app, HDC dc, int right, int y, const wchar_t *text, COLORREF color, bool dash) {
    HGDIOBJ old = SelectObject(dc, kc_pop_font(app->dpi, KC_FONT_SMALL));
    SIZE size = {0, 0};
    GetTextExtentPoint32W(dc, text, (int)wcslen(text), &size);
    int line = kc_scale(app, 18), dot = kc_scale(app, 8);
    RECT r = {right - size.cx, y, right, y + line};
    SetTextColor(dc, app->theme.text_muted);
    DrawTextW(dc, text, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
    SelectObject(dc, old);
    RECT d = {r.left - kc_scale(app, 6) - dot, y + (line - dot) / 2, r.left - kc_scale(app, 6), y + (line + dot) / 2};
    if (dash) {
        d.left -= dot;
        int part = (d.right - d.left) / 3;
        RECT bar = {d.left, y + line / 2 - kc_scale(app, 1), d.left + part, y + line / 2 + kc_scale(app, 1)};
        kc_bh_fill(dc, &bar, color);
        OffsetRect(&bar, d.right - bar.right, 0);
        kc_bh_fill(dc, &bar, color);
    } else {
        kc_pop_fill_round(dc, &d, dot / 2, app->theme.bg_card, color, color);
    }
    return d.left - kc_scale(app, 14);
}

/* Time labels at round local times. */
static void kc_bh_draw_axis(const kc_gui_app_t *app, HDC dc, const RECT *plot, uint64_t t0, uint64_t t1) {
    static const wchar_t *const month[12] = {L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun",
                                             L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"};
    uint64_t step = kc_batt_history_tick_step(t1 - t0, 8U), end = kc_bh_shift(t1, true);
    HPEN pen = CreatePen(PS_SOLID, 1, app->theme.border_card);
    HGDIOBJ old = SelectObject(dc, pen);
    for (uint64_t at = (kc_bh_shift(t0, true) + step - 1ULL) / step * step; at <= end; at += step) {
        uint64_t t = kc_bh_shift(at, false);
        if (t < t0 || t > t1) continue; /* Around a clock change. */
        int x = plot->left + (int)((double)(t - t0) / (double)(t1 - t0) * (plot->right - plot->left));
        MoveToEx(dc, x, plot->top, NULL);
        LineTo(dc, x, plot->bottom + kc_scale(app, 4));
        ULARGE_INTEGER v;
        v.QuadPart = at * 10000000ULL + 116444736000000000ULL;
        FILETIME ft = {v.LowPart, v.HighPart};
        SYSTEMTIME wall;
        wchar_t label[16];
        if (!FileTimeToSystemTime(&ft, &wall)) continue;
        if (at % 86400ULL)
            swprintf(label, 16, L"%02u:%02u", (unsigned)wall.wHour, (unsigned)wall.wMinute);
        else
            swprintf(label, 16, L"%ls %u", month[(wall.wMonth - 1U) % 12U], (unsigned)wall.wDay);
        RECT r = {x - kc_scale(app, 36), plot->bottom + kc_scale(app, 6), x + kc_scale(app, 36), plot->bottom + kc_scale(app, 24)};
        DrawTextW(dc, label, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
    }
    SelectObject(dc, old);
    DeleteObject(pen);
}

static void kc_bh_draw_chart(const kc_gui_app_t *app, HDC dc, const kc_bh_state_t *st) {
    const kc_gui_theme_t *th = &app->theme;
    const RECT card = st->card[0].rc;
    COLORREF charge = kc_theme_second_accent(th);
    int right = card.right - kc_scale(app, 18 + BH_RANGE_W + 16), row = card.top + kc_scale(app, 12);
    right = kc_bh_legend(app, dc, right, row, L"No readings", th->text_muted, true);
    right = kc_bh_legend(app, dc, right, row, L"Charging", charge, false);
    (void)kc_bh_legend(app, dc, right, row, L"On battery", th->accent, false);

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

    uint64_t t0, t1;
    kc_bh_window(st, &t0, &t1);
    size_t inside = 0U;
    for (size_t i = 0U; i < st->sample_count; ++i)
        inside += st->samples[i].unix_sec >= t0 && st->samples[i].unix_sec <= t1;
    if (st->sample_count >= 2U) kc_bh_draw_axis(app, dc, &plot, t0, t1);
    if (st->sample_count < 2U || !inside) {
        RECT hint = {plot.left, plot.top + ph / 4 + 1, plot.right, plot.top + ph / 2}; /* Between two grid lines. */
        kc_bh_fill(dc, &hint, th->bg_card);
        DrawTextW(dc, st->sample_count < 2U ? L"Keep the tray app running to record battery history."
                                            : L"No readings in this period.",
                  -1, &hint, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, old_font);
        return;
    }
    double scale = (double)pw / (double)(t1 - t0);
    /* Draw at twice the size over the grid, then shrink for smooth lines. */
    int s = 2, dot = kc_scale(app, 3) * s;
    HDC big = CreateCompatibleDC(dc);
    int pad = kc_scale(app, 5), w = pw + 2 * pad, h = ph + 2 * pad;
    HBITMAP bitmap = CreateCompatibleBitmap(dc, w * s, h * s);
    if (big && bitmap) {
        HGDIOBJ old = SelectObject(big, bitmap);
        SetStretchBltMode(big, COLORONCOLOR);
        StretchBlt(big, 0, 0, w * s, h * s, dc, plot.left - pad, plot.top - pad, w, h, SRCCOPY);
        SetBkMode(big, TRANSPARENT);
        HGDIOBJ none = GetStockObject(NULL_PEN);
        LOGBRUSH gap = {BS_SOLID, th->text_muted, 0};
        HPEN pen[3] = {CreatePen(PS_SOLID, kc_scale(app, 2) * s, th->accent),
                       CreatePen(PS_SOLID, kc_scale(app, 2) * s, charge),
                       ExtCreatePen(PS_GEOMETRIC | PS_DASH | PS_ENDCAP_FLAT, (DWORD)(kc_scale(app, 1) * s), &gap, 0, NULL)};
        HBRUSH fill[3] = {CreateSolidBrush(kc_theme_blend(th->accent, th->bg_card, 16)),
                          CreateSolidBrush(kc_theme_blend(charge, th->bg_card, 16)),
                          CreateSolidBrush(kc_theme_blend(th->text_muted, th->bg_card, 7))};
        HBRUSH mark[2] = {CreateSolidBrush(th->accent), CreateSolidBrush(charge)};
        HGDIOBJ keep_pen = SelectObject(big, none), keep_brush = SelectObject(big, fill[0]);
        for (int pass = 0; pass < 3; pass++) {
            if (pass == 2 && inside > 48U) break;
            for (size_t i = 0U; i < st->sample_count; ++i) {
                const kc_batt_sample_t *v = &st->samples[i], *u = i ? v - 1 : v;
                int kind = v->charging ? 1 : 0;
                if (pass == 2) {
                    if (v->unix_sec < t0 || v->unix_sec > t1) continue;
                    int x = (pad + (int)((double)(v->unix_sec - t0) * scale)) * s, y = (pad + ph - v->pct * ph / 100) * s;
                    SelectObject(big, none);
                    SelectObject(big, mark[kind]);
                    Ellipse(big, x - dot, y - dot, x + dot + 1, y + dot + 1);
                    continue;
                }
                if (v->unix_sec < u->unix_sec || v->unix_sec < t0 || u->unix_sec > t1 || u == v) continue;
                /* Cut the line where it leaves the chart. */
                double a = u->unix_sec < t0 ? (double)(t0 - u->unix_sec) : 0.0, full = (double)(v->unix_sec - u->unix_sec);
                double b = v->unix_sec > t1 ? (double)(t1 - u->unix_sec) : full, rise = full > 0.0 ? (v->pct - u->pct) / full : 0.0;
                double start = u->unix_sec < t0 ? 0.0 : (double)(u->unix_sec - t0);
                POINT p = {(pad + (int)(start * scale)) * s, (int)((pad + ph - (u->pct + rise * a) * ph / 100.0) * s)};
                POINT q = {(pad + (int)((start + b - a) * scale)) * s,
                           (int)((pad + ph - (full > 0.0 ? u->pct + rise * b : v->pct) * ph / 100.0) * s)};
                /* A pause too narrow for dashes looks like the rest of the line. */
                bool missing = full > (double)KC_BATT_HIST_GAP_S && full * scale >= kc_scale(app, 12);
                if (pass == 0) {
                    POINT quad[4] = {p, q, {q.x, (pad + ph) * s}, {p.x, (pad + ph) * s}};
                    SelectObject(big, fill[missing ? 2 : kind]);
                    Polygon(big, quad, 4);
                } else {
                    SelectObject(big, pen[missing ? 2 : kind]);
                    MoveToEx(big, p.x, p.y, NULL);
                    LineTo(big, q.x, q.y);
                }
            }
        }
        SelectObject(big, keep_pen);
        SelectObject(big, keep_brush);
        DeleteObject(pen[2]);
        DeleteObject(fill[2]);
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
        HWND range = kc_dialog_add(app, dlg, L"COMBOBOX", L"", WS_TABSTOP | KC_COMBO_STYLE,
                                   BH_W - KC_POP_PAD - 18 - BH_RANGE_W, BH_CHART_Y + 8, BH_RANGE_W, 320, IDC_BH_RANGE, true);
        for (size_t i = 0U; i < ARRAYSIZE(kc_bh_ranges); ++i)
            SendMessageW(range, CB_ADDSTRING, 0, (LPARAM)kc_bh_ranges[i].text);
        SendMessageW(range, CB_SETCURSEL, (WPARAM)kc_bh_range, 0);
        kc_name_control(range, L"Time range");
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
    if (msg == WM_COMMAND && LOWORD(wparam) == IDC_BH_RANGE) {
        LRESULT picked = HIWORD(wparam) == CBN_SELCHANGE ? SendMessageW((HWND)lparam, CB_GETCURSEL, 0, 0) : CB_ERR;
        if (picked >= 0 && picked < (LRESULT)ARRAYSIZE(kc_bh_ranges)) {
            kc_bh_range = (int)picked;
            st->now = (uint64_t)time(NULL);
            InvalidateRect(dlg, &st->card[0].rc, FALSE);
        }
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

/* Aim Lab history: what each run measured, the setup it was measured with, and how like runs compare. */
#include "gui_dialogs.h"
#include "gui_studio.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const wchar_t RUNS_FILE[] = L"aim-runs-v2.bin", OLD_RUNS_FILE[] = L"aim-runs-v1.bin";
enum { LOG_VERSION = 2 };

/* The first format kept only the date and the DPI. Its file stays in place for older app versions. */
typedef struct {
    SYSTEMTIME when;
    unsigned dpi, ab;
    double accuracy, time_ms, err;
} old_run;
typedef struct {
    unsigned version, count;
    old_run run[32];
} old_log;

static bool load_runs(kc_aim_log *log) {
    memset(log, 0, sizeof(*log));
    log->version = LOG_VERSION;
    kc_data_state state = kc_data_load(RUNS_FILE, log, sizeof(*log));
    if (state == KC_DATA_OK && log->count > KC_AIM_RUNS) state = KC_DATA_BAD;
    if (state == KC_DATA_OK) return true;
    memset(log, 0, sizeof(*log));
    log->version = LOG_VERSION;
    if (state == KC_DATA_BAD) return kc_data_set_aside(RUNS_FILE, L"Aim Lab history");
    old_log old = {0};
    old.version = 1;
    if (kc_data_load(OLD_RUNS_FILE, &old, sizeof(old)) != KC_DATA_OK || old.count > 32) return true;
    for (unsigned i = 0; i < old.count; ++i) {
        kc_aim_run *r = &log->run[i];
        FILETIME t = {0, 0};
        (void)SystemTimeToFileTime(&old.run[i].when, &t);
        r->when = (uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime;
        r->test = old.run[i].ab ? 1U : 0U;
        r->accuracy = old.run[i].accuracy;
        r->time_ms = old.run[i].time_ms;
        r->error = old.run[i].err;
        r->setup.dpi = r->setup.dpi_y = old.run[i].dpi;
    }
    log->count = old.count;
    return true;
}

static void read_setup(const kc_gui_app_t *a, kc_aim_setup *s) {
    int mouse[3] = {0}, speed = 0;
    if (SystemParametersInfoW(SPI_GETMOUSESPEED, 0, &speed, 0) && speed > 0) s->pointer_speed = (uint32_t)speed;
    if (SystemParametersInfoW(SPI_GETMOUSE, 0, mouse, 0)) s->precision = mouse[2] ? 2U : 1U;
    const kc_ra_live_info_t *ra = &a->ra_status.live;
    if (!a->ra_status.driver_installed) {
        s->accel = 1;
    } else if (ra->live_read_ok) {
        s->accel = ra->state == KC_RA_DRV_ACTIVE ? 2U : 1U;
        if (s->accel == 2 && ra->effective_sens_mult > 0 && ra->effective_sens_mult < 1000)
            s->accel_ratio = (uint32_t)lround(ra->effective_sens_mult * 1000.0);
        if (s->accel == 2 && fabs(ra->cfg.rotation_deg) < 360)
            s->rotation = (uint32_t)(36000 + lround(ra->cfg.rotation_deg * 100.0));
    }
    if (!a->dev.online) return;
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    unsigned mode = b->active_work_mode;
    if (mode > 2) return;
    unsigned x = b->dpi.active_stage[mode], y = b->dpi.stage_y[mode];
    if (x < KC_M7_MAX_DPI_STAGES) {
        s->dpi = s->dpi_y = b->dpi.values[x];
        if (y < KC_M7_MAX_DPI_STAGES && b->dpi.xy_independent[y]) s->dpi_y = b->dpi.values_y[y];
    }
    s->polling = kc_studio_polling_hz(a);
    s->mode = 1U + mode;
    s->profile = 1U + b->profile_current;
    s->sensor = 1U + (b->sensor.fps20k ? 1U : 0U) + (b->sensor.motion_sync ? 2U : 0U) + ((b->sensor.lod & 3U) << 2);
}

void kc_aim_history_record(kc_gui_app_t *a, bool ab) {
    static kc_aim_log log;
    kc_aim_run r;
    memset(&r, 0, sizeof(r));
    if (!load_runs(&log)) {
        kc_gui_set_status(a, L"Aim Lab history could not be read, so this run was not added to it.");
        return;
    }
    SYSTEMTIME now;
    FILETIME t = {0, 0};
    GetLocalTime(&now);
    (void)SystemTimeToFileTime(&now, &t);
    r.when = (uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime;
    r.test = ab ? 1U : 0U;
    r.samples = ab ? a->aim.ab.calib_count : a->aim.analysis.flick_count;
    r.accuracy = ab ? a->aim.ab.cal_acc_pct : a->aim.analysis.first_shot_acc_pct;
    r.time_ms = ab ? a->aim.ab.cal_time_ms : a->aim.analysis.mean_time_ms;
    r.error = ab ? a->aim.ab.cal_err_pct : a->aim.analysis.mean_abs_err_pct;
    read_setup(a, &r.setup);
    kc_aim_add(&log, &r);
    if (!kc_data_save(RUNS_FILE, &log, sizeof(log))) kc_gui_set_status(a, L"Unable to save Aim Lab history.");
}

/* ---- The dialog ---- */

/* Layout in 96-DPI units. */
enum {
    W = 800,
    WIDE = W - 2 * KC_POP_PAD,
    TILE_H = 76,
    CHART_Y = KC_POP_HEADER + TILE_H + 10,
    CHART_H = 156,
    TABLE_Y = CHART_Y + CHART_H + 10,
    ROWS = 5,
    ROW = 27,
    LIST_H = 27 + ROWS * ROW + 3,
    TABLE_H = 40 + LIST_H + 12,
    NOTE_Y = TABLE_Y + TABLE_H + 10,
    NOTE_H = 40,
    BUTTON_Y = NOTE_Y + NOTE_H + 8,
    H = BUTTON_Y + 34 + 16,
    RUN_LIST = 100,
    SETUP_LINE = 101
};
typedef struct {
    kc_gui_app_t *app;
    kc_aim_log log;
    kc_gui_card_t card[2];
    HIMAGELIST rows;
    kc_aim_summary like;
    unsigned chosen, points, point[KC_AIM_RUNS]; /* like runs, oldest first */
    int hover;
    RECT plot;
} history;

static void when_text(uint64_t when, bool clock, wchar_t *out, size_t cap) {
    FILETIME t = {(DWORD)when, (DWORD)(when >> 32)};
    SYSTEMTIME s;
    if (!when || !FileTimeToSystemTime(&t, &s)) swprintf(out, cap, L"\u2013");
    else if (clock) swprintf(out, cap, L"%04u-%02u-%02u  %02u:%02u", s.wYear, s.wMonth, s.wDay, s.wHour, s.wMinute);
    else swprintf(out, cap, L"%04u-%02u-%02u", s.wYear, s.wMonth, s.wDay);
}
static const wchar_t *test_name(const kc_aim_run *r) { return r->test ? L"Blind A/B" : L"Calibration"; }

/* Why a run is not in the same trend, in the order that matters most. */
static void difference_text(unsigned bits, wchar_t *out, size_t cap) {
    static const struct {
        unsigned bit;
        const wchar_t *name;
    } names[] = {{KC_AIM_DPI, L"DPI"}, {KC_AIM_POLLING, L"polling rate"}, {KC_AIM_ACCEL, L"RawAccel"},
                 {KC_AIM_SENSOR, L"sensor"}, {KC_AIM_LINK, L"connection"}};
    out[0] = 0;
    if (!bits) {
        swprintf(out, cap, L"Same setup");
        return;
    }
    if (bits & KC_AIM_TEST) {
        swprintf(out, cap, L"Another test");
        return;
    }
    size_t used = 0;
    unsigned more = 0;
    for (size_t i = 0; i < ARRAYSIZE(names); ++i) {
        if (!(bits & names[i].bit)) continue;
        if (used > 14) {
            ++more;
            continue;
        }
        used += (size_t)swprintf(out + used, cap - used, L"%ls%ls", used ? L", " : L"Other ", names[i].name);
    }
    if (more) swprintf(out + used, cap - used, L" +%u", more);
    if (!used) swprintf(out, cap, L"Setup not recorded");
}

static void setup_text(const kc_aim_run *r, wchar_t *out, size_t cap) {
    const kc_aim_setup *s = &r->setup;
    static const wchar_t *const links[] = {L"USB", L"2.4 GHz", L"Bluetooth"};
    static const wchar_t *const lift[] = {L"0.7 mm", L"1.0 mm", L"2.0 mm", L"0.7 mm"};
    size_t n = 0;
    if (!s->dpi) n += (size_t)swprintf(out, cap, L"DPI not recorded");
    else if (s->dpi_y && s->dpi_y != s->dpi) n += (size_t)swprintf(out, cap, L"%u \u00D7 %u DPI", s->dpi, s->dpi_y);
    else n += (size_t)swprintf(out, cap, L"%u DPI", s->dpi);
    if (!s->polling && !s->mode && !s->accel) {
        swprintf(out + n, cap - n, L". This run was saved before the app recorded the rest of the setup.");
        return;
    }
    if (s->polling) n += (size_t)swprintf(out + n, cap - n, L", %u Hz", s->polling);
    if (s->mode && s->mode <= 3) n += (size_t)swprintf(out + n, cap - n, L", %ls", links[s->mode - 1]);
    if (s->profile) n += (size_t)swprintf(out + n, cap - n, L", Profile %u", s->profile);
    if (s->sensor) {
        unsigned v = s->sensor - 1U;
        n += (size_t)swprintf(out + n, cap - n, L", Motion Sync %ls%ls, lift-off %ls", v & 2U ? L"on" : L"off",
                              v & 1U ? L", 20K FPS" : L"", lift[(v >> 2) & 3U]);
    }
    if (s->accel == 2)
        n += (size_t)swprintf(out + n, cap - n, L", RawAccel \u00D7%.2f", s->accel_ratio ? s->accel_ratio / 1000.0 : 1.0);
    else
        n += (size_t)swprintf(out + n, cap - n, s->accel ? L", RawAccel off" : L", RawAccel unknown");
    if (s->accel == 2 && s->rotation && s->rotation != 36000)
        n += (size_t)swprintf(out + n, cap - n, L" turned %+.1f\u00B0", ((double)s->rotation - 36000.0) / 100.0);
    if (s->pointer_speed)
        swprintf(out + n, cap - n, L". Windows pointer speed %u, precision %ls. The test ignores both.", s->pointer_speed,
                 s->precision == 2 ? L"on" : L"off");
}

static void choose(HWND dlg, history *h, unsigned index) {
    h->chosen = index;
    h->like = kc_aim_compare(&h->log, index);
    h->points = 0;
    h->hover = -1;
    HWND list = GetDlgItem(dlg, RUN_LIST);
    for (unsigned i = h->log.count; i-- > 0;)
        if (i == index || !kc_aim_difference(&h->log.run[index], &h->log.run[i])) h->point[h->points++] = i;
    for (unsigned i = 0; i < h->log.count; ++i) {
        wchar_t text[64];
        difference_text(i == index ? 0U : kc_aim_difference(&h->log.run[index], &h->log.run[i]), text, 64);
        if (i == index) wcscpy(text, L"Selected run");
        ListView_SetItemText(list, (int)i, 6, text);
    }
    wchar_t setup[320];
    setup_text(&h->log.run[index], setup, 320);
    SetDlgItemTextW(dlg, SETUP_LINE, setup);
    InvalidateRect(dlg, NULL, FALSE);
    InvalidateRect(list, NULL, FALSE);
}

static void draw_tiles(const kc_gui_app_t *app, HDC dc, const history *h) {
    const kc_gui_theme_t *t = &app->theme;
    const kc_aim_run *r = &h->log.run[h->chosen], *best = &h->log.run[h->like.best];
    int w = (WIDE - 30) / 4;
    wchar_t value[32], detail[64], day[32];
    when_text(r->when, true, day, 32);
    swprintf(value, 32, L"%.1f%%", r->accuracy);
    kc_dialog_metric(app, dc, KC_POP_PAD, KC_POP_HEADER, w, TILE_H, L"First shot accuracy", value, day, t->text_primary);
    if (h->like.previous >= 0) {
        const kc_aim_run *was = &h->log.run[h->like.previous];
        swprintf(value, 32, L"%+.1f pts", r->accuracy - was->accuracy);
        swprintf(detail, 64, L"%+.0f ms, error %+.1f pts", r->time_ms - was->time_ms, r->error - was->error);
    } else {
        wcscpy(value, L"\u2013");
        wcscpy(detail, L"First with this setup");
    }
    kc_dialog_metric(app, dc, KC_POP_PAD + w + 10, KC_POP_HEADER, w, TILE_H, L"Against the run before", value, detail,
                     t->text_primary);
    swprintf(value, 32, L"%.1f%%", h->like.mean_accuracy);
    swprintf(detail, 64, L"%.0f ms over %u run%ls", h->like.mean_time, h->like.count, h->like.count == 1 ? L"" : L"s");
    kc_dialog_metric(app, dc, KC_POP_PAD + 2 * (w + 10), KC_POP_HEADER, w, TILE_H, L"Average with this setup", value,
                     detail, t->text_primary);
    when_text(best->when, false, day, 32);
    swprintf(value, 32, L"%.1f%%", best->accuracy);
    swprintf(detail, 64, h->like.best == h->chosen ? L"This run" : L"On %ls", day);
    kc_dialog_metric(app, dc, KC_POP_PAD + 3 * (w + 10), KC_POP_HEADER, WIDE - 3 * (w + 10), TILE_H,
                     L"Best with this setup", value, detail, t->accent);
}

static void chart_range(const history *h, int *low, int *high) {
    double lo = 100, hi = 0;
    for (unsigned i = 0; i < h->points; ++i) {
        double v = h->log.run[h->point[i]].accuracy;
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    *low = (int)floor((lo - 2) / 10) * 10;
    *high = (int)ceil((hi + 2) / 10) * 10;
    if (*high - *low < 20) *low -= 10;
    if (*low < 0) *low = 0;
    if (*high > 100) *high = 100;
    if (*high - *low < 20) *low = *high - 20;
    if (*low < 0) *low = 0, *high = 20;
}
static int point_x(const history *h, unsigned i) {
    int w = h->plot.right - h->plot.left;
    return h->points < 2 ? h->plot.left + w / 2 : h->plot.left + (int)((long long)w * i / (h->points - 1));
}

static void draw_chart(const kc_gui_app_t *app, HDC dc, const history *h) {
    const kc_gui_theme_t *t = &app->theme;
    const RECT p = h->plot;
    int low, high, ph = p.bottom - p.top, pw = p.right - p.left;
    chart_range(h, &low, &high);
    int step = high - low > 60 ? 20 : 10;
    HGDIOBJ font = SelectObject(dc, kc_pop_font(app->dpi, KC_FONT_SMALL));
    HPEN grid = CreatePen(PS_SOLID, 1, t->border_card);
    HGDIOBJ pen = SelectObject(dc, grid);
    SetTextColor(dc, t->text_muted);
    for (int v = low; v <= high; v += step) {
        int y = p.bottom - MulDiv(ph, v - low, high - low);
        MoveToEx(dc, p.left, y, NULL);
        LineTo(dc, p.right, y);
        wchar_t text[8];
        swprintf(text, 8, L"%d%%", v);
        RECT r = {h->card[0].rc.left, y - kc_scale(app, 8), p.left - kc_scale(app, 8), y + kc_scale(app, 8)};
        DrawTextW(dc, text, -1, &r, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(dc, pen);
    DeleteObject(grid);

    POINT at[KC_AIM_RUNS];
    unsigned mine = 0;
    for (unsigned i = 0; i < h->points; ++i) {
        at[i].x = point_x(h, i);
        at[i].y = p.bottom - (int)((h->log.run[h->point[i]].accuracy - low) / (high - low) * ph);
        if (at[i].y < p.top) at[i].y = p.top;
        if (at[i].y > p.bottom) at[i].y = p.bottom;
        if (h->point[i] == h->chosen) mine = i;
    }
    int mean_y = p.bottom - (int)((h->like.mean_accuracy - low) / (high - low) * ph);
    /* Draw at twice the size over the grid, then shrink for smooth lines. */
    enum { S = 2 };
    int pad = kc_scale(app, 8), w = pw + 2 * pad, tall = ph + 2 * pad, ring = kc_scale(app, 2) * S;
    HDC big = CreateCompatibleDC(dc);
    HBITMAP bitmap = CreateCompatibleBitmap(dc, w * S, tall * S);
    if (big && bitmap) {
        HGDIOBJ old = SelectObject(big, bitmap);
        SetStretchBltMode(big, COLORONCOLOR);
        StretchBlt(big, 0, 0, w * S, tall * S, dc, p.left - pad, p.top - pad, w, tall, SRCCOPY);
        LOGBRUSH ink = {BS_SOLID, t->accent, 0}, quiet = {BS_SOLID, t->text_secondary, 0};
        HPEN line = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_JOIN_ROUND | PS_ENDCAP_ROUND, (DWORD)(kc_scale(app, 2) * S),
                                 &ink, 0, NULL);
        DWORD dashes[2] = {(DWORD)(kc_scale(app, 6) * S), (DWORD)(kc_scale(app, 4) * S)};
        HPEN mean = ExtCreatePen(PS_GEOMETRIC | PS_USERSTYLE | PS_ENDCAP_FLAT, (DWORD)(kc_scale(app, 3) * S / 2), &quiet, 2,
                                 dashes);
        HBRUSH dot = CreateSolidBrush(t->accent), gap = CreateSolidBrush(t->bg_card);
        HGDIOBJ first_pen = SelectObject(big, mean), first_brush = SelectObject(big, dot);
        for (unsigned i = 0; i < h->points; ++i) {
            at[i].x = (at[i].x - p.left + pad) * S;
            at[i].y = (at[i].y - p.top + pad) * S;
        }
        if (h->points > 1) {
            MoveToEx(big, pad * S, (mean_y - p.top + pad) * S, NULL);
            LineTo(big, (pad + pw) * S, (mean_y - p.top + pad) * S);
            SelectObject(big, line);
            Polyline(big, at, (int)h->points);
        }
        SelectObject(big, GetStockObject(NULL_PEN));
        for (unsigned i = 0; i < h->points; ++i) {
            bool strong = i == mine || (int)i == h->hover;
            if (h->points > 40 && !strong) continue;
            int radius = kc_scale(app, strong ? 6 : 4) * S;
            SelectObject(big, gap);
            Ellipse(big, at[i].x - radius - ring, at[i].y - radius - ring, at[i].x + radius + ring + 1, at[i].y + radius + ring + 1);
            SelectObject(big, dot);
            Ellipse(big, at[i].x - radius, at[i].y - radius, at[i].x + radius + 1, at[i].y + radius + 1);
        }
        SelectObject(big, first_pen);
        SelectObject(big, first_brush);
        DeleteObject(line);
        DeleteObject(mean);
        DeleteObject(dot);
        DeleteObject(gap);
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, NULL);
        StretchBlt(dc, p.left - pad, p.top - pad, w, tall, big, 0, 0, w * S, tall * S, SRCCOPY);
        SelectObject(big, old);
    }
    if (bitmap) DeleteObject(bitmap);
    if (big) DeleteDC(big);

    wchar_t text[96];
    RECT axis = {p.left - pad, p.bottom + kc_scale(app, 9), p.right + pad, p.bottom + kc_scale(app, 27)};
    if (h->points > 1) {
        SetTextColor(dc, t->text_muted);
        when_text(h->log.run[h->point[0]].when, false, text, 96);
        DrawTextW(dc, text, -1, &axis, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        when_text(h->log.run[h->point[h->points - 1]].when, false, text, 96);
        DrawTextW(dc, text, -1, &axis, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SetTextColor(dc, t->text_secondary);
        swprintf(text, 96, L"Dashed line: average %.1f%%", h->like.mean_accuracy);
        DrawTextW(dc, text, -1, &axis, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    } else {
        SetTextColor(dc, t->text_secondary);
        DrawTextW(dc, L"Repeat this test with the same setup to see a trend.", -1, &axis,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    if (h->hover >= 0 && (unsigned)h->hover < h->points) {
        const kc_aim_run *r = &h->log.run[h->point[h->hover]];
        wchar_t day[32];
        int x = at[h->hover].x / S + p.left - pad;
        HPEN hair = CreatePen(PS_SOLID, 1, t->text_muted);
        HGDIOBJ was = SelectObject(dc, hair);
        MoveToEx(dc, x, p.top, NULL);
        LineTo(dc, x, at[h->hover].y / S + p.top - pad - kc_scale(app, 8));
        SelectObject(dc, was);
        DeleteObject(hair);
        when_text(r->when, true, day, 32);
        swprintf(text, 96, L"%.1f%%   %.0f ms   error %.1f%%\n%ls", r->accuracy, r->time_ms, r->error, day);
        RECT size = {0, 0, 0, 0};
        DrawTextW(dc, text, -1, &size, DT_CALCRECT | DT_NOPREFIX);
        int in = kc_scale(app, 10), bw = size.right + 2 * in, bh = size.bottom + in;
        RECT box = {x + kc_scale(app, 14), p.top, 0, 0};
        if (box.left + bw > p.right + pad) box.left = x - kc_scale(app, 14) - bw;
        box.right = box.left + bw;
        box.bottom = box.top + bh;
        kc_pop_fill_round(dc, &box, kc_scale(app, 6), t->bg_card, t->bg_card_alt, t->border_ctrl);
        InflateRect(&box, -in, -in / 2);
        SetTextColor(dc, t->text_primary);
        DrawTextW(dc, text, -1, &box, DT_LEFT | DT_NOPREFIX);
    }
    SelectObject(dc, font);
}

static void draw(kc_gui_app_t *app, HDC dc, void *state) {
    const history *h = (const history *)state;
    SetBkMode(dc, TRANSPARENT);
    draw_tiles(app, dc, h);
    draw_chart(app, dc, h);
}

static void build(HWND dlg, history *h) {
    kc_gui_app_t *app = h->app;
    static const wchar_t *const heads[] = {L"Date", L"Test", L"DPI", L"Accuracy", L"Time", L"Error", L"Comparison"};
    static const int shares[] = {21, 14, 12, 11, 10, 9, 23};
    h->card[0] = kc_dialog_card(app, KC_POP_PAD, CHART_Y, WIDE, CHART_H, L"Accuracy with the same setup",
                                L"Same test, DPI, polling rate, sensor and connection");
    h->card[1] = kc_dialog_card(app, KC_POP_PAD, TABLE_Y, WIDE, TABLE_H, L"All runs", L"Select a run to compare the others with it");
    const RECT c = h->card[0].rc;
    SetRect(&h->plot, c.left + kc_scale(app, 58), c.top + kc_scale(app, 48), c.right - kc_scale(app, 26),
            c.bottom - kc_scale(app, 34));
    HWND list = kc_dialog_add(app, dlg, WC_LISTVIEWW, L"All runs",
                              WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                              KC_POP_PAD + 14, TABLE_Y + 40, WIDE - 28, LIST_H, RUN_LIST, true);
    h->rows = ImageList_Create(1, kc_scale(app, ROW), ILC_COLOR32, 1, 1);
    if (h->rows) ListView_SetImageList(list, h->rows, LVSIL_SMALL);
    RECT area;
    GetClientRect(list, &area);
    int room = area.right - (h->log.count > ROWS ? GetSystemMetricsForDpi(SM_CXVSCROLL, app->dpi) : 0), used = 0;
    for (int i = 0; i < (int)ARRAYSIZE(heads); i++) {
        LVCOLUMNW col = {0};
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        col.pszText = (wchar_t *)(uintptr_t)heads[i];
        col.iSubItem = i;
        col.cx = i == (int)ARRAYSIZE(heads) - 1 ? room - used : MulDiv(room, shares[i], 100);
        used += col.cx;
        ListView_InsertColumn(list, i, &col);
    }
    for (unsigned i = 0; i < h->log.count; ++i) {
        const kc_aim_run *r = &h->log.run[i];
        wchar_t cell[6][40];
        when_text(r->when, true, cell[0], 40);
        wcscpy(cell[1], test_name(r));
        if (!r->setup.dpi) wcscpy(cell[2], L"\u2013");
        else if (r->setup.dpi_y && r->setup.dpi_y != r->setup.dpi)
            swprintf(cell[2], 40, L"%u \u00D7 %u", r->setup.dpi, r->setup.dpi_y);
        else swprintf(cell[2], 40, L"%u", r->setup.dpi);
        swprintf(cell[3], 40, L"%.1f%%", r->accuracy);
        swprintf(cell[4], 40, L"%.0f ms", r->time_ms);
        swprintf(cell[5], 40, L"%.1f%%", r->error);
        LVITEMW row = {0};
        row.mask = LVIF_TEXT;
        row.iItem = (int)i;
        row.pszText = cell[0];
        ListView_InsertItem(list, &row);
        for (int k = 1; k < 6; k++) ListView_SetItemText(list, (int)i, k, cell[k]);
    }
    kc_dialog_add(app, dlg, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, KC_POP_PAD + 4, NOTE_Y, WIDE - 8, NOTE_H, SETUP_LINE, false);
    kc_dialog_button(app, dlg, L"Close", W - KC_POP_PAD - 108, BUTTON_Y, 108, 34, IDCANCEL, KC_BTN_PRIMARY);
    ListView_SetItemState(list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    choose(dlg, h, 0);
    kc_dialog_place(app, dlg, W, H);
    SetFocus(list);
}

static int nearest(const history *h, int x, int y) {
    RECT reach = h->plot;
    int edge = kc_scale(h->app, 12), best = 0;
    InflateRect(&reach, edge, edge);
    POINT pt = {x, y};
    if (!PtInRect(&reach, pt) || !h->points) return -1;
    for (unsigned i = 1; i < h->points; ++i)
        if (abs(point_x(h, i) - x) < abs(point_x(h, (unsigned)best) - x)) best = (int)i;
    return best;
}

static INT_PTR CALLBACK proc(HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam) {
    history *h = (history *)GetWindowLongPtrW(dlg, DWLP_USER);
    INT_PTR ret = 0;
    if (msg == WM_INITDIALOG) {
        SetWindowLongPtrW(dlg, DWLP_USER, lparam);
        build(dlg, (history *)lparam);
        return FALSE;
    }
    if (!h) return FALSE;
    if (msg == WM_NOTIFY && ((const NMHDR *)lparam)->idFrom == RUN_LIST) {
        const NMHDR *nm = (const NMHDR *)lparam;
        if (nm->code == LVN_ITEMCHANGED) {
            const NMLISTVIEW *n = (const NMLISTVIEW *)lparam;
            if ((n->uChanged & LVIF_STATE) && (n->uNewState & LVIS_SELECTED) && !(n->uOldState & LVIS_SELECTED) &&
                n->iItem >= 0 && (unsigned)n->iItem < h->log.count && (unsigned)n->iItem != h->chosen)
                choose(dlg, h, (unsigned)n->iItem);
            return TRUE;
        }
        if (nm->code == NM_CUSTOMDRAW) {
            NMLVCUSTOMDRAW *cd = (NMLVCUSTOMDRAW *)lparam;
            LRESULT out = 0;
            if (kc_theme_handle_listview_customdraw(h->app, cd, &out)) {
                unsigned i = (unsigned)cd->nmcd.dwItemSpec;
                if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && i < h->log.count && i != h->chosen &&
                    kc_aim_difference(&h->log.run[h->chosen], &h->log.run[i]))
                    cd->clrText = h->app->theme.text_muted;
                SetWindowLongPtrW(dlg, DWLP_MSGRESULT, out);
                return TRUE;
            }
        }
    }
    if (kc_dialog_base(h->app, dlg, msg, wparam, lparam, &ret)) return ret;
    switch (msg) {
    case WM_PAINT:
        kc_dialog_paint_with(h->app, dlg, KC_GLYPH_HISTORY, L"Completed runs saved on this PC, with the setup they were measured with",
                             h->card, 2, draw, h);
        return TRUE;
    case WM_MOUSEMOVE: {
        int at = nearest(h, (short)LOWORD(lparam), (short)HIWORD(lparam));
        if (at != h->hover) {
            h->hover = at;
            TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, dlg, 0};
            TrackMouseEvent(&track);
            InvalidateRect(dlg, &h->card[0].rc, FALSE);
        }
        return TRUE;
    }
    case WM_MOUSELEAVE:
        if (h->hover >= 0) InvalidateRect(dlg, &h->card[0].rc, FALSE);
        h->hover = -1;
        return TRUE;
    case WM_LBUTTONDOWN: {
        int at = nearest(h, (short)LOWORD(lparam), (short)HIWORD(lparam));
        if (at < 0) return FALSE;
        HWND list = GetDlgItem(dlg, RUN_LIST);
        int row = (int)h->point[at];
        ListView_SetItemState(list, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(list, row, FALSE);
        SetFocus(list);
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wparam) != IDCANCEL && LOWORD(wparam) != IDOK) return FALSE;
        EndDialog(dlg, 0);
        return TRUE;
    case WM_CLOSE:
        EndDialog(dlg, 0);
        return TRUE;
    case WM_DESTROY:
        ListView_SetImageList(GetDlgItem(dlg, RUN_LIST), NULL, LVSIL_SMALL);
        if (h->rows) ImageList_Destroy(h->rows);
        h->rows = NULL;
        return FALSE;
    default:
        return FALSE;
    }
}

void kc_aim_history_show(kc_gui_app_t *a) {
    static history h;
    if (a->modal_depth > 0) return;
    memset(&h, 0, sizeof(h));
    h.app = a;
    if (!load_runs(&h.log)) {
        kc_gui_set_status(a, L"Aim Lab history could not be read.");
        return;
    }
    if (!h.log.count) {
        kc_pop_message(a->hwnd, L"Finish a calibration or a Blind A/B test in the Aim Lab and the result is listed here.",
                       L"No aim runs yet", MB_OK | MB_ICONINFORMATION);
        return;
    }
    kc_dialog_run(a, L"Aim Lab history", proc, &h);
}

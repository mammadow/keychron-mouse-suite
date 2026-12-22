#include "gui_dialogs.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KC_HZ_TIMER_ID    55U
#define KC_HZ_RAW_CAP     8U

enum { IDC_HZ_FILTER_BTN = 801, IDC_HZ_RESET_BTN = 802 };

/* Layout in 96-DPI units. */
enum {
    HZ_W = 720,
    HZ_IN = HZ_W - 2 * KC_POP_PAD,
    HZ_TILE_H = 78,
    HZ_CHART_Y = KC_POP_HEADER + HZ_TILE_H + 12,
    HZ_CHART_H = 204,
    HZ_CLICK_Y = HZ_CHART_Y + HZ_CHART_H + 12,
    HZ_CLICK_H = 124,
    HZ_BTN_Y = HZ_CLICK_Y + HZ_CLICK_H + 12,
    HZ_H = HZ_BTN_Y + 32 + 16
};

typedef struct kc_hz_raw_cache_entry {
    HANDLE hdev;
    bool is_kc;
} kc_hz_raw_cache_entry_t;

typedef struct kc_hz_dlg_state {
    kc_gui_app_t *app;
    LARGE_INTEGER qpf;
    LARGE_INTEGER qpc_origin;
    kc_hz_meter_t meter;

    bool raw_registered;
    bool keychron_only;
    kc_gui_card_t card[2];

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

static void kc_hz_draw_tiles(const kc_gui_app_t *app, HDC dc, const kc_hz_dlg_state_t *st) {
    const kc_gui_theme_t *th = &app->theme;
    const kc_hz_meter_t *m = &st->meter;
    static const wchar_t *const labels[4] = {L"Live rate", L"Peak", L"Average while moving", L"Jitter"};
    wchar_t value[4][32], detail[4][48];
    COLORREF color[4] = {th->accent, th->text_primary, th->text_primary, th->text_muted};
    swprintf(value[0], 32, L"%.0f Hz", m->current_hz);
    swprintf(detail[0], 48, L"%llu reports", (unsigned long long)m->total_moves);
    swprintf(value[1], 32, L"%.0f Hz", m->peak_hz);
    wcscpy(detail[1], L"Highest since reset");
    swprintf(value[2], 32, L"%.0f Hz", m->avg_active_hz);
    wcscpy(value[3], L"\u2013");
    wcscpy(detail[2], L"No movement yet");
    wcscpy(detail[3], L"Move without stopping");
    if (m->dt_count) swprintf(detail[2], 48, L"%.2f ms between reports", m->dt_mean_ms);
    if (m->dt_count >= 2ULL) {
        double jitter = kc_hz_meter_jitter_ms(m), limit = m->dt_mean_ms * 0.35;
        swprintf(value[3], 32, L"\u00B1%.2f ms", jitter);
        swprintf(detail[3], 48, L"%.2f to %.2f ms", m->min_dt_ms, m->max_dt_ms);
        /* Slow rates have long intervals, so judge jitter against the interval as well. */
        color[3] = jitter > (limit > 0.35 ? limit : 0.35) ? th->warning : th->success;
    }
    int w = (HZ_IN - 36) / 4;
    for (int i = 0; i < 4; i++)
        kc_dialog_metric(app, dc, KC_POP_PAD + i * (w + 12), KC_POP_HEADER, w, HZ_TILE_H, labels[i], value[i],
                         detail[i], color[i]);
}

static void kc_hz_draw_chart(const kc_gui_app_t *app, HDC dc, const kc_hz_dlg_state_t *st) {
    const kc_gui_theme_t *th = &app->theme;
    const kc_hz_meter_t *m = &st->meter;
    const RECT card = st->card[0].rc;
    RECT plot = {card.left + kc_scale(app, 58), card.top + kc_scale(app, 48), card.right - kc_scale(app, 20),
                 card.bottom - kc_scale(app, 20)};
    if (!st->raw_registered) {
        plot.left = card.left + kc_scale(app, 24);
        SelectObject(dc, kc_pop_font(app->dpi, KC_FONT_UI));
        SetTextColor(dc, th->warning);
        DrawTextW(dc, L"Windows did not give this app raw mouse input, so nothing can be measured. Close other "
                      L"mouse tools and open this window again.",
                  -1, &plot, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        return;
    }
    int pw = plot.right - plot.left, ph = plot.bottom - plot.top;
    double top = 1000.0;
    while (top < 8000.0 && m->peak_hz > top * 1.1) top *= 2.0;

    HPEN grid = CreatePen(PS_SOLID, 1, th->border_card);
    HGDIOBJ old_pen = SelectObject(dc, grid), old_font = SelectObject(dc, kc_pop_font(app->dpi, KC_FONT_SMALL));
    SetTextColor(dc, th->text_muted);
    for (int g = 0; g <= 4; ++g) {
        int y = plot.bottom - ph * g / 4;
        MoveToEx(dc, plot.left, y, NULL);
        LineTo(dc, plot.right, y);
        wchar_t label[16];
        swprintf(label, 16, L"%.0f", top * g / 4.0);
        RECT r = {card.left, y - kc_scale(app, 8), plot.left - kc_scale(app, 8), y + kc_scale(app, 8)};
        DrawTextW(dc, label, -1, &r, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(dc, old_pen);
    DeleteObject(grid);

    if (m->total_moves == 0ULL) {
        RECT hint = {plot.left, plot.top + ph / 4, plot.right, plot.top + ph / 2}; /* Between two grid lines. */
        DrawTextW(dc, L"Move the mouse in quick circles to start measuring.", -1, &hint,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    } else if (m->hist_count >= 2U) {
        size_t n = m->hist_count, start = (m->hist_head + KC_HZ_HIST_LEN - n) % KC_HZ_HIST_LEN;
        POINT line[KC_HZ_HIST_LEN + 2U];
        for (size_t i = 0U; i < n; ++i) {
            double v = m->hist_hz[(start + i) % KC_HZ_HIST_LEN];
            v = v < 0.0 ? 0.0 : v > top ? top : v;
            line[i].x = plot.left + (int)((double)pw * (double)i / (double)(KC_HZ_HIST_LEN - 1U));
            line[i].y = plot.bottom - (int)((double)ph * v / top);
        }
        line[n].x = line[n - 1U].x;
        line[n + 1U].x = line[0].x;
        line[n].y = line[n + 1U].y = plot.bottom;
        HBRUSH fill = CreateSolidBrush(kc_theme_blend(th->accent, th->bg_card, 14));
        HPEN stroke = CreatePen(PS_SOLID, kc_scale(app, 2), th->accent);
        HGDIOBJ old_brush = SelectObject(dc, fill);
        old_pen = SelectObject(dc, GetStockObject(NULL_PEN));
        Polygon(dc, line, (int)n + 2);
        SelectObject(dc, stroke);
        Polyline(dc, line, (int)n);
        SelectObject(dc, old_pen);
        SelectObject(dc, old_brush);
        DeleteObject(stroke);
        DeleteObject(fill);
    }
    SelectObject(dc, old_font);
}

static void kc_hz_draw_clicks(const kc_gui_app_t *app, HDC dc, const kc_hz_dlg_state_t *st) {
    const kc_gui_theme_t *th = &app->theme;
    static const wchar_t *const names[KC_HZ_BTN_COUNT] = {L"Left", L"Right", L"Middle", L"Back", L"Forward"};
    int gap = 8, left = KC_POP_PAD + 16, w = (HZ_IN - 32 - 4 * gap) / (int)KC_HZ_BTN_COUNT, y = HZ_CLICK_Y + 42;
    int h = HZ_CLICK_H - 42 - 14;
    for (int i = 0; i < (int)KC_HZ_BTN_COUNT; ++i) {
        unsigned clicks = (unsigned)st->meter.click_count[i], bounces = (unsigned)st->meter.bounce_count[i];
        int x = left + i * (w + gap);
        RECT cell = {kc_scale(app, x), kc_scale(app, y), kc_scale(app, x + w), kc_scale(app, y + h)};
        COLORREF fill = bounces ? th->danger_bg : th->bg_card_alt;
        kc_pop_fill_round(dc, &cell, kc_scale(app, 8), th->bg_card, fill,
                          bounces ? th->danger_border : th->high_contrast ? th->border_card : fill);
        wchar_t count[32], state[32];
        swprintf(count, 32, clicks == 1U ? L"%u click" : L"%u clicks", clicks);
        if (bounces)
            swprintf(state, 32, bounces == 1U ? L"%u bounce" : L"%u bounces", bounces);
        else if (st->meter.min_click_dt_ms[i] > 0.0)
            swprintf(state, 32, L"Clean, %.0f ms apart", st->meter.min_click_dt_ms[i]);
        else
            wcscpy(state, clicks ? L"Clean" : L"Not tested");
        kc_dialog_text(app, dc, x + 10, y + 5, w - 16, 19, names[i], KC_FONT_BOLD, th->text_primary, DT_LEFT);
        kc_dialog_text(app, dc, x + 10, y + 24, w - 16, 18, count, KC_FONT_SMALL, th->text_secondary, DT_LEFT);
        kc_dialog_text(app, dc, x + 10, y + 43, w - 16, 18, state, KC_FONT_SMALL,
                       bounces  ? th->danger_text
                       : clicks ? th->success
                                : th->text_muted,
                       DT_LEFT);
    }
}

static void kc_hz_draw(kc_gui_app_t *app, HDC dc, void *state) {
    const kc_hz_dlg_state_t *st = (const kc_hz_dlg_state_t *)state;
    SetBkMode(dc, TRANSPARENT);
    kc_hz_draw_tiles(app, dc, st);
    kc_hz_draw_chart(app, dc, st);
    kc_hz_draw_clicks(app, dc, st);
}

static bool kc_hz_register_raw(HWND hwnd, bool on) {
    RAWINPUTDEVICE rid = {0x01U, 0x02U, on ? RIDEV_INPUTSINK : RIDEV_REMOVE, on ? hwnd : NULL};
    return RegisterRawInputDevices(&rid, 1U, (UINT)sizeof(rid)) != FALSE;
}

static void kc_hz_on_input(kc_hz_dlg_state_t *st, HRAWINPUT input) {
    union {
        RAWINPUT ri;
        BYTE bytes[256];
    } rb;
    UINT sz = (UINT)sizeof(rb);
    UINT got = GetRawInputData(input, RID_INPUT, rb.bytes, &sz, (UINT)sizeof(RAWINPUTHEADER));
    if (got == (UINT)-1 || got < sizeof(RAWINPUTHEADER) || rb.ri.header.dwType != RIM_TYPEMOUSE) return;
    if (st->keychron_only && !kc_hz_is_keychron_dev(st, rb.ri.header.hDevice)) return;
    const RAWMOUSE *rm = &rb.ri.data.mouse;
    if ((rm->usFlags & MOUSE_MOVE_ABSOLUTE) != 0U) return;
    static const USHORT down[KC_HZ_BTN_COUNT] = {RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_DOWN,
                                                 RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_BUTTON_4_DOWN,
                                                 RI_MOUSE_BUTTON_5_DOWN};
    double now_ms = kc_hz_now_ms(st);
    if (rm->lLastX != 0 || rm->lLastY != 0) kc_hz_meter_record_move(&st->meter, now_ms);
    for (unsigned i = 0U; i < KC_HZ_BTN_COUNT; ++i)
        if ((rm->usButtonFlags & down[i]) != 0U) kc_hz_meter_record_click(&st->meter, (uint8_t)i, now_ms);
}

static INT_PTR CALLBACK kc_hz_proc(HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam) {
    kc_hz_dlg_state_t *st = (kc_hz_dlg_state_t *)GetWindowLongPtrW(dlg, DWLP_USER);
    INT_PTR ret = 0;
    if (msg == WM_INITDIALOG) {
        st = (kc_hz_dlg_state_t *)lparam;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)st);
        kc_gui_app_t *app = st->app;
        st->card[0] = kc_dialog_card(app, KC_POP_PAD, HZ_CHART_Y, HZ_IN, HZ_CHART_H, L"Polling rate", L"Reports per second");
        st->card[1] = kc_dialog_card(app, KC_POP_PAD, HZ_CLICK_Y, HZ_IN, HZ_CLICK_H, L"Click test",
                                     L"Two clicks within 30 ms count as a bounce");
        kc_dialog_add(app, dlg, L"BUTTON", L"Keychron mice only", WS_TABSTOP | BS_AUTOCHECKBOX, KC_POP_PAD + 4,
                      HZ_BTN_Y + 4, 190, 24, IDC_HZ_FILTER_BTN, false);
        kc_dialog_button(app, dlg, L"Reset", HZ_W - KC_POP_PAD - 108 - 8 - 96, HZ_BTN_Y, 96, 32, IDC_HZ_RESET_BTN,
                         KC_BTN_SECONDARY);
        HWND close = kc_dialog_button(app, dlg, L"Close", HZ_W - KC_POP_PAD - 108, HZ_BTN_Y, 108, 32, IDCANCEL,
                                      KC_BTN_PRIMARY);
        kc_dialog_place(app, dlg, HZ_W, HZ_H);
        st->raw_registered = kc_hz_register_raw(dlg, true);
        SetTimer(dlg, KC_HZ_TIMER_ID, 50U, NULL);
        SetFocus(close);
        return FALSE;
    }
    if (!st) return FALSE;
    if (kc_dialog_base(st->app, dlg, msg, wparam, lparam, &ret)) return ret;
    switch (msg) {
        case WM_PAINT:
            kc_dialog_paint_with(st->app, dlg, KC_GLYPH_SPEED, L"Measures the reports Windows receives, up to 8,000 Hz",
                                 st->card, 2, kc_hz_draw, st);
            return TRUE;
        case WM_TIMER: {
            if (wparam != KC_HZ_TIMER_ID) return FALSE;
            kc_hz_meter_tick(&st->meter, kc_hz_now_ms(st));
            RECT body = {0, kc_scale(st->app, KC_POP_HEADER), kc_scale(st->app, HZ_W), kc_scale(st->app, HZ_BTN_Y - 6)};
            InvalidateRect(dlg, &body, FALSE);
            return TRUE;
        }
        case WM_INPUT:
            kc_hz_on_input(st, (HRAWINPUT)lparam);
            return FALSE; /* DefWindowProc still has to clean up the packet. */
        case WM_DESTROY:
            KillTimer(dlg, KC_HZ_TIMER_ID);
            if (st->raw_registered) (void)kc_hz_register_raw(dlg, false);
            st->raw_registered = false;
            return FALSE;
        case WM_CLOSE:
            EndDialog(dlg, 0);
            return TRUE;
        case WM_COMMAND:
            if (HIWORD(wparam) != BN_CLICKED) return FALSE;
            if (LOWORD(wparam) == IDCANCEL) {
                EndDialog(dlg, 0);
                return TRUE;
            }
            if (LOWORD(wparam) == IDC_HZ_FILTER_BTN)
                st->keychron_only = IsDlgButtonChecked(dlg, IDC_HZ_FILTER_BTN) == BST_CHECKED;
            else if (LOWORD(wparam) != IDC_HZ_RESET_BTN)
                return FALSE;
            kc_hz_meter_init(&st->meter, kc_hz_now_ms(st));
            InvalidateRect(dlg, NULL, FALSE);
            return TRUE;
        default:
            return FALSE;
    }
}

void kc_gui_open_hz_tester(kc_gui_app_t *app) {
    if (!app || !app->hwnd || app->modal_depth > 0) return;
    kc_hz_dlg_state_t *st = (kc_hz_dlg_state_t *)calloc(1U, sizeof(*st));
    if (!st) return;
    st->app = app;
    QueryPerformanceFrequency(&st->qpf);
    QueryPerformanceCounter(&st->qpc_origin);
    kc_hz_meter_init(&st->meter, 0.0);
    kc_dialog_run(app, L"Polling and click test", kc_hz_proc, st);
    free(st);
}

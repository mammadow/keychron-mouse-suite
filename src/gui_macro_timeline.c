/* The strip above the macro steps: one bar per key, button or wheel step, from its press to its release. */
#include "gui_macros.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windowsx.h>

enum { MOST_LANES = 5 };

static struct {
    HWND hwnd;
    kc_m7_macro_t m;
    bool picked[KC_STEPS];
    uint32_t at[KC_STEPS + 1], total;
    uint8_t why[KC_STEPS];
    kc_macro_bar bars[KC_STEPS];
    unsigned count, lanes, acts;
    double head;
} line = {.head = -1};

/* Time runs left to right. Every press, release and wheel step also gets a little room of its own, or a tap
 * without a delay would have no width. */
typedef struct {
    double left, slot, scale;
    int top, tall, gap;
} axis_t;

static axis_t axis_of(const kc_gui_app_t *a, const RECT *rc) {
    axis_t x;
    double one = kc_scale(a, 100) / 100.0, pad = 10 * one, wide = rc->right - rc->left - 2 * pad;
    x.left = rc->left + pad;
    x.slot = 20 * one;
    double most = wide * (line.total ? 0.6 : 1.0) / (line.acts ? line.acts : 1U);
    if (x.slot > most) x.slot = most;
    x.scale = line.total ? (wide - x.slot * line.acts) / line.total : 0;
    if (x.scale > 1.5 * one) x.scale = 1.5 * one;
    int lanes = line.lanes < 1U ? 1 : line.lanes > MOST_LANES ? (int)MOST_LANES : (int)line.lanes;
    int area = rc->bottom - rc->top - 2 * kc_scale(a, 8);
    x.gap = kc_scale(a, lanes > 3 ? 2 : 4);
    x.tall = (area - (lanes - 1) * x.gap) / lanes;
    if (x.tall > kc_scale(a, 20)) x.tall = kc_scale(a, 20);
    x.top = rc->top + (rc->bottom - rc->top - lanes * x.tall - (lanes - 1) * x.gap) / 2;
    return x;
}

static double step_x(const axis_t *x, int step) {
    unsigned before = 0;
    for (int i = 0; i < step; ++i) before += line.m.events[i].kind != KC_M7_MEV_DELAY;
    return x->left + before * x->slot + line.at[step] * x->scale;
}

static RECT bar_rect(const kc_gui_app_t *a, const axis_t *x, const kc_macro_bar *b) {
    int lane = b->lane < MOST_LANES ? b->lane : MOST_LANES - 1;
    RECT r;
    r.left = (LONG)(step_x(x, b->first) + 0.5);
    r.right = (LONG)(step_x(x, b->last) + x->slot + 0.5) - kc_scale(a, 2);
    if (r.right < r.left + kc_scale(a, 2)) r.right = r.left + kc_scale(a, 2);
    r.top = x->top + lane * (x->tall + x->gap);
    r.bottom = r.top + x->tall;
    return r;
}

void kc_macro_timeline_show(const kc_m7_macro_t *m, const bool picked[KC_STEPS]) {
    if (!line.hwnd) return;
    if (m) line.m = *m;
    else memset(&line.m, 0, sizeof(line.m));
    if (picked) memcpy(line.picked, picked, sizeof(line.picked));
    else memset(line.picked, 0, sizeof(line.picked));
    line.total = kc_macro_times(&line.m, line.at);
    line.count = kc_macro_bars(&line.m, line.bars, &line.lanes);
    kc_macro_pairs(&line.m, NULL, line.why);
    line.acts = 0;
    for (unsigned i = 0; i < line.m.event_count; ++i) line.acts += line.m.events[i].kind != KC_M7_MEV_DELAY;
    wchar_t length[32], text[96], old[96];
    kc_macro_length(line.total, length, 32);
    swprintf(text, 96, L"Timeline, %u steps, %ls", (unsigned)line.m.event_count, length);
    GetWindowTextW(line.hwnd, old, 96);
    if (wcscmp(old, text)) SetWindowTextW(line.hwnd, text);
    InvalidateRect(line.hwnd, NULL, FALSE);
}

void kc_macro_timeline_head(double ms) {
    if (ms < 0 && line.head < 0) return;
    line.head = ms;
    if (line.hwnd) InvalidateRect(line.hwnd, NULL, FALSE);
}

static void click(kc_gui_app_t *a, HWND h, POINT p, bool edit) {
    RECT rc;
    GetClientRect(h, &rc);
    axis_t x = axis_of(a, &rc);
    int near_by = kc_scale(a, 3);
    for (unsigned i = line.count; i-- > 0;) {
        RECT r = bar_rect(a, &x, &line.bars[i]);
        InflateRect(&r, near_by, near_by / 2);
        if (!PtInRect(&r, p)) continue;
        int last = line.bars[i].last;
        if (line.why[line.bars[i].first]) last = line.bars[i].first;
        kc_gui_macros_pick(a, line.bars[i].first, last, edit);
        return;
    }
    for (int i = 0; i < line.m.event_count; ++i) { /* the space between bars is a delay */
        if (line.m.events[i].kind != KC_M7_MEV_DELAY || line.m.fixed_delay_ms) continue;
        double from = step_x(&x, i);
        if (p.x < from || p.x > from + line.m.events[i].value * x.scale) continue;
        kc_gui_macros_pick(a, i, i, edit);
        return;
    }
}

static LRESULT CALLBACK line_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    kc_gui_app_t *a = (kc_gui_app_t *)data;
    POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    switch (msg) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: click(a, h, p, msg == WM_LBUTTONDBLCLK); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_NCDESTROY:
        RemoveWindowSubclass(h, line_proc, id);
        line.hwnd = NULL;
        break;
    default: break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

HWND kc_macro_timeline_create(kc_gui_app_t *a, HWND parent, int id) {
    /* The list below holds the same steps for the keyboard, so this one takes no Tab stop. */
    line.hwnd = CreateWindowExW(0, L"STATIC", L"Timeline", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW | SS_NOTIFY, 0, 0, 10, 10,
                                parent, (HMENU)(INT_PTR)id, a->hinst, NULL);
    if (line.hwnd) SetWindowSubclass(line.hwnd, line_proc, 0x4D54, (DWORD_PTR)a);
    return line.hwnd;
}

static void box(HDC dc, const RECT *r, int round, COLORREF fill, COLORREF edge, int width) {
    HPEN pen = CreatePen(PS_SOLID, width, edge);
    HBRUSH brush = CreateSolidBrush(fill);
    HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, brush);
    RoundRect(dc, r->left * 2, r->top * 2, r->right * 2, r->bottom * 2, round * 2, round * 2);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(pen);
    DeleteObject(brush);
}

void kc_macro_timeline_draw(const kc_gui_app_t *a, const DRAWITEMSTRUCT *dis) {
    const kc_gui_theme_t *th = &a->theme;
    RECT all = {0, 0, dis->rcItem.right - dis->rcItem.left, dis->rcItem.bottom - dis->rcItem.top};
    HDC mem = CreateCompatibleDC(dis->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, all.right, all.bottom);
    if (all.right <= 0 || all.bottom <= 0 || !mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return;
    }
    HGDIOBJ old = SelectObject(mem, bmp);
    FillRect(mem, &all, th->br_card);
    axis_t x = axis_of(a, &all);
    COLORREF key = th->accent, mouse = kc_theme_second_accent(th);

    kc_aa2x_t aa;
    if (kc_theme_aa2x_begin(&aa, dis->hDC, all.right, all.bottom, th->bg_card)) {
        RECT whole = {0, 0, all.right, all.bottom};
        InflateRect(&whole, -1, -1);
        box(aa.dc, &whole, kc_scale(a, 8), th->bg_input, th->border_card, 2);
        for (unsigned i = 0; i < line.count; ++i) {
            const kc_macro_bar *b = &line.bars[i];
            bool picked = line.picked[b->first] || line.picked[b->last], bad = line.why[b->first] != 0;
            COLORREF color = bad ? th->warning : line.m.events[b->first].kind == KC_M7_MEV_KEY ? key : mouse;
            RECT r = bar_rect(a, &x, b);
            int round = kc_scale(a, 4), wide = r.right - r.left;
            if (round > wide / 2) round = wide / 2;
            box(aa.dc, &r, round, picked ? color : th->high_contrast ? th->bg_input : kc_theme_blend(color, th->bg_input, 24),
                color, 2);
        }
        kc_theme_aa2x_end(&aa, mem, 0, 0);
    }

    SetBkMode(mem, TRANSPARENT);
    HGDIOBJ font = SelectObject(mem, a->font_small);
    int pad = kc_scale(a, 5);
    TEXTMETRICW tm;
    GetTextMetricsW(mem, &tm);
    for (unsigned i = 0; i < line.count && x.tall >= tm.tmHeight - tm.tmInternalLeading + 2; ++i) {
        const kc_macro_bar *b = &line.bars[i];
        wchar_t name[48];
        kc_macro_step_name(&line.m.events[b->first], name, 48);
        name[0] = (wchar_t)(UINT_PTR)CharUpperW((LPWSTR)(UINT_PTR)name[0]);
        SIZE size;
        GetTextExtentPoint32W(mem, name, (int)wcslen(name), &size);
        RECT r = bar_rect(a, &x, b);
        bool in = size.cx + 2 * pad <= r.right - r.left, picked = line.picked[b->first] || line.picked[b->last];
        if (!in) { /* beside the bar, when the next one in this lane leaves room */
            int stop = all.right - pad;
            for (unsigned k = i + 1; k < line.count; ++k)
                if (line.bars[k].lane == b->lane) {
                    stop = bar_rect(a, &x, &line.bars[k]).left;
                    break;
                }
            r.left = r.right;
            r.right = stop;
            if (size.cx + 2 * pad > r.right - r.left) continue;
        }
        SetTextColor(mem, in && picked ? th->text_on_accent : in ? th->text_primary : th->text_secondary);
        r.left += pad;
        DrawTextW(mem, name, -1, &r, (in ? 0U : DT_LEFT) | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    if (!line.count) {
        SetTextColor(mem, th->text_muted);
        DrawTextW(mem, a->recording_macro ? L"Recording" : L"Timeline", -1, &all, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(mem, font);

    if (line.head >= 0 && line.m.event_count) {
        int row = 0;
        while (row + 1 < line.m.event_count && line.at[row + 1] <= line.head) ++row;
        int head = (int)(step_x(&x, row) + (line.head - line.at[row]) * x.scale), half = kc_scale(a, 1);
        RECT r = {head - half + 1, kc_scale(a, 3), head + half + 1, all.bottom - kc_scale(a, 3)};
        HBRUSH ink = CreateSolidBrush(th->text_primary);
        FillRect(mem, &r, ink);
        DeleteObject(ink);
    }
    BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, all.right, all.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
}

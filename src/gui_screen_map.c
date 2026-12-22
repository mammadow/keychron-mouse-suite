/* The monitor layout on the Cross-Screen page: this PC's displays as Windows reports them, and the other
 * computer attached to one side. Drag it, click a side, use the arrow keys, or open the menu with Space. */
#include "gui_state.h"
#include "gui_drafts.h"
#include "popup_win.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windowsx.h>

#define MAX_SCREENS 16

static struct {
    kc_screen_map_state now;
    HWND hwnd;
    bool hover, drag, moved;
    POINT grab, at; /* pointer offset inside the other computer, and the pointer itself */
    unsigned target;
} map;

typedef struct {
    kc_box screens[MAX_SCREENS]; /* the main display is first */
    int count;
} desk_t;

static BOOL CALLBACK add_screen(HMONITOR m, HDC dc, LPRECT r, LPARAM data) {
    (void)dc;
    (void)r;
    desk_t *d = (desk_t *)data;
    MONITORINFO mi = {.cbSize = sizeof(mi)};
    if (d->count >= MAX_SCREENS || !GetMonitorInfoW(m, &mi)) return TRUE;
    kc_box b = {mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom};
    d->screens[d->count++] = b;
    if (mi.dwFlags & MONITORINFOF_PRIMARY) {
        d->screens[d->count - 1] = d->screens[0];
        d->screens[0] = b;
    }
    return TRUE;
}

static void read_desk(desk_t *d) {
    d->count = 0;
    EnumDisplayMonitors(NULL, NULL, add_screen, (LPARAM)d);
}

static const wchar_t *side_name(unsigned edge) {
    static const wchar_t *const names[] = {L"off", L"left", L"right", L"top", L"bottom"};
    return names[edge < 5U ? edge : 0U];
}

/* Where everything sits, in control coordinates. The strip around it always leaves room to drop on any side. */
static bool place(const kc_gui_app_t *a, const RECT *rc, const desk_t *d, kc_box *screens, kc_box *remote) {
    int side = kc_scale(a, 16), low = kc_scale(a, 28);
    kc_box area = {rc->left + side, rc->top + kc_scale(a, 12), rc->right - side, rc->bottom - low};
    return kc_layout_fit(d->screens, d->count, map.now.remote_w, map.now.remote_h, map.now.edge, area, kc_scale(a, 6),
                         screens, remote);
}

static bool inside(const kc_box *b, POINT p) {
    return p.x >= b->left && p.x < b->right && p.y >= b->top && p.y < b->bottom;
}

static void describe(void) {
    desk_t d;
    read_desk(&d);
    wchar_t s[600];
    int n = _snwprintf(s, 600, L"Monitor layout. ");
    if (!map.now.edge) n += _snwprintf(s + n, 600U - (size_t)n, L"Edge crossing is off. ");
    else
        n += _snwprintf(s + n, 600U - (size_t)n, L"%ls is at the %ls. ", map.now.name[0] ? map.now.name : L"The other computer",
                        side_name(map.now.edge));
    if (map.now.remote_w > 0 && map.now.remote_h > 0)
        n += _snwprintf(s + n, 600U - (size_t)n, L"Its screen is %d by %d. ", map.now.remote_w, map.now.remote_h);
    else n += _snwprintf(s + n, 600U - (size_t)n, L"Its screen size is not known. ");
    n += _snwprintf(s + n, 600U - (size_t)n, d.count == 1 ? L"This PC has 1 display:" : L"This PC has %d displays:", d.count);
    for (int i = 0; i < d.count && i < 6; ++i)
        n += _snwprintf(s + n, 600U - (size_t)n, L"%ls %ld by %ld", i ? L"," : L"",
                        (long)(d.screens[i].right - d.screens[i].left), (long)(d.screens[i].bottom - d.screens[i].top));
    _snwprintf(s + n, 600U - (size_t)n, L". Use the arrow keys to choose a side, Delete to turn it off.");
    s[599] = 0;
    wchar_t old[600];
    GetWindowTextW(map.hwnd, old, 600);
    if (wcscmp(old, s)) SetWindowTextW(map.hwnd, s);
    InvalidateRect(map.hwnd, NULL, FALSE);
}

void kc_screen_map_sync(const kc_screen_map_state *state) {
    if (!map.hwnd) return;
    map.now = *state;
    describe();
}

static void choose(kc_gui_app_t *a, unsigned edge) {
    if (edge != map.now.edge) kc_gui_cross_set_edge(a, edge);
}

static void end_drag(HWND h) {
    map.drag = false;
    map.target = 0;
    if (GetCapture() == h) ReleaseCapture();
    InvalidateRect(h, NULL, FALSE);
}

static void follow(kc_gui_app_t *a, HWND h, POINT p) {
    RECT rc;
    desk_t d;
    kc_box screens[MAX_SCREENS], remote;
    GetClientRect(h, &rc);
    read_desk(&d);
    map.at = p;
    map.target = place(a, &rc, &d, screens, &remote) ? kc_layout_edge(screens, d.count, p.x, p.y) : 0;
    InvalidateRect(h, NULL, FALSE);
}

void kc_screen_map_menu(kc_gui_app_t *a) {
    HMENU m = CreatePopupMenu();
    if (!m) return;
    static const wchar_t *const text[] = {L"&Off, hotkey only\tDelete", L"&Left edge\tLeft", L"&Right edge\tRight",
                                          L"&Top edge\tUp", L"&Bottom edge\tDown"};
    kc_menu_section(m, L"CROSS AT");
    for (unsigned i = 1; i <= 5; ++i)
        kc_menu_item(m, i, text[i % 5U], KC_GLYPH_NONE, map.now.edge == i % 5U ? KC_MENU_CHECKED | KC_MENU_RADIO : 0);
    RECT r;
    GetWindowRect(map.hwnd, &r);
    UINT picked = kc_menu_run(a->hwnd, m, TPM_CENTERALIGN | TPM_TOPALIGN, (r.left + r.right) / 2,
                              (r.top + r.bottom) / 2, NULL);
    if (picked) choose(a, picked % 5U);
}

static LRESULT CALLBACK map_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    kc_gui_app_t *a = (kc_gui_app_t *)data;
    POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    switch (msg) {
    case WM_GETDLGCODE:
        return DLGC_BUTTON | DLGC_WANTARROWS | (GetFocus() == h ? DLGC_DEFPUSHBUTTON : DLGC_UNDEFPUSHBUTTON) |
               (map.drag ? DLGC_WANTALLKEYS : 0);
    case BM_SETSTYLE: return 0; /* IsDialogMessage would turn off owner drawing */
    case WM_KEYDOWN: {
        if (map.drag) {
            if (wp == VK_ESCAPE) end_drag(h);
            return 0;
        }
        unsigned edge = wp == VK_LEFT ? 1U : wp == VK_RIGHT ? 2U : wp == VK_UP ? 3U : wp == VK_DOWN ? 4U : 0U;
        if (edge || wp == VK_DELETE || wp == VK_BACK) {
            choose(a, edge);
            return 0;
        }
        if (wp == VK_SPACE) return 0;
        break;
    }
    case WM_KEYUP:
        if (wp != VK_SPACE) break;
        /* fall through */
    case BM_CLICK: /* screen readers */
        PostMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(h), BN_CLICKED), (LPARAM)h);
        return 0;
    case WM_RBUTTONUP:
        if (!map.drag) kc_screen_map_menu(a);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        RECT rc;
        desk_t d;
        kc_box screens[MAX_SCREENS], remote;
        SetFocus(h);
        GetClientRect(h, &rc);
        read_desk(&d);
        if (!place(a, &rc, &d, screens, &remote)) return 0;
        bool held = inside(&remote, p);
        if (!held && !kc_layout_edge(screens, d.count, p.x, p.y)) return 0;
        map.grab.x = held ? p.x - remote.left : (remote.right - remote.left) / 2;
        map.grab.y = held ? p.y - remote.top : (remote.bottom - remote.top) / 2;
        map.drag = true;
        map.moved = !held;
        SetCapture(h);
        follow(a, h, p);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (map.drag) {
            if (abs(p.x - map.at.x) + abs(p.y - map.at.y) >= kc_scale(a, 3)) map.moved = true;
            if (map.moved) follow(a, h, p);
        } else {
            RECT rc;
            desk_t d;
            kc_box screens[MAX_SCREENS], remote;
            GetClientRect(h, &rc);
            read_desk(&d);
            bool over = place(a, &rc, &d, screens, &remote) && inside(&remote, p);
            if (over != map.hover) {
                map.hover = over;
                InvalidateRect(h, NULL, FALSE);
            }
            TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, h, 0};
            TrackMouseEvent(&track);
        }
        return 0;
    case WM_MOUSELEAVE:
        if (map.hover) {
            map.hover = false;
            InvalidateRect(h, NULL, FALSE);
        }
        return 0;
    case WM_SETCURSOR:
        if (map.drag || map.hover) {
            SetCursor(LoadCursorW(NULL, IDC_SIZEALL));
            return TRUE;
        }
        break;
    case WM_LBUTTONUP:
        if (map.drag) {
            unsigned edge = map.moved ? map.target : 0U;
            end_drag(h);
            if (edge) choose(a, edge);
        }
        return 0;
    case WM_RBUTTONDOWN:
        if (map.drag) end_drag(h);
        return 0;
    case WM_CAPTURECHANGED:
        if (map.drag) end_drag(h);
        return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(h, NULL, FALSE);
        break;
    case WM_ERASEBKGND: return 1;
    case WM_NCDESTROY:
        RemoveWindowSubclass(h, map_proc, id);
        map.hwnd = NULL;
        break;
    default: break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

HWND kc_screen_map_create(kc_gui_app_t *a, HWND parent, int id) {
    /* A button, so screen readers read its text and say when the side changes. */
    map.hwnd = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 10, 10, parent,
                               (HMENU)(INT_PTR)id, a->hinst, NULL);
    if (map.hwnd) SetWindowSubclass(map.hwnd, map_proc, 0x4D50, (DWORD_PTR)a);
    return map.hwnd;
}

static void frame(HDC dc, const kc_box *b, int radius, COLORREF fill, COLORREF line, int width, bool dashed) {
    LOGBRUSH lb = {BS_SOLID, line, 0};
    HPEN pen = ExtCreatePen(PS_GEOMETRIC | (dashed ? PS_DASH : PS_SOLID) | PS_ENDCAP_FLAT, (DWORD)width, &lb, 0, NULL);
    HBRUSH brush = CreateSolidBrush(fill);
    HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, brush);
    RoundRect(dc, b->left * 2, b->top * 2, b->right * 2, b->bottom * 2, radius * 2, radius * 2);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(pen);
    DeleteObject(brush);
}

/* The part of a display's side where the pointer leaves for the other computer. */
static void side_bar(HDC dc, const kc_box *b, unsigned edge, int thick, int inset, COLORREF color) {
    RECT r = {b->left * 2, b->top * 2, b->right * 2, b->bottom * 2};
    if (edge == 1U || edge == 2U) {
        r.top += inset;
        r.bottom -= inset;
        if (edge == 1U) r.right = r.left + thick;
        else r.left = r.right - thick;
    } else {
        r.left += inset;
        r.right -= inset;
        if (edge == 3U) r.bottom = r.top + thick;
        else r.top = r.bottom - thick;
    }
    HBRUSH brush = CreateSolidBrush(color);
    HGDIOBJ ob = SelectObject(dc, brush), op = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, r.left, r.top, r.right + 1, r.bottom + 1, thick, thick);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(brush);
}

static void label(HDC dc, const kc_gui_app_t *a, const kc_box *b, const wchar_t *title, const wchar_t *sub, COLORREF strong,
                  COLORREF weak) {
    int one = kc_scale(a, 17), pad = kc_scale(a, 6), lines = title[0] && sub[0] ? 2 : 1;
    int tall = b->bottom - b->top, wide = b->right - b->left - 2 * pad;
    if (wide < kc_scale(a, 24) || tall < one) return;
    if (lines == 2 && tall < 2 * one) lines = 1;
    RECT r = {b->left + pad, b->top + (tall - lines * one) / 2, b->right - pad, 0};
    r.bottom = r.top + one;
    UINT how = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS;
    HGDIOBJ old = SelectObject(dc, a->font_bold);
    if (title[0]) {
        SetTextColor(dc, strong);
        DrawTextW(dc, title, -1, &r, how);
        OffsetRect(&r, 0, one);
    }
    if (sub[0] && (lines == 2 || !title[0])) {
        SelectObject(dc, a->font_small);
        SetTextColor(dc, weak);
        SIZE size;
        /* A cut-off resolution is worse than none. */
        if (GetTextExtentPoint32W(dc, sub, (int)wcslen(sub), &size) && size.cx <= wide) DrawTextW(dc, sub, -1, &r, how);
    }
    SelectObject(dc, old);
}

void kc_screen_map_draw(const kc_gui_app_t *a, const DRAWITEMSTRUCT *dis) {
    const kc_gui_theme_t *th = &a->theme;
    const kc_screen_map_state *s = &map.now;
    RECT rc = dis->rcItem;
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    HDC mem = CreateCompatibleDC(dis->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
    if (w <= 0 || h <= 0 || !mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return;
    }
    HGDIOBJ old = SelectObject(mem, bmp);
    RECT all = {0, 0, w, h};
    FillRect(mem, &all, th->br_card);

    desk_t d;
    kc_box screens[MAX_SCREENS], remote, ghost = {0};
    read_desk(&d);
    bool drawn = place(a, &all, &d, screens, &remote);
    bool moving = map.drag && map.moved, known = s->remote_w > 0 && s->remote_h > 0;
    unsigned edge = moving ? map.target : s->edge;
    COLORREF live = s->sharing || moving ? th->accent : th->text_muted;
    if (moving) {
        int gw = remote.right - remote.left, gh = remote.bottom - remote.top, least = kc_scale(a, 3);
        int x = map.at.x - map.grab.x, y = map.at.y - map.grab.y;
        if (x > w - gw - least) x = w - gw - least;
        if (y > h - gh - least) y = h - gh - least;
        ghost.left = x < least ? least : x;
        ghost.top = y < least ? least : y;
        ghost.right = ghost.left + gw;
        ghost.bottom = ghost.top + gh;
    }

    kc_aa2x_t aa;
    if (kc_theme_aa2x_begin(&aa, dis->hDC, w, h, th->bg_card)) {
        kc_box whole = {1, 1, w - 1, h - 1};
        bool focus = (dis->itemState & ODS_FOCUS) != 0;
        frame(aa.dc, &whole, kc_scale(a, 10), th->bg_canvas, focus ? th->border_focus : th->border_card, focus ? 4 : 2, false);
        int round = kc_scale(a, 6), bar = 2 * kc_scale(a, 3);
        for (int i = 0; drawn && i < d.count; ++i) {
            frame(aa.dc, &screens[i], round, th->bg_card_alt, s->active_remote ? th->border_ctrl : th->text_muted, 2, false);
            if (edge && kc_layout_reaches(d.screens, d.count, i, edge)) side_bar(aa.dc, &screens[i], edge, bar, 2 * round, live);
        }
        if (drawn) {
            bool faint = moving || !s->edge;
            COLORREF line = faint ? th->border_ctrl : s->connected || map.hover ? th->accent : th->text_muted;
            frame(aa.dc, &remote, round, s->connected && !faint ? th->accent_soft : th->bg_card, line,
                  s->active_remote ? 5 : 3, !known || faint || !s->connected);
        }
        if (drawn && moving) frame(aa.dc, &ghost, round, th->accent_soft, th->accent, 3, false);
        kc_theme_aa2x_end(&aa, mem, 0, 0);
    }

    SetBkMode(mem, TRANSPARENT);
    wchar_t text[64];
    const wchar_t *name = s->name[0] ? s->name : L"Other computer";
    for (int i = 0; drawn && i < d.count; ++i) {
        const kc_box *b = &screens[i];
        if (moving && ghost.left < b->right && ghost.right > b->left && ghost.top < b->bottom && ghost.bottom > b->top)
            continue; /* the dragged box covers it */
        _snwprintf(text, 64, L"%d \x00D7 %d", d.screens[i].right - d.screens[i].left, d.screens[i].bottom - d.screens[i].top);
        text[63] = 0;
        label(mem, a, b, i ? L"" : L"This PC", text, th->text_primary, th->text_secondary);
    }
    if (drawn) {
        if (known) _snwprintf(text, 64, L"%d \x00D7 %d", s->remote_w, s->remote_h);
        else wcscpy(text, L"Size unknown");
        text[63] = 0;
        const kc_box *b = moving ? &ghost : &remote;
        label(mem, a, b, name, text, s->connected || moving ? th->text_primary : th->text_secondary, th->text_secondary);
    }

    wchar_t hint[128];
    if (moving && !map.target) wcscpy(hint, L"Release here to leave it where it was");
    else if (moving) _snwprintf(hint, 128, L"Release to cross at the %ls edge", side_name(map.target));
    else if (!s->edge) wcscpy(hint, L"Edge crossing is off. Drag the other computer to a side.");
    else if (!s->sharing) wcscpy(hint, L"Mouse and keyboard crossing is turned off below.");
    else wcscpy(hint, L"Drag the other computer to a side, or use the arrow keys.");
    hint[127] = 0;
    RECT foot = {kc_scale(a, 12), h - kc_scale(a, 24), w - kc_scale(a, 12), h - kc_scale(a, 5)};
    HGDIOBJ font = SelectObject(mem, a->font_small);
    SetTextColor(mem, moving ? th->text_primary : th->text_muted);
    DrawTextW(mem, hint, -1, &foot, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(mem, font);

    BitBlt(dis->hDC, rc.left, rc.top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
}

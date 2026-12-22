/* A picture of a keyboard to choose a key from. Arrow keys walk, other keys mark themselves, Enter takes the marked one. */
#include "gui_key_picker.h"
#include "gui_dialogs.h"
#include "key_board.h"
#include "macro_edit.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windowsx.h>

enum { BOARD = 100, NAME, NO_KEY, QUARTER = 9, FRAME = 12, WIDTH = KC_BOARD_WIDE * QUARTER + 2 * (KC_POP_PAD + FRAME) };

wchar_t kc_key_char(uint8_t hid) {
    if (!((hid >= 4U && hid <= 39U) || (hid >= 45U && hid <= 56U) || hid == 100U)) return 0;
    UINT vk = MapVirtualKeyW(kc_hid_to_scan(hid), MAPVK_VSC_TO_VK_EX);
    wchar_t c = vk ? (wchar_t)(MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR) & 0xFFFFU) : 0;
    return c > L' ' ? (wchar_t)(UINT_PTR)CharUpperW((LPWSTR)(UINT_PTR)c) : 0;
}

void kc_key_name(uint8_t hid, wchar_t *out, size_t cap) {
    wchar_t name[48], c = kc_key_char(hid);
    kc_gui_utf8_to_wide(kc_m7_hid_name(hid), name, 48);
    if (c && c != name[0]) _snwprintf(out, cap, L"%ls (%lc)", name, (wint_t)c);
    else _snwprintf(out, cap, L"%ls", name);
    out[cap - 1] = 0;
}

uint8_t kc_key_of_message(WPARAM vk, LPARAM lparam) {
    unsigned scan = ((unsigned)lparam >> 16) & 0xFFU;
    bool ext = (lparam & (1 << 24)) != 0;
    bool special = vk == VK_PAUSE || vk == VK_NUMLOCK || vk == VK_SNAPSHOT || vk == VK_CANCEL;
    uint8_t hid = scan && !special ? kc_scan_to_hid(scan, ext) : 0U;
    return hid ? hid : kc_m7_vk_to_hid((uint32_t)(vk == VK_CANCEL ? VK_PAUSE : kc_gui_resolve_vk(vk, lparam)), ext);
}

typedef struct {
    kc_gui_app_t *app;
    HWND dlg, board;
    const wchar_t *about;
    wchar_t subtitle[160];
    unsigned flags;
    int picked, hover, down;
    bool closing, ok;
    uint8_t hid;
} pick_state;

static bool usable(const pick_state *s, int key) {
    return key >= 0 && !((s->flags & KC_PICK_PLAIN) && kc_board_keys(NULL)[key].hid >= 224U);
}

static RECT key_rect(const pick_state *s, int key) {
    const kc_board_key *k = &kc_board_keys(NULL)[key];
    int gap = kc_scale(s->app, 1);
    RECT r = {kc_scale(s->app, k->x * QUARTER) + gap, kc_scale(s->app, k->y * QUARTER) + gap,
              kc_scale(s->app, (k->x + k->w) * QUARTER) - gap, kc_scale(s->app, (k->y + k->h) * QUARTER) - gap};
    return r;
}

static int key_at(const pick_state *s, LPARAM lp) {
    POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    size_t count;
    kc_board_keys(&count);
    for (int i = 0; i < (int)count; ++i) {
        RECT r = key_rect(s, i);
        InflateRect(&r, kc_scale(s->app, 1), kc_scale(s->app, 1)); /* the gaps belong to a key too */
        if (PtInRect(&r, p)) return i;
    }
    return -1;
}

static void redraw(const pick_state *s, int key) {
    if (key < 0) return;
    RECT r = key_rect(s, key);
    InvalidateRect(s->board, &r, FALSE);
}

/* Name the key under the pointer, or else the marked one. */
static void say(const pick_state *s) {
    int key = s->hover >= 0 ? s->hover : s->picked;
    wchar_t text[96] = L"", old[96];
    if (key >= 0) kc_key_name(kc_board_keys(NULL)[key].hid, text, 96);
    if (key >= 0 && !usable(s, key)) wcscat(text, L" is not available here");
    HWND name = GetDlgItem(s->dlg, NAME);
    GetWindowTextW(name, old, 96);
    if (wcscmp(old, text)) SetWindowTextW(name, text);
}

static void hover(pick_state *s, int key) {
    if (key == s->hover) return;
    redraw(s, s->hover);
    s->hover = key;
    redraw(s, key);
    say(s);
}

static void mark(pick_state *s, int key) {
    wchar_t name[64] = L"No key marked";
    int old = s->picked;
    s->picked = key;
    if (key >= 0) kc_key_name(kc_board_keys(NULL)[key].hid, name, 64);
    SetWindowTextW(s->board, name); /* what screen readers say */
    redraw(s, old);
    redraw(s, key);
    say(s);
}

static void finish(pick_state *s) {
    if (!usable(s, s->picked)) {
        MessageBeep(MB_ICONWARNING);
        return;
    }
    s->hid = kc_board_keys(NULL)[s->picked].hid;
    s->ok = true;
    EndDialog(s->dlg, 1);
}

static void draw_key(const pick_state *s, HDC dc, int i) {
    const kc_gui_theme_t *t = &s->app->theme;
    const kc_board_key *k = &kc_board_keys(NULL)[i];
    RECT r = key_rect(s, i);
    bool on = i == s->picked, can = usable(s, i), focus = GetFocus() == s->board;
    COLORREF fill = k->cap && k->hid != 44U ? t->bg_card_alt : t->bg_btn, edge = t->border_ctrl, ink = t->text_primary;
    if (!can) {
        fill = t->bg_card;
        edge = t->border_card;
        ink = t->text_disabled;
    } else if (on) {
        fill = focus ? t->accent : t->accent_soft;
        edge = t->accent;
        ink = focus ? t->text_on_accent : t->text_primary;
    } else if (i == s->down && i == s->hover) {
        fill = t->bg_btn_press;
        edge = t->accent;
    } else if (i == s->hover) {
        fill = t->bg_btn_hover;
        edge = t->accent;
    }
    kc_pop_fill_round(dc, &r, kc_scale(s->app, 5), t->bg_card, fill, edge);

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, ink);
    UINT how = DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP;
    if (k->cap) {
        HFONT font = kc_pop_font(s->app->dpi, wcslen(k->cap) > 1U ? KC_FONT_SMALL : KC_FONT_UI);
        HGDIOBJ old = SelectObject(dc, font);
        DrawTextW(dc, k->cap, -1, &r, how | DT_CENTER | DT_VCENTER);
        SelectObject(dc, old);
        return;
    }
    /* The standard character, and what this keyboard layout types when that is another one. */
    wchar_t own = kc_key_char(k->hid), name[2] = {k->hid == 100U ? 0 : (wchar_t)kc_m7_hid_name(k->hid)[0], 0};
    if (!name[0]) name[0] = own ? own : L'<';
    if (!own || own == name[0]) {
        HGDIOBJ old = SelectObject(dc, kc_pop_font(s->app->dpi, KC_FONT_UI));
        DrawTextW(dc, name, 1, &r, how | DT_CENTER | DT_VCENTER);
        SelectObject(dc, old);
        return;
    }
    HGDIOBJ old = SelectObject(dc, kc_pop_font(s->app->dpi, KC_FONT_SMALL));
    InflateRect(&r, -kc_scale(s->app, 6), -kc_scale(s->app, 3));
    DrawTextW(dc, name, 1, &r, how | DT_LEFT | DT_TOP);
    if (!on && can) SetTextColor(dc, t->accent);
    DrawTextW(dc, &own, 1, &r, how | DT_RIGHT | DT_BOTTOM);
    SelectObject(dc, old);
}

static void paint(const pick_state *s, HDC target, const RECT *dirty) {
    int w = dirty->right - dirty->left, h = dirty->bottom - dirty->top;
    if (w <= 0 || h <= 0) return;
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, w, h);
    if (dc && bitmap) {
        HGDIOBJ old = SelectObject(dc, bitmap);
        SetViewportOrgEx(dc, -dirty->left, -dirty->top, NULL);
        FillRect(dc, dirty, s->app->theme.br_card);
        size_t count;
        kc_board_keys(&count);
        for (int i = 0; i < (int)count; ++i) {
            RECT r = key_rect(s, i), both;
            if (IntersectRect(&both, &r, dirty)) draw_key(s, dc, i);
        }
        SetViewportOrgEx(dc, 0, 0, NULL);
        BitBlt(target, dirty->left, dirty->top, w, h, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
    }
    if (bitmap) DeleteObject(bitmap);
    if (dc) DeleteDC(dc);
}

static void walk(pick_state *s, int dx, int dy) {
    int to = s->picked < 0 ? kc_board_find(4U) : s->picked, from;
    if (s->picked >= 0) {
        do { /* step over keys that cannot be chosen */
            from = to;
            to = kc_board_next(from, dx, dy);
        } while (to != from && !usable(s, to));
        if (!usable(s, to)) return;
    }
    hover(s, -1);
    mark(s, to);
}

static LRESULT CALLBACK board_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    pick_state *s = (pick_state *)data;
    switch (msg) {
    case WM_GETDLGCODE: {
        const MSG *key = (const MSG *)lp;
        if (key && key->message == WM_KEYDOWN && (key->wParam == VK_TAB || key->wParam == VK_ESCAPE)) return 0;
        return DLGC_WANTALLKEYS | DLGC_WANTCHARS;
    }
    case WM_KEYDOWN:
        if (s->closing) return 0;
        if (wp == VK_RETURN) {
            if (!(lp & (1 << 30))) finish(s);
        } else if (wp == VK_LEFT || wp == VK_RIGHT) walk(s, wp == VK_LEFT ? -1 : 1, 0);
        else if (wp == VK_UP || wp == VK_DOWN) walk(s, 0, wp == VK_UP ? -1 : 1);
        else if (wp != VK_SHIFT && wp != VK_CONTROL) {
            int key = kc_board_find(kc_key_of_message(wp, lp));
            if (usable(s, key)) {
                hover(s, -1);
                mark(s, key);
            }
        }
        return 0;
    case WM_KEYUP:
    case WM_CHAR:
        return 0;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT leave = {sizeof(leave), TME_LEAVE, h, 0};
        TrackMouseEvent(&leave);
        if (!s->closing) hover(s, key_at(s, lp));
        return 0;
    }
    case WM_MOUSELEAVE:
        if (!s->closing) hover(s, -1);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (s->closing) return 0;
        SetFocus(h);
        SetCapture(h);
        s->down = key_at(s, lp);
        hover(s, s->down);
        redraw(s, s->down);
        return 0;
    case WM_LBUTTONUP: {
        int key = s->down;
        if (GetCapture() == h) ReleaseCapture();
        s->down = -1;
        redraw(s, key);
        if (key < 0 || key != key_at(s, lp) || s->closing) return 0;
        if (!usable(s, key)) {
            MessageBeep(MB_ICONWARNING);
            return 0;
        }
        /* Show the key for a moment. This also keeps a double click from reaching the window below. */
        mark(s, key);
        s->closing = true;
        SetTimer(h, 1, 160, NULL);
        return 0;
    }
    case WM_CAPTURECHANGED: {
        int key = s->down;
        s->down = -1;
        redraw(s, key);
        return 0;
    }
    case WM_TIMER:
        KillTimer(h, 1);
        finish(s);
        return 0;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        redraw(s, s->picked);
        return 0;
    case BM_CLICK: /* a screen reader presses the button */
        if (!s->closing) finish(s);
        return 0;
    case BM_SETSTATE:
    case BM_SETSTYLE:
        return 0; /* the button must not draw itself */
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        paint(s, dc, &ps.rcPaint);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_PRINTCLIENT: {
        RECT all;
        GetClientRect(h, &all);
        paint(s, (HDC)wp, &all);
        return 0;
    }
    case WM_NCDESTROY:
        RemoveWindowSubclass(h, board_proc, id);
        break;
    default:
        break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

static INT_PTR CALLBACK pick_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    pick_state *s = (pick_state *)GetWindowLongPtrW(dlg, DWLP_USER);
    INT_PTR ret = 0;
    enum { TOP = KC_POP_HEADER + 4, TALL = KC_BOARD_TALL * QUARTER, FOOT = TOP + TALL + 2 * FRAME + 14 };
    if (msg == WM_INITDIALOG) {
        s = (pick_state *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)s);
        s->dlg = dlg;
        kc_dialog_place(s->app, dlg, WIDTH, FOOT + 32 + KC_POP_PAD);
        s->board = kc_dialog_add(s->app, dlg, L"BUTTON", L"", WS_TABSTOP | BS_OWNERDRAW, KC_POP_PAD + FRAME, TOP + FRAME,
                                 WIDTH - 2 * (KC_POP_PAD + FRAME), TALL, BOARD, true);
        SetWindowSubclass(s->board, board_proc, 0x4D4B, (DWORD_PTR)s);
        HWND name = kc_dialog_add(s->app, dlg, L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS,
                                  KC_POP_PAD + 2, FOOT, 400, 32, NAME, false);
        SendMessageW(name, WM_SETFONT, (WPARAM)kc_pop_font(s->app->dpi, KC_FONT_BOLD), FALSE);
        if (s->flags & KC_PICK_NONE)
            kc_dialog_button(s->app, dlg, L"No key", WIDTH - KC_POP_PAD - 92 - 8 - 92, FOOT, 92, 32, NO_KEY, KC_BTN_SECONDARY);
        kc_dialog_button(s->app, dlg, L"Cancel", WIDTH - KC_POP_PAD - 92, FOOT, 92, 32, IDCANCEL, KC_BTN_SECONDARY);
        mark(s, kc_board_find(s->hid));
        SetFocus(s->board);
        return FALSE;
    }
    if (!s) return FALSE;
    if (kc_dialog_base(s->app, dlg, msg, wp, lp, &ret)) return ret;
    if (msg == WM_PAINT) {
        kc_gui_card_t card = kc_dialog_card(s->app, KC_POP_PAD, TOP, WIDTH - 2 * KC_POP_PAD, TALL + 2 * FRAME, NULL, NULL);
        kc_dialog_paint(s->app, dlg, KC_GLYPH_KEYBOARD, s->subtitle, &card, 1);
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL)) {
        EndDialog(dlg, 0);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == NO_KEY) {
        s->hid = 0;
        s->ok = true;
        EndDialog(dlg, 1);
        return TRUE;
    }
    return FALSE;
}

bool kc_pick_key(kc_gui_app_t *app, const wchar_t *title, const wchar_t *about, unsigned flags, uint8_t *hid) {
    if (!app || !hid || app->modal_depth > 0) return false;
    pick_state s = {.app = app, .flags = flags, .picked = -1, .hover = -1, .down = -1, .hid = *hid};
    swprintf(s.subtitle, 160, L"%ls%lsClick a key, or press it and then Enter.", about ? about : L"", about ? L" " : L"");
    kc_dialog_run(app, title, pick_proc, &s);
    if (s.ok) *hid = s.hid;
    return s.ok;
}

HWND kc_pick_key_button(kc_gui_app_t *app, HWND parent, int id) {
    static const wchar_t text[] = L"Choose on a keyboard";
    HWND b = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 10, 10, parent,
                             (HMENU)(INT_PTR)id, app->hinst, NULL);
    if (!b) return NULL;
    kc_theme_attach_button(b, app, KC_BTN_SECONDARY);
    kc_theme_set_button_glyph(b, KC_GLYPH_KEYBOARD);
    TOOLINFOW tool = {.cbSize = sizeof(tool), .uFlags = TTF_IDISHWND | TTF_SUBCLASS, .hwnd = app->hwnd, .uId = (UINT_PTR)b,
                      .lpszText = (LPWSTR)(UINT_PTR)text};
    if (app->sidebar_tips) SendMessageW(app->sidebar_tips, TTM_ADDTOOLW, 0, (LPARAM)&tool);
    return b;
}

#include "popup_win.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HINSTANCE g_inst;
static const kc_gui_theme_t *g_theme;
static int g_modals;

void kc_pop_init(HINSTANCE hinst, const kc_gui_theme_t *theme) {
    g_inst = hinst;
    g_theme = theme;
}

int kc_pop_modal_count(void) { return g_modals; }

static int px(UINT dpi, int value) { return MulDiv(value, dpi ? (int)dpi : 96, 96); }

/* ============================================================================
 * Fonts and drawing
 * ========================================================================== */

static int CALLBACK found_font(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM out) {
    (void)lf;
    (void)tm;
    (void)type;
    *(bool *)out = true;
    return 0;
}
static const wchar_t *glyph_face(void) {
    static int state;
    if (!state) {
        bool found = false;
        LOGFONTW lf = {0};
        lf.lfCharSet = DEFAULT_CHARSET;
        wcscpy(lf.lfFaceName, L"Segoe Fluent Icons");
        HDC dc = GetDC(NULL);
        if (dc) {
            EnumFontFamiliesExW(dc, &lf, found_font, (LPARAM)&found, 0);
            ReleaseDC(NULL, dc);
        }
        state = found ? 1 : 2;
    }
    return state == 1 ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";
}

HFONT kc_pop_font(UINT dpi, kc_pop_font_t kind) {
    static const struct {
        int size, weight;
    } spec[KC_FONT_COUNT] = {{14, FW_NORMAL},   {12, FW_NORMAL}, {14, FW_SEMIBOLD},
                             {18, FW_SEMIBOLD}, {22, FW_SEMIBOLD}, {14, FW_NORMAL}, {18, FW_NORMAL}};
    static struct {
        UINT dpi;
        HFONT font[KC_FONT_COUNT];
    } cache[4];
    static unsigned next;
    if (kind < 0 || kind >= KC_FONT_COUNT) return NULL;
    if (!dpi) dpi = 96;
    unsigned slot = 0;
    while (slot < ARRAYSIZE(cache) && cache[slot].dpi != dpi) slot++;
    if (slot == ARRAYSIZE(cache)) {
        slot = next++ % ARRAYSIZE(cache);
        for (int i = 0; i < KC_FONT_COUNT; i++)
            if (cache[slot].font[i]) DeleteObject(cache[slot].font[i]);
        memset(&cache[slot], 0, sizeof(cache[slot]));
        cache[slot].dpi = dpi;
    }
    if (!cache[slot].font[kind]) {
        bool glyph = kind == KC_FONT_GLYPH || kind == KC_FONT_GLYPH_LARGE;
        cache[slot].font[kind] =
            CreateFontW(-px(dpi, spec[kind].size), 0, 0, 0, spec[kind].weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, glyph ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, glyph ? glyph_face() : kc_theme_ui_font_name());
    }
    return cache[slot].font[kind];
}

void kc_pop_draw_glyph(HDC dc, const RECT *rc, kc_glyph_t glyph, HFONT font, COLORREF color) {
    if (!dc || !rc || !glyph) return;
    wchar_t text[2] = {(wchar_t)glyph, 0};
    RECT r = *rc;
    HGDIOBJ old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, text, 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
    SelectObject(dc, old);
}

void kc_pop_fill_round(HDC dc, const RECT *rc, int radius, COLORREF outer, COLORREF fill, COLORREF edge) {
    int w = rc->right - rc->left, h = rc->bottom - rc->top;
    if (w <= 0 || h <= 0) return;
    kc_aa2x_t aa;
    bool smooth = kc_theme_aa2x_begin(&aa, dc, w, h, outer);
    HDC out = smooth ? aa.dc : dc;
    int s = smooth ? 2 : 1, ox = smooth ? 0 : rc->left, oy = smooth ? 0 : rc->top;
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, s, edge);
    HGDIOBJ old_brush = SelectObject(out, brush), old_pen = SelectObject(out, pen);
    RoundRect(out, ox + s / 2, oy + s / 2, ox + w * s - s / 2, oy + h * s - s / 2, radius * 2 * s, radius * 2 * s);
    SelectObject(out, old_pen);
    SelectObject(out, old_brush);
    DeleteObject(pen);
    DeleteObject(brush);
    if (smooth) kc_theme_aa2x_end(&aa, dc, rc->left, rc->top);
}

static void tone_colors(kc_pop_tone_t tone, COLORREF *fill, COLORREF *ink) {
    const kc_gui_theme_t *t = g_theme;
    *ink = tone == KC_TONE_WARN ? t->warning : tone >= KC_TONE_ERROR ? t->danger_text : t->accent;
    *fill = t->high_contrast      ? t->bg_canvas
            : tone == KC_TONE_WARN ? kc_theme_blend(t->warning, t->bg_canvas, 18)
            : tone >= KC_TONE_ERROR ? t->danger_bg
                                    : t->accent_soft;
}

/* ============================================================================
 * Dialog frame
 * ========================================================================== */

#define FRAME_DPI   L"kc_pop_dpi"
#define FRAME_CLOSE L"kc_pop_close"
#define FRAME_PLAIN L"kc_pop_plain"

static UINT frame_dpi(HWND hwnd) {
    UINT dpi = (UINT)(uintptr_t)GetPropW(hwnd, FRAME_DPI);
    return dpi ? dpi : GetDpiForWindow(hwnd);
}
static RECT close_rect(HWND hwnd) {
    RECT c;
    GetClientRect(hwnd, &c);
    UINT dpi = frame_dpi(hwnd);
    int size = px(dpi, 32), gap = px(dpi, 10);
    RECT r = {c.right - gap - size, gap, c.right - gap, gap + size};
    return r;
}
static void close_state(HWND hwnd, unsigned state) {
    if ((unsigned)(uintptr_t)GetPropW(hwnd, FRAME_CLOSE) == state) return;
    if (state)
        SetPropW(hwnd, FRAME_CLOSE, (HANDLE)(uintptr_t)state);
    else
        RemovePropW(hwnd, FRAME_CLOSE);
    RECT r = close_rect(hwnd);
    InvalidateRect(hwnd, &r, FALSE);
}

void kc_pop_frame_attach(HWND hwnd, UINT dpi) {
    if (!hwnd || !g_theme) return;
    SetPropW(hwnd, FRAME_DPI, (HANDLE)(uintptr_t)(dpi ? dpi : 96U));
    kc_theme_apply_window_chrome(hwnd, g_theme);
    if (kc_theme_round_popup(hwnd, false, g_theme->border_card))
        RemovePropW(hwnd, FRAME_PLAIN);
    else
        SetPropW(hwnd, FRAME_PLAIN, (HANDLE)(uintptr_t)1U);
    SetWindowPos(hwnd, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

bool kc_pop_is_frame(HWND hwnd) { return hwnd && GetPropW(hwnd, FRAME_DPI) != NULL; }

bool kc_pop_frame_message(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, LRESULT *result) {
    switch (msg) {
        case WM_NCCALCSIZE:
            if (!wparam) return false;
            *result = 0;
            return true;
        case WM_NCACTIVATE:
            /* -1 skips the classic caption repaint over the client-drawn header. */
            *result = DefWindowProcW(hwnd, msg, wparam, -1);
            return true;
        case WM_NCHITTEST: {
            POINT p = {(short)LOWORD(lparam), (short)HIWORD(lparam)};
            ScreenToClient(hwnd, &p);
            RECT close = close_rect(hwnd);
            *result = PtInRect(&close, p)                                ? HTCLOSE
                      : p.y >= 0 && p.y < px(frame_dpi(hwnd), KC_POP_HEADER) ? HTCAPTION
                                                                             : HTCLIENT;
            return true;
        }
        case WM_NCMOUSEMOVE: {
            unsigned was = (unsigned)(uintptr_t)GetPropW(hwnd, FRAME_CLOSE);
            close_state(hwnd, wparam == HTCLOSE ? (was | 1U) : 0U);
            TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE | TME_NONCLIENT, hwnd, 0};
            TrackMouseEvent(&track);
            return false;
        }
        case WM_NCMOUSELEAVE:
            close_state(hwnd, 0);
            return false;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (wparam == HTCLOSE) {
                close_state(hwnd, 3U);
                *result = 0;
                return true;
            }
            *result = 0;
            return msg == WM_NCLBUTTONDBLCLK;
        case WM_NCLBUTTONUP:
            if (wparam != HTCLOSE) return false;
            if ((uintptr_t)GetPropW(hwnd, FRAME_CLOSE) & 2U) PostMessageW(hwnd, WM_CLOSE, 0, 0);
            close_state(hwnd, 1U);
            *result = 0;
            return true;
        case WM_NCRBUTTONDOWN:
        case WM_NCRBUTTONUP:
            *result = 0;
            return true;
        case WM_SETTEXT: {
            RECT head;
            GetClientRect(hwnd, &head);
            head.bottom = px(frame_dpi(hwnd), KC_POP_HEADER);
            *result = DefWindowProcW(hwnd, msg, wparam, lparam);
            InvalidateRect(hwnd, &head, FALSE);
            return true;
        }
        case WM_ERASEBKGND:
            *result = 1;
            return true;
        case WM_NCDESTROY:
            RemovePropW(hwnd, FRAME_DPI);
            RemovePropW(hwnd, FRAME_CLOSE);
            RemovePropW(hwnd, FRAME_PLAIN);
            return false;
        default:
            return false;
    }
}

static void paint_close(HWND hwnd, HDC dc) {
    const kc_gui_theme_t *t = g_theme;
    unsigned state = (unsigned)(uintptr_t)GetPropW(hwnd, FRAME_CLOSE);
    RECT r = close_rect(hwnd);
    if (state) {
        COLORREF fill = (state & 2U) ? t->bg_btn_press : t->bg_card_alt;
        kc_pop_fill_round(dc, &r, px(frame_dpi(hwnd), 7), t->bg_canvas, fill, t->high_contrast ? t->border_focus : fill);
    }
    int size = px(frame_dpi(hwnd), 10), cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    COLORREF back = state ? ((state & 2U) ? t->bg_btn_press : t->bg_card_alt) : t->bg_canvas;
    kc_aa2x_t aa;
    if (!kc_theme_aa2x_begin(&aa, dc, size + 4, size + 4, back)) return;
    HPEN pen = CreatePen(PS_SOLID, px(frame_dpi(hwnd), 2), state ? t->text_primary : t->text_secondary);
    HGDIOBJ old = SelectObject(aa.dc, pen);
    int lo = 4, hi = size * 2 + 4;
    MoveToEx(aa.dc, lo, lo, NULL);
    LineTo(aa.dc, hi, hi);
    MoveToEx(aa.dc, hi, lo, NULL);
    LineTo(aa.dc, lo, hi);
    SelectObject(aa.dc, old);
    DeleteObject(pen);
    kc_theme_aa2x_end(&aa, dc, cx - size / 2 - 2, cy - size / 2 - 2);
}
static void paint_plain_border(HWND hwnd, HDC dc) {
    if (!GetPropW(hwnd, FRAME_PLAIN)) return;
    RECT c;
    GetClientRect(hwnd, &c);
    HBRUSH edge = CreateSolidBrush(g_theme->border_ctrl);
    FrameRect(dc, &c, edge);
    DeleteObject(edge);
}

void kc_pop_frame_paint(HWND hwnd, HDC dc, kc_glyph_t glyph, const wchar_t *subtitle) {
    const kc_gui_theme_t *t = g_theme;
    if (!t) return;
    UINT dpi = frame_dpi(hwnd);
    RECT c;
    GetClientRect(hwnd, &c);
    FillRect(dc, &c, t->br_canvas);
    int size = px(dpi, 36), left = px(dpi, KC_POP_PAD), top = px(dpi, 16);
    RECT chip = {left, top, left + size, top + size};
    if (glyph) {
        kc_pop_fill_round(dc, &chip, px(dpi, 10), t->bg_canvas, t->accent_soft,
                          t->high_contrast ? t->accent : t->accent_soft);
        kc_pop_draw_glyph(dc, &chip, glyph, kc_pop_font(dpi, KC_FONT_GLYPH_LARGE), t->accent);
        left = chip.right + px(dpi, 12);
    }
    wchar_t title[128] = L"";
    GetWindowTextW(hwnd, title, ARRAYSIZE(title));
    bool sub = subtitle && subtitle[0];
    int right = close_rect(hwnd).left - px(dpi, 8);
    RECT head = {left, sub ? px(dpi, 13) : chip.top, right, sub ? px(dpi, 35) : chip.bottom};
    HGDIOBJ old = SelectObject(dc, kc_pop_font(dpi, KC_FONT_HEADING));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, t->text_primary);
    DrawTextW(dc, title, -1, &head, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    if (sub) {
        RECT line = {left, px(dpi, 35), right, px(dpi, 54)};
        SelectObject(dc, kc_pop_font(dpi, KC_FONT_SMALL));
        SetTextColor(dc, t->text_muted);
        DrawTextW(dc, subtitle, -1, &line, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    SelectObject(dc, old);
    paint_close(hwnd, dc);
    paint_plain_border(hwnd, dc);
}

void kc_pop_center(HWND hwnd, HWND owner, int width, int height) {
    RECT base;
    HMONITOR monitor;
    if (owner && IsWindowVisible(owner) && !IsIconic(owner)) {
        GetWindowRect(owner, &base);
        monitor = MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST);
    } else {
        POINT p = {0, 0};
        GetCursorPos(&p);
        monitor = MonitorFromPoint(p, MONITOR_DEFAULTTOPRIMARY);
        SetRectEmpty(&base);
    }
    MONITORINFO info = {0};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) return;
    RECT work = info.rcWork;
    if (IsRectEmpty(&base)) base = work;
    int x = (base.left + base.right - width) / 2, y = (base.top + base.bottom - height) / 2;
    if (x + width > work.right) x = work.right - width;
    if (y + height > work.bottom) y = work.bottom - height;
    if (x < work.left) x = work.left;
    if (y < work.top) y = work.top;
    SetWindowPos(hwnd, NULL, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

INT_PTR kc_pop_dialog(HWND owner, const wchar_t *title, DLGPROC proc, LPARAM param) {
    /* DLGTEMPLATE, no menu, default class, then the title. */
    struct {
        DLGTEMPLATE head;
        WORD menu, cls;
        wchar_t title[96];
    } box;
    memset(&box, 0, sizeof(box));
    box.head.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN | DS_SETFOREGROUND;
    box.head.cx = box.head.cy = 10;
    if (title) wcsncpy(box.title, title, ARRAYSIZE(box.title) - 1);
    HWND root = owner ? GetAncestor(owner, GA_ROOT) : NULL;
    g_modals++;
    INT_PTR out = DialogBoxIndirectParamW(g_inst, &box.head, root, proc, param);
    g_modals--;
    return out;
}

bool kc_pop_dialog_frame(HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam, INT_PTR *ret) {
    LRESULT out = 0;
    if (!kc_pop_frame_message(dlg, msg, wparam, lparam, &out)) return false;
    SetWindowLongPtrW(dlg, DWLP_MSGRESULT, out);
    *ret = TRUE;
    return true;
}

/* ============================================================================
 * Message boxes
 * ========================================================================== */

#define BUTTON_STATE L"kc_pop_btn"
enum { BUTTON_HOVER = 0x100, MAX_BUTTONS = 3, TEXT_ID = 100 };

typedef struct {
    int id;
    const wchar_t *text;
    kc_btn_role_t role;
} box_button;

typedef struct {
    const wchar_t *text, *title;
    kc_pop_tone_t tone;
    kc_glyph_t glyph;
    box_button button[MAX_BUTTONS];
    int count, preset, cancel;
    bool topmost, scroll;
    UINT dpi;
    int title_h, text_w, text_h;
    HWND label, control[MAX_BUTTONS];
} box_state;

static WNDPROC g_button_proc;

static LRESULT CALLBACK box_button_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    uintptr_t state = (uintptr_t)GetPropW(hwnd, BUTTON_STATE);
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE:
            if (!(state & BUTTON_HOVER)) {
                SetPropW(hwnd, BUTTON_STATE, (HANDLE)(state | BUTTON_HOVER));
                TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&track);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case WM_MOUSELEAVE:
            SetPropW(hwnd, BUTTON_STATE, (HANDLE)(state & ~(uintptr_t)BUTTON_HOVER));
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case BM_SETSTYLE:
            /* The dialog manager would replace BS_OWNERDRAW with a native default button. */
            return 0;
        case WM_GETDLGCODE:
            return DLGC_BUTTON | (GetFocus() == hwnd ? DLGC_DEFPUSHBUTTON : DLGC_UNDEFPUSHBUTTON);
        case WM_KEYDOWN:
            if (wparam == L'C' && GetKeyState(VK_CONTROL) < 0) {
                SendMessageW(GetParent(hwnd), WM_COPY, 0, 0);
                return 0;
            }
            break;
        case WM_NCDESTROY:
            RemovePropW(hwnd, BUTTON_STATE);
            break;
        default:
            break;
    }
    return CallWindowProcW(g_button_proc, hwnd, msg, wparam, lparam);
}

static int text_width(HDC dc, HFONT font, const wchar_t *text) {
    RECT r = {0, 0, 0, 0};
    HGDIOBJ old = SelectObject(dc, font);
    DrawTextW(dc, text, -1, &r, DT_CALCRECT | DT_NOPREFIX | DT_EXPANDTABS);
    SelectObject(dc, old);
    return r.right;
}
static int text_height(HDC dc, HFONT font, const wchar_t *text, int width) {
    RECT r = {0, 0, width, 0};
    HGDIOBJ old = SelectObject(dc, font);
    DrawTextW(dc, text, -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EXPANDTABS | DT_EDITCONTROL);
    SelectObject(dc, old);
    return r.bottom;
}

static void box_layout(HWND dlg, box_state *b) {
    UINT dpi = b->dpi;
    HWND owner = GetWindow(dlg, GW_OWNER);
    HDC dc = GetDC(dlg);
    if (!dc) return;
    HFONT ui = kc_pop_font(dpi, KC_FONT_UI), heading = kc_pop_font(dpi, KC_FONT_HEADING);
    int pad = px(dpi, 24), chip = px(dpi, 40), column = pad + chip + px(dpi, 16);
    int widest = text_width(dc, ui, b->text) + px(dpi, 4);
    int limit = px(dpi, widest > px(dpi, 900) ? 460 : 400);
    b->text_w = widest < px(dpi, 280) ? px(dpi, 280) : widest > limit ? limit : widest;
    b->title_h = text_height(dc, heading, b->title, b->text_w - px(dpi, 24));
    b->text_h = text_height(dc, ui, b->text, b->text_w) + px(dpi, 2);
    int widths[MAX_BUTTONS] = {0}, row = 0;
    for (int i = 0; i < b->count; i++) {
        widths[i] = text_width(dc, kc_pop_font(dpi, KC_FONT_BOLD), b->button[i].text) + px(dpi, 32);
        if (widths[i] < px(dpi, 96)) widths[i] = px(dpi, 96);
        row += widths[i] + (i ? px(dpi, 8) : 0);
    }
    ReleaseDC(dlg, dc);

    MONITORINFO info = {0};
    info.cbSize = sizeof(info);
    int tallest = px(dpi, 460);
    if (GetMonitorInfoW(MonitorFromWindow(owner ? owner : dlg, MONITOR_DEFAULTTONEAREST), &info)) {
        int room = (info.rcWork.bottom - info.rcWork.top) * 6 / 10;
        if (room < tallest) tallest = room;
    }
    b->scroll = b->text_h > tallest;
    if (b->scroll) {
        b->text_h = tallest;
        b->text_w = widest + px(dpi, 24) > px(dpi, 620) ? px(dpi, 620) : widest + px(dpi, 24);
    }
    int width = column + b->text_w + pad;
    if (width < row + 2 * pad) width = row + 2 * pad;
    int text_top = pad + b->title_h + px(dpi, 8);
    int body = text_top + b->text_h;
    if (body < pad + chip) body = pad + chip;
    int button_h = px(dpi, 34), button_top = body + px(dpi, 22);
    int height = button_top + button_h + px(dpi, 20);

    if (!b->label) {
        DWORD style = WS_CHILD | WS_VISIBLE;
        b->label = b->scroll ? CreateWindowExW(0, L"EDIT", b->text, style | WS_VSCROLL | WS_TABSTOP | ES_MULTILINE | ES_READONLY,
                                               0, 0, 0, 0, dlg, (HMENU)(INT_PTR)TEXT_ID, g_inst, NULL)
                             : CreateWindowExW(0, L"STATIC", b->text, style | SS_LEFT | SS_NOPREFIX | SS_EDITCONTROL, 0, 0,
                                               0, 0, dlg, (HMENU)(INT_PTR)TEXT_ID, g_inst, NULL);
        if (b->scroll) kc_theme_apply_native_scrollbars(b->label, g_theme->dark, false);
    }
    SendMessageW(b->label, WM_SETFONT, (WPARAM)ui, TRUE);
    MoveWindow(b->label, column, text_top, b->text_w, b->text_h, TRUE);
    int x = width - px(dpi, 20) - row;
    for (int i = 0; i < b->count; i++) {
        MoveWindow(b->control[i], x, button_top, widths[i], button_h, TRUE);
        x += widths[i] + px(dpi, 8);
    }
    kc_pop_center(dlg, owner, width, height);
}

static void box_paint(HWND dlg, const box_state *b) {
    PAINTSTRUCT ps;
    HDC target = BeginPaint(dlg, &ps);
    RECT c;
    GetClientRect(dlg, &c);
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, c.right, c.bottom);
    if (dc && bitmap) {
        HGDIOBJ old = SelectObject(dc, bitmap);
        const kc_gui_theme_t *t = g_theme;
        FillRect(dc, &c, t->br_canvas);
        int pad = px(b->dpi, 24), size = px(b->dpi, 40);
        RECT chip = {pad, pad, pad + size, pad + size};
        COLORREF fill, ink;
        tone_colors(b->tone, &fill, &ink);
        kc_pop_fill_round(dc, &chip, px(b->dpi, 11), t->bg_canvas, fill, t->high_contrast ? ink : fill);
        kc_pop_draw_glyph(dc, &chip, b->glyph, kc_pop_font(b->dpi, KC_FONT_GLYPH_LARGE), ink);
        RECT title = {chip.right + px(b->dpi, 16), pad - px(b->dpi, 1), 0, 0};
        title.right = title.left + b->text_w - px(b->dpi, 24);
        title.bottom = title.top + b->title_h;
        HGDIOBJ font = SelectObject(dc, kc_pop_font(b->dpi, KC_FONT_HEADING));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, t->text_primary);
        DrawTextW(dc, b->title, -1, &title, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
        SelectObject(dc, font);
        paint_close(dlg, dc);
        paint_plain_border(dlg, dc);
        BitBlt(target, 0, 0, c.right, c.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
    }
    if (bitmap) DeleteObject(bitmap);
    if (dc) DeleteDC(dc);
    EndPaint(dlg, &ps);
}

static void box_copy(HWND dlg, const box_state *b) {
    size_t count = wcslen(b->title) + wcslen(b->text) + 5;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, count * sizeof(wchar_t));
    wchar_t *text = mem ? GlobalLock(mem) : NULL;
    if (!text) {
        if (mem) GlobalFree(mem);
        return;
    }
    swprintf(text, count, L"%ls\r\n\r\n%ls", b->title, b->text);
    GlobalUnlock(mem);
    if (OpenClipboard(dlg)) {
        EmptyClipboard();
        if (SetClipboardData(CF_UNICODETEXT, mem)) mem = NULL;
        CloseClipboard();
    }
    if (mem) GlobalFree(mem);
}

static INT_PTR CALLBACK box_proc(HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam) {
    box_state *b = (box_state *)GetWindowLongPtrW(dlg, DWLP_USER);
    INT_PTR ret = 0;
    if (msg != WM_INITDIALOG && kc_pop_dialog_frame(dlg, msg, wparam, lparam, &ret)) return ret;
    switch (msg) {
        case WM_INITDIALOG: {
            b = (box_state *)lparam;
            SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)b);
            HWND owner = GetWindow(dlg, GW_OWNER);
            b->dpi = GetDpiForWindow(owner && IsWindowVisible(owner) ? owner : dlg);
            kc_pop_frame_attach(dlg, b->dpi);
            for (int i = 0; i < b->count; i++) {
                HWND h = CreateWindowExW(0, L"BUTTON", b->button[i].text,
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, dlg,
                                         (HMENU)(INT_PTR)b->button[i].id, g_inst, NULL);
                if (!h) continue;
                SetPropW(h, BUTTON_STATE, (HANDLE)((uintptr_t)b->button[i].role + 1U));
                g_button_proc = (WNDPROC)SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)box_button_proc);
                b->control[i] = h;
            }
            box_layout(dlg, b);
            if (b->topmost) SetWindowPos(dlg, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            SetFocus(b->control[b->preset]);
            return FALSE;
        }
        case WM_DPICHANGED:
            if (!b || b->scroll) break;
            b->dpi = HIWORD(wparam);
            kc_pop_frame_attach(dlg, b->dpi);
            box_layout(dlg, b);
            InvalidateRect(dlg, NULL, TRUE);
            return TRUE;
        case WM_PAINT:
            if (!b) break;
            box_paint(dlg, b);
            return TRUE;
        case WM_CTLCOLORSTATIC:
            SetTextColor((HDC)wparam, g_theme->text_secondary);
            SetBkColor((HDC)wparam, g_theme->bg_canvas);
            return (INT_PTR)g_theme->br_canvas;
        case WM_DRAWITEM: {
            const DRAWITEMSTRUCT *d = (const DRAWITEMSTRUCT *)lparam;
            if (!b || d->CtlType != ODT_BUTTON) break;
            uintptr_t state = (uintptr_t)GetPropW(d->hwndItem, BUTTON_STATE);
            wchar_t text[96] = L"";
            GetWindowTextW(d->hwndItem, text, ARRAYSIZE(text));
            kc_btn_paint_t paint = {0};
            paint.role = (kc_btn_role_t)((state & 0xFFU) - 1U);
            paint.hover = (state & BUTTON_HOVER) != 0;
            paint.pressed = (d->itemState & ODS_SELECTED) != 0;
            paint.focused = (d->itemState & ODS_FOCUS) != 0;
            paint.focus_rect = (d->itemState & ODS_NOFOCUSRECT) == 0;
            paint.outer = g_theme->bg_canvas;
            paint.dpi = b->dpi;
            paint.font = kc_pop_font(b->dpi, paint.role == KC_BTN_PRIMARY ? KC_FONT_BOLD : KC_FONT_UI);
            paint.text = text;
            kc_theme_paint_button(g_theme, d->hDC, &d->rcItem, &paint);
            return TRUE;
        }
        case WM_COPY:
            if (b) box_copy(dlg, b);
            return TRUE;
        case WM_CLOSE:
            if (b) EndDialog(dlg, b->cancel);
            return TRUE;
        case WM_COMMAND:
            if (!b || HIWORD(wparam) != BN_CLICKED) break;
            if (LOWORD(wparam) == IDCANCEL) {
                EndDialog(dlg, b->cancel);
                return TRUE;
            }
            for (int i = 0; i < b->count; i++)
                if (b->button[i].id == LOWORD(wparam)) {
                    EndDialog(dlg, b->button[i].id);
                    return TRUE;
                }
            break;
        default:
            break;
    }
    return FALSE;
}

static int box_run(HWND owner, box_state *b, UINT beep) {
    MessageBeep(beep);
    int out = (int)kc_pop_dialog(owner, b->title, box_proc, (LPARAM)b);
    return out > 0 ? out : b->cancel;
}
static void box_tone(box_state *b, kc_pop_tone_t tone) {
    static const kc_glyph_t glyph[] = {KC_GLYPH_INFO, KC_GLYPH_HELP, KC_GLYPH_WARNING, KC_GLYPH_ERROR,
                                       KC_GLYPH_WARNING};
    b->tone = tone;
    b->glyph = glyph[tone];
}
static void box_add(box_state *b, int id, const wchar_t *text, kc_btn_role_t role) {
    if (b->count < MAX_BUTTONS) b->button[b->count++] = (box_button){id, text, role};
}

int kc_pop_message(HWND owner, const wchar_t *text, const wchar_t *title, UINT flags) {
    if (!g_theme || !g_theme->br_canvas) return MessageBoxW(owner, text, title, flags);
    box_state b;
    memset(&b, 0, sizeof(b));
    b.text = text ? text : L"";
    b.title = title && title[0] ? title : L"Keychron Mouse Suite";
    UINT icon = flags & MB_ICONMASK, type = flags & MB_TYPEMASK;
    box_tone(&b, icon == MB_ICONERROR      ? KC_TONE_ERROR
                 : icon == MB_ICONWARNING  ? KC_TONE_WARN
                 : icon == MB_ICONQUESTION ? KC_TONE_ASK
                                           : KC_TONE_INFO);
    if (type == MB_YESNO || type == MB_YESNOCANCEL) {
        box_add(&b, IDYES, L"Yes", KC_BTN_PRIMARY);
        box_add(&b, IDNO, L"No", KC_BTN_SECONDARY);
        b.cancel = IDNO;
    } else if (type == MB_RETRYCANCEL) {
        box_add(&b, IDRETRY, L"Try again", KC_BTN_PRIMARY);
    } else {
        box_add(&b, IDOK, L"OK", KC_BTN_PRIMARY);
        b.cancel = IDOK;
    }
    if (type == MB_YESNOCANCEL || type == MB_OKCANCEL || type == MB_RETRYCANCEL) {
        box_add(&b, IDCANCEL, L"Cancel", KC_BTN_SECONDARY);
        b.cancel = IDCANCEL;
    }
    UINT preset = (flags & MB_DEFMASK) >> 8;
    b.preset = preset < (UINT)b.count ? (int)preset : 0;
    b.topmost = (flags & (MB_TOPMOST | MB_SYSTEMMODAL)) != 0;
    return box_run(owner, &b, icon);
}

bool kc_pop_confirm(HWND owner, kc_pop_tone_t tone, const wchar_t *title, const wchar_t *text, const wchar_t *yes,
                    const wchar_t *no) {
    if (!g_theme || !g_theme->br_canvas)
        return MessageBoxW(owner, text, title, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
    box_state b;
    memset(&b, 0, sizeof(b));
    b.text = text;
    b.title = title;
    box_tone(&b, tone);
    box_add(&b, IDYES, yes, tone >= KC_TONE_ERROR ? KC_BTN_DANGER : KC_BTN_PRIMARY);
    box_add(&b, IDNO, no ? no : L"Cancel", KC_BTN_SECONDARY);
    b.cancel = IDNO;
    b.preset = tone >= KC_TONE_WARN ? 1 : 0;
    UINT beep = tone >= KC_TONE_WARN ? MB_ICONWARNING : MB_ICONQUESTION;
    return box_run(owner, &b, beep) == IDYES;
}

int kc_pop_choose(HWND owner, kc_pop_tone_t tone, const wchar_t *title, const wchar_t *text, const wchar_t *first,
                  const wchar_t *second, const wchar_t *stay) {
    int pick;
    if (!g_theme || !g_theme->br_canvas) {
        pick = MessageBoxW(owner, text, title, MB_YESNOCANCEL | MB_ICONWARNING);
    } else {
        box_state b;
        memset(&b, 0, sizeof(b));
        b.text = text;
        b.title = title;
        box_tone(&b, tone);
        box_add(&b, IDYES, first, KC_BTN_PRIMARY);
        box_add(&b, IDNO, second, tone >= KC_TONE_ERROR ? KC_BTN_DANGER : KC_BTN_SECONDARY);
        box_add(&b, IDCANCEL, stay, KC_BTN_SECONDARY);
        b.cancel = IDCANCEL;
        pick = box_run(owner, &b, MB_ICONWARNING);
    }
    return pick == IDYES ? 1 : pick == IDNO ? 2 : 0;
}

/* ============================================================================
 * Menus
 * ========================================================================== */

#define MENU_PROC L"kc_menu_proc"
#define MENU_SIGN 0xAA0DF00DUL

enum { ITEM_SECTION = 0x100, ITEM_LINE = 0x200, ITEM_SUB = 0x400, ITEM_FIRST = 0x800, ITEM_LAST = 0x1000 };

/* The leading three fields are MSAAMENUINFO, so screen readers can still name owner-drawn items. */
typedef struct {
    DWORD signature, length;
    wchar_t *name;
    wchar_t text[128], hint[48];
    wchar_t mnemonic;
    kc_glyph_t glyph;
    unsigned flags;
    int gutter;
} menu_item;

static struct {
    menu_item *items;
    int count, used;
    UINT dpi;
    bool plain;
} g_menu;

void kc_menu_item(HMENU menu, UINT id, const wchar_t *text, kc_glyph_t glyph, unsigned flags) {
    MENUITEMINFOW info = {0};
    info.cbSize = sizeof(info);
    info.fMask = MIIM_ID | MIIM_STRING | MIIM_FTYPE | MIIM_STATE | MIIM_DATA;
    info.fType = (flags & KC_MENU_RADIO) ? MFT_STRING | MFT_RADIOCHECK : MFT_STRING;
    info.fState = ((flags & KC_MENU_CHECKED) ? MFS_CHECKED : 0U) | ((flags & (KC_MENU_GRAYED | KC_MENU_INFO)) ? MFS_GRAYED : 0U);
    info.wID = id;
    info.dwItemData = (ULONG_PTR)glyph | ((ULONG_PTR)flags << 16);
    info.dwTypeData = (wchar_t *)(uintptr_t)text;
    InsertMenuItemW(menu, (UINT)-1, TRUE, &info);
}
void kc_menu_section(HMENU menu, const wchar_t *text) {
    kc_menu_item(menu, 0, text, KC_GLYPH_NONE, KC_MENU_GRAYED | ITEM_SECTION);
}
void kc_menu_line(HMENU menu) { AppendMenuW(menu, MF_SEPARATOR, 0, NULL); }
HMENU kc_menu_sub(HMENU menu, const wchar_t *text, kc_glyph_t glyph) {
    HMENU sub = CreatePopupMenu();
    if (!sub) return NULL;
    MENUITEMINFOW info = {0};
    info.cbSize = sizeof(info);
    info.fMask = MIIM_STRING | MIIM_SUBMENU | MIIM_DATA;
    info.hSubMenu = sub;
    info.dwItemData = (ULONG_PTR)glyph;
    info.dwTypeData = (wchar_t *)(uintptr_t)text;
    if (!InsertMenuItemW(menu, (UINT)-1, TRUE, &info)) {
        DestroyMenu(sub);
        return NULL;
    }
    return sub;
}

static int menu_total(HMENU menu) {
    int n = GetMenuItemCount(menu), total = n > 0 ? n : 0;
    for (int i = 0; i < n; i++) {
        HMENU sub = GetSubMenu(menu, i);
        if (sub) total += menu_total(sub);
    }
    return total;
}

/* Replace every string item with an owner-drawn one described by a menu_item. */
static void menu_prepare(HMENU menu) {
    int n = GetMenuItemCount(menu), first = g_menu.used;
    bool gutter = false;
    for (int i = 0; i < n && g_menu.used < g_menu.count; i++) {
        menu_item *m = &g_menu.items[g_menu.used++];
        MENUITEMINFOW info = {0};
        wchar_t raw[180] = L"";
        info.cbSize = sizeof(info);
        info.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_SUBMENU | MIIM_DATA | MIIM_STRING;
        info.dwTypeData = raw;
        info.cch = ARRAYSIZE(raw);
        if (!GetMenuItemInfoW(menu, (UINT)i, TRUE, &info)) continue;
        m->glyph = (kc_glyph_t)(info.dwItemData & 0xFFFFU);
        m->flags = (unsigned)(info.dwItemData >> 16) & (KC_MENU_DANGER | KC_MENU_INFO | ITEM_SECTION);
        if (info.fType & MFT_RADIOCHECK) m->flags |= KC_MENU_RADIO;
        if (info.fType & MFT_SEPARATOR) m->flags |= ITEM_LINE;
        if (info.hSubMenu) m->flags |= ITEM_SUB;
        if (i == 0) m->flags |= ITEM_FIRST;
        if (i == n - 1) m->flags |= ITEM_LAST;
        if (m->glyph || (info.fState & MFS_CHECKED) || (info.fType & MFT_RADIOCHECK)) gutter = true;
        wchar_t *tab = wcschr(raw, L'\t');
        if (tab) {
            *tab = 0;
            /* Hints are drawn literally, so "&&" from an escaped name becomes "&" again. */
            size_t used = 0;
            for (const wchar_t *p = tab + 1; *p && used < ARRAYSIZE(m->hint) - 1; p++) {
                if (p[0] == L'&' && p[1] == L'&') p++;
                m->hint[used++] = *p;
            }
        }
        wcsncpy(m->text, raw, ARRAYSIZE(m->text) - 1);
        for (const wchar_t *p = m->text; *p; p++) {
            if (*p != L'&') continue;
            if (p[1] == L'&') {
                p++;
                continue;
            }
            m->mnemonic = (wchar_t)(uintptr_t)CharUpperW((LPWSTR)(uintptr_t)p[1]);
            break;
        }
        m->signature = MENU_SIGN;
        m->name = m->text;
        m->length = (DWORD)wcslen(m->text);
        info.fMask = MIIM_FTYPE | MIIM_DATA;
        info.fType = (info.fType & (MFT_SEPARATOR | MFT_RADIOCHECK)) | MFT_OWNERDRAW;
        info.dwItemData = (ULONG_PTR)m;
        SetMenuItemInfoW(menu, (UINT)i, TRUE, &info);
        if (m->flags & ITEM_SUB) menu_prepare(GetSubMenu(menu, i));
    }
    /* Submenus claim slots between siblings, so walk by menu data instead of by range. */
    for (int i = 0; gutter && i < n; i++) {
        MENUITEMINFOW info = {0};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_DATA;
        if (GetMenuItemInfoW(menu, (UINT)i, TRUE, &info) && info.dwItemData >= (ULONG_PTR)&g_menu.items[first])
            ((menu_item *)info.dwItemData)->gutter = 28;
    }
}

static void menu_ring(HWND hwnd, HDC dc) {
    RECT w, c;
    GetWindowRect(hwnd, &w);
    GetClientRect(hwnd, &c);
    MapWindowPoints(hwnd, NULL, (POINT *)&c, 2);
    OffsetRect(&c, -w.left, -w.top);
    OffsetRect(&w, -w.left, -w.top);
    int saved = SaveDC(dc);
    ExcludeClipRect(dc, c.left, c.top, c.right, c.bottom);
    FillRect(dc, &w, g_theme->br_card);
    if (g_menu.plain) {
        HBRUSH edge = CreateSolidBrush(g_theme->border_ctrl);
        FrameRect(dc, &w, edge);
        DeleteObject(edge);
    }
    RestoreDC(dc, saved);
}
static LRESULT CALLBACK menu_window(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    WNDPROC next = (WNDPROC)(LONG_PTR)GetPropW(hwnd, MENU_PROC);
    if (!next) return DefWindowProcW(hwnd, msg, wparam, lparam);
    if (msg == WM_NCPAINT) {
        HDC dc = GetWindowDC(hwnd);
        if (dc) {
            menu_ring(hwnd, dc);
            ReleaseDC(hwnd, dc);
        }
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        RemovePropW(hwnd, MENU_PROC);
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)next);
    }
    LRESULT out = CallWindowProcW(next, hwnd, msg, wparam, lparam);
    if (msg == WM_PRINT && (lparam & PRF_NONCLIENT)) menu_ring(hwnd, (HDC)wparam);
    if (msg == WM_CREATE || msg == WM_SHOWWINDOW)
        g_menu.plain = !kc_theme_round_popup(hwnd, false, g_theme->border_ctrl);
    return out;
}
static LRESULT CALLBACK menu_hook(int code, WPARAM wparam, LPARAM lparam) {
    if (code == HCBT_CREATEWND) {
        HWND hwnd = (HWND)wparam;
        wchar_t cls[16] = L"";
        if (GetClassNameW(hwnd, cls, ARRAYSIZE(cls)) && !wcscmp(cls, L"#32768") && !GetPropW(hwnd, MENU_PROC)) {
            LONG_PTR next = GetWindowLongPtrW(hwnd, GWLP_WNDPROC);
            if (next && SetPropW(hwnd, MENU_PROC, (HANDLE)next))
                SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)menu_window);
        }
    }
    return CallNextHookEx(NULL, code, wparam, lparam);
}

static UINT point_dpi(HWND owner, POINT p) {
    typedef HRESULT(WINAPI * dpi_fn)(HMONITOR, int, UINT *, UINT *);
    static dpi_fn get_dpi;
    static bool tried;
    if (!tried) {
        tried = true;
        HMODULE lib = LoadLibraryExW(L"shcore.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        FARPROC found = lib ? GetProcAddress(lib, "GetDpiForMonitor") : NULL;
        if (found) memcpy(&get_dpi, &found, sizeof(get_dpi));
    }
    UINT x = 0, y = 0;
    if (get_dpi && SUCCEEDED(get_dpi(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), 0, &x, &y)) && x) return x;
    return owner ? GetDpiForWindow(owner) : 96U;
}

UINT kc_menu_run(HWND owner, HMENU menu, UINT flags, int x, int y, const RECT *avoid) {
    if (!menu) return 0;
    UINT id = 0;
    TPMPARAMS params = {0};
    params.cbSize = sizeof(params);
    if (avoid) params.rcExclude = *avoid;
    int total = menu_total(menu);
    if (!g_menu.items && g_theme && total > 0) g_menu.items = calloc((size_t)total, sizeof(menu_item));
    bool styled = g_menu.items && !g_menu.count;
    HHOOK hook = NULL;
    if (styled) {
        POINT p = {x, y};
        g_menu.count = total;
        g_menu.used = 0;
        g_menu.dpi = point_dpi(owner, p);
        MENUINFO look = {0};
        look.cbSize = sizeof(look);
        look.fMask = MIM_BACKGROUND | MIM_STYLE | MIM_APPLYTOSUBMENUS;
        look.dwStyle = MNS_NOCHECK;
        look.hbrBack = g_theme->br_card;
        SetMenuInfo(menu, &look);
        menu_prepare(menu);
        hook = SetWindowsHookExW(WH_CBT, menu_hook, NULL, GetCurrentThreadId());
    }
    id = (UINT)TrackPopupMenuEx(menu, flags | TPM_RETURNCMD | TPM_NONOTIFY, x, y, owner, avoid ? &params : NULL);
    if (hook) UnhookWindowsHookEx(hook);
    DestroyMenu(menu);
    if (styled) {
        free(g_menu.items);
        memset(&g_menu, 0, sizeof(g_menu));
    }
    return id;
}

static const menu_item *menu_data(ULONG_PTR data) {
    ULONG_PTR base = (ULONG_PTR)g_menu.items;
    if (!base || data < base || data >= base + (ULONG_PTR)g_menu.count * sizeof(menu_item)) return NULL;
    return (const menu_item *)data;
}
static int item_edges(const menu_item *m) {
    int gap = px(g_menu.dpi, 3);
    return ((m->flags & ITEM_FIRST) ? gap : 0) + ((m->flags & ITEM_LAST) ? gap : 0);
}
static void menu_measure(MEASUREITEMSTRUCT *out, const menu_item *m) {
    UINT dpi = g_menu.dpi;
    int height = (m->flags & ITEM_LINE) ? 9 : (m->flags & ITEM_SECTION) ? 26 : 30;
    out->itemHeight = (UINT)(px(dpi, height) + item_edges(m));
    out->itemWidth = 0;
    if (m->flags & ITEM_LINE) return;
    HDC dc = GetDC(NULL);
    if (!dc) return;
    SIZE a = {0, 0}, b = {0, 0};
    RECT r = {0, 0, 0, 0};
    HGDIOBJ old = SelectObject(dc, kc_pop_font(dpi, (m->flags & ITEM_SECTION) ? KC_FONT_SMALL : KC_FONT_UI));
    DrawTextW(dc, m->text, -1, &r, DT_CALCRECT | DT_SINGLELINE);
    a.cx = r.right;
    if (m->hint[0]) {
        SelectObject(dc, kc_pop_font(dpi, KC_FONT_SMALL));
        GetTextExtentPoint32W(dc, m->hint, (int)wcslen(m->hint), &b);
        b.cx += px(dpi, 28);
    }
    SelectObject(dc, old);
    ReleaseDC(NULL, dc);
    int width = px(dpi, 14 + m->gutter + 14) + a.cx + b.cx + ((m->flags & ITEM_SUB) ? px(dpi, 26) : 0);
    int least = px(dpi, 176);
    out->itemWidth = (UINT)(width < least ? least : width);
}
static void menu_draw(const DRAWITEMSTRUCT *d, const menu_item *m) {
    const kc_gui_theme_t *t = g_theme;
    UINT dpi = g_menu.dpi;
    int w = d->rcItem.right - d->rcItem.left, h = d->rcItem.bottom - d->rcItem.top;
    HDC dc = CreateCompatibleDC(d->hDC);
    HBITMAP bitmap = CreateCompatibleBitmap(d->hDC, w, h);
    if (!dc || !bitmap) {
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        return;
    }
    HGDIOBJ old = SelectObject(dc, bitmap);
    RECT all = {0, 0, w, h};
    FillRect(dc, &all, t->br_card);
    int gap = px(dpi, 3);
    RECT row = all;
    if (m->flags & ITEM_FIRST) row.top += gap;
    if (m->flags & ITEM_LAST) row.bottom -= gap;
    if (m->flags & ITEM_LINE) {
        int y = (row.top + row.bottom) / 2;
        RECT line = {px(dpi, 12), y, w - px(dpi, 12), y + 1};
        HBRUSH edge = CreateSolidBrush(t->border_card);
        FillRect(dc, &line, edge);
        DeleteObject(edge);
    } else {
        bool grayed = (d->itemState & (ODS_GRAYED | ODS_DISABLED)) != 0 && !(m->flags & KC_MENU_INFO);
        bool hot = (d->itemState & ODS_SELECTED) != 0 && !(m->flags & (ITEM_SECTION | KC_MENU_INFO));
        bool danger = (m->flags & KC_MENU_DANGER) != 0 && !grayed;
        COLORREF back = t->bg_card, ink = grayed ? t->text_disabled : danger ? t->danger_text : t->text_primary;
        COLORREF mark = grayed ? t->text_disabled : t->accent, quiet = grayed ? t->text_disabled : t->text_secondary;
        if (hot) {
            back = t->high_contrast ? GetSysColor(COLOR_HIGHLIGHT) : grayed ? t->bg_card
                   : danger         ? t->danger_bg
                                    : t->bg_card_alt;
            if (t->high_contrast) ink = mark = quiet = GetSysColor(COLOR_HIGHLIGHTTEXT);
            RECT pill = {px(dpi, 3), row.top, w - px(dpi, 3), row.bottom};
            kc_pop_fill_round(dc, &pill, px(dpi, 7), t->bg_card, back, grayed ? t->border_ctrl : back);
        }
        SetBkMode(dc, TRANSPARENT);
        int left = px(dpi, 14), right = w - px(dpi, 14);
        if (m->flags & ITEM_SECTION) {
            SelectObject(dc, kc_pop_font(dpi, KC_FONT_SMALL));
            SetTextColor(dc, t->text_muted);
            RECT text = {left, row.top + px(dpi, 3), right, row.bottom};
            DrawTextW(dc, m->text, -1, &text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        } else {
            if (m->gutter) {
                RECT icon = {left - px(dpi, 3), row.top, left + px(dpi, 17), row.bottom};
                if (d->itemState & ODS_CHECKED) {
                    if (m->flags & KC_MENU_RADIO) {
                        int size = px(dpi, 8), cx = (icon.left + icon.right) / 2, cy = (row.top + row.bottom) / 2;
                        RECT dot = {cx - size / 2, cy - size / 2, cx - size / 2 + size, cy - size / 2 + size};
                        kc_pop_fill_round(dc, &dot, size / 2, back, mark, mark);
                    } else {
                        kc_pop_draw_glyph(dc, &icon, KC_GLYPH_CHECK, kc_pop_font(dpi, KC_FONT_GLYPH), mark);
                    }
                } else if (m->glyph) {
                    kc_pop_draw_glyph(dc, &icon, m->glyph, kc_pop_font(dpi, KC_FONT_GLYPH), danger ? ink : quiet);
                }
                left += px(dpi, m->gutter);
            }
            if (m->flags & ITEM_SUB) {
                int size = px(dpi, 4), cx = right - px(dpi, 3), cy = (row.top + row.bottom) / 2;
                kc_aa2x_t aa;
                if (kc_theme_aa2x_begin(&aa, dc, size + 4, size * 2 + 4, back)) {
                    HPEN pen = CreatePen(PS_SOLID, px(dpi, 2) + 1, quiet);
                    HGDIOBJ old_pen = SelectObject(aa.dc, pen);
                    POINT chevron[] = {{4, 4}, {4 + size * 2, 4 + size * 2}, {4, 4 + size * 4}};
                    Polyline(aa.dc, chevron, 3);
                    SelectObject(aa.dc, old_pen);
                    DeleteObject(pen);
                    kc_theme_aa2x_end(&aa, dc, cx - size - 2, cy - size - 2);
                }
                right -= px(dpi, 20);
            }
            if (m->hint[0]) {
                SelectObject(dc, kc_pop_font(dpi, KC_FONT_SMALL));
                SetTextColor(dc, (t->high_contrast || (m->flags & KC_MENU_INFO)) ? ink : t->text_muted);
                RECT hint = {left, row.top, right, row.bottom};
                DrawTextW(dc, m->hint, -1, &hint, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
            }
            SelectObject(dc, kc_pop_font(dpi, KC_FONT_UI));
            SetTextColor(dc, ink);
            RECT text = {left, row.top, right, row.bottom};
            DrawTextW(dc, m->text, -1, &text,
                      DT_SINGLELINE | DT_VCENTER | ((d->itemState & ODS_NOACCEL) ? DT_HIDEPREFIX : 0U));
        }
    }
    BitBlt(d->hDC, d->rcItem.left, d->rcItem.top, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    /* The menu manager draws its own black submenu arrow after this message. Clip it away. */
    ExcludeClipRect(d->hDC, d->rcItem.left, d->rcItem.top, d->rcItem.right, d->rcItem.bottom);
}
static LRESULT menu_char(HMENU menu, wchar_t typed) {
    wchar_t key = (wchar_t)(uintptr_t)CharUpperW((LPWSTR)(uintptr_t)typed);
    int n = GetMenuItemCount(menu), hit = -1, hits = 0, current = -1;
    for (int i = 0; i < n; i++)
        if (GetMenuState(menu, (UINT)i, MF_BYPOSITION) & MF_HILITE) current = i;
    for (int pass = 0; pass < 2 && !hits; pass++)
        for (int step = 1; step <= n; step++) {
            int i = (current + step + n) % n;
            MENUITEMINFOW info = {0};
            info.cbSize = sizeof(info);
            info.fMask = MIIM_DATA | MIIM_STATE;
            if (!GetMenuItemInfoW(menu, (UINT)i, TRUE, &info) || (info.fState & MFS_GRAYED)) continue;
            const menu_item *m = menu_data(info.dwItemData);
            if (!m || (m->flags & (ITEM_LINE | ITEM_SECTION))) continue;
            wchar_t first = (wchar_t)(uintptr_t)CharUpperW((LPWSTR)(uintptr_t)m->text[0]);
            if ((pass ? first : m->mnemonic) != key) continue;
            if (hit < 0) hit = i;
            hits++;
        }
    if (hit < 0) return MAKELRESULT(0, MNC_IGNORE);
    return MAKELRESULT(hit, hits == 1 ? MNC_EXECUTE : MNC_SELECT);
}

bool kc_menu_message(UINT msg, WPARAM wparam, LPARAM lparam, LRESULT *result) {
    if (!g_menu.items || !g_theme) return false;
    if (msg == WM_MEASUREITEM) {
        MEASUREITEMSTRUCT *measure = (MEASUREITEMSTRUCT *)lparam;
        const menu_item *m = measure->CtlType == ODT_MENU ? menu_data(measure->itemData) : NULL;
        if (!m) return false;
        menu_measure(measure, m);
        *result = TRUE;
        return true;
    }
    if (msg == WM_DRAWITEM) {
        const DRAWITEMSTRUCT *draw = (const DRAWITEMSTRUCT *)lparam;
        const menu_item *m = draw->CtlType == ODT_MENU ? menu_data(draw->itemData) : NULL;
        if (!m) return false;
        menu_draw(draw, m);
        *result = TRUE;
        return true;
    }
    if (msg == WM_MENUCHAR) {
        *result = menu_char((HMENU)lparam, (wchar_t)LOWORD(wparam));
        return true;
    }
    return false;
}

/* ============================================================================
 * Tooltips
 * ========================================================================== */

void kc_pop_style_tooltip(HWND tip, UINT dpi) {
    if (!tip || !g_theme) return;
    const kc_gui_theme_t *t = g_theme;
    kc_theme_strip_visual_style(tip);
    SetWindowLongPtrW(tip, GWL_STYLE, GetWindowLongPtrW(tip, GWL_STYLE) & ~(LONG_PTR)WS_BORDER);
    SendMessageW(tip, TTM_SETTIPBKCOLOR, (WPARAM)t->bg_card, 0);
    SendMessageW(tip, TTM_SETTIPTEXTCOLOR, (WPARAM)t->text_primary, 0);
    RECT margin = {px(dpi, 10), px(dpi, 7), px(dpi, 10), px(dpi, 7)};
    SendMessageW(tip, TTM_SETMARGIN, 0, (LPARAM)&margin);
    SendMessageW(tip, WM_SETFONT, (WPARAM)kc_pop_font(dpi, KC_FONT_SMALL), TRUE);
    kc_theme_round_popup(tip, true, t->border_ctrl);
}

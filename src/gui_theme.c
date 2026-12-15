#include "gui_theme.h"
#include "gui_state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef DWMWA_COLOR_DEFAULT
#define DWMWA_COLOR_DEFAULT 0xFFFFFFFFU
#endif

typedef HRESULT (WINAPI *kc_dwm_set_attr_fn)(HWND, DWORD, LPCVOID, DWORD);
typedef HRESULT (WINAPI *kc_set_wnd_theme_fn)(HWND, LPCWSTR, LPCWSTR);

static INIT_ONCE g_dwm_once = INIT_ONCE_STATIC_INIT;
static kc_dwm_set_attr_fn g_dwm_set_attr = NULL;
static INIT_ONCE g_ux_once = INIT_ONCE_STATIC_INIT;
static kc_set_wnd_theme_fn g_set_wnd_theme = NULL;

static void kc_theme_load_proc(HMODULE mod, const char *name, void *dst, size_t dst_sz) {
    FARPROC p = GetProcAddress(mod, name);
    if (p && dst_sz == sizeof(p)) {
        memcpy(dst, &p, sizeof(p));
    }
}

static BOOL CALLBACK kc_init_dwm_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    HMODULE mod = LoadLibraryExW(L"dwmapi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (mod) {
        kc_theme_load_proc(mod, "DwmSetWindowAttribute", &g_dwm_set_attr, sizeof(g_dwm_set_attr));
        if (!g_dwm_set_attr) {
            FreeLibrary(mod);
        }
    }
    return TRUE;
}

static BOOL CALLBACK kc_init_ux_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    HMODULE mod = LoadLibraryExW(L"uxtheme.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (mod) {
        kc_theme_load_proc(mod, "SetWindowTheme", &g_set_wnd_theme, sizeof(g_set_wnd_theme));
        if (!g_set_wnd_theme) {
            FreeLibrary(mod);
        }
    }
    return TRUE;
}

bool kc_theme_system_is_dark(void) {
    HKEY k = NULL;
    DWORD val = 1U;
    DWORD cb = (DWORD)sizeof(val);
    DWORD type = 0U;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                        0U, KEY_READ, &k) == ERROR_SUCCESS) {
        LSTATUS q = RegQueryValueExW(k, L"AppsUseLightTheme", NULL, &type, (LPBYTE)&val, &cb);
        RegCloseKey(k);
        if (q == ERROR_SUCCESS && type == REG_DWORD) {
            return (val == 0U);
        }
    }
    return false;
}

void kc_theme_destroy(kc_gui_theme_t *th) {
    if (!th) {
        return;
    }
    if (th->br_canvas)   { DeleteObject(th->br_canvas);   th->br_canvas = NULL; }
    if (th->br_card)     { DeleteObject(th->br_card);     th->br_card = NULL; }
    if (th->br_input)    { DeleteObject(th->br_input);    th->br_input = NULL; }
    if (th->br_readonly) { DeleteObject(th->br_readonly); th->br_readonly = NULL; }
    if (th->br_nav)      { DeleteObject(th->br_nav);      th->br_nav = NULL; }
    if (th->br_status)   { DeleteObject(th->br_status);   th->br_status = NULL; }
}

void kc_theme_init(kc_gui_theme_t *th, bool dark) {
    if (!th) {
        return;
    }
    bool manual = th->manual_override;
    kc_theme_destroy(th);
    memset(th, 0, sizeof(*th));
    th->dark = dark;
    th->manual_override = manual;

    if (dark) {
        th->bg_canvas        = RGB(17, 21, 28);
        th->bg_header        = RGB(13, 17, 23);
        th->bg_nav           = RGB(21, 26, 35);
        th->bg_card          = RGB(25, 31, 41);
        th->bg_card_alt      = RGB(31, 39, 52);
        th->bg_input         = RGB(15, 19, 26);
        th->bg_readonly      = RGB(18, 23, 32);

        th->bg_btn           = RGB(36, 44, 58);
        th->bg_btn_hover     = RGB(47, 58, 76);
        th->bg_btn_press     = RGB(29, 36, 48);
        th->bg_btn_disabled  = RGB(26, 32, 42);

        th->bg_hdr_btn       = RGB(30, 38, 50);
        th->bg_hdr_btn_hover = RGB(42, 53, 70);
        th->bg_hdr_btn_press = RGB(24, 30, 40);

        th->border_card      = RGB(44, 54, 70);
        th->border_ctrl      = RGB(58, 70, 90);
        th->border_focus     = RGB(255, 107, 58);

        th->accent           = RGB(255, 107, 58);
        th->accent_hover     = RGB(255, 128, 84);
        th->accent_press     = RGB(224, 86, 40);
        th->accent_soft      = RGB(54, 32, 26);

        th->danger_bg        = RGB(58, 28, 34);
        th->danger_hover     = RGB(78, 34, 42);
        th->danger_press     = RGB(48, 22, 28);
        th->danger_border    = RGB(148, 52, 64);
        th->danger_text      = RGB(252, 165, 165);

        th->success          = RGB(52, 211, 153);
        th->warning          = RGB(251, 191, 36);
        th->info             = RGB(56, 189, 248);

        th->text_primary     = RGB(241, 245, 249);
        th->text_secondary   = RGB(158, 174, 194);
        th->text_muted       = RGB(100, 116, 139);
        th->text_on_accent   = RGB(255, 255, 255);

        th->status_bg        = RGB(13, 17, 23);
        th->status_border    = RGB(38, 46, 60);
    } else {
        th->bg_canvas        = RGB(241, 244, 249);
        th->bg_header        = RGB(22, 27, 36);
        th->bg_nav           = RGB(255, 255, 255);
        th->bg_card          = RGB(255, 255, 255);
        th->bg_card_alt      = RGB(246, 248, 252);
        th->bg_input         = RGB(255, 255, 255);
        th->bg_readonly      = RGB(245, 247, 251);

        th->bg_btn           = RGB(241, 245, 249);
        th->bg_btn_hover     = RGB(226, 232, 240);
        th->bg_btn_press     = RGB(209, 218, 230);
        th->bg_btn_disabled  = RGB(241, 244, 248);

        th->bg_hdr_btn       = RGB(38, 46, 58);
        th->bg_hdr_btn_hover = RGB(52, 63, 80);
        th->bg_hdr_btn_press = RGB(30, 37, 48);

        th->border_card      = RGB(216, 223, 233);
        th->border_ctrl      = RGB(190, 200, 214);
        th->border_focus     = RGB(245, 96, 46);

        th->accent           = RGB(245, 96, 46);
        th->accent_hover     = RGB(255, 115, 66);
        th->accent_press     = RGB(214, 76, 30);
        th->accent_soft      = RGB(255, 237, 229);

        th->danger_bg        = RGB(254, 242, 242);
        th->danger_hover     = RGB(254, 226, 226);
        th->danger_press     = RGB(252, 206, 206);
        th->danger_border    = RGB(239, 136, 136);
        th->danger_text      = RGB(185, 28, 28);

        th->success          = RGB(16, 163, 108);
        th->warning          = RGB(217, 119, 6);
        th->info             = RGB(14, 140, 214);

        th->text_primary     = RGB(23, 30, 41);
        th->text_secondary   = RGB(82, 96, 115);
        th->text_muted       = RGB(138, 152, 170);
        th->text_on_accent   = RGB(255, 255, 255);

        th->status_bg        = RGB(232, 237, 244);
        th->status_border    = RGB(210, 218, 229);
    }

    th->br_canvas   = CreateSolidBrush(th->bg_canvas);
    th->br_card     = CreateSolidBrush(th->bg_card);
    th->br_input    = CreateSolidBrush(th->bg_input);
    th->br_readonly = CreateSolidBrush(th->bg_readonly);
    th->br_nav      = CreateSolidBrush(th->bg_nav);
    th->br_status   = CreateSolidBrush(th->status_bg);
}

void kc_theme_apply_window_chrome(HWND hwnd, const kc_gui_theme_t *th) {
    if (!hwnd || !th) {
        return;
    }
    InitOnceExecuteOnce(&g_dwm_once, kc_init_dwm_cb, NULL, NULL);
    if (!g_dwm_set_attr) {
        return;
    }
    BOOL use_dark = th->dark ? TRUE : FALSE;
    if (FAILED(g_dwm_set_attr(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &use_dark, sizeof(use_dark)))) {
        g_dwm_set_attr(hwnd, 19U, &use_dark, sizeof(use_dark));
    }
    DWORD corner = DWMWCP_ROUND;
    g_dwm_set_attr(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    COLORREF cap = th->dark ? th->bg_header : (COLORREF)DWMWA_COLOR_DEFAULT;
    g_dwm_set_attr(hwnd, DWMWA_CAPTION_COLOR, &cap, sizeof(cap));
}

void kc_theme_apply_native_scrollbars(HWND ctrl, bool dark, bool is_combo) {
    if (!ctrl) {
        return;
    }
    InitOnceExecuteOnce(&g_ux_once, kc_init_ux_cb, NULL, NULL);
    if (!g_set_wnd_theme) {
        return;
    }
    if (is_combo) {
        g_set_wnd_theme(ctrl, dark ? L"DarkMode_CFD" : L"CFD", NULL);
    } else {
        g_set_wnd_theme(ctrl, dark ? L"DarkMode_Explorer" : L"Explorer", NULL);
    }
}

static BOOL CALLBACK kc_refresh_child_theme_cb(HWND child, LPARAM lparam) {
    const kc_gui_app_t *app = (const kc_gui_app_t *)lparam;
    if (!app) {
        return TRUE;
    }
    const kc_gui_theme_t *th = &app->theme;
    wchar_t cls[64] = L"";
    GetClassNameW(child, cls, 64);

    if (_wcsicmp(cls, L"ComboBox") == 0) {
        kc_theme_apply_native_scrollbars(child, th->dark, true);
    } else if (_wcsicmp(cls, L"SysListView32") == 0) {
        kc_theme_apply_native_scrollbars(child, th->dark, false);
        ListView_SetBkColor(child, th->bg_input);
        ListView_SetTextBkColor(child, th->bg_input);
        ListView_SetTextColor(child, th->text_primary);
        HWND hdr = ListView_GetHeader(child);
        if (hdr) {
            InvalidateRect(hdr, NULL, TRUE);
        }
    } else if (_wcsicmp(cls, L"Edit") == 0 || _wcsicmp(cls, L"ListBox") == 0) {
        kc_theme_apply_native_scrollbars(child, th->dark, false);
    }
    return TRUE;
}

void kc_theme_refresh_tree(kc_gui_app_t *app) {
    if (!app || !app->hwnd) {
        return;
    }
    kc_theme_apply_window_chrome(app->hwnd, &app->theme);
    EnumChildWindows(app->hwnd, kc_refresh_child_theme_cb, (LPARAM)app);
    RedrawWindow(app->hwnd, NULL, NULL,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
}

void kc_theme_draw_card(HDC hdc, const kc_gui_app_t *app, const kc_gui_card_t *card) {
    if (!hdc || !app || !card) {
        return;
    }
    const kc_gui_theme_t *th = &app->theme;
    const RECT *rc = &card->rc;
    int cw = rc->right - rc->left;
    int ch = rc->bottom - rc->top;
    if (cw < 40 || ch < 40) {
        return;
    }

    int radius = kc_scale(app, 10);
    HBRUSH br = CreateSolidBrush(th->bg_card);
    HPEN pen = CreatePen(PS_SOLID, 1, th->border_card);
    HGDIOBJ ob = SelectObject(hdc, br);
    HGDIOBJ op = SelectObject(hdc, pen);
    RoundRect(hdc, rc->left, rc->top, rc->right, rc->bottom, radius, radius);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(br);
    DeleteObject(pen);

    int pad_x = kc_scale(app, 16);
    int hdr_h = kc_scale(app, 38);

    /* Keychron Orange section accent pill */
    int bar_w = kc_scale(app, 4);
    int bar_h = kc_scale(app, 16);
    int bar_y = rc->top + (hdr_h - bar_h) / 2 + 1;
    RECT pill = {rc->left + pad_x, bar_y, rc->left + pad_x + bar_w, bar_y + bar_h};
    HBRUSH abr = CreateSolidBrush(th->accent);
    HPEN apen = CreatePen(PS_SOLID, 1, th->accent);
    ob = SelectObject(hdc, abr);
    op = SelectObject(hdc, apen);
    RoundRect(hdc, pill.left, pill.top, pill.right, pill.bottom, bar_w, bar_w);
    SelectObject(hdc, ob);
    SelectObject(hdc, op);
    DeleteObject(abr);
    DeleteObject(apen);

    SetBkMode(hdc, TRANSPARENT);
    int title_left = rc->left + pad_x + bar_w + kc_scale(app, 9);
    int title_right = rc->right - pad_x;

    if (card->subtitle[0] != L'\0') {
        HFONT sf = (HFONT)SelectObject(hdc, app->font_small);
        SetTextColor(hdc, th->text_muted);
        int max_sw = cw / 2;
        if (max_sw < kc_scale(app, 40)) max_sw = kc_scale(app, 40);
        RECT sub_calc = {0, 0, max_sw, hdr_h};
        DrawTextW(hdc, card->subtitle, -1, &sub_calc,
                  DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
        int sw = sub_calc.right - sub_calc.left;
        if (sw > max_sw) sw = max_sw;
        if (title_right - sw < title_left + kc_scale(app, 60)) {
            int avail = title_right - (title_left + kc_scale(app, 60));
            if (avail < 0) avail = 0;
            if (sw > avail) sw = avail;
        }
        RECT sub_rc = {title_right - sw, rc->top + 1, title_right, rc->top + hdr_h};
        DrawTextW(hdc, card->subtitle, -1, &sub_rc,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        title_right = sub_rc.left - kc_scale(app, 10);
        SelectObject(hdc, sf);
    }

    HFONT of = (HFONT)SelectObject(hdc, app->font_section);
    SetTextColor(hdc, th->text_primary);
    RECT trc = {title_left, rc->top + 1, title_right, rc->top + hdr_h};
    DrawTextW(hdc, card->title, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(hdc, of);

    HPEN div_pen = CreatePen(PS_SOLID, 1, th->border_card);
    op = SelectObject(hdc, div_pen);
    MoveToEx(hdc, rc->left + 1, rc->top + hdr_h, NULL);
    LineTo(hdc, rc->right - 1, rc->top + hdr_h);
    SelectObject(hdc, op);
    DeleteObject(div_pen);
}

/* ============================================================================
 * Owner-Draw Hover-Tracked Buttons
 * ========================================================================== */

#define KC_BTN_SUBCLASS_ID 0x4B434254ULL
#define KC_BTN_STATE_PROP  L"kc_btn_st"
#define KC_TOG_SUBCLASS_ID 0x4B435447ULL
#define KC_TOG_HOV_PROP    L"kc_tog_hv"
#define KC_CB_SUBCLASS_ID  0x4B434342ULL
#define KC_CB_HOV_PROP     L"kc_cb_hv"
#define KC_ED_SUBCLASS_ID  0x4B434544ULL
#define KC_LV_SUBCLASS_ID  0x4B434C56ULL

static LRESULT CALLBACK kc_btn_subclass_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                             UINT_PTR uid, DWORD_PTR dwref) {
    (void)uid;
    (void)dwref;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE: {
            uintptr_t v = (uintptr_t)GetPropW(hwnd, KC_BTN_STATE_PROP);
            if ((v & 0x100U) == 0U) {
                SetPropW(hwnd, KC_BTN_STATE_PROP, (HANDLE)(v | 0x100U));
                TRACKMOUSEEVENT tme;
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                tme.dwHoverTime = HOVER_DEFAULT;
                TrackMouseEvent(&tme);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        case WM_MOUSELEAVE: {
            uintptr_t v = (uintptr_t)GetPropW(hwnd, KC_BTN_STATE_PROP);
            if ((v & 0x100U) != 0U) {
                SetPropW(hwnd, KC_BTN_STATE_PROP, (HANDLE)(v & 0xFFU));
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        case WM_ENABLE:
            if (!wparam) {
                uintptr_t v = (uintptr_t)GetPropW(hwnd, KC_BTN_STATE_PROP);
                if ((v & 0x100U) != 0U) {
                    SetPropW(hwnd, KC_BTN_STATE_PROP, (HANDLE)(v & 0xFFU));
                }
            }
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_SETTEXT:
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case WM_NCDESTROY:
            RemovePropW(hwnd, KC_BTN_STATE_PROP);
            RemoveWindowSubclass(hwnd, kc_btn_subclass_proc, KC_BTN_SUBCLASS_ID);
            break;
        default:
            break;
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void kc_theme_attach_button(HWND btn, kc_gui_app_t *app, kc_btn_role_t role) {
    (void)app;
    if (!btn) {
        return;
    }
    LONG_PTR st = GetWindowLongPtrW(btn, GWL_STYLE);
    if ((st & BS_TYPEMASK) != BS_OWNERDRAW) {
        SetWindowLongPtrW(btn, GWL_STYLE, (st & ~BS_TYPEMASK) | BS_OWNERDRAW);
    }
    /* Offset role by +1 so KC_BTN_SECONDARY (0) never stores NULL in SetPropW. */
    SetPropW(btn, KC_BTN_STATE_PROP, (HANDLE)(uintptr_t)((unsigned)role + 1U));
    SetWindowSubclass(btn, kc_btn_subclass_proc, KC_BTN_SUBCLASS_ID, 0);
}

static COLORREF kc_btn_outer_surface(const kc_gui_app_t *app, HWND btn, kc_btn_role_t role) {
    const kc_gui_theme_t *th = &app->theme;
    if (role == KC_BTN_HEADER || role == KC_BTN_THEME_TOGGLE) {
        return th->bg_header;
    }
    if (role == KC_BTN_NAV) {
        return th->bg_nav;
    }
    HWND parent = GetParent(btn);
    if (parent == app->hwnd) {
        return th->bg_header;
    }
    for (int i = 0; i < KC_GUI_TAB_COUNT; ++i) {
        if (parent == app->tab_pages[i]) {
            return th->bg_card;
        }
    }
    return th->bg_canvas;
}

static void kc_draw_theme_icon(const kc_gui_app_t *app, HDC hdc, const RECT *rc,
                                 bool is_dark, COLORREF bg, COLORREF col) {
    int cx = (rc->left + rc->right) / 2;
    int cy = (rc->top + rc->bottom) / 2;
    if (is_dark) {
        /* Draw Sun in dark mode (clicking switches to light) */
        int r = kc_scale(app, 4);
        HBRUSH br = CreateSolidBrush(col);
        HPEN pen = CreatePen(PS_SOLID, 1, col);
        HGDIOBJ ob = SelectObject(hdc, br);
        HGDIOBJ op = SelectObject(hdc, pen);
        Ellipse(hdc, cx - r, cy - r, cx + r + 1, cy + r + 1);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(br);

        op = SelectObject(hdc, pen);
        int d1 = r + kc_scale(app, 2);
        int d2 = r + kc_scale(app, 5);
        int c1 = (d1 * 71) / 100;
        int c2 = (d2 * 71) / 100;
        MoveToEx(hdc, cx - d2, cy, NULL); LineTo(hdc, cx - d1, cy);
        MoveToEx(hdc, cx + d1 + 1, cy, NULL); LineTo(hdc, cx + d2 + 1, cy);
        MoveToEx(hdc, cx, cy - d2, NULL); LineTo(hdc, cx, cy - d1);
        MoveToEx(hdc, cx, cy + d1 + 1, NULL); LineTo(hdc, cx, cy + d2 + 1);
        MoveToEx(hdc, cx - c2, cy - c2, NULL); LineTo(hdc, cx - c1, cy - c1);
        MoveToEx(hdc, cx + c1 + 1, cy - c1, NULL); LineTo(hdc, cx + c2 + 1, cy - c2);
        MoveToEx(hdc, cx - c2, cy + c2, NULL); LineTo(hdc, cx - c1, cy + c1);
        MoveToEx(hdc, cx + c1 + 1, cy + c1, NULL); LineTo(hdc, cx + c2 + 1, cy + c2);
        SelectObject(hdc, op);
        DeleteObject(pen);
    } else {
        /* Draw Crescent Moon on light mode */
        int r = kc_scale(app, 6);
        int off_x = r / 3;
        int off_y = kc_scale(app, 2);
        int cut_r_add = kc_scale(app, 4);
        HBRUSH br = CreateSolidBrush(col);
        HPEN pen = CreatePen(PS_SOLID, 1, col);
        HGDIOBJ ob = SelectObject(hdc, br);
        HGDIOBJ op = SelectObject(hdc, pen);
        Ellipse(hdc, cx - r, cy - r, cx + r + 1, cy + r + 1);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(br);
        DeleteObject(pen);

        HBRUSH cbr = CreateSolidBrush(bg);
        HPEN cpen = CreatePen(PS_SOLID, 1, bg);
        ob = SelectObject(hdc, cbr);
        op = SelectObject(hdc, cpen);
        Ellipse(hdc, cx - off_x, cy - r - off_y, cx + r + cut_r_add, cy + r - kc_scale(app, 1));
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(cbr);
        DeleteObject(cpen);
    }
}

bool kc_theme_draw_button(const kc_gui_app_t *app, const DRAWITEMSTRUCT *dis) {
    if (!app || !dis || dis->CtlType != ODT_BUTTON) {
        return false;
    }
    HANDLE prop = GetPropW(dis->hwndItem, KC_BTN_STATE_PROP);
    if (!prop) {
        return false;
    }
    uintptr_t raw = (uintptr_t)prop;
    kc_btn_role_t role = (kc_btn_role_t)((raw & 0xFFU) - 1U);
    bool hover = (raw & 0x100U) != 0U;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0U;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0U;
    bool focused = (dis->itemState & ODS_FOCUS) != 0U;
    const kc_gui_theme_t *th = &app->theme;

    const RECT *rc = &dis->rcItem;
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    if (w <= 2 || h <= 2) {
        return true;
    }

    /* Double-buffer to avoid flicker on hover/focus */
    HDC mem = CreateCompatibleDC(dis->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
    if (!mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return true;
    }
    HGDIOBJ obmp = SelectObject(mem, bmp);
    RECT lrc = {0, 0, w, h};

    COLORREF outer_col = kc_btn_outer_surface(app, dis->hwndItem, role);
    HBRUSH ob_bg = CreateSolidBrush(outer_col);
    FillRect(mem, &lrc, ob_bg);
    DeleteObject(ob_bg);

    if (role == KC_BTN_NAV) {
        int tab_idx = (int)(dis->CtlID - IDC_NAV_TAB_0);
        bool active = (app->active_tab == tab_idx);
        COLORREF fill = active ? (hover ? th->bg_card_alt : th->bg_nav)
                               : (pressed ? th->bg_card_alt : (hover ? th->bg_card_alt : th->bg_nav));
        if (hover || active) {
            RECT pill = {kc_scale(app, 2), kc_scale(app, 4), w - kc_scale(app, 2), h - kc_scale(app, 5)};
            HBRUSH pbr = CreateSolidBrush(fill);
            HPEN ppen = CreatePen(PS_SOLID, 1, fill);
            HGDIOBJ ob = SelectObject(mem, pbr);
            HGDIOBJ op = SelectObject(mem, ppen);
            RoundRect(mem, pill.left, pill.top, pill.right, pill.bottom, kc_scale(app, 6), kc_scale(app, 6));
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(pbr);
            DeleteObject(ppen);
        }
        if (active) {
            int bar_h = kc_scale(app, 3);
            RECT bar = {kc_scale(app, 8), h - bar_h, w - kc_scale(app, 8), h};
            HBRUSH abr = CreateSolidBrush(th->accent);
            FillRect(mem, &bar, abr);
            DeleteObject(abr);
        } else {
            HPEN bpen = CreatePen(PS_SOLID, 1, th->border_card);
            HGDIOBJ op = SelectObject(mem, bpen);
            MoveToEx(mem, 0, h - 1, NULL);
            LineTo(mem, w, h - 1);
            SelectObject(mem, op);
            DeleteObject(bpen);
        }

        wchar_t txt[64] = L"";
        GetWindowTextW(dis->hwndItem, txt, 64);
        SetBkMode(mem, TRANSPARENT);
        HFONT of = (HFONT)SelectObject(mem, active ? app->font_bold : app->font_ui);
        SetTextColor(mem, active ? th->text_primary : (hover ? th->text_primary : th->text_secondary));
        RECT trc = {0, 0, w, h - kc_scale(app, 2)};
        DrawTextW(mem, txt, -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(mem, of);
        if (focused && !disabled && (dis->itemState & ODS_NOFOCUSRECT) == 0U) {
            RECT frc = {kc_scale(app, 4), kc_scale(app, 5), w - kc_scale(app, 4), h - kc_scale(app, 6)};
            DrawFocusRect(mem, &frc);
        }

        BitBlt(dis->hDC, rc->left, rc->top, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, obmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        return true;
    }

    COLORREF bg = th->bg_btn;
    COLORREF bd = th->border_ctrl;
    COLORREF fg = th->text_primary;
    int bd_w = 1;

    switch (role) {
        case KC_BTN_PRIMARY:
            if (disabled) {
                bg = th->bg_btn_disabled;
                bd = th->border_card;
                fg = th->text_muted;
            } else {
                bg = pressed ? th->accent_press : (hover ? th->accent_hover : th->accent);
                bd = bg;
                fg = th->text_on_accent;
            }
            break;
        case KC_BTN_DANGER:
            if (disabled) {
                bg = th->bg_btn_disabled;
                bd = th->border_card;
                fg = th->text_muted;
            } else {
                bg = pressed ? th->danger_press : (hover ? th->danger_hover : th->danger_bg);
                bd = th->danger_border;
                fg = th->danger_text;
            }
            break;
        case KC_BTN_HEADER:
        case KC_BTN_THEME_TOGGLE:
            if (disabled) {
                bg = RGB(24, 30, 39);
                bd = RGB(40, 48, 60);
                fg = RGB(100, 112, 128);
            } else {
                bg = pressed ? th->bg_hdr_btn_press : (hover ? th->bg_hdr_btn_hover : th->bg_hdr_btn);
                bd = hover ? RGB(92, 108, 130) : RGB(56, 68, 86);
                fg = RGB(241, 245, 249);
            }
            break;
        case KC_BTN_SUBTLE:
            if (disabled) {
                bg = th->bg_btn_disabled;
                bd = th->border_card;
                fg = th->text_muted;
            } else {
                bg = pressed ? th->bg_btn_press : (hover ? th->bg_btn_hover : th->bg_card_alt);
                bd = hover ? th->accent : th->border_ctrl;
                fg = th->text_primary;
            }
            break;
        case KC_BTN_SECONDARY:
        default:
            if (disabled) {
                bg = th->bg_btn_disabled;
                bd = th->border_card;
                fg = th->text_muted;
            } else {
                bg = pressed ? th->bg_btn_press : (hover ? th->bg_btn_hover : th->bg_btn);
                bd = hover ? th->border_focus : th->border_ctrl;
                fg = th->text_primary;
            }
            break;
    }

    if (focused && !disabled) {
        if (role != KC_BTN_PRIMARY) {
            bd = th->border_focus;
        }
        bd_w = 2;
    }

    int rad = kc_scale(app, 7);
    HBRUSH fbr = CreateSolidBrush(bg);
    HPEN fpen = CreatePen(PS_SOLID, bd_w, bd);
    HGDIOBJ ob = SelectObject(mem, fbr);
    HGDIOBJ op = SelectObject(mem, fpen);
    RoundRect(mem, 0, 0, w, h, rad, rad);
    SelectObject(mem, ob);
    SelectObject(mem, op);
    DeleteObject(fbr);
    DeleteObject(fpen);

    if (role == KC_BTN_THEME_TOGGLE) {
        kc_draw_theme_icon(app, mem, &lrc, th->dark, bg,
                           th->dark ? RGB(251, 191, 36) : RGB(226, 232, 240));
    } else {
        wchar_t txt[128] = L"";
        GetWindowTextW(dis->hwndItem, txt, 128);
        SetBkMode(mem, TRANSPARENT);
        HFONT use_font = (role == KC_BTN_PRIMARY) ? app->font_bold
                       : (role == KC_BTN_SUBTLE ? app->font_small : app->font_ui);
        HFONT of = (HFONT)SelectObject(mem, use_font);
        SetTextColor(mem, fg);
        RECT trc = {kc_scale(app, 6), 0, w - kc_scale(app, 6), h};
        DrawTextW(mem, txt, -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(mem, of);
    }

    if (focused && !disabled && (dis->itemState & ODS_NOFOCUSRECT) == 0U) {
        RECT frc = {kc_scale(app, 3), kc_scale(app, 3), w - kc_scale(app, 3), h - kc_scale(app, 3)};
        DrawFocusRect(mem, &frc);
    }

    BitBlt(dis->hDC, rc->left, rc->top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, obmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    return true;
}

/* ============================================================================
 * Custom-Painted CheckBoxes & RadioButtons (Fixes Dark Mode Black Text)
 * ========================================================================== */

static LRESULT CALLBACK kc_toggle_subclass_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                                UINT_PTR uid, DWORD_PTR dwref) {
    (void)uid;
    const kc_gui_app_t *app = (const kc_gui_app_t *)dwref;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE:
            if (!GetPropW(hwnd, KC_TOG_HOV_PROP)) {
                SetPropW(hwnd, KC_TOG_HOV_PROP, (HANDLE)(uintptr_t)1U);
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, HOVER_DEFAULT};
                TrackMouseEvent(&tme);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case WM_MOUSELEAVE:
            if (GetPropW(hwnd, KC_TOG_HOV_PROP)) {
                RemovePropW(hwnd, KC_TOG_HOV_PROP);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_KEYDOWN:
        case WM_KEYUP:
        case BM_SETCHECK:
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_ENABLE: {
            if (msg == WM_ENABLE && !wparam && GetPropW(hwnd, KC_TOG_HOV_PROP)) {
                RemovePropW(hwnd, KC_TOG_HOV_PROP);
            }
            bool vis = IsWindowVisible(hwnd) != FALSE;
            if (vis) {
                SendMessageW(hwnd, WM_SETREDRAW, FALSE, 0);
            }
            LRESULT lr = DefSubclassProc(hwnd, msg, wparam, lparam);
            if (vis) {
                SendMessageW(hwnd, WM_SETREDRAW, TRUE, 0);
                InvalidateRect(hwnd, NULL, FALSE);
                UpdateWindow(hwnd);
            }
            return lr;
        }
        case WM_SETTEXT:
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case WM_PAINT: {
            if (!app) break;
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;
            if (w <= 2 || h <= 2) {
                EndPaint(hwnd, &ps);
                return 0;
            }

            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
            if (!mem || !bmp) {
                if (bmp) DeleteObject(bmp);
                if (mem) DeleteDC(mem);
                EndPaint(hwnd, &ps);
                return 0;
            }
            HGDIOBJ obmp = SelectObject(mem, bmp);

            const kc_gui_theme_t *th = &app->theme;
            HBRUSH bg_br = CreateSolidBrush(th->bg_card);
            FillRect(mem, &rc, bg_br);
            DeleteObject(bg_br);

            LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
            bool is_radio = ((style & BS_TYPEMASK) == BS_AUTORADIOBUTTON ||
                             (style & BS_TYPEMASK) == BS_RADIOBUTTON);
            bool checked = (SendMessageW(hwnd, BM_GETCHECK, 0, 0) == BST_CHECKED);
            bool enabled = IsWindowEnabled(hwnd) != FALSE;
            bool hover = GetPropW(hwnd, KC_TOG_HOV_PROP) != NULL;
            bool focus = (GetFocus() == hwnd);

            int box = kc_scale(app, 16);
            int bx = kc_scale(app, 2);
            int by = (h - box) / 2;
            RECT box_rc = {bx, by, bx + box, by + box};

            COLORREF ind_fill = checked ? (enabled ? th->accent : th->text_muted) : th->bg_input;
            COLORREF ind_bd = checked ? ind_fill
                            : ((hover || focus) && enabled ? th->accent : th->border_ctrl);

            HBRUSH ibr = CreateSolidBrush(ind_fill);
            HPEN ipen = CreatePen(PS_SOLID, 1, ind_bd);
            HGDIOBJ ob = SelectObject(mem, ibr);
            HGDIOBJ op = SelectObject(mem, ipen);
            if (is_radio) {
                Ellipse(mem, box_rc.left, box_rc.top, box_rc.right, box_rc.bottom);
            } else {
                RoundRect(mem, box_rc.left, box_rc.top, box_rc.right, box_rc.bottom,
                          kc_scale(app, 4), kc_scale(app, 4));
            }
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(ibr);
            DeleteObject(ipen);

            if (checked) {
                if (is_radio) {
                    int ins = kc_scale(app, 5);
                    HBRUSH dbr = CreateSolidBrush(th->text_on_accent);
                    HPEN dpen = CreatePen(PS_SOLID, 1, th->text_on_accent);
                    ob = SelectObject(mem, dbr);
                    op = SelectObject(mem, dpen);
                    Ellipse(mem, box_rc.left + ins, box_rc.top + ins,
                            box_rc.right - ins, box_rc.bottom - ins);
                    SelectObject(mem, ob);
                    SelectObject(mem, op);
                    DeleteObject(dbr);
                    DeleteObject(dpen);
                } else {
                    int pen_w = kc_scale(app, 2);
                    if (pen_w < 2) pen_w = 2;
                    HPEN cpen = CreatePen(PS_SOLID, pen_w, th->text_on_accent);
                    op = SelectObject(mem, cpen);
                    POINT pts[3] = {
                        {box_rc.left + (box * 22) / 100, box_rc.top + (box * 52) / 100},
                        {box_rc.left + (box * 43) / 100, box_rc.top + (box * 72) / 100},
                        {box_rc.left + (box * 78) / 100, box_rc.top + (box * 28) / 100}
                    };
                    Polyline(mem, pts, 3);
                    SelectObject(mem, op);
                    DeleteObject(cpen);
                }
            }

            wchar_t txt[192] = L"";
            GetWindowTextW(hwnd, txt, 192);
            HFONT fnt = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
            if (!fnt) fnt = app->font_ui;
            SetBkMode(mem, TRANSPARENT);
            HFONT of = (HFONT)SelectObject(mem, fnt);
            SetTextColor(mem, enabled ? th->text_primary : th->text_muted);
            RECT trc = {box_rc.right + kc_scale(app, 7), 0, w - 2, h};
            DrawTextW(mem, txt, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SelectObject(mem, of);

            if (focus && enabled) {
                RECT frc = {0, 0, w, h};
                SetBkColor(mem, th->bg_card);
                SetTextColor(mem, th->border_focus);
                DrawFocusRect(mem, &frc);
            }

            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, obmp);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            RemovePropW(hwnd, KC_TOG_HOV_PROP);
            RemoveWindowSubclass(hwnd, kc_toggle_subclass_proc, KC_TOG_SUBCLASS_ID);
            break;
        default:
            break;
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void kc_theme_attach_toggle(HWND ctrl, kc_gui_app_t *app) {
    if (!ctrl || !app) {
        return;
    }
    SetWindowSubclass(ctrl, kc_toggle_subclass_proc, KC_TOG_SUBCLASS_ID, (DWORD_PTR)app);
}

/* ============================================================================
 * Custom Closed-Face ComboBox Renderer (Keeps Native Dropdown Behavior)
 * ========================================================================== */

static LRESULT CALLBACK kc_combo_subclass_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                               UINT_PTR uid, DWORD_PTR dwref) {
    (void)uid;
    const kc_gui_app_t *app = (const kc_gui_app_t *)dwref;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE:
            if (!GetPropW(hwnd, KC_CB_HOV_PROP)) {
                SetPropW(hwnd, KC_CB_HOV_PROP, (HANDLE)(uintptr_t)1U);
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, HOVER_DEFAULT};
                TrackMouseEvent(&tme);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case WM_MOUSELEAVE:
            if (GetPropW(hwnd, KC_CB_HOV_PROP)) {
                RemovePropW(hwnd, KC_CB_HOV_PROP);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case CB_SETCURSEL:
        case CB_RESETCONTENT: {
            LRESULT lr = DefSubclassProc(hwnd, msg, wparam, lparam);
            InvalidateRect(hwnd, NULL, FALSE);
            return lr;
        }
        case WM_ENABLE:
            if (!wparam && GetPropW(hwnd, KC_CB_HOV_PROP)) {
                RemovePropW(hwnd, KC_CB_HOV_PROP);
            }
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case WM_PAINT: {
            if (!app) break;
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;
            if (w <= 2 || h <= 2) {
                EndPaint(hwnd, &ps);
                return 0;
            }

            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
            if (!mem || !bmp) {
                if (bmp) DeleteObject(bmp);
                if (mem) DeleteDC(mem);
                EndPaint(hwnd, &ps);
                return 0;
            }
            HGDIOBJ obmp = SelectObject(mem, bmp);

            const kc_gui_theme_t *th = &app->theme;
            bool enabled = IsWindowEnabled(hwnd) != FALSE;
            bool hover = GetPropW(hwnd, KC_CB_HOV_PROP) != NULL;
            bool focus = (GetFocus() == hwnd) || (SendMessageW(hwnd, CB_GETDROPPEDSTATE, 0, 0) != 0);

            HBRUSH pbg = CreateSolidBrush(th->bg_card);
            FillRect(mem, &rc, pbg);
            DeleteObject(pbg);

            COLORREF fill = enabled ? th->bg_input : th->bg_btn_disabled;
            COLORREF bd = !enabled ? th->border_card : (focus ? th->border_focus : (hover ? th->accent : th->border_ctrl));
            int rad = kc_scale(app, 6);
            HBRUSH fbr = CreateSolidBrush(fill);
            HPEN fpen = CreatePen(PS_SOLID, 1, bd);
            HGDIOBJ ob = SelectObject(mem, fbr);
            HGDIOBJ op = SelectObject(mem, fpen);
            RoundRect(mem, 0, 0, w, h, rad, rad);
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(fbr);
            DeleteObject(fpen);

            /* Selected text */
            wchar_t txt[160] = L"";
            int sel = (int)SendMessageW(hwnd, CB_GETCURSEL, 0, 0);
            if (sel >= 0) {
                int len = (int)SendMessageW(hwnd, CB_GETLBTEXTLEN, (WPARAM)sel, 0);
                if (len > 0 && len < 159) {
                    SendMessageW(hwnd, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)txt);
                }
            }
            HFONT fnt = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
            if (!fnt) fnt = app->font_ui;
            SetBkMode(mem, TRANSPARENT);
            HFONT of = (HFONT)SelectObject(mem, fnt);
            SetTextColor(mem, enabled ? th->text_primary : th->text_muted);
            int arrow_area = kc_scale(app, 22);
            RECT trc = {kc_scale(app, 8), 0, w - arrow_area, h};
            DrawTextW(mem, txt, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            SelectObject(mem, of);

            /* Crisp chevron arrow */
            int ax = w - arrow_area / 2 - kc_scale(app, 2);
            int ay = h / 2 - kc_scale(app, 1);
            int aw = kc_scale(app, 4);
            int ah = kc_scale(app, 4);
            HPEN cpen = CreatePen(PS_SOLID, 2, enabled ? th->text_secondary : th->text_muted);
            op = SelectObject(mem, cpen);
            POINT chev[3] = {{ax - aw, ay}, {ax, ay + ah}, {ax + aw, ay}};
            Polyline(mem, chev, 3);
            SelectObject(mem, op);
            DeleteObject(cpen);

            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, obmp);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            RemovePropW(hwnd, KC_CB_HOV_PROP);
            RemoveWindowSubclass(hwnd, kc_combo_subclass_proc, KC_CB_SUBCLASS_ID);
            break;
        default:
            break;
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void kc_theme_attach_combo(HWND cb, kc_gui_app_t *app) {
    if (!cb || !app) {
        return;
    }
    kc_theme_apply_native_scrollbars(cb, app->theme.dark, true);
    SetWindowSubclass(cb, kc_combo_subclass_proc, KC_CB_SUBCLASS_ID, (DWORD_PTR)app);
}

/* ============================================================================
 * Clean 1px Themed Border for Edit & ListBox Controls
 * ========================================================================== */

static LRESULT CALLBACK kc_edit_subclass_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                             UINT_PTR uid, DWORD_PTR dwref) {
    (void)uid;
    const kc_gui_app_t *app = (const kc_gui_app_t *)dwref;
    switch (msg) {
        case WM_NCPAINT: {
            if (!app) break;
            DefSubclassProc(hwnd, msg, wparam, lparam);
            HDC hdc = GetWindowDC(hwnd);
            if (hdc) {
                RECT rc;
                GetWindowRect(hwnd, &rc);
                int w = rc.right - rc.left;
                int h = rc.bottom - rc.top;
                wchar_t cls[32] = L"";
                GetClassNameW(hwnd, cls, 32);
                bool is_edit = (_wcsicmp(cls, L"Edit") == 0);
                bool focus = (GetFocus() == hwnd);
                bool ro = is_edit && ((GetWindowLongPtrW(hwnd, GWL_STYLE) & ES_READONLY) != 0);
                COLORREF bcol = (focus && !ro) ? app->theme.border_focus : app->theme.border_ctrl;
                HBRUSH br = CreateSolidBrush(bcol);
                RECT frm = {0, 0, w, h};
                FrameRect(hdc, &frm, br);
                if (focus && !ro && app->dpi >= 144U) {
                    InflateRect(&frm, -1, -1);
                    FrameRect(hdc, &frm, br);
                }
                DeleteObject(br);
                ReleaseDC(hwnd, hdc);
            }
            return 0;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_ENABLE:
            RedrawWindow(hwnd, NULL, NULL, RDW_FRAME | RDW_INVALIDATE);
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, kc_edit_subclass_proc, KC_ED_SUBCLASS_ID);
            break;
        default:
            break;
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void kc_theme_attach_edit(HWND ed, kc_gui_app_t *app) {
    if (!ed || !app) {
        return;
    }
    kc_theme_apply_native_scrollbars(ed, app->theme.dark, false);
    wchar_t cls[32] = L"";
    GetClassNameW(ed, cls, 32);
    if (_wcsicmp(cls, L"Edit") == 0) {
        int m = kc_scale(app, 6);
        SendMessageW(ed, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(m, m));
    }
    SetWindowSubclass(ed, kc_edit_subclass_proc, KC_ED_SUBCLASS_ID, (DWORD_PTR)app);
}

/* ============================================================================
 * ListView + Header Custom Draw
 * ========================================================================== */

static LRESULT kc_lv_header_customdraw(const kc_gui_app_t *app, HWND hdr, const NMCUSTOMDRAW *cd) {
    const kc_gui_theme_t *th = &app->theme;
    if (cd->dwDrawStage == CDDS_PREPAINT) {
        RECT hrc;
        GetClientRect(hdr, &hrc);
        HBRUSH br = CreateSolidBrush(th->bg_card_alt);
        FillRect(cd->hdc, &hrc, br);
        DeleteObject(br);

        HPEN bp = CreatePen(PS_SOLID, 1, th->border_card);
        HGDIOBJ op = SelectObject(cd->hdc, bp);
        MoveToEx(cd->hdc, 0, hrc.bottom - 1, NULL);
        LineTo(cd->hdc, hrc.right, hrc.bottom - 1);
        SelectObject(cd->hdc, op);
        DeleteObject(bp);
        return CDRF_NOTIFYITEMDRAW;
    }
    if (cd->dwDrawStage == CDDS_ITEMPREPAINT) {
        RECT irc = cd->rc;
        bool hot = (cd->uItemState & CDIS_HOT) != 0U;
        COLORREF bg = hot ? th->bg_btn_hover : th->bg_card_alt;
        HBRUSH br = CreateSolidBrush(bg);
        FillRect(cd->hdc, &irc, br);
        DeleteObject(br);

        HPEN bp = CreatePen(PS_SOLID, 1, th->border_card);
        HGDIOBJ op = SelectObject(cd->hdc, bp);
        MoveToEx(cd->hdc, irc.left, irc.bottom - 1, NULL);
        LineTo(cd->hdc, irc.right, irc.bottom - 1);
        MoveToEx(cd->hdc, irc.right - 1, irc.top + 4, NULL);
        LineTo(cd->hdc, irc.right - 1, irc.bottom - 5);
        SelectObject(cd->hdc, op);
        DeleteObject(bp);

        wchar_t col_txt[64] = L"";
        HDITEMW hdi;
        memset(&hdi, 0, sizeof(hdi));
        hdi.mask = HDI_TEXT;
        hdi.pszText = col_txt;
        hdi.cchTextMax = 64;
        Header_GetItem(hdr, (int)cd->dwItemSpec, &hdi);

        SetBkMode(cd->hdc, TRANSPARENT);
        HFONT of = (HFONT)SelectObject(cd->hdc, app->font_bold);
        SetTextColor(cd->hdc, th->text_secondary);
        RECT trc = {irc.left + kc_scale(app, 8), irc.top, irc.right - kc_scale(app, 6), irc.bottom - 1};
        DrawTextW(cd->hdc, col_txt, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(cd->hdc, of);
        return CDRF_SKIPDEFAULT;
    }
    return CDRF_DODEFAULT;
}

static LRESULT CALLBACK kc_lv_subclass_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                           UINT_PTR uid, DWORD_PTR dwref) {
    (void)uid;
    const kc_gui_app_t *app = (const kc_gui_app_t *)dwref;
    switch (msg) {
        case WM_NOTIFY:
            if (app && lparam) {
                const NMHDR *nm = (const NMHDR *)lparam;
                HWND hdr = ListView_GetHeader(hwnd);
                if (hdr && nm->hwndFrom == hdr && nm->code == NM_CUSTOMDRAW) {
                    return kc_lv_header_customdraw(app, hdr, (const NMCUSTOMDRAW *)lparam);
                }
            }
            break;
        case WM_NCPAINT:
            if (app) {
                DefSubclassProc(hwnd, msg, wparam, lparam);
                HDC hdc = GetWindowDC(hwnd);
                if (hdc) {
                    RECT rc;
                    GetWindowRect(hwnd, &rc);
                    HBRUSH br = CreateSolidBrush(app->theme.border_ctrl);
                    RECT frm = {0, 0, rc.right - rc.left, rc.bottom - rc.top};
                    FrameRect(hdc, &frm, br);
                    DeleteObject(br);
                    ReleaseDC(hwnd, hdc);
                }
                return 0;
            }
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, kc_lv_subclass_proc, KC_LV_SUBCLASS_ID);
            break;
        default:
            break;
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void kc_theme_style_listview(HWND lv, kc_gui_app_t *app) {
    if (!lv || !app) {
        return;
    }
    ListView_SetExtendedListViewStyle(lv, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    ListView_SetBkColor(lv, app->theme.bg_input);
    ListView_SetTextBkColor(lv, app->theme.bg_input);
    ListView_SetTextColor(lv, app->theme.text_primary);
    kc_theme_apply_native_scrollbars(lv, app->theme.dark, false);
    SetWindowSubclass(lv, kc_lv_subclass_proc, KC_LV_SUBCLASS_ID, (DWORD_PTR)app);
}

bool kc_theme_handle_listview_customdraw(const kc_gui_app_t *app,
                                         const NMLVCUSTOMDRAW *cd,
                                         LRESULT *out_res) {
    if (!app || !cd || !out_res) {
        return false;
    }
    const kc_gui_theme_t *th = &app->theme;
    switch (cd->nmcd.dwDrawStage) {
        case CDDS_PREPAINT:
            *out_res = CDRF_NOTIFYITEMDRAW;
            return true;
        case CDDS_ITEMPREPAINT: {
            bool sel = (ListView_GetItemState(cd->nmcd.hdr.hwndFrom,
                                              (int)cd->nmcd.dwItemSpec,
                                              LVIS_SELECTED) & LVIS_SELECTED) != 0U;
            NMLVCUSTOMDRAW *mut = (NMLVCUSTOMDRAW *)(uintptr_t)cd;
            if (sel) {
                mut->clrText = th->text_primary;
                mut->clrTextBk = th->accent_soft;
            } else {
                mut->clrText = th->text_primary;
                mut->clrTextBk = ((cd->nmcd.dwItemSpec & 1U) != 0U) ? th->bg_card_alt : th->bg_input;
            }
            *out_res = CDRF_NEWFONT;
            return true;
        }
        default:
            *out_res = CDRF_DODEFAULT;
            return true;
    }
}

/* ============================================================================
 * Trackbar Custom Draw (Orange Progress Groove + Round Thumb)
 * ========================================================================== */

bool kc_theme_handle_trackbar_customdraw(const kc_gui_app_t *app,
                                         const NMCUSTOMDRAW *cd,
                                         LRESULT *out_res) {
    if (!app || !cd || !out_res) {
        return false;
    }
    const kc_gui_theme_t *th = &app->theme;
    HWND bar = cd->hdr.hwndFrom;

    if (cd->dwDrawStage == CDDS_PREPAINT) {
        RECT rc;
        GetClientRect(bar, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;
        if (w <= 8 || h <= 4) {
            *out_res = CDRF_DODEFAULT;
            return true;
        }

        HDC mem = CreateCompatibleDC(cd->hdc);
        HBITMAP bmp = CreateCompatibleBitmap(cd->hdc, w, h);
        if (!mem || !bmp) {
            if (bmp) DeleteObject(bmp);
            if (mem) DeleteDC(mem);
            *out_res = CDRF_DODEFAULT;
            return true;
        }
        HGDIOBJ obmp = SelectObject(mem, bmp);

        HBRUSH bg = CreateSolidBrush(th->bg_card);
        FillRect(mem, &rc, bg);
        DeleteObject(bg);

        bool enabled = IsWindowEnabled(bar) != FALSE;
        bool focused = (GetFocus() == bar);
        RECT ch_rc = {0, 0, 0, 0};
        SendMessageW(bar, TBM_GETCHANNELRECT, 0, (LPARAM)&ch_rc);
        int bar_h = kc_scale(app, 6);
        if (bar_h < 4) bar_h = 4;
        int mid_y = (ch_rc.bottom > ch_rc.top) ? ((ch_rc.top + ch_rc.bottom) / 2) : (h / 2);
        int ch_l = (ch_rc.right > ch_rc.left) ? ch_rc.left : kc_scale(app, 9);
        int ch_r = (ch_rc.right > ch_rc.left) ? ch_rc.right : (w - kc_scale(app, 9));
        RECT track_rc = {ch_l, mid_y - bar_h / 2, ch_r, mid_y + (bar_h + 1) / 2};

        HBRUSH tbr = CreateSolidBrush(th->bg_card_alt);
        HPEN tpen = CreatePen(PS_SOLID, 1, th->border_ctrl);
        HGDIOBJ ob = SelectObject(mem, tbr);
        HGDIOBJ op = SelectObject(mem, tpen);
        RoundRect(mem, track_rc.left, track_rc.top, track_rc.right, track_rc.bottom, bar_h, bar_h);
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(tbr);
        DeleteObject(tpen);

        int lo = (int)SendMessageW(bar, TBM_GETRANGEMIN, 0, 0);
        int hi = (int)SendMessageW(bar, TBM_GETRANGEMAX, 0, 0);
        int pos = (int)SendMessageW(bar, TBM_GETPOS, 0, 0);
        double frac = 0.0;
        if (hi > lo) {
            frac = (double)(pos - lo) / (double)(hi - lo);
            if (frac < 0.0) frac = 0.0;
            if (frac > 1.0) frac = 1.0;
        }
        int track_span = track_rc.right - track_rc.left;
        int fw = (int)((double)track_span * frac);
        if (fw > 2) {
            RECT fill_rc = {track_rc.left, track_rc.top, track_rc.left + fw, track_rc.bottom};
            COLORREF fcol = enabled ? th->accent : th->text_muted;
            HBRUSH abr = CreateSolidBrush(fcol);
            HPEN apen = CreatePen(PS_SOLID, 1, fcol);
            ob = SelectObject(mem, abr);
            op = SelectObject(mem, apen);
            RoundRect(mem, fill_rc.left, fill_rc.top, fill_rc.right, fill_rc.bottom, bar_h, bar_h);
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(abr);
            DeleteObject(apen);
        }

        int cx = track_rc.left + fw;
        int cy = mid_y;
        int r = kc_scale(app, 7);
        if (r < 6) r = 6;

        COLORREF outer = enabled ? (focused ? th->accent_hover : th->accent) : th->text_muted;
        HBRUSH obr = CreateSolidBrush(outer);
        HPEN open = CreatePen(PS_SOLID, 1, th->bg_card);
        ob = SelectObject(mem, obr);
        op = SelectObject(mem, open);
        Ellipse(mem, cx - r, cy - r, cx + r + 1, cy + r + 1);
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(obr);
        DeleteObject(open);

        int ir = kc_scale(app, 3);
        if (ir < 2) ir = 2;
        HBRUSH ibr = CreateSolidBrush(th->text_on_accent);
        HPEN ipen = CreatePen(PS_SOLID, 1, th->text_on_accent);
        ob = SelectObject(mem, ibr);
        op = SelectObject(mem, ipen);
        Ellipse(mem, cx - ir, cy - ir, cx + ir + 1, cy + ir + 1);
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(ibr);
        DeleteObject(ipen);

        if (focused && enabled) {
            RECT frc = {0, 0, w, h};
            SetBkColor(mem, th->bg_card);
            SetTextColor(mem, th->border_focus);
            DrawFocusRect(mem, &frc);
        }

        BitBlt(cd->hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, obmp);
        DeleteObject(bmp);
        DeleteDC(mem);

        *out_res = CDRF_SKIPDEFAULT;
        return true;
    }
    *out_res = CDRF_DODEFAULT;
    return true;
}

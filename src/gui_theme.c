#define COBJMACROS
#include "gui_theme.h"
#include "gui_state.h"

#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wincodec.h>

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
        /* Calm warm matte slate palette (low-glare, low-halation) */
        th->bg_canvas        = RGB(29, 31, 37);
        th->bg_header        = RGB(24, 26, 31);
        th->bg_nav           = RGB(24, 26, 31);
        th->bg_nav_active    = RGB(38, 41, 49);
        th->bg_card          = RGB(36, 39, 46);
        th->bg_card_alt      = RGB(43, 47, 56);
        th->bg_input         = RGB(26, 28, 34);
        th->bg_readonly      = RGB(31, 34, 40);

        th->bg_btn           = RGB(46, 50, 60);
        th->bg_btn_hover     = RGB(56, 61, 73);
        th->bg_btn_press     = RGB(38, 42, 50);
        th->bg_btn_disabled  = RGB(34, 37, 44);

        th->bg_hdr_btn       = RGB(35, 38, 46);
        th->bg_hdr_btn_hover = RGB(45, 49, 59);
        th->bg_hdr_btn_press = RGB(30, 33, 40);

        th->border_card      = RGB(50, 54, 65);
        th->border_ctrl      = RGB(64, 69, 82);
        th->border_focus     = RGB(232, 108, 66);

        th->accent           = RGB(232, 108, 66);
        th->accent_hover     = RGB(242, 126, 86);
        th->accent_press     = RGB(205, 90, 52);
        th->accent_soft      = RGB(54, 41, 39);
        th->accent_border    = RGB(132, 74, 58);

        th->danger_bg        = RGB(52, 33, 38);
        th->danger_hover     = RGB(66, 40, 46);
        th->danger_press     = RGB(44, 28, 32);
        th->danger_border    = RGB(122, 62, 70);
        th->danger_text      = RGB(238, 160, 165);

        th->success          = RGB(58, 196, 146);
        th->warning          = RGB(232, 182, 76);
        th->info             = RGB(88, 178, 232);

        th->text_primary     = RGB(228, 231, 238);
        th->text_secondary   = RGB(154, 161, 176);
        th->text_muted       = RGB(115, 122, 138);
        th->text_on_accent   = RGB(255, 255, 255);

        th->status_bg        = RGB(24, 26, 31);
        th->status_border    = RGB(45, 49, 59);

        th->bg_seg_track      = RGB(24, 26, 32);
        th->bg_seg_active     = RGB(64, 70, 84);
        th->border_seg_active = RGB(104, 112, 130);
    } else {
        /* Unified warm paper alabaster light palette (no harsh black header) */
        th->bg_canvas        = RGB(245, 246, 249);
        th->bg_header        = RGB(236, 238, 243);
        th->bg_nav           = RGB(236, 238, 243);
        th->bg_nav_active    = RGB(252, 253, 255);
        th->bg_card          = RGB(252, 253, 255);
        th->bg_card_alt      = RGB(241, 243, 248);
        th->bg_input         = RGB(255, 255, 255);
        th->bg_readonly      = RGB(246, 247, 250);

        th->bg_btn           = RGB(241, 243, 248);
        th->bg_btn_hover     = RGB(230, 233, 240);
        th->bg_btn_press     = RGB(219, 223, 232);
        th->bg_btn_disabled  = RGB(244, 245, 248);

        th->bg_hdr_btn       = RGB(227, 230, 238);
        th->bg_hdr_btn_hover = RGB(217, 221, 230);
        th->bg_hdr_btn_press = RGB(205, 210, 222);

        th->border_card      = RGB(222, 226, 234);
        th->border_ctrl      = RGB(198, 204, 216);
        th->border_focus     = RGB(218, 94, 52);

        th->accent           = RGB(218, 94, 52);
        th->accent_hover     = RGB(234, 110, 68);
        th->accent_press     = RGB(192, 78, 40);
        th->accent_soft      = RGB(252, 236, 230);
        th->accent_border    = RGB(236, 174, 152);

        th->danger_bg        = RGB(253, 242, 242);
        th->danger_hover     = RGB(252, 228, 228);
        th->danger_press     = RGB(249, 212, 212);
        th->danger_border    = RGB(232, 154, 154);
        th->danger_text      = RGB(178, 44, 48);

        th->success          = RGB(24, 154, 108);
        th->warning          = RGB(198, 120, 18);
        th->info             = RGB(26, 132, 202);

        th->text_primary     = RGB(30, 34, 42);
        th->text_secondary   = RGB(88, 95, 110);
        th->text_muted       = RGB(134, 141, 156);
        th->text_on_accent   = RGB(255, 255, 255);

        th->status_bg        = RGB(236, 238, 243);
        th->status_border    = RGB(220, 224, 232);

        th->bg_seg_track      = RGB(232, 235, 243);
        th->bg_seg_active     = RGB(255, 255, 255);
        th->border_seg_active = RGB(204, 210, 224);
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
    COLORREF cap = th->bg_header;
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
    } else if (_wcsicmp(cls, L"Edit") == 0 || _wcsicmp(cls, L"ListBox") == 0 ||
               _wcsicmp(cls, TRACKBAR_CLASSW) == 0) {
        if (_wcsicmp(cls, TRACKBAR_CLASSW) != 0) {
            kc_theme_apply_native_scrollbars(child, th->dark, false);
        }
        InvalidateRect(child, NULL, FALSE);
    } else if (_wcsicmp(cls, L"SysHeader32") == 0) {
        InvalidateRect(child, NULL, FALSE);
    }
    return TRUE;
}

COLORREF kc_theme_blend(COLORREF fg, COLORREF bg, int pct) {
    if (pct <= 0) return bg;
    if (pct >= 100) return fg;
    int inv = 100 - pct;
    BYTE r = (BYTE)((GetRValue(fg) * pct + GetRValue(bg) * inv + 50) / 100);
    BYTE g = (BYTE)((GetGValue(fg) * pct + GetGValue(bg) * inv + 50) / 100);
    BYTE b = (BYTE)((GetBValue(fg) * pct + GetBValue(bg) * inv + 50) / 100);
    return RGB(r, g, b);
}

bool kc_theme_aa2x_begin(kc_aa2x_t *aa, HDC ref_hdc, int w, int h, COLORREF bg) {
    if (!aa) return false;
    memset(aa, 0, sizeof(*aa));
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        return false;
    }
    int w2 = w * 2;
    int h2 = h * 2;
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w2;
    bmi.bmiHeader.biHeight = -h2;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HDC dc = CreateCompatibleDC(ref_hdc);
    HBITMAP bmp = dc ? CreateDIBSection(ref_hdc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0U) : NULL;
    if (!dc || !bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        if (dc) DeleteDC(dc);
        return false;
    }
    HGDIOBJ obmp = SelectObject(dc, bmp);
    uint32_t *px = (uint32_t *)bits;
    uint32_t fill = ((uint32_t)GetRValue(bg) << 16) |
                    ((uint32_t)GetGValue(bg) << 8) |
                    (uint32_t)GetBValue(bg);
    size_t total = (size_t)w2 * (size_t)h2;
    for (size_t i = 0U; i < total; ++i) {
        px[i] = fill;
    }
    aa->dc = dc;
    aa->bmp = bmp;
    aa->old_bmp = obmp;
    aa->px = px;
    aa->w = w;
    aa->h = h;
    return true;
}

void kc_theme_aa2x_end(kc_aa2x_t *aa, HDC dst_hdc, int dst_x, int dst_y) {
    if (!aa || !aa->dc || !aa->px) {
        return;
    }
    int w = aa->w;
    int h = aa->h;
    int w2 = w * 2;
    if (dst_hdc && w > 0 && h > 0) {
        GdiFlush();
        uint32_t stack_buf[4096];
        size_t cnt = (size_t)w * (size_t)h;
        uint32_t *out = (cnt <= 4096U) ? stack_buf : (uint32_t *)malloc(cnt * sizeof(uint32_t));
        if (out) {
            for (int y = 0; y < h; ++y) {
                const uint32_t *r0 = aa->px + (size_t)(y * 2) * (size_t)w2;
                const uint32_t *r1 = r0 + (size_t)w2;
                uint32_t *dst = out + (size_t)y * (size_t)w;
                for (int x = 0; x < w; ++x) {
                    uint32_t p00 = r0[x * 2];
                    uint32_t p01 = r0[x * 2 + 1];
                    uint32_t p10 = r1[x * 2];
                    uint32_t p11 = r1[x * 2 + 1];
                    uint32_t r = (((p00 >> 16) & 0xFFU) + ((p01 >> 16) & 0xFFU) +
                                  ((p10 >> 16) & 0xFFU) + ((p11 >> 16) & 0xFFU) + 2U) >> 2;
                    uint32_t g = (((p00 >> 8) & 0xFFU) + ((p01 >> 8) & 0xFFU) +
                                  ((p10 >> 8) & 0xFFU) + ((p11 >> 8) & 0xFFU) + 2U) >> 2;
                    uint32_t b = ((p00 & 0xFFU) + (p01 & 0xFFU) +
                                  (p10 & 0xFFU) + (p11 & 0xFFU) + 2U) >> 2;
                    dst[x] = (r << 16) | (g << 8) | b;
                }
            }
            BITMAPINFO bmi1;
            memset(&bmi1, 0, sizeof(bmi1));
            bmi1.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi1.bmiHeader.biWidth = w;
            bmi1.bmiHeader.biHeight = -h;
            bmi1.bmiHeader.biPlanes = 1;
            bmi1.bmiHeader.biBitCount = 32;
            bmi1.bmiHeader.biCompression = BI_RGB;
            SetDIBitsToDevice(dst_hdc, dst_x, dst_y, (DWORD)w, (DWORD)h,
                              0, 0, 0, (UINT)h, out, &bmi1, DIB_RGB_COLORS);
            if (out != stack_buf) {
                free(out);
            }
        }
    }
    SelectObject(aa->dc, aa->old_bmp);
    DeleteObject(aa->bmp);
    DeleteDC(aa->dc);
    memset(aa, 0, sizeof(*aa));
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

    int radius = kc_scale(app, 11);
    int pad_x = kc_scale(app, 18);
    int hdr_h = kc_scale(app, 38);

    /* Calm border-light rounded card (no drop shadow, tinted band, or repeating orange bar) */
    kc_aa2x_t aa_c;
    if (kc_theme_aa2x_begin(&aa_c, hdc, cw, ch, th->bg_canvas)) {
        HBRUSH br = CreateSolidBrush(th->bg_card);
        HPEN pen = CreatePen(PS_SOLID, 2, th->border_card);
        HGDIOBJ ob = SelectObject(aa_c.dc, br);
        HGDIOBJ op = SelectObject(aa_c.dc, pen);
        RoundRect(aa_c.dc, 1, 1, cw * 2 - 1, ch * 2 - 1, radius * 2, radius * 2);
        SelectObject(aa_c.dc, ob);
        SelectObject(aa_c.dc, op);
        DeleteObject(br);
        DeleteObject(pen);
        kc_theme_aa2x_end(&aa_c, hdc, rc->left, rc->top);
    } else {
        HBRUSH br = th->br_card ? th->br_card : CreateSolidBrush(th->bg_card);
        HPEN pen = CreatePen(PS_SOLID, 1, th->border_card);
        HGDIOBJ ob = SelectObject(hdc, br);
        HGDIOBJ op = SelectObject(hdc, pen);
        RoundRect(hdc, rc->left, rc->top, rc->right, rc->bottom, radius, radius);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        if (!th->br_card) DeleteObject(br);
        DeleteObject(pen);
    }

    SetBkMode(hdc, TRANSPARENT);
    int title_left = rc->left + pad_x;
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

    HPEN div_pen = CreatePen(PS_SOLID, 1, kc_theme_blend(th->border_card, th->bg_card, 55));
    HGDIOBJ op = SelectObject(hdc, div_pen);
    MoveToEx(hdc, rc->left + pad_x, rc->top + hdr_h, NULL);
    LineTo(hdc, rc->right - pad_x, rc->top + hdr_h);
    SelectObject(hdc, op);
    DeleteObject(div_pen);
}

/* ============================================================================
 * Owner-Draw Hover-Tracked Buttons
 * ========================================================================== */

#define KC_BTN_SUBCLASS_ID 0x4B434254ULL
#define KC_BTN_STATE_PROP  L"kc_btn_st"
#define KC_SEG_ACTIVE_PROP L"kc_seg_act"
#define KC_TOG_SUBCLASS_ID 0x4B435447ULL
#define KC_TOG_STATE_PROP  L"kc_tog_st"
#define KC_CB_SUBCLASS_ID  0x4B434342ULL
#define KC_CB_HOV_PROP     L"kc_cb_hv"
#define KC_ED_SUBCLASS_ID  0x4B434544ULL
#define KC_LV_SUBCLASS_ID  0x4B434C56ULL
#define KC_HDR_SUBCLASS_ID 0x4B434844ULL
#define KC_HDR_HOV_PROP    L"kc_hdr_hv"
#define KC_HOV_SUBCLASS_ID 0x4B434856ULL
#define KC_HOV_PROP        L"kc_hov_st"
#define KC_SL_SUBCLASS_ID  0x4B43534CULL
#define KC_SL_PROP         L"kc_sl_st"

typedef struct kc_slider_state {
    bool hover;
    bool dragging;
    bool dpi_scale;
    uint16_t min_dpi;
    uint16_t max_dpi;
} kc_slider_state_t;

static LRESULT CALLBACK kc_hover_subclass_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                               UINT_PTR uid, DWORD_PTR dwref) {
    (void)uid;
    (void)dwref;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE:
            if (!GetPropW(hwnd, KC_HOV_PROP)) {
                SetPropW(hwnd, KC_HOV_PROP, (HANDLE)(uintptr_t)1U);
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, HOVER_DEFAULT};
                TrackMouseEvent(&tme);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case WM_MOUSELEAVE:
            if (GetPropW(hwnd, KC_HOV_PROP)) {
                RemovePropW(hwnd, KC_HOV_PROP);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case WM_ENABLE:
            if (!wparam && GetPropW(hwnd, KC_HOV_PROP)) {
                RemovePropW(hwnd, KC_HOV_PROP);
            }
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case WM_NCDESTROY:
            RemovePropW(hwnd, KC_HOV_PROP);
            RemoveWindowSubclass(hwnd, kc_hover_subclass_proc, KC_HOV_SUBCLASS_ID);
            break;
        default:
            break;
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void kc_theme_attach_hover(HWND ctrl) {
    if (!ctrl) {
        return;
    }
    SetWindowSubclass(ctrl, kc_hover_subclass_proc, KC_HOV_SUBCLASS_ID, 0);
}

bool kc_theme_is_hovered(HWND ctrl) {
    return ctrl && (GetPropW(ctrl, KC_HOV_PROP) != NULL);
}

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
            RemovePropW(hwnd, KC_SEG_ACTIVE_PROP);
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

static COLORREF kc_ctrl_outer_surface(const kc_gui_app_t *app, HWND ctrl) {
    const kc_gui_theme_t *th = &app->theme;
    HWND parent = GetParent(ctrl);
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

static COLORREF kc_btn_outer_surface(const kc_gui_app_t *app, HWND btn, kc_btn_role_t role) {
    const kc_gui_theme_t *th = &app->theme;
    if (role == KC_BTN_SEG) {
        return th->bg_seg_track;
    }
    if (role == KC_BTN_HEADER || role == KC_BTN_THEME_TOGGLE || role == KC_BTN_NAV) {
        return th->bg_header;
    }
    return kc_ctrl_outer_surface(app, btn);
}

void kc_theme_set_seg_active(HWND btn, bool active) {
    if (!btn) {
        return;
    }
    bool cur = (GetPropW(btn, KC_SEG_ACTIVE_PROP) != NULL);
    if (cur == active) {
        return;
    }
    if (active) {
        SetPropW(btn, KC_SEG_ACTIVE_PROP, (HANDLE)(uintptr_t)1U);
    } else {
        RemovePropW(btn, KC_SEG_ACTIVE_PROP);
    }
    InvalidateRect(btn, NULL, FALSE);
}

void kc_theme_draw_seg_track(HDC hdc, const kc_gui_app_t *app, const RECT *track_rc, COLORREF outer_bg) {
    if (!hdc || !app || !track_rc) {
        return;
    }
    int w = track_rc->right - track_rc->left;
    int h = track_rc->bottom - track_rc->top;
    if (w < 12 || h < 10) {
        return;
    }
    const kc_gui_theme_t *th = &app->theme;
    kc_aa2x_t aa;
    if (kc_theme_aa2x_begin(&aa, hdc, w, h, outer_bg)) {
        HBRUSH br = CreateSolidBrush(th->bg_seg_track);
        HPEN pen = CreatePen(PS_SOLID, 2, th->border_card);
        HGDIOBJ ob = SelectObject(aa.dc, br);
        HGDIOBJ op = SelectObject(aa.dc, pen);
        RoundRect(aa.dc, 1, 1, w * 2 - 1, h * 2 - 1, h * 2, h * 2);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(br);
        DeleteObject(pen);
        kc_theme_aa2x_end(&aa, hdc, track_rc->left, track_rc->top);
    } else {
        HBRUSH br = CreateSolidBrush(th->bg_seg_track);
        HPEN pen = CreatePen(PS_SOLID, 1, th->border_card);
        HGDIOBJ ob = SelectObject(hdc, br);
        HGDIOBJ op = SelectObject(hdc, pen);
        RoundRect(hdc, track_rc->left, track_rc->top, track_rc->right, track_rc->bottom, h, h);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(br);
        DeleteObject(pen);
    }
}

static void kc_draw_nav_icon(const kc_gui_app_t *app, HDC hdc, int x, int y, int sz,
                             int tab_idx, COLORREF bg, COLORREF col) {
    if (sz < 10) return;
    kc_aa2x_t aa;
    if (!kc_theme_aa2x_begin(&aa, hdc, sz, sz, bg)) {
        return;
    }
    int d2 = sz * 2;
    int w = d2;
    int h = d2;
    int pw = (sz >= 20) ? 3 : 2;
    if (app && app->dpi >= 144U) pw = 3;
    HPEN pen = CreatePen(PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, pw, col);
    HBRUSH br_fill = CreateSolidBrush(col);
    HBRUSH br_bg = CreateSolidBrush(bg);
    HGDIOBJ op = SelectObject(aa.dc, pen);
    HGDIOBJ ob = SelectObject(aa.dc, GetStockObject(NULL_BRUSH));

    switch (tab_idx) {
        case 0: { /* DPI & Polling: two crisp sliders */
            int y1 = (h * 34) / 100;
            int y2 = (h * 68) / 100;
            int l = w / 8;
            int r = w - l;
            int k1 = (w * 38) / 100;
            int k2 = (w * 66) / 100;
            int kr = w / 8;
            if (kr < 3) kr = 3;
            MoveToEx(aa.dc, l, y1, NULL); LineTo(aa.dc, r, y1);
            MoveToEx(aa.dc, l, y2, NULL); LineTo(aa.dc, r, y2);
            SelectObject(aa.dc, br_bg);
            Ellipse(aa.dc, k1 - kr, y1 - kr, k1 + kr, y1 + kr);
            Ellipse(aa.dc, k2 - kr, y2 - kr, k2 + kr, y2 + kr);
            break;
        }
        case 1: { /* Sensor & Power: clean lightning pulse */
            POINT pts[6] = {
                {(w * 56) / 100, (h * 12) / 100},
                {(w * 24) / 100, (h * 54) / 100},
                {(w * 50) / 100, (h * 54) / 100},
                {(w * 44) / 100, (h * 88) / 100},
                {(w * 76) / 100, (h * 46) / 100},
                {(w * 50) / 100, (h * 46) / 100}
            };
            Polygon(aa.dc, pts, 6);
            break;
        }
        case 2: { /* Buttons: minimal mouse outline + wheel */
            int ml = (w * 24) / 100;
            int mr = (w * 76) / 100;
            int mt = (h * 12) / 100;
            int mb = (h * 88) / 100;
            RoundRect(aa.dc, ml, mt, mr, mb, mr - ml, mr - ml);
            MoveToEx(aa.dc, w / 2, mt + 2, NULL);
            LineTo(aa.dc, w / 2, (h * 42) / 100);
            MoveToEx(aa.dc, ml + 2, (h * 42) / 100, NULL);
            LineTo(aa.dc, mr - 2, (h * 42) / 100);
            break;
        }
        case 3: { /* Macros: 3 staggered timeline bars */
            int y0 = (h * 26) / 100;
            int y1 = (h * 50) / 100;
            int y2 = (h * 74) / 100;
            MoveToEx(aa.dc, (w * 14) / 100, y0, NULL); LineTo(aa.dc, (w * 64) / 100, y0);
            MoveToEx(aa.dc, (w * 32) / 100, y1, NULL); LineTo(aa.dc, (w * 86) / 100, y1);
            MoveToEx(aa.dc, (w * 14) / 100, y2, NULL); LineTo(aa.dc, (w * 52) / 100, y2);
            SelectObject(aa.dc, br_fill);
            Ellipse(aa.dc, (w * 72) / 100, y0 - 2, (w * 86) / 100, y0 + 2);
            break;
        }
        case 4: { /* Aim Lab: crosshair ring + ticks */
            int c = w / 2;
            int r = (w * 28) / 100;
            int t1 = r - 2;
            int t2 = (w * 42) / 100;
            Ellipse(aa.dc, c - r, c - r, c + r, c + r);
            MoveToEx(aa.dc, c, c - t2, NULL); LineTo(aa.dc, c, c - t1);
            MoveToEx(aa.dc, c, c + t1, NULL); LineTo(aa.dc, c, c + t2);
            MoveToEx(aa.dc, c - t2, c, NULL); LineTo(aa.dc, c - t1, c);
            MoveToEx(aa.dc, c + t1, c, NULL); LineTo(aa.dc, c + t2, c);
            break;
        }
        case 5: { /* Auto-Switch: 2x2 rounded app grid */
            int g = (w * 12) / 100;
            int s = (w * 32) / 100;
            int r = 4;
            int p0 = (w - 2 * s - g) / 2;
            int p1 = p0 + s + g;
            RoundRect(aa.dc, p0, p0, p0 + s, p0 + s, r, r);
            RoundRect(aa.dc, p1, p0, p1 + s, p0 + s, r, r);
            RoundRect(aa.dc, p0, p1, p0 + s, p1 + s, r, r);
            RoundRect(aa.dc, p1, p1, p1 + s, p1 + s, r, r);
            break;
        }
        case 6: { /* Cross-Screen: two linked displays */
            int t = (h * 26) / 100;
            int b = (h * 72) / 100;
            RoundRect(aa.dc, (w * 8) / 100, t, (w * 42) / 100, b, 4, 4);
            RoundRect(aa.dc, (w * 58) / 100, t, (w * 92) / 100, b, 4, 4);
            MoveToEx(aa.dc, (w * 42) / 100, (t + b) / 2, NULL);
            LineTo(aa.dc, (w * 58) / 100, (t + b) / 2);
            break;
        }
        default: { /* Tools: 3-bar equalizer/diagnostics */
            int b = (h * 82) / 100;
            int x0 = (w * 24) / 100;
            int x1 = w / 2;
            int x2 = (w * 76) / 100;
            MoveToEx(aa.dc, x0, b, NULL); LineTo(aa.dc, x0, (h * 44) / 100);
            MoveToEx(aa.dc, x1, b, NULL); LineTo(aa.dc, x1, (h * 20) / 100);
            MoveToEx(aa.dc, x2, b, NULL); LineTo(aa.dc, x2, (h * 36) / 100);
            break;
        }
    }

    SelectObject(aa.dc, ob);
    SelectObject(aa.dc, op);
    DeleteObject(br_bg);
    DeleteObject(br_fill);
    DeleteObject(pen);
    kc_theme_aa2x_end(&aa, hdc, x, y);
}

static void kc_draw_theme_icon(const kc_gui_app_t *app, HDC hdc, const RECT *rc,
                                 bool is_dark, COLORREF bg, COLORREF col) {
    int iw = rc->right - rc->left;
    int ih = rc->bottom - rc->top;
    kc_aa2x_t aa;
    bool use_aa = kc_theme_aa2x_begin(&aa, hdc, iw, ih, bg);
    HDC tdc = use_aa ? aa.dc : hdc;
    int s = use_aa ? 2 : 1;
    int cx = use_aa ? iw : ((rc->left + rc->right) / 2);
    int cy = use_aa ? ih : ((rc->top + rc->bottom) / 2);

    if (is_dark) {
        /* Draw Sun in dark mode (clicking switches to light) */
        int r = kc_scale(app, 4) * s;
        HBRUSH br = CreateSolidBrush(col);
        HPEN pen = CreatePen(PS_SOLID, s, col);
        HGDIOBJ ob = SelectObject(tdc, br);
        HGDIOBJ op = SelectObject(tdc, pen);
        Ellipse(tdc, cx - r, cy - r, cx + r, cy + r);
        SelectObject(tdc, ob);
        SelectObject(tdc, op);
        DeleteObject(br);
        DeleteObject(pen);

        HPEN rpen = CreatePen(PS_SOLID, (kc_scale(app, 1) > 1 ? kc_scale(app, 1) : 1) * s, col);
        op = SelectObject(tdc, rpen);
        int d1 = r + kc_scale(app, 2) * s;
        int d2 = r + kc_scale(app, 4) * s + (s > 1 ? 1 : 0);
        int c1 = (d1 * 71) / 100;
        int c2 = (d2 * 71) / 100;
        MoveToEx(tdc, cx - d2, cy, NULL); LineTo(tdc, cx - d1, cy);
        MoveToEx(tdc, cx + d1, cy, NULL); LineTo(tdc, cx + d2, cy);
        MoveToEx(tdc, cx, cy - d2, NULL); LineTo(tdc, cx, cy - d1);
        MoveToEx(tdc, cx, cy + d1, NULL); LineTo(tdc, cx, cy + d2);
        MoveToEx(tdc, cx - c2, cy - c2, NULL); LineTo(tdc, cx - c1, cy - c1);
        MoveToEx(tdc, cx + c1, cy - c1, NULL); LineTo(tdc, cx + c2, cy - c2);
        MoveToEx(tdc, cx - c2, cy + c2, NULL); LineTo(tdc, cx - c1, cy + c1);
        MoveToEx(tdc, cx + c1, cy + c1, NULL); LineTo(tdc, cx + c2, cy + c2);
        SelectObject(tdc, op);
        DeleteObject(rpen);
    } else {
        /* Draw Crescent Moon on light mode */
        int r = kc_scale(app, 6) * s;
        int off_x = (r * 35) / 100;
        int off_y = kc_scale(app, 2) * s;
        HBRUSH br = CreateSolidBrush(col);
        HPEN pen = CreatePen(PS_SOLID, 1, col);
        HGDIOBJ ob = SelectObject(tdc, br);
        HGDIOBJ op = SelectObject(tdc, pen);
        Ellipse(tdc, cx - r, cy - r, cx + r, cy + r);
        SelectObject(tdc, ob);
        SelectObject(tdc, op);
        DeleteObject(br);
        DeleteObject(pen);

        HBRUSH cbr = CreateSolidBrush(bg);
        HPEN cpen = CreatePen(PS_SOLID, 1, bg);
        ob = SelectObject(tdc, cbr);
        op = SelectObject(tdc, cpen);
        Ellipse(tdc, cx - off_x, cy - r - off_y, cx + r + kc_scale(app, 3) * s, cy + r - off_y / 2);
        SelectObject(tdc, ob);
        SelectObject(tdc, op);
        DeleteObject(cbr);
        DeleteObject(cpen);
    }
    if (use_aa) {
        kc_theme_aa2x_end(&aa, hdc, rc->left, rc->top);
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
        COLORREF fill = active ? th->bg_nav_active
                               : (pressed ? kc_theme_blend(th->bg_nav_active, th->bg_header, 80)
                                          : (hover ? kc_theme_blend(th->bg_nav_active, th->bg_header, 58)
                                                   : th->bg_header));
        COLORREF pill_bd = active ? (th->dark ? kc_theme_blend(th->border_ctrl, th->bg_nav_active, 55)
                                              : th->border_card)
                                  : fill;
        if (hover || active || pressed) {
            int px0 = kc_scale(app, 10);
            int py0 = kc_scale(app, 2);
            int pw_p = w - 2 * px0;
            int ph_p = h - 2 * py0;
            int rad_p = kc_scale(app, 8);
            kc_aa2x_t aa_nav;
            if (pw_p > 4 && ph_p > 4 && kc_theme_aa2x_begin(&aa_nav, dis->hDC, pw_p, ph_p, th->bg_header)) {
                HBRUSH pbr = CreateSolidBrush(fill);
                HPEN ppen = CreatePen(PS_SOLID, active ? 2 : 1, pill_bd);
                HGDIOBJ ob = SelectObject(aa_nav.dc, pbr);
                HGDIOBJ op = SelectObject(aa_nav.dc, ppen);
                RoundRect(aa_nav.dc, 1, 1, pw_p * 2 - 1, ph_p * 2 - 1, rad_p * 2, rad_p * 2);
                SelectObject(aa_nav.dc, ob);
                SelectObject(aa_nav.dc, op);
                DeleteObject(pbr);
                DeleteObject(ppen);
                kc_theme_aa2x_end(&aa_nav, mem, px0, py0);
            } else {
                RECT pill = {px0, py0, w - px0, h - py0};
                HBRUSH pbr = CreateSolidBrush(fill);
                HPEN ppen = CreatePen(PS_SOLID, 1, pill_bd);
                HGDIOBJ ob = SelectObject(mem, pbr);
                HGDIOBJ op = SelectObject(mem, ppen);
                RoundRect(mem, pill.left, pill.top, pill.right, pill.bottom, rad_p, rad_p);
                SelectObject(mem, ob);
                SelectObject(mem, op);
                DeleteObject(pbr);
                DeleteObject(ppen);
            }
        }
        if (active) {
            int bar_w = kc_scale(app, 3);
            if (bar_w < 3) bar_w = 3;
            int bar_h = kc_scale(app, 16);
            int bx = kc_scale(app, 10);
            int by = (h - bar_h) / 2;
            HBRUSH abr = CreateSolidBrush(th->accent);
            HPEN apen = CreatePen(PS_SOLID, 1, th->accent);
            HGDIOBJ ob = SelectObject(mem, abr);
            HGDIOBJ op = SelectObject(mem, apen);
            RoundRect(mem, bx, by, bx + bar_w, by + bar_h, bar_w, bar_w);
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(abr);
            DeleteObject(apen);
        }

        int icon_sz = kc_scale(app, 16);
        int icon_x = kc_scale(app, 20);
        int icon_y = (h - icon_sz) / 2;
        COLORREF ic_col = active ? th->accent : (hover ? th->text_primary : th->text_secondary);
        kc_draw_nav_icon(app, mem, icon_x, icon_y, icon_sz, tab_idx,
                         (hover || active || pressed) ? fill : th->bg_header, ic_col);

        wchar_t txt[64] = L"";
        GetWindowTextW(dis->hwndItem, txt, 64);
        SetBkMode(mem, TRANSPARENT);
        HFONT of = (HFONT)SelectObject(mem, active ? app->font_bold : app->font_ui);
        SetTextColor(mem, active ? th->text_primary : (hover ? th->text_primary : th->text_secondary));
        RECT trc = {icon_x + icon_sz + kc_scale(app, 10), 0, w - kc_scale(app, 14), h};
        DrawTextW(mem, txt, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(mem, of);
        if (focused && !disabled && (dis->itemState & ODS_NOFOCUSRECT) == 0U) {
            RECT frc = {kc_scale(app, 12), kc_scale(app, 4), w - kc_scale(app, 12), h - kc_scale(app, 4)};
            DrawFocusRect(mem, &frc);
        }

        BitBlt(dis->hDC, rc->left, rc->top, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, obmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        return true;
    }

    if (role == KC_BTN_SEG) {
        bool seg_active = (GetPropW(dis->hwndItem, KC_SEG_ACTIVE_PROP) != NULL);
        COLORREF fill = seg_active
            ? th->bg_seg_active
            : (pressed ? th->bg_nav_active
                       : (hover ? th->bg_nav_active : th->bg_seg_track));
        COLORREF bd_seg = seg_active ? th->border_seg_active : fill;
        if (focused && !disabled && !seg_active) {
            bd_seg = th->border_focus;
        }
        HWND parent = GetParent(dis->hwndItem);
        int pidx = parent ? GetDlgCtrlID(parent) : -1;
        bool has_track = (pidx >= 0 && pidx < KC_GUI_TAB_COUNT && app->page_has_seg_track[pidx]);
        COLORREF page_bg = (has_track && app->page_seg_in_card[pidx]) ? th->bg_card : th->bg_canvas;
        RECT tr = {0, 0, w, h};
        if (has_track) {
            tr = app->page_seg_track[pidx];
            MapWindowPoints(parent, dis->hwndItem, (POINT *)&tr, 2);
        }
        int tr_h = tr.bottom - tr.top;
        bool draw_pill = seg_active || hover || pressed || (focused && !disabled);
        int rad_s = h;
        kc_aa2x_t aa_seg;
        if (kc_theme_aa2x_begin(&aa_seg, dis->hDC, w, h, has_track ? page_bg : th->bg_seg_track)) {
            if (has_track && tr_h >= 10) {
                HBRUSH tbr = CreateSolidBrush(th->bg_seg_track);
                HPEN tpen = CreatePen(PS_SOLID, 2, th->border_card);
                HGDIOBJ otb = SelectObject(aa_seg.dc, tbr);
                HGDIOBJ otp = SelectObject(aa_seg.dc, tpen);
                RoundRect(aa_seg.dc, tr.left * 2 + 1, tr.top * 2 + 1,
                          tr.right * 2 - 1, tr.bottom * 2 - 1, tr_h * 2, tr_h * 2);
                SelectObject(aa_seg.dc, otb);
                SelectObject(aa_seg.dc, otp);
                DeleteObject(tbr);
                DeleteObject(tpen);
            }
            if (draw_pill) {
                HBRUSH sbr = CreateSolidBrush(fill);
                HPEN spen = CreatePen(PS_SOLID, 2, bd_seg);
                HGDIOBJ ob = SelectObject(aa_seg.dc, sbr);
                HGDIOBJ op = SelectObject(aa_seg.dc, spen);
                RoundRect(aa_seg.dc, 1, 1, w * 2 - 1, h * 2 - 1, rad_s * 2, rad_s * 2);
                SelectObject(aa_seg.dc, ob);
                SelectObject(aa_seg.dc, op);
                DeleteObject(sbr);
                DeleteObject(spen);
            }
            kc_theme_aa2x_end(&aa_seg, mem, 0, 0);
        } else {
            HBRUSH bg_br = CreateSolidBrush(has_track ? page_bg : th->bg_seg_track);
            FillRect(mem, &lrc, bg_br);
            DeleteObject(bg_br);
            if (has_track && tr_h >= 10) {
                HBRUSH tbr = CreateSolidBrush(th->bg_seg_track);
                HPEN tpen = CreatePen(PS_SOLID, 1, th->border_card);
                HGDIOBJ otb = SelectObject(mem, tbr);
                HGDIOBJ otp = SelectObject(mem, tpen);
                RoundRect(mem, tr.left, tr.top, tr.right, tr.bottom, tr_h, tr_h);
                SelectObject(mem, otb);
                SelectObject(mem, otp);
                DeleteObject(tbr);
                DeleteObject(tpen);
            }
            if (draw_pill) {
                HBRUSH sbr = CreateSolidBrush(fill);
                HPEN spen = CreatePen(PS_SOLID, 1, bd_seg);
                HGDIOBJ ob = SelectObject(mem, sbr);
                HGDIOBJ op = SelectObject(mem, spen);
                RoundRect(mem, 0, 0, w, h, rad_s, rad_s);
                SelectObject(mem, ob);
                SelectObject(mem, op);
                DeleteObject(sbr);
                DeleteObject(spen);
            }
        }

        wchar_t stxt[96] = L"";
        GetWindowTextW(dis->hwndItem, stxt, 96);
        SetBkMode(mem, TRANSPARENT);
        HFONT of = (HFONT)SelectObject(mem, seg_active ? app->font_bold : app->font_ui);
        SetTextColor(mem, seg_active
                              ? (th->dark ? RGB(244, 246, 250) : RGB(24, 28, 36))
                              : (hover ? th->text_primary : th->text_secondary));
        RECT trc = {kc_scale(app, 6), 0, w - kc_scale(app, 6), h};
        DrawTextW(mem, stxt, -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(mem, of);

        if (focused && !disabled && (dis->itemState & ODS_NOFOCUSRECT) == 0U) {
            RECT frc = {kc_scale(app, 6), kc_scale(app, 4), w - kc_scale(app, 6), h - kc_scale(app, 4)};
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
        case KC_BTN_TONAL:
            if (disabled) {
                bg = th->bg_btn_disabled;
                bd = th->border_card;
                fg = th->text_muted;
            } else {
                bg = pressed ? kc_theme_blend(th->accent, th->bg_card, 28)
                             : (hover ? kc_theme_blend(th->accent, th->bg_card, 20)
                                      : th->accent_soft);
                bd = hover ? th->accent : th->accent_border;
                fg = th->dark ? RGB(246, 146, 110) : th->accent_press;
            }
            break;
        case KC_BTN_HEADER:
        case KC_BTN_THEME_TOGGLE:
            if (disabled) {
                bg = th->bg_header;
                bd = th->border_card;
                fg = th->text_muted;
            } else {
                bg = pressed ? th->bg_hdr_btn_press : (hover ? th->bg_hdr_btn_hover : th->bg_hdr_btn);
                bd = hover ? th->border_ctrl : th->border_card;
                fg = th->text_primary;
            }
            break;
        case KC_BTN_SUBTLE:
            if (disabled) {
                bg = th->bg_btn_disabled;
                bd = th->border_card;
                fg = th->text_muted;
            } else {
                bg = pressed ? th->bg_btn_press : (hover ? th->bg_btn_hover : th->bg_card_alt);
                bd = hover ? kc_theme_blend(th->text_secondary, th->border_ctrl, 45) : th->border_ctrl;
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
                bd = hover ? kc_theme_blend(th->text_secondary, th->border_ctrl, 45) : th->border_ctrl;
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
    kc_aa2x_t aa_btn;
    if (kc_theme_aa2x_begin(&aa_btn, dis->hDC, w, h, outer_col)) {
        HBRUSH fbr = CreateSolidBrush(bg);
        HPEN fpen = CreatePen(PS_SOLID, bd_w * 2, bd);
        HGDIOBJ ob = SelectObject(aa_btn.dc, fbr);
        HGDIOBJ op = SelectObject(aa_btn.dc, fpen);
        RoundRect(aa_btn.dc, bd_w, bd_w, w * 2 - bd_w, h * 2 - bd_w, rad * 2, rad * 2);
        SelectObject(aa_btn.dc, ob);
        SelectObject(aa_btn.dc, op);
        DeleteObject(fbr);
        DeleteObject(fpen);
        kc_theme_aa2x_end(&aa_btn, mem, 0, 0);
    } else {
        HBRUSH fbr = CreateSolidBrush(bg);
        HPEN fpen = CreatePen(PS_SOLID, bd_w, bd);
        HGDIOBJ ob = SelectObject(mem, fbr);
        HGDIOBJ op = SelectObject(mem, fpen);
        RoundRect(mem, 0, 0, w, h, rad, rad);
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(fbr);
        DeleteObject(fpen);
    }

    if (role == KC_BTN_THEME_TOGGLE) {
        int ic_sz = kc_scale(app, 18);
        if (w >= kc_scale(app, 58)) {
            int ix = kc_scale(app, 10);
            int iy = (h - ic_sz) / 2;
            RECT irc = {ix, iy, ix + ic_sz, iy + ic_sz};
            kc_draw_theme_icon(app, mem, &irc, th->dark, bg,
                               th->dark ? RGB(236, 188, 86) : RGB(84, 96, 122));
            SetBkMode(mem, TRANSPARENT);
            HFONT of = (HFONT)SelectObject(mem, app->font_small);
            SetTextColor(mem, fg);
            RECT trc = {ix + ic_sz + kc_scale(app, 4), 0, w - kc_scale(app, 8), h};
            DrawTextW(mem, th->dark ? L"Light" : L"Dark", -1, &trc,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(mem, of);
        } else {
            kc_draw_theme_icon(app, mem, &lrc, th->dark, bg,
                               th->dark ? RGB(236, 188, 86) : RGB(84, 96, 122));
        }
    } else {
        wchar_t txt[128] = L"";
        GetWindowTextW(dis->hwndItem, txt, 128);
        SetBkMode(mem, TRANSPARENT);
        HFONT use_font = (role == KC_BTN_PRIMARY || role == KC_BTN_TONAL) ? app->font_bold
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

typedef struct kc_toggle_state {
    bool checked;
    bool hover;
    bool pressed;
    bool pressed_inside;
} kc_toggle_state_t;

static bool kc_is_radio_button_hwnd(HWND hwnd) {
    wchar_t cls[16] = L"";
    if (!hwnd || GetClassNameW(hwnd, cls, 16) <= 0 || _wcsicmp(cls, L"BUTTON") != 0) {
        return false;
    }
    LONG_PTR btype = GetWindowLongPtrW(hwnd, GWL_STYLE) & BS_TYPEMASK;
    return (btype == BS_AUTORADIOBUTTON || btype == BS_RADIOBUTTON);
}

static void kc_toggle_activate(HWND hwnd, kc_toggle_state_t *st) {
    LONG_PTR btype = GetWindowLongPtrW(hwnd, GWL_STYLE) & BS_TYPEMASK;
    if (btype == BS_AUTOCHECKBOX) {
        st->checked = !st->checked;
        InvalidateRect(hwnd, NULL, FALSE);
        UpdateWindow(hwnd);
    } else if (btype == BS_AUTORADIOBUTTON) {
        HWND start = hwnd;
        HWND cur = hwnd;
        while (cur && (GetWindowLongPtrW(cur, GWL_STYLE) & WS_GROUP) == 0) {
            HWND prev = GetWindow(cur, GW_HWNDPREV);
            if (!prev) {
                break;
            }
            start = prev;
            cur = prev;
        }
        cur = start;
        while (cur) {
            if (cur != start && (GetWindowLongPtrW(cur, GWL_STYLE) & WS_GROUP) != 0) {
                break;
            }
            if (cur != hwnd && kc_is_radio_button_hwnd(cur)) {
                SendMessageW(cur, BM_SETCHECK, BST_UNCHECKED, 0);
            }
            cur = GetWindow(cur, GW_HWNDNEXT);
        }
        st->checked = true;
        InvalidateRect(hwnd, NULL, FALSE);
        UpdateWindow(hwnd);
    }
    if (IsWindow(hwnd)) {
        HWND parent = GetParent(hwnd);
        if (parent) {
            SendMessageW(parent, WM_COMMAND,
                         MAKEWPARAM((WORD)GetDlgCtrlID(hwnd), BN_CLICKED), (LPARAM)hwnd);
        }
    }
}

static LRESULT CALLBACK kc_toggle_subclass_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                                UINT_PTR uid, DWORD_PTR dwref) {
    (void)uid;
    const kc_gui_app_t *app = (const kc_gui_app_t *)dwref;
    kc_toggle_state_t *st = (kc_toggle_state_t *)GetPropW(hwnd, KC_TOG_STATE_PROP);
    if (!st && msg != WM_NCDESTROY) {
        return DefSubclassProc(hwnd, msg, wparam, lparam);
    }
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case BM_GETCHECK:
            return st->checked ? BST_CHECKED : BST_UNCHECKED;
        case BM_SETCHECK: {
            bool next = (wparam == BST_CHECKED);
            if (st->checked != next) {
                st->checked = next;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case BM_CLICK:
            if (IsWindowEnabled(hwnd)) {
                kc_toggle_activate(hwnd, st);
            }
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            if (!IsWindowEnabled(hwnd)) {
                return 0;
            }
            SetFocus(hwnd);
            SetCapture(hwnd);
            st->pressed = true;
            st->pressed_inside = true;
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case WM_MOUSEMOVE:
            if (!st->hover) {
                st->hover = true;
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, HOVER_DEFAULT};
                TrackMouseEvent(&tme);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            if (st->pressed) {
                POINT pt = {(short)LOWORD(lparam), (short)HIWORD(lparam)};
                RECT rc;
                GetClientRect(hwnd, &rc);
                bool inside = PtInRect(&rc, pt) != FALSE;
                if (inside != st->pressed_inside) {
                    st->pressed_inside = inside;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            return 0;
        case WM_MOUSELEAVE:
            if (st->hover) {
                st->hover = false;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_LBUTTONUP:
            if (st->pressed) {
                POINT pt = {(short)LOWORD(lparam), (short)HIWORD(lparam)};
                RECT rc;
                GetClientRect(hwnd, &rc);
                bool inside = PtInRect(&rc, pt) != FALSE;
                st->pressed = false;
                st->pressed_inside = false;
                if (GetCapture() == hwnd) {
                    ReleaseCapture();
                }
                if (inside && IsWindowEnabled(hwnd)) {
                    kc_toggle_activate(hwnd, st);
                } else {
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            return 0;
        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
            if (st->pressed || st->pressed_inside) {
                st->pressed = false;
                st->pressed_inside = false;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return (msg == WM_CAPTURECHANGED) ? 0 : DefWindowProcW(hwnd, msg, wparam, lparam);
        case WM_KEYDOWN:
            if (wparam == VK_SPACE && IsWindowEnabled(hwnd)) {
                if (!st->pressed) {
                    st->pressed = true;
                    st->pressed_inside = true;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }
            break;
        case WM_KEYUP:
            if (wparam == VK_SPACE) {
                if (st->pressed) {
                    st->pressed = false;
                    st->pressed_inside = false;
                    if (IsWindowEnabled(hwnd)) {
                        kc_toggle_activate(hwnd, st);
                    } else {
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }
            break;
        case WM_SETFOCUS:
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case WM_KILLFOCUS:
            st->pressed = false;
            st->pressed_inside = false;
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case WM_ENABLE: {
            if (!wparam) {
                st->hover = false;
                st->pressed = false;
                st->pressed_inside = false;
                if (GetCapture() == hwnd) {
                    ReleaseCapture();
                }
            }
            LRESULT lr = DefWindowProcW(hwnd, msg, wparam, lparam);
            InvalidateRect(hwnd, NULL, FALSE);
            return lr;
        }
        case WM_SETTEXT: {
            LRESULT lr = DefWindowProcW(hwnd, msg, wparam, lparam);
            InvalidateRect(hwnd, NULL, FALSE);
            return lr;
        }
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
            COLORREF outer_bg = kc_ctrl_outer_surface(app, hwnd);
            HBRUSH bg_br = CreateSolidBrush(outer_bg);
            FillRect(mem, &rc, bg_br);
            DeleteObject(bg_br);

            LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
            bool is_radio = ((style & BS_TYPEMASK) == BS_AUTORADIOBUTTON ||
                             (style & BS_TYPEMASK) == BS_RADIOBUTTON);
            bool checked = st->checked;
            bool enabled = IsWindowEnabled(hwnd) != FALSE;
            bool hover = st->hover;
            bool pressed_vis = st->pressed && st->pressed_inside;
            bool focus = (GetFocus() == hwnd);

            int box = kc_scale(app, 16);
            int bx = kc_scale(app, 2);
            int by = (h - box) / 2;
            RECT box_rc = {bx, by, bx + box, by + box};

            COLORREF ind_fill = checked
                ? (enabled ? (pressed_vis ? th->accent_press : (hover ? th->accent_hover : th->accent))
                           : th->text_muted)
                : (pressed_vis && enabled ? th->bg_card_alt : th->bg_input);
            COLORREF ind_bd = checked ? ind_fill
                            : ((hover || focus) && enabled ? th->accent : th->border_ctrl);

            int isz = box + 4;
            int iw = isz;
            int ih = isz;
            kc_aa2x_t aa_ind;
            if (kc_theme_aa2x_begin(&aa_ind, hdc, iw, ih, outer_bg)) {
                int ox = 4;
                int oy = 4;
                int bs = box * 2;
                if (hover && enabled) {
                    COLORREF glow = kc_theme_blend(th->accent, outer_bg, 18);
                    HBRUSH gbr = CreateSolidBrush(glow);
                    HPEN gpen = CreatePen(PS_SOLID, 1, glow);
                    HGDIOBJ ob = SelectObject(aa_ind.dc, gbr);
                    HGDIOBJ op = SelectObject(aa_ind.dc, gpen);
                    if (is_radio) {
                        Ellipse(aa_ind.dc, 0, 0, iw * 2, ih * 2);
                    } else {
                        RoundRect(aa_ind.dc, 0, 0, iw * 2, ih * 2, kc_scale(app, 10), kc_scale(app, 10));
                    }
                    SelectObject(aa_ind.dc, ob);
                    SelectObject(aa_ind.dc, op);
                    DeleteObject(gbr);
                    DeleteObject(gpen);
                }
                HBRUSH ibr = CreateSolidBrush(ind_fill);
                HPEN ipen = CreatePen(PS_SOLID, 2, ind_bd);
                HGDIOBJ ob = SelectObject(aa_ind.dc, ibr);
                HGDIOBJ op = SelectObject(aa_ind.dc, ipen);
                if (is_radio) {
                    Ellipse(aa_ind.dc, ox, oy, ox + bs, oy + bs);
                } else {
                    RoundRect(aa_ind.dc, ox, oy, ox + bs, oy + bs,
                              kc_scale(app, 8), kc_scale(app, 8));
                }
                SelectObject(aa_ind.dc, ob);
                SelectObject(aa_ind.dc, op);
                DeleteObject(ibr);
                DeleteObject(ipen);

                if (checked) {
                    if (is_radio) {
                        int ins = kc_scale(app, 10);
                        HBRUSH dbr = CreateSolidBrush(th->text_on_accent);
                        HPEN dpen = CreatePen(PS_SOLID, 1, th->text_on_accent);
                        ob = SelectObject(aa_ind.dc, dbr);
                        op = SelectObject(aa_ind.dc, dpen);
                        Ellipse(aa_ind.dc, ox + ins, oy + ins, ox + bs - ins, oy + bs - ins);
                        SelectObject(aa_ind.dc, ob);
                        SelectObject(aa_ind.dc, op);
                        DeleteObject(dbr);
                        DeleteObject(dpen);
                    } else {
                        int pen_w = kc_scale(app, 4);
                        if (pen_w < 3) pen_w = 3;
                        HPEN cpen = CreatePen(PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, pen_w, th->text_on_accent);
                        op = SelectObject(aa_ind.dc, cpen);
                        POINT pts[3] = {
                            {ox + (bs * 22) / 100, oy + (bs * 52) / 100},
                            {ox + (bs * 42) / 100, oy + (bs * 72) / 100},
                            {ox + (bs * 78) / 100, oy + (bs * 28) / 100}
                        };
                        Polyline(aa_ind.dc, pts, 3);
                        SelectObject(aa_ind.dc, op);
                        DeleteObject(cpen);
                    }
                }
                kc_theme_aa2x_end(&aa_ind, mem, bx - 2, by - 2);
            } else {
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
                SetBkColor(mem, outer_bg);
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
            RemovePropW(hwnd, KC_TOG_STATE_PROP);
            free(st);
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
    if (GetPropW(ctrl, KC_TOG_STATE_PROP) != NULL) {
        return;
    }
    kc_toggle_state_t *st = (kc_toggle_state_t *)calloc(1U, sizeof(*st));
    if (!st) {
        return;
    }
    st->checked = (SendMessageW(ctrl, BM_GETCHECK, 0, 0) == BST_CHECKED);
    SetPropW(ctrl, KC_TOG_STATE_PROP, (HANDLE)st);
    if (!SetWindowSubclass(ctrl, kc_toggle_subclass_proc, KC_TOG_SUBCLASS_ID, (DWORD_PTR)app)) {
        RemovePropW(ctrl, KC_TOG_STATE_PROP);
        free(st);
    }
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

            COLORREF outer_bg = kc_ctrl_outer_surface(app, hwnd);
            HBRUSH pbg = CreateSolidBrush(outer_bg);
            FillRect(mem, &rc, pbg);
            DeleteObject(pbg);

            COLORREF fill = enabled ? th->bg_input : th->bg_btn_disabled;
            COLORREF bd = !enabled ? th->border_card : (focus ? th->border_focus
                            : (hover ? kc_theme_blend(th->text_secondary, th->border_ctrl, 45) : th->border_ctrl));
            int rad = kc_scale(app, 6);
            int arrow_area = kc_scale(app, 22);
            kc_aa2x_t aa_cb;
            if (kc_theme_aa2x_begin(&aa_cb, hdc, w, h, outer_bg)) {
                HBRUSH fbr = CreateSolidBrush(fill);
                HPEN fpen = CreatePen(PS_SOLID, focus && enabled ? 3 : 2, bd);
                HGDIOBJ ob = SelectObject(aa_cb.dc, fbr);
                HGDIOBJ op = SelectObject(aa_cb.dc, fpen);
                RoundRect(aa_cb.dc, 1, 1, w * 2 - 1, h * 2 - 1, rad * 2, rad * 2);
                SelectObject(aa_cb.dc, ob);
                SelectObject(aa_cb.dc, op);
                DeleteObject(fbr);
                DeleteObject(fpen);

                int ax = (w - arrow_area / 2 - kc_scale(app, 2)) * 2;
                int ay = (h / 2 - kc_scale(app, 2)) * 2;
                int aw = kc_scale(app, 4) * 2;
                int ah = kc_scale(app, 4) * 2;
                HPEN cpen = CreatePen(PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND,
                                      kc_scale(app, 3) > 3 ? kc_scale(app, 3) : 3,
                                      enabled ? (hover || focus ? th->accent : th->text_secondary) : th->text_muted);
                op = SelectObject(aa_cb.dc, cpen);
                POINT chev[3] = {{ax - aw, ay}, {ax, ay + ah}, {ax + aw, ay}};
                Polyline(aa_cb.dc, chev, 3);
                SelectObject(aa_cb.dc, op);
                DeleteObject(cpen);
                kc_theme_aa2x_end(&aa_cb, mem, 0, 0);
            } else {
                HBRUSH fbr = CreateSolidBrush(fill);
                HPEN fpen = CreatePen(PS_SOLID, 1, bd);
                HGDIOBJ ob = SelectObject(mem, fbr);
                HGDIOBJ op = SelectObject(mem, fpen);
                RoundRect(mem, 0, 0, w, h, rad, rad);
                SelectObject(mem, ob);
                SelectObject(mem, op);
                DeleteObject(fbr);
                DeleteObject(fpen);
            }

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
            RECT trc = {kc_scale(app, 8), 0, w - arrow_area, h};
            DrawTextW(mem, txt, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            SelectObject(mem, of);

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

static LRESULT CALLBACK kc_hdr_subclass_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                             UINT_PTR uid, DWORD_PTR dwref) {
    (void)uid;
    const kc_gui_app_t *app = (const kc_gui_app_t *)dwref;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE: {
            HDHITTESTINFO hti;
            memset(&hti, 0, sizeof(hti));
            hti.pt.x = (int)(short)LOWORD(lparam);
            hti.pt.y = (int)(short)HIWORD(lparam);
            int idx = (int)SendMessageW(hwnd, HDM_HITTEST, 0, (LPARAM)&hti);
            intptr_t cur = (idx >= 0 && (hti.flags & HHT_ONHEADER) != 0U) ? (intptr_t)(idx + 1) : 0;
            intptr_t prev = (intptr_t)GetPropW(hwnd, KC_HDR_HOV_PROP);
            if (cur != prev) {
                if (cur) {
                    SetPropW(hwnd, KC_HDR_HOV_PROP, (HANDLE)cur);
                    TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, HOVER_DEFAULT};
                    TrackMouseEvent(&tme);
                } else {
                    RemovePropW(hwnd, KC_HDR_HOV_PROP);
                }
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        }
        case WM_MOUSELEAVE:
            if (GetPropW(hwnd, KC_HDR_HOV_PROP)) {
                RemovePropW(hwnd, KC_HDR_HOV_PROP);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case WM_PAINT: {
            if (!app) break;
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT hrc;
            GetClientRect(hwnd, &hrc);
            int w = hrc.right - hrc.left;
            int h = hrc.bottom - hrc.top;
            if (w <= 0 || h <= 0) {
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

            /* Fill entire header width including empty tail above scrollbar */
            HBRUSH bg = CreateSolidBrush(th->bg_card_alt);
            FillRect(mem, &hrc, bg);
            DeleteObject(bg);

            intptr_t hov_col = (intptr_t)GetPropW(hwnd, KC_HDR_HOV_PROP) - 1;
            int cnt = Header_GetItemCount(hwnd);
            HPEN bp = CreatePen(PS_SOLID, 1, th->border_card);
            HGDIOBJ op = SelectObject(mem, bp);
            HFONT of = (HFONT)SelectObject(mem, app->font_bold);
            SetBkMode(mem, TRANSPARENT);
            SetTextColor(mem, th->text_secondary);

            for (int i = 0; i < cnt; ++i) {
                RECT irc;
                if (!Header_GetItemRect(hwnd, i, &irc)) {
                    continue;
                }
                if (i == (int)hov_col) {
                    HBRUSH hbr = CreateSolidBrush(th->bg_btn_hover);
                    FillRect(mem, &irc, hbr);
                    DeleteObject(hbr);
                }
                if (irc.right > 0 && irc.right <= w) {
                    MoveToEx(mem, irc.right - 1, irc.top + kc_scale(app, 5), NULL);
                    LineTo(mem, irc.right - 1, irc.bottom - kc_scale(app, 5));
                }
                wchar_t col_txt[64] = L"";
                HDITEMW hdi;
                memset(&hdi, 0, sizeof(hdi));
                hdi.mask = HDI_TEXT;
                hdi.pszText = col_txt;
                hdi.cchTextMax = 64;
                Header_GetItem(hwnd, i, &hdi);
                RECT trc = {irc.left + kc_scale(app, 8), irc.top, irc.right - kc_scale(app, 6), irc.bottom - 1};
                if (trc.right > trc.left) {
                    DrawTextW(mem, col_txt, -1, &trc,
                              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                }
            }

            MoveToEx(mem, 0, h - 1, NULL);
            LineTo(mem, w, h - 1);
            SelectObject(mem, of);
            SelectObject(mem, op);
            DeleteObject(bp);

            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, obmp);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            RemovePropW(hwnd, KC_HDR_HOV_PROP);
            RemoveWindowSubclass(hwnd, kc_hdr_subclass_proc, KC_HDR_SUBCLASS_ID);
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
    HWND hdr = ListView_GetHeader(lv);
    if (hdr) {
        SetWindowSubclass(hdr, kc_hdr_subclass_proc, KC_HDR_SUBCLASS_ID, (DWORD_PTR)app);
    }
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

/* ============================================================================
 * 2x Anti-Aliased Subclassed Slider (Replaces Partial-Redraw Native Trackbar)
 * ========================================================================== */

static int kc_sl_pos_from_x(HWND hwnd, const kc_gui_app_t *app, int mx) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int pad = kc_scale(app, 12);
    int span = w - 2 * pad;
    int lo = (int)SendMessageW(hwnd, TBM_GETRANGEMIN, 0, 0);
    int hi = (int)SendMessageW(hwnd, TBM_GETRANGEMAX, 0, 0);
    if (hi <= lo) return lo;
    if (span <= 1) return lo;
    double frac = (double)(mx - pad) / (double)span;
    if (frac < 0.0) frac = 0.0;
    if (frac > 1.0) frac = 1.0;
    return lo + (int)(frac * (double)(hi - lo) + 0.5);
}

static void kc_sl_apply_and_notify(HWND hwnd, int new_pos, WORD code) {
    int lo = (int)SendMessageW(hwnd, TBM_GETRANGEMIN, 0, 0);
    int hi = (int)SendMessageW(hwnd, TBM_GETRANGEMAX, 0, 0);
    if (new_pos < lo) new_pos = lo;
    if (new_pos > hi) new_pos = hi;
    DefSubclassProc(hwnd, TBM_SETPOS, FALSE, (LPARAM)new_pos);
    InvalidateRect(hwnd, NULL, FALSE);
    HWND parent = GetParent(hwnd);
    if (parent) {
        SendMessageW(parent, WM_HSCROLL,
                     MAKEWPARAM(code, (WORD)((unsigned)new_pos & 0xFFFFU)),
                     (LPARAM)hwnd);
    }
}

static void kc_sl_paint(HWND hwnd, const kc_gui_app_t *app, kc_slider_state_t *st, HDC hdc) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 8 || h <= 4) {
        return;
    }

    const kc_gui_theme_t *th = &app->theme;
    COLORREF outer_bg = kc_ctrl_outer_surface(app, hwnd);
    bool enabled = IsWindowEnabled(hwnd) != FALSE;
    bool focused = (GetFocus() == hwnd);
    bool show_ticks = st && st->dpi_scale && (h >= kc_scale(app, 36));

    int pad = kc_scale(app, 12);
    int track_l = pad;
    int track_r = w - pad;
    if (track_r <= track_l + 4) {
        track_l = 4;
        track_r = w - 4;
    }
    int span = track_r - track_l;
    int cy = show_ticks ? kc_scale(app, 13) : (h / 2);
    int bar_h = kc_scale(app, 6);
    if (bar_h < 4) bar_h = 4;

    int lo = (int)SendMessageW(hwnd, TBM_GETRANGEMIN, 0, 0);
    int hi = (int)SendMessageW(hwnd, TBM_GETRANGEMAX, 0, 0);
    int pos = (int)SendMessageW(hwnd, TBM_GETPOS, 0, 0);
    double frac = 0.0;
    if (hi > lo) {
        frac = (double)(pos - lo) / (double)(hi - lo);
        if (frac < 0.0) frac = 0.0;
        if (frac > 1.0) frac = 1.0;
    }
    int cx = track_l + (int)((double)span * frac + 0.5);

    static const uint16_t k_tick_vals[7] = {50U, 400U, 800U, 1600U, 4000U, 10000U, 30000U};

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    if (!mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return;
    }
    HGDIOBJ obmp = SelectObject(mem, bmp);
    HBRUSH bg_br = CreateSolidBrush(outer_bg);
    FillRect(mem, &rc, bg_br);
    DeleteObject(bg_br);

    kc_aa2x_t aa;
    if (kc_theme_aa2x_begin(&aa, hdc, w, h, outer_bg)) {
        int s = 2;
        int tl = track_l * s;
        int tr = track_r * s;
        int cys = cy * s;
        int bh = bar_h * s;
        int t_top = cys - bh / 2;
        int t_bot = t_top + bh;

        /* Recessed track groove */
        COLORREF groove_bg = th->dark ? kc_theme_blend(th->bg_input, th->bg_card_alt, 50)
                                      : kc_theme_blend(th->border_ctrl, th->bg_card, 40);
        COLORREF groove_bd = th->dark ? th->border_ctrl : kc_theme_blend(th->border_ctrl, th->bg_card, 80);
        HBRUSH gbr = CreateSolidBrush(groove_bg);
        HPEN gpen = CreatePen(PS_SOLID, 2, groove_bd);
        HGDIOBJ ob = SelectObject(aa.dc, gbr);
        HGDIOBJ op = SelectObject(aa.dc, gpen);
        RoundRect(aa.dc, tl, t_top, tr, t_bot, bh, bh);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(gbr);
        DeleteObject(gpen);

        /* Subtle tick marks underneath DPI groove */
        if (show_ticks) {
            uint16_t min_d = st->min_dpi ? st->min_dpi : 50U;
            uint16_t max_d = st->max_dpi >= 400U ? st->max_dpi : 30000U;
            HPEN tpen = CreatePen(PS_SOLID, 2, th->border_ctrl);
            op = SelectObject(aa.dc, tpen);
            for (int i = 0; i < 7; ++i) {
                if (k_tick_vals[i] < min_d || k_tick_vals[i] > max_d) continue;
                uint16_t tp = kc_m7_dpi_to_slider(k_tick_vals[i], min_d, max_d);
                int tx = tl + (int)((double)(tr - tl) * (double)tp / (double)KC_M7_DPI_SLIDER_MAX + 0.5);
                MoveToEx(aa.dc, tx, t_bot + kc_scale(app, 6), NULL);
                LineTo(aa.dc, tx, t_bot + kc_scale(app, 12));
            }
            SelectObject(aa.dc, op);
            DeleteObject(tpen);
        }

        /* Active orange progress fill */
        int fx = cx * s;
        if (fx > tl + 2) {
            COLORREF fill_col = enabled ? (st && st->dragging ? th->accent_hover : th->accent) : th->text_muted;
            HBRUSH abr = CreateSolidBrush(fill_col);
            HPEN apen = CreatePen(PS_SOLID, 1, fill_col);
            ob = SelectObject(aa.dc, abr);
            op = SelectObject(aa.dc, apen);
            RoundRect(aa.dc, tl, t_top, fx, t_bot, bh, bh);
            SelectObject(aa.dc, ob);
            SelectObject(aa.dc, op);
            DeleteObject(abr);
            DeleteObject(apen);
        }

        /* Hover / Drag / Focus halo */
        int cxs = cx * s;
        bool active_hi = enabled && ((st && (st->hover || st->dragging)) || focused);
        int base_r = kc_scale(app, 7);
        if (base_r < 6) base_r = 6;
        int thumb_r = (base_r + ((st && st->dragging) ? 1 : 0)) * s;
        if (active_hi) {
            int hr = thumb_r + kc_scale(app, 4) * s;
            if (hr > cys) hr = cys;
            COLORREF halo = kc_theme_blend(th->accent, outer_bg, (st && st->dragging) ? 36 : 24);
            HBRUSH hbr = CreateSolidBrush(halo);
            HPEN hpen = CreatePen(PS_SOLID, 1, halo);
            ob = SelectObject(aa.dc, hbr);
            op = SelectObject(aa.dc, hpen);
            Ellipse(aa.dc, cxs - hr, cys - hr, cxs + hr, cys + hr);
            SelectObject(aa.dc, ob);
            SelectObject(aa.dc, op);
            DeleteObject(hbr);
            DeleteObject(hpen);
        }

        /* Crisp outer ring + accent thumb + bright center core */
        int ring_r = thumb_r + 2;
        COLORREF thumb_col = enabled ? ((st && (st->hover || st->dragging)) ? th->accent_hover : th->accent)
                                     : th->text_muted;
        HBRUSH rbr = CreateSolidBrush(outer_bg);
        HPEN rpen = CreatePen(PS_SOLID, 1, outer_bg);
        ob = SelectObject(aa.dc, rbr);
        op = SelectObject(aa.dc, rpen);
        Ellipse(aa.dc, cxs - ring_r, cys - ring_r, cxs + ring_r, cys + ring_r);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(rbr);
        DeleteObject(rpen);

        HBRUSH tbr = CreateSolidBrush(thumb_col);
        HPEN tpen = CreatePen(PS_SOLID, 1, thumb_col);
        ob = SelectObject(aa.dc, tbr);
        op = SelectObject(aa.dc, tpen);
        Ellipse(aa.dc, cxs - thumb_r, cys - thumb_r, cxs + thumb_r, cys + thumb_r);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(tbr);
        DeleteObject(tpen);

        int ir = kc_scale(app, 3) * s;
        if (ir < 4) ir = 4;
        HBRUSH ibr = CreateSolidBrush(th->text_on_accent);
        HPEN ipen = CreatePen(PS_SOLID, 1, th->text_on_accent);
        ob = SelectObject(aa.dc, ibr);
        op = SelectObject(aa.dc, ipen);
        Ellipse(aa.dc, cxs - ir, cys - ir, cxs + ir, cys + ir);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(ibr);
        DeleteObject(ipen);

        kc_theme_aa2x_end(&aa, mem, 0, 0);
    }

    /* Crisp 1x ClearType scale labels under DPI groove */
    if (show_ticks) {
        static const wchar_t *k_tick_lbls[7] = {L"50", L"400", L"800", L"1600", L"4K", L"10K", L"30K"};
        uint16_t min_d = st->min_dpi ? st->min_dpi : 50U;
        uint16_t max_d = st->max_dpi >= 400U ? st->max_dpi : 30000U;
        SetBkMode(mem, TRANSPARENT);
        HFONT of = (HFONT)SelectObject(mem, app->font_small);
        SetTextColor(mem, enabled ? th->text_muted : kc_theme_blend(th->text_muted, outer_bg, 50));
        int ly = cy + bar_h / 2 + kc_scale(app, 7);
        int last_r = -1000;
        for (int i = 0; i < 7; ++i) {
            if (k_tick_vals[i] < min_d || k_tick_vals[i] > max_d) continue;
            uint16_t tp = kc_m7_dpi_to_slider(k_tick_vals[i], min_d, max_d);
            int tx = track_l + (int)((double)span * (double)tp / (double)KC_M7_DPI_SLIDER_MAX + 0.5);
            SIZE sz = {0, 0};
            GetTextExtentPoint32W(mem, k_tick_lbls[i], (int)wcslen(k_tick_lbls[i]), &sz);
            int lx = tx - sz.cx / 2;
            if (lx < 0) lx = 0;
            if (lx + sz.cx > w) lx = w - sz.cx;
            if (lx < last_r + kc_scale(app, 6)) continue;
            RECT tr = {lx, ly, lx + sz.cx + 2, h};
            DrawTextW(mem, k_tick_lbls[i], -1, &tr, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
            last_r = lx + sz.cx;
        }
        SelectObject(mem, of);
    }

    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, obmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

static LRESULT CALLBACK kc_slider_subclass_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                                UINT_PTR uid, DWORD_PTR dwref) {
    (void)uid;
    const kc_gui_app_t *app = (const kc_gui_app_t *)dwref;
    kc_slider_state_t *st = (kc_slider_state_t *)GetPropW(hwnd, KC_SL_PROP);

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            if (!app) break;
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            kc_sl_paint(hwnd, app, st, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (st) {
                if (!st->hover) {
                    st->hover = true;
                    TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, HOVER_DEFAULT};
                    TrackMouseEvent(&tme);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                if (st->dragging && app) {
                    int mx = (int)(short)LOWORD(lparam);
                    int np = kc_sl_pos_from_x(hwnd, app, mx);
                    kc_sl_apply_and_notify(hwnd, np, TB_THUMBTRACK);
                    return 0;
                }
            }
            return 0;
        case WM_MOUSELEAVE:
            if (st && st->hover) {
                st->hover = false;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (app && IsWindowEnabled(hwnd)) {
                SetFocus(hwnd);
                SetCapture(hwnd);
                if (st) st->dragging = true;
                int mx = (int)(short)LOWORD(lparam);
                int np = kc_sl_pos_from_x(hwnd, app, mx);
                kc_sl_apply_and_notify(hwnd, np, TB_THUMBTRACK);
            }
            return 0;
        case WM_LBUTTONUP:
            if (st && st->dragging) {
                st->dragging = false;
                if (GetCapture() == hwnd) {
                    ReleaseCapture();
                }
                int pos = (int)SendMessageW(hwnd, TBM_GETPOS, 0, 0);
                kc_sl_apply_and_notify(hwnd, pos, TB_ENDTRACK);
            }
            return 0;
        case WM_CANCELMODE:
        case WM_CAPTURECHANGED:
            if (st && st->dragging) {
                st->dragging = false;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_MOUSEWHEEL: {
            if (!IsWindowEnabled(hwnd)) return 0;
            int delta = GET_WHEEL_DELTA_WPARAM(wparam);
            int lo = (int)SendMessageW(hwnd, TBM_GETRANGEMIN, 0, 0);
            int hi = (int)SendMessageW(hwnd, TBM_GETRANGEMAX, 0, 0);
            int pos = (int)SendMessageW(hwnd, TBM_GETPOS, 0, 0);
            int step = ((hi - lo) > 200) ? 10 : 1;
            int np = pos + ((delta > 0) ? step : -step);
            kc_sl_apply_and_notify(hwnd, np, TB_ENDTRACK);
            return 0;
        }
        case WM_KEYDOWN: {
            if (!IsWindowEnabled(hwnd)) return 0;
            int lo = (int)SendMessageW(hwnd, TBM_GETRANGEMIN, 0, 0);
            int hi = (int)SendMessageW(hwnd, TBM_GETRANGEMAX, 0, 0);
            int pos = (int)SendMessageW(hwnd, TBM_GETPOS, 0, 0);
            int small_s = ((hi - lo) > 200) ? 10 : 1;
            int big_s = ((hi - lo) > 200) ? 50 : 5;
            int np = pos;
            switch (wparam) {
                case VK_LEFT:  case VK_DOWN:  np -= small_s; break;
                case VK_RIGHT: case VK_UP:    np += small_s; break;
                case VK_PRIOR:                np += big_s;   break;
                case VK_NEXT:                 np -= big_s;   break;
                case VK_HOME:                 np = lo;       break;
                case VK_END:                  np = hi;       break;
                default:
                    return DefSubclassProc(hwnd, msg, wparam, lparam);
            }
            kc_sl_apply_and_notify(hwnd, np, TB_ENDTRACK);
            return 0;
        }
        case TBM_SETPOS:
        case TBM_SETRANGE:
        case TBM_SETRANGEMIN:
        case TBM_SETRANGEMAX: {
            /* Suppress native partial-rect redraw; always trigger full clean AA paint */
            LRESULT lr = DefSubclassProc(hwnd, msg, FALSE, lparam);
            InvalidateRect(hwnd, NULL, FALSE);
            return lr;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case WM_ENABLE:
            if (!wparam) {
                if (GetCapture() == hwnd) {
                    ReleaseCapture();
                }
                if (st) {
                    st->hover = false;
                    st->dragging = false;
                }
            }
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case WM_NCDESTROY:
            if (st) {
                free(st);
                RemovePropW(hwnd, KC_SL_PROP);
            }
            RemoveWindowSubclass(hwnd, kc_slider_subclass_proc, KC_SL_SUBCLASS_ID);
            break;
        default:
            break;
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}

void kc_theme_attach_slider(HWND sl, kc_gui_app_t *app) {
    if (!sl || !app) {
        return;
    }
    kc_slider_state_t *st = (kc_slider_state_t *)GetPropW(sl, KC_SL_PROP);
    if (!st) {
        st = (kc_slider_state_t *)calloc(1U, sizeof(kc_slider_state_t));
        if (st) {
            SetPropW(sl, KC_SL_PROP, (HANDLE)st);
        }
    }
    if (!SetWindowSubclass(sl, kc_slider_subclass_proc, KC_SL_SUBCLASS_ID, (DWORD_PTR)app)) {
        if (st) {
            RemovePropW(sl, KC_SL_PROP);
            free(st);
        }
    }
    InvalidateRect(sl, NULL, FALSE);
}

void kc_theme_set_slider_dpi_scale(HWND sl, uint16_t min_dpi, uint16_t max_dpi) {
    if (!sl) {
        return;
    }
    kc_slider_state_t *st = (kc_slider_state_t *)GetPropW(sl, KC_SL_PROP);
    if (!st) {
        return;
    }
    st->dpi_scale = true;
    st->min_dpi = min_dpi ? min_dpi : 50U;
    st->max_dpi = max_dpi >= 400U ? max_dpi : 30000U;
    InvalidateRect(sl, NULL, FALSE);
}

/* ============================================================================
 * Embedded PNG Decoding (WIC), Bilinear Alpha Blitter & System UI Font Helper
 * ============================================================================ */

static const GUID kc_CLSID_WICImagingFactory = {
    0xcacaf262U, 0x9370U, 0x4615U,
    {0xa1U, 0x3bU, 0x9fU, 0x55U, 0x39U, 0xdaU, 0x4cU, 0x0aU}
};
static const GUID kc_IID_IWICImagingFactory = {
    0xec5ec8a9U, 0xc395U, 0x4314U,
    {0x9cU, 0x77U, 0x54U, 0xd7U, 0xa9U, 0x35U, 0xffU, 0x70U}
};
static const GUID kc_GUID_WICPixelFormat32bppPBGRA = {
    0x6fddc324U, 0x4e03U, 0x4bfeU,
    {0xb1U, 0x85U, 0x3dU, 0x77U, 0x76U, 0x8dU, 0xc9U, 0x10U}
};

bool kc_theme_load_png_resource(HINSTANCE hinst, UINT res_id,
                                uint32_t **out_px, int *out_w, int *out_h) {
    if (!out_px || !out_w || !out_h) {
        return false;
    }
    *out_px = NULL;
    *out_w = 0;
    *out_h = 0;

    HRSRC res = FindResourceW(hinst, MAKEINTRESOURCEW(res_id), RT_RCDATA);
    if (!res) {
        return false;
    }
    DWORD sz = SizeofResource(hinst, res);
    HGLOBAL hg = LoadResource(hinst, res);
    if (!hg || sz == 0U) {
        return false;
    }
    void *data = LockResource(hg);
    if (!data) {
        return false;
    }

    IWICImagingFactory *factory = NULL;
    IWICStream *stream = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *conv = NULL;
    uint32_t *px = NULL;
    bool ok = false;

    HRESULT hr = CoCreateInstance(&kc_CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                  &kc_IID_IWICImagingFactory, (void **)&factory);
    if (FAILED(hr) || !factory) {
        goto cleanup;
    }
    hr = IWICImagingFactory_CreateStream(factory, &stream);
    if (FAILED(hr) || !stream) {
        goto cleanup;
    }
    hr = IWICStream_InitializeFromMemory(stream, (BYTE *)data, sz);
    if (FAILED(hr)) {
        goto cleanup;
    }
    hr = IWICImagingFactory_CreateDecoderFromStream(
        factory, (IStream *)stream, NULL, WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr) || !decoder) {
        goto cleanup;
    }
    hr = IWICBitmapDecoder_GetFrame(decoder, 0, &frame);
    if (FAILED(hr) || !frame) {
        goto cleanup;
    }
    hr = IWICImagingFactory_CreateFormatConverter(factory, &conv);
    if (FAILED(hr) || !conv) {
        goto cleanup;
    }
    hr = IWICFormatConverter_Initialize(
        conv, (IWICBitmapSource *)frame, &kc_GUID_WICPixelFormat32bppPBGRA,
        WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) {
        goto cleanup;
    }

    UINT w = 0U, h = 0U;
    hr = IWICFormatConverter_GetSize(conv, &w, &h);
    if (FAILED(hr) || w == 0U || h == 0U || w > 2048U || h > 2048U) {
        goto cleanup;
    }
    size_t stride = (size_t)w * 4U;
    size_t total = stride * (size_t)h;
    px = (uint32_t *)malloc(total);
    if (!px) {
        goto cleanup;
    }
    hr = IWICFormatConverter_CopyPixels(conv, NULL, (UINT)stride, (UINT)total, (BYTE *)px);
    if (FAILED(hr)) {
        goto cleanup;
    }

    *out_px = px;
    *out_w = (int)w;
    *out_h = (int)h;
    px = NULL;
    ok = true;

cleanup:
    if (px) free(px);
    if (conv) IWICFormatConverter_Release(conv);
    if (frame) IWICBitmapFrameDecode_Release(frame);
    if (decoder) IWICBitmapDecoder_Release(decoder);
    if (stream) IWICStream_Release(stream);
    if (factory) IWICImagingFactory_Release(factory);
    return ok;
}

void kc_theme_blit_rgba(uint32_t *dst_px, int dst_w, int dst_h,
                        const uint32_t *src_px, int src_w, int src_h,
                        int dx, int dy, int dw, int dh) {
    if (!dst_px || !src_px || dst_w <= 0 || dst_h <= 0 ||
        src_w <= 0 || src_h <= 0 || dw <= 0 || dh <= 0) {
        return;
    }
    int x0 = (dx < 0) ? 0 : dx;
    int y0 = (dy < 0) ? 0 : dy;
    int x1 = (dx + dw > dst_w) ? dst_w : (dx + dw);
    int y1 = (dy + dh > dst_h) ? dst_h : (dy + dh);
    if (x0 >= x1 || y0 >= y1) {
        return;
    }

    for (int y = y0; y < y1; ++y) {
        double sy = (((double)(y - dy) + 0.5) * (double)src_h / (double)dh) - 0.5;
        if (sy < 0.0) sy = 0.0;
        if (sy > (double)(src_h - 1)) sy = (double)(src_h - 1);
        int iy0 = (int)sy;
        int iy1 = (iy0 + 1 < src_h) ? (iy0 + 1) : iy0;
        int fy = (int)((sy - (double)iy0) * 256.0 + 0.5);
        int ify = 256 - fy;

        const uint32_t *row0 = src_px + (size_t)iy0 * (size_t)src_w;
        const uint32_t *row1 = src_px + (size_t)iy1 * (size_t)src_w;
        uint32_t *drow = dst_px + (size_t)y * (size_t)dst_w;

        for (int x = x0; x < x1; ++x) {
            double sx = (((double)(x - dx) + 0.5) * (double)src_w / (double)dw) - 0.5;
            if (sx < 0.0) sx = 0.0;
            if (sx > (double)(src_w - 1)) sx = (double)(src_w - 1);
            int ix0 = (int)sx;
            int ix1 = (ix0 + 1 < src_w) ? (ix0 + 1) : ix0;
            int fx = (int)((sx - (double)ix0) * 256.0 + 0.5);
            int ifx = 256 - fx;

            uint32_t p00 = row0[ix0];
            uint32_t p10 = row0[ix1];
            uint32_t p01 = row1[ix0];
            uint32_t p11 = row1[ix1];

            uint32_t w00 = (uint32_t)(ifx * ify);
            uint32_t w10 = (uint32_t)(fx * ify);
            uint32_t w01 = (uint32_t)(ifx * fy);
            uint32_t w11 = (uint32_t)(fx * fy);

            uint32_t sa = (((p00 >> 24) & 0xFFU) * w00 + ((p10 >> 24) & 0xFFU) * w10 +
                           ((p01 >> 24) & 0xFFU) * w01 + ((p11 >> 24) & 0xFFU) * w11 + 32768U) >> 16;
            if (sa == 0U) {
                continue;
            }
            uint32_t sr = (((p00 >> 16) & 0xFFU) * w00 + ((p10 >> 16) & 0xFFU) * w10 +
                           ((p01 >> 16) & 0xFFU) * w01 + ((p11 >> 16) & 0xFFU) * w11 + 32768U) >> 16;
            uint32_t sg = (((p00 >> 8) & 0xFFU) * w00 + ((p10 >> 8) & 0xFFU) * w10 +
                           ((p01 >> 8) & 0xFFU) * w01 + ((p11 >> 8) & 0xFFU) * w11 + 32768U) >> 16;
            uint32_t sb = ((p00 & 0xFFU) * w00 + (p10 & 0xFFU) * w10 +
                           (p01 & 0xFFU) * w01 + (p11 & 0xFFU) * w11 + 32768U) >> 16;

            uint32_t dst = drow[x];
            uint32_t inv_a = 255U - (sa > 255U ? 255U : sa);
            uint32_t dr = sr + ((((dst >> 16) & 0xFFU) * inv_a + 127U) / 255U);
            uint32_t dg = sg + ((((dst >> 8) & 0xFFU) * inv_a + 127U) / 255U);
            uint32_t db = sb + (((dst & 0xFFU) * inv_a + 127U) / 255U);
            if (dr > 255U) dr = 255U;
            if (dg > 255U) dg = 255U;
            if (db > 255U) db = 255U;
            drow[x] = 0xFF000000U | (dr << 16) | (dg << 8) | db;
        }
    }
}

static int CALLBACK kc_enum_font_cb(const LOGFONTW *lf, const TEXTMETRICW *tm,
                                    DWORD type, LPARAM lparam) {
    (void)lf;
    (void)tm;
    (void)type;
    bool *found = (bool *)lparam;
    *found = true;
    return 0;
}

static BOOL CALLBACK kc_init_ui_font_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)ctx;
    bool *out_found = (bool *)param;
    HDC hdc = GetDC(NULL);
    if (hdc) {
        LOGFONTW lf;
        memset(&lf, 0, sizeof(lf));
        lf.lfCharSet = DEFAULT_CHARSET;
        wcsncpy(lf.lfFaceName, L"Segoe UI Variable Text", LF_FACESIZE - 1);
        EnumFontFamiliesExW(hdc, &lf, kc_enum_font_cb, (LPARAM)out_found, 0);
        ReleaseDC(NULL, hdc);
    }
    return TRUE;
}

const wchar_t *kc_theme_ui_font_name(void) {
    static INIT_ONCE s_once = INIT_ONCE_STATIC_INIT;
    static bool s_has_var = false;
    InitOnceExecuteOnce(&s_once, kc_init_ui_font_cb, &s_has_var, NULL);
    return s_has_var ? L"Segoe UI Variable Text" : L"Segoe UI";
}

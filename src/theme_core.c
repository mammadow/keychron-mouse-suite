/* Palette, window chrome and drawing primitives shared by the configurator and the tray. */
#include "gui_theme.h"

#include <stdlib.h>
#include <string.h>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWCP_ROUNDSMALL
#define DWMWCP_ROUNDSMALL 3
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
        th->accent_press     = RGB(222, 100, 60);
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
        th->border_focus     = RGB(184, 66, 28);

        th->accent           = RGB(184, 66, 28);
        th->accent_hover     = RGB(166, 55, 18);
        th->accent_press     = RGB(144, 46, 14);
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
        th->text_muted       = RGB(95, 103, 120);
        th->text_on_accent   = RGB(255, 255, 255);

        th->status_bg        = RGB(236, 238, 243);
        th->status_border    = RGB(220, 224, 232);

    }

    if (th->dark) {
        th->text_on_accent = RGB(21, 16, 14);
        th->bg_canvas=RGB(18,20,25);
        th->bg_header=th->bg_nav=RGB(23,25,31);
        th->bg_card=RGB(31,34,41);
        th->bg_card_alt=RGB(39,43,52);
        th->border_card=RGB(49,53,62);
        th->text_secondary=RGB(184,190,201);
        th->text_muted=RGB(151,159,175);
    }
    /* Set the complete palette before creating brushes so native and custom
       controls always draw with the same background and foreground pair. */
    th->text_disabled = th->text_muted;
    HIGHCONTRASTW hc = {0};
    hc.cbSize = sizeof(hc);
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) &&
        (hc.dwFlags & HCF_HIGHCONTRASTON)) {
        COLORREF paper = GetSysColor(COLOR_WINDOW), ink = GetSysColor(COLOR_WINDOWTEXT);
        th->high_contrast = th->solid = true;
        th->dark = GetRValue(paper) + GetGValue(paper) + GetBValue(paper) < 384;
        th->bg_canvas = th->bg_header = th->bg_nav = th->bg_nav_active = paper;
        th->bg_card = th->bg_card_alt = th->bg_input = th->bg_readonly = paper;
        th->bg_btn = th->bg_btn_hover = th->bg_btn_press = th->bg_btn_disabled = paper;
        th->bg_hdr_btn = th->bg_hdr_btn_hover = th->bg_hdr_btn_press = paper;
        th->accent_soft = th->danger_bg = th->danger_hover = th->danger_press = th->status_bg = paper;
        th->text_primary = th->text_secondary = th->text_muted = th->danger_text = ink;
        th->text_disabled = GetSysColor(COLOR_GRAYTEXT);
        th->border_card = th->border_ctrl = th->border_focus = th->status_border = ink;
        th->accent_border = th->danger_border = th->success = th->warning = ink;
        th->info = GetSysColor(COLOR_HOTLIGHT); /* the second line in a chart needs its own color */
        th->accent = th->accent_hover = th->accent_press = ink;
        th->text_on_accent = paper;
    }
    th->br_canvas   = CreateSolidBrush(th->bg_canvas);
    th->br_card     = CreateSolidBrush(th->bg_card);
    th->br_input    = CreateSolidBrush(th->bg_input);
    th->br_readonly = CreateSolidBrush(th->bg_readonly);
    th->br_nav      = CreateSolidBrush(th->bg_nav);
    th->br_status   = CreateSolidBrush(th->status_bg);
}

COLORREF kc_theme_accent_color(bool dark, unsigned accent) {
    static const COLORREF on_dark[] = {RGB(232, 108, 66), RGB(86, 165, 255), RGB(83, 203, 167), RGB(170, 147, 255)};
    static const COLORREF on_light[] = {RGB(184, 66, 28), RGB(26, 96, 179), RGB(12, 113, 88), RGB(102, 66, 185)};
    if (accent >= ARRAYSIZE(on_dark)) {
        accent = 0U;
    }
    return dark ? on_dark[accent] : on_light[accent];
}

COLORREF kc_theme_second_accent(const kc_gui_theme_t *th) {
    int apart = abs(GetRValue(th->accent) - GetRValue(th->info)) + abs(GetGValue(th->accent) - GetGValue(th->info)) +
                abs(GetBValue(th->accent) - GetBValue(th->info));
    return apart < 100 ? th->success : th->info;
}

void kc_theme_apply_accent(kc_gui_theme_t *th, unsigned accent) {
    if (!th || th->high_contrast || accent == 0U || accent > 3U) {
        return;
    }
    th->accent = kc_theme_accent_color(th->dark, accent);
    th->text_on_accent = th->dark ? RGB(10, 14, 21) : RGB(255, 255, 255);
    th->accent_hover = kc_theme_blend(th->accent, RGB(255, 255, 255), 88);
    th->accent_press = kc_theme_blend(th->accent, 0, 85);
    th->accent_soft = kc_theme_blend(th->accent, th->bg_card, 17);
    th->accent_border = kc_theme_blend(th->accent, th->bg_card, 60);
    th->border_focus = th->accent;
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
    /* Windows 11 system backdrop. Unsupported builds keep the solid caption. */
    DWORD backdrop=th->solid ? 1u : 2u;
    HRESULT hr=g_dwm_set_attr(hwnd,38U,&backdrop,sizeof(backdrop));
    COLORREF cap = !th->solid && SUCCEEDED(hr)?0xFFFFFFFFu:th->bg_header;
    g_dwm_set_attr(hwnd, DWMWA_CAPTION_COLOR, &cap, sizeof(cap));
}

bool kc_theme_round_popup(HWND hwnd, bool small, COLORREF border) {
    if (!hwnd) {
        return false;
    }
    InitOnceExecuteOnce(&g_dwm_once, kc_init_dwm_cb, NULL, NULL);
    if (!g_dwm_set_attr) {
        return false;
    }
    DWORD corner = small ? DWMWCP_ROUNDSMALL : DWMWCP_ROUND;
    if (FAILED(g_dwm_set_attr(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner)))) {
        return false;
    }
    return SUCCEEDED(g_dwm_set_attr(hwnd, DWMWA_BORDER_COLOR, &border, sizeof(border)));
}

void kc_theme_strip_visual_style(HWND ctrl) {
    InitOnceExecuteOnce(&g_ux_once, kc_init_ux_cb, NULL, NULL);
    if (ctrl && g_set_wnd_theme) {
        g_set_wnd_theme(ctrl, L"", L"");
    }
}

void kc_theme_apply_app_mode(const kc_gui_theme_t *th) {
    /* uxtheme exports these by ordinal only. Ordinal 135 changed meaning before build 18362. */
    typedef int (WINAPI *set_mode_fn)(int);
    typedef void (WINAPI *flush_fn)(void);
    typedef LONG (WINAPI *version_fn)(OSVERSIONINFOW *);
    static int applied = -1;
    if (!th) {
        return;
    }
    int mode = th->high_contrast ? 0 : (th->dark ? 2 : 3);
    if (mode == applied) {
        return;
    }
    version_fn get_version = NULL;
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll) {
        kc_theme_load_proc(ntdll, "RtlGetVersion", &get_version, sizeof(get_version));
    }
    OSVERSIONINFOW os = {0};
    os.dwOSVersionInfoSize = sizeof(os);
    if (!get_version || get_version(&os) != 0 || os.dwBuildNumber < 18362U) {
        return;
    }
    HMODULE ux = LoadLibraryExW(L"uxtheme.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux) {
        return;
    }
    set_mode_fn set_mode = NULL;
    flush_fn flush = NULL;
    kc_theme_load_proc(ux, MAKEINTRESOURCEA(135), &set_mode, sizeof(set_mode));
    kc_theme_load_proc(ux, MAKEINTRESOURCEA(136), &flush, sizeof(flush));
    if (set_mode && flush) {
        set_mode(mode);
        flush();
        applied = mode;
    }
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

void kc_theme_paint_button(const kc_gui_theme_t *th, HDC dc, const RECT *rc, const kc_btn_paint_t *btn) {
    if (!th || !dc || !rc || !btn) {
        return;
    }
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    if (w <= 2 || h <= 2) {
        return;
    }
    int dpi = btn->dpi ? (int)btn->dpi : 96;
    COLORREF bg = th->bg_btn;
    COLORREF bd = th->border_ctrl;
    COLORREF fg = th->text_primary;

    if (btn->disabled) {
        bg = th->bg_btn_disabled;
        bd = th->high_contrast ? th->text_disabled : th->border_card;
        fg = th->text_disabled;
    } else if (btn->role == KC_BTN_PRIMARY) {
        bg = btn->pressed ? th->accent_press : (btn->hover ? th->accent_hover : th->accent);
        bd = bg;
        fg = th->text_on_accent;
    } else if (btn->role == KC_BTN_DANGER) {
        bg = btn->pressed ? th->danger_press : (btn->hover ? th->danger_hover : th->danger_bg);
        bd = th->danger_border;
        fg = th->danger_text;
    } else if (btn->role == KC_BTN_TONAL) {
        bg = btn->pressed ? kc_theme_blend(th->accent, th->bg_card, 28)
                          : (btn->hover ? kc_theme_blend(th->accent, th->bg_card, 20) : th->accent_soft);
        bd = btn->hover ? th->accent : th->accent_border;
        fg = th->high_contrast ? th->text_primary
           : (th->dark ? kc_theme_blend(th->accent, RGB(255, 255, 255), 76) : th->accent_press);
    } else {
        COLORREF rest = btn->role == KC_BTN_SUBTLE ? th->bg_card_alt : th->bg_btn;
        bg = btn->pressed ? th->bg_btn_press : (btn->hover ? th->bg_btn_hover : rest);
        bd = btn->hover ? kc_theme_blend(th->text_secondary, th->border_ctrl, 45) : th->border_ctrl;
    }
    int edge = 1;
    if (btn->focused && !btn->disabled) {
        if (btn->role != KC_BTN_PRIMARY) {
            bd = th->border_focus;
        }
        edge = 2;
    }

    int radius = MulDiv(7, dpi, 96);
    kc_aa2x_t aa;
    bool smooth = kc_theme_aa2x_begin(&aa, dc, w, h, btn->outer);
    HDC out = smooth ? aa.dc : dc;
    int s = smooth ? 2 : 1;
    int ox = smooth ? 0 : rc->left, oy = smooth ? 0 : rc->top;
    HBRUSH fill = CreateSolidBrush(bg);
    HPEN pen = CreatePen(PS_SOLID, edge * s, bd);
    HGDIOBJ old_brush = SelectObject(out, fill), old_pen = SelectObject(out, pen);
    int inset = smooth ? edge : 0;
    RoundRect(out, ox + inset, oy + inset, ox + w * s - inset, oy + h * s - inset, radius * s, radius * s);
    SelectObject(out, old_brush);
    SelectObject(out, old_pen);
    DeleteObject(fill);
    DeleteObject(pen);
    if (smooth) {
        kc_theme_aa2x_end(&aa, dc, rc->left, rc->top);
    }

    if (btn->text && btn->text[0]) {
        int pad = MulDiv(6, dpi, 96);
        RECT text = {rc->left + pad, rc->top, rc->right - pad, rc->bottom};
        HGDIOBJ old_font = SelectObject(dc, btn->font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, fg);
        DrawTextW(dc, btn->text, -1, &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(dc, old_font);
    }
    if (btn->focused && !btn->disabled && btn->focus_rect) {
        int pad = MulDiv(3, dpi, 96);
        RECT focus = {rc->left + pad, rc->top + pad, rc->right - pad, rc->bottom - pad};
        SetTextColor(dc, th->text_primary);
        SetBkColor(dc, bg);
        DrawFocusRect(dc, &focus);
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

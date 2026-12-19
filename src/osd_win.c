#include "osd_win.h"

#include <stdlib.h>
#include <string.h>

#define KC_OSD_CLASS_NAME     L"KeychronMouseSuiteOsdClass"
#define KC_OSD_TIMER_ID       1U
#define KC_OSD_TICK_MS        30U
#define KC_OSD_FADE_IN_MS     120ULL
#define KC_OSD_HOLD_MS        1500ULL
#define KC_OSD_FADE_OUT_MS    250ULL
#define KC_OSD_TARGET_ALPHA   250U

static int kc_osd_scale(const kc_osd_t *osd, int px) {
    UINT dpi = (osd && osd->dpi >= 96U) ? osd->dpi : 96U;
    return MulDiv(px, (int)dpi, 96);
}

typedef struct kc_osd_aa2x {
    HDC dc;
    HBITMAP bmp;
    HGDIOBJ old_bmp;
    uint32_t *px;
    int w;
    int h;
} kc_osd_aa2x_t;

static bool kc_osd_aa2x_begin(kc_osd_aa2x_t *aa, HDC ref_hdc, int w, int h, COLORREF bg) {
    memset(aa, 0, sizeof(*aa));
    if (!ref_hdc || w <= 0 || h <= 0) {
        return false;
    }
    int sw = w * 2;
    int sh = h * 2;
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = sw;
    bi.bmiHeader.biHeight = -sh;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    aa->bmp = CreateDIBSection(ref_hdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!aa->bmp || !bits) {
        if (aa->bmp) DeleteObject(aa->bmp);
        memset(aa, 0, sizeof(*aa));
        return false;
    }
    aa->dc = CreateCompatibleDC(ref_hdc);
    if (!aa->dc) {
        DeleteObject(aa->bmp);
        memset(aa, 0, sizeof(*aa));
        return false;
    }
    aa->old_bmp = SelectObject(aa->dc, aa->bmp);
    aa->px = (uint32_t *)bits;
    aa->w = sw;
    aa->h = sh;

    uint32_t fill = 0xFF000000U |
                    ((uint32_t)GetRValue(bg) << 16) |
                    ((uint32_t)GetGValue(bg) << 8) |
                    (uint32_t)GetBValue(bg);
    size_t n = (size_t)sw * (size_t)sh;
    for (size_t i = 0U; i < n; ++i) {
        aa->px[i] = fill;
    }
    return true;
}

static void kc_osd_aa2x_end(kc_osd_aa2x_t *aa, HDC dst_hdc, int dst_x, int dst_y) {
    if (!aa) {
        return;
    }
    if (aa->dc && aa->px && dst_hdc) {
        GdiFlush();
        int dw = aa->w / 2;
        int dh = aa->h / 2;
        uint32_t *out = (uint32_t *)malloc((size_t)dw * (size_t)dh * sizeof(uint32_t));
        if (out) {
            int sw = aa->w;
            for (int y = 0; y < dh; ++y) {
                const uint32_t *r0 = aa->px + (size_t)(y * 2) * (size_t)sw;
                const uint32_t *r1 = r0 + sw;
                uint32_t *drow = out + (size_t)y * (size_t)dw;
                for (int x = 0; x < dw; ++x) {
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
                    drow[x] = 0xFF000000U | (r << 16) | (g << 8) | b;
                }
            }
            BITMAPINFO bi;
            memset(&bi, 0, sizeof(bi));
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = dw;
            bi.bmiHeader.biHeight = -dh;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            SetDIBitsToDevice(dst_hdc, dst_x, dst_y, (DWORD)dw, (DWORD)dh,
                              0, 0, 0, (UINT)dh, out, &bi, DIB_RGB_COLORS);
            free(out);
        }
    }
    if (aa->dc) {
        if (aa->old_bmp) SelectObject(aa->dc, aa->old_bmp);
        DeleteDC(aa->dc);
    }
    if (aa->bmp) DeleteObject(aa->bmp);
    memset(aa, 0, sizeof(*aa));
}

static int CALLBACK kc_osd_enum_font_cb(const LOGFONTW *lf, const TEXTMETRICW *tm,
                                        DWORD type, LPARAM lparam) {
    (void)lf;
    (void)tm;
    (void)type;
    bool *found = (bool *)lparam;
    *found = true;
    return 0;
}

static const wchar_t *kc_osd_font_name(void) {
    static bool s_checked = false;
    static bool s_has_var = false;
    if (!s_checked) {
        s_checked = true;
        HDC hdc = GetDC(NULL);
        if (hdc) {
            LOGFONTW lf;
            memset(&lf, 0, sizeof(lf));
            lf.lfCharSet = DEFAULT_CHARSET;
            wcsncpy(lf.lfFaceName, L"Segoe UI Variable Text", LF_FACESIZE - 1);
            EnumFontFamiliesExW(hdc, &lf, kc_osd_enum_font_cb, (LPARAM)&s_has_var, 0);
            ReleaseDC(NULL, hdc);
        }
    }
    return s_has_var ? L"Segoe UI Variable Text" : L"Segoe UI";
}

static bool kc_osd_is_dark_theme(void) {
    DWORD val = 0;
    DWORD sz = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme",
                     RRF_RT_REG_DWORD, NULL, &val, &sz) == ERROR_SUCCESS) {
        return val == 0UL;
    }
    return true;
}

static void kc_osd_apply_rounded_corners(HWND hwnd, int w, int h, int radius) {
    typedef HRESULT (WINAPI *pfn_dwm_set_attr_t)(HWND, DWORD, LPCVOID, DWORD);
    static bool s_loaded = false;
    static pfn_dwm_set_attr_t s_dwm_set_attr = NULL;
    if (!s_loaded) {
        s_loaded = true;
        HMODULE mod = LoadLibraryExW(L"dwmapi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (mod) {
            /* Avoid cast-function-type warnings under MinGW -Wpedantic -Werror. */
            FARPROC p = GetProcAddress(mod, "DwmSetWindowAttribute");
            if (p) {
                memcpy(&s_dwm_set_attr, &p, sizeof(s_dwm_set_attr));
            }
        }
    }
    if (s_dwm_set_attr) {
        DWORD pref = 2U; /* DWMWCP_ROUND */
        if (SUCCEEDED(s_dwm_set_attr(hwnd, 33U /* DWMWA_WINDOW_CORNER_PREFERENCE */, &pref, sizeof(pref)))) {
            return;
        }
    }
    HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, radius, radius);
    if (rgn) {
        if (SetWindowRgn(hwnd, rgn, TRUE) == 0) {
            DeleteObject(rgn);
        }
    }
}

static void kc_osd_rebuild_fonts(kc_osd_t *osd) {
    if (!osd) {
        return;
    }
    if (osd->font_title) {
        DeleteObject(osd->font_title);
        osd->font_title = NULL;
    }
    if (osd->font_sub) {
        DeleteObject(osd->font_sub);
        osd->font_sub = NULL;
    }
    const wchar_t *face = kc_osd_font_name();
    osd->font_title = CreateFontW(-kc_osd_scale(osd, 15), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    osd->font_sub = CreateFontW(-kc_osd_scale(osd, 12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
}

static void kc_osd_measure_and_place(kc_osd_t *osd) {
    if (!osd || !osd->hwnd) {
        return;
    }
    POINT cur = {0, 0};
    GetCursorPos(&cur);
    HMONITOR mon = MonitorFromPoint(cur, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &mi.rcWork, 0);
    }

    UINT new_dpi = 0U;
    {
        typedef HRESULT (WINAPI *pfn_get_dpi_mon_t)(HMONITOR, int, UINT *, UINT *);
        static bool s_shcore_loaded = false;
        static pfn_get_dpi_mon_t s_get_dpi_mon = NULL;
        if (!s_shcore_loaded) {
            s_shcore_loaded = true;
            HMODULE mod = LoadLibraryExW(L"shcore.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (mod) {
                FARPROC p = GetProcAddress(mod, "GetDpiForMonitor");
                if (p) {
                    memcpy(&s_get_dpi_mon, &p, sizeof(s_get_dpi_mon));
                }
            }
        }
        if (s_get_dpi_mon) {
            UINT dx = 0U, dy = 0U;
            if (SUCCEEDED(s_get_dpi_mon(mon, 0 /* MDT_EFFECTIVE_DPI */, &dx, &dy)) && dx >= 96U) {
                new_dpi = dx;
            }
        }
    }
    if (new_dpi < 96U) {
        new_dpi = GetDpiForWindow(osd->hwnd);
    }
    if (new_dpi < 96U) {
        new_dpi = 96U;
    }
    if (new_dpi != osd->dpi || !osd->font_title) {
        osd->dpi = new_dpi;
        kc_osd_rebuild_fonts(osd);
    }

    HDC hdc = GetDC(osd->hwnd);
    int text_w = kc_osd_scale(osd, 140);
    if (hdc) {
        HGDIOBJ old_f = SelectObject(hdc, osd->font_title);
        SIZE sz1 = {0, 0};
        if (osd->title[0] != L'\0') {
            GetTextExtentPoint32W(hdc, osd->title, (int)wcslen(osd->title), &sz1);
        }
        SelectObject(hdc, osd->font_sub);
        SIZE sz2 = {0, 0};
        if (osd->subtitle[0] != L'\0') {
            GetTextExtentPoint32W(hdc, osd->subtitle, (int)wcslen(osd->subtitle), &sz2);
        }
        SelectObject(hdc, old_f);
        ReleaseDC(osd->hwnd, hdc);
        text_w = (sz1.cx > sz2.cx) ? sz1.cx : sz2.cx;
    }

    /* Single left LED indicator: pad_l(14) + bar(6) + gap(12) + text + pad_r(16) */
    int min_w = kc_osd_scale(osd, 200);
    int max_w = kc_osd_scale(osd, 420);
    int pad_w = kc_osd_scale(osd, 48);
    int w = text_w + pad_w;
    if (w < min_w) w = min_w;
    if (w > max_w) w = max_w;
    int h = kc_osd_scale(osd, (osd->subtitle[0] != L'\0') ? 56 : 42);

    osd->width_px = w;
    osd->height_px = h;

    int work_w = mi.rcWork.right - mi.rcWork.left;
    int x = mi.rcWork.left + (work_w - w) / 2;
    int y = mi.rcWork.bottom - h - kc_osd_scale(osd, 24);
    if (y < mi.rcWork.top + 8) {
        y = mi.rcWork.top + 8;
    }

    SetWindowPos(osd->hwnd, HWND_TOPMOST, x, y, w, h,
                 SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    kc_osd_apply_rounded_corners(osd->hwnd, w, h, kc_osd_scale(osd, 12));
}

static void kc_osd_paint(kc_osd_t *osd, HDC hdc) {
    RECT rc;
    GetClientRect(osd->hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) {
        return;
    }

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    if (!mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return;
    }
    HGDIOBJ obmp = SelectObject(mem, bmp);

    COLORREF bg = osd->dark_mode ? RGB(24, 24, 28) : RGB(252, 252, 254);
    COLORREF border = osd->dark_mode ? RGB(56, 56, 64) : RGB(214, 214, 222);
    COLORREF fg_title = osd->dark_mode ? RGB(244, 244, 247) : RGB(24, 24, 27);
    COLORREF fg_sub = osd->dark_mode ? RGB(154, 154, 166) : RGB(100, 100, 112);
    COLORREF accent = (osd->accent != 0U) ? osd->accent : RGB(255, 107, 58);

    uint8_t nleds = (osd->led_count <= KC_OSD_MAX_LEDS) ? osd->led_count : (uint8_t)KC_OSD_MAX_LEDS;
    int pad_l = kc_osd_scale(osd, 14);
    int bar_w = kc_osd_scale(osd, (nleds == 0U) ? 4 : 6);
    int bar_x = pad_l;
    int bar_total_h = kc_osd_scale(osd, 26);
    int bar_top = (h - bar_total_h) / 2;

    /* Draw background, hairline border, and crisp pure-color LED pill(s) with 2x AA */
    kc_osd_aa2x_t aa;
    if (kc_osd_aa2x_begin(&aa, hdc, w, h, bg)) {
        HBRUSH bd_br = CreateSolidBrush(bg);
        HPEN bd_pen = CreatePen(PS_SOLID, 2, border);
        HGDIOBJ ob = SelectObject(aa.dc, bd_br);
        HGDIOBJ op = SelectObject(aa.dc, bd_pen);
        int corner_r = kc_osd_scale(osd, 10) * 2;
        RoundRect(aa.dc, 1, 1, aa.w - 1, aa.h - 1, corner_r, corner_r);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(bd_br);
        DeleteObject(bd_pen);

        if (nleds == 0U) {
            HBRUSH pbr = CreateSolidBrush(accent);
            HPEN ppen = CreatePen(PS_SOLID, 1, accent);
            ob = SelectObject(aa.dc, pbr);
            op = SelectObject(aa.dc, ppen);
            RoundRect(aa.dc, bar_x * 2, bar_top * 2,
                      (bar_x + bar_w) * 2, (bar_top + bar_total_h) * 2,
                      bar_w * 2, bar_w * 2);
            SelectObject(aa.dc, ob);
            SelectObject(aa.dc, op);
            DeleteObject(pbr);
            DeleteObject(ppen);
        } else {
            int seg_gap = (nleds > 1U) ? kc_osd_scale(osd, (nleds == 2U) ? 3 : 2) : 0;
            int total_h2 = (nleds == 2U) ? kc_osd_scale(osd, 27)
                         : ((nleds == 3U) ? kc_osd_scale(osd, 28) : bar_total_h);
            int top2 = (h - total_h2) / 2;
            int seg_h = (total_h2 - (int)(nleds - 1U) * seg_gap) / (int)nleds;
            for (uint8_t k = 0U; k < nleds; ++k) {
                COLORREF scol = osd->led_colors[k];
                COLORREF sbd = (!osd->dark_mode && scol == RGB(255, 255, 255))
                    ? RGB(178, 178, 188) : scol;
                int sy = top2 + (int)k * (seg_h + seg_gap);
                int sy_end = (k + 1U == nleds) ? (top2 + total_h2) : (sy + seg_h);
                HBRUSH sbr = CreateSolidBrush(scol);
                HPEN spen = CreatePen(PS_SOLID, (!osd->dark_mode && scol == RGB(255, 255, 255)) ? 2 : 1, sbd);
                ob = SelectObject(aa.dc, sbr);
                op = SelectObject(aa.dc, spen);
                RoundRect(aa.dc, bar_x * 2, sy * 2,
                          (bar_x + bar_w) * 2, sy_end * 2,
                          bar_w * 2, bar_w * 2);
                SelectObject(aa.dc, ob);
                SelectObject(aa.dc, op);
                DeleteObject(sbr);
                DeleteObject(spen);
            }
        }
        kc_osd_aa2x_end(&aa, mem, 0, 0);
    } else {
        HBRUSH bg_br = CreateSolidBrush(bg);
        FillRect(mem, &rc, bg_br);
        DeleteObject(bg_br);
        HBRUSH bd_br = CreateSolidBrush(border);
        FrameRect(mem, &rc, bd_br);
        DeleteObject(bd_br);
        RECT bar_rc = {bar_x, bar_top, bar_x + bar_w, bar_top + bar_total_h};
        HBRUSH ac_br = CreateSolidBrush((nleds > 0U) ? osd->led_colors[0] : accent);
        FillRect(mem, &bar_rc, ac_br);
        DeleteObject(ac_br);
    }

    SetBkMode(mem, TRANSPARENT);
    int tx = bar_x + bar_w + kc_osd_scale(osd, 12);
    int tw = w - tx - kc_osd_scale(osd, 16);
    if (tw < 20) tw = 20;

    if (osd->subtitle[0] != L'\0') {
        RECT r1 = {tx, kc_osd_scale(osd, 8), tx + tw, kc_osd_scale(osd, 30)};
        HGDIOBJ old_f = SelectObject(mem, osd->font_title);
        SetTextColor(mem, fg_title);
        DrawTextW(mem, osd->title, -1, &r1, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        RECT r2 = {tx, kc_osd_scale(osd, 30), tx + tw, h - kc_osd_scale(osd, 8)};
        SelectObject(mem, osd->font_sub);
        SetTextColor(mem, fg_sub);
        DrawTextW(mem, osd->subtitle, -1, &r2, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(mem, old_f);
    } else {
        RECT r1 = {tx, 0, tx + tw, h};
        HGDIOBJ old_f = SelectObject(mem, osd->font_title);
        SetTextColor(mem, fg_title);
        DrawTextW(mem, osd->title, -1, &r1, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(mem, old_f);
    }

    BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, obmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

static LRESULT CALLBACK kc_osd_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    kc_osd_t *osd = (kc_osd_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CREATE: {
            const CREATESTRUCTW *cs = (const CREATESTRUCTW *)lparam;
            osd = (kc_osd_t *)(cs ? cs->lpCreateParams : NULL);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)osd);
            return 0;
        }
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (osd && hdc) {
                kc_osd_paint(osd, hdc);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_TIMER:
            if (osd && wparam == KC_OSD_TIMER_ID && osd->visible) {
                ULONGLONG elapsed = GetTickCount64() - osd->start_ms;
                if (elapsed < KC_OSD_FADE_IN_MS) {
                    BYTE a = (BYTE)((elapsed * KC_OSD_TARGET_ALPHA) / KC_OSD_FADE_IN_MS);
                    if (a != osd->alpha) {
                        osd->alpha = a;
                        SetLayeredWindowAttributes(hwnd, 0, osd->alpha, LWA_ALPHA);
                    }
                } else if (elapsed < KC_OSD_FADE_IN_MS + KC_OSD_HOLD_MS) {
                    if (osd->alpha != KC_OSD_TARGET_ALPHA) {
                        osd->alpha = (BYTE)KC_OSD_TARGET_ALPHA;
                        SetLayeredWindowAttributes(hwnd, 0, osd->alpha, LWA_ALPHA);
                    }
                    ULONGLONG hold_rem = (KC_OSD_FADE_IN_MS + KC_OSD_HOLD_MS) - elapsed;
                    if (hold_rem > 0ULL) {
                        SetTimer(hwnd, KC_OSD_TIMER_ID, (UINT)hold_rem, NULL);
                    }
                } else if (elapsed < KC_OSD_FADE_IN_MS + KC_OSD_HOLD_MS + KC_OSD_FADE_OUT_MS) {
                    SetTimer(hwnd, KC_OSD_TIMER_ID, KC_OSD_TICK_MS, NULL);
                    ULONGLONG f = elapsed - (KC_OSD_FADE_IN_MS + KC_OSD_HOLD_MS);
                    ULONGLONG rem = KC_OSD_FADE_OUT_MS - f;
                    BYTE a = (BYTE)((rem * KC_OSD_TARGET_ALPHA) / KC_OSD_FADE_OUT_MS);
                    if (a != osd->alpha) {
                        osd->alpha = a;
                        SetLayeredWindowAttributes(hwnd, 0, osd->alpha, LWA_ALPHA);
                    }
                } else {
                    kc_osd_hide(osd);
                }
            }
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

bool kc_osd_create(kc_osd_t *osd, HINSTANCE inst) {
    if (!osd) {
        return false;
    }
    memset(osd, 0, sizeof(*osd));
    osd->dpi = 96U;
    osd->accent = RGB(255, 106, 43);

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = kc_osd_wnd_proc;
    wc.hInstance = inst;
    wc.lpszClassName = KC_OSD_CLASS_NAME;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    RegisterClassExW(&wc);

    osd->hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        KC_OSD_CLASS_NAME,
        L"",
        WS_POPUP,
        0, 0, 240, 58,
        NULL, NULL, inst, osd);
    if (!osd->hwnd) {
        return false;
    }
    SetLayeredWindowAttributes(osd->hwnd, 0, 0, LWA_ALPHA);
    return true;
}

void kc_osd_destroy(kc_osd_t *osd) {
    if (!osd) {
        return;
    }
    kc_osd_hide(osd);
    if (osd->hwnd) {
        DestroyWindow(osd->hwnd);
        osd->hwnd = NULL;
    }
    if (osd->font_title) {
        DeleteObject(osd->font_title);
        osd->font_title = NULL;
    }
    if (osd->font_sub) {
        DeleteObject(osd->font_sub);
        osd->font_sub = NULL;
    }
}

void kc_osd_show_leds(kc_osd_t *osd,
                      const wchar_t *title,
                      const wchar_t *subtitle,
                      COLORREF accent,
                      const COLORREF *led_colors,
                      uint8_t led_count) {
    if (!osd || !osd->hwnd || !title || title[0] == L'\0') {
        return;
    }
    wcsncpy(osd->title, title, 95U);
    osd->title[95U] = L'\0';
    if (subtitle && subtitle[0] != L'\0') {
        wcsncpy(osd->subtitle, subtitle, 127U);
        osd->subtitle[127U] = L'\0';
    } else {
        osd->subtitle[0] = L'\0';
    }
    osd->accent = accent;
    uint8_t n = (led_colors && led_count > 0U)
        ? ((led_count <= KC_OSD_MAX_LEDS) ? led_count : (uint8_t)KC_OSD_MAX_LEDS)
        : 0U;
    osd->led_count = n;
    memset(osd->led_colors, 0, sizeof(osd->led_colors));
    for (uint8_t i = 0U; i < n; ++i) {
        osd->led_colors[i] = led_colors[i];
    }
    osd->dark_mode = kc_osd_is_dark_theme();
    kc_osd_measure_and_place(osd);
    osd->start_ms = GetTickCount64();
    osd->alpha = 32U;
    osd->visible = true;
    SetLayeredWindowAttributes(osd->hwnd, 0, osd->alpha, LWA_ALPHA);
    ShowWindow(osd->hwnd, SW_SHOWNOACTIVATE);
    InvalidateRect(osd->hwnd, NULL, TRUE);
    SetTimer(osd->hwnd, KC_OSD_TIMER_ID, KC_OSD_TICK_MS, NULL);
}

void kc_osd_show(kc_osd_t *osd, const wchar_t *title, const wchar_t *subtitle, COLORREF accent) {
    kc_osd_show_leds(osd, title, subtitle, accent, NULL, 0U);
}

void kc_osd_hide(kc_osd_t *osd) {
    if (!osd) {
        return;
    }
    if (osd->hwnd) {
        KillTimer(osd->hwnd, KC_OSD_TIMER_ID);
        ShowWindow(osd->hwnd, SW_HIDE);
    }
    osd->visible = false;
    osd->alpha = 0U;
}

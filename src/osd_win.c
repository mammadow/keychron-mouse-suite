#include "osd_win.h"

#include <string.h>

#define KC_OSD_CLASS_NAME     L"KeychronMouseSuiteOsdClass"
#define KC_OSD_TIMER_ID       1U
#define KC_OSD_TICK_MS        30U
#define KC_OSD_FADE_IN_MS     120ULL
#define KC_OSD_HOLD_MS        1500ULL
#define KC_OSD_FADE_OUT_MS    250ULL
#define KC_OSD_TARGET_ALPHA   242U

static int kc_osd_scale(const kc_osd_t *osd, int px) {
    UINT dpi = (osd && osd->dpi >= 96U) ? osd->dpi : 96U;
    return MulDiv(px, (int)dpi, 96);
}

static COLORREF kc_osd_blend(COLORREF fg, COLORREF bg, int pct) {
    int inv = 100 - pct;
    BYTE r = (BYTE)((GetRValue(fg) * pct + GetRValue(bg) * inv + 50) / 100);
    BYTE g = (BYTE)((GetGValue(fg) * pct + GetGValue(bg) * inv + 50) / 100);
    BYTE b = (BYTE)((GetBValue(fg) * pct + GetBValue(bg) * inv + 50) / 100);
    return RGB(r, g, b);
}

static int kc_osd_led_area_width(const kc_osd_t *osd, int *out_cap_w) {
    if (!osd || osd->led_count == 0U) {
        if (out_cap_w) *out_cap_w = 0;
        return 0;
    }
    int n = (osd->led_count <= KC_OSD_MAX_LEDS) ? (int)osd->led_count : (int)KC_OSD_MAX_LEDS;
    int dot_d = kc_osd_scale(osd, 12);
    int dot_gap = kc_osd_scale(osd, 7);
    int cap_pad = kc_osd_scale(osd, 10);
    int cap_w = 2 * cap_pad + n * dot_d + (n - 1) * dot_gap;
    if (out_cap_w) *out_cap_w = cap_w;
    return cap_w + kc_osd_scale(osd, 12);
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
        SetWindowRgn(hwnd, rgn, TRUE);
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
    osd->font_title = CreateFontW(-kc_osd_scale(osd, 15), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    osd->font_sub = CreateFontW(-kc_osd_scale(osd, 13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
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

    UINT new_dpi = GetDpiForWindow(osd->hwnd);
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

    int led_area_w = kc_osd_led_area_width(osd, NULL);
    int min_w = kc_osd_scale(osd, 220);
    int max_w = kc_osd_scale(osd, 460);
    int pad_w = kc_osd_scale(osd, 42);
    int w = text_w + pad_w + led_area_w;
    if (w < min_w) w = min_w;
    if (w > max_w) w = max_w;
    int h = kc_osd_scale(osd, (osd->subtitle[0] != L'\0') ? 58 : 44);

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

    COLORREF bg = osd->dark_mode ? RGB(20, 23, 30) : RGB(248, 249, 252);
    COLORREF border = osd->dark_mode ? RGB(52, 59, 76) : RGB(208, 214, 226);
    COLORREF fg_title = osd->dark_mode ? RGB(244, 246, 250) : RGB(24, 28, 36);
    COLORREF fg_sub = osd->dark_mode ? RGB(166, 175, 194) : RGB(88, 96, 114);
    COLORREF accent = (osd->accent != 0U) ? osd->accent : RGB(255, 106, 43);

    HBRUSH bg_br = CreateSolidBrush(bg);
    FillRect(mem, &rc, bg_br);
    DeleteObject(bg_br);

    HBRUSH bd_br = CreateSolidBrush(border);
    FrameRect(mem, &rc, bd_br);
    DeleteObject(bd_br);

    int bar_w = kc_osd_scale(osd, 4);
    int bar_pad = kc_osd_scale(osd, 10);
    RECT bar_rc = {
        kc_osd_scale(osd, 10),
        bar_pad,
        kc_osd_scale(osd, 10) + bar_w,
        h - bar_pad
    };
    uint8_t nleds = (osd->led_count <= KC_OSD_MAX_LEDS) ? osd->led_count : (uint8_t)KC_OSD_MAX_LEDS;
    if (nleds == 0U) {
        HBRUSH ac_br = CreateSolidBrush(accent);
        FillRect(mem, &bar_rc, ac_br);
        DeleteObject(ac_br);
    } else {
        int total_h = bar_rc.bottom - bar_rc.top;
        int cur_y = bar_rc.top;
        bool has_white = false;
        for (uint8_t k = 0U; k < nleds; ++k) {
            int next_y = (k + 1U == nleds)
                ? bar_rc.bottom
                : (bar_rc.top + (total_h * (int)(k + 1U)) / (int)nleds);
            RECT seg = {bar_rc.left, cur_y, bar_rc.right, next_y};
            COLORREF scol = osd->led_colors[k];
            if (scol == RGB(255, 255, 255)) {
                has_white = true;
            }
            HBRUSH sbr = CreateSolidBrush(scol);
            FillRect(mem, &seg, sbr);
            DeleteObject(sbr);
            cur_y = next_y;
        }
        if (has_white && !osd->dark_mode) {
            HBRUSH wbd = CreateSolidBrush(RGB(148, 163, 184));
            FrameRect(mem, &bar_rc, wbd);
            DeleteObject(wbd);
        }
    }

    int cap_w = 0;
    int led_area_w = kc_osd_led_area_width(osd, &cap_w);

    SetBkMode(mem, TRANSPARENT);
    int tx = bar_rc.right + kc_osd_scale(osd, 10);
    int tw = w - tx - kc_osd_scale(osd, 14) - led_area_w;
    if (tw < 20) tw = 20;

    if (osd->subtitle[0] != L'\0') {
        RECT r1 = {tx, kc_osd_scale(osd, 9), tx + tw, kc_osd_scale(osd, 31)};
        HGDIOBJ old_f = SelectObject(mem, osd->font_title);
        SetTextColor(mem, fg_title);
        DrawTextW(mem, osd->title, -1, &r1, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        RECT r2 = {tx, kc_osd_scale(osd, 31), tx + tw, h - kc_osd_scale(osd, 8)};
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

    if (nleds > 0U && cap_w > 0) {
        COLORREF cap_bg = RGB(11, 14, 20);
        COLORREF cap_bd = osd->dark_mode ? RGB(54, 62, 80) : RGB(148, 158, 176);
        int cap_h = kc_osd_scale(osd, 26);
        int cap_x = w - kc_osd_scale(osd, 12) - cap_w;
        int cap_y = (h - cap_h) / 2;

        HBRUSH cbr = CreateSolidBrush(cap_bg);
        HPEN cpen = CreatePen(PS_SOLID, 1, cap_bd);
        HGDIOBJ ob = SelectObject(mem, cbr);
        HGDIOBJ op = SelectObject(mem, cpen);
        RoundRect(mem, cap_x, cap_y, cap_x + cap_w, cap_y + cap_h, cap_h, cap_h);
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(cbr);
        DeleteObject(cpen);

        int dot_d = kc_osd_scale(osd, 12);
        int dot_gap = kc_osd_scale(osd, 7);
        int cap_pad = kc_osd_scale(osd, 10);
        int halo_pad = kc_osd_scale(osd, 2);
        int cy = cap_y + cap_h / 2;

        for (uint8_t k = 0U; k < nleds; ++k) {
            COLORREF lcol = osd->led_colors[k];
            int cx = cap_x + cap_pad + (int)k * (dot_d + dot_gap) + dot_d / 2;
            int dl = cx - dot_d / 2;
            int dt = cy - dot_d / 2;
            int dr = dl + dot_d;
            int db = dt + dot_d;

            COLORREF halo_col = kc_osd_blend(lcol, cap_bg, 34);
            HBRUSH hbr = CreateSolidBrush(halo_col);
            HPEN hpen = CreatePen(PS_SOLID, 1, halo_col);
            ob = SelectObject(mem, hbr);
            op = SelectObject(mem, hpen);
            Ellipse(mem, dl - halo_pad, dt - halo_pad, dr + halo_pad, db + halo_pad);
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(hbr);
            DeleteObject(hpen);

            COLORREF rim_col = kc_osd_blend(lcol, RGB(255, 255, 255), 18);
            HBRUSH dbr = CreateSolidBrush(lcol);
            HPEN dpen = CreatePen(PS_SOLID, 1, rim_col);
            ob = SelectObject(mem, dbr);
            op = SelectObject(mem, dpen);
            Ellipse(mem, dl, dt, dr, db);
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(dbr);
            DeleteObject(dpen);

            int glint_d = dot_d / 3;
            if (glint_d >= 2) {
                int gx = dl + dot_d / 5;
                int gy = dt + dot_d / 5;
                COLORREF gcol = kc_osd_blend(lcol, RGB(255, 255, 255), 65);
                HBRUSH gbr = CreateSolidBrush(gcol);
                HPEN gpen = CreatePen(PS_SOLID, 1, gcol);
                ob = SelectObject(mem, gbr);
                op = SelectObject(mem, gpen);
                Ellipse(mem, gx, gy, gx + glint_d, gy + glint_d);
                SelectObject(mem, ob);
                SelectObject(mem, op);
                DeleteObject(gbr);
                DeleteObject(gpen);
            }
        }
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
                } else if (elapsed < KC_OSD_FADE_IN_MS + KC_OSD_HOLD_MS + KC_OSD_FADE_OUT_MS) {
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

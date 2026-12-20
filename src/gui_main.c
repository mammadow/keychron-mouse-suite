#include "gui_state.h"
#include "settings_win.h"
#include "version.h"

#include <dbt.h>
#include <hidsdi.h>
#include <math.h>
#include <objbase.h>
#include <shellapi.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KC_GUI_WND_CLASS  L"KeychronMouseGuiWnd"
#define KC_PAGE_WND_CLASS L"KeychronMouseTabPage"
#define KC_TOAST_WND_CLASS L"KeychronGuiToastWnd"
#define KC_GUI_MUTEX_NAME L"Local\\KeychronMouseGuiMutex"
#define IDI_GUI_ICON      101U

static kc_gui_app_t g_gui;

typedef struct kc_font_remap {
    HFONT old_ui, new_ui;
    HFONT old_small, new_small;
    HFONT old_bold, new_bold;
    HFONT old_section, new_section;
    HFONT old_title, new_title;
    HFONT old_mono, new_mono;
} kc_font_remap_t;

static BOOL CALLBACK kc_remap_child_font_cb(HWND child, LPARAM lparam) {
    const kc_font_remap_t *rm = (const kc_font_remap_t *)lparam;
    HFONT cur = (HFONT)SendMessageW(child, WM_GETFONT, 0, 0);
    HFONT next = NULL;
    if (cur && cur == rm->old_bold) next = rm->new_bold;
    else if (cur && cur == rm->old_small) next = rm->new_small;
    else if (cur && cur == rm->old_section) next = rm->new_section;
    else if (cur && cur == rm->old_mono) next = rm->new_mono;
    else if (cur && cur == rm->old_title) next = rm->new_title;
    else if (cur && cur == rm->old_ui) next = rm->new_ui;
    if (next) {
        SendMessageW(child, WM_SETFONT, (WPARAM)next, FALSE);
    }
    return TRUE;
}

static void kc_gui_rebuild_resources(kc_gui_app_t *app) {
    HFONT old_ui = app->font_ui;
    HFONT old_small = app->font_small;
    HFONT old_bold = app->font_bold;
    HFONT old_section = app->font_section;
    HFONT old_title = app->font_title;
    HFONT old_mono = app->font_mono;
    const wchar_t *ui_face = kc_theme_ui_font_name();

    app->font_ui = CreateFontW(-kc_scale(app, 14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, ui_face);
    app->font_small = CreateFontW(-kc_scale(app, 12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, ui_face);
    app->font_bold = CreateFontW(-kc_scale(app, 14), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, ui_face);
    app->font_section = CreateFontW(-kc_scale(app, 15), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, ui_face);
    app->font_title = CreateFontW(-kc_scale(app, 20), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, ui_face);
    app->font_mono = CreateFontW(-kc_scale(app, 13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");

    if (app->hwnd) {
        kc_font_remap_t rm = {
            old_ui, app->font_ui,
            old_small, app->font_small,
            old_bold, app->font_bold,
            old_section, app->font_section,
            old_title, app->font_title,
            old_mono, app->font_mono
        };
        EnumChildWindows(app->hwnd, kc_remap_child_font_cb, (LPARAM)&rm);
    }

    if (old_ui) DeleteObject(old_ui);
    if (old_small) DeleteObject(old_small);
    if (old_bold) DeleteObject(old_bold);
    if (old_section) DeleteObject(old_section);
    if (old_title) DeleteObject(old_title);
    if (old_mono) DeleteObject(old_mono);
}

void kc_gui_set_status(kc_gui_app_t *app, const wchar_t *text) {
    if (!app) {
        return;
    }
    wcsncpy(app->status_text, text ? text : L"", 255);
    app->status_text[255] = L'\0';
    if (app->hwnd) {
        RECT crc;
        GetClientRect(app->hwnd, &crc);
        int sb_h = kc_scale(app, 28);
        RECT src = {0, crc.bottom - sb_h, crc.right, crc.bottom};
        InvalidateRect(app->hwnd, &src, FALSE);
    }
}

static bool kc_gui_toast_can_show(const kc_gui_app_t *app) {
    if (!app || !app->hwnd || !app->toast_visible || app->toast_text[0] == L'\0') {
        return false;
    }
    if (IsIconic(app->hwnd) || !IsWindowVisible(app->hwnd) ||
        !IsWindowEnabled(app->hwnd) || app->modal_depth > 0) {
        return false;
    }
    HWND fg = GetForegroundWindow();
    if (fg != app->hwnd && fg != app->toast_hwnd) {
        return false;
    }
    return true;
}

static BYTE kc_gui_toast_current_alpha(const kc_gui_app_t *app) {
    if (!app || !app->toast_visible) {
        return 0U;
    }
    ULONGLONG now = GetTickCount64();
    if (now >= app->toast_until_ms) {
        return 0U;
    }
    ULONGLONG rem = app->toast_until_ms - now;
    if (rem < 220ULL) {
        return (BYTE)((rem * 255ULL) / 220ULL);
    }
    return 255U;
}

static POINT kc_gui_toast_calc_dst(const kc_gui_app_t *app, int total_w, int sh_pad) {
    RECT crc;
    GetClientRect(app->hwnd, &crc);
    int client_w = crc.right - crc.left;
    int sb_w = kc_scale(app, 224);
    if (sb_w >= client_w - kc_scale(app, 80)) {
        sb_w = 0;
    }
    POINT anchor_pt = {sb_w + (client_w - sb_w) / 2, kc_scale(app, 68)};
    ClientToScreen(app->hwnd, &anchor_pt);
    POINT dst_pt = {anchor_pt.x - total_w / 2, anchor_pt.y - sh_pad};
    return dst_pt;
}

static void kc_gui_toast_render(kc_gui_app_t *app, BYTE const_alpha) {
    if (!app || !app->hwnd || !app->toast_hwnd) {
        return;
    }
    if (!kc_gui_toast_can_show(app) || const_alpha == 0U) {
        ShowWindow(app->toast_hwnd, SW_HIDE);
        return;
    }
    RECT crc;
    GetClientRect(app->hwnd, &crc);
    int client_w = crc.right - crc.left;
    int sb_w = kc_scale(app, 224);
    if (sb_w >= client_w - kc_scale(app, 80)) {
        sb_w = 0;
    }
    int max_pill_w = (client_w - sb_w) - kc_scale(app, 48);
    if (max_pill_w < kc_scale(app, 180)) {
        max_pill_w = kc_scale(app, 180);
    }

    HDC screen_dc = GetDC(NULL);
    if (!screen_dc) {
        return;
    }

    int pad_x = kc_scale(app, 20);
    int icon_d = kc_scale(app, 18);
    int icon_gap = kc_scale(app, 10);
    int pill_h = kc_scale(app, 42);
    int sh_pad = kc_scale(app, 10);

    HFONT use_font = app->font_bold ? app->font_bold : app->font_ui;
    HDC calc_dc = CreateCompatibleDC(screen_dc);
    HGDIOBJ of_calc = calc_dc ? SelectObject(calc_dc, use_font) : NULL;
    RECT tr_calc = {0, 0, max_pill_w - 2 * pad_x - icon_d - icon_gap, pill_h};
    if (calc_dc) {
        DrawTextW(calc_dc, app->toast_text, -1, &tr_calc,
                  DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
        SelectObject(calc_dc, of_calc);
        DeleteDC(calc_dc);
    }
    int text_w = tr_calc.right - tr_calc.left;
    int max_tw = max_pill_w - 2 * pad_x - icon_d - icon_gap;
    if (text_w > max_tw) text_w = max_tw;
    if (text_w < kc_scale(app, 40)) text_w = kc_scale(app, 40);

    int pill_w = pad_x * 2 + icon_d + icon_gap + text_w;
    int total_w = pill_w + sh_pad * 2;
    int total_h = pill_h + sh_pad * 2;

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = total_w;
    bmi.bmiHeader.biHeight = -total_h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HDC mem_dc = CreateCompatibleDC(screen_dc);
    HBITMAP bmp = mem_dc ? CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0U) : NULL;
    if (!mem_dc || !bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        if (mem_dc) DeleteDC(mem_dc);
        ReleaseDC(NULL, screen_dc);
        return;
    }
    HGDIOBJ obmp = SelectObject(mem_dc, bmp);
    uint32_t *px = (uint32_t *)bits;
    memset(px, 0, (size_t)total_w * (size_t)total_h * sizeof(uint32_t));

    bool dark = app->theme.dark;
    float fill_r = dark ? 48.0f : 255.0f;
    float fill_g = dark ? 50.0f : 255.0f;
    float fill_b = dark ? 56.0f : 255.0f;
    float fill_a = dark ? 246.0f : 248.0f;

    float bd_r = dark ? 96.0f : 202.0f;
    float bd_g = dark ? 100.0f : 208.0f;
    float bd_b = dark ? 112.0f : 220.0f;
    float bd_a = dark ? 224.0f : 238.0f;

    float sh_max_a = dark ? 58.0f : 30.0f;
    float rad = (float)pill_h * 0.5f;
    float cx = (float)total_w * 0.5f;
    float cy = (float)total_h * 0.5f;
    float hx = (float)pill_w * 0.5f - rad;
    if (hx < 0.0f) hx = 0.0f;

    for (int y = 0; y < total_h; ++y) {
        float py = (float)y + 0.5f - cy;
        float ay = fabsf(py);
        uint32_t *row = px + (size_t)y * (size_t)total_w;
        for (int x = 0; x < total_w; ++x) {
            float pxf = (float)x + 0.5f - cx;
            float ax = fabsf(pxf) - hx;
            if (ax < 0.0f) ax = 0.0f;
            float dist = sqrtf(ax * ax + ay * ay) - rad;
            float sy_off = fabsf(py - 2.0f);
            float sh_dist = sqrtf(ax * ax + sy_off * sy_off) - rad;

            float cov = 0.5f - dist;
            if (cov < 0.0f) cov = 0.0f;
            if (cov > 1.0f) cov = 1.0f;

            float bd_cov = 0.0f;
            if (dist > -1.8f && dist < 1.0f) {
                float d0 = fabsf(dist + 0.45f);
                bd_cov = 1.0f - d0 / 0.95f;
                if (bd_cov < 0.0f) bd_cov = 0.0f;
                if (bd_cov > 1.0f) bd_cov = 1.0f;
            }

            float sa = 0.0f;
            if (sh_dist > -0.5f && sh_dist < (float)sh_pad) {
                float t = 1.0f - (sh_dist / (float)sh_pad);
                if (t > 0.0f && t <= 1.0f) {
                    sa = sh_max_a * t * t;
                }
            }

            float out_r = 0.0f, out_g = 0.0f, out_b = 0.0f, out_a = 0.0f;
            if (sa > 0.0f) {
                out_a = sa;
            }
            if (cov > 0.0f) {
                float ia = fill_a * cov;
                float ia_n = ia / 255.0f;
                float oa_n = out_a / 255.0f;
                float na = ia_n + oa_n * (1.0f - ia_n);
                if (na > 0.0f) {
                    out_r = (fill_r * ia_n + out_r * oa_n * (1.0f - ia_n)) / na;
                    out_g = (fill_g * ia_n + out_g * oa_n * (1.0f - ia_n)) / na;
                    out_b = (fill_b * ia_n + out_b * oa_n * (1.0f - ia_n)) / na;
                    out_a = na * 255.0f;
                }
            }
            if (bd_cov > 0.0f) {
                float ba = (bd_a * bd_cov) / 255.0f;
                float oa_n = out_a / 255.0f;
                float na = ba + oa_n * (1.0f - ba);
                if (na > 0.0f) {
                    out_r = (bd_r * ba + out_r * oa_n * (1.0f - ba)) / na;
                    out_g = (bd_g * ba + out_g * oa_n * (1.0f - ba)) / na;
                    out_b = (bd_b * ba + out_b * oa_n * (1.0f - ba)) / na;
                    out_a = na * 255.0f;
                }
            }
            if (out_a > 0.5f) {
                float pm = out_a / 255.0f;
                uint32_t ir = (uint32_t)(out_r * pm + 0.5f);
                uint32_t ig = (uint32_t)(out_g * pm + 0.5f);
                uint32_t ib = (uint32_t)(out_b * pm + 0.5f);
                uint32_t ia = (uint32_t)(out_a + 0.5f);
                if (ir > 255U) ir = 255U;
                if (ig > 255U) ig = 255U;
                if (ib > 255U) ib = 255U;
                if (ia > 255U) ia = 255U;
                row[x] = (ia << 24) | (ir << 16) | (ig << 8) | ib;
            }
        }
    }

    /* Render semantic icon + text onto an opaque scratch RGB DIB to avoid GDI alpha stripping */
    COLORREF pill_rgb = RGB((BYTE)fill_r, (BYTE)fill_g, (BYTE)fill_b);
    int inner_x = sh_pad + pad_x - kc_scale(app, 2);
    int inner_y = sh_pad + kc_scale(app, 4);
    int inner_w = pill_w - 2 * (pad_x - kc_scale(app, 2));
    int inner_h = pill_h - kc_scale(app, 8);
    if (inner_w > 12 && inner_h > 12) {
        BITMAPINFO tbmi;
        memset(&tbmi, 0, sizeof(tbmi));
        tbmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        tbmi.bmiHeader.biWidth = inner_w;
        tbmi.bmiHeader.biHeight = -inner_h;
        tbmi.bmiHeader.biPlanes = 1;
        tbmi.bmiHeader.biBitCount = 32;
        tbmi.bmiHeader.biCompression = BI_RGB;
        void *tbits = NULL;
        HDC tdc = CreateCompatibleDC(screen_dc);
        HBITMAP tbmp = tdc ? CreateDIBSection(screen_dc, &tbmi, DIB_RGB_COLORS, &tbits, NULL, 0U) : NULL;
        if (tdc && tbmp && tbits) {
            HGDIOBJ otb = SelectObject(tdc, tbmp);
            RECT irc = {0, 0, inner_w, inner_h};
            HBRUSH ibg = CreateSolidBrush(pill_rgb);
            FillRect(tdc, &irc, ibg);
            DeleteObject(ibg);

            COLORREF ic_col = (app->toast_kind == KC_TOAST_WARN) ? RGB(245, 166, 35)
                            : ((app->toast_kind == KC_TOAST_OK) ? app->theme.success
                                                                : app->theme.info);
            int ix = kc_scale(app, 2);
            int iy = (inner_h - icon_d) / 2;
            kc_aa2x_t aa_ic;
            if (kc_theme_aa2x_begin(&aa_ic, tdc, icon_d, icon_d, pill_rgb)) {
                int d2 = icon_d * 2;
                int pw = (icon_d >= 20) ? 4 : 3;
                HPEN cpen = CreatePen(PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, pw, ic_col);
                HGDIOBJ op = SelectObject(aa_ic.dc, cpen);
                HGDIOBJ ob = SelectObject(aa_ic.dc, GetStockObject(NULL_BRUSH));
                Ellipse(aa_ic.dc, 2, 2, d2 - 2, d2 - 2);
                if (app->toast_kind == KC_TOAST_WARN) {
                    int mx = d2 / 2;
                    MoveToEx(aa_ic.dc, mx, (d2 * 26) / 100, NULL);
                    LineTo(aa_ic.dc, mx, (d2 * 57) / 100);
                    HBRUSH dbr = CreateSolidBrush(ic_col);
                    HPEN dpen = CreatePen(PS_NULL, 0, ic_col);
                    SelectObject(aa_ic.dc, dbr);
                    SelectObject(aa_ic.dc, dpen);
                    int dr = (d2 >= 36) ? 3 : 2;
                    int dy = (d2 * 72) / 100;
                    Ellipse(aa_ic.dc, mx - dr, dy - dr, mx + dr, dy + dr);
                    SelectObject(aa_ic.dc, cpen);
                    SelectObject(aa_ic.dc, GetStockObject(NULL_BRUSH));
                    DeleteObject(dbr);
                    DeleteObject(dpen);
                } else if (app->toast_kind == KC_TOAST_OK) {
                    POINT chk[3] = {
                        {(d2 * 28) / 100, (d2 * 52) / 100},
                        {(d2 * 44) / 100, (d2 * 68) / 100},
                        {(d2 * 73) / 100, (d2 * 34) / 100}
                    };
                    Polyline(aa_ic.dc, chk, 3);
                } else {
                    int mx = d2 / 2;
                    MoveToEx(aa_ic.dc, mx, (d2 * 45) / 100, NULL);
                    LineTo(aa_ic.dc, mx, (d2 * 74) / 100);
                    HBRUSH dbr = CreateSolidBrush(ic_col);
                    HPEN dpen = CreatePen(PS_NULL, 0, ic_col);
                    SelectObject(aa_ic.dc, dbr);
                    SelectObject(aa_ic.dc, dpen);
                    int dr = (d2 >= 36) ? 3 : 2;
                    int dy = (d2 * 29) / 100;
                    Ellipse(aa_ic.dc, mx - dr, dy - dr, mx + dr, dy + dr);
                    SelectObject(aa_ic.dc, cpen);
                    SelectObject(aa_ic.dc, GetStockObject(NULL_BRUSH));
                    DeleteObject(dbr);
                    DeleteObject(dpen);
                }
                SelectObject(aa_ic.dc, op);
                SelectObject(aa_ic.dc, ob);
                DeleteObject(cpen);
                kc_theme_aa2x_end(&aa_ic, tdc, ix, iy);
            }

            SetBkMode(tdc, TRANSPARENT);
            HFONT of = (HFONT)SelectObject(tdc, use_font);
            SetTextColor(tdc, dark ? RGB(242, 244, 248) : RGB(24, 28, 36));
            RECT trc = {ix + icon_d + icon_gap, 0, inner_w - kc_scale(app, 2), inner_h};
            DrawTextW(tdc, app->toast_text, -1, &trc,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            SelectObject(tdc, of);
            GdiFlush();

            const uint32_t *tpx = (const uint32_t *)tbits;
            uint32_t pa = (uint32_t)(fill_a + 0.5f);
            for (int y = 0; y < inner_h; ++y) {
                int dy = inner_y + y;
                if (dy < 0 || dy >= total_h) continue;
                float d_ay = fabsf((float)dy + 0.5f - cy);
                uint32_t *dst_row = px + (size_t)dy * (size_t)total_w;
                const uint32_t *src_row = tpx + (size_t)y * (size_t)inner_w;
                for (int x = 0; x < inner_w; ++x) {
                    int dx = inner_x + x;
                    if (dx < 0 || dx >= total_w) continue;
                    float d_pxf = (float)dx + 0.5f - cx;
                    float d_ax = fabsf(d_pxf) - hx;
                    if (d_ax < 0.0f) d_ax = 0.0f;
                    float d_dist = sqrtf(d_ax * d_ax + d_ay * d_ay) - rad;
                    if (d_dist > -1.5f) continue;
                    uint32_t c = src_row[x];
                    uint32_t r = ((c >> 16) & 0xFFU) * pa / 255U;
                    uint32_t g = ((c >> 8) & 0xFFU) * pa / 255U;
                    uint32_t b = (c & 0xFFU) * pa / 255U;
                    dst_row[dx] = (pa << 24) | (r << 16) | (g << 8) | b;
                }
            }
            SelectObject(tdc, otb);
        }
        if (tbmp) DeleteObject(tbmp);
        if (tdc) DeleteDC(tdc);
    }

    POINT dst_pt = kc_gui_toast_calc_dst(app, total_w, sh_pad);
    SIZE sz = {total_w, total_h};
    POINT src_pt = {0, 0};
    BLENDFUNCTION bf;
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = const_alpha;
    bf.AlphaFormat = AC_SRC_ALPHA;

    UpdateLayeredWindow(app->toast_hwnd, screen_dc, &dst_pt, &sz, mem_dc, &src_pt, 0, &bf, ULW_ALPHA);
    app->toast_w = total_w;
    app->toast_h = total_h;
    app->toast_sh_pad = sh_pad;
    if (const_alpha > 0U && !IsWindowVisible(app->toast_hwnd)) {
        ShowWindow(app->toast_hwnd, SW_SHOWNOACTIVATE);
    }

    SelectObject(mem_dc, obmp);
    DeleteObject(bmp);
    DeleteDC(mem_dc);
    ReleaseDC(NULL, screen_dc);
}

static void kc_gui_toast_reposition(kc_gui_app_t *app) {
    if (!app || !app->toast_hwnd) {
        return;
    }
    if (!kc_gui_toast_can_show(app)) {
        kc_gui_hide_toast(app);
        return;
    }
    if (app->toast_w <= 0) {
        kc_gui_toast_render(app, kc_gui_toast_current_alpha(app));
        return;
    }
    POINT dst_pt = kc_gui_toast_calc_dst(app, app->toast_w, app->toast_sh_pad);
    UpdateLayeredWindow(app->toast_hwnd, NULL, &dst_pt, NULL, NULL, NULL, 0, NULL, 0);
}

static void kc_gui_toast_set_alpha(kc_gui_app_t *app, BYTE alpha) {
    if (!app || !app->toast_hwnd) {
        return;
    }
    BLENDFUNCTION bf;
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = alpha;
    bf.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(app->toast_hwnd, NULL, NULL, NULL, NULL, NULL, 0, &bf, ULW_ALPHA);
}

void kc_gui_hide_toast(kc_gui_app_t *app) {
    if (!app) {
        return;
    }
    app->toast_visible = false;
    app->toast_w = 0;
    app->toast_h = 0;
    if (app->hwnd) {
        KillTimer(app->hwnd, TIMER_TOAST);
    }
    if (app->toast_hwnd) {
        ShowWindow(app->toast_hwnd, SW_HIDE);
    }
}

void kc_gui_show_toast(kc_gui_app_t *app, kc_toast_kind_t kind, const wchar_t *text) {
    if (!app || !app->hwnd || !text || text[0] == L'\0') {
        return;
    }
    if (!app->toast_hwnd) {
        app->toast_hwnd = CreateWindowExW(
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
            KC_TOAST_WND_CLASS, L"",
            WS_POPUP,
            0, 0, 10, 10,
            app->hwnd, NULL, app->hinst, NULL);
        if (!app->toast_hwnd) {
            return;
        }
    }
    app->toast_kind = kind;
    wcsncpy(app->toast_text, text, 191);
    app->toast_text[191] = L'\0';
    app->toast_until_ms = GetTickCount64() + 2600ULL;
    app->toast_visible = true;
    if (!kc_gui_toast_can_show(app)) {
        kc_gui_hide_toast(app);
        return;
    }
    kc_gui_toast_render(app, 255U);
    SetTimer(app->hwnd, TIMER_TOAST, 33U, NULL);
}

static void kc_gui_sidebar_metrics(const kc_gui_app_t *app,
                                   int client_h,
                                   int *out_sb_w,
                                   int *out_hdr_h,
                                   int *out_status_h,
                                   int *out_footer_top,
                                   int out_nav_y[KC_GUI_TAB_COUNT],
                                   int out_grp_y[3],
                                   int *out_nav_h) {
    int sw = kc_scale(app, 224);
    int hh = kc_scale(app, 58);
    int st_h = kc_scale(app, 28);
    int foot_h = kc_scale(app, 86);
    int foot_top = client_h - st_h - foot_h;

    int nav_h = kc_scale(app, 34);
    int item_step = kc_scale(app, 36);
    int lbl_h = kc_scale(app, 20);
    int grp_gap = kc_scale(app, 12);
    int g0_y = kc_scale(app, 150);

    int need_h = g0_y + 3 * lbl_h + 8 * item_step + 2 * grp_gap + kc_scale(app, 14);
    if (need_h > foot_top) {
        int over = need_h - foot_top;
        int cut_gap = over / 2;
        if (cut_gap > kc_scale(app, 8)) cut_gap = kc_scale(app, 8);
        grp_gap -= cut_gap;
        over -= cut_gap * 2;
        if (over > 0) {
            int cut_step = (over + 7) / 8;
            if (cut_step > kc_scale(app, 6)) cut_step = kc_scale(app, 6);
            item_step -= cut_step;
            nav_h = item_step - kc_scale(app, 2);
            if (nav_h < kc_scale(app, 26)) nav_h = kc_scale(app, 26);
        }
    }

    int y = g0_y;
    out_grp_y[0] = y;
    y += lbl_h;
    for (int i = 0; i < 4; ++i) {
        out_nav_y[i] = y;
        y += item_step;
    }
    y += grp_gap;
    out_grp_y[1] = y;
    y += lbl_h;
    for (int i = 4; i < 7; ++i) {
        out_nav_y[i] = y;
        y += item_step;
    }
    y += grp_gap;
    out_grp_y[2] = y;
    y += lbl_h;
    out_nav_y[7] = y;

    if (out_sb_w) *out_sb_w = sw;
    if (out_hdr_h) *out_hdr_h = hh;
    if (out_status_h) *out_status_h = st_h;
    if (out_footer_top) *out_footer_top = foot_top;
    if (out_nav_h) *out_nav_h = nav_h;
}

static void kc_gui_paint_chrome(kc_gui_app_t *app, HDC hdc, int client_w, int client_h) {
    if (client_w <= 0 || client_h <= 0) {
        return;
    }
    const kc_gui_theme_t *th = &app->theme;
    int sb_w = 0, hdr_h = 0, st_h = 0, foot_top = 0, nav_h = 0;
    int nav_y[KC_GUI_TAB_COUNT] = {0};
    int grp_y[3] = {0};
    kc_gui_sidebar_metrics(app, client_h, &sb_w, &hdr_h, &st_h, &foot_top, nav_y, grp_y, &nav_h);

    /* ---- Left Sidebar Rail (Double-buffered) ---- */
    int rail_h = client_h - st_h;
    if (rail_h > 0 && sb_w > 0) {
        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, sb_w, rail_h);
        if (mem && bmp) {
            HGDIOBJ obmp = SelectObject(mem, bmp);

            RECT bg = {0, 0, sb_w, rail_h};
            HBRUSH br_sb = CreateSolidBrush(th->bg_header);
            FillRect(mem, &bg, br_sb);
            DeleteObject(br_sb);

            /* Vertical right hairline */
            HPEN rpen = CreatePen(PS_SOLID, 1, th->border_card);
            HGDIOBJ op = SelectObject(mem, rpen);
            MoveToEx(mem, sb_w - 1, 0, NULL);
            LineTo(mem, sb_w - 1, rail_h);
            SelectObject(mem, op);
            DeleteObject(rpen);

            /* Official Keychron M7 8K thumbnail plinth */
            int text_x = kc_scale(app, 14);
            int top_y = kc_scale(app, 14);
            if (app->device_img_px && app->device_img_w > 0 && app->device_img_h > 0) {
                int bw = kc_scale(app, 42);
                int bh = kc_scale(app, 56);
                kc_aa2x_t aa_dev;
                if (kc_theme_aa2x_begin(&aa_dev, mem, bw, bh, th->bg_header)) {
                    int rad = kc_scale(app, 10) * 2;
                    HBRUSH tbr = CreateSolidBrush(th->bg_card);
                    HPEN tpen = CreatePen(PS_SOLID, 2, th->border_card);
                    HGDIOBJ ob = SelectObject(aa_dev.dc, tbr);
                    op = SelectObject(aa_dev.dc, tpen);
                    RoundRect(aa_dev.dc, 1, 1, aa_dev.w * 2 - 1, aa_dev.h * 2 - 1, rad, rad);
                    SelectObject(aa_dev.dc, ob);
                    SelectObject(aa_dev.dc, op);
                    DeleteObject(tbr);
                    DeleteObject(tpen);
                    GdiFlush();

                    int buf_w = aa_dev.w * 2;
                    int buf_h = aa_dev.h * 2;
                    int pad = kc_scale(app, 4) * 2;
                    int avail_w = buf_w - 2 * pad;
                    int avail_h = buf_h - 2 * pad;
                    int dh = avail_h;
                    int dw = (dh * app->device_img_w) / app->device_img_h;
                    if (dw > avail_w) {
                        dw = avail_w;
                        dh = (dw * app->device_img_h) / app->device_img_w;
                    }
                    kc_theme_blit_rgba(aa_dev.px, buf_w, buf_h,
                                       app->device_img_px, app->device_img_w, app->device_img_h,
                                       (buf_w - dw) / 2, (buf_h - dh) / 2, dw, dh);
                    kc_theme_aa2x_end(&aa_dev, mem, kc_scale(app, 14), top_y);
                    text_x = kc_scale(app, 14) + bw + kc_scale(app, 10);
                }
            }

            SetBkMode(mem, TRANSPARENT);
            HFONT old_f = (HFONT)SelectObject(mem, app->font_section);
            SetTextColor(mem, th->text_primary);
            const char *mname = kc_model_name_for_pid(app->dev.paired_pid ? app->dev.paired_pid : KC_M7_PID);
            if (!mname) {
                mname = "Keychron M7 8K";
            }
            wchar_t title_w[64];
            kc_gui_utf8_to_wide(mname, title_w, 64);
            RECT trc = {text_x, top_y + kc_scale(app, 1), sb_w - kc_scale(app, 12), top_y + kc_scale(app, 22)};
            DrawTextW(mem, title_w, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            /* Live status dot + link/battery line */
            COLORREF dot_c = app->dev.online
                ? ((app->dev.link == KC_LINK_24G) ? th->success : th->info)
                : th->warning;
            int dd = kc_scale(app, 7);
            int dy = top_y + kc_scale(app, 27);
            kc_aa2x_t aa_dot;
            if (kc_theme_aa2x_begin(&aa_dot, mem, dd, dd, th->bg_header)) {
                HBRUSH dbr = CreateSolidBrush(dot_c);
                HPEN dpen = CreatePen(PS_SOLID, 1, dot_c);
                HGDIOBJ ob = SelectObject(aa_dot.dc, dbr);
                op = SelectObject(aa_dot.dc, dpen);
                Ellipse(aa_dot.dc, 0, 0, dd * 2, dd * 2);
                SelectObject(aa_dot.dc, ob);
                SelectObject(aa_dot.dc, op);
                DeleteObject(dbr);
                DeleteObject(dpen);
                kc_theme_aa2x_end(&aa_dot, mem, text_x, dy);
            } else {
                HBRUSH dbr = CreateSolidBrush(dot_c);
                HPEN dpen = CreatePen(PS_SOLID, 1, dot_c);
                HGDIOBJ ob = SelectObject(mem, dbr);
                op = SelectObject(mem, dpen);
                Ellipse(mem, text_x, dy, text_x + dd, dy + dd);
                SelectObject(mem, ob);
                SelectObject(mem, op);
                DeleteObject(dbr);
                DeleteObject(dpen);
            }

            wchar_t stat_w[64];
            if (app->dev.online) {
                const wchar_t *link_w = kc_hid_link_label_w(app->dev.link);
                if (app->dev.snap.base.charging) {
                    _snwprintf(stat_w, 64, L"%ls \x00B7 %u%% Chg",
                               link_w[0] ? link_w : L"USB",
                               (unsigned)app->dev.snap.base.battery_pct);
                } else {
                    _snwprintf(stat_w, 64, L"%ls \x00B7 %u%%",
                               link_w[0] ? link_w : L"USB",
                               (unsigned)app->dev.snap.base.battery_pct);
                }
            } else {
                wcsncpy(stat_w, L"Offline", 63);
            }
            stat_w[63] = L'\0';
            SelectObject(mem, app->font_small);
            SetTextColor(mem, th->text_secondary);
            RECT src = {text_x + dd + kc_scale(app, 6), top_y + kc_scale(app, 22),
                        sb_w - kc_scale(app, 10), top_y + kc_scale(app, 38)};
            DrawTextW(mem, stat_w, -1, &src, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            /* Firmware micro-line */
            wchar_t fw_w[64];
            if (app->dev.online) {
                wchar_t mfw[24], dfw[24];
                kc_gui_utf8_to_wide(app->dev.mouse_fw[0] ? app->dev.mouse_fw : "?", mfw, 24);
                kc_gui_utf8_to_wide(app->dev.dongle_fw[0] ? app->dev.dongle_fw : "-", dfw, 24);
                if (app->dev.link == KC_LINK_24G) {
                    _snwprintf(fw_w, 64, L"FW v%ls \x00B7 v%ls", mfw, dfw);
                } else {
                    _snwprintf(fw_w, 64, L"FW v%ls \x00B7 Wired", mfw);
                }
            } else {
                wcsncpy(fw_w, L"Connect mouse", 63);
            }
            fw_w[63] = L'\0';
            SetTextColor(mem, th->text_muted);
            RECT frc = {text_x, top_y + kc_scale(app, 39), sb_w - kc_scale(app, 10), top_y + kc_scale(app, 55)};
            DrawTextW(mem, fw_w, -1, &frc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            /* Profile label row (Rename button sits at right) */
            uint8_t cur_p = (app->dev.snap.base.profile_current < KC_M7_MAX_PROFILES)
                ? app->dev.snap.base.profile_current : 0U;
            wchar_t pname_w[KC_M7_PROFILE_NAME_CAP];
            kc_gui_utf8_to_wide(app->library.profile_names[cur_p], pname_w, KC_M7_PROFILE_NAME_CAP);
            wchar_t plbl_w[64];
            if (pname_w[0] != L'\0') {
                _snwprintf(plbl_w, 64, L"%ls", pname_w);
            } else {
                _snwprintf(plbl_w, 64, L"Profile %u", (unsigned)cur_p + 1U);
            }
            plbl_w[63] = L'\0';
            SetTextColor(mem, th->text_muted);
            RECT plbl_rc = {kc_scale(app, 14), kc_scale(app, 80),
                            sb_w - kc_scale(app, 88), kc_scale(app, 97)};
            DrawTextW(mem, plbl_w, -1, &plbl_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            /* Hairline divider below profile strip */
            HPEN dpen = CreatePen(PS_SOLID, 1, kc_theme_blend(th->border_card, th->bg_header, 60));
            op = SelectObject(mem, dpen);
            MoveToEx(mem, kc_scale(app, 14), kc_scale(app, 140), NULL);
            LineTo(mem, sb_w - kc_scale(app, 14), kc_scale(app, 140));

            /* Grouped section labels */
            static const wchar_t *k_grp_lbls[3] = {L"MOUSE", L"SMART", L"UTILITIES"};
            for (int g = 0; g < 3; ++g) {
                RECT grc = {kc_scale(app, 20), grp_y[g], sb_w - kc_scale(app, 14), grp_y[g] + kc_scale(app, 18)};
                DrawTextW(mem, k_grp_lbls[g], -1, &grc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }

            /* Hairline divider above footer utility buttons */
            MoveToEx(mem, kc_scale(app, 14), foot_top - kc_scale(app, 8), NULL);
            LineTo(mem, sb_w - kc_scale(app, 14), foot_top - kc_scale(app, 8));
            SelectObject(mem, op);
            DeleteObject(dpen);

            SelectObject(mem, old_f);
            BitBlt(hdc, 0, 0, sb_w, rail_h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, obmp);
        }
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
    }

    /* ---- Right Content Page Header (Double-buffered) ---- */
    int hdr_w = client_w - sb_w;
    if (hdr_w > 0 && hdr_h > 0) {
        static const wchar_t *const k_page_titles[KC_GUI_TAB_COUNT] = {
            L"DPI & Polling",
            L"Sensor & Power",
            L"Buttons",
            L"Macros",
            L"Aim Lab",
            L"Auto-Switch",
            L"Cross-Screen",
            L"Tools"
        };
        static const wchar_t *const k_page_subs[KC_GUI_TAB_COUNT] = {
            L"Adjust sensitivity stages, polling rates, and 20K high-speed sensor scan.",
            L"Tune lift-off distance, click debounce, scroll behavior, and wireless sleep.",
            L"Click any button on your Keychron M7 8K to remap keys, shortcuts, or macros.",
            L"Record or build multi-step sequences and store them to onboard memory.",
            L"Measure wrist tilt and 360\u00B0 flick bias, then verify with Blind A/B and RawAccel.",
            L"Automatically switch mouse profiles when launching games or apps.",
            L"Share your mouse, keyboard, clipboard, and files with another PC on your LAN.",
            L"Acoustic switch feedback, hardware diagnostics, and typing speed benchmark."
        };
        int ti = (app->active_tab >= 0 && app->active_tab < KC_GUI_TAB_COUNT) ? app->active_tab : 0;

        HDC mem = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, hdr_w, hdr_h);
        if (mem && bmp) {
            HGDIOBJ obmp = SelectObject(mem, bmp);

            RECT hbg = {0, 0, hdr_w, hdr_h};
            FillRect(mem, &hbg, th->br_canvas);

            /* Subtle right-side active profile / 20K badge pill */
            wchar_t badge[64];
            if (app->dev.online) {
                uint8_t cur_p = (app->dev.snap.base.profile_current < KC_M7_MAX_PROFILES)
                    ? app->dev.snap.base.profile_current : 0U;
                wchar_t pn[KC_M7_PROFILE_NAME_CAP];
                kc_gui_utf8_to_wide(app->library.profile_names[cur_p], pn, KC_M7_PROFILE_NAME_CAP);
                if (app->dev.snap.base.sensor.fps20k) {
                    _snwprintf(badge, 64, L"P%u \x00B7 %ls \x00B7 20K FPS",
                               (unsigned)cur_p + 1U, pn[0] ? pn : L"Profile");
                } else {
                    _snwprintf(badge, 64, L"P%u \x00B7 %ls",
                               (unsigned)cur_p + 1U, pn[0] ? pn : L"Profile");
                }
            } else {
                wcsncpy(badge, L"Offline Mode", 63);
            }
            badge[63] = L'\0';

            SetBkMode(mem, TRANSPARENT);
            HFONT old_f = (HFONT)SelectObject(mem, app->font_small);
            SIZE bsz = {0, 0};
            GetTextExtentPoint32W(mem, badge, (int)wcslen(badge), &bsz);
            int bp_w = bsz.cx + kc_scale(app, 22);
            int bp_h = kc_scale(app, 24);
            int bp_x = hdr_w - kc_scale(app, 18) - bp_w;
            int bp_y = (hdr_h - bp_h) / 2;
            int max_bp_w = hdr_w / 3;
            if (bp_w > max_bp_w) {
                bp_w = max_bp_w;
                bp_x = hdr_w - kc_scale(app, 18) - bp_w;
            }
            kc_aa2x_t aa_bp;
            if (bp_w > 12 && kc_theme_aa2x_begin(&aa_bp, mem, bp_w, bp_h, th->bg_canvas)) {
                HBRUSH bbr = CreateSolidBrush(th->bg_card);
                HPEN bpen = CreatePen(PS_SOLID, 2, th->border_card);
                HGDIOBJ ob = SelectObject(aa_bp.dc, bbr);
                HGDIOBJ op = SelectObject(aa_bp.dc, bpen);
                RoundRect(aa_bp.dc, 1, 1, bp_w * 2 - 1, bp_h * 2 - 1, bp_h * 2, bp_h * 2);
                SelectObject(aa_bp.dc, ob);
                SelectObject(aa_bp.dc, op);
                DeleteObject(bbr);
                DeleteObject(bpen);
                kc_theme_aa2x_end(&aa_bp, mem, bp_x, bp_y);
            }
            SetTextColor(mem, app->dev.online ? th->text_secondary : th->warning);
            RECT brc = {bp_x + kc_scale(app, 8), bp_y, bp_x + bp_w - kc_scale(app, 8), bp_y + bp_h};
            DrawTextW(mem, badge, -1, &brc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            /* Page title + 1-line subtitle */
            int title_r = bp_x - kc_scale(app, 14);
            if (title_r < kc_scale(app, 160)) title_r = kc_scale(app, 160);
            SelectObject(mem, app->font_title);
            SetTextColor(mem, th->text_primary);
            RECT pt_rc = {kc_scale(app, 20), kc_scale(app, 8), title_r, kc_scale(app, 34)};
            DrawTextW(mem, k_page_titles[ti], -1, &pt_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            SelectObject(mem, app->font_small);
            SetTextColor(mem, th->text_muted);
            RECT ps_rc = {kc_scale(app, 20), kc_scale(app, 34), title_r, kc_scale(app, 52)};
            DrawTextW(mem, k_page_subs[ti], -1, &ps_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            HPEN hpen = CreatePen(PS_SOLID, 1, kc_theme_blend(th->border_card, th->bg_canvas, 55));
            HGDIOBJ op = SelectObject(mem, hpen);
            MoveToEx(mem, kc_scale(app, 18), hdr_h - 1, NULL);
            LineTo(mem, hdr_w - kc_scale(app, 18), hdr_h - 1);
            SelectObject(mem, op);
            DeleteObject(hpen);

            SelectObject(mem, old_f);
            BitBlt(hdc, sb_w, 0, hdr_w, hdr_h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, obmp);
        }
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
    }

    /* ---- Bottom Custom Status Bar (Double-buffered) ---- */
    HDC sb_dc = CreateCompatibleDC(hdc);
    HBITMAP sb_bmp = (st_h > 0) ? CreateCompatibleBitmap(hdc, client_w, st_h) : NULL;
    if (!sb_dc || !sb_bmp) {
        if (sb_bmp) DeleteObject(sb_bmp);
        if (sb_dc) DeleteDC(sb_dc);
        return;
    }
    HGDIOBJ sb_ob = SelectObject(sb_dc, sb_bmp);
    RECT sb_rc = {0, 0, client_w, st_h};
    FillRect(sb_dc, &sb_rc, th->br_status);

    HPEN spen = CreatePen(PS_SOLID, 1, th->status_border);
    HGDIOBJ op = SelectObject(sb_dc, spen);
    MoveToEx(sb_dc, 0, 0, NULL);
    LineTo(sb_dc, client_w, 0);
    SelectObject(sb_dc, op);
    DeleteObject(spen);

    int sdot_d = kc_scale(app, 7);
    int sdot_x = kc_scale(app, 16);
    int sdot_y = (st_h - sdot_d) / 2 + 1;
    bool is_busy = false;
    EnterCriticalSection(&app->q_lock);
    is_busy = app->busy;
    LeaveCriticalSection(&app->q_lock);
    COLORREF sdot_c = is_busy ? th->accent : (app->dev.online ? th->success : th->warning);
    kc_aa2x_t aa_sd;
    int sdot_pad = kc_scale(app, 3);
    int sdot_box = sdot_d + sdot_pad * 2;
    if (kc_theme_aa2x_begin(&aa_sd, sb_dc, sdot_box, sdot_box, th->status_bg)) {
        COLORREF glow = kc_theme_blend(sdot_c, th->status_bg, 28);
        HBRUSH gbr = CreateSolidBrush(glow);
        HPEN gpen = CreatePen(PS_SOLID, 1, glow);
        HGDIOBJ sob = SelectObject(aa_sd.dc, gbr);
        HGDIOBJ sop = SelectObject(aa_sd.dc, gpen);
        Ellipse(aa_sd.dc, 2, 2, sdot_box * 2 - 2, sdot_box * 2 - 2);
        SelectObject(aa_sd.dc, sob);
        SelectObject(aa_sd.dc, sop);
        DeleteObject(gbr);
        DeleteObject(gpen);
        HBRUSH sdbr = CreateSolidBrush(sdot_c);
        HPEN sdpen = CreatePen(PS_SOLID, 1, sdot_c);
        sob = SelectObject(aa_sd.dc, sdbr);
        sop = SelectObject(aa_sd.dc, sdpen);
        Ellipse(aa_sd.dc, sdot_pad * 2, sdot_pad * 2,
                (sdot_pad + sdot_d) * 2, (sdot_pad + sdot_d) * 2);
        SelectObject(aa_sd.dc, sob);
        SelectObject(aa_sd.dc, sop);
        DeleteObject(sdbr);
        DeleteObject(sdpen);
        kc_theme_aa2x_end(&aa_sd, sb_dc, sdot_x - sdot_pad, sdot_y - sdot_pad);
    } else {
        HBRUSH sdbr = CreateSolidBrush(sdot_c);
        HPEN sdpen = CreatePen(PS_SOLID, 1, sdot_c);
        HGDIOBJ sob = SelectObject(sb_dc, sdbr);
        HGDIOBJ sop = SelectObject(sb_dc, sdpen);
        Ellipse(sb_dc, sdot_x, sdot_y, sdot_x + sdot_d, sdot_y + sdot_d);
        SelectObject(sb_dc, sob);
        SelectObject(sb_dc, sop);
        DeleteObject(sdbr);
        DeleteObject(sdpen);
    }

    SetBkMode(sb_dc, TRANSPARENT);
    HFONT sof = (HFONT)SelectObject(sb_dc, app->font_small);
    SetTextColor(sb_dc, th->text_muted);
    const wchar_t *ver_tag = L"Keychron Mouse Suite v" L"" KC_APP_VERSION;
    SIZE vsz = {0, 0};
    GetTextExtentPoint32W(sb_dc, ver_tag, (int)wcslen(ver_tag), &vsz);
    RECT vrc = {client_w - kc_scale(app, 18) - vsz.cx - kc_scale(app, 4), 1,
                client_w - kc_scale(app, 16), st_h};
    DrawTextW(sb_dc, ver_tag, -1, &vrc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SetTextColor(sb_dc, th->text_secondary);
    RECT st_rc = {sdot_x + sdot_d + kc_scale(app, 8), 1, vrc.left - kc_scale(app, 14), st_h};
    DrawTextW(sb_dc, app->status_text[0] ? app->status_text : L"Ready.", -1, &st_rc,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(sb_dc, sof);

    BitBlt(hdc, 0, client_h - st_h, client_w, st_h, sb_dc, 0, 0, SRCCOPY);
    SelectObject(sb_dc, sb_ob);
    DeleteObject(sb_bmp);
    DeleteDC(sb_dc);
}

static void kc_gui_layout(kc_gui_app_t *app) {
    if (!app || !app->hwnd) {
        return;
    }
    RECT crc;
    GetClientRect(app->hwnd, &crc);
    int w = crc.right - crc.left;
    int h = crc.bottom - crc.top;
    if (w < 200 || h < 200) {
        return;
    }

    int sb_w = 0, hdr_h = 0, st_h = 0, foot_top = 0, nav_h = 0;
    int nav_y[KC_GUI_TAB_COUNT] = {0};
    int grp_y[3] = {0};
    kc_gui_sidebar_metrics(app, h, &sb_w, &hdr_h, &st_h, &foot_top, nav_y, grp_y, &nav_h);

    /* Profile rename button aligned right on profile label row */
    int ren_w = kc_scale(app, 68);
    int ren_h = kc_scale(app, 22);
    MoveWindow(app->btn_rename, sb_w - kc_scale(app, 14) - ren_w, kc_scale(app, 78), ren_w, ren_h, TRUE);

    /* Profile 1..5 pill strip across sidebar width */
    int pgap = kc_scale(app, 4);
    int p_total = sb_w - kc_scale(app, 28) - 4 * pgap;
    int pbtn_w = p_total / 5;
    int px = kc_scale(app, 14);
    int py = kc_scale(app, 104);
    int ph = kc_scale(app, 28);
    for (int i = 0; i < (int)KC_M7_MAX_PROFILES; ++i) {
        int pw_i = (i == 4) ? (p_total - 4 * pbtn_w) : pbtn_w;
        MoveWindow(app->prof_btns[i], px, py, pw_i, ph, TRUE);
        px += pw_i + pgap;
    }

    /* Grouped Left Sidebar Navigation Buttons */
    for (int i = 0; i < KC_GUI_TAB_COUNT; ++i) {
        MoveWindow(app->nav_tabs[i], 0, nav_y[i], sb_w - 1, nav_h, TRUE);
    }

    /* Bottom Sidebar Utility Footer (2x2 clean grid) */
    int fgap = kc_scale(app, 6);
    int fx = kc_scale(app, 14);
    int fw_full = sb_w - kc_scale(app, 28);
    int fw_half = (fw_full - fgap) / 2;
    int fbh = kc_scale(app, 30);
    int fr1_y = foot_top + kc_scale(app, 4);
    int fr2_y = fr1_y + fbh + fgap;
    MoveWindow(app->btn_refresh, fx, fr1_y, fw_half, fbh, TRUE);
    MoveWindow(app->btn_theme, fx + fw_half + fgap, fr1_y, fw_full - fw_half - fgap, fbh, TRUE);
    MoveWindow(app->btn_import, fx, fr2_y, fw_half, fbh, TRUE);
    MoveWindow(app->btn_export, fx + fw_half + fgap, fr2_y, fw_full - fw_half - fgap, fbh, TRUE);

    /* Right Open Content Viewport */
    int page_w = w - sb_w;
    int page_h = h - hdr_h - st_h;
    if (page_w < 200) page_w = 200;
    if (page_h < 120) page_h = 120;

    for (int i = 0; i < KC_GUI_TAB_COUNT; ++i) {
        if (app->tab_pages[i]) {
            MoveWindow(app->tab_pages[i], sb_w, hdr_h, page_w, page_h, FALSE);
        }
    }
    RECT page_rc = {0, 0, page_w, page_h};
    kc_gui_perf_layout(app, &page_rc);
    kc_gui_keys_layout(app, &page_rc);
    kc_gui_macros_layout(app, &page_rc);
    kc_gui_aim_layout(app, &page_rc);
    kc_gui_assist_layout(app, &page_rc);
    kc_gui_cross_layout(app, &page_rc);
    kc_gui_tools_layout(app, &page_rc);
    if (app->active_tab >= 0 && app->active_tab < KC_GUI_TAB_COUNT && app->tab_pages[app->active_tab]) {
        RedrawWindow(app->tab_pages[app->active_tab], NULL, NULL,
                     RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
}

static void kc_gui_ensure_cross_started(kc_gui_app_t *app) {
    if (!app || app->cross || !app->hwnd) {
        return;
    }
    app->cross = kc_cross_engine_create((uintptr_t)app->hwnd, WM_APP_CROSS_UPDATE);
    if (app->cross) {
        SetTimer(app->hwnd, 11U, 500U, NULL);
    }
}

void kc_gui_recover_hidden_focus(const kc_gui_app_t *app) {
    if (!app || !app->hwnd) {
        return;
    }
    HWND foc = GetFocus();
    if (foc && foc != app->hwnd && !IsWindowVisible(foc)) {
        SetFocus(app->hwnd);
    }
}

void kc_gui_switch_tab(kc_gui_app_t *app, int tab_idx) {
    if (!app || tab_idx < 0 || tab_idx >= KC_GUI_TAB_COUNT) {
        return;
    }
    if (app->capturing_key && tab_idx != 2) {
        app->capturing_key = false;
        HWND cap_btn = app->tab_pages[2] ? GetDlgItem(app->tab_pages[2], IDC_KEY_CAPTURE) : NULL;
        if (cap_btn) {
            SetWindowTextW(cap_btn, L"Capture Key...");
        }
        kc_gui_set_status(app, L"Key capture cancelled.");
    }
    if (app->active_tab == 3 && tab_idx != 3) {
        if (app->recording_macro) {
            app->recording_macro = false;
            HWND rec_btn = app->tab_pages[3] ? GetDlgItem(app->tab_pages[3], IDC_MAC_RECORD) : NULL;
            if (rec_btn) {
                SetWindowTextW(rec_btn, L"Record Keys");
            }
            kc_gui_macros_sync(app);
            kc_gui_set_status(app, L"Macro recording stopped.");
        }
        kc_gui_macros_flush_footer(app);
    }
    if (tab_idx == 4) {
        kc_ra_probe_status(app->aim.writer_path, &app->ra_status);
    } else if (tab_idx == 5) {
        kc_gui_assist_refresh_running_apps(app);
    } else if (tab_idx == 6) {
        kc_gui_ensure_cross_started(app);
    }
    if (tab_idx == 2 && app->active_tab != 2) {
        app->selected_btn_slot = -1;
    }
    app->active_tab = tab_idx;
    for (int i = 0; i < KC_GUI_TAB_COUNT; ++i) {
        if (app->nav_tabs[i]) {
            InvalidateRect(app->nav_tabs[i], NULL, FALSE);
        }
        if (app->tab_pages[i]) {
            ShowWindow(app->tab_pages[i], (i == tab_idx) ? SW_SHOW : SW_HIDE);
        }
    }
    if (tab_idx == 2) {
        kc_gui_keys_sync(app);
    } else if (tab_idx == 4) {
        kc_gui_aim_sync(app);
    } else if (tab_idx == 5) {
        kc_gui_assist_sync(app);
    } else if (tab_idx == 6) {
        kc_gui_cross_sync(app);
    } else if (tab_idx == 7) {
        kc_gui_tools_sync(app);
    }
    if (app->hwnd) {
        RECT crc;
        GetClientRect(app->hwnd, &crc);
        RECT phdr = {kc_scale(app, 224), 0, crc.right, kc_scale(app, 58)};
        InvalidateRect(app->hwnd, &phdr, FALSE);
    }
    if (app->tab_pages[tab_idx]) {
        InvalidateRect(app->tab_pages[tab_idx], NULL, TRUE);
    }
    kc_gui_recover_hidden_focus(app);
}

void kc_gui_notify_tray_reload(void) {
    HWND tw = FindWindowW(KC_TRAY_WND_CLASS, NULL);
    if (tw) {
        PostMessageW(tw, WM_APP_TRAY_RELOAD_CONFIG, 0, 0);
    }
}

void kc_gui_sync_all_tabs(kc_gui_app_t *app) {
    bool prev = app->suppressing_sync;
    app->suppressing_sync = true;
    for (int i = 0; i < (int)KC_M7_MAX_PROFILES; ++i) {
        EnableWindow(app->prof_btns[i], app->dev.online);
        InvalidateRect(app->prof_btns[i], NULL, TRUE);
    }
    EnableWindow(app->btn_rename, app->dev.online);
    EnableWindow(app->btn_export, app->dev.online);
    EnableWindow(app->btn_import, app->dev.online);

    kc_gui_perf_sync(app);
    kc_gui_keys_sync(app);
    kc_gui_macros_sync(app);
    kc_gui_aim_sync(app);
    kc_gui_assist_sync(app);
    kc_gui_cross_sync(app);
    kc_gui_tools_sync(app);
    app->suppressing_sync = prev;

    InvalidateRect(app->hwnd, NULL, FALSE);
}

typedef struct kc_rename_dlg_state {
    kc_gui_app_t *app;
    HWND edit;
    wchar_t text[KC_M7_PROFILE_NAME_CAP];
    bool accepted;
    bool done;
} kc_rename_dlg_state_t;

static LRESULT CALLBACK kc_rename_dlg_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    kc_rename_dlg_state_t *st = (kc_rename_dlg_state_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CREATE: {
            const CREATESTRUCTW *cs = (const CREATESTRUCTW *)lparam;
            if (cs) {
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            }
            return 0;
        }
        case WM_ERASEBKGND:
            if (st && st->app && st->app->theme.br_canvas) {
                RECT rc;
                GetClientRect(hwnd, &rc);
                FillRect((HDC)wparam, &rc, st->app->theme.br_canvas);
                return 1;
            }
            break;
        case WM_CTLCOLORSTATIC:
            if (st && st->app && st->app->theme.br_canvas) {
                SetBkMode((HDC)wparam, TRANSPARENT);
                SetTextColor((HDC)wparam, st->app->theme.text_primary);
                return (LRESULT)st->app->theme.br_canvas;
            }
            break;
        case WM_CTLCOLOREDIT:
            if (st && st->app && st->app->theme.br_input) {
                SetBkColor((HDC)wparam, st->app->theme.bg_input);
                SetTextColor((HDC)wparam, st->app->theme.text_primary);
                return (LRESULT)st->app->theme.br_input;
            }
            break;
        case WM_DRAWITEM:
            if (st && st->app && kc_theme_draw_button(st->app, (const DRAWITEMSTRUCT *)lparam)) {
                return TRUE;
            }
            break;
        case WM_COMMAND:
            if (LOWORD(wparam) == IDOK && st) {
                GetWindowTextW(st->edit, st->text, (int)KC_M7_PROFILE_NAME_CAP);
                st->text[KC_M7_PROFILE_NAME_CAP - 1U] = L'\0';
                st->accepted = true;
                st->done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (LOWORD(wparam) == IDCANCEL && st) {
                st->accepted = false;
                st->done = true;
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_CLOSE:
            if (st) {
                st->accepted = false;
                st->done = true;
            }
            DestroyWindow(hwnd);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static bool kc_prompt_profile_name(kc_gui_app_t *app, uint8_t prof_idx, wchar_t io_name[KC_M7_PROFILE_NAME_CAP]) {
    if (!app || !app->hwnd || app->modal_depth > 0) {
        return false;
    }
    static const wchar_t *k_cls = L"KeychronProfileRenameDlg";
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    if (!GetClassInfoExW(app->hinst, k_cls, &wc)) {
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = kc_rename_dlg_proc;
        wc.hInstance = app->hinst;
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = NULL;
        wc.lpszClassName = k_cls;
        if (!RegisterClassExW(&wc)) {
            return false;
        }
    }

    kc_rename_dlg_state_t st;
    memset(&st, 0, sizeof(st));
    st.app = app;
    wcsncpy(st.text, io_name, KC_M7_PROFILE_NAME_CAP - 1U);

    UINT d = (app->dpi > 0U) ? app->dpi : 96U;
    RECT wrc = {0, 0, kc_scale(app, 360), kc_scale(app, 126)};
    if (!AdjustWindowRectExForDpi(&wrc, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME, d)) {
        AdjustWindowRectEx(&wrc, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    }
    int dlg_w = wrc.right - wrc.left;
    int dlg_h = wrc.bottom - wrc.top;
    RECT prc = {0, 0, 0, 0};
    GetWindowRect(app->hwnd, &prc);
    int x = prc.left + ((prc.right - prc.left) - dlg_w) / 2;
    int y = prc.top + ((prc.bottom - prc.top) - dlg_h) / 2;
    HMONITOR hmon = MonitorFromWindow(app->hwnd, MONITOR_DEFAULTTONEAREST);
    if (hmon) {
        MONITORINFO mi;
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hmon, &mi)) {
            if (x + dlg_w > mi.rcWork.right) x = mi.rcWork.right - dlg_w;
            if (y + dlg_h > mi.rcWork.bottom) y = mi.rcWork.bottom - dlg_h;
            if (x < mi.rcWork.left) x = mi.rcWork.left;
            if (y < mi.rcWork.top) y = mi.rcWork.top;
        }
    }

    wchar_t title[48];
    _snwprintf(title, 48, L"Rename Profile %u", (unsigned)prof_idx + 1U);
    title[47] = L'\0';

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME, k_cls, title,
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, dlg_w, dlg_h, app->hwnd, NULL, app->hinst, &st);
    if (!dlg) {
        return false;
    }
    kc_theme_apply_window_chrome(dlg, &app->theme);

    RECT dcrc;
    GetClientRect(dlg, &dcrc);
    int m = kc_scale(app, 16);
    int cw = (dcrc.right - dcrc.left) - 2 * m;
    HWND lbl = CreateWindowExW(0, L"STATIC", L"Local label for this onboard profile:",
                               WS_CHILD | WS_VISIBLE, m, m, cw, kc_scale(app, 20),
                               dlg, (HMENU)2001, app->hinst, NULL);
    st.edit = CreateWindowExW(0, L"EDIT", io_name,
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL,
                              m, m + kc_scale(app, 24), cw, kc_scale(app, 26),
                              dlg, (HMENU)2002, app->hinst, NULL);
    SendMessageW(st.edit, EM_SETLIMITTEXT, (WPARAM)(KC_M7_PROFILE_NAME_CAP - 1U), 0);
    kc_theme_attach_edit(st.edit, app);

    int bw = kc_scale(app, 86);
    int bh = kc_scale(app, 30);
    int by = m + kc_scale(app, 64);
    HWND btn_ok = CreateWindowExW(0, L"BUTTON", L"OK",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                  m + cw - 2 * bw - kc_scale(app, 8), by, bw, bh,
                                  dlg, (HMENU)(UINT_PTR)IDOK, app->hinst, NULL);
    HWND btn_can = CreateWindowExW(0, L"BUTTON", L"Cancel",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                   m + cw - bw, by, bw, bh,
                                   dlg, (HMENU)(UINT_PTR)IDCANCEL, app->hinst, NULL);
    kc_theme_attach_button(btn_ok, app, KC_BTN_PRIMARY);
    kc_theme_attach_button(btn_can, app, KC_BTN_SECONDARY);

    SendMessageW(lbl, WM_SETFONT, (WPARAM)app->font_ui, TRUE);
    SendMessageW(st.edit, WM_SETFONT, (WPARAM)app->font_ui, TRUE);
    SendMessageW(btn_ok, WM_SETFONT, (WPARAM)app->font_bold, TRUE);
    SendMessageW(btn_can, WM_SETFONT, (WPARAM)app->font_ui, TRUE);

    app->modal_depth++;
    EnableWindow(app->hwnd, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetFocus(st.edit);
    SendMessageW(st.edit, EM_SETSEL, 0, -1);

    MSG msg;
    while (!st.done) {
        BOOL gm = GetMessageW(&msg, NULL, 0, 0);
        if (gm == 0) {
            PostQuitMessage((int)msg.wParam);
            break;
        }
        if (gm < 0) {
            break;
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(app->hwnd, TRUE);
    SetForegroundWindow(app->hwnd);
    if (IsWindow(dlg)) {
        DestroyWindow(dlg);
    }
    app->modal_depth--;
    if (st.accepted) {
        /* Trim leading and trailing spaces */
        const wchar_t *p = st.text;
        while (*p == L' ' || *p == L'\t') p++;
        wchar_t trimmed[KC_M7_PROFILE_NAME_CAP];
        wcsncpy(trimmed, p, KC_M7_PROFILE_NAME_CAP - 1U);
        trimmed[KC_M7_PROFILE_NAME_CAP - 1U] = L'\0';
        size_t len = wcslen(trimmed);
        while (len > 0U && (trimmed[len - 1U] == L' ' || trimmed[len - 1U] == L'\t')) {
            trimmed[--len] = L'\0';
        }
        if (trimmed[0] == L'\0') {
            _snwprintf(io_name, KC_M7_PROFILE_NAME_CAP, L"Profile %u", (unsigned)prof_idx + 1U);
        } else {
            wcsncpy(io_name, trimmed, KC_M7_PROFILE_NAME_CAP - 1U);
        }
        io_name[KC_M7_PROFILE_NAME_CAP - 1U] = L'\0';
    }
    return st.accepted;
}

bool kc_gui_enqueue_job(kc_gui_app_t *app, const kc_gui_job_t *job, const wchar_t *status_msg) {
    if (!app || !job) {
        return false;
    }
    EnterCriticalSection(&app->q_lock);
    if (app->busy) {
        LeaveCriticalSection(&app->q_lock);
        kc_gui_set_status(app, L"Mouse operation in progress, please wait...");
        return false;
    }
    app->pending_job = *job;
    app->has_pending_job = true;
    app->busy = true;
    SetEvent(app->q_event);
    LeaveCriticalSection(&app->q_lock);

    if (status_msg) {
        kc_gui_set_status(app, status_msg);
    }
    return true;
}

static DWORD WINAPI kc_gui_worker_proc(LPVOID param) {
    kc_gui_app_t *app = (kc_gui_app_t *)param;
    HANDLE waits[2] = {app->stop_event, app->q_event};

    while (WaitForSingleObject(app->stop_event, 0) != WAIT_OBJECT_0) {
        DWORD w = WaitForMultipleObjects(2U, waits, FALSE, INFINITE);
        if (w != WAIT_OBJECT_0 + 1U) {
            break;
        }
        EnterCriticalSection(&app->q_lock);
        ResetEvent(app->q_event);
        bool have = app->has_pending_job;
        kc_gui_job_t job = app->pending_job;
        app->has_pending_job = false;
        LeaveCriticalSection(&app->q_lock);
        if (!have) {
            continue;
        }

        kc_gui_job_result_t *res = (kc_gui_job_result_t *)calloc(1U, sizeof(kc_gui_job_result_t));
        if (!res) {
            EnterCriticalSection(&app->q_lock);
            app->busy = false;
            LeaveCriticalSection(&app->q_lock);
            continue;
        }
        res->kind = job.kind;
        res->u8_arg = job.u8_arg;

        wchar_t err[192] = L"";
        bool reload_after = false;

        uint16_t req_dpi = 0U;
        bool req_any_30k = false;
        switch (job.kind) {
            case KC_JOB_READ_ALL:
                if (job.bool_arg) {
                    app->hid.connected = false;
                }
                res->status = kc_m7_hid_read_all(&app->hid, &res->state);
                res->has_state = true;
                wcsncpy(res->message,
                        (res->status == KC_HID_OK) ? L"Mouse configuration loaded." : res->state.last_error,
                        191);
                break;

            case KC_JOB_SWITCH_PROFILE:
                res->status = kc_m7_hid_set_profile(&app->hid, job.u8_arg,
                                                    job.u8_arg2 ? job.u8_arg2 : KC_M7_MAX_PROFILES, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message,
                        reload_after ? L"Switched profile." : err, 191);
                break;

            case KC_JOB_SET_DPI: {
                uint8_t wm = (app->hid.work_mode < 3U) ? app->hid.work_mode : 0U;
                uint8_t cnt = (job.dpi.stage_count <= KC_M7_MAX_DPI_STAGES)
                    ? job.dpi.stage_count : KC_M7_MAX_DPI_STAGES;
                uint8_t act = job.dpi.active_stage[wm];
                if (act >= cnt) {
                    act = 0U;
                }
                req_dpi = (cnt > 0U) ? job.dpi.values[act] : 0U;
                for (uint8_t i = 0U; i < cnt; ++i) {
                    if (job.dpi.values[i] >= 30000U) {
                        req_any_30k = true;
                    }
                }
                res->status = kc_m7_hid_set_dpi(&app->hid, &job.dpi, job.bool_arg, job.fw_ver, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"DPI settings saved to mouse." : err, 191);
                break;
            }

            case KC_JOB_SET_POLLING:
                res->status = kc_m7_hid_set_polling(&app->hid, &job.poll, job.bool_arg, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Polling rate saved to mouse." : err, 191);
                break;

            case KC_JOB_SET_SENSOR:
                res->status = kc_m7_hid_set_sensor(&app->hid, &job.sensor, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Sensor settings saved to mouse." : err, 191);
                break;

            case KC_JOB_SET_ANGLE:
                res->status = kc_m7_hid_set_angle(
                    &app->hid, job.bool_arg, job.i8_arg, job.features.lod_level_support, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Sensor angle calibration saved to mouse." : err, 191);
                break;

            case KC_JOB_SET_DEBOUNCE:
                res->status = kc_m7_hid_set_debounce(&app->hid, job.u8_arg, -1, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Debounce time saved to mouse." : err, 191);
                break;

            case KC_JOB_SET_PERKEY_DEB:
                res->status = KC_HID_OK;
                for (int k = 0; k < 5; ++k) {
                    res->status = kc_m7_hid_set_debounce(&app->hid, job.key_debounce[k], k, err);
                    if (res->status != KC_HID_OK) break;
                }
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Per-key debounce saved to mouse." : err, 191);
                break;

            case KC_JOB_SET_SLEEP:
                res->status = kc_m7_hid_set_sleep(&app->hid, job.u8_arg, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Sleep timer saved to mouse." : err, 191);
                break;

            case KC_JOB_SET_PAIR_KEYS: {
                uint8_t hold = (job.u8_arg2 > 0U) ? job.u8_arg2 : 3U;
                res->status = kc_m7_hid_set_pair_keys(&app->hid, job.u8_arg, hold, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Wireless pair keys saved to mouse." : err, 191);
                break;
            }

            case KC_JOB_SET_KEY:
                res->status = kc_m7_hid_set_key(&app->hid, &job.binding, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Button binding saved to mouse." : err, 191);
                break;

            case KC_JOB_READ_MACRO:
                res->status = kc_m7_hid_read_macro(&app->hid, job.u8_arg, &res->macro, err);
                res->has_macro = (res->status == KC_HID_OK);
                wcsncpy(res->message, res->has_macro ? L"Imported macro from mouse button." : err, 191);
                break;

            case KC_JOB_WRITE_MACRO:
                res->status = kc_m7_hid_write_macro(&app->hid, job.u8_arg, &job.macro, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Macro written to mouse button." : err, 191);
                break;

            case KC_JOB_SET_DYN_DPI:
                res->status = kc_m7_hid_set_dyn_dpi(&app->hid, &job.dyn_dpi, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Saved Dynamic DPI curve to mouse." : err, 191);
                break;

            case KC_JOB_SET_SCROLL_GUARD:
                res->status = kc_m7_hid_set_scroll_guard(&app->hid, job.u8_arg, &job.scroll_guard, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Saved Hardware Scroll Guard setting." : err, 191);
                break;

            case KC_JOB_SET_WIRELESS_ENH:
                res->status = kc_m7_hid_set_wireless_enhance(&app->hid, job.bool_arg, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Saved Wireless Enhancement setting." : err, 191);
                break;

            case KC_JOB_SET_INDICATION:
                res->status = kc_m7_hid_set_indication(&app->hid, job.bool_arg, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Saved Battery Indicator LED setting." : err, 191);
                break;

            case KC_JOB_APPLY_PRESET:
                res->status = kc_m7_hid_set_dpi(&app->hid, &job.dpi,
                                                job.features.dpi_separate_support,
                                                job.fw_ver, err);
                if (res->status == KC_HID_OK) {
                    res->status = kc_m7_hid_set_polling(&app->hid, &job.poll,
                                                        job.features.report_rate_separate_support,
                                                        err);
                }
                if (res->status == KC_HID_OK) {
                    res->status = kc_m7_hid_set_sensor(&app->hid, &job.sensor, err);
                }
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message,
                        reload_after ? L"Applied game preset (DPI, polling, LOD, Motion Sync)." : err,
                        191);
                break;

            case KC_JOB_RESET:
                if (job.bool_arg) {
                    (void)kc_m7_hid_set_debounce(&app->hid, 8U, -1, err);
                    res->u8_arg = 0xFFU;
                }
                res->status = kc_m7_hid_reset(&app->hid, job.bool_arg, job.u8_arg,
                                              job.snap.base.raw_feat1, job.snap.base.raw_feat2, err);
                if (res->status == KC_HID_OK) {
                    if (WaitForSingleObject(app->stop_event, job.bool_arg ? 2500U : 250U) != WAIT_OBJECT_0) {
                        reload_after = true;
                    }
                }
                wcsncpy(res->message,
                        (res->status == KC_HID_OK) ? L"Reset complete." : err, 191);
                break;

            case KC_JOB_APPLY_SNAPSHOT:
                res->status = kc_m7_hid_apply_snapshot(&app->hid, &job.snap, &job.features,
                                                       job.fw_ver, err);
                reload_after = (res->status == KC_HID_OK);
                wcsncpy(res->message, reload_after ? L"Imported profile applied to mouse." : err, 191);
                break;

            case KC_JOB_RA_APPLY: {
                wchar_t json_path[MAX_PATH] = L"";
                if (!kc_ra_write_default_settings_file(&job.ra_cfg, job.ra_m7_only, json_path)) {
                    res->status = KC_HID_IO_ERROR;
                    wcsncpy(res->message, L"Could not write RawAccel settings JSON.", 191);
                } else if (!kc_ra_apply_via_writer(job.ra_writer, json_path, err)) {
                    res->status = KC_HID_IO_ERROR;
                    wcsncpy(res->message, err[0] ? err : L"RawAccel writer.exe apply failed.", 191);
                } else {
                    res->status = KC_HID_OK;
                    kc_ra_live_info_t live;
                    kc_ra_probe_driver_live(&live);
                    if (live.live_read_ok) {
                        bool matched = kc_ra_is_identity_cfg(&job.ra_cfg)
                            ? (live.state == KC_RA_DRV_IDENTITY_1TO1)
                            : kc_ra_live_matches_aim(&live, &job.ra_cfg, job.ra_m7_only);
                        if (matched) {
                            _snwprintf(res->message, 192,
                                       L"Verified live in RawAccel v%d.%d.%d driver (Rot %+.2f\u00B0, %ls).",
                                       (int)live.ver_major, (int)live.ver_minor, (int)live.ver_patch,
                                       live.cfg.rotation_deg,
                                       job.ra_m7_only ? L"M7 only" : L"Global");
                        } else {
                            wcsncpy(res->message,
                                    L"Warning: writer.exe succeeded, but RawAccel kernel readback did not match expected curve.",
                                    191);
                        }
                    } else {
                        wcsncpy(res->message,
                                L"Applied calibrated curve via RawAccel writer.exe (live readback unsupported for this driver version).",
                                191);
                    }
                    res->message[191] = L'\0';
                }
                break;
            }

            case KC_JOB_RA_RESET: {
                wchar_t json_path[MAX_PATH] = L"";
                if (!kc_ra_write_default_settings_file(&job.ra_cfg, false, json_path)) {
                    res->status = KC_HID_IO_ERROR;
                    wcsncpy(res->message, L"Could not write 1:1 settings JSON.", 191);
                } else if (!kc_ra_apply_via_writer(job.ra_writer, json_path, err)) {
                    res->status = KC_HID_IO_ERROR;
                    wcsncpy(res->message, err[0] ? err : L"RawAccel writer.exe reset failed.", 191);
                } else {
                    res->status = KC_HID_OK;
                    kc_ra_live_info_t live;
                    kc_ra_probe_driver_live(&live);
                    if (live.live_read_ok &&
                        (live.state == KC_RA_DRV_IDENTITY_1TO1 ||
                         live.state == KC_RA_DRV_EMPTY ||
                         live.state == KC_RA_DRV_BYPASSED_M7)) {
                        _snwprintf(res->message, 192,
                                   L"Verified live: RawAccel v%d.%d.%d reset to 1:1 raw linear.",
                                   (int)live.ver_major, (int)live.ver_minor, (int)live.ver_patch);
                    } else if (live.live_read_ok) {
                        wcsncpy(res->message,
                                L"Warning: writer.exe exited 0, but RawAccel driver still reports non-1:1 settings.",
                                191);
                    } else {
                        wcsncpy(res->message, L"Reset RawAccel driver back to 1:1 raw linear.", 191);
                    }
                    res->message[191] = L'\0';
                }
                break;
            }
        }

        if (reload_after && WaitForSingleObject(app->stop_event, 0) != WAIT_OBJECT_0) {
            kc_m7_hid_read_all(&app->hid, &res->state);
            res->has_state = res->state.online;
        }
        if (res->has_state && res->state.online) {
            if (job.kind == KC_JOB_SET_DPI && res->status == KC_HID_OK) {
                const kc_m7_dpi_config_t *gd = &res->state.snap.base.dpi;
                uint8_t gwm = (res->state.snap.base.active_work_mode < 3U)
                    ? res->state.snap.base.active_work_mode : 0U;
                uint8_t gcnt = (gd->stage_count <= KC_M7_MAX_DPI_STAGES)
                    ? gd->stage_count : KC_M7_MAX_DPI_STAGES;
                uint8_t gact = gd->active_stage[gwm];
                if (gact >= gcnt) {
                    gact = 0U;
                }
                uint16_t got_dpi = (gcnt > 0U) ? gd->values[gact] : 0U;
                bool got_any_30k = false;
                bool got_any_29950 = false;
                for (uint8_t i = 0U; i < gcnt; ++i) {
                    if (gd->values[i] >= 30000U) {
                        got_any_30k = true;
                    } else if (gd->values[i] == 29950U) {
                        got_any_29950 = true;
                    }
                }
                wchar_t mfw[32] = L"";
                kc_gui_utf8_to_wide(res->state.mouse_fw[0] ? res->state.mouse_fw : "?", mfw, 32U);
                if (req_dpi >= 30000U && got_dpi == 29950U) {
                    _snwprintf(res->message, 192,
                               L"Mouse firmware v%ls caps DPI at 29950 (rejects 30000); applied 29950 DPI.", mfw);
                } else if (req_any_30k && !got_any_30k && got_any_29950) {
                    _snwprintf(res->message, 192,
                               L"DPI saved (%u DPI active). Firmware v%ls caps 30000 stage at 29950 DPI.",
                               (unsigned)got_dpi, mfw);
                } else if (req_dpi > 0U && got_dpi != req_dpi) {
                    _snwprintf(res->message, 192,
                               L"Warning: Requested %u DPI, mouse reported %u DPI.",
                               (unsigned)req_dpi, (unsigned)got_dpi);
                } else {
                    _snwprintf(res->message, 192,
                               L"DPI settings saved to mouse (%u DPI active).", (unsigned)got_dpi);
                }
                res->message[191] = L'\0';
            } else if (job.kind == KC_JOB_SET_SENSOR && res->status == KC_HID_OK && job.bool_arg) {
                if (res->state.snap.base.sensor.fps20k == job.sensor.fps20k) {
                    wcsncpy(res->message,
                            job.sensor.fps20k
                                ? L"20K FPS sensor scan mode enabled (confirmed by mouse)."
                                : L"20K FPS sensor scan mode disabled (confirmed by mouse).",
                            191);
                } else {
                    wcsncpy(res->message,
                            L"Warning: Mouse did not confirm 20K FPS mode change.", 191);
                }
                res->message[191] = L'\0';
            }
            FILETIME ft;
            GetSystemTimeAsFileTime(&ft);
            uint64_t t100 = ((uint64_t)ft.dwHighDateTime << 32) | (uint64_t)ft.dwLowDateTime;
            if (t100 >= 116444736000000000ULL) {
                kc_batt_sample_t smp;
                memset(&smp, 0, sizeof(smp));
                smp.unix_sec = (uint64_t)((t100 - 116444736000000000ULL) / 10000000ULL);
                smp.pct = res->state.snap.base.battery_pct;
                smp.charging = res->state.snap.base.charging;
                uint8_t wm = res->state.snap.base.active_work_mode < 3U ? res->state.snap.base.active_work_mode : 0U;
                bool sep = res->state.features.report_rate_separate_support;
                uint8_t p_act = sep ? (wm == 1U ? res->state.snap.base.polling.wireless_active
                                                : res->state.snap.base.polling.wired_active)
                                    : res->state.snap.base.polling.active_stage[wm];
                uint8_t p_code = (p_act < KC_M7_MAX_POLL_STAGES)
                    ? (sep ? (wm == 1U ? res->state.snap.base.polling.wireless_codes[p_act]
                                        : res->state.snap.base.polling.wired_codes[p_act])
                           : res->state.snap.base.polling.stage_codes[p_act])
                    : 0U;
                smp.polling_hz = (uint16_t)kc_m7_polling_hz_for_code(p_code);
                smp.fps20k = res->state.snap.base.sensor.fps20k;
                smp.link = (uint8_t)res->state.link;
                (void)kc_batt_history_record_win(&smp);
            }
        }
        res->message[191] = L'\0';

        if (!PostMessageW(app->hwnd, WM_APP_JOB_DONE, 0, (LPARAM)res)) {
            EnterCriticalSection(&app->q_lock);
            app->busy = false;
            LeaveCriticalSection(&app->q_lock);
            free(res);
        }
    }
    return 0;
}

static LRESULT CALLBACK kc_tab_page_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    kc_gui_app_t *app = (kc_gui_app_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            if (app) {
                PAINTSTRUCT ps;
                HDC hdc = BeginPaint(hwnd, &ps);
                RECT rc;
                GetClientRect(hwnd, &rc);
                int w = rc.right - rc.left;
                int h = rc.bottom - rc.top;
                if (w > 0 && h > 0) {
                    HDC mem = CreateCompatibleDC(hdc);
                    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
                    if (mem && bmp) {
                        HGDIOBJ obmp = SelectObject(mem, bmp);
                        FillRect(mem, &rc, app->theme.br_canvas);
                        int page_idx = GetDlgCtrlID(hwnd);
                        if (page_idx >= 0 && page_idx < KC_GUI_TAB_COUNT) {
                            if (app->page_has_seg_track[page_idx] && !app->page_seg_in_card[page_idx]) {
                                kc_theme_draw_seg_track(mem, app, &app->page_seg_track[page_idx], app->theme.bg_canvas);
                            }
                            int ncards = app->page_card_count[page_idx];
                            for (int i = 0; i < ncards; ++i) {
                                kc_theme_draw_card(mem, app, &app->page_cards[page_idx][i]);
                            }
                            if (app->page_has_seg_track[page_idx] && app->page_seg_in_card[page_idx]) {
                                kc_theme_draw_seg_track(mem, app, &app->page_seg_track[page_idx], app->theme.bg_card);
                            }
                        }
                        BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
                        SelectObject(mem, obmp);
                    }
                    if (bmp) DeleteObject(bmp);
                    if (mem) DeleteDC(mem);
                }
                EndPaint(hwnd, &ps);
                return 0;
            }
            break;
        case WM_CTLCOLORSTATIC:
            if (app) {
                HWND ctrl = (HWND)lparam;
                HDC dc = (HDC)wparam;
                const kc_gui_theme_t *th = &app->theme;
                wchar_t cls[32] = L"";
                if (ctrl) GetClassNameW(ctrl, cls, 32);
                if (_wcsicmp(cls, L"Edit") == 0) {
                    SetBkColor(dc, th->bg_readonly);
                    SetTextColor(dc, (ctrl && IsWindowEnabled(ctrl)) ? th->text_primary : th->text_muted);
                    return (LRESULT)th->br_readonly;
                }
                int cid = ctrl ? GetDlgCtrlID(ctrl) : 0;
                bool muted = (cid == IDC_AIM_STATS_LBL ||
                              cid == IDC_PERF_FACTORY_DESC || cid == IDC_AST_TRAY_LBL ||
                              cid == IDC_XSCR_HOTKEY_LBL || cid == IDC_XSCR_DROP_LBL ||
                              cid == IDC_TLS_SND_INFO ||
                              cid == IDC_PERF_LOCK_HINT || cid == IDC_KEY_LOCK_HINT);
                SetBkMode(dc, OPAQUE);
                SetBkColor(dc, th->bg_card);
                SetTextColor(dc, (ctrl && !IsWindowEnabled(ctrl)) ? th->text_muted
                                 : (muted ? th->text_secondary : th->text_primary));
                return (LRESULT)th->br_card;
            }
            break;
        case WM_CTLCOLORBTN:
            if (app) {
                SetBkMode((HDC)wparam, OPAQUE);
                SetBkColor((HDC)wparam, app->theme.bg_card);
                SetTextColor((HDC)wparam, app->theme.text_primary);
                return (LRESULT)app->theme.br_card;
            }
            break;
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            if (app) {
                HWND ctrl = (HWND)lparam;
                HDC dc = (HDC)wparam;
                const kc_gui_theme_t *th = &app->theme;
                SetBkColor(dc, th->bg_input);
                SetTextColor(dc, (ctrl && !IsWindowEnabled(ctrl)) ? th->text_muted : th->text_primary);
                return (LRESULT)th->br_input;
            }
            break;
        case WM_COMMAND:
        case WM_HSCROLL:
        case WM_NOTIFY:
        case WM_DRAWITEM:
        case WM_DROPFILES:
            if (app && app->hwnd) {
                return SendMessageW(app->hwnd, msg, wparam, lparam);
            }
            break;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static LRESULT CALLBACK kc_gui_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    kc_gui_app_t *app = &g_gui;

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT crc;
            GetClientRect(hwnd, &crc);
            kc_gui_paint_chrome(app, hdc, crc.right - crc.left, crc.bottom - crc.top);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_DRAWITEM: {
            const DRAWITEMSTRUCT *dis = (const DRAWITEMSTRUCT *)lparam;
            if (!dis) {
                return FALSE;
            }
            if (dis->CtlID >= IDC_HDR_PROF_BASE &&
                dis->CtlID < IDC_HDR_PROF_BASE + KC_M7_MAX_PROFILES) {
                int p = (int)(dis->CtlID - IDC_HDR_PROF_BASE);
                bool active = app->dev.online && (app->dev.snap.base.profile_current == (uint8_t)p);
                bool enabled = (dis->itemState & ODS_DISABLED) == 0U;
                bool pressed = (dis->itemState & ODS_SELECTED) != 0U;
                bool focused = (dis->itemState & ODS_FOCUS) != 0U;
                bool hover = enabled && kc_theme_is_hovered(dis->hwndItem);
                COLORREF fill = active ? (hover ? app->theme.accent_hover : app->theme.accent)
                                       : (pressed ? app->theme.bg_hdr_btn_press
                                                  : (hover ? app->theme.bg_hdr_btn_hover : app->theme.bg_hdr_btn));
                COLORREF border = active ? app->theme.accent_hover
                                         : (focused ? app->theme.border_focus
                                                    : (hover ? app->theme.border_ctrl : app->theme.border_card));

                int w = dis->rcItem.right - dis->rcItem.left;
                int h = dis->rcItem.bottom - dis->rcItem.top;
                if (w <= 0 || h <= 0) {
                    return TRUE;
                }
                HDC mem = CreateCompatibleDC(dis->hDC);
                HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
                if (!mem || !bmp) {
                    if (bmp) DeleteObject(bmp);
                    if (mem) DeleteDC(mem);
                    return TRUE;
                }
                HGDIOBJ obmp = SelectObject(mem, bmp);

                RECT bg_r = {0, 0, w, h};
                HBRUSH ob_hdr = CreateSolidBrush(app->theme.bg_header);
                FillRect(mem, &bg_r, ob_hdr);
                DeleteObject(ob_hdr);

                int rad = kc_scale(app, 6);
                int pen_w = focused ? 2 : 1;
                kc_aa2x_t aa_pb;
                if (kc_theme_aa2x_begin(&aa_pb, dis->hDC, w, h, app->theme.bg_header)) {
                    HBRUSH br = CreateSolidBrush(fill);
                    HPEN pen = CreatePen(PS_SOLID, pen_w * 2, border);
                    HGDIOBJ old_b = SelectObject(aa_pb.dc, br);
                    HGDIOBJ old_p = SelectObject(aa_pb.dc, pen);
                    RoundRect(aa_pb.dc, pen_w, pen_w, w * 2 - pen_w, h * 2 - pen_w, rad * 2, rad * 2);
                    SelectObject(aa_pb.dc, old_b);
                    SelectObject(aa_pb.dc, old_p);
                    DeleteObject(br);
                    DeleteObject(pen);
                    kc_theme_aa2x_end(&aa_pb, mem, 0, 0);
                } else {
                    HBRUSH br = CreateSolidBrush(fill);
                    HPEN pen = CreatePen(PS_SOLID, pen_w, border);
                    HGDIOBJ old_b = SelectObject(mem, br);
                    HGDIOBJ old_p = SelectObject(mem, pen);
                    RoundRect(mem, bg_r.left, bg_r.top, bg_r.right, bg_r.bottom, rad, rad);
                    SelectObject(mem, old_b);
                    SelectObject(mem, old_p);
                    DeleteObject(br);
                    DeleteObject(pen);
                }

                if (focused && (dis->itemState & ODS_NOFOCUSRECT) == 0U) {
                    RECT frc = bg_r;
                    InflateRect(&frc, -kc_scale(app, 3), -kc_scale(app, 3));
                    DrawFocusRect(mem, &frc);
                }

                wchar_t txt[16];
                _snwprintf(txt, 16, L"P%d", p + 1);
                txt[15] = L'\0';
                SetBkMode(mem, TRANSPARENT);
                HFONT old_f = (HFONT)SelectObject(mem, app->font_bold);
                SetTextColor(mem, active ? app->theme.text_on_accent
                                         : (enabled ? app->theme.text_primary : app->theme.text_muted));
                DrawTextW(mem, txt, -1, &bg_r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                SelectObject(mem, old_f);

                BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, w, h, mem, 0, 0, SRCCOPY);
                SelectObject(mem, obmp);
                DeleteObject(bmp);
                DeleteDC(mem);
                return TRUE;
            }
            if (kc_theme_draw_button(app, dis) ||
                kc_gui_perf_handle_drawitem(app, dis) ||
                kc_gui_keys_handle_drawitem(app, dis) ||
                kc_gui_macros_handle_drawitem(app, dis) ||
                kc_gui_aim_handle_drawitem(app, dis) ||
                kc_gui_cross_handle_drawitem(app, dis) ||
                kc_gui_tools_handle_drawitem(app, dis)) {
                return TRUE;
            }
            return FALSE;
        }

        case WM_COMMAND: {
            WORD id = LOWORD(wparam);
            WORD code = HIWORD(wparam);
            HWND ctrl = (HWND)lparam;

            if (id >= IDC_NAV_TAB_0 && id < IDC_NAV_TAB_0 + KC_GUI_TAB_COUNT && code == BN_CLICKED) {
                kc_gui_switch_tab(app, (int)(id - IDC_NAV_TAB_0));
                return 0;
            }
            if (id == IDC_HDR_THEME && code == BN_CLICKED) {
                app->theme.manual_override = true;
                kc_theme_init(&app->theme, !app->theme.dark);
                kc_theme_refresh_tree(app);
                if (app->toast_visible) {
                    kc_gui_toast_render(app, kc_gui_toast_current_alpha(app));
                }
                kc_gui_set_status(app, app->theme.dark ? L"Switched to Dark theme." : L"Switched to Light theme.");
                return 0;
            }

            if (id >= IDC_HDR_PROF_BASE && id < IDC_HDR_PROF_BASE + KC_M7_MAX_PROFILES && code == BN_CLICKED) {
                uint8_t p = (uint8_t)(id - IDC_HDR_PROF_BASE);
                if (app->dev.online && p == app->dev.snap.base.profile_current) {
                    return 0;
                }
                kc_gui_job_t job;
                memset(&job, 0, sizeof(job));
                job.kind = KC_JOB_SWITCH_PROFILE;
                job.u8_arg = p;
                job.u8_arg2 = app->dev.snap.base.profile_count;
                wchar_t s[64];
                _snwprintf(s, 64, L"Switching to Profile %u...", (unsigned)p + 1U);
                kc_gui_enqueue_job(app, &job, s);
                return 0;
            }
            if (id == IDC_HDR_RENAME && code == BN_CLICKED) {
                if (!app->dev.online) {
                    return 0;
                }
                uint8_t cur = (app->dev.snap.base.profile_current < KC_M7_MAX_PROFILES)
                    ? app->dev.snap.base.profile_current : 0U;
                wchar_t name_w[KC_M7_PROFILE_NAME_CAP] = L"";
                kc_gui_utf8_to_wide(app->library.profile_names[cur], name_w, KC_M7_PROFILE_NAME_CAP);
                if (name_w[0] == L'\0') {
                    _snwprintf(name_w, KC_M7_PROFILE_NAME_CAP, L"Profile %u", (unsigned)cur + 1U);
                }
                if (kc_prompt_profile_name(app, cur, name_w)) {
                    kc_gui_wide_to_utf8(name_w, app->library.profile_names[cur], KC_M7_PROFILE_NAME_CAP);
                    if (!kc_gui_save_library(&app->library)) {
                        MessageBoxW(hwnd, L"Failed to save profile label to AppData.",
                                    L"Save Error", MB_OK | MB_ICONWARNING);
                    } else {
                        kc_gui_notify_tray_reload();
                    }
                    kc_gui_sync_all_tabs(app);
                    wchar_t msg_w[96];
                    _snwprintf(msg_w, 96, L"Profile %u renamed to \"%ls\".", (unsigned)cur + 1U, name_w);
                    msg_w[95] = L'\0';
                    kc_gui_set_status(app, msg_w);
                }
                return 0;
            }
            if (id == IDC_HDR_REFRESH && code == BN_CLICKED) {
                kc_ra_probe_status(app->aim.writer_path, &app->ra_status);
                kc_gui_job_t job;
                memset(&job, 0, sizeof(job));
                job.kind = KC_JOB_READ_ALL;
                if (!kc_gui_enqueue_job(app, &job, L"Reading configuration from mouse...")) {
                    kc_gui_aim_sync(app);
                }
                return 0;
            }
            if (id == IDC_HDR_EXPORT && code == BN_CLICKED) {
                if (app->dev.online) {
                    kc_m7_profile_snapshot_t exp = app->dev.snap;
                    uint8_t cur_p = (exp.base.profile_current < KC_M7_MAX_PROFILES)
                        ? exp.base.profile_current : 0U;
                    if (exp.meta_name[0] == '\0' && app->library.profile_names[cur_p][0] != '\0') {
                        snprintf(exp.meta_name, sizeof(exp.meta_name), "%s", app->library.profile_names[cur_p]);
                    }
                    if (kc_gui_export_profile_dialog(hwnd, &exp)) {
                        kc_gui_set_status(app, L"Profile exported to JSON.");
                    }
                }
                return 0;
            }
            if (id == IDC_HDR_IMPORT && code == BN_CLICKED) {
                EnterCriticalSection(&app->q_lock);
                bool is_busy = app->busy;
                LeaveCriticalSection(&app->q_lock);
                if (is_busy) {
                    kc_gui_set_status(app, L"Mouse operation in progress, please wait...");
                    return 0;
                }
                kc_m7_profile_snapshot_t imp;
                if (app->dev.online && kc_gui_import_profile_dialog(hwnd, &imp)) {
                    bool imp_has_left = false;
                    for (size_t i = 0U; i < KC_M7_BUTTON_COUNT; ++i) {
                        if ((i == 0U && imp.keys[0].fun_type == KC_M7_FUN_DEFAULT) ||
                            (imp.keys[i].fun_type == KC_M7_FUN_MOUSE && imp.keys[i].mouse_code == KC_M7_MOUSE_LEFT)) {
                            imp_has_left = true;
                            break;
                        }
                    }
                    if (app->library.left_click_lock && !imp_has_left) {
                        if (MessageBoxW(
                                hwnd,
                                L"Left Click Lock is enabled and this imported JSON profile has no button mapped to Left Click.\n\nApply imported profile anyway?",
                                L"Left Click Safety Guard",
                                MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
                            kc_gui_set_status(app, L"Profile import cancelled (Left Click safety guard).");
                            return 0;
                        }
                    }
                    kc_gui_job_t job;
                    memset(&job, 0, sizeof(job));
                    job.kind = KC_JOB_APPLY_SNAPSHOT;
                    job.snap = imp;
                    job.features = app->dev.features;
                    job.fw_ver = app->dev.dev_info.version;
                    kc_gui_enqueue_job(app, &job, L"Applying imported JSON profile to mouse...");
                }
                return 0;
            }
            if (kc_gui_perf_handle_command(app, id, code, ctrl) ||
                kc_gui_keys_handle_command(app, id, code, ctrl) ||
                kc_gui_macros_handle_command(app, id, code, ctrl) ||
                kc_gui_aim_handle_command(app, id, code, ctrl) ||
                kc_gui_assist_handle_command(app, id, code, ctrl) ||
                kc_gui_cross_handle_command(app, id, code, ctrl) ||
                kc_gui_tools_handle_command(app, id, code, ctrl)) {
                return 0;
            }
            break;
        }

        case WM_HSCROLL:
            if (lparam &&
                (kc_gui_perf_handle_scroll(app, (HWND)lparam) ||
                 kc_gui_aim_handle_scroll(app, (HWND)lparam, LOWORD(wparam)))) {
                return 0;
            }
            break;

        case WM_NOTIFY: {
            const NMHDR *nm = (const NMHDR *)lparam;
            if (!nm) break;
            if (nm->code == NM_CUSTOMDRAW) {
                wchar_t cls[32] = L"";
                GetClassNameW(nm->hwndFrom, cls, 32);
                LRESULT cd_res = CDRF_DODEFAULT;
                if (_wcsicmp(cls, TRACKBAR_CLASSW) == 0 &&
                    kc_theme_handle_trackbar_customdraw(app, (const NMCUSTOMDRAW *)lparam, &cd_res)) {
                    return cd_res;
                }
                if (_wcsicmp(cls, WC_LISTVIEWW) == 0 &&
                    kc_theme_handle_listview_customdraw(app, (const NMLVCUSTOMDRAW *)lparam, &cd_res)) {
                    return cd_res;
                }
            }
            if (kc_gui_keys_handle_notify(app, nm) ||
                kc_gui_assist_handle_notify(app, nm) ||
                kc_gui_cross_handle_notify(app, nm)) {
                return 0;
            }
            break;
        }

        case WM_APP_JOB_DONE: {
            kc_gui_job_result_t *res = (kc_gui_job_result_t *)lparam;
            if (!res) return 0;
            if (res->has_state) {
                app->dev = res->state;
                app->dpi_draft = app->dev.snap.base.dpi;
                app->poll_draft = app->dev.snap.base.polling;
                app->sensor_draft = app->dev.snap.base.sensor;
                uint8_t wm = app->dev.snap.base.active_work_mode < 3U ? app->dev.snap.base.active_work_mode : 0U;
                app->selected_dpi_stage = app->dpi_draft.active_stage[wm];
                if (app->selected_dpi_stage >= app->dpi_draft.stage_count) app->selected_dpi_stage = 0U;
                app->poll_wireless_tab = (wm != 0U);
                if (app->dev.features.report_rate_separate_support) {
                    uint8_t p_cnt = app->poll_wireless_tab ? app->poll_draft.wireless_count : app->poll_draft.wired_count;
                    if (p_cnt < 1U || p_cnt > KC_M7_MAX_POLL_STAGES) p_cnt = KC_M7_MAX_POLL_STAGES;
                    uint8_t p_act = app->poll_wireless_tab ? app->poll_draft.wireless_active : app->poll_draft.wired_active;
                    app->selected_poll_stage = (p_act < p_cnt) ? p_act : 0U;
                } else {
                    uint8_t p_cnt = app->poll_draft.stage_count;
                    if (p_cnt < 1U || p_cnt > KC_M7_MAX_POLL_STAGES) p_cnt = KC_M7_MAX_POLL_STAGES;
                    app->selected_poll_stage = app->poll_draft.active_stage[wm];
                    if (app->selected_poll_stage >= p_cnt) app->selected_poll_stage = 0U;
                }
                kc_gui_layout(app);
                RECT crc_j;
                GetClientRect(hwnd, &crc_j);
                RECT sr_j = {0, 0, kc_scale(app, 224), crc_j.bottom};
                RECT hr_j = {kc_scale(app, 224), 0, crc_j.right, kc_scale(app, 58)};
                InvalidateRect(hwnd, &sr_j, FALSE);
                InvalidateRect(hwnd, &hr_j, FALSE);
            }
            if (res->kind == KC_JOB_RA_APPLY || res->kind == KC_JOB_RA_RESET) {
                if (res->kind == KC_JOB_RA_APPLY && res->status == KC_HID_OK) {
                    kc_aim_save_persist(&app->aim);
                } else if (res->status != KC_HID_OK) {
                    MessageBoxW(hwnd, res->message,
                                (res->kind == KC_JOB_RA_RESET) ? L"RawAccel Reset Failed" : L"RawAccel Apply Failed",
                                MB_OK | MB_ICONWARNING);
                }
                kc_ra_probe_status(app->aim.writer_path, &app->ra_status);
            }
            if (res->kind == KC_JOB_READ_MACRO && res->has_macro) {
                kc_gui_macros_on_device_macro_loaded(app, &res->macro);
            }
            if (res->kind == KC_JOB_RESET && res->status == KC_HID_OK && res->u8_arg == 0xFFU) {
                app->library.left_click_lock = true;
                (void)kc_gui_save_library(&app->library);
            }
            if (res->status == KC_HID_OK &&
                (res->kind == KC_JOB_SWITCH_PROFILE || res->kind == KC_JOB_SET_DPI ||
                 res->kind == KC_JOB_SET_POLLING || res->kind == KC_JOB_SET_SENSOR ||
                 res->kind == KC_JOB_SET_ANGLE || res->kind == KC_JOB_RESET ||
                 res->kind == KC_JOB_APPLY_SNAPSHOT || res->kind == KC_JOB_APPLY_PRESET)) {
                kc_gui_notify_tray_reload();
            }
            EnterCriticalSection(&app->q_lock);
            app->busy = false;
            LeaveCriticalSection(&app->q_lock);
            kc_gui_sync_all_tabs(app);
            kc_gui_set_status(app, res->message);
            if (res->kind != KC_JOB_READ_ALL && res->message[0] != L'\0') {
                kc_gui_show_toast(app,
                                  (res->status == KC_HID_OK) ? KC_TOAST_OK : KC_TOAST_WARN,
                                  res->message);
            }
            free(res);
            if (app->pending_hotplug_refresh) {
                app->pending_hotplug_refresh = false;
                kc_gui_job_t hp_job;
                memset(&hp_job, 0, sizeof(hp_job));
                hp_job.kind = KC_JOB_READ_ALL;
                hp_job.bool_arg = true;
                kc_gui_enqueue_job(app, &hp_job, L"Refreshing USB/wireless device state...");
            }
            return 0;
        }

        case WM_APP_TRAY_SYNC: {
            (void)kc_gui_load_library(&app->library);
            kc_gui_sync_all_tabs(app);
            EnterCriticalSection(&app->q_lock);
            bool is_busy = app->busy;
            LeaveCriticalSection(&app->q_lock);
            if (!is_busy) {
                kc_gui_job_t sync_job;
                memset(&sync_job, 0, sizeof(sync_job));
                sync_job.kind = KC_JOB_READ_ALL;
                kc_gui_enqueue_job(app, &sync_job, L"Syncing mouse state with tray...");
            }
            return 0;
        }

        case WM_APP_SELECT_TAB:
            if ((int)wparam >= 0 && (int)wparam < KC_GUI_TAB_COUNT) {
                kc_gui_switch_tab(app, (int)wparam);
            }
            return 0;

        case WM_APP_OPEN_HISTORY:
            kc_gui_open_batt_history(app);
            return 0;

        case WM_APP_CROSS_UPDATE: {
            if (!app->cross) {
                return 0;
            }
            kc_cross_ui_snapshot_t cs;
            kc_cross_engine_get_snapshot(app->cross, &cs);
            bool want_hk = (cs.state >= KC_CROSS_CONNECTED && cs.cfg.kb_mouse_enabled);
            if (want_hk && !app->cross_hotkeys_on) {
                RegisterHotKey(hwnd, KC_CROSS_HK_TOGGLE_SCREEN, MOD_CONTROL | MOD_ALT, 'S');
                RegisterHotKey(hwnd, KC_CROSS_HK_CLIPBOARD, MOD_CONTROL | MOD_ALT, 'C');
                RegisterHotKey(hwnd, KC_CROSS_HK_NEXT_HOST, MOD_CONTROL | MOD_ALT, 'R');
                RegisterHotKey(hwnd, KC_CROSS_HK_PREV_HOST, MOD_CONTROL | MOD_ALT, 'L');
                RegisterHotKey(hwnd, KC_CROSS_HK_ESCAPE_RETURN, MOD_CONTROL | MOD_ALT, VK_ESCAPE);
                app->cross_hotkeys_on = true;
            } else if (!want_hk && app->cross_hotkeys_on) {
                for (int hk = 1; hk <= 5; ++hk) {
                    UnregisterHotKey(hwnd, hk);
                }
                app->cross_hotkeys_on = false;
            }
            kc_gui_cross_sync(app);
            return 0;
        }

        case WM_HOTKEY:
            if (app->cross) {
                kc_cross_engine_handle_hotkey(app->cross, (uint32_t)wparam);
            }
            return 0;

        case WM_DROPFILES:
            kc_gui_cross_handle_drop(app, (HDROP)wparam);
            return 0;

        case WM_DEVICECHANGE:
            if (wparam == DBT_DEVICEARRIVAL || wparam == DBT_DEVICEREMOVECOMPLETE) {
                const DEV_BROADCAST_HDR *hdr = (const DEV_BROADCAST_HDR *)lparam;
                if (hdr && hdr->dbch_devicetype == DBT_DEVTYP_DEVICEINTERFACE) {
                    const DEV_BROADCAST_DEVICEINTERFACE_W *dbi = (const DEV_BROADCAST_DEVICEINTERFACE_W *)lparam;
                    if (dbi->dbcc_size <= offsetof(DEV_BROADCAST_DEVICEINTERFACE_W, dbcc_name) ||
                        kc_path_might_match_vid_w(dbi->dbcc_name, KEYCHRON_VID)) {
                        SetTimer(hwnd, TIMER_HOTPLUG, 700U, NULL);
                    }
                }
            }
            return TRUE;

        case WM_TIMER:
            if (wparam == TIMER_TOAST) {
                ULONGLONG now = GetTickCount64();
                if (!kc_gui_toast_can_show(app) || now >= app->toast_until_ms) {
                    kc_gui_hide_toast(app);
                } else {
                    ULONGLONG rem = app->toast_until_ms - now;
                    if (rem < 220ULL) {
                        BYTE alpha = (BYTE)((rem * 255ULL) / 220ULL);
                        kc_gui_toast_set_alpha(app, alpha);
                    }
                }
                return 0;
            }
            if (wparam == 11U) {
                if (app->cross) {
                    kc_cross_engine_poll_timer(app->cross);
                } else {
                    KillTimer(hwnd, 11U);
                }
                return 0;
            }
            if (wparam == TIMER_HOTPLUG) {
                KillTimer(hwnd, TIMER_HOTPLUG);
                EnterCriticalSection(&app->q_lock);
                bool is_busy = app->busy;
                LeaveCriticalSection(&app->q_lock);
                if (is_busy) {
                    app->pending_hotplug_refresh = true;
                } else {
                    kc_gui_job_t job;
                    memset(&job, 0, sizeof(job));
                    job.kind = KC_JOB_READ_ALL;
                    job.bool_arg = true;
                    if (!kc_gui_enqueue_job(app, &job, L"Refreshing USB/wireless device state...")) {
                        app->pending_hotplug_refresh = true;
                    }
                }
            }
            return 0;

        case WM_ACTIVATE:
            if (LOWORD(wparam) == WA_INACTIVE && app->toast_visible) {
                kc_gui_hide_toast(app);
            }
            break;

        case WM_ENABLE:
            if (!wparam && app->toast_visible) {
                kc_gui_hide_toast(app);
            }
            break;

        case WM_MOVE:
            if (app->toast_visible) {
                kc_gui_toast_reposition(app);
            }
            return 0;

        case WM_SIZE:
            kc_gui_layout(app);
            if (wparam == SIZE_MINIMIZED) {
                kc_gui_hide_toast(app);
            } else if (app->toast_visible) {
                kc_gui_toast_render(app, kc_gui_toast_current_alpha(app));
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;

        case WM_GETMINMAXINFO: {
            MINMAXINFO *mmi = (MINMAXINFO *)lparam;
            int min_w = kc_scale(app, 1080);
            int min_h = kc_scale(app, 720);
            HMONITOR hm = hwnd ? MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY) : NULL;
            if (hm) {
                MONITORINFO mi;
                memset(&mi, 0, sizeof(mi));
                mi.cbSize = sizeof(mi);
                if (GetMonitorInfoW(hm, &mi)) {
                    int mw = (mi.rcWork.right - mi.rcWork.left) - 16;
                    int mh = (mi.rcWork.bottom - mi.rcWork.top) - 16;
                    if (mw > 640 && min_w > mw) min_w = mw;
                    if (mh > 480 && min_h > mh) min_h = mh;
                }
            }
            mmi->ptMinTrackSize.x = min_w;
            mmi->ptMinTrackSize.y = min_h;
            return 0;
        }

        case WM_SETTINGCHANGE:
            if (!app->theme.manual_override && lparam &&
                wcscmp((const wchar_t *)lparam, L"ImmersiveColorSet") == 0) {
                bool sys_dark = kc_theme_system_is_dark();
                if (sys_dark != app->theme.dark) {
                    kc_theme_init(&app->theme, sys_dark);
                    kc_theme_refresh_tree(app);
                    if (app->toast_visible) {
                        kc_gui_toast_render(app, kc_gui_toast_current_alpha(app));
                    }
                }
            }
            return 0;

        case WM_DPICHANGED: {
            UINT nd = HIWORD(wparam);
            if (nd >= 96U) {
                app->dpi = nd;
            }
            kc_gui_rebuild_resources(app);
            kc_gui_macros_on_dpi_changed(app);
            const RECT *suggested = (const RECT *)lparam;
            if (suggested) {
                SetWindowPos(hwnd, NULL, suggested->left, suggested->top,
                             suggested->right - suggested->left,
                             suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            kc_gui_layout(app);
            if (app->toast_visible) {
                kc_gui_toast_render(app, kc_gui_toast_current_alpha(app));
            }
            RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
            return 0;
        }

        case WM_DESTROY: {
            KillTimer(hwnd, 11U);
            KillTimer(hwnd, TIMER_TOAST);
            if (app->toast_hwnd) {
                DestroyWindow(app->toast_hwnd);
                app->toast_hwnd = NULL;
            }
            if (app->cross_hotkeys_on) {
                for (int hk = 1; hk <= 5; ++hk) {
                    UnregisterHotKey(hwnd, hk);
                }
                app->cross_hotkeys_on = false;
            }
            kc_gui_tools_stop_sound();
            if (app->recording_macro) {
                app->recording_macro = false;
            }
            kc_gui_macros_flush_footer(app);
            kc_gui_save_library(&app->library);
            kc_aim_save_persist(&app->aim);
            SetEvent(app->stop_event);
            MSG qmsg;
            while (PeekMessageW(&qmsg, hwnd, WM_APP_JOB_DONE, WM_APP_JOB_DONE, PM_REMOVE)) {
                free((void *)qmsg.lParam);
            }
            PostQuitMessage(0);
            return 0;
        }

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static int kc_run_dump_json_cli(void) {
    kc_m7_hid_t hid;
    kc_m7_hid_init(&hid, NULL);
    kc_m7_full_state_t st;
    kc_hid_status_t res = kc_m7_hid_read_all(&hid, &st);
    kc_m7_hid_close(&hid);

    char *out = (char *)malloc(131072U);
    if (!out) {
        return 1;
    }
    if (res == KC_HID_OK && kc_gui_format_dump_json(&st, out, 131072U)) {
        HANDLE h_out = GetStdHandle(STD_OUTPUT_HANDLE);
        if (!h_out || h_out == INVALID_HANDLE_VALUE) {
            if (AttachConsole(ATTACH_PARENT_PROCESS) != FALSE) {
                h_out = GetStdHandle(STD_OUTPUT_HANDLE);
            }
        }
        if (h_out && h_out != INVALID_HANDLE_VALUE) {
            DWORD wr = 0U;
            WriteFile(h_out, out, (DWORD)strlen(out), &wr, NULL);
            WriteFile(h_out, "\r\n", 2U, &wr, NULL);
        } else {
            printf("%s\n", out);
        }
        free(out);
        return 0;
    }
    HANDLE h_err = GetStdHandle(STD_ERROR_HANDLE);
    if (!h_err || h_err == INVALID_HANDLE_VALUE) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            h_err = GetStdHandle(STD_ERROR_HANDLE);
        }
    }
    wchar_t werr[256];
    _snwprintf(werr, 256, L"keychron-mouse-gui --dump-json: failed (%ls)\r\n",
               st.last_error[0] ? st.last_error : kc_hid_status_text_w(res));
    werr[255] = L'\0';
    char uerr[512];
    kc_gui_wide_to_utf8(werr, uerr, sizeof(uerr));
    if (h_err && h_err != INVALID_HANDLE_VALUE) {
        DWORD wr = 0U;
        WriteFile(h_err, uerr, (DWORD)strlen(uerr), &wr, NULL);
    } else {
        fprintf(stderr, "%s", uerr);
    }
    free(out);
    return 1;
}

static void kc_gui_emit_cli_text(const wchar_t *text, const wchar_t *msgbox_title) {
    HANDLE h_out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!h_out || h_out == INVALID_HANDLE_VALUE || GetFileType(h_out) == FILE_TYPE_UNKNOWN) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            h_out = GetStdHandle(STD_OUTPUT_HANDLE);
        }
    }
    if (h_out && h_out != INVALID_HANDLE_VALUE && GetFileType(h_out) != FILE_TYPE_UNKNOWN) {
        char u8[2048];
        kc_gui_wide_to_utf8(text, u8, sizeof(u8));
        DWORD wr = 0U;
        WriteFile(h_out, u8, (DWORD)strlen(u8), &wr, NULL);
    } else {
        MessageBoxW(NULL, text, msgbox_title, MB_OK | MB_ICONINFORMATION);
    }
}

int WINAPI wWinMain(HINSTANCE hinst, HINSTANCE hprev, PWSTR cmdline, int show) {
    (void)hprev;
    (void)cmdline;

    SetSearchPathMode(BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE | BASE_SEARCH_PATH_PERMANENT);
    SetDllDirectoryW(L"");

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool dump_json = false;
    bool show_version = false;
    bool show_help = false;
    bool open_history = false;
    int initial_tab = -1;
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            if (wcscmp(argv[i], L"--dump-json") == 0) {
                dump_json = true;
            } else if (wcscmp(argv[i], L"--history") == 0) {
                open_history = true;
            } else if (wcscmp(argv[i], L"--version") == 0 || wcscmp(argv[i], L"-v") == 0) {
                show_version = true;
            } else if (wcscmp(argv[i], L"--help") == 0 || wcscmp(argv[i], L"-h") == 0 || wcscmp(argv[i], L"/?") == 0) {
                show_help = true;
            } else if (wcscmp(argv[i], L"--tab") == 0 && i + 1 < argc) {
                const wchar_t *tv = argv[++i];
                if (_wcsicmp(tv, L"dpi") == 0 || wcscmp(tv, L"1") == 0) initial_tab = 0;
                else if (_wcsicmp(tv, L"perf") == 0 || wcscmp(tv, L"2") == 0) initial_tab = 1;
                else if (_wcsicmp(tv, L"keys") == 0 || wcscmp(tv, L"3") == 0) initial_tab = 2;
                else if (_wcsicmp(tv, L"macros") == 0 || wcscmp(tv, L"4") == 0) initial_tab = 3;
                else if (_wcsicmp(tv, L"aim") == 0 || wcscmp(tv, L"5") == 0) initial_tab = 4;
                else if (_wcsicmp(tv, L"assist") == 0 || _wcsicmp(tv, L"auto") == 0 || wcscmp(tv, L"6") == 0) initial_tab = 5;
                else if (_wcsicmp(tv, L"cross") == 0 || wcscmp(tv, L"7") == 0) initial_tab = 6;
                else if (_wcsicmp(tv, L"tools") == 0 || wcscmp(tv, L"8") == 0) initial_tab = 7;
            }
        }
        LocalFree(argv);
    }
    if (show_version) {
        kc_gui_emit_cli_text(
            L"Keychron Mouse Suite Configurator v" L"" KC_APP_VERSION L"\r\n",
            L"Keychron Mouse Suite");
        return 0;
    }
    if (show_help) {
        kc_gui_emit_cli_text(
            L"keychron-mouse-gui v" L"" KC_APP_VERSION L"\r\n"
            L"Usage: keychron-mouse-gui [--tab <name|1-8>] [--history] [--version] [--help] [--dump-json]\r\n"
            L"  --tab <t>     Open directly to dpi, perf, keys, macros, aim, assist, cross, or tools (1-8)\r\n"
            L"  --history     Open Battery Discharge History & Endurance analyzer\r\n"
            L"  --dump-json   Print full Keychron M7 device state as JSON to stdout\r\n"
            L"  --version     Show version information\r\n"
            L"  --help        Show this help text\r\n",
            L"Keychron Mouse Suite Help");
        return 0;
    }
    if (dump_json) {
        return kc_run_dump_json_cli();
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    memset(&g_gui, 0, sizeof(g_gui));
    g_gui.hinst = hinst;
    g_gui.instance_mutex = CreateMutexW(NULL, FALSE, KC_GUI_MUTEX_NAME);
    if (!g_gui.instance_mutex) {
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(KC_GUI_WND_CLASS, NULL);
        if (existing) {
            if (IsIconic(existing)) {
                ShowWindow(existing, SW_RESTORE);
            }
            HWND target = GetLastActivePopup(existing);
            SetForegroundWindow(target ? target : existing);
            if (initial_tab >= 0 && initial_tab < KC_GUI_TAB_COUNT) {
                PostMessageW(existing, WM_APP_SELECT_TAB, (WPARAM)initial_tab, 0);
            }
            if (open_history) {
                PostMessageW(existing, WM_APP_OPEN_HISTORY, 0, 0);
            }
        }
        CloseHandle(g_gui.instance_mutex);
        return 0;
    }

    HRESULT co_hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_TAB_CLASSES | ICC_BAR_CLASSES | ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    kc_theme_load_png_resource(hinst, IDR_M7_DEVICE_PNG,
                               &g_gui.device_img_px, &g_gui.device_img_w, &g_gui.device_img_h);

    g_gui.dpi = GetDpiForSystem();
    if (g_gui.dpi == 0U) g_gui.dpi = 96U;
    UINT init_dpi = g_gui.dpi;
    g_gui.selected_btn_slot = -1;
    g_gui.hover_btn_slot = -1;
    InitializeCriticalSection(&g_gui.q_lock);
    kc_theme_init(&g_gui.theme, kc_theme_system_is_dark());

    kc_m7_profile_snapshot_init(&g_gui.dev.snap);
    g_gui.dpi_draft = g_gui.dev.snap.base.dpi;
    g_gui.poll_draft = g_gui.dev.snap.base.polling;
    g_gui.sensor_draft = g_gui.dev.snap.base.sensor;
    kc_gui_load_library(&g_gui.library);
    g_gui.selected_macro_idx = (g_gui.library.count > 0U) ? 0 : -1;
    kc_aim_load_persist(&g_gui.aim);
    kc_ra_probe_status(g_gui.aim.writer_path, &g_gui.ra_status);

    WNDCLASSEXW pwc;
    memset(&pwc, 0, sizeof(pwc));
    pwc.cbSize = sizeof(pwc);
    pwc.style = CS_HREDRAW | CS_VREDRAW;
    pwc.lpfnWndProc = kc_tab_page_wnd_proc;
    pwc.hInstance = hinst;
    pwc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    pwc.lpszClassName = KC_PAGE_WND_CLASS;
    RegisterClassExW(&pwc);

    WNDCLASSEXW twc;
    memset(&twc, 0, sizeof(twc));
    twc.cbSize = sizeof(twc);
    twc.lpfnWndProc = DefWindowProcW;
    twc.hInstance = hinst;
    twc.lpszClassName = KC_TOAST_WND_CLASS;
    RegisterClassExW(&twc);

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = kc_gui_wnd_proc;
    wc.hInstance = hinst;
    wc.hIcon = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(IDI_GUI_ICON), IMAGE_ICON,
                                 GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON),
                                 LR_DEFAULTCOLOR | LR_SHARED);
    if (!wc.hIcon) {
        wc.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(IDI_GUI_ICON));
    }
    wc.hIconSm = (HICON)LoadImageW(hinst, MAKEINTRESOURCEW(IDI_GUI_ICON), IMAGE_ICON,
                                   GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                                   LR_DEFAULTCOLOR | LR_SHARED);
    if (!wc.hIconSm) {
        wc.hIconSm = wc.hIcon;
    }
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = NULL;
    wc.lpszClassName = KC_GUI_WND_CLASS;
    if (!RegisterClassExW(&wc)) {
        kc_theme_destroy(&g_gui.theme);
        free(g_gui.device_img_px);
        g_gui.device_img_px = NULL;
        if (SUCCEEDED(co_hr)) {
            CoUninitialize();
        }
        DeleteCriticalSection(&g_gui.q_lock);
        CloseHandle(g_gui.instance_mutex);
        return 1;
    }

    int init_w = kc_scale(&g_gui, 1220);
    int init_h = kc_scale(&g_gui, 780);
    {
        POINT pt0 = {0, 0};
        HMONITOR hm0 = MonitorFromPoint(pt0, MONITOR_DEFAULTTOPRIMARY);
        if (hm0) {
            MONITORINFO mi0;
            memset(&mi0, 0, sizeof(mi0));
            mi0.cbSize = sizeof(mi0);
            if (GetMonitorInfoW(hm0, &mi0)) {
                int max_w = (mi0.rcWork.right - mi0.rcWork.left) - 24;
                int max_h = (mi0.rcWork.bottom - mi0.rcWork.top) - 24;
                if (max_w > 640 && init_w > max_w) init_w = max_w;
                if (max_h > 480 && init_h > max_h) init_h = max_h;
            }
        }
    }

    g_gui.hwnd = CreateWindowExW(
        0, KC_GUI_WND_CLASS,
        L"Keychron Mouse Suite - M7 8K Configurator  v" L"" KC_APP_VERSION,
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT,
        init_w, init_h,
        NULL, NULL, hinst, NULL);
    if (!g_gui.hwnd) {
        kc_theme_destroy(&g_gui.theme);
        free(g_gui.device_img_px);
        g_gui.device_img_px = NULL;
        if (SUCCEEDED(co_hr)) {
            CoUninitialize();
        }
        DeleteCriticalSection(&g_gui.q_lock);
        CloseHandle(g_gui.instance_mutex);
        return 1;
    }
    kc_theme_apply_window_chrome(g_gui.hwnd, &g_gui.theme);

    g_gui.dpi = GetDpiForWindow(g_gui.hwnd);
    if (g_gui.dpi == 0U) g_gui.dpi = init_dpi;
    if (g_gui.dpi != init_dpi) {
        int rw = kc_scale(&g_gui, 1220);
        int rh = kc_scale(&g_gui, 780);
        HMONITOR hm1 = MonitorFromWindow(g_gui.hwnd, MONITOR_DEFAULTTONEAREST);
        if (hm1) {
            MONITORINFO mi1;
            memset(&mi1, 0, sizeof(mi1));
            mi1.cbSize = sizeof(mi1);
            if (GetMonitorInfoW(hm1, &mi1)) {
                int max_w = (mi1.rcWork.right - mi1.rcWork.left) - 24;
                int max_h = (mi1.rcWork.bottom - mi1.rcWork.top) - 24;
                if (max_w > 640 && rw > max_w) rw = max_w;
                if (max_h > 480 && rh > max_h) rh = max_h;
            }
        }
        SetWindowPos(g_gui.hwnd, NULL, 0, 0, rw, rh,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    kc_gui_rebuild_resources(&g_gui);

    for (int i = 0; i < (int)KC_M7_MAX_PROFILES; ++i) {
        wchar_t pacc[16];
        _snwprintf(pacc, 16, L"Profile %d", i + 1);
        pacc[15] = L'\0';
        g_gui.prof_btns[i] = CreateWindowExW(
            0, L"BUTTON", pacc,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            0, 0, 32, 30, g_gui.hwnd, (HMENU)(UINT_PTR)(IDC_HDR_PROF_BASE + i), hinst, NULL);
        kc_theme_attach_hover(g_gui.prof_btns[i]);
    }
    g_gui.btn_rename = CreateWindowExW(
        0, L"BUTTON", L"Rename", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 66, 30, g_gui.hwnd, (HMENU)(UINT_PTR)IDC_HDR_RENAME, hinst, NULL);
    g_gui.btn_refresh = CreateWindowExW(
        0, L"BUTTON", L"Refresh", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 72, 30, g_gui.hwnd, (HMENU)(UINT_PTR)IDC_HDR_REFRESH, hinst, NULL);
    g_gui.btn_import = CreateWindowExW(
        0, L"BUTTON", L"Import", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 66, 30, g_gui.hwnd, (HMENU)(UINT_PTR)IDC_HDR_IMPORT, hinst, NULL);
    g_gui.btn_export = CreateWindowExW(
        0, L"BUTTON", L"Export", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 66, 30, g_gui.hwnd, (HMENU)(UINT_PTR)IDC_HDR_EXPORT, hinst, NULL);
    g_gui.btn_theme = CreateWindowExW(
        0, L"BUTTON", L"Toggle Theme", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 30, 30, g_gui.hwnd, (HMENU)(UINT_PTR)IDC_HDR_THEME, hinst, NULL);
    SendMessageW(g_gui.btn_rename, WM_SETFONT, (WPARAM)g_gui.font_ui, TRUE);
    SendMessageW(g_gui.btn_refresh, WM_SETFONT, (WPARAM)g_gui.font_ui, TRUE);
    SendMessageW(g_gui.btn_import, WM_SETFONT, (WPARAM)g_gui.font_ui, TRUE);
    SendMessageW(g_gui.btn_export, WM_SETFONT, (WPARAM)g_gui.font_ui, TRUE);
    kc_theme_attach_button(g_gui.btn_rename, &g_gui, KC_BTN_HEADER);
    kc_theme_attach_button(g_gui.btn_refresh, &g_gui, KC_BTN_HEADER);
    kc_theme_attach_button(g_gui.btn_import, &g_gui, KC_BTN_HEADER);
    kc_theme_attach_button(g_gui.btn_export, &g_gui, KC_BTN_HEADER);
    kc_theme_attach_button(g_gui.btn_theme, &g_gui, KC_BTN_THEME_TOGGLE);

    static const wchar_t *k_tab_titles[KC_GUI_TAB_COUNT] = {
        L"DPI && Polling",
        L"Sensor && Power",
        L"Buttons",
        L"Macros",
        L"Aim Lab",
        L"Auto-Switch",
        L"Cross-Screen",
        L"Tools"
    };
    for (int i = 0; i < KC_GUI_TAB_COUNT; ++i) {
        g_gui.nav_tabs[i] = CreateWindowExW(
            0, L"BUTTON", k_tab_titles[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            0, 0, 120, 40, g_gui.hwnd, (HMENU)(UINT_PTR)(IDC_NAV_TAB_0 + i), hinst, NULL);
        SendMessageW(g_gui.nav_tabs[i], WM_SETFONT, (WPARAM)g_gui.font_ui, TRUE);
        kc_theme_attach_button(g_gui.nav_tabs[i], &g_gui, KC_BTN_NAV);

        g_gui.tab_pages[i] = CreateWindowExW(
            WS_EX_CONTROLPARENT, KC_PAGE_WND_CLASS, L"",
            WS_CHILD | WS_CLIPCHILDREN | ((i == 0) ? WS_VISIBLE : 0),
            0, 0, 100, 100, g_gui.hwnd, (HMENU)(UINT_PTR)i, hinst, NULL);
        SetWindowLongPtrW(g_gui.tab_pages[i], GWLP_USERDATA, (LONG_PTR)&g_gui);
    }

    kc_gui_perf_create_pages(&g_gui);
    kc_gui_keys_create_page(&g_gui);
    kc_gui_macros_create_page(&g_gui);
    kc_gui_aim_create_page(&g_gui);
    kc_gui_assist_create_page(&g_gui);
    kc_gui_cross_create_page(&g_gui);
    kc_gui_tools_create_page(&g_gui);
    kc_theme_refresh_tree(&g_gui);

    DragAcceptFiles(g_gui.hwnd, TRUE);
    ChangeWindowMessageFilterEx(g_gui.hwnd, WM_APP_TRAY_SYNC, MSGFLT_ALLOW, NULL);
    ChangeWindowMessageFilterEx(g_gui.hwnd, WM_APP_SELECT_TAB, MSGFLT_ALLOW, NULL);
    ChangeWindowMessageFilterEx(g_gui.hwnd, WM_APP_OPEN_HISTORY, MSGFLT_ALLOW, NULL);
    ChangeWindowMessageFilterEx(g_gui.hwnd, WM_APP_CROSS_UPDATE, MSGFLT_ALLOW, NULL);

    g_gui.q_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_gui.stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    kc_m7_hid_init(&g_gui.hid, g_gui.stop_event);
    /* Cross-Screen LAN engine is started lazily when the user opens Tab 7. */

    GUID hid_guid;
    HidD_GetHidGuid(&hid_guid);
    DEV_BROADCAST_DEVICEINTERFACE_W dbi;
    memset(&dbi, 0, sizeof(dbi));
    dbi.dbcc_size = sizeof(dbi);
    dbi.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    dbi.dbcc_classguid = hid_guid;
    g_gui.dev_notify = RegisterDeviceNotificationW(g_gui.hwnd, &dbi, DEVICE_NOTIFY_WINDOW_HANDLE);

    kc_gui_layout(&g_gui);
    kc_gui_sync_all_tabs(&g_gui);
    if (initial_tab >= 0 && initial_tab < KC_GUI_TAB_COUNT) {
        kc_gui_switch_tab(&g_gui, initial_tab);
    }
    ShowWindow(g_gui.hwnd, (show != 0) ? show : SW_SHOW);
    UpdateWindow(g_gui.hwnd);

    g_gui.worker_thread = CreateThread(NULL, 0, kc_gui_worker_proc, &g_gui, 0, NULL);

    kc_gui_job_t init_job;
    memset(&init_job, 0, sizeof(init_job));
    init_job.kind = KC_JOB_READ_ALL;
    kc_gui_enqueue_job(&g_gui, &init_job, L"Connecting to Keychron M7 8K...");
    if (open_history) {
        PostMessageW(g_gui.hwnd, WM_APP_OPEN_HISTORY, 0, 0);
    }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (g_gui.capturing_key && (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN)) {
            if (kc_gui_keys_handle_keycapture(&g_gui, (UINT)msg.wParam, msg.lParam)) {
                continue;
            }
        }
        if (g_gui.recording_macro &&
            (msg.message == WM_KEYDOWN || msg.message == WM_KEYUP ||
             msg.message == WM_SYSKEYDOWN || msg.message == WM_SYSKEYUP)) {
            if (kc_gui_macros_handle_record_key(&g_gui, msg.message, msg.wParam, msg.lParam)) {
                continue;
            }
        }
        if (!g_gui.capturing_key && !g_gui.recording_macro &&
            msg.message == WM_KEYDOWN && (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
            if (msg.wParam >= '1' && msg.wParam < (WPARAM)('1' + KC_GUI_TAB_COUNT)) {
                kc_gui_switch_tab(&g_gui, (int)(msg.wParam - '1'));
                continue;
            }
            if (msg.wParam == VK_TAB) {
                bool back = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                int next = (g_gui.active_tab + (back ? (KC_GUI_TAB_COUNT - 1) : 1)) % KC_GUI_TAB_COUNT;
                kc_gui_switch_tab(&g_gui, next);
                continue;
            }
        }
        if (g_gui.tools_sound_enabled && msg.message == WM_KEYDOWN && (msg.lParam & (1L << 30)) == 0) {
            kc_gui_tools_on_global_key(&g_gui, msg.wParam);
        }
        if (!g_gui.capturing_key && !g_gui.recording_macro && IsDialogMessageW(g_gui.hwnd, &msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    SetEvent(g_gui.stop_event);
    if (g_gui.cross) {
        kc_cross_engine_destroy(g_gui.cross);
        g_gui.cross = NULL;
    }
    DWORD wait_res = WAIT_OBJECT_0;
    if (g_gui.worker_thread) {
        wait_res = WaitForSingleObject(g_gui.worker_thread, 8000);
        CloseHandle(g_gui.worker_thread);
    }
    while (PeekMessageW(&msg, NULL, WM_APP_JOB_DONE, WM_APP_JOB_DONE, PM_REMOVE)) {
        free((void *)msg.lParam);
    }
    if (g_gui.dev_notify) {
        UnregisterDeviceNotification(g_gui.dev_notify);
    }
    if (wait_res == WAIT_OBJECT_0) {
        kc_m7_hid_close(&g_gui.hid);
        CloseHandle(g_gui.q_event);
        CloseHandle(g_gui.stop_event);
        DeleteCriticalSection(&g_gui.q_lock);
    }

    kc_theme_destroy(&g_gui.theme);
    free(g_gui.device_img_px);
    g_gui.device_img_px = NULL;
    if (SUCCEEDED(co_hr)) {
        CoUninitialize();
    }
    if (g_gui.font_ui) DeleteObject(g_gui.font_ui);
    if (g_gui.font_small) DeleteObject(g_gui.font_small);
    if (g_gui.font_bold) DeleteObject(g_gui.font_bold);
    if (g_gui.font_section) DeleteObject(g_gui.font_section);
    if (g_gui.font_title) DeleteObject(g_gui.font_title);
    if (g_gui.font_mono) DeleteObject(g_gui.font_mono);
    CloseHandle(g_gui.instance_mutex);
    return 0;
}

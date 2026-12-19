#include "gui_state.h"
#include "settings_win.h"
#include "version.h"

#include <dbt.h>
#include <hidsdi.h>
#include <objbase.h>
#include <shellapi.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KC_GUI_WND_CLASS  L"KeychronMouseGuiWnd"
#define KC_PAGE_WND_CLASS L"KeychronMouseTabPage"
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

static void kc_paint_status_pill(const kc_gui_app_t *app,
                                 HDC hdc,
                                 int x,
                                 int y,
                                 int h,
                                 COLORREF dot_col,
                                 const wchar_t *text,
                                 int *out_w) {
    HFONT of = (HFONT)SelectObject(hdc, app->font_small);
    SIZE sz = {0, 0};
    GetTextExtentPoint32W(hdc, text, (int)wcslen(text), &sz);
    int dot_d = kc_scale(app, 7);
    int pad_l = kc_scale(app, 9);
    int gap = kc_scale(app, 6);
    int pad_r = kc_scale(app, 10);
    int pw = pad_l + dot_d + gap + sz.cx + pad_r;

    kc_aa2x_t aa;
    if (kc_theme_aa2x_begin(&aa, hdc, pw, h, app->theme.bg_header)) {
        HBRUSH br = CreateSolidBrush(RGB(31, 31, 36));
        HPEN pen = CreatePen(PS_SOLID, 2, RGB(58, 58, 66));
        HGDIOBJ ob = SelectObject(aa.dc, br);
        HGDIOBJ op = SelectObject(aa.dc, pen);
        RoundRect(aa.dc, 1, 1, pw * 2 - 1, h * 2 - 1, h * 2, h * 2);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(br);
        DeleteObject(pen);

        int dx = pad_l * 2;
        int dy = (h - dot_d);
        COLORREF glow = kc_theme_blend(dot_col, RGB(31, 31, 36), 34);
        HBRUSH gbr = CreateSolidBrush(glow);
        HPEN gpen = CreatePen(PS_SOLID, 1, glow);
        ob = SelectObject(aa.dc, gbr);
        op = SelectObject(aa.dc, gpen);
        Ellipse(aa.dc, dx - 3, dy - 3, dx + dot_d * 2 + 3, dy + dot_d * 2 + 3);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(gbr);
        DeleteObject(gpen);

        HBRUSH dbr = CreateSolidBrush(dot_col);
        HPEN dpen = CreatePen(PS_SOLID, 1, dot_col);
        ob = SelectObject(aa.dc, dbr);
        op = SelectObject(aa.dc, dpen);
        Ellipse(aa.dc, dx, dy, dx + dot_d * 2, dy + dot_d * 2);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(dbr);
        DeleteObject(dpen);
        kc_theme_aa2x_end(&aa, hdc, x, y);
    } else {
        HBRUSH br = CreateSolidBrush(RGB(31, 31, 36));
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(58, 58, 66));
        HGDIOBJ ob = SelectObject(hdc, br);
        HGDIOBJ op = SelectObject(hdc, pen);
        RoundRect(hdc, x, y, x + pw, y + h, h, h);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(br);
        DeleteObject(pen);
        int dy = y + (h - dot_d) / 2;
        HBRUSH dbr = CreateSolidBrush(dot_col);
        HPEN dpen = CreatePen(PS_SOLID, 1, dot_col);
        ob = SelectObject(hdc, dbr);
        op = SelectObject(hdc, dpen);
        Ellipse(hdc, x + pad_l, dy, x + pad_l + dot_d, dy + dot_d);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(dbr);
        DeleteObject(dpen);
    }

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(236, 236, 240));
    RECT trc = {x + pad_l + dot_d + gap, y, x + pw - pad_r, y + h};
    DrawTextW(hdc, text, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, of);

    if (out_w) {
        *out_w = pw;
    }
}

static void kc_paint_battery_pill(const kc_gui_app_t *app,
                                  HDC hdc,
                                  int x,
                                  int y,
                                  int h,
                                  uint8_t pct,
                                  bool charging) {
    wchar_t btxt[24];
    if (charging) {
        _snwprintf(btxt, 24, L"%u%%  Chg", (unsigned)pct);
    } else {
        _snwprintf(btxt, 24, L"%u%%", (unsigned)pct);
    }
    btxt[23] = L'\0';

    HFONT of = (HFONT)SelectObject(hdc, app->font_small);
    SIZE sz = {0, 0};
    GetTextExtentPoint32W(hdc, btxt, (int)wcslen(btxt), &sz);

    int bat_w = kc_scale(app, 18);
    int bat_h = kc_scale(app, 10);
    int pad_l = kc_scale(app, 9);
    int gap = kc_scale(app, 7);
    int pad_r = kc_scale(app, 10);
    int pw = pad_l + bat_w + kc_scale(app, 2) + gap + sz.cx + pad_r;

    int bx = x + pad_l;
    int by = y + (h - bat_h) / 2;
    COLORREF fill_col = charging ? RGB(56, 189, 248)
                      : (pct >= 40U ? RGB(52, 211, 153)
                      : (pct >= 20U ? RGB(251, 191, 36) : RGB(248, 113, 113)));
    int inner_max = bat_w - 4;
    int fw = (inner_max * (int)(pct > 100U ? 100U : pct)) / 100;
    if (fw < 2 && pct > 0U) fw = 2;

    kc_aa2x_t aa;
    if (kc_theme_aa2x_begin(&aa, hdc, pw, h, app->theme.bg_header)) {
        HBRUSH br = CreateSolidBrush(RGB(31, 31, 36));
        HPEN pen = CreatePen(PS_SOLID, 2, RGB(58, 58, 66));
        HGDIOBJ ob = SelectObject(aa.dc, br);
        HGDIOBJ op = SelectObject(aa.dc, pen);
        RoundRect(aa.dc, 1, 1, pw * 2 - 1, h * 2 - 1, h * 2, h * 2);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(br);
        DeleteObject(pen);

        int bx2 = pad_l * 2;
        int by2 = (h - bat_h);
        int bw2 = bat_w * 2;
        int bh2 = bat_h * 2;
        HPEN bpen = CreatePen(PS_SOLID, 2, RGB(166, 166, 176));
        HGDIOBJ nbr = SelectObject(aa.dc, GetStockObject(NULL_BRUSH));
        op = SelectObject(aa.dc, bpen);
        RoundRect(aa.dc, bx2, by2, bx2 + bw2, by2 + bh2, 6, 6);
        SelectObject(aa.dc, op);
        SelectObject(aa.dc, nbr);
        DeleteObject(bpen);

        RECT nub = {bx2 + bw2, by2 + kc_scale(app, 6),
                    bx2 + bw2 + kc_scale(app, 4), by2 + bh2 - kc_scale(app, 6)};
        HBRUSH nub_br = CreateSolidBrush(RGB(166, 166, 176));
        FillRect(aa.dc, &nub, nub_br);
        DeleteObject(nub_br);

        RECT fill_r = {bx2 + 4, by2 + 4, bx2 + 4 + fw * 2, by2 + bh2 - 4};
        HBRUSH fbr = CreateSolidBrush(fill_col);
        FillRect(aa.dc, &fill_r, fbr);
        DeleteObject(fbr);
        kc_theme_aa2x_end(&aa, hdc, x, y);
    } else {
        HBRUSH br = CreateSolidBrush(RGB(31, 31, 36));
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(58, 58, 66));
        HGDIOBJ ob = SelectObject(hdc, br);
        HGDIOBJ op = SelectObject(hdc, pen);
        RoundRect(hdc, x, y, x + pw, y + h, h, h);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(br);
        DeleteObject(pen);
        HPEN bpen = CreatePen(PS_SOLID, 1, RGB(166, 166, 176));
        HGDIOBJ nbr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        op = SelectObject(hdc, bpen);
        RoundRect(hdc, bx, by, bx + bat_w, by + bat_h, 3, 3);
        SelectObject(hdc, op);
        SelectObject(hdc, nbr);
        DeleteObject(bpen);
        RECT nub = {bx + bat_w, by + kc_scale(app, 3), bx + bat_w + kc_scale(app, 2), by + bat_h - kc_scale(app, 3)};
        HBRUSH nub_br = CreateSolidBrush(RGB(166, 166, 176));
        FillRect(hdc, &nub, nub_br);
        DeleteObject(nub_br);
        RECT fill_r = {bx + 2, by + 2, bx + 2 + fw, by + bat_h - 2};
        HBRUSH fbr = CreateSolidBrush(fill_col);
        FillRect(hdc, &fill_r, fbr);
        DeleteObject(fbr);
    }

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(236, 236, 240));
    RECT trc = {bx + bat_w + kc_scale(app, 2) + gap, y, x + pw - pad_r, y + h};
    DrawTextW(hdc, btxt, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, of);
}

static void kc_gui_paint_chrome(kc_gui_app_t *app, HDC hdc, int client_w, int client_h) {
    if (client_w <= 0 || client_h <= 0) {
        return;
    }
    const kc_gui_theme_t *th = &app->theme;
    int hdr_h = kc_scale(app, 84);
    int nav_h = kc_scale(app, 42);
    int sb_h = kc_scale(app, 28);

    /* ---- Top Header Band (Double-buffered) ---- */
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = (hdr_h > 0 && client_w > 0) ? CreateCompatibleBitmap(hdc, client_w, hdr_h) : NULL;
    if (!mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return;
    }
    HGDIOBJ obmp = SelectObject(mem, bmp);

    RECT bg = {0, 0, client_w, hdr_h};
    HBRUSH br_hdr = CreateSolidBrush(th->bg_header);
    FillRect(mem, &bg, br_hdr);
    DeleteObject(br_hdr);

    RECT div_line = {0, hdr_h - 1, client_w, hdr_h};
    HBRUSH br_div = CreateSolidBrush(th->dark ? th->border_card : RGB(44, 44, 50));
    FillRect(mem, &div_line, br_div);
    DeleteObject(br_div);

    /* Official Keychron M7 8K studio thumbnail on header left */
    int left_x = kc_scale(app, 18);
    if (app->device_img_px && app->device_img_w > 0 && app->device_img_h > 0) {
        int bx = kc_scale(app, 14);
        int by = kc_scale(app, 10);
        int bw = kc_scale(app, 40);
        int bh = kc_scale(app, 62);
        kc_aa2x_t aa_dev;
        if (kc_theme_aa2x_begin(&aa_dev, mem, bw, bh, th->bg_header)) {
            int rad = kc_scale(app, 8) * 2;
            HBRUSH tbr = CreateSolidBrush(RGB(28, 28, 33));
            HPEN tpen = CreatePen(PS_SOLID, 2, RGB(48, 48, 56));
            HGDIOBJ ob = SelectObject(aa_dev.dc, tbr);
            HGDIOBJ op = SelectObject(aa_dev.dc, tpen);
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
            int dx = (buf_w - dw) / 2;
            int dy = (buf_h - dh) / 2;
            kc_theme_blit_rgba(aa_dev.px, buf_w, buf_h,
                               app->device_img_px, app->device_img_w, app->device_img_h,
                               dx, dy, dw, dh);
            kc_theme_aa2x_end(&aa_dev, mem, bx, by);
            left_x = bx + bw + kc_scale(app, 12);
        }
    }

    SetBkMode(mem, TRANSPARENT);
    HFONT old_f = (HFONT)SelectObject(mem, app->font_title);
    SetTextColor(mem, RGB(244, 244, 247));

    const char *mname = kc_model_name_for_pid(app->dev.paired_pid ? app->dev.paired_pid : KC_M7_PID);
    if (!mname) {
        mname = "Keychron M7 8K";
    }
    wchar_t title_w[96];
    kc_gui_utf8_to_wide(mname, title_w, 96);
    SIZE tsz = {0, 0};
    GetTextExtentPoint32W(mem, title_w, (int)wcslen(title_w), &tsz);
    RECT title_rc = {left_x, kc_scale(app, 13), left_x + tsz.cx + kc_scale(app, 6), kc_scale(app, 41)};
    DrawTextW(mem, title_w, -1, &title_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    /* Status + Battery Pills beside Model Name */
    int pill_x = left_x + tsz.cx + kc_scale(app, 14);
    int pill_y = kc_scale(app, 16);
    int pill_h = kc_scale(app, 22);
    if (app->dev.online) {
        const wchar_t *link_w = kc_hid_link_label_w(app->dev.link);
        COLORREF ldot = (app->dev.link == KC_LINK_24G) ? th->success : th->info;
        int lw_px = 0;
        kc_paint_status_pill(app, mem, pill_x, pill_y, pill_h, ldot,
                             link_w[0] ? link_w : L"USB", &lw_px);
        kc_paint_battery_pill(app, mem, pill_x + lw_px + kc_scale(app, 8), pill_y, pill_h,
                              app->dev.snap.base.battery_pct, app->dev.snap.base.charging);
    } else {
        kc_paint_status_pill(app, mem, pill_x, pill_y, pill_h, th->warning, L"Offline", NULL);
    }

    int right_cluster_w = kc_scale(app, 530);
    SelectObject(mem, app->font_ui);
    wchar_t sub_w[192];
    if (app->dev.online) {
        wchar_t mfw[32], dfw[32];
        kc_gui_utf8_to_wide(app->dev.mouse_fw[0] ? app->dev.mouse_fw : "?", mfw, 32);
        kc_gui_utf8_to_wide(app->dev.dongle_fw[0] ? app->dev.dongle_fw : "-", dfw, 32);
        if (app->dev.link == KC_LINK_24G) {
            if (app->dev.proto == KC_PROTO_8K) {
                _snwprintf(sub_w, 192,
                           L"Mouse FW v%ls   \x00B7   Ultra-Link FW v%ls", mfw, dfw);
            } else {
                wchar_t pw[24];
                kc_gui_utf8_to_wide(kc_proto_name(app->dev.proto), pw, 24);
                _snwprintf(sub_w, 192,
                           L"Mouse FW v%ls   \x00B7   Dongle v%ls   \x00B7   %ls", mfw, dfw, pw);
            }
        } else {
            if (app->dev.proto == KC_PROTO_8K) {
                _snwprintf(sub_w, 192, L"Mouse FW v%ls   \x00B7   Wired USB Mode", mfw);
            } else {
                wchar_t pw[24];
                kc_gui_utf8_to_wide(kc_proto_name(app->dev.proto), pw, 24);
                _snwprintf(sub_w, 192, L"Mouse FW v%ls   \x00B7   Wired USB   \x00B7   %ls", mfw, pw);
            }
        }
        if (app->dev.snap.base.sensor.fps20k) {
            size_t slen = wcslen(sub_w);
            if (slen + 14U < 192U) {
                wcsncat(sub_w, L"   \x00B7   20K FPS", 191U - slen);
            }
        }
        SetTextColor(mem, RGB(152, 152, 162));
    } else {
        wcsncpy(sub_w,
                app->dev.last_error[0] ? app->dev.last_error
                                       : L"Connect Keychron M7 8K or Ultra-Link 8K and click Refresh",
                191);
        SetTextColor(mem, RGB(245, 185, 45));
    }
    sub_w[191] = L'\0';
    RECT sub_rc = {left_x, kc_scale(app, 45), client_w - right_cluster_w - kc_scale(app, 12), kc_scale(app, 68)};
    DrawTextW(mem, sub_w, -1, &sub_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    /* Right top label: active onboard profile + local name */
    uint8_t cur_p = (app->dev.snap.base.profile_current < KC_M7_MAX_PROFILES)
        ? app->dev.snap.base.profile_current : 0U;
    wchar_t pname_w[KC_M7_PROFILE_NAME_CAP];
    kc_gui_utf8_to_wide(app->library.profile_names[cur_p], pname_w, KC_M7_PROFILE_NAME_CAP);
    wchar_t plbl_w[96];
    if (pname_w[0] != L'\0') {
        _snwprintf(plbl_w, 96, L"ONBOARD PROFILE  \x00B7  %ls", pname_w);
    } else {
        _snwprintf(plbl_w, 96, L"ONBOARD PROFILE");
    }
    plbl_w[95] = L'\0';
    SelectObject(mem, app->font_small);
    SetTextColor(mem, RGB(152, 152, 162));
    RECT plbl_rc = {client_w - right_cluster_w, kc_scale(app, 11), client_w - kc_scale(app, 18), kc_scale(app, 29)};
    DrawTextW(mem, plbl_w, -1, &plbl_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(mem, old_f);

    BitBlt(hdc, 0, 0, client_w, hdr_h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, obmp);
    DeleteObject(bmp);
    DeleteDC(mem);

    /* ---- Segmented Navigation Bar Background Strip ---- */
    RECT nav_rc = {0, hdr_h, client_w, hdr_h + nav_h};
    FillRect(hdc, &nav_rc, th->br_nav);
    HPEN npen = CreatePen(PS_SOLID, 1, th->border_card);
    HGDIOBJ op = SelectObject(hdc, npen);
    MoveToEx(hdc, 0, hdr_h + nav_h - 1, NULL);
    LineTo(hdc, client_w, hdr_h + nav_h - 1);
    SelectObject(hdc, op);
    DeleteObject(npen);

    /* ---- Bottom Custom Status Bar (Double-buffered) ---- */
    HDC sb_dc = CreateCompatibleDC(hdc);
    HBITMAP sb_bmp = (sb_h > 0 && client_w > 0) ? CreateCompatibleBitmap(hdc, client_w, sb_h) : NULL;
    if (!sb_dc || !sb_bmp) {
        if (sb_bmp) DeleteObject(sb_bmp);
        if (sb_dc) DeleteDC(sb_dc);
        return;
    }
    HGDIOBJ sb_ob = SelectObject(sb_dc, sb_bmp);
    RECT sb_rc = {0, 0, client_w, sb_h};
    FillRect(sb_dc, &sb_rc, th->br_status);

    HPEN spen = CreatePen(PS_SOLID, 1, th->status_border);
    op = SelectObject(sb_dc, spen);
    MoveToEx(sb_dc, 0, 0, NULL);
    LineTo(sb_dc, client_w, 0);
    SelectObject(sb_dc, op);
    DeleteObject(spen);

    int sdot_d = kc_scale(app, 7);
    int sdot_x = kc_scale(app, 16);
    int sdot_y = (sb_h - sdot_d) / 2 + 1;
    bool is_busy = false;
    EnterCriticalSection(&app->q_lock);
    is_busy = app->busy;
    LeaveCriticalSection(&app->q_lock);
    COLORREF sdot_c = is_busy ? th->accent : (app->dev.online ? th->success : th->warning);
    kc_aa2x_t aa_sd;
    int sdot_pad = kc_scale(app, 3);
    int sdot_box = sdot_d + sdot_pad * 2;
    if (kc_theme_aa2x_begin(&aa_sd, sb_dc, sdot_box, sdot_box, th->status_bg)) {
        COLORREF glow = kc_theme_blend(sdot_c, th->status_bg, 30);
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
                client_w - kc_scale(app, 16), sb_h};
    DrawTextW(sb_dc, ver_tag, -1, &vrc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SetTextColor(sb_dc, th->text_secondary);
    RECT st_rc = {sdot_x + sdot_d + kc_scale(app, 8), 1, vrc.left - kc_scale(app, 14), sb_h};
    DrawTextW(sb_dc, app->status_text[0] ? app->status_text : L"Ready.", -1, &st_rc,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(sb_dc, sof);

    BitBlt(hdc, 0, client_h - sb_h, client_w, sb_h, sb_dc, 0, 0, SRCCOPY);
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

    int hdr_h = kc_scale(app, 84);
    int nav_h = kc_scale(app, 42);
    int sb_h = kc_scale(app, 28);
    int btn_h = kc_scale(app, 30);
    int gap = kc_scale(app, 6);

    /* Right-aligned action cluster + theme toggle in header */
    int ax = w - kc_scale(app, 16);
    int ay = kc_scale(app, 34);
    int t_w = btn_h;
    ax -= t_w;
    MoveWindow(app->btn_theme, ax, ay, t_w, btn_h, TRUE);

    ax -= kc_scale(app, 8);
    int exp_w = kc_scale(app, 66);
    int imp_w = kc_scale(app, 66);
    int ref_w = kc_scale(app, 72);
    ax -= exp_w;
    MoveWindow(app->btn_export, ax, ay, exp_w, btn_h, TRUE);
    ax -= (imp_w + gap);
    MoveWindow(app->btn_import, ax, ay, imp_w, btn_h, TRUE);
    ax -= (ref_w + gap);
    MoveWindow(app->btn_refresh, ax, ay, ref_w, btn_h, TRUE);

    /* Profile 1..5 pills + Rename button */
    int ren_w = kc_scale(app, 66);
    int rx_ren = ax - kc_scale(app, 12) - ren_w;
    MoveWindow(app->btn_rename, rx_ren, ay, ren_w, btn_h, TRUE);

    int pbtn_w = kc_scale(app, 32);
    int pgap = kc_scale(app, 4);
    int px = rx_ren - kc_scale(app, 6) - (5 * pbtn_w + 4 * pgap);
    for (int i = 0; i < (int)KC_M7_MAX_PROFILES; ++i) {
        MoveWindow(app->prof_btns[i], px + i * (pbtn_w + pgap), ay, pbtn_w, btn_h, TRUE);
    }

    /* Segmented Navigation Bar Buttons */
    static const int k_nav_widths[KC_GUI_TAB_COUNT] = {122, 162, 86, 86, 90, 108, 120, 82};
    int nav_gap = kc_scale(app, 4);
    int nav_total = 0;
    for (int i = 0; i < KC_GUI_TAB_COUNT; ++i) {
        nav_total += kc_scale(app, k_nav_widths[i]);
    }
    int avail_nav = w - kc_scale(app, 28) - nav_gap * (KC_GUI_TAB_COUNT - 1);
    if (avail_nav < 100) avail_nav = 100;
    int nx = kc_scale(app, 14);
    int ny = hdr_h + 1;
    int nh = nav_h - 1;
    for (int i = 0; i < KC_GUI_TAB_COUNT; ++i) {
        int nw = kc_scale(app, k_nav_widths[i]);
        if (nav_total > avail_nav && nav_total > 0) {
            nw = (nw * avail_nav) / nav_total;
        }
        MoveWindow(app->nav_tabs[i], nx, ny, nw, nh, TRUE);
        nx += nw + nav_gap;
    }

    int page_y = hdr_h + nav_h;
    int page_h = h - page_y - sb_h;
    if (page_h < 120) page_h = 120;

    for (int i = 0; i < KC_GUI_TAB_COUNT; ++i) {
        if (app->tab_pages[i]) {
            MoveWindow(app->tab_pages[i], 0, page_y, w, page_h, FALSE);
        }
    }
    RECT page_rc = {0, 0, w, page_h};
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
        kc_gui_cross_sync(app);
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
    if (tab_idx == 4) {
        kc_gui_aim_sync(app);
    } else if (tab_idx == 5) {
        kc_gui_assist_sync(app);
    } else if (tab_idx == 6) {
        kc_gui_cross_sync(app);
    } else if (tab_idx == 7) {
        kc_gui_tools_sync(app);
    }
    if (app->tab_pages[tab_idx]) {
        InvalidateRect(app->tab_pages[tab_idx], NULL, TRUE);
    }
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
            ULARGE_INTEGER uli;
            uli.LowPart = ft.dwLowDateTime;
            uli.HighPart = ft.dwHighDateTime;
            if (uli.QuadPart >= 116444736000000000ULL) {
                kc_batt_sample_t smp;
                memset(&smp, 0, sizeof(smp));
                smp.unix_sec = (uint64_t)((uli.QuadPart - 116444736000000000ULL) / 10000000ULL);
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
                            int ncards = app->page_card_count[page_idx];
                            for (int i = 0; i < ncards; ++i) {
                                kc_theme_draw_card(mem, app, &app->page_cards[page_idx][i]);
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
                              cid == IDC_PERF_FACTORY_DESC || cid == IDC_AST_TRAY_LBL);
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
                                                    : (hover ? RGB(108, 108, 120)
                                                             : (enabled ? RGB(66, 66, 76) : RGB(46, 46, 52))));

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
                SetTextColor(mem, enabled ? RGB(255, 255, 255) : RGB(108, 108, 118));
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
                RECT hr = {0, 0, 4096, kc_scale(app, 84)};
                InvalidateRect(hwnd, &hr, FALSE);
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

        case WM_SIZE:
            kc_gui_layout(app);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;

        case WM_GETMINMAXINFO: {
            MINMAXINFO *mmi = (MINMAXINFO *)lparam;
            mmi->ptMinTrackSize.x = kc_scale(app, 1020);
            mmi->ptMinTrackSize.y = kc_scale(app, 760);
            return 0;
        }

        case WM_SETTINGCHANGE:
            if (!app->theme.manual_override && lparam &&
                wcscmp((const wchar_t *)lparam, L"ImmersiveColorSet") == 0) {
                bool sys_dark = kc_theme_system_is_dark();
                if (sys_dark != app->theme.dark) {
                    kc_theme_init(&app->theme, sys_dark);
                    kc_theme_refresh_tree(app);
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
            RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
            return 0;
        }

        case WM_DESTROY: {
            KillTimer(hwnd, 11U);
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
        bool attached = false;
        if (!h_out || h_out == INVALID_HANDLE_VALUE) {
            attached = AttachConsole(ATTACH_PARENT_PROCESS) != FALSE;
            if (attached) {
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

    g_gui.hwnd = CreateWindowExW(
        0, KC_GUI_WND_CLASS,
        L"Keychron Mouse Suite - M7 8K Configurator  v" L"" KC_APP_VERSION,
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT,
        kc_scale(&g_gui, 1080), kc_scale(&g_gui, 760),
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
        SetWindowPos(g_gui.hwnd, NULL, 0, 0,
                     kc_scale(&g_gui, 1080), kc_scale(&g_gui, 760),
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
        L"Performance && Power",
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

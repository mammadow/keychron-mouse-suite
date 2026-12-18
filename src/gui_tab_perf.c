#include "gui_state.h"

#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HWND kc_mk_ctrl(HWND parent,
                       HINSTANCE hi,
                       HFONT fnt,
                       const wchar_t *cls,
                       const wchar_t *txt,
                       DWORD style,
                       DWORD ex_style,
                       int id) {
    HWND h = CreateWindowExW(ex_style, cls, txt, WS_CHILD | WS_VISIBLE | style,
                             0, 0, 10, 10, parent, (HMENU)(UINT_PTR)id, hi, NULL);
    if (h && fnt) {
        SendMessageW(h, WM_SETFONT, (WPARAM)fnt, TRUE);
    }
    return h;
}

/* Helpers for Tab 1 (DPI & Polling) and Tab 2 (Performance & Power) control lookup */
static HWND kc_t1(const kc_gui_app_t *app, int id) {
    return GetDlgItem(app->tab_pages[0], id);
}
static HWND kc_t2(const kc_gui_app_t *app, int id) {
    return GetDlgItem(app->tab_pages[1], id);
}

static uint16_t kc_read_u16_edit(HWND h, uint16_t fallback, uint16_t lo, uint16_t hi) {
    wchar_t buf[32] = L"";
    GetWindowTextW(h, buf, 31);
    wchar_t *end = NULL;
    long v = wcstol(buf, &end, 10);
    if (!end || end == buf) {
        return fallback;
    }
    if (v < (long)lo) v = (long)lo;
    if (v > (long)hi) v = (long)hi;
    return (uint16_t)v;
}

static uint16_t kc_dpi_round_step(uint16_t val, uint16_t step, uint16_t lo, uint16_t hi) {
    if (step == 0U) step = 50U;
    if (val < lo) val = lo;
    if (val > hi) val = hi;
    uint16_t rem = (uint16_t)((val - lo) % step);
    if (rem * 2U >= step) {
        val = (uint16_t)(val + (step - rem));
    } else {
        val = (uint16_t)(val - rem);
    }
    if (val < lo) val = lo;
    if (val > hi) val = hi;
    return val;
}

static COLORREF kc_perf_rgb24(uint32_t rgb) {
    return RGB((rgb >> 16) & 0xFFU, (rgb >> 8) & 0xFFU, rgb & 0xFFU);
}

static void kc_perf_draw_led_capsule(const kc_gui_app_t *app,
                                     HDC hdc,
                                     int cx,
                                     int cy,
                                     const kc_m7_led_info_t *led,
                                     const wchar_t *label_w,
                                     COLORREF outer_bg,
                                     COLORREF text_col) {
    if (!app || !hdc || !led || led->count == 0U) {
        return;
    }
    const kc_gui_theme_t *th = &app->theme;
    int n = (led->count <= KC_M7_MAX_LED_DOTS) ? (int)led->count : (int)KC_M7_MAX_LED_DOTS;
    int dot_d = kc_scale(app, 7);
    if (dot_d < 5) dot_d = 5;
    int dot_gap = kc_scale(app, 4);
    int cap_pad = kc_scale(app, 5);
    int cap_h = kc_scale(app, 13);
    int cap_w = 2 * cap_pad + n * dot_d + (n - 1) * dot_gap;
    int gap_lbl = (label_w && label_w[0] != L'\0') ? kc_scale(app, 5) : 0;

    HFONT old_f = (HFONT)SelectObject(hdc, app->font_small);
    SIZE tsz = {0, 0};
    if (label_w && label_w[0] != L'\0') {
        GetTextExtentPoint32W(hdc, label_w, (int)wcslen(label_w), &tsz);
    }
    int total_w = cap_w + gap_lbl + tsz.cx;
    int cap_x = cx - total_w / 2;
    int cap_y = cy - cap_h / 2;

    COLORREF cap_bg = RGB(12, 16, 24);
    COLORREF cap_bd = th->dark ? RGB(54, 62, 80) : RGB(148, 158, 176);
    kc_aa2x_t aa_cap;
    if (kc_theme_aa2x_begin(&aa_cap, hdc, cap_w, cap_h, outer_bg)) {
        HBRUSH cbr = CreateSolidBrush(cap_bg);
        HPEN cpen = CreatePen(PS_SOLID, 2, cap_bd);
        HGDIOBJ ob = SelectObject(aa_cap.dc, cbr);
        HGDIOBJ op = SelectObject(aa_cap.dc, cpen);
        RoundRect(aa_cap.dc, 1, 1, cap_w * 2 - 1, cap_h * 2 - 1, cap_h * 2, cap_h * 2);
        SelectObject(aa_cap.dc, ob);
        SelectObject(aa_cap.dc, op);
        DeleteObject(cbr);
        DeleteObject(cpen);

        for (int k = 0; k < n; ++k) {
            COLORREF lcol = kc_perf_rgb24(led->rgb[k]);
            int dx = (cap_pad + k * (dot_d + dot_gap)) * 2;
            int dy = (cap_h - dot_d);
            COLORREF halo = kc_theme_blend(lcol, cap_bg, 38);
            HBRUSH hbr = CreateSolidBrush(halo);
            HPEN hpen = CreatePen(PS_SOLID, 1, halo);
            ob = SelectObject(aa_cap.dc, hbr);
            op = SelectObject(aa_cap.dc, hpen);
            Ellipse(aa_cap.dc, dx - 3, dy - 3, dx + dot_d * 2 + 3, dy + dot_d * 2 + 3);
            SelectObject(aa_cap.dc, ob);
            SelectObject(aa_cap.dc, op);
            DeleteObject(hbr);
            DeleteObject(hpen);

            COLORREF rim = kc_theme_blend(lcol, RGB(255, 255, 255), 18);
            HBRUSH dbr = CreateSolidBrush(lcol);
            HPEN dpen = CreatePen(PS_SOLID, 1, rim);
            ob = SelectObject(aa_cap.dc, dbr);
            op = SelectObject(aa_cap.dc, dpen);
            Ellipse(aa_cap.dc, dx, dy, dx + dot_d * 2, dy + dot_d * 2);
            SelectObject(aa_cap.dc, ob);
            SelectObject(aa_cap.dc, op);
            DeleteObject(dbr);
            DeleteObject(dpen);
        }
        kc_theme_aa2x_end(&aa_cap, hdc, cap_x, cap_y);
    } else {
        HBRUSH cbr = CreateSolidBrush(cap_bg);
        HPEN cpen = CreatePen(PS_SOLID, 1, cap_bd);
        HGDIOBJ ob = SelectObject(hdc, cbr);
        HGDIOBJ op = SelectObject(hdc, cpen);
        RoundRect(hdc, cap_x, cap_y, cap_x + cap_w, cap_y + cap_h, cap_h, cap_h);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(cbr);
        DeleteObject(cpen);
        for (int k = 0; k < n; ++k) {
            COLORREF lcol = kc_perf_rgb24(led->rgb[k]);
            int dx = cap_x + cap_pad + k * (dot_d + dot_gap);
            int dy = cy - dot_d / 2;
            HBRUSH dbr = CreateSolidBrush(lcol);
            HPEN dpen = CreatePen(PS_SOLID, 1, lcol);
            ob = SelectObject(hdc, dbr);
            op = SelectObject(hdc, dpen);
            Ellipse(hdc, dx, dy, dx + dot_d, dy + dot_d);
            SelectObject(hdc, ob);
            SelectObject(hdc, op);
            DeleteObject(dbr);
            DeleteObject(dpen);
        }
    }

    if (label_w && label_w[0] != L'\0') {
        RECT trc = {cap_x + cap_w + gap_lbl, cy - kc_scale(app, 8), cap_x + total_w + 2, cy + kc_scale(app, 8)};
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, text_col);
        DrawTextW(hdc, label_w, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(hdc, old_f);
}

static void kc_t1_update_card_subtitles(kc_gui_app_t *app) {
    if (!app) {
        return;
    }
    bool on = app->dev.online;
    uint16_t max_d = (on && app->dpi_draft.max_dpi >= 400U) ? app->dpi_draft.max_dpi : 30000U;
    uint16_t stp = (on && app->dpi_draft.step_dpi > 0U) ? app->dpi_draft.step_dpi : 50U;
    if (on) {
        uint8_t ds = (app->selected_dpi_stage < KC_M7_MAX_DPI_STAGES) ? app->selected_dpi_stage : 0U;
        kc_m7_led_info_t dled;
        kc_m7_dpi_stage_led(ds, &dled);
        wchar_t dw[40] = L"";
        kc_gui_utf8_to_wide(dled.name, dw, 40U);
        _snwprintf(app->page_cards[0][0].subtitle, 64, L"50 \x2013 %u DPI  \x00B7  LED: %ls",
                   (unsigned)max_d, dw);
    } else {
        _snwprintf(app->page_cards[0][0].subtitle, 64, L"50 \x2013 %u DPI  \x00B7  Step %u",
                   (unsigned)max_d, (unsigned)stp);
    }
    app->page_cards[0][0].subtitle[63] = L'\0';

    if (on) {
        uint8_t ps = (app->selected_poll_stage < KC_M7_MAX_POLL_STAGES) ? app->selected_poll_stage : 0U;
        uint8_t pcode = app->dev.features.report_rate_separate_support
            ? (app->poll_wireless_tab ? app->poll_draft.wireless_codes[ps] : app->poll_draft.wired_codes[ps])
            : app->poll_draft.stage_codes[ps];
        kc_m7_led_info_t pled;
        kc_m7_polling_led_for_hz(kc_m7_polling_hz_for_code(pcode), &pled);
        wchar_t pw[48] = L"";
        kc_gui_utf8_to_wide(pled.name, pw, 48U);
        const wchar_t *base_s = app->dev.features.report_rate_separate_support
            ? L"Wired & 2.4G"
            : L"Up to 8000 Hz";
        _snwprintf(app->page_cards[0][1].subtitle, 64,
                   app->sensor_draft.fps20k
                       ? L"%ls  \x00B7  LED: %ls  \x00B7  20K FPS"
                       : L"%ls  \x00B7  LED: %ls",
                   base_s, pw);
    } else {
        wcsncpy(app->page_cards[0][1].subtitle, L"Up to 8000 Hz", 63);
    }
    app->page_cards[0][1].subtitle[63] = L'\0';
}

static void kc_t1_invalidate_card_headers(const kc_gui_app_t *app) {
    if (!app || !app->tab_pages[0]) {
        return;
    }
    int hdr_h = kc_scale(app, 42);
    for (int i = 0; i < 2; ++i) {
        RECT r = app->page_cards[0][i].rc;
        if (r.right > r.left && r.bottom > r.top) {
            r.bottom = r.top + hdr_h;
            InvalidateRect(app->tab_pages[0], &r, FALSE);
        }
    }
}

static void kc_t1_refresh_hz_combo(kc_gui_app_t *app) {
    HWND cb = kc_t1(app, IDC_POLL_HZ_CB);
    if (!cb) return;
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);

    static const uint32_t k_rates[7] = {125U, 250U, 500U, 1000U, 2000U, 4000U, 8000U};
    static const uint8_t k_codes[7] = {0U, 6U, 1U, 2U, 3U, 4U, 5U};
    for (int i = 0; i < 7; ++i) {
        if (k_rates[i] == 250U && !app->dev.features.report_rate_7level_support) {
            continue;
        }
        wchar_t lbl[24];
        _snwprintf(lbl, 24, L"%u Hz", (unsigned)k_rates[i]);
        int row = (int)SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)lbl);
        if (row >= 0) {
            SendMessageW(cb, CB_SETITEMDATA, (WPARAM)row, (LPARAM)k_codes[i]);
        }
    }
}

bool kc_gui_perf_create_pages(kc_gui_app_t *app) {
    HWND p0 = app->tab_pages[0];
    HWND p1 = app->tab_pages[1];
    HINSTANCE hi = app->hinst;
    HFONT fui = app->font_ui;
    HFONT fb = app->font_bold;

    /* ---- Tab 1: DPI & Polling ---- */
    kc_mk_ctrl(p0, hi, fui, L"STATIC", L"Active stages:", 0, 0, 901);
    HWND cb_dc = kc_mk_ctrl(p0, hi, fui, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, IDC_DPI_COUNT);
    kc_theme_attach_combo(cb_dc, app);
    for (int i = 1; i <= (int)KC_M7_MAX_DPI_STAGES; ++i) {
        wchar_t s[8];
        _snwprintf(s, 8, L"%d", i);
        SendMessageW(cb_dc, CB_ADDSTRING, 0, (LPARAM)s);
    }
    kc_mk_ctrl(p0, hi, fui, L"STATIC", L"Quick DPI:", 0, 0, 903);
    static const wchar_t *k_presets[4] = {L"400", L"800", L"1600", L"3200"};
    for (int i = 0; i < 4; ++i) {
        HWND pb = kc_mk_ctrl(p0, hi, fui, L"BUTTON", k_presets[i], BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DPI_PRESET_0 + i);
        kc_theme_attach_button(pb, app, KC_BTN_SUBTLE);
    }

    for (int i = 0; i < (int)KC_M7_MAX_DPI_STAGES; ++i) {
        HWND dp = kc_mk_ctrl(p0, hi, fb, L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DPI_STAGE_0 + i);
        kc_theme_attach_hover(dp);
    }

    kc_mk_ctrl(p0, hi, fui, L"STATIC", L"Selected Stage DPI:", 0, 0, 902);
    HWND sl_dpi = kc_mk_ctrl(p0, hi, fui, TRACKBAR_CLASSW, L"", TBS_NOTICKS | WS_TABSTOP, 0, IDC_DPI_SLIDER);
    SendMessageW(sl_dpi, TBM_SETRANGE, TRUE, MAKELPARAM(0, KC_M7_DPI_SLIDER_MAX));
    kc_theme_attach_slider(sl_dpi, app);
    kc_theme_set_slider_dpi_scale(sl_dpi, 50U, 30000U);
    HWND ed_dpi = kc_mk_ctrl(p0, hi, fb, L"EDIT", L"1600", ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 0, IDC_DPI_EDIT);
    SendMessageW(ed_dpi, EM_SETLIMITTEXT, 5, 0);
    kc_theme_attach_edit(ed_dpi, app);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"-50", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DPI_SUB),
                           app, KC_BTN_SUBTLE);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"+50", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DPI_ADD),
                           app, KC_BTN_SUBTLE);

    HWND chk_xy = kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Independent Y-Axis DPI", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_DPI_XY_CHK);
    kc_theme_attach_toggle(chk_xy, app);
    HWND sl_dy = kc_mk_ctrl(p0, hi, fui, TRACKBAR_CLASSW, L"", TBS_NOTICKS | WS_TABSTOP, 0, IDC_DPI_Y_SLIDER);
    SendMessageW(sl_dy, TBM_SETRANGE, TRUE, MAKELPARAM(0, KC_M7_DPI_SLIDER_MAX));
    kc_theme_attach_slider(sl_dy, app);
    HWND ed_dy = kc_mk_ctrl(p0, hi, fui, L"EDIT", L"1600", ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 0, IDC_DPI_Y_EDIT);
    SendMessageW(ed_dy, EM_SETLIMITTEXT, 5, 0);
    kc_theme_attach_edit(ed_dy, app);

    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fb, L"BUTTON", L"Apply DPI to Mouse", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DPI_APPLY),
                           app, KC_BTN_PRIMARY);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Reset DPI Defaults", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DPI_RESET),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Game Presets...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DPI_PRESETS),
                           app, KC_BTN_SECONDARY);

    /* Polling Rate Controls */
    kc_mk_ctrl(p0, hi, fui, L"STATIC", L"Rate stages:", 0, 0, 911);
    HWND cb_pc = kc_mk_ctrl(p0, hi, fui, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, IDC_POLL_COUNT);
    kc_theme_attach_combo(cb_pc, app);
    for (int i = 1; i <= (int)KC_M7_MAX_POLL_STAGES; ++i) {
        wchar_t s[8];
        _snwprintf(s, 8, L"%d", i);
        SendMessageW(cb_pc, CB_ADDSTRING, 0, (LPARAM)s);
    }
    HWND r_usb = kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Wired USB", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 0, IDC_POLL_TAB_USB);
    HWND r_wl = kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Wireless 2.4G", BS_AUTORADIOBUTTON | WS_TABSTOP, 0, IDC_POLL_TAB_WL);
    kc_theme_attach_toggle(r_usb, app);
    kc_theme_attach_toggle(r_wl, app);

    for (int i = 0; i < (int)KC_M7_MAX_POLL_STAGES; ++i) {
        HWND pp = kc_mk_ctrl(p0, hi, fb, L"BUTTON", L"", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_POLL_STAGE_0 + i);
        kc_theme_attach_hover(pp);
    }
    kc_mk_ctrl(p0, hi, fui, L"STATIC", L"Stage Frequency:", 0, 0, 912);
    HWND cb_hz = kc_mk_ctrl(p0, hi, fui, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, IDC_POLL_HZ_CB);
    kc_theme_attach_combo(cb_hz, app);
    kc_t1_refresh_hz_combo(app);

    HWND chk_20k = kc_mk_ctrl(p0, hi, fb, L"BUTTON", L"PAW3950 20K FPS Scan Mode (20,000 FPS sensor scan; uses more battery)",
                              BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_POLL_20K_CHK);
    kc_theme_attach_toggle(chk_20k, app);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fb, L"BUTTON", L"Apply Polling Rate", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_POLL_APPLY),
                           app, KC_BTN_PRIMARY);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Reset Polling Defaults", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_POLL_RESET),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Live Hz && Click Tester...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_POLL_TEST),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Dynamic DPI Curve...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DPI_DYNCURVE),
                           app, KC_BTN_SECONDARY);

    /* ---- Tab 2: Performance & Power ---- */
    kc_mk_ctrl(p1, hi, fui, L"STATIC", L"Lift-Off Distance (LOD):", 0, 0, 921);
    HWND l07 = kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"0.7 mm (Low)", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 0, IDC_LOD_07);
    HWND l10 = kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"1.0 mm (Medium)", BS_AUTORADIOBUTTON | WS_TABSTOP, 0, IDC_LOD_10);
    HWND l20 = kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"2.0 mm (High)", BS_AUTORADIOBUTTON | WS_TABSTOP, 0, IDC_LOD_20);
    kc_theme_attach_toggle(l07, app);
    kc_theme_attach_toggle(l10, app);
    kc_theme_attach_toggle(l20, app);

    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Motion Sync (exact SPI polling sync)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_MOTION), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Angle Snapping (straight-line smoothing)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_ANGLE), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Ripple Control (jitter reduction >1800 DPI)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_RIPPLE), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Reverse Scroll Wheel Direction", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_SCROLLREV), app);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fb, L"BUTTON", L"Apply Sensor Settings", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SENSOR_APPLY),
                           app, KC_BTN_PRIMARY);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Lock Left Click (safety guard in Buttons tab)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_LEFTLOCK), app);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Windows Mouse Settings...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_WIN_MOUSE_BTN),
                           app, KC_BTN_SECONDARY);
    kc_mk_ctrl(p1, hi, fui, L"STATIC", L"Sensor Angle (-90\u00B0..+90\u00B0):", 0, 0, IDC_ANGLE_LBL);
    HWND ed_ang = kc_mk_ctrl(p1, hi, fui, L"EDIT", L"0", ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_ANGLE_EDIT);
    SendMessageW(ed_ang, EM_SETLIMITTEXT, 4, 0);
    kc_theme_attach_edit(ed_ang, app);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Apply Angle", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_ANGLE_APPLY),
                           app, KC_BTN_SUBTLE);

    /* Debounce Controls */
    kc_mk_ctrl(p1, hi, fui, L"STATIC", L"Global Debounce (ms):", 0, 0, 931);
    HWND sl_deb = kc_mk_ctrl(p1, hi, fui, TRACKBAR_CLASSW, L"", TBS_NOTICKS | WS_TABSTOP, 0, IDC_DEB_SLIDER);
    SendMessageW(sl_deb, TBM_SETRANGE, TRUE, MAKELPARAM(0, 20));
    kc_theme_attach_slider(sl_deb, app);
    HWND ed_deb = kc_mk_ctrl(p1, hi, fb, L"EDIT", L"0", ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_DEB_EDIT);
    kc_theme_attach_edit(ed_deb, app);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fb, L"BUTTON", L"Apply Debounce", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DEB_APPLY),
                           app, KC_BTN_PRIMARY);

    kc_mk_ctrl(p1, hi, fui, L"STATIC", L"Per-Button Debounce (ms):", 0, 0, 937);
    static const wchar_t *k_deb_names[5] = {L"Left", L"Middle", L"Right", L"Back", L"Fwd"};
    for (int i = 0; i < 5; ++i) {
        kc_mk_ctrl(p1, hi, fui, L"STATIC", k_deb_names[i], 0, 0, 932 + i);
        HWND ek = kc_mk_ctrl(p1, hi, fui, L"EDIT", L"0", ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_DEB_KEY_0 + i);
        kc_theme_attach_edit(ek, app);
    }
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Apply Per-Key Debounce", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DEB_KEY_APPLY),
                           app, KC_BTN_SECONDARY);

    /* Scroll Enhance, Scroll Guard & RF/Battery Extras */
    kc_mk_ctrl(p1, hi, fui, L"STATIC", L"Scroll Boost, Scroll Guard & RF Extras:", SS_NOPREFIX, 0, IDC_SCR_GUARD_LBL);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Enh. Scroll", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_SCR_ENH_CHK), app);
    HWND cb_spd = kc_mk_ctrl(p1, hi, fui, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, IDC_SCR_SPD_CB);
    kc_theme_attach_combo(cb_spd, app);
    static const wchar_t *k_spd_lbls[9] = {L"1.0x", L"1.5x", L"2.0x", L"2.5x", L"3.0x", L"3.5x", L"4.0x", L"4.5x", L"5.0x"};
    for (int i = 0; i < 9; ++i) {
        SendMessageW(cb_spd, CB_ADDSTRING, 0, (LPARAM)k_spd_lbls[i]);
    }
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Shift+Wheel=H", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_SCR_SHIFT_H), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"SW Guard", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_SCR_SW_GUARD), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"HW Guard", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_SCR_HW_GUARD), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"RF Enhance", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_SCR_WL_ENH), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Batt LED", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_SCR_BATT_LED), app);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Apply Extras", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SCR_APPLY),
                           app, KC_BTN_SECONDARY);

    /* Sleep, Wireless Pairing & Reset */
    kc_mk_ctrl(p1, hi, fui, L"STATIC", L"Sleep Timer (1 - 240 min):", 0, 0, 941);
    HWND sl_slp = kc_mk_ctrl(p1, hi, fui, TRACKBAR_CLASSW, L"", TBS_NOTICKS | WS_TABSTOP, 0, IDC_SLEEP_SLIDER);
    SendMessageW(sl_slp, TBM_SETRANGE, TRUE, MAKELPARAM(1, 240));
    kc_theme_attach_slider(sl_slp, app);
    HWND ed_slp = kc_mk_ctrl(p1, hi, fb, L"EDIT", L"10", ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_SLEEP_EDIT);
    kc_theme_attach_edit(ed_slp, app);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fb, L"BUTTON", L"Apply Sleep", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SLEEP_APPLY),
                           app, KC_BTN_PRIMARY);

    kc_mk_ctrl(p1, hi, fui, L"STATIC", L"Pair Key Combo (1-3 keys, hold 3s):", 0, 0, 942);
    static const wchar_t *k_pair_names[5] = {L"Left", L"Middle", L"Right", L"Forward", L"Backward"};
    for (int i = 0; i < 5; ++i) {
        kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", k_pair_names[i], BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_PAIR_CHK_0 + i), app);
    }
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Apply Pair Keys", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_PAIR_APPLY),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fb, L"BUTTON", L"Factory Reset Mouse...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_FACTORY_RESET),
                           app, KC_BTN_DANGER);
    kc_mk_ctrl(p1, hi, app->font_small, L"STATIC",
               L"Restores all 5 onboard profiles, DPI stages, button bindings, and macros.",
               0, 0, IDC_PERF_FACTORY_DESC);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fb, L"BUTTON", L"Battery History...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_BATT_HIST_BTN),
                           app, KC_BTN_SECONDARY);

    return true;
}

void kc_gui_perf_layout(kc_gui_app_t *app, const RECT *rc) {
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    int m = kc_scale(app, 14);
    int cgap = kc_scale(app, 12);
    int inner_w = w - 2 * m;
    if (inner_w < 300) inner_w = 300;
    int avail_h = h - 2 * m - cgap;
    if (avail_h < 360) avail_h = 360;

    bool xy_sup = app->dev.features.dpi_separate_support;

    /* ---- Tab 1 Cards & Layout ---- */
    int g1_y = m;
    int g1_min = xy_sup ? kc_scale(app, 294) : kc_scale(app, 252);
    int g2_min = kc_scale(app, 240);
    int g1_h = (avail_h * 54) / 100;
    if (g1_h < g1_min) g1_h = g1_min;
    int g2_h = avail_h - g1_h;
    if (g2_h < g2_min) {
        g2_h = g2_min;
        g1_h = avail_h - g2_h;
        if (g1_h < g1_min) g1_h = g1_min;
    }
    int g2_y = g1_y + g1_h + cgap;

    app->page_card_count[0] = 2;
    app->page_cards[0][0].rc = (RECT){m, g1_y, m + inner_w, g1_y + g1_h};
    wcsncpy(app->page_cards[0][0].title, L"DPI Stages", 95);
    app->page_cards[0][0].title[95] = L'\0';
    app->page_cards[0][1].rc = (RECT){m, g2_y, m + inner_w, g2_y + g2_h};
    wcsncpy(app->page_cards[0][1].title, L"Polling Rate & High-Speed Sensor", 95);
    app->page_cards[0][1].title[95] = L'\0';
    kc_t1_update_card_subtitles(app);

    int x = m + kc_scale(app, 18);
    int cw_in = inner_w - kc_scale(app, 36);
    int y0 = g1_y + kc_scale(app, 50);
    MoveWindow(kc_t1(app, 901), x, y0 + kc_scale(app, 4), kc_scale(app, 96), kc_scale(app, 20), TRUE);
    MoveWindow(kc_t1(app, IDC_DPI_COUNT), x + kc_scale(app, 100), y0, kc_scale(app, 64), kc_scale(app, 160), TRUE);

    int pre_w = kc_scale(app, 52);
    int pre_gap = kc_scale(app, 6);
    int pre_start = x + cw_in - (4 * pre_w + 3 * pre_gap);
    MoveWindow(kc_t1(app, 903), pre_start - kc_scale(app, 78), y0 + kc_scale(app, 4), kc_scale(app, 72), kc_scale(app, 20), TRUE);
    for (int i = 0; i < 4; ++i) {
        MoveWindow(kc_t1(app, IDC_DPI_PRESET_0 + i), pre_start + i * (pre_w + pre_gap), y0, pre_w, kc_scale(app, 26), TRUE);
    }

    int py = y0 + kc_scale(app, 36);
    int gap = kc_scale(app, 10);
    int pill_w = (cw_in - 4 * gap) / 5;
    int pill_h = kc_scale(app, 66);
    for (int i = 0; i < (int)KC_M7_MAX_DPI_STAGES; ++i) {
        MoveWindow(kc_t1(app, IDC_DPI_STAGE_0 + i), x + i * (pill_w + gap), py, pill_w, pill_h, TRUE);
    }

    int sy = py + pill_h + kc_scale(app, 12);
    MoveWindow(kc_t1(app, 902), x, sy + kc_scale(app, 4), kc_scale(app, 134), kc_scale(app, 20), TRUE);
    int ed_w = kc_scale(app, 74);
    int step_w = kc_scale(app, 46);
    int sl_w = cw_in - kc_scale(app, 140) - ed_w - 2 * step_w - kc_scale(app, 26);
    if (sl_w < 120) sl_w = 120;
    MoveWindow(kc_t1(app, IDC_DPI_SLIDER), x + kc_scale(app, 138), sy, sl_w, kc_scale(app, 42), TRUE);
    int ex = x + kc_scale(app, 138) + sl_w + kc_scale(app, 10);
    MoveWindow(kc_t1(app, IDC_DPI_EDIT), ex, sy + kc_scale(app, 1), ed_w, kc_scale(app, 26), TRUE);
    MoveWindow(kc_t1(app, IDC_DPI_SUB), ex + ed_w + kc_scale(app, 6), sy + kc_scale(app, 1), step_w, kc_scale(app, 26), TRUE);
    MoveWindow(kc_t1(app, IDC_DPI_ADD), ex + ed_w + step_w + kc_scale(app, 10), sy + kc_scale(app, 1), step_w, kc_scale(app, 26), TRUE);

    int xyy = sy + kc_scale(app, 46);
    MoveWindow(kc_t1(app, IDC_DPI_XY_CHK), x, xyy + kc_scale(app, 3), kc_scale(app, 174), kc_scale(app, 22), TRUE);
    MoveWindow(kc_t1(app, IDC_DPI_Y_SLIDER), x + kc_scale(app, 178), xyy, sl_w - kc_scale(app, 40), kc_scale(app, 28), TRUE);
    MoveWindow(kc_t1(app, IDC_DPI_Y_EDIT), ex, xyy + kc_scale(app, 1), ed_w, kc_scale(app, 26), TRUE);

    int aby = g1_y + g1_h - kc_scale(app, 44);
    MoveWindow(kc_t1(app, IDC_DPI_APPLY), x, aby, kc_scale(app, 176), kc_scale(app, 30), TRUE);
    MoveWindow(kc_t1(app, IDC_DPI_RESET), x + kc_scale(app, 186), aby, kc_scale(app, 162), kc_scale(app, 30), TRUE);
    MoveWindow(kc_t1(app, IDC_DPI_PRESETS), x + kc_scale(app, 358), aby, kc_scale(app, 152), kc_scale(app, 30), TRUE);
    MoveWindow(kc_t1(app, IDC_DPI_DYNCURVE), x + kc_scale(app, 520), aby, kc_scale(app, 174), kc_scale(app, 30), TRUE);

    /* Polling Rate Card Layout */
    int p2y = g2_y + kc_scale(app, 50);
    MoveWindow(kc_t1(app, 911), x, p2y + kc_scale(app, 4), kc_scale(app, 84), kc_scale(app, 20), TRUE);
    MoveWindow(kc_t1(app, IDC_POLL_COUNT), x + kc_scale(app, 88), p2y, kc_scale(app, 64), kc_scale(app, 170), TRUE);
    MoveWindow(kc_t1(app, IDC_POLL_TAB_USB), x + kc_scale(app, 182), p2y + kc_scale(app, 2), kc_scale(app, 106), kc_scale(app, 24), TRUE);
    MoveWindow(kc_t1(app, IDC_POLL_TAB_WL), x + kc_scale(app, 296), p2y + kc_scale(app, 2), kc_scale(app, 124), kc_scale(app, 24), TRUE);

    int ppy = p2y + kc_scale(app, 34);
    int ppill_w = (cw_in - 5 * gap) / 6;
    int ppill_h = kc_scale(app, 64);
    for (int i = 0; i < (int)KC_M7_MAX_POLL_STAGES; ++i) {
        MoveWindow(kc_t1(app, IDC_POLL_STAGE_0 + i), x + i * (ppill_w + gap), ppy, ppill_w, ppill_h, TRUE);
    }

    int hzy = ppy + ppill_h + kc_scale(app, 10);
    MoveWindow(kc_t1(app, 912), x, hzy + kc_scale(app, 4), kc_scale(app, 118), kc_scale(app, 20), TRUE);
    MoveWindow(kc_t1(app, IDC_POLL_HZ_CB), x + kc_scale(app, 122), hzy, kc_scale(app, 124), kc_scale(app, 190), TRUE);
    MoveWindow(kc_t1(app, IDC_POLL_20K_CHK), x + kc_scale(app, 264), hzy + kc_scale(app, 2),
               cw_in - kc_scale(app, 268), kc_scale(app, 24), TRUE);

    int pay = g2_y + g2_h - kc_scale(app, 44);
    MoveWindow(kc_t1(app, IDC_POLL_APPLY), x, pay, kc_scale(app, 176), kc_scale(app, 30), TRUE);
    MoveWindow(kc_t1(app, IDC_POLL_RESET), x + kc_scale(app, 186), pay, kc_scale(app, 176), kc_scale(app, 30), TRUE);
    MoveWindow(kc_t1(app, IDC_POLL_TEST), x + kc_scale(app, 372), pay, kc_scale(app, 192), kc_scale(app, 30), TRUE);

    /* ---- Tab 2 Cards & Layout ---- */
    int col_w = (inner_w - cgap) / 2;
    bool ang_sup = app->dev.online && app->dev.features.angle_support;
    int t2_h1_min = kc_scale(app, 332);
    int bh_min = kc_scale(app, 176);
    int t2_h1 = (avail_h * 57) / 100;
    if (t2_h1 < t2_h1_min) t2_h1 = t2_h1_min;
    int bh = avail_h - t2_h1;
    if (bh < bh_min) {
        bh = bh_min;
        t2_h1 = avail_h - bh;
        if (t2_h1 < t2_h1_min) t2_h1 = t2_h1_min;
    }
    int rx0 = m + col_w + cgap;
    int by = m + t2_h1 + cgap;

    app->page_card_count[1] = 3;
    app->page_cards[1][0].rc = (RECT){m, m, m + col_w, m + t2_h1};
    wcsncpy(app->page_cards[1][0].title, L"Sensor, LOD & Scroll", 95);
    app->page_cards[1][0].title[95] = L'\0';
    wcsncpy(app->page_cards[1][0].subtitle,
            !app->dev.online ? L"Offline"
                             : (app->dev.features.fps20k_support
                                    ? (app->sensor_draft.fps20k ? L"PAW3950 \x00B7 20K FPS Active" : L"PAW3950 \x00B7 20K Capable")
                                    : L"Keychron Sensor"),
            63);
    app->page_cards[1][0].subtitle[63] = L'\0';
    app->page_cards[1][1].rc = (RECT){rx0, m, rx0 + col_w, m + t2_h1};
    wcsncpy(app->page_cards[1][1].title, L"Debounce, Scroll Guard & RF Extras", 95);
    wcsncpy(app->page_cards[1][1].subtitle, L"0 \x2013 20 ms  \x00B7  RF & Wheel", 63);
    app->page_cards[1][2].rc = (RECT){m, by, m + inner_w, by + bh};
    wcsncpy(app->page_cards[1][2].title, L"Power, Wireless Pairing & Reset", 95);
    app->page_cards[1][2].subtitle[0] = L'\0';

    int lx = m + kc_scale(app, 18);
    int lcw = col_w - kc_scale(app, 36);
    int ly = m + kc_scale(app, 50);
    MoveWindow(kc_t2(app, 921), lx, ly, kc_scale(app, 180), kc_scale(app, 18), TRUE);
    ly += kc_scale(app, 22);
    int rw = lcw / 3;
    MoveWindow(kc_t2(app, IDC_LOD_07), lx, ly, rw, kc_scale(app, 24), TRUE);
    MoveWindow(kc_t2(app, IDC_LOD_10), lx + rw, ly, rw, kc_scale(app, 24), TRUE);
    MoveWindow(kc_t2(app, IDC_LOD_20), lx + 2 * rw, ly, rw, kc_scale(app, 24), TRUE);
    ly += kc_scale(app, 30);
    MoveWindow(kc_t2(app, IDC_CHK_MOTION), lx, ly, lcw, kc_scale(app, 24), TRUE);
    ly += kc_scale(app, 25);
    MoveWindow(kc_t2(app, IDC_CHK_ANGLE), lx, ly, lcw, kc_scale(app, 24), TRUE);
    ly += kc_scale(app, 25);
    MoveWindow(kc_t2(app, IDC_CHK_RIPPLE), lx, ly, lcw, kc_scale(app, 24), TRUE);
    ly += kc_scale(app, 25);
    MoveWindow(kc_t2(app, IDC_CHK_SCROLLREV), lx, ly, lcw, kc_scale(app, 24), TRUE);
    ly += kc_scale(app, ang_sup ? 28 : 30);
    MoveWindow(kc_t2(app, IDC_SENSOR_APPLY), lx, ly, kc_scale(app, 174), kc_scale(app, 30), TRUE);
    MoveWindow(kc_t2(app, IDC_WIN_MOUSE_BTN), lx + kc_scale(app, 184), ly, kc_scale(app, 188), kc_scale(app, 30), TRUE);
    ly += kc_scale(app, ang_sup ? 34 : 36);
    MoveWindow(kc_t2(app, IDC_CHK_LEFTLOCK), lx, ly, lcw, kc_scale(app, 24), TRUE);
    ly += kc_scale(app, 28);
    MoveWindow(kc_t2(app, IDC_ANGLE_LBL), lx, ly + kc_scale(app, 3), kc_scale(app, 180), kc_scale(app, 20), TRUE);
    MoveWindow(kc_t2(app, IDC_ANGLE_EDIT), lx + kc_scale(app, 184), ly, kc_scale(app, 54), kc_scale(app, 26), TRUE);
    MoveWindow(kc_t2(app, IDC_ANGLE_APPLY), lx + kc_scale(app, 246), ly, kc_scale(app, 108), kc_scale(app, 26), TRUE);

    /* Right column top: Debounce */
    int rx = rx0 + kc_scale(app, 18);
    int rcw = col_w - kc_scale(app, 36);
    int ry = m + kc_scale(app, 50);
    MoveWindow(kc_t2(app, 931), rx, ry, kc_scale(app, 165), kc_scale(app, 18), TRUE);
    ry += kc_scale(app, 24);
    int deb_btn_w = kc_scale(app, 134);
    int deb_ed_w = kc_scale(app, 54);
    int deb_sl_w = rcw - deb_btn_w - deb_ed_w - kc_scale(app, 18);
    if (deb_sl_w < 80) deb_sl_w = 80;
    MoveWindow(kc_t2(app, IDC_DEB_SLIDER), rx, ry + kc_scale(app, 1), deb_sl_w, kc_scale(app, 28), TRUE);
    MoveWindow(kc_t2(app, IDC_DEB_EDIT), rx + deb_sl_w + kc_scale(app, 8), ry + kc_scale(app, 2), deb_ed_w, kc_scale(app, 26), TRUE);
    MoveWindow(kc_t2(app, IDC_DEB_APPLY), rx + rcw - deb_btn_w, ry, deb_btn_w, kc_scale(app, 30), TRUE);

    ry += kc_scale(app, 38);
    MoveWindow(kc_t2(app, 937), rx, ry, kc_scale(app, 195), kc_scale(app, 18), TRUE);
    ry += kc_scale(app, 22);
    int kw = rcw / 5;
    int kew = kw - kc_scale(app, 12);
    if (kew > kc_scale(app, 58)) kew = kc_scale(app, 58);
    for (int i = 0; i < 5; ++i) {
        MoveWindow(kc_t2(app, 932 + i), rx + i * kw, ry, kw - kc_scale(app, 4), kc_scale(app, 18), TRUE);
        MoveWindow(kc_t2(app, IDC_DEB_KEY_0 + i), rx + i * kw, ry + kc_scale(app, 20), kew, kc_scale(app, 26), TRUE);
    }
    ry += kc_scale(app, 54);
    MoveWindow(kc_t2(app, IDC_DEB_KEY_APPLY), rx, ry, kc_scale(app, 182), kc_scale(app, 28), TRUE);

    ry += kc_scale(app, 42);
    MoveWindow(kc_t2(app, IDC_SCR_GUARD_LBL), rx, ry, rcw, kc_scale(app, 18), TRUE);
    ry += kc_scale(app, 20);
    MoveWindow(kc_t2(app, IDC_SCR_ENH_CHK), rx, ry + kc_scale(app, 2), kc_scale(app, 100), kc_scale(app, 22), TRUE);
    MoveWindow(kc_t2(app, IDC_SCR_SPD_CB), rx + kc_scale(app, 104), ry, kc_scale(app, 68), kc_scale(app, 160), TRUE);
    MoveWindow(kc_t2(app, IDC_SCR_SHIFT_H), rx + kc_scale(app, 178), ry + kc_scale(app, 2), kc_scale(app, 122), kc_scale(app, 22), TRUE);
    MoveWindow(kc_t2(app, IDC_SCR_SW_GUARD), rx + kc_scale(app, 304), ry + kc_scale(app, 2), rcw - kc_scale(app, 304), kc_scale(app, 22), TRUE);
    ry += kc_scale(app, 28);
    MoveWindow(kc_t2(app, IDC_SCR_HW_GUARD), rx, ry + kc_scale(app, 2), kc_scale(app, 94), kc_scale(app, 22), TRUE);
    MoveWindow(kc_t2(app, IDC_SCR_WL_ENH), rx + kc_scale(app, 98), ry + kc_scale(app, 2), kc_scale(app, 104), kc_scale(app, 22), TRUE);
    MoveWindow(kc_t2(app, IDC_SCR_BATT_LED), rx + kc_scale(app, 206), ry + kc_scale(app, 2), kc_scale(app, 86), kc_scale(app, 22), TRUE);
    MoveWindow(kc_t2(app, IDC_SCR_APPLY), rx + rcw - kc_scale(app, 132), ry, kc_scale(app, 132), kc_scale(app, 26), TRUE);

    /* Bottom wide card: Power, Pairing & Factory Reset */
    int bx = m + kc_scale(app, 18);
    int bcw = inner_w - kc_scale(app, 36);
    int iy = by + kc_scale(app, 52);
    MoveWindow(kc_t2(app, 941), bx, iy + kc_scale(app, 5), kc_scale(app, 186), kc_scale(app, 20), TRUE);
    int slp_btn_w = kc_scale(app, 124);
    int slp_ed_w = kc_scale(app, 58);
    int bsl_w = bcw - kc_scale(app, 192) - slp_ed_w - slp_btn_w - kc_scale(app, 20);
    if (bsl_w < 140) bsl_w = 140;
    MoveWindow(kc_t2(app, IDC_SLEEP_SLIDER), bx + kc_scale(app, 192), iy + kc_scale(app, 1), bsl_w, kc_scale(app, 28), TRUE);
    MoveWindow(kc_t2(app, IDC_SLEEP_EDIT), bx + kc_scale(app, 200) + bsl_w, iy + kc_scale(app, 2), slp_ed_w, kc_scale(app, 26), TRUE);
    MoveWindow(kc_t2(app, IDC_SLEEP_APPLY), bx + bcw - slp_btn_w, iy, slp_btn_w, kc_scale(app, 30), TRUE);

    iy += kc_scale(app, 46);
    int pair_lbl_w = kc_scale(app, 246);
    int pair_btn_w = kc_scale(app, 134);
    MoveWindow(kc_t2(app, 942), bx, iy + kc_scale(app, 5), pair_lbl_w, kc_scale(app, 20), TRUE);
    int px_chk = bx + pair_lbl_w + kc_scale(app, 6);
    int cw = (bcw - pair_lbl_w - pair_btn_w - kc_scale(app, 16)) / 5;
    for (int i = 0; i < 5; ++i) {
        MoveWindow(kc_t2(app, IDC_PAIR_CHK_0 + i), px_chk + i * cw, iy + kc_scale(app, 3),
                   cw - kc_scale(app, 4), kc_scale(app, 24), TRUE);
    }
    MoveWindow(kc_t2(app, IDC_PAIR_APPLY), bx + bcw - pair_btn_w, iy, pair_btn_w, kc_scale(app, 30), TRUE);

    iy += kc_scale(app, 48);
    int rst_w = kc_scale(app, 196);
    int hist_w = kc_scale(app, 168);
    MoveWindow(kc_t2(app, IDC_FACTORY_RESET), bx, iy, rst_w, kc_scale(app, 32), TRUE);
    MoveWindow(kc_t2(app, IDC_PERF_FACTORY_DESC), bx + rst_w + kc_scale(app, 14), iy + kc_scale(app, 7),
               bcw - rst_w - hist_w - kc_scale(app, 28), kc_scale(app, 20), TRUE);
    MoveWindow(kc_t2(app, IDC_BATT_HIST_BTN), bx + bcw - hist_w, iy, hist_w, kc_scale(app, 32), TRUE);
}

static void kc_t1_sync_selected_dpi_controls(kc_gui_app_t *app) {
    uint8_t st = app->selected_dpi_stage;
    if (st >= KC_M7_MAX_DPI_STAGES) st = 0U;
    uint16_t max_d = app->dpi_draft.max_dpi >= 400U ? app->dpi_draft.max_dpi : 30000U;
    uint16_t val = app->dpi_draft.values[st];
    uint16_t val_y = app->dpi_draft.values_y[st];

    bool prev = app->suppressing_sync;
    app->suppressing_sync = true;
    HWND sl_x = kc_t1(app, IDC_DPI_SLIDER);
    SendMessageW(sl_x, TBM_SETRANGEMIN, FALSE, 0);
    SendMessageW(sl_x, TBM_SETRANGEMAX, FALSE, (LPARAM)KC_M7_DPI_SLIDER_MAX);
    kc_theme_set_slider_dpi_scale(sl_x, 50U, max_d);
    SendMessageW(sl_x, TBM_SETPOS, TRUE, (LPARAM)kc_m7_dpi_to_slider(val, 50U, max_d));
    wchar_t buf[16];
    _snwprintf(buf, 16, L"%u", (unsigned)val);
    buf[15] = L'\0';
    SetWindowTextW(kc_t1(app, IDC_DPI_EDIT), buf);

    bool xy_sup = app->dev.features.dpi_separate_support;
    bool xy_on = xy_sup && app->dpi_draft.xy_independent[st];
    EnableWindow(kc_t1(app, IDC_DPI_XY_CHK), app->dev.online && xy_sup);
    SendMessageW(kc_t1(app, IDC_DPI_XY_CHK), BM_SETCHECK, xy_on ? BST_CHECKED : BST_UNCHECKED, 0);
    ShowWindow(kc_t1(app, IDC_DPI_XY_CHK), xy_sup ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t1(app, IDC_DPI_Y_SLIDER), xy_sup ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t1(app, IDC_DPI_Y_EDIT), xy_sup ? SW_SHOW : SW_HIDE);
    EnableWindow(kc_t1(app, IDC_DPI_Y_SLIDER), app->dev.online && xy_on);
    EnableWindow(kc_t1(app, IDC_DPI_Y_EDIT), app->dev.online && xy_on);
    HWND sl_y = kc_t1(app, IDC_DPI_Y_SLIDER);
    SendMessageW(sl_y, TBM_SETRANGEMIN, FALSE, 0);
    SendMessageW(sl_y, TBM_SETRANGEMAX, FALSE, (LPARAM)KC_M7_DPI_SLIDER_MAX);
    SendMessageW(sl_y, TBM_SETPOS, TRUE, (LPARAM)kc_m7_dpi_to_slider(val_y, 50U, max_d));
    _snwprintf(buf, 16, L"%u", (unsigned)val_y);
    buf[15] = L'\0';
    SetWindowTextW(kc_t1(app, IDC_DPI_Y_EDIT), buf);
    app->suppressing_sync = prev;
}

static void kc_t1_sync_selected_poll_combo(kc_gui_app_t *app) {
    uint8_t st = (app->selected_poll_stage < KC_M7_MAX_POLL_STAGES) ? app->selected_poll_stage : 0U;
    uint8_t code = 0U;
    if (app->dev.features.report_rate_separate_support) {
        const uint8_t *arr = app->poll_wireless_tab ? app->poll_draft.wireless_codes : app->poll_draft.wired_codes;
        code = arr[st];
    } else {
        code = app->poll_draft.stage_codes[st];
    }
    HWND cb = kc_t1(app, IDC_POLL_HZ_CB);
    int cnt = (int)SendMessageW(cb, CB_GETCOUNT, 0, 0);
    for (int i = 0; i < cnt; ++i) {
        if ((uint8_t)SendMessageW(cb, CB_GETITEMDATA, (WPARAM)i, 0) == code) {
            SendMessageW(cb, CB_SETCURSEL, (WPARAM)i, 0);
            break;
        }
    }
}

void kc_gui_perf_sync(kc_gui_app_t *app) {
    bool prev = app->suppressing_sync;
    app->suppressing_sync = true;
    bool on = app->dev.online;
    const kc_m7_features_t *f = &app->dev.features;

    /* Tab 1 */
    SendMessageW(kc_t1(app, IDC_DPI_COUNT), CB_SETCURSEL,
                 (WPARAM)(app->dpi_draft.stage_count ? app->dpi_draft.stage_count - 1U : 4U), 0);
    EnableWindow(kc_t1(app, IDC_DPI_COUNT), on);
    EnableWindow(kc_t1(app, IDC_DPI_SLIDER), on);
    EnableWindow(kc_t1(app, IDC_DPI_EDIT), on);
    EnableWindow(kc_t1(app, IDC_DPI_SUB), on);
    EnableWindow(kc_t1(app, IDC_DPI_ADD), on);
    EnableWindow(kc_t1(app, IDC_DPI_APPLY), on);
    EnableWindow(kc_t1(app, IDC_DPI_RESET), on);
    EnableWindow(kc_t1(app, IDC_DPI_PRESETS), on);
    EnableWindow(kc_t1(app, IDC_DPI_DYNCURVE), TRUE);

    for (int i = 0; i < 4; ++i) {
        EnableWindow(kc_t1(app, IDC_DPI_PRESET_0 + i), on);
    }
    for (int i = 0; i < (int)KC_M7_MAX_DPI_STAGES; ++i) {
        HWND pill = kc_t1(app, IDC_DPI_STAGE_0 + i);
        bool active_slot = on && i < (int)app->dpi_draft.stage_count;
        kc_m7_led_info_t dled;
        kc_m7_dpi_stage_led((uint8_t)i, &dled);
        wchar_t dw[24] = L"";
        kc_gui_utf8_to_wide(dled.name, dw, 24U);
        wchar_t acc[64];
        if (active_slot) {
            _snwprintf(acc, 64, L"DPI Stage %d: %u DPI (%ls LED)", i + 1, (unsigned)app->dpi_draft.values[i], dw);
        } else {
            _snwprintf(acc, 64, L"DPI Stage %d: Off", i + 1);
        }
        acc[63] = L'\0';
        SetWindowTextW(pill, acc);
        EnableWindow(pill, active_slot);
        InvalidateRect(pill, NULL, FALSE);
    }
    kc_t1_sync_selected_dpi_controls(app);

    kc_t1_refresh_hz_combo(app);
    bool sep_p = f->report_rate_separate_support;
    uint8_t p_cnt = sep_p ? (app->poll_wireless_tab ? app->poll_draft.wireless_count : app->poll_draft.wired_count)
                          : app->poll_draft.stage_count;
    if (p_cnt < 1U || p_cnt > KC_M7_MAX_POLL_STAGES) p_cnt = 6U;
    SendMessageW(kc_t1(app, IDC_POLL_COUNT), CB_SETCURSEL, (WPARAM)(p_cnt - 1U), 0);
    EnableWindow(kc_t1(app, IDC_POLL_COUNT), on && f->polling_gears_support);
    ShowWindow(kc_t1(app, IDC_POLL_TAB_USB), sep_p ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t1(app, IDC_POLL_TAB_WL), sep_p ? SW_SHOW : SW_HIDE);
    SendMessageW(kc_t1(app, IDC_POLL_TAB_USB), BM_SETCHECK, !app->poll_wireless_tab ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t1(app, IDC_POLL_TAB_WL), BM_SETCHECK, app->poll_wireless_tab ? BST_CHECKED : BST_UNCHECKED, 0);
    for (int i = 0; i < (int)KC_M7_MAX_POLL_STAGES; ++i) {
        HWND pill = kc_t1(app, IDC_POLL_STAGE_0 + i);
        bool active_slot = on && i < (int)p_cnt;
        uint8_t code = sep_p ? (app->poll_wireless_tab ? app->poll_draft.wireless_codes[i] : app->poll_draft.wired_codes[i])
                             : app->poll_draft.stage_codes[i];
        uint32_t hz = kc_m7_polling_hz_for_code(code);
        kc_m7_led_info_t pled;
        kc_m7_polling_led_for_hz(hz, &pled);
        wchar_t pw[32] = L"";
        kc_gui_utf8_to_wide(pled.name, pw, 32U);
        wchar_t acc[64];
        if (active_slot) {
            _snwprintf(acc, 64, L"Polling Slot %d: %u Hz (%ls LED)", i + 1, (unsigned)hz, pw);
        } else {
            _snwprintf(acc, 64, L"Polling Slot %d: Off", i + 1);
        }
        acc[63] = L'\0';
        SetWindowTextW(pill, acc);
        EnableWindow(pill, active_slot);
        InvalidateRect(pill, NULL, FALSE);
    }
    EnableWindow(kc_t1(app, IDC_POLL_HZ_CB), on);
    kc_t1_sync_selected_poll_combo(app);

    EnableWindow(kc_t1(app, IDC_POLL_20K_CHK), on && f->fps20k_support);
    SendMessageW(kc_t1(app, IDC_POLL_20K_CHK), BM_SETCHECK, app->sensor_draft.fps20k ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(kc_t1(app, IDC_POLL_APPLY), on);
    EnableWindow(kc_t1(app, IDC_POLL_RESET), on);

    /* Tab 2 */
    SendMessageW(kc_t2(app, IDC_LOD_07), BM_SETCHECK, app->sensor_draft.lod == KC_M7_LOD_0_7_MM ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t2(app, IDC_LOD_10), BM_SETCHECK, app->sensor_draft.lod == KC_M7_LOD_1_0_MM ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t2(app, IDC_LOD_20), BM_SETCHECK, app->sensor_draft.lod == KC_M7_LOD_2_0_MM ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(kc_t2(app, IDC_LOD_07), on);
    EnableWindow(kc_t2(app, IDC_LOD_10), on);
    EnableWindow(kc_t2(app, IDC_LOD_20), on);
    SendMessageW(kc_t2(app, IDC_CHK_MOTION), BM_SETCHECK, app->sensor_draft.motion_sync ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t2(app, IDC_CHK_ANGLE), BM_SETCHECK, app->sensor_draft.angle_snap ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t2(app, IDC_CHK_RIPPLE), BM_SETCHECK, app->sensor_draft.ripple ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t2(app, IDC_CHK_SCROLLREV), BM_SETCHECK, app->sensor_draft.scroll_reverse ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(kc_t2(app, IDC_CHK_MOTION), on);
    EnableWindow(kc_t2(app, IDC_CHK_ANGLE), on);
    EnableWindow(kc_t2(app, IDC_CHK_RIPPLE), on);
    EnableWindow(kc_t2(app, IDC_CHK_SCROLLREV), on);
    EnableWindow(kc_t2(app, IDC_SENSOR_APPLY), on);
    SendMessageW(kc_t2(app, IDC_CHK_LEFTLOCK), BM_SETCHECK, app->library.left_click_lock ? BST_CHECKED : BST_UNCHECKED, 0);

    bool ang_sup = on && f->angle_support;
    ShowWindow(kc_t2(app, IDC_ANGLE_LBL), ang_sup ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t2(app, IDC_ANGLE_EDIT), ang_sup ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t2(app, IDC_ANGLE_APPLY), ang_sup ? SW_SHOW : SW_HIDE);
    EnableWindow(kc_t2(app, IDC_ANGLE_EDIT), ang_sup);
    EnableWindow(kc_t2(app, IDC_ANGLE_APPLY), ang_sup);
    {
        wchar_t abuf[16];
        _snwprintf(abuf, 16, L"%d", (int)app->sensor_draft.angle);
        abuf[15] = L'\0';
        SetWindowTextW(kc_t2(app, IDC_ANGLE_EDIT), abuf);
    }

    SendMessageW(kc_t2(app, IDC_DEB_SLIDER), TBM_SETPOS, TRUE, (LPARAM)app->dev.snap.base.debounce_ms);
    wchar_t dbuf[16];
    _snwprintf(dbuf, 16, L"%u", (unsigned)app->dev.snap.base.debounce_ms);
    SetWindowTextW(kc_t2(app, IDC_DEB_EDIT), dbuf);
    EnableWindow(kc_t2(app, IDC_DEB_SLIDER), on);
    EnableWindow(kc_t2(app, IDC_DEB_EDIT), on);
    EnableWindow(kc_t2(app, IDC_DEB_APPLY), on);

    static const uint8_t k_deb_hw[5] = {0U, 1U, 2U, 3U, 4U};
    for (int i = 0; i < 5; ++i) {
        _snwprintf(dbuf, 16, L"%u", (unsigned)app->dev.snap.base.key_debounce_ms[k_deb_hw[i]]);
        SetWindowTextW(kc_t2(app, IDC_DEB_KEY_0 + i), dbuf);
        EnableWindow(kc_t2(app, IDC_DEB_KEY_0 + i), on && f->debounce_support);
    }
    EnableWindow(kc_t2(app, IDC_DEB_KEY_APPLY), on && f->debounce_support);

    const kc_m7_scroll_enhance_t *se = &app->library.scroll_enhance;
    SendMessageW(kc_t2(app, IDC_SCR_ENH_CHK), BM_SETCHECK, se->enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    int sp_idx = (se->speed_x10 >= 10U && se->speed_x10 <= 50U) ? (int)((se->speed_x10 - 10U) / 5U) : 0;
    SendMessageW(kc_t2(app, IDC_SCR_SPD_CB), CB_SETCURSEL, (WPARAM)sp_idx, 0);
    EnableWindow(kc_t2(app, IDC_SCR_SPD_CB), se->enabled);
    SendMessageW(kc_t2(app, IDC_SCR_SHIFT_H), BM_SETCHECK, se->shift_hscroll ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(kc_t2(app, IDC_SCR_SHIFT_H), se->enabled);
    SendMessageW(kc_t2(app, IDC_SCR_SW_GUARD), BM_SETCHECK, se->sw_scroll_guard ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t2(app, IDC_SCR_HW_GUARD), BM_SETCHECK, app->dev.scroll_guard.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(kc_t2(app, IDC_SCR_HW_GUARD), on && f->scroll_guard_support);
    SendMessageW(kc_t2(app, IDC_SCR_WL_ENH), BM_SETCHECK, app->dev.wireless_enhance ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(kc_t2(app, IDC_SCR_WL_ENH), on && f->wireless_enhancement_support);
    SendMessageW(kc_t2(app, IDC_SCR_BATT_LED), BM_SETCHECK,
                 (on && app->dev.has_indication && app->dev.batt_indication) ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(kc_t2(app, IDC_SCR_BATT_LED), on && app->dev.has_indication);

    uint8_t slp = app->dev.snap.base.sleep_minutes;
    if (slp < 1U || slp > 240U) slp = 10U;
    SendMessageW(kc_t2(app, IDC_SLEEP_SLIDER), TBM_SETPOS, TRUE, (LPARAM)slp);
    _snwprintf(dbuf, 16, L"%u", (unsigned)slp);
    SetWindowTextW(kc_t2(app, IDC_SLEEP_EDIT), dbuf);
    EnableWindow(kc_t2(app, IDC_SLEEP_SLIDER), on);
    EnableWindow(kc_t2(app, IDC_SLEEP_EDIT), on);
    EnableWindow(kc_t2(app, IDC_SLEEP_APPLY), on);

    uint8_t hold_s = (app->dev.snap.pair_keys.hold_sec > 0U) ? app->dev.snap.pair_keys.hold_sec : 3U;
    wchar_t pbuf[64];
    _snwprintf(pbuf, 64, L"Pair Key Combo (1-3 keys, hold %us):", (unsigned)hold_s);
    SetWindowTextW(kc_t2(app, 942), pbuf);

    for (int i = 0; i < 5; ++i) {
        bool chk = ((app->dev.snap.pair_keys.mask >> i) & 1U) != 0U;
        SendMessageW(kc_t2(app, IDC_PAIR_CHK_0 + i), BM_SETCHECK, chk ? BST_CHECKED : BST_UNCHECKED, 0);
        EnableWindow(kc_t2(app, IDC_PAIR_CHK_0 + i), on && f->pair_key_support);
    }
    EnableWindow(kc_t2(app, IDC_PAIR_APPLY), on && f->pair_key_support);
    EnableWindow(kc_t2(app, IDC_FACTORY_RESET), on);

    kc_t1_update_card_subtitles(app);
    wcsncpy(app->page_cards[1][0].subtitle,
            !on ? L"Offline"
                : (f->fps20k_support
                       ? (app->sensor_draft.fps20k ? L"PAW3950 \x00B7 20K FPS Active" : L"PAW3950 \x00B7 20K Capable")
                       : L"Keychron Sensor"),
            63);
    app->page_cards[1][0].subtitle[63] = L'\0';
    if (app->tab_pages[0]) InvalidateRect(app->tab_pages[0], NULL, FALSE);
    if (app->tab_pages[1]) InvalidateRect(app->tab_pages[1], NULL, FALSE);

    app->suppressing_sync = prev;
}

bool kc_gui_perf_handle_drawitem(kc_gui_app_t *app, const DRAWITEMSTRUCT *dis) {
    if (!app || !dis || dis->CtlType != ODT_BUTTON) {
        return false;
    }
    const kc_gui_theme_t *th = &app->theme;
    if (dis->CtlID >= IDC_DPI_STAGE_0 && dis->CtlID < IDC_DPI_STAGE_0 + KC_M7_MAX_DPI_STAGES) {
        int i = (int)(dis->CtlID - IDC_DPI_STAGE_0);
        uint8_t wm = app->dev.snap.base.active_work_mode < 3U ? app->dev.snap.base.active_work_mode : 0U;
        bool active_hw = (app->dpi_draft.active_stage[wm] == (uint8_t)i);
        bool sel = (app->selected_dpi_stage == (uint8_t)i);
        bool en = (dis->itemState & ODS_DISABLED) == 0U;
        bool focused = (dis->itemState & ODS_FOCUS) != 0U;
        bool hover = en && kc_theme_is_hovered(dis->hwndItem);

        kc_m7_led_info_t led;
        kc_m7_dpi_stage_led((uint8_t)i, &led);
        COLORREF led_col = kc_perf_rgb24(led.rgb[0]);

        int w = dis->rcItem.right - dis->rcItem.left;
        int h = dis->rcItem.bottom - dis->rcItem.top;
        if (w <= 2 || h <= 2) return true;
        HDC mem = CreateCompatibleDC(dis->hDC);
        HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
        if (!mem || !bmp) {
            if (bmp) DeleteObject(bmp);
            if (mem) DeleteDC(mem);
            return true;
        }
        HGDIOBJ obmp = SelectObject(mem, bmp);

        RECT lrc = {0, 0, w, h};
        HBRUSH pbg = CreateSolidBrush(th->bg_card);
        FillRect(mem, &lrc, pbg);
        DeleteObject(pbg);

        COLORREF bg = sel ? (hover ? kc_theme_blend(th->accent_hover, th->accent_soft, 16) : th->accent_soft)
                          : (en ? (hover ? th->bg_btn_hover : th->bg_card_alt) : th->bg_btn_disabled);
        COLORREF border = (active_hw || sel) ? th->accent
                        : (focused ? th->border_focus
                                   : (hover ? kc_theme_blend(th->accent, th->border_ctrl, 60)
                                            : (en ? th->border_ctrl : th->border_card)));
        int pen_w = (active_hw || sel || focused) ? 2 : 1;
        int rad = kc_scale(app, 8);
        int bar_l = kc_scale(app, 10);
        int bar_r = w - kc_scale(app, 10);
        int bar_t = kc_scale(app, 5);
        int bar_b = kc_scale(app, 9);
        kc_aa2x_t aa_p;
        if (kc_theme_aa2x_begin(&aa_p, dis->hDC, w, h, th->bg_card)) {
            HBRUSH br = CreateSolidBrush(bg);
            HPEN pen = CreatePen(PS_SOLID, pen_w * 2, border);
            HGDIOBJ ob = SelectObject(aa_p.dc, br);
            HGDIOBJ op = SelectObject(aa_p.dc, pen);
            RoundRect(aa_p.dc, pen_w, pen_w, w * 2 - pen_w, h * 2 - pen_w, rad * 2, rad * 2);
            SelectObject(aa_p.dc, ob);
            SelectObject(aa_p.dc, op);
            DeleteObject(br);
            DeleteObject(pen);

            COLORREF bc = en ? led_col : th->text_muted;
            COLORREF bbd = (en && led.rgb[0] == 0xFFFFFFU && !th->dark) ? RGB(148, 163, 184) : bc;
            HBRUSH bcol = CreateSolidBrush(bc);
            HPEN bpen = CreatePen(PS_SOLID, 2, bbd);
            ob = SelectObject(aa_p.dc, bcol);
            op = SelectObject(aa_p.dc, bpen);
            RoundRect(aa_p.dc, bar_l * 2, bar_t * 2, bar_r * 2, bar_b * 2, (bar_b - bar_t) * 2, (bar_b - bar_t) * 2);
            SelectObject(aa_p.dc, ob);
            SelectObject(aa_p.dc, op);
            DeleteObject(bcol);
            DeleteObject(bpen);
            kc_theme_aa2x_end(&aa_p, mem, 0, 0);
        } else {
            HBRUSH br = CreateSolidBrush(bg);
            HPEN pen = CreatePen(PS_SOLID, pen_w, border);
            HGDIOBJ ob = SelectObject(mem, br);
            HGDIOBJ op = SelectObject(mem, pen);
            RoundRect(mem, 0, 0, w, h, rad, rad);
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(br);
            DeleteObject(pen);
            RECT bar = {bar_l, bar_t, bar_r, bar_b};
            HBRUSH bcol = CreateSolidBrush(en ? led_col : th->text_muted);
            FillRect(mem, &bar, bcol);
            DeleteObject(bcol);
        }

        SetBkMode(mem, TRANSPARENT);
        wchar_t top_lbl[24];
        _snwprintf(top_lbl, 24, active_hw ? L"STAGE %d \x00B7 ON" : L"STAGE %d", i + 1);
        top_lbl[23] = L'\0';
        HFONT of = (HFONT)SelectObject(mem, app->font_small);
        SetTextColor(mem, active_hw ? th->accent : (en ? th->text_secondary : th->text_muted));
        RECT tr_top = {4, kc_scale(app, 11), w - 4, kc_scale(app, 25)};
        DrawTextW(mem, top_lbl, -1, &tr_top, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        wchar_t val_lbl[24];
        if (en) {
            _snwprintf(val_lbl, 24, L"%u", (unsigned)app->dpi_draft.values[i]);
            val_lbl[23] = L'\0';
        } else {
            wcsncpy(val_lbl, L"Off", 23);
            val_lbl[23] = L'\0';
        }
        SelectObject(mem, app->font_section);
        SetTextColor(mem, en ? th->text_primary : th->text_muted);
        RECT tr_val = {4, kc_scale(app, 25), w - 4, en ? kc_scale(app, 45) : (h - kc_scale(app, 4))};
        DrawTextW(mem, val_lbl, -1, &tr_val, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(mem, of);

        if (en) {
            wchar_t lw[24] = L"";
            kc_gui_utf8_to_wide(led.short_name, lw, 24U);
            kc_perf_draw_led_capsule(app, mem, w / 2, h - kc_scale(app, 10),
                                     &led, lw, bg, th->text_secondary);
        }

        if (focused && en && (dis->itemState & ODS_NOFOCUSRECT) == 0U) {
            RECT frc = {kc_scale(app, 3), kc_scale(app, 3), w - kc_scale(app, 3), h - kc_scale(app, 3)};
            DrawFocusRect(mem, &frc);
        }

        BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, obmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        return true;
    }

    if (dis->CtlID >= IDC_POLL_STAGE_0 && dis->CtlID < IDC_POLL_STAGE_0 + KC_M7_MAX_POLL_STAGES) {
        int i = (int)(dis->CtlID - IDC_POLL_STAGE_0);
        uint8_t wm = app->dev.snap.base.active_work_mode < 3U ? app->dev.snap.base.active_work_mode : 0U;
        uint8_t cur_hw = app->dev.features.report_rate_separate_support
            ? (app->poll_wireless_tab ? app->poll_draft.wireless_active : app->poll_draft.wired_active)
            : app->poll_draft.active_stage[wm];
        uint8_t code = app->dev.features.report_rate_separate_support
            ? (app->poll_wireless_tab ? app->poll_draft.wireless_codes[i] : app->poll_draft.wired_codes[i])
            : app->poll_draft.stage_codes[i];
        bool active_hw = (cur_hw == (uint8_t)i);
        bool sel = (app->selected_poll_stage == (uint8_t)i);
        bool en = (dis->itemState & ODS_DISABLED) == 0U;
        bool focused = (dis->itemState & ODS_FOCUS) != 0U;
        bool hover = en && kc_theme_is_hovered(dis->hwndItem);

        uint32_t hz = kc_m7_polling_hz_for_code(code);
        kc_m7_led_info_t led;
        kc_m7_polling_led_for_hz(hz, &led);

        int w = dis->rcItem.right - dis->rcItem.left;
        int h = dis->rcItem.bottom - dis->rcItem.top;
        if (w <= 2 || h <= 2) return true;
        HDC mem = CreateCompatibleDC(dis->hDC);
        HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
        if (!mem || !bmp) {
            if (bmp) DeleteObject(bmp);
            if (mem) DeleteDC(mem);
            return true;
        }
        HGDIOBJ obmp = SelectObject(mem, bmp);

        RECT lrc = {0, 0, w, h};
        HBRUSH pbg = CreateSolidBrush(th->bg_card);
        FillRect(mem, &lrc, pbg);
        DeleteObject(pbg);

        COLORREF bg = sel ? (hover ? kc_theme_blend(th->accent_hover, th->accent_soft, 16) : th->accent_soft)
                          : (en ? (hover ? th->bg_btn_hover : th->bg_card_alt) : th->bg_btn_disabled);
        COLORREF border = (active_hw || sel) ? th->accent
                        : (focused ? th->border_focus
                                   : (hover ? kc_theme_blend(th->accent, th->border_ctrl, 60)
                                            : (en ? th->border_ctrl : th->border_card)));
        int pen_w = (active_hw || sel || focused) ? 2 : 1;
        int rad = kc_scale(app, 8);
        int bar_l = kc_scale(app, 10);
        int bar_r = w - kc_scale(app, 10);
        int bar_t = kc_scale(app, 5);
        int bar_b = kc_scale(app, 9);
        kc_aa2x_t aa_pp;
        if (kc_theme_aa2x_begin(&aa_pp, dis->hDC, w, h, th->bg_card)) {
            HBRUSH br = CreateSolidBrush(bg);
            HPEN pen = CreatePen(PS_SOLID, pen_w * 2, border);
            HGDIOBJ ob = SelectObject(aa_pp.dc, br);
            HGDIOBJ op = SelectObject(aa_pp.dc, pen);
            RoundRect(aa_pp.dc, pen_w, pen_w, w * 2 - pen_w, h * 2 - pen_w, rad * 2, rad * 2);
            SelectObject(aa_pp.dc, ob);
            SelectObject(aa_pp.dc, op);
            DeleteObject(br);
            DeleteObject(pen);

            if (!en) {
                HBRUSH bcol = CreateSolidBrush(th->text_muted);
                HPEN bpen = CreatePen(PS_SOLID, 1, th->text_muted);
                ob = SelectObject(aa_pp.dc, bcol);
                op = SelectObject(aa_pp.dc, bpen);
                RoundRect(aa_pp.dc, bar_l * 2, bar_t * 2, bar_r * 2, bar_b * 2,
                          (bar_b - bar_t) * 2, (bar_b - bar_t) * 2);
                SelectObject(aa_pp.dc, ob);
                SelectObject(aa_pp.dc, op);
                DeleteObject(bcol);
                DeleteObject(bpen);
            } else {
                int nseg = (led.count >= 1U && led.count <= KC_M7_MAX_LED_DOTS) ? (int)led.count : 1;
                int seg_gap = (nseg > 1) ? kc_scale(app, 3) : 0;
                int total_bw = bar_r - bar_l;
                int avail_bw = total_bw - (nseg - 1) * seg_gap;
                if (avail_bw < nseg) avail_bw = nseg;
                int cur_x = bar_l;
                for (int k = 0; k < nseg; ++k) {
                    int seg_w = (k + 1 == nseg) ? (bar_r - cur_x) : (avail_bw / nseg);
                    COLORREF sc = kc_perf_rgb24(led.rgb[k]);
                    COLORREF sbd = (led.rgb[k] == 0xFFFFFFU && !th->dark) ? RGB(148, 163, 184) : sc;
                    HBRUSH sbr = CreateSolidBrush(sc);
                    HPEN spen = CreatePen(PS_SOLID, 2, sbd);
                    ob = SelectObject(aa_pp.dc, sbr);
                    op = SelectObject(aa_pp.dc, spen);
                    RoundRect(aa_pp.dc, cur_x * 2, bar_t * 2, (cur_x + seg_w) * 2, bar_b * 2,
                              (bar_b - bar_t) * 2, (bar_b - bar_t) * 2);
                    SelectObject(aa_pp.dc, ob);
                    SelectObject(aa_pp.dc, op);
                    DeleteObject(sbr);
                    DeleteObject(spen);
                    cur_x += seg_w + seg_gap;
                }
            }
            kc_theme_aa2x_end(&aa_pp, mem, 0, 0);
        } else {
            HBRUSH br = CreateSolidBrush(bg);
            HPEN pen = CreatePen(PS_SOLID, pen_w, border);
            HGDIOBJ ob = SelectObject(mem, br);
            HGDIOBJ op = SelectObject(mem, pen);
            RoundRect(mem, 0, 0, w, h, rad, rad);
            SelectObject(mem, ob);
            SelectObject(mem, op);
            DeleteObject(br);
            DeleteObject(pen);
        }

        SetBkMode(mem, TRANSPARENT);
        wchar_t top_lbl[24];
        _snwprintf(top_lbl, 24, active_hw ? L"SLOT %d \x00B7 ON" : L"SLOT %d", i + 1);
        top_lbl[23] = L'\0';
        HFONT of = (HFONT)SelectObject(mem, app->font_small);
        SetTextColor(mem, active_hw ? th->accent : (en ? th->text_secondary : th->text_muted));
        RECT tr_top = {4, kc_scale(app, 11), w - 4, kc_scale(app, 24)};
        DrawTextW(mem, top_lbl, -1, &tr_top, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        wchar_t val_lbl[24];
        if (en) {
            _snwprintf(val_lbl, 24, L"%u Hz", (unsigned)hz);
            val_lbl[23] = L'\0';
        } else {
            wcsncpy(val_lbl, L"Off", 23);
            val_lbl[23] = L'\0';
        }
        SelectObject(mem, app->font_bold);
        SetTextColor(mem, en ? th->text_primary : th->text_muted);
        RECT tr_val = {4, kc_scale(app, 23), w - 4, en ? kc_scale(app, 43) : (h - kc_scale(app, 4))};
        DrawTextW(mem, val_lbl, -1, &tr_val, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(mem, of);

        if (en) {
            wchar_t lw[24] = L"";
            kc_gui_utf8_to_wide(led.short_name, lw, 24U);
            kc_perf_draw_led_capsule(app, mem, w / 2, h - kc_scale(app, 10),
                                     &led, lw, bg, th->text_secondary);
        }

        if (focused && en && (dis->itemState & ODS_NOFOCUSRECT) == 0U) {
            RECT frc = {kc_scale(app, 3), kc_scale(app, 3), w - kc_scale(app, 3), h - kc_scale(app, 3)};
            DrawFocusRect(mem, &frc);
        }

        BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, obmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        return true;
    }
    return false;
}

bool kc_gui_perf_handle_scroll(kc_gui_app_t *app, HWND bar) {
    if (!app || app->suppressing_sync) {
        return false;
    }
    int id = GetDlgCtrlID(bar);
    if (id == IDC_DPI_SLIDER || id == IDC_DPI_Y_SLIDER) {
        uint16_t step = app->dpi_draft.step_dpi ? app->dpi_draft.step_dpi : 50U;
        uint16_t max_d = app->dpi_draft.max_dpi >= 400U ? app->dpi_draft.max_dpi : 30000U;
        uint16_t pos = (uint16_t)SendMessageW(bar, TBM_GETPOS, 0, 0);
        uint16_t val = kc_m7_slider_to_dpi(pos, 50U, max_d, step);
        uint8_t st = app->selected_dpi_stage;
        if (st < KC_M7_MAX_DPI_STAGES) {
            wchar_t buf[16];
            _snwprintf(buf, 16, L"%u", (unsigned)val);
            bool prev = app->suppressing_sync;
            app->suppressing_sync = true;
            if (id == IDC_DPI_SLIDER) {
                app->dpi_draft.values[st] = val;
                SetWindowTextW(kc_t1(app, IDC_DPI_EDIT), buf);
                if (!app->dpi_draft.xy_independent[st]) {
                    app->dpi_draft.values_y[st] = val;
                    SetWindowTextW(kc_t1(app, IDC_DPI_Y_EDIT), buf);
                    SendMessageW(kc_t1(app, IDC_DPI_Y_SLIDER), TBM_SETPOS, TRUE,
                                 (LPARAM)kc_m7_dpi_to_slider(val, 50U, max_d));
                }
                InvalidateRect(kc_t1(app, IDC_DPI_STAGE_0 + st), NULL, TRUE);
            } else {
                app->dpi_draft.values_y[st] = val;
                SetWindowTextW(kc_t1(app, IDC_DPI_Y_EDIT), buf);
            }
            app->suppressing_sync = prev;
        }
        return true;
    }
    if (id == IDC_DEB_SLIDER) {
        int pos = (int)SendMessageW(bar, TBM_GETPOS, 0, 0);
        wchar_t buf[16];
        _snwprintf(buf, 16, L"%d", pos);
        bool prev = app->suppressing_sync;
        app->suppressing_sync = true;
        SetWindowTextW(kc_t2(app, IDC_DEB_EDIT), buf);
        app->suppressing_sync = prev;
        return true;
    }
    if (id == IDC_SLEEP_SLIDER) {
        int pos = (int)SendMessageW(bar, TBM_GETPOS, 0, 0);
        wchar_t buf[16];
        _snwprintf(buf, 16, L"%d", pos);
        bool prev = app->suppressing_sync;
        app->suppressing_sync = true;
        SetWindowTextW(kc_t2(app, IDC_SLEEP_EDIT), buf);
        app->suppressing_sync = prev;
        return true;
    }
    return false;
}

static bool kc_confirm_low_debounce(HWND owner, uint8_t ms) {
    if (ms >= 4U) {
        return true;
    }
    wchar_t msg[256];
    _snwprintf(msg, 256,
               L"Setting debounce time below 4 ms (%u ms) reduces switch click filtering and may cause accidental double-clicks on mechanical switches.\n\nApply %u ms anyway?",
               (unsigned)ms, (unsigned)ms);
    return MessageBoxW(owner, msg, L"Low Debounce Warning",
                       MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
}

bool kc_gui_perf_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl) {
    (void)ctrl;
    if (!app || app->suppressing_sync) {
        return false;
    }
    uint8_t wm = app->dev.snap.base.active_work_mode < 3U ? app->dev.snap.base.active_work_mode : 0U;

    /* DPI stage pill clicks */
    if (id >= IDC_DPI_STAGE_0 && id < IDC_DPI_STAGE_0 + KC_M7_MAX_DPI_STAGES && code == BN_CLICKED) {
        uint8_t st = (uint8_t)(id - IDC_DPI_STAGE_0);
        app->selected_dpi_stage = st;
        for (size_t w = 0; w < 3U; ++w) {
            app->dpi_draft.active_stage[w] = st;
            app->dpi_draft.stage_y[w] = st;
        }
        kc_t1_sync_selected_dpi_controls(app);
        for (int i = 0; i < (int)KC_M7_MAX_DPI_STAGES; ++i) {
            InvalidateRect(kc_t1(app, IDC_DPI_STAGE_0 + i), NULL, TRUE);
        }
        kc_t1_update_card_subtitles(app);
        kc_t1_invalidate_card_headers(app);
        return true;
    }
    if (id == IDC_DPI_COUNT && code == CBN_SELCHANGE) {
        int sel = (int)SendMessageW(kc_t1(app, IDC_DPI_COUNT), CB_GETCURSEL, 0, 0);
        if (sel >= 0 && sel < (int)KC_M7_MAX_DPI_STAGES) {
            app->dpi_draft.stage_count = (uint8_t)(sel + 1);
            if (app->selected_dpi_stage >= app->dpi_draft.stage_count) {
                app->selected_dpi_stage = (uint8_t)(app->dpi_draft.stage_count - 1U);
                for (size_t w = 0; w < 3U; ++w) {
                    app->dpi_draft.active_stage[w] = app->selected_dpi_stage;
                    app->dpi_draft.stage_y[w] = app->selected_dpi_stage;
                }
            }
            for (int i = 0; i < (int)KC_M7_MAX_DPI_STAGES; ++i) {
                HWND pill = kc_t1(app, IDC_DPI_STAGE_0 + i);
                bool active_slot = app->dev.online && i < (int)app->dpi_draft.stage_count;
                kc_m7_led_info_t dled;
                kc_m7_dpi_stage_led((uint8_t)i, &dled);
                wchar_t dw[24] = L"";
                kc_gui_utf8_to_wide(dled.name, dw, 24U);
                wchar_t acc[64];
                if (active_slot) {
                    _snwprintf(acc, 64, L"DPI Stage %d: %u DPI (%ls LED)", i + 1, (unsigned)app->dpi_draft.values[i], dw);
                } else {
                    _snwprintf(acc, 64, L"DPI Stage %d: Off", i + 1);
                }
                acc[63] = L'\0';
                SetWindowTextW(pill, acc);
                EnableWindow(pill, active_slot);
                InvalidateRect(pill, NULL, FALSE);
            }
            kc_t1_sync_selected_dpi_controls(app);
            kc_t1_update_card_subtitles(app);
            kc_t1_invalidate_card_headers(app);
        }
        return true;
    }
    if ((id >= IDC_DPI_PRESET_0 && id < IDC_DPI_PRESET_0 + 4) && code == BN_CLICKED) {
        static const uint16_t k_preset_vals[4] = {400U, 800U, 1600U, 3200U};
        uint8_t st = app->selected_dpi_stage;
        if (st < KC_M7_MAX_DPI_STAGES) {
            uint16_t v = k_preset_vals[id - IDC_DPI_PRESET_0];
            app->dpi_draft.values[st] = v;
            if (!app->dpi_draft.xy_independent[st]) app->dpi_draft.values_y[st] = v;
            kc_t1_sync_selected_dpi_controls(app);
            InvalidateRect(kc_t1(app, IDC_DPI_STAGE_0 + st), NULL, TRUE);
        }
        return true;
    }
    if ((id == IDC_DPI_SUB || id == IDC_DPI_ADD) && code == BN_CLICKED) {
        uint8_t st = app->selected_dpi_stage;
        if (st >= KC_M7_MAX_DPI_STAGES) return true;
        uint16_t step = app->dpi_draft.step_dpi ? app->dpi_draft.step_dpi : 50U;
        uint16_t max_d = app->dpi_draft.max_dpi >= 400U ? app->dpi_draft.max_dpi : 30000U;
        int v = (int)app->dpi_draft.values[st] + ((id == IDC_DPI_ADD) ? (int)step : -(int)step);
        if (v < (int)step) v = (int)step;
        if (v > (int)max_d) v = (int)max_d;
        app->dpi_draft.values[st] = (uint16_t)v;
        if (!app->dpi_draft.xy_independent[st]) app->dpi_draft.values_y[st] = (uint16_t)v;
        kc_t1_sync_selected_dpi_controls(app);
        InvalidateRect(kc_t1(app, IDC_DPI_STAGE_0 + st), NULL, FALSE);
        return true;
    }
    if (id == IDOK && (code == 0 || code == BN_CLICKED)) {
        HWND foc = GetFocus();
        HWND ed_x = kc_t1(app, IDC_DPI_EDIT);
        HWND ed_y = kc_t1(app, IDC_DPI_Y_EDIT);
        if (foc == ed_x || foc == ed_y) {
            uint8_t st = app->selected_dpi_stage;
            if (st < KC_M7_MAX_DPI_STAGES) {
                uint16_t step = app->dpi_draft.step_dpi ? app->dpi_draft.step_dpi : 50U;
                uint16_t max_d = app->dpi_draft.max_dpi >= 400U ? app->dpi_draft.max_dpi : 30000U;
                if (foc == ed_x) {
                    uint16_t v = kc_dpi_round_step(kc_read_u16_edit(ed_x, app->dpi_draft.values[st], 50U, max_d), step, 50U, max_d);
                    app->dpi_draft.values[st] = v;
                    if (!app->dpi_draft.xy_independent[st]) app->dpi_draft.values_y[st] = v;
                } else {
                    app->dpi_draft.values_y[st] = kc_dpi_round_step(
                        kc_read_u16_edit(ed_y, app->dpi_draft.values_y[st], 50U, max_d), step, 50U, max_d);
                }
                kc_t1_sync_selected_dpi_controls(app);
                InvalidateRect(kc_t1(app, IDC_DPI_STAGE_0 + st), NULL, FALSE);
                SendMessageW(foc, EM_SETSEL, 0, -1);
            }
            return true;
        }
    }
    if (id == IDC_DPI_EDIT && code == EN_KILLFOCUS) {
        uint8_t st = app->selected_dpi_stage;
        if (st >= KC_M7_MAX_DPI_STAGES) return true;
        uint16_t step = app->dpi_draft.step_dpi ? app->dpi_draft.step_dpi : 50U;
        uint16_t max_d = app->dpi_draft.max_dpi >= 400U ? app->dpi_draft.max_dpi : 30000U;
        uint16_t v = kc_dpi_round_step(kc_read_u16_edit(kc_t1(app, IDC_DPI_EDIT), app->dpi_draft.values[st], 50U, max_d), step, 50U, max_d);
        app->dpi_draft.values[st] = v;
        if (!app->dpi_draft.xy_independent[st]) app->dpi_draft.values_y[st] = v;
        kc_t1_sync_selected_dpi_controls(app);
        InvalidateRect(kc_t1(app, IDC_DPI_STAGE_0 + st), NULL, FALSE);
        return true;
    }
    if (id == IDC_DPI_Y_EDIT && code == EN_KILLFOCUS) {
        uint8_t st = app->selected_dpi_stage;
        if (st >= KC_M7_MAX_DPI_STAGES) return true;
        uint16_t step = app->dpi_draft.step_dpi ? app->dpi_draft.step_dpi : 50U;
        uint16_t max_d = app->dpi_draft.max_dpi >= 400U ? app->dpi_draft.max_dpi : 30000U;
        app->dpi_draft.values_y[st] = kc_dpi_round_step(
            kc_read_u16_edit(kc_t1(app, IDC_DPI_Y_EDIT), app->dpi_draft.values_y[st], 50U, max_d),
            step, 50U, max_d);
        kc_t1_sync_selected_dpi_controls(app);
        return true;
    }
    if (id == IDC_DPI_XY_CHK && code == BN_CLICKED) {
        uint8_t st = app->selected_dpi_stage;
        if (st >= KC_M7_MAX_DPI_STAGES) return true;
        bool chk = SendMessageW(kc_t1(app, IDC_DPI_XY_CHK), BM_GETCHECK, 0, 0) == BST_CHECKED;
        app->dpi_draft.xy_independent[st] = chk;
        if (!chk) {
            app->dpi_draft.values_y[st] = app->dpi_draft.values[st];
        }
        kc_t1_sync_selected_dpi_controls(app);
        return true;
    }
    if (id == IDC_DPI_APPLY && code == BN_CLICKED) {
        uint8_t st = app->selected_dpi_stage;
        if (st >= KC_M7_MAX_DPI_STAGES) return true;
        uint16_t step = app->dpi_draft.step_dpi ? app->dpi_draft.step_dpi : 50U;
        uint16_t max_d = app->dpi_draft.max_dpi >= 400U ? app->dpi_draft.max_dpi : 30000U;
        app->dpi_draft.values[st] = kc_dpi_round_step(
            kc_read_u16_edit(kc_t1(app, IDC_DPI_EDIT), app->dpi_draft.values[st], 50U, max_d),
            step, 50U, max_d);
        if (app->dpi_draft.xy_independent[st]) {
            app->dpi_draft.values_y[st] = kc_dpi_round_step(
                kc_read_u16_edit(kc_t1(app, IDC_DPI_Y_EDIT), app->dpi_draft.values_y[st], 50U, max_d),
                step, 50U, max_d);
        } else {
            app->dpi_draft.values_y[st] = app->dpi_draft.values[st];
        }

        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_SET_DPI;
        job.dpi = app->dpi_draft;
        job.bool_arg = app->dev.features.dpi_separate_support;
        job.fw_ver = app->dev.dev_info.version;
        kc_gui_enqueue_job(app, &job, L"Saving DPI settings to mouse...");
        return true;
    }
    if (id == IDC_DPI_RESET && code == BN_CLICKED) {
        if (MessageBoxW(app->hwnd,
                        L"Reset DPI stages in the active profile back to factory defaults?",
                        L"Reset DPI", MB_YESNO | MB_ICONQUESTION) == IDYES) {
            kc_gui_job_t job;
            memset(&job, 0, sizeof(job));
            job.kind = KC_JOB_RESET;
            job.bool_arg = false;
            job.u8_arg = app->dev.snap.base.profile_current;
            job.snap.base.raw_feat1 = 0x02U; /* dpi reset bit */
            kc_gui_enqueue_job(app, &job, L"Resetting DPI to defaults...");
        }
        return true;
    }
    if (id == IDC_DPI_PRESETS && code == BN_CLICKED) {
        size_t pcnt = 0U;
        const kc_m7_game_preset_t *prs = kc_m7_game_presets(&pcnt);
        if (prs && pcnt > 0U) {
            HMENU menu = CreatePopupMenu();
            for (size_t i = 0U; i < pcnt; ++i) {
                wchar_t item[96], nw[48];
                kc_gui_utf8_to_wide(prs[i].name, nw, 48U);
                _snwprintf(item, 96, L"%ls (%u DPI, %u Hz)", nw,
                           (unsigned)prs[i].dpi_stages[prs[i].active_dpi_stage],
                           (unsigned)prs[i].polling_hz);
                item[95] = L'\0';
                AppendMenuW(menu, MF_STRING, (UINT_PTR)(45000U + i), item);
            }
            RECT br;
            GetWindowRect(kc_t1(app, IDC_DPI_PRESETS), &br);
            int picked = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN,
                                             br.left, br.bottom + 2, 0, app->hwnd, NULL);
            DestroyMenu(menu);
            if (picked >= 45000 && (size_t)(picked - 45000) < pcnt) {
                const kc_m7_game_preset_t *gp = &prs[picked - 45000];
                uint16_t step = app->dpi_draft.step_dpi ? app->dpi_draft.step_dpi : 50U;
                uint16_t max_d = app->dpi_draft.max_dpi >= 400U ? app->dpi_draft.max_dpi : 30000U;
                app->dpi_draft.stage_count = KC_M7_MAX_DPI_STAGES;
                for (size_t i = 0U; i < KC_M7_MAX_DPI_STAGES; ++i) {
                    uint16_t dv = kc_dpi_round_step(gp->dpi_stages[i], step, 50U, max_d);
                    app->dpi_draft.values[i] = dv;
                    app->dpi_draft.values_y[i] = dv;
                    app->dpi_draft.xy_independent[i] = false;
                }
                for (size_t w = 0U; w < 3U; ++w) {
                    app->dpi_draft.active_stage[w] = gp->active_dpi_stage;
                }
                app->selected_dpi_stage = gp->active_dpi_stage;
                uint8_t pcode = 4U;
                if (kc_m7_polling_code_for_hz(gp->polling_hz, &pcode)) {
                    uint8_t st = app->selected_poll_stage < KC_M7_MAX_POLL_STAGES ? app->selected_poll_stage : 0U;
                    app->poll_draft.stage_codes[st] = pcode;
                    app->poll_draft.wired_codes[st] = pcode;
                    app->poll_draft.wireless_codes[st] = pcode;
                }
                app->sensor_draft.lod = gp->lod;
                app->sensor_draft.motion_sync = gp->motion_sync;
                kc_gui_perf_sync(app);
                kc_gui_job_t job;
                memset(&job, 0, sizeof(job));
                job.kind = KC_JOB_SET_DPI;
                job.dpi = app->dpi_draft;
                job.bool_arg = app->dev.features.dpi_separate_support;
                job.fw_ver = app->dev.dev_info.version;
                wchar_t msg[128], nw[48];
                kc_gui_utf8_to_wide(gp->name, nw, 48U);
                _snwprintf(msg, 128, L"Applying %ls DPI preset to mouse...", nw);
                msg[127] = L'\0';
                kc_gui_enqueue_job(app, &job, msg);
            }
        }
        return true;
    }
    if (id == IDC_DPI_DYNCURVE && code == BN_CLICKED) {
        kc_gui_open_dyn_dpi_dialog(app);
        return true;
    }

    /* Polling Rate */
    if ((id == IDC_POLL_TAB_USB || id == IDC_POLL_TAB_WL) && code == BN_CLICKED) {
        app->poll_wireless_tab = (id == IDC_POLL_TAB_WL);
        uint8_t cnt = app->poll_wireless_tab ? app->poll_draft.wireless_count : app->poll_draft.wired_count;
        if (cnt < 1U || cnt > KC_M7_MAX_POLL_STAGES) cnt = KC_M7_MAX_POLL_STAGES;
        uint8_t act = app->poll_wireless_tab ? app->poll_draft.wireless_active : app->poll_draft.wired_active;
        app->selected_poll_stage = (act < cnt) ? act : 0U;
        kc_gui_perf_sync(app);
        return true;
    }
    if (id >= IDC_POLL_STAGE_0 && id < IDC_POLL_STAGE_0 + KC_M7_MAX_POLL_STAGES && code == BN_CLICKED) {
        uint8_t st = (uint8_t)(id - IDC_POLL_STAGE_0);
        app->selected_poll_stage = st;
        if (app->dev.features.report_rate_separate_support) {
            if (app->poll_wireless_tab) app->poll_draft.wireless_active = st;
            else app->poll_draft.wired_active = st;
        } else {
            for (size_t w = 0; w < 3U; ++w) {
                app->poll_draft.active_stage[w] = st;
            }
        }
        for (int i = 0; i < (int)KC_M7_MAX_POLL_STAGES; ++i) {
            InvalidateRect(kc_t1(app, IDC_POLL_STAGE_0 + i), NULL, TRUE);
        }
        kc_t1_sync_selected_poll_combo(app);
        kc_t1_update_card_subtitles(app);
        kc_t1_invalidate_card_headers(app);
        return true;
    }
    if (id == IDC_POLL_COUNT && code == CBN_SELCHANGE) {
        int sel = (int)SendMessageW(kc_t1(app, IDC_POLL_COUNT), CB_GETCURSEL, 0, 0);
        if (sel >= 0 && sel < (int)KC_M7_MAX_POLL_STAGES) {
            uint8_t n = (uint8_t)(sel + 1);
            if (app->dev.features.report_rate_separate_support) {
                if (app->poll_wireless_tab) {
                    app->poll_draft.wireless_count = n;
                    if (app->poll_draft.wireless_active >= n) app->poll_draft.wireless_active = (uint8_t)(n - 1U);
                } else {
                    app->poll_draft.wired_count = n;
                    if (app->poll_draft.wired_active >= n) app->poll_draft.wired_active = (uint8_t)(n - 1U);
                }
                if (app->selected_poll_stage >= n) app->selected_poll_stage = (uint8_t)(n - 1U);
            } else {
                app->poll_draft.stage_count = n;
                if (app->selected_poll_stage >= n) app->selected_poll_stage = (uint8_t)(n - 1U);
                for (size_t w = 0; w < 3U; ++w) app->poll_draft.active_stage[w] = app->selected_poll_stage;
            }
            kc_gui_perf_sync(app);
        }
        return true;
    }
    if (id == IDC_POLL_HZ_CB && code == CBN_SELCHANGE) {
        uint8_t st = app->selected_poll_stage;
        if (st >= KC_M7_MAX_POLL_STAGES) return true;
        HWND cb = kc_t1(app, IDC_POLL_HZ_CB);
        int sel = (int)SendMessageW(cb, CB_GETCURSEL, 0, 0);
        if (sel >= 0) {
            uint8_t pcode = (uint8_t)SendMessageW(cb, CB_GETITEMDATA, (WPARAM)sel, 0);
            if (app->dev.features.report_rate_separate_support) {
                if (app->poll_wireless_tab) app->poll_draft.wireless_codes[st] = pcode;
                else app->poll_draft.wired_codes[st] = pcode;
            } else {
                app->poll_draft.stage_codes[st] = pcode;
            }
            InvalidateRect(kc_t1(app, IDC_POLL_STAGE_0 + st), NULL, FALSE);
            kc_t1_update_card_subtitles(app);
            kc_t1_invalidate_card_headers(app);
        }
        return true;
    }
    if (id == IDC_POLL_20K_CHK && code == BN_CLICKED) {
        bool want = SendMessageW(kc_t1(app, IDC_POLL_20K_CHK), BM_GETCHECK, 0, 0) == BST_CHECKED;
        if (want && MessageBoxW(app->hwnd,
                                L"PAW3950 20K FPS mode locks maximum sensor scan rate for ultra-low wireless motion latency, which increases battery consumption.\n\nEnable 20K FPS Competitive Mode?",
                                L"20K FPS Mode", MB_YESNO | MB_ICONQUESTION) != IDYES) {
            SendMessageW(kc_t1(app, IDC_POLL_20K_CHK), BM_SETCHECK, BST_UNCHECKED, 0);
            return true;
        }
        bool prev_20k = app->sensor_draft.fps20k;
        app->sensor_draft.fps20k = want;
        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_SET_SENSOR;
        job.sensor = app->sensor_draft;
        job.bool_arg = true;
        if (!kc_gui_enqueue_job(app, &job, L"Updating 20K FPS sensor mode...")) {
            app->sensor_draft.fps20k = prev_20k;
            SendMessageW(kc_t1(app, IDC_POLL_20K_CHK), BM_SETCHECK,
                         prev_20k ? BST_CHECKED : BST_UNCHECKED, 0);
        } else {
            kc_t1_update_card_subtitles(app);
            kc_t1_invalidate_card_headers(app);
        }
        return true;
    }
    if (id == IDC_POLL_TEST && code == BN_CLICKED) {
        kc_gui_open_hz_tester(app);
        return true;
    }
    if (id == IDC_POLL_APPLY && code == BN_CLICKED) {
        (void)wm;
        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_SET_POLLING;
        job.poll = app->poll_draft;
        job.bool_arg = app->dev.features.report_rate_separate_support;
        kc_gui_enqueue_job(app, &job, L"Saving polling rate settings...");
        return true;
    }
    if (id == IDC_POLL_RESET && code == BN_CLICKED) {
        if (MessageBoxW(app->hwnd,
                        L"Reset polling rate stages in the active profile back to factory defaults?",
                        L"Reset Polling Rate", MB_YESNO | MB_ICONQUESTION) == IDYES) {
            kc_gui_job_t job;
            memset(&job, 0, sizeof(job));
            job.kind = KC_JOB_RESET;
            job.bool_arg = false;
            job.u8_arg = app->dev.snap.base.profile_current;
            job.snap.base.raw_feat1 = 0x40U; /* reportRate reset bit */
            kc_gui_enqueue_job(app, &job, L"Resetting polling rate to defaults...");
        }
        return true;
    }

    /* Tab 2: Sensor */
    if (id == IDC_SENSOR_APPLY && code == BN_CLICKED) {
        uint8_t lod = KC_M7_LOD_0_7_MM;
        if (SendMessageW(kc_t2(app, IDC_LOD_10), BM_GETCHECK, 0, 0) == BST_CHECKED) lod = KC_M7_LOD_1_0_MM;
        else if (SendMessageW(kc_t2(app, IDC_LOD_20), BM_GETCHECK, 0, 0) == BST_CHECKED) lod = KC_M7_LOD_2_0_MM;
        app->sensor_draft.lod = lod;
        app->sensor_draft.motion_sync = SendMessageW(kc_t2(app, IDC_CHK_MOTION), BM_GETCHECK, 0, 0) == BST_CHECKED;
        app->sensor_draft.angle_snap = SendMessageW(kc_t2(app, IDC_CHK_ANGLE), BM_GETCHECK, 0, 0) == BST_CHECKED;
        app->sensor_draft.ripple = SendMessageW(kc_t2(app, IDC_CHK_RIPPLE), BM_GETCHECK, 0, 0) == BST_CHECKED;
        app->sensor_draft.scroll_reverse = SendMessageW(kc_t2(app, IDC_CHK_SCROLLREV), BM_GETCHECK, 0, 0) == BST_CHECKED;

        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_SET_SENSOR;
        job.sensor = app->sensor_draft;
        kc_gui_enqueue_job(app, &job, L"Saving sensor and LOD settings...");
        return true;
    }
    if (id == IDC_CHK_LEFTLOCK && code == BN_CLICKED) {
        app->library.left_click_lock = SendMessageW(kc_t2(app, IDC_CHK_LEFTLOCK), BM_GETCHECK, 0, 0) == BST_CHECKED;
        kc_gui_save_library(&app->library);
        return true;
    }
    if (id == IDC_WIN_MOUSE_BTN && code == BN_CLICKED) {
        ShellExecuteW(app->hwnd, L"open", L"ms-settings:mousetouchpad", NULL, NULL, SW_SHOWNORMAL);
        return true;
    }
    if (id == IDC_ANGLE_APPLY && code == BN_CLICKED) {
        wchar_t abuf[16] = L"";
        GetWindowTextW(kc_t2(app, IDC_ANGLE_EDIT), abuf, 15);
        wchar_t *end = NULL;
        long v = wcstol(abuf, &end, 10);
        if (!end || end == abuf) {
            v = (long)app->sensor_draft.angle;
        }
        if (v < -90) v = -90;
        if (v > 90) v = 90;
        app->sensor_draft.angle = (int8_t)v;
        wchar_t norm_w[16];
        _snwprintf(norm_w, 16, L"%ld", v);
        norm_w[15] = L'\0';
        SetWindowTextW(kc_t2(app, IDC_ANGLE_EDIT), norm_w);

        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_SET_ANGLE;
        job.i8_arg = (int8_t)v;
        job.bool_arg = (v != 0L);
        job.features = app->dev.features;
        kc_gui_enqueue_job(app, &job, L"Saving sensor angle calibration...");
        return true;
    }
    if (id == IDC_DEB_EDIT && code == EN_KILLFOCUS) {
        uint8_t ms = (uint8_t)kc_read_u16_edit(kc_t2(app, IDC_DEB_EDIT), app->dev.snap.base.debounce_ms, 0U, 20U);
        bool prev = app->suppressing_sync;
        app->suppressing_sync = true;
        SendMessageW(kc_t2(app, IDC_DEB_SLIDER), TBM_SETPOS, TRUE, (LPARAM)ms);
        wchar_t dbuf[16];
        _snwprintf(dbuf, 16, L"%u", (unsigned)ms);
        dbuf[15] = L'\0';
        SetWindowTextW(kc_t2(app, IDC_DEB_EDIT), dbuf);
        app->suppressing_sync = prev;
        return true;
    }
    if (id == IDC_DEB_APPLY && code == BN_CLICKED) {
        uint8_t ms = (uint8_t)kc_read_u16_edit(kc_t2(app, IDC_DEB_EDIT), app->dev.snap.base.debounce_ms, 0U, 20U);
        SendMessageW(kc_t2(app, IDC_DEB_SLIDER), TBM_SETPOS, TRUE, (LPARAM)ms);
        if (!kc_confirm_low_debounce(app->hwnd, ms)) {
            kc_gui_perf_sync(app);
            return true;
        }
        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_SET_DEBOUNCE;
        job.u8_arg = ms;
        kc_gui_enqueue_job(app, &job, L"Saving debounce time...");
        return true;
    }
    if (id == IDC_DEB_KEY_APPLY && code == BN_CLICKED) {
        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_SET_PERKEY_DEB;
        bool low_warn = false;
        uint8_t lowest = 20U;
        for (int i = 0; i < 5; ++i) {
            uint8_t v = (uint8_t)kc_read_u16_edit(kc_t2(app, IDC_DEB_KEY_0 + i), 0U, 0U, 20U);
            job.key_debounce[i] = v;
            if (v < 4U) {
                low_warn = true;
                if (v < lowest) lowest = v;
            }
        }
        if (low_warn && !kc_confirm_low_debounce(app->hwnd, lowest)) {
            kc_gui_perf_sync(app);
            return true;
        }
        kc_gui_enqueue_job(app, &job, L"Saving per-key debounce times...");
        return true;
    }
    if ((id == IDC_SCR_ENH_CHK || id == IDC_SCR_SHIFT_H || id == IDC_SCR_SW_GUARD) && code == BN_CLICKED) {
        app->library.scroll_enhance.enabled = SendMessageW(kc_t2(app, IDC_SCR_ENH_CHK), BM_GETCHECK, 0, 0) == BST_CHECKED;
        app->library.scroll_enhance.shift_hscroll = SendMessageW(kc_t2(app, IDC_SCR_SHIFT_H), BM_GETCHECK, 0, 0) == BST_CHECKED;
        app->library.scroll_enhance.sw_scroll_guard = SendMessageW(kc_t2(app, IDC_SCR_SW_GUARD), BM_GETCHECK, 0, 0) == BST_CHECKED;
        kc_gui_save_library(&app->library);
        kc_gui_notify_tray_reload();
        EnableWindow(kc_t2(app, IDC_SCR_SPD_CB), app->library.scroll_enhance.enabled);
        EnableWindow(kc_t2(app, IDC_SCR_SHIFT_H), app->library.scroll_enhance.enabled);
        kc_gui_set_status(app, L"Saved software scroll settings to tray.");
        return true;
    }
    if (id == IDC_SCR_SPD_CB && code == CBN_SELCHANGE) {
        int sel = (int)SendMessageW(kc_t2(app, IDC_SCR_SPD_CB), CB_GETCURSEL, 0, 0);
        if (sel >= 0 && sel <= 8) {
            app->library.scroll_enhance.speed_x10 = (uint8_t)(10 + sel * 5);
            kc_gui_save_library(&app->library);
            kc_gui_notify_tray_reload();
        }
        return true;
    }
    if (id == IDC_SCR_HW_GUARD && code == BN_CLICKED) {
        if (app->dev.online && app->dev.features.scroll_guard_support) {
            kc_gui_job_t job;
            memset(&job, 0, sizeof(job));
            job.kind = KC_JOB_SET_SCROLL_GUARD;
            job.u8_arg = app->dev.snap.base.profile_current;
            job.scroll_guard.enabled = SendMessageW(kc_t2(app, IDC_SCR_HW_GUARD), BM_GETCHECK, 0, 0) == BST_CHECKED;
            job.scroll_guard.window_ms = app->dev.scroll_guard.window_ms ? app->dev.scroll_guard.window_ms : 500U;
            kc_gui_enqueue_job(app, &job, L"Saving Hardware Scroll Guard...");
        }
        return true;
    }
    if (id == IDC_SCR_WL_ENH && code == BN_CLICKED) {
        if (app->dev.online && app->dev.features.wireless_enhancement_support) {
            kc_gui_job_t job;
            memset(&job, 0, sizeof(job));
            job.kind = KC_JOB_SET_WIRELESS_ENH;
            job.bool_arg = SendMessageW(kc_t2(app, IDC_SCR_WL_ENH), BM_GETCHECK, 0, 0) == BST_CHECKED;
            kc_gui_enqueue_job(app, &job, L"Saving Wireless Enhancement...");
        }
        return true;
    }
    if (id == IDC_SCR_BATT_LED && code == BN_CLICKED) {
        if (app->dev.online && app->dev.has_indication) {
            kc_gui_job_t job;
            memset(&job, 0, sizeof(job));
            job.kind = KC_JOB_SET_INDICATION;
            job.bool_arg = SendMessageW(kc_t2(app, IDC_SCR_BATT_LED), BM_GETCHECK, 0, 0) == BST_CHECKED;
            kc_gui_enqueue_job(app, &job, L"Saving Battery Indicator LED...");
        }
        return true;
    }
    if (id == IDC_SCR_APPLY && code == BN_CLICKED) {
        app->library.scroll_enhance.enabled = SendMessageW(kc_t2(app, IDC_SCR_ENH_CHK), BM_GETCHECK, 0, 0) == BST_CHECKED;
        app->library.scroll_enhance.shift_hscroll = SendMessageW(kc_t2(app, IDC_SCR_SHIFT_H), BM_GETCHECK, 0, 0) == BST_CHECKED;
        app->library.scroll_enhance.sw_scroll_guard = SendMessageW(kc_t2(app, IDC_SCR_SW_GUARD), BM_GETCHECK, 0, 0) == BST_CHECKED;
        int sel = (int)SendMessageW(kc_t2(app, IDC_SCR_SPD_CB), CB_GETCURSEL, 0, 0);
        if (sel >= 0 && sel <= 8) {
            app->library.scroll_enhance.speed_x10 = (uint8_t)(10 + sel * 5);
        }
        kc_gui_save_library(&app->library);
        kc_gui_notify_tray_reload();
        kc_gui_set_status(app, L"Saved Scroll Boost & Guard settings to tray.");
        return true;
    }
    if (id == IDC_SLEEP_EDIT && code == EN_KILLFOCUS) {
        uint8_t slp = app->dev.snap.base.sleep_minutes;
        if (slp < 1U || slp > 240U) slp = 10U;
        uint8_t mins = (uint8_t)kc_read_u16_edit(kc_t2(app, IDC_SLEEP_EDIT), slp, 1U, 240U);
        bool prev = app->suppressing_sync;
        app->suppressing_sync = true;
        SendMessageW(kc_t2(app, IDC_SLEEP_SLIDER), TBM_SETPOS, TRUE, (LPARAM)mins);
        wchar_t sbuf[16];
        _snwprintf(sbuf, 16, L"%u", (unsigned)mins);
        sbuf[15] = L'\0';
        SetWindowTextW(kc_t2(app, IDC_SLEEP_EDIT), sbuf);
        app->suppressing_sync = prev;
        return true;
    }
    if (id == IDC_SLEEP_APPLY && code == BN_CLICKED) {
        uint8_t mins = (uint8_t)kc_read_u16_edit(kc_t2(app, IDC_SLEEP_EDIT), app->dev.snap.base.sleep_minutes, 1U, 240U);
        SendMessageW(kc_t2(app, IDC_SLEEP_SLIDER), TBM_SETPOS, TRUE, (LPARAM)mins);
        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_SET_SLEEP;
        job.u8_arg = mins;
        kc_gui_enqueue_job(app, &job, L"Saving wireless sleep timer...");
        return true;
    }
    if (id == IDC_PAIR_APPLY && code == BN_CLICKED) {
        uint8_t mask = 0U;
        for (int i = 0; i < 5; ++i) {
            if (SendMessageW(kc_t2(app, IDC_PAIR_CHK_0 + i), BM_GETCHECK, 0, 0) == BST_CHECKED) {
                mask |= (uint8_t)(1U << i);
            }
        }
        size_t bits = kc_m7_popcount_u8(mask);
        if (bits < 1U || bits > 3U) {
            MessageBoxW(app->hwnd, L"Select between 1 and 3 buttons for the wireless pairing combo.",
                        L"Invalid Pair Key Selection", MB_OK | MB_ICONWARNING);
            return true;
        }
        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_SET_PAIR_KEYS;
        job.u8_arg = mask;
        job.u8_arg2 = (app->dev.snap.pair_keys.hold_sec > 0U) ? app->dev.snap.pair_keys.hold_sec : 3U;
        kc_gui_enqueue_job(app, &job, L"Saving wireless pair key combo...");
        return true;
    }
    if (id == IDC_FACTORY_RESET && code == BN_CLICKED) {
        if (MessageBoxW(app->hwnd,
                        L"Factory reset will restore ALL onboard profiles, DPI stages, polling rates, button bindings, and macros on the Keychron M7 8K back to factory defaults.\n\nProceed with Factory Reset?",
                        L"Confirm Factory Reset",
                        MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES) {
            kc_gui_job_t job;
            memset(&job, 0, sizeof(job));
            job.kind = KC_JOB_RESET;
            job.bool_arg = true;
            kc_gui_enqueue_job(app, &job, L"Performing factory reset on mouse...");
        }
        return true;
    }
    if (id == IDC_BATT_HIST_BTN && code == BN_CLICKED) {
        kc_gui_open_batt_history(app);
        return true;
    }
    return false;
}

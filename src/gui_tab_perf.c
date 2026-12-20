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

static void kc_t1_update_card_subtitles(kc_gui_app_t *app) {
    if (!app || app->page_card_count[0] < 2) {
        return;
    }
    bool on = app->dev.online;
    uint16_t max_d = (on && app->dpi_draft.max_dpi >= 400U) ? app->dpi_draft.max_dpi : 30000U;
    if (app->subtab_perf == 0) {
        uint8_t dcnt = (app->dpi_draft.stage_count >= 1U && app->dpi_draft.stage_count <= KC_M7_MAX_DPI_STAGES)
            ? app->dpi_draft.stage_count : KC_M7_MAX_DPI_STAGES;
        _snwprintf(app->page_cards[0][0].subtitle, 64, L"%u %ls", (unsigned)dcnt, (dcnt == 1U) ? L"stage" : L"stages");
        app->page_cards[0][0].subtitle[63] = L'\0';
        _snwprintf(app->page_cards[0][1].subtitle, 64, L"50 \x2013 %u DPI", (unsigned)max_d);
        app->page_cards[0][1].subtitle[63] = L'\0';
    } else {
        const wchar_t *base_s = (on && app->dev.features.report_rate_separate_support)
            ? L"Wired & 2.4G"
            : L"Up to 8000 Hz";
        wcsncpy(app->page_cards[0][0].subtitle, base_s, 63);
        app->page_cards[0][0].subtitle[63] = L'\0';
        wcsncpy(app->page_cards[0][1].subtitle,
                (on && app->sensor_draft.fps20k) ? L"20K FPS Active" : L"Standard",
                63);
        app->page_cards[0][1].subtitle[63] = L'\0';
    }
}

static void kc_t1_apply_subtab_vis(const kc_gui_app_t *app) {
    if (!app || !app->tab_pages[0]) return;
    int s0 = (app->subtab_perf == 0) ? SW_SHOW : SW_HIDE;
    int s1 = (app->subtab_perf == 1) ? SW_SHOW : SW_HIDE;
    bool xy_sup = (app->subtab_perf == 0) && app->dev.features.dpi_separate_support;
    bool sep_p = (app->subtab_perf == 1) && app->dev.features.report_rate_separate_support;

    kc_theme_set_seg_active(kc_t1(app, IDC_SEG_T1_DPI), app->subtab_perf == 0);
    kc_theme_set_seg_active(kc_t1(app, IDC_SEG_T1_POLL), app->subtab_perf == 1);

    ShowWindow(kc_t1(app, 901), s0);
    ShowWindow(kc_t1(app, IDC_DPI_COUNT), s0);
    ShowWindow(kc_t1(app, 903), s0);
    for (int i = 0; i < 4; ++i) ShowWindow(kc_t1(app, IDC_DPI_PRESET_0 + i), s0);
    for (int i = 0; i < (int)KC_M7_MAX_DPI_STAGES; ++i) ShowWindow(kc_t1(app, IDC_DPI_STAGE_0 + i), s0);
    ShowWindow(kc_t1(app, 902), s0);
    ShowWindow(kc_t1(app, IDC_DPI_SLIDER), s0);
    ShowWindow(kc_t1(app, IDC_DPI_EDIT), s0);
    ShowWindow(kc_t1(app, IDC_DPI_SUB), s0);
    ShowWindow(kc_t1(app, IDC_DPI_ADD), s0);
    ShowWindow(kc_t1(app, IDC_DPI_XY_CHK), xy_sup ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t1(app, IDC_DPI_Y_SLIDER), xy_sup ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t1(app, IDC_DPI_Y_EDIT), xy_sup ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t1(app, IDC_DPI_APPLY), s0);
    ShowWindow(kc_t1(app, IDC_DPI_RESET), s0);
    ShowWindow(kc_t1(app, IDC_DPI_PRESETS), s0);
    ShowWindow(kc_t1(app, IDC_DPI_DYNCURVE), s0);

    ShowWindow(kc_t1(app, 911), s1);
    ShowWindow(kc_t1(app, IDC_POLL_COUNT), s1);
    ShowWindow(kc_t1(app, IDC_POLL_TAB_USB), sep_p ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t1(app, IDC_POLL_TAB_WL), sep_p ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t1(app, IDC_POLL_CHART), s1);
    for (int i = 0; i < (int)KC_M7_MAX_POLL_STAGES; ++i) ShowWindow(kc_t1(app, IDC_POLL_STAGE_0 + i), s1);
    ShowWindow(kc_t1(app, 912), s1);
    ShowWindow(kc_t1(app, IDC_POLL_HZ_CB), s1);
    ShowWindow(kc_t1(app, IDC_POLL_MODE_STD), s1);
    ShowWindow(kc_t1(app, IDC_POLL_MODE_20K), s1);
    ShowWindow(kc_t1(app, IDC_POLL_APPLY), s1);
    ShowWindow(kc_t1(app, IDC_POLL_RESET), s1);
    ShowWindow(kc_t1(app, IDC_POLL_TEST), s1);
}

static void kc_t2_apply_subtab_vis(const kc_gui_app_t *app) {
    if (!app || !app->tab_pages[1]) return;
    int s0 = (app->subtab_sensor == 0) ? SW_SHOW : SW_HIDE;
    int s1 = (app->subtab_sensor == 1) ? SW_SHOW : SW_HIDE;
    int s2 = (app->subtab_sensor == 2) ? SW_SHOW : SW_HIDE;
    int s3 = (app->subtab_sensor == 3) ? SW_SHOW : SW_HIDE;
    bool ang_sup = (app->subtab_sensor == 0) && app->dev.online && app->dev.features.angle_support;

    kc_theme_set_seg_active(kc_t2(app, IDC_SEG_T2_SENS), app->subtab_sensor == 0);
    kc_theme_set_seg_active(kc_t2(app, IDC_SEG_T2_DEB), app->subtab_sensor == 1);
    kc_theme_set_seg_active(kc_t2(app, IDC_SEG_T2_PWR), app->subtab_sensor == 2);
    kc_theme_set_seg_active(kc_t2(app, IDC_SEG_T2_PAIR), app->subtab_sensor == 3);

    ShowWindow(kc_t2(app, 921), s0);
    ShowWindow(kc_t2(app, IDC_LOD_07), s0);
    ShowWindow(kc_t2(app, IDC_LOD_10), s0);
    ShowWindow(kc_t2(app, IDC_LOD_20), s0);
    ShowWindow(kc_t2(app, IDC_CHK_MOTION), s0);
    ShowWindow(kc_t2(app, IDC_CHK_ANGLE), s0);
    ShowWindow(kc_t2(app, IDC_CHK_RIPPLE), s0);
    ShowWindow(kc_t2(app, IDC_CHK_SCROLLREV), s0);
    ShowWindow(kc_t2(app, IDC_SENSOR_APPLY), s0);
    ShowWindow(kc_t2(app, IDC_WIN_MOUSE_BTN), s0);
    ShowWindow(kc_t2(app, IDC_ANGLE_LBL), ang_sup ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t2(app, IDC_ANGLE_EDIT), ang_sup ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t2(app, IDC_ANGLE_APPLY), ang_sup ? SW_SHOW : SW_HIDE);

    ShowWindow(kc_t2(app, IDC_CHK_LEFTLOCK), s0);
    ShowWindow(kc_t2(app, IDC_PERF_LOCK_HINT), s0);
    ShowWindow(kc_t2(app, IDC_SCR_GUARD_LBL), s0);
    ShowWindow(kc_t2(app, IDC_SCR_ENH_CHK), s0);
    ShowWindow(kc_t2(app, IDC_SCR_SPD_CB), s0);
    ShowWindow(kc_t2(app, IDC_SCR_SHIFT_H), s0);
    ShowWindow(kc_t2(app, IDC_SCR_SW_GUARD), s0);
    ShowWindow(kc_t2(app, IDC_SCR_HW_GUARD), s0);
    ShowWindow(kc_t2(app, IDC_SCR_APPLY), s0);

    ShowWindow(kc_t2(app, 931), s1);
    ShowWindow(kc_t2(app, IDC_DEB_SLIDER), s1);
    ShowWindow(kc_t2(app, IDC_DEB_EDIT), s1);
    ShowWindow(kc_t2(app, IDC_DEB_APPLY), s1);
    ShowWindow(kc_t2(app, 937), s1);
    for (int i = 0; i < 5; ++i) {
        ShowWindow(kc_t2(app, 932 + i), s1);
        ShowWindow(kc_t2(app, IDC_DEB_KEY_0 + i), s1);
    }
    ShowWindow(kc_t2(app, IDC_DEB_KEY_APPLY), s1);

    ShowWindow(kc_t2(app, 941), s2);
    ShowWindow(kc_t2(app, IDC_SLEEP_SLIDER), s2);
    ShowWindow(kc_t2(app, IDC_SLEEP_EDIT), s2);
    ShowWindow(kc_t2(app, IDC_SLEEP_APPLY), s2);
    ShowWindow(kc_t2(app, IDC_SCR_WL_ENH), s2);
    ShowWindow(kc_t2(app, IDC_SCR_BATT_LED), s2);
    ShowWindow(kc_t2(app, IDC_BATT_HIST_BTN), s2);

    ShowWindow(kc_t2(app, 942), s3);
    for (int i = 0; i < 5; ++i) ShowWindow(kc_t2(app, IDC_PAIR_CHK_0 + i), s3);
    ShowWindow(kc_t2(app, IDC_PAIR_APPLY), s3);
    ShowWindow(kc_t2(app, IDC_FACTORY_RESET), s3);
    ShowWindow(kc_t2(app, IDC_PERF_FACTORY_DESC), s3);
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

static void kc_t1_refresh_hz_combo(const kc_gui_app_t *app) {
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
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"DPI Settings", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T1_DPI), app, KC_BTN_SEG);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Polling Rate", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T1_POLL), app, KC_BTN_SEG);
    kc_mk_ctrl(p0, hi, fui, L"STATIC", L"Stages:", 0, 0, 901);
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
    HWND ed_dpi = kc_mk_ctrl(p0, hi, app->font_title, L"EDIT", L"1600", ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 0, IDC_DPI_EDIT);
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

    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fb, L"BUTTON", L"Apply DPI", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DPI_APPLY),
                           app, KC_BTN_PRIMARY);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Reset Defaults", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DPI_RESET),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Game Presets...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DPI_PRESETS),
                           app, KC_BTN_SECONDARY);

    /* Polling Rate Controls */
    kc_mk_ctrl(p0, hi, fui, L"STATIC", L"Stages:", 0, 0, 911);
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

    kc_mk_ctrl(p0, hi, fui, L"STATIC", L"", SS_OWNERDRAW, 0, IDC_POLL_CHART);
    HWND m_std = kc_mk_ctrl(p0, hi, fb, L"BUTTON", L"Standard Mode", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_POLL_MODE_STD);
    HWND m_20k = kc_mk_ctrl(p0, hi, fb, L"BUTTON", L"20K FPS Mode", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_POLL_MODE_20K);
    kc_theme_attach_hover(m_std);
    kc_theme_attach_hover(m_20k);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fb, L"BUTTON", L"Apply Polling Rate", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_POLL_APPLY),
                           app, KC_BTN_PRIMARY);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Reset Defaults", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_POLL_RESET),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Live Hz && Click Tester...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_POLL_TEST),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk_ctrl(p0, hi, fui, L"BUTTON", L"Dynamic Curve...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DPI_DYNCURVE),
                           app, KC_BTN_SECONDARY);

    /* ---- Tab 2: Sensor & Power ---- */
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Sensor & Scroll", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T2_SENS), app, KC_BTN_SEG);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Debounce", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T2_DEB), app, KC_BTN_SEG);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Power & Sleep", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T2_PWR), app, KC_BTN_SEG);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Pairing & Reset", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T2_PAIR), app, KC_BTN_SEG);
    kc_mk_ctrl(p1, hi, app->font_small, L"STATIC",
               L"Prevents accidentally unmapping or overwriting primary Left Click.",
               SS_NOPREFIX, 0, IDC_PERF_LOCK_HINT);
    kc_mk_ctrl(p1, hi, fui, L"STATIC", L"Lift-Off Distance (LOD):", 0, 0, 921);
    HWND l07 = kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"0.7 mm (Low)", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 0, IDC_LOD_07);
    HWND l10 = kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"1.0 mm (Med)", BS_AUTORADIOBUTTON | WS_TABSTOP, 0, IDC_LOD_10);
    HWND l20 = kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"2.0 mm (High)", BS_AUTORADIOBUTTON | WS_TABSTOP, 0, IDC_LOD_20);
    kc_theme_attach_toggle(l07, app);
    kc_theme_attach_toggle(l10, app);
    kc_theme_attach_toggle(l20, app);

    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Motion Sync", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_MOTION), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Angle Snapping", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_ANGLE), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Ripple Control (>1800 DPI)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_RIPPLE), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Reverse Scroll Direction", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_SCROLLREV), app);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fb, L"BUTTON", L"Apply Sensor Settings", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SENSOR_APPLY),
                           app, KC_BTN_PRIMARY);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Lock Left Click", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_CHK_LEFTLOCK), app);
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
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fb, L"BUTTON", L"Apply", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_DEB_APPLY),
                           app, KC_BTN_TONAL);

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
    kc_mk_ctrl(p1, hi, fui, L"STATIC", L"Scroll Enhancements:", SS_NOPREFIX, 0, IDC_SCR_GUARD_LBL);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Scroll Boost", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_SCR_ENH_CHK), app);
    HWND cb_spd = kc_mk_ctrl(p1, hi, fui, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, IDC_SCR_SPD_CB);
    kc_theme_attach_combo(cb_spd, app);
    static const wchar_t *k_spd_lbls[9] = {L"1.0x", L"1.5x", L"2.0x", L"2.5x", L"3.0x", L"3.5x", L"4.0x", L"4.5x", L"5.0x"};
    for (int i = 0; i < 9; ++i) {
        SendMessageW(cb_spd, CB_ADDSTRING, 0, (LPARAM)k_spd_lbls[i]);
    }
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Shift+Wheel H.", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_SCR_SHIFT_H), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"SW Scroll Guard", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_SCR_SW_GUARD), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"HW Scroll Guard", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_SCR_HW_GUARD), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"RF Boost", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_SCR_WL_ENH), app);
    kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Battery LED", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_SCR_BATT_LED), app);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fb, L"BUTTON", L"Apply Scroll Settings", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SCR_APPLY),
                           app, KC_BTN_TONAL);

    /* Sleep, Wireless Pairing & Reset */
    kc_mk_ctrl(p1, hi, fui, L"STATIC", L"Sleep Timer (1 - 240 min):", 0, 0, 941);
    HWND sl_slp = kc_mk_ctrl(p1, hi, fui, TRACKBAR_CLASSW, L"", TBS_NOTICKS | WS_TABSTOP, 0, IDC_SLEEP_SLIDER);
    SendMessageW(sl_slp, TBM_SETRANGE, TRUE, MAKELPARAM(1, 240));
    kc_theme_attach_slider(sl_slp, app);
    HWND ed_slp = kc_mk_ctrl(p1, hi, fb, L"EDIT", L"10", ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_SLEEP_EDIT);
    kc_theme_attach_edit(ed_slp, app);
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fb, L"BUTTON", L"Apply", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SLEEP_APPLY),
                           app, KC_BTN_TONAL);

    kc_mk_ctrl(p1, hi, fui, L"STATIC", L"Pair Combo (1-3 keys, hold 3s):", 0, 0, 942);
    static const wchar_t *k_pair_names[5] = {L"Left", L"Middle", L"Right", L"Fwd", L"Back"};
    for (int i = 0; i < 5; ++i) {
        kc_theme_attach_toggle(kc_mk_ctrl(p1, hi, fui, L"BUTTON", k_pair_names[i], BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_PAIR_CHK_0 + i), app);
    }
    kc_theme_attach_button(kc_mk_ctrl(p1, hi, fui, L"BUTTON", L"Apply", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_PAIR_APPLY),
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
    int m = kc_scale(app, 18);
    int cgap = kc_scale(app, 14);
    int inner_w = w - 2 * m;
    int min_iw = kc_scale(app, 320);
    if (inner_w < min_iw) inner_w = min_iw;

    int seg_y = kc_scale(app, 12);
    int seg_h = kc_scale(app, 36);
    int seg_pad = kc_scale(app, 4);
    int content_y = seg_y + seg_h + kc_scale(app, 14);
    int content_h = h - content_y - kc_scale(app, 14);
    if (content_h < kc_scale(app, 360)) content_h = kc_scale(app, 360);

    /* ---- Tab 1: Segmented Pill Sub-Tabs ---- */
    int t1_bw = kc_scale(app, 128);
    int t1_tw = t1_bw * 2 + seg_pad * 2 + kc_scale(app, 4);
    app->page_has_seg_track[0] = true;
    app->page_seg_in_card[0] = false;
    app->page_seg_track[0] = (RECT){m, seg_y, m + t1_tw, seg_y + seg_h};
    MoveWindow(kc_t1(app, IDC_SEG_T1_DPI), m + seg_pad, seg_y + seg_pad, t1_bw, seg_h - seg_pad * 2, TRUE);
    MoveWindow(kc_t1(app, IDC_SEG_T1_POLL), m + seg_pad + t1_bw + kc_scale(app, 4), seg_y + seg_pad, t1_bw, seg_h - seg_pad * 2, TRUE);

    app->page_card_count[0] = 2;

    if (app->subtab_perf == 0) {
        /* DPI Settings: 31% vertical stages list + 69% spacious sensitivity card */
        int lw = (inner_w * 31) / 100;
        if (lw < kc_scale(app, 236)) lw = kc_scale(app, 236);
        if (lw > kc_scale(app, 320)) lw = kc_scale(app, 320);
        int rx0 = m + lw + cgap;
        int rw = inner_w - lw - cgap;
        int card_h = content_h;
        if (card_h > kc_scale(app, 490)) card_h = kc_scale(app, 490);

        app->page_cards[0][0].rc = (RECT){m, content_y, m + lw, content_y + card_h};
        wcsncpy(app->page_cards[0][0].title, L"DPI Stages", 95);
        app->page_cards[0][0].title[95] = L'\0';
        app->page_cards[0][1].rc = (RECT){rx0, content_y, rx0 + rw, content_y + card_h};
        wcsncpy(app->page_cards[0][1].title, L"Sensitivity", 95);
        app->page_cards[0][1].title[95] = L'\0';

        int lx = m + kc_scale(app, 16);
        int lcw = lw - kc_scale(app, 32);
        int ly = content_y + kc_scale(app, 50);
        MoveWindow(kc_t1(app, 901), lx, ly + kc_scale(app, 4), kc_scale(app, 54), kc_scale(app, 20), TRUE);
        MoveWindow(kc_t1(app, IDC_DPI_COUNT), lx + kc_scale(app, 58), ly, kc_scale(app, 64), kc_scale(app, 160), TRUE);

        ly += kc_scale(app, 38);
        int pgap = kc_scale(app, 8);
        int avail_p = (content_y + card_h - kc_scale(app, 16)) - ly - 4 * pgap;
        int pill_h = avail_p / 5;
        if (pill_h > kc_scale(app, 64)) pill_h = kc_scale(app, 64);
        if (pill_h < kc_scale(app, 44)) pill_h = kc_scale(app, 44);
        for (int i = 0; i < (int)KC_M7_MAX_DPI_STAGES; ++i) {
            MoveWindow(kc_t1(app, IDC_DPI_STAGE_0 + i), lx, ly + i * (pill_h + pgap), lcw, pill_h, TRUE);
        }

        int rx = rx0 + kc_scale(app, 24);
        int rcw = rw - kc_scale(app, 48);
        int mid_cx = rx + rcw / 2;

        /* Hero centered stepper (-50  1600  +50) */
        int hero_y = content_y + kc_scale(app, 84);
        int step_w = kc_scale(app, 54);
        int ed_w = kc_scale(app, 114);
        int ed_h = kc_scale(app, 34);
        int step_gap = kc_scale(app, 10);
        int grp_w = step_w * 2 + ed_w + step_gap * 2;
        int gx = mid_cx - grp_w / 2;
        MoveWindow(kc_t1(app, IDC_DPI_SUB), gx, hero_y, step_w, ed_h, TRUE);
        MoveWindow(kc_t1(app, IDC_DPI_EDIT), gx + step_w + step_gap, hero_y, ed_w, ed_h, TRUE);
        MoveWindow(kc_t1(app, IDC_DPI_ADD), gx + step_w + ed_w + step_gap * 2, hero_y, step_w, ed_h, TRUE);

        /* Subtle Quick DPI chips centered underneath */
        int qy = hero_y + ed_h + kc_scale(app, 18);
        int pre_w = kc_scale(app, 58);
        int pre_gap = kc_scale(app, 8);
        int pre_lbl_w = kc_scale(app, 68);
        int pre_tot = pre_lbl_w + 4 * pre_w + 3 * pre_gap;
        int qx = mid_cx - pre_tot / 2;
        MoveWindow(kc_t1(app, 903), qx, qy + kc_scale(app, 4), pre_lbl_w, kc_scale(app, 20), TRUE);
        qx += pre_lbl_w;
        for (int i = 0; i < 4; ++i) {
            MoveWindow(kc_t1(app, IDC_DPI_PRESET_0 + i), qx + i * (pre_w + pre_gap), qy, pre_w, kc_scale(app, 26), TRUE);
        }

        /* Wide 2x AA DPI slider */
        int sy = qy + kc_scale(app, 52);
        MoveWindow(kc_t1(app, 902), rx, sy - kc_scale(app, 22), kc_scale(app, 180), kc_scale(app, 18), TRUE);
        MoveWindow(kc_t1(app, IDC_DPI_SLIDER), rx, sy, rcw, kc_scale(app, 44), TRUE);

        {
            int xyy = sy + kc_scale(app, 62);
            int yed_w = kc_scale(app, 84);
            MoveWindow(kc_t1(app, IDC_DPI_XY_CHK), rx, xyy + kc_scale(app, 3), kc_scale(app, 178), kc_scale(app, 22), TRUE);
            MoveWindow(kc_t1(app, IDC_DPI_Y_SLIDER), rx + kc_scale(app, 186), xyy, rcw - kc_scale(app, 186) - yed_w - kc_scale(app, 10), kc_scale(app, 28), TRUE);
            MoveWindow(kc_t1(app, IDC_DPI_Y_EDIT), rx + rcw - yed_w, xyy + kc_scale(app, 1), yed_w, kc_scale(app, 26), TRUE);
        }

        /* Clean bottom footer */
        int aby = content_y + card_h - kc_scale(app, 48);
        int ab_gap = kc_scale(app, 8);
        int b_app_w = kc_scale(app, 118);
        int b_rst_w = kc_scale(app, 126);
        int b_pre_w = kc_scale(app, 124);
        int b_dyn_w = kc_scale(app, 128);
        int tot = b_app_w + b_rst_w + b_pre_w + b_dyn_w + 3 * ab_gap;
        if (tot > rcw) {
            int av = rcw - 3 * ab_gap;
            int sb = b_app_w + b_rst_w + b_pre_w + b_dyn_w;
            b_app_w = (b_app_w * av) / sb;
            b_rst_w = (b_rst_w * av) / sb;
            b_pre_w = (b_pre_w * av) / sb;
            b_dyn_w = av - b_app_w - b_rst_w - b_pre_w;
        }
        int ax = rx;
        MoveWindow(kc_t1(app, IDC_DPI_APPLY), ax, aby, b_app_w, kc_scale(app, 32), TRUE); ax += b_app_w + ab_gap;
        MoveWindow(kc_t1(app, IDC_DPI_RESET), ax, aby, b_rst_w, kc_scale(app, 32), TRUE); ax += b_rst_w + ab_gap;
        MoveWindow(kc_t1(app, IDC_DPI_PRESETS), ax, aby, b_pre_w, kc_scale(app, 32), TRUE); ax += b_pre_w + ab_gap;
        MoveWindow(kc_t1(app, IDC_DPI_DYNCURVE), ax, aby, b_dyn_w, kc_scale(app, 32), TRUE);
    } else {
        /* Polling Rate: 68% ascending chart + stage tiles | 32% Standard / 20K mode cards */
        int lw = (inner_w * 68) / 100;
        int rx0 = m + lw + cgap;
        int rw = inner_w - lw - cgap;
        int card_h = content_h;
        if (card_h > kc_scale(app, 490)) card_h = kc_scale(app, 490);

        app->page_cards[0][0].rc = (RECT){m, content_y, m + lw, content_y + card_h};
        wcsncpy(app->page_cards[0][0].title, L"Polling Rate", 95);
        app->page_cards[0][0].title[95] = L'\0';
        app->page_cards[0][1].rc = (RECT){rx0, content_y, rx0 + rw, content_y + card_h};
        wcsncpy(app->page_cards[0][1].title, L"Sensor Scan Mode", 95);
        app->page_cards[0][1].title[95] = L'\0';

        int lx = m + kc_scale(app, 18);
        int lcw = lw - kc_scale(app, 36);
        int ly = content_y + kc_scale(app, 50);

        MoveWindow(kc_t1(app, 911), lx, ly + kc_scale(app, 4), kc_scale(app, 52), kc_scale(app, 20), TRUE);
        MoveWindow(kc_t1(app, IDC_POLL_COUNT), lx + kc_scale(app, 56), ly, kc_scale(app, 60), kc_scale(app, 170), TRUE);
        int chart_y = ly + kc_scale(app, 42);
        if (lcw >= kc_scale(app, 582)) {
            MoveWindow(kc_t1(app, IDC_POLL_TAB_USB), lx + kc_scale(app, 132), ly + kc_scale(app, 2), kc_scale(app, 92), kc_scale(app, 24), TRUE);
            MoveWindow(kc_t1(app, IDC_POLL_TAB_WL), lx + kc_scale(app, 228), ly + kc_scale(app, 2), kc_scale(app, 108), kc_scale(app, 24), TRUE);
        } else {
            bool sep_p = app->dev.features.report_rate_separate_support;
            MoveWindow(kc_t1(app, IDC_POLL_TAB_USB), lx, ly + kc_scale(app, 32), kc_scale(app, 98), kc_scale(app, 24), TRUE);
            MoveWindow(kc_t1(app, IDC_POLL_TAB_WL), lx + kc_scale(app, 108), ly + kc_scale(app, 32), kc_scale(app, 118), kc_scale(app, 24), TRUE);
            if (sep_p) {
                chart_y = ly + kc_scale(app, 64);
            }
        }
        int cb_hz_w = kc_scale(app, 108);
        MoveWindow(kc_t1(app, 912), lx + lcw - cb_hz_w - kc_scale(app, 114), ly + kc_scale(app, 4), kc_scale(app, 108), kc_scale(app, 20), TRUE);
        MoveWindow(kc_t1(app, IDC_POLL_HZ_CB), lx + lcw - cb_hz_w, ly, cb_hz_w, kc_scale(app, 190), TRUE);

        int pay = content_y + card_h - kc_scale(app, 48);
        int tile_h = kc_scale(app, 62);
        int tile_y = pay - tile_h - kc_scale(app, 24);
        int chart_h = tile_y - chart_y - kc_scale(app, 8);
        if (chart_h < kc_scale(app, 120)) chart_h = kc_scale(app, 120);
        MoveWindow(kc_t1(app, IDC_POLL_CHART), lx, chart_y, lcw, chart_h, TRUE);

        int pgap = kc_scale(app, 8);
        int ppill_w = (lcw - 5 * pgap) / 6;
        for (int i = 0; i < (int)KC_M7_MAX_POLL_STAGES; ++i) {
            MoveWindow(kc_t1(app, IDC_POLL_STAGE_0 + i), lx + i * (ppill_w + pgap), tile_y, ppill_w, tile_h, TRUE);
        }

        int pb1 = kc_scale(app, 166);
        int pb2 = kc_scale(app, 134);
        int pb3 = kc_scale(app, 174);
        int bgap = kc_scale(app, 8);
        if (pb1 + pb2 + pb3 + 2 * bgap > lcw) {
            int av = lcw - 2 * bgap;
            int sb = pb1 + pb2 + pb3;
            pb1 = (pb1 * av) / sb;
            pb2 = (pb2 * av) / sb;
            pb3 = av - pb1 - pb2;
        }
        MoveWindow(kc_t1(app, IDC_POLL_APPLY), lx, pay, pb1, kc_scale(app, 32), TRUE);
        MoveWindow(kc_t1(app, IDC_POLL_RESET), lx + pb1 + bgap, pay, pb2, kc_scale(app, 32), TRUE);
        MoveWindow(kc_t1(app, IDC_POLL_TEST), lx + pb1 + pb2 + 2 * bgap, pay, pb3, kc_scale(app, 32), TRUE);

        /* Right card: two calm visual sampling mode cards */
        int rx = rx0 + kc_scale(app, 16);
        int rcw = rw - kc_scale(app, 32);
        int my0 = content_y + kc_scale(app, 54);
        int mh_avail = card_h - kc_scale(app, 74) - kc_scale(app, 14);
        int mode_h = mh_avail / 2;
        if (mode_h > kc_scale(app, 168)) mode_h = kc_scale(app, 168);
        if (mode_h < kc_scale(app, 118)) mode_h = kc_scale(app, 118);
        MoveWindow(kc_t1(app, IDC_POLL_MODE_STD), rx, my0, rcw, mode_h, TRUE);
        MoveWindow(kc_t1(app, IDC_POLL_MODE_20K), rx, my0 + mode_h + kc_scale(app, 14), rcw, mode_h, TRUE);
    }
    kc_t1_update_card_subtitles(app);
    kc_t1_apply_subtab_vis(app);

    /* ---- Tab 2: 4 Segmented Pill Sub-Tabs ---- */
    int t2_bw = kc_scale(app, 148);
    int t2_gap = kc_scale(app, 4);
    int t2_tw = t2_bw * 4 + t2_gap * 3 + seg_pad * 2;
    if (t2_tw > inner_w) {
        t2_bw = (inner_w - t2_gap * 3 - seg_pad * 2) / 4;
        t2_tw = t2_bw * 4 + t2_gap * 3 + seg_pad * 2;
    }
    app->page_has_seg_track[1] = true;
    app->page_seg_in_card[1] = false;
    app->page_seg_track[1] = (RECT){m, seg_y, m + t2_tw, seg_y + seg_h};
    for (int i = 0; i < 4; ++i) {
        MoveWindow(kc_t2(app, IDC_SEG_T2_SENS + i), m + seg_pad + i * (t2_bw + t2_gap),
                   seg_y + seg_pad, t2_bw, seg_h - seg_pad * 2, TRUE);
    }

    int focus_w = inner_w;
    if (focus_w > kc_scale(app, 680)) focus_w = kc_scale(app, 680);

    if (app->subtab_sensor == 0) {
        /* Sensor & Scroll: 2 calm side-by-side cards */
        int col_w = (inner_w - cgap) / 2;
        int rx0 = m + col_w + cgap;
        int card_h = content_h;
        if (card_h > kc_scale(app, 400)) card_h = kc_scale(app, 400);

        app->page_card_count[1] = 2;
        app->page_cards[1][0].rc = (RECT){m, content_y, m + col_w, content_y + card_h};
        wcsncpy(app->page_cards[1][0].title, L"Sensor & Lift-Off Distance", 95);
        app->page_cards[1][0].title[95] = L'\0';
        wcsncpy(app->page_cards[1][0].subtitle,
                !app->dev.online ? L"Offline"
                                 : (app->dev.features.fps20k_support
                                        ? (app->sensor_draft.fps20k ? L"PAW3950 \x00B7 20K FPS" : L"PAW3950")
                                        : L"Keychron Sensor"),
                63);
        app->page_cards[1][0].subtitle[63] = L'\0';

        app->page_cards[1][1].rc = (RECT){rx0, content_y, rx0 + col_w, content_y + card_h};
        wcsncpy(app->page_cards[1][1].title, L"Scroll & Safety", 95);
        wcsncpy(app->page_cards[1][1].subtitle, L"Local & Hardware", 63);

        int lx = m + kc_scale(app, 18);
        int lcw = col_w - kc_scale(app, 36);
        int ly = content_y + kc_scale(app, 52);
        MoveWindow(kc_t2(app, 921), lx, ly, kc_scale(app, 180), kc_scale(app, 18), TRUE);
        ly += kc_scale(app, 24);
        int rw3 = lcw / 3;
        MoveWindow(kc_t2(app, IDC_LOD_07), lx, ly, rw3, kc_scale(app, 24), TRUE);
        MoveWindow(kc_t2(app, IDC_LOD_10), lx + rw3, ly, rw3, kc_scale(app, 24), TRUE);
        MoveWindow(kc_t2(app, IDC_LOD_20), lx + 2 * rw3, ly, lcw - 2 * rw3, kc_scale(app, 24), TRUE);
        ly += kc_scale(app, 34);
        MoveWindow(kc_t2(app, IDC_CHK_MOTION), lx, ly, lcw, kc_scale(app, 24), TRUE); ly += kc_scale(app, 28);
        MoveWindow(kc_t2(app, IDC_CHK_ANGLE), lx, ly, lcw, kc_scale(app, 24), TRUE); ly += kc_scale(app, 28);
        MoveWindow(kc_t2(app, IDC_CHK_RIPPLE), lx, ly, lcw, kc_scale(app, 24), TRUE); ly += kc_scale(app, 28);
        MoveWindow(kc_t2(app, IDC_CHK_SCROLLREV), lx, ly, lcw, kc_scale(app, 24), TRUE); ly += kc_scale(app, 34);
        {
            int ang_lw = kc_scale(app, 166);
            int ang_ew = kc_scale(app, 50);
            int ang_bw = kc_scale(app, 98);
            MoveWindow(kc_t2(app, IDC_ANGLE_LBL), lx, ly + kc_scale(app, 3), ang_lw, kc_scale(app, 20), TRUE);
            MoveWindow(kc_t2(app, IDC_ANGLE_EDIT), lx + ang_lw + kc_scale(app, 4), ly, ang_ew, kc_scale(app, 26), TRUE);
            MoveWindow(kc_t2(app, IDC_ANGLE_APPLY), lx + ang_lw + ang_ew + kc_scale(app, 10), ly, ang_bw, kc_scale(app, 28), TRUE);
        }
        int sby = content_y + card_h - kc_scale(app, 48);
        int sb1_w = kc_scale(app, 166);
        int sb2_w = kc_scale(app, 184);
        int sbg = kc_scale(app, 8);
        if (sb1_w + sb2_w + sbg > lcw) {
            sb1_w = (lcw - sbg) * 48 / 100;
            sb2_w = lcw - sbg - sb1_w;
        }
        MoveWindow(kc_t2(app, IDC_SENSOR_APPLY), lx, sby, sb1_w, kc_scale(app, 32), TRUE);
        MoveWindow(kc_t2(app, IDC_WIN_MOUSE_BTN), lx + sb1_w + sbg, sby, sb2_w, kc_scale(app, 32), TRUE);

        int rx = rx0 + kc_scale(app, 18);
        int rcw = col_w - kc_scale(app, 36);
        int ry = content_y + kc_scale(app, 52);
        MoveWindow(kc_t2(app, IDC_CHK_LEFTLOCK), rx, ry, rcw, kc_scale(app, 24), TRUE);
        ry += kc_scale(app, 24);
        MoveWindow(kc_t2(app, IDC_PERF_LOCK_HINT), rx + kc_scale(app, 24), ry, rcw - kc_scale(app, 24), kc_scale(app, 32), TRUE);
        ry += kc_scale(app, 36);

        MoveWindow(kc_t2(app, IDC_SCR_GUARD_LBL), rx, ry, rcw, kc_scale(app, 18), TRUE);
        ry += kc_scale(app, 26);
        int spd_w = kc_scale(app, 68);
        MoveWindow(kc_t2(app, IDC_SCR_ENH_CHK), rx, ry + kc_scale(app, 2), rcw - spd_w - kc_scale(app, 10), kc_scale(app, 24), TRUE);
        MoveWindow(kc_t2(app, IDC_SCR_SPD_CB), rx + rcw - spd_w, ry, spd_w, kc_scale(app, 160), TRUE);
        ry += kc_scale(app, 34);
        MoveWindow(kc_t2(app, IDC_SCR_SHIFT_H), rx, ry, rcw, kc_scale(app, 24), TRUE);
        ry += kc_scale(app, 32);
        MoveWindow(kc_t2(app, IDC_SCR_SW_GUARD), rx, ry, rcw, kc_scale(app, 24), TRUE);
        ry += kc_scale(app, 32);
        MoveWindow(kc_t2(app, IDC_SCR_HW_GUARD), rx, ry, rcw, kc_scale(app, 24), TRUE);
        MoveWindow(kc_t2(app, IDC_SCR_APPLY), rx, sby, kc_scale(app, 168), kc_scale(app, 32), TRUE);
    } else if (app->subtab_sensor == 1) {
        /* Debounce: single focused card */
        int card_h = kc_scale(app, 290);
        app->page_card_count[1] = 1;
        app->page_cards[1][0].rc = (RECT){m, content_y, m + focus_w, content_y + card_h};
        wcsncpy(app->page_cards[1][0].title, L"Click Debounce", 95);
        wcsncpy(app->page_cards[1][0].subtitle, L"0 \x2013 20 ms", 63);

        int bx = m + kc_scale(app, 20);
        int bcw = focus_w - kc_scale(app, 40);
        int by = content_y + kc_scale(app, 54);
        MoveWindow(kc_t2(app, 931), bx, by, kc_scale(app, 200), kc_scale(app, 18), TRUE);
        by += kc_scale(app, 26);
        int db_bw = kc_scale(app, 98);
        int db_ew = kc_scale(app, 56);
        int db_sl = bcw - db_bw - db_ew - kc_scale(app, 18);
        MoveWindow(kc_t2(app, IDC_DEB_SLIDER), bx, by + kc_scale(app, 1), db_sl, kc_scale(app, 28), TRUE);
        MoveWindow(kc_t2(app, IDC_DEB_EDIT), bx + db_sl + kc_scale(app, 8), by + kc_scale(app, 2), db_ew, kc_scale(app, 26), TRUE);
        MoveWindow(kc_t2(app, IDC_DEB_APPLY), bx + bcw - db_bw, by, db_bw, kc_scale(app, 30), TRUE);

        by += kc_scale(app, 52);
        MoveWindow(kc_t2(app, 937), bx, by, kc_scale(app, 220), kc_scale(app, 18), TRUE);
        by += kc_scale(app, 26);
        int kw = bcw / 5;
        int kew = kc_scale(app, 68);
        if (kew > kw - kc_scale(app, 12)) kew = kw - kc_scale(app, 12);
        for (int i = 0; i < 5; ++i) {
            MoveWindow(kc_t2(app, 932 + i), bx + i * kw, by, kw - kc_scale(app, 6), kc_scale(app, 18), TRUE);
            MoveWindow(kc_t2(app, IDC_DEB_KEY_0 + i), bx + i * kw, by + kc_scale(app, 22), kew, kc_scale(app, 28), TRUE);
        }
        by += kc_scale(app, 66);
        MoveWindow(kc_t2(app, IDC_DEB_KEY_APPLY), bx, by, kc_scale(app, 188), kc_scale(app, 32), TRUE);
    } else if (app->subtab_sensor == 2) {
        /* Power & Sleep: single focused card */
        int card_h = kc_scale(app, 252);
        app->page_card_count[1] = 1;
        app->page_cards[1][0].rc = (RECT){m, content_y, m + focus_w, content_y + card_h};
        wcsncpy(app->page_cards[1][0].title, L"Wireless Power & Sleep", 95);
        wcsncpy(app->page_cards[1][0].subtitle, L"1 \x2013 240 min", 63);

        int bx = m + kc_scale(app, 20);
        int bcw = focus_w - kc_scale(app, 40);
        int by = content_y + kc_scale(app, 54);
        MoveWindow(kc_t2(app, 941), bx, by, kc_scale(app, 220), kc_scale(app, 18), TRUE);
        by += kc_scale(app, 26);
        int slp_bw = kc_scale(app, 98);
        int slp_ew = kc_scale(app, 60);
        int slp_sl = bcw - slp_bw - slp_ew - kc_scale(app, 18);
        MoveWindow(kc_t2(app, IDC_SLEEP_SLIDER), bx, by + kc_scale(app, 1), slp_sl, kc_scale(app, 28), TRUE);
        MoveWindow(kc_t2(app, IDC_SLEEP_EDIT), bx + slp_sl + kc_scale(app, 8), by + kc_scale(app, 2), slp_ew, kc_scale(app, 26), TRUE);
        MoveWindow(kc_t2(app, IDC_SLEEP_APPLY), bx + bcw - slp_bw, by, slp_bw, kc_scale(app, 30), TRUE);

        by += kc_scale(app, 50);
        MoveWindow(kc_t2(app, IDC_SCR_WL_ENH), bx, by, kc_scale(app, 200), kc_scale(app, 24), TRUE);
        MoveWindow(kc_t2(app, IDC_SCR_BATT_LED), bx + kc_scale(app, 220), by, kc_scale(app, 200), kc_scale(app, 24), TRUE);

        by += kc_scale(app, 48);
        MoveWindow(kc_t2(app, IDC_BATT_HIST_BTN), bx, by, kc_scale(app, 176), kc_scale(app, 32), TRUE);
    } else {
        /* Pairing & Reset: 2 clean stacked cards */
        int c1_h = kc_scale(app, 146);
        int c2_h = kc_scale(app, 134);
        int c2_y = content_y + c1_h + cgap;
        app->page_card_count[1] = 2;
        app->page_cards[1][0].rc = (RECT){m, content_y, m + focus_w, content_y + c1_h};
        wcsncpy(app->page_cards[1][0].title, L"Wireless Pairing Shortcut", 95);
        wcsncpy(app->page_cards[1][0].subtitle, L"1 \x2013 3 Keys", 63);
        app->page_cards[1][1].rc = (RECT){m, c2_y, m + focus_w, c2_y + c2_h};
        wcsncpy(app->page_cards[1][1].title, L"Factory Reset", 95);
        wcsncpy(app->page_cards[1][1].subtitle, L"All Profiles", 63);

        int bx = m + kc_scale(app, 20);
        int bcw = focus_w - kc_scale(app, 40);
        int by = content_y + kc_scale(app, 54);
        MoveWindow(kc_t2(app, 942), bx, by, bcw, kc_scale(app, 18), TRUE);
        by += kc_scale(app, 28);
        int pb_w = kc_scale(app, 98);
        int cw5 = (bcw - pb_w - kc_scale(app, 12)) / 5;
        for (int i = 0; i < 5; ++i) {
            MoveWindow(kc_t2(app, IDC_PAIR_CHK_0 + i), bx + i * cw5, by + kc_scale(app, 2), cw5 - kc_scale(app, 4), kc_scale(app, 24), TRUE);
        }
        MoveWindow(kc_t2(app, IDC_PAIR_APPLY), bx + bcw - pb_w, by, pb_w, kc_scale(app, 30), TRUE);

        int ry = c2_y + kc_scale(app, 52);
        MoveWindow(kc_t2(app, IDC_PERF_FACTORY_DESC), bx, ry, bcw, kc_scale(app, 20), TRUE);
        ry += kc_scale(app, 30);
        MoveWindow(kc_t2(app, IDC_FACTORY_RESET), bx, ry, kc_scale(app, 194), kc_scale(app, 32), TRUE);
    }
    kc_t2_apply_subtab_vis(app);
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

    EnableWindow(kc_t1(app, IDC_POLL_MODE_STD), on);
    EnableWindow(kc_t1(app, IDC_POLL_MODE_20K), on && f->fps20k_support);
    InvalidateRect(kc_t1(app, IDC_POLL_MODE_STD), NULL, FALSE);
    InvalidateRect(kc_t1(app, IDC_POLL_MODE_20K), NULL, FALSE);
    InvalidateRect(kc_t1(app, IDC_POLL_CHART), NULL, FALSE);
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
    _snwprintf(pbuf, 64, L"Pair Combo (1-3 keys, hold %us):", (unsigned)hold_s);
    SetWindowTextW(kc_t2(app, 942), pbuf);

    for (int i = 0; i < 5; ++i) {
        bool chk = ((app->dev.snap.pair_keys.mask >> i) & 1U) != 0U;
        SendMessageW(kc_t2(app, IDC_PAIR_CHK_0 + i), BM_SETCHECK, chk ? BST_CHECKED : BST_UNCHECKED, 0);
        EnableWindow(kc_t2(app, IDC_PAIR_CHK_0 + i), on && f->pair_key_support);
    }
    EnableWindow(kc_t2(app, IDC_PAIR_APPLY), on && f->pair_key_support);
    EnableWindow(kc_t2(app, IDC_FACTORY_RESET), on);

    kc_t1_update_card_subtitles(app);
    kc_t1_apply_subtab_vis(app);
    if (app->subtab_sensor == 0 && app->page_card_count[1] > 0) {
        wcsncpy(app->page_cards[1][0].subtitle,
                !on ? L"Offline"
                    : (f->fps20k_support
                           ? (app->sensor_draft.fps20k ? L"PAW3950 \x00B7 20K FPS" : L"PAW3950")
                           : L"Keychron Sensor"),
                63);
        app->page_cards[1][0].subtitle[63] = L'\0';
    }
    kc_t2_apply_subtab_vis(app);
    if (app->tab_pages[0]) InvalidateRect(app->tab_pages[0], NULL, FALSE);
    if (app->tab_pages[1]) InvalidateRect(app->tab_pages[1], NULL, FALSE);

    app->suppressing_sync = prev;
}

bool kc_gui_perf_handle_drawitem(kc_gui_app_t *app, const DRAWITEMSTRUCT *dis) {
    if (!app || !dis) {
        return false;
    }
    const kc_gui_theme_t *th = &app->theme;
    if (dis->CtlID == IDC_POLL_CHART && dis->CtlType == ODT_STATIC) {
        int w = dis->rcItem.right - dis->rcItem.left;
        int h = dis->rcItem.bottom - dis->rcItem.top;
        if (w <= 8 || h <= 8) return true;
        HDC mem = CreateCompatibleDC(dis->hDC);
        HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
        if (!mem || !bmp) {
            if (bmp) DeleteObject(bmp);
            if (mem) DeleteDC(mem);
            return true;
        }
        HGDIOBJ obmp = SelectObject(mem, bmp);
        RECT lrc = {0, 0, w, h};
        FillRect(mem, &lrc, th->br_card);

        bool sep_p = app->dev.features.report_rate_separate_support;
        uint8_t wm = app->dev.snap.base.active_work_mode < 3U ? app->dev.snap.base.active_work_mode : 0U;
        uint8_t p_cnt = sep_p ? (app->poll_wireless_tab ? app->poll_draft.wireless_count : app->poll_draft.wired_count)
                              : app->poll_draft.stage_count;
        if (p_cnt < 1U || p_cnt > KC_M7_MAX_POLL_STAGES) p_cnt = 6U;
        uint8_t sel_idx = (app->selected_poll_stage < KC_M7_MAX_POLL_STAGES) ? app->selected_poll_stage : 0U;
        (void)wm;

        int bar_gap = kc_scale(app, 8);
        int bar_w = (w - 5 * bar_gap) / 6;
        int base_y = h - kc_scale(app, 20);
        int max_bh = base_y - kc_scale(app, 8);
        if (max_bh < kc_scale(app, 24)) max_bh = kc_scale(app, 24);
        int min_bh = max_bh / 5;

        COLORREF col_stops[6] = {
            th->dark ? RGB(104, 168, 232) : RGB(84, 148, 218),
            th->dark ? RGB(114, 142, 238) : RGB(94, 124, 224),
            th->dark ? RGB(144, 122, 238) : RGB(126, 102, 224),
            th->dark ? RGB(178, 110, 212) : RGB(164, 92, 198),
            th->dark ? RGB(210, 104, 146) : RGB(196, 86, 128),
            th->dark ? RGB(232, 108, 66)  : RGB(218, 94, 52)
        };
        COLORREF dim_bg = th->dark ? RGB(44, 48, 58) : RGB(228, 232, 240);

        kc_aa2x_t aa_ch;
        if (kc_theme_aa2x_begin(&aa_ch, dis->hDC, w, h, th->bg_card)) {
            int rad = kc_scale(app, 6) * 2;
            for (int i = 0; i < 6; ++i) {
                int bx = i * (bar_w + bar_gap);
                int bh = min_bh + ((max_bh - min_bh) * i) / 5;
                int by = base_y - bh;
                bool active_slot = app->dev.online && (i < (int)p_cnt) && (i <= (int)sel_idx);
                COLORREF fill = active_slot ? col_stops[i] : dim_bg;
                HBRUSH br = CreateSolidBrush(fill);
                HPEN pen = CreatePen(PS_SOLID, 2, active_slot ? fill : th->border_card);
                HGDIOBJ ob = SelectObject(aa_ch.dc, br);
                HGDIOBJ op = SelectObject(aa_ch.dc, pen);
                RoundRect(aa_ch.dc, bx * 2, by * 2, (bx + bar_w) * 2, base_y * 2, rad, rad);
                SelectObject(aa_ch.dc, ob);
                SelectObject(aa_ch.dc, op);
                DeleteObject(br);
                DeleteObject(pen);
            }
            kc_theme_aa2x_end(&aa_ch, mem, 0, 0);
        }

        SetBkMode(mem, TRANSPARENT);
        HFONT of = (HFONT)SelectObject(mem, app->font_small);
        SetTextColor(mem, th->text_muted);
        RECT lr_o = {0, base_y + kc_scale(app, 3), w / 2, h};
        RECT lr_g = {w / 2, base_y + kc_scale(app, 3), w, h};
        DrawTextW(mem, L"Office", -1, &lr_o, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        DrawTextW(mem, L"Gaming", -1, &lr_g, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(mem, of);

        BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, obmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        return true;
    }

    if (dis->CtlType != ODT_BUTTON) {
        return false;
    }

    if (dis->CtlID == IDC_POLL_MODE_STD || dis->CtlID == IDC_POLL_MODE_20K) {
        bool is_20k_card = (dis->CtlID == IDC_POLL_MODE_20K);
        bool en = (dis->itemState & ODS_DISABLED) == 0U;
        bool hover = en && kc_theme_is_hovered(dis->hwndItem);
        bool focused = (dis->itemState & ODS_FOCUS) != 0U;
        bool active = en && (is_20k_card ? app->sensor_draft.fps20k : !app->sensor_draft.fps20k);

        int w = dis->rcItem.right - dis->rcItem.left;
        int h = dis->rcItem.bottom - dis->rcItem.top;
        if (w <= 4 || h <= 4) return true;

        HDC mem = CreateCompatibleDC(dis->hDC);
        HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
        if (!mem || !bmp) {
            if (bmp) DeleteObject(bmp);
            if (mem) DeleteDC(mem);
            return true;
        }
        HGDIOBJ obmp = SelectObject(mem, bmp);
        RECT lrc = {0, 0, w, h};
        FillRect(mem, &lrc, th->br_card);

        COLORREF bg = active ? th->accent_soft
                             : (en ? (hover ? th->bg_btn_hover : th->bg_card_alt) : th->bg_btn_disabled);
        COLORREF bd = active ? th->accent
                             : (focused ? th->border_focus : (hover ? th->border_ctrl : th->border_card));
        int rad = kc_scale(app, 10);
        kc_aa2x_t aa_m;
        if (kc_theme_aa2x_begin(&aa_m, dis->hDC, w, h, th->bg_card)) {
            HBRUSH br = CreateSolidBrush(bg);
            HPEN pen = CreatePen(PS_SOLID, active ? 4 : 2, bd);
            HGDIOBJ ob = SelectObject(aa_m.dc, br);
            HGDIOBJ op = SelectObject(aa_m.dc, pen);
            RoundRect(aa_m.dc, 2, 2, w * 2 - 2, h * 2 - 2, rad * 2, rad * 2);
            SelectObject(aa_m.dc, ob);
            SelectObject(aa_m.dc, op);
            DeleteObject(br);
            DeleteObject(pen);
            kc_theme_aa2x_end(&aa_m, mem, 0, 0);
        }

        SetBkMode(mem, TRANSPARENT);
        int pad = kc_scale(app, 14);
        int cy = h / 2;
        HFONT of = (HFONT)SelectObject(mem, app->font_section);
        SetTextColor(mem, en ? th->text_primary : th->text_muted);
        RECT tr1 = {pad, cy - kc_scale(app, 28), w - pad, cy - kc_scale(app, 4)};
        DrawTextW(mem, is_20k_card ? L"20K FPS Competitive" : L"Standard Mode",
                  -1, &tr1, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(mem, app->font_small);
        SetTextColor(mem, active ? (th->dark ? RGB(214, 198, 190) : th->text_secondary) : th->text_secondary);
        RECT tr2 = {pad, cy - kc_scale(app, 2), w - pad, h - kc_scale(app, 10)};
        DrawTextW(mem,
                  is_20k_card ? L"Max PAW3950 scan rate for lowest latency. Uses more battery."
                              : L"Smooth tracking with balanced power draw and long battery life.",
                  -1, &tr2, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(mem, of);

        if (focused && en && (dis->itemState & ODS_NOFOCUSRECT) == 0U) {
            RECT frc = {kc_scale(app, 4), kc_scale(app, 4), w - kc_scale(app, 4), h - kc_scale(app, 4)};
            DrawFocusRect(mem, &frc);
        }

        BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, obmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        return true;
    }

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

        /* Calm Keychron Launcher-style stage card: single crisp pure-color left pill */
        COLORREF bg = sel ? th->bg_card_alt
                          : (en ? (hover ? th->bg_btn_hover : th->bg_card_alt) : th->bg_btn_disabled);
        COLORREF border = sel ? (th->dark ? RGB(224, 228, 238) : th->accent)
                        : (active_hw ? th->accent_border
                                     : (focused ? th->border_focus
                                                : (hover ? th->border_ctrl : th->border_card)));
        int pen_w = (sel || focused) ? 2 : 1;
        int rad = kc_scale(app, 10);
        int pill_w = kc_scale(app, 5);
        int pill_h = kc_scale(app, 24);
        int pill_x = kc_scale(app, 12);
        int pill_y = (h - pill_h) / 2;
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
            bool white_light = (en && led.rgb[0] == 0xFFFFFFU && !th->dark);
            COLORREF bbd = white_light ? RGB(178, 178, 188) : bc;
            HBRUSH bcol = CreateSolidBrush(bc);
            HPEN bpen = CreatePen(PS_SOLID, white_light ? 2 : 1, bbd);
            ob = SelectObject(aa_p.dc, bcol);
            op = SelectObject(aa_p.dc, bpen);
            RoundRect(aa_p.dc, pill_x * 2, pill_y * 2,
                      (pill_x + pill_w) * 2, (pill_y + pill_h) * 2,
                      pill_w * 2, pill_w * 2);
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
            RECT bar = {pill_x, pill_y, pill_x + pill_w, pill_y + pill_h};
            HBRUSH bcol = CreateSolidBrush(en ? led_col : th->text_muted);
            FillRect(mem, &bar, bcol);
            DeleteObject(bcol);
        }

        SetBkMode(mem, TRANSPARENT);
        int tx = pill_x + pill_w + kc_scale(app, 10);
        int tr = w - kc_scale(app, 10);
        int mid_y = h / 2;
        wchar_t val_lbl[24];
        if (en) {
            _snwprintf(val_lbl, 24, L"%u", (unsigned)app->dpi_draft.values[i]);
            val_lbl[23] = L'\0';
        } else {
            wcsncpy(val_lbl, L"Off", 23);
            val_lbl[23] = L'\0';
        }
        HFONT of = (HFONT)SelectObject(mem, app->font_section);
        SetTextColor(mem, en ? th->text_primary : th->text_muted);
        if (active_hw) {
            RECT tr_badge = {tr - kc_scale(app, 52), 0, tr, h};
            SelectObject(mem, app->font_small);
            SetTextColor(mem, th->accent);
            DrawTextW(mem, L"Active", -1, &tr_badge, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(mem, app->font_section);
            SetTextColor(mem, en ? th->text_primary : th->text_muted);
            RECT tr_val = {tx, 0, tr_badge.left - kc_scale(app, 6), h};
            DrawTextW(mem, val_lbl, -1, &tr_val, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        } else {
            (void)mid_y;
            RECT tr_val = {tx, 0, tr, h};
            DrawTextW(mem, val_lbl, -1, &tr_val, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        SelectObject(mem, of);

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

        /* Calm polling slot tile: quiet label, bold Hz, single row of crisp pure-color LED dots */
        COLORREF bg = sel ? th->accent_soft
                          : (en ? (hover ? th->bg_btn_hover : th->bg_card_alt) : th->bg_btn_disabled);
        COLORREF border = active_hw ? th->accent
                        : (sel ? th->accent_border
                               : (focused ? th->border_focus
                                          : (hover ? th->border_ctrl
                                                   : th->border_card)));
        int pen_w = (active_hw || focused) ? 2 : 1;
        int rad = kc_scale(app, 10);
        int dot_d = kc_scale(app, 6);
        if (dot_d < 5) dot_d = 5;
        int dot_gap = kc_scale(app, 5);
        int dots_cy = h - kc_scale(app, 11);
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

            if (en) {
                int ndots = (led.count >= 1U && led.count <= KC_M7_MAX_LED_DOTS) ? (int)led.count : 1;
                int total_dw = ndots * dot_d + (ndots - 1) * dot_gap;
                int start_dx = (w - total_dw) / 2;
                int dy2 = (dots_cy - dot_d / 2) * 2;
                for (int k = 0; k < ndots; ++k) {
                    int dx2 = (start_dx + k * (dot_d + dot_gap)) * 2;
                    COLORREF sc = kc_perf_rgb24(led.rgb[k]);
                    bool white_light = (led.rgb[k] == 0xFFFFFFU && !th->dark);
                    COLORREF sbd = white_light ? RGB(178, 178, 188) : sc;
                    HBRUSH sbr = CreateSolidBrush(sc);
                    HPEN spen = CreatePen(PS_SOLID, white_light ? 2 : 1, sbd);
                    ob = SelectObject(aa_pp.dc, sbr);
                    op = SelectObject(aa_pp.dc, spen);
                    Ellipse(aa_pp.dc, dx2, dy2, dx2 + dot_d * 2, dy2 + dot_d * 2);
                    SelectObject(aa_pp.dc, ob);
                    SelectObject(aa_pp.dc, op);
                    DeleteObject(sbr);
                    DeleteObject(spen);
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
            if (en) {
                int ndots = (led.count >= 1U && led.count <= KC_M7_MAX_LED_DOTS) ? (int)led.count : 1;
                int total_dw = ndots * dot_d + (ndots - 1) * dot_gap;
                int start_dx = (w - total_dw) / 2;
                int dy = dots_cy - dot_d / 2;
                for (int k = 0; k < ndots; ++k) {
                    int dx = start_dx + k * (dot_d + dot_gap);
                    COLORREF sc = kc_perf_rgb24(led.rgb[k]);
                    HBRUSH sbr = CreateSolidBrush(sc);
                    HPEN spen = CreatePen(PS_SOLID, 1, sc);
                    ob = SelectObject(mem, sbr);
                    op = SelectObject(mem, spen);
                    Ellipse(mem, dx, dy, dx + dot_d, dy + dot_d);
                    SelectObject(mem, ob);
                    SelectObject(mem, op);
                    DeleteObject(sbr);
                    DeleteObject(spen);
                }
            }
        }

        /* Calm Keychron Launcher-style polling tile: clean Hz + pure LED dots */
        SetBkMode(mem, TRANSPARENT);
        wchar_t val_lbl[24];
        if (en) {
            _snwprintf(val_lbl, 24, L"%u Hz", (unsigned)hz);
            val_lbl[23] = L'\0';
        } else {
            wcsncpy(val_lbl, L"Off", 23);
            val_lbl[23] = L'\0';
        }
        HFONT of = (HFONT)SelectObject(mem, active_hw ? app->font_bold : app->font_ui);
        SetTextColor(mem, en ? (active_hw ? th->accent : th->text_primary) : th->text_muted);
        RECT tr_val = {4, kc_scale(app, 10), w - 4, en ? (dots_cy - dot_d) : (h - kc_scale(app, 6))};
        DrawTextW(mem, val_lbl, -1, &tr_val, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(mem, of);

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

    if ((id == IDC_SEG_T1_DPI || id == IDC_SEG_T1_POLL) && code == BN_CLICKED) {
        int next = (id == IDC_SEG_T1_POLL) ? 1 : 0;
        if (app->subtab_perf != next) {
            app->subtab_perf = next;
            RECT prc;
            GetClientRect(app->tab_pages[0], &prc);
            kc_gui_perf_layout(app, &prc);
            kc_gui_perf_sync(app);
            InvalidateRect(app->tab_pages[0], NULL, TRUE);
            kc_gui_recover_hidden_focus(app);
        }
        return true;
    }
    if (id >= IDC_SEG_T2_SENS && id <= IDC_SEG_T2_PAIR && code == BN_CLICKED) {
        int next = (int)(id - IDC_SEG_T2_SENS);
        if (app->subtab_sensor != next) {
            app->subtab_sensor = next;
            RECT prc;
            GetClientRect(app->tab_pages[1], &prc);
            kc_gui_perf_layout(app, &prc);
            kc_gui_perf_sync(app);
            InvalidateRect(app->tab_pages[1], NULL, TRUE);
            kc_gui_recover_hidden_focus(app);
        }
        return true;
    }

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
        int floor_d = (step >= 50U) ? (int)step : 50;
        int v = (int)app->dpi_draft.values[st] + ((id == IDC_DPI_ADD) ? (int)step : -(int)step);
        if (v < floor_d) v = floor_d;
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
                job.kind = KC_JOB_APPLY_PRESET;
                job.dpi = app->dpi_draft;
                job.poll = app->poll_draft;
                job.sensor = app->sensor_draft;
                job.features = app->dev.features;
                job.fw_ver = app->dev.dev_info.version;
                wchar_t msg[128], nw[48];
                kc_gui_utf8_to_wide(gp->name, nw, 48U);
                _snwprintf(msg, 128, L"Applying %ls preset (DPI, polling, LOD, Motion Sync)...", nw);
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
        InvalidateRect(kc_t1(app, IDC_POLL_CHART), NULL, FALSE);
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
            InvalidateRect(kc_t1(app, IDC_POLL_CHART), NULL, FALSE);
            kc_t1_update_card_subtitles(app);
            kc_t1_invalidate_card_headers(app);
        }
        return true;
    }
    if ((id == IDC_POLL_MODE_STD || id == IDC_POLL_MODE_20K) && code == BN_CLICKED) {
        bool want = (id == IDC_POLL_MODE_20K);
        if (want == app->sensor_draft.fps20k) {
            return true;
        }
        if (want && MessageBoxW(app->hwnd,
                                L"PAW3950 20K FPS mode locks maximum sensor scan rate for ultra-low wireless motion latency, which increases battery consumption.\n\nEnable 20K FPS Competitive Mode?",
                                L"20K FPS Mode", MB_YESNO | MB_ICONQUESTION) != IDYES) {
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
        } else {
            InvalidateRect(kc_t1(app, IDC_POLL_MODE_STD), NULL, FALSE);
            InvalidateRect(kc_t1(app, IDC_POLL_MODE_20K), NULL, FALSE);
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
        kc_gui_keys_sync(app);
        kc_gui_show_toast(app, KC_TOAST_INFO,
                          app->library.left_click_lock ? L"Left-click configuration locked."
                                                       : L"Left-click configuration unlocked.");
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
            if (!kc_gui_enqueue_job(app, &job, L"Saving Hardware Scroll Guard...")) {
                SendMessageW(kc_t2(app, IDC_SCR_HW_GUARD), BM_SETCHECK,
                             app->dev.scroll_guard.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
            }
        }
        return true;
    }
    if (id == IDC_SCR_WL_ENH && code == BN_CLICKED) {
        if (app->dev.online && app->dev.features.wireless_enhancement_support) {
            kc_gui_job_t job;
            memset(&job, 0, sizeof(job));
            job.kind = KC_JOB_SET_WIRELESS_ENH;
            job.bool_arg = SendMessageW(kc_t2(app, IDC_SCR_WL_ENH), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (!kc_gui_enqueue_job(app, &job, L"Saving Wireless Enhancement...")) {
                SendMessageW(kc_t2(app, IDC_SCR_WL_ENH), BM_SETCHECK,
                             app->dev.wireless_enhance ? BST_CHECKED : BST_UNCHECKED, 0);
            }
        }
        return true;
    }
    if (id == IDC_SCR_BATT_LED && code == BN_CLICKED) {
        if (app->dev.online && app->dev.has_indication) {
            kc_gui_job_t job;
            memset(&job, 0, sizeof(job));
            job.kind = KC_JOB_SET_INDICATION;
            job.bool_arg = SendMessageW(kc_t2(app, IDC_SCR_BATT_LED), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (!kc_gui_enqueue_job(app, &job, L"Saving Battery Indicator LED...")) {
                SendMessageW(kc_t2(app, IDC_SCR_BATT_LED), BM_SETCHECK,
                             app->dev.batt_indication ? BST_CHECKED : BST_UNCHECKED, 0);
            }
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
        kc_gui_show_toast(app, KC_TOAST_OK, L"Scroll settings saved.");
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

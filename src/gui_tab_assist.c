#include "gui_state.h"

#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HWND kc_t6(const kc_gui_app_t *app, int id) {
    return GetDlgItem(app->tab_pages[5], id);
}

static HWND kc_mk6(HWND p, HINSTANCE hi, HFONT f, const wchar_t *cls, const wchar_t *txt,
                   DWORD style, DWORD ex, int id) {
    HWND h = CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | style,
                             0, 0, 10, 10, p, (HMENU)(UINT_PTR)id, hi, NULL);
    if (h && f) SendMessageW(h, WM_SETFONT, (WPARAM)f, TRUE);
    return h;
}

static void kc_t6_fill_profile_combo(const kc_gui_app_t *app, HWND cb, uint8_t sel_idx) {
    if (!cb) return;
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    for (uint8_t i = 0U; i < KC_M7_MAX_PROFILES; ++i) {
        wchar_t pn_w[KC_M7_PROFILE_NAME_CAP] = L"";
        kc_gui_utf8_to_wide(app->library.profile_names[i], pn_w, KC_M7_PROFILE_NAME_CAP);
        wchar_t lbl[64];
        if (pn_w[0] != L'\0') {
            _snwprintf(lbl, 64, L"P%u \x2014 %ls", (unsigned)i + 1U, pn_w);
        } else {
            _snwprintf(lbl, 64, L"P%u \x2014 Profile %u", (unsigned)i + 1U, (unsigned)i + 1U);
        }
        lbl[63] = L'\0';
        int row = (int)SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)lbl);
        if (row >= 0) {
            SendMessageW(cb, CB_SETITEMDATA, (WPARAM)row, (LPARAM)i);
        }
    }
    int cur = (sel_idx < KC_M7_MAX_PROFILES) ? (int)sel_idx : 0;
    SendMessageW(cb, CB_SETCURSEL, (WPARAM)cur, 0);
}

static void kc_t6_populate_rules(kc_gui_app_t *app, int select_row) {
    HWND lv = kc_t6(app, IDC_AST_LIST);
    if (!lv) return;
    ListView_DeleteAllItems(lv);

    uint8_t n = (app->library.assist.rule_count <= KC_M7_MAX_APP_RULES)
        ? app->library.assist.rule_count : KC_M7_MAX_APP_RULES;
    for (uint8_t i = 0U; i < n; ++i) {
        const kc_m7_app_rule_t *r = &app->library.assist.rules[i];
        wchar_t exe_w[KC_M7_APP_EXE_CAP];
        kc_gui_utf8_to_wide(r->exe_name, exe_w, KC_M7_APP_EXE_CAP);

        uint8_t p = (r->profile_index < KC_M7_MAX_PROFILES) ? r->profile_index : 0U;
        wchar_t pn_w[KC_M7_PROFILE_NAME_CAP];
        kc_gui_utf8_to_wide(app->library.profile_names[p], pn_w, KC_M7_PROFILE_NAME_CAP);
        wchar_t prof_w[64];
        _snwprintf(prof_w, 64, L"P%u (%ls)", (unsigned)p + 1U, pn_w[0] ? pn_w : L"Profile");
        prof_w[63] = L'\0';

        LVITEMW item;
        memset(&item, 0, sizeof(item));
        item.mask = LVIF_TEXT;
        item.iItem = (int)i;
        item.pszText = exe_w;
        ListView_InsertItem(lv, &item);
        ListView_SetItemText(lv, (int)i, 1, prof_w);
        wchar_t state[32];
        int wins = kc_m7_assist_covered_by(&app->library.assist, i);
        if (r->enabled && wins >= 0) _snwprintf(state, 32, L"Unused, row %d wins", wins + 1);
        else wcscpy(state, r->enabled ? L"Active" : L"Paused");
        ListView_SetItemText(lv, (int)i, 2, state);
    }

    if (select_row >= 0 && select_row < (int)n) {
        ListView_SetItemState(lv, select_row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(lv, select_row, FALSE);
    }
}

typedef struct kc_enum_apps_ctx {
    char names[64][KC_M7_APP_EXE_CAP];
    size_t count;
} kc_enum_apps_ctx_t;

static BOOL CALLBACK kc_enum_windows_app_cb(HWND hwnd, LPARAM lparam) {
    kc_enum_apps_ctx_t *ctx = (kc_enum_apps_ctx_t *)lparam;
    if (!ctx || ctx->count >= 64U) {
        return FALSE;
    }
    if (!IsWindowVisible(hwnd) || GetWindowTextLengthW(hwnd) <= 0) {
        return TRUE;
    }
    DWORD pid = 0U;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0U || pid == GetCurrentProcessId()) {
        return TRUE;
    }
    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hp) {
        return TRUE;
    }
    wchar_t full[MAX_PATH];
    DWORD flen = MAX_PATH;
    bool got = QueryFullProcessImageNameW(hp, 0U, full, &flen) != FALSE;
    CloseHandle(hp);
    if (!got || flen == 0U) {
        return TRUE;
    }
    full[MAX_PATH - 1U] = L'\0';
    char u8[MAX_PATH];
    kc_gui_wide_to_utf8(full, u8, sizeof(u8));
    char norm[KC_M7_APP_EXE_CAP];
    kc_m7_assist_normalize_exe(u8, norm, sizeof(norm));
    if (norm[0] == '\0' || kc_m7_assist_is_ignored_exe(norm)) {
        return TRUE;
    }
    for (size_t i = 0U; i < ctx->count; ++i) {
        if (_stricmp(ctx->names[i], norm) == 0) {
            return TRUE;
        }
    }
    snprintf(ctx->names[ctx->count], KC_M7_APP_EXE_CAP, "%s", norm);
    ctx->count++;
    return TRUE;
}

static int kc_cmp_str_ci(const void *a, const void *b) {
    return _stricmp((const char *)a, (const char *)b);
}

void kc_gui_assist_refresh_running_apps(const kc_gui_app_t *app) {
    HWND cb = kc_t6(app, IDC_AST_RUNNING_CB);
    if (!cb) return;
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"(Pick running window...)");

    kc_enum_apps_ctx_t *ctx = (kc_enum_apps_ctx_t *)calloc(1U, sizeof(kc_enum_apps_ctx_t));
    if (ctx) {
        EnumWindows(kc_enum_windows_app_cb, (LPARAM)ctx);
        if (ctx->count > 1U) {
            qsort(ctx->names, ctx->count, KC_M7_APP_EXE_CAP, kc_cmp_str_ci);
        }
        for (size_t i = 0U; i < ctx->count; ++i) {
            wchar_t w[KC_M7_APP_EXE_CAP];
            kc_gui_utf8_to_wide(ctx->names[i], w, KC_M7_APP_EXE_CAP);
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)w);
        }
        free(ctx);
    }
    SendMessageW(cb, CB_SETCURSEL, 0, 0);
}

static void kc_t6_start_tray_exe(kc_gui_app_t *app) {
    wchar_t exe_dir[MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL, exe_dir, MAX_PATH);
    if (len == 0U || len >= MAX_PATH) return;
    wchar_t *sl = wcsrchr(exe_dir, L'\\');
    if (!sl) return;
    *sl = L'\0';

    wchar_t tray_exe[MAX_PATH];
    _snwprintf(tray_exe, MAX_PATH, L"%ls\\keychron-battery-tray.exe", exe_dir);
    tray_exe[MAX_PATH - 1U] = L'\0';
    DWORD attrs = GetFileAttributesW(tray_exe);
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0U) {
        kc_pop_message(app->hwnd,
                    L"Could not find keychron-battery-tray.exe next to keychron-mouse-gui.exe.",
                    L"Tray app not found", MB_OK | MB_ICONWARNING);
        return;
    }

    wchar_t cmd[MAX_PATH + 4];
    _snwprintf(cmd, MAX_PATH + 4, L"\"%ls\"", tray_exe);
    cmd[MAX_PATH + 3U] = L'\0';

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    memset(&pi, 0, sizeof(pi));
    if (CreateProcessW(tray_exe, cmd, NULL, NULL, FALSE, 0U, NULL, exe_dir, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        for (int w = 0; w < 12; ++w) {
            if (FindWindowW(KC_TRAY_WND_CLASS, NULL)) break;
            Sleep(50U);
        }
        kc_gui_assist_sync(app);
        kc_gui_set_status(app, L"Started background Keychron tray monitor.");
    } else {
        kc_pop_message(app->hwnd, L"Failed to launch keychron-battery-tray.exe.",
                    L"Tray app did not start", MB_OK | MB_ICONERROR);
    }
}

bool kc_gui_assist_create_page(kc_gui_app_t *app) {
    HWND p5 = app->tab_pages[5];
    HINSTANCE hi = app->hinst;
    HFONT fui = app->font_ui;
    HFONT fb = app->font_bold;

    /* Segmented Pill Sub-Tabs */
    kc_theme_attach_button(kc_mk6(p5, hi, fui, L"BUTTON", L"App Rules", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T6_RULES), app, KC_BTN_SEG);
    kc_theme_attach_button(kc_mk6(p5, hi, fui, L"BUTTON", L"Quick Launch", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T6_QL), app, KC_BTN_SEG);

    /* Card 1: Global Auto-Switch Settings & Background Tray Status */
    HWND chk_en = kc_mk6(p5, hi, fb, L"BUTTON", L"Switch profiles automatically by app",
                         BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_AST_ENABLE);
    kc_theme_attach_toggle(chk_en, app);

    kc_mk6(p5, hi, fui, L"STATIC", L"Default profile", 0, 0, IDC_AST_DEF_LBL);
    HWND cb_def = kc_mk6(p5, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_VSCROLL | WS_TABSTOP, 0, IDC_AST_DEF_PROF);
    kc_theme_attach_combo(cb_def, app);

    HWND chk_rst = kc_mk6(p5, hi, fui, L"BUTTON",
                          L"Restore default when leaving a matched app",
                          BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_AST_RESTORE);
    kc_theme_attach_toggle(chk_rst, app);

    kc_mk6(p5, hi, app->font_small, L"STATIC", L"Background tray: Checking...", 0, 0, IDC_AST_TRAY_LBL);
    kc_theme_attach_button(kc_mk6(p5, hi, fui, L"BUTTON", L"Start Tray", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AST_START_TRAY),
                           app, KC_BTN_SECONDARY);

    /* Card 2: Application Rules ListView & Editor */
    HWND lv = kc_mk6(p5, hi, fui, WC_LISTVIEWW, L"",
                     LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP,
                     0, IDC_AST_LIST);
    kc_theme_style_listview(lv, app);
    LVCOLUMNW col;
    memset(&col, 0, sizeof(col));
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.pszText = L"Application (.exe)"; col.cx = kc_scale(app, 320); ListView_InsertColumn(lv, 0, &col);
    col.pszText = L"Target Profile";     col.cx = kc_scale(app, 280); ListView_InsertColumn(lv, 1, &col);
    col.pszText = L"Status";             col.cx = kc_scale(app, 120); ListView_InsertColumn(lv, 2, &col);

    kc_mk6(p5, hi, fui, L"STATIC", L"Executable (.exe):", 0, 0, IDC_AST_EXE_LBL);
    HWND ed_exe = kc_mk6(p5, hi, fui, L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 0, IDC_AST_EXE_ED);
    SendMessageW(ed_exe, EM_SETLIMITTEXT, (WPARAM)(KC_M7_APP_EXE_CAP - 1U), 0);
    kc_theme_attach_edit(ed_exe, app);
    kc_theme_attach_button(kc_mk6(p5, hi, fui, L"BUTTON", L"Browse...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AST_BROWSE),
                           app, KC_BTN_SECONDARY);

    kc_mk6(p5, hi, fui, L"STATIC", L"Running App:", 0, 0, IDC_AST_RUN_LBL);
    HWND cb_run = kc_mk6(p5, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_VSCROLL | WS_TABSTOP, 0, IDC_AST_RUNNING_CB);
    kc_theme_attach_combo(cb_run, app);
    kc_theme_attach_button(kc_mk6(p5, hi, fui, L"BUTTON", L"Refresh", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AST_REF_APPS),
                           app, KC_BTN_SUBTLE);

    kc_mk6(p5, hi, fui, L"STATIC", L"Target Profile:", 0, 0, IDC_AST_PROF_LBL);
    HWND cb_rp = kc_mk6(p5, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_VSCROLL | WS_TABSTOP, 0, IDC_AST_RULE_PROF);
    kc_theme_attach_combo(cb_rp, app);

    kc_theme_attach_button(kc_mk6(p5, hi, fb, L"BUTTON", L"Add / Update", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AST_ADD),
                           app, KC_BTN_PRIMARY);
    kc_theme_attach_button(kc_mk6(p5, hi, fui, L"BUTTON", L"Toggle Pause", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AST_TOGGLE),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk6(p5, hi, fui, L"BUTTON", L"Remove Rule", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AST_REMOVE),
                           app, KC_BTN_DANGER);

    /* Card 3: Quick Launch Shortcuts */
    HWND lv_ql = kc_mk6(p5, hi, fui, WC_LISTVIEWW, L"",
                        LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP,
                        0, IDC_AST_QL_LIST);
    kc_theme_style_listview(lv_ql, app);
    col.pszText = L"Shortcut Name";     col.cx = kc_scale(app, 210); ListView_InsertColumn(lv_ql, 0, &col);
    col.pszText = L"App Path or URL";   col.cx = kc_scale(app, 420); ListView_InsertColumn(lv_ql, 1, &col);
    col.pszText = L"Type";              col.cx = kc_scale(app, 90);  ListView_InsertColumn(lv_ql, 2, &col);

    kc_mk6(p5, hi, fui, L"STATIC", L"Name:", 0, 0, IDC_AST_QL_NLBL);
    HWND ed_qn = kc_mk6(p5, hi, fui, L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 0, IDC_AST_QL_NAME);
    SendMessageW(ed_qn, EM_SETLIMITTEXT, 39, 0);
    kc_theme_attach_edit(ed_qn, app);

    kc_mk6(p5, hi, fui, L"STATIC", L"App / URL:", 0, 0, IDC_AST_QL_TLBL);
    HWND ed_qt = kc_mk6(p5, hi, fui, L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 0, IDC_AST_QL_TARGET);
    SendMessageW(ed_qt, EM_SETLIMITTEXT, 255, 0);
    kc_theme_attach_edit(ed_qt, app);

    kc_theme_attach_button(kc_mk6(p5, hi, fui, L"BUTTON", L"Browse...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AST_QL_BROWSE),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk6(p5, hi, fb, L"BUTTON", L"Add Shortcut", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AST_QL_ADD),
                           app, KC_BTN_TONAL);
    kc_theme_attach_button(kc_mk6(p5, hi, fui, L"BUTTON", L"Launch Now", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AST_QL_LAUNCH),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk6(p5, hi, fui, L"BUTTON", L"Remove", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AST_QL_REMOVE),
                           app, KC_BTN_DANGER);

    return true;
}

static void kc_t6_apply_subtab_vis(const kc_gui_app_t *app) {
    if (!app || !app->tab_pages[5]) return;
    int s0 = (app->subtab_assist == 0) ? SW_SHOW : SW_HIDE;
    int s1 = (app->subtab_assist == 1) ? SW_SHOW : SW_HIDE;
    bool tray_running = FindWindowW(KC_TRAY_WND_CLASS, NULL) != NULL;

    kc_theme_set_seg_active(kc_t6(app, IDC_SEG_T6_RULES), app->subtab_assist == 0);
    kc_theme_set_seg_active(kc_t6(app, IDC_SEG_T6_QL), app->subtab_assist == 1);

    ShowWindow(kc_t6(app, IDC_AST_ENABLE), s0);
    ShowWindow(kc_t6(app, IDC_AST_DEF_LBL), s0);
    ShowWindow(kc_t6(app, IDC_AST_DEF_PROF), s0);
    ShowWindow(kc_t6(app, IDC_AST_RESTORE), s0);
    ShowWindow(kc_t6(app, IDC_AST_TRAY_LBL), s0);
    ShowWindow(kc_t6(app, IDC_AST_START_TRAY), (app->subtab_assist == 0 && !tray_running) ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t6(app, IDC_AST_LIST), s0);
    ShowWindow(kc_t6(app, IDC_AST_EXE_LBL), s0);
    ShowWindow(kc_t6(app, IDC_AST_EXE_ED), s0);
    ShowWindow(kc_t6(app, IDC_AST_BROWSE), s0);
    ShowWindow(kc_t6(app, IDC_AST_RUN_LBL), s0);
    ShowWindow(kc_t6(app, IDC_AST_RUNNING_CB), s0);
    ShowWindow(kc_t6(app, IDC_AST_REF_APPS), s0);
    ShowWindow(kc_t6(app, IDC_AST_PROF_LBL), s0);
    ShowWindow(kc_t6(app, IDC_AST_RULE_PROF), s0);
    ShowWindow(kc_t6(app, IDC_AST_ADD), s0);
    ShowWindow(kc_t6(app, IDC_AST_TOGGLE), s0);
    ShowWindow(kc_t6(app, IDC_AST_REMOVE), s0);

    ShowWindow(kc_t6(app, IDC_AST_QL_LIST), s1);
    ShowWindow(kc_t6(app, IDC_AST_QL_NLBL), s1);
    ShowWindow(kc_t6(app, IDC_AST_QL_NAME), s1);
    ShowWindow(kc_t6(app, IDC_AST_QL_TLBL), s1);
    ShowWindow(kc_t6(app, IDC_AST_QL_TARGET), s1);
    ShowWindow(kc_t6(app, IDC_AST_QL_BROWSE), s1);
    ShowWindow(kc_t6(app, IDC_AST_QL_ADD), s1);
    ShowWindow(kc_t6(app, IDC_AST_QL_LAUNCH), s1);
    ShowWindow(kc_t6(app, IDC_AST_QL_REMOVE), s1);
}

void kc_gui_assist_layout(kc_gui_app_t *app, const RECT *rc) {
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    int m = kc_scale(app, 18);
    int cgap = kc_scale(app, 14);
    int inner_w = w - 2 * m;
    if (inner_w < kc_scale(app, 320)) inner_w = kc_scale(app, 320);

    int content_y = kc_sections_layout(app, 5, w);
    int avail_h = h - content_y - kc_scale(app, 14);
    if (avail_h < kc_scale(app, 360)) avail_h = kc_scale(app, 360);



    UINT dpi = (app->dpi >= 96U) ? app->dpi : 96U;
    int vscr_w = GetSystemMetricsForDpi(SM_CXVSCROLL, dpi);
    int x = m + kc_scale(app, 18);
    int cw = inner_w - kc_scale(app, 36);

    if (app->subtab_assist == 0) {
        int c1_h = kc_scale(app, 128);
        int c2_y = content_y + c1_h + cgap;
        int c2_h = avail_h - c1_h - cgap;
        if (c2_h < kc_scale(app, 220)) c2_h = kc_scale(app, 220);

        app->page_card_count[5] = 2;
        app->page_cards[5][0].rc = (RECT){m, content_y, m + inner_w, content_y + c1_h};
        wcsncpy(app->page_cards[5][0].title, L"Profile switching", 95);
        wcsncpy(app->page_cards[5][0].subtitle, L"Tray service", 63);

        app->page_cards[5][1].rc = (RECT){m, c2_y, m + inner_w, c2_y + c2_h};
        wcsncpy(app->page_cards[5][1].title, L"Application Rules", 95);
        _snwprintf(app->page_cards[5][1].subtitle, 64, L"%u / %u Rules",
                   (unsigned)app->library.assist.rule_count, (unsigned)KC_M7_MAX_APP_RULES);
        app->page_cards[5][1].subtitle[63] = L'\0';

        int y = content_y + kc_scale(app, 48);
        int st_btn_w = kc_scale(app, 96);
        int en_w = cw - st_btn_w - kc_scale(app, 12);
        if (en_w > kc_scale(app, 420)) en_w = kc_scale(app, 420);
        MoveWindow(kc_t6(app, IDC_AST_ENABLE), x, y, en_w, kc_scale(app, 24), TRUE);
        MoveWindow(kc_t6(app, IDC_AST_START_TRAY), x + cw - st_btn_w, y - kc_scale(app, 2), st_btn_w, kc_scale(app, 28), TRUE);

        y += kc_scale(app, 28);
        MoveWindow(kc_t6(app, IDC_AST_DEF_LBL), x, y + kc_scale(app, 4), kc_scale(app, 120), kc_scale(app, 20), TRUE);
        MoveWindow(kc_t6(app, IDC_AST_DEF_PROF), x + kc_scale(app, 124), y, kc_scale(app, 234), kc_scale(app, 180), TRUE);
        int rst_chk_w = cw - kc_scale(app, 378);
        if (rst_chk_w < kc_scale(app, 80)) rst_chk_w = kc_scale(app, 80);
        MoveWindow(kc_t6(app, IDC_AST_RESTORE), x + kc_scale(app, 378), y + kc_scale(app, 2),
                   rst_chk_w, kc_scale(app, 24), TRUE);

        y += kc_scale(app, 30);
        MoveWindow(kc_t6(app, IDC_AST_TRAY_LBL), x, y, cw, kc_scale(app, 18), TRUE);

        int lv_y = c2_y + kc_scale(app, 48);
        int ey = c2_y + c2_h - kc_scale(app, 78);
        int lv_h = ey - lv_y - kc_scale(app, 12);
        if (lv_h < kc_scale(app, 80)) lv_h = kc_scale(app, 80);
        HWND lv = kc_t6(app, IDC_AST_LIST);
        MoveWindow(lv, x, lv_y, cw, lv_h, TRUE);
        RECT lcrc;
        GetClientRect(lv, &lcrc);
        int lv_cw = lcrc.right - lcrc.left;
        if ((GetWindowLongPtrW(lv, GWL_STYLE) & WS_VSCROLL) != 0 && lv_cw > vscr_w + kc_scale(app, 120)) {
            lv_cw -= vscr_w;
        }
        int col_w0 = (lv_cw * 44) / 100;
        int col_w1 = (lv_cw * 38) / 100;
        int col_w2 = lv_cw - col_w0 - col_w1;
        if (col_w2 < kc_scale(app, 70)) col_w2 = kc_scale(app, 70);
        ListView_SetColumnWidth(lv, 0, col_w0);
        ListView_SetColumnWidth(lv, 1, col_w1);
        ListView_SetColumnWidth(lv, 2, col_w2);

        int exe_lw = kc_scale(app, 114);
        int br_w = kc_scale(app, 80);
        int run_lw = kc_scale(app, 86);
        int ref_w = kc_scale(app, 72);
        int row_gaps = kc_scale(app, 4 + 6 + 14 + 4 + 6);
        int flex_w = cw - (exe_lw + br_w + run_lw + ref_w + row_gaps);
        if (flex_w < kc_scale(app, 160)) flex_w = kc_scale(app, 160);
        int ed_w = (flex_w * 42) / 100;
        int rcb_w = flex_w - ed_w;
        int cur_x = x;
        MoveWindow(kc_t6(app, IDC_AST_EXE_LBL), cur_x, ey + kc_scale(app, 4), exe_lw, kc_scale(app, 20), TRUE);
        cur_x += exe_lw + kc_scale(app, 4);
        MoveWindow(kc_t6(app, IDC_AST_EXE_ED), cur_x, ey, ed_w, kc_scale(app, 26), TRUE);
        cur_x += ed_w + kc_scale(app, 6);
        MoveWindow(kc_t6(app, IDC_AST_BROWSE), cur_x, ey, br_w, kc_scale(app, 26), TRUE);
        cur_x += br_w + kc_scale(app, 14);
        MoveWindow(kc_t6(app, IDC_AST_RUN_LBL), cur_x, ey + kc_scale(app, 4), run_lw, kc_scale(app, 20), TRUE);
        cur_x += run_lw + kc_scale(app, 4);
        int ref_x = x + cw - ref_w;
        int max_rcb_w = ref_x - kc_scale(app, 6) - cur_x;
        if (max_rcb_w > kc_scale(app, 60) && rcb_w > max_rcb_w) rcb_w = max_rcb_w;
        MoveWindow(kc_t6(app, IDC_AST_RUNNING_CB), cur_x, ey, rcb_w, kc_scale(app, 200), TRUE);
        MoveWindow(kc_t6(app, IDC_AST_REF_APPS), ref_x, ey, ref_w, kc_scale(app, 26), TRUE);

        int ay = ey + kc_scale(app, 34);
        int p_lw = kc_scale(app, 96);
        int add_w = kc_scale(app, 140);
        int tog_w = kc_scale(app, 110);
        int rem_w = kc_scale(app, 108);
        int rprof_w = cw - p_lw - add_w - tog_w - rem_w - kc_scale(app, 28);
        if (rprof_w > kc_scale(app, 220)) rprof_w = kc_scale(app, 220);
        if (rprof_w < kc_scale(app, 128)) rprof_w = kc_scale(app, 128);
        MoveWindow(kc_t6(app, IDC_AST_PROF_LBL), x, ay + kc_scale(app, 5), p_lw, kc_scale(app, 20), TRUE);
        MoveWindow(kc_t6(app, IDC_AST_RULE_PROF), x + p_lw + kc_scale(app, 4), ay + kc_scale(app, 1),
                   rprof_w, kc_scale(app, 180), TRUE);
        int bx = x + cw - add_w - tog_w - rem_w - kc_scale(app, 16);
        MoveWindow(kc_t6(app, IDC_AST_ADD), bx, ay, add_w, kc_scale(app, 28), TRUE);
        MoveWindow(kc_t6(app, IDC_AST_TOGGLE), bx + add_w + kc_scale(app, 8), ay, tog_w, kc_scale(app, 28), TRUE);
        MoveWindow(kc_t6(app, IDC_AST_REMOVE), bx + add_w + tog_w + kc_scale(app, 16), ay, rem_w, kc_scale(app, 28), TRUE);
    } else {
        app->page_card_count[5] = 1;
        app->page_cards[5][0].rc = (RECT){m, content_y, m + inner_w, content_y + avail_h};
        wcsncpy(app->page_cards[5][0].title, L"Quick Launch Shortcuts", 95);
        _snwprintf(app->page_cards[5][0].subtitle, 64, L"%u / %u Shortcuts",
                   (unsigned)app->library.quick_launch_count, (unsigned)KC_M7_MAX_QUICK_LAUNCH);
        app->page_cards[5][0].subtitle[63] = L'\0';

        int qly = content_y + kc_scale(app, 48);
        int qey = content_y + avail_h - kc_scale(app, 46);
        int ql_h = qey - qly - kc_scale(app, 12);
        if (ql_h < kc_scale(app, 120)) ql_h = kc_scale(app, 120);
        HWND qlv = kc_t6(app, IDC_AST_QL_LIST);
        MoveWindow(qlv, x, qly, cw, ql_h, TRUE);
        RECT qrc;
        GetClientRect(qlv, &qrc);
        int ql_cw = qrc.right - qrc.left;
        if ((GetWindowLongPtrW(qlv, GWL_STYLE) & WS_VSCROLL) != 0 && ql_cw > vscr_w + kc_scale(app, 120)) {
            ql_cw -= vscr_w;
        }
        int qc0 = (ql_cw * 26) / 100;
        int qc1 = (ql_cw * 58) / 100;
        ListView_SetColumnWidth(qlv, 0, qc0);
        ListView_SetColumnWidth(qlv, 1, qc1);
        ListView_SetColumnWidth(qlv, 2, ql_cw - qc0 - qc1);

        int qb0 = kc_scale(app, 80);
        int qb1 = kc_scale(app, 116);
        int qb2 = kc_scale(app, 96);
        int qb3 = kc_scale(app, 76);
        int qbgap = kc_scale(app, 6);
        int qbx = x + cw - (qb0 + qb1 + qb2 + qb3 + qbgap * 3);
        MoveWindow(kc_t6(app, IDC_AST_QL_NLBL), x, qey + kc_scale(app, 4), kc_scale(app, 44), kc_scale(app, 20), TRUE);
        MoveWindow(kc_t6(app, IDC_AST_QL_NAME), x + kc_scale(app, 46), qey, kc_scale(app, 124), kc_scale(app, 26), TRUE);
        MoveWindow(kc_t6(app, IDC_AST_QL_TLBL), x + kc_scale(app, 178), qey + kc_scale(app, 4), kc_scale(app, 68), kc_scale(app, 20), TRUE);
        int qt_x = x + kc_scale(app, 250);
        int qtw = (qbx - kc_scale(app, 8)) - qt_x;
        if (qtw < kc_scale(app, 80)) qtw = kc_scale(app, 80);
        MoveWindow(kc_t6(app, IDC_AST_QL_TARGET), qt_x, qey, qtw, kc_scale(app, 26), TRUE);
        MoveWindow(kc_t6(app, IDC_AST_QL_BROWSE), qbx, qey, qb0, kc_scale(app, 26), TRUE);
        MoveWindow(kc_t6(app, IDC_AST_QL_ADD), qbx + qb0 + qbgap, qey, qb1, kc_scale(app, 26), TRUE);
        MoveWindow(kc_t6(app, IDC_AST_QL_LAUNCH), qbx + qb0 + qb1 + qbgap * 2, qey, qb2, kc_scale(app, 26), TRUE);
        MoveWindow(kc_t6(app, IDC_AST_QL_REMOVE), qbx + qb0 + qb1 + qb2 + qbgap * 3, qey, qb3, kc_scale(app, 26), TRUE);
    }
    kc_t6_apply_subtab_vis(app);
}

void kc_gui_assist_sync(kc_gui_app_t *app) {
    InvalidateRect(kc_t6(app, IDC_SEG_T6_RULES), NULL, FALSE);
    InvalidateRect(kc_t6(app, IDC_SEG_T6_QL), NULL, FALSE);
    bool prev = app->suppressing_sync;
    app->suppressing_sync = true;

    const kc_m7_assist_config_t *ast = &app->library.assist;
    SendMessageW(kc_t6(app, IDC_AST_ENABLE), BM_SETCHECK, ast->enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t6(app, IDC_AST_RESTORE), BM_SETCHECK, ast->restore_default ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(kc_t6(app, IDC_AST_DEF_PROF), ast->restore_default);

    kc_t6_fill_profile_combo(app, kc_t6(app, IDC_AST_DEF_PROF), ast->default_profile);

    int rp_sel = (int)SendMessageW(kc_t6(app, IDC_AST_RULE_PROF), CB_GETCURSEL, 0, 0);
    if (rp_sel < 0 || rp_sel >= (int)KC_M7_MAX_PROFILES) rp_sel = 0;
    kc_t6_fill_profile_combo(app, kc_t6(app, IDC_AST_RULE_PROF), (uint8_t)rp_sel);

    bool tray_running = FindWindowW(KC_TRAY_WND_CLASS, NULL) != NULL;
    if (tray_running) {
        SetWindowTextW(kc_t6(app, IDC_AST_TRAY_LBL),
                       ast->enabled
                           ? L"The tray keeps rules active when this window is closed."
                           : L"The tray is running. Enable automatic switching to use rules.");
    } else {
        SetWindowTextW(kc_t6(app, IDC_AST_TRAY_LBL),
                       L"Start the tray to run rules in the background.");
    }

    HWND lv = kc_t6(app, IDC_AST_LIST);
    int cur_sel = ListView_GetNextItem(lv, -1, LVNI_SELECTED);
    kc_t6_populate_rules(app, cur_sel);

    bool has_sel = cur_sel >= 0 && cur_sel < (int)ast->rule_count;
    EnableWindow(kc_t6(app, IDC_AST_TOGGLE), has_sel);
    EnableWindow(kc_t6(app, IDC_AST_REMOVE), has_sel);

    if (app->subtab_assist == 0 && app->page_card_count[5] > 1) {
        _snwprintf(app->page_cards[5][1].subtitle, 64, L"%u / %u Rules",
                   (unsigned)ast->rule_count, (unsigned)KC_M7_MAX_APP_RULES);
        app->page_cards[5][1].subtitle[63] = L'\0';
    }

    HWND qlv = kc_t6(app, IDC_AST_QL_LIST);
    int qsel = ListView_GetNextItem(qlv, -1, LVNI_SELECTED);
    ListView_DeleteAllItems(qlv);
    for (uint8_t i = 0U; i < app->library.quick_launch_count && i < KC_M7_MAX_QUICK_LAUNCH; ++i) {
        wchar_t qn[40], qt[256];
        kc_gui_utf8_to_wide(app->library.quick_launch[i].name, qn, 40U);
        kc_gui_utf8_to_wide(app->library.quick_launch[i].target, qt, 256U);
        LVITEMW it;
        memset(&it, 0, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = (int)i;
        it.pszText = qn;
        int row = ListView_InsertItem(qlv, &it);
        ListView_SetItemText(qlv, row, 1, qt);
        ListView_SetItemText(qlv, row, 2, app->library.quick_launch[i].is_url ? L"URL" : L"App");
    }
    if (qsel >= 0 && qsel < (int)app->library.quick_launch_count) {
        ListView_SetItemState(qlv, qsel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }
    if (app->subtab_assist == 1 && app->page_card_count[5] > 0) {
        _snwprintf(app->page_cards[5][0].subtitle, 64, L"%u / %u Shortcuts",
                   (unsigned)app->library.quick_launch_count, (unsigned)KC_M7_MAX_QUICK_LAUNCH);
        app->page_cards[5][0].subtitle[63] = L'\0';
    }
    kc_t6_apply_subtab_vis(app);
    if (app->tab_pages[5]) InvalidateRect(app->tab_pages[5], NULL, FALSE);

    app->suppressing_sync = prev;
}

bool kc_gui_assist_handle_notify(kc_gui_app_t *app, const NMHDR *nm) {
    if (!app || !nm || app->suppressing_sync) {
        return false;
    }
    if (nm->idFrom == IDC_AST_LIST && nm->code == LVN_ITEMCHANGED) {
        const NMLISTVIEW *lv = (const NMLISTVIEW *)nm;
        if ((lv->uNewState & LVIS_SELECTED) != 0U &&
            lv->iItem >= 0 && lv->iItem < (int)app->library.assist.rule_count) {
            const kc_m7_app_rule_t *r = &app->library.assist.rules[lv->iItem];
            bool prev = app->suppressing_sync;
            app->suppressing_sync = true;
            wchar_t ew[KC_M7_APP_EXE_CAP];
            kc_gui_utf8_to_wide(r->exe_name, ew, KC_M7_APP_EXE_CAP);
            SetWindowTextW(kc_t6(app, IDC_AST_EXE_ED), ew);
            SendMessageW(kc_t6(app, IDC_AST_RULE_PROF), CB_SETCURSEL, (WPARAM)r->profile_index, 0);
            EnableWindow(kc_t6(app, IDC_AST_TOGGLE), TRUE);
            EnableWindow(kc_t6(app, IDC_AST_REMOVE), TRUE);
            app->suppressing_sync = prev;
        }
        return true;
    }
    return false;
}

static void kc_t6_commit(kc_gui_app_t *app, const wchar_t *status_msg) {
    bool saved = kc_gui_store_library(app);
    kc_gui_notify_tray_reload();
    kc_gui_assist_sync(app);
    if (status_msg && saved) {
        kc_gui_set_status(app, status_msg);
    }
}

void kc_assist_move_rule(kc_gui_app_t *app,int delta) {
    HWND list=kc_t6(app,IDC_AST_LIST);
    int i=ListView_GetNextItem(list,-1,LVNI_SELECTED);
    int dest=i+delta;
    kc_m7_assist_config_t *cfg=&app->library.assist;
    if (i<0 || i>=cfg->rule_count || dest<0 || dest>=cfg->rule_count) return;
    kc_m7_app_rule_t tmp=cfg->rules[i];
    cfg->rules[i]=cfg->rules[dest];
    cfg->rules[dest]=tmp;
    kc_t6_commit(app,L"Updated Auto-Switch rule order.");
    ListView_SetItemState(list,-1,0,LVIS_SELECTED);
    ListView_SetItemState(list,dest,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
    ListView_EnsureVisible(list,dest,FALSE);
}
bool kc_gui_assist_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl) {
    (void)ctrl;
    if (!app || app->suppressing_sync) {
        return false;
    }

    if ((id == IDC_SEG_T6_RULES || id == IDC_SEG_T6_QL) && code == BN_CLICKED) {
        int next = (id == IDC_SEG_T6_QL) ? 1 : 0;
        if (app->subtab_assist != next) {
            app->subtab_assist = next;
            RECT prc;
            GetClientRect(app->tab_pages[5], &prc);
            kc_gui_assist_layout(app, &prc);
            kc_gui_assist_sync(app);
            InvalidateRect(app->tab_pages[5], NULL, TRUE);
            kc_gui_recover_hidden_focus(app);
        }
        return true;
    }

    if (id == IDC_AST_ENABLE && code == BN_CLICKED) {
        app->library.assist.enabled =
            SendMessageW(kc_t6(app, IDC_AST_ENABLE), BM_GETCHECK, 0, 0) == BST_CHECKED;
        kc_t6_commit(app, app->library.assist.enabled
                              ? L"Enabled App-Specific Profile Auto-Switching."
                              : L"Disabled App-Specific Profile Auto-Switching.");
        return true;
    }
    if (id == IDC_AST_RESTORE && code == BN_CLICKED) {
        app->library.assist.restore_default =
            SendMessageW(kc_t6(app, IDC_AST_RESTORE), BM_GETCHECK, 0, 0) == BST_CHECKED;
        kc_t6_commit(app, L"Updated Auto-Switch fallback behavior.");
        return true;
    }
    if (id == IDC_AST_DEF_PROF && code == CBN_SELCHANGE) {
        int sel = (int)SendMessageW(kc_t6(app, IDC_AST_DEF_PROF), CB_GETCURSEL, 0, 0);
        if (sel >= 0 && sel < (int)KC_M7_MAX_PROFILES) {
            app->library.assist.default_profile = (uint8_t)sel;
            kc_t6_commit(app, L"Updated Auto-Switch default fallback profile.");
        }
        return true;
    }
    if (id == IDC_AST_START_TRAY && code == BN_CLICKED) {
        kc_t6_start_tray_exe(app);
        return true;
    }
    if (id == IDC_AST_REF_APPS && code == BN_CLICKED) {
        kc_gui_assist_refresh_running_apps(app);
        kc_gui_set_status(app, L"Refreshed running applications list.");
        return true;
    }
    if (id == IDC_AST_RUNNING_CB && code == CBN_SELCHANGE) {
        HWND cb = kc_t6(app, IDC_AST_RUNNING_CB);
        int sel = (int)SendMessageW(cb, CB_GETCURSEL, 0, 0);
        if (sel > 0) {
            wchar_t txt[KC_M7_APP_EXE_CAP] = L"";
            SendMessageW(cb, CB_GETLBTEXT, (WPARAM)sel, (LPARAM)txt);
            txt[KC_M7_APP_EXE_CAP - 1U] = L'\0';
            SetWindowTextW(kc_t6(app, IDC_AST_EXE_ED), txt);
        }
        return true;
    }
    if (id == IDC_AST_BROWSE && code == BN_CLICKED) {
        wchar_t file[MAX_PATH] = L"";
        OPENFILENAMEW ofn;
        memset(&ofn, 0, sizeof(ofn));
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = app->hwnd;
        ofn.lpstrFilter = L"Executables (*.exe)\0*.exe\0All Files (*.*)\0*.*\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&ofn)) {
            char u8[MAX_PATH];
            kc_gui_wide_to_utf8(file, u8, sizeof(u8));
            char norm[KC_M7_APP_EXE_CAP];
            kc_m7_assist_normalize_exe(u8, norm, sizeof(norm));
            wchar_t wn[KC_M7_APP_EXE_CAP];
            kc_gui_utf8_to_wide(norm, wn, KC_M7_APP_EXE_CAP);
            SetWindowTextW(kc_t6(app, IDC_AST_EXE_ED), wn);
        }
        return true;
    }
    if (id == IDC_AST_ADD && code == BN_CLICKED) {
        wchar_t ew[KC_M7_APP_EXE_CAP] = L"";
        GetWindowTextW(kc_t6(app, IDC_AST_EXE_ED), ew, KC_M7_APP_EXE_CAP);
        char u8[KC_M7_APP_EXE_CAP];
        kc_gui_wide_to_utf8(ew, u8, sizeof(u8));
        char norm[KC_M7_APP_EXE_CAP];
        kc_m7_assist_normalize_exe(u8, norm, sizeof(norm));
        if (norm[0] == '\0') {
            kc_pop_message(app->hwnd, L"Enter or pick a target executable name (for example: cs2.exe).",
                        L"Choose an app", MB_OK | MB_ICONWARNING);
            return true;
        }
        if (kc_m7_assist_is_ignored_exe(norm)) {
            kc_pop_message(app->hwnd,
                        L"Suite windows and system overlays are ignored to prevent switching loops.",
                        L"This app cannot be a rule", MB_OK | MB_ICONINFORMATION);
            return true;
        }
        int prof = (int)SendMessageW(kc_t6(app, IDC_AST_RULE_PROF), CB_GETCURSEL, 0, 0);
        if (prof < 0 || prof >= (int)KC_M7_MAX_PROFILES) prof = 0;

        kc_m7_assist_config_t *ast = &app->library.assist;
        int match = -1;
        for (uint8_t i = 0U; i < ast->rule_count; ++i) {
            if (_stricmp(ast->rules[i].exe_name, norm) == 0) {
                match = (int)i;
                break;
            }
        }
        if (match >= 0) {
            ast->rules[match].profile_index = (uint8_t)prof;
            ast->rules[match].enabled = true;
            kc_t6_commit(app, L"Updated existing Auto-Switch rule.");
            ListView_SetItemState(kc_t6(app, IDC_AST_LIST), match,
                                  LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        } else {
            if (ast->rule_count >= KC_M7_MAX_APP_RULES) {
                kc_pop_message(app->hwnd, L"Maximum of 32 Auto-Switch rules reached.",
                            L"Rule limit reached", MB_OK | MB_ICONWARNING);
                return true;
            }
            kc_m7_app_rule_t *r = &ast->rules[ast->rule_count];
            memset(r, 0, sizeof(*r));
            snprintf(r->exe_name, sizeof(r->exe_name), "%s", norm);
            r->profile_index = (uint8_t)prof;
            r->enabled = true;
            int idx = (int)ast->rule_count;
            ast->rule_count++;
            kc_t6_commit(app, L"Added Auto-Switch rule.");
            ListView_SetItemState(kc_t6(app, IDC_AST_LIST), idx,
                                  LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        }
        return true;
    }
    if (id == IDC_AST_TOGGLE && code == BN_CLICKED) {
        int sel = ListView_GetNextItem(kc_t6(app, IDC_AST_LIST), -1, LVNI_SELECTED);
        if (sel >= 0 && sel < (int)app->library.assist.rule_count) {
            app->library.assist.rules[sel].enabled = !app->library.assist.rules[sel].enabled;
            kc_t6_commit(app, app->library.assist.rules[sel].enabled
                                  ? L"Resumed Auto-Switch rule."
                                  : L"Paused Auto-Switch rule.");
        }
        return true;
    }
    if (id == IDC_AST_REMOVE && code == BN_CLICKED) {
        int sel = ListView_GetNextItem(kc_t6(app, IDC_AST_LIST), -1, LVNI_SELECTED);
        if (sel >= 0 && sel < (int)app->library.assist.rule_count) {
            kc_m7_assist_config_t *ast = &app->library.assist;
            for (int i = sel; i + 1 < (int)ast->rule_count; ++i) {
                ast->rules[i] = ast->rules[i + 1];
            }
            ast->rule_count--;
            memset(&ast->rules[ast->rule_count], 0, sizeof(ast->rules[0]));
            kc_t6_commit(app, L"Removed Auto-Switch rule.");
        }
        return true;
    }
    if (id == IDC_AST_QL_BROWSE && code == BN_CLICKED) {
        wchar_t path[MAX_PATH] = L"";
        OPENFILENAMEW ofn;
        memset(&ofn, 0, sizeof(ofn));
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = app->hwnd;
        ofn.lpstrFilter = L"Executables & Scripts (*.exe;*.lnk;*.bat;*.cmd)\0*.exe;*.lnk;*.bat;*.cmd\0All Files (*.*)\0*.*\0";
        ofn.lpstrFile = path;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&ofn)) {
            SetWindowTextW(kc_t6(app, IDC_AST_QL_TARGET), path);
        }
        return true;
    }
    if (id == IDC_AST_QL_ADD && code == BN_CLICKED) {
        wchar_t wn[40] = L"", wt[256] = L"";
        GetWindowTextW(kc_t6(app, IDC_AST_QL_NAME), wn, 40);
        GetWindowTextW(kc_t6(app, IDC_AST_QL_TARGET), wt, 256);
        if (!wt[0]) {
            kc_gui_set_status(app, L"Enter an application path or URL for the shortcut.");
            return true;
        }
        if (app->library.quick_launch_count >= KC_M7_MAX_QUICK_LAUNCH) {
            kc_gui_set_status(app, L"Maximum of 12 Quick Launch shortcuts reached.");
            return true;
        }
        kc_m7_quick_launch_t *ql = &app->library.quick_launch[app->library.quick_launch_count];
        memset(ql, 0, sizeof(*ql));
        kc_gui_wide_to_utf8(wn[0] ? wn : wt, ql->name, sizeof(ql->name));
        kc_gui_wide_to_utf8(wt, ql->target, sizeof(ql->target));
        ql->is_url = (_strnicmp(ql->target, "http://", 7) == 0 ||
                      _strnicmp(ql->target, "https://", 8) == 0);
        app->library.quick_launch_count++;
        bool saved = kc_gui_store_library(app);
        SetWindowTextW(kc_t6(app, IDC_AST_QL_NAME), L"");
        SetWindowTextW(kc_t6(app, IDC_AST_QL_TARGET), L"");
        kc_gui_assist_sync(app);
        if (saved) kc_gui_set_status(app, L"Added Quick Launch shortcut.");
        return true;
    }
    if (id == IDC_AST_QL_LAUNCH && code == BN_CLICKED) {
        int sel = ListView_GetNextItem(kc_t6(app, IDC_AST_QL_LIST), -1, LVNI_SELECTED);
        if (sel >= 0 && sel < (int)app->library.quick_launch_count) {
            wchar_t wt[256] = L"";
            kc_gui_utf8_to_wide(app->library.quick_launch[sel].target, wt, 256U);
            if (wt[0] != L'\0') {
                ShellExecuteW(app->hwnd, L"open", wt, NULL, NULL, SW_SHOWNORMAL);
            }
        }
        return true;
    }
    if (id == IDC_AST_QL_REMOVE && code == BN_CLICKED) {
        int sel = ListView_GetNextItem(kc_t6(app, IDC_AST_QL_LIST), -1, LVNI_SELECTED);
        if (sel >= 0 && sel < (int)app->library.quick_launch_count) {
            for (int i = sel; i + 1 < (int)app->library.quick_launch_count; ++i) {
                app->library.quick_launch[i] = app->library.quick_launch[i + 1];
            }
            app->library.quick_launch_count--;
            memset(&app->library.quick_launch[app->library.quick_launch_count], 0,
                   sizeof(app->library.quick_launch[0]));
            bool saved = kc_gui_store_library(app);
            kc_gui_assist_sync(app);
            if (saved) kc_gui_set_status(app, L"Removed Quick Launch shortcut.");
        }
        return true;
    }
    return false;
}

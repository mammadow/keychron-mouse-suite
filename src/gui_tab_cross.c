#include "gui_state.h"

#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HWND kc_t7(kc_gui_app_t *app, int id) {
    return GetDlgItem(app->tab_pages[6], id);
}

static HWND kc_mk7(HWND parent, HINSTANCE hi, HFONT font,
                   const wchar_t *cls, const wchar_t *txt, DWORD style, int id) {
    HWND w = CreateWindowExW(0, cls, txt, WS_CHILD | WS_VISIBLE | style,
                             0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, hi, NULL);
    if (w && font) {
        SendMessageW(w, WM_SETFONT, (WPARAM)font, TRUE);
    }
    return w;
}

static void kc_t7_utf8_to_wide(const char *s, wchar_t *out, size_t cap) {
    kc_gui_utf8_to_wide(s, out, cap);
}

static void kc_t7_wide_to_utf8(const wchar_t *ws, char *out, size_t cap) {
    kc_gui_wide_to_utf8(ws, out, cap);
}

bool kc_gui_cross_create_page(kc_gui_app_t *app) {
    HWND p6 = app->tab_pages[6];
    HINSTANCE hi = app->hinst;
    HFONT fui = app->font_ui;
    HFONT fb = app->font_bold;
    DragAcceptFiles(p6, TRUE);

    app->page_card_count[6] = 3;
    wcsncpy(app->page_cards[6][0].title, L"Cross-Screen Link Map & PIN Pairing", 95);
    app->page_cards[6][0].title[95] = L'\0';
    wcsncpy(app->page_cards[6][0].subtitle, L"UDP 47470 Discovery \x00B7 TCP 47471 HMAC-SHA256", 63);
    app->page_cards[6][0].subtitle[63] = L'\0';

    wcsncpy(app->page_cards[6][1].title, L"Nearby LAN Hosts", 95);
    app->page_cards[6][1].title[95] = L'\0';
    wcsncpy(app->page_cards[6][1].subtitle, L"Cursor and keyboard", 63);
    app->page_cards[6][1].subtitle[63] = L'\0';

    wcsncpy(app->page_cards[6][2].title, L"Clipboard & Files", 95);
    app->page_cards[6][2].title[95] = L'\0';
    wcsncpy(app->page_cards[6][2].subtitle, L"Local network Transfer", 63);
    app->page_cards[6][2].subtitle[63] = L'\0';

    kc_theme_attach_button(kc_mk7(p6, hi, fui, L"BUTTON", L"Connect & Crossing", BS_OWNERDRAW | WS_TABSTOP, IDC_SEG_T7_CONN), app, KC_BTN_SEG);
    kc_theme_attach_button(kc_mk7(p6, hi, fui, L"BUTTON", L"Clipboard & Files", BS_OWNERDRAW | WS_TABSTOP, IDC_SEG_T7_XFER), app, KC_BTN_SEG);
    kc_theme_attach_button(kc_mk7(p6, hi, fui, L"BUTTON", L"Trusted Devices", BS_OWNERDRAW | WS_TABSTOP, IDC_SEG_T7_TRUST), app, KC_BTN_SEG);

    kc_screen_map_create(app, p6, IDC_XSCR_DIAGRAM);
    kc_mk7(p6, hi, fui, L"STATIC", L"", SS_OWNERDRAW, IDC_XSCR_STATUS_LBL);
    kc_mk7(p6, hi, fui, L"STATIC", L"Pairing PIN (6 digits):", SS_LEFT | SS_NOPREFIX, IDC_XSCR_PAIR_LBL);

    HWND pin_ed = kc_mk7(p6, hi, fb, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_NUMBER | ES_CENTER, IDC_XSCR_PIN_ED);
    SendMessageW(pin_ed, EM_SETLIMITTEXT, 6, 0);
    kc_theme_attach_edit(pin_ed, app);

    kc_theme_attach_button(kc_mk7(p6, hi, fb, L"BUTTON", L"Verify PIN", BS_OWNERDRAW | WS_TABSTOP, IDC_XSCR_PAIR_OK),
                           app, KC_BTN_PRIMARY);
    kc_theme_attach_button(kc_mk7(p6, hi, fui, L"BUTTON", L"Cancel Pair", BS_OWNERDRAW | WS_TABSTOP, IDC_XSCR_PAIR_NO),
                           app, KC_BTN_DANGER);
    kc_theme_attach_button(kc_mk7(p6, hi, fb, L"BUTTON", L"Jump to Remote", BS_OWNERDRAW | WS_TABSTOP, IDC_XSCR_TOGGLE_REM),
                           app, KC_BTN_SECONDARY);

    /* Left card: Nearby peers + manual IP + crossing config */
    HWND lv_peers = kc_mk7(p6, hi, fui, WC_LISTVIEWW, L"",
                           LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP,
                           IDC_XSCR_PEERS_LV);
    kc_theme_style_listview(lv_peers, app);
    LVCOLUMNW col;
    memset(&col, 0, sizeof(col));
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.pszText = L"Host";       col.cx = kc_scale(app, 130); ListView_InsertColumn(lv_peers, 0, &col);
    col.pszText = L"IP Address"; col.cx = kc_scale(app, 120); ListView_InsertColumn(lv_peers, 1, &col);
    col.pszText = L"Port";       col.cx = kc_scale(app, 60);  ListView_InsertColumn(lv_peers, 2, &col);
    col.pszText = L"State";      col.cx = kc_scale(app, 100); ListView_InsertColumn(lv_peers, 3, &col);

    kc_mk7(p6, hi, fui, L"STATIC", L"IP / Port:", SS_LEFT, IDC_XSCR_IP_LBL);
    HWND ip_ed = kc_mk7(p6, hi, fui, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, IDC_XSCR_IP_ED);
    kc_theme_attach_edit(ip_ed, app);
    HWND pt_ed = kc_mk7(p6, hi, fui, L"EDIT", L"47471", WS_BORDER | WS_TABSTOP | ES_NUMBER | ES_CENTER, IDC_XSCR_PORT_ED);
    kc_theme_attach_edit(pt_ed, app);

    kc_theme_attach_button(kc_mk7(p6, hi, fb, L"BUTTON", L"Connect", BS_OWNERDRAW | WS_TABSTOP, IDC_XSCR_CONNECT_BTN),
                           app, KC_BTN_PRIMARY);
    kc_theme_attach_button(kc_mk7(p6, hi, fui, L"BUTTON", L"Disconnect", BS_OWNERDRAW | WS_TABSTOP, IDC_XSCR_DISCONN_BTN),
                           app, KC_BTN_SECONDARY);

    kc_theme_attach_toggle(kc_mk7(p6, hi, fui, L"BUTTON", L"Enable Mouse && Keyboard Crossing",
                                  BS_AUTOCHECKBOX | WS_TABSTOP, IDC_XSCR_KBM_CHK), app);
    kc_mk7(p6, hi, fui, L"STATIC", L"Edge:", SS_LEFT, IDC_XSCR_DIR_LBL);
    HWND edge_cb = kc_mk7(p6, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_VSCROLL | WS_TABSTOP, IDC_XSCR_EDGE_CB);
    SendMessageW(edge_cb, CB_ADDSTRING, 0, (LPARAM)L"Off (Hotkey Only)");
    SendMessageW(edge_cb, CB_ADDSTRING, 0, (LPARAM)L"Left Edge");
    SendMessageW(edge_cb, CB_ADDSTRING, 0, (LPARAM)L"Right Edge");
    SendMessageW(edge_cb, CB_ADDSTRING, 0, (LPARAM)L"Top Edge");
    SendMessageW(edge_cb, CB_ADDSTRING, 0, (LPARAM)L"Bottom Edge");
    kc_theme_attach_combo(edge_cb, app);

    kc_theme_attach_toggle(kc_mk7(p6, hi, fui, L"BUTTON", L"Hold Ctrl to Cross",
                                  BS_AUTOCHECKBOX | WS_TABSTOP, IDC_XSCR_CTRL_CHK), app);
    kc_mk7(p6, hi, app->font_small, L"STATIC",
           L"Hotkeys: Ctrl+Alt+S (Jump), Ctrl+Alt+Esc (Return), Ctrl+Alt+C (Clip)",
           SS_LEFT | SS_NOPREFIX, IDC_XSCR_HOTKEY_LBL);

    /* Right card: Clipboard + File Transfer + Trusted Peers */
    kc_theme_attach_toggle(kc_mk7(p6, hi, fui, L"BUTTON", L"Clipboard Sync",
                                  BS_AUTOCHECKBOX | WS_TABSTOP, IDC_XSCR_CLIP_CHK), app);
    kc_theme_attach_toggle(kc_mk7(p6, hi, fui, L"BUTTON", L"Auto-Sync",
                                  BS_AUTOCHECKBOX | WS_TABSTOP, IDC_XSCR_ACLIP_CHK), app);
    kc_theme_attach_toggle(kc_mk7(p6, hi, fui, L"BUTTON", L"Allow Files",
                                  BS_AUTOCHECKBOX | WS_TABSTOP, IDC_XSCR_FILE_CHK), app);

    kc_theme_attach_button(kc_mk7(p6, hi, fb, L"BUTTON", L"Save", BS_OWNERDRAW | WS_TABSTOP, IDC_XSCR_APPLY_CFG),
                           app, KC_BTN_TONAL);
    kc_theme_attach_button(kc_mk7(p6, hi, fui, L"BUTTON", L"Sync Clip", BS_OWNERDRAW | WS_TABSTOP, IDC_XSCR_SEND_CLIP),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk7(p6, hi, fui, L"BUTTON", L"Send File", BS_OWNERDRAW | WS_TABSTOP, IDC_XSCR_SEND_FILE),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk7(p6, hi, fui, L"BUTTON", L"Folder", BS_OWNERDRAW | WS_TABSTOP, IDC_XSCR_OPEN_RX),
                           app, KC_BTN_SUBTLE);
    kc_mk7(p6, hi, app->font_small, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, IDC_XSCR_DROP_LBL);

    HWND lv_trust = kc_mk7(p6, hi, fui, WC_LISTVIEWW, L"",
                           LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP,
                           IDC_XSCR_TRUST_LV);
    kc_theme_style_listview(lv_trust, app);
    col.pszText = L"Trusted Host"; col.cx = kc_scale(app, 160); ListView_InsertColumn(lv_trust, 0, &col);
    col.pszText = L"IP Address";   col.cx = kc_scale(app, 130); ListView_InsertColumn(lv_trust, 1, &col);
    col.pszText = L"Key Hash";     col.cx = kc_scale(app, 110); ListView_InsertColumn(lv_trust, 2, &col);

    kc_theme_attach_button(kc_mk7(p6, hi, fui, L"BUTTON", L"Remove Trusted", BS_OWNERDRAW | WS_TABSTOP, IDC_XSCR_TRUST_DEL),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk7(p6, hi, fui, L"BUTTON", L"Clear Trusted", BS_OWNERDRAW | WS_TABSTOP, IDC_XSCR_TRUST_CLR),
                           app, KC_BTN_DANGER);

    return true;
}

static void kc_t7_apply_subtab_vis(const kc_gui_app_t *app, bool pairing_active) {
    if (!app || !app->tab_pages[6]) return;
    int s0 = (app->subtab_cross == 0) ? SW_SHOW : SW_HIDE;
    int s1 = (app->subtab_cross == 1) ? SW_SHOW : SW_HIDE;
    int s2 = (app->subtab_cross == 2) ? SW_SHOW : SW_HIDE;
    int sp = (app->subtab_cross == 0 && pairing_active) ? SW_SHOW : SW_HIDE;

    kc_theme_set_seg_active(kc_t7((kc_gui_app_t *)app, IDC_SEG_T7_CONN), app->subtab_cross == 0);
    kc_theme_set_seg_active(kc_t7((kc_gui_app_t *)app, IDC_SEG_T7_XFER), app->subtab_cross == 1);
    kc_theme_set_seg_active(kc_t7((kc_gui_app_t *)app, IDC_SEG_T7_TRUST), app->subtab_cross == 2);

    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_DIAGRAM), s0);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_STATUS_LBL), s0);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_TOGGLE_REM), s0);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_PAIR_LBL), sp);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_PIN_ED), sp);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_PAIR_OK), sp);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_PAIR_NO), sp);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_PEERS_LV), s0);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_IP_LBL), s0);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_IP_ED), s0);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_PORT_ED), s0);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_CONNECT_BTN), s0);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_DISCONN_BTN), s0);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_KBM_CHK), s0);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_DIR_LBL), s0);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_EDGE_CB), s0);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_CTRL_CHK), s0);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_HOTKEY_LBL), s0);

    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_CLIP_CHK), s1);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_ACLIP_CHK), s1);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_FILE_CHK), s1);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_APPLY_CFG), s1);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_SEND_CLIP), s1);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_SEND_FILE), s1);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_OPEN_RX), s1);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_DROP_LBL), s1);

    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_TRUST_LV), s2);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_TRUST_DEL), s2);
    ShowWindow(kc_t7((kc_gui_app_t *)app, IDC_XSCR_TRUST_CLR), s2);
}

void kc_gui_cross_layout(kc_gui_app_t *app, const RECT *page_rc) {
    int pad = kc_scale(app, 18);
    int gap = kc_scale(app, 14);
    int w = (page_rc->right - page_rc->left) - 2 * pad;
    if (w < kc_scale(app, 400)) w = kc_scale(app, 400);

    int content_y = kc_sections_layout(app, 6, page_rc->right - page_rc->left);
    int h = (page_rc->bottom - page_rc->top) - content_y - kc_scale(app, 14);
    if (h < kc_scale(app, 360)) h = kc_scale(app, 360);



    bool pairing_active = false;
    if (app->cross) {
        kc_cross_ui_snapshot_t tmp;
        kc_cross_engine_get_snapshot(app->cross, &tmp);
        pairing_active = tmp.incoming_pair || tmp.outgoing_pair;
    }

    UINT dpi = (app->dpi >= 96U) ? app->dpi : 96U;
    int vscr_w = GetSystemMetricsForDpi(SM_CXVSCROLL, dpi);
    int m = kc_scale(app, 18);
    int cx = pad + m;
    int cw = w - 2 * m;

    if (app->subtab_cross == 0) {
        /* The layout takes what the list of computers does not need. */
        int pair_h = pairing_active ? kc_scale(app, 38) : 0;
        int map_h = h - gap - pair_h - kc_scale(app, 60 + 286);
        if (map_h < kc_scale(app, 108)) map_h = kc_scale(app, 108);
        if (map_h > kc_scale(app, 230)) map_h = kc_scale(app, 230);
        int top_h = map_h + pair_h + kc_scale(app, 62);
        int bot_y = content_y + top_h + gap;
        int bot_h = h - top_h - gap;
        if (bot_h < kc_scale(app, 210)) bot_h = kc_scale(app, 210);

        app->page_card_count[6] = 2;
        SetRect(&app->page_cards[6][0].rc, pad, content_y, pad + w, content_y + top_h);
        wcsncpy(app->page_cards[6][0].title, L"Cross-Screen Link", 95);
        wcsncpy(app->page_cards[6][0].subtitle, L"Local network", 63);
        SetRect(&app->page_cards[6][1].rc, pad, bot_y, pad + w, bot_y + bot_h);
        wcsncpy(app->page_cards[6][1].title, L"Nearby computers", 95);
        wcsncpy(app->page_cards[6][1].subtitle, L"Cursor and keyboard", 63);

        int cy = content_y + kc_scale(app, 48);
        int info_w = cw * 36 / 100;
        if (info_w > kc_scale(app, 360)) info_w = kc_scale(app, 360);
        int map_w = cw - info_w - kc_scale(app, 20), info_x = cx + map_w + kc_scale(app, 20);
        MoveWindow(kc_t7(app, IDC_XSCR_DIAGRAM), cx, cy, map_w, map_h, TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_STATUS_LBL), info_x, cy, info_w, map_h - kc_scale(app, 34), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_TOGGLE_REM), info_x, cy + map_h - kc_scale(app, 28), kc_scale(app, 148),
                   kc_scale(app, 28), TRUE);
        cy += map_h - kc_scale(app, 22);
        if (pairing_active) {
            cy += kc_scale(app, 30);
            int pin_w = kc_scale(app, 82);
            int pok_w = kc_scale(app, 98);
            int pno_w = kc_scale(app, 98);
            int pair_lw = kc_scale(app, 280);
            MoveWindow(kc_t7(app, IDC_XSCR_PAIR_LBL), cx, cy + kc_scale(app, 4), pair_lw, kc_scale(app, 20), TRUE);
            int px_ed = cx + pair_lw + kc_scale(app, 8);
            MoveWindow(kc_t7(app, IDC_XSCR_PIN_ED), px_ed, cy, pin_w, kc_scale(app, 26), TRUE);
            MoveWindow(kc_t7(app, IDC_XSCR_PAIR_OK), px_ed + pin_w + kc_scale(app, 6), cy, pok_w, kc_scale(app, 26), TRUE);
            MoveWindow(kc_t7(app, IDC_XSCR_PAIR_NO), px_ed + pin_w + pok_w + kc_scale(app, 12), cy, pno_w, kc_scale(app, 26), TRUE);
        }

        int ly = bot_y + kc_scale(app, 48);
        int lv_h = bot_h - kc_scale(app, 162);
        if (lv_h < kc_scale(app, 90)) lv_h = kc_scale(app, 90);
        HWND lv_p = kc_t7(app, IDC_XSCR_PEERS_LV);
        MoveWindow(lv_p, cx, ly, cw, lv_h, TRUE);
        RECT prc_lv;
        GetClientRect(lv_p, &prc_lv);
        int pcw = prc_lv.right - prc_lv.left;
        if ((GetWindowLongPtrW(lv_p, GWL_STYLE) & WS_VSCROLL) != 0 && pcw > vscr_w + kc_scale(app, 160)) {
            pcw -= vscr_w;
        }
        int pc0 = (pcw * 32) / 100;
        int pc1 = (pcw * 30) / 100;
        int pc2 = (pcw * 14) / 100;
        ListView_SetColumnWidth(lv_p, 0, pc0);
        ListView_SetColumnWidth(lv_p, 1, pc1);
        ListView_SetColumnWidth(lv_p, 2, pc2);
        ListView_SetColumnWidth(lv_p, 3, pcw - pc0 - pc1 - pc2);
        ly += lv_h + kc_scale(app, 12);

        int ip_lw = kc_scale(app, 64);
        int port_w = kc_scale(app, 58);
        int btn_c_w = kc_scale(app, 92);
        int btn_d_w = kc_scale(app, 98);
        int ip_w = cw - ip_lw - port_w - btn_c_w - btn_d_w - kc_scale(app, 28);
        if (ip_w < kc_scale(app, 110)) ip_w = kc_scale(app, 110);
        MoveWindow(kc_t7(app, IDC_XSCR_IP_LBL), cx, ly + kc_scale(app, 4), ip_lw, kc_scale(app, 18), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_IP_ED), cx + ip_lw + kc_scale(app, 4), ly, ip_w, kc_scale(app, 26), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_PORT_ED), cx + ip_lw + kc_scale(app, 10) + ip_w, ly, port_w, kc_scale(app, 26), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_CONNECT_BTN), cx + cw - btn_d_w - btn_c_w - kc_scale(app, 6), ly, btn_c_w, kc_scale(app, 28), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_DISCONN_BTN), cx + cw - btn_d_w, ly, btn_d_w, kc_scale(app, 28), TRUE);
        ly += kc_scale(app, 36);

        MoveWindow(kc_t7(app, IDC_XSCR_KBM_CHK), cx, ly + kc_scale(app, 2), kc_scale(app, 260), kc_scale(app, 22), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_DIR_LBL), cx + kc_scale(app, 272), ly + kc_scale(app, 4), kc_scale(app, 42), kc_scale(app, 18), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_EDGE_CB), cx + kc_scale(app, 318), ly, kc_scale(app, 146), kc_scale(app, 180), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_CTRL_CHK), cx + kc_scale(app, 478), ly + kc_scale(app, 2), cw - kc_scale(app, 478), kc_scale(app, 22), TRUE);
        ly += kc_scale(app, 32);
        MoveWindow(kc_t7(app, IDC_XSCR_HOTKEY_LBL), cx, ly, cw, kc_scale(app, 20), TRUE);
    } else if (app->subtab_cross == 1) {
        int fw = w;
        int card_h = kc_scale(app, 250);
        app->page_card_count[6] = 1;
        SetRect(&app->page_cards[6][0].rc, pad, content_y, pad + fw, content_y + card_h);
        wcsncpy(app->page_cards[6][0].title, L"Clipboard & File Transfer", 95);
        wcsncpy(app->page_cards[6][0].subtitle, L"Local network", 63);

        int bx = pad + m;
        int bw = fw - 2 * m;
        int ry = content_y + kc_scale(app, 54);
        int cw3 = bw / 3;
        MoveWindow(kc_t7(app, IDC_XSCR_CLIP_CHK), bx, ry, cw3, kc_scale(app, 24), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_ACLIP_CHK), bx + cw3, ry, cw3, kc_scale(app, 24), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_FILE_CHK), bx + cw3 * 2, ry, bw - cw3 * 2, kc_scale(app, 24), TRUE);
        ry += kc_scale(app, 38);
        int b4 = (bw - kc_scale(app, 18)) / 4;
        MoveWindow(kc_t7(app, IDC_XSCR_APPLY_CFG), bx, ry, b4, kc_scale(app, 30), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_SEND_CLIP), bx + b4 + kc_scale(app, 6), ry, b4, kc_scale(app, 30), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_SEND_FILE), bx + (b4 + kc_scale(app, 6)) * 2, ry, b4, kc_scale(app, 30), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_OPEN_RX), bx + (b4 + kc_scale(app, 6)) * 3, ry, bw - (b4 + kc_scale(app, 6)) * 3, kc_scale(app, 30), TRUE);
        ry += kc_scale(app, 44);
        MoveWindow(kc_t7(app, IDC_XSCR_DROP_LBL), bx, ry, bw, kc_scale(app, 70), TRUE);
    } else {
        app->page_card_count[6] = 1;
        SetRect(&app->page_cards[6][0].rc, pad, content_y, pad + w, content_y + h);
        wcsncpy(app->page_cards[6][0].title, L"Trusted Devices", 95);
        wcsncpy(app->page_cards[6][0].subtitle, L"Paired PCs", 63);

        int ty = content_y + kc_scale(app, 48);
        int tlv_h = (content_y + h - kc_scale(app, 52)) - ty;
        if (tlv_h < kc_scale(app, 120)) tlv_h = kc_scale(app, 120);
        HWND lv_t = kc_t7(app, IDC_XSCR_TRUST_LV);
        MoveWindow(lv_t, cx, ty, cw, tlv_h, TRUE);
        RECT trc_lv;
        GetClientRect(lv_t, &trc_lv);
        int tcw = trc_lv.right - trc_lv.left;
        if ((GetWindowLongPtrW(lv_t, GWL_STYLE) & WS_VSCROLL) != 0 && tcw > vscr_w + kc_scale(app, 120)) {
            tcw -= vscr_w;
        }
        int tc0 = (tcw * 38) / 100;
        int tc1 = (tcw * 34) / 100;
        ListView_SetColumnWidth(lv_t, 0, tc0);
        ListView_SetColumnWidth(lv_t, 1, tc1);
        ListView_SetColumnWidth(lv_t, 2, tcw - tc0 - tc1);

        int bty = ty + tlv_h + kc_scale(app, 12);
        MoveWindow(kc_t7(app, IDC_XSCR_TRUST_DEL), cx, bty, kc_scale(app, 144), kc_scale(app, 30), TRUE);
        MoveWindow(kc_t7(app, IDC_XSCR_TRUST_CLR), cx + kc_scale(app, 154), bty, kc_scale(app, 132), kc_scale(app, 30), TRUE);
    }
    kc_t7_apply_subtab_vis(app, pairing_active);
}

static void kc_t7_set_status(kc_gui_app_t *app, const wchar_t *text) {
    HWND h = kc_t7(app, IDC_XSCR_STATUS_LBL);
    wchar_t old[640];
    GetWindowTextW(h, old, 640);
    if (wcscmp(old, text)) SetWindowTextW(h, text);
    InvalidateRect(h, NULL, FALSE);
}

static void kc_t7_show_link(kc_gui_app_t *app, const kc_cross_ui_snapshot_t *st) {
    kc_screen_map_state map = {.edge = st->cfg.direction <= 4U ? st->cfg.direction : 0U,
                               .connected = st->state >= KC_CROSS_CONNECTED,
                               .sharing = st->cfg.kb_mouse_enabled,
                               .active_remote = st->active_remote};
    bool pairing = st->state == KC_CROSS_PAIR_PENDING;
    wchar_t host[64], ip[48], event[192], text[640], size[48] = L"";
    if (map.connected || pairing) {
        kc_t7_utf8_to_wide(st->connected_peer_name[0] ? st->connected_peer_name : st->pairing_peer_name, map.name, 64U);
        map.remote_w = st->connected_peer_w;
        map.remote_h = st->connected_peer_h;
    }
    kc_screen_map_sync(&map);

    kc_t7_utf8_to_wide(st->local_host, host, 64U);
    kc_t7_utf8_to_wide(st->local_ip, ip, 48U);
    kc_t7_utf8_to_wide(st->last_event, event, 192U);
    const wchar_t *peer = map.name[0] ? map.name : L"the other computer";
    int n = map.active_remote       ? _snwprintf(text, 640, L"Controlling %ls\n", peer)
            : st->receiving_remote  ? _snwprintf(text, 640, L"Controlled by %ls\n", peer)
            : map.connected         ? _snwprintf(text, 640, L"Connected to %ls\n", peer)
            : pairing               ? _snwprintf(text, 640, L"Pairing with %ls\n", peer)
                                    : _snwprintf(text, 640, L"Not connected\n");
    if (map.connected) {
        wchar_t addr[48];
        kc_t7_utf8_to_wide(st->connected_peer_ip, addr, 48U);
        if (map.remote_w && map.remote_h) _snwprintf(size, 48, L", %d \x00D7 %d", map.remote_w, map.remote_h);
        size[47] = 0;
        n += _snwprintf(text + n, 640U - (size_t)n, L"%ls%ls\n", addr, size);
    }
    n += _snwprintf(text + n, 640U - (size_t)n, L"Mouse and keyboard %ls, clipboard %ls, files %ls\n",
                    st->cfg.kb_mouse_enabled ? L"on" : L"off",
                    !st->cfg.clipboard_enabled ? L"off" : st->cfg.clipboard_auto_sync ? L"auto" : L"on",
                    st->cfg.file_transfer_enabled ? L"on" : L"off");
    n += _snwprintf(text + n, 640U - (size_t)n, L"This PC: %ls, %ls port %u\n", host, ip, (unsigned)st->local_tcp_port);
    if (event[0]) _snwprintf(text + n, 640U - (size_t)n, L"Last event: %ls", event);
    text[639] = 0;
    kc_t7_set_status(app, text);
}

/* The lists are filled again on every update, so the selected row is kept. */
static int kc_t7_list_begin(HWND lv) {
    int chosen = ListView_GetNextItem(lv, -1, LVNI_SELECTED);
    ListView_DeleteAllItems(lv);
    return chosen;
}

static void kc_t7_list_end(HWND lv, int chosen) {
    if (chosen >= 0) {
        ListView_SetItemState(lv, chosen, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }
}

void kc_gui_cross_sync(kc_gui_app_t *app) {
    if (!app->tab_pages[6]) return;
    if (!app->cross) {
        kc_t7_set_status(app, L"Not started\nOpen this page to look for computers on your network.");
        SetWindowTextW(kc_t7(app, IDC_XSCR_PAIR_LBL), L"6-Digit PIN (optional or when prompted):");
        EnableWindow(kc_t7(app, IDC_XSCR_PAIR_OK), FALSE);
        EnableWindow(kc_t7(app, IDC_XSCR_PAIR_NO), FALSE);
        EnableWindow(kc_t7(app, IDC_XSCR_TOGGLE_REM), FALSE);
        EnableWindow(kc_t7(app, IDC_XSCR_DISCONN_BTN), FALSE);
        EnableWindow(kc_t7(app, IDC_XSCR_SEND_CLIP), FALSE);
        EnableWindow(kc_t7(app, IDC_XSCR_SEND_FILE), FALSE);
        kc_screen_map_sync(&(kc_screen_map_state){0});
        kc_t7_apply_subtab_vis(app, false);
        return;
    }
    kc_cross_ui_snapshot_t st;
    kc_cross_engine_get_snapshot(app->cross, &st);

    bool prev = app->suppressing_sync;
    app->suppressing_sync = true;

    kc_t7_show_link(app, &st);

    wchar_t pair_msg[160];
    if (st.incoming_pair) {
        wchar_t pw[64], pinw[16];
        kc_t7_utf8_to_wide(st.pairing_peer_name, pw, 64U);
        kc_t7_utf8_to_wide(st.pairing_pin, pinw, 16U);
        _snwprintf(pair_msg, 160, L"%ls wants to pair \x2014 PIN: %ls (%us)", pw, pinw, (unsigned)st.pairing_secs_left);
    } else if (st.outgoing_pair) {
        wchar_t pw[64];
        kc_t7_utf8_to_wide(st.pairing_peer_name, pw, 64U);
        _snwprintf(pair_msg, 160, L"Enter PIN from %ls (%us):", pw, (unsigned)st.pairing_secs_left);
    } else {
        _snwprintf(pair_msg, 160, L"6-Digit PIN (optional or when prompted):");
    }
    pair_msg[159] = L'\0';
    SetWindowTextW(kc_t7(app, IDC_XSCR_PAIR_LBL), pair_msg);
    EnableWindow(kc_t7(app, IDC_XSCR_PAIR_OK), st.outgoing_pair);
    EnableWindow(kc_t7(app, IDC_XSCR_PAIR_NO), st.incoming_pair || st.outgoing_pair);
    SetWindowTextW(kc_t7(app, IDC_XSCR_TOGGLE_REM), st.active_remote ? L"Return Local" : L"Jump to Remote");
    EnableWindow(kc_t7(app, IDC_XSCR_TOGGLE_REM), st.state >= KC_CROSS_CONNECTED && st.cfg.kb_mouse_enabled);

    HWND lv = kc_t7(app, IDC_XSCR_PEERS_LV);
    int chosen = kc_t7_list_begin(lv);
    for (size_t i = 0U; i < st.peer_count; ++i) {
        wchar_t ph[64], pip[48], pport[16], pst[32];
        kc_t7_utf8_to_wide(st.peers[i].host, ph, 64U);
        kc_t7_utf8_to_wide(st.peers[i].ip, pip, 48U);
        _snwprintf(pport, 16, L"%u", (unsigned)st.peers[i].tcp_port);
        if (st.peers[i].connected) wcscpy(pst, L"Connected");
        else if (st.peers[i].trusted) wcscpy(pst, L"Trusted");
        else wcscpy(pst, L"Discovered");
        LVITEMW it;
        memset(&it, 0, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = (int)i;
        it.pszText = ph;
        int row = ListView_InsertItem(lv, &it);
        ListView_SetItemText(lv, row, 1, pip);
        ListView_SetItemText(lv, row, 2, pport);
        ListView_SetItemText(lv, row, 3, pst);
    }
    kc_t7_list_end(lv, chosen);

    SendMessageW(kc_t7(app, IDC_XSCR_KBM_CHK), BM_SETCHECK, st.cfg.kb_mouse_enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t7(app, IDC_XSCR_EDGE_CB), CB_SETCURSEL, (WPARAM)(st.cfg.direction <= 4U ? st.cfg.direction : 0U), 0);
    SendMessageW(kc_t7(app, IDC_XSCR_CTRL_CHK), BM_SETCHECK, st.cfg.hold_ctrl_to_cross ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t7(app, IDC_XSCR_CLIP_CHK), BM_SETCHECK, st.cfg.clipboard_enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t7(app, IDC_XSCR_ACLIP_CHK), BM_SETCHECK, st.cfg.clipboard_auto_sync ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t7(app, IDC_XSCR_FILE_CHK), BM_SETCHECK, st.cfg.file_transfer_enabled ? BST_CHECKED : BST_UNCHECKED, 0);

    bool conn = (st.state >= KC_CROSS_CONNECTED);
    EnableWindow(kc_t7(app, IDC_XSCR_DISCONN_BTN), st.state != KC_CROSS_IDLE);
    EnableWindow(kc_t7(app, IDC_XSCR_SEND_CLIP), conn && st.cfg.clipboard_enabled);
    EnableWindow(kc_t7(app, IDC_XSCR_SEND_FILE), conn && st.cfg.file_transfer_enabled);

    wchar_t xstat[160], rdir[260], drop_w[440];
    kc_t7_utf8_to_wide(st.last_xfer_status[0] ? st.last_xfer_status : "Drop any file here when connected to send.", xstat, 160U);
    kc_t7_utf8_to_wide(st.cfg.receive_dir, rdir, 260U);
    uint64_t counts[] = {st.files_sent, st.files_recv, st.clip_sync_count};
    if (memcmp(app->transfer_counts, counts, sizeof(counts))) {
        memcpy(app->transfer_counts, counts, sizeof(counts));
        if (app->subtab_cross == 1) InvalidateRect(app->tab_pages[6], NULL, FALSE);
    }
    _snwprintf(drop_w, 440, L"Receive folder    %ls\n%ls", rdir, xstat);
    drop_w[439] = L'\0';
    SetWindowTextW(kc_t7(app, IDC_XSCR_DROP_LBL), drop_w);

    HWND tlv = kc_t7(app, IDC_XSCR_TRUST_LV);
    chosen = kc_t7_list_begin(tlv);
    for (size_t i = 0U; i < st.cfg.trusted_count && i < KC_CROSS_MAX_TRUSTED; ++i) {
        wchar_t tn[64], ta[64], th[24];
        char short_tok[16];
        snprintf(short_tok, sizeof(short_tok), "%.10s...", st.cfg.trusted[i].token_hex);
        kc_t7_utf8_to_wide(st.cfg.trusted[i].name, tn, 64U);
        kc_t7_utf8_to_wide(st.cfg.trusted[i].addr, ta, 64U);
        kc_t7_utf8_to_wide(short_tok, th, 24U);
        LVITEMW it;
        memset(&it, 0, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = (int)i;
        it.pszText = tn;
        int row = ListView_InsertItem(tlv, &it);
        ListView_SetItemText(tlv, row, 1, ta);
        ListView_SetItemText(tlv, row, 2, th);
    }
    kc_t7_list_end(tlv, chosen);

    bool pair_now = st.incoming_pair || st.outgoing_pair;
    static bool s_prev_pair_vis = false;
    if (pair_now != s_prev_pair_vis && app->subtab_cross == 0) {
        s_prev_pair_vis = pair_now;
        RECT prc;
        GetClientRect(app->tab_pages[6], &prc);
        kc_gui_cross_layout(app, &prc);
        InvalidateRect(app->tab_pages[6], NULL, TRUE);
    } else {
        kc_t7_apply_subtab_vis(app, pair_now);
    }
    app->suppressing_sync = prev;
}

static void kc_t7_save_cfg_from_ui(kc_gui_app_t *app) {
    if (!app->cross) return;
    kc_cross_ui_snapshot_t st;
    kc_cross_engine_get_snapshot(app->cross, &st);
    kc_cross_config_t cfg = st.cfg;
    cfg.kb_mouse_enabled = SendMessageW(kc_t7(app, IDC_XSCR_KBM_CHK), BM_GETCHECK, 0, 0) == BST_CHECKED;
    int edge_sel = (int)SendMessageW(kc_t7(app, IDC_XSCR_EDGE_CB), CB_GETCURSEL, 0, 0);
    cfg.direction = (uint8_t)((edge_sel >= 0 && edge_sel <= 4) ? edge_sel : 0);
    cfg.hold_ctrl_to_cross = SendMessageW(kc_t7(app, IDC_XSCR_CTRL_CHK), BM_GETCHECK, 0, 0) == BST_CHECKED;
    cfg.clipboard_enabled = SendMessageW(kc_t7(app, IDC_XSCR_CLIP_CHK), BM_GETCHECK, 0, 0) == BST_CHECKED;
    cfg.clipboard_auto_sync = SendMessageW(kc_t7(app, IDC_XSCR_ACLIP_CHK), BM_GETCHECK, 0, 0) == BST_CHECKED;
    cfg.file_transfer_enabled = SendMessageW(kc_t7(app, IDC_XSCR_FILE_CHK), BM_GETCHECK, 0, 0) == BST_CHECKED;
    kc_cross_engine_apply_config(app->cross, &cfg);
    kc_gui_set_status(app, L"Cross-Screen settings saved.");
}

void kc_gui_cross_set_edge(kc_gui_app_t *app, unsigned edge) {
    static const wchar_t *const said[] = {L"Edge crossing is off. The hotkey still works.", L"Crossing at the left edge.",
                                          L"Crossing at the right edge.", L"Crossing at the top edge.",
                                          L"Crossing at the bottom edge."};
    if (!app->cross || edge > 4U) return;
    SendMessageW(kc_t7(app, IDC_XSCR_EDGE_CB), CB_SETCURSEL, edge, 0);
    kc_t7_save_cfg_from_ui(app);
    kc_gui_cross_sync(app);
    kc_gui_set_status(app, said[edge]);
}

bool kc_gui_cross_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl) {
    if (app->suppressing_sync) return false;
    if (id >= IDC_SEG_T7_CONN && id <= IDC_SEG_T7_TRUST && code == BN_CLICKED) {
        int next = (int)(id - IDC_SEG_T7_CONN);
        if (app->subtab_cross != next) {
            app->subtab_cross = next;
            RECT prc;
            GetClientRect(app->tab_pages[6], &prc);
            kc_gui_cross_layout(app, &prc);
            kc_gui_cross_sync(app);
            InvalidateRect(app->tab_pages[6], NULL, TRUE);
            kc_gui_recover_hidden_focus(app);
        }
        return true;
    }
    if (!app->cross) return false;
    if (code != BN_CLICKED && code != CBN_SELCHANGE) return false;

    if (id == IDC_XSCR_CONNECT_BTN && code == BN_CLICKED) {
        wchar_t wip[64] = L"", wport[16] = L"", wpin[16] = L"";
        GetWindowTextW(kc_t7(app, IDC_XSCR_IP_ED), wip, 64);
        GetWindowTextW(kc_t7(app, IDC_XSCR_PORT_ED), wport, 16);
        GetWindowTextW(kc_t7(app, IDC_XSCR_PIN_ED), wpin, 16);
        char ip[64], pin[16];
        kc_t7_wide_to_utf8(wip, ip, sizeof(ip));
        kc_t7_wide_to_utf8(wpin, pin, sizeof(pin));
        uint16_t port = (uint16_t)_wtoi(wport);
        if (!port) port = (uint16_t)KC_CROSS_TCP_PORT;
        if (!kc_cross_engine_connect_peer(app->cross, ip, port, pin[0] ? pin : NULL)) {
            kc_gui_set_status(app, L"Enter a valid LAN IPv4 address (e.g. 192.168.1.50).");
        }
        return true;
    }
    if (id == IDC_XSCR_DISCONN_BTN && code == BN_CLICKED) {
        kc_cross_engine_disconnect(app->cross);
        return true;
    }
    if (id == IDC_XSCR_PAIR_OK && code == BN_CLICKED) {
        wchar_t wpin[16] = L"";
        char pin[16];
        GetWindowTextW(kc_t7(app, IDC_XSCR_PIN_ED), wpin, 16);
        kc_t7_wide_to_utf8(wpin, pin, sizeof(pin));
        if (!kc_cross_engine_respond_pair(app->cross, true, pin)) {
            kc_gui_set_status(app, L"Enter all 6 digits of the remote host PIN.");
        }
        return true;
    }
    if (id == IDC_XSCR_PAIR_NO && code == BN_CLICKED) {
        kc_cross_engine_respond_pair(app->cross, false, NULL);
        return true;
    }
    if (id == IDC_XSCR_TOGGLE_REM && code == BN_CLICKED) {
        kc_cross_engine_toggle_remote(app->cross, -1);
        return true;
    }
    if (id == IDC_XSCR_DIAGRAM && code == BN_CLICKED) {
        kc_screen_map_menu(app);
        return true;
    }
    if (id == IDC_XSCR_EDGE_CB && code == CBN_SELCHANGE) {
        LRESULT edge = SendMessageW(ctrl, CB_GETCURSEL, 0, 0);
        kc_gui_cross_set_edge(app, edge > 0 ? (unsigned)edge : 0U);
        return true;
    }
    if (code == BN_CLICKED && (id == IDC_XSCR_KBM_CHK || id == IDC_XSCR_CTRL_CHK)) {
        kc_t7_save_cfg_from_ui(app);
        kc_gui_cross_sync(app);
        return true;
    }
    if (id == IDC_XSCR_APPLY_CFG && code == BN_CLICKED) {
        kc_t7_save_cfg_from_ui(app);
        return true;
    }
    if (id == IDC_XSCR_SEND_CLIP && code == BN_CLICKED) {
        kc_cross_engine_send_clipboard_now(app->cross);
        return true;
    }
    if (id == IDC_XSCR_SEND_FILE && code == BN_CLICKED) {
        wchar_t path[MAX_PATH] = L"";
        OPENFILENAMEW ofn;
        memset(&ofn, 0, sizeof(ofn));
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = app->hwnd;
        ofn.lpstrFilter = L"All Files (*.*)\0*.*\0";
        ofn.lpstrFile = path;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&ofn)) {
            kc_cross_engine_send_file(app->cross, path);
        }
        return true;
    }
    if (id == IDC_XSCR_OPEN_RX && code == BN_CLICKED) {
        kc_cross_ui_snapshot_t st;
        kc_cross_engine_get_snapshot(app->cross, &st);
        wchar_t wdir[MAX_PATH];
        kc_t7_utf8_to_wide(st.cfg.receive_dir, wdir, MAX_PATH);
        CreateDirectoryW(wdir, NULL);
        ShellExecuteW(app->hwnd, L"open", wdir, NULL, NULL, SW_SHOWNORMAL);
        return true;
    }
    if (id == IDC_XSCR_TRUST_DEL && code == BN_CLICKED) {
        HWND tlv = kc_t7(app, IDC_XSCR_TRUST_LV);
        int sel = ListView_GetNextItem(tlv, -1, LVNI_SELECTED);
        if (sel >= 0) {
            kc_cross_ui_snapshot_t st;
            kc_cross_engine_get_snapshot(app->cross, &st);
            if (sel < (int)st.cfg.trusted_count) {
                /* The ID, because two PCs can have the same name. */
                const kc_cross_trusted_peer_t *tp = &st.cfg.trusted[sel];
                kc_cross_engine_remove_trusted(app->cross, tp->peer_id[0] ? tp->peer_id : tp->name);
            }
        }
        return true;
    }
    if (id == IDC_XSCR_TRUST_CLR && code == BN_CLICKED) {
        kc_cross_engine_clear_trusted(app->cross);
        return true;
    }
    return false;
}

bool kc_gui_cross_handle_notify(kc_gui_app_t *app, const NMHDR *nm) {
    if (!nm || !app->cross) return false;
    if (nm->idFrom == IDC_XSCR_PEERS_LV && (nm->code == NM_CLICK || nm->code == NM_DBLCLK)) {
        const NMITEMACTIVATE *ia = (const NMITEMACTIVATE *)nm;
        if (ia->iItem >= 0) {
            wchar_t wip[48] = L"", wport[16] = L"";
            HWND lv = kc_t7(app, IDC_XSCR_PEERS_LV);
            ListView_GetItemText(lv, ia->iItem, 1, wip, 48);
            ListView_GetItemText(lv, ia->iItem, 2, wport, 16);
            SetWindowTextW(kc_t7(app, IDC_XSCR_IP_ED), wip);
            SetWindowTextW(kc_t7(app, IDC_XSCR_PORT_ED), wport);
            if (nm->code == NM_DBLCLK) {
                char ip[48];
                kc_t7_wide_to_utf8(wip, ip, sizeof(ip));
                kc_cross_engine_connect_peer(app->cross, ip, (uint16_t)_wtoi(wport), NULL);
            }
        }
        return true;
    }
    return false;
}

/* Connection state, then what is shared, this PC's address and the last event. */
static void kc_t7_draw_status(const kc_gui_app_t *app, const DRAWITEMSTRUCT *dis) {
    const kc_gui_theme_t *th = &app->theme;
    wchar_t text[640], *next = NULL;
    GetWindowTextW(dis->hwndItem, text, 640);
    FillRect(dis->hDC, &dis->rcItem, th->br_card);
    SetBkMode(dis->hDC, TRANSPARENT);
    RECT r = dis->rcItem;
    bool first = true;
    HGDIOBJ old = SelectObject(dis->hDC, app->font_bold);
    for (wchar_t *line = wcstok(text, L"\n", &next); line; line = wcstok(NULL, L"\n", &next)) {
        RECT need = r;
        UINT how = DT_LEFT | DT_NOPREFIX | (first ? DT_SINGLELINE | DT_END_ELLIPSIS : DT_WORDBREAK);
        SelectObject(dis->hDC, first ? app->font_bold : app->font_small);
        SetTextColor(dis->hDC, first ? th->text_primary : th->text_secondary);
        DrawTextW(dis->hDC, line, -1, &need, how | DT_CALCRECT);
        if (need.bottom > dis->rcItem.bottom) {
            /* Keep what fits instead of cutting a line in half. */
            r.bottom = r.top + (r.bottom - r.top) / kc_scale(app, 16) * kc_scale(app, 16);
            how |= DT_END_ELLIPSIS | DT_EDITCONTROL;
        }
        if (r.bottom - r.top < kc_scale(app, 14)) break;
        DrawTextW(dis->hDC, line, -1, &r, how);
        r.top = need.bottom + kc_scale(app, first ? 6 : 3);
        first = false;
    }
    SelectObject(dis->hDC, old);
}

bool kc_gui_cross_handle_drawitem(kc_gui_app_t *app, const DRAWITEMSTRUCT *dis) {
    if (!dis) return false;
    if (dis->CtlID == IDC_XSCR_DIAGRAM) kc_screen_map_draw(app, dis);
    else if (dis->CtlID == IDC_XSCR_STATUS_LBL) kc_t7_draw_status(app, dis);
    else return false;
    return true;
}

void kc_gui_cross_handle_drop(kc_gui_app_t *app, HDROP hdrop) {
    if (!hdrop) return;
    if (app && app->cross) {
        UINT cnt = DragQueryFileW(hdrop, 0xFFFFFFFFU, NULL, 0U);
        if (cnt > 0U) {
            wchar_t path[MAX_PATH] = L"";
            if (DragQueryFileW(hdrop, 0U, path, MAX_PATH) > 0U) {
                if (!kc_cross_engine_send_file(app->cross, path)) {
                    kc_gui_set_status(app, L"Connect to a peer with File Transfer enabled before dropping files.");
                }
            }
        }
    }
    DragFinish(hdrop);
}

#include "gui_state.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum kc_btn_cat {
    CAT_MOUSE = 0,
    CAT_KEYBOARD,
    CAT_MEDIA,
    CAT_SHORTCUT,
    CAT_DPI,
    CAT_POLLING,
    CAT_PROFILE,
    CAT_GAME,
    CAT_MACRO,
    CAT_DISABLE,
    CAT_DEFAULT
};

static HWND kc_t3(const kc_gui_app_t *app, int id) {
    return GetDlgItem(app->tab_pages[2], id);
}

static HWND kc_mk3(HWND p, HINSTANCE hi, HFONT f, const wchar_t *cls, const wchar_t *txt,
                   DWORD style, DWORD ex, int id) {
    HWND h = CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | style,
                             0, 0, 10, 10, p, (HMENU)(UINT_PTR)id, hi, NULL);
    if (h && f) SendMessageW(h, WM_SETFONT, (WPARAM)f, TRUE);
    return h;
}

static void kc_t3_fill_categories(HWND cb) {
    static const wchar_t *k_cats[11] = {
        L"Basic Mouse",
        L"Keyboard Key / Combo",
        L"Media Control",
        L"System Shortcut (Win / Mac)",
        L"DPI Control",
        L"Polling Rate Control",
        L"Switch Profile",
        L"Game Burst / Fire",
        L"Assign Saved Macro",
        L"Disable Button",
        L"Restore Factory Default"
    };
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    for (int i = 0; i < 11; ++i) {
        SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)k_cats[i]);
    }
}

static int kc_cat_from_binding(const kc_m7_key_binding_t *b) {
    switch (b->fun_type) {
        case KC_M7_FUN_MOUSE:        return CAT_MOUSE;
        case KC_M7_FUN_KEYBOARD:     return CAT_KEYBOARD;
        case KC_M7_FUN_MEDIA:        return CAT_MEDIA;
        case KC_M7_FUN_SHORTCUT:     return CAT_SHORTCUT;
        case KC_M7_FUN_DPI:          return CAT_DPI;
        case KC_M7_FUN_POLLING_RATE: return CAT_POLLING;
        case KC_M7_FUN_PROFILE:      return CAT_PROFILE;
        case KC_M7_FUN_GAME:         return CAT_GAME;
        case KC_M7_FUN_MACRO:        return CAT_MACRO;
        case KC_M7_FUN_DISABLE:      return CAT_DISABLE;
        case KC_M7_FUN_DEFAULT:
        default:                     return CAT_DEFAULT;
    }
}

static void kc_t3_populate_for_category(kc_gui_app_t *app, int cat, const kc_m7_key_binding_t *cur) {
    HWND lbl1 = kc_t3(app, IDC_KEY_LBL1);
    HWND lbl2 = kc_t3(app, IDC_KEY_LBL2);
    HWND lbl3 = kc_t3(app, IDC_KEY_LBL3);
    HWND cb1 = kc_t3(app, IDC_KEY_OPT1_CB);
    HWND cb2 = kc_t3(app, IDC_KEY_OPT2_CB);
    HWND cap = kc_t3(app, IDC_KEY_CAPTURE);
    HWND rate = kc_t3(app, IDC_KEY_GAME_RATE);
    HWND gcnt = kc_t3(app, IDC_KEY_GAME_CNT);
    HWND load_m = kc_t3(app, IDC_KEY_LOAD_MAC);
    HWND edit_m = kc_t3(app, IDC_KEY_EDIT_MAC);

    SendMessageW(cb1, CB_RESETCONTENT, 0, 0);
    SendMessageW(cb2, CB_RESETCONTENT, 0, 0);

    for (int i = 0; i < 8; ++i) ShowWindow(kc_t3(app, IDC_KEY_MOD_0 + i), SW_HIDE);
    ShowWindow(lbl1, SW_HIDE);
    ShowWindow(lbl2, SW_HIDE);
    ShowWindow(lbl3, SW_HIDE);
    ShowWindow(cb1, SW_HIDE);
    ShowWindow(cb2, SW_HIDE);
    ShowWindow(cap, SW_HIDE);
    ShowWindow(rate, SW_HIDE);
    ShowWindow(gcnt, SW_HIDE);
    ShowWindow(load_m, SW_HIDE);
    ShowWindow(edit_m, SW_HIDE);

    if (cat == CAT_MOUSE) {
        ShowWindow(lbl1, SW_SHOW);
        ShowWindow(cb1, SW_SHOW);
        SetWindowTextW(lbl1, L"Mouse Action:");
        size_t n = 0U;
        const kc_m7_named_u32_t *arr = kc_m7_basic_mouse_actions(&n);
        int sel = 0;
        for (size_t i = 0; i < n; ++i) {
            wchar_t w[64];
            kc_gui_utf8_to_wide(arr[i].label, w, 64);
            int row = (int)SendMessageW(cb1, CB_ADDSTRING, 0, (LPARAM)w);
            SendMessageW(cb1, CB_SETITEMDATA, (WPARAM)row, (LPARAM)arr[i].value);
            if (cur && arr[i].value == cur->mouse_code) sel = row;
        }
        SendMessageW(cb1, CB_SETCURSEL, (WPARAM)sel, 0);
    } else if (cat == CAT_KEYBOARD) {
        for (int i = 0; i < 8; ++i) {
            HWND chk = kc_t3(app, IDC_KEY_MOD_0 + i);
            ShowWindow(chk, SW_SHOW);
            bool has = cur && ((cur->modifiers & (1U << i)) != 0U);
            SendMessageW(chk, BM_SETCHECK, has ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        ShowWindow(lbl1, SW_SHOW);
        ShowWindow(cb1, SW_SHOW);
        ShowWindow(lbl2, SW_SHOW);
        ShowWindow(cb2, SW_SHOW);
        ShowWindow(cap, SW_SHOW);
        SetWindowTextW(lbl1, L"Primary Key:");
        SetWindowTextW(lbl2, L"Secondary Key:");

        SendMessageW(cb1, CB_ADDSTRING, 0, (LPARAM)L"(None)");
        SendMessageW(cb1, CB_SETITEMDATA, 0, 0);
        SendMessageW(cb2, CB_ADDSTRING, 0, (LPARAM)L"(None)");
        SendMessageW(cb2, CB_SETITEMDATA, 0, 0);

        size_t kn = 0U;
        const kc_m7_hid_key_desc_t *keys = kc_m7_hid_keys(&kn);
        int sel1 = 0, sel2 = 0;
        for (size_t i = 0; i < kn; ++i) {
            if (keys[i].hid_code >= 224U && keys[i].hid_code <= 231U) {
                continue;
            }
            wchar_t w[48];
            kc_gui_utf8_to_wide(keys[i].label, w, 48);
            int r1 = (int)SendMessageW(cb1, CB_ADDSTRING, 0, (LPARAM)w);
            SendMessageW(cb1, CB_SETITEMDATA, (WPARAM)r1, (LPARAM)keys[i].hid_code);
            int r2 = (int)SendMessageW(cb2, CB_ADDSTRING, 0, (LPARAM)w);
            SendMessageW(cb2, CB_SETITEMDATA, (WPARAM)r2, (LPARAM)keys[i].hid_code);
            if (cur && keys[i].hid_code == cur->kb_keys[0]) sel1 = r1;
            if (cur && keys[i].hid_code == cur->kb_keys[1]) sel2 = r2;
        }
        SendMessageW(cb1, CB_SETCURSEL, (WPARAM)sel1, 0);
        SendMessageW(cb2, CB_SETCURSEL, (WPARAM)sel2, 0);
    } else if (cat == CAT_MEDIA) {
        ShowWindow(lbl1, SW_SHOW);
        ShowWindow(cb1, SW_SHOW);
        SetWindowTextW(lbl1, L"Media Key:");
        size_t n = 0U;
        const kc_m7_named_u32_t *arr = kc_m7_media_actions(&n);
        int sel = 0;
        for (size_t i = 0; i < n; ++i) {
            wchar_t w[64];
            kc_gui_utf8_to_wide(arr[i].label, w, 64);
            int row = (int)SendMessageW(cb1, CB_ADDSTRING, 0, (LPARAM)w);
            SendMessageW(cb1, CB_SETITEMDATA, (WPARAM)row, (LPARAM)arr[i].value);
            if (cur && arr[i].value == cur->media_code) sel = row;
        }
        SendMessageW(cb1, CB_SETCURSEL, (WPARAM)sel, 0);
    } else if (cat == CAT_SHORTCUT) {
        ShowWindow(lbl1, SW_SHOW);
        ShowWindow(cb1, SW_SHOW);
        SetWindowTextW(lbl1, L"OS Shortcut:");
        size_t n = 0U;
        const kc_m7_named_u32_t *arr = kc_m7_shortcut_actions(&n);
        int sel = 0;
        for (size_t i = 0; i < n; ++i) {
            wchar_t w[80];
            kc_gui_utf8_to_wide(arr[i].label, w, 80);
            int row = (int)SendMessageW(cb1, CB_ADDSTRING, 0, (LPARAM)w);
            SendMessageW(cb1, CB_SETITEMDATA, (WPARAM)row, (LPARAM)arr[i].value);
            if (cur && arr[i].value == cur->mouse_code) sel = row;
        }
        SendMessageW(cb1, CB_SETCURSEL, (WPARAM)sel, 0);
    } else if (cat == CAT_DPI || cat == CAT_POLLING) {
        ShowWindow(lbl1, SW_SHOW);
        ShowWindow(cb1, SW_SHOW);
        SetWindowTextW(lbl1, (cat == CAT_DPI) ? L"DPI Action:" : L"Polling Action:");
        static const wchar_t *k_ops[3] = {L"Cycle All Stages", L"Next Stage (+)", L"Previous Stage (-)"};
        int sel = 0;
        for (int i = 0; i < 3; ++i) {
            SendMessageW(cb1, CB_ADDSTRING, 0, (LPARAM)k_ops[i]);
            SendMessageW(cb1, CB_SETITEMDATA, (WPARAM)i, (LPARAM)(i + 1));
            if (cur && cur->loop_op == (uint8_t)(i + 1)) sel = i;
        }
        SendMessageW(cb1, CB_SETCURSEL, (WPARAM)sel, 0);
    } else if (cat == CAT_PROFILE) {
        ShowWindow(lbl1, SW_SHOW);
        ShowWindow(cb1, SW_SHOW);
        SetWindowTextW(lbl1, L"Target Profile:");
        uint8_t pcnt = app->dev.snap.base.profile_count ? app->dev.snap.base.profile_count : KC_M7_MAX_PROFILES;
        if (pcnt > KC_M7_MAX_PROFILES) pcnt = KC_M7_MAX_PROFILES;
        int sel = 0;
        for (uint8_t i = 0; i < pcnt; ++i) {
            wchar_t w[64];
            kc_gui_utf8_to_wide(app->library.profile_names[i], w, 64);
            if (w[0] == L'\0') _snwprintf(w, 64, L"Profile %u", (unsigned)i + 1U);
            int row = (int)SendMessageW(cb1, CB_ADDSTRING, 0, (LPARAM)w);
            SendMessageW(cb1, CB_SETITEMDATA, (WPARAM)row, (LPARAM)i);
            if (cur && cur->target_profile == i) sel = row;
        }
        SendMessageW(cb1, CB_SETCURSEL, (WPARAM)sel, 0);
    } else if (cat == CAT_GAME) {
        ShowWindow(lbl1, SW_SHOW);
        ShowWindow(cb1, SW_SHOW);
        ShowWindow(lbl2, SW_SHOW);
        ShowWindow(rate, SW_SHOW);
        ShowWindow(lbl3, SW_SHOW);
        ShowWindow(gcnt, SW_SHOW);
        SetWindowTextW(lbl1, L"Fire Target:");
        SetWindowTextW(lbl2, L"Interval (ms):");
        SetWindowTextW(lbl3, L"Repeats (0=Hold):");

        int sel = 0;
        size_t mn = 0U;
        const kc_m7_named_u32_t *marr = kc_m7_game_mouse_keys(&mn);
        for (size_t i = 0; i < mn; ++i) {
            wchar_t w[64];
            kc_gui_utf8_to_wide(marr[i].label, w, 64);
            wchar_t full[80];
            _snwprintf(full, 80, L"Mouse: %ls", w);
            int row = (int)SendMessageW(cb1, CB_ADDSTRING, 0, (LPARAM)full);
            SendMessageW(cb1, CB_SETITEMDATA, (WPARAM)row, (LPARAM)(0x100U | marr[i].value));
            if (cur && cur->game_type == KC_M7_GAME_MOUSE && cur->game_key == marr[i].value) sel = row;
        }
        size_t kn = 0U;
        const kc_m7_hid_key_desc_t *karr = kc_m7_hid_keys(&kn);
        for (size_t i = 0; i < kn; ++i) {
            wchar_t w[48], full[64];
            kc_gui_utf8_to_wide(karr[i].label, w, 48);
            _snwprintf(full, 64, L"Key: %ls", w);
            int row = (int)SendMessageW(cb1, CB_ADDSTRING, 0, (LPARAM)full);
            SendMessageW(cb1, CB_SETITEMDATA, (WPARAM)row, (LPARAM)(0x200U | karr[i].hid_code));
            if (cur && cur->game_type == KC_M7_GAME_KEYBOARD && cur->game_key == karr[i].hid_code) sel = row;
        }
        SendMessageW(cb1, CB_SETCURSEL, (WPARAM)sel, 0);

        wchar_t rbuf[16], cbuf[16];
        _snwprintf(rbuf, 16, L"%u", (unsigned)((cur && cur->game_rate_ms >= 10U) ? cur->game_rate_ms : 50U));
        _snwprintf(cbuf, 16, L"%u", (unsigned)(cur ? cur->game_count : 3U));
        SetWindowTextW(rate, rbuf);
        SetWindowTextW(gcnt, cbuf);
    } else if (cat == CAT_MACRO) {
        ShowWindow(lbl1, SW_SHOW);
        ShowWindow(cb1, SW_SHOW);
        ShowWindow(load_m, SW_SHOW);
        ShowWindow(edit_m, SW_SHOW);
        SetWindowTextW(lbl1, L"Saved Macro:");

        for (uint8_t i = 0; i < app->library.count; ++i) {
            wchar_t w[64];
            kc_gui_utf8_to_wide(app->library.macros[i].name, w, 64);
            int row = (int)SendMessageW(cb1, CB_ADDSTRING, 0, (LPARAM)w);
            SendMessageW(cb1, CB_SETITEMDATA, (WPARAM)row, (LPARAM)i);
        }
        if (app->library.count > 0U) {
            int msel = (app->selected_macro_idx >= 0 && app->selected_macro_idx < (int)app->library.count)
                ? app->selected_macro_idx : 0;
            SendMessageW(cb1, CB_SETCURSEL, (WPARAM)msel, 0);
        }
    }
}

static void kc_m7_callout_rects(const kc_gui_app_t *app, const RECT *area, RECT out_rects[KC_M7_BUTTON_COUNT]) {
    int w = area->right - area->left;
    int h = area->bottom - area->top;
    int pad = kc_scale(app, 10);
    int bw = (w * 28) / 100;
    int min_bw = kc_scale(app, 96);
    int max_bw = kc_scale(app, 132);
    if (bw < min_bw) bw = min_bw;
    if (bw > max_bw) bw = max_bw;
    int bh = kc_scale(app, 28);
    if (bh > (h - 5 * pad) / 4) bh = (h - 5 * pad) / 4;

    int lx = area->left + pad;
    int rx = area->right - pad - bw;
    int usable = h - 2 * pad - bh;
    int y0 = area->top + pad + (usable * 6) / 100;
    int y1 = area->top + pad + (usable * 36) / 100;
    int y2 = area->top + pad + (usable * 66) / 100;
    int y3 = area->top + pad + (usable * 95) / 100;

    /* 0=Left, 1=Right, 2=Middle, 3=Forward, 4=Backward, 5=Thumb, 6=ScrollUp, 7=ScrollDown */
    out_rects[0] = (RECT){lx, y0, lx + bw, y0 + bh};
    out_rects[5] = (RECT){lx, y1, lx + bw, y1 + bh};
    out_rects[3] = (RECT){lx, y2, lx + bw, y2 + bh};
    out_rects[4] = (RECT){lx, y3, lx + bw, y3 + bh};

    out_rects[1] = (RECT){rx, y0, rx + bw, y0 + bh};
    out_rects[6] = (RECT){rx, y1, rx + bw, y1 + bh};
    out_rects[2] = (RECT){rx, y2, rx + bw, y2 + bh};
    out_rects[7] = (RECT){rx, y3, rx + bw, y3 + bh};
}

static void kc_m7_photo_rect_and_anchors(const kc_gui_app_t *app,
                                         const RECT *area,
                                         RECT *out_img_rc,
                                         POINT out_anchors[KC_M7_BUTTON_COUNT]) {
    int w = area->right - area->left;
    int h = area->bottom - area->top;
    int pad = kc_scale(app, 10);
    int callout_bw = (w * 28) / 100;
    int min_bw = kc_scale(app, 96);
    int max_bw = kc_scale(app, 132);
    if (callout_bw < min_bw) callout_bw = min_bw;
    if (callout_bw > max_bw) callout_bw = max_bw;

    int src_w = (app->device_img_w > 0) ? app->device_img_w : 226;
    int src_h = (app->device_img_h > 0) ? app->device_img_h : 400;

    int max_img_w = w - 2 * (pad + callout_bw + kc_scale(app, 8));
    if (max_img_w < kc_scale(app, 80)) max_img_w = kc_scale(app, 80);
    int max_img_h = h - kc_scale(app, 22);
    if (max_img_h < kc_scale(app, 120)) max_img_h = kc_scale(app, 120);

    int img_h = max_img_h;
    int img_w = (img_h * src_w) / src_h;
    if (img_w > max_img_w) {
        img_w = max_img_w;
        img_h = (img_w * src_h) / src_w;
    }
    int ix = area->left + (w - img_w) / 2;
    int iy = area->top + (h - img_h) / 2;
    if (out_img_rc) {
        out_img_rc->left = ix;
        out_img_rc->top = iy;
        out_img_rc->right = ix + img_w;
        out_img_rc->bottom = iy + img_h;
    }
    /* Official Keychron Launcher normalized anchors on cropped M7 8K photo */
    static const double k_u[KC_M7_BUTTON_COUNT] = {
        0.555, 0.840, 0.798, 0.409, 0.450, 0.266, 0.735, 0.806
    };
    static const double k_v[KC_M7_BUTTON_COUNT] = {
        0.145, 0.130, 0.222, 0.397, 0.550, 0.250, 0.165, 0.295
    };
    for (int i = 0; i < (int)KC_M7_BUTTON_COUNT; ++i) {
        out_anchors[i].x = ix + (LONG)(k_u[i] * (double)img_w + 0.5);
        out_anchors[i].y = iy + (LONG)(k_v[i] * (double)img_h + 0.5);
    }
}

static int kc_m7_hit_slot(const kc_gui_app_t *app, const RECT *area, POINT pt) {
    RECT rects[KC_M7_BUTTON_COUNT];
    kc_m7_callout_rects(app, area, rects);
    for (int i = 0; i < (int)KC_M7_BUTTON_COUNT; ++i) {
        if (PtInRect(&rects[i], pt)) {
            return i;
        }
    }
    if (app->device_img_px && app->device_img_w > 0 && app->device_img_h > 0) {
        POINT anchors[KC_M7_BUTTON_COUNT];
        kc_m7_photo_rect_and_anchors(app, area, NULL, anchors);
        int r = kc_scale(app, 12);
        int best = -1;
        int best_d2 = r * r;
        for (int i = 0; i < (int)KC_M7_BUTTON_COUNT; ++i) {
            int dx = pt.x - anchors[i].x;
            int dy = pt.y - anchors[i].y;
            int d2 = dx * dx + dy * dy;
            if (d2 <= best_d2) {
                best_d2 = d2;
                best = i;
            }
        }
        return best;
    }
    return -1;
}

#define KC_SCH_SUBCLASS_ID 0x4B435343ULL
#define KC_SCH_TRACK_PROP  L"kc_sch_trk"

static LRESULT CALLBACK kc_sch_subclass_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam,
                                             UINT_PTR uid, DWORD_PTR dwref) {
    (void)uid;
    kc_gui_app_t *app = (kc_gui_app_t *)dwref;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS | DefSubclassProc(hwnd, msg, wparam, lparam);
        case WM_KEYDOWN:
            if (app && (wparam == VK_LEFT || wparam == VK_UP || wparam == VK_RIGHT || wparam == VK_DOWN)) {
                int delta = (wparam == VK_LEFT || wparam == VK_UP) ? -1 : 1;
                int slot = (app->selected_btn_slot + delta + (int)KC_M7_BUTTON_COUNT) % (int)KC_M7_BUTTON_COUNT;
                app->selected_btn_slot = slot;
                kc_gui_keys_sync(app);
                return 0;
            }
            break;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            InvalidateRect(hwnd, NULL, FALSE);
            break;
        case WM_MOUSEMOVE:
            if (app) {
                POINT pt = {(LONG)(short)LOWORD(lparam), (LONG)(short)HIWORD(lparam)};
                RECT rc;
                GetClientRect(hwnd, &rc);
                int hit = kc_m7_hit_slot(app, &rc, pt);
                if (hit != app->hover_btn_slot) {
                    app->hover_btn_slot = hit;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                if (!GetPropW(hwnd, KC_SCH_TRACK_PROP)) {
                    SetPropW(hwnd, KC_SCH_TRACK_PROP, (HANDLE)(uintptr_t)1U);
                    TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd, HOVER_DEFAULT};
                    TrackMouseEvent(&tme);
                }
            }
            break;
        case WM_MOUSELEAVE:
            RemovePropW(hwnd, KC_SCH_TRACK_PROP);
            if (app && app->hover_btn_slot != -1) {
                app->hover_btn_slot = -1;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;
        case WM_NCDESTROY:
            RemovePropW(hwnd, KC_SCH_TRACK_PROP);
            RemoveWindowSubclass(hwnd, kc_sch_subclass_proc, KC_SCH_SUBCLASS_ID);
            break;
        default:
            break;
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}

bool kc_gui_keys_create_page(kc_gui_app_t *app) {
    HWND p2 = app->tab_pages[2];
    HINSTANCE hi = app->hinst;
    HFONT fui = app->font_ui;
    HFONT fb = app->font_bold;

    HWND sch = kc_mk3(p2, hi, fui, L"BUTTON", L"Keychron M7 8K Button Schematic", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_KEY_SCHEMATIC);
    SetWindowSubclass(sch, kc_sch_subclass_proc, KC_SCH_SUBCLASS_ID, (DWORD_PTR)app);

    HWND lv = kc_mk3(p2, hi, fui, WC_LISTVIEWW, L"",
                     LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP,
                     0, IDC_KEY_LIST);
    kc_theme_style_listview(lv, app);
    LVCOLUMNW col;
    memset(&col, 0, sizeof(col));
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.pszText = (LPWSTR)L"Button";
    col.cx = kc_scale(app, 128);
    ListView_InsertColumn(lv, 0, &col);
    col.pszText = (LPWSTR)L"Assigned Function";
    col.cx = kc_scale(app, 250);
    ListView_InsertColumn(lv, 1, &col);

    kc_mk3(p2, hi, app->font_section, L"STATIC", L"Selected: -", 0, 0, IDC_KEY_CURRENT);
    kc_mk3(p2, hi, fui, L"STATIC", L"Category:", 0, 0, 952);
    HWND cb_cat = kc_mk3(p2, hi, fui, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, IDC_KEY_CAT_CB);
    kc_theme_attach_combo(cb_cat, app);
    kc_t3_fill_categories(cb_cat);

    static const wchar_t *k_mod_labels[8] = {
        L"LCtrl", L"LShift", L"LAlt", L"LWin",
        L"RCtrl", L"RShift", L"RAlt", L"RWin"
    };
    for (int i = 0; i < 8; ++i) {
        HWND mc = kc_mk3(p2, hi, fui, L"BUTTON", k_mod_labels[i], BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_KEY_MOD_0 + i);
        kc_theme_attach_toggle(mc, app);
    }

    kc_mk3(p2, hi, fui, L"STATIC", L"Action:", 0, 0, IDC_KEY_LBL1);
    HWND cb1 = kc_mk3(p2, hi, fui, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, IDC_KEY_OPT1_CB);
    kc_theme_attach_combo(cb1, app);
    kc_mk3(p2, hi, fui, L"STATIC", L"Key 2:", 0, 0, IDC_KEY_LBL2);
    HWND cb2 = kc_mk3(p2, hi, fui, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, IDC_KEY_OPT2_CB);
    kc_theme_attach_combo(cb2, app);
    kc_mk3(p2, hi, fui, L"STATIC", L"Repeats:", 0, 0, IDC_KEY_LBL3);
    HWND er = kc_mk3(p2, hi, fui, L"EDIT", L"50", ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_KEY_GAME_RATE);
    HWND ec = kc_mk3(p2, hi, fui, L"EDIT", L"3", ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_KEY_GAME_CNT);
    kc_theme_attach_edit(er, app);
    kc_theme_attach_edit(ec, app);

    kc_theme_attach_button(kc_mk3(p2, hi, fui, L"BUTTON", L"Capture Key...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_KEY_CAPTURE),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk3(p2, hi, fui, L"BUTTON", L"Import Macro from Button", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_KEY_LOAD_MAC),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk3(p2, hi, fui, L"BUTTON", L"Open Macros Tab...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_KEY_EDIT_MAC),
                           app, KC_BTN_SECONDARY);

    kc_theme_attach_button(kc_mk3(p2, hi, fb, L"BUTTON", L"Apply to Button", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_KEY_APPLY),
                           app, KC_BTN_PRIMARY);
    kc_theme_attach_button(kc_mk3(p2, hi, fui, L"BUTTON", L"Reset All Keys (Profile)", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_KEY_RESET_ALL),
                           app, KC_BTN_DANGER);

    return true;
}

void kc_gui_keys_layout(kc_gui_app_t *app, const RECT *rc) {
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    int m = kc_scale(app, 14);
    int cgap = kc_scale(app, 12);
    int left_w = (w * 42) / 100;
    int min_lw = kc_scale(app, 404);
    int max_lw = kc_scale(app, 540);
    if (left_w < min_lw) left_w = min_lw;
    if (left_w > max_lw) left_w = max_lw;
    int right_x = m + left_w + cgap;
    int right_w = w - right_x - m;
    int min_rw = kc_scale(app, 280);
    if (right_w < min_rw) right_w = min_rw;

    int box_h = h - 2 * m;
    int min_bh = kc_scale(app, 360);
    if (box_h < min_bh) box_h = min_bh;

    app->page_card_count[2] = 2;
    app->page_cards[2][0].rc = (RECT){m, m, m + left_w, m + box_h};
    wcsncpy(app->page_cards[2][0].title, L"Keychron M7 8K Layout", 95);
    wcsncpy(app->page_cards[2][0].subtitle, L"Click a button", 63);
    app->page_cards[2][1].rc = (RECT){right_x, m, right_x + right_w, m + box_h};
    wcsncpy(app->page_cards[2][1].title, L"Button Assignment Editor", 95);
    app->page_cards[2][1].subtitle[0] = L'\0';

    int lx = m + kc_scale(app, 16);
    int lw = left_w - kc_scale(app, 32);
    int sch_y = m + kc_scale(app, 50);
    int sch_h = ((box_h - kc_scale(app, 64)) * 56) / 100;
    int min_sh = kc_scale(app, 236);
    int max_sh = kc_scale(app, 430);
    if (sch_h < min_sh) sch_h = min_sh;
    if (sch_h > max_sh) sch_h = max_sh;
    int max_for_lv = box_h - kc_scale(app, 210);
    if (max_for_lv < kc_scale(app, 180)) max_for_lv = kc_scale(app, 180);
    if (sch_h > max_for_lv) sch_h = max_for_lv;
    MoveWindow(kc_t3(app, IDC_KEY_SCHEMATIC), lx, sch_y, lw, sch_h, TRUE);

    int lv_y = sch_y + sch_h + kc_scale(app, 10);
    int lv_h = (m + box_h - kc_scale(app, 14)) - lv_y;
    if (lv_h < kc_scale(app, 80)) lv_h = kc_scale(app, 80);
    HWND lv = kc_t3(app, IDC_KEY_LIST);
    MoveWindow(lv, lx, lv_y, lw, lv_h, TRUE);
    RECT lcrc;
    GetClientRect(lv, &lcrc);
    int lc_w = lcrc.right - lcrc.left;
    if ((GetWindowLongPtrW(lv, GWL_STYLE) & WS_VSCROLL) != 0) {
        UINT dpi = (app->dpi >= 96U) ? app->dpi : 96U;
        lc_w -= GetSystemMetricsForDpi(SM_CXVSCROLL, dpi);
    }
    int c0_w = kc_scale(app, 128);
    if (lc_w > c0_w + 40) {
        ListView_SetColumnWidth(lv, 0, c0_w);
        ListView_SetColumnWidth(lv, 1, lc_w - c0_w);
    }

    int rx = right_x + kc_scale(app, 18);
    int rw = right_w - kc_scale(app, 36);
    int ry = m + kc_scale(app, 52);

    MoveWindow(kc_t3(app, IDC_KEY_CURRENT), rx, ry, rw, kc_scale(app, 26), TRUE);
    ry += kc_scale(app, 36);
    MoveWindow(kc_t3(app, 952), rx, ry + kc_scale(app, 4), kc_scale(app, 92), kc_scale(app, 20), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_CAT_CB), rx + kc_scale(app, 98), ry, rw - kc_scale(app, 98), kc_scale(app, 260), TRUE);

    ry += kc_scale(app, 38);
    int mw = rw / 4;
    for (int i = 0; i < 4; ++i) {
        MoveWindow(kc_t3(app, IDC_KEY_MOD_0 + i), rx + i * mw, ry, mw - kc_scale(app, 4), kc_scale(app, 24), TRUE);
        MoveWindow(kc_t3(app, IDC_KEY_MOD_0 + 4 + i), rx + i * mw, ry + kc_scale(app, 26),
                   mw - kc_scale(app, 4), kc_scale(app, 24), TRUE);
    }

    ry += kc_scale(app, 60);
    int cap_w = kc_scale(app, 122);
    MoveWindow(kc_t3(app, IDC_KEY_LBL1), rx, ry + kc_scale(app, 4), kc_scale(app, 114), kc_scale(app, 20), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_OPT1_CB), rx + kc_scale(app, 118), ry, rw - kc_scale(app, 118) - cap_w - kc_scale(app, 8),
               kc_scale(app, 260), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_CAPTURE), rx + rw - cap_w, ry, cap_w, kc_scale(app, 28), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_LOAD_MAC), rx, ry + kc_scale(app, 42), kc_scale(app, 196), kc_scale(app, 30), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_EDIT_MAC), rx + kc_scale(app, 206), ry + kc_scale(app, 42), kc_scale(app, 160), kc_scale(app, 30), TRUE);

    ry += kc_scale(app, 40);
    MoveWindow(kc_t3(app, IDC_KEY_LBL2), rx, ry + kc_scale(app, 4), kc_scale(app, 114), kc_scale(app, 20), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_OPT2_CB), rx + kc_scale(app, 118), ry, rw - kc_scale(app, 118) - cap_w - kc_scale(app, 8),
               kc_scale(app, 260), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_GAME_RATE), rx + kc_scale(app, 118), ry + kc_scale(app, 1), kc_scale(app, 94), kc_scale(app, 26), TRUE);

    ry += kc_scale(app, 40);
    MoveWindow(kc_t3(app, IDC_KEY_LBL3), rx, ry + kc_scale(app, 4), kc_scale(app, 114), kc_scale(app, 20), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_GAME_CNT), rx + kc_scale(app, 118), ry + kc_scale(app, 1), kc_scale(app, 94), kc_scale(app, 26), TRUE);

    int ay = m + box_h - kc_scale(app, 46);
    int kapp_w = kc_scale(app, 166);
    int krst_w = kc_scale(app, 205);
    int kgap = kc_scale(app, 12);
    if (kapp_w + kgap + krst_w > rw) {
        krst_w = rw - kapp_w - kgap;
        if (krst_w < kc_scale(app, 120)) krst_w = kc_scale(app, 120);
    }
    MoveWindow(kc_t3(app, IDC_KEY_APPLY), rx, ay, kapp_w, kc_scale(app, 32), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_RESET_ALL), rx + kapp_w + kgap, ay, krst_w, kc_scale(app, 32), TRUE);
}

void kc_gui_keys_sync(kc_gui_app_t *app) {
    if (app->capturing_key) {
        app->capturing_key = false;
        SetWindowTextW(kc_t3(app, IDC_KEY_CAPTURE), L"Capture Key...");
    }
    bool on = app->dev.online;
    size_t bcnt = 0U;
    const kc_m7_button_desc_t *btns = kc_m7_buttons(&bcnt);
    HWND lv = kc_t3(app, IDC_KEY_LIST);

    bool prev = app->suppressing_sync;
    app->suppressing_sync = true;
    ListView_DeleteAllItems(lv);
    for (size_t i = 0U; i < bcnt; ++i) {
        wchar_t wname[64], wbind[96];
        char bind_str[96];
        kc_gui_utf8_to_wide(btns[i].label, wname, 64);
        kc_m7_format_binding(&app->dev.snap.keys[i], bind_str, sizeof(bind_str));
        if (app->dev.snap.keys[i].fun_type == KC_M7_FUN_MACRO && app->dev.snap.has_macro[i]) {
            snprintf(bind_str, sizeof(bind_str), "Macro (%u steps)",
                     (unsigned)app->dev.snap.macros[i].event_count);
        }
        kc_gui_utf8_to_wide(bind_str, wbind, 96);

        LVITEMW item;
        memset(&item, 0, sizeof(item));
        item.mask = LVIF_TEXT;
        item.iItem = (int)i;
        item.pszText = wname;
        ListView_InsertItem(lv, &item);
        ListView_SetItemText(lv, (int)i, 1, wbind);
    }
    if (app->selected_btn_slot < 0 || app->selected_btn_slot >= (int)bcnt) {
        app->selected_btn_slot = 0;
    }
    ListView_SetItemState(lv, app->selected_btn_slot, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);

    const kc_m7_key_binding_t *cur = &app->dev.snap.keys[app->selected_btn_slot];
    char bstr[96];
    kc_m7_format_binding(cur, bstr, sizeof(bstr));
    if (cur->fun_type == KC_M7_FUN_MACRO && app->dev.snap.has_macro[app->selected_btn_slot]) {
        snprintf(bstr, sizeof(bstr), "Macro (%u steps)",
                 (unsigned)app->dev.snap.macros[app->selected_btn_slot].event_count);
    }
    wchar_t wlabel[64], wcur[96], wtitle[160];
    kc_gui_utf8_to_wide(btns[app->selected_btn_slot].label, wlabel, 64);
    kc_gui_utf8_to_wide(bstr, wcur, 96);
    _snwprintf(wtitle, 160, L"Selected: %ls  [%ls]", wlabel, wcur);
    wtitle[159] = L'\0';
    SetWindowTextW(kc_t3(app, IDC_KEY_CURRENT), wtitle);

    int cat = kc_cat_from_binding(cur);
    SendMessageW(kc_t3(app, IDC_KEY_CAT_CB), CB_SETCURSEL, (WPARAM)cat, 0);
    kc_t3_populate_for_category(app, cat, cur);

    EnableWindow(kc_t3(app, IDC_KEY_CAT_CB), on);
    EnableWindow(kc_t3(app, IDC_KEY_OPT1_CB), on);
    EnableWindow(kc_t3(app, IDC_KEY_OPT2_CB), on);
    EnableWindow(kc_t3(app, IDC_KEY_CAPTURE), on);
    EnableWindow(kc_t3(app, IDC_KEY_GAME_RATE), on);
    EnableWindow(kc_t3(app, IDC_KEY_GAME_CNT), on);
    for (int i = 0; i < 8; ++i) {
        EnableWindow(kc_t3(app, IDC_KEY_MOD_0 + i), on);
    }
    EnableWindow(kc_t3(app, IDC_KEY_APPLY), on);
    EnableWindow(kc_t3(app, IDC_KEY_RESET_ALL), on);
    EnableWindow(kc_t3(app, IDC_KEY_LOAD_MAC), on && cur->fun_type == KC_M7_FUN_MACRO);
    InvalidateRect(kc_t3(app, IDC_KEY_SCHEMATIC), NULL, FALSE);
    app->suppressing_sync = prev;
}

static void kc_draw_callout(const kc_gui_app_t *app,
                            HDC hdc,
                            const RECT *rc,
                            const char *text,
                            bool selected,
                            bool hovered,
                            bool is_macro) {
    const kc_gui_theme_t *th = &app->theme;
    COLORREF bg = selected ? th->accent
                           : (hovered ? th->bg_btn_hover
                                      : (is_macro ? th->bg_card_alt : th->bg_card));
    COLORREF border = selected ? th->accent_hover
                               : (hovered ? th->accent : (is_macro ? th->info : th->border_ctrl));
    int rw = rc->right - rc->left;
    int rh = rc->bottom - rc->top;
    int rad = kc_scale(app, 7);
    kc_aa2x_t aa_c;
    if (rw > 4 && rh > 4 && kc_theme_aa2x_begin(&aa_c, hdc, rw, rh, th->bg_readonly)) {
        int pw = selected ? 4 : 2;
        HBRUSH br = CreateSolidBrush(bg);
        HPEN pen = CreatePen(PS_SOLID, pw, border);
        HGDIOBJ ob = SelectObject(aa_c.dc, br);
        HGDIOBJ op = SelectObject(aa_c.dc, pen);
        RoundRect(aa_c.dc, pw / 2, pw / 2, aa_c.w * 2 - pw / 2, aa_c.h * 2 - pw / 2, rad * 2, rad * 2);
        SelectObject(aa_c.dc, ob);
        SelectObject(aa_c.dc, op);
        DeleteObject(br);
        DeleteObject(pen);
        kc_theme_aa2x_end(&aa_c, hdc, rc->left, rc->top);
    } else {
        HBRUSH br = CreateSolidBrush(bg);
        HPEN pen = CreatePen(PS_SOLID, selected ? 2 : 1, border);
        HGDIOBJ ob = SelectObject(hdc, br);
        HGDIOBJ op = SelectObject(hdc, pen);
        RoundRect(hdc, rc->left, rc->top, rc->right, rc->bottom, rad, rad);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(br);
        DeleteObject(pen);
    }

    RECT trc = *rc;
    if (is_macro && !selected) {
        int d = kc_scale(app, 5);
        int dy = (rc->top + rc->bottom - d) / 2;
        int dx = rc->left + kc_scale(app, 6);
        HBRUSH dbr = CreateSolidBrush(th->info);
        HPEN dpen = CreatePen(PS_SOLID, 1, th->info);
        HGDIOBJ ob = SelectObject(hdc, dbr);
        HGDIOBJ op = SelectObject(hdc, dpen);
        Ellipse(hdc, dx, dy, dx + d, dy + d);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(dbr);
        DeleteObject(dpen);
        trc.left += kc_scale(app, 6);
    }

    wchar_t w[48];
    kc_gui_utf8_to_wide(text, w, 48);
    SetBkMode(hdc, TRANSPARENT);
    HFONT of = (HFONT)SelectObject(hdc, selected ? app->font_bold : app->font_small);
    SetTextColor(hdc, selected ? th->text_on_accent : th->text_primary);
    DrawTextW(hdc, w, -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(hdc, of);
}

bool kc_gui_keys_handle_drawitem(kc_gui_app_t *app, const DRAWITEMSTRUCT *dis) {
    if (!app || !dis || dis->CtlType != ODT_BUTTON || dis->CtlID != IDC_KEY_SCHEMATIC) {
        return false;
    }
    const kc_gui_theme_t *th = &app->theme;
    const RECT *rc = &dis->rcItem;
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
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
    HBRUSH bg_outer = CreateSolidBrush(th->bg_card);
    FillRect(mem, &lrc, bg_outer);
    DeleteObject(bg_outer);

    /* Real official M7 8K photo when decoded via WIC; matte-charcoal silhouette fallback */
    bool has_photo = (app->device_img_px && app->device_img_w > 0 && app->device_img_h > 0);
    int cx = w / 2;
    int top_y = kc_scale(app, 18);
    int bot_y = h - kc_scale(app, 16);
    int sh = bot_y - top_y;
    int hw = kc_scale(app, 52);
    int wing_x = cx - hw - kc_scale(app, 12);

    POINT shell_pts[14] = {
        {cx - (hw * 62) / 100, top_y + (sh * 2) / 100},
        {cx,                   top_y},
        {cx + (hw * 64) / 100, top_y + (sh * 2) / 100},
        {cx + (hw * 86) / 100, top_y + (sh * 18) / 100},
        {cx + hw,              top_y + (sh * 44) / 100},
        {cx + (hw * 94) / 100, top_y + (sh * 74) / 100},
        {cx + (hw * 62) / 100, bot_y - (sh * 5) / 100},
        {cx,                   bot_y},
        {cx - (hw * 62) / 100, bot_y - (sh * 5) / 100},
        {cx - (hw * 92) / 100, top_y + (sh * 76) / 100},
        {wing_x,               top_y + (sh * 56) / 100},
        {wing_x + kc_scale(app, 2), top_y + (sh * 38) / 100},
        {cx - (hw * 86) / 100, top_y + (sh * 22) / 100},
        {cx - (hw * 84) / 100, top_y + (sh * 12) / 100}
    };

    COLORREF shell_fill = th->dark ? RGB(38, 38, 44) : RGB(228, 228, 234);
    COLORREF shell_bd = th->dark ? RGB(78, 78, 88) : RGB(150, 150, 162);
    COLORREF seam_col = th->dark ? RGB(58, 58, 66) : RGB(180, 180, 192);

    int sw_w = kc_scale(app, 12);
    int sw_t = top_y + (sh * 12) / 100;
    int sw_b = top_y + (sh * 35) / 100;
    bool wheel_sel = (app->selected_btn_slot == 2 || app->selected_btn_slot == 6 || app->selected_btn_slot == 7);

    RECT side_pads[3] = {
        {cx - hw - kc_scale(app, 4), top_y + (sh * 41) / 100, cx - hw + kc_scale(app, 4), top_y + (sh * 51) / 100},
        {cx - hw + kc_scale(app, 2), top_y + (sh * 35) / 100, cx - hw + kc_scale(app, 9), top_y + (sh * 49) / 100},
        {cx - hw + kc_scale(app, 2), top_y + (sh * 52) / 100, cx - hw + kc_scale(app, 9), top_y + (sh * 66) / 100}
    };
    int pad_slots[3] = {5, 3, 4};

    RECT img_rc = {0, 0, 0, 0};
    POINT anchors[KC_M7_BUTTON_COUNT];
    if (has_photo) {
        kc_m7_photo_rect_and_anchors(app, &lrc, &img_rc, anchors);
    } else {
        anchors[0] = (POINT){cx - (hw * 42) / 100, top_y + (sh * 22) / 100};
        anchors[1] = (POINT){cx + (hw * 42) / 100, top_y + (sh * 22) / 100};
        anchors[2] = (POINT){cx,                   (sw_t + sw_b) / 2};
        anchors[3] = (POINT){cx - hw + kc_scale(app, 5), top_y + (sh * 42) / 100};
        anchors[4] = (POINT){cx - hw + kc_scale(app, 5), top_y + (sh * 59) / 100};
        anchors[5] = (POINT){cx - hw,              top_y + (sh * 46) / 100};
        anchors[6] = (POINT){cx,                   sw_t + kc_scale(app, 4)};
        anchors[7] = (POINT){cx,                   sw_b - kc_scale(app, 4)};
    }

    size_t bcnt = 0U;
    const kc_m7_button_desc_t *btns = kc_m7_buttons(&bcnt);
    RECT rects[KC_M7_BUTTON_COUNT];
    kc_m7_callout_rects(app, &lrc, rects);

    /* Render smooth 2x anti-aliased studio panel, official photo, leaders, and anchor dots */
    kc_aa2x_t aa;
    if (kc_theme_aa2x_begin(&aa, dis->hDC, w, h, th->bg_card)) {
        int s = 2;
        HBRUSH bg_panel = CreateSolidBrush(th->bg_readonly);
        HPEN p_panel = CreatePen(PS_SOLID, 2, th->border_card);
        HGDIOBJ ob = SelectObject(aa.dc, bg_panel);
        HGDIOBJ op = SelectObject(aa.dc, p_panel);
        RoundRect(aa.dc, 1, 1, w * s - 1, h * s - 1, kc_scale(app, 8) * s, kc_scale(app, 8) * s);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(bg_panel);
        DeleteObject(p_panel);

        if (has_photo) {
            GdiFlush();
            if (th->dark) {
                /* True per-pixel smooth radial studio glow fading to 0% inside panel */
                int buf_w = aa.w * s;
                int buf_h = aa.h * s;
                uint32_t panel_rgb = ((uint32_t)GetRValue(th->bg_readonly) << 16) |
                                     ((uint32_t)GetGValue(th->bg_readonly) << 8) |
                                     (uint32_t)GetBValue(th->bg_readonly);
                float pr0 = (float)GetRValue(th->bg_readonly);
                float pg0 = (float)GetGValue(th->bg_readonly);
                float pb0 = (float)GetBValue(th->bg_readonly);
                float gcx = (float)(img_rc.left + img_rc.right) * 0.5f * (float)s;
                float gcy = (float)(img_rc.top + img_rc.bottom) * 0.5f * (float)s;
                float grx = (float)(img_rc.right - img_rc.left) * 0.85f * (float)s;
                float gry = (float)(img_rc.bottom - img_rc.top) * 0.62f * (float)s;
                if (grx > 1.0f && gry > 1.0f) {
                    int gx0 = (int)floorf(gcx - grx); if (gx0 < 4) gx0 = 4;
                    int gx1 = (int)ceilf(gcx + grx);  if (gx1 > buf_w - 4) gx1 = buf_w - 4;
                    int gy0 = (int)floorf(gcy - gry); if (gy0 < 4) gy0 = 4;
                    int gy1 = (int)ceilf(gcy + gry);  if (gy1 > buf_h - 4) gy1 = buf_h - 4;
                    for (int y = gy0; y < gy1; ++y) {
                        float dy = ((float)y + 0.5f - gcy) / gry;
                        float dy2 = dy * dy;
                        if (dy2 >= 1.0f) continue;
                        uint32_t *drow = aa.px + (size_t)y * (size_t)buf_w;
                        for (int x = gx0; x < gx1; ++x) {
                            if ((drow[x] & 0x00FFFFFFU) != panel_rgb) continue;
                            float dx = ((float)x + 0.5f - gcx) / grx;
                            float r2 = dx * dx + dy2;
                            if (r2 < 1.0f) {
                                float t = 1.0f - sqrtf(r2);
                                float k = t * t * t * 0.13f;
                                uint32_t nr = (uint32_t)(pr0 + (255.0f - pr0) * k + 0.5f);
                                uint32_t ng = (uint32_t)(pg0 + (255.0f - pg0) * k + 0.5f);
                                uint32_t nb = (uint32_t)(pb0 + (255.0f - pb0) * k + 0.5f);
                                if (nr > 255U) nr = 255U;
                                if (ng > 255U) ng = 255U;
                                if (nb > 255U) nb = 255U;
                                drow[x] = (nr << 16) | (ng << 8) | nb;
                            }
                        }
                    }
                }
            }
            kc_theme_blit_rgba(aa.px, aa.w * s, aa.h * s,
                               app->device_img_px, app->device_img_w, app->device_img_h,
                               img_rc.left * s, img_rc.top * s,
                               (img_rc.right - img_rc.left) * s,
                               (img_rc.bottom - img_rc.top) * s);
        } else {
            POINT sh2[14];
            for (int k = 0; k < 14; ++k) {
                sh2[k].x = shell_pts[k].x * s;
                sh2[k].y = shell_pts[k].y * s;
            }
            POINT sh_off[14];
            for (int k = 0; k < 14; ++k) {
                sh_off[k].x = sh2[k].x;
                sh_off[k].y = sh2[k].y + kc_scale(app, 6);
            }
            COLORREF sh_col = kc_theme_blend(RGB(0, 0, 0), th->bg_readonly, th->dark ? 40 : 12);
            HBRUSH sbr = CreateSolidBrush(sh_col);
            HPEN sp_sh = CreatePen(PS_NULL, 0, sh_col);
            ob = SelectObject(aa.dc, sbr);
            op = SelectObject(aa.dc, sp_sh);
            Polygon(aa.dc, sh_off, 14);
            SelectObject(aa.dc, ob);
            SelectObject(aa.dc, op);
            DeleteObject(sbr);
            DeleteObject(sp_sh);

            HBRUSH msh = CreateSolidBrush(shell_fill);
            HPEN mpen = CreatePen(PS_SOLID | PS_JOIN_ROUND, 4, shell_bd);
            ob = SelectObject(aa.dc, msh);
            op = SelectObject(aa.dc, mpen);
            Polygon(aa.dc, sh2, 14);
            SelectObject(aa.dc, ob);
            SelectObject(aa.dc, op);
            DeleteObject(msh);
            DeleteObject(mpen);

            HPEN spen = CreatePen(PS_SOLID, 2, seam_col);
            op = SelectObject(aa.dc, spen);
            MoveToEx(aa.dc, (cx - (hw * 82) / 100) * s, (top_y + (sh * 38) / 100) * s, NULL);
            LineTo(aa.dc, (cx - kc_scale(app, 9)) * s, (top_y + (sh * 38) / 100) * s);
            MoveToEx(aa.dc, (cx + kc_scale(app, 9)) * s, (top_y + (sh * 38) / 100) * s, NULL);
            LineTo(aa.dc, (cx + (hw * 84) / 100) * s, (top_y + (sh * 38) / 100) * s);
            MoveToEx(aa.dc, cx * s, (top_y + (sh * 2) / 100) * s, NULL);
            LineTo(aa.dc, cx * s, (top_y + (sh * 12) / 100) * s);
            MoveToEx(aa.dc, cx * s, (top_y + (sh * 35) / 100) * s, NULL);
            LineTo(aa.dc, cx * s, (top_y + (sh * 43) / 100) * s);
            SelectObject(aa.dc, op);
            DeleteObject(spen);

            HBRUSH wbr = CreateSolidBrush(wheel_sel ? th->accent : (th->dark ? RGB(56, 56, 64) : RGB(154, 154, 166)));
            HPEN wpen = CreatePen(PS_SOLID, 2, wheel_sel ? th->accent_hover : shell_bd);
            ob = SelectObject(aa.dc, wbr);
            op = SelectObject(aa.dc, wpen);
            RoundRect(aa.dc, (cx - sw_w / 2) * s, sw_t * s, (cx + sw_w / 2) * s, sw_b * s,
                      kc_scale(app, 6) * s, kc_scale(app, 6) * s);
            SelectObject(aa.dc, ob);
            SelectObject(aa.dc, op);
            DeleteObject(wbr);
            DeleteObject(wpen);

            for (int k = 0; k < 3; ++k) {
                bool psel = (app->selected_btn_slot == pad_slots[k]);
                HBRUSH pbr = CreateSolidBrush(psel ? th->accent : (th->dark ? RGB(72, 72, 82) : RGB(144, 144, 156)));
                HPEN ppen = CreatePen(PS_SOLID, 1, psel ? th->accent_hover : shell_bd);
                ob = SelectObject(aa.dc, pbr);
                op = SelectObject(aa.dc, ppen);
                RoundRect(aa.dc, side_pads[k].left * s, side_pads[k].top * s,
                          side_pads[k].right * s, side_pads[k].bottom * s, 4, 4);
                SelectObject(aa.dc, ob);
                SelectObject(aa.dc, op);
                DeleteObject(pbr);
                DeleteObject(ppen);
            }
        }

        for (size_t i = 0U; i < bcnt; ++i) {
            bool is_sel = (app->selected_btn_slot == (int)i);
            bool is_hov = (app->hover_btn_slot == (int)i);
            bool on_left = (rects[i].right < cx);
            int px = (on_left ? rects[i].right : rects[i].left) * s;
            int py = ((rects[i].top + rects[i].bottom) / 2) * s;
            int ax = anchors[i].x * s;
            int ay = anchors[i].y * s;
            COLORREF lcol = is_sel ? th->accent
                          : (is_hov ? th->text_primary
                                    : (th->dark ? RGB(104, 104, 114) : th->border_ctrl));

            HPEN lpen = CreatePen(PS_SOLID | PS_ENDCAP_ROUND, is_sel ? 4 : 2, lcol);
            op = SelectObject(aa.dc, lpen);
            MoveToEx(aa.dc, px, py, NULL);
            LineTo(aa.dc, ax, ay);
            SelectObject(aa.dc, op);
            DeleteObject(lpen);

            if (is_sel) {
                int hr = kc_scale(app, 6) * s;
                COLORREF hcol = kc_theme_blend(th->accent, th->dark ? RGB(30, 30, 34) : RGB(244, 244, 246), 42);
                HBRUSH hbr = CreateSolidBrush(hcol);
                HPEN hpen = CreatePen(PS_NULL, 0, hcol);
                ob = SelectObject(aa.dc, hbr);
                op = SelectObject(aa.dc, hpen);
                Ellipse(aa.dc, ax - hr, ay - hr, ax + hr, ay + hr);
                SelectObject(aa.dc, ob);
                SelectObject(aa.dc, op);
                DeleteObject(hbr);
                DeleteObject(hpen);
            }

            int dr = kc_scale(app, 3) * s + (is_sel ? 2 : (is_hov ? 1 : 0));
            COLORREF dfill = is_sel ? th->accent : (is_hov ? RGB(242, 242, 245) : RGB(200, 200, 210));
            COLORREF dring = th->dark ? RGB(20, 20, 24) : RGB(255, 255, 255);
            HBRUSH dbr = CreateSolidBrush(dfill);
            HPEN dpen = CreatePen(PS_SOLID, 2, dring);
            ob = SelectObject(aa.dc, dbr);
            op = SelectObject(aa.dc, dpen);
            Ellipse(aa.dc, ax - dr, ay - dr, ax + dr, ay + dr);
            SelectObject(aa.dc, ob);
            SelectObject(aa.dc, op);
            DeleteObject(dbr);
            DeleteObject(dpen);
        }
        kc_theme_aa2x_end(&aa, mem, 0, 0);
    }

    for (size_t i = 0U; i < bcnt; ++i) {
        bool is_sel = (app->selected_btn_slot == (int)i);
        bool is_hov = (app->hover_btn_slot == (int)i);
        kc_draw_callout(app, mem, &rects[i], btns[i].label,
                        is_sel, is_hov, app->dev.snap.keys[i].fun_type == KC_M7_FUN_MACRO);
    }

    if ((dis->itemState & ODS_FOCUS) != 0U && (dis->itemState & ODS_NOFOCUSRECT) == 0U) {
        RECT frc = {kc_scale(app, 3), kc_scale(app, 3), w - kc_scale(app, 3), h - kc_scale(app, 3)};
        DrawFocusRect(mem, &frc);
    }

    BitBlt(dis->hDC, rc->left, rc->top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, obmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    return true;
}

bool kc_gui_keys_handle_notify(kc_gui_app_t *app, const NMHDR *nm) {
    if (!app || !nm || app->suppressing_sync) {
        return false;
    }
    if (nm->idFrom == IDC_KEY_LIST && nm->code == LVN_ITEMCHANGED) {
        const NMLISTVIEW *lv = (const NMLISTVIEW *)nm;
        if ((lv->uNewState & LVIS_SELECTED) != 0U && lv->iItem >= 0 && lv->iItem < (int)KC_M7_BUTTON_COUNT) {
            app->selected_btn_slot = lv->iItem;
            kc_gui_keys_sync(app);
        }
        return true;
    }
    return false;
}

bool kc_gui_keys_handle_keycapture(kc_gui_app_t *app, UINT vk, LPARAM lparam) {
    if (!app || !app->capturing_key) {
        return false;
    }
    bool ext = (lparam & (1 << 24)) != 0;
    UINT rvk = kc_gui_resolve_vk((WPARAM)vk, lparam);
    uint8_t hid = kc_m7_vk_to_hid((uint32_t)rvk, ext);
    if (hid == 0U) {
        return false;
    }

    app->capturing_key = false;
    SetWindowTextW(kc_t3(app, IDC_KEY_CAPTURE), L"Capture Key...");

    if (hid >= 224U && hid <= 231U) {
        int m = (int)(hid - 224U);
        HWND chk = kc_t3(app, IDC_KEY_MOD_0 + m);
        LRESULT cur_chk = SendMessageW(chk, BM_GETCHECK, 0, 0);
        SendMessageW(chk, BM_SETCHECK, (cur_chk == BST_CHECKED) ? BST_UNCHECKED : BST_CHECKED, 0);
        kc_gui_set_status(app, L"Captured modifier key.");
        return true;
    }

    HWND cb1 = kc_t3(app, IDC_KEY_OPT1_CB);
    int cnt = (int)SendMessageW(cb1, CB_GETCOUNT, 0, 0);
    for (int i = 0; i < cnt; ++i) {
        if ((uint8_t)SendMessageW(cb1, CB_GETITEMDATA, (WPARAM)i, 0) == hid) {
            SendMessageW(cb1, CB_SETCURSEL, (WPARAM)i, 0);
            break;
        }
    }
    kc_gui_set_status(app, L"Captured keyboard key.");
    return true;
}

bool kc_gui_confirm_left_click_change(const kc_gui_app_t *app, uint8_t hw_index, bool keeps_left_click) {
    if (!app || !app->library.left_click_lock || hw_index != 0U || keeps_left_click) {
        return true;
    }
    for (size_t i = 0U; i < KC_M7_BUTTON_COUNT; ++i) {
        const kc_m7_key_binding_t *other = &app->dev.snap.keys[i];
        if (other->button_index == 0U) continue;
        if (other->fun_type == KC_M7_FUN_MOUSE && other->mouse_code == KC_M7_MOUSE_LEFT) {
            return true;
        }
    }
    return MessageBoxW(
        app->hwnd,
        L"Left Click Lock is enabled and no other mouse button is mapped to Left Click.\n\nReassign Primary Left Click anyway?",
        L"Left Click Safety Guard",
        MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
}

bool kc_gui_keys_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl) {
    (void)ctrl;
    if (!app || app->suppressing_sync) {
        return false;
    }

    if (id == IDC_KEY_SCHEMATIC && code == BN_CLICKED) {
        POINT pt;
        GetCursorPos(&pt);
        HWND sch = kc_t3(app, IDC_KEY_SCHEMATIC);
        ScreenToClient(sch, &pt);
        RECT rc;
        GetClientRect(sch, &rc);
        int hit = kc_m7_hit_slot(app, &rc, pt);
        if (hit >= 0) {
            app->selected_btn_slot = hit;
            kc_gui_keys_sync(app);
            return true;
        }
        return true;
    }

    if (id == IDC_KEY_CAT_CB && code == CBN_SELCHANGE) {
        int cat = (int)SendMessageW(kc_t3(app, IDC_KEY_CAT_CB), CB_GETCURSEL, 0, 0);
        app->capturing_key = false;
        SetWindowTextW(kc_t3(app, IDC_KEY_CAPTURE), L"Capture Key...");
        const kc_m7_key_binding_t *cur = NULL;
        if (app->selected_btn_slot >= 0 && app->selected_btn_slot < (int)KC_M7_BUTTON_COUNT) {
            const kc_m7_key_binding_t *b = &app->dev.snap.keys[app->selected_btn_slot];
            if (kc_cat_from_binding(b) == cat) {
                cur = b;
            }
        }
        kc_t3_populate_for_category(app, cat, cur);
        return true;
    }

    if (id == IDC_KEY_CAPTURE && code == BN_CLICKED) {
        app->capturing_key = !app->capturing_key;
        SetWindowTextW(kc_t3(app, IDC_KEY_CAPTURE), app->capturing_key ? L"Press a key..." : L"Capture Key...");
        SetFocus(app->hwnd);
        return true;
    }

    if (id == IDC_KEY_LOAD_MAC && code == BN_CLICKED) {
        size_t bcnt = 0U;
        const kc_m7_button_desc_t *btns = kc_m7_buttons(&bcnt);
        if (app->selected_btn_slot < 0 || app->selected_btn_slot >= (int)bcnt) {
            return true;
        }
        uint8_t hw = btns[app->selected_btn_slot].hw_index;
        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_READ_MACRO;
        job.u8_arg = hw;
        kc_gui_enqueue_job(app, &job, L"Reading macro from mouse button...");
        return true;
    }

    if (id == IDC_KEY_EDIT_MAC && code == BN_CLICKED) {
        kc_gui_switch_tab(app, 3);
        return true;
    }

    if (id == IDC_KEY_RESET_ALL && code == BN_CLICKED) {
        if (MessageBoxW(app->hwnd, L"Restore all 8 buttons in the active profile to factory defaults?",
                        L"Reset All Buttons", MB_YESNO | MB_ICONQUESTION) == IDYES) {
            kc_gui_job_t job;
            memset(&job, 0, sizeof(job));
            job.kind = KC_JOB_RESET;
            job.bool_arg = false;
            job.u8_arg = app->dev.snap.base.profile_current;
            job.snap.base.raw_feat1 = 0x01U; /* key reset bit */
            kc_gui_enqueue_job(app, &job, L"Resetting all buttons in profile...");
        }
        return true;
    }

    if (id == IDC_KEY_APPLY && code == BN_CLICKED) {
        size_t bcnt = 0U;
        const kc_m7_button_desc_t *btns = kc_m7_buttons(&bcnt);
        int slot = app->selected_btn_slot;
        if (slot < 0 || slot >= (int)bcnt) return true;

        int cat = (int)SendMessageW(kc_t3(app, IDC_KEY_CAT_CB), CB_GETCURSEL, 0, 0);
        HWND cb1 = kc_t3(app, IDC_KEY_OPT1_CB);
        HWND cb2 = kc_t3(app, IDC_KEY_OPT2_CB);
        int s1 = (int)SendMessageW(cb1, CB_GETCURSEL, 0, 0);
        int s2 = (int)SendMessageW(cb2, CB_GETCURSEL, 0, 0);
        LRESULT d1 = (s1 >= 0) ? SendMessageW(cb1, CB_GETITEMDATA, (WPARAM)s1, 0) : 0;
        LRESULT d2 = (s2 >= 0) ? SendMessageW(cb2, CB_GETITEMDATA, (WPARAM)s2, 0) : 0;

        if (cat == CAT_MACRO) {
            int mi = (s1 >= 0) ? (int)d1 : -1;
            if (mi < 0 || mi >= (int)app->library.count || app->library.macros[mi].event_count == 0U) {
                MessageBoxW(app->hwnd, L"Select a non-empty saved macro first (create one in the Macros tab).",
                            L"Macro Required", MB_OK | MB_ICONWARNING);
                return true;
            }
            if (!kc_gui_confirm_left_click_change(app, btns[slot].hw_index, false)) {
                return true;
            }
            kc_gui_job_t job;
            memset(&job, 0, sizeof(job));
            if (!kc_m7_prepare_macro_for_tx(&app->library.macros[mi], &job.macro)) {
                MessageBoxW(app->hwnd, L"Fixed interval macros require at least one key or mouse action.",
                            L"Macro Has No Actions", MB_OK | MB_ICONWARNING);
                return true;
            }
            job.kind = KC_JOB_WRITE_MACRO;
            job.u8_arg = btns[slot].hw_index;
            kc_gui_enqueue_job(app, &job, L"Writing macro to mouse button...");
            return true;
        }

        kc_m7_key_binding_t next_b;
        memset(&next_b, 0, sizeof(next_b));
        next_b.button_index = btns[slot].hw_index;

        switch (cat) {
            case CAT_MOUSE:
                next_b.fun_type = KC_M7_FUN_MOUSE;
                next_b.mouse_code = (uint32_t)d1;
                break;
            case CAT_KEYBOARD:
                next_b.fun_type = KC_M7_FUN_KEYBOARD;
                for (int m = 0; m < 8; ++m) {
                    if (SendMessageW(kc_t3(app, IDC_KEY_MOD_0 + m), BM_GETCHECK, 0, 0) == BST_CHECKED) {
                        next_b.modifiers |= (uint8_t)(1U << m);
                    }
                }
                next_b.kb_keys[0] = (uint8_t)d1;
                next_b.kb_keys[1] = (uint8_t)d2;
                if (next_b.modifiers == 0U && next_b.kb_keys[0] == 0U && next_b.kb_keys[1] == 0U) {
                    MessageBoxW(app->hwnd, L"Select a key or at least one modifier for Keyboard binding.",
                                L"Key Required", MB_OK | MB_ICONWARNING);
                    return true;
                }
                break;
            case CAT_MEDIA:
                next_b.fun_type = KC_M7_FUN_MEDIA;
                next_b.media_code = (uint16_t)d1;
                break;
            case CAT_SHORTCUT:
                next_b.fun_type = KC_M7_FUN_SHORTCUT;
                next_b.mouse_code = (uint32_t)d1;
                break;
            case CAT_DPI:
                next_b.fun_type = KC_M7_FUN_DPI;
                next_b.loop_op = (uint8_t)(d1 ? d1 : 1);
                break;
            case CAT_POLLING:
                next_b.fun_type = KC_M7_FUN_POLLING_RATE;
                next_b.loop_op = (uint8_t)(d1 ? d1 : 1);
                break;
            case CAT_PROFILE:
                next_b.fun_type = KC_M7_FUN_PROFILE;
                next_b.target_profile = (uint8_t)d1;
                break;
            case CAT_GAME: {
                next_b.fun_type = KC_M7_FUN_GAME;
                next_b.game_type = ((d1 & 0x300) == 0x200) ? KC_M7_GAME_KEYBOARD : KC_M7_GAME_MOUSE;
                next_b.game_key = (uint8_t)(d1 & 0xFFU);
                wchar_t rbuf[16] = L"", cbuf[16] = L"";
                GetWindowTextW(kc_t3(app, IDC_KEY_GAME_RATE), rbuf, 15);
                GetWindowTextW(kc_t3(app, IDC_KEY_GAME_CNT), cbuf, 15);
                long rv = wcstol(rbuf, NULL, 10);
                long cv = wcstol(cbuf, NULL, 10);
                if (rv < 10) rv = 10;
                if (rv > 1000) rv = 1000;
                if (cv < 0) cv = 0;
                if (cv > 9999) cv = 9999;
                next_b.game_rate_ms = (uint16_t)rv;
                next_b.game_count = (uint16_t)cv;
                break;
            }
            case CAT_DISABLE:
                next_b.fun_type = KC_M7_FUN_DISABLE;
                break;
            case CAT_DEFAULT:
            default:
                next_b.fun_type = KC_M7_FUN_DEFAULT;
                break;
        }

        bool keeps_lc = (next_b.fun_type == KC_M7_FUN_DEFAULT ||
                         (next_b.fun_type == KC_M7_FUN_MOUSE && next_b.mouse_code == KC_M7_MOUSE_LEFT));
        if (!kc_gui_confirm_left_click_change(app, next_b.button_index, keeps_lc)) {
            return true;
        }

        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_SET_KEY;
        job.binding = next_b;
        kc_gui_enqueue_job(app, &job, L"Saving button assignment...");
        return true;
    }

    return false;
}

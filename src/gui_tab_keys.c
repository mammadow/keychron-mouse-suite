#include "gui_key_picker.h"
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

static int option_x, option_w, option_y[2];

static bool shown(HWND h) { return (GetWindowLongPtrW(h, GWL_STYLE) & WS_VISIBLE) != 0; }

/* Lists of keys share their row with a keyboard button. Every other list takes the whole row. */
static void fit_option(const kc_gui_app_t *app, int list, int button, bool pick) {
    int y = option_y[list == IDC_KEY_OPT2_CB], wide = kc_scale(app, 34), gap = kc_scale(app, 6);
    RECT closed;
    MoveWindow(kc_t3(app, list), option_x, y, pick ? option_w - wide - gap : option_w, kc_scale(app, 260), TRUE);
    GetWindowRect(kc_t3(app, list), &closed);
    MoveWindow(kc_t3(app, button), option_x + option_w - wide, y, wide, closed.bottom - closed.top, TRUE);
    ShowWindow(kc_t3(app, button), pick ? SW_SHOW : SW_HIDE);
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
    fit_option(app, IDC_KEY_OPT1_CB, IDC_KEY_PICK1, cat == CAT_KEYBOARD || cat == CAT_GAME);
    fit_option(app, IDC_KEY_OPT2_CB, IDC_KEY_PICK2, cat == CAT_KEYBOARD);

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
            kc_key_name(keys[i].hid_code, w, 48);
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
            kc_key_name(karr[i].hid_code, w, 48);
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

static void kc_m7_callout_short_label(const kc_gui_app_t *app, int slot, char *out, size_t cap) {
    if (!out || cap == 0U) return;
    out[0] = '\0';
    if (!app || slot < 0 || slot >= (int)KC_M7_BUTTON_COUNT) return;
    const kc_m7_key_binding_t *b = &app->dev.snap.keys[slot];
    if (b->fun_type == KC_M7_FUN_MACRO) {
        snprintf(out, cap, "Macro");
        return;
    }
    if (b->fun_type == KC_M7_FUN_DISABLE) {
        snprintf(out, cap, "Disabled");
        return;
    }
    if (b->fun_type == KC_M7_FUN_DEFAULT) {
        static const char *const k_def[KC_M7_BUTTON_COUNT] = {
            "Left Click", "Right Click", "Middle Click", "Forward",
            "Back", "Page Down", "Scroll Up", "Scroll Down"
        };
        snprintf(out, cap, "%s", k_def[slot]);
        return;
    }
    char tmp[96];
    kc_m7_format_binding(b, tmp, sizeof(tmp));
    /* Strip verbose "Default (...)" if format helper ever emits it */
    if (strncmp(tmp, "Default (", 9) == 0) {
        size_t len = strlen(tmp);
        if (len > 10U && tmp[len - 1U] == ')') {
            tmp[len - 1U] = '\0';
            snprintf(out, cap, "%s", tmp + 9);
            return;
        }
    }
    snprintf(out, cap, "%s", tmp);
}

static void kc_m7_compute_layout(const kc_gui_app_t *app,
                                 const RECT *area,
                                 RECT *out_img_rc,
                                 POINT out_anchors[KC_M7_BUTTON_COUNT],
                                 RECT out_rects[KC_M7_BUTTON_COUNT],
                                 RECT *out_scroll_box,
                                 POINT *out_wheel_badge,
                                 int *out_wheel_badge_r) {
    int w = area->right - area->left;
    int h = area->bottom - area->top;
    int pad_x = kc_scale(app, 12);
    int pad_y = kc_scale(app, 14);

    int bw = (w * 20) / 100;
    int min_bw = kc_scale(app, 90);
    int max_bw = kc_scale(app, 118);
    if (bw < min_bw) bw = min_bw;
    if (bw > max_bw) bw = max_bw;
    int bh = kc_scale(app, 30);
    int row_h = kc_scale(app, 31);
    int badge_r = kc_scale(app, 12);

    bool has_photo = (app->device_img_px && app->device_img_w > 0 && app->device_img_h > 0);
    int src_w = has_photo ? app->device_img_w : 226;
    int src_h = has_photo ? app->device_img_h : 400;

    int gap_l = kc_scale(app, 38);
    int gap_r = kc_scale(app, 44);
    int max_img_w = w - 2 * pad_x - bw - gap_l - bw - gap_r;
    if (max_img_w < kc_scale(app, 120)) max_img_w = kc_scale(app, 120);
    int top_reserve = kc_scale(app, 42);
    int max_img_h = h - pad_y * 2 - top_reserve;
    if (max_img_h < kc_scale(app, 200)) max_img_h = kc_scale(app, 200);

    int img_h = max_img_h;
    int img_w = (img_h * src_w) / src_h;
    if (img_w > max_img_w) {
        img_w = max_img_w;
        img_h = (img_w * src_h) / src_w;
    }

    int avail_cx = area->left + pad_x + bw + gap_l + (w - 2 * pad_x - bw - gap_l - bw - gap_r) / 2;
    int ix = avail_cx - img_w / 2;
    int iy = area->top + pad_y + top_reserve + (max_img_h - img_h) / 2;
    if (iy + img_h > area->bottom - pad_y) {
        iy = area->bottom - pad_y - img_h;
    }

    if (out_img_rc) {
        out_img_rc->left = ix;
        out_img_rc->top = iy;
        out_img_rc->right = ix + img_w;
        out_img_rc->bottom = iy + img_h;
    }

    /* Official Keychron M7 8K normalized anchors (strictly 8 physical buttons) */
    static const double k_u[KC_M7_BUTTON_COUNT] = {
        0.555, 0.840, 0.798, 0.409, 0.450, 0.266, 0.798, 0.798
    };
    static const double k_v[KC_M7_BUTTON_COUNT] = {
        0.145, 0.130, 0.222, 0.397, 0.550, 0.250, 0.180, 0.264
    };
    for (int i = 0; i < (int)KC_M7_BUTTON_COUNT; ++i) {
        if (has_photo) {
            out_anchors[i].x = ix + (LONG)(k_u[i] * (double)img_w + 0.5);
            out_anchors[i].y = iy + (LONG)(k_v[i] * (double)img_h + 0.5);
        } else {
            int cx = ix + img_w / 2;
            int sh = img_h;
            int hw = img_w / 2;
            int sw_t = iy + (sh * 12) / 100;
            int sw_b = iy + (sh * 35) / 100;
            static const int k_slot_dummy = 0;
            (void)k_slot_dummy;
            if (i == 0) out_anchors[i] = (POINT){cx - (hw * 42) / 100, iy + (sh * 22) / 100};
            else if (i == 1) out_anchors[i] = (POINT){cx + (hw * 42) / 100, iy + (sh * 22) / 100};
            else if (i == 2) out_anchors[i] = (POINT){cx, (sw_t + sw_b) / 2};
            else if (i == 3) out_anchors[i] = (POINT){cx - hw + kc_scale(app, 5), iy + (sh * 42) / 100};
            else if (i == 4) out_anchors[i] = (POINT){cx - hw + kc_scale(app, 5), iy + (sh * 59) / 100};
            else if (i == 5) out_anchors[i] = (POINT){cx - hw, iy + (sh * 26) / 100};
            else if (i == 6) out_anchors[i] = (POINT){cx, sw_t + kc_scale(app, 4)};
            else out_anchors[i] = (POINT){cx, sw_b - kc_scale(app, 4)};
        }
    }

    /* Left 4 horizontal callouts aligned directly to anchor Y with monotonic anti-overlap clamp */
    static const int k_left_order[4] = {0, 5, 3, 4}; /* Left Click, Thumb/Macro, Forward, Back */
    int l_cy[4];
    int min_step = bh + kc_scale(app, 10);
    for (int k = 0; k < 4; ++k) {
        l_cy[k] = out_anchors[k_left_order[k]].y;
    }
    for (int k = 1; k < 4; ++k) {
        if (l_cy[k] < l_cy[k - 1] + min_step) {
            l_cy[k] = l_cy[k - 1] + min_step;
        }
    }
    int max_bot = area->bottom - pad_y - bh / 2;
    if (l_cy[3] > max_bot) {
        l_cy[3] = max_bot;
        for (int k = 2; k >= 0; --k) {
            if (l_cy[k] > l_cy[k + 1] - min_step) {
                l_cy[k] = l_cy[k + 1] - min_step;
            }
        }
    }
    int min_top = area->top + pad_y + bh / 2;
    if (l_cy[0] < min_top) {
        l_cy[0] = min_top;
        for (int k = 1; k < 4; ++k) {
            if (l_cy[k] < l_cy[k - 1] + min_step) {
                l_cy[k] = l_cy[k - 1] + min_step;
            }
        }
    }

    /* Subtle contour-hugging horizontal stagger matching Keychron Launcher photo */
    int base_lx = ix - gap_l - bw;
    if (base_lx < area->left + pad_x) base_lx = area->left + pad_x;
    const int stag_off[4] = {
        kc_scale(app, 18),  /* Left Click slightly right */
        -kc_scale(app, 10), /* Thumb/Macro slightly left */
        kc_scale(app, 4),   /* Forward */
        kc_scale(app, 14)   /* Back slightly right */
    };
    for (int k = 0; k < 4; ++k) {
        int slot = k_left_order[k];
        int rx_l = base_lx + stag_off[k];
        if (rx_l < area->left + kc_scale(app, 6)) rx_l = area->left + kc_scale(app, 6);
        out_rects[slot] = (RECT){rx_l, l_cy[k] - bh / 2, rx_l + bw, l_cy[k] - bh / 2 + bh};
    }

    /* Right Click (slot 1): positioned cleanly above-right for smooth curved elbow leader */
    int sb_w = bw + kc_scale(app, 10);
    int rc_x = ix + img_w + gap_r - kc_scale(app, 2);
    if (rc_x + sb_w > area->right - pad_x) {
        rc_x = area->right - pad_x - sb_w;
    }
    int rc_y = iy - kc_scale(app, 30);
    if (rc_y < area->top + pad_y) rc_y = area->top + pad_y;
    out_rects[1] = (RECT){rc_x, rc_y, rc_x + bw, rc_y + bh};

    /* Unified 3-row Scroll Wheel Stack (6=Scroll Up, 2=Middle Click, 7=Scroll Down) */
    int sb_h = row_h * 3;
    int sb_x = rc_x;
    int sb_y = out_anchors[2].y - sb_h / 2;
    if (sb_y < out_rects[1].bottom + kc_scale(app, 26)) {
        sb_y = out_rects[1].bottom + kc_scale(app, 26);
    }
    if (sb_y + sb_h > area->bottom - pad_y) {
        sb_y = area->bottom - pad_y - sb_h;
    }
    RECT sbox = {sb_x, sb_y, sb_x + sb_w, sb_y + sb_h};
    if (out_scroll_box) *out_scroll_box = sbox;

    out_rects[6] = (RECT){sbox.left, sbox.top, sbox.right, sbox.top + row_h};
    out_rects[2] = (RECT){sbox.left, sbox.top + row_h, sbox.right, sbox.top + row_h * 2};
    out_rects[7] = (RECT){sbox.left, sbox.top + row_h * 2, sbox.right, sbox.bottom};

    if (out_wheel_badge) {
        out_wheel_badge->x = sbox.left;
        out_wheel_badge->y = sbox.top + sb_h / 2;
    }
    if (out_wheel_badge_r) {
        *out_wheel_badge_r = badge_r;
    }
}

static int kc_m7_hit_slot(const kc_gui_app_t *app, const RECT *area, POINT pt) {
    RECT img_rc, rects[KC_M7_BUTTON_COUNT], sbox;
    POINT anchors[KC_M7_BUTTON_COUNT], wbadge;
    int wbr = 0;
    kc_m7_compute_layout(app, area, &img_rc, anchors, rects, &sbox, &wbadge, &wbr);

    for (int i = 0; i < (int)KC_M7_BUTTON_COUNT; ++i) {
        if (PtInRect(&rects[i], pt)) {
            return i;
        }
    }
    static const int k_dots[6] = {0, 1, 2, 3, 4, 5};
    int r = kc_scale(app, 12);
    int best = -1;
    int best_d2 = r * r;
    for (int k = 0; k < 6; ++k) {
        int slot = k_dots[k];
        int dx = pt.x - anchors[slot].x;
        int dy = pt.y - anchors[slot].y;
        int d2 = dx * dx + dy * dy;
        if (d2 <= best_d2) {
            best_d2 = d2;
            best = slot;
        }
    }
    return best;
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
                int slot;
                if (app->selected_btn_slot < 0) {
                    slot = (delta > 0)
                        ? (kc_gui_left_click_is_locked(app) ? 1 : 0)
                        : ((int)KC_M7_BUTTON_COUNT - 1);
                } else {
                    slot = (app->selected_btn_slot + delta + (int)KC_M7_BUTTON_COUNT) % (int)KC_M7_BUTTON_COUNT;
                    if (slot == 0 && kc_gui_left_click_is_locked(app)) {
                        slot = (slot + delta + (int)KC_M7_BUTTON_COUNT) % (int)KC_M7_BUTTON_COUNT;
                    }
                }
                app->selected_btn_slot = slot;
                kc_gui_keys_sync(app);
                return 0;
            }
            if (app && (wparam == VK_SPACE || wparam == VK_RETURN)) {
                if (app->selected_btn_slot >= 0) {
                    HWND cb = kc_t3(app, IDC_KEY_CAT_CB);
                    if (cb && IsWindowVisible(cb)) {
                        SetFocus(cb);
                    }
                } else {
                    app->selected_btn_slot = kc_gui_left_click_is_locked(app) ? 1 : 0;
                    kc_gui_keys_sync(app);
                }
                return 0;
            }
            break;
        case WM_KEYUP:
            if (wparam == VK_SPACE) {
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
    ShowWindow(lv, SW_HIDE);

    kc_mk3(p2, hi, app->font_section, L"STATIC", L"No button selected", 0, 0, IDC_KEY_CURRENT);
    kc_mk3(p2, hi, app->font_small, L"STATIC", L"Choose a button above or on the mouse to see its current assignment and edit it.",
           SS_NOPREFIX, 0, IDC_KEY_LOCK_HINT);
    kc_mk3(p2, hi, fui, L"STATIC", L"Category:", 0, 0, 952);
    HWND cb_cat = kc_mk3(p2, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_VSCROLL | WS_TABSTOP, 0, IDC_KEY_CAT_CB);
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
    HWND cb1 = kc_mk3(p2, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_VSCROLL | WS_TABSTOP, 0, IDC_KEY_OPT1_CB);
    kc_theme_attach_combo(cb1, app);
    kc_pick_key_button(app, p2, IDC_KEY_PICK1);
    kc_mk3(p2, hi, fui, L"STATIC", L"Key 2:", 0, 0, IDC_KEY_LBL2);
    HWND cb2 = kc_mk3(p2, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_VSCROLL | WS_TABSTOP, 0, IDC_KEY_OPT2_CB);
    kc_theme_attach_combo(cb2, app);
    kc_pick_key_button(app, p2, IDC_KEY_PICK2);
    kc_mk3(p2, hi, fui, L"STATIC", L"Repeats:", 0, 0, IDC_KEY_LBL3);
    HWND er = kc_mk3(p2, hi, fui, L"EDIT", L"50", ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_KEY_GAME_RATE);
    HWND ec = kc_mk3(p2, hi, fui, L"EDIT", L"3", ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_KEY_GAME_CNT);
    kc_theme_attach_edit(er, app);
    kc_theme_attach_edit(ec, app);

    kc_theme_attach_button(kc_mk3(p2, hi, fui, L"BUTTON", L"Capture Key...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_KEY_CAPTURE),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk3(p2, hi, fui, L"BUTTON", L"Import from Mouse", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_KEY_LOAD_MAC),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk3(p2, hi, fui, L"BUTTON", L"Open Macros...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_KEY_EDIT_MAC),
                           app, KC_BTN_SECONDARY);

    kc_theme_attach_toggle(kc_mk3(p2, hi, fui, L"BUTTON", L"Allow left-click remapping",
                                  BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_KEY_UNLOCK_LEFT),
                           app);
    kc_theme_attach_button(kc_mk3(p2, hi, fb, L"BUTTON", L"Apply to Button", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_KEY_APPLY),
                           app, KC_BTN_PRIMARY);
    kc_theme_attach_button(kc_mk3(p2, hi, fui, L"BUTTON", L"Reset all buttons", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_KEY_RESET_ALL),
                           app, KC_BTN_DANGER);

    return true;
}

void kc_gui_keys_layout(kc_gui_app_t *app, const RECT *rc) {
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    int m = kc_scale(app, 18);
    int my = kc_sections_layout(app, 2, w);
    int cgap = kc_scale(app, 14);
    int inner_w = w - 2 * m;
    int left_w = (inner_w * 56) / 100;
    int min_lw = kc_scale(app, 420);
    int max_lw = kc_scale(app, 620);
    int min_rw = kc_scale(app, 336);
    if (left_w < min_lw) left_w = min_lw;
    if (left_w > max_lw) left_w = max_lw;
    int right_w = inner_w - left_w - cgap;
    if (right_w < min_rw) {
        right_w = min_rw;
        left_w = inner_w - right_w - cgap;
        if (left_w < kc_scale(app, 380)) left_w = kc_scale(app, 380);
    }
    int right_x = m + left_w + cgap;

    int box_h = h - my - kc_scale(app, 14);
    int min_bh = kc_scale(app, 380);
    if (box_h < min_bh) box_h = min_bh;

    app->page_card_count[2] = 2;
    app->page_cards[2][0].rc = (RECT){m, my, m + left_w, my + box_h};
    wcsncpy(app->page_cards[2][0].title, L"Keychron M7 8K", 95);
    wcsncpy(app->page_cards[2][0].subtitle, L"Select above or on the mouse", 63);
    app->page_cards[2][1].rc = (RECT){right_x, my, right_x + right_w, my + box_h};
    wcsncpy(app->page_cards[2][1].title, L"Button Assignment", 95);
    app->page_cards[2][1].subtitle[0] = L'\0';

    int lx = m + kc_scale(app, 12);
    int lw = left_w - kc_scale(app, 24);
    int sch_y = my + kc_scale(app, 44);
    int sch_h = box_h - kc_scale(app, 54);
    if (sch_h < kc_scale(app, 280)) sch_h = kc_scale(app, 280);
    MoveWindow(kc_t3(app, IDC_KEY_SCHEMATIC), lx, sch_y, lw, sch_h, TRUE);
    ShowWindow(kc_t3(app, IDC_KEY_LIST), SW_HIDE);

    int rx = right_x + kc_scale(app, 18);
    int rw = right_w - kc_scale(app, 36);
    int ry = my + kc_scale(app, 52);

    MoveWindow(kc_t3(app, IDC_KEY_CURRENT), rx, ry, rw, kc_scale(app, 24), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_LOCK_HINT), rx, my + kc_scale(app, 82), rw, kc_scale(app, 42), TRUE);
    ry = my + kc_scale(app, 86);
    MoveWindow(kc_t3(app, 952), rx, ry + kc_scale(app, 4), kc_scale(app, 82), kc_scale(app, 20), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_CAT_CB), rx + kc_scale(app, 88), ry, rw - kc_scale(app, 88), kc_scale(app, 260), TRUE);

    ry += kc_scale(app, 38);
    int mw = rw / 4;
    for (int i = 0; i < 4; ++i) {
        MoveWindow(kc_t3(app, IDC_KEY_MOD_0 + i), rx + i * mw, ry, mw - kc_scale(app, 4), kc_scale(app, 24), TRUE);
        MoveWindow(kc_t3(app, IDC_KEY_MOD_0 + 4 + i), rx + i * mw, ry + kc_scale(app, 26),
                   mw - kc_scale(app, 4), kc_scale(app, 24), TRUE);
    }

    ry += kc_scale(app, 60);
    int lbl_w = kc_scale(app, 114);
    int opt_x = rx + lbl_w + kc_scale(app, 6);
    int opt_w = rw - lbl_w - kc_scale(app, 6);
    if (opt_w < kc_scale(app, 100)) opt_w = kc_scale(app, 100);
    MoveWindow(kc_t3(app, IDC_KEY_LBL1), rx, ry + kc_scale(app, 4), lbl_w, kc_scale(app, 20), TRUE);
    option_x = opt_x;
    option_w = opt_w;
    option_y[0] = ry;
    option_y[1] = ry + kc_scale(app, 38);
    fit_option(app, IDC_KEY_OPT1_CB, IDC_KEY_PICK1, shown(kc_t3(app, IDC_KEY_PICK1)));
    fit_option(app, IDC_KEY_OPT2_CB, IDC_KEY_PICK2, shown(kc_t3(app, IDC_KEY_PICK2)));
    int mgap = kc_scale(app, 10);
    int mac_b1 = (rw - mgap) / 2;
    int mac_b2 = rw - mgap - mac_b1;
    if (mac_b1 > kc_scale(app, 176)) mac_b1 = kc_scale(app, 176);
    if (mac_b2 > kc_scale(app, 176)) mac_b2 = kc_scale(app, 176);
    MoveWindow(kc_t3(app, IDC_KEY_LOAD_MAC), rx, ry + kc_scale(app, 40), mac_b1, kc_scale(app, 30), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_EDIT_MAC), rx + mac_b1 + mgap, ry + kc_scale(app, 40), mac_b2, kc_scale(app, 30), TRUE);

    ry += kc_scale(app, 38);
    MoveWindow(kc_t3(app, IDC_KEY_LBL2), rx, ry + kc_scale(app, 4), lbl_w, kc_scale(app, 20), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_GAME_RATE), opt_x, ry + kc_scale(app, 1), kc_scale(app, 96), kc_scale(app, 26), TRUE);

    ry += kc_scale(app, 38);
    MoveWindow(kc_t3(app, IDC_KEY_LBL3), rx, ry + kc_scale(app, 4), lbl_w, kc_scale(app, 20), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_GAME_CNT), opt_x, ry + kc_scale(app, 1), kc_scale(app, 96), kc_scale(app, 26), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_CAPTURE), opt_x, ry, kc_scale(app, 136), kc_scale(app, 28), TRUE);

    int ay = my + box_h - kc_scale(app, 46);
    MoveWindow(kc_t3(app, IDC_KEY_UNLOCK_LEFT), rx, ay - kc_scale(app, 36), rw, kc_scale(app, 24), TRUE);
    int kgap = kc_scale(app, 10);
    int kapp_w = kc_scale(app, 148);
    int krst_w = kc_scale(app, 148);
    if (kapp_w + kgap + krst_w > rw) {
        kapp_w = (rw - kgap) / 2;
        krst_w = rw - kgap - kapp_w;
    }
    MoveWindow(kc_t3(app, IDC_KEY_APPLY), rx, ay, kapp_w, kc_scale(app, 30), TRUE);
    MoveWindow(kc_t3(app, IDC_KEY_RESET_ALL), rx + kapp_w + kgap, ay, krst_w, kc_scale(app, 30), TRUE);
}

void kc_gui_keys_sync(kc_gui_app_t *app) {
    if (app->capturing_key) {
        app->capturing_key = false;
        SetWindowTextW(kc_t3(app, IDC_KEY_CAPTURE), L"Capture Key...");
    }
    bool on = app->dev.online;
    bool lc_locked = kc_gui_left_click_is_locked(app);
    size_t bcnt = 0U;
    const kc_m7_button_desc_t *btns = kc_m7_buttons(&bcnt);

    bool prev = app->suppressing_sync;
    app->suppressing_sync = true;
    if (app->selected_btn_slot >= (int)bcnt) {
        app->selected_btn_slot = -1;
    } else if (app->selected_btn_slot == 0 && lc_locked) {
        app->selected_btn_slot = -1;
    }

    kc_sections_keys_sync(app);
    SendMessageW(kc_t3(app, IDC_KEY_UNLOCK_LEFT), BM_SETCHECK,
                 app->library.left_click_lock ? BST_UNCHECKED : BST_CHECKED, 0);

    if (app->selected_btn_slot < 0) {
        SetWindowTextW(kc_t3(app, IDC_KEY_CURRENT), L"No button selected");
        ShowWindow(kc_t3(app, IDC_KEY_LOCK_HINT), SW_SHOW);
        ShowWindow(kc_t3(app, 952), SW_HIDE);
        ShowWindow(kc_t3(app, IDC_KEY_CAT_CB), SW_HIDE);
        for (int i = 0; i < 8; ++i) ShowWindow(kc_t3(app, IDC_KEY_MOD_0 + i), SW_HIDE);
        ShowWindow(kc_t3(app, IDC_KEY_LBL1), SW_HIDE);
        ShowWindow(kc_t3(app, IDC_KEY_LBL2), SW_HIDE);
        ShowWindow(kc_t3(app, IDC_KEY_LBL3), SW_HIDE);
        ShowWindow(kc_t3(app, IDC_KEY_OPT1_CB), SW_HIDE);
        ShowWindow(kc_t3(app, IDC_KEY_OPT2_CB), SW_HIDE);
        ShowWindow(kc_t3(app, IDC_KEY_PICK1), SW_HIDE);
        ShowWindow(kc_t3(app, IDC_KEY_PICK2), SW_HIDE);
        ShowWindow(kc_t3(app, IDC_KEY_CAPTURE), SW_HIDE);
        ShowWindow(kc_t3(app, IDC_KEY_GAME_RATE), SW_HIDE);
        ShowWindow(kc_t3(app, IDC_KEY_GAME_CNT), SW_HIDE);
        ShowWindow(kc_t3(app, IDC_KEY_LOAD_MAC), SW_HIDE);
        ShowWindow(kc_t3(app, IDC_KEY_EDIT_MAC), SW_HIDE);
        EnableWindow(kc_t3(app, IDC_KEY_APPLY), FALSE);
        EnableWindow(kc_t3(app, IDC_KEY_RESET_ALL), on);
        InvalidateRect(kc_t3(app, IDC_KEY_SCHEMATIC), NULL, FALSE);
        app->suppressing_sync = prev;
        return;
    }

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
    _snwprintf(wtitle, 160, L"%ls  \x00B7  %ls", wlabel, wcur);
    wtitle[159] = L'\0';
    SetWindowTextW(kc_t3(app, IDC_KEY_CURRENT), wtitle);
    ShowWindow(kc_t3(app, IDC_KEY_LOCK_HINT), SW_HIDE);
    ShowWindow(kc_t3(app, 952), SW_SHOW);
    ShowWindow(kc_t3(app, IDC_KEY_CAT_CB), SW_SHOW);

    int cat = kc_cat_from_binding(cur);
    SendMessageW(kc_t3(app, IDC_KEY_CAT_CB), CB_SETCURSEL, (WPARAM)cat, 0);
    kc_t3_populate_for_category(app, cat, cur);

    EnableWindow(kc_t3(app, IDC_KEY_CAT_CB), on);
    EnableWindow(kc_t3(app, IDC_KEY_OPT1_CB), on);
    EnableWindow(kc_t3(app, IDC_KEY_OPT2_CB), on);
    EnableWindow(kc_t3(app, IDC_KEY_PICK1), on);
    EnableWindow(kc_t3(app, IDC_KEY_PICK2), on);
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

static HPEN kc_make_round_pen(int width, COLORREF col) {
    LOGBRUSH lb;
    lb.lbStyle = BS_SOLID;
    lb.lbColor = col;
    lb.lbHatch = 0;
    HPEN p = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND,
                          (DWORD)width, &lb, 0, NULL);
    if (!p) {
        p = CreatePen(PS_SOLID, width, col);
    }
    return p;
}

static void kc_draw_wheel_badge(HDC aa_dc,
                                int bx, int by, int br,
                                COLORREF fill_col,
                                COLORREF bd_col,
                                int sel_slot,
                                int hov_slot,
                                bool dark,
                                int stroke_w) {
    HBRUSH br_bg = CreateSolidBrush(fill_col);
    HPEN p_bd = CreatePen(PS_SOLID, stroke_w, bd_col);
    HGDIOBJ ob = SelectObject(aa_dc, br_bg);
    HGDIOBJ op = SelectObject(aa_dc, p_bd);
    Ellipse(aa_dc, bx - br, by - br, bx + br + 1, by + br + 1);
    SelectObject(aa_dc, ob);
    SelectObject(aa_dc, op);
    DeleteObject(br_bg);
    DeleteObject(p_bd);

    COLORREF col_hi  = dark ? RGB(255, 255, 255) : RGB(20, 26, 38);
    COLORREF col_hov = dark ? RGB(194, 200, 214) : RGB(92, 100, 118);
    COLORREF col_dim = dark ? RGB(112, 118, 132) : RGB(172, 178, 192);

    bool up_sel  = (sel_slot == 6);
    bool mid_sel = (sel_slot == 2);
    bool dn_sel  = (sel_slot == 7);

    COLORREF col_up  = up_sel  ? col_hi : ((hov_slot == 6) ? col_hov : col_dim);
    COLORREF col_mid = mid_sel ? col_hi : ((hov_slot == 2) ? col_hov : col_dim);
    COLORREF col_dn  = dn_sel  ? col_hi : ((hov_slot == 7) ? col_hov : col_dim);

    int ww = (br * 22) / 100;  if (ww < 4) ww = 4;
    int wh = (br * 32) / 100;  if (wh < 6) wh = 6;
    int cw = (br * 24) / 100;  if (cw < 4) cw = 4;
    int ch = (br * 18) / 100;  if (ch < 3) ch = 3;
    int gap = (br * 16) / 100; if (gap < 3) gap = 3;
    int notch = (wh * 42) / 100; if (notch < 2) notch = 2;

    /* Middle scroll wheel pill + center tread notch (slot 2) */
    HPEN p_mid = kc_make_round_pen(mid_sel ? 3 : 2, col_mid);
    HBRUSH mid_br = mid_sel
        ? CreateSolidBrush(kc_theme_blend(col_mid, fill_col, dark ? 30 : 18))
        : NULL;
    op = SelectObject(aa_dc, p_mid);
    ob = SelectObject(aa_dc, mid_br ? (HGDIOBJ)mid_br : GetStockObject(NULL_BRUSH));
    RoundRect(aa_dc, bx - ww, by - wh, bx + ww + 1, by + wh + 1, ww * 2, ww * 2);
    MoveToEx(aa_dc, bx, by - notch, NULL);
    LineTo(aa_dc, bx, by + notch + 1);
    SelectObject(aa_dc, ob);
    SelectObject(aa_dc, op);
    if (mid_br) DeleteObject(mid_br);
    DeleteObject(p_mid);

    /* Up arrow chevron (slot 6) */
    HPEN p_up = kc_make_round_pen(up_sel ? 3 : 2, col_up);
    op = SelectObject(aa_dc, p_up);
    int ay_u = by - wh - gap - ch;
    POINT up[3] = {{bx - cw, ay_u + ch}, {bx, ay_u}, {bx + cw, ay_u + ch}};
    Polyline(aa_dc, up, 3);
    SelectObject(aa_dc, op);
    DeleteObject(p_up);

    /* Down arrow chevron (slot 7) */
    HPEN p_dn = kc_make_round_pen(dn_sel ? 3 : 2, col_dn);
    op = SelectObject(aa_dc, p_dn);
    int ay_d = by + wh + gap + ch;
    POINT dn[3] = {{bx - cw, ay_d - ch}, {bx, ay_d}, {bx + cw, ay_d - ch}};
    Polyline(aa_dc, dn, 3);
    SelectObject(aa_dc, op);
    DeleteObject(p_dn);
}

static void kc_draw_calm_text(HDC hdc, const RECT *rc, const char *text, HFONT font, COLORREF col) {
    wchar_t w[48];
    kc_gui_utf8_to_wide(text, w, 48);
    RECT trc = *rc;
    SetBkMode(hdc, TRANSPARENT);
    HFONT of = (HFONT)SelectObject(hdc, font);
    SetTextColor(hdc, col);
    DrawTextW(hdc, w, -1, &trc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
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
    FillRect(mem, &lrc, th->br_card);

    bool has_photo = (app->device_img_px && app->device_img_w > 0 && app->device_img_h > 0);
    RECT img_rc, rects[KC_M7_BUTTON_COUNT], sbox;
    POINT anchors[KC_M7_BUTTON_COUNT], wbadge;
    int wbadge_r = 0;
    kc_m7_compute_layout(app, &lrc, &img_rc, anchors, rects, &sbox, &wbadge, &wbadge_r);

    COLORREF surface_col = th->bg_card;
    COLORREF callout_bg = th->dark ? RGB(31, 34, 41) : RGB(247, 248, 251);
    COLORREF callout_bg_hov = th->dark ? RGB(44, 48, 58) : RGB(238, 241, 248);
    COLORREF callout_bg_sel = th->dark ? RGB(82, 86, 98) : RGB(228, 233, 244);
    COLORREF callout_bd = th->dark ? RGB(74, 79, 92) : RGB(206, 212, 224);
    COLORREF callout_bd_hov = th->dark ? RGB(130, 136, 152) : RGB(150, 160, 180);
    COLORREF callout_bd_sel = th->dark ? RGB(230, 234, 242) : RGB(42, 50, 68);
    if (th->high_contrast) {
        callout_bg = callout_bg_hov = callout_bg_sel = th->bg_card;
        callout_bd = callout_bd_hov = th->border_card;
        callout_bd_sel = th->accent;
    }
    COLORREF line_idle = th->dark ? RGB(104, 108, 120) : RGB(180, 186, 198);
    COLORREF line_hi = th->dark ? RGB(236, 240, 246) : RGB(42, 50, 68);
    COLORREF dot_idle = th->dark ? RGB(210, 214, 224) : RGB(240, 244, 250);
    COLORREF dot_ring = th->dark ? RGB(24, 26, 32) : RGB(62, 70, 86);

    bool lc_locked = kc_gui_left_click_is_locked(app);
    bool wheel_sel = (app->selected_btn_slot == 2 || app->selected_btn_slot == 6 || app->selected_btn_slot == 7);
    bool wheel_hov = (app->hover_btn_slot == 2 || app->hover_btn_slot == 6 || app->hover_btn_slot == 7);

    kc_aa2x_t aa;
    if (kc_theme_aa2x_begin(&aa, dis->hDC, w, h, surface_col)) {
        int s = 2;

        if (has_photo) {
            GdiFlush();
            if (th->dark) {
                /* Subtle radial studio backlight fading smoothly into bg_card */
                float pr0 = (float)GetRValue(surface_col);
                float pg0 = (float)GetGValue(surface_col);
                float pb0 = (float)GetBValue(surface_col);
                float gcx = (float)(img_rc.left + img_rc.right) * 0.5f * (float)s;
                float gcy = (float)(img_rc.top + img_rc.bottom) * 0.5f * (float)s;
                float grx = (float)(img_rc.right - img_rc.left) * 0.90f * (float)s;
                float gry = (float)(img_rc.bottom - img_rc.top) * 0.65f * (float)s;
                if (grx > 1.0f && gry > 1.0f) {
                    int buf_w = aa.w * s;
                    int buf_h = aa.h * s;
                    int gx0 = (int)floorf(gcx - grx); if (gx0 < 0) gx0 = 0;
                    int gx1 = (int)ceilf(gcx + grx);  if (gx1 > buf_w) gx1 = buf_w;
                    int gy0 = (int)floorf(gcy - gry); if (gy0 < 0) gy0 = 0;
                    int gy1 = (int)ceilf(gcy + gry);  if (gy1 > buf_h) gy1 = buf_h;
                    for (int y = gy0; y < gy1; ++y) {
                        float dy = ((float)y + 0.5f - gcy) / gry;
                        float dy2 = dy * dy;
                        if (dy2 >= 1.0f) continue;
                        uint32_t *drow = aa.px + (size_t)y * (size_t)buf_w;
                        for (int x = gx0; x < gx1; ++x) {
                            float dx = ((float)x + 0.5f - gcx) / grx;
                            float r2 = dx * dx + dy2;
                            if (r2 < 1.0f) {
                                float t = 1.0f - sqrtf(r2);
                                float k = t * t * t * 0.11f;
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
            int cx = (img_rc.left + img_rc.right) / 2;
            int top_y = img_rc.top;
            int bot_y = img_rc.bottom;
            int sh = bot_y - top_y;
            int hw = (img_rc.right - img_rc.left) / 2;
            HBRUSH msh = CreateSolidBrush(th->dark ? RGB(42, 46, 54) : RGB(222, 226, 236));
            HPEN mpen = CreatePen(PS_SOLID, 3, th->dark ? RGB(82, 88, 102) : RGB(148, 156, 174));
            HGDIOBJ ob = SelectObject(aa.dc, msh);
            HGDIOBJ op = SelectObject(aa.dc, mpen);
            RoundRect(aa.dc, (cx - hw) * s, top_y * s, (cx + hw) * s, bot_y * s, hw * s, sh * s / 2);
            SelectObject(aa.dc, ob);
            SelectObject(aa.dc, op);
            DeleteObject(msh);
            DeleteObject(mpen);
        }

        /* 1. Left 4 horizontal leader lines (zero crossing!) */
        static const int k_left_slots[4] = {0, 5, 3, 4};
        for (int k = 0; k < 4; ++k) {
            int slot = k_left_slots[k];
            bool is_sel = (app->selected_btn_slot == slot);
            bool is_hov = (app->hover_btn_slot == slot) && !(slot == 0 && lc_locked);
            int py = ((rects[slot].top + rects[slot].bottom) / 2) * s;
            int px = rects[slot].right * s;
            int ax = anchors[slot].x * s;
            int ay = anchors[slot].y * s;
            COLORREF lcol = is_sel ? line_hi : (is_hov ? callout_bd_hov : line_idle);
            HPEN lpen = CreatePen(PS_SOLID | PS_ENDCAP_ROUND, is_sel ? 3 : 2, lcol);
            HGDIOBJ op = SelectObject(aa.dc, lpen);
            if (abs(py - ay) <= kc_scale(app, 6) * s) {
                MoveToEx(aa.dc, px, ay, NULL);
                LineTo(aa.dc, ax, ay);
            } else {
                int elbow_x = px + (ax - px) / 2;
                POINT bz[4] = {{px, py}, {elbow_x, py}, {elbow_x, ay}, {ax, ay}};
                PolyBezier(aa.dc, bz, 4);
            }
            SelectObject(aa.dc, op);
            DeleteObject(lpen);
        }

        /* 2. Right Click (slot 1): smooth curved PolyBezier elbow up-right */
        {
            bool is_sel = (app->selected_btn_slot == 1);
            bool is_hov = (app->hover_btn_slot == 1);
            int px = rects[1].left * s;
            int py = ((rects[1].top + rects[1].bottom) / 2) * s;
            int ax = anchors[1].x * s;
            int ay = anchors[1].y * s;
            COLORREF lcol = is_sel ? line_hi : (is_hov ? callout_bd_hov : line_idle);
            HPEN lpen = CreatePen(PS_SOLID | PS_ENDCAP_ROUND, is_sel ? 3 : 2, lcol);
            HGDIOBJ op = SelectObject(aa.dc, lpen);
            int dx = px - ax;
            POINT bz[4] = {
                {ax, ay},
                {ax + dx / 4, py},
                {ax + (dx * 55) / 100, py},
                {px, py}
            };
            PolyBezier(aa.dc, bz, 4);
            SelectObject(aa.dc, op);
            DeleteObject(lpen);
        }

        /* 3. Leader line to the scroll wheel badge (straight when aligned, smooth curve if clamped) */
        {
            int ax = anchors[2].x * s;
            int ay = anchors[2].y * s;
            int wy = wbadge.y * s;
            int bx = (wbadge.x - wbadge_r) * s;
            int dy_w = ay - wy;
            if (dy_w < 0) dy_w = -dy_w;
            COLORREF lcol = wheel_sel ? line_hi : (wheel_hov ? callout_bd_hov : line_idle);
            HPEN lpen = CreatePen(PS_SOLID | PS_ENDCAP_ROUND, wheel_sel ? 3 : 2, lcol);
            HGDIOBJ op = SelectObject(aa.dc, lpen);
            if (dy_w <= kc_scale(app, 2) * s) {
                MoveToEx(aa.dc, ax, wy, NULL);
                LineTo(aa.dc, bx, wy);
            } else {
                int dx = bx - ax;
                POINT bz[4] = {
                    {ax, ay},
                    {ax + dx / 3, ay},
                    {ax + (dx * 2) / 3, wy},
                    {bx, wy}
                };
                PolyBezier(aa.dc, bz, 4);
            }
            SelectObject(aa.dc, op);
            DeleteObject(lpen);
        }

        /* Anchor dots on the 6 distinct hardware spots */
        static const int k_dot_slots[6] = {0, 1, 2, 3, 4, 5};
        for (int k = 0; k < 6; ++k) {
            int slot = k_dot_slots[k];
            bool is_sel = (slot == 2) ? wheel_sel : (app->selected_btn_slot == slot);
            bool is_hov = (slot == 2) ? wheel_hov : ((app->hover_btn_slot == slot) && !(slot == 0 && lc_locked));
            int ax = anchors[slot].x * s;
            int ay = anchors[slot].y * s;
            int dr = kc_scale(app, 3) * s + (is_sel ? 2 : (is_hov ? 1 : 0));
            COLORREF df = is_sel ? line_hi : (is_hov ? callout_bd_hov : dot_idle);
            HBRUSH dbr = CreateSolidBrush(df);
            HPEN dpen = CreatePen(PS_SOLID, 2, dot_ring);
            HGDIOBJ ob = SelectObject(aa.dc, dbr);
            HGDIOBJ op = SelectObject(aa.dc, dpen);
            Ellipse(aa.dc, ax - dr, ay - dr, ax + dr, ay + dr);
            SelectObject(aa.dc, ob);
            SelectObject(aa.dc, op);
            DeleteObject(dbr);
            DeleteObject(dpen);
        }

        /* Left 4 + Right Click standalone rounded callout pills */
        int rad = kc_scale(app, 7) * s;
        static const int k_solo[5] = {0, 5, 3, 4, 1};
        for (int k = 0; k < 5; ++k) {
            int slot = k_solo[k];
            bool is_sel = (app->selected_btn_slot == slot);
            bool is_hov = (app->hover_btn_slot == slot) && !(slot == 0 && lc_locked);
            COLORREF bg = is_sel ? callout_bg_sel : (is_hov ? callout_bg_hov : callout_bg);
            COLORREF bd = is_sel ? callout_bd_sel : (is_hov ? callout_bd_hov : callout_bd);
            HBRUSH cbr = CreateSolidBrush(bg);
            HPEN cpen = CreatePen(PS_SOLID, is_sel ? 3 : 2, bd);
            HGDIOBJ ob = SelectObject(aa.dc, cbr);
            HGDIOBJ op = SelectObject(aa.dc, cpen);
            RoundRect(aa.dc, rects[slot].left * s, rects[slot].top * s,
                      rects[slot].right * s, rects[slot].bottom * s, rad, rad);
            SelectObject(aa.dc, ob);
            SelectObject(aa.dc, op);
            DeleteObject(cbr);
            DeleteObject(cpen);
        }

        /* Unified 3-row Scroll Wheel Stack */
        {
            int sx0 = sbox.left * s;
            int sy0 = sbox.top * s;
            int sx1 = sbox.right * s;
            int sy1 = sbox.bottom * s;
            int y_div1 = rects[6].bottom * s;
            int y_div2 = rects[2].bottom * s;
            int sr = kc_scale(app, 8) * s;
            static const int k_scr_slots[3] = {6, 2, 7};

            /* Pass A: Base rounded stack background fill */
            HBRUSH sbr = CreateSolidBrush(callout_bg);
            HPEN npen = CreatePen(PS_NULL, 0, callout_bg);
            HGDIOBJ ob = SelectObject(aa.dc, sbr);
            HGDIOBJ op = SelectObject(aa.dc, npen);
            RoundRect(aa.dc, sx0, sy0, sx1, sy1, sr, sr);
            SelectObject(aa.dc, ob);
            SelectObject(aa.dc, op);
            DeleteObject(sbr);
            DeleteObject(npen);

            /* Pass B: Clipped per-row fill (strictly rounded(sbox) intersect row_rect) */
            for (int r = 0; r < 3; ++r) {
                int slot = k_scr_slots[r];
                bool is_sel = (app->selected_btn_slot == slot);
                bool is_hov = (app->hover_btn_slot == slot);
                if (!is_sel && !is_hov) continue;
                int ry0 = rects[slot].top * s;
                int ry1 = rects[slot].bottom * s;
                HRGN r_outer = CreateRoundRectRgn(sx0, sy0, sx1 + 1, sy1 + 1, sr, sr);
                HRGN r_row = CreateRectRgn(sx0, ry0, sx1 + 1, ry1 + 1);
                if (r_outer && r_row) {
                    CombineRgn(r_outer, r_outer, r_row, RGN_AND);
                    SelectClipRgn(aa.dc, r_outer);
                }
                HBRUSH rbr = CreateSolidBrush(is_sel ? callout_bg_sel : callout_bg_hov);
                RECT fr = {sx0, ry0, sx1, ry1};
                FillRect(aa.dc, &fr, rbr);
                DeleteObject(rbr);
                if (r_outer || r_row) {
                    SelectClipRgn(aa.dc, NULL);
                }
                if (r_outer) DeleteObject(r_outer);
                if (r_row) DeleteObject(r_row);
            }

            /* Pass C: Idle outer stack border and horizontal dividers */
            HPEN ipen_bd = CreatePen(PS_SOLID, 2, callout_bd);
            op = SelectObject(aa.dc, ipen_bd);
            ob = SelectObject(aa.dc, GetStockObject(NULL_BRUSH));
            RoundRect(aa.dc, sx0, sy0, sx1, sy1, sr, sr);
            MoveToEx(aa.dc, sx0 + 1, y_div1, NULL);
            LineTo(aa.dc, sx1 - 1, y_div1);
            MoveToEx(aa.dc, sx0 + 1, y_div2, NULL);
            LineTo(aa.dc, sx1 - 1, y_div2);
            SelectObject(aa.dc, ob);
            SelectObject(aa.dc, op);
            DeleteObject(ipen_bd);

            /* Pass D: Active row border on top (hover first, then selected wins shared dividers) */
            for (int pass = 0; pass < 2; ++pass) {
                bool want_sel = (pass == 1);
                for (int r = 0; r < 3; ++r) {
                    int slot = k_scr_slots[r];
                    bool is_sel = (app->selected_btn_slot == slot);
                    bool is_hov = (app->hover_btn_slot == slot);
                    bool match = want_sel ? is_sel : (is_hov && !is_sel);
                    if (!match) continue;

                    HPEN apen = CreatePen(PS_SOLID, want_sel ? 3 : 2,
                                          want_sel ? callout_bd_sel : callout_bd_hov);
                    op = SelectObject(aa.dc, apen);
                    ob = SelectObject(aa.dc, GetStockObject(NULL_BRUSH));
                    if (r == 0) {
                        HRGN clip = CreateRectRgn(sx0 - 2, sy0 - 2, sx1 + 2, y_div1 + 1);
                        if (clip) SelectClipRgn(aa.dc, clip);
                        RoundRect(aa.dc, sx0, sy0, sx1, sy1, sr, sr);
                        if (clip) {
                            SelectClipRgn(aa.dc, NULL);
                            DeleteObject(clip);
                        }
                        MoveToEx(aa.dc, sx0, y_div1, NULL);
                        LineTo(aa.dc, sx1, y_div1);
                    } else if (r == 1) {
                        Rectangle(aa.dc, sx0, y_div1, sx1, y_div2 + 1);
                    } else {
                        HRGN clip = CreateRectRgn(sx0 - 2, y_div2, sx1 + 2, sy1 + 2);
                        if (clip) SelectClipRgn(aa.dc, clip);
                        RoundRect(aa.dc, sx0, sy0, sx1, sy1, sr, sr);
                        if (clip) {
                            SelectClipRgn(aa.dc, NULL);
                            DeleteObject(clip);
                        }
                        MoveToEx(aa.dc, sx0, y_div2, NULL);
                        LineTo(aa.dc, sx1, y_div2);
                    }
                    SelectObject(aa.dc, ob);
                    SelectObject(aa.dc, op);
                    DeleteObject(apen);
                }
            }

            /* Pass E: Circular scroll wheel badge with per-part highlight */
            COLORREF badge_fill = wheel_sel
                ? (th->dark ? RGB(52, 56, 66) : RGB(238, 242, 250))
                : callout_bg;
            kc_draw_wheel_badge(aa.dc, wbadge.x * s, wbadge.y * s, wbadge_r * s,
                                badge_fill,
                                wheel_sel ? callout_bd_sel : (wheel_hov ? callout_bd_hov : callout_bd),
                                app->selected_btn_slot,
                                app->hover_btn_slot,
                                th->dark,
                                wheel_sel ? 3 : 2);
        }

        kc_theme_aa2x_end(&aa, mem, 0, 0);
    }

    /* Crisp ClearType live labels inside all 8 callouts */
    for (int i = 0; i < (int)KC_M7_BUTTON_COUNT; ++i) {
        bool is_sel = (app->selected_btn_slot == i);
        char lbl[48];
        kc_m7_callout_short_label(app, i, lbl, sizeof(lbl));
        RECT trc = rects[i];
        if (i == 6 || i == 2 || i == 7) {
            trc.left += wbadge_r + kc_scale(app, 2);
        }
        COLORREF tc = is_sel
            ? (th->dark ? RGB(248, 250, 254) : RGB(20, 24, 34))
            : th->text_primary;
        kc_draw_calm_text(mem, &trc, lbl, is_sel ? app->font_bold : app->font_small, tc);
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
    uint8_t hid = kc_key_of_message((WPARAM)vk, lparam);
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

static bool kc_slot_provides_left_click(uint8_t hw_index, const kc_m7_key_binding_t *b) {
    if (!b) {
        return false;
    }
    if (hw_index == 0U && b->fun_type == KC_M7_FUN_DEFAULT) {
        return true;
    }
    return (b->fun_type == KC_M7_FUN_MOUSE && b->mouse_code == KC_M7_MOUSE_LEFT);
}

static bool kc_other_slot_provides_left_click(const kc_gui_app_t *app, uint8_t exclude_hw_index) {
    if (!app) {
        return false;
    }
    size_t bcnt = 0U;
    const kc_m7_button_desc_t *btns = kc_m7_buttons(&bcnt);
    for (size_t i = 0U; i < bcnt && i < KC_M7_BUTTON_COUNT; ++i) {
        if (btns[i].hw_index == exclude_hw_index) {
            continue;
        }
        if (kc_slot_provides_left_click(btns[i].hw_index, &app->dev.snap.keys[i])) {
            return true;
        }
    }
    return false;
}

bool kc_gui_left_click_is_locked(const kc_gui_app_t *app) {
    if (!app || !app->library.left_click_lock) {
        return false;
    }
    if (app->dev.online && !kc_slot_provides_left_click(0U, &app->dev.snap.keys[0])) {
        return false;
    }
    return !kc_other_slot_provides_left_click(app, 0U);
}

bool kc_gui_confirm_left_click_change(kc_gui_app_t *app, uint8_t hw_index, bool keeps_left_click) {
    if (!app || !app->library.left_click_lock || keeps_left_click) {
        return true;
    }
    bool cur_is_lc = (hw_index == 0U && !app->dev.online);
    size_t bcnt = 0U;
    const kc_m7_button_desc_t *btns = kc_m7_buttons(&bcnt);
    for (size_t i = 0U; i < bcnt && i < KC_M7_BUTTON_COUNT; ++i) {
        if (btns[i].hw_index == hw_index) {
            cur_is_lc = kc_slot_provides_left_click(hw_index, &app->dev.snap.keys[i]);
            break;
        }
    }
    if (!cur_is_lc || kc_other_slot_provides_left_click(app, hw_index)) {
        return true;
    }
    kc_gui_show_toast(app, KC_TOAST_WARN,
                      (hw_index == 0U)
                          ? L"Left-click configuration is locked and cannot be configured."
                          : L"Cannot remove the last Left Click button while Left-Click Lock is enabled.");
    return false;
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
        if (!PtInRect(&rc, pt)) {
            return true;
        }
        int hit = kc_m7_hit_slot(app, &rc, pt);
        if (hit == 0 && kc_gui_left_click_is_locked(app)) {
            kc_gui_show_toast(app, KC_TOAST_WARN, L"Left-click configuration is locked and cannot be configured.");
            return true;
        }
        if (hit >= 0) {
            app->selected_btn_slot = hit;
            kc_gui_keys_sync(app);
            return true;
        }
        return true;
    }

    if (id == IDC_KEY_UNLOCK_LEFT && code == BN_CLICKED) {
        bool unlock = (SendMessageW(kc_t3(app, IDC_KEY_UNLOCK_LEFT), BM_GETCHECK, 0, 0) == BST_CHECKED);
        app->library.left_click_lock = !unlock;
        bool saved = kc_gui_store_library(app);
        kc_gui_perf_sync(app);
        kc_gui_keys_sync(app);
        if (saved) kc_gui_show_toast(app, KC_TOAST_INFO,
                          unlock ? L"Left-click configuration unlocked."
                                 : L"Left-click configuration locked.");
        return true;
    }

    if (id == IDC_KEY_CAT_CB && code == CBN_SELCHANGE) {
        if (app->selected_btn_slot < 0 || app->selected_btn_slot >= (int)KC_M7_BUTTON_COUNT) {
            return true;
        }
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

    if ((id == IDC_KEY_PICK1 || id == IDC_KEY_PICK2) && code == BN_CLICKED) {
        HWND box = kc_t3(app, id == IDC_KEY_PICK1 ? IDC_KEY_OPT1_CB : IDC_KEY_OPT2_CB);
        bool fire = SendMessageW(kc_t3(app, IDC_KEY_CAT_CB), CB_GETCURSEL, 0, 0) == CAT_GAME; /* its list has mouse buttons too */
        LRESULT row = SendMessageW(box, CB_GETCURSEL, 0, 0), count = SendMessageW(box, CB_GETCOUNT, 0, 0);
        LRESULT kind = fire ? 0x200 : 0, value = row < 0 ? 0 : SendMessageW(box, CB_GETITEMDATA, (WPARAM)row, 0);
        uint8_t hid = (value & 0x300) == kind ? (uint8_t)value : 0U;
        if (!kc_pick_key(app, L"Choose a key", fire ? NULL : L"Ctrl, Shift, Alt and Win have their own boxes.",
                         fire ? 0U : KC_PICK_PLAIN | KC_PICK_NONE, &hid)) return true;
        for (row = 0; row < count; ++row)
            if (SendMessageW(box, CB_GETITEMDATA, (WPARAM)row, 0) == (kind | hid)) SendMessageW(box, CB_SETCURSEL, (WPARAM)row, 0);
        return true;
    }

    if (id == IDC_KEY_CAPTURE && code == BN_CLICKED) {
        if (app->selected_btn_slot < 0 || app->selected_btn_slot >= (int)KC_M7_BUTTON_COUNT) {
            return true;
        }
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
        if (kc_pop_confirm(app->hwnd, KC_TONE_WARN, L"Reset all buttons?",
                           L"All 8 buttons in the active profile return to their factory assignments. Other profiles stay as they are.",
                           L"Reset buttons", L"Cancel")) {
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
                kc_pop_message(app->hwnd, L"Select a non-empty saved macro first (create one in the Macros tab).",
                            L"Choose a macro", MB_OK | MB_ICONWARNING);
                return true;
            }
            if (!kc_gui_confirm_left_click_change(app, btns[slot].hw_index, false)) {
                return true;
            }
            kc_gui_job_t job;
            memset(&job, 0, sizeof(job));
            if (!kc_m7_prepare_macro_for_tx(&app->library.macros[mi], &job.macro)) {
                kc_pop_message(app->hwnd, L"Fixed interval macros require at least one key or mouse action.",
                            L"Macro has no actions", MB_OK | MB_ICONWARNING);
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
                    kc_pop_message(app->hwnd, L"Select a key or at least one modifier for Keyboard binding.",
                                L"Choose a key", MB_OK | MB_ICONWARNING);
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

        if (next_b.fun_type==KC_M7_FUN_KEYBOARD) {
            for (unsigned i=0;i<KC_M7_BUTTON_COUNT;i++) {
                const kc_m7_key_binding_t *other=&app->dev.snap.keys[i];
                if (other->button_index!=next_b.button_index && other->fun_type==KC_M7_FUN_KEYBOARD &&
                    other->modifiers==next_b.modifiers && !memcmp(other->kb_keys,next_b.kb_keys,sizeof(next_b.kb_keys))) {
                    if (!kc_pop_confirm(app->hwnd, KC_TONE_ASK, L"Use this shortcut twice?",
                                        L"Another button already sends this shortcut.", L"Assign here too", L"Cancel")) return true;
                    break;
                }
            }
        }
        bool keeps_lc = kc_slot_provides_left_click(next_b.button_index, &next_b);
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

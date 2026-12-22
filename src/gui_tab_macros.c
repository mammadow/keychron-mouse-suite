#include "gui_drafts.h"
#include "gui_state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HWND kc_t4(const kc_gui_app_t *app, int id) {
    return GetDlgItem(app->tab_pages[3], id);
}

static HWND kc_mk4(HWND p, HINSTANCE hi, HFONT f, const wchar_t *cls, const wchar_t *txt,
                   DWORD style, DWORD ex, int id) {
    HWND h = CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | style,
                             0, 0, 10, 10, p, (HMENU)(UINT_PTR)id, hi, NULL);
    if (h && f) SendMessageW(h, WM_SETFONT, (WPARAM)f, TRUE);
    return h;
}

static const char *kc_mouse_mask_label(uint16_t mask) {
    switch (mask) {
        case 1U:  return "Left Click";
        case 2U:  return "Right Click";
        case 4U:  return "Middle Click";
        case 8U:  return "Forward";
        case 16U: return "Backward";
        default:  return "Mouse Button";
    }
}

static kc_m7_macro_t *kc_cur_macro(kc_gui_app_t *app) {
    if (!app || app->selected_macro_idx < 0 || app->selected_macro_idx >= (int)app->library.count) {
        return NULL;
    }
    return &app->library.macros[app->selected_macro_idx];
}

static int kc_t4_selected_step(const kc_gui_app_t *app) {
    return ListView_GetNextItem(kc_t4(app, IDC_MAC_STEPS), -1, LVNI_SELECTED);
}

static void kc_t4_populate_steps(kc_gui_app_t *app, int select_row) {
    HWND lv = kc_t4(app, IDC_MAC_STEPS);
    if (GetCapture() == lv) ReleaseCapture(); /* The rows change, so a drag in progress ends. */
    ListView_DeleteAllItems(lv);
    const kc_m7_macro_t *m = kc_cur_macro(app);
    if (!m) {
        return;
    }

    static const wchar_t *const problem[] = {L"", L"   (never released)", L"   (not pressed yet)", L"   (already pressed)"};
    uint8_t why[KC_M7_MAX_MACRO_EVENTS];
    (void)kc_macro_unpaired(m, why);
    unsigned elapsed=0;
    for (uint16_t i = 0U; i < m->event_count; ++i) {
        const kc_m7_macro_event_t *ev = &m->events[i];
        wchar_t num_w[12], type_w[24], act_w[24], det_w[64];
        _snwprintf(num_w, 12, L"%u", (unsigned)i + 1U);

        if (ev->kind == KC_M7_MEV_DELAY) {
            wcsncpy(type_w, L"Delay", 23);
            wcsncpy(act_w, L"Wait", 23);
            _snwprintf(det_w, 64, L"%u ms", (unsigned)ev->value);
        } else if (ev->kind == KC_M7_MEV_KEY) {
            wcsncpy(type_w, L"Keyboard", 23);
            wcsncpy(act_w, ev->press ? L"Down" : L"Up", 23);
            kc_gui_utf8_to_wide(kc_m7_hid_name((uint8_t)ev->value), det_w, 64);
        } else if (ev->kind == KC_M7_MEV_MOUSE_SCROLL) {
            wcsncpy(type_w, L"Scroll", 23);
            wcsncpy(act_w, L"Step", 23);
            wcsncpy(det_w, (ev->value != 0U) ? L"Scroll Up" : L"Scroll Down", 63);
        } else {
            wcsncpy(type_w, L"Mouse", 23);
            wcsncpy(act_w, ev->press ? L"Down" : L"Up", 23);
            kc_gui_utf8_to_wide(kc_mouse_mask_label(ev->value), det_w, 64);
        }
        type_w[23] = L'\0';
        act_w[23] = L'\0';
        det_w[63] = L'\0';

        LVITEMW item;
        memset(&item, 0, sizeof(item));
        item.mask = LVIF_TEXT;
        item.iItem = (int)i;
        item.pszText = num_w;
        ListView_InsertItem(lv, &item);
        ListView_SetItemText(lv, (int)i, 1, type_w);
        ListView_SetItemText(lv, (int)i, 2, act_w);
        wchar_t timing[96];
        if (ev->kind==KC_M7_MEV_DELAY && m->fixed_delay_ms)
            swprintf(timing,96,L"%ls (skipped)",det_w);
        else {
            swprintf(timing,96,L"+%u ms   %ls%ls",elapsed,det_w,problem[why[i] & 3U]);
            elapsed+=ev->kind==KC_M7_MEV_DELAY?ev->value:m->fixed_delay_ms;
        }
        ListView_SetItemText(lv, (int)i, 3, timing);
    }

    if (select_row >= 0 && select_row < (int)m->event_count) {
        ListView_SetItemState(lv, select_row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(lv, select_row, FALSE);
    }
}

/* ---- Moving steps ---- */

/* One drag: the step that was picked up and the gap it would drop into (0 = above the first step). */
static struct {
    bool on;
    int from, gap;
} drag;
enum { DRAG_SCROLL = 1 };

static void report_move(kc_gui_app_t *app, const kc_m7_macro_t *m, int row) {
    wchar_t text[160];
    swprintf(text, 160, kc_macro_balanced(m)
                 ? L"Step moved to position %d. Press Ctrl+Z to undo."
                 : L"Step moved to position %d. A key or button is now released before it is pressed, or never "
                   L"released. Fix that before writing.", row + 1);
    kc_gui_set_status(app, text);
}
static void gap_mark(HWND list, RECT *r) {
    int count = ListView_GetItemCount(list);
    RECT row = {0};
    GetClientRect(list, r);
    if (drag.gap < count) ListView_GetItemRect(list, drag.gap, &row, LVIR_BOUNDS);
    else ListView_GetItemRect(list, count - 1, &row, LVIR_BOUNDS);
    r->top = r->bottom = drag.gap < count ? row.top : row.bottom;
}
static void draw_gap(HWND list, const kc_gui_app_t *app) {
    RECT r;
    gap_mark(list, &r);
    int half = kc_scale(app, 2) / 2 + 1, dot = kc_scale(app, 4);
    HDC dc = GetDC(list);
    HBRUSH fill = CreateSolidBrush(app->theme.accent);
    RECT line = {r.left + dot, r.top - half, r.right - dot, r.top + half};
    FillRect(dc, &line, fill);
    HGDIOBJ brush = SelectObject(dc, fill), pen = SelectObject(dc, GetStockObject(NULL_PEN));
    Ellipse(dc, r.left + 1, r.top - dot, r.left + 2 * dot + 2, r.top + dot + 1);
    SelectObject(dc, brush);
    SelectObject(dc, pen);
    DeleteObject(fill);
    ReleaseDC(list, dc);
}
static void refresh_gap(HWND list, const kc_gui_app_t *app) {
    RECT r;
    gap_mark(list, &r);
    InflateRect(&r, 0, kc_scale(app, 6));
    InvalidateRect(list, &r, FALSE);
}
static void drag_to(HWND list, const kc_gui_app_t *app, int y) {
    int first = ListView_GetTopIndex(list), count = ListView_GetItemCount(list), gap = count;
    for (int i = first; i < count; i++) {
        RECT r;
        if (!ListView_GetItemRect(list, i, &r, LVIR_BOUNDS)) break;
        if (y < (r.top + r.bottom) / 2) {
            gap = i;
            break;
        }
    }
    if (gap == drag.gap) return;
    refresh_gap(list, app);
    drag.gap = gap;
    refresh_gap(list, app);
}
static void end_drag(HWND list) {
    if (!drag.on) return;
    drag.on = false;
    KillTimer(list, DRAG_SCROLL);
    if (GetCapture() == list) ReleaseCapture();
    InvalidateRect(list, NULL, FALSE);
}
static void drop_step(kc_gui_app_t *app, int from, int to);

static LRESULT CALLBACK steps_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    kc_gui_app_t *app = (kc_gui_app_t *)data;
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (drag.on) {
        switch (msg) {
        case WM_GETDLGCODE: return DLGC_WANTALLKEYS;
        case WM_MOUSEMOVE:
            drag_to(h, app, (int)(short)HIWORD(lp));
            SetCursor(LoadCursorW(NULL, IDC_SIZENS));
            return 0;
        case WM_TIMER:
            if (wp == DRAG_SCROLL) {
                POINT pt;
                RECT r, row = {0};
                GetCursorPos(&pt);
                ScreenToClient(h, &pt);
                GetClientRect(h, &r);
                int first = ListView_GetTopIndex(h), last = first + ListView_GetCountPerPage(h);
                ListView_GetItemRect(h, first, &row, LVIR_BOUNDS);
                int tall = row.bottom - row.top, way = pt.y < row.top + tall / 2 && first > 0 ? -1
                                                 : pt.y > r.bottom - tall / 2 && last < ListView_GetItemCount(h) ? 1 : 0;
                if (way) {
                    refresh_gap(h, app);
                    ListView_Scroll(h, 0, way * tall);
                    drag_to(h, app, pt.y);
                }
                return 0;
            }
            break;
        case WM_LBUTTONUP: {
            int from = drag.from, to = drag.gap > from ? drag.gap - 1 : drag.gap;
            end_drag(h);
            if (to != from) drop_step(app, from, to);
            return 0;
        }
        case WM_KEYDOWN:
        case WM_RBUTTONDOWN:
            if (msg == WM_KEYDOWN && wp != VK_ESCAPE) return 0;
            end_drag(h);
            kc_gui_set_status(app, L"Move canceled. The steps are unchanged.");
            return 0;
        case WM_CAPTURECHANGED:
            end_drag(h);
            break;
        case WM_PAINT: {
            LRESULT out = DefSubclassProc(h, msg, wp, lp);
            draw_gap(h, app);
            return out;
        }
        default: break;
        }
    } else if (((msg == WM_KEYDOWN && ctrl) || msg == WM_SYSKEYDOWN) && (wp == VK_UP || wp == VK_DOWN)) {
        SendMessageW(app->hwnd, WM_COMMAND, wp == VK_UP ? IDC_MAC_UP : IDC_MAC_DOWN, 0);
        return 0;
    } else if (msg == WM_KEYDOWN && wp == VK_DELETE) {
        SendMessageW(app->hwnd, WM_COMMAND, IDC_MAC_DEL_STEP, 0);
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, steps_proc, id);
    return DefSubclassProc(h, msg, wp, lp);
}

bool kc_gui_macros_handle_notify(kc_gui_app_t *app, const NMHDR *nm) {
    if (nm->idFrom != IDC_MAC_STEPS || nm->code != LVN_BEGINDRAG) return false;
    const kc_m7_macro_t *m = kc_cur_macro(app);
    int row = ((const NMLISTVIEW *)(const void *)nm)->iItem;
    if (!m || app->recording_macro || row < 0 || row >= (int)m->event_count || m->event_count < 2) return true;
    drag.on = true;
    drag.from = drag.gap = row;
    ListView_SetItemState(nm->hwndFrom, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    SetCapture(nm->hwndFrom);
    SetTimer(nm->hwndFrom, DRAG_SCROLL, 90, NULL);
    SetCursor(LoadCursorW(NULL, IDC_SIZENS));
    kc_gui_set_status(app, L"Drop the step where it belongs, or press Esc to cancel.");
    return true;
}

bool kc_gui_macros_create_page(kc_gui_app_t *app) {
    HWND p3 = app->tab_pages[3];
    HINSTANCE hi = app->hinst;
    HFONT fui = app->font_ui;
    HFONT fb = app->font_bold;

    HWND lb = kc_mk4(p3, hi, fui, L"LISTBOX", L"",
                     LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT |
                     LBS_NOTIFY | WS_VSCROLL | WS_BORDER | WS_TABSTOP,
                     0, IDC_MAC_LIST);
    SendMessageW(lb, LB_SETITEMHEIGHT, 0, (LPARAM)kc_scale(app, 48));
    kc_theme_attach_edit(lb, app);

    HWND name_ed = kc_mk4(p3, hi, fui, L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 0, IDC_MAC_NAME_ED);
    SendMessageW(name_ed, EM_SETLIMITTEXT, (WPARAM)(KC_M7_MACRO_NAME_CAP - 1U), 0);
    kc_theme_attach_edit(name_ed, app);
    kc_theme_attach_button(kc_mk4(p3, hi, fb, L"BUTTON", L"New", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_NEW), app, KC_BTN_TONAL);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Rename", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_RENAME), app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Delete", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_DELETE), app, KC_BTN_DANGER);

    kc_mk4(p3, hi, fui, L"STATIC", L"Import from mouse button:", 0, 0, 961);
    HWND cb_imp = kc_mk4(p3, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_VSCROLL | WS_TABSTOP, 0, IDC_MAC_IMP_CB);
    kc_theme_attach_combo(cb_imp, app);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Read Button", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_IMP_BTN), app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Export...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_EXP_PACK), app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Import File...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_IMP_PACK), app, KC_BTN_SECONDARY);

    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Steps & Record", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T4_STEPS), app, KC_BTN_SEG);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Playback & Bind", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T4_PLAY), app, KC_BTN_SEG);

    HWND lv = kc_mk4(p3, hi, fui, WC_LISTVIEWW, L"",
                     LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP,
                     0, IDC_MAC_STEPS);
    kc_theme_style_listview(lv, app);
    SetWindowSubclass(lv, steps_proc, 0x4D43, (DWORD_PTR)app);
    LVCOLUMNW col;
    memset(&col, 0, sizeof(col));
    col.mask = LVCF_TEXT | LVCF_WIDTH;
    col.pszText = (LPWSTR)L"#";      col.cx = kc_scale(app, 42);  ListView_InsertColumn(lv, 0, &col);
    col.pszText = (LPWSTR)L"Type";   col.cx = kc_scale(app, 92);  ListView_InsertColumn(lv, 1, &col);
    col.pszText = (LPWSTR)L"Action"; col.cx = kc_scale(app, 84);  ListView_InsertColumn(lv, 2, &col);
    col.pszText = (LPWSTR)L"Timeline / detail"; col.cx = kc_scale(app, 280); ListView_InsertColumn(lv, 3, &col);

    HWND cb_key = kc_mk4(p3, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_VSCROLL | WS_TABSTOP, 0, IDC_MAC_KEY_CB);
    kc_theme_attach_combo(cb_key, app);
    size_t kn = 0U;
    const kc_m7_hid_key_desc_t *keys = kc_m7_hid_keys(&kn);
    for (size_t i = 0U; i < kn; ++i) {
        wchar_t w[48];
        kc_gui_utf8_to_wide(keys[i].label, w, 48);
        int r = (int)SendMessageW(cb_key, CB_ADDSTRING, 0, (LPARAM)w);
        SendMessageW(cb_key, CB_SETITEMDATA, (WPARAM)r, (LPARAM)keys[i].hid_code);
    }
    SendMessageW(cb_key, CB_SETCURSEL, 0, 0);

    HWND cb_ka = kc_mk4(p3, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_TABSTOP, 0, IDC_MAC_KACT_CB);
    kc_theme_attach_combo(cb_ka, app);
    SendMessageW(cb_ka, CB_ADDSTRING, 0, (LPARAM)L"Tap");
    SendMessageW(cb_ka, CB_ADDSTRING, 0, (LPARAM)L"Press");
    SendMessageW(cb_ka, CB_ADDSTRING, 0, (LPARAM)L"Release");
    SendMessageW(cb_ka, CB_SETCURSEL, 0, 0);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"+ Add Key", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_ADD_KEY), app, KC_BTN_SECONDARY);

    HWND cb_mb = kc_mk4(p3, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_TABSTOP, 0, IDC_MAC_MBTN_CB);
    kc_theme_attach_combo(cb_mb, app);
    static const struct { uint16_t mask; const wchar_t *txt; } k_mbtns[7] = {
        {1U,     L"Left Click"},
        {2U,     L"Right Click"},
        {4U,     L"Middle Click"},
        {8U,     L"Forward"},
        {16U,    L"Backward"},
        {0x101U, L"Scroll Up"},
        {0x100U, L"Scroll Down"}
    };
    for (int i = 0; i < 7; ++i) {
        int r = (int)SendMessageW(cb_mb, CB_ADDSTRING, 0, (LPARAM)k_mbtns[i].txt);
        SendMessageW(cb_mb, CB_SETITEMDATA, (WPARAM)r, (LPARAM)k_mbtns[i].mask);
    }
    SendMessageW(cb_mb, CB_SETCURSEL, 0, 0);

    HWND cb_ma = kc_mk4(p3, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_TABSTOP, 0, IDC_MAC_MACT_CB);
    kc_theme_attach_combo(cb_ma, app);
    SendMessageW(cb_ma, CB_ADDSTRING, 0, (LPARAM)L"Click");
    SendMessageW(cb_ma, CB_ADDSTRING, 0, (LPARAM)L"Press");
    SendMessageW(cb_ma, CB_ADDSTRING, 0, (LPARAM)L"Release");
    SendMessageW(cb_ma, CB_SETCURSEL, 0, 0);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"+ Add Mouse", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_ADD_MOU), app, KC_BTN_SECONDARY);

    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Set delay (ms)", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_SET_DELAY), app, KC_BTN_SECONDARY);
    HWND ed_dly = kc_mk4(p3, hi, fui, L"EDIT", L"50", ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_MAC_DLY_ED);
    kc_theme_attach_edit(ed_dly, app);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"+ Delay", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_ADD_DLY), app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk4(p3, hi, fb, L"BUTTON", L"Record Keys", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_RECORD), app, KC_BTN_TONAL);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Up", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_UP), app, KC_BTN_SUBTLE);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Down", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_DOWN), app, KC_BTN_SUBTLE);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Delete", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_DEL_STEP), app, KC_BTN_DANGER);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Clear", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_CLR_STEP), app, KC_BTN_DANGER);

    kc_mk4(p3, hi, fui, L"STATIC", L"Loop mode", 0, 0, 963);
    HWND cb_loop = kc_mk4(p3, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_TABSTOP, 0, IDC_MAC_LOOP_CB);
    kc_theme_attach_combo(cb_loop, app);
    SendMessageW(cb_loop, CB_ADDSTRING, 0, (LPARAM)L"Repeat N times");
    SendMessageW(cb_loop, CB_ADDSTRING, 0, (LPARAM)L"Repeat while held");
    SendMessageW(cb_loop, CB_ADDSTRING, 0, (LPARAM)L"Toggle (press again)");
    SendMessageW(cb_loop, CB_ADDSTRING, 0, (LPARAM)L"Toggle (double-press)");
    SendMessageW(cb_loop, CB_SETCURSEL, 0, 0);

    kc_mk4(p3, hi, fui, L"STATIC", L"Repeat count", 0, 0, 964);
    HWND ed_lcnt = kc_mk4(p3, hi, fui, L"EDIT", L"1", ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_MAC_LCNT_ED);
    kc_theme_attach_edit(ed_lcnt, app);

    kc_mk4(p3, hi, fui, L"STATIC", L"Delay (ms)", 0, 0, 966);
    HWND cb_dm = kc_mk4(p3, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_TABSTOP, 0, IDC_MAC_DMODE_CB);
    kc_theme_attach_combo(cb_dm, app);
    SendMessageW(cb_dm, CB_ADDSTRING, 0, (LPARAM)L"Use step delays");
    SendMessageW(cb_dm, CB_ADDSTRING, 0, (LPARAM)L"Fixed interval");
    SendMessageW(cb_dm, CB_SETCURSEL, 0, 0);
    HWND ed_fdly = kc_mk4(p3, hi, fui, L"EDIT", L"200", ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_MAC_FDLY_ED);
    kc_theme_attach_edit(ed_fdly, app);

    kc_mk4(p3, hi, fui, L"STATIC", L"Bind to button", 0, 0, 965);
    HWND cb_tgt = kc_mk4(p3, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_VSCROLL | WS_TABSTOP, 0, IDC_MAC_TGT_CB);
    kc_theme_attach_combo(cb_tgt, app);

    size_t bcnt = 0U;
    const kc_m7_button_desc_t *btns = kc_m7_buttons(&bcnt);
    for (size_t i = 0U; i < bcnt; ++i) {
        wchar_t bw[48];
        kc_gui_utf8_to_wide(btns[i].label, bw, 48);
        int ri = (int)SendMessageW(cb_imp, CB_ADDSTRING, 0, (LPARAM)bw);
        SendMessageW(cb_imp, CB_SETITEMDATA, (WPARAM)ri, (LPARAM)btns[i].hw_index);
        int rt = (int)SendMessageW(cb_tgt, CB_ADDSTRING, 0, (LPARAM)bw);
        SendMessageW(cb_tgt, CB_SETITEMDATA, (WPARAM)rt, (LPARAM)btns[i].hw_index);
    }
    SendMessageW(cb_imp, CB_SETCURSEL, 5, 0); /* Default Thumb Button (hw_index 7) */
    SendMessageW(cb_tgt, CB_SETCURSEL, 5, 0);

    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Undo", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_UNDO), app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Redo", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_REDO), app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Save Library", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_SAVE_LIB), app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk4(p3, hi, fb, L"BUTTON", L"Write to Mouse", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_WRITE_DEV), app, KC_BTN_PRIMARY);

    return true;
}

void kc_gui_macros_on_dpi_changed(const kc_gui_app_t *app) {
    if (!app || !app->tab_pages[3]) return;
    HWND lb = kc_t4(app, IDC_MAC_LIST);
    if (lb) {
        SendMessageW(lb, LB_SETITEMHEIGHT, 0, (LPARAM)kc_scale(app, 48));
    }
}

bool kc_gui_macros_handle_drawitem(kc_gui_app_t *app, const DRAWITEMSTRUCT *dis) {
    if (!app || !dis || dis->CtlType != ODT_LISTBOX || dis->CtlID != IDC_MAC_LIST) {
        return false;
    }
    const kc_gui_theme_t *th = &app->theme;
    const RECT *rc = &dis->rcItem;
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    if (w <= 2 || h <= 2) {
        return true;
    }
    int idx = (int)dis->itemID;
    bool valid = (dis->itemID != (UINT)-1 && idx >= 0 && idx < (int)app->library.count);
    bool sel = valid && ((dis->itemState & ODS_SELECTED) != 0U);
    bool focused = ((dis->itemState & ODS_FOCUS) != 0U) && ((dis->itemState & ODS_NOFOCUSRECT) == 0U);

    HDC mem = CreateCompatibleDC(dis->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
    if (!mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return true;
    }
    HGDIOBJ obmp = SelectObject(mem, bmp);

    RECT lrc = {0, 0, w, h};
    HBRUSH bg = CreateSolidBrush(sel ? th->accent_soft : th->bg_input);
    FillRect(mem, &lrc, bg);
    DeleteObject(bg);

    if (valid) {
        if (sel) {
            int bw = kc_scale(app, 3);
            if (bw < 3) bw = 3;
            RECT bar = {0, 2, bw, h - 2};
            HBRUSH abr = CreateSolidBrush(th->accent);
            FillRect(mem, &bar, abr);
            DeleteObject(abr);
        }

        const kc_m7_macro_t *m = &app->library.macros[idx];
        wchar_t name_w[80], cnt_w[24];
        kc_gui_utf8_to_wide(m->name, name_w, 80);
        _snwprintf(cnt_w, 24, L"%u step%ls", (unsigned)m->event_count, m->event_count == 1 ? L"" : L"s");
        cnt_w[23] = L'\0';

        SetBkMode(mem, TRANSPARENT);
        HFONT of = (HFONT)SelectObject(mem, app->font_small);
        SetTextColor(mem, sel ? th->accent : th->text_muted);
        int inset = kc_scale(app, 10);
        RECT crc = {inset, h / 2, w - inset, h - kc_scale(app, 2)};
        DrawTextW(mem, cnt_w, -1, &crc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        SelectObject(mem, sel ? app->font_bold : app->font_ui);
        SetTextColor(mem, th->text_primary);
        RECT nrc = {inset, kc_scale(app, 2), w - inset, h / 2};
        DrawTextW(mem, name_w, -1, &nrc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(mem, of);
    }

    if (focused) {
        RECT frc = {1, 1, w - 1, h - 1};
        DrawFocusRect(mem, &frc);
    }

    BitBlt(dis->hDC, rc->left, rc->top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, obmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    return true;
}

static void kc_t4_apply_subtab_vis(const kc_gui_app_t *app) {
    if (!app || !app->tab_pages[3]) return;
    int s0 = (app->subtab_macros == 0) ? SW_SHOW : SW_HIDE;
    int s1 = (app->subtab_macros == 1) ? SW_SHOW : SW_HIDE;
    kc_theme_set_seg_active(kc_t4(app, IDC_SEG_T4_STEPS), app->subtab_macros == 0);
    kc_theme_set_seg_active(kc_t4(app, IDC_SEG_T4_PLAY), app->subtab_macros == 1);

    ShowWindow(kc_t4(app, IDC_MAC_RECORD), s0);
    ShowWindow(kc_t4(app, IDC_MAC_UP), s0);
    ShowWindow(kc_t4(app, IDC_MAC_DOWN), s0);
    ShowWindow(kc_t4(app, IDC_MAC_DEL_STEP), s0);
    ShowWindow(kc_t4(app, IDC_MAC_CLR_STEP), s0);
    ShowWindow(kc_t4(app, IDC_MAC_STEPS), s0);
    ShowWindow(kc_t4(app, IDC_MAC_KEY_CB), s0);
    ShowWindow(kc_t4(app, IDC_MAC_KACT_CB), s0);
    ShowWindow(kc_t4(app, IDC_MAC_ADD_KEY), s0);
    ShowWindow(kc_t4(app, IDC_MAC_MBTN_CB), s0);
    ShowWindow(kc_t4(app, IDC_MAC_MACT_CB), s0);
    ShowWindow(kc_t4(app, IDC_MAC_ADD_MOU), s0);
    ShowWindow(kc_t4(app, IDC_MAC_DLY_ED), s0);
    ShowWindow(kc_t4(app, IDC_MAC_SET_DELAY), s0);
    ShowWindow(kc_t4(app, IDC_MAC_ADD_DLY), s0);

    ShowWindow(kc_t4(app, 963), s1);
    ShowWindow(kc_t4(app, IDC_MAC_LOOP_CB), s1);
    ShowWindow(kc_t4(app, 964), s1);
    ShowWindow(kc_t4(app, IDC_MAC_LCNT_ED), s1);
    ShowWindow(kc_t4(app, 966), s1);
    ShowWindow(kc_t4(app, IDC_MAC_DMODE_CB), s1);
    ShowWindow(kc_t4(app, IDC_MAC_FDLY_ED), s1);
    ShowWindow(kc_t4(app, 965), s1);
    ShowWindow(kc_t4(app, IDC_MAC_TGT_CB), s1);
}

void kc_gui_macros_layout(kc_gui_app_t *app, const RECT *rc) {
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    int m = kc_scale(app, 18);
    int my = kc_sections_layout(app, 3, w);
    int cgap = kc_scale(app, 14);
    int left_w = (w * 27) / 100;
    int min_lw = kc_scale(app, 264);
    int max_lw = kc_scale(app, 320);
    if (left_w < min_lw) left_w = min_lw;
    if (left_w > max_lw) left_w = max_lw;
    int right_x = m + left_w + cgap;
    int right_w = w - right_x - m;
    int min_rw = kc_scale(app, 420);
    if (right_w < min_rw) right_w = min_rw;
    int box_h = h - my - kc_scale(app, 14);
    int min_bh = kc_scale(app, 380);
    if (box_h < min_bh) box_h = min_bh;

    app->page_card_count[3] = 2;
    app->page_cards[3][0].rc = (RECT){m, my, m + left_w, my + box_h};
    wcsncpy(app->page_cards[3][0].title, L"Saved Macros", 95);
    wcsncpy(app->page_cards[3][0].subtitle, L"Up to 32", 63);
    app->page_cards[3][1].rc = (RECT){right_x, my, right_x + right_w, my + box_h};
    wcsncpy(app->page_cards[3][1].title, L"Macro Editor", 95);
    wcsncpy(app->page_cards[3][1].subtitle, L"Drag a step to move it. 200 at most.", 63);

    int lx = m + kc_scale(app, 16);
    int lw = left_w - kc_scale(app, 32);
    int list_y = my + kc_scale(app, 50);
    int list_h = box_h - kc_scale(app, 236);
    int min_lh = kc_scale(app, 80);
    if (list_h < min_lh) list_h = min_lh;
    MoveWindow(kc_t4(app, IDC_MAC_LIST), lx, list_y, lw, list_h, TRUE);

    int ly = list_y + list_h + kc_scale(app, 10);
    MoveWindow(kc_t4(app, IDC_MAC_NAME_ED), lx, ly, lw, kc_scale(app, 26), TRUE);
    ly += kc_scale(app, 34);
    int bw = (lw - kc_scale(app, 10)) / 3;
    MoveWindow(kc_t4(app, IDC_MAC_NEW), lx, ly, bw, kc_scale(app, 28), TRUE);
    MoveWindow(kc_t4(app, IDC_MAC_RENAME), lx + bw + kc_scale(app, 5), ly, bw, kc_scale(app, 28), TRUE);
    MoveWindow(kc_t4(app, IDC_MAC_DELETE), lx + 2 * (bw + kc_scale(app, 5)), ly, lw - 2 * (bw + kc_scale(app, 5)), kc_scale(app, 28), TRUE);

    ly += kc_scale(app, 38);
    MoveWindow(kc_t4(app, 961), lx, ly, lw, kc_scale(app, 18), TRUE);
    ly += kc_scale(app, 22);
    int imp_bw = kc_scale(app, 94);
    MoveWindow(kc_t4(app, IDC_MAC_IMP_CB), lx, ly, lw - imp_bw - kc_scale(app, 6), kc_scale(app, 180), TRUE);
    MoveWindow(kc_t4(app, IDC_MAC_IMP_BTN), lx + lw - imp_bw, ly - 1, imp_bw, kc_scale(app, 28), TRUE);

    ly += kc_scale(app, 36);
    int pkw = (lw - kc_scale(app, 6)) / 2;
    MoveWindow(kc_t4(app, IDC_MAC_EXP_PACK), lx, ly, pkw, kc_scale(app, 28), TRUE);
    MoveWindow(kc_t4(app, IDC_MAC_IMP_PACK), lx + lw - pkw, ly, pkw, kc_scale(app, 28), TRUE);

    /* Editor controls below the page-wide section row */
    int rx = right_x + kc_scale(app, 18);
    int rw = right_w - kc_scale(app, 36);
    int g6 = kc_scale(app, 6);
    int foot_y = my + box_h - kc_scale(app, 46);
    int save_w = kc_scale(app, 114);
    int write_w = kc_scale(app, 142);
    int history_w = (rw - save_w - write_w - 3*g6) / 2;
    if (history_w > kc_scale(app, 74)) history_w = kc_scale(app, 74);
    MoveWindow(kc_t4(app, IDC_MAC_UNDO), rx, foot_y, history_w, kc_scale(app, 30), TRUE);
    MoveWindow(kc_t4(app, IDC_MAC_REDO), rx + history_w + g6, foot_y, history_w, kc_scale(app, 30), TRUE);
    MoveWindow(kc_t4(app, IDC_MAC_SAVE_LIB), rx + rw - save_w - write_w - g6, foot_y, save_w, kc_scale(app, 30), TRUE);
    MoveWindow(kc_t4(app, IDC_MAC_WRITE_DEV), rx + rw - write_w, foot_y, write_w, kc_scale(app, 30), TRUE);

    if (app->subtab_macros == 0) {
        /* Steps & Record sub-tab */
        int tb_y = my + kc_scale(app, 48);
        int rec_w = kc_scale(app, 124);
        int smw = kc_scale(app, 64);
        int del_w = kc_scale(app, 76);
        MoveWindow(kc_t4(app, IDC_MAC_RECORD), rx, tb_y, rec_w, kc_scale(app, 28), TRUE);
        int rx_r = rx + rw;
        MoveWindow(kc_t4(app, IDC_MAC_CLR_STEP), rx_r - smw, tb_y, smw, kc_scale(app, 28), TRUE); rx_r -= smw + g6;
        MoveWindow(kc_t4(app, IDC_MAC_DEL_STEP), rx_r - del_w, tb_y, del_w, kc_scale(app, 28), TRUE); rx_r -= del_w + g6;
        MoveWindow(kc_t4(app, IDC_MAC_DOWN), rx_r - smw, tb_y, smw, kc_scale(app, 28), TRUE); rx_r -= smw + g6;
        MoveWindow(kc_t4(app, IDC_MAC_UP), rx_r - smw, tb_y, smw, kc_scale(app, 28), TRUE);

        int steps_y = tb_y + kc_scale(app, 38);
        int add_block_h = kc_scale(app, 76);
        int steps_h = (foot_y - kc_scale(app, 14) - add_block_h) - steps_y;
        if (steps_h < kc_scale(app, 100)) steps_h = kc_scale(app, 100);
        HWND lv = kc_t4(app, IDC_MAC_STEPS);
        MoveWindow(lv, rx, steps_y, rw, steps_h, TRUE);
        RECT lcrc;
        GetClientRect(lv, &lcrc);
        int lcw = lcrc.right - lcrc.left;
        if ((GetWindowLongPtrW(lv, GWL_STYLE) & WS_VSCROLL) != 0) {
            UINT dpi = (app->dpi >= 96U) ? app->dpi : 96U;
            int vscr = GetSystemMetricsForDpi(SM_CXVSCROLL, dpi);
            if (lcw > vscr + kc_scale(app, 260)) lcw -= vscr;
        }
        int c0 = kc_scale(app, 42), c1 = kc_scale(app, 92), c2 = kc_scale(app, 84);
        int c3 = lcw - c0 - c1 - c2;
        if (c3 < kc_scale(app, 96)) c3 = kc_scale(app, 96);
        ListView_SetColumnWidth(lv, 0, c0);
        ListView_SetColumnWidth(lv, 1, c1);
        ListView_SetColumnWidth(lv, 2, c2);
        ListView_SetColumnWidth(lv, 3, c3);

        int ry = steps_y + steps_h + kc_scale(app, 12);
        int add_w = kc_scale(app, 102);
        int dly_ed_w = kc_scale(app, 52);
        int dly_btn_w = kc_scale(app, 82);
        int av = rw - add_w - dly_ed_w - dly_btn_w - 4 * g6;
        if (av < kc_scale(app, 160)) av = kc_scale(app, 160);
        int c1w = (av * 50) / 100;
        int c2w = av - c1w;
        MoveWindow(kc_t4(app, IDC_MAC_KEY_CB), rx, ry, c1w, kc_scale(app, 220), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_KACT_CB), rx + c1w + g6, ry, c2w, kc_scale(app, 120), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_SET_DELAY), rx + rw - dly_btn_w - g6 - dly_ed_w, ry - 1,
                   dly_btn_w + g6 + dly_ed_w, kc_scale(app, 28), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_ADD_KEY), rx + c1w + c2w + 2 * g6, ry - 1, add_w, kc_scale(app, 28), TRUE);

        ry += kc_scale(app, 36);
        MoveWindow(kc_t4(app, IDC_MAC_MBTN_CB), rx, ry, c1w, kc_scale(app, 180), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_MACT_CB), rx + c1w + g6, ry, c2w, kc_scale(app, 120), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_ADD_MOU), rx + c1w + c2w + 2 * g6, ry - 1, add_w, kc_scale(app, 28), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_DLY_ED), rx + rw - dly_btn_w - g6 - dly_ed_w, ry, dly_ed_w, kc_scale(app, 26), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_ADD_DLY), rx + rw - dly_btn_w, ry - 1, dly_btn_w, kc_scale(app, 28), TRUE);
    } else {
        /* Playback & Bind sub-tab: spacious calm form */
        int fy = my + kc_scale(app, 58);
        int flw = kc_scale(app, 124);
        int fcb_w = kc_scale(app, 240);
        if (fcb_w > rw - flw - kc_scale(app, 10)) fcb_w = rw - flw - kc_scale(app, 10);

        MoveWindow(kc_t4(app, 963), rx, fy + kc_scale(app, 5), flw, kc_scale(app, 20), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_LOOP_CB), rx + flw + g6, fy, fcb_w, kc_scale(app, 160), TRUE);
        fy += kc_scale(app, 42);
        MoveWindow(kc_t4(app, 964), rx, fy + kc_scale(app, 5), flw, kc_scale(app, 20), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_LCNT_ED), rx + flw + g6, fy, kc_scale(app, 76), kc_scale(app, 28), TRUE);
        fy += kc_scale(app, 42);
        MoveWindow(kc_t4(app, 966), rx, fy + kc_scale(app, 5), flw, kc_scale(app, 20), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_DMODE_CB), rx + flw + g6, fy, kc_scale(app, 180), kc_scale(app, 120), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_FDLY_ED), rx + flw + g6 + kc_scale(app, 188), fy, kc_scale(app, 76), kc_scale(app, 28), TRUE);
        fy += kc_scale(app, 48);
        MoveWindow(kc_t4(app, 965), rx, fy + kc_scale(app, 5), flw, kc_scale(app, 20), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_TGT_CB), rx + flw + g6, fy, fcb_w, kc_scale(app, 200), TRUE);
    }
    kc_t4_apply_subtab_vis(app);
}

static void kc_t4_sync_mouse_action_enable(const kc_gui_app_t *app, bool have_m) {
    HWND cbm = kc_t4(app, IDC_MAC_MBTN_CB);
    int sm = (int)SendMessageW(cbm, CB_GETCURSEL, 0, 0);
    bool is_scroll = false;
    if (sm >= 0) {
        uint16_t val = (uint16_t)SendMessageW(cbm, CB_GETITEMDATA, (WPARAM)sm, 0);
        is_scroll = ((val & 0x100U) != 0U);
    }
    EnableWindow(kc_t4(app, IDC_MAC_MACT_CB), have_m && !is_scroll);
}

static void sync_history(kc_gui_app_t *a);
void kc_gui_macros_sync(kc_gui_app_t *app) {
    sync_history(app);
    InvalidateRect(kc_t4(app, IDC_SEG_T4_STEPS), NULL, FALSE);
    HWND lb = kc_t4(app, IDC_MAC_LIST);
    bool prev = app->suppressing_sync;
    app->suppressing_sync = true;
    SendMessageW(lb, LB_RESETCONTENT, 0, 0);
    for (uint8_t i = 0U; i < app->library.count; ++i) {
        wchar_t w[80], label[96];
        kc_gui_utf8_to_wide(app->library.macros[i].name, w, 80);
        _snwprintf(label, 96, L"%ls (%u)", w, (unsigned)app->library.macros[i].event_count);
        SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)label);
    }
    if (app->library.count == 0U) {
        app->selected_macro_idx = -1;
    } else if (app->selected_macro_idx < 0 || app->selected_macro_idx >= (int)app->library.count) {
        app->selected_macro_idx = 0;
    }
    if (app->selected_macro_idx >= 0) {
        SendMessageW(lb, LB_SETCURSEL, (WPARAM)app->selected_macro_idx, 0);
    }

    const kc_m7_macro_t *m = kc_cur_macro(app);
    bool have_m = (m != NULL);
    bool is_rep_cnt = have_m && (m->loop_mode == 0U);
    bool is_fixed = have_m && (m->fixed_delay_ms > 0U);
    if (have_m) {
        wchar_t nw[64], cw[16], dw[16];
        kc_gui_utf8_to_wide(m->name, nw, 64);
        SetWindowTextW(kc_t4(app, IDC_MAC_NAME_ED), nw);
        SendMessageW(kc_t4(app, IDC_MAC_LOOP_CB), CB_SETCURSEL, (WPARAM)m->loop_mode, 0);
        _snwprintf(cw, 16, L"%u", (unsigned)(m->loop_count ? m->loop_count : 1U));
        SetWindowTextW(kc_t4(app, IDC_MAC_LCNT_ED), cw);
        SendMessageW(kc_t4(app, IDC_MAC_DMODE_CB), CB_SETCURSEL, is_fixed ? 1 : 0, 0);
        _snwprintf(dw, 16, L"%u", (unsigned)(is_fixed ? m->fixed_delay_ms : 200U));
        SetWindowTextW(kc_t4(app, IDC_MAC_FDLY_ED), dw);
    } else {
        SetWindowTextW(kc_t4(app, IDC_MAC_NAME_ED), L"");
    }

    kc_t4_populate_steps(app, -1);

    EnableWindow(kc_t4(app, IDC_MAC_NAME_ED), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_RENAME), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_DELETE), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_KEY_CB), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_KACT_CB), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_ADD_KEY), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_MBTN_CB), have_m);
    kc_t4_sync_mouse_action_enable(app, have_m);
    EnableWindow(kc_t4(app, IDC_MAC_ADD_MOU), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_DLY_ED), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_SET_DELAY), have_m && !app->recording_macro);
    EnableWindow(kc_t4(app, IDC_MAC_ADD_DLY), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_RECORD), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_UP), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_DOWN), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_DEL_STEP), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_CLR_STEP), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_LOOP_CB), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_LCNT_ED), is_rep_cnt);
    EnableWindow(kc_t4(app, IDC_MAC_DMODE_CB), have_m);
    EnableWindow(kc_t4(app, IDC_MAC_FDLY_ED), is_fixed);
    EnableWindow(kc_t4(app, IDC_MAC_IMP_BTN), app->dev.online);
    EnableWindow(kc_t4(app, IDC_MAC_WRITE_DEV), app->dev.online && have_m && m->event_count > 0U);
    kc_t4_apply_subtab_vis(app);
    app->suppressing_sync = prev;
}

static void kc_t4_read_footer_into_macro(const kc_gui_app_t *app, kc_m7_macro_t *m) {
    if (!m) return;
    int lm = (int)SendMessageW(kc_t4(app, IDC_MAC_LOOP_CB), CB_GETCURSEL, 0, 0);
    m->loop_mode = (lm >= 0 && lm <= 3) ? (uint8_t)lm : 0U;

    wchar_t buf[16] = L"";
    GetWindowTextW(kc_t4(app, IDC_MAC_LCNT_ED), buf, 15);
    long lc = wcstol(buf, NULL, 10);
    if (lc < 1) lc = 1;
    if (lc > 100) lc = 100;
    m->loop_count = (uint16_t)lc;

    int dm = (int)SendMessageW(kc_t4(app, IDC_MAC_DMODE_CB), CB_GETCURSEL, 0, 0);
    if (dm == 1) {
        GetWindowTextW(kc_t4(app, IDC_MAC_FDLY_ED), buf, 15);
        long fd = wcstol(buf, NULL, 10);
        if (fd < 1) fd = 10;
        if (fd > 65535) fd = 65535;
        m->fixed_delay_ms = (uint16_t)fd;
    } else {
        m->fixed_delay_ms = 0U;
    }
}

void kc_gui_macros_flush_footer(kc_gui_app_t *app) {
    if (!app || !app->tab_pages[3]) return;
    kc_t4_read_footer_into_macro(app, kc_cur_macro(app));
}

static void kc_t4_stop_recording(kc_gui_app_t *app) {
    if (!app || !app->recording_macro) return;
    app->recording_macro = false;
    HWND rec_btn = kc_t4(app, IDC_MAC_RECORD);
    if (rec_btn) {
        SetWindowTextW(rec_btn, L"Record Keys");
    }
}

static void kc_t4_save_or_warn(kc_gui_app_t *app) {
    if (!kc_gui_save_library(&app->library)) {
        kc_pop_message(app ? app->hwnd : NULL,
                    L"Failed to save macro library to AppData.",
                    L"Macros not saved", MB_OK | MB_ICONWARNING);
    }
}

static bool kc_t4_append_event(kc_m7_macro_t *m, uint8_t kind, bool press, uint16_t val) {
    if (!m || m->event_count >= KC_M7_MAX_MACRO_EVENTS) {
        return false;
    }
    kc_m7_macro_event_t *ev = &m->events[m->event_count++];
    ev->kind = kind;
    ev->press = press;
    ev->value = val;
    return true;
}

bool kc_gui_macros_handle_record_key(kc_gui_app_t *app, UINT msg, WPARAM vk, LPARAM lparam) {
    if (!app || !app->recording_macro) {
        return false;
    }
    kc_m7_macro_t *m = kc_cur_macro(app);
    if (!m) {
        kc_t4_stop_recording(app);
        return false;
    }
    bool press = (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN);
    if (press && ((lparam & (1 << 30)) != 0)) {
        return true; /* Ignore OS auto-repeat while key is held */
    }
    if (vk == VK_ESCAPE && press) {
        kc_t4_stop_recording(app);
        kc_gui_set_status(app, L"Macro recording stopped (Esc).");
        kc_gui_macros_sync(app);
        return true;
    }
    bool ext = (lparam & (1 << 24)) != 0;
    UINT rvk = kc_gui_resolve_vk(vk, lparam);
    uint8_t hid = kc_m7_vk_to_hid((uint32_t)rvk, ext);
    if (hid == 0U) {
        return true;
    }

    if (m->fixed_delay_ms == 0U) {
        ULONGLONG now = GetTickCount64();
        if (app->last_rec_tick != 0ULL && m->event_count > 0U &&
            (uint32_t)m->event_count + 2U <= KC_M7_MAX_MACRO_EVENTS) {
            ULONGLONG dt = now - app->last_rec_tick;
            if (dt >= 5ULL) {
                if (dt > 60000ULL) dt = 60000ULL;
                kc_t4_append_event(m, KC_M7_MEV_DELAY, false, (uint16_t)dt);
            }
        }
        app->last_rec_tick = now;
    }

    if (!kc_t4_append_event(m, KC_M7_MEV_KEY, press, hid)) {
        kc_t4_stop_recording(app);
        kc_gui_set_status(app, L"Reached 200-event macro limit; recording stopped.");
        kc_gui_macros_sync(app);
        return true;
    }
    kc_t4_populate_steps(app, (int)m->event_count - 1);
    EnableWindow(kc_t4(app, IDC_MAC_WRITE_DEV), app->dev.online && m->event_count > 0U);
    return true;
}

void kc_gui_macros_on_device_macro_loaded(kc_gui_app_t *app, const kc_m7_macro_t *macro) {
    if (!app || !macro || macro->event_count == 0U) {
        return;
    }
    if (app->library.count >= KC_M7_MAX_MACROS) {
        kc_pop_message(app->hwnd, L"Macro library is full (32 macros max). Delete one first.",
                    L"Macro library is full", MB_OK | MB_ICONWARNING);
        return;
    }
    uint8_t idx = app->library.count++;
    app->library.macros[idx] = *macro;
    app->selected_macro_idx = (int)idx;
    kc_t4_save_or_warn(app);
}

static bool macro_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl) {
    (void)ctrl;
    if (!app || app->suppressing_sync) {
        return false;
    }

    if ((id == IDC_SEG_T4_STEPS || id == IDC_SEG_T4_PLAY) && code == BN_CLICKED) {
        int next = (id == IDC_SEG_T4_PLAY) ? 1 : 0;
        if (app->subtab_macros != next) {
            bool was_rec = app->recording_macro;
            kc_t4_stop_recording(app);
            kc_t4_read_footer_into_macro(app, kc_cur_macro(app));
            app->subtab_macros = next;
            RECT prc;
            GetClientRect(app->tab_pages[3], &prc);
            kc_gui_macros_layout(app, &prc);
            kc_gui_macros_sync(app);
            InvalidateRect(app->tab_pages[3], NULL, TRUE);
            if (was_rec) {
                kc_gui_set_status(app, L"Macro recording stopped.");
            }
            kc_gui_recover_hidden_focus(app);
        }
        return true;
    }

    if (id == IDC_MAC_LIST && code == LBN_SELCHANGE) {
        kc_t4_stop_recording(app);
        kc_t4_read_footer_into_macro(app, kc_cur_macro(app));
        int sel = (int)SendMessageW(kc_t4(app, IDC_MAC_LIST), LB_GETCURSEL, 0, 0);
        if (sel >= 0 && sel < (int)app->library.count) {
            app->selected_macro_idx = sel;
            kc_gui_macros_sync(app);
        }
        return true;
    }

    if (id == IDC_MAC_NEW && code == BN_CLICKED) {
        kc_t4_stop_recording(app);
        kc_t4_read_footer_into_macro(app, kc_cur_macro(app));
        if (app->library.count >= KC_M7_MAX_MACROS) {
            kc_pop_message(app->hwnd, L"Maximum 32 saved macros reached.", L"Macro library is full", MB_OK | MB_ICONWARNING);
            return true;
        }
        kc_m7_macro_t *m = &app->library.macros[app->library.count];
        memset(m, 0, sizeof(*m));
        snprintf(m->name, sizeof(m->name), "Macro %u", (unsigned)app->library.count + 1U);
        m->loop_count = 1U;
        app->selected_macro_idx = (int)app->library.count;
        app->library.count++;
        kc_t4_save_or_warn(app);
        kc_gui_macros_sync(app);
        return true;
    }

    if (id == IDC_MAC_RENAME && code == BN_CLICKED) {
        kc_m7_macro_t *m = kc_cur_macro(app);
        if (!m) return true;
        kc_t4_read_footer_into_macro(app, m);
        wchar_t raw[KC_M7_MACRO_NAME_CAP] = L"";
        GetWindowTextW(kc_t4(app, IDC_MAC_NAME_ED), raw, (int)KC_M7_MACRO_NAME_CAP);
        const wchar_t *p = raw;
        while (*p == L' ' || *p == L'\t') p++;
        wchar_t trimmed[KC_M7_MACRO_NAME_CAP];
        wcsncpy(trimmed, p, KC_M7_MACRO_NAME_CAP - 1U);
        trimmed[KC_M7_MACRO_NAME_CAP - 1U] = L'\0';
        size_t len = wcslen(trimmed);
        while (len > 0U && (trimmed[len - 1U] == L' ' || trimmed[len - 1U] == L'\t')) {
            trimmed[--len] = L'\0';
        }
        if (trimmed[0] == L'\0') {
            wchar_t orig_w[KC_M7_MACRO_NAME_CAP];
            kc_gui_utf8_to_wide(m->name, orig_w, KC_M7_MACRO_NAME_CAP);
            SetWindowTextW(kc_t4(app, IDC_MAC_NAME_ED), orig_w);
            kc_gui_set_status(app, L"Macro name cannot be empty.");
            return true;
        }
        kc_gui_wide_to_utf8(trimmed, m->name, sizeof(m->name));
        kc_t4_save_or_warn(app);
        kc_gui_macros_sync(app);
        return true;
    }

    if (id == IDC_MAC_DELETE && code == BN_CLICKED) {
        kc_t4_stop_recording(app);
        int idx = app->selected_macro_idx;
        if (idx < 0 || idx >= (int)app->library.count) return true;
        for (int i = idx; i + 1 < (int)app->library.count; ++i) {
            app->library.macros[i] = app->library.macros[i + 1];
        }
        app->library.count--;
        if (app->selected_macro_idx >= (int)app->library.count) {
            app->selected_macro_idx = (int)app->library.count - 1;
        }
        kc_t4_save_or_warn(app);
        kc_gui_macros_sync(app);
        return true;
    }

    if (id == IDC_MAC_IMP_BTN && code == BN_CLICKED) {
        kc_t4_stop_recording(app);
        HWND cb = kc_t4(app, IDC_MAC_IMP_CB);
        int sel = (int)SendMessageW(cb, CB_GETCURSEL, 0, 0);
        if (sel >= 0) {
            uint8_t hw = (uint8_t)SendMessageW(cb, CB_GETITEMDATA, (WPARAM)sel, 0);
            kc_gui_job_t job;
            memset(&job, 0, sizeof(job));
            job.kind = KC_JOB_READ_MACRO;
            job.u8_arg = hw;
            kc_gui_enqueue_job(app, &job, L"Importing macro from mouse...");
        }
        return true;
    }

    if (id == IDC_MAC_ADD_KEY && code == BN_CLICKED) {
        kc_m7_macro_t *m = kc_cur_macro(app);
        if (!m) return true;
        kc_t4_read_footer_into_macro(app, m);
        HWND cbk = kc_t4(app, IDC_MAC_KEY_CB);
        int sk = (int)SendMessageW(cbk, CB_GETCURSEL, 0, 0);
        if (sk < 0) return true;
        uint8_t hid = (uint8_t)SendMessageW(cbk, CB_GETITEMDATA, (WPARAM)sk, 0);
        int act = (int)SendMessageW(kc_t4(app, IDC_MAC_KACT_CB), CB_GETCURSEL, 0, 0);
        uint32_t needed = (act == 0) ? 2U : 1U;
        if ((uint32_t)m->event_count + needed > KC_M7_MAX_MACRO_EVENTS) {
            kc_pop_message(app->hwnd, L"Not enough space in macro (200-event hardware limit).",
                        L"Macro is full", MB_OK | MB_ICONWARNING);
            return true;
        }
        if (act == 0) {
            kc_t4_append_event(m, KC_M7_MEV_KEY, true, hid);
            kc_t4_append_event(m, KC_M7_MEV_KEY, false, hid);
        } else {
            kc_t4_append_event(m, KC_M7_MEV_KEY, (act == 1), hid);
        }
        kc_gui_macros_sync(app);
        return true;
    }

    if (id == IDC_MAC_MBTN_CB && code == CBN_SELCHANGE) {
        kc_t4_sync_mouse_action_enable(app, kc_cur_macro(app) != NULL);
        return true;
    }

    if (id == IDC_MAC_ADD_MOU && code == BN_CLICKED) {
        kc_m7_macro_t *m = kc_cur_macro(app);
        if (!m) return true;
        kc_t4_read_footer_into_macro(app, m);
        HWND cbm = kc_t4(app, IDC_MAC_MBTN_CB);
        int sm = (int)SendMessageW(cbm, CB_GETCURSEL, 0, 0);
        if (sm < 0) return true;
        uint16_t val = (uint16_t)SendMessageW(cbm, CB_GETITEMDATA, (WPARAM)sm, 0);
        if ((val & 0x100U) != 0U) {
            if ((uint32_t)m->event_count + 1U > KC_M7_MAX_MACRO_EVENTS) {
                kc_pop_message(app->hwnd, L"Macro has reached the 200-event hardware limit.",
                            L"Macro is full", MB_OK | MB_ICONWARNING);
                return true;
            }
            kc_t4_append_event(m, KC_M7_MEV_MOUSE_SCROLL, true, (uint16_t)(val & 1U));
        } else {
            int act = (int)SendMessageW(kc_t4(app, IDC_MAC_MACT_CB), CB_GETCURSEL, 0, 0);
            uint32_t needed = (act == 0) ? 2U : 1U;
            if ((uint32_t)m->event_count + needed > KC_M7_MAX_MACRO_EVENTS) {
                kc_pop_message(app->hwnd, L"Not enough space in macro (200-event hardware limit).",
                            L"Macro is full", MB_OK | MB_ICONWARNING);
                return true;
            }
            if (act == 0) {
                kc_t4_append_event(m, KC_M7_MEV_MOUSE_BTN, true, val);
                kc_t4_append_event(m, KC_M7_MEV_MOUSE_BTN, false, val);
            } else {
                kc_t4_append_event(m, KC_M7_MEV_MOUSE_BTN, (act == 1), val);
            }
        }
        kc_gui_macros_sync(app);
        return true;
    }

    if (id == IDC_MAC_SET_DELAY && code == BN_CLICKED) {
        kc_m7_macro_t *m = kc_cur_macro(app);
        int row = kc_t4_selected_step(app);
        if (!m || row < 0 || row >= m->event_count || m->events[row].kind != KC_M7_MEV_DELAY) {
            kc_gui_set_status(app, L"Select a delay in the timeline, enter milliseconds, then choose Set delay.");
            return true;
        }
        BOOL ok;
        UINT ms = GetDlgItemInt(app->tab_pages[3], IDC_MAC_DLY_ED, &ok, FALSE);
        if (!ok || ms < 1 || ms > 60000) {
            kc_gui_set_status(app, L"Delay must be between 1 and 60000 ms.");
            return true;
        }
        m->events[row].value = (uint16_t)ms;
        kc_t4_populate_steps(app, row);
        return true;
    }
    if (id == IDC_MAC_ADD_DLY && code == BN_CLICKED) {
        kc_m7_macro_t *m = kc_cur_macro(app);
        if (!m) return true;
        kc_t4_read_footer_into_macro(app, m);
        if ((uint32_t)m->event_count + 1U > KC_M7_MAX_MACRO_EVENTS) {
            kc_pop_message(app->hwnd, L"Macro has reached the 200-event hardware limit.",
                        L"Macro is full", MB_OK | MB_ICONWARNING);
            return true;
        }
        wchar_t dbuf[16] = L"";
        GetWindowTextW(kc_t4(app, IDC_MAC_DLY_ED), dbuf, 15);
        long ms = wcstol(dbuf, NULL, 10);
        if (ms < 1) ms = 10;
        if (ms > 60000) ms = 60000;
        kc_t4_append_event(m, KC_M7_MEV_DELAY, false, (uint16_t)ms);
        kc_gui_macros_sync(app);
        return true;
    }

    if (id == IDC_MAC_RECORD && code == BN_CLICKED) {
        kc_m7_macro_t *m = kc_cur_macro(app);
        if (!m) return true;
        kc_t4_read_footer_into_macro(app, m);
        app->recording_macro = !app->recording_macro;
        app->last_rec_tick = 0ULL;
        SetWindowTextW(kc_t4(app, IDC_MAC_RECORD), app->recording_macro ? L"Stop Recording" : L"Record Keys");
        kc_gui_set_status(app, app->recording_macro
                          ? L"Recording keyboard events (press Esc to stop)..."
                          : L"Macro recording stopped.");
        SetFocus(app->hwnd);
        return true;
    }

    if ((id == IDC_MAC_UP || id == IDC_MAC_DOWN) && code == BN_CLICKED) {
        kc_m7_macro_t *m = kc_cur_macro(app);
        int row = kc_t4_selected_step(app);
        if (!m || row < 0 || row >= (int)m->event_count) return true;
        kc_t4_read_footer_into_macro(app, m);
        int target = (id == IDC_MAC_UP) ? (row - 1) : (row + 1);
        if (target < 0 || target >= (int)m->event_count) return true;
        if (kc_macro_move(m, (unsigned)row, (unsigned)target)) {
            kc_t4_populate_steps(app, target);
            report_move(app, m, target);
        }
        return true;
    }

    if (id == IDC_MAC_DEL_STEP && code == BN_CLICKED) {
        kc_m7_macro_t *m = kc_cur_macro(app);
        int row = kc_t4_selected_step(app);
        if (!m || row < 0 || row >= (int)m->event_count) return true;
        kc_t4_read_footer_into_macro(app, m);
        for (int i = row; i + 1 < (int)m->event_count; ++i) {
            m->events[i] = m->events[i + 1];
        }
        m->event_count--;
        int next_sel = (row < (int)m->event_count) ? row : ((int)m->event_count - 1);
        kc_gui_macros_sync(app);
        if (next_sel >= 0) {
            HWND lv = kc_t4(app, IDC_MAC_STEPS);
            ListView_SetItemState(lv, next_sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            ListView_EnsureVisible(lv, next_sel, FALSE);
        }
        return true;
    }

    if (id == IDC_MAC_CLR_STEP && code == BN_CLICKED) {
        kc_t4_stop_recording(app);
        kc_m7_macro_t *m = kc_cur_macro(app);
        if (!m) return true;
        kc_t4_read_footer_into_macro(app, m);
        m->event_count = 0U;
        kc_gui_macros_sync(app);
        return true;
    }

    if (id == IDC_MAC_LOOP_CB && code == CBN_SELCHANGE) {
        int lm = (int)SendMessageW(kc_t4(app, IDC_MAC_LOOP_CB), CB_GETCURSEL, 0, 0);
        EnableWindow(kc_t4(app, IDC_MAC_LCNT_ED), lm == 0);
        kc_t4_read_footer_into_macro(app, kc_cur_macro(app));
        return true;
    }

    if (id == IDC_MAC_DMODE_CB && code == CBN_SELCHANGE) {
        int dm = (int)SendMessageW(kc_t4(app, IDC_MAC_DMODE_CB), CB_GETCURSEL, 0, 0);
        EnableWindow(kc_t4(app, IDC_MAC_FDLY_ED), (dm == 1));
        kc_t4_read_footer_into_macro(app, kc_cur_macro(app));
        return true;
    }

    if ((id == IDC_MAC_LCNT_ED || id == IDC_MAC_FDLY_ED) && code == EN_KILLFOCUS) {
        kc_t4_read_footer_into_macro(app, kc_cur_macro(app));
        return true;
    }

    if (id == IDC_MAC_SAVE_LIB && code == BN_CLICKED) {
        kc_m7_macro_t *m = kc_cur_macro(app);
        if (m) {
            kc_t4_read_footer_into_macro(app, m);
        }
        if (kc_gui_save_library(&app->library)) {
            kc_gui_set_status(app, L"Macro library saved locally.");
        } else {
            kc_gui_set_status(app, L"Failed to save macro library.");
            kc_pop_message(app->hwnd, L"Failed to save macro library to AppData.",
                        L"Macros not saved", MB_OK | MB_ICONWARNING);
        }
        return true;
    }

    if (id == IDC_MAC_EXP_PACK && code == BN_CLICKED) {
        kc_m7_macro_t *m = kc_cur_macro(app);
        if (m) {
            kc_t4_read_footer_into_macro(app, m);
        }
        if (kc_gui_export_macro_pack_dialog(app->hwnd, &app->library)) {
            kc_gui_set_status(app, L"Macro pack exported to JSON.");
        }
        return true;
    }

    if (id == IDC_MAC_IMP_PACK && code == BN_CLICKED) {
        kc_m7_macro_pack_t *pack = (kc_m7_macro_pack_t *)calloc(1U, sizeof(kc_m7_macro_pack_t));
        if (!pack) return true;
        if (kc_gui_import_macro_pack_dialog(app->hwnd, pack)) {
            size_t added = 0U;
            int first_added = -1;
            for (uint8_t i = 0U; i < pack->count && app->library.count < KC_M7_MAX_MACROS; ++i) {
                kc_m7_macro_t tmp = pack->macros[i];
                bool dup = false;
                for (uint8_t e = 0U; e < app->library.count; ++e) {
                    if (_stricmp(app->library.macros[e].name, tmp.name) == 0) {
                        dup = true;
                        break;
                    }
                }
                if (dup) {
                    char base[KC_M7_MACRO_NAME_CAP];
                    snprintf(base, sizeof(base), "%s", tmp.name);
                    snprintf(tmp.name, sizeof(tmp.name), "%.20s (Pack)", base);
                }
                int idx = (int)app->library.count;
                app->library.macros[app->library.count++] = tmp;
                if (first_added < 0) first_added = idx;
                added++;
            }
            if (added > 0U) {
                app->selected_macro_idx = first_added;
                (void)kc_gui_save_library(&app->library);
                kc_gui_macros_sync(app);
                wchar_t msg[96];
                _snwprintf(msg, 96, L"Imported %u macro(s) into local library.", (unsigned)added);
                msg[95] = L'\0';
                kc_gui_set_status(app, msg);
            } else {
                kc_pop_message(app->hwnd, L"Macro library is full (max 32 macros).",
                            L"Macro library is full", MB_OK | MB_ICONWARNING);
            }
        }
        free(pack);
        return true;
    }

    if (id == IDC_MAC_WRITE_DEV && code == BN_CLICKED) {
        kc_t4_stop_recording(app);
        kc_m7_macro_t *m = kc_cur_macro(app);
        if (!m || m->event_count == 0U) {
            kc_pop_message(app->hwnd, L"Add at least one action to the macro first.",
                        L"Macro is empty", MB_OK | MB_ICONWARNING);
            return true;
        }
        kc_t4_read_footer_into_macro(app, m);
        kc_t4_save_or_warn(app);

        HWND cbt = kc_t4(app, IDC_MAC_TGT_CB);
        int st = (int)SendMessageW(cbt, CB_GETCURSEL, 0, 0);
        uint8_t hw = (st >= 0) ? (uint8_t)SendMessageW(cbt, CB_GETITEMDATA, (WPARAM)st, 0) : 7U;
        if (!kc_gui_confirm_left_click_change(app, hw, false)) {
            return true;
        }

        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        if (!kc_m7_prepare_macro_for_tx(m, &job.macro)) {
            kc_pop_message(app->hwnd, L"Fixed interval macros require at least one key or mouse action.",
                        L"Macro has no actions", MB_OK | MB_ICONWARNING);
            return true;
        }
        job.kind = KC_JOB_WRITE_MACRO;
        job.u8_arg = hw;
        kc_gui_enqueue_job(app, &job, L"Writing macro to mouse button...");
        return true;
    }

    return false;
}

/* Snapshot the selected macro. Never roll back other library changes. */
static kc_m7_macro_t history[33], preview;
static int cursor, end, owner = -1, preview_row = -1;
static void sync_history(kc_gui_app_t *a) {
    bool available = !a->recording_macro && owner >= 0 && owner == a->selected_macro_idx;
    EnableWindow(kc_t4(a, IDC_MAC_UNDO), available && cursor > 0);
    EnableWindow(kc_t4(a, IDC_MAC_REDO), available && cursor < end);
}
static void checkpoint(int idx, const kc_m7_macro_t *m) {
    if (!m || owner != idx || memcmp(m, &history[cursor], sizeof(*m))) {
        owner = idx;
        end = cursor = 0;
        if (m) history[0] = *m;
    }
}
static void push_edit(const kc_m7_macro_t *m) {
    if (!m || !memcmp(m, &history[cursor], sizeof(*m))) return;
    if (cursor == 32) {
        memmove(history, history + 1, 32 * sizeof(*m));
        --cursor;
    }
    history[++cursor] = *m;
    end = cursor;
}
/* However far a step is dragged, the drop is one edit with one undo. */
static void drop_step(kc_gui_app_t *app, int from, int to) {
    kc_m7_macro_t *m = kc_cur_macro(app);
    if (!m || app->recording_macro || from < 0 || to < 0) return;
    checkpoint(app->selected_macro_idx, m);
    kc_t4_read_footer_into_macro(app, m);
    if (!kc_macro_move(m, (unsigned)from, (unsigned)to)) return;
    push_edit(m);
    preview_row = -1;
    KillTimer(app->hwnd, 4340);
    kc_t4_populate_steps(app, to);
    sync_history(app);
    report_move(app, m, to);
}
bool kc_gui_macros_handle_command(kc_gui_app_t *a, WORD id, WORD code, HWND ctrl) {
    if (a->suppressing_sync || a->active_tab != 3) return macro_command(a, id, code, ctrl);
    if ((id == IDC_MAC_UNDO || id == IDC_MAC_REDO) && code == BN_CLICKED) {
        kc_gui_macro_action(a, id == IDC_MAC_UNDO ? 'Z' : 'Y');
        return true;
    }
    int idx = a->selected_macro_idx;
    bool recording = a->recording_macro;
    if (!recording) checkpoint(idx, kc_cur_macro(a));
    kc_m7_macro_t *before = kc_cur_macro(a);
    int count = before ? before->event_count : 0;
    int selected = kc_t4_selected_step(a);
    bool handled = macro_command(a, id, code, ctrl);
    if (handled && !recording && before && before == kc_cur_macro(a) &&
        (id == IDC_MAC_ADD_DLY || id == IDC_MAC_ADD_KEY || id == IDC_MAC_ADD_MOU) &&
        before->event_count > count) {
        int insert = selected < 0 || selected >= count ? count : selected + 1;
        int added = before->event_count - count;
        if (insert < count && added <= 2) {
            kc_m7_macro_event_t block[2];
            memcpy(block, before->events + count, added * sizeof(*block));
            memmove(before->events + insert + added, before->events + insert, (count - insert) * sizeof(*block));
            memcpy(before->events + insert, block, added * sizeof(*block));
        }
        kc_t4_populate_steps(a, insert + added - 1);
        kc_gui_set_status(a, L"Step inserted. Select a row to insert after it, or a delay to change its duration.");
    }
    if (handled && !a->recording_macro) {
        if (idx != a->selected_macro_idx || id == IDC_MAC_DELETE || id == IDC_MAC_NEW)
            owner = -1;
        else
            push_edit(kc_cur_macro(a));
        preview_row = -1;
        KillTimer(a->hwnd, 4340);
    }
    if (handled) sync_history(a);
    return handled;
}
void kc_gui_macro_preview_tick(kc_gui_app_t *a) {
    KillTimer(a->hwnd, 4340);
    if (preview_row < 0 || a->active_tab != 3 || a->recording_macro || a->subtab_macros != 0) {
        preview_row = -1;
        return;
    }
    HWND list = kc_t4(a, IDC_MAC_STEPS);
    while (preview_row < preview.event_count) {
        int row = preview_row++;
        const kc_m7_macro_event_t *ev = &preview.events[row];
        if (preview.fixed_delay_ms && ev->kind == KC_M7_MEV_DELAY) continue;
        ListView_SetItemState(list, -1, 0, LVIS_SELECTED);
        ListView_SetItemState(list, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(list, row, FALSE);
        UINT delay = ev->kind == KC_M7_MEV_DELAY ? ev->value : preview.fixed_delay_ms;
        SetTimer(a->hwnd, 4340, delay ? delay : 16, NULL);
        return;
    }
    preview_row = -1;
    kc_gui_set_status(a, L"Preview finished.");
}
void kc_gui_macro_action(kc_gui_app_t *a, WPARAM key) {
    kc_m7_macro_t *m = kc_cur_macro(a);
    if (!m || a->recording_macro || (key == 'P' && !m->event_count)) {
        if (key == 'P') kc_gui_set_status(a, L"Finish recording or add a step to preview timing.");
        return;
    }
    if (key == 'P' && a->subtab_macros != 0) {
        SendMessageW(a->hwnd, WM_COMMAND, IDC_SEG_T4_STEPS, 0);
        m = kc_cur_macro(a);
        if (!m) return;
    }
    bool playing = preview_row >= 0;
    KillTimer(a->hwnd, 4340);
    preview_row = -1;
    if (key == 'P') {
        if (playing || a->subtab_macros != 0) {
            kc_gui_set_status(a, L"Preview stopped.");
            return;
        }
        preview = *m;
        preview_row = 0;
        kc_gui_set_status(a, L"Visual preview only. Press Ctrl+P to stop.");
        kc_gui_macro_preview_tick(a);
        return;
    }
    checkpoint(a->selected_macro_idx, m);
    if ((key == 'Z' && !cursor) || (key == 'Y' && cursor >= end)) return;
    cursor += key == 'Z' ? -1 : 1;
    *m = history[cursor];
    kc_gui_macros_sync(a);
    kc_gui_set_status(a, key == 'Z' ? L"Undid macro edit." : L"Redid macro edit.");
}

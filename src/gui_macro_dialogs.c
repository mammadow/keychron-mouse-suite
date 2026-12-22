/* Dialogs of the macro editor: change one step, type text, change delays. */
#include "gui_dialogs.h"
#include "gui_macros.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

enum { FIELD = 100, NUMBER, UNIT, TOP = KC_POP_HEADER + 6 };

static void numbers_only(HWND edit, unsigned value) {
    wchar_t text[16];
    swprintf(text, 16, L"%u", value);
    SetWindowTextW(edit, text);
    SendMessageW(edit, EM_SETLIMITTEXT, 5, 0);
    SendMessageW(edit, EM_SETSEL, 0, -1);
}

static HWND number_field(kc_gui_app_t *a, HWND dlg, int x, int y, int w, int id) {
    return kc_dialog_add(a, dlg, L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL, x, y, w, 28, id,
                         false);
}

static void two_buttons(kc_gui_app_t *a, HWND dlg, const wchar_t *accept, int width, int y) {
    kc_dialog_button(a, dlg, accept, width - KC_POP_PAD - 92 - 8 - 112, y, 112, 32, IDOK, KC_BTN_PRIMARY);
    kc_dialog_button(a, dlg, L"Cancel", width - KC_POP_PAD - 92, y, 92, 32, IDCANCEL, KC_BTN_SECONDARY);
}

/* ============================================================================
 * One step
 * ========================================================================== */

typedef struct {
    kc_gui_app_t *app;
    kc_m7_macro_event_t step;
    wchar_t subtitle[96];
    uint16_t value;
    bool ok;
} step_state;

static void fill_choices(HWND box, const kc_m7_macro_event_t *step) {
    bool button = step->kind == KC_M7_MEV_MOUSE_BTN;
    for (unsigned i = 0; i < (button ? 5U : 2U); ++i) {
        kc_m7_macro_event_t e = *step;
        wchar_t name[48];
        e.value = (uint16_t)(button ? 1U << i : 1U - i);
        kc_macro_step_name(&e, name, 48);
        name[0] = (wchar_t)(UINT_PTR)CharUpperW((LPWSTR)(UINT_PTR)name[0]);
        int row = (int)SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)name);
        SendMessageW(box, CB_SETITEMDATA, (WPARAM)row, (LPARAM)e.value);
        if (e.value == step->value) SendMessageW(box, CB_SETCURSEL, (WPARAM)row, 0);
    }
}

static INT_PTR CALLBACK step_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    step_state *s = (step_state *)GetWindowLongPtrW(dlg, DWLP_USER);
    INT_PTR ret = 0;
    enum { WIDTH = 380 };
    if (msg == WM_INITDIALOG) {
        s = (step_state *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)s);
        kc_dialog_place(s->app, dlg, WIDTH, 166);
        HWND field;
        if (s->step.kind == KC_M7_MEV_DELAY) {
            kc_dialog_add(s->app, dlg, L"STATIC", L"Length in milliseconds", SS_LEFT | SS_CENTERIMAGE, KC_POP_PAD, TOP, 200, 28, UNIT,
                          false);
            field = number_field(s->app, dlg, WIDTH - KC_POP_PAD - 110, TOP, 110, FIELD);
            numbers_only(field, s->step.value);
        } else {
            field = kc_dialog_add(s->app, dlg, L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | KC_COMBO_STYLE, KC_POP_PAD, TOP,
                                  WIDTH - 2 * KC_POP_PAD, 320, FIELD, false);
            kc_name_control(field, L"Mouse action");
            fill_choices(field, &s->step);
        }
        two_buttons(s->app, dlg, L"Change", WIDTH, 114);
        SetFocus(field);
        return FALSE;
    }
    if (!s) return FALSE;
    if (kc_dialog_base(s->app, dlg, msg, wp, lp, &ret)) return ret;
    if (msg == WM_PAINT) {
        kc_dialog_paint(s->app, dlg, s->step.kind == KC_M7_MEV_DELAY ? KC_GLYPH_CLOCK : KC_GLYPH_EDIT, s->subtitle, NULL, 0);
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL)) {
        EndDialog(dlg, 0);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == IDOK) {
        HWND field = GetDlgItem(dlg, FIELD);
        if (s->step.kind == KC_M7_MEV_DELAY) {
            BOOL read = FALSE;
            UINT ms = GetDlgItemInt(dlg, FIELD, &read, FALSE);
            if (!read || ms < 1 || ms > KC_DELAY_MOST) {
                MessageBeep(MB_ICONWARNING);
                SetFocus(field);
                SendMessageW(field, EM_SETSEL, 0, -1);
                return TRUE;
            }
            s->value = (uint16_t)ms;
        } else {
            LRESULT row = SendMessageW(field, CB_GETCURSEL, 0, 0);
            if (row < 0) return TRUE;
            s->value = (uint16_t)SendMessageW(field, CB_GETITEMDATA, (WPARAM)row, 0);
        }
        s->ok = true;
        EndDialog(dlg, 1);
        return TRUE;
    }
    return FALSE;
}

bool kc_macro_ask_step(kc_gui_app_t *app, const kc_m7_macro_event_t *step, unsigned picked, bool paired, uint16_t *value) {
    if (!app || app->modal_depth > 0) return false;
    if (step->kind == KC_M7_MEV_KEY) {
        uint8_t hid = (uint8_t)step->value;
        if (!kc_pick_key(app, L"Change key", paired ? L"Changes the press and its release." : L"Changes this step only.", 0, &hid))
            return false;
        *value = hid;
        return true;
    }
    step_state s = {.app = app, .step = *step};
    if (step->kind == KC_M7_MEV_DELAY && picked > 1)
        swprintf(s.subtitle, 96, L"Sets %u delays, from 1 to %d ms", picked, KC_DELAY_MOST);
    else if (step->kind == KC_M7_MEV_DELAY) swprintf(s.subtitle, 96, L"From 1 to %d ms", KC_DELAY_MOST);
    else if (step->kind == KC_M7_MEV_MOUSE_SCROLL) wcscpy(s.subtitle, L"Choose the direction");
    else wcscpy(s.subtitle, paired ? L"Changes the press and its release" : L"Changes this step only");
    kc_dialog_run(app, step->kind == KC_M7_MEV_DELAY ? L"Change delay" : L"Change step", step_proc, &s);
    if (s.ok) *value = s.value;
    return s.ok;
}

/* ============================================================================
 * Typing text
 * ========================================================================== */

typedef struct {
    kc_gui_app_t *app;
    unsigned room, count;
    uint16_t fixed;
    kc_m7_macro_event_t *out;
    wchar_t text[KC_STEPS + 1], say[128];
    bool warn;
} type_state;
static unsigned type_pause = 10;

/* The key that types c on this layout, found by its position like the mouse will send it. */
static bool char_key(wchar_t c, HKL layout, kc_macro_char *key) {
    SHORT found = VkKeyScanExW(c, layout);
    if (found == -1) return false;
    unsigned mods = (unsigned)HIBYTE(found);
    if (mods > 7U || ((mods & 6U) != 0U && (mods & 6U) != 6U)) return false; /* typed with Ctrl or Alt alone */
    UINT scan = MapVirtualKeyExW(LOBYTE(found), MAPVK_VK_TO_VSC_EX, layout);
    key->hid = kc_scan_to_hid(scan & 0xFFU, (scan & 0xFF00U) == 0xE000U);
    key->shift = (mods & 1U) != 0U;
    key->altgr = (mods & 6U) == 6U;
    return key->hid != 0;
}

static void type_update(HWND dlg, type_state *s) {
    kc_macro_char keys[KC_STEPS];
    HKL layout = GetKeyboardLayout(0);
    BOOL read = FALSE;
    UINT pause = GetDlgItemInt(dlg, NUMBER, &read, FALSE);
    GetDlgItemTextW(dlg, FIELD, s->text, KC_STEPS + 1);
    unsigned n = (unsigned)wcslen(s->text);
    s->count = 0;
    s->warn = true;
    if (!read) pause = 0;
    unsigned i = 0;
    while (i < n && char_key(s->text[i], layout, &keys[i])) ++i;
    if (i < n) {
        swprintf(s->say, 128, L"Your keyboard layout has no single key for \x201C%lc\x201D.", (wint_t)s->text[i]);
    } else if (pause > KC_DELAY_MOST) {
        swprintf(s->say, 128, L"The pause can be up to %d ms.", KC_DELAY_MOST);
    } else {
        int made = kc_macro_type(keys, n, (uint16_t)(s->fixed ? 0U : pause), s->out, s->room);
        if (made < 0) {
            swprintf(s->say, 128, L"Too long. This macro has room for %u more steps.", s->room);
        } else {
            kc_m7_macro_t m = {.event_count = (uint16_t)made, .fixed_delay_ms = s->fixed};
            wchar_t length[32];
            memcpy(m.events, s->out, (size_t)made * sizeof(*s->out));
            kc_macro_length(kc_macro_times(&m, NULL), length, 32);
            if (made) swprintf(s->say, 128, L"Adds %d of %u free steps, %ls", made, s->room, length);
            else swprintf(s->say, 128, L"Works with the keyboard layout you use now.");
            s->count = (unsigned)made;
            s->warn = false;
        }
    }
    EnableWindow(GetDlgItem(dlg, IDOK), s->count > 0);
    SetWindowTextW(GetDlgItem(dlg, UNIT), s->say);
}

static INT_PTR CALLBACK type_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    type_state *s = (type_state *)GetWindowLongPtrW(dlg, DWLP_USER);
    INT_PTR ret = 0;
    enum { WIDTH = 480 };
    if (msg == WM_INITDIALOG) {
        s = (type_state *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)s);
        kc_dialog_place(s->app, dlg, WIDTH, 236);
        HWND edit = kc_dialog_add(s->app, dlg, L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, KC_POP_PAD, TOP,
                                  WIDTH - 2 * KC_POP_PAD, 28, FIELD, false);
        kc_name_control(edit, L"Text to type");
        SendMessageW(edit, EM_SETLIMITTEXT, KC_STEPS, 0);
        SendMessageW(edit, EM_SETCUEBANNER, TRUE, (LPARAM)L"Text to type");
        kc_dialog_add(s->app, dlg, L"STATIC", L"Pause after each key (ms)", SS_LEFT | SS_CENTERIMAGE, KC_POP_PAD, TOP + 40, 200, 28, 0,
                      false);
        HWND pause = number_field(s->app, dlg, KC_POP_PAD + 204, TOP + 40, 72, NUMBER);
        numbers_only(pause, s->fixed ? s->fixed : type_pause);
        EnableWindow(pause, !s->fixed);
        kc_dialog_add(s->app, dlg, L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX, KC_POP_PAD, TOP + 76, WIDTH - 2 * KC_POP_PAD, 22,
                      UNIT, false);
        two_buttons(s->app, dlg, L"Add steps", WIDTH, 184);
        type_update(dlg, s);
        SetFocus(edit);
        return FALSE;
    }
    if (!s) return FALSE;
    if (msg == WM_CTLCOLORSTATIC && s->warn && (HWND)lp == GetDlgItem(dlg, UNIT)) {
        SetBkColor((HDC)wp, s->app->theme.bg_canvas);
        SetTextColor((HDC)wp, s->app->theme.warning);
        return (INT_PTR)s->app->theme.br_canvas;
    }
    if (kc_dialog_base(s->app, dlg, msg, wp, lp, &ret)) return ret;
    if (msg == WM_PAINT) {
        kc_dialog_paint(s->app, dlg, KC_GLYPH_EDIT, s->fixed ? L"The fixed interval of this macro sets the pause" : L"Each character becomes a key press and a release",
                        NULL, 0);
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL)) {
        s->count = 0;
        EndDialog(dlg, 0);
        return TRUE;
    }
    if (msg == WM_COMMAND && HIWORD(wp) == EN_CHANGE && GetDlgItem(dlg, IDOK)) {
        type_update(dlg, s);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == IDOK) {
        if (!s->count) {
            MessageBeep(MB_ICONWARNING);
            SetFocus(GetDlgItem(dlg, FIELD));
            return TRUE;
        }
        if (!s->fixed) type_pause = GetDlgItemInt(dlg, NUMBER, NULL, FALSE);
        EndDialog(dlg, 1);
        return TRUE;
    }
    return FALSE;
}

unsigned kc_macro_ask_text(kc_gui_app_t *app, unsigned room, uint16_t fixed_ms, kc_m7_macro_event_t out[KC_STEPS]) {
    if (!app || app->modal_depth > 0) return 0;
    type_state s = {.app = app, .room = room < KC_STEPS ? room : KC_STEPS, .fixed = fixed_ms, .out = out};
    kc_dialog_run(app, L"Type text", type_proc, &s);
    return s.count;
}

/* ============================================================================
 * Delays
 * ========================================================================== */

typedef struct {
    kc_gui_app_t *app;
    const kc_m7_macro_t *m;
    const bool *picked;
    unsigned delays, value;
    kc_delay_change change;
    wchar_t subtitle[96];
    bool ok;
} delay_state;
static const struct {
    const wchar_t *name, *unit;
    unsigned value, least, most;
} delay_kinds[] = {{L"Set delays to", L"ms", 50, 1, KC_DELAY_MOST},
                   {L"Scale delays to", L"%", 50, 1, 1000},
                   {L"Limit delays to", L"ms", 100, 1, KC_DELAY_MOST},
                   {L"Remove delays", L"", 0, 0, 0}};

static void delay_update(HWND dlg, delay_state *s) {
    BOOL read = FALSE;
    LRESULT row = SendMessageW(GetDlgItem(dlg, FIELD), CB_GETCURSEL, 0, 0);
    s->change = (kc_delay_change)(row < 0 ? 0 : row);
    s->value = GetDlgItemInt(dlg, NUMBER, &read, FALSE);
    bool fits = s->change == KC_DELAY_REMOVE ||
                (read && s->value >= delay_kinds[s->change].least && s->value <= delay_kinds[s->change].most);
    wchar_t was[32], now[32], say[128];
    kc_m7_macro_t m = *s->m;
    kc_macro_length(kc_macro_times(&m, NULL), was, 32);
    unsigned changed = fits ? kc_macro_retime(&m, s->picked, s->change, s->value) : 0;
    kc_macro_length(kc_macro_times(&m, NULL), now, 32);
    if (!fits) swprintf(say, 128, L"Enter %u to %u.", delay_kinds[s->change].least, delay_kinds[s->change].most);
    else if (!changed) swprintf(say, 128, L"Nothing changes. The macro takes %ls.", was);
    else swprintf(say, 128, L"Changes %u of %u. The macro takes %ls instead of %ls.", changed, s->delays, now, was);
    SetDlgItemTextW(dlg, UNIT + 1, say);
    SetDlgItemTextW(dlg, UNIT, delay_kinds[s->change].unit);
    EnableWindow(GetDlgItem(dlg, NUMBER), s->change != KC_DELAY_REMOVE);
    EnableWindow(GetDlgItem(dlg, IDOK), changed > 0);
}

static INT_PTR CALLBACK delay_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    delay_state *s = (delay_state *)GetWindowLongPtrW(dlg, DWLP_USER);
    INT_PTR ret = 0;
    enum { WIDTH = 440 };
    if (msg == WM_INITDIALOG) {
        s = (delay_state *)lp;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)s);
        kc_dialog_place(s->app, dlg, WIDTH, 196);
        HWND box = kc_dialog_add(s->app, dlg, L"COMBOBOX", L"", WS_TABSTOP | KC_COMBO_STYLE, KC_POP_PAD, TOP, 230, 200, FIELD, false);
        kc_name_control(box, L"Change");
        for (int i = 0; i < 4; ++i) SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)delay_kinds[i].name);
        SendMessageW(box, CB_SETCURSEL, 0, 0);
        HWND edit = number_field(s->app, dlg, KC_POP_PAD + 240, TOP, 92, NUMBER);
        kc_name_control(edit, L"New value");
        numbers_only(edit, delay_kinds[0].value);
        kc_dialog_add(s->app, dlg, L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE, KC_POP_PAD + 342, TOP, 40, 28, UNIT, false);
        kc_dialog_add(s->app, dlg, L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX, KC_POP_PAD, TOP + 38, WIDTH - 2 * KC_POP_PAD, 22,
                      UNIT + 1, false);
        two_buttons(s->app, dlg, L"Change", WIDTH, 144);
        delay_update(dlg, s);
        SetFocus(box);
        return FALSE;
    }
    if (!s) return FALSE;
    if (kc_dialog_base(s->app, dlg, msg, wp, lp, &ret)) return ret;
    if (msg == WM_PAINT) {
        kc_dialog_paint(s->app, dlg, KC_GLYPH_CLOCK, s->subtitle, NULL, 0);
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(wp) == IDCANCEL)) {
        EndDialog(dlg, 0);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == FIELD && HIWORD(wp) == CBN_SELCHANGE) {
        LRESULT row = SendMessageW((HWND)lp, CB_GETCURSEL, 0, 0);
        if (row >= 0 && row < 3) numbers_only(GetDlgItem(dlg, NUMBER), delay_kinds[row].value);
        delay_update(dlg, s);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == NUMBER && HIWORD(wp) == EN_CHANGE && GetDlgItem(dlg, IDOK)) {
        delay_update(dlg, s);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == IDOK) {
        if (IsWindowEnabled(GetDlgItem(dlg, IDOK))) {
            s->ok = true;
            EndDialog(dlg, 1);
        }
        return TRUE;
    }
    return FALSE;
}

bool kc_macro_ask_delays(kc_gui_app_t *app, const kc_m7_macro_t *m, const bool *picked, kc_delay_change *change,
                         unsigned *value) {
    if (!app || app->modal_depth > 0) return false;
    delay_state s = {.app = app, .m = m, .picked = picked};
    for (unsigned i = 0; i < m->event_count; ++i)
        s.delays += m->events[i].kind == KC_M7_MEV_DELAY && (!picked || picked[i]);
    if (picked) swprintf(s.subtitle, 96, L"%u selected delays", s.delays);
    else if (s.delays > 2) swprintf(s.subtitle, 96, L"All %u delays in this macro", s.delays);
    else wcscpy(s.subtitle, s.delays == 2 ? L"Both delays in this macro" : L"The only delay in this macro");
    kc_dialog_run(app, L"Change delays", delay_proc, &s);
    if (!s.ok) return false;
    *change = s.change;
    *value = s.value;
    return true;
}

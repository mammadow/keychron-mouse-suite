#include "gui_dialogs.h"
#include "gui_drafts.h"
#include "gui_macros.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windowsx.h>

enum { TIMER_PREVIEW = 4340, TIMER_SAVE, TIMER_RECORD };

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

static double now_ms(void) {
    static double per_ms;
    LARGE_INTEGER t;
    if (per_ms <= 0) {
        QueryPerformanceFrequency(&t);
        per_ms = (double)t.QuadPart / 1000.0;
    }
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / per_ms;
}

static kc_m7_macro_t *kc_cur_macro(kc_gui_app_t *app) {
    if (!app || app->selected_macro_idx < 0 || app->selected_macro_idx >= (int)app->library.count) {
        return NULL;
    }
    return &app->library.macros[app->selected_macro_idx];
}

/* ============================================================================
 * Words
 * ========================================================================== */

void kc_macro_step_name(const kc_m7_macro_event_t *step, wchar_t *out, size_t cap) {
    const wchar_t *name = L"";
    if (step->kind == KC_M7_MEV_KEY) {
        kc_key_name((uint8_t)step->value, out, cap);
        return;
    }
    if (step->kind == KC_M7_MEV_MOUSE_SCROLL) name = step->value ? L"scroll up" : L"scroll down";
    if (step->kind == KC_M7_MEV_MOUSE_BTN)
        name = step->value == 1U    ? L"left button"
               : step->value == 2U  ? L"right button"
               : step->value == 4U  ? L"middle button"
               : step->value == 8U  ? L"Forward button"
               : step->value == 16U ? L"Back button"
                                    : L"mouse button";
    wcsncpy(out, name, cap - 1);
    out[cap - 1] = 0;
}

void kc_macro_length(uint32_t ms, wchar_t *out, size_t cap) {
    if (ms < 1000U) _snwprintf(out, cap, L"%u ms", (unsigned)ms);
    else if (ms < 60000U) _snwprintf(out, cap, L"%u.%02u s", (unsigned)(ms / 1000U), (unsigned)(ms % 1000U / 10U));
    else _snwprintf(out, cap, L"%u min %u s", (unsigned)(ms / 60000U), (unsigned)(ms % 60000U / 1000U));
    out[cap - 1] = 0;
}

static uint8_t target_button(const kc_gui_app_t *app) {
    HWND box = kc_t4(app, IDC_MAC_TGT_CB);
    LRESULT row = SendMessageW(box, CB_GETCURSEL, 0, 0);
    return row >= 0 ? (uint8_t)SendMessageW(box, CB_GETITEMDATA, (WPARAM)row, 0) : 7U;
}

static void button_label(uint8_t hw, wchar_t *out, int cap) {
    size_t count = 0;
    const kc_m7_button_desc_t *b = kc_m7_buttons(&count);
    out[0] = 0;
    for (size_t i = 0; i < count; ++i)
        if (b[i].hw_index == hw) kc_gui_utf8_to_wide(b[i].label, out, cap);
}

/* The button that runs this macro in the profile shown now, or -1. */
static int button_with(const kc_gui_app_t *app, const kc_m7_macro_t *m) {
    const kc_m7_profile_snapshot_t *s = &app->dev.snap;
    for (int i = 0; app->dev.online && i < (int)KC_M7_BUTTON_COUNT; ++i)
        if (s->keys[i].fun_type == KC_M7_FUN_MACRO && s->has_macro[i] && kc_macro_same(m, &s->macros[i])) return i;
    return -1;
}

void kc_gui_macros_caption(const kc_gui_app_t *app, int id, wchar_t detail[64]) {
    if (id == IDC_SEG_T4_STEPS) {
        swprintf(detail, 64, L"%u saved", (unsigned)app->library.count);
    } else if (id == IDC_SEG_T4_PLAY) {
        button_label(target_button(app), detail, 64);
    } else {
        int i = app->selected_macro_idx;
        if (i >= 0 && i < (int)app->library.count) kc_macro_length(kc_macro_times(&app->library.macros[i], NULL), detail, 64);
        else wcscpy(detail, L"No macro");
    }
}

/* ============================================================================
 * The step list
 * ========================================================================== */

/* What the list shows about the selected macro, worked out once per change. */
static struct {
    uint32_t at[KC_STEPS + 1];
    int16_t mate[KC_STEPS];
    uint8_t why[KC_STEPS];
    unsigned bad;
} facts;
static bool picking; /* the selection changes from code */
static int shown = -1; /* the macro in the fields */
static void stop_preview(kc_gui_app_t *app, bool restore);
static void sync_buttons(kc_gui_app_t *app);

static unsigned read_picked(const kc_gui_app_t *app, bool picked[KC_STEPS], int *first, int *last) {
    HWND lv = kc_t4(app, IDC_MAC_STEPS);
    unsigned count = 0;
    memset(picked, 0, KC_STEPS * sizeof(*picked));
    if (first) *first = -1;
    if (last) *last = -1;
    for (int i = -1; (i = ListView_GetNextItem(lv, i, LVNI_SELECTED)) >= 0 && i < KC_STEPS;) {
        picked[i] = true;
        if (first && *first < 0) *first = i;
        if (last) *last = i;
        ++count;
    }
    return count;
}

static void show_timeline(kc_gui_app_t *app) {
    bool picked[KC_STEPS];
    read_picked(app, picked, NULL, NULL);
    kc_macro_timeline_show(kc_cur_macro(app), picked);
}

static void set_picked(kc_gui_app_t *app, const bool picked[KC_STEPS]) {
    HWND lv = kc_t4(app, IDC_MAC_STEPS);
    const kc_m7_macro_t *m = kc_cur_macro(app);
    int count = m ? m->event_count : 0, first = -1, last = -1;
    picking = true;
    ListView_SetItemState(lv, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    for (int i = 0; i < count; ++i) {
        if (!picked[i]) continue;
        UINT state = LVIS_SELECTED | (first < 0 ? LVIS_FOCUSED : 0U);
        ListView_SetItemState(lv, i, state, state);
        if (first < 0) {
            first = i;
            ListView_SetSelectionMark(lv, i);
        }
        last = i;
    }
    if (last >= 0) ListView_EnsureVisible(lv, last, FALSE);
    if (first >= 0) ListView_EnsureVisible(lv, first, FALSE);
    picking = false;
    show_timeline(app);
    sync_buttons(app);
}

static void pick_range(kc_gui_app_t *app, int first, int count) {
    bool picked[KC_STEPS] = {false};
    for (int i = first < 0 ? 0 : first; i < first + count && i < KC_STEPS; ++i) picked[i] = true;
    set_picked(app, picked);
}

void kc_gui_macros_pick(kc_gui_app_t *app, int first, int second, bool edit) {
    if (app->recording_macro) return;
    bool picked[KC_STEPS] = {false};
    if (first >= 0 && first < KC_STEPS) picked[first] = true;
    if (second >= 0 && second < KC_STEPS) picked[second] = true;
    stop_preview(app, false);
    set_picked(app, picked);
    SetFocus(kc_t4(app, IDC_MAC_STEPS));
    if (edit) PostMessageW(app->hwnd, WM_COMMAND, IDC_MAC_EDIT, 0);
}

static void step_text(const kc_m7_macro_t *m, int i, int column, wchar_t *out, size_t cap) {
    const kc_m7_macro_event_t *e = &m->events[i];
    static const wchar_t *const problem[] = {L"", L"Never released", L"Not pressed before", L"Already pressed"};
    wchar_t name[64];
    out[0] = 0;
    switch (column) {
    case 0: _snwprintf(out, cap, L"%d", i + 1); break;
    case 1: _snwprintf(out, cap, L"%u ms", (unsigned)facts.at[i]); break;
    case 2:
        kc_macro_step_name(e, name, 64);
        if (e->kind == KC_M7_MEV_DELAY) wcsncpy(out, L"Wait", cap);
        else if (e->kind == KC_M7_MEV_MOUSE_SCROLL) wcsncpy(out, e->value ? L"Scroll up" : L"Scroll down", cap);
        else _snwprintf(out, cap, L"%ls %ls", e->press ? L"Press" : L"Release", name);
        break;
    case 3:
        if (e->kind == KC_M7_MEV_DELAY) _snwprintf(out, cap, L"%u ms", (unsigned)e->value);
        else if (e->press && facts.mate[i] >= 0 && facts.at[facts.mate[i]] > facts.at[i])
            _snwprintf(out, cap, L"held %u ms", (unsigned)(facts.at[facts.mate[i]] - facts.at[i]));
        break;
    default:
        if (e->kind == KC_M7_MEV_DELAY) wcsncpy(out, m->fixed_delay_ms ? L"Skipped, fixed interval" : L"", cap);
        else if (facts.why[i]) wcsncpy(out, problem[facts.why[i] & 3U], cap);
        break;
    }
    out[cap - 1] = 0;
}

COLORREF kc_gui_macro_step_color(const kc_gui_app_t *app, int row, int column) {
    const kc_gui_theme_t *th = &app->theme;
    int at = app->selected_macro_idx;
    if (at < 0 || at >= (int)app->library.count || row < 0 || row >= (int)app->library.macros[at].event_count) return th->text_primary;
    if (facts.why[row] && column >= 2) return th->warning;
    if (column != 2 || app->library.macros[at].events[row].kind == KC_M7_MEV_DELAY) return th->text_secondary;
    return th->text_primary;
}

static void editor_subtitle(kc_gui_app_t *app) {
    const kc_m7_macro_t *m = kc_cur_macro(app);
    kc_gui_card_t *card = &app->page_cards[3][1];
    wchar_t length[32], text[64] = L"";
    if (m) {
        kc_macro_length(facts.at[m->event_count], length, 32);
        if (facts.bad) swprintf(text, 64, L"%u of %d steps, %ls, %u to fix", (unsigned)m->event_count, KC_STEPS, length, facts.bad);
        else swprintf(text, 64, L"%u of %d steps, %ls", (unsigned)m->event_count, KC_STEPS, length);
    }
    if (!wcscmp(text, card->subtitle)) return;
    wcscpy(card->subtitle, text);
    RECT r = card->rc;
    r.bottom = r.top + kc_scale(app, 44);
    InvalidateRect(app->tab_pages[3], &r, FALSE);
}

static void end_drag(HWND list);

/* Show the steps again after the macro changed. The selection stays on the same rows. */
static void refresh_steps(kc_gui_app_t *app) {
    HWND lv = kc_t4(app, IDC_MAC_STEPS);
    const kc_m7_macro_t *m = kc_cur_macro(app);
    end_drag(lv);
    kc_macro_times(m, facts.at);
    facts.bad = kc_macro_pairs(m, facts.mate, facts.why);
    picking = true;
    ListView_SetItemCountEx(lv, m ? m->event_count : 0, LVSICF_NOSCROLL);
    picking = false;
    InvalidateRect(lv, NULL, FALSE);
    InvalidateRect(kc_t4(app, IDC_MAC_LIST), NULL, FALSE);
    InvalidateRect(kc_t4(app, IDC_MAC_PREVIEW), NULL, FALSE);
    editor_subtitle(app);
    show_timeline(app);
    sync_buttons(app);
}

/* ============================================================================
 * Undo and saving
 * ========================================================================== */

enum { UNDO = 32 };
typedef struct {
    kc_m7_macro_t *state; /* UNDO + 1 versions, made on first use */
    int at, end;
} trail_t;
static trail_t trails[KC_M7_MAX_MACROS]; /* in library order */
static struct {
    bool on;
    int index;
    kc_m7_macro_t macro;
    trail_t trail;
} gone; /* the macro deleted last */

/* Macros are written to disk a moment after the last edit. */
static void save_soon(kc_gui_app_t *app) {
    app->library_unsaved = true;
    SetTimer(app->hwnd, TIMER_SAVE, 1500, NULL);
}

/* Record the macro as it is now. Whatever changed since the last call becomes one undo step. */
static bool note_edit(kc_gui_app_t *app) {
    const kc_m7_macro_t *m = kc_cur_macro(app);
    if (!m) return false;
    trail_t *t = &trails[app->selected_macro_idx];
    if (!t->state) {
        t->state = malloc((UNDO + 1) * sizeof(*t->state));
        t->at = t->end = 0;
        if (t->state) t->state[0] = *m;
        return false;
    }
    if (!memcmp(m, &t->state[t->at], sizeof(*m))) return false;
    if (t->at == UNDO) {
        memmove(t->state, t->state + 1, UNDO * sizeof(*t->state));
        --t->at;
    }
    t->state[++t->at] = *m;
    t->end = t->at;
    gone.on = false;
    save_soon(app);
    return true;
}

static void save_now(kc_gui_app_t *app) {
    KillTimer(app->hwnd, TIMER_SAVE);
    if (!kc_gui_try_store_library(app))
        kc_gui_set_status(app, L"Your macros could not be saved to disk. They stay open until you close this window.");
}

/* Open a place in the library. The caller fills it in. */
static kc_m7_macro_t *add_macro(kc_gui_app_t *app, int index) {
    kc_m7_macro_library_t *lib = &app->library;
    int tail = (int)lib->count - index;
    if (lib->count >= KC_M7_MAX_MACROS || tail < 0) return NULL;
    free(trails[lib->count].state);
    memmove(&lib->macros[index + 1], &lib->macros[index], (size_t)tail * sizeof(lib->macros[0]));
    memmove(&trails[index + 1], &trails[index], (size_t)tail * sizeof(trails[0]));
    memset(&lib->macros[index], 0, sizeof(lib->macros[0]));
    memset(&trails[index], 0, sizeof(trails[0]));
    lib->count++;
    app->selected_macro_idx = index;
    return &lib->macros[index];
}

static bool name_taken(const kc_gui_app_t *app, const char *name) {
    for (unsigned i = 0; i < app->library.count; ++i)
        if (!_stricmp(app->library.macros[i].name, name)) return true;
    return false;
}

/* "Name (2)" and so on, cut between characters when it gets too long. */
static void free_name(const kc_gui_app_t *app, const char *wanted, char out[KC_M7_MACRO_NAME_CAP]) {
    char base[KC_M7_MACRO_NAME_CAP];
    snprintf(base, sizeof(base), "%s", wanted[0] ? wanted : "Macro");
    snprintf(out, KC_M7_MACRO_NAME_CAP, "%s", base);
    for (unsigned n = 2; name_taken(app, out) && n < 100U; ++n) {
        size_t keep = strlen(base);
        if (keep > KC_M7_MACRO_NAME_CAP - 7U) keep = KC_M7_MACRO_NAME_CAP - 7U;
        while (keep && ((unsigned char)base[keep] & 0xC0U) == 0x80U) --keep;
        snprintf(out, KC_M7_MACRO_NAME_CAP, "%.*s (%u)", (int)keep, base, n);
    }
}

static bool library_full(const kc_gui_app_t *app) {
    if (app->library.count < KC_M7_MAX_MACROS) return false;
    kc_pop_message(app->hwnd, L"The library holds 32 macros. Delete one you no longer need, then try again.",
                   L"Macro library is full", MB_OK | MB_ICONWARNING);
    return true;
}

/* ============================================================================
 * Moving steps
 * ========================================================================== */

/* One drag of the picked steps and the gap they would drop into (0 = above the first step). */
static struct {
    bool on;
    int gap;
} drag;
enum { DRAG_SCROLL = 1 };

static void report_move(kc_gui_app_t *app, unsigned count, int first) {
    wchar_t text[176];
    int n = count == 1 ? swprintf(text, 176, L"Step moved to position %d.", first + 1)
                       : swprintf(text, 176, L"%u steps moved to position %d.", count, first + 1);
    swprintf(text + n, 176U - (size_t)n, facts.bad ? L" Some keys are no longer paired. Choose More, then Fix keys."
                                                   : L" Press Ctrl+Z to undo.");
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

static void drop_steps(kc_gui_app_t *app, int gap) {
    kc_m7_macro_t *m = kc_cur_macro(app);
    bool picked[KC_STEPS];
    unsigned count = read_picked(app, picked, NULL, NULL);
    if (!m || !count || gap < 0) return;
    note_edit(app);
    int first = kc_macro_move(m, picked, (unsigned)gap);
    if (first < 0) return;
    note_edit(app);
    refresh_steps(app);
    pick_range(app, first, (int)count);
    report_move(app, count, first);
}

/* ============================================================================
 * Recording
 * ========================================================================== */

static struct {
    int at;       /* where the next step goes */
    int from;     /* where this recording began */
    double tick;  /* time of the last step, 0 before the first */
    kc_m7_macro_event_t down[32]; /* pressed and not yet released, oldest first */
    unsigned held;
} rec;

static void show_recorded(kc_gui_app_t *app) {
    KillTimer(app->hwnd, TIMER_RECORD);
    refresh_steps(app);
    if (rec.at > rec.from) pick_range(app, rec.at - 1, 1);
}

void kc_gui_macros_stop_recording(kc_gui_app_t *app, const wchar_t *status) {
    if (!app || !app->recording_macro) return;
    app->recording_macro = false;
    kc_m7_macro_t *m = kc_cur_macro(app);
    /* Let go of keys whose release was not seen, last pressed first. Room for them was kept free. */
    while (m && rec.held) {
        kc_m7_macro_event_t up = rec.down[--rec.held];
        up.press = false;
        if (kc_macro_insert(m, (unsigned)rec.at, &up, 1)) ++rec.at;
    }
    rec.held = 0;
    HWND lv = kc_t4(app, IDC_MAC_STEPS), button = kc_t4(app, IDC_MAC_RECORD);
    if (GetCapture() == lv) ReleaseCapture();
    SetWindowTextW(button, L"Record");
    kc_theme_attach_button(button, app, KC_BTN_TONAL);
    InvalidateRect(button, NULL, FALSE);
    show_recorded(app);
    note_edit(app);
    sync_buttons(app);
    wchar_t text[160], length[32];
    int made = rec.at - rec.from;
    if (made <= 0) {
        wcscpy(text, L"Recording stopped. No steps were added.");
    } else {
        kc_macro_length(facts.at[rec.at] - facts.at[rec.from], length, 32);
        swprintf(text, 160, L"Recorded %d step%ls, %ls. Press Ctrl+Z to undo.", made, made == 1 ? L"" : L"s", length);
    }
    kc_gui_set_status(app, status ? status : text);
}

static void start_recording(kc_gui_app_t *app) {
    const kc_m7_macro_t *m = kc_cur_macro(app);
    bool picked[KC_STEPS];
    int last = -1;
    if (!m) return;
    if (m->event_count >= KC_STEPS) {
        kc_gui_set_status(app, L"This macro already has 200 steps. Delete some before you record more.");
        return;
    }
    read_picked(app, picked, NULL, &last);
    memset(&rec, 0, sizeof(rec));
    rec.at = rec.from = last < 0 ? m->event_count : last + 1;
    app->recording_macro = true;
    HWND button = kc_t4(app, IDC_MAC_RECORD);
    SetWindowTextW(button, L"Stop (Esc)");
    kc_theme_attach_button(button, app, KC_BTN_PRIMARY);
    InvalidateRect(button, NULL, FALSE);
    sync_buttons(app);
    refresh_steps(app);
    kc_gui_set_status(app, L"Recording. Press keys, or click and scroll inside the step list. Esc stops.");
    SetFocus(app->hwnd);
}

static void record_step(kc_gui_app_t *app, uint8_t kind, bool press, uint16_t value) {
    kc_m7_macro_t *m = kc_cur_macro(app);
    if (!m) {
        kc_gui_macros_stop_recording(app, NULL);
        return;
    }
    kc_m7_macro_event_t step = {kind, press, value};
    unsigned held = rec.held, slot = 0;
    if (kind != KC_M7_MEV_MOUSE_SCROLL) {
        while (slot < held && (rec.down[slot].kind != kind || rec.down[slot].value != value)) ++slot;
        /* Skip a repeated press, and the release of a key that was down before the recording began. */
        if (press == (slot < held) || (press && held == ARRAYSIZE(rec.down))) return;
        held = press ? held + 1U : held - 1U;
    }
    unsigned room = KC_STEPS - m->event_count; /* every held key keeps one place for its release */
    if (room < 1U + held) {
        kc_gui_macros_stop_recording(app, L"Recording stopped. A macro can have 200 steps.");
        return;
    }
    double now = now_ms(), gap = rec.tick > 0 ? now - rec.tick : 0;
    if (m->fixed_delay_ms || gap < 5.0) {
        gap = 0;
        if (rec.tick <= 0) rec.tick = now; /* tiny gaps add to the next one */
    } else {
        rec.tick = now;
        if (room < 2U + held) gap = 0;
    }
    if (gap > 0) {
        kc_m7_macro_event_t wait = {KC_M7_MEV_DELAY, false, (uint16_t)(gap > KC_DELAY_MOST ? KC_DELAY_MOST : gap + 0.5)};
        if (kc_macro_insert(m, (unsigned)rec.at, &wait, 1)) ++rec.at;
    }
    if (kc_macro_insert(m, (unsigned)rec.at, &step, 1)) ++rec.at;
    if (kind != KC_M7_MEV_MOUSE_SCROLL) {
        if (press) rec.down[rec.held] = step;
        else memmove(&rec.down[slot], &rec.down[slot + 1U], (rec.held - slot - 1U) * sizeof(step));
        rec.held = held;
    }
    SetTimer(app->hwnd, TIMER_RECORD, 15, NULL); /* draw after the keys that already wait */
}

bool kc_gui_macros_handle_record_key(kc_gui_app_t *app, UINT msg, WPARAM vk, LPARAM lparam) {
    if (!app || !app->recording_macro) return false;
    bool press = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
    if (press && (lparam & (1 << 30)) != 0) return true; /* auto-repeat */
    if (vk == VK_ESCAPE) {
        if (press) kc_gui_macros_stop_recording(app, NULL);
        return true;
    }
    if (vk == VK_PACKET) return true; /* a character without a key */
    uint8_t hid = kc_key_of_message(vk, lparam);
    if (!hid) return true;
    if (vk == VK_SNAPSHOT && !press) record_step(app, KC_M7_MEV_KEY, true, hid); /* Windows reports only the release */
    record_step(app, KC_M7_MEV_KEY, press, hid);
    return true;
}

/* While recording, the step list is the place to click. Returns true when the message is used up. */
static bool record_mouse(kc_gui_app_t *app, HWND h, UINT msg, WPARAM wp) {
    uint16_t button = 0;
    bool press = false;
    switch (msg) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: press = true; button = 1; break;
    case WM_LBUTTONUP: button = 1; break;
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK: press = true; button = 2; break;
    case WM_RBUTTONUP: button = 2; break;
    case WM_MBUTTONDOWN:
    case WM_MBUTTONDBLCLK: press = true; button = 4; break;
    case WM_MBUTTONUP: button = 4; break;
    case WM_XBUTTONDOWN:
    case WM_XBUTTONDBLCLK: press = true; /* fall through */
    case WM_XBUTTONUP: button = GET_XBUTTON_WPARAM(wp) == XBUTTON2 ? 8U : 16U; break;
    case WM_MOUSEWHEEL:
        record_step(app, KC_M7_MEV_MOUSE_SCROLL, true, GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1U : 0U);
        return true;
    case WM_CONTEXTMENU:
    case WM_MOUSEHWHEEL: return true;
    default: return false;
    }
    if (press) SetCapture(h); /* the release may come outside the list */
    record_step(app, KC_M7_MEV_MOUSE_BTN, press, button);
    if (!press && !(wp & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 | MK_XBUTTON2)) && GetCapture() == h) ReleaseCapture();
    return true;
}

/* ============================================================================
 * Keys and the mouse in the lists
 * ========================================================================== */

static void steps_menu(kc_gui_app_t *app, int x, int y, const RECT *avoid);

static LRESULT CALLBACK steps_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    kc_gui_app_t *app = (kc_gui_app_t *)data;
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (app->recording_macro && record_mouse(app, h, msg, wp)) return msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP;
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
            int gap = drag.gap;
            end_drag(h);
            drop_steps(app, gap);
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
    } else if (msg == WM_GETDLGCODE && lp && ((const MSG *)lp)->message == WM_KEYDOWN && ((const MSG *)lp)->wParam == VK_RETURN) {
        return DLGC_WANTALLKEYS;
    } else if (((msg == WM_KEYDOWN && ctrl) || msg == WM_SYSKEYDOWN) && (wp == VK_UP || wp == VK_DOWN)) {
        SendMessageW(app->hwnd, WM_COMMAND, wp == VK_UP ? IDC_MAC_UP : IDC_MAC_DOWN, 0);
        return 0;
    } else if (msg == WM_KEYDOWN) {
        int command = wp == VK_DELETE   ? IDC_MAC_DEL_STEP
                      : wp == VK_RETURN ? IDC_MAC_EDIT
                      : !ctrl           ? 0
                      : wp == 'A'       ? IDC_MAC_ALL
                      : wp == 'X'       ? IDC_MAC_CUT
                      : wp == 'C'       ? IDC_MAC_COPY
                      : wp == 'V'       ? IDC_MAC_PASTE
                      : wp == 'D'       ? IDC_MAC_DUP_STEP
                                        : 0;
        if (command) {
            SendMessageW(app->hwnd, WM_COMMAND, (WPARAM)command, 0);
            return 0;
        }
    } else if (msg == WM_CHAR && (ctrl || wp == VK_RETURN)) {
        return 0; /* the list would beep */
    } else if (msg == WM_CONTEXTMENU) {
        POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        if (p.x == -1 && p.y == -1) { /* from the keyboard */
            RECT r = {0};
            int row = ListView_GetNextItem(h, -1, LVNI_SELECTED);
            if (row >= 0) ListView_GetItemRect(h, row, &r, LVIR_BOUNDS);
            p.x = kc_scale(app, 60);
            p.y = row >= 0 ? r.bottom : kc_scale(app, 40);
            ClientToScreen(h, &p);
        }
        steps_menu(app, p.x, p.y, NULL);
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, steps_proc, id);
    return DefSubclassProc(h, msg, wp, lp);
}

static LRESULT CALLBACK library_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    kc_gui_app_t *app = (kc_gui_app_t *)data;
    if (msg == WM_KEYDOWN && wp == VK_DELETE) {
        SendMessageW(app->hwnd, WM_COMMAND, IDC_MAC_DELETE, 0);
        return 0;
    }
    if (msg == WM_KEYDOWN && wp == VK_F2 && kc_cur_macro(app)) {
        HWND name = kc_t4(app, IDC_MAC_NAME_ED);
        SetFocus(name);
        SendMessageW(name, EM_SETSEL, 0, -1);
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, library_proc, id);
    return DefSubclassProc(h, msg, wp, lp);
}

static void show_name(kc_gui_app_t *app) {
    wchar_t name[64] = L"";
    const kc_m7_macro_t *m = kc_cur_macro(app);
    if (m) kc_gui_utf8_to_wide(m->name, name, 64);
    SetWindowTextW(kc_t4(app, IDC_MAC_NAME_ED), name);
}

static LRESULT CALLBACK name_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    kc_gui_app_t *app = (kc_gui_app_t *)data;
    if (msg == WM_GETDLGCODE && lp) {
        const MSG *key = (const MSG *)lp;
        if (key->message == WM_KEYDOWN && (key->wParam == VK_RETURN || key->wParam == VK_ESCAPE)) return DLGC_WANTALLKEYS;
    }
    if (msg == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE)) {
        if (wp == VK_ESCAPE) show_name(app);
        else SendMessageW(app->hwnd, WM_COMMAND, IDC_MAC_RENAME, 0);
        SendMessageW(h, EM_SETSEL, 0, -1);
        return 0;
    }
    if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE)) return 0;
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, name_proc, id);
    return DefSubclassProc(h, msg, wp, lp);
}

bool kc_gui_macros_handle_notify(kc_gui_app_t *app, NMHDR *nm) {
    if (nm->idFrom != IDC_MAC_STEPS) return false;
    const kc_m7_macro_t *m = kc_cur_macro(app);
    switch (nm->code) {
    case LVN_GETDISPINFOW: {
        LVITEMW *item = &((NMLVDISPINFOW *)(void *)nm)->item;
        if ((item->mask & LVIF_TEXT) && item->pszText && item->cchTextMax > 0) {
            item->pszText[0] = 0;
            if (m && item->iItem >= 0 && item->iItem < (int)m->event_count)
                step_text(m, item->iItem, item->iSubItem, item->pszText, (size_t)item->cchTextMax);
        }
        return true;
    }
    case LVN_ITEMCHANGED:
    case LVN_ODSTATECHANGED:
        if (!picking) {
            stop_preview(app, false);
            show_timeline(app);
            sync_buttons(app);
        }
        return true;
    case NM_DBLCLK:
        if (((const NMITEMACTIVATE *)(const void *)nm)->iItem >= 0) PostMessageW(app->hwnd, WM_COMMAND, IDC_MAC_EDIT, 0);
        return true;
    case LVN_BEGINDRAG: {
        int row = ((const NMLISTVIEW *)(const void *)nm)->iItem;
        if (!m || app->recording_macro || row < 0 || row >= (int)m->event_count || m->event_count < 2) return true;
        drag.on = true;
        drag.gap = row;
        SetCapture(nm->hwndFrom);
        SetTimer(nm->hwndFrom, DRAG_SCROLL, 90, NULL);
        SetCursor(LoadCursorW(NULL, IDC_SIZENS));
        kc_gui_set_status(app, ListView_GetSelectedCount(nm->hwndFrom) > 1
                                   ? L"Drop the steps where they belong, or press Esc to cancel."
                                   : L"Drop the step where it belongs, or press Esc to cancel.");
        return true;
    }
    default: return false;
    }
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
    SetWindowSubclass(lb, library_proc, 0x4D4C, (DWORD_PTR)app);

    kc_mk4(p3, hi, fui, L"STATIC", L"Name", SS_LEFT | SS_CENTERIMAGE, 0, 962);
    HWND name_ed = kc_mk4(p3, hi, fui, L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 0, IDC_MAC_NAME_ED);
    SendMessageW(name_ed, EM_SETLIMITTEXT, (WPARAM)(KC_M7_MACRO_NAME_CAP - 1U), 0);
    kc_theme_attach_edit(name_ed, app);
    SetWindowSubclass(name_ed, name_proc, 0x4D4E, (DWORD_PTR)app);
    kc_theme_attach_button(kc_mk4(p3, hi, fb, L"BUTTON", L"New", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_NEW), app, KC_BTN_TONAL);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Duplicate", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_DUP), app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Delete", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_DELETE), app, KC_BTN_DANGER);

    kc_mk4(p3, hi, fui, L"STATIC", L"Import from mouse button:", 0, 0, 961);
    HWND cb_imp = kc_mk4(p3, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_VSCROLL | WS_TABSTOP, 0, IDC_MAC_IMP_CB);
    kc_theme_attach_combo(cb_imp, app);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Read Button", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_IMP_BTN), app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Export...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_EXP_PACK), app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Import File...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_IMP_PACK), app, KC_BTN_SECONDARY);

    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Steps & Record", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T4_STEPS), app, KC_BTN_SEG);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Playback & Bind", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T4_PLAY), app, KC_BTN_SEG);

    kc_theme_attach_button(kc_mk4(p3, hi, fb, L"BUTTON", L"Record", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_RECORD), app, KC_BTN_TONAL);
    static const struct {
        int id;
        const wchar_t *text;
        kc_btn_role_t role;
    } tools[] = {{IDC_MAC_EDIT, L"Edit", KC_BTN_SECONDARY},   {IDC_MAC_UP, L"Up", KC_BTN_SECONDARY},
                 {IDC_MAC_DOWN, L"Down", KC_BTN_SECONDARY},   {IDC_MAC_DEL_STEP, L"Delete", KC_BTN_DANGER},
                 {IDC_MAC_MORE, L"More", KC_BTN_SECONDARY}};
    for (size_t i = 0; i < ARRAYSIZE(tools); ++i)
        kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", tools[i].text, BS_OWNERDRAW | WS_TABSTOP, 0, tools[i].id), app, tools[i].role);
    kc_macro_timeline_create(app, p3, IDC_MAC_TIMELINE);

    /* The list asks for its texts, so a macro of 200 steps updates at once. */
    HWND lv = kc_mk4(p3, hi, fui, WC_LISTVIEWW, L"",
                     LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP,
                     0, IDC_MAC_STEPS);
    kc_theme_style_listview(lv, app);
    SetWindowSubclass(lv, steps_proc, 0x4D43, (DWORD_PTR)app);
    static const wchar_t *const columns[] = {L"#", L"Start", L"Step", L"Length", L"Note"};
    for (int i = 0; i < (int)ARRAYSIZE(columns); ++i) {
        LVCOLUMNW col = {.mask = LVCF_TEXT | LVCF_WIDTH, .cx = kc_scale(app, 80), .pszText = (LPWSTR)(UINT_PTR)columns[i]};
        ListView_InsertColumn(lv, i, &col);
    }

    HWND cb_key = kc_mk4(p3, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_VSCROLL | WS_TABSTOP, 0, IDC_MAC_KEY_CB);
    kc_theme_attach_combo(cb_key, app);
    size_t kn = 0U;
    const kc_m7_hid_key_desc_t *keys = kc_m7_hid_keys(&kn);
    for (size_t i = 0U; i < kn; ++i) {
        wchar_t w[48];
        kc_key_name(keys[i].hid_code, w, 48);
        int r = (int)SendMessageW(cb_key, CB_ADDSTRING, 0, (LPARAM)w);
        SendMessageW(cb_key, CB_SETITEMDATA, (WPARAM)r, (LPARAM)keys[i].hid_code);
    }
    SendMessageW(cb_key, CB_SETCURSEL, 0, 0);
    kc_pick_key_button(app, p3, IDC_MAC_PICK);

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
        {16U,    L"Back"},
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

    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Type text...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_TEXT), app, KC_BTN_SECONDARY);
    HWND ed_dly = kc_mk4(p3, hi, fui, L"EDIT", L"50", ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_MAC_DLY_ED);
    kc_theme_attach_edit(ed_dly, app);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"+ Delay", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_ADD_DLY), app, KC_BTN_SECONDARY);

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

    kc_mk4(p3, hi, fui, L"STATIC", L"Timing", 0, 0, 966);
    HWND cb_dm = kc_mk4(p3, hi, fui, L"COMBOBOX", L"", KC_COMBO_STYLE | WS_TABSTOP, 0, IDC_MAC_DMODE_CB);
    kc_theme_attach_combo(cb_dm, app);
    SendMessageW(cb_dm, CB_ADDSTRING, 0, (LPARAM)L"Use the delays in the steps");
    SendMessageW(cb_dm, CB_ADDSTRING, 0, (LPARAM)L"Fixed interval (ms)");
    SendMessageW(cb_dm, CB_SETCURSEL, 0, 0);
    HWND ed_fdly = kc_mk4(p3, hi, fui, L"EDIT", L"200", ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP, 0, IDC_MAC_FDLY_ED);
    kc_theme_attach_edit(ed_fdly, app);

    kc_mk4(p3, hi, fb, L"STATIC", L"What it does", 0, 0, 965);
    kc_mk4(p3, hi, fui, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, 0, IDC_MAC_SUMMARY);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Undo", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_UNDO), app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk4(p3, hi, fui, L"BUTTON", L"Redo", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_MAC_REDO), app, KC_BTN_SECONDARY);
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
    if (app && dis && dis->CtlID == IDC_MAC_TIMELINE && dis->CtlType == ODT_STATIC) {
        kc_macro_timeline_draw(app, dis);
        return true;
    }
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
        wchar_t name_w[80], cnt_w[64], length[32], where[48] = L"";
        kc_gui_utf8_to_wide(m->name, name_w, 80);
        kc_macro_length(kc_macro_times(m, NULL), length, 32);
        swprintf(cnt_w, 64, m->event_count ? L"%u step%ls, %ls" : L"Empty", (unsigned)m->event_count, m->event_count == 1 ? L"" : L"s",
                 length);
        int on = m->event_count ? button_with(app, m) : -1;
        if (on >= 0) button_label(app->dev.snap.keys[on].button_index, where, 48);

        SetBkMode(mem, TRANSPARENT);
        HFONT of = (HFONT)SelectObject(mem, app->font_small);
        SetTextColor(mem, sel ? th->accent : th->text_muted);
        int inset = kc_scale(app, 10);
        RECT crc = {inset, h / 2, w - inset, h - kc_scale(app, 2)};
        DrawTextW(mem, cnt_w, -1, &crc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        if (where[0]) { /* on the mouse now, and unchanged since it was written */
            SIZE used;
            GetTextExtentPoint32W(mem, cnt_w, (int)wcslen(cnt_w), &used);
            crc.left += used.cx + kc_scale(app, 10);
            SetTextColor(mem, th->success);
            DrawTextW(mem, where, -1, &crc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }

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
    static const int pages[2][17] = {
        {IDC_MAC_RECORD, IDC_MAC_EDIT, IDC_MAC_UP, IDC_MAC_DOWN, IDC_MAC_DEL_STEP, IDC_MAC_MORE, IDC_MAC_TIMELINE, IDC_MAC_STEPS,
         IDC_MAC_KEY_CB, IDC_MAC_PICK, IDC_MAC_KACT_CB, IDC_MAC_ADD_KEY, IDC_MAC_MBTN_CB, IDC_MAC_MACT_CB, IDC_MAC_ADD_MOU,
         IDC_MAC_DLY_ED, IDC_MAC_TEXT},
        {963, IDC_MAC_LOOP_CB, 964, IDC_MAC_LCNT_ED, 966, IDC_MAC_DMODE_CB, IDC_MAC_FDLY_ED, 965, IDC_MAC_SUMMARY}};
    kc_theme_set_seg_active(kc_t4(app, IDC_SEG_T4_STEPS), app->subtab_macros == 0);
    kc_theme_set_seg_active(kc_t4(app, IDC_SEG_T4_PLAY), app->subtab_macros == 1);
    for (int p = 0; p < 2; ++p)
        for (int i = 0; i < 17 && pages[p][i]; ++i)
            ShowWindow(kc_t4(app, pages[p][i]), app->subtab_macros == p ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t4(app, IDC_MAC_ADD_DLY), app->subtab_macros == 0 ? SW_SHOW : SW_HIDE);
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
    editor_subtitle(app);

    int lx = m + kc_scale(app, 16);
    int lw = left_w - kc_scale(app, 32);
    int list_y = my + kc_scale(app, 50);
    int list_h = box_h - kc_scale(app, 236);
    int min_lh = kc_scale(app, 80);
    if (list_h < min_lh) list_h = min_lh;
    MoveWindow(kc_t4(app, IDC_MAC_LIST), lx, list_y, lw, list_h, TRUE);

    int ly = list_y + list_h + kc_scale(app, 10);
    int name_x = kc_scale(app, 46);
    MoveWindow(kc_t4(app, 962), lx, ly, name_x, kc_scale(app, 26), TRUE);
    MoveWindow(kc_t4(app, IDC_MAC_NAME_ED), lx + name_x, ly, lw - name_x, kc_scale(app, 26), TRUE);
    ly += kc_scale(app, 34);
    int bw = (lw - kc_scale(app, 10)) / 3;
    MoveWindow(kc_t4(app, IDC_MAC_NEW), lx, ly, bw, kc_scale(app, 28), TRUE);
    MoveWindow(kc_t4(app, IDC_MAC_DUP), lx + bw + kc_scale(app, 5), ly, bw, kc_scale(app, 28), TRUE);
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
    int write_w = kc_scale(app, 142);
    int history_w = kc_scale(app, 70);
    int target_w = rw - write_w - 2 * history_w - 4 * g6;
    if (target_w > kc_scale(app, 168)) target_w = kc_scale(app, 168);
    MoveWindow(kc_t4(app, IDC_MAC_UNDO), rx, foot_y, history_w, kc_scale(app, 30), TRUE);
    MoveWindow(kc_t4(app, IDC_MAC_REDO), rx + history_w + g6, foot_y, history_w, kc_scale(app, 30), TRUE);
    MoveWindow(kc_t4(app, IDC_MAC_TGT_CB), rx + rw - target_w - write_w - g6, foot_y + kc_scale(app, 1), target_w, kc_scale(app, 260), TRUE);
    MoveWindow(kc_t4(app, IDC_MAC_WRITE_DEV), rx + rw - write_w, foot_y, write_w, kc_scale(app, 30), TRUE);

    if (app->subtab_macros == 0) {
        /* Steps & Record sub-tab */
        int tb_y = my + kc_scale(app, 48);
        int tool_h = kc_scale(app, 28);
        MoveWindow(kc_t4(app, IDC_MAC_RECORD), rx, tb_y, kc_scale(app, 112), tool_h, TRUE);
        static const int tools[][2] = {{IDC_MAC_MORE, 66}, {IDC_MAC_DEL_STEP, 72}, {IDC_MAC_DOWN, 62}, {IDC_MAC_UP, 54}, {IDC_MAC_EDIT, 58}};
        int right = rx + rw;
        for (size_t i = 0; i < ARRAYSIZE(tools); ++i) {
            int tw = kc_scale(app, tools[i][1]);
            MoveWindow(kc_t4(app, tools[i][0]), right - tw, tb_y, tw, tool_h, TRUE);
            right -= tw + g6;
        }

        int steps_y = tb_y + kc_scale(app, 38);
        int add_block_h = kc_scale(app, 76);
        int steps_h = (foot_y - kc_scale(app, 14) - add_block_h) - steps_y;
        int line_h = kc_scale(app, 74), line_gap = kc_scale(app, 10);
        bool line = steps_h - line_h - line_gap >= kc_scale(app, 120); /* a very low window keeps the list */
        if (line) {
            MoveWindow(kc_t4(app, IDC_MAC_TIMELINE), rx, steps_y, rw, line_h, TRUE);
            steps_y += line_h + line_gap;
            steps_h -= line_h + line_gap;
        } else {
            MoveWindow(kc_t4(app, IDC_MAC_TIMELINE), rx, steps_y, 0, 0, TRUE);
        }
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
        int widths[5] = {kc_scale(app, 40), kc_scale(app, 78), 0, kc_scale(app, 104), 0};
        int left = lcw - widths[0] - widths[1] - widths[3], least = kc_scale(app, 130);
        widths[2] = left * 52 / 100 > least ? left * 52 / 100 : least;
        widths[4] = left - widths[2] > least ? left - widths[2] : least;
        for (int i = 0; i < 5; ++i) ListView_SetColumnWidth(lv, i, widths[i]);

        int ry = steps_y + steps_h + kc_scale(app, 12);
        int add_w = kc_scale(app, 102);
        int dly_ed_w = kc_scale(app, 52);
        int dly_btn_w = kc_scale(app, 82);
        int av = rw - add_w - dly_ed_w - dly_btn_w - 4 * g6;
        if (av < kc_scale(app, 160)) av = kc_scale(app, 160);
        int c1w = (av * 50) / 100;
        int c2w = av - c1w;
        int pick_w = kc_scale(app, 34);
        MoveWindow(kc_t4(app, IDC_MAC_KEY_CB), rx, ry, c1w - pick_w - g6, kc_scale(app, 220), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_PICK), rx + c1w - pick_w, ry - 1, pick_w, kc_scale(app, 28), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_KACT_CB), rx + c1w + g6, ry, c2w, kc_scale(app, 120), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_TEXT), rx + rw - dly_btn_w - g6 - dly_ed_w, ry - 1,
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
        int flw = kc_scale(app, 110), field = rx + flw + g6, num_w = kc_scale(app, 76);
        int fcb_w = kc_scale(app, 260), row_h = kc_scale(app, 42);
        if (fcb_w > rw - flw - num_w - 2 * g6) fcb_w = rw - flw - num_w - 2 * g6;

        MoveWindow(kc_t4(app, 963), rx, fy + kc_scale(app, 5), flw, kc_scale(app, 20), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_LOOP_CB), field, fy, fcb_w, kc_scale(app, 160), TRUE);
        fy += row_h;
        MoveWindow(kc_t4(app, 964), rx, fy + kc_scale(app, 5), flw, kc_scale(app, 20), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_LCNT_ED), field, fy, num_w, kc_scale(app, 28), TRUE);
        fy += row_h;
        MoveWindow(kc_t4(app, 966), rx, fy + kc_scale(app, 5), flw, kc_scale(app, 20), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_DMODE_CB), field, fy, fcb_w, kc_scale(app, 120), TRUE);
        MoveWindow(kc_t4(app, IDC_MAC_FDLY_ED), field + fcb_w + g6, fy, num_w, kc_scale(app, 28), TRUE);
        fy += row_h + kc_scale(app, 18);
        MoveWindow(kc_t4(app, 965), rx, fy, rw, kc_scale(app, 22), TRUE);
        fy += kc_scale(app, 28);
        MoveWindow(kc_t4(app, IDC_MAC_SUMMARY), rx, fy, rw, foot_y - fy - kc_scale(app, 12), TRUE);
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

static bool can_edit(const kc_gui_app_t *app) {
    return app->library.count > 0U && !app->recording_macro;
}

/* Which buttons make sense for the current macro and selection. */
static void sync_buttons(kc_gui_app_t *app) {
    const kc_m7_macro_t *m = kc_cur_macro(app);
    bool edit = m && can_edit(app), some = ListView_GetSelectedCount(kc_t4(app, IDC_MAC_STEPS)) > 0;
    const trail_t *t = m ? &trails[app->selected_macro_idx] : NULL;
    HWND focus = GetFocus();
    static const int picked[] = {IDC_MAC_EDIT, IDC_MAC_UP, IDC_MAC_DOWN, IDC_MAC_DEL_STEP};
    for (size_t i = 0; i < ARRAYSIZE(picked); ++i) EnableWindow(kc_t4(app, picked[i]), edit && some);
    EnableWindow(kc_t4(app, IDC_MAC_MORE), edit);
    EnableWindow(kc_t4(app, IDC_MAC_TEXT), edit);
    EnableWindow(kc_t4(app, IDC_MAC_UNDO), !app->recording_macro && (gone.on || (t && t->state && t->at > 0)));
    EnableWindow(kc_t4(app, IDC_MAC_REDO), !app->recording_macro && t && t->state && t->at < t->end);
    EnableWindow(kc_t4(app, IDC_MAC_WRITE_DEV), app->dev.online && edit && m->event_count > 0U);
    /* A disabled button would keep the keyboard focus and swallow the next key. */
    if (focus && GetParent(focus) == app->tab_pages[3] && !IsWindowEnabled(focus))
        SetFocus(IsWindowVisible(kc_t4(app, IDC_MAC_STEPS)) ? kc_t4(app, IDC_MAC_STEPS) : kc_t4(app, IDC_MAC_LIST));
}

/* Playback in plain words: how to start it, how long it takes and what it replaces. */
static void sync_summary(kc_gui_app_t *app) {
    const kc_m7_macro_t *m = kc_cur_macro(app);
    wchar_t text[640] = L"", button[48], length[32], now[96];
    uint8_t hw = target_button(app);
    button_label(hw, button, 48);
    if (m && m->event_count) {
        uint32_t ms = kc_macro_times(m, NULL);
        kc_macro_length(ms, length, 32);
        int n = 0;
        if (m->loop_mode == KC_M7_MLOOP_HOLD) n = swprintf(text, 640, L"Hold %ls to repeat the macro until you let go.", button);
        else if (m->loop_mode == KC_M7_MLOOP_TOGGLE)
            n = swprintf(text, 640, L"Press %ls to start repeating, and press it again to stop.", button);
        else if (m->loop_mode == KC_M7_MLOOP_DOUBLE_PRESS)
            n = swprintf(text, 640, L"Double-press %ls to start repeating, and again to stop.", button);
        else if (m->loop_count > 1U)
            n = swprintf(text, 640, L"Press %ls to run the macro %u times.", button, (unsigned)m->loop_count);
        else n = swprintf(text, 640, L"Press %ls to run the macro once.", button);
        n += swprintf(text + n, 640U - (size_t)n, L" One run takes %ls.\n\n", length);
        size_t count = 0;
        (void)kc_m7_buttons(&count);
        for (size_t i = 0; app->dev.online && i < count; ++i) {
            const kc_m7_key_binding_t *b = &app->dev.snap.keys[i];
            if (b->button_index != hw) continue;
            char does[96];
            if (button_with(app, m) == (int)i) {
                swprintf(text + n, 640U - (size_t)n, L"%ls already runs this macro.", button);
                break;
            }
            kc_m7_format_binding(b, does, sizeof(does));
            kc_gui_utf8_to_wide(does, now, 96);
            swprintf(text + n, 640U - (size_t)n, L"%ls is set to %ls now. Writing the macro replaces that.", button, now);
            break;
        }
        if (!app->dev.online) swprintf(text + n, 640U - (size_t)n, L"Connect the mouse to write the macro.");
    } else {
        wcscpy(text, m ? L"This macro has no steps yet." : L"Choose or create a macro first.");
    }
    wchar_t old[640];
    GetWindowTextW(kc_t4(app, IDC_MAC_SUMMARY), old, 640);
    if (wcscmp(old, text)) SetWindowTextW(kc_t4(app, IDC_MAC_SUMMARY), text);
}

void kc_gui_macros_sync(kc_gui_app_t *app) {
    HWND lb = kc_t4(app, IDC_MAC_LIST);
    bool prev = app->suppressing_sync;
    app->suppressing_sync = true;
    LRESULT top = SendMessageW(lb, LB_GETTOPINDEX, 0, 0);
    SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
    SendMessageW(lb, LB_RESETCONTENT, 0, 0);
    for (uint8_t i = 0U; i < app->library.count; ++i) {
        wchar_t w[80], label[128], length[32];
        kc_gui_utf8_to_wide(app->library.macros[i].name, w, 80);
        kc_macro_length(kc_macro_times(&app->library.macros[i], NULL), length, 32);
        swprintf(label, 128, L"%ls, %u steps, %ls", w, (unsigned)app->library.macros[i].event_count, length);
        SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)label);
    }
    if (app->library.count == 0U) {
        app->selected_macro_idx = -1;
    } else if (app->selected_macro_idx < 0 || app->selected_macro_idx >= (int)app->library.count) {
        app->selected_macro_idx = 0;
    }
    SendMessageW(lb, LB_SETTOPINDEX, (WPARAM)top, 0);
    if (app->selected_macro_idx >= 0) {
        SendMessageW(lb, LB_SETCURSEL, (WPARAM)app->selected_macro_idx, 0);
    }
    SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(lb, NULL, TRUE);

    const kc_m7_macro_t *m = kc_cur_macro(app);
    bool have_m = (m != NULL);
    bool is_rep_cnt = have_m && (m->loop_mode == 0U);
    bool is_fixed = have_m && (m->fixed_delay_ms > 0U);
    HWND name = kc_t4(app, IDC_MAC_NAME_ED), focus = GetFocus();
    bool other = shown != app->selected_macro_idx;
    /* A refresh from the mouse must not wipe what is being typed. */
    if (other || focus != name || !SendMessageW(name, EM_GETMODIFY, 0, 0)) show_name(app);
    if (have_m) {
        wchar_t cw[16], dw[16];
        HWND count = kc_t4(app, IDC_MAC_LCNT_ED), delay = kc_t4(app, IDC_MAC_FDLY_ED);
        SendMessageW(kc_t4(app, IDC_MAC_LOOP_CB), CB_SETCURSEL, (WPARAM)m->loop_mode, 0);
        _snwprintf(cw, 16, L"%u", (unsigned)(m->loop_count ? m->loop_count : 1U));
        if (other || focus != count) SetWindowTextW(count, cw);
        SendMessageW(kc_t4(app, IDC_MAC_DMODE_CB), CB_SETCURSEL, is_fixed ? 1 : 0, 0);
        _snwprintf(dw, 16, L"%u", (unsigned)(is_fixed ? m->fixed_delay_ms : 200U));
        if (other || focus != delay) SetWindowTextW(delay, dw);
    }
    if (other) {
        picking = true;
        ListView_SetItemState(kc_t4(app, IDC_MAC_STEPS), -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        picking = false;
        shown = app->selected_macro_idx;
        note_edit(app); /* the starting point for undo */
    }
    static const int with_macro[] = {IDC_MAC_NAME_ED, IDC_MAC_DUP, IDC_MAC_DELETE, IDC_MAC_KEY_CB, IDC_MAC_PICK, IDC_MAC_KACT_CB, IDC_MAC_ADD_KEY,
                                     IDC_MAC_MBTN_CB, IDC_MAC_ADD_MOU, IDC_MAC_DLY_ED, IDC_MAC_ADD_DLY, IDC_MAC_RECORD, IDC_MAC_LOOP_CB,
                                     IDC_MAC_DMODE_CB};
    for (size_t i = 0; i < ARRAYSIZE(with_macro); ++i) EnableWindow(kc_t4(app, with_macro[i]), have_m);
    kc_t4_sync_mouse_action_enable(app, have_m);
    EnableWindow(kc_t4(app, IDC_MAC_LCNT_ED), is_rep_cnt);
    EnableWindow(kc_t4(app, IDC_MAC_FDLY_ED), is_fixed);
    EnableWindow(kc_t4(app, IDC_MAC_IMP_BTN), app->dev.online);
    refresh_steps(app);
    sync_summary(app);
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
    if (lc > 100 && lc != (long)m->loop_count) lc = 100; /* keep a higher count read from a mouse */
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

/* ============================================================================
 * Preview
 * ========================================================================== */

static struct {
    bool on;
    double began, speed;
    int row;
    bool picked[KC_STEPS]; /* the selection to put back */
} preview;

static void stop_preview(kc_gui_app_t *app, bool restore) {
    if (!preview.on) return;
    preview.on = false;
    KillTimer(app->hwnd, TIMER_PREVIEW);
    kc_macro_timeline_head(-1);
    if (restore) set_picked(app, preview.picked);
}

static void start_preview(kc_gui_app_t *app) {
    const kc_m7_macro_t *m = kc_cur_macro(app);
    if (!m || !m->event_count) {
        kc_gui_set_status(app, L"Record or add a step to preview timing.");
        return;
    }
    uint32_t total = kc_macro_times(m, NULL);
    if (!total) {
        kc_gui_set_status(app, L"Nothing to preview. Without delays, all steps run at once.");
        return;
    }
    read_picked(app, preview.picked, NULL, NULL);
    preview.on = true;
    preview.row = -1;
    preview.speed = total < 800U ? total / 800.0 : 1.0; /* too short to follow at full speed */
    preview.began = now_ms();
    SetTimer(app->hwnd, TIMER_PREVIEW, 15, NULL);
    kc_gui_set_status(app, preview.speed < 1.0 ? L"Slowed down so you can follow it. Nothing is sent. Ctrl+P stops."
                                               : L"Preview only, nothing is sent. Ctrl+P stops.");
}

static void preview_tick(kc_gui_app_t *app) {
    const kc_m7_macro_t *m = kc_cur_macro(app);
    if (!preview.on) return;
    if (!m || app->active_tab != 3 || app->subtab_macros != 0) {
        stop_preview(app, true);
        return;
    }
    double at = (now_ms() - preview.began) * preview.speed;
    if (at >= facts.at[m->event_count]) {
        stop_preview(app, true);
        kc_gui_set_status(app, L"Preview finished.");
        return;
    }
    int row = 0;
    while (row + 1 < (int)m->event_count && facts.at[row + 1] <= at) ++row;
    if (row != preview.row) {
        preview.row = row;
        pick_range(app, row, 1);
    }
    kc_macro_timeline_head(at);
}

void kc_gui_macros_timer(kc_gui_app_t *app, WPARAM id) {
    if (id == TIMER_PREVIEW) preview_tick(app);
    if (id == TIMER_SAVE) save_now(app);
    if (id == TIMER_RECORD) {
        KillTimer(app->hwnd, TIMER_RECORD);
        if (app->recording_macro) show_recorded(app);
    }
}

/* ============================================================================
 * Commands
 * ========================================================================== */

/* Take over the name field. Returns false when it is empty and the old name came back. */
static bool commit_name(kc_gui_app_t *app) {
    kc_m7_macro_t *m = kc_cur_macro(app);
    HWND field = kc_t4(app, IDC_MAC_NAME_ED);
    if (!m || !SendMessageW(field, EM_GETMODIFY, 0, 0)) return true;
    wchar_t text[KC_M7_MACRO_NAME_CAP] = L"";
    char name[KC_M7_MACRO_NAME_CAP] = {0};
    GetWindowTextW(field, text, (int)KC_M7_MACRO_NAME_CAP);
    const wchar_t *start = text;
    while (*start == L' ' || *start == L'\t') start++;
    size_t len = wcslen(start);
    while (len && (start[len - 1U] == L' ' || start[len - 1U] == L'\t')) --len;
    text[(size_t)(start - text) + len] = 0;
    if (len) kc_gui_wide_to_utf8(start, name, sizeof(name));
    if (!name[0]) {
        show_name(app);
        kc_gui_set_status(app, L"A macro needs a name, so the old one was kept.");
        return false;
    }
    if (strcmp(name, m->name)) memcpy(m->name, name, sizeof(m->name));
    show_name(app);
    InvalidateRect(kc_t4(app, IDC_MAC_LIST), NULL, FALSE);
    return true;
}

/* Finish what is open in the fields before another macro or page takes over. */
static void settle(kc_gui_app_t *app) {
    kc_gui_macros_stop_recording(app, NULL);
    stop_preview(app, true);
    if (!kc_cur_macro(app)) return;
    commit_name(app);
    kc_t4_read_footer_into_macro(app, kc_cur_macro(app));
    note_edit(app);
}

void kc_gui_macros_flush_footer(kc_gui_app_t *app) {
    if (app && app->tab_pages[3]) settle(app);
}

static void show_library(kc_gui_app_t *app) {
    shown = -2; /* the same row can hold another macro now */
    save_now(app);
    kc_gui_macros_sync(app);
}

/* Returns the place the macro got, or -1 when the library is full. */
static int take_macro(kc_gui_app_t *app, const kc_m7_macro_t *from, int index) {
    char name[KC_M7_MACRO_NAME_CAP] = {0};
    kc_m7_macro_t copy = *from;
    free_name(app, copy.name, name);
    kc_m7_macro_t *m = add_macro(app, index);
    if (!m) return -1;
    *m = copy;
    memcpy(m->name, name, sizeof(m->name));
    gone.on = false;
    return index;
}

void kc_gui_macros_on_device_macro_loaded(kc_gui_app_t *app, const kc_m7_macro_t *macro) {
    if (!app || !macro || macro->event_count == 0U) return;
    settle(app);
    for (int i = 0; i < (int)app->library.count; ++i) {
        if (!kc_macro_same(&app->library.macros[i], macro)) continue;
        app->selected_macro_idx = i; /* no second copy of a macro that is already here */
        shown = -2;
        return;
    }
    if (library_full(app)) return;
    take_macro(app, macro, app->library.count);
    shown = -2;
    save_now(app);
}

static bool insert_steps(kc_gui_app_t *app, const kc_m7_macro_event_t *steps, unsigned count, const wchar_t *status) {
    kc_m7_macro_t *m = kc_cur_macro(app);
    bool picked[KC_STEPS];
    int last = -1;
    if (!m || !count) return false;
    read_picked(app, picked, NULL, &last);
    unsigned at = last < 0 ? m->event_count : (unsigned)last + 1U;
    if (!kc_macro_insert(m, at, steps, count)) {
        wchar_t text[128];
        swprintf(text, 128, L"This needs %u free steps, and the macro has %u left. It can hold 200.", count,
                 (unsigned)KC_STEPS - m->event_count);
        kc_pop_message(app->hwnd, text, L"Macro is full", MB_OK | MB_ICONWARNING);
        return false;
    }
    refresh_steps(app);
    pick_range(app, (int)at, (int)count);
    if (status) kc_gui_set_status(app, status);
    return true;
}

static void add_step(kc_gui_app_t *app, bool mouse) {
    HWND box = kc_t4(app, mouse ? IDC_MAC_MBTN_CB : IDC_MAC_KEY_CB);
    LRESULT row = SendMessageW(box, CB_GETCURSEL, 0, 0);
    LRESULT action = SendMessageW(kc_t4(app, mouse ? IDC_MAC_MACT_CB : IDC_MAC_KACT_CB), CB_GETCURSEL, 0, 0);
    if (row < 0) return;
    uint16_t value = (uint16_t)SendMessageW(box, CB_GETITEMDATA, (WPARAM)row, 0);
    kc_m7_macro_event_t steps[2];
    if (mouse && (value & 0x100U)) {
        steps[0] = (kc_m7_macro_event_t){KC_M7_MEV_MOUSE_SCROLL, true, (uint16_t)(value & 1U)};
        insert_steps(app, steps, 1, L"Wheel step added after the selected step.");
        return;
    }
    steps[0] = (kc_m7_macro_event_t){(uint8_t)(mouse ? KC_M7_MEV_MOUSE_BTN : KC_M7_MEV_KEY), action != 2, value};
    steps[1] = steps[0];
    steps[1].press = false;
    insert_steps(app, steps, action == 0 ? 2U : 1U, L"Added. New steps go after the selected one, or to the end.");
}

static void pick_key(kc_gui_app_t *app) {
    HWND box = kc_t4(app, IDC_MAC_KEY_CB);
    LRESULT row = SendMessageW(box, CB_GETCURSEL, 0, 0), count = SendMessageW(box, CB_GETCOUNT, 0, 0);
    uint8_t hid = row < 0 ? 0U : (uint8_t)SendMessageW(box, CB_GETITEMDATA, (WPARAM)row, 0);
    if (!kc_pick_key(app, L"Choose a key", NULL, 0, &hid)) return;
    for (row = 0; row < count; ++row)
        if (SendMessageW(box, CB_GETITEMDATA, (WPARAM)row, 0) == hid) SendMessageW(box, CB_SETCURSEL, (WPARAM)row, 0);
    SetFocus(kc_t4(app, IDC_MAC_ADD_KEY)); /* Enter adds it */
}

static void add_delay(kc_gui_app_t *app) {
    BOOL read = FALSE;
    UINT ms = GetDlgItemInt(app->tab_pages[3], IDC_MAC_DLY_ED, &read, FALSE);
    if (!read || ms < 1 || ms > KC_DELAY_MOST) {
        kc_gui_set_status(app, L"A delay can be 1 to 60000 ms.");
        return;
    }
    kc_m7_macro_event_t step = {KC_M7_MEV_DELAY, false, (uint16_t)ms};
    const kc_m7_macro_t *m = kc_cur_macro(app);
    insert_steps(app, &step, 1, m && m->fixed_delay_ms ? L"Delay added, but the fixed interval under Playback & Bind replaces it."
                                                       : L"Delay added. Double-click it to change its length.");
}

static void edit_step(kc_gui_app_t *app) {
    kc_m7_macro_t *m = kc_cur_macro(app);
    bool picked[KC_STEPS];
    int row = -1;
    unsigned delays = 0;
    uint16_t value = 0;
    if (!m || !read_picked(app, picked, &row, NULL) || row < 0 || row >= (int)m->event_count) return;
    kc_m7_macro_event_t step = m->events[row];
    for (int i = 0; i < (int)m->event_count; ++i) delays += picked[i] && m->events[i].kind == KC_M7_MEV_DELAY;
    int mate = step.kind == KC_M7_MEV_DELAY ? -1 : facts.mate[row];
    if (!kc_macro_ask_step(app, &step, delays, mate >= 0, &value)) return;
    if (step.kind == KC_M7_MEV_DELAY) {
        kc_macro_retime(m, picked, KC_DELAY_SET, value);
    } else {
        m->events[row].value = value;
        if (mate >= 0) m->events[mate].value = value;
    }
    refresh_steps(app);
    kc_gui_set_status(app, L"Step changed. Press Ctrl+Z to undo.");
}

static void repair(kc_gui_app_t *app) {
    kc_m7_macro_t *m = kc_cur_macro(app);
    int fixed = m ? kc_macro_repair(m) : 0;
    wchar_t text[96];
    if (fixed < 0) {
        kc_gui_set_status(app, L"There is no room for the missing releases. Delete a few steps first.");
        return;
    }
    refresh_steps(app);
    if (fixed) swprintf(text, 96, L"Fixed %d step%ls. Press Ctrl+Z to undo.", fixed, fixed == 1 ? L"" : L"s");
    else wcscpy(text, L"Every press already has its release.");
    kc_gui_set_status(app, text);
}

static kc_m7_macro_event_t clip[KC_STEPS];
static unsigned clip_count;

static void copy_steps(kc_gui_app_t *app, bool cut) {
    kc_m7_macro_t *m = kc_cur_macro(app);
    bool picked[KC_STEPS];
    int first = 0;
    unsigned count = read_picked(app, picked, &first, NULL);
    wchar_t text[96];
    if (!m || !count) return;
    clip_count = 0;
    for (unsigned i = 0; i < m->event_count; ++i)
        if (picked[i]) clip[clip_count++] = m->events[i];
    if (cut) {
        kc_macro_remove(m, picked);
        refresh_steps(app);
        pick_range(app, first < (int)m->event_count ? first : (int)m->event_count - 1, m->event_count ? 1 : 0);
    }
    swprintf(text, 96, L"%ls %u step%ls. Ctrl+V adds them after the selected step, in any macro.", cut ? L"Cut" : L"Copied", count,
             count == 1U ? L"" : L"s");
    kc_gui_set_status(app, text);
}

static void steps_menu(kc_gui_app_t *app, int x, int y, const RECT *avoid) {
    const kc_m7_macro_t *m = kc_cur_macro(app);
    if (!m || app->recording_macro) return;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    unsigned some = ListView_GetSelectedCount(kc_t4(app, IDC_MAC_STEPS)) ? 0U : KC_MENU_GRAYED, any = m->event_count ? 0U : KC_MENU_GRAYED;
    unsigned delays = 0;
    for (unsigned i = 0; i < m->event_count; ++i) delays += m->events[i].kind == KC_M7_MEV_DELAY;
    kc_menu_item(menu, IDC_MAC_EDIT, L"&Edit...\tEnter", KC_GLYPH_EDIT, some);
    kc_menu_item(menu, IDC_MAC_CUT, L"Cu&t\tCtrl+X", KC_GLYPH_NONE, some);
    kc_menu_item(menu, IDC_MAC_COPY, L"&Copy\tCtrl+C", KC_GLYPH_COPY, some);
    kc_menu_item(menu, IDC_MAC_PASTE, L"&Paste\tCtrl+V", KC_GLYPH_NONE, clip_count ? 0U : KC_MENU_GRAYED);
    kc_menu_item(menu, IDC_MAC_DUP_STEP, L"D&uplicate\tCtrl+D", KC_GLYPH_NONE, some);
    kc_menu_item(menu, IDC_MAC_ALL, L"Select &all\tCtrl+A", KC_GLYPH_NONE, any);
    kc_menu_line(menu);
    kc_menu_item(menu, IDC_MAC_TEXT, L"T&ype text...", KC_GLYPH_NONE, 0);
    kc_menu_item(menu, IDC_MAC_DELAYS, L"Change &delays...", KC_GLYPH_CLOCK, delays ? 0U : KC_MENU_GRAYED);
    kc_menu_item(menu, IDC_MAC_FIX, L"&Fix keys without a pair", KC_GLYPH_CHECK, facts.bad ? 0U : KC_MENU_GRAYED);
    kc_menu_line(menu);
    kc_menu_item(menu, IDC_MAC_CLR_STEP, L"Clear a&ll steps", KC_GLYPH_DELETE, any | KC_MENU_DANGER);
    UINT picked = kc_menu_run(app->hwnd, menu, avoid ? TPM_RIGHTALIGN | TPM_TOPALIGN : TPM_LEFTALIGN | TPM_TOPALIGN, x, y, avoid);
    if (picked) PostMessageW(app->hwnd, WM_COMMAND, picked, 0);
}

static void change_delays(kc_gui_app_t *app) {
    kc_m7_macro_t *m = kc_cur_macro(app);
    bool picked[KC_STEPS];
    unsigned delays = 0, value = 0;
    kc_delay_change change = KC_DELAY_SET;
    if (!m) return;
    read_picked(app, picked, NULL, NULL);
    for (unsigned i = 0; i < m->event_count; ++i) delays += picked[i] && m->events[i].kind == KC_M7_MEV_DELAY;
    const bool *only = delays > 1U ? picked : NULL; /* one selected delay has Edit */
    if (!kc_macro_ask_delays(app, m, only, &change, &value)) return;
    unsigned changed = kc_macro_retime(m, only, change, value);
    wchar_t text[96];
    refresh_steps(app);
    if (change == KC_DELAY_REMOVE) pick_range(app, 0, 0);
    swprintf(text, 96, L"%ls %u delay%ls. Press Ctrl+Z to undo.", change == KC_DELAY_REMOVE ? L"Removed" : L"Changed", changed,
             changed == 1U ? L"" : L"s");
    kc_gui_set_status(app, text);
}

static void delete_macro(kc_gui_app_t *app) {
    int index = app->selected_macro_idx;
    kc_m7_macro_library_t *lib = &app->library;
    if (index < 0 || index >= (int)lib->count) return;
    settle(app);
    free(gone.trail.state);
    gone.on = true;
    gone.index = index;
    gone.macro = lib->macros[index];
    gone.trail = trails[index];
    size_t tail = (size_t)(lib->count - 1 - index);
    memmove(&lib->macros[index], &lib->macros[index + 1], tail * sizeof(lib->macros[0]));
    memmove(&trails[index], &trails[index + 1], tail * sizeof(trails[0]));
    lib->count--;
    memset(&trails[lib->count], 0, sizeof(trails[0]));
    if (index >= (int)lib->count) app->selected_macro_idx = (int)lib->count - 1;
    show_library(app);
    wchar_t name[80], text[160];
    kc_gui_utf8_to_wide(gone.macro.name, name, 80);
    swprintf(text, 160, L"Deleted %ls. Undo brings it back.", name);
    kc_gui_set_status(app, text);
}

static void import_pack(kc_gui_app_t *app) {
    kc_m7_macro_pack_t *pack = (kc_m7_macro_pack_t *)calloc(1U, sizeof(kc_m7_macro_pack_t));
    if (!pack) return;
    if (kc_gui_import_macro_pack_dialog(app->hwnd, pack) && !library_full(app)) {
        int first = app->library.count;
        unsigned added = 0;
        while (added < pack->count && take_macro(app, &pack->macros[added], app->library.count) >= 0) ++added;
        app->selected_macro_idx = first;
        show_library(app);
        wchar_t text[128];
        if (added < pack->count)
            swprintf(text, 128, L"Imported %u of %u macros. The library is full now.", added, (unsigned)pack->count);
        else swprintf(text, 128, L"Imported %u macro%ls.", added, added == 1U ? L"" : L"s");
        kc_gui_set_status(app, text);
    }
    free(pack);
}

static void write_macro(kc_gui_app_t *app) {
    settle(app);
    const kc_m7_macro_t *m = kc_cur_macro(app);
    kc_gui_job_t job;
    memset(&job, 0, sizeof(job));
    if (!m || !kc_m7_prepare_macro_for_tx(m, &job.macro) || job.macro.event_count == 0U) {
        kc_pop_message(app->hwnd, L"Add at least one key or mouse action first. A fixed interval skips the delays.",
                       L"Nothing to write", MB_OK | MB_ICONWARNING);
        return;
    }
    if (kc_macro_pairs(m, NULL, NULL)) {
        if (!kc_pop_confirm(app->hwnd, KC_TONE_WARN, L"Some keys have no pair",
                            L"A key or button in this macro is never released, or is released before it is pressed. It could stay held "
                            L"down on your PC.\n\nFixing adds the missing releases at the end and removes the extra steps.",
                            L"Fix and write", L"Go back"))
            return;
        repair(app);
        note_edit(app);
        if (kc_macro_pairs(m, NULL, NULL) || !kc_m7_prepare_macro_for_tx(m, &job.macro)) return;
    }
    save_now(app);
    uint8_t hw = target_button(app);
    if (!kc_gui_confirm_left_click_change(app, hw, false)) return;
    job.kind = KC_JOB_WRITE_MACRO;
    job.u8_arg = hw;
    kc_gui_enqueue_job(app, &job, L"Writing macro to mouse button...");
}

static void show_page(kc_gui_app_t *app, int next) {
    if (app->subtab_macros == next) return;
    settle(app);
    app->subtab_macros = next;
    RECT prc;
    GetClientRect(app->tab_pages[3], &prc);
    kc_gui_macros_layout(app, &prc);
    kc_gui_macros_sync(app);
    InvalidateRect(app->tab_pages[3], NULL, TRUE);
    kc_gui_recover_hidden_focus(app);
}

/* Fields report through notifications, everything else is a click, a key or a menu item. */
static bool field_changed(kc_gui_app_t *app, WORD id, WORD code) {
    kc_m7_macro_t *m = kc_cur_macro(app);
    switch (id) {
    case IDC_MAC_LIST:
        if (code != LBN_SELCHANGE) return false;
        {
            int row = (int)SendMessageW(kc_t4(app, IDC_MAC_LIST), LB_GETCURSEL, 0, 0);
            settle(app);
            if (row >= 0 && row < (int)app->library.count) app->selected_macro_idx = row;
            kc_gui_macros_sync(app);
        }
        return true;
    case IDC_MAC_NAME_ED:
        /* The list is filled again afterwards: this can run in the middle of a click on it. */
        if (code == EN_KILLFOCUS && SendMessageW(kc_t4(app, IDC_MAC_NAME_ED), EM_GETMODIFY, 0, 0) && commit_name(app)) {
            PostMessageW(app->hwnd, WM_COMMAND, IDC_MAC_RENAME, 0);
        }
        return code == EN_KILLFOCUS;
    case IDC_MAC_MBTN_CB:
        if (code == CBN_SELCHANGE) kc_t4_sync_mouse_action_enable(app, m != NULL);
        return code == CBN_SELCHANGE;
    case IDC_MAC_TGT_CB:
        if (code != CBN_SELCHANGE) return false;
        sync_summary(app);
        InvalidateRect(kc_t4(app, IDC_SEG_T4_PLAY), NULL, FALSE);
        return true;
    case IDC_MAC_LOOP_CB:
    case IDC_MAC_DMODE_CB:
        if (code != CBN_SELCHANGE) return false;
        break;
    case IDC_MAC_LCNT_ED:
    case IDC_MAC_FDLY_ED:
        if (code != EN_KILLFOCUS) return false;
        break;
    default: return false;
    }
    if (!m) return true;
    kc_t4_read_footer_into_macro(app, m);
    EnableWindow(kc_t4(app, IDC_MAC_LCNT_ED), m->loop_mode == KC_M7_MLOOP_COUNT);
    EnableWindow(kc_t4(app, IDC_MAC_FDLY_ED), m->fixed_delay_ms > 0U);
    if (id == IDC_MAC_LCNT_ED) SetDlgItemInt(app->tab_pages[3], id, m->loop_count, FALSE);
    if (id == IDC_MAC_FDLY_ED && m->fixed_delay_ms) SetDlgItemInt(app->tab_pages[3], id, m->fixed_delay_ms, FALSE);
    refresh_steps(app);
    sync_summary(app);
    return true;
}

static bool macro_command(kc_gui_app_t *app, WORD id, WORD code) {
    if (field_changed(app, id, code)) return true;
    if (code != BN_CLICKED) return false;
    kc_m7_macro_t *m = kc_cur_macro(app);
    if (app->recording_macro && id >= IDC_MAC_LIST && id <= IDC_MAC_LAST && id != IDC_MAC_RECORD) {
        kc_gui_macros_stop_recording(app, NULL);
        note_edit(app);
    }
    switch (id) {
    case IDC_SEG_T4_STEPS: show_page(app, 0); break;
    case IDC_SEG_T4_PLAY: show_page(app, 1); break;
    case IDC_MAC_NEW:
        settle(app);
        if (library_full(app)) break;
        {
            kc_m7_macro_t blank = {.loop_count = 1U};
            for (unsigned n = app->library.count + 1U; n < 100U; ++n) {
                snprintf(blank.name, sizeof(blank.name), "Macro %u", n);
                if (!name_taken(app, blank.name)) break;
            }
            take_macro(app, &blank, app->library.count);
        }
        show_library(app);
        kc_gui_set_status(app, L"New macro. Record it, or add steps below.");
        break;
    case IDC_MAC_DUP:
        if (!m) break;
        settle(app);
        if (library_full(app)) break;
        take_macro(app, m, app->selected_macro_idx + 1);
        show_library(app);
        kc_gui_set_status(app, L"Macro duplicated. Changes to the copy leave the original alone.");
        break;
    case IDC_MAC_RENAME:
        if (commit_name(app)) kc_gui_macros_sync(app);
        break;
    case IDC_MAC_DELETE: delete_macro(app); break;
    case IDC_MAC_IMP_BTN: {
        settle(app);
        LRESULT row = SendMessageW(kc_t4(app, IDC_MAC_IMP_CB), CB_GETCURSEL, 0, 0);
        if (row < 0) break;
        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_READ_MACRO;
        job.u8_arg = (uint8_t)SendMessageW(kc_t4(app, IDC_MAC_IMP_CB), CB_GETITEMDATA, (WPARAM)row, 0);
        kc_gui_enqueue_job(app, &job, L"Importing macro from mouse...");
        break;
    }
    case IDC_MAC_EXP_PACK:
        settle(app);
        if (kc_gui_export_macro_pack_dialog(app->hwnd, &app->library)) kc_gui_set_status(app, L"Macro pack exported to JSON.");
        break;
    case IDC_MAC_IMP_PACK:
        settle(app);
        import_pack(app);
        break;
    case IDC_MAC_WRITE_DEV: write_macro(app); break;
    case IDC_MAC_RECORD:
        if (app->recording_macro) kc_gui_macros_stop_recording(app, NULL);
        else start_recording(app);
        break;
    case IDC_MAC_ADD_KEY: add_step(app, false); break;
    case IDC_MAC_ADD_MOU: add_step(app, true); break;
    case IDC_MAC_ADD_DLY: add_delay(app); break;
    case IDC_MAC_EDIT: edit_step(app); break;
    case IDC_MAC_TEXT: {
        kc_m7_macro_event_t steps[KC_STEPS];
        if (!m) break;
        if (m->event_count + 2U > KC_STEPS) {
            kc_gui_set_status(app, L"This macro has no room for more keys. Delete some steps first.");
            break;
        }
        unsigned count = kc_macro_ask_text(app, (unsigned)KC_STEPS - m->event_count, m->fixed_delay_ms, steps);
        wchar_t text[96];
        swprintf(text, 96, L"Added %u steps. Press Ctrl+Z to undo.", count);
        if (count) insert_steps(app, steps, count, text);
        break;
    }
    case IDC_MAC_UP:
    case IDC_MAC_DOWN: {
        bool picked[KC_STEPS];
        unsigned count = read_picked(app, picked, NULL, NULL);
        if (!m || !count || !kc_macro_nudge(m, picked, id == IDC_MAC_UP)) break;
        refresh_steps(app);
        set_picked(app, picked);
        report_move(app, count, ListView_GetNextItem(kc_t4(app, IDC_MAC_STEPS), -1, LVNI_SELECTED));
        break;
    }
    case IDC_MAC_DEL_STEP: {
        bool picked[KC_STEPS];
        int first = 0;
        if (!m || !read_picked(app, picked, &first, NULL)) break;
        unsigned removed = kc_macro_remove(m, picked);
        refresh_steps(app);
        pick_range(app, first < (int)m->event_count ? first : (int)m->event_count - 1, m->event_count ? 1 : 0);
        wchar_t text[96];
        swprintf(text, 96, L"Deleted %u step%ls. Press Ctrl+Z to undo.", removed, removed == 1U ? L"" : L"s");
        kc_gui_set_status(app, text);
        break;
    }
    case IDC_MAC_CUT: copy_steps(app, true); break;
    case IDC_MAC_COPY: copy_steps(app, false); break;
    case IDC_MAC_PASTE: insert_steps(app, clip, clip_count, L"Pasted. Press Ctrl+Z to undo."); break;
    case IDC_MAC_DUP_STEP: {
        kc_m7_macro_event_t steps[KC_STEPS];
        bool picked[KC_STEPS];
        unsigned count = 0;
        read_picked(app, picked, NULL, NULL);
        for (unsigned i = 0; m && i < m->event_count; ++i)
            if (picked[i]) steps[count++] = m->events[i];
        insert_steps(app, steps, count, L"Duplicated after the selection. Press Ctrl+Z to undo.");
        break;
    }
    case IDC_MAC_ALL:
        if (m) pick_range(app, 0, m->event_count);
        break;
    case IDC_MAC_DELAYS: change_delays(app); break;
    case IDC_MAC_FIX: repair(app); break;
    case IDC_MAC_PICK: pick_key(app); break;
    case IDC_MAC_CLR_STEP:
        if (!m || !m->event_count) break;
        m->event_count = 0U;
        refresh_steps(app);
        kc_gui_set_status(app, L"All steps cleared. Press Ctrl+Z to bring them back.");
        break;
    case IDC_MAC_MORE: {
        RECT r;
        GetWindowRect(kc_t4(app, IDC_MAC_MORE), &r);
        steps_menu(app, r.right, r.bottom + kc_scale(app, 4), &r);
        break;
    }
    default: return false;
    }
    return true;
}

bool kc_gui_macros_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl) {
    (void)ctrl;
    if (!app || app->suppressing_sync || !app->tab_pages[3]) return false;
    if (!((id >= IDC_MAC_LIST && id <= IDC_MAC_LAST) || id == IDC_SEG_T4_STEPS || id == IDC_SEG_T4_PLAY)) return false;
    if ((id == IDC_MAC_UNDO || id == IDC_MAC_REDO) && code == BN_CLICKED) {
        kc_gui_macro_action(app, id == IDC_MAC_UNDO ? 'Z' : 'Y');
        return true;
    }
    if (code == BN_CLICKED) stop_preview(app, true);
    if (!app->recording_macro) note_edit(app);
    bool handled = macro_command(app, id, code);
    if (handled && !app->recording_macro) note_edit(app);
    if (handled) sync_buttons(app);
    return handled;
}

static void undo_redo(kc_gui_app_t *app, bool redo) {
    settle(app);
    if (!redo && gone.on) {
        if (library_full(app)) return;
        kc_m7_macro_t *m = add_macro(app, gone.index);
        if (!m) return;
        *m = gone.macro;
        trails[gone.index] = gone.trail;
        memset(&gone.trail, 0, sizeof(gone.trail));
        gone.on = false;
        show_library(app);
        kc_gui_set_status(app, L"The deleted macro is back.");
        return;
    }
    kc_m7_macro_t *m = kc_cur_macro(app);
    trail_t *t = m ? &trails[app->selected_macro_idx] : NULL;
    if (!t || !t->state || (redo ? t->at >= t->end : t->at <= 0)) {
        kc_gui_set_status(app, redo ? L"Nothing to redo." : L"Nothing to undo in this macro.");
        return;
    }
    kc_m7_macro_t before = *m;
    t->at += redo ? 1 : -1;
    *m = t->state[t->at];
    unsigned first = 0, count = kc_macro_changed(&before, m, &first);
    save_soon(app);
    show_name(app);
    kc_gui_macros_sync(app);
    if (count) pick_range(app, (int)first, (int)count); /* show what came back */
    kc_gui_set_status(app, redo ? L"Change redone." : L"Change undone.");
}

void kc_gui_macro_action(kc_gui_app_t *app, WPARAM key) {
    if (!app || app->recording_macro) {
        if (app && key == 'P') kc_gui_set_status(app, L"Stop recording to preview timing.");
        return;
    }
    if (key == 'Z' || key == 'Y') {
        stop_preview(app, true);
        undo_redo(app, key == 'Y');
        return;
    }
    if (preview.on) {
        stop_preview(app, true);
        kc_gui_set_status(app, L"Preview stopped.");
        return;
    }
    show_page(app, 0);
    start_preview(app);
}

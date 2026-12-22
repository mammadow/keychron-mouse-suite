#pragma once
#include "gui_state.h"

/* Dialogs built on the shared popup frame. Sizes are in 96-DPI units. */

/** Shared handling for a dialog procedure: frame, buttons, colors, lists. True when *ret is final. */
bool kc_dialog_base(kc_gui_app_t *app, HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam, INT_PTR *ret);
/** Name a control for screen readers when no label sits in front of it. Lists added below get their text. */
void kc_name_control(HWND ctrl, const wchar_t *name);
/** Create a themed child control. on_card blends its corners into a card instead of the canvas. */
HWND kc_dialog_add(kc_gui_app_t *app, HWND dlg, const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y,
                   int w, int h, int id, bool on_card);
HWND kc_dialog_button(kc_gui_app_t *app, HWND dlg, const wchar_t *text, int x, int y, int w, int h, int id,
                      kc_btn_role_t role);
/** Paint header and cards through one buffer. */
void kc_dialog_paint(kc_gui_app_t *app, HWND dlg, kc_glyph_t glyph, const wchar_t *subtitle,
                     const kc_gui_card_t *cards, int count);
typedef void (*kc_dialog_painter)(kc_gui_app_t *app, HDC dc, void *state);
/** Same, then let painter draw on top of the cards. */
void kc_dialog_paint_with(kc_gui_app_t *app, HWND dlg, kc_glyph_t glyph, const wchar_t *subtitle,
                          const kc_gui_card_t *cards, int count, kc_dialog_painter painter, void *state);
/** Small card with a label, a large value and a detail line. */
void kc_dialog_metric(const kc_gui_app_t *app, HDC dc, int x, int y, int w, int h, const wchar_t *label,
                      const wchar_t *value, const wchar_t *detail, COLORREF color);
/** One line of text at a position in 96-DPI units. */
void kc_dialog_text(const kc_gui_app_t *app, HDC dc, int x, int y, int w, int h, const wchar_t *text,
                    kc_pop_font_t font, COLORREF color, UINT align);
/** Set the frame and size, centered on the main window. Call from WM_INITDIALOG. */
void kc_dialog_place(kc_gui_app_t *app, HWND dlg, int w, int h);
/** Run proc as a modal dialog over the main window. state arrives as the WM_INITDIALOG lparam. */
void kc_dialog_run(kc_gui_app_t *app, const wchar_t *title, DLGPROC proc, void *state);
/** Card at a position in 96-DPI units. */
kc_gui_card_t kc_dialog_card(const kc_gui_app_t *app, int x, int y, int w, int h, const wchar_t *title,
                             const wchar_t *subtitle);

/** Ask for one line of text. Returns true with trimmed text. Empty text is refused unless a fallback
 *  name is given, which then shows as the placeholder. */
bool kc_dialog_prompt(kc_gui_app_t *app, const wchar_t *title, const wchar_t *subtitle, kc_glyph_t glyph,
                      const wchar_t *accept, const wchar_t *fallback, wchar_t *text, size_t cap);

enum { KC_TABLE_COLUMNS = 6, KC_ROW_MARK = 1, KC_ROW_MUTED = 2, KC_ROW_WARN = 4 };
typedef struct {
    wchar_t cell[KC_TABLE_COLUMNS][72];
    unsigned flags;
    unsigned mask; /* bits this row stands for in a table with check boxes, 0 when it cannot be chosen */
} kc_table_row;
typedef struct {
    const wchar_t *title, *subtitle, *heading, *aside, *note;
    kc_glyph_t glyph;
    int width, columns;
    const wchar_t *column[KC_TABLE_COLUMNS];
    int share[KC_TABLE_COLUMNS];
    const kc_table_row *rows;
    int count;
    /* Up to three buttons, first one primary. Defaults to a single Close button. */
    const wchar_t *button[3];
    int id[3];
    /* Optional check boxes. *ticked holds the chosen bits, and a button is enabled while one of its bits is ticked
     * (0 = always). The first button shows how many rows are ticked. */
    unsigned *ticked, need[3];
    const wchar_t *verb;
} kc_table_dialog;
/** Show rows in a list card. Returns the chosen button id, or IDCANCEL. */
int kc_dialog_table(kc_gui_app_t *app, const kc_table_dialog *spec);

typedef struct {
    unsigned bit;
    const wchar_t *name;
    wchar_t change[96], note[128];
} kc_review_row;
typedef enum { KC_REVIEW_CLOSE, KC_REVIEW_APPLY, KC_REVIEW_DISCARD } kc_review_action;
/** Choose which pending sections to apply or discard. *selected holds the ticked bits. */
kc_review_action kc_dialog_review(kc_gui_app_t *app, const wchar_t *target, const wchar_t *warning,
                                  const kc_review_row *rows, int count, unsigned *selected);

enum { KC_WS_CARDS = 9 };
typedef enum { KC_WS_EDIT, KC_WS_NEW, KC_WS_COPY, KC_WS_DELETE, KC_WS_RESET } kc_ws_action;
typedef struct kc_ws_model {
    wchar_t name[32];
    unsigned char order[KC_WS_CARDS];
    unsigned hidden, profile, size, shortcut, startup, theme, accent, solid, still;
    unsigned count, limit;
    const wchar_t *const *cards;
    const wchar_t *const *commands;
    /* Save one change. For New, Copy, Delete and Reset the callback refills the model. */
    void (*apply)(kc_gui_app_t *app, struct kc_ws_model *model, kc_ws_action action);
} kc_ws_model;
/** Edit workspace, card and appearance settings. Changes are saved as they are made. */
void kc_dialog_workspace(kc_gui_app_t *app, kc_ws_model *model);

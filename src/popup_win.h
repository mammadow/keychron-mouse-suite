#ifndef KEYCHRON_POPUP_WIN_H
#define KEYCHRON_POPUP_WIN_H

/* Themed dialogs, message boxes, menus and tooltips shared by the configurator and the tray.
 * UI thread only. Every size below is in 96-DPI units. */

#include "gui_theme.h"

/* Segoe Fluent Icons code points that also exist in Segoe MDL2 Assets (Windows 10). */
typedef enum kc_glyph {
    KC_GLYPH_NONE = 0,
    KC_GLYPH_CHEVRON_DOWN = 0xE70D,
    KC_GLYPH_CHEVRON_UP = 0xE70E,
    KC_GLYPH_EDIT = 0xE70F,
    KC_GLYPH_ADD = 0xE710,
    KC_GLYPH_CLOSE = 0xE711,
    KC_GLYPH_SETTINGS = 0xE713,
    KC_GLYPH_PIN = 0xE718,
    KC_GLYPH_LINK = 0xE71B,
    KC_GLYPH_REFRESH = 0xE72C,
    KC_GLYPH_CHECK = 0xE73E,
    KC_GLYPH_DELETE = 0xE74D,
    KC_GLYPH_SAVE = 0xE74E,
    KC_GLYPH_KEYBOARD = 0xE765,
    KC_GLYPH_SOUND = 0xE767,
    KC_GLYPH_CHEVRON_RIGHT = 0xE76C,
    KC_GLYPH_DEVICES = 0xE772,
    KC_GLYPH_PALETTE = 0xE790,
    KC_GLYPH_WARNING = 0xE7BA,
    KC_GLYPH_ERROR = 0xE783,
    KC_GLYPH_POWER = 0xE7E8,
    KC_GLYPH_HISTORY = 0xE81C,
    KC_GLYPH_CLOCK = 0xE823,
    KC_GLYPH_BATTERY = 0xE83F,
    KC_GLYPH_VIEW = 0xE890,
    KC_GLYPH_DOWNLOAD = 0xE896,
    KC_GLYPH_HELP = 0xE897,
    KC_GLYPH_IMPORT = 0xE8B5,
    KC_GLYPH_FOLDER = 0xE8B7,
    KC_GLYPH_COPY = 0xE8C8,
    KC_GLYPH_REVIEW = 0xE8FD,
    KC_GLYPH_DOT = 0xE915,
    KC_GLYPH_BOLT = 0xE945,
    KC_GLYPH_INFO = 0xE946,
    KC_GLYPH_MOUSE = 0xE962,
    KC_GLYPH_CURVE = 0xE9D2,
    KC_GLYPH_SPEED = 0xEC4A,
    KC_GLYPH_PROTECT = 0xEA18,
    KC_GLYPH_BELL = 0xEA8F,
    KC_GLYPH_TILES = 0xECA5,
    KC_GLYPH_EXIT = 0xF3B1
} kc_glyph_t;

typedef enum kc_pop_font {
    KC_FONT_UI = 0,
    KC_FONT_SMALL,
    KC_FONT_BOLD,
    KC_FONT_HEADING,
    KC_FONT_METRIC,
    KC_FONT_GLYPH,
    KC_FONT_GLYPH_LARGE,
    KC_FONT_COUNT
} kc_pop_font_t;

typedef enum kc_pop_tone {
    KC_TONE_INFO = 0,
    KC_TONE_ASK,
    KC_TONE_WARN,
    KC_TONE_ERROR,
    KC_TONE_DANGER
} kc_pop_tone_t;

/** Bind the palette used by every popup. The theme pointer must stay valid until exit. */
void kc_pop_init(HINSTANCE hinst, const kc_gui_theme_t *theme);

/** Number of shared modal dialogs currently open. */
int kc_pop_modal_count(void);

/** Shared font for a DPI. Cached; never delete the returned handle. */
HFONT kc_pop_font(UINT dpi, kc_pop_font_t kind);

/* ---- Drawing ----------------------------------------------------------- */

void kc_pop_draw_glyph(HDC dc, const RECT *rc, kc_glyph_t glyph, HFONT font, COLORREF color);
void kc_pop_fill_round(HDC dc, const RECT *rc, int radius, COLORREF outer, COLORREF fill, COLORREF edge);

/* ---- Dialog frame ------------------------------------------------------ */

#define KC_POP_HEADER 64 /* title area height; dialog content starts below it */
#define KC_POP_PAD    20 /* outer margin around dialog content */

/** Drop the native caption, round the corners and use dpi for the header. Call once after creation. */
void kc_pop_frame_attach(HWND hwnd, UINT dpi);

/** True for windows that called kc_pop_frame_attach. */
bool kc_pop_is_frame(HWND hwnd);

/** Handle caption, close button and border messages. Returns true when *result is final. */
bool kc_pop_frame_message(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, LRESULT *result);

/** Paint the canvas and header: icon chip, window title, subtitle and close button. */
void kc_pop_frame_paint(HWND hwnd, HDC dc, kc_glyph_t glyph, const wchar_t *subtitle);

/** Center a width x height pixel window on its owner, or on the cursor's monitor. */
void kc_pop_center(HWND hwnd, HWND owner, int width, int height);

/** Run a modal dialog built by proc. Same contract as DialogBoxParamW. */
INT_PTR kc_pop_dialog(HWND owner, const wchar_t *title, DLGPROC proc, LPARAM param);

/** Frame handling for a DLGPROC. Returns true when the procedure must return *ret. */
bool kc_pop_dialog_frame(HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam, INT_PTR *ret);

/* ---- Messages ---------------------------------------------------------- */

/** Themed MessageBoxW replacement. Accepts the usual MB_* buttons, icons and default flags. */
int kc_pop_message(HWND owner, const wchar_t *text, const wchar_t *title, UINT flags);

/** Ask with verb labels. Warning and danger tones default to the safe choice. */
bool kc_pop_confirm(HWND owner, kc_pop_tone_t tone, const wchar_t *title, const wchar_t *text,
                    const wchar_t *yes, const wchar_t *no);
/** Offer three ways forward. Returns 1 for the first, 2 for the second, 0 for the last one, Esc or the X. */
int kc_pop_choose(HWND owner, kc_pop_tone_t tone, const wchar_t *title, const wchar_t *text, const wchar_t *first,
                  const wchar_t *second, const wchar_t *stay);

/* ---- Menus ------------------------------------------------------------- */

#define KC_MENU_CHECKED 0x01U
#define KC_MENU_RADIO   0x02U
#define KC_MENU_GRAYED  0x04U
#define KC_MENU_DANGER  0x08U
#define KC_MENU_INFO    0x10U /* readable status row that cannot be chosen */

/** Append an item. Text may hold a mnemonic (&) and a tab-separated shortcut or value. */
void kc_menu_item(HMENU menu, UINT id, const wchar_t *text, kc_glyph_t glyph, unsigned flags);

/** Append a small caption like the sidebar's DEVICE and WORKFLOWS labels. */
void kc_menu_section(HMENU menu, const wchar_t *text);
void kc_menu_line(HMENU menu);

/** Append and return a new submenu. */
HMENU kc_menu_sub(HMENU menu, const wchar_t *text, kc_glyph_t glyph);

/** Show a themed menu, destroy it and return the chosen id (0 when dismissed). */
UINT kc_menu_run(HWND owner, HMENU menu, UINT flags, int x, int y, const RECT *avoid);

/** Route the owner window's WM_MEASUREITEM, WM_DRAWITEM and WM_MENUCHAR here while a menu is open. */
bool kc_menu_message(UINT msg, WPARAM wparam, LPARAM lparam, LRESULT *result);

/* ---- Tooltips and drop-down lists --------------------------------------- */

/** Apply palette, margins, font and rounded corners to a tooltip control. */
void kc_pop_style_tooltip(HWND tip, UINT dpi);

#endif /* KEYCHRON_POPUP_WIN_H */

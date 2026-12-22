#pragma once
/* Choosing a key on a picture of a keyboard. */
#include "gui_state.h"

/** What a key position types on the current keyboard layout, in upper case. 0 for keys without a character. */
wchar_t kc_key_char(uint8_t hid);
/** Name of a key. On another keyboard layout the character it types follows in brackets. */
void kc_key_name(uint8_t hid, wchar_t *out, size_t cap);
/** The key behind a key message, by position. The mouse sends positions, so the letter on this layout does not decide. */
uint8_t kc_key_of_message(WPARAM vk, LPARAM lparam);

enum { KC_PICK_PLAIN = 1, KC_PICK_NONE = 2 }; /* no Ctrl, Shift, Alt or Win; offer "No key" */
/** Show the keyboard with *hid marked. Returns true with the chosen key, 0 for "No key". */
bool kc_pick_key(kc_gui_app_t *app, const wchar_t *title, const wchar_t *about, unsigned flags, uint8_t *hid);
/** Button with a keyboard icon and a tooltip, to put beside a list of keys. */
HWND kc_pick_key_button(kc_gui_app_t *app, HWND parent, int id);

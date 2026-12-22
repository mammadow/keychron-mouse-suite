#pragma once
/* What the files of the Macros page share. */
#include "gui_key_picker.h"
#include "gui_state.h"
#include "macro_edit.h"

/** What a step works on: "A", "left button", "scroll up". Empty for delays. */
void kc_macro_step_name(const kc_m7_macro_event_t *step, wchar_t *out, size_t cap);
/** "240 ms", "1.25 s" or "2 min 5 s". */
void kc_macro_length(uint32_t ms, wchar_t *out, size_t cap);

/* ---- Dialogs ---- */

/** Change what one step does. picked is how many delays change together. Returns false when nothing was chosen. */
bool kc_macro_ask_step(kc_gui_app_t *app, const kc_m7_macro_event_t *step, unsigned picked, bool paired, uint16_t *value);
/** Turn typed text into at most room steps. Returns how many were made. */
unsigned kc_macro_ask_text(kc_gui_app_t *app, unsigned room, uint16_t fixed_ms, kc_m7_macro_event_t out[KC_STEPS]);
/** Choose a change for the picked delays, or for all of them when picked is NULL. */
bool kc_macro_ask_delays(kc_gui_app_t *app, const kc_m7_macro_t *m, const bool *picked, kc_delay_change *change,
                         unsigned *value);

/* ---- Timeline ---- */

HWND kc_macro_timeline_create(kc_gui_app_t *app, HWND parent, int id);
/** Show a macro (NULL for none) with the picked steps marked. */
void kc_macro_timeline_show(const kc_m7_macro_t *m, const bool picked[KC_STEPS]);
/** Place the preview line at ms, or hide it below zero. */
void kc_macro_timeline_head(double ms);
void kc_macro_timeline_draw(const kc_gui_app_t *app, const DRAWITEMSTRUCT *dis);
/** A click on the timeline: pick these steps in the list, and edit them after a double click. */
void kc_gui_macros_pick(kc_gui_app_t *app, int first, int second, bool edit);

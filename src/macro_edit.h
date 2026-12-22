#pragma once
/* Rules behind the macro editor. Nothing here touches a window, a file or the mouse. */
#include "m7_protocol.h"

enum { KC_STEPS = KC_M7_MAX_MACRO_EVENTS };

/* ---- Checks ---- */

/** True when every press has its release and there is something to send. */
bool kc_macro_balanced(const kc_m7_macro_t *m);
enum { KC_STEP_NOT_RELEASED = 1, KC_STEP_NOT_PRESSED, KC_STEP_REPEATED };
/** Match presses with releases. mate[i] is the other step or -1, why[i] the reason a step has none (0 = fine).
 *  Returns how many steps lack a partner. Either array may be NULL. */
unsigned kc_macro_pairs(const kc_m7_macro_t *m, int16_t mate[KC_STEPS], uint8_t why[KC_STEPS]);
/** Start of each step in ms. at[event_count] and the result are the length of one run. */
uint32_t kc_macro_times(const kc_m7_macro_t *m, uint32_t at[KC_STEPS + 1]);
/** True when the mouse would store the same thing for both. Names are not stored. */
bool kc_macro_same(const kc_m7_macro_t *a, const kc_m7_macro_t *b);
/** Steps of now that differ from before, as one range. */
unsigned kc_macro_changed(const kc_m7_macro_t *before, const kc_m7_macro_t *now, unsigned *first);

/* ---- Edits ---- */

/** Insert steps in front of step at. Returns false when they do not fit. */
bool kc_macro_insert(kc_m7_macro_t *m, unsigned at, const kc_m7_macro_event_t *steps, unsigned count);
/** Remove the picked steps. Returns how many. */
unsigned kc_macro_remove(kc_m7_macro_t *m, const bool picked[KC_STEPS]);
/** Move the picked steps, kept in order, into the gap in front of step gap. Returns the new index of the first one,
 *  or -1 when nothing changes. */
int kc_macro_move(kc_m7_macro_t *m, const bool picked[KC_STEPS], unsigned gap);
/** Move each picked step one place up or down, keeping the gaps between them. picked follows the steps. */
bool kc_macro_nudge(kc_m7_macro_t *m, bool picked[KC_STEPS], bool up);
/** Drop steps without a partner and release what stays held, last pressed first. Returns the number of fixes,
 *  or -1 when the releases do not fit. */
int kc_macro_repair(kc_m7_macro_t *m);

typedef enum { KC_DELAY_SET, KC_DELAY_SCALE, KC_DELAY_LIMIT, KC_DELAY_REMOVE } kc_delay_change;
enum { KC_DELAY_MOST = 60000 };
/** Change the picked delays, or all of them for NULL. value is ms, or percent for KC_DELAY_SCALE.
 *  Returns how many changed. */
unsigned kc_macro_retime(kc_m7_macro_t *m, const bool *picked, kc_delay_change change, unsigned value);

/* ---- Typing ---- */

typedef struct {
    uint8_t hid;
    bool shift, altgr;
} kc_macro_char;
/** Turn characters into steps with pause ms after each key. Returns the number of steps, or -1 above cap. */
int kc_macro_type(const kc_macro_char *chars, unsigned count, uint16_t pause, kc_m7_macro_event_t *out, unsigned cap);

/** HID usage of a keyboard scan code, so a recorded key stays the same physical key on every layout. 0 = unknown. */
uint8_t kc_scan_to_hid(unsigned scan, bool extended);
/** Scan code of a HID usage, with 0xE000 set for extended keys. 0 = unknown. */
unsigned kc_hid_to_scan(uint8_t hid);

/* ---- Timeline ---- */

typedef struct {
    int16_t first, last; /* steps where the bar starts and ends */
    uint8_t lane;
} kc_macro_bar;
/** Bars for keys, buttons and wheel steps. Bars that overlap get different lanes. Returns the number of bars. */
unsigned kc_macro_bars(const kc_m7_macro_t *m, kc_macro_bar bars[KC_STEPS], unsigned *lanes);

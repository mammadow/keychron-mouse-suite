#include "macro_edit.h"

#include <stdio.h>
#include <string.h>

static bool paired_kind(const kc_m7_macro_event_t *e) {
    return e->kind == KC_M7_MEV_KEY || e->kind == KC_M7_MEV_MOUSE_BTN;
}

static unsigned steps_of(const kc_m7_macro_t *m) {
    return m && m->event_count <= KC_STEPS ? m->event_count : 0;
}

/* ============================================================================
 * Checks
 * ========================================================================== */

unsigned kc_macro_pairs(const kc_m7_macro_t *m, int16_t mate[KC_STEPS], uint8_t why[KC_STEPS]) {
    int held[2][256];
    unsigned bad = 0, count = steps_of(m);
    memset(held, 0xFF, sizeof(held));
    if (mate) memset(mate, 0xFF, KC_STEPS * sizeof(*mate));
    if (why) memset(why, 0, KC_STEPS);
    for (unsigned i = 0; i < count; ++i) {
        const kc_m7_macro_event_t *e = &m->events[i];
        if (!paired_kind(e)) continue;
        int *down = &held[e->kind == KC_M7_MEV_KEY ? 0 : 1][e->value & 255U];
        if (e->press == (*down >= 0)) { /* pressed twice, or released while up */
            if (why) why[i] = e->press ? KC_STEP_REPEATED : KC_STEP_NOT_PRESSED;
            ++bad;
            continue;
        }
        if (!e->press && mate) {
            mate[i] = (int16_t)*down;
            mate[*down] = (int16_t)i;
        }
        *down = e->press ? (int)i : -1;
    }
    for (int k = 0; k < 512; ++k) {
        int i = held[k / 256][k % 256];
        if (i < 0) continue;
        if (why) why[i] = KC_STEP_NOT_RELEASED;
        ++bad;
    }
    return bad;
}

bool kc_macro_balanced(const kc_m7_macro_t *m) {
    unsigned count = steps_of(m);
    for (unsigned i = 0; i < count; ++i) {
        const kc_m7_macro_event_t *e = &m->events[i];
        if (paired_kind(e) ? e->value > 255U : e->kind != KC_M7_MEV_DELAY && e->kind != KC_M7_MEV_MOUSE_SCROLL) return false;
    }
    return count && !kc_macro_pairs(m, NULL, NULL);
}

uint32_t kc_macro_times(const kc_m7_macro_t *m, uint32_t at[KC_STEPS + 1]) {
    uint32_t now = 0;
    unsigned count = steps_of(m);
    for (unsigned i = 0; i < count; ++i) {
        const kc_m7_macro_event_t *e = &m->events[i];
        if (at) at[i] = now;
        /* A fixed interval replaces the delays between steps. */
        if (m->fixed_delay_ms) now += e->kind == KC_M7_MEV_DELAY ? 0U : m->fixed_delay_ms;
        else if (e->kind == KC_M7_MEV_DELAY) now += e->value;
    }
    if (at) at[count] = now;
    return now;
}

bool kc_macro_same(const kc_m7_macro_t *a, const kc_m7_macro_t *b) {
    uint8_t x[11 + KC_STEPS * 4], y[sizeof(x)];
    kc_m7_macro_t p, q;
    if (!kc_m7_prepare_macro_for_tx(a, &p) || !kc_m7_prepare_macro_for_tx(b, &q)) return false;
    size_t n = kc_m7_encode_macro_raw(0, &p, x, sizeof(x));
    return n && n == kc_m7_encode_macro_raw(0, &q, y, sizeof(y)) && !memcmp(x, y, n);
}

static bool same_step(const kc_m7_macro_event_t *a, const kc_m7_macro_event_t *b) {
    return a->kind == b->kind && a->press == b->press && a->value == b->value;
}

unsigned kc_macro_changed(const kc_m7_macro_t *before, const kc_m7_macro_t *now, unsigned *first) {
    unsigned a = steps_of(before), b = steps_of(now), head = 0, tail = 0;
    while (head < a && head < b && same_step(&before->events[head], &now->events[head])) ++head;
    while (tail < a - head && tail < b - head && same_step(&before->events[a - 1 - tail], &now->events[b - 1 - tail])) ++tail;
    if (first) *first = head;
    return b - head - tail;
}

/* ============================================================================
 * Edits
 * ========================================================================== */

bool kc_macro_insert(kc_m7_macro_t *m, unsigned at, const kc_m7_macro_event_t *steps, unsigned count) {
    if (!m || !steps || !count || count > KC_STEPS || m->event_count > KC_STEPS || at > m->event_count || count + m->event_count > KC_STEPS)
        return false;
    memmove(&m->events[at + count], &m->events[at], (m->event_count - at) * sizeof(*steps));
    memcpy(&m->events[at], steps, count * sizeof(*steps));
    m->event_count = (uint16_t)(m->event_count + count);
    return true;
}

unsigned kc_macro_remove(kc_m7_macro_t *m, const bool picked[KC_STEPS]) {
    unsigned count = steps_of(m), kept = 0;
    for (unsigned i = 0; i < count; ++i)
        if (!picked[i]) m->events[kept++] = m->events[i];
    if (count) m->event_count = (uint16_t)kept;
    return count - kept;
}

int kc_macro_move(kc_m7_macro_t *m, const bool picked[KC_STEPS], unsigned gap) {
    kc_m7_macro_event_t out[KC_STEPS];
    unsigned count = steps_of(m), n = 0;
    bool same = true;
    if (!count || gap > count) return -1;
    for (unsigned i = 0; i < gap; ++i)
        if (!picked[i]) out[n++] = m->events[i];
    unsigned first = n;
    for (unsigned i = 0; i < count; ++i)
        if (picked[i]) out[n++] = m->events[i];
    if (n == first) return -1;
    for (unsigned i = gap; i < count; ++i)
        if (!picked[i]) out[n++] = m->events[i];
    for (unsigned i = 0; i < count && same; ++i) same = same_step(&out[i], &m->events[i]);
    if (same) return -1;
    memcpy(m->events, out, count * sizeof(*out));
    return (int)first;
}

bool kc_macro_nudge(kc_m7_macro_t *m, bool picked[KC_STEPS], bool up) {
    unsigned count = steps_of(m);
    bool moved = false;
    for (unsigned k = 1; k < count; ++k) {
        unsigned from = up ? k : count - 1U - k, to = up ? from - 1U : from + 1U;
        if (!picked[from] || picked[to]) continue;
        kc_m7_macro_event_t held = m->events[to];
        m->events[to] = m->events[from];
        m->events[from] = held;
        picked[to] = true;
        picked[from] = false;
        moved = true;
    }
    return moved;
}

int kc_macro_repair(kc_m7_macro_t *m) {
    uint8_t why[KC_STEPS];
    unsigned count = steps_of(m), bad = kc_macro_pairs(m, NULL, why), n = 0;
    if (!bad) return 0;
    kc_m7_macro_t fixed = *m;
    for (unsigned i = 0; i < count; ++i)
        if (!why[i] || why[i] == KC_STEP_NOT_RELEASED) fixed.events[n++] = m->events[i];
    for (unsigned i = count; i-- > 0;) {
        if (why[i] != KC_STEP_NOT_RELEASED) continue;
        if (n == KC_STEPS) return -1;
        fixed.events[n] = m->events[i];
        fixed.events[n++].press = false;
    }
    fixed.event_count = (uint16_t)n;
    *m = fixed;
    return (int)bad;
}

unsigned kc_macro_retime(kc_m7_macro_t *m, const bool *picked, kc_delay_change change, unsigned value) {
    unsigned count = steps_of(m), changed = 0, n = 0;
    for (unsigned i = 0; i < count; ++i) {
        kc_m7_macro_event_t e = m->events[i];
        if (e.kind == KC_M7_MEV_DELAY && (!picked || picked[i])) {
            if (change == KC_DELAY_REMOVE) {
                ++changed;
                continue;
            }
            uint64_t ms = change == KC_DELAY_SET ? value : change == KC_DELAY_LIMIT ? (e.value < value ? e.value : value)
                                                         : ((uint64_t)e.value * value + 50U) / 100U;
            if (ms < 1U) ms = 1;
            if (ms > KC_DELAY_MOST) ms = KC_DELAY_MOST;
            if (ms != e.value) ++changed;
            e.value = (uint16_t)ms;
        }
        m->events[n++] = e;
    }
    if (count) m->event_count = (uint16_t)n;
    return changed;
}

/* ============================================================================
 * Typing
 * ========================================================================== */

enum { HID_LSHIFT = 225, HID_RALT = 230 };

int kc_macro_type(const kc_macro_char *chars, unsigned count, uint16_t pause, kc_m7_macro_event_t *out, unsigned cap) {
    unsigned n = 0;
    bool held[2] = {false, false};
    const uint8_t code[2] = {HID_LSHIFT, HID_RALT};
    for (unsigned i = 0; i <= count; ++i) {
        const kc_macro_char *c = i < count ? &chars[i] : NULL;
        const bool want[2] = {c && c->shift, c && c->altgr};
        for (int k = 0; k < 4; ++k) { /* let go first, then press */
            int mod = k % 2;
            bool press = k >= 2;
            if (want[mod] == held[mod] || want[mod] != press) continue;
            if (n == cap) return -1;
            out[n++] = (kc_m7_macro_event_t){KC_M7_MEV_KEY, press, code[mod]};
            held[mod] = press;
        }
        if (!c) break;
        if (cap - n < 2U) return -1;
        out[n++] = (kc_m7_macro_event_t){KC_M7_MEV_KEY, true, c->hid};
        out[n++] = (kc_m7_macro_event_t){KC_M7_MEV_KEY, false, c->hid};
        if (pause && i + 1 < count) {
            if (n == cap) return -1;
            out[n++] = (kc_m7_macro_event_t){KC_M7_MEV_DELAY, false, pause};
        }
    }
    return (int)n;
}

/* PC/AT set 1, the codes Windows reports. */
static const uint8_t scan_plain[0x59] = {
    0,   41,  30, 31, 32, 33, 34, 35,  36, 37, 38,  39, 45, 46, 42, 43, /* 00 Esc 1-0 - = Backspace Tab */
    20,  26,  8,  21, 23, 28, 24, 12,  18, 19, 47,  48, 40, 224, 4, 22, /* 10 Q-P [ ] Enter Ctrl A S */
    7,   9,   10, 11, 13, 14, 15, 51,  52, 53, 225, 49, 29, 27, 6,  25, /* 20 D-L ; ' ` Shift \ Z X C V */
    5,   17,  16, 54, 55, 56, 229, 85, 226, 44, 57, 58, 59, 60, 61, 62, /* 30 B N M , . / Shift * Alt Space Caps F1-F5 */
    63,  64,  65, 66, 67, 72, 71, 95,  96, 97, 86,  92, 93, 94, 87, 89, /* 40 F6-F10 Pause Scroll 7 8 9 - 4 5 6 + 1 */
    90,  91,  98, 99, 70, 0,  100, 68, 69};                             /* 50 2 3 0 . PrtSc, key by left Shift, F11 F12 */
static const struct {
    uint8_t scan, hid;
} scan_more[] = {{0x1C, 88}, {0x1D, 228}, {0x35, 84}, {0x37, 70}, {0x38, 230}, {0x45, 83}, {0x46, 72}, {0x47, 74},
                 {0x48, 82}, {0x49, 75},  {0x4B, 80}, {0x4D, 79}, {0x4F, 77},  {0x50, 81}, {0x51, 78}, {0x52, 73},
                 {0x53, 76}, {0x5B, 227}, {0x5C, 231}, {0x5D, 101}};

uint8_t kc_scan_to_hid(unsigned scan, bool extended) {
    if (extended) {
        for (size_t i = 0; i < sizeof(scan_more) / sizeof(scan_more[0]); ++i)
            if (scan_more[i].scan == scan) return scan_more[i].hid;
        return 0;
    }
    if (scan < sizeof(scan_plain)) return scan_plain[scan];
    if (scan >= 0x64U && scan <= 0x6EU) return (uint8_t)(104U + (scan - 0x64U)); /* F13-F23 */
    return scan == 0x76U ? 115U : 0U;                                            /* F24 */
}

unsigned kc_hid_to_scan(uint8_t hid) {
    if (!hid) return 0;
    for (size_t i = 0; i < sizeof(scan_more) / sizeof(scan_more[0]); ++i)
        if (scan_more[i].hid == hid && hid != 72U) return 0xE000U | scan_more[i].scan;
    for (unsigned i = 1; i < 0x77U; ++i)
        if (kc_scan_to_hid(i, false) == hid) return i;
    return 0;
}

/* ============================================================================
 * Timeline
 * ========================================================================== */

unsigned kc_macro_bars(const kc_m7_macro_t *m, kc_macro_bar bars[KC_STEPS], unsigned *lanes) {
    int16_t mate[KC_STEPS], busy[KC_STEPS]; /* last step of the newest bar in each lane */
    uint8_t why[KC_STEPS];
    unsigned count = steps_of(m), n = 0, used = 0;
    kc_macro_pairs(m, mate, why);
    for (unsigned i = 0; i < count; ++i) {
        const kc_m7_macro_event_t *e = &m->events[i];
        if (e->kind == KC_M7_MEV_DELAY || (paired_kind(e) && !e->press && mate[i] >= 0)) continue;
        int last = (int)i;
        if (paired_kind(e) && e->press) last = mate[i] >= 0 ? mate[i] : why[i] == KC_STEP_NOT_RELEASED ? (int)count - 1 : last;
        unsigned lane = 0;
        while (lane < used && busy[lane] >= (int)i) ++lane;
        if (lane == used) ++used;
        busy[lane] = (int16_t)last;
        bars[n++] = (kc_macro_bar){(int16_t)i, (int16_t)last, (uint8_t)lane};
    }
    if (lanes) *lanes = used;
    return n;
}

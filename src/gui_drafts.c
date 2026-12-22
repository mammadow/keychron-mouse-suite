#include "gui_drafts.h"
#include <string.h>

/* Steps are written in ascending order, so the order they are listed in is not a difference. */
static bool same_dpi(const kc_m7_dpi_config_t *a, const kc_m7_dpi_config_t *b, unsigned mode) {
    if (a->stage_count != b->stage_count || a->stage_count > KC_M7_MAX_DPI_STAGES) return false;
    kc_m7_dpi_config_t first = *a, second = *b;
    const kc_m7_dpi_config_t *x = &first, *y = &second;
    if (a->stage_count) {
        kc_m7_sort_dpi_stages(&first, (uint8_t)mode);
        kc_m7_sort_dpi_stages(&second, (uint8_t)mode);
    }
    if (x->active_stage[mode] != y->active_stage[mode]) return false;
    for (unsigned i = 0; i < x->stage_count; i++) {
        if (x->values[i] != y->values[i] || x->xy_independent[i] != y->xy_independent[i] ||
            (x->xy_independent[i] && x->values_y[i] != y->values_y[i]))
            return false;
    }
    return true;
}
static bool same_rates(const kc_m7_polling_config_t *a, const kc_m7_polling_config_t *b, unsigned mode) {
    if (a->has_separate != b->has_separate) return false;
    kc_m7_polling_config_t first = *a, second = *b;
    const kc_m7_polling_config_t *x = &first, *y = &second;
    if (!a->has_separate) {
        if (a->stage_count > KC_M7_MAX_POLL_STAGES || a->stage_count != b->stage_count) return false;
        if (a->stage_count) {
            kc_m7_sort_polling_stages(&first, (uint8_t)mode, false);
            kc_m7_sort_polling_stages(&second, (uint8_t)mode, false);
        }
        return x->active_stage[mode] == y->active_stage[mode] &&
               !memcmp(x->stage_codes, y->stage_codes, x->stage_count);
    }
    if (a->wired_count > KC_M7_MAX_POLL_STAGES || a->wireless_count > KC_M7_MAX_POLL_STAGES ||
        a->wired_count != b->wired_count || a->wireless_count != b->wireless_count)
        return false;
    for (uint8_t i = 0; i < 2; ++i) {
        if (!(i ? a->wireless_count : a->wired_count)) continue;
        kc_m7_sort_polling_stages(&first, i, true);
        kc_m7_sort_polling_stages(&second, i, true);
    }
    return x->wired_active == y->wired_active && x->wireless_active == y->wireless_active &&
           !memcmp(x->wired_codes, y->wired_codes, x->wired_count) &&
           !memcmp(x->wireless_codes, y->wireless_codes, x->wireless_count);
}

unsigned kc_draft_difference(const kc_studio_settings *a, const kc_studio_settings *b, unsigned mode) {
    if (mode > 2) return 63;
    const kc_m7_sensor_config_t *x = &a->sensor, *y = &b->sensor;
    bool sensor = x->lod != y->lod || x->motion_sync != y->motion_sync || x->ripple != y->ripple ||
                  x->angle_snap != y->angle_snap || x->scroll_reverse != y->scroll_reverse ||
                  x->fps20k != y->fps20k;
    return (same_dpi(&a->dpi, &b->dpi, mode) ? 0u : 1u) | (same_rates(&a->poll, &b->poll, mode) ? 0u : 2u) |
           (sensor ? 4u : 0u) | (a->debounce != b->debounce ? 8u : 0u) | (a->sleep != b->sleep ? 16u : 0u) |
           (x->angle != y->angle ? 32u : 0u);
}

/* A section is the smallest independent device transaction. */
unsigned kc_draft_merge(kc_studio_settings *base, kc_studio_settings *edit,
                        const kc_studio_settings *fresh, unsigned mode, unsigned *dirty) {
    /* Merge independent controls before checking the whole sensor report. */
    if (*dirty & SENSOR_EDIT) {
        if (edit->sensor.lod == base->sensor.lod || edit->sensor.lod == fresh->sensor.lod)
            base->sensor.lod = edit->sensor.lod = fresh->sensor.lod;
        if (edit->sensor.motion_sync == base->sensor.motion_sync || edit->sensor.motion_sync == fresh->sensor.motion_sync)
            base->sensor.motion_sync = edit->sensor.motion_sync = fresh->sensor.motion_sync;
        if (edit->sensor.ripple == base->sensor.ripple || edit->sensor.ripple == fresh->sensor.ripple)
            base->sensor.ripple = edit->sensor.ripple = fresh->sensor.ripple;
        if (edit->sensor.angle_snap == base->sensor.angle_snap || edit->sensor.angle_snap == fresh->sensor.angle_snap)
            base->sensor.angle_snap = edit->sensor.angle_snap = fresh->sensor.angle_snap;
        if (edit->sensor.scroll_reverse == base->sensor.scroll_reverse || edit->sensor.scroll_reverse == fresh->sensor.scroll_reverse)
            base->sensor.scroll_reverse = edit->sensor.scroll_reverse = fresh->sensor.scroll_reverse;
        if (edit->sensor.fps20k == base->sensor.fps20k || edit->sensor.fps20k == fresh->sensor.fps20k)
            base->sensor.fps20k = edit->sensor.fps20k = fresh->sensor.fps20k;
    }
    *dirty &= kc_draft_difference(edit, fresh, mode);
    return *dirty & kc_draft_difference(base, fresh, mode);
}

/* Compare the actual device representation. Local macro names and inactive
 * fields in the binding structure are not part of the wire format. */
static bool same_button(const kc_m7_profile_snapshot_t *expected, const kc_m7_profile_snapshot_t *actual, unsigned i) {
    uint8_t x[11 + KC_M7_MAX_MACRO_EVENTS * 4] = {0}, y[sizeof(x)] = {0};
    const kc_m7_key_binding_t *a = &expected->keys[i], *b = &actual->keys[i];
    if (a->button_index != b->button_index || a->fun_type != b->fun_type) return false;
    size_t n, m;
    if (a->fun_type == KC_M7_FUN_MACRO) {
        kc_m7_macro_t prepared;
        if (!expected->has_macro[i] || !actual->has_macro[i] ||
            !kc_m7_prepare_macro_for_tx(&expected->macros[i], &prepared)) return false;
        n = kc_m7_encode_macro_raw(a->button_index, &prepared, x, sizeof(x));
        m = kc_m7_encode_macro_raw(b->button_index, &actual->macros[i], y, sizeof(y));
    } else {
        n = kc_m7_build_key_set_req(x, KEYCHRON_REPORT_SIZE, a);
        m = kc_m7_build_key_set_req(y, KEYCHRON_REPORT_SIZE, b);
    }
    return n && n == m && !memcmp(x, y, n);
}
bool kc_profile_bindings_match(const kc_m7_profile_snapshot_t *expected,
                               const kc_m7_profile_snapshot_t *actual) {
    for (unsigned i = 0; i < KC_M7_BUTTON_COUNT; ++i)
        if (!same_button(expected, actual, i)) return false;
    return true;
}

bool kc_macro_balanced(const kc_m7_macro_t *m) {
    if (!m || !m->event_count || m->event_count>KC_M7_MAX_MACRO_EVENTS) return false;
    bool down[2][256]={{false}};
    unsigned count=0;
    for (unsigned i=0;i<m->event_count;++i) {
        const kc_m7_macro_event_t *e=&m->events[i];
        if (e->kind==KC_M7_MEV_DELAY || e->kind==KC_M7_MEV_MOUSE_SCROLL) continue;
        if ((e->kind!=KC_M7_MEV_KEY && e->kind!=KC_M7_MEV_MOUSE_BTN) || e->value>255) return false;
        bool *state=&down[e->kind==KC_M7_MEV_KEY?0:1][e->value];
        if (*state==e->press) return false;
        *state=e->press;
        if (e->press) ++count;
        else --count;
    }
    return count==0;
}

unsigned kc_macro_unpaired(const kc_m7_macro_t *m, uint8_t why[KC_M7_MAX_MACRO_EVENTS]) {
    int held[2][256];
    unsigned bad = 0;
    memset(held, 0xFF, sizeof(held));
    memset(why, 0, KC_M7_MAX_MACRO_EVENTS);
    if (!m || m->event_count > KC_M7_MAX_MACRO_EVENTS) return 0;
    for (int i = 0; i < m->event_count; ++i) {
        const kc_m7_macro_event_t *e = &m->events[i];
        if (e->kind != KC_M7_MEV_KEY && e->kind != KC_M7_MEV_MOUSE_BTN) continue;
        int *down = &held[e->kind == KC_M7_MEV_KEY ? 0 : 1][e->value & 255U];
        if (e->press && *down >= 0) why[i] = KC_STEP_REPEATED;
        if (!e->press && *down < 0) why[i] = KC_STEP_NOT_PRESSED;
        if (why[i]) ++bad;
        else *down = e->press ? i : -1;
    }
    for (int k = 0; k < 512; ++k) {
        int i = held[k / 256][k % 256];
        if (i < 0) continue;
        why[i] = KC_STEP_NOT_RELEASED;
        ++bad;
    }
    return bad;
}

bool kc_macro_move(kc_m7_macro_t *m, unsigned from, unsigned to) {
    if (!m || m->event_count > KC_M7_MAX_MACRO_EVENTS || from >= m->event_count || to >= m->event_count || from == to)
        return false;
    kc_m7_macro_event_t held = m->events[from];
    if (from < to)
        memmove(&m->events[from], &m->events[from + 1], (to - from) * sizeof(held));
    else
        memmove(&m->events[to + 1], &m->events[to], (from - to) * sizeof(held));
    m->events[to] = held;
    return true;
}

/* ============================================================================
 * Drafts
 * ========================================================================== */

void kc_settings_copy(kc_studio_settings *to, const kc_studio_settings *from, unsigned mask) {
    if (mask & DPI_EDIT) to->dpi = from->dpi;
    if (mask & POLL_EDIT) to->poll = from->poll;
    if (mask & SENSOR_EDIT) {
        int8_t angle = to->sensor.angle;
        to->sensor = from->sensor;
        to->sensor.angle = angle;
    }
    if (mask & DEBOUNCE_EDIT) to->debounce = from->debounce;
    if (mask & SLEEP_EDIT) to->sleep = from->sleep;
    if (mask & ANGLE_EDIT) to->sensor.angle = from->sensor.angle;
}

unsigned kc_draft_edit(kc_draft *d, const kc_studio_settings *now, const kc_studio_settings *edit, unsigned mode,
                       uint32_t *clock, uint64_t time) {
    unsigned dirty = kc_draft_difference(now, edit, mode);
    if (!dirty && !d->dirty) return 0;
    unsigned changed = dirty ^ d->dirty;
    if (d->dirty) changed |= kc_draft_difference(&d->edit, edit, mode) & dirty;
    if (!changed) return 0;
    kc_settings_copy(&d->original, now, dirty & ~d->dirty);
    for (unsigned i = 0; i < KC_SECTIONS; ++i) {
        if (!(changed & (1u << i))) continue;
        d->revision[i] = ++*clock;
        d->changed[i] = time;
    }
    d->edit = *edit;
    d->dirty = dirty;
    d->conflicts &= dirty;
    return changed;
}

void kc_draft_confirm(kc_draft *d, unsigned bit, uint32_t revision, const kc_studio_settings *fresh) {
    for (unsigned i = 0; i < KC_SECTIONS; ++i) {
        if (bit != (1u << i) || !(d->dirty & bit)) continue;
        if (d->revision[i] == revision)
            d->dirty &= ~bit;
        else
            kc_settings_copy(&d->original, fresh, bit);
    }
    d->conflicts &= d->dirty;
}

void kc_draft_discard(kc_draft *d, unsigned mask) {
    d->dirty &= ~mask;
    d->conflicts &= d->dirty;
}

uint64_t kc_draft_time(const kc_draft *d) {
    uint64_t latest = 0;
    for (unsigned i = 0; i < KC_SECTIONS; ++i)
        if ((d->dirty & (1u << i)) && d->changed[i] > latest) latest = d->changed[i];
    return latest;
}

bool kc_draft_valid(const kc_draft *d) {
    const kc_studio_settings *both[] = {&d->original, &d->edit};
    if ((d->dirty | d->conflicts) & ~(unsigned)KC_ALL_SECTIONS || d->firmware[sizeof(d->firmware) - 1]) return false;
    for (unsigned i = 0; i < 2; ++i)
        if (both[i]->dpi.stage_count > KC_M7_MAX_DPI_STAGES || both[i]->poll.stage_count > KC_M7_MAX_POLL_STAGES ||
            both[i]->poll.wired_count > KC_M7_MAX_POLL_STAGES || both[i]->poll.wireless_count > KC_M7_MAX_POLL_STAGES)
            return false;
    return true;
}

/* ============================================================================
 * Applying several sections
 * ========================================================================== */

void kc_batch_start(kc_batch *b, uint32_t parts, uint16_t pid, unsigned slot, unsigned mode, uint64_t time) {
    memset(b, 0, sizeof(*b));
    b->planned = b->waiting = parts & ((1u << KC_PARTS) - 1u);
    b->running = b->planned != 0;
    b->pid = pid;
    b->slot = (uint8_t)slot;
    b->mode = (uint8_t)mode;
    b->started = time;
}

bool kc_batch_choose(kc_batch *b, uint32_t part) {
    if (!b->running || b->sent || !part || (part & (part - 1u)) || !(b->waiting & part)) return false;
    b->sent = part;
    b->waiting &= ~part;
    return true;
}
uint32_t kc_batch_take(kc_batch *b) {
    if (!b->running || b->sent) return 0;
    if (!kc_batch_choose(b, b->waiting & (0u - b->waiting))) b->running = 0;
    return b->sent;
}

void kc_batch_result(kc_batch *b, kc_write_outcome outcome) {
    if (!b->sent) return;
    if (outcome != KC_WRITE_NOT_SENT) b->tried |= b->sent;
    if (outcome == KC_WRITE_CONFIRMED)
        b->confirmed |= b->sent;
    else if (outcome == KC_WRITE_UNCERTAIN)
        b->uncertain |= b->sent;
    else
        b->waiting |= b->sent;
    b->sent = 0;
    if (outcome != KC_WRITE_CONFIRMED || !b->waiting) b->running = 0;
}

void kc_batch_stop(kc_batch *b) {
    b->uncertain |= b->sent;
    b->tried |= b->sent;
    b->sent = 0;
    b->running = 0;
}

void kc_batch_recheck(kc_batch *b, uint32_t at_target, uint32_t unchanged) {
    if (b->running) return;
    uint32_t done = b->uncertain & at_target;
    b->confirmed |= done;
    b->uncertain &= ~done;
    uint32_t untouched = b->uncertain & unchanged;
    b->waiting |= untouched;
    b->uncertain &= ~untouched;
}

uint32_t kc_batch_left(const kc_batch *b) { return b->running ? 0 : b->planned & ~b->confirmed; }

bool kc_batch_valid(const kc_batch *b) {
    uint32_t all = b->waiting | b->sent | b->confirmed | b->uncertain;
    uint32_t total = 0;
    const uint32_t sets[] = {b->waiting, b->sent, b->confirmed, b->uncertain};
    for (unsigned i = 0; i < 4; ++i) {
        if (total & sets[i]) return false;
        total |= sets[i];
    }
    return all == b->planned && !(b->planned >> KC_PARTS) && !(b->sent & (b->sent - 1u)) &&
           b->slot < KC_M7_MAX_PROFILES && b->mode < 3;
}

/* ============================================================================
 * Recovery
 * ========================================================================== */

static kc_studio_settings settings_of(const kc_m7_profile_snapshot_t *s) {
    kc_studio_settings v = {s->base.dpi, s->base.polling, s->base.sensor, s->base.debounce_ms, s->base.sleep_minutes};
    return v;
}
static bool valid_dpi(const kc_m7_dpi_config_t *d, const kc_m7_dpi_config_t *limits, bool xy, unsigned mode) {
    unsigned max = limits->max_dpi ? limits->max_dpi : 30000, step = limits->step_dpi ? limits->step_dpi : 50;
    if (!d->stage_count || d->stage_count > KC_M7_MAX_DPI_STAGES || d->active_stage[mode] >= d->stage_count) return false;
    for (unsigned i = 0; i < d->stage_count; ++i) {
        unsigned x = d->values[i], y = d->values_y[i];
        if (x < 50 || x > max || x % step) return false;
        if (d->xy_independent[i] && (!xy || y < 50 || y > max || y % step)) return false;
    }
    return true;
}
static bool valid_rates(const uint8_t *codes, unsigned count, unsigned active) {
    if (!count || count > KC_M7_MAX_POLL_STAGES || active >= count) return false;
    for (unsigned i = 0; i < count; ++i)
        if (!kc_m7_polling_hz_for_code(codes[i])) return false;
    return true;
}
static bool valid_curve(const kc_m7_dyn_dpi_t *c) {
    if (c->point_count < 2 || c->point_count > KC_M7_DYN_DPI_POINTS) return false;
    for (unsigned i = 0; i < c->point_count; ++i)
        if (c->points[i].speed > 200 || c->points[i].gain > 56 ||
            (i && c->points[i].speed < c->points[i - 1].speed)) return false;
    return true;
}
static bool same_curve(const kc_m7_dyn_dpi_t *a, const kc_m7_dyn_dpi_t *b) {
    if (a->enabled != b->enabled || a->point_count != b->point_count) return false;
    for (unsigned i = 0; i < a->point_count && i < KC_M7_DYN_DPI_POINTS; ++i)
        if (a->points[i].speed != b->points[i].speed || a->points[i].gain != b->points[i].gain) return false;
    return true;
}
static unsigned hold_time(const kc_m7_pair_keys_t *p) { return p->hold_sec ? p->hold_sec : 3u; }

kc_recovery_plan kc_recovery_compare(const kc_m7_profile_snapshot_t *file, const kc_m7_profile_snapshot_t *mouse,
                                     const kc_m7_features_t *f, bool mappings) {
    kc_recovery_plan plan = {0, 0, 0};
    unsigned mode = mouse->base.active_work_mode;
    if (mode > 2) return plan;
    kc_studio_settings from = settings_of(file), now = settings_of(mouse);
    const kc_m7_polling_config_t *p = &from.poll;
    bool live = !file->imported;
    bool rates = p->has_separate == f->report_rate_separate_support &&
                 (p->has_separate ? valid_rates(p->wired_codes, p->wired_count, p->wired_active) &&
                                        valid_rates(p->wireless_codes, p->wireless_count, p->wireless_active)
                                  : valid_rates(p->stage_codes, p->stage_count, p->active_stage[mode]));

    uint32_t present = live ? (uint32_t)KC_ALL_SECTIONS : (file->import_groups & (uint32_t)KC_ALL_SECTIONS);
    if (!from.sleep || from.sleep > 240) present &= ~(uint32_t)SLEEP_EDIT;
    if (from.debounce > 20) present &= ~(uint32_t)DEBOUNCE_EDIT;
    if (from.sensor.lod < 1 || from.sensor.lod > 3) present &= ~(uint32_t)SENSOR_EDIT;
    if (live || file->complete_per_key) present |= KC_PART_KEY_DEBOUNCE;
    if ((live || file->complete_pair) && file->pair_keys.mask) present |= KC_PART_PAIRING;
    if (file->has_scroll && (!file->scroll.enabled || (file->scroll.window_ms >= 50 && file->scroll.window_ms <= 5000)))
        present |= KC_PART_SCROLL;
    if (file->has_curve && valid_curve(&file->curve)) present |= KC_PART_CURVE;
    if (file->has_enhance) present |= KC_PART_WIRELESS;
    if (file->has_led) present |= KC_PART_LED;

    uint32_t supported = DEBOUNCE_EDIT | SLEEP_EDIT;
    if (valid_dpi(&from.dpi, &now.dpi, f->dpi_separate_support, mode)) supported |= DPI_EDIT;
    if (rates) supported |= POLL_EDIT;
    if (!from.sensor.fps20k || f->fps20k_support) supported |= SENSOR_EDIT;
    if (f->angle_support) supported |= ANGLE_EDIT;
    if (f->debounce_support && mappings) supported |= KC_PART_KEY_DEBOUNCE;
    if (f->pair_key_support && mappings) supported |= KC_PART_PAIRING;
    if (mouse->has_scroll) supported |= KC_PART_SCROLL;
    if (f->dynamic_dpi_support && mouse->has_curve) supported |= KC_PART_CURVE;
    if (mouse->has_enhance) supported |= KC_PART_WIRELESS;
    if (mouse->has_led) supported |= KC_PART_LED;

    uint32_t differs = kc_draft_difference(&now, &from, mode);
    if (memcmp(file->base.key_debounce_ms, mouse->base.key_debounce_ms, 5)) differs |= KC_PART_KEY_DEBOUNCE;
    if (file->pair_keys.mask != mouse->pair_keys.mask || hold_time(&file->pair_keys) != hold_time(&mouse->pair_keys))
        differs |= KC_PART_PAIRING;
    if (file->scroll.enabled != mouse->scroll.enabled ||
        (file->scroll.enabled && file->scroll.window_ms != mouse->scroll.window_ms)) differs |= KC_PART_SCROLL;
    if (!same_curve(&file->curve, &mouse->curve)) differs |= KC_PART_CURVE;
    if (file->wireless_enhance != mouse->wireless_enhance) differs |= KC_PART_WIRELESS;
    if (file->led != mouse->led) differs |= KC_PART_LED;

    for (unsigned i = 0; i < KC_M7_BUTTON_COUNT; ++i) {
        uint32_t bit = (uint32_t)KC_PART_BUTTON << i;
        kc_m7_macro_t prepared;
        bool macro = file->keys[i].fun_type == KC_M7_FUN_MACRO;
        if (!file->source_mapping_unavailable && (live || file->complete_mapping) &&
            (!macro || (file->has_macro[i] && kc_macro_balanced(&file->macros[i]) &&
                        kc_m7_prepare_macro_for_tx(&file->macros[i], &prepared)))) present |= bit;
        if (mappings && !mouse->source_mapping_unavailable &&
            (mouse->keys[i].fun_type != KC_M7_FUN_MACRO || mouse->has_macro[i])) supported |= bit;
        if (!same_button(file, mouse, i)) differs |= bit;
    }
    plan.in_file = present;
    plan.supported = supported;
    plan.differs = present & supported & differs;
    return plan;
}

static bool left_click(unsigned slot, const kc_m7_key_binding_t *k) {
    return (slot == 0 && k->fun_type == KC_M7_FUN_DEFAULT) ||
           (k->fun_type == KC_M7_FUN_MOUSE && k->mouse_code == KC_M7_MOUSE_LEFT);
}
bool kc_recovery_keeps_left_click(const kc_m7_profile_snapshot_t *file, const kc_m7_profile_snapshot_t *mouse,
                                  uint32_t parts, bool locked) {
    bool any = false;
    if (!(parts & KC_PART_BUTTONS)) return true;
    for (unsigned i = 0; i < KC_M7_BUTTON_COUNT; ++i) {
        const kc_m7_key_binding_t *k = (parts & ((uint32_t)KC_PART_BUTTON << i)) ? &file->keys[i] : &mouse->keys[i];
        bool left = left_click(i, k);
        if (i == 0 && locked && !left && left_click(0, &mouse->keys[0])) return false;
        any |= left;
    }
    return any;
}

/* ============================================================================
 * Workspaces
 * ========================================================================== */

static const unsigned char first_order[KC_CARDS] = {0, 8, 2, 1, 5, 3, 4, 6, 7};
static bool known(const kc_card *c) { return c->id >= 1 && c->id <= KC_CARDS; }

void kc_space_read(const kc_space *w, unsigned char order[KC_CARDS], unsigned *hidden) {
    unsigned seen = 0, count = 0;
    *hidden = 0;
    for (unsigned i = 0; i < w->cards && i < KC_CARD_SLOTS; ++i) {
        const kc_card *c = &w->card[i];
        if (!known(c) || (seen & (1u << (c->id - 1u)))) continue;
        unsigned card = c->id - 1u;
        seen |= 1u << card;
        order[count++] = (unsigned char)card;
        if (c->hidden) *hidden |= 1u << card;
    }
    for (unsigned i = 0; i < KC_CARDS; ++i)
        if (!(seen & (1u << i))) order[count++] = (unsigned char)i;
    if (*hidden == (1u << KC_CARDS) - 1u) *hidden = 0;
}

void kc_space_write(kc_space *w, const unsigned char order[KC_CARDS], unsigned hidden) {
    unsigned next = 0;
    for (unsigned i = 0; i < w->cards && i < KC_CARD_SLOTS && next < KC_CARDS; ++i) {
        if (!known(&w->card[i])) continue;
        w->card[i].id = (uint16_t)(order[next] + 1u);
        w->card[i].hidden = (hidden >> order[next]) & 1u;
        ++next;
    }
    while (next < KC_CARDS && w->cards < KC_CARD_SLOTS) {
        kc_card c = {(uint16_t)(order[next] + 1u), (uint16_t)((hidden >> order[next]) & 1u)};
        w->card[w->cards++] = c;
        ++next;
    }
}

void kc_space_reset(kc_space *w) {
    w->size = w->shortcut = 0;
    kc_space_write(w, first_order, 0);
}

kc_space *kc_spaces_find(kc_spaces *s, uint32_t id) {
    for (unsigned i = 0; i < s->count && i < KC_SPACES; ++i)
        if (s->space[i].id == id) return &s->space[i];
    return NULL;
}
kc_space *kc_spaces_current(kc_spaces *s) {
    kc_space *w = kc_spaces_find(s, s->current);
    if (w) return w;
    s->current = s->space[0].id;
    return &s->space[0];
}

kc_space *kc_spaces_add(kc_spaces *s, bool copy, const wchar_t *name) {
    if (s->count >= KC_SPACES) return NULL;
    kc_space *w = &s->space[s->count];
    if (copy && s->count)
        *w = *kc_spaces_current(s);
    else {
        memset(w, 0, sizeof(*w));
        kc_space_reset(w);
    }
    wcsncpy(w->name, name, 31);
    w->name[31] = 0;
    w->profile = 0;
    w->id = s->next_id++;
    s->count++;
    s->current = w->id;
    return w;
}
bool kc_spaces_remove(kc_spaces *s, uint32_t id) {
    kc_space *w = kc_spaces_find(s, id);
    if (!w || s->count < 2) return false;
    size_t after = (size_t)(&s->space[s->count] - w - 1);
    memmove(w, w + 1, after * sizeof(*w));
    memset(&s->space[--s->count], 0, sizeof(*w));
    (void)kc_spaces_current(s);
    return true;
}

void kc_spaces_default(kc_spaces *s) {
    memset(s, 0, sizeof(*s));
    s->version = KC_SPACES_VERSION;
    s->next_id = 1;
    (void)kc_spaces_add(s, false, L"Everyday");
    kc_space *gaming = kc_spaces_add(s, false, L"Gaming");
    kc_space *work = kc_spaces_add(s, false, L"Productivity");
    if (gaming) kc_space_write(gaming, first_order, (1u << 6) | (1u << 7) | (1u << 3));
    if (work) kc_space_write(work, first_order, (1u << 1) | (1u << 4) | (1u << 0));
    s->current = s->space[0].id;
}

bool kc_spaces_upgrade(kc_spaces *to, const kc_spaces_v3 *from) {
    if (from->version != 3 || !from->count || from->count > KC_SPACES || from->current >= from->count) return false;
    for (unsigned i = 0; i < from->count; ++i) {
        const kc_space_v3 *w = &from->spaces[i];
        unsigned seen = 0;
        if (w->name[31]) return false;
        for (unsigned j = 0; j < KC_CARDS; ++j) {
            if (w->order[j] >= KC_CARDS || (seen & (1u << w->order[j]))) return false;
            seen |= 1u << w->order[j];
        }
    }
    kc_spaces next;
    memset(&next, 0, sizeof(next));
    next.version = KC_SPACES_VERSION;
    next.next_id = 1;
    for (unsigned i = 0; i < from->count; ++i) {
        const kc_space_v3 *w = &from->spaces[i];
        kc_space *n = kc_spaces_add(&next, false, w->name);
        if (!n) return false;
        kc_space_write(n, w->order, w->hidden);
        n->profile = w->profile;
        n->size = w->size;
        n->shortcut = w->shortcut;
    }
    next.current = next.space[from->current].id;
    next.startup = from->startup;
    next.last = from->last;
    next.theme = from->theme;
    next.accent = from->accent;
    next.solid = from->solid;
    next.still = from->still;
    for (unsigned i = 0; i < 7; ++i) next.subtabs[i] = from->subtabs[i];
    *to = next;
    return true;
}

bool kc_spaces_repair(kc_spaces *s) {
    if (s->version != KC_SPACES_VERSION || !s->count || s->count > KC_SPACES) return false;
    uint32_t top = 0;
    for (unsigned i = 0; i < s->count; ++i)
        if (s->space[i].id > top && s->space[i].id != UINT32_MAX) top = s->space[i].id;
    if (s->next_id <= top) s->next_id = top + 1u;
    for (unsigned i = 0; i < s->count; ++i) {
        kc_space *w = &s->space[i];
        w->name[31] = 0;
        if (!w->name[0]) wcscpy(w->name, L"Workspace");
        bool taken = !w->id || w->id == UINT32_MAX;
        for (unsigned j = 0; j < i; ++j) taken |= s->space[j].id == w->id;
        if (taken) w->id = s->next_id++;
        if (w->cards > KC_CARD_SLOTS) w->cards = KC_CARD_SLOTS;
        unsigned kept = 0;
        for (unsigned j = 0; j < w->cards; ++j) {
            bool repeat = !w->card[j].id;
            for (unsigned k = 0; k < kept; ++k) repeat |= w->card[k].id == w->card[j].id;
            if (!repeat) w->card[kept++] = w->card[j];
        }
        w->cards = kept;
        unsigned char order[KC_CARDS];
        unsigned hidden;
        kc_space_read(w, order, &hidden);
        kc_space_write(w, order, hidden);
    }
    (void)kc_spaces_current(s);
    return true;
}

kc_grid kc_grid_fit(int cards, unsigned size, int width, int room, int gap, int min_width, int min_height) {
    kc_grid g = {size == 1 ? 2 : size == 2 ? 4 : cards <= 4 ? 2 : 3, 1, min_height, 0};
    if (cards < 1) cards = 1;
    while (g.columns > 1 && (width + gap) / g.columns - gap < min_width) --g.columns;
    g.rows = (cards + g.columns - 1) / g.columns;
    int fit = (room + gap) / g.rows - gap;
    if (fit > g.height) g.height = fit;
    g.content = g.rows * (g.height + gap) - gap;
    return g;
}

/* ============================================================================
 * Aim Lab
 * ========================================================================== */

unsigned kc_aim_difference(const kc_aim_run *a, const kc_aim_run *b) {
    const kc_aim_setup *x = &a->setup, *y = &b->setup;
    const struct {
        uint32_t x, y;
        unsigned bit;
    } pairs[] = {{x->dpi, y->dpi, KC_AIM_DPI},
                 {x->dpi_y, y->dpi_y, KC_AIM_DPI},
                 {x->polling, y->polling, KC_AIM_POLLING},
                 {x->sensor, y->sensor, KC_AIM_SENSOR},
                 {x->mode, y->mode, KC_AIM_LINK}};
    unsigned out = a->test != b->test ? KC_AIM_TEST : 0u;
    if (!x->dpi || !y->dpi) out |= KC_AIM_UNKNOWN;
    for (unsigned i = 0; i < sizeof(pairs) / sizeof(pairs[0]); ++i) {
        if (pairs[i].x == pairs[i].y) continue;
        out |= pairs[i].x && pairs[i].y ? pairs[i].bit : KC_AIM_UNKNOWN;
    }
    if (x->accel != y->accel) out |= x->accel && y->accel ? KC_AIM_ACCEL : KC_AIM_UNKNOWN;
    else if (x->accel == 2 && (x->accel_ratio != y->accel_ratio || x->rotation != y->rotation)) out |= KC_AIM_ACCEL;
    return out;
}

kc_aim_summary kc_aim_compare(const kc_aim_log *log, unsigned index) {
    kc_aim_summary s;
    memset(&s, 0, sizeof(s));
    s.previous = -1;
    if (log->count > KC_AIM_RUNS || index >= log->count) return s;
    const kc_aim_run *base = &log->run[index];
    s.best = index;
    for (unsigned i = 0; i < log->count; ++i) {
        const kc_aim_run *r = &log->run[i];
        if (i != index && kc_aim_difference(base, r)) continue;
        s.count++;
        s.mean_accuracy += r->accuracy;
        s.mean_time += r->time_ms;
        s.mean_error += r->error;
        if (r->accuracy > log->run[s.best].accuracy) s.best = i;
        if (i > index && s.previous < 0) s.previous = (int)i;
    }
    s.mean_accuracy /= s.count;
    s.mean_time /= s.count;
    s.mean_error /= s.count;
    return s;
}

void kc_aim_add(kc_aim_log *log, const kc_aim_run *run) {
    if (log->count > KC_AIM_RUNS) log->count = KC_AIM_RUNS;
    unsigned keep = log->count < KC_AIM_RUNS ? log->count : KC_AIM_RUNS - 1u;
    memmove(&log->run[1], &log->run[0], keep * sizeof(log->run[0]));
    log->run[0] = *run;
    log->count = keep + 1u;
}

/* ============================================================================
 * Cross-Screen layout
 * ========================================================================== */

enum { AT_LEFT = 1, AT_RIGHT, AT_TOP, AT_BOTTOM };
static kc_box bounds_of(const kc_box *d, int count) {
    kc_box b = d[0];
    for (int i = 1; i < count; ++i) {
        if (d[i].left < b.left) b.left = d[i].left;
        if (d[i].top < b.top) b.top = d[i].top;
        if (d[i].right > b.right) b.right = d[i].right;
        if (d[i].bottom > b.bottom) b.bottom = d[i].bottom;
    }
    return b;
}

bool kc_layout_fit(const kc_box *displays, int count, int remote_w, int remote_h, unsigned edge, kc_box area, int gap,
                   kc_box *out_displays, kc_box *out_remote) {
    if (count < 1) return false;
    kc_box all = bounds_of(displays, count);
    double w = (double)all.right - all.left, h = (double)all.bottom - all.top;
    double room_w = area.right - area.left, room_h = area.bottom - area.top;
    if (w <= 0 || h <= 0 || room_w < 8 || room_h < 8) return false;
    if (remote_w <= 0 || remote_h <= 0) {
        remote_w = displays[0].right - displays[0].left;
        remote_h = displays[0].bottom - displays[0].top;
    }
    bool stacked = edge == AT_TOP || edge == AT_BOTTOM;
    if (edge < AT_LEFT || edge > AT_BOTTOM) gap *= 4;
    double rw = remote_w, rh = remote_h;
    double total_w = stacked ? (w > rw ? w : rw) : w + rw;
    double total_h = stacked ? h + rh : (h > rh ? h : rh);
    double sx = (room_w - (stacked ? 0 : gap)) / total_w, sy = (room_h - (stacked ? gap : 0)) / total_h;
    double k = sx < sy ? sx : sy;
    if (k <= 0) return false;
    double used_w = total_w * k + (stacked ? 0 : gap), used_h = total_h * k + (stacked ? gap : 0);
    double left = area.left + (room_w - used_w) / 2, top = area.top + (room_h - used_h) / 2;
    double here_x = left, here_y = top, there_x = left, there_y = top;
    if (stacked) {
        here_x += (used_w - w * k) / 2;
        there_x += (used_w - rw * k) / 2;
        if (edge == AT_TOP) here_y += rh * k + gap;
        else there_y += h * k + gap;
    } else {
        here_y += (used_h - h * k) / 2;
        there_y += (used_h - rh * k) / 2;
        if (edge == AT_LEFT) here_x += rw * k + gap;
        else there_x += w * k + gap;
    }
    for (int i = 0; i < count; ++i) {
        out_displays[i].left = (int)(here_x + (displays[i].left - all.left) * k + 0.5);
        out_displays[i].top = (int)(here_y + (displays[i].top - all.top) * k + 0.5);
        out_displays[i].right = (int)(here_x + (displays[i].right - all.left) * k + 0.5);
        out_displays[i].bottom = (int)(here_y + (displays[i].bottom - all.top) * k + 0.5);
    }
    out_remote->left = (int)(there_x + 0.5);
    out_remote->top = (int)(there_y + 0.5);
    out_remote->right = (int)(there_x + rw * k + 0.5);
    out_remote->bottom = (int)(there_y + rh * k + 0.5);
    return true;
}

unsigned kc_layout_edge(const kc_box *displays, int count, int x, int y) {
    if (count < 1) return 0;
    kc_box b = bounds_of(displays, count);
    if (x >= b.left && x < b.right && y >= b.top && y < b.bottom) return 0;
    double w = (double)b.right - b.left, h = (double)b.bottom - b.top;
    if (w <= 0 || h <= 0) return 0;
    double dx = (x - (b.left + w / 2)) / w, dy = (y - (b.top + h / 2)) / h;
    if ((dx < 0 ? -dx : dx) >= (dy < 0 ? -dy : dy)) return dx < 0 ? AT_LEFT : AT_RIGHT;
    return dy < 0 ? AT_TOP : AT_BOTTOM;
}

bool kc_layout_reaches(const kc_box *displays, int count, int index, unsigned edge) {
    if (index < 0 || index >= count) return false;
    kc_box b = bounds_of(displays, count);
    const kc_box *d = &displays[index];
    return edge == AT_LEFT    ? d->left == b.left
           : edge == AT_RIGHT ? d->right == b.right
           : edge == AT_TOP   ? d->top == b.top
                              : edge == AT_BOTTOM && d->bottom == b.bottom;
}

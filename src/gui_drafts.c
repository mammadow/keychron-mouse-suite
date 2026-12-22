#include "gui_drafts.h"
#include <string.h>

static bool same_dpi(const kc_m7_dpi_config_t *x, const kc_m7_dpi_config_t *y, unsigned mode) {
    if (x->stage_count != y->stage_count || x->stage_count > KC_M7_MAX_DPI_STAGES ||
        x->active_stage[mode] != y->active_stage[mode])
        return false;
    for (unsigned i = 0; i < x->stage_count; i++) {
        if (x->values[i] != y->values[i] || x->xy_independent[i] != y->xy_independent[i] ||
            (x->xy_independent[i] && x->values_y[i] != y->values_y[i]))
            return false;
    }
    return true;
}
static bool same_rates(const kc_m7_polling_config_t *x, const kc_m7_polling_config_t *y, unsigned mode) {
    if (x->has_separate != y->has_separate) return false;
    if (!x->has_separate)
        return x->stage_count <= KC_M7_MAX_POLL_STAGES && x->stage_count == y->stage_count &&
               x->active_stage[mode] == y->active_stage[mode] &&
               !memcmp(x->stage_codes, y->stage_codes, x->stage_count);
    return x->wired_count <= KC_M7_MAX_POLL_STAGES && x->wireless_count <= KC_M7_MAX_POLL_STAGES &&
           x->wired_count == y->wired_count && x->wireless_count == y->wireless_count &&
           x->wired_active == y->wired_active && x->wireless_active == y->wireless_active &&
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
bool kc_profile_bindings_match(const kc_m7_profile_snapshot_t *expected,
                               const kc_m7_profile_snapshot_t *actual) {
    uint8_t x[11 + KC_M7_MAX_MACRO_EVENTS * 4] = {0}, y[sizeof(x)] = {0};
    for (unsigned i = 0; i < KC_M7_BUTTON_COUNT; ++i) {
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
        if (!n || n != m || memcmp(x, y, n)) return false;
    }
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

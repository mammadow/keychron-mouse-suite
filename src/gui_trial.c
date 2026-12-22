#include "gui_trial.h"
#include "gui_drafts.h"
#include <string.h>

static bool valid(const kc_m7_dpi_config_t *d, unsigned mode) {
    if (mode >= 3 || !d->stage_count || d->stage_count > KC_M7_MAX_DPI_STAGES ||
        d->active_stage[mode] >= d->stage_count || !d->step_dpi || !d->max_dpi) return false;
    for (unsigned i = 0; i < d->stage_count; ++i) {
        unsigned x = d->values[i], y = d->values_y[i];
        if (x < 50 || x > d->max_dpi || x % d->step_dpi ||
            (i && x <= d->values[i-1]) ||
            (d->xy_independent[i] && (y < 50 || y > d->max_dpi || y % d->step_dpi))) return false;
    }
    return true;
}

static bool same(const kc_m7_dpi_config_t *a, const kc_m7_dpi_config_t *b, unsigned mode) {
    kc_studio_settings left = {0}, right = {0};
    left.dpi = *a;
    right.dpi = *b;
    return a->max_dpi == b->max_dpi && a->step_dpi == b->step_dpi &&
           !(kc_draft_difference(&left, &right, mode) & DPI_EDIT);
}

bool kc_trial_begin(kc_trial_record *r, const kc_trial_target *t,
                    const kc_m7_dpi_config_t *current, const kc_m7_dpi_config_t *proposed) {
    if (r->pending || !t->vid || !t->pid || !t->serial[0] || t->serial[127] ||
        t->profile >= KC_M7_MAX_PROFILES || !valid(current,t->mode) || !valid(proposed,t->mode) ||
        current->max_dpi != proposed->max_dpi || current->step_dpi != proposed->step_dpi ||
        same(current,proposed,t->mode)) return false;
    r->version = r->pending = 1;
    r->target = *t;
    r->original = *current;
    r->proposed = *proposed;
    return true;
}

kc_trial_reading kc_trial_check(const kc_trial_record *r, const kc_trial_target *t,
                                const kc_m7_dpi_config_t *observed) {
    const kc_trial_target *saved = &r->target;
    if (r->version != 1 || r->pending != 1 || !t->serial[0] || t->serial[127] || saved->serial[127] ||
        wcscmp(t->serial,saved->serial) || t->vid != saved->vid || t->pid != saved->pid ||
        t->link != saved->link || t->protocol != saved->protocol || t->mode != saved->mode ||
        t->profile != saved->profile || t->firmware != saved->firmware ||
        memcmp(t->revision,saved->revision,sizeof(t->revision)) ||
        !valid(&r->original,t->mode) || !valid(&r->proposed,t->mode)) return KC_TRIAL_UNCERTAIN;
    if (same(observed,&r->original,t->mode)) return KC_TRIAL_ORIGINAL;
    if (same(observed,&r->proposed,t->mode)) return KC_TRIAL_PROPOSED;
    return KC_TRIAL_UNCERTAIN;
}

kc_trial_action kc_trial_decide(kc_trial_phase phase, kc_trial_reading reading) {
    if (reading == KC_TRIAL_ORIGINAL) return TRIAL_FINISH;
    if (reading != KC_TRIAL_PROPOSED) return TRIAL_PAUSE;
    switch (phase) {
    case TRIAL_IDLE: return TRIAL_ASK;
    case TRIAL_START: return TRIAL_COUNTDOWN;
    case TRIAL_LIVE: return TRIAL_WAIT;
    case TRIAL_KEEP: return TRIAL_ACCEPT;
    default: return TRIAL_PAUSE;
    }
}

unsigned kc_trial_seconds(uint64_t deadline, uint64_t now) {
    return now >= deadline ? 0u : (unsigned)((deadline - now + 999) / 1000);
}

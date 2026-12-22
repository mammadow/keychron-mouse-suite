#pragma once
#include "m7_protocol.h"
#include <wchar.h>

typedef struct {
    wchar_t serial[128];
    unsigned vid, pid, firmware, link, protocol, profile, mode;
    char revision[24];
} kc_trial_target;

typedef struct {
    unsigned version, pending;
    kc_trial_target target;
    kc_m7_dpi_config_t original, proposed;
} kc_trial_record;

typedef enum {
    KC_TRIAL_UNCERTAIN, KC_TRIAL_ORIGINAL, KC_TRIAL_PROPOSED
} kc_trial_reading;

bool kc_trial_begin(kc_trial_record *record, const kc_trial_target *target,
                    const kc_m7_dpi_config_t *current, const kc_m7_dpi_config_t *proposed);
kc_trial_reading kc_trial_check(const kc_trial_record *record, const kc_trial_target *target,
                                const kc_m7_dpi_config_t *observed);
typedef enum { TRIAL_IDLE, TRIAL_START, TRIAL_LIVE, TRIAL_KEEP, TRIAL_REVERT } kc_trial_phase;
typedef enum { TRIAL_PAUSE, TRIAL_FINISH, TRIAL_ASK, TRIAL_COUNTDOWN, TRIAL_ACCEPT, TRIAL_WAIT } kc_trial_action;
kc_trial_action kc_trial_decide(kc_trial_phase phase, kc_trial_reading reading);
unsigned kc_trial_seconds(uint64_t deadline, uint64_t now);

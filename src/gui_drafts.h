#pragma once
#include "m7_protocol.h"
bool kc_profile_bindings_match(const kc_m7_profile_snapshot_t *expected,
                               const kc_m7_profile_snapshot_t *actual);
bool kc_macro_balanced(const kc_m7_macro_t *m);
typedef struct {
    kc_m7_dpi_config_t dpi;
    kc_m7_polling_config_t poll;
    kc_m7_sensor_config_t sensor;
    uint8_t debounce, sleep;
} kc_studio_settings;
enum { DPI_EDIT = 1, POLL_EDIT = 2, SENSOR_EDIT = 4, DEBOUNCE_EDIT = 8, SLEEP_EDIT = 16, ANGLE_EDIT = 32 };
unsigned kc_draft_difference(const kc_studio_settings *a, const kc_studio_settings *b, unsigned mode);
unsigned kc_draft_merge(kc_studio_settings *base, kc_studio_settings *edit,
                        const kc_studio_settings *fresh, unsigned mode, unsigned *dirty);

#pragma once
/* Rules behind the Studio pages. Nothing here touches a window, a file or the mouse. */
#include "m7_protocol.h"
#include <wchar.h>

bool kc_profile_bindings_match(const kc_m7_profile_snapshot_t *expected,
                               const kc_m7_profile_snapshot_t *actual);
bool kc_macro_balanced(const kc_m7_macro_t *m);
/** Move one event so that it ends up at index to. Returns false when nothing changes. */
bool kc_macro_move(kc_m7_macro_t *m, unsigned from, unsigned to);
enum { KC_STEP_NOT_RELEASED = 1, KC_STEP_NOT_PRESSED, KC_STEP_REPEATED };
/** Find presses and releases without a partner. Returns how many, with the reason per step (0 = fine). */
unsigned kc_macro_unpaired(const kc_m7_macro_t *m, uint8_t why[KC_M7_MAX_MACRO_EVENTS]);

/* ---- Drafts ---- */

typedef struct {
    kc_m7_dpi_config_t dpi;
    kc_m7_polling_config_t poll;
    kc_m7_sensor_config_t sensor;
    uint8_t debounce, sleep;
} kc_studio_settings;
enum { DPI_EDIT = 1, POLL_EDIT = 2, SENSOR_EDIT = 4, DEBOUNCE_EDIT = 8, SLEEP_EDIT = 16, ANGLE_EDIT = 32 };
enum { KC_SECTIONS = 6, KC_ALL_SECTIONS = 63 };
unsigned kc_draft_difference(const kc_studio_settings *a, const kc_studio_settings *b, unsigned mode);
unsigned kc_draft_merge(kc_studio_settings *base, kc_studio_settings *edit,
                        const kc_studio_settings *fresh, unsigned mode, unsigned *dirty);
void kc_settings_copy(kc_studio_settings *to, const kc_studio_settings *from, unsigned mask);

/* Pending edits for one profile and connection. A section's revision grows with every edit, so a result for an
 * older revision can never clear a newer one. */
typedef struct {
    unsigned dirty, conflicts;
    uint16_t pid, vid;
    char firmware[24];
    kc_studio_settings original, edit;
    uint32_t revision[KC_SECTIONS];
    uint64_t changed[KC_SECTIONS]; /* UTC file time of the last edit */
} kc_draft;
/** Record what the controls show now. *clock is the last revision handed out. Returns the sections that changed. */
unsigned kc_draft_edit(kc_draft *d, const kc_studio_settings *now, const kc_studio_settings *edit, unsigned mode,
                       uint32_t *clock, uint64_t time);
/** The mouse confirmed one section at a revision. An older revision keeps the newer edit pending. */
void kc_draft_confirm(kc_draft *d, unsigned bit, uint32_t revision, const kc_studio_settings *fresh);
/** Drop pending sections. */
void kc_draft_discard(kc_draft *d, unsigned mask);
/** Newest edit time over the pending sections, or 0. */
uint64_t kc_draft_time(const kc_draft *d);
/** False when a stored draft holds values the app never writes. */
bool kc_draft_valid(const kc_draft *d);

/* ---- Applying several sections ---- */

/* Every part that can be written and read back on its own. The first six match the draft sections. */
enum {
    KC_PART_KEY_DEBOUNCE = 1 << 6,
    KC_PART_PAIRING = 1 << 7,
    KC_PART_SCROLL = 1 << 8,
    KC_PART_CURVE = 1 << 9,
    KC_PART_WIRELESS = 1 << 10,
    KC_PART_LED = 1 << 11,
    KC_PART_BUTTON = 1 << 12, /* one bit per button from here */
    KC_PART_BUTTONS = 0xFF000,
    KC_PARTS = 20
};
typedef enum { KC_WRITE_CONFIRMED, KC_WRITE_NOT_SENT, KC_WRITE_UNCERTAIN } kc_write_outcome;
/* Progress of one Apply. It is saved before each write, so a crash or a pulled cable leaves an exact record. */
typedef struct {
    uint32_t planned, waiting, sent, confirmed, uncertain;
    uint32_t revision[KC_SECTIONS];
    uint32_t running, tried; /* tried: parts whose write reached the mouse at least once */
    uint16_t pid;
    uint8_t slot, mode;
    uint64_t started;
} kc_batch;
void kc_batch_start(kc_batch *b, uint32_t parts, uint16_t pid, unsigned slot, unsigned mode, uint64_t time);
/** Take the next part to write, or 0 when the batch is finished. */
uint32_t kc_batch_take(kc_batch *b);
/** Take one waiting part out of turn. */
bool kc_batch_choose(kc_batch *b, uint32_t part);
/** Record how the part in flight ended. Anything but a confirmed write stops the batch. */
void kc_batch_result(kc_batch *b, kc_write_outcome outcome);
/** Stop now. A part in flight becomes uncertain and the rest stays unattempted. */
void kc_batch_stop(kc_batch *b);
/** A fresh read settles uncertain parts: those at the target are done, those still unchanged were never written. */
void kc_batch_recheck(kc_batch *b, uint32_t at_target, uint32_t unchanged);
/** Parts that still need attention after the batch stopped. */
uint32_t kc_batch_left(const kc_batch *b);
bool kc_batch_valid(const kc_batch *b);

/* ---- Recovery ---- */

typedef struct {
    uint32_t in_file;   /* present and valid in the file */
    uint32_t supported; /* this mouse has it and its value was read, so it can be backed up first */
    uint32_t differs;   /* in the file, supported, and different from the mouse */
} kc_recovery_plan;
/** Compare a profile file with the mouse, part by part. Both snapshots carry their optional settings.
 *  mappings is false on connections that cannot read button assignments. */
kc_recovery_plan kc_recovery_compare(const kc_m7_profile_snapshot_t *file, const kc_m7_profile_snapshot_t *mouse,
                                     const kc_m7_features_t *features, bool mappings);
/** Whether pressing any button would still left-click after writing the chosen parts. */
bool kc_recovery_keeps_left_click(const kc_m7_profile_snapshot_t *file, const kc_m7_profile_snapshot_t *mouse,
                                  uint32_t parts, bool locked);

/* ---- Workspaces ---- */

/* Cards are stored by a permanent ID. A file from a newer version can list cards this one does not know;
 * they keep their place and are written back unchanged. */
enum { KC_CARDS = 9, KC_CARD_SLOTS = 32, KC_SPACES = 8 };
typedef struct { uint16_t id, hidden; } kc_card;
typedef struct {
    uint32_t id; /* never reused */
    wchar_t name[32];
    uint32_t profile, size, shortcut, cards;
    kc_card card[KC_CARD_SLOTS];
    uint32_t reserved[4];
} kc_space;
typedef struct {
    uint32_t version, count, current, next_id, startup, last, theme, accent, solid, still;
    int32_t subtabs[7];
    uint32_t reserved[7];
    kc_space space[KC_SPACES];
} kc_spaces;
enum { KC_SPACES_VERSION = 4 };
/* Layout used by workspace-v3.bin. */
typedef struct {
    wchar_t name[32];
    unsigned char order[KC_CARDS], profile;
    unsigned hidden, size, shortcut;
} kc_space_v3;
typedef struct {
    unsigned version, count, current, startup, last, theme, accent, solid, still;
    int subtabs[7];
    kc_space_v3 spaces[KC_SPACES];
} kc_spaces_v3;

void kc_spaces_default(kc_spaces *s);
/** Convert the previous file. Returns false and leaves *to alone when it does not make sense. */
bool kc_spaces_upgrade(kc_spaces *to, const kc_spaces_v3 *from);
/** Make a loaded file usable: add cards it does not list, drop duplicates, give every workspace a unique ID.
 *  Returns false when the file cannot be used at all. */
bool kc_spaces_repair(kc_spaces *s);
/** The current workspace. Falls back to the first one when its ID no longer exists. */
kc_space *kc_spaces_current(kc_spaces *s);
kc_space *kc_spaces_find(kc_spaces *s, uint32_t id);
/** Append a workspace and make it current. It copies the current one, or starts from the default cards. */
kc_space *kc_spaces_add(kc_spaces *s, bool copy, const wchar_t *name);
bool kc_spaces_remove(kc_spaces *s, uint32_t id);
/** Restore the default order and visibility. Unknown cards stay in the list. */
void kc_space_reset(kc_space *w);
/** Known cards in display order as indexes 0..KC_CARDS-1, plus a mask of the hidden ones. */
void kc_space_read(const kc_space *w, unsigned char order[KC_CARDS], unsigned *hidden);
/** Write the order and visibility of the known cards without moving unknown ones. */
void kc_space_write(kc_space *w, const unsigned char order[KC_CARDS], unsigned hidden);

typedef struct { int columns, rows, height, content; } kc_grid;
/** Fit cards into a viewport. height is one card without its gap. When content exceeds room the page scrolls. */
kc_grid kc_grid_fit(int cards, unsigned size, int width, int room, int gap, int min_width, int min_height);

/* ---- Aim Lab ---- */

/* The setup a result was measured with. Zero means unknown. The test reads raw movement, so the Windows pointer
 * settings are kept for reference but do not make two runs different. */
typedef struct {
    uint32_t dpi, dpi_y, polling;
    uint32_t mode;           /* 1 + work mode */
    uint32_t profile;        /* 1 + profile slot */
    uint32_t pointer_speed;  /* Windows setting 1..20 */
    uint32_t precision;      /* 1 off, 2 on */
    uint32_t accel;          /* 1 off, 2 on */
    uint32_t accel_ratio;    /* thousandths */
    uint32_t sensor;         /* 1 + bit 0 20K FPS, bit 1 Motion Sync, bits 2-3 lift-off */
    uint32_t rotation;       /* RawAccel rotation in hundredths of a degree, plus 36000 */
    uint32_t reserved[5];
} kc_aim_setup;
typedef struct {
    uint64_t when;           /* local file time */
    uint32_t test;           /* 0 calibration, 1 blind A/B */
    uint32_t samples;
    double accuracy, time_ms, error;
    kc_aim_setup setup;
} kc_aim_run;
enum { KC_AIM_RUNS = 128 };
typedef struct {
    uint32_t version, count;
    kc_aim_run run[KC_AIM_RUNS]; /* newest first */
} kc_aim_log;
enum {
    KC_AIM_TEST = 1, KC_AIM_DPI = 2, KC_AIM_POLLING = 4, KC_AIM_ACCEL = 16, KC_AIM_SENSOR = 32,
    KC_AIM_LINK = 64, KC_AIM_UNKNOWN = 128
};
/** What differs between two runs, as KC_AIM_ bits. 0 means the results can be compared directly. */
unsigned kc_aim_difference(const kc_aim_run *a, const kc_aim_run *b);
typedef struct {
    unsigned count, best;   /* runs like the chosen one, and the index of the best */
    double mean_accuracy, mean_time, mean_error;
    int previous;           /* next older run like it, or -1 */
} kc_aim_summary;
/** Summarize the runs that share the test and conditions of one run. */
kc_aim_summary kc_aim_compare(const kc_aim_log *log, unsigned index);
void kc_aim_add(kc_aim_log *log, const kc_aim_run *run);

/* ---- Cross-Screen layout ---- */

typedef struct { int left, top, right, bottom; } kc_box;
/** Fit local displays and one remote display, attached to an edge (kc_cross_dir_t, 0 = none), into an area.
 *  A remote size of 0 is unknown and drawn as a neutral placeholder. Returns false when there is nothing to draw. */
bool kc_layout_fit(const kc_box *displays, int count, int remote_w, int remote_h, unsigned edge, kc_box area, int gap,
                   kc_box *out_displays, kc_box *out_remote);
/** Edge of the display group nearest to a point, as kc_cross_dir_t. 0 while the point is inside the group. */
unsigned kc_layout_edge(const kc_box *displays, int count, int x, int y);
/** Whether a display reaches the outer boundary on this edge, so the pointer can cross there. */
bool kc_layout_reaches(const kc_box *displays, int count, int index, unsigned edge);

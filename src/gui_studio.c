#include "gui_studio.h"
#include "gui_dialogs.h"
#include "gui_sidebar.h"
#include "settings_win.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "gui_trial.h"
#define TRIAL_FILE L"dpi-trial-v1.bin"
static HWND preview_window;
static kc_trial_record trial;
static bool trial_damaged;
static uint64_t trial_deadline;
static kc_trial_phase trial_phase;
static void trial_result(kc_gui_app_t *a, const kc_gui_job_result_t *r);
static kc_trial_reading trial_read(const kc_gui_app_t *a);
enum { TILES = KC_CARDS };
enum { LAST_APPLY = 23, RETRY_RESTORE = 90 }; /* reports without a page of their own */
static kc_spaces ui;
static const wchar_t *const names[TILES] = {L"Sensitivity",  L"Sensor",  L"Buttons",
                                            L"Macros",       L"Aim Lab", L"Auto-Switch",
                                            L"Cross-Screen", L"Tools",   L"Battery"};
static bool ready;
static kc_table_row *log_line(void);
static HWND home(const kc_gui_app_t *a, int id);
static void apply_space(kc_gui_app_t *a);
static void log_operation(const kc_gui_job_result_t *r);
static int hover = -1;
static LRESULT CALLBACK tile_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
static void appearance(kc_gui_app_t *a);
static kc_space *current(void) { return kc_spaces_current(&ui); }

typedef kc_studio_settings settings;
typedef kc_draft draft;
static struct {
    unsigned version;
    uint32_t clock; /* last revision handed out */
    draft slot[KC_M7_MAX_PROFILES][3];
} book;
/* Progress of the last Apply or restore, with the text shown for each part. */
enum { PART_TEXT = 40, REASON_TEXT = 120 };
static struct {
    unsigned version, shown;
    kc_batch batch;
    wchar_t value[KC_PARTS][PART_TEXT], reason[REASON_TEXT];
} journal;
static kc_batch *const batch = &journal.batch;
static bool backup_pending, refresh_required, retry_after_read;
static const wchar_t *halt; /* why the batch has to stop once the write in flight returns */
static bool uncertain[KC_M7_MAX_PROFILES][3], blocked, book_changed;
/* Files that could not be read, shown once the window is open. */
static struct { wchar_t text[200], what[40]; } notice[8];
static unsigned notices;
/* Source of a restore and the mouse as it was before, kept while the app is open. */
static kc_m7_profile_snapshot_t restore_from, restore_before;
static bool restoring;

static bool data_path(wchar_t path[MAX_PATH], const wchar_t *file) {
    if (!kc_batt_history_get_path_win(path, MAX_PATH, true)) return false;
    wchar_t *slash = wcsrchr(path, L'\\');
    if (!slash || (size_t)(slash - path) + wcslen(file) + 2 > MAX_PATH) return false;
    wcscpy(slash + 1, file);
    return true;
}

/* Small versioned records. The version comes first and a checksum follows the data. */
static unsigned checksum(const unsigned char *data, DWORD size) {
    unsigned sum = 1;
    for (DWORD i = 0; i < size; i++) sum = sum * 33u + data[i];
    return sum;
}
kc_data_state kc_data_load(const wchar_t *name, void *value, DWORD size) {
    wchar_t path[MAX_PATH];
    if (!data_path(path, name)) return KC_DATA_BAD;
    char *buf = NULL;
    size_t got = 0;
    kc_file_state_t state = kc_read_file_w(path, (size_t)size + 4, &buf, &got);
    if (state != KC_FILE_OK)
        return state == KC_FILE_MISSING ? KC_DATA_MISSING : state == KC_FILE_BUSY ? KC_DATA_BUSY : KC_DATA_BAD;
    unsigned sum = 0;
    bool ok = got == (size_t)size + 4 && !memcmp(buf, value, sizeof(unsigned));
    if (ok) {
        memcpy(&sum, buf + size, 4);
        ok = sum == checksum((const unsigned char *)buf, size);
    }
    if (ok) memcpy(value, buf, size);
    free(buf);
    return ok ? KC_DATA_OK : KC_DATA_BAD;
}
bool kc_data_save(const wchar_t *name, const void *value, DWORD size) {
    wchar_t path[MAX_PATH];
    unsigned char *buf = malloc((size_t)size + 4);
    if (!buf) return false;
    memcpy(buf, value, size);
    unsigned sum = checksum(buf, size);
    memcpy(buf + size, &sum, 4);
    bool ok = data_path(path, name) && kc_write_file_atomic_w(path, (const char *)buf, (size_t)size + 4);
    free(buf);
    return ok;
}
static void add_notice(const wchar_t *what, const wchar_t *format, const wchar_t *name, int copy) {
    if (notices >= ARRAYSIZE(notice)) return;
    swprintf(notice[notices].text, ARRAYSIZE(notice[0].text), format, what, name, copy);
    swprintf(notice[notices].what, ARRAYSIZE(notice[0].what), L"%.39ls", what);
    ++notices;
}
static void busy_notice(const wchar_t *what) {
    add_notice(what, L"%ls could not be opened, so changes are not saved. Restart this app to try again.", L"", 0);
}
void kc_studio_file_problem(const wchar_t *name, const wchar_t *what, kc_file_state_t state) {
    if (state == KC_FILE_BUSY || (state == KC_FILE_BAD && !kc_data_set_aside(name, what))) busy_notice(what);
}
/* Keep a file this version cannot read next to the new one instead of overwriting it. */
bool kc_data_set_aside(const wchar_t *name, const wchar_t *what) {
    wchar_t path[MAX_PATH], copy[MAX_PATH + 24];
    if (!data_path(path, name)) return false;
    for (int i = 1; i < 100; i++) {
        swprintf(copy, ARRAYSIZE(copy), L"%ls.unreadable-%d", path, i);
        if (MoveFileExW(path, copy, MOVEFILE_WRITE_THROUGH)) {
            add_notice(what, L"%ls could not be read. The file was kept as %.40ls.unreadable-%d.", name, i);
            return true;
        }
        DWORD e = GetLastError();
        if (e != ERROR_ALREADY_EXISTS && e != ERROR_FILE_EXISTS) break;
    }
    return false;
}
static uint64_t file_time(void) {
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    return ((uint64_t)t.dwHighDateTime << 32) | t.dwLowDateTime;
}

static settings snapshot(const kc_m7_base_config_t *b) {
    settings s = {b->dpi, b->polling, b->sensor, b->debounce_ms, b->sleep_minutes};
    return s;
}
static draft *active(kc_gui_app_t *a) {
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    if (!ready || !a->dev.online || b->profile_current >= KC_M7_MAX_PROFILES || b->active_work_mode >= 3)
        return NULL;
    return &book.slot[b->profile_current][b->active_work_mode];
}
static bool *needs_review(kc_gui_app_t *a) {
    return &uncertain[a->dev.snap.base.profile_current][a->dev.snap.base.active_work_mode];
}
void kc_studio_capture(kc_gui_app_t *a) {
    draft *d = active(a);
    if (!d || a->suppressing_sync || (d->dirty && d->pid != a->dev.paired_pid)) return;
    settings now = snapshot(&a->dev.snap.base);
    settings edit = {a->dpi_draft, a->poll_draft, a->sensor_draft, a->debounce_draft, a->sleep_draft};
    if (!kc_draft_edit(d, &now, &edit, a->dev.snap.base.active_work_mode, &book.clock, file_time())) return;
    d->pid = a->dev.paired_pid;
    d->vid = a->dev.paired_vid;
    memcpy(d->firmware, a->dev.mouse_fw, sizeof(d->firmware));
    d->firmware[sizeof(d->firmware) - 1] = 0;
    book_changed = true;
}

static unsigned section(kc_job_kind_t kind);
static settings requested_values(const kc_gui_job_t *j) {
    settings s = {j->dpi, j->poll, j->sensor, j->u8_arg, j->u8_arg};
    if (j->kind == KC_JOB_SET_ANGLE) s.sensor.angle = j->i8_arg;
    return s;
}

void kc_studio_merge(kc_gui_app_t *a, const kc_gui_job_result_t *result) {
    if (result->kind == KC_JOB_READ_ALL) refresh_required = false;
    if (!a->dev.online) {
        for (int i = 0; i < 5; i++)
            for (int j = 0; j < 3; j++)
                if (book.slot[i][j].dirty) uncertain[i][j] = true;
    }
    draft *d = active(a);
    if (!d || !d->dirty || d->pid != a->dev.paired_pid) return;
    settings fresh = snapshot(&a->dev.snap.base);
    unsigned old = d->dirty;
    const kc_gui_job_t *sent = &a->pending_job;
    if (result->status == KC_HID_OK && sent->guarded && sent->kind == result->kind)
        kc_draft_confirm(d, section(result->kind), sent->revision, &fresh);
    if ((d->dirty & SENSOR_EDIT) &&
        (kc_draft_difference(&d->original, &fresh, a->dev.snap.base.active_work_mode) & SENSOR_EDIT))
        book_changed = true;
    d->conflicts =
        kc_draft_merge(&d->original, &d->edit, &fresh, a->dev.snap.base.active_work_mode, &d->dirty);
    if (old != d->dirty) book_changed = true;
    if (!d->dirty) *needs_review(a) = false;
    if (d->dirty & DPI_EDIT) {
        a->dpi_draft = d->edit.dpi;
        uint8_t sel = a->dpi_draft.active_stage[a->dev.snap.base.active_work_mode];
        a->selected_dpi_stage = sel < a->dpi_draft.stage_count ? sel : 0;
    }
    if (d->dirty & POLL_EDIT) {
        a->poll_draft = d->edit.poll;
        unsigned wm = a->dev.snap.base.active_work_mode;
        uint8_t index =
            a->dev.features.report_rate_separate_support
                ? (a->poll_wireless_tab ? a->poll_draft.wireless_active : a->poll_draft.wired_active)
                : a->poll_draft.active_stage[wm];
        a->selected_poll_stage = index < KC_M7_MAX_POLL_STAGES ? index : 0;
    }
    kc_settings_copy(&fresh, &d->edit, d->dirty);
    a->sensor_draft = fresh.sensor;
    a->debounce_draft = fresh.debounce;
    a->sleep_draft = fresh.sleep;
}

static unsigned section(kc_job_kind_t kind) {
    if (kind == KC_JOB_SET_ANGLE) return ANGLE_EDIT;
    if (kind == KC_JOB_SET_SLEEP) return SLEEP_EDIT;
    if (kind == KC_JOB_SET_DEBOUNCE) return DEBOUNCE_EDIT;
    return kind == KC_JOB_SET_DPI       ? 1u
           : kind == KC_JOB_SET_POLLING ? 2u
           : kind == KC_JOB_SET_SENSOR  ? 4u
                                        : 0u;
}
bool kc_studio_prepare(kc_gui_app_t *a, kc_gui_job_t *job) {
    if (job->trial) {
        if (job->kind != KC_JOB_SET_DPI || (trial_phase != TRIAL_START && trial_phase != TRIAL_REVERT))
            return false;
        bool revert = trial_phase == TRIAL_REVERT;
        if (trial_read(a) != (revert ? KC_TRIAL_PROPOSED : KC_TRIAL_ORIGINAL) ||
            kc_trial_check(&trial, &trial.target, &job->dpi) !=
                (revert ? KC_TRIAL_ORIGINAL : KC_TRIAL_PROPOSED)) return false;
    }
    if (trial_phase != TRIAL_IDLE && !job->trial && job->kind != KC_JOB_READ_ALL) return false;
    if ((trial.pending || trial_damaged) && !job->trial && (job->kind == KC_JOB_SET_DPI || job->kind == KC_JOB_RESET))
        return false;
    unsigned mask = section(job->kind);
    bool switching = job->kind == KC_JOB_SWITCH_PROFILE;
    if (switching && (job->u8_arg >= KC_M7_MAX_PROFILES || job->u8_arg >= a->dev.snap.base.profile_count))
        return false;
    bool extra = switching || job->kind == KC_JOB_RESET || job->kind == KC_JOB_SET_KEY || job->kind == KC_JOB_WRITE_MACRO ||
                 job->kind == KC_JOB_SET_PERKEY_DEB || job->kind == KC_JOB_SET_PAIR_KEYS ||
                 job->kind == KC_JOB_SET_SCROLL_GUARD || job->kind == KC_JOB_SET_WIRELESS_ENH ||
                 job->kind == KC_JOB_SET_INDICATION || job->kind == KC_JOB_SET_DYN_DPI;
    if (!mask && !extra) return true;
    draft *d = active(a);
    if (!d || (!switching && !job->trial && ((d->dirty && (d->pid != a->dev.paired_pid || *needs_review(a))) ||
                               (d->conflicts & mask))))
        return false;
    job->expected = a->dev.snap.base;
    job->expected_pid = a->dev.paired_pid;
    job->expected_vid = a->dev.paired_vid;
    job->expected_link = a->dev.link;
    job->expected_proto = a->dev.proto;
    memcpy(job->expected_fw, a->dev.mouse_fw, sizeof(job->expected_fw));
    job->features = a->dev.features;
    job->baseline = a->dev.snap;
    job->original_curve = a->dev.dyn_dpi;
    job->original_scroll = a->dev.scroll_guard;
    job->original_enhance = a->dev.wireless_enhance;
    job->original_led = a->dev.batt_indication;
    if (refresh_required || (job->kind == KC_JOB_SET_DYN_DPI && !a->dev.has_curve) ||
        (job->kind == KC_JOB_SET_SCROLL_GUARD && !a->dev.has_scroll) ||
        (job->kind == KC_JOB_SET_WIRELESS_ENH && !a->dev.has_enhance)) return false;
    if (job->kind == KC_JOB_SET_SENSOR) job->sensor.angle = job->expected.sensor.angle;
    if (job->kind == KC_JOB_SET_DPI && (!job->dpi.stage_count || job->dpi.stage_count > KC_M7_MAX_DPI_STAGES))
        return false;
    if (job->kind == KC_JOB_SET_ANGLE && !a->dev.features.angle_support) return false;
    if (job->kind == KC_JOB_SET_SLEEP && (!job->u8_arg || job->u8_arg > 240)) return false;
    if (job->kind == KC_JOB_SET_DEBOUNCE && job->u8_arg > 20) return false;
    if (a->dev.link == KC_LINK_USB && a->dev.usb_serial[0] && !a->dev.usb_serial[127])
        wcscpy(job->required_serial, a->dev.usb_serial);
    job->backup = !switching && (job->trial ? trial_phase == TRIAL_START : (!batch->sent || backup_pending));
    /* Tie the write to the edit it carries. A value the draft no longer holds gets no revision. */
    settings wanted = requested_values(job);
    for (unsigned i = 0; i < KC_SECTIONS; i++)
        if (mask == (1u << i) && !(kc_draft_difference(&d->edit, &wanted, job->expected.active_work_mode) & mask))
            job->revision = d->revision[i];
    job->guarded = true;
    return true;
}
static bool same_curve(const kc_m7_dyn_dpi_t *x, const kc_m7_dyn_dpi_t *y) {
    if (x->enabled != y->enabled || x->point_count != y->point_count ||
        x->point_count > KC_M7_DYN_DPI_POINTS) return false;
    for (int i=0; i<x->point_count; ++i)
        if (x->points[i].speed != y->points[i].speed || x->points[i].gain != y->points[i].gain) return false;
    return true;
}

bool kc_studio_matches(const kc_gui_job_t *j, const kc_m7_full_state_t *s, bool verify) {
    if (!s->online || s->paired_pid != j->expected_pid || s->paired_vid != j->expected_vid ||
        s->link != j->expected_link || s->proto != j->expected_proto ||
        memcmp(&j->features, &s->features, sizeof(j->features)) ||
        (j->required_serial[0] && (s->usb_serial[127] || wcscmp(s->usb_serial, j->required_serial))) ||
        (j->trial && (s->dev_info.version != j->fw_ver || memcmp(s->mouse_fw, j->expected_fw, sizeof(s->mouse_fw)))) ||
        s->snap.base.active_work_mode != j->expected.active_work_mode)
        return false;
    if (j->kind == KC_JOB_SWITCH_PROFILE)
        return j->u8_arg < s->snap.base.profile_count &&
               s->snap.base.profile_current == (verify ? j->u8_arg : j->expected.profile_current);
    if (verify && j->kind == KC_JOB_RESET && j->bool_arg)
        return s->snap.base.profile_current < s->snap.base.profile_count;
    if (s->snap.base.profile_current != j->expected.profile_current) return false;
    if (j->kind == KC_JOB_RESET) {
        if (!j->bool_arg && j->u8_arg != s->snap.base.profile_current) return false;
        if (j->bool_arg || (j->snap.base.raw_feat1 & 1u)) {
            if (s->snap.source_mapping_unavailable) return false;
            for (unsigned i = 0; i < KC_M7_BUTTON_COUNT; ++i)
                if (s->snap.keys[i].fun_type == KC_M7_FUN_MACRO && !s->snap.has_macro[i]) return false;
        }
        settings snapshot_before = snapshot(&j->expected), snapshot_after = snapshot(&s->snap.base);
        return verify || (!kc_draft_difference(&snapshot_before, &snapshot_after, j->expected.active_work_mode));
    }
    settings got = snapshot(&s->snap.base), expected = snapshot(&j->expected);
    switch (j->kind) {
    case KC_JOB_SET_KEY:
    case KC_JOB_WRITE_MACRO: {
        if (j->baseline.source_mapping_unavailable || s->snap.source_mapping_unavailable) return false;
        kc_m7_profile_snapshot_t target = j->baseline;
        uint8_t button = j->kind == KC_JOB_SET_KEY ? j->binding.button_index : j->u8_arg;
        bool found = false;
        for (unsigned i=0;i<KC_M7_BUTTON_COUNT;i++) {
            if (target.keys[i].button_index != button) continue;
            if (found) return false;
            found = true;
            if (!verify) continue;
            if (j->kind == KC_JOB_SET_KEY) target.keys[i] = j->binding;
            else {
                target.keys[i].fun_type = KC_M7_FUN_MACRO;
                target.has_macro[i] = true;
                target.macros[i] = j->macro;
            }
        }
        return found && kc_profile_bindings_match(&target, &s->snap);
    }
    case KC_JOB_SET_DYN_DPI:
        return s->has_curve && s->features.dynamic_dpi_support &&
            same_curve(verify ? &j->dyn_dpi : &j->original_curve, &s->dyn_dpi);
    case KC_JOB_SET_SCROLL_GUARD: {
        const kc_m7_scroll_guard_t *v = verify ? &j->scroll_guard : &j->original_scroll;
        return s->has_scroll && v->enabled == s->scroll_guard.enabled && (!v->enabled || v->window_ms == s->scroll_guard.window_ms);
    }
    case KC_JOB_SET_INDICATION:
        return s->has_indication && s->batt_indication == (verify ? j->bool_arg : j->original_led);
    case KC_JOB_SET_WIRELESS_ENH:
        return s->has_enhance && s->wireless_enhance == (verify ? j->bool_arg : j->original_enhance);
    case KC_JOB_SET_PERKEY_DEB:
        return !memcmp(s->snap.base.key_debounce_ms, verify ? j->key_debounce : j->expected.key_debounce_ms, 5);
    case KC_JOB_SET_PAIR_KEYS:
        return s->snap.pair_keys.mask == (verify ? j->u8_arg : j->baseline.pair_keys.mask) &&
            s->snap.pair_keys.hold_sec == (verify ? (j->u8_arg2 ? j->u8_arg2 : 3) : j->baseline.pair_keys.hold_sec);
    default: break;
    }
    if (verify) {
        settings requested = requested_values(j);
        uint8_t mode = j->expected.active_work_mode;
        if (j->kind == KC_JOB_SET_DPI) kc_m7_sort_dpi_stages(&requested.dpi, mode);
        if (j->kind == KC_JOB_SET_POLLING) {
            if (j->bool_arg) {
                kc_m7_sort_polling_stages(&requested.poll, 0, true);
                kc_m7_sort_polling_stages(&requested.poll, 1, true);
            } else
                kc_m7_sort_polling_stages(&requested.poll, mode, false);
        }
        kc_settings_copy(&expected, &requested, section(j->kind));
    }
    return !(kc_draft_difference(&expected, &got, j->expected.active_work_mode) & section(j->kind));
}

/* ---- Applying parts one at a time ---- */

static kc_recovery_plan compare_with(const kc_gui_app_t *a, const kc_m7_profile_snapshot_t *file) {
    static kc_m7_profile_snapshot_t live;
    live = a->dev.snap;
    kc_studio_stamp(&live, &a->dev);
    return kc_recovery_compare(file, &live, &a->dev.features,
                               a->dev.proto != KC_PROTO_4K && a->dev.proto != KC_PROTO_8K_NORDIC);
}
static bool save_journal(void) {
    journal.version = 1;
    return kc_data_save(L"apply-v1.bin", &journal, sizeof(journal));
}
/* The batch belongs to one mouse, profile and connection. */
static bool on_target(const kc_gui_app_t *a) {
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    return a->dev.online && a->dev.paired_pid == batch->pid && b->profile_current == batch->slot &&
           b->active_work_mode == batch->mode;
}
/* Parts the last reading shows at their target. */
static uint32_t settled(kc_gui_app_t *a, uint32_t parts) {
    const draft *d = active(a);
    uint32_t done = 0;
    if (!d || !on_target(a)) return 0;
    for (unsigned i = 0; i < KC_SECTIONS; i++)
        if ((parts & (1u << i)) && !(d->dirty & (1u << i))) done |= 1u << i;
    if (restoring && (parts & ~(uint32_t)KC_ALL_SECTIONS))
        done |= parts & ~(uint32_t)KC_ALL_SECTIONS & ~compare_with(a, &restore_from).differs;
    return done;
}
/* After an uncertain write, a fresh reading tells whether it arrived, never happened, or left something else. */
static void recheck(kc_gui_app_t *a) {
    const draft *d = active(a);
    if (!batch->uncertain || batch->running || !d || !on_target(a) || refresh_required) return;
    settings now = snapshot(&a->dev.snap.base);
    uint32_t untouched = 0;
    for (unsigned i = 0; i < KC_SECTIONS; i++)
        if ((d->dirty & (1u << i)) && d->revision[i] == batch->revision[i] &&
            !(kc_draft_difference(&d->original, &now, batch->mode) & (1u << i))) untouched |= 1u << i;
    if (restoring) untouched |= ~(uint32_t)KC_ALL_SECTIONS & ~compare_with(a, &restore_before).differs;
    uint32_t before = batch->uncertain;
    kc_batch_recheck(batch, settled(a, batch->uncertain), untouched);
    if (batch->uncertain != before) (void)save_journal();
}

static bool part_job(const kc_gui_app_t *a, const draft *d, uint32_t part, kc_gui_job_t *j) {
    const kc_m7_profile_snapshot_t *from = &restore_from;
    memset(j, 0, sizeof(*j));
    switch (part) {
    case DPI_EDIT:
        j->kind = KC_JOB_SET_DPI;
        j->dpi = d->edit.dpi;
        j->bool_arg = a->dev.features.dpi_separate_support;
        j->fw_ver = a->dev.dev_info.version;
        return true;
    case POLL_EDIT:
        j->kind = KC_JOB_SET_POLLING;
        j->poll = d->edit.poll;
        j->bool_arg = a->dev.features.report_rate_separate_support;
        return true;
    case SENSOR_EDIT:
        j->kind = KC_JOB_SET_SENSOR;
        j->sensor = d->edit.sensor;
        return true;
    case ANGLE_EDIT:
        j->kind = KC_JOB_SET_ANGLE;
        j->i8_arg = d->edit.sensor.angle;
        j->bool_arg = j->i8_arg != 0;
        j->features = a->dev.features;
        return true;
    case DEBOUNCE_EDIT:
        j->kind = KC_JOB_SET_DEBOUNCE;
        j->u8_arg = d->edit.debounce;
        return true;
    case SLEEP_EDIT:
        j->kind = KC_JOB_SET_SLEEP;
        j->u8_arg = d->edit.sleep;
        return true;
    default:
        break;
    }
    if (!restoring) return false;
    switch (part) {
    case KC_PART_KEY_DEBOUNCE:
        j->kind = KC_JOB_SET_PERKEY_DEB;
        memcpy(j->key_debounce, from->base.key_debounce_ms, sizeof(j->key_debounce));
        return true;
    case KC_PART_PAIRING:
        j->kind = KC_JOB_SET_PAIR_KEYS;
        j->u8_arg = from->pair_keys.mask;
        j->u8_arg2 = from->pair_keys.hold_sec;
        return true;
    case KC_PART_SCROLL:
        j->kind = KC_JOB_SET_SCROLL_GUARD;
        j->u8_arg = batch->slot;
        j->scroll_guard = from->scroll;
        return true;
    case KC_PART_CURVE:
        j->kind = KC_JOB_SET_DYN_DPI;
        j->dyn_dpi = from->curve;
        j->dyn_dpi.profile = batch->slot;
        return true;
    case KC_PART_WIRELESS:
        j->kind = KC_JOB_SET_WIRELESS_ENH;
        j->bool_arg = from->wireless_enhance;
        return true;
    case KC_PART_LED:
        j->kind = KC_JOB_SET_INDICATION;
        j->bool_arg = from->led;
        return true;
    default:
        break;
    }
    for (unsigned i = 0; i < KC_M7_BUTTON_COUNT; i++) {
        if (part != (uint32_t)KC_PART_BUTTON << i) continue;
        if (from->keys[i].fun_type != KC_M7_FUN_MACRO) {
            j->kind = KC_JOB_SET_KEY;
            j->binding = from->keys[i];
            return true;
        }
        j->kind = KC_JOB_WRITE_MACRO;
        j->u8_arg = from->keys[i].button_index;
        return kc_m7_prepare_macro_for_tx(&from->macros[i], &j->macro);
    }
    return false;
}
/* Buttons go in an order that never leaves the mouse without a left click. */
static bool choose_part(kc_gui_app_t *a) {
    uint32_t early = batch->waiting & ~(uint32_t)KC_PART_BUTTONS;
    if (early || !batch->waiting) return kc_batch_take(batch) != 0;
    for (unsigned i = 0; i < KC_M7_BUTTON_COUNT; i++) {
        uint32_t part = (uint32_t)KC_PART_BUTTON << i;
        if ((batch->waiting & part) &&
            kc_recovery_keeps_left_click(&restore_from, &a->dev.snap, part, a->library.left_click_lock))
            return kc_batch_choose(batch, part);
    }
    return false;
}

static void finish_batch(kc_gui_app_t *a, const wchar_t *reason) {
    kc_batch_stop(batch);
    halt = NULL;
    uint32_t left = kc_batch_left(batch);
    if (reason) wcsncpy(journal.reason, reason, REASON_TEXT - 1);
    else journal.reason[0] = 0;
    journal.reason[REASON_TEXT - 1] = 0;
    journal.shown = !left;
    if (!save_journal() && left)
        kc_gui_set_status(a, L"The result of this apply could not be saved. Review it before closing the app.");
    if (!left) {
        unsigned total = 0;
        for (uint32_t p = batch->planned; p; p &= p - 1u) total++;
        wchar_t text[96];
        swprintf(text, 96, total == 1 ? L"Change confirmed on the mouse." : L"All %u changes confirmed on the mouse.", total);
        kc_gui_set_status(a, text);
        kc_gui_show_toast(a, KC_TOAST_OK, text);
        restoring = false;
        return;
    }
    kc_gui_set_status(a, L"Apply stopped. Confirmed changes are kept, and the rest is still waiting.");
    PostMessageW(a->hwnd, WM_APP + 47, LAST_APPLY, 0);
}

static void dispatch(kc_gui_app_t *a) {
    while (batch->running) {
        const draft *d = active(a);
        if (halt || !d || a->busy || a->pending_hotplug_refresh || refresh_required || !on_target(a)) {
            finish_batch(a, halt ? halt : L"The mouse, profile or connection changed.");
            return;
        }
        for (unsigned i = 0; i < KC_SECTIONS; i++) {
            if (!(batch->waiting & d->dirty & (1u << i))) continue;
            if (d->revision[i] == batch->revision[i] && !(d->conflicts & (1u << i))) continue;
            finish_batch(a, d->revision[i] != batch->revision[i]
                                ? L"You edited a setting that was still waiting to be written."
                                : L"A setting changed on the mouse while the others were being written.");
            return;
        }
        if (!batch->waiting) {
            finish_batch(a, NULL);
            return;
        }
        if (!choose_part(a)) {
            finish_batch(a, L"The remaining buttons would leave the mouse without a left click.");
            return;
        }
        if (settled(a, batch->sent)) { /* Already there, nothing to write. */
            kc_batch_result(batch, KC_WRITE_CONFIRMED);
            if (!batch->running) finish_batch(a, NULL);
            continue;
        }
        kc_gui_job_t j;
        const wchar_t *problem = !part_job(a, d, batch->sent, &j) ? L"The file does not hold a usable value for this setting."
                                 : !save_journal() ? L"The progress record could not be saved, so nothing more was written."
                                                   : NULL;
        if (!problem && kc_gui_enqueue_job(a, &j, L"Applying and verifying changes...")) return;
        kc_batch_result(batch, KC_WRITE_NOT_SENT);
        finish_batch(a, problem ? problem : L"The mouse was busy or needs a new review.");
        return;
    }
}
/* Start writing. Drafts must already hold the performance parts. */
static void start_batch(kc_gui_app_t *a, uint32_t parts) {
    const draft *d = active(a);
    if (!d || a->busy || refresh_required || !parts) return;
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    kc_batch_start(batch, parts, a->dev.paired_pid, b->profile_current, b->active_work_mode, file_time());
    memcpy(batch->revision, d->revision, sizeof(batch->revision));
    journal.shown = 0;
    journal.reason[0] = 0;
    halt = NULL;
    backup_pending = true;
    dispatch(a);
}

void kc_studio_next(kc_gui_app_t *a, const kc_gui_job_result_t *r) {
    log_operation(r);
    trial_result(a, r);
    while (notices) { /* The newest line ends up on top, so go backwards. */
        const wchar_t *text = notice[--notices].text;
        kc_gui_set_status(a, text);
        kc_gui_show_toast(a, KC_TOAST_WARN, text);
        kc_table_row *line = log_line();
        swprintf(line->cell[1], ARRAYSIZE(line->cell[1]), L"%ls", notice[notices].what);
        wcscpy(line->cell[2], L"File could not be read");
        line->flags = KC_ROW_WARN;
    }
    if (batch->sent) {
        kc_write_outcome outcome = r->status == KC_HID_OK && r->has_state ? KC_WRITE_CONFIRMED
                                   : r->attempted                          ? KC_WRITE_UNCERTAIN
                                                                           : KC_WRITE_NOT_SENT;
        if (outcome != KC_WRITE_NOT_SENT) backup_pending = false;
        kc_batch_result(batch, outcome);
        if (outcome == KC_WRITE_CONFIRMED && batch->running) {
            dispatch(a);
        } else {
            if (outcome == KC_WRITE_UNCERTAIN && r->has_state) recheck(a);
            finish_batch(a, outcome == KC_WRITE_CONFIRMED ? NULL : halt ? halt : r->message);
        }
    } else if (r->kind == KC_JOB_READ_ALL && r->status == KC_HID_OK && a->dev.online) {
        recheck(a);
        if (retry_after_read) {
            retry_after_read = false;
            PostMessageW(a->hwnd, WM_APP + 47, restoring ? RETRY_RESTORE : 10, 0);
        } else if (!journal.shown && kc_batch_left(batch)) {
            kc_gui_set_status(a, L"The last apply did not finish. Open Last apply to see what was written.");
        }
    }
    if (book_changed && !kc_studio_save(a))
        kc_gui_set_status(a, L"Draft file unavailable. Changes are in memory only.");
}

static HWND home(const kc_gui_app_t *a, int id) { return GetDlgItem(a->tab_pages[KC_HOME], id); }
static void refresh_spaces(kc_gui_app_t *a) {
    HWND picker = GetDlgItem(a->hwnd, KC_WORKSPACE);
    SetWindowTextW(picker, current()->name);
    InvalidateRect(picker, NULL, FALSE);
}
static void subpages(kc_gui_app_t *a, bool load) {
    int *values[] = {&a->subtab_perf,   &a->subtab_sensor, &a->subtab_macros, &a->subtab_aim,
                     &a->subtab_assist, &a->subtab_cross,  &a->subtab_tools};
    const int max_page[] = {1, IDC_SEG_T2_PAIR - IDC_SEG_T2_SENS, 1, 1, 1, 2, 2};
    for (int i = 0; i < 7; i++) {
        if (!load)
            ui.subtabs[i] = (int32_t)*values[i];
        else if (ui.subtabs[i] >= 0 && ui.subtabs[i] <= max_page[i])
            *values[i] = ui.subtabs[i];
    }
}
int kc_studio_start(kc_gui_app_t *a) {
    if (ui.startup == 1 && ui.last <= KC_HOME) {
        subpages(a, true);
        return (int)ui.last;
    }
    if (ui.startup == 2) {
        ui.current = ui.space[0].id;
        refresh_spaces(a);
    }
    return ui.startup >= 3 && ui.startup <= 10 ? (int)ui.startup - 3 : KC_HOME;
}
bool kc_studio_save(kc_gui_app_t *a) {
    if (!ready) return true;
    kc_studio_capture(a);
    if (blocked) return false;
    ui.last = (unsigned)a->active_tab;
    subpages(a, false);
    if (book_changed) {
        if (!kc_data_save(L"pending-v3.bin", &book, sizeof(book))) return false;
        book_changed = false;
    }
    return kc_data_save(L"workspace-v4.bin", &ui, sizeof(ui));
}
static void remember(kc_gui_app_t *a) {
    if (!kc_studio_save(a)) kc_gui_set_status(a, L"Local preferences or drafts could not be saved.");
}
void kc_studio_disconnect(kc_gui_app_t *a) {
    kc_studio_capture(a);
    if (batch->running) halt = L"The mouse was disconnected or another device was plugged in.";
    refresh_required = true;
    for (int i = 0; i < 5; i++)
        for (int j = 0; j < 3; j++)
            if (book.slot[i][j].dirty) uncertain[i][j] = true;
}
void kc_studio_destroy(void) {
    ready = false;
    kc_studio_render_close();
}

static wchar_t metrics[TILES][64], hints[TILES][96];
unsigned kc_studio_pending(void) {
    unsigned total = 0;
    for (int i = 0; i < 5; i++)
        for (int j = 0; j < 3; j++)
            for (unsigned bit = 1; bit <= 32; bit *= 2)
                if (book.slot[i][j].dirty & bit) ++total;
    return total;
}
static uint32_t polling(const kc_m7_polling_config_t *p, unsigned wm, bool separate) {
    if (wm > 2) return 0;
    unsigned idx = separate ? (wm == 1 ? p->wireless_active : p->wired_active) : p->active_stage[wm];
    if (idx >= KC_M7_MAX_POLL_STAGES) return 0;
    return kc_m7_polling_hz_for_code(separate ? (wm == 1 ? p->wireless_codes[idx] : p->wired_codes[idx])
                                              : p->stage_codes[idx]);
}
static unsigned dpi_value(const kc_m7_dpi_config_t *p, unsigned wm) {
    if (wm > 2 || p->active_stage[wm] >= KC_M7_MAX_DPI_STAGES) return 0;
    return p->values[p->active_stage[wm]];
}
uint32_t kc_studio_polling_hz(const kc_gui_app_t *a) {
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    return a->dev.online ? polling(&b->polling, b->active_work_mode, a->dev.features.report_rate_separate_support) : 0;
}
/* Native buttons keep the existing keyboard, automation and command paths. */
enum { DPI_TRIAL_VIEW = 4400, MAC_PREVIEW = IDC_MAC_PREVIEW, AIM_HISTORY, OPS_HISTORY, SENSOR_GUIDE, KEY_PICK = 4410 };
typedef struct {
    int first, count, action;
    const wchar_t *label;
} section_row;
static const section_row section_rows[] = {{IDC_SEG_T1_DPI, 2, DPI_TRIAL_VIEW, L"Preview DPI"},
                                           {IDC_SEG_T2_SENS, 4, 0, NULL},
                                           {KEY_PICK, 8, 0, NULL},
                                           {IDC_SEG_T4_STEPS, 2, MAC_PREVIEW, L"Preview timing"},
                                           {IDC_SEG_T5_CALIB, 2, AIM_HISTORY, L"Aim history"},
                                           {IDC_SEG_T6_RULES, 2, OPS_HISTORY, L"Activity"},
                                           {IDC_SEG_T7_CONN, 3, 0, NULL},
                                           {IDC_SEG_T8_DIAG, 3, SENSOR_GUIDE, L"Sensor advice"}};

static void add_section(kc_gui_app_t *a, int page, int id, const wchar_t *text) {
    HWND button = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0,
                                  0, 0, a->tab_pages[page], (HMENU)(INT_PTR)id, a->hinst, NULL);
    kc_theme_attach_button(button, a, KC_BTN_SEG);
}
static void create_sections(kc_gui_app_t *a) {
    const wchar_t *keys[] = {L"Left", L"Right", L"Middle",    L"Forward",
                             L"Back", L"Thumb", L"Scroll up", L"Scroll down"};
    for (int i = 0; i < 8; ++i) {
        if (section_rows[i].action) add_section(a, i, section_rows[i].action, section_rows[i].label);
        add_section(a, 2, KEY_PICK + i, keys[i]);
    }
    kc_sections_keys_sync(a);
}

void kc_sections_keys_sync(kc_gui_app_t *a) {
    for (int i = 0; i < 8; ++i) {
        HWND b = GetDlgItem(a->tab_pages[2], KEY_PICK + i);
        if (!b) continue;
        kc_theme_set_seg_active(b, a->selected_btn_slot == i);
        EnableWindow(b, i != 0 || !kc_gui_left_click_is_locked(a));
    }
}

int kc_sections_layout(kc_gui_app_t *a, int page, int width) {
    const section_row *row = &section_rows[page];
    int count = row->count + (row->action != 0);
    int m = kc_scale(a, 18), gap = kc_scale(a, page == 2 ? 6 : 12);
    int top = kc_scale(a, 12), height = kc_scale(a, 66);
    int span = width - 2 * m + gap;
    for (int i = 0; i < count; i++) {
        int id = i < row->count ? row->first + i : row->action;
        int x = i * span / count, right = (i + 1) * span / count - gap;
        MoveWindow(GetDlgItem(a->tab_pages[page], id), m + x, top, right - x, height, TRUE);
    }
    return top + height + kc_scale(a, 14);
}

static bool section_command(kc_gui_app_t *a, int id) {
    if (id >= KEY_PICK && id < KEY_PICK + 8) {
        if (id != KEY_PICK || !kc_gui_left_click_is_locked(a)) {
            a->selected_btn_slot = id - KEY_PICK;
            kc_gui_keys_sync(a);
        }
        return true;
    }
    switch (id) {
    case DPI_TRIAL_VIEW:
        kc_studio_report(a, 15);
        break;
    case MAC_PREVIEW:
        kc_gui_macro_action(a, 'P');
        break;
    case AIM_HISTORY:
        kc_studio_report(a, 16);
        break;
    case OPS_HISTORY:
        kc_studio_report(a, 17);
        break;
    case SENSOR_GUIDE:
        kc_studio_report(a, 18);
        break;
    default:
        return false;
    }
    return true;
}

int kc_section_caption(const kc_gui_app_t *a, int id, wchar_t detail[64]) {
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    unsigned mode = b->active_work_mode;
    bool online = a->dev.online && mode < 3;
    if (id >= KEY_PICK && id < KEY_PICK + 8) {
        if (id == KEY_PICK && kc_gui_left_click_is_locked(a))
            wcscpy(detail, L"Locked");
        else
            swprintf(detail, 64, L"Button %d", id - KEY_PICK + 1);
        return -1;
    }
    switch (id) {
    case IDC_SEG_T1_DPI:
        if (online) swprintf(detail, 64, L"%u DPI", dpi_value(&b->dpi, mode));
        return 0;
    case IDC_SEG_T1_POLL:
        if (online)
            swprintf(detail, 64, L"%u Hz",
                     (unsigned)polling(&b->polling, mode, a->dev.features.report_rate_separate_support));
        return 7;
    case DPI_TRIAL_VIEW:
        wcscpy(detail, L"Simulation");
        return 4;
    case IDC_SEG_T2_SENS:
        if (online) wcscpy(detail, b->sensor.fps20k ? L"20K FPS" : L"Standard");
        return 1;
    case IDC_SEG_T2_DEB:
        if (online) swprintf(detail, 64, L"%u ms", (unsigned)b->debounce_ms);
        return 2;
    case IDC_SEG_T2_PWR:
        if (online) swprintf(detail, 64, L"%u min", (unsigned)b->sleep_minutes);
        return 7;
    case IDC_SEG_T2_PAIR:
        wcscpy(detail, L"Receiver");
        return 6;
    case IDC_SEG_T4_STEPS:
    case IDC_SEG_T4_PLAY:
    case MAC_PREVIEW:
        kc_gui_macros_caption(a, id, detail);
        return id == IDC_SEG_T4_STEPS ? 3 : id == IDC_SEG_T4_PLAY ? 2 : 7;
    case IDC_SEG_T5_CALIB:
        wcscpy(detail, L"360° radar");
        return 4;
    case IDC_SEG_T5_DRV:
        wcscpy(detail, L"Raw Accel");
        return 0;
    case AIM_HISTORY:
        wcscpy(detail, L"Past runs");
        return 7;
    case IDC_SEG_T6_RULES:
        swprintf(detail, 64, L"%u rule%ls", (unsigned)a->library.assist.rule_count, a->library.assist.rule_count == 1 ? L"" : L"s");
        return 5;
    case IDC_SEG_T6_QL:
        swprintf(detail, 64, L"%u shortcut%ls", (unsigned)a->library.quick_launch_count, a->library.quick_launch_count == 1 ? L"" : L"s");
        return 3;
    case OPS_HISTORY:
        wcscpy(detail, L"Operation log");
        return 7;
    case IDC_SEG_T7_CONN:
        wcscpy(detail, L"Local network");
        return 6;
    case IDC_SEG_T7_XFER:
        wcscpy(detail, L"Transfers");
        return 3;
    case IDC_SEG_T7_TRUST:
        wcscpy(detail, L"Access");
        return 5;
    case IDC_SEG_T8_DIAG:
        if (online) swprintf(detail, 64, L"%u%% battery", (unsigned)b->battery_pct);
        return 7;
    case IDC_SEG_T8_TYPE:
        wcscpy(detail, L"Speed test");
        return 3;
    case IDC_SEG_T8_SND:
        wcscpy(detail, L"Key sounds");
        return 1;
    case SENSOR_GUIDE:
        wcscpy(detail, L"Setup guide");
        return 0;
    case IDC_TLS_DOC_HZ:
        wcscpy(detail, L"Test clicks and polling");
        return 7;
    case IDC_TLS_DOC_BATT:
        wcscpy(detail, L"Explore charge history");
        return 1;
    case IDC_TLS_DOC_DYNDPI:
        wcscpy(detail, L"Adjust the DPI curve");
        return 0;
    case IDC_TLS_DOC_PRESETS:
        wcscpy(detail, L"Choose a game preset");
        return 4;
    default:
        return -1;
    }
}

/* Read-only comparisons use the same units and device snapshot as Overview. */
static void dpi_comparison(const kc_gui_app_t *a, HDC dc) {
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    unsigned stage = a->selected_dpi_stage;
    if (!a->dev.online || stage >= KC_M7_MAX_DPI_STAGES) return;
    unsigned live = dpi_value(&b->dpi, b->active_work_mode);
    unsigned selected = a->dpi_draft.values[stage];
    if (!live || !selected) return;
    RECT r = a->page_cards[0][1].rc;
    int p = kc_scale(a, 24);
    int bottom = r.bottom - kc_scale(a, 66);
    int top = r.top + kc_scale(a, a->dev.features.dpi_separate_support ? 315 : 248);
    if (bottom - top < kc_scale(a, 78)) return;
    int y = (top + bottom) / 2 - kc_scale(a, 39);
    int saved = SaveDC(dc);
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, a->font_bold);
    SetTextColor(dc, a->theme.text_secondary);
    RECT header = {r.left + p, y, r.right - p, y + kc_scale(a, 22)};
    UINT flags = DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
    DrawTextW(dc, L"Horizontal sensitivity", -1, &header, flags);
    wchar_t text[64];
    swprintf(text, 64, L"%.2f×", (double)selected / live);
    SetTextColor(dc, a->theme.text_primary);
    DrawTextW(dc, text, -1, &header, flags | DT_RIGHT);
    SelectObject(dc, a->font_small);
    int start = header.left + kc_scale(a, 88), end = header.right - kc_scale(a, 88);
    unsigned peak = live > selected ? live : selected;
    for (int i = 0; i < 2; i++) {
        unsigned value = i ? selected : live;
        OffsetRect(&header, 0, kc_scale(a, 26));
        DrawTextW(dc, i ? L"Selected" : L"On mouse", -1, &header, flags);
        swprintf(text, 64, L"%u DPI", value);
        DrawTextW(dc, text, -1, &header, flags | DT_RIGHT);
        if (end > start) {
            RECT bar = {start, header.top + kc_scale(a, 8), end, header.top + kc_scale(a, 14)};
            FillRect(dc, &bar, a->theme.br_input);
            bar.right = start + MulDiv(end - start, (int)value, (int)peak);
            SetDCBrushColor(dc, i ? a->theme.accent : a->theme.text_muted);
            FillRect(dc, &bar, (HBRUSH)GetStockObject(DC_BRUSH));
        }
    }
    RestoreDC(dc, saved);
}

void kc_studio_page_details(const kc_gui_app_t *a, HDC dc, int page, RECT bounds) {
    if (page == 0 && !a->subtab_perf) {
        dpi_comparison(a, dc);
        return;
    }
    if (a->page_card_count[page] == 0) return;
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    const wchar_t *labels[3], *notes[3];
    wchar_t values[3][64] = {{0}};
    int count = 2;
    if (page == 1 && a->subtab_sensor == 1) {
        labels[0] = L"On mouse";
        labels[1] = L"Global setting";
        notes[0] = L"Current debounce";
        notes[1] = L"Review low values for double-clicks";
        if (a->dev.online) {
            swprintf(values[0], 64, L"%u ms", (unsigned)b->debounce_ms);
            swprintf(values[1], 64, L"%u ms", (unsigned)a->debounce_draft);
        }
    } else if (page == 1 && a->subtab_sensor == 2) {
        labels[0] = L"Battery";
        labels[1] = L"On mouse";
        notes[0] = b->charging ? L"Charging" : L"Last device reading";
        notes[1] = L"Sleep after inactivity";
        if (a->dev.online) {
            swprintf(values[0], 64, L"%u%%", (unsigned)b->battery_pct);
            swprintf(values[1], 64, L"%u min", (unsigned)b->sleep_minutes);
        }
    } else if (page == 1 && a->subtab_sensor == 3) {
        labels[0] = L"Before resetting";
        labels[1] = L"Recovery";
        wcscpy(values[0], L"Export each profile");
        wcscpy(values[1], L"Review imports");
        notes[0] = L"Use Export for each slot you want to keep";
        notes[1] = L"Check the destination before applying";
    } else if (page == 4 && a->subtab_aim == 1) {
        labels[0] = L"Calibration";
        labels[1] = L"Mouse input";
        wcscpy(values[0], L"No run yet");
        if (a->aim.analysis.valid) swprintf(values[0], 64, L"%.1f%%", a->aim.analysis.first_shot_acc_pct);
        if (a->dev.online) swprintf(values[1], 64, L"%u DPI", dpi_value(&b->dpi, b->active_work_mode));
        notes[0] = L"First-shot accuracy";
        notes[1] = L"Active stage before driver adjustments";
    } else if (page == 6 && a->subtab_cross == 1) {
        count = 3;
        labels[0] = L"Files sent";
        labels[1] = L"Files received";
        labels[2] = L"Clipboard";
        notes[0] = L"Outgoing transfers";
        notes[1] = L"Incoming transfers";
        notes[2] = L"Sync events";
        for (int i = 0; i < 3; i++)
            swprintf(values[i], 64, L"%llu", (unsigned long long)a->transfer_counts[i]);
    } else if (page == 7 && a->subtab_tools == 2) {
        labels[0] = L"Preview";
        labels[1] = L"Custom audio";
        wcscpy(values[0], L"Test sound");
        wcscpy(values[1], L"WAV file");
        notes[0] = L"Listen before enabling keypress feedback";
        notes[1] = L"Use Load Custom WAV to choose a sample";
    } else
        return;
    int gap = kc_scale(a, 14), pad = kc_scale(a, 18);
    int y = a->page_cards[page][a->page_card_count[page] - 1].rc.bottom + gap;
    int h = bounds.bottom - y - gap;
    if (h < kc_scale(a, 102)) return;
    if (h > kc_scale(a, 156)) h = kc_scale(a, 156);
    int span = bounds.right - 2 * pad + gap;
    COLORREF palette[] = {a->theme.bg_canvas,
                          (a->theme.high_contrast || a->theme.dark) ? a->theme.accent : kc_theme_blend(a->theme.accent, 0, 72),
                          a->theme.text_primary, a->theme.text_secondary, a->theme.bg_card};
    for (int i = 0; i < count; i++) {
        RECT r = {pad + i * span / count, y, pad + (i + 1) * span / count - gap, y + h};
        if (!values[i][0]) wcscpy(values[i], L"Offline");
        if (!kc_studio_card(kc_scale(a, 96), palette, dc, r, labels[i], values[i], notes[i],
                            a->theme.bg_card)) {
            int saved = SaveDC(dc);
            FillRect(dc, &r, a->theme.br_card);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, a->theme.text_primary);
            SelectObject(dc, a->font_ui);
            InflateRect(&r, -pad, -pad);
            wchar_t text[256];
            swprintf(text, 256, L"%ls\n%ls\n%ls", labels[i], values[i], notes[i]);
            DrawTextW(dc, text, -1, &r, DT_NOPREFIX | DT_WORDBREAK);
            RestoreDC(dc, saved);
        }
    }
}

void kc_studio_sync(kc_gui_app_t *a) {
    if (!ready) return;
    kc_studio_capture(a);
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    unsigned wm = b->active_work_mode;
    const wchar_t *labels[] = {L"Offline", L"Offline",     L"8 buttons",   L"Library", L"Calibration",
                               L"Rules",   L"Connections", L"Diagnostics", L"Offline"};
    const wchar_t *details[] = {L"DPI and polling", L"Sensor and power",    L"Edit assignments",
                                L"Record or edit",  L"Measure and compare", L"Application profiles",
                                L"Manage sharing",  L"Tests and feedback",  L"View history"};
    for (int i = 0; i < TILES; i++) {
        wcscpy(metrics[i], labels[i]);
        wcscpy(hints[i], details[i]);
    }
    if (a->library.count)
        swprintf(metrics[3], 64, L"%u macro%ls", (unsigned)a->library.count, a->library.count == 1 ? L"" : L"s");
    else
        wcscpy(metrics[3], L"New sequence");
    if (a->library.assist.rule_count)
        swprintf(metrics[5], 64, L"%u rule%ls", (unsigned)a->library.assist.rule_count, a->library.assist.rule_count == 1 ? L"" : L"s");
    else
        wcscpy(metrics[5], L"App profiles");
    wcscpy(hints[5], a->library.assist.enabled ? L"Auto-Switch enabled" : L"Auto-Switch disabled");
    if (a->cross) {
        kc_cross_ui_snapshot_t st = {0};
        kc_cross_engine_get_snapshot(a->cross, &st);
        if (st.state >= KC_CROSS_CONNECTED) {
            wcscpy(metrics[6], st.active_remote ? L"Remote active" : L"Connected");
            kc_gui_utf8_to_wide(st.connected_peer_name, hints[6], 96);
        } else if (st.running)
            swprintf(metrics[6], 64, L"%u peer%ls", (unsigned)st.peer_count, st.peer_count == 1 ? L"" : L"s");
    }
    if (a->dev.online) {
        swprintf(metrics[0], 64, L"%u DPI", dpi_value(&b->dpi, wm));
        swprintf(hints[0], 96, L"%u Hz  /  Profile %u",
                 (unsigned)polling(&b->polling, wm, a->dev.features.report_rate_separate_support),
                 b->profile_current + 1u);
        if (a->read_tick && GetTickCount64() - a->read_tick > 90000)
            swprintf(hints[0], 96, L"Last read %02u:%02u  ·  stale", a->last_read.wHour, a->last_read.wMinute);
        wcscpy(metrics[1], b->sensor.fps20k ? L"20K FPS" : L"Standard");
        wcscpy(hints[1], b->sensor.motion_sync ? L"Motion Sync on" : L"Motion Sync off");
        swprintf(metrics[8], 64, L"%u%%", (unsigned)b->battery_pct);
        wcscpy(hints[8], b->charging ? L"Charging" : L"Usage history");
    }
    if (current()->shortcut && current()->shortcut <= 10)
        wcscpy(metrics[7], current()->shortcut == 10 ? L"Polling rate" : names[current()->shortcut - 1]);
    if (a->aim.analysis.valid)
        swprintf(metrics[4], 64, L"%.1f%% accuracy", a->aim.analysis.first_shot_acc_pct);
    if (a->active_tab == KC_HOME && a->dev.online && !b->charging) {
        kc_batt_sample_t samples[256];
        size_t n = kc_batt_history_load_win(samples, ARRAYSIZE(samples));
        kc_batt_endurance_t est = {0};
        uint64_t next = (uint64_t)time(NULL);
        size_t start = n;
        while (start) {
            const kc_batt_sample_t *sample = &samples[start - 1];
            if (sample->charging || sample->link != (uint8_t)a->dev.link ||
                sample->unix_sec > next || next - sample->unix_sec > 5400 ||
                (start < n && sample->pct < samples[start].pct)) break;
            next = sample->unix_sec;
            --start;
        }
        wcscpy(hints[8], start == n ? L"No recent history" : L"Learning discharge rate");
        if (n - start >= 2) kc_batt_history_analyze(samples + start, n - start, b->battery_pct, &est);
        if (est.has_overall_rate && est.overall_rem_hours > 0)
            swprintf(hints[8], 96, L"~%.1f h from shared history", est.overall_rem_hours);
    }
    wchar_t text[192];
    for (int i = 0; i < TILES; i++) {
        swprintf(text, 192, L"%ls, %ls, %ls", names[i], metrics[i], hints[i]);
        SetWindowTextW(home(a, KC_TILE + i), text);
        InvalidateRect(home(a, KC_TILE + i), NULL, FALSE);
    }
    swprintf(text, 192, L"Review changes (%u)", kc_studio_pending());
    SetWindowTextW(home(a, KC_REVIEW), text);
}

bool kc_studio_draw(kc_gui_app_t *a, const DRAWITEMSTRUCT *d) {
    if (!ready || d->CtlID < KC_TILE || d->CtlID >= KC_TILE + TILES) return false;
    unsigned n = d->CtlID - KC_TILE;
    DRAWITEMSTRUCT local = *d;
    RECT r = d->rcItem;
    HDC output = d->hDC;
    HDC buffer = CreateCompatibleDC(output);
    HBITMAP bitmap = buffer ? CreateCompatibleBitmap(output, r.right, r.bottom) : NULL;
    HGDIOBJ saved = NULL;
    if (bitmap) {
        saved = SelectObject(buffer, bitmap);
        local.hDC = buffer;
        d = &local;
    }
    COLORREF fill = (d->itemState & ODS_SELECTED) ? a->theme.accent_soft
                    : hover == (int)n             ? a->theme.bg_card_alt
                                                  : a->theme.bg_card;
    const COLORREF palette[] = {a->theme.bg_canvas, a->theme.accent, a->theme.text_primary,
                                a->theme.text_secondary, a->theme.high_contrast ? a->theme.border_card : fill};
    if (!kc_studio_card(kc_scale(a, 96), palette, d->hDC, r, names[n], metrics[n], hints[n], fill)) {
        FillRect(d->hDC, &r, a->theme.br_card);
        SetTextColor(d->hDC, a->theme.text_primary);
        SetBkMode(d->hDC, TRANSPARENT);
        wchar_t buf[192];
        GetWindowTextW(d->hwndItem, buf, 192);
        InflateRect(&r, -12, -12);
        DrawTextW(d->hDC, buf, -1, &r, DT_WORDBREAK | DT_NOPREFIX);
    }
    int icon = kc_scale(a, 21), pad = kc_scale(a, 18);
    if (n == 2 && a->device_img_px && a->device_img_h > 0 && r.right > kc_scale(a, 235)) {
        int h = r.bottom - 2 * pad, w = MulDiv(h, a->device_img_w, a->device_img_h);
        kc_aa2x_t photo;
        if (w > 0 && w < r.right / 3 && kc_theme_aa2x_begin(&photo, d->hDC, w, h, fill)) {
            GdiFlush();
            kc_theme_blit_rgba(photo.px, 2 * w, 2 * h, a->device_img_px, a->device_img_w, a->device_img_h, 0,
                               0, 2 * w, 2 * h);
            kc_theme_aa2x_end(&photo, d->hDC, r.right - pad - w, pad);
        }
    } else if (n < 8)
        kc_draw_nav_icon(a, d->hDC, r.right - pad - icon, r.bottom / 5 - icon / 2, icon, (int)n, fill,
                         a->theme.text_secondary);
    if (n == 8 && a->dev.online) {
        RECT bar = {r.right - pad - kc_scale(a, 64), r.bottom / 5 - 3, r.right - pad, r.bottom / 5 + 3};
        HBRUSH track = CreateSolidBrush(a->theme.border_ctrl);
        FillRect(d->hDC, &bar, track);
        DeleteObject(track);
        bar.right =
            bar.left + MulDiv(bar.right - bar.left,
                              a->dev.snap.base.battery_pct > 100 ? 100 : a->dev.snap.base.battery_pct, 100);
        HBRUSH meter =
            CreateSolidBrush(a->dev.snap.base.battery_pct < 20 ? a->theme.warning : a->theme.success);
        FillRect(d->hDC, &bar, meter);
        DeleteObject(meter);
    }
    if (n == 0 && a->dev.online && r.right > kc_scale(a, 235)) {
        const kc_m7_base_config_t *b = &a->dev.snap.base;
        unsigned wm = b->active_work_mode < 3 ? b->active_work_mode : 0;
        unsigned count = b->dpi.stage_count, max_dpi = 1;
        if (count > KC_M7_MAX_DPI_STAGES) count = KC_M7_MAX_DPI_STAGES;
        for (unsigned i = 0; i < count; i++)
            if (b->dpi.values[i] > max_dpi) max_dpi = b->dpi.values[i];
        int step = kc_scale(a, 11), y = r.bottom * 62 / 100;
        for (unsigned i = 0; i < count; i++) {
            int x = r.right - pad - (int)(count - i) * step;
            RECT col = {x, y - kc_scale(a, 6) - MulDiv(r.bottom / 5, b->dpi.values[i], (int)max_dpi),
                        x + step * 2 / 3, y};
            HBRUSH band =
                CreateSolidBrush(b->dpi.active_stage[wm] == i ? a->theme.accent : a->theme.border_ctrl);
            FillRect(d->hDC, &col, band);
            DeleteObject(band);
        }
    }
    if (d->itemState & ODS_FOCUS) {
        InflateRect(&r, -5, -5);
        DrawFocusRect(d->hDC, &r);
    }
    if (bitmap) {
        BitBlt(output, 0, 0, d->rcItem.right, d->rcItem.bottom, buffer, 0, 0, SRCCOPY);
        SelectObject(buffer, saved);
        DeleteObject(bitmap);
    }
    if (buffer) DeleteDC(buffer);
    return true;
}

/* The page is a plain window with a standard scroll bar, so wheels, touchpads and screen readers all know it. */
static int scroll_y;
static void place_home(kc_gui_app_t *a, int w, kc_grid g, int count) {
    int p = kc_scale(a, 16), gap = kc_scale(a, 12), top = kc_scale(a, 34), y0 = p - scroll_y;
    int field = (w - 3 * gap) / 4, least = kc_scale(a, 146);
    if (field < least) field = least; /* Keep the button labels whole; the search box gives way. */
    int find = w - 2 * (field + gap);
    HWND search = home(a, KC_SEARCH);
    int border = GetSystemMetricsForDpi(SM_CYEDGE, a->dpi);
    SendMessageW(search, CB_SETITEMHEIGHT, (WPARAM)-1, top - 2 * border - 2);
    SetWindowPos(search, HWND_TOP, p, y0, find, top * 10, SWP_NOACTIVATE);
    RECT box;
    GetWindowRect(search, &box);
    int delta = top - (box.bottom - box.top);
    if (delta) {
        int edit_h = (int)SendMessageW(search, CB_GETITEMHEIGHT, (WPARAM)-1, 0);
        if (edit_h + delta > 0)
            SendMessageW(search, CB_SETITEMHEIGHT, (WPARAM)-1, edit_h + delta);
    }
    /* Keep the window order equal to what is on screen, so Tab and screen readers follow it. */
    SetWindowPos(home(a, KC_CONFIG), search, p + find + gap, y0, field, top, SWP_NOACTIVATE);
    SetWindowPos(home(a, KC_REVIEW), home(a, KC_CONFIG), p + find + field + 2 * gap, y0, field, top, SWP_NOACTIVATE);
    int y = y0 + top + gap, slot = 0;
    unsigned char order[TILES];
    unsigned hidden;
    kc_space_read(current(), order, &hidden);
    HWND after = home(a, KC_REVIEW);
    for (int j = 0; j < TILES; j++) {
        int i = order[j];
        HWND tile = home(a, KC_TILE + i);
        if (hidden & (1u << i)) {
            ShowWindow(tile, SW_HIDE);
            continue;
        }
        int row = slot / g.columns, col = slot % g.columns;
        int n = (row == g.rows - 1) ? count - row * g.columns : g.columns;
        int dx = (w + gap) / n;
        SetWindowPos(tile, after, p + col * dx, y + row * (g.height + gap), dx - gap, g.height, SWP_NOACTIVATE);
        ShowWindow(tile, SW_SHOWNA);
        after = tile;
        ++slot;
    }
}
void kc_studio_layout(kc_gui_app_t *a, const RECT *rc) {
    if (!ready) return;
    HWND page = a->tab_pages[KC_HOME];
    int p = kc_scale(a, 16), gap = kc_scale(a, 12), above = 2 * p + kc_scale(a, 34) + gap;
    int full = rc->right, height = rc->bottom;
    if (full < 100 || height < 100) return;
    unsigned char order[TILES];
    unsigned hidden;
    kc_space_read(current(), order, &hidden);
    int count = 0;
    for (int i = 0; i < TILES; i++)
        if (!(hidden & (1u << i))) ++count;
    unsigned size = current()->size > 2 ? 0 : current()->size;
    int bar = GetSystemMetricsForDpi(SM_CXVSCROLL, a->dpi), w = full - 2 * p;
    int least = kc_scale(a, size == 1 ? 150 : 118), narrow = kc_scale(a, 205);
    kc_grid g = kc_grid_fit(count, size, w, height - above, gap, narrow, least);
    bool scrolls = g.content > height - above;
    if (scrolls) {
        w -= bar;
        g = kc_grid_fit(count, size, w, height - above, gap, narrow, least);
    }
    int content = above + g.content;
    SCROLLINFO si = {0};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMax = scrolls ? content - 1 : 0;
    si.nPage = scrolls ? (UINT)height : 1;
    if (scroll_y > content - height) scroll_y = content - height;
    if (!scrolls || scroll_y < 0) scroll_y = 0;
    si.nPos = scroll_y;
    SetScrollInfo(page, SB_VERT, &si, TRUE);
    ShowScrollBar(page, SB_VERT, scrolls);
    place_home(a, w, g, count);
}
static void scroll_to(kc_gui_app_t *a, int y) {
    HWND page = a->tab_pages[KC_HOME];
    SCROLLINFO si = {0};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE;
    if (!GetScrollInfo(page, SB_VERT, &si)) return;
    int most = si.nMax + 1 - (int)si.nPage;
    if (y > most) y = most;
    if (y < 0) y = 0;
    int delta = scroll_y - y;
    if (!delta) return;
    scroll_y = y;
    si.fMask = SIF_POS;
    si.nPos = y;
    SetScrollInfo(page, SB_VERT, &si, TRUE);
    ScrollWindowEx(page, 0, delta, NULL, NULL, NULL, NULL, SW_SCROLLCHILDREN | SW_INVALIDATE | SW_ERASE);
    UpdateWindow(page);
}
bool kc_studio_scroll(kc_gui_app_t *a, UINT msg, WPARAM wp) {
    if (!ready || !(GetWindowLongPtrW(a->tab_pages[KC_HOME], GWL_STYLE) & WS_VSCROLL)) return false;
    RECT r;
    GetClientRect(a->tab_pages[KC_HOME], &r);
    int line = kc_scale(a, 44), whole = r.bottom - line, to = scroll_y;
    if (msg == WM_MOUSEWHEEL) {
        static int rest;
        UINT lines = 3;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        int step = lines == WHEEL_PAGESCROLL ? whole : (int)lines * line;
        rest += GET_WHEEL_DELTA_WPARAM(wp) * step;
        to -= rest / WHEEL_DELTA;
        rest %= WHEEL_DELTA;
    } else {
        SCROLLINFO si = {0};
        si.cbSize = sizeof(si);
        si.fMask = SIF_TRACKPOS;
        switch (LOWORD(wp)) {
        case SB_LINEUP: to -= line; break;
        case SB_LINEDOWN: to += line; break;
        case SB_PAGEUP: to -= whole; break;
        case SB_PAGEDOWN: to += whole; break;
        case SB_TOP: to = 0; break;
        case SB_BOTTOM: to = 1 << 20; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION:
            if (!GetScrollInfo(a->tab_pages[KC_HOME], SB_VERT, &si)) return false;
            to = si.nTrackPos;
            break;
        default: return true;
        }
    }
    scroll_to(a, to);
    return true;
}
/* Bring a control the keyboard moved to into view. */
static void reveal(kc_gui_app_t *a, HWND h) {
    HWND page = a->tab_pages[KC_HOME];
    if (!(GetWindowLongPtrW(page, GWL_STYLE) & WS_VSCROLL)) return;
    RECT r, view;
    GetWindowRect(h, &r);
    MapWindowPoints(NULL, page, (POINT *)&r, 2);
    GetClientRect(page, &view);
    int edge = kc_scale(a, 16);
    if (r.top < edge) scroll_to(a, scroll_y + r.top - edge);
    else if (r.bottom > view.bottom - edge) scroll_to(a, scroll_y + r.bottom - view.bottom + edge);
}
static LRESULT CALLBACK follow_focus(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    if (msg == WM_SETFOCUS) reveal((kc_gui_app_t *)data, h);
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, follow_focus, id);
    return DefSubclassProc(h, msg, wp, lp);
}
static const wchar_t *const commands[] = {L"DPI and sensitivity",
                                          L"Sensor and power",
                                          L"Button mapping",
                                          L"Macros",
                                          L"Aim Lab",
                                          L"Auto-Switch",
                                          L"Cross-Screen",
                                          L"Tools",
                                          L"Battery history",
                                          L"Polling rate",
                                          L"Review changes",
                                          L"Workspace settings",
                                          L"Refresh device",
                                          L"Export profile",
                                          L"Import profile",
                                          L"Preview DPI",
                                          L"Aim history",
                                          L"Operation history",
                                          L"Sensor advice",
                                          L"Macro preview",
                                          L"Duplicate profile settings",
                                          L"Restore profile backup",
                                          L"Clear operation history",
                                          L"Last apply"};
typedef struct {
    const wchar_t *title;
    int page, segment, focus;
} route;
static const route routes[] = {{L"DPI stages and XY sensitivity", 0, IDC_SEG_T1_DPI, IDC_DPI_EDIT},
                               {L"Dynamic DPI curve", 0, IDC_SEG_T1_DPI, IDC_DPI_DYNCURVE},
                               {L"Polling rate tester", 0, IDC_SEG_T1_POLL, IDC_POLL_TEST},
                               {L"LOD / lift-off distance", 1, IDC_SEG_T2_SENS, IDC_LOD_10},
                               {L"Motion Sync", 1, IDC_SEG_T2_SENS, IDC_CHK_MOTION},
                               {L"Angle calibration", 1, IDC_SEG_T2_SENS, IDC_ANGLE_EDIT},
                               {L"Click debounce", 1, IDC_SEG_T2_DEB, IDC_DEB_EDIT},
                               {L"Wireless sleep timer", 1, IDC_SEG_T2_PWR, IDC_SLEEP_EDIT},
                               {L"Pairing keys", 1, IDC_SEG_T2_PAIR, IDC_PAIR_CHK_0},
                               {L"Macro timing", 3, IDC_SEG_T4_PLAY, IDC_MAC_DMODE_CB},
                               {L"RawAccel", 4, IDC_SEG_T5_DRV, IDC_SEG_T5_DRV},
                               {L"Application rules", 5, IDC_SEG_T6_RULES, IDC_AST_LIST},
                               {L"Quick Launch", 5, IDC_SEG_T6_QL, IDC_AST_QL_LIST},
                               {L"Monitor layout and edge", 6, IDC_SEG_T7_CONN, IDC_XSCR_DIAGRAM},
                               {L"Clipboard and file transfers", 6, IDC_SEG_T7_XFER, IDC_XSCR_CLIP_CHK},
                               {L"Trusted peers", 6, IDC_SEG_T7_TRUST, IDC_SEG_T7_TRUST},
                               {L"Device diagnostics and firmware", 7, IDC_SEG_T8_DIAG, IDC_SEG_T8_DIAG},
                               {L"Live Hz tester", 7, IDC_SEG_T8_DIAG, IDC_TLS_DOC_HZ},
                               {L"Game presets", 7, IDC_SEG_T8_DIAG, IDC_TLS_DOC_PRESETS},
                               {L"Typing speed", 7, IDC_SEG_T8_TYPE, IDC_TLS_TYP_INPUT},
                               {L"Switch sounds", 7, IDC_SEG_T8_SND, IDC_TLS_SND_ENABLE}};
static bool filtering;
static void filter_commands(HWND box, const wchar_t *query) {
    filtering = true;
    SendMessageW(box, WM_SETREDRAW, FALSE, 0);
    SendMessageW(box, CB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < ARRAYSIZE(commands) + ARRAYSIZE(routes); i++) {
        const wchar_t *name = i < ARRAYSIZE(commands) ? commands[i] : routes[i - ARRAYSIZE(commands)].title;
        if (query[0] && FindStringOrdinal(FIND_FROMSTART, name, -1, query, -1, TRUE) < 0) continue;
        LRESULT row = SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)name);
        if (row >= 0) SendMessageW(box, CB_SETITEMDATA, (WPARAM)row, (LPARAM)i);
    }
    SendMessageW(box, WM_SETREDRAW, TRUE, 0);
    SetWindowTextW(box, query);
    SendMessageW(box, CB_SETEDITSEL, 0, MAKELPARAM((WORD)wcslen(query), (WORD)wcslen(query)));
    InvalidateRect(box, NULL, TRUE);
    filtering = false;
}
static void go_to_setting(kc_gui_app_t *a, unsigned idx) {
    if (idx >= ARRAYSIZE(routes)) return;
    const route *r = &routes[idx];
    kc_gui_switch_tab(a, r->page);
    SendMessageW(a->hwnd, WM_COMMAND, (WPARAM)r->segment, 0);
    HWND control = GetDlgItem(a->tab_pages[r->page], r->focus);
    if (IsWindowVisible(control) && IsWindowEnabled(control))
        SetFocus(control);
    else
        kc_gui_set_status(a, L"This setting is unavailable with the current device or connection.");
}
void kc_studio_sidebar_mode(kc_gui_app_t *a, bool save) {
    unsigned state[2] = {1, a->sidebar_compact ? 1u : 0u};
    bool ok = save ? kc_data_save(L"sidebar-v1.bin", state, sizeof(state))
                   : kc_data_load(L"sidebar-v1.bin", state, sizeof(state)) == KC_DATA_OK;
    if (!ok && save) kc_gui_set_status(a, L"Could not save sidebar preference.");
    if (!save) a->sidebar_compact = ok && state[1] == 1;
    SetWindowTextW(GetDlgItem(a->hwnd, KC_SIDEBAR_FOLD),
                   a->sidebar_compact ? L"Expand sidebar" : L"Collapse sidebar");
}
/* Native dark-mode cue text is almost invisible on the search surface.
 * Keep normal edit painting, selection, IME and caret behavior during input. */
static LRESULT CALLBACK search_hint(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, search_hint, id);
    if (msg == WM_SETFOCUS) reveal((kc_gui_app_t *)data, h);
    if ((msg == WM_PAINT || msg == WM_PRINTCLIENT) && GetFocus() != h && !GetWindowTextLengthW(h)) {
        kc_gui_app_t *a = (kc_gui_app_t *)data;
        PAINTSTRUCT ps;
        HDC dc = wp ? (HDC)wp : BeginPaint(h, &ps);
        int saved = SaveDC(dc);
        RECT r;
        GetClientRect(h, &r);
        FillRect(dc, &r, a->theme.br_input);
        InflateRect(&r, -kc_scale(a, 8), 0);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, a->theme.text_muted);
        SelectObject(dc, a->font_small);
        DrawTextW(dc, L"Ctrl+K", -1, &r, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        r.right -= kc_scale(a, 60);
        SelectObject(dc, a->font_ui);
        SetTextColor(dc, a->theme.text_secondary);
        DrawTextW(dc, L"Search pages and settings", -1, &r, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        RestoreDC(dc, saved);
        if (!wp) EndPaint(h, &ps);
        return 0;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

/* Pending drafts as pending-v2.bin stored them. */
typedef struct {
    unsigned version;
    struct {
        unsigned dirty, conflicts;
        uint16_t pid;
        settings original, edit;
        FILETIME modified;
    } slot[KC_M7_MAX_PROFILES][3];
} book_v2;

/* Read the local files. Older files are converted and left in place, so an older version still opens them.
 * A file that cannot be read is kept under another name before a new one is written. */
static void load_files(void) {
    kc_spaces_default(&ui);
    blocked = false;
    kc_data_state found = kc_data_load(L"workspace-v4.bin", &ui, sizeof(ui));
    if (found == KC_DATA_MISSING) {
        static kc_spaces_v3 old;
        memset(&old, 0, sizeof(old));
        old.version = 3;
        if (kc_data_load(L"workspace-v3.bin", &old, sizeof(old)) == KC_DATA_OK) (void)kc_spaces_upgrade(&ui, &old);
    }
    if (found == KC_DATA_BUSY) {
        blocked = true;
        busy_notice(L"Saved workspaces");
    } else if (found == KC_DATA_BAD || !kc_spaces_repair(&ui)) {
        blocked |= !kc_data_set_aside(L"workspace-v4.bin", L"Saved workspaces");
        kc_spaces_default(&ui);
    }
    if (ui.theme > 2) ui.theme = 0;
    if (ui.accent > 3) ui.accent = 0;

    book.version = 3;
    found = kc_data_load(L"pending-v3.bin", &book, sizeof(book));
    if (found == KC_DATA_MISSING) {
        book_v2 *old = calloc(1, sizeof(*old));
        if (old) {
            old->version = 2;
            if (kc_data_load(L"pending-v2.bin", old, sizeof(*old)) == KC_DATA_OK) {
                for (int i = 0; i < (int)KC_M7_MAX_PROFILES; i++)
                    for (int j = 0; j < 3; j++) {
                        draft *d = &book.slot[i][j];
                        d->dirty = old->slot[i][j].dirty;
                        d->conflicts = old->slot[i][j].conflicts;
                        d->pid = old->slot[i][j].pid;
                        d->original = old->slot[i][j].original;
                        d->edit = old->slot[i][j].edit;
                        uint64_t when = ((uint64_t)old->slot[i][j].modified.dwHighDateTime << 32) |
                                        old->slot[i][j].modified.dwLowDateTime;
                        for (unsigned k = 0; k < KC_SECTIONS; k++)
                            if (d->dirty & (1u << k)) {
                                d->revision[k] = ++book.clock;
                                d->changed[k] = when;
                            }
                        book_changed |= d->dirty != 0;
                    }
            }
            free(old);
        }
    }
    bool damaged = found == KC_DATA_BAD || found == KC_DATA_BUSY;
    for (int i = 0; i < (int)KC_M7_MAX_PROFILES; i++)
        for (int j = 0; j < 3; j++) damaged |= !kc_draft_valid(&book.slot[i][j]);
    if (damaged) {
        if (found == KC_DATA_BUSY) {
            blocked = true;
            busy_notice(L"Pending drafts");
        } else if (found != KC_DATA_MISSING) {
            blocked |= !kc_data_set_aside(L"pending-v3.bin", L"Pending drafts");
        }
        memset(&book, 0, sizeof(book));
        book.version = 3;
        book_changed = false;
    }
    for (int i = 0; i < (int)KC_M7_MAX_PROFILES; i++)
        for (int j = 0; j < 3; j++) uncertain[i][j] = book.slot[i][j].dirty != 0;

    journal.version = 1;
    found = kc_data_load(L"apply-v1.bin", &journal, sizeof(journal));
    if (found == KC_DATA_BAD || !kc_batch_valid(batch)) {
        (void)kc_data_set_aside(L"apply-v1.bin", L"The last apply record");
        memset(&journal, 0, sizeof(journal));
    }
    journal.reason[REASON_TEXT - 1] = 0;
    for (int i = 0; i < KC_PARTS; i++) journal.value[i][PART_TEXT - 1] = 0;
    if (batch->running) { /* The app or the PC stopped in the middle. */
        kc_batch_stop(batch);
        wcscpy(journal.reason, L"The app closed before the apply finished.");
        journal.shown = 0;
    }

    trial.version = 1;
    found = kc_data_load(TRIAL_FILE, &trial, sizeof(trial));
    trial_damaged = found == KC_DATA_BAD || found == KC_DATA_BUSY;
}

void kc_studio_create(kc_gui_app_t *a) {
    kc_studio_sidebar_mode(a, false);
    create_sections(a);
    load_files();
    for (int id = KC_TILE; id <= KC_SEARCH; id++) {
        if (id >= KC_TILE + TILES && id <= KC_WORKSPACE) continue;
        bool combo = id == KC_SEARCH;
        HWND c = CreateWindowExW(
            0, combo ? L"COMBOBOX" : L"BUTTON", id == KC_CONFIG ? L"Customize" : L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                (combo ? (WS_VSCROLL | WS_CLIPCHILDREN | CBS_DROPDOWN | CBS_AUTOHSCROLL | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS)
                       : BS_OWNERDRAW),
            0, 0, 0, 0, a->tab_pages[KC_HOME], (HMENU)(INT_PTR)id, a->hinst, NULL);
        SendMessageW(c, WM_SETFONT, (WPARAM)a->font_ui, TRUE);
        if (id < KC_TILE + TILES) SetWindowSubclass(c, tile_proc, 1, (DWORD_PTR)a);
        else SetWindowSubclass(c, follow_focus, 2, (DWORD_PTR)a);
        if (!combo && id >= KC_WORKSPACE)
            kc_theme_attach_button(c, a, id == KC_REVIEW ? KC_BTN_PRIMARY : KC_BTN_SECONDARY);
    }
    HWND search = home(a, KC_SEARCH);
    SendMessageW(search, CB_SETCUEBANNER, 0, (LPARAM)L"Search pages and settings    Ctrl+K");
    COMBOBOXINFO box = {0};
    box.cbSize = sizeof(box);
    if (GetComboBoxInfo(search, &box) && box.hwndItem)
        SetWindowSubclass(box.hwndItem, search_hint, 1, (DWORD_PTR)a);
    kc_theme_attach_combo(search, a);
    SendMessageW(search, CB_LIMITTEXT, 95, 0);
    filter_commands(search, L"");
    refresh_spaces(a);
    ready = true;
    appearance(a);
}

static void apply_space(kc_gui_app_t *a) {
    RECT r;
    GetClientRect(a->tab_pages[KC_HOME], &r);
    refresh_spaces(a);
    kc_studio_layout(a, &r);
    kc_studio_sync(a);
    remember(a);
}
static void read_model(kc_ws_model *m) {
    const kc_space *s = current();
    wcscpy(m->name, s->name);
    kc_space_read(s, m->order, &m->hidden);
    m->profile = s->profile > KC_M7_MAX_PROFILES ? 0 : s->profile;
    m->size = s->size > 2 ? 0 : s->size;
    m->shortcut = s->shortcut > 10 ? 0 : s->shortcut;
    m->startup = ui.startup > 10 ? 0 : ui.startup;
    m->theme = ui.theme;
    m->accent = ui.accent;
    m->solid = ui.solid;
    m->still = ui.still;
    m->count = ui.count;
    m->limit = KC_SPACES;
}
/* Pick a name that no other workspace uses, such as "Gaming 2". */
static void unique_name(wchar_t name[32], const wchar_t *base) {
    wchar_t stem[32];
    wcsncpy(stem, base, 31);
    stem[31] = 0;
    wcscpy(name, stem);
    for (unsigned n = 2; n < 2 + KC_SPACES; n++) {
        bool taken = false;
        for (unsigned i = 0; i < ui.count; i++) taken |= !_wcsicmp(ui.space[i].name, name);
        if (!taken) return;
        swprintf(name, 32, L"%.28ls %u", stem, n);
    }
}
static void save_model(kc_gui_app_t *a, kc_ws_model *m, kc_ws_action action) {
    kc_space *s = current();
    bool restyle = false;
    if (action == KC_WS_EDIT) {
        wcscpy(s->name, m->name);
        kc_space_write(s, m->order, m->hidden);
        s->profile = m->profile;
        s->size = m->size;
        s->shortcut = m->shortcut;
        restyle = ui.theme != m->theme || ui.accent != m->accent || ui.solid != m->solid || ui.still != m->still;
        ui.startup = m->startup;
        ui.theme = m->theme;
        ui.accent = m->accent;
        ui.solid = m->solid;
        ui.still = m->still;
    } else if (action == KC_WS_RESET) {
        kc_space_reset(s);
    } else if (action == KC_WS_DELETE) {
        (void)kc_spaces_remove(&ui, s->id);
    } else if (action == KC_WS_NEW || action == KC_WS_COPY) {
        wchar_t name[32];
        unique_name(name, action == KC_WS_NEW ? L"New workspace" : s->name);
        (void)kc_spaces_add(&ui, action == KC_WS_COPY, name);
    }
    if (restyle) appearance(a);
    if (action != KC_WS_EDIT) scroll_y = 0;
    apply_space(a);
    read_model(m);
}
static void customize(kc_gui_app_t *a) {
    kc_ws_model model;
    memset(&model, 0, sizeof(model));
    model.cards = names;
    model.commands = commands;
    model.apply = save_model;
    read_model(&model);
    kc_dialog_workspace(a, &model);
}

static const wchar_t *mode_name(unsigned mode) {
    return mode == 0 ? L"USB" : mode == 1 ? L"2.4 GHz" : L"Bluetooth";
}
static const wchar_t *lod_name(uint8_t lod) {
    return lod == KC_M7_LOD_1_0_MM ? L"1.0 mm" : lod == KC_M7_LOD_2_0_MM ? L"2.0 mm" : L"0.7 mm";
}

/* Drafts wait on another profile or connection, so show where to find them. */
static void show_waiting(kc_gui_app_t *a) {
    kc_table_row rows[15];
    memset(rows, 0, sizeof(rows));
    int count = 0;
    static const wchar_t *const parts[] = {L"DPI", L"Polling", L"Sensor", L"Debounce", L"Sleep", L"Angle"};
    for (unsigned i = 0; i < 5; i++)
        for (unsigned j = 0; j < 3; j++) {
            unsigned bits = book.slot[i][j].dirty;
            if (!bits) continue;
            kc_table_row *r = &rows[count++];
            swprintf(r->cell[0], ARRAYSIZE(r->cell[0]), L"Profile %u", i + 1);
            wcscpy(r->cell[1], mode_name(j));
            if (bits == 63u) wcscpy(r->cell[2], L"All settings");
            for (unsigned k = 0; bits != 63u && k < ARRAYSIZE(parts); k++) {
                if (!(bits & (1u << k))) continue;
                if (r->cell[2][0]) wcscat(r->cell[2], L", ");
                wcscat(r->cell[2], parts[k]);
            }
        }
    if (!count) {
        kc_pop_message(a->hwnd,
                       L"Change a setting on any page and it waits here until you apply it to the mouse.",
                       L"No pending changes", MB_OK | MB_ICONINFORMATION);
        return;
    }
    kc_table_dialog table = {0};
    table.title = L"Review changes";
    table.subtitle = a->dev.online ? L"This profile and connection has no pending changes."
                                   : L"Connect the mouse to apply these drafts.";
    table.heading = L"Waiting on other profiles";
    table.note = L"Switch to the profile and connection listed here, then review again. Drafts stay saved until then.";
    table.glyph = KC_GLYPH_REVIEW;
    table.width = 560;
    table.columns = 3;
    table.column[0] = L"Profile";
    table.column[1] = L"Connection";
    table.column[2] = L"Changed settings";
    table.share[0] = 22;
    table.share[1] = 24;
    table.rows = rows;
    table.count = count;
    (void)kc_dialog_table(a, &table);
}

/* One line per changed section: what the mouse has now and what the draft would write. */
static int review_rows(const kc_gui_app_t *a, const draft *d, const settings *now, kc_review_row rows[6]) {
    unsigned wm = a->dev.snap.base.active_work_mode;
    bool sep = a->dev.features.report_rate_separate_support;
    const settings *was = &d->original, *next = &d->edit;
    int count = 0;
    kc_review_row *r;
    memset(rows, 0, 6 * sizeof(*rows));
    if (d->dirty & DPI_EDIT) {
        r = &rows[count++];
        r->bit = DPI_EDIT;
        r->name = L"DPI";
        unsigned from = dpi_value(&now->dpi, wm), to = dpi_value(&next->dpi, wm);
        if (from != to)
            swprintf(r->change, 96, L"%u  \u2192  %u DPI", from, to);
        else
            swprintf(r->change, 96, L"%u DPI active, %u stages edited", to, (unsigned)next->dpi.stage_count);
        if (d->conflicts & DPI_EDIT)
            swprintf(r->note, 128, L"Changed on the mouse since this draft. It was %u DPI.", dpi_value(&was->dpi, wm));
    }
    if (d->dirty & POLL_EDIT) {
        r = &rows[count++];
        r->bit = POLL_EDIT;
        r->name = L"Polling rate";
        unsigned from = (unsigned)polling(&now->poll, wm, sep), to = (unsigned)polling(&next->poll, wm, sep);
        if (from != to)
            swprintf(r->change, 96, L"%u  \u2192  %u Hz", from, to);
        else
            swprintf(r->change, 96, L"%u Hz active, stages edited", to);
        if (d->conflicts & POLL_EDIT)
            swprintf(r->note, 128, L"Changed on the mouse since this draft. It was %u Hz.",
                     (unsigned)polling(&was->poll, wm, sep));
    }
    if (d->dirty & SENSOR_EDIT) {
        const kc_m7_sensor_config_t *from = &now->sensor, *to = &next->sensor;
        const struct {
            const wchar_t *name;
            bool from, to;
        } flags[] = {{L"Motion Sync", from->motion_sync, to->motion_sync},
                     {L"20K FPS", from->fps20k, to->fps20k},
                     {L"Ripple control", from->ripple, to->ripple},
                     {L"Angle snap", from->angle_snap, to->angle_snap},
                     {L"Reverse scroll", from->scroll_reverse, to->scroll_reverse}};
        r = &rows[count++];
        r->bit = SENSOR_EDIT;
        r->name = L"Sensor";
        if (from->lod != to->lod)
            swprintf(r->change, 96, L"Lift-off %ls  \u2192  %ls", lod_name(from->lod), lod_name(to->lod));
        for (size_t i = 0; i < ARRAYSIZE(flags); i++) {
            if (flags[i].from == flags[i].to) continue;
            size_t used = wcslen(r->change);
            if (used > 64) break;
            swprintf(r->change + used, 96 - used, L"%ls%ls %ls", used ? L",  " : L"", flags[i].name,
                     flags[i].to ? L"on" : L"off");
        }
        if (!r->change[0]) wcscpy(r->change, L"Same as the mouse now");
        if (d->conflicts & SENSOR_EDIT)
            wcscpy(r->note, L"Sensor settings changed on the mouse since this draft.");
    }
    if (d->dirty & DEBOUNCE_EDIT) {
        r = &rows[count++];
        r->bit = DEBOUNCE_EDIT;
        r->name = L"Debounce";
        swprintf(r->change, 96, L"%u  \u2192  %u ms", (unsigned)now->debounce, (unsigned)next->debounce);
        if (d->conflicts & DEBOUNCE_EDIT)
            swprintf(r->note, 128, L"Changed on the mouse since this draft. It was %u ms.", (unsigned)was->debounce);
    }
    if (d->dirty & SLEEP_EDIT) {
        r = &rows[count++];
        r->bit = SLEEP_EDIT;
        r->name = L"Sleep timer";
        swprintf(r->change, 96, L"%u  \u2192  %u min", (unsigned)now->sleep, (unsigned)next->sleep);
        if (d->conflicts & SLEEP_EDIT)
            swprintf(r->note, 128, L"Changed on the mouse since this draft. It was %u min.", (unsigned)was->sleep);
    }
    if (d->dirty & ANGLE_EDIT) {
        r = &rows[count++];
        r->bit = ANGLE_EDIT;
        r->name = L"Sensor angle";
        swprintf(r->change, 96, L"%d\u00B0  \u2192  %d\u00B0", (int)now->sensor.angle, (int)next->sensor.angle);
        if (d->conflicts & ANGLE_EDIT)
            swprintf(r->note, 128, L"Changed on the mouse since this draft. It was %d\u00B0.", (int)was->sensor.angle);
    }
    return count;
}

static void discard_drafts(kc_gui_app_t *a, draft *d, const settings *now, unsigned selected) {
    kc_draft_discard(d, selected);
    if (selected & DPI_EDIT) a->dpi_draft = now->dpi;
    if (selected & POLL_EDIT) a->poll_draft = now->poll;
    if (selected & SENSOR_EDIT) {
        int8_t angle = a->sensor_draft.angle;
        a->sensor_draft = now->sensor;
        a->sensor_draft.angle = angle;
    }
    if (selected & DEBOUNCE_EDIT) a->debounce_draft = now->debounce;
    if (selected & SLEEP_EDIT) a->sleep_draft = now->sleep;
    if (selected & ANGLE_EDIT) a->sensor_draft.angle = now->sensor.angle;
    if (!d->dirty) *needs_review(a) = false;
    book_changed = true;
    kc_gui_sync_all_tabs(a);
    remember(a);
}

/* "14:02" today, otherwise the date. */
static void time_text(uint64_t utc, wchar_t out[32]) {
    FILETIME f = {(DWORD)utc, (DWORD)(utc >> 32)}, local;
    SYSTEMTIME t, now;
    out[0] = 0;
    if (!utc || !FileTimeToLocalFileTime(&f, &local) || !FileTimeToSystemTime(&local, &t)) return;
    GetLocalTime(&now);
    if (t.wYear == now.wYear && t.wMonth == now.wMonth && t.wDay == now.wDay)
        swprintf(out, 32, L"%02u:%02u", t.wHour, t.wMinute);
    else
        swprintf(out, 32, L"%04u-%02u-%02u", t.wYear, t.wMonth, t.wDay);
}

static const wchar_t *const part_names[] = {L"DPI", L"Polling rate", L"Sensor", L"Debounce", L"Sleep timer",
                                            L"Sensor angle", L"Button debounce", L"Pairing keys", L"Scroll guard",
                                            L"Dynamic DPI curve", L"Wireless enhancement", L"Battery light"};
static void part_name(unsigned index, wchar_t out[48]) {
    if (index < ARRAYSIZE(part_names)) {
        wcscpy(out, part_names[index]);
        return;
    }
    size_t count = 0;
    const kc_m7_button_desc_t *b = kc_m7_buttons(&count);
    index -= (unsigned)ARRAYSIZE(part_names);
    out[0] = 0;
    if (index < count) kc_gui_utf8_to_wide(b[index].label, out, 48);
}

/* What the last Apply or restore did, part by part. */
static void show_last_apply(kc_gui_app_t *a) {
    if (a->modal_depth > 0) return;
    if (!batch->planned || batch->running) {
        kc_pop_message(a->hwnd, L"Each time you apply drafts or restore a profile, the result of every setting is listed here.",
                       batch->running ? L"Still writing to the mouse" : L"Nothing applied yet", MB_OK | MB_ICONINFORMATION);
        return;
    }
    kc_table_row rows[KC_PARTS];
    memset(rows, 0, sizeof(rows));
    unsigned count = 0, good = 0, unsure = 0, idle = 0;
    for (unsigned i = 0; i < KC_PARTS; i++) {
        uint32_t part = 1u << i;
        if (!(batch->planned & part)) continue;
        kc_table_row *r = &rows[count++];
        part_name(i, r->cell[0]);
        wcscpy(r->cell[1], journal.value[i][0] ? journal.value[i] : L"\u2013");
        if (batch->confirmed & part) {
            wcscpy(r->cell[2], L"Confirmed");
            good++;
        } else if (batch->uncertain & part) {
            wcscpy(r->cell[2], L"Not verified");
            r->flags = KC_ROW_WARN;
            unsure++;
        } else {
            wcscpy(r->cell[2], (batch->tried & part) ? L"Not saved" : L"Not attempted");
            r->flags = (batch->tried & part) ? KC_ROW_WARN : KC_ROW_MUTED;
            idle++;
        }
    }
    uint32_t left = kc_batch_left(batch);
    bool same = on_target(a) && !refresh_required;
    bool drafts = (left & KC_ALL_SECTIONS) != 0, retry = left && (drafts || restoring);
    wchar_t when[32], subtitle[96], heading[80], note[320];
    time_text(batch->started, when);
    swprintf(subtitle, 96, L"Profile %u on %ls  \u00B7  %ls", batch->slot + 1u, mode_name(batch->mode), when);
    swprintf(heading, 80, L"%u confirmed, %u not verified, %u not written", good, unsure, idle);
    if (!left)
        wcscpy(note, L"Every setting was read back from the mouse and matches.");
    else
        swprintf(note, 320, L"%ls%ls%ls%ls", journal.reason, journal.reason[0] ? L" " : L"",
                 unsure ? L"A setting that is not verified may or may not be on the mouse, and reading it again settles that. " : L"",
                 !retry    ? L"Import the same file again to restore the rest."
                 : !same   ? L"Go back to this profile and connection to finish. Your changes stay saved."
                           : L"Your changes stay saved until the mouse confirms them.");
    kc_table_dialog table = {0};
    table.title = L"Last apply";
    table.subtitle = subtitle;
    table.heading = heading;
    table.note = note;
    table.glyph = left ? KC_GLYPH_WARNING : KC_GLYPH_CHECK;
    table.width = 620;
    table.columns = 3;
    table.column[0] = L"Setting";
    table.column[1] = L"Value to write";
    table.column[2] = L"Result";
    table.share[0] = 28;
    table.share[1] = 44;
    table.rows = rows;
    table.count = (int)count;
    if (retry && a->dev.online) {
        table.button[0] = L"Read mouse and review";
        table.id[0] = IDRETRY;
        table.button[1] = L"Close";
        table.id[1] = IDCANCEL;
    }
    journal.shown = 1;
    (void)save_journal();
    if (kc_dialog_table(a, &table) != IDRETRY) return;
    kc_gui_job_t j = {0};
    j.kind = KC_JOB_READ_ALL;
    retry_after_read = true;
    if (!kc_gui_enqueue_job(a, &j, L"Reading the mouse before trying again...")) retry_after_read = false;
}

static void review(kc_gui_app_t *a) {
    if (a->modal_depth > 0) return;
    if (a->busy) {
        kc_gui_set_status(a, L"Wait for the current mouse operation to finish.");
        return;
    }
    kc_studio_capture(a);
    draft *d = active(a);
    if (!d || !d->dirty || d->pid != a->dev.paired_pid) {
        show_waiting(a);
        return;
    }
    unsigned selected = d->dirty;
    unsigned slot = a->dev.snap.base.profile_current, mode = a->dev.snap.base.active_work_mode;
    bool new_firmware = d->firmware[0] && a->dev.mouse_fw[0] && strcmp(d->firmware, a->dev.mouse_fw) != 0;
    if (new_firmware) *needs_review(a) = true;
    settings now = snapshot(&a->dev.snap.base);
    kc_review_row rows[6];
    int count = review_rows(a, d, &now, rows);
    wchar_t target[96], edited[32];
    time_text(kc_draft_time(d), edited);
    swprintf(target, 96, edited[0] ? L"Profile %u on %ls  \u00B7  last edited %ls" : L"Profile %u on %ls", slot + 1,
             mode_name(mode), edited);
    const wchar_t *warning =
        new_firmware     ? L"The mouse firmware changed since you made these edits. Check the values before applying them."
        : *needs_review(a) ? L"These drafts come from an earlier session. Check that this is the mouse and profile you "
                           L"meant them for."
        : d->conflicts   ? L"Some settings changed on the mouse after you edited them. Applying replaces those values."
                         : NULL;
    kc_review_action action = kc_dialog_review(a, target, warning, rows, count, &selected);
    selected &= d->dirty;
    if (action == KC_REVIEW_CLOSE || d != active(a) || a->busy || !selected) return;
    now = snapshot(&a->dev.snap.base);
    if (action == KC_REVIEW_DISCARD) {
        discard_drafts(a, d, &now, selected);
        return;
    }
    if (*needs_review(a) || (d->conflicts & selected)) {
        wchar_t title[64];
        swprintf(title, 64, L"Write to Profile %u?", slot + 1);
        if (!kc_pop_confirm(a->hwnd, KC_TONE_WARN, title,
                            (d->conflicts & selected)
                                ? L"The selected drafts replace the current settings, including changes made on the "
                                  L"mouse itself."
                                : L"The selected drafts replace the current settings on this mouse.",
                            L"Apply drafts", L"Cancel") ||
            d != active(a) || a->busy)
            return;
        *needs_review(a) = false;
        kc_settings_copy(&d->original, &now, selected);
        d->conflicts &= ~selected;
    }
    if ((selected & DEBOUNCE_EDIT) && !kc_confirm_low_debounce(a->hwnd, d->edit.debounce)) return;
    if (d != active(a) || a->busy || refresh_required) return;
    memset(journal.value, 0, sizeof(journal.value));
    for (int i = 0; i < count; i++)
        for (unsigned k = 0; k < KC_SECTIONS; k++)
            if (rows[i].bit == (1u << k)) wcsncpy(journal.value[k], rows[i].change, PART_TEXT - 1);
    restoring = false;
    start_batch(a, selected);
}
bool kc_studio_command(kc_gui_app_t *a, int id, int code) {
    if (ready && code == BN_CLICKED && section_command(a,id)) return true;
    if (!ready || id < KC_TILE || id > KC_SEARCH) return false;
    if (id == KC_SEARCH && filtering) return true;

    if (id == KC_SEARCH && code == CBN_EDITCHANGE) {
        HWND box = home(a, id);
        wchar_t query[96];
        GetWindowTextW(box, query, 96);
        filter_commands(box, query);
        SendMessageW(box, CB_SHOWDROPDOWN, TRUE, 0);
        return true;
    }
    if (id == KC_REVIEW)
        review(a);
    else if (id == KC_CONFIG)
        customize(a);
    else if (id == KC_WORKSPACE && code == BN_CLICKED) {
        HMENU menu = CreatePopupMenu();
        if (!menu) return true;
        kc_menu_section(menu, L"WORKSPACES");
        for (unsigned i = 0; i < ui.count; ++i) {
            wchar_t name[96];
            int k = 0;
            for (const wchar_t *p = ui.space[i].name; *p; ++p) {
                if (*p == L'&') name[k++] = L'&';
                name[k++] = *p;
            }
            name[k] = 0;
            if (ui.space[i].profile && ui.space[i].profile <= KC_M7_MAX_PROFILES)
                swprintf(name + k, 96 - k, L"\tProfile %u", (unsigned)ui.space[i].profile);
            kc_menu_item(menu, i + 1, name, KC_GLYPH_NONE,
                         KC_MENU_RADIO | (ui.space[i].id == ui.current ? KC_MENU_CHECKED : 0U));
        }
        kc_menu_line(menu);
        kc_menu_item(menu, 100, L"&Customize workspace...", KC_GLYPH_SETTINGS, 0);
        RECT r;
        GetWindowRect(GetDlgItem(a->hwnd, KC_WORKSPACE), &r);
        int chosen = (int)kc_menu_run(a->hwnd, menu, TPM_LEFTALIGN | TPM_TOPALIGN, r.left, r.bottom + kc_scale(a, 4), &r);
        if (chosen == 100) {
            customize(a);
            return true;
        }
        if (!chosen) return true;
        unsigned n = (unsigned)chosen - 1;
        if (n >= ui.count || ui.space[n].id == ui.current) return true;
        ui.current = ui.space[n].id;
        scroll_y = 0;
        apply_space(a);
        unsigned p = current()->profile;
        if (p && a->dev.online && p <= a->dev.snap.base.profile_count) {
            HWND tray = FindWindowW(KC_TRAY_WND_CLASS, NULL);
            DWORD_PTR target = 0;
            if (tray && (!SendMessageTimeoutW(tray, WM_APP + 46, 0, 0, SMTO_ABORTIFHUNG, 300, &target) ||
                         target != 100))
                kc_gui_set_status(a, L"Workspace changed. Auto-Switch is active or the tray needs updating.");
            else
                SendMessageW(a->hwnd, WM_COMMAND, IDC_HDR_PROF_BASE + p - 1, 0);
        }
    } else if (id == KC_SEARCH && code == BN_CLICKED) {
        kc_gui_switch_tab(a, KC_HOME);
        filter_commands(home(a, id), L"");
        SetFocus(home(a, id));
        SendMessageW(home(a, id), CB_SHOWDROPDOWN, TRUE, 0);
    } else if (id < KC_TILE + TILES || (id == KC_SEARCH && code == CBN_SELENDOK)) {
        int n = id - KC_TILE;
        if (id == KC_SEARCH) {
            n = (int)SendMessageW(home(a, id), CB_GETCURSEL, 0, 0);
            if (n < 0) return true;
            n = (int)SendMessageW(home(a, id), CB_GETITEMDATA, (WPARAM)n, 0);
            PostMessageW(a->hwnd, WM_APP + 47, (WPARAM)n, 0);
            return true;
        }
        if (id == KC_TILE + 7 && current()->shortcut && current()->shortcut <= 10) n = (int)current()->shortcut - 1;
        kc_studio_execute(a, n);
    }
    return true;
}

void kc_studio_execute(kc_gui_app_t *a, int n) {
    if (ready && n == RETRY_RESTORE) kc_studio_report(a, n);
    if (!ready || n < 0 || n >= (int)(ARRAYSIZE(commands) + ARRAYSIZE(routes))) return;
    filter_commands(home(a, KC_SEARCH), L"");
    if (n >= (int)ARRAYSIZE(commands))
        go_to_setting(a, (unsigned)n - (unsigned)ARRAYSIZE(commands));
    else if (n < 8)
        kc_gui_switch_tab(a, n);
    else if (n == 8)
        kc_gui_open_batt_history(a);
    else if (n == 9) {
        kc_gui_switch_tab(a, 0);
        SendMessageW(a->hwnd, WM_COMMAND, IDC_SEG_T1_POLL, 0);
    } else if (n == 10)
        review(a);
    else if (n == 11)
        customize(a);
    else if (n >= 15)
        kc_studio_report(a, n);
    else if (n <= 14)
        PostMessageW(a->hwnd, WM_COMMAND,
                     n == 12   ? IDC_HDR_REFRESH
                     : n == 13 ? IDC_HDR_EXPORT
                               : IDC_HDR_IMPORT,
                     0);
}

static void appearance(kc_gui_app_t *a) {
    kc_gui_theme_t *t = &a->theme;
    bool dark = ui.theme == 0 ? kc_theme_system_is_dark() : ui.theme == 2;
    t->manual_override = ui.theme != 0;
    kc_theme_init(t, dark);
    kc_theme_apply_accent(t, ui.accent);
    kc_appearance_t look = {ui.theme, ui.accent};
    (void)kc_appearance_save_win(&look); /* The tray falls back to the Windows theme without it. */
    BOOL animate = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0);
    t->solid = ui.solid || t->high_contrast;
    t->still = ui.still || !animate || t->high_contrast;
    kc_theme_apply_native_scrollbars(a->tab_pages[KC_HOME], t->dark, false);
    kc_theme_refresh_tree(a);
}
void kc_studio_theme(kc_gui_app_t *a, bool toggle) {
    if (toggle) ui.theme = a->theme.dark ? 1u : 2u;
    appearance(a);
    if (toggle) remember(a);
}
static void reorder(kc_gui_app_t *a, int src, int dst) {
    unsigned char order[TILES];
    unsigned hidden;
    kc_space_read(current(), order, &hidden);
    if (src < 0 || src >= TILES || dst < 0 || dst >= TILES || src == dst) return;
    unsigned char tile = order[src];
    if (src < dst)
        memmove(order + src, order + src + 1, (size_t)(dst - src));
    else
        memmove(order + dst + 1, order + dst, (size_t)(src - dst));
    order[dst] = tile;
    kc_space_write(current(), order, hidden);
    apply_space(a);
    SetFocus(home(a, KC_TILE + tile));
    reveal(a, home(a, KC_TILE + tile));
}
static int position_of(int tile) {
    unsigned char order[TILES];
    unsigned hidden;
    kc_space_read(current(), order, &hidden);
    for (int j = 0; j < TILES; j++)
        if (order[j] == tile) return j;
    return -1;
}
static LRESULT CALLBACK tile_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR data) {
    kc_gui_app_t *a = (kc_gui_app_t *)data;
    int n = GetDlgCtrlID(h) - KC_TILE;
    static POINT origin;
    static bool dragging;
    if (ready && (msg == WM_PAINT || msg == WM_PRINTCLIENT)) {
        PAINTSTRUCT ps = {0};
        DRAWITEMSTRUCT draw = {0};
        draw.CtlID = (UINT)GetDlgCtrlID(h);
        draw.hwndItem = h;
        draw.hDC = msg == WM_PAINT ? BeginPaint(h, &ps) : (HDC)wp;
        GetClientRect(h, &draw.rcItem);
        if (GetFocus() == h) draw.itemState |= ODS_FOCUS;
        if (SendMessageW(h, BM_GETSTATE, 0, 0) & BST_PUSHED) draw.itemState |= ODS_SELECTED;
        kc_studio_draw(a, &draw);
        if (msg == WM_PAINT) EndPaint(h, &ps);
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_SETFOCUS) reveal(a, h);
    if (msg == WM_MOUSEMOVE) {
        if (hover != n) {
            hover = n;
            TRACKMOUSEEVENT t = {sizeof(t), TME_LEAVE, h, 0};
            TrackMouseEvent(&t);
            InvalidateRect(h, NULL, FALSE);
        }
        if (GetCapture() == h && (wp & MK_LBUTTON)) {
            POINT pt;
            GetCursorPos(&pt);
            if (abs(pt.x - origin.x) > GetSystemMetrics(SM_CXDRAG) ||
                abs(pt.y - origin.y) > GetSystemMetrics(SM_CYDRAG))
                dragging = true;
            if (dragging) SetCursor(LoadCursorW(NULL, IDC_SIZEALL));
        }
    } else if (msg == WM_MOUSELEAVE) {
        if (hover == n) hover = -1;
        InvalidateRect(h, NULL, FALSE);
    } else if (msg == WM_LBUTTONDOWN) {
        dragging = false;
        GetCursorPos(&origin);
    } else if (msg == WM_LBUTTONUP && dragging && GetCapture() == h) {
        POINT pt;
        GetCursorPos(&pt);
        dragging = false;
        SendMessageW(h, WM_CANCELMODE, 0, 0);
        ReleaseCapture();
        HWND dst = WindowFromPoint(pt);
        if (dst && GetParent(dst) == GetParent(h))
            reorder(a, position_of(n), position_of(GetDlgCtrlID(dst) - KC_TILE));
        return 0;
    } else if (msg == WM_GETDLGCODE) {
        return DLGC_BUTTON | (GetFocus() == h ? DLGC_DEFPUSHBUTTON : DLGC_UNDEFPUSHBUTTON) |
               ((GetKeyState(VK_CONTROL) & 0x8000) ? DLGC_WANTARROWS : 0);
    } else if (msg == BM_SETSTYLE) {
        return 0;
    } else if (msg == WM_KEYDOWN && (GetKeyState(VK_CONTROL) & 0x8000) && (wp == VK_UP || wp == VK_DOWN)) {
        current()->size = (current()->size + (wp == VK_UP ? 1u : 2u)) % 3u;
        apply_space(a);
        reveal(a, h);
        return 0;
    } else if (msg == WM_KEYDOWN && (wp == VK_PRIOR || wp == VK_NEXT)) {
        kc_studio_scroll(a, WM_VSCROLL, wp == VK_PRIOR ? SB_PAGEUP : SB_PAGEDOWN);
        return 0;
    } else if (msg == WM_KEYDOWN && (GetKeyState(VK_CONTROL) & 0x8000) && (wp == VK_LEFT || wp == VK_RIGHT)) {
        int src = position_of(n), delta = wp == VK_LEFT ? -1 : 1;
        unsigned char order[TILES];
        unsigned hidden;
        kc_space_read(current(), order, &hidden);
        for (int j = src + delta; j >= 0 && j < TILES; j += delta) {
            if (!(hidden & (1u << order[j]))) {
                reorder(a, src, j);
                break;
            }
        }
        return 0;
    } else if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(h, tile_proc, key);
    return DefSubclassProc(h, msg, wp, lp);
}

void kc_studio_stamp(kc_m7_profile_snapshot_t *snapshot, const kc_m7_full_state_t *state) {
    snapshot->captured_utc = (uint32_t)time(NULL);
    snapshot->source_pid = state->paired_pid;
    snapshot->has_curve = state->has_curve;
    snapshot->has_scroll = state->has_scroll;
    snapshot->has_enhance = state->has_enhance;
    snapshot->curve = state->dyn_dpi;
    snapshot->scroll = state->scroll_guard;
    snapshot->wireless_enhance = state->wireless_enhance;
    snapshot->has_led = state->has_indication;
    snapshot->led = state->batt_indication;
    snapshot->source_mode = state->snap.base.active_work_mode;
    snapshot->capability_bytes[0] = state->snap.base.raw_feat1;
    snapshot->capability_bytes[1] = state->snap.base.raw_feat2;
    snapshot->capability_bytes[2] = state->snap.base.raw_feat3;
    snapshot->source_mapping_unavailable = state->snap.source_mapping_unavailable || state->proto == KC_PROTO_4K || state->proto == KC_PROTO_8K_NORDIC;
    for (unsigned i = 0; i < KC_M7_BUTTON_COUNT; ++i)
        if (kc_m7_button_slot_for_index(snapshot->keys[i].button_index) != (int)i)
            snapshot->source_mapping_unavailable = true;
}
bool kc_studio_backup(const kc_m7_full_state_t *state) {
    wchar_t path[MAX_PATH], name[64];
    swprintf(name, 64, L"before-P%u-mode%u.json", (unsigned)state->snap.base.profile_current + 1u,
             (unsigned)state->snap.base.active_work_mode);
    if (!data_path(path, name)) return false;
    size_t len = 0, cap = 256u * 1024u;
    char *buf = malloc(cap);
    if (!buf) return false;
    kc_m7_profile_snapshot_t saved = state->snap;
    kc_studio_stamp(&saved, state);
    bool ok = kc_m7_profile_to_json(&saved, buf, cap, &len);
    if (ok) { /* Keep one older backup, so restoring one never overwrites the only copy. */
        wchar_t older[MAX_PATH + 16];
        swprintf(older, ARRAYSIZE(older), L"%.*ls-previous.json", (int)(wcslen(path) - 5), path);
        (void)CopyFileW(path, older, FALSE);
        ok = kc_write_file_atomic_w(path, buf, len);
    }
    free(buf);
    return ok;
}

/* ---- Restoring a profile ---- */

/* One setting as short text, for the mouse and the file alike. */
static void part_value(const kc_gui_app_t *a, const kc_m7_profile_snapshot_t *s, unsigned index, wchar_t *out, size_t cap) {
    unsigned wm = a->dev.snap.base.active_work_mode;
    const uint8_t *k = s->base.key_debounce_ms;
    static const wchar_t *const keys[] = {L"Left", L"Middle", L"Right", L"Forward", L"Back"};
    static const wchar_t *const shape[] = {L"custom", L"classic", L"natural", L"jump"};
    unsigned held = 0;
    char text[96];
    switch (index) {
    case 0: swprintf(out, cap, L"%u DPI, %u stages", dpi_value(&s->base.dpi, wm), (unsigned)s->base.dpi.stage_count); break;
    case 1:
        swprintf(out, cap, L"%u Hz", (unsigned)polling(&s->base.polling, wm, a->dev.features.report_rate_separate_support));
        break;
    case 2:
        swprintf(out, cap, L"Lift-off %ls%ls", lod_name(s->base.sensor.lod), s->base.sensor.fps20k ? L", 20K FPS" : L"");
        break;
    case 3: swprintf(out, cap, L"%u ms", (unsigned)s->base.debounce_ms); break;
    case 4: swprintf(out, cap, L"%u min", (unsigned)s->base.sleep_minutes); break;
    case 5: swprintf(out, cap, L"%d\u00B0", (int)s->base.sensor.angle); break;
    case 6: swprintf(out, cap, L"%u, %u, %u, %u, %u ms", k[0], k[1], k[2], k[3], k[4]); break;
    case 7:
        for (unsigned m = s->pair_keys.mask & 31u; m; m &= m - 1u) held++;
        out[0] = 0;
        for (unsigned i = 0; i < 5 && held < 5; i++)
            if (held > 3 ? !(s->pair_keys.mask & (1u << i)) : (s->pair_keys.mask & (1u << i)) != 0) {
                size_t used = wcslen(out);
                swprintf(out + used, cap - used, L"%ls%ls", used ? L", " : held > 3 ? L"All but " : L"", keys[i]);
            }
        if (held == 5) wcscpy(out, L"All five");
        if (!held) wcscpy(out, L"None");
        else swprintf(out + wcslen(out), cap - wcslen(out), L", %u s", s->pair_keys.hold_sec ? s->pair_keys.hold_sec : 3u);
        break;
    case 8:
        if (s->scroll.enabled) swprintf(out, cap, L"On, %u ms", (unsigned)s->scroll.window_ms);
        else swprintf(out, cap, L"Off");
        break;
    case 9:
        if (s->curve.enabled) swprintf(out, cap, L"On, %ls", shape[s->curve.mode < 4 ? s->curve.mode : 0]);
        else swprintf(out, cap, L"Off");
        break;
    case 10: swprintf(out, cap, s->wireless_enhance ? L"On" : L"Off"); break;
    case 11: swprintf(out, cap, s->led ? L"On" : L"Off"); break;
    default:
        index -= (unsigned)ARRAYSIZE(part_names);
        out[0] = 0;
        if (index >= KC_M7_BUTTON_COUNT) break;
        if (s->keys[index].fun_type == KC_M7_FUN_MACRO && s->has_macro[index]) {
            swprintf(out, cap, L"Macro, %u steps", (unsigned)s->macros[index].event_count);
        } else {
            kc_m7_format_binding(&s->keys[index], text, sizeof(text));
            kc_gui_utf8_to_wide(text, out, (int)cap);
        }
        break;
    }
    out[cap - 1] = 0;
}

/* The short texts can read the same while the settings differ. Then name what differs. */
static void part_detail(const kc_gui_app_t *a, const kc_m7_profile_snapshot_t *s, const kc_m7_profile_snapshot_t *other,
                        unsigned index, wchar_t *out, size_t cap) {
    const kc_m7_sensor_config_t *v = &s->base.sensor, *w = &other->base.sensor;
    const kc_m7_dpi_config_t *d = &s->base.dpi;
    size_t used = 0;
    if (index == 0 && memcmp(d->values, other->base.dpi.values, sizeof(d->values))) {
        for (unsigned i = 0; i < d->stage_count && i < KC_M7_MAX_DPI_STAGES && used + 7 < cap; i++)
            used += (size_t)swprintf(out + used, cap - used, L"%ls%u", i ? L" / " : L"", (unsigned)d->values[i]);
    } else if (index == 0) {
        swprintf(out, cap, L"%u DPI, X/Y stages", dpi_value(d, a->dev.snap.base.active_work_mode));
    } else if (index == 1) {
        used = wcslen(out);
        swprintf(out + used, cap - used, L", other stages");
    } else if (index == 2) {
        const struct {
            const wchar_t *name;
            bool mine, theirs;
        } flags[] = {{L"Motion Sync", v->motion_sync, w->motion_sync}, {L"ripple", v->ripple, w->ripple},
                     {L"angle snap", v->angle_snap, w->angle_snap}, {L"reverse scroll", v->scroll_reverse, w->scroll_reverse}};
        for (size_t i = 0; i < ARRAYSIZE(flags) && used + 24 < cap; i++)
            if (flags[i].mine != flags[i].theirs)
                used += (size_t)swprintf(out + used, cap - used, L"%ls%ls %ls", used ? L", " : L"", flags[i].name,
                                         flags[i].mine ? L"on" : L"off");
    }
}

enum { IMPORT_STAGE = 301, IMPORT_RESTORE };
/* Side-by-side table of the mouse and the file, with a check box for every setting that can change. */
static int compare_import(kc_gui_app_t *a, const kc_m7_profile_snapshot_t *imp, const kc_m7_profile_snapshot_t *live,
                          const kc_recovery_plan *plan, unsigned *ticked) {
    kc_table_row rows[KC_PARTS + 1];
    memset(rows, 0, sizeof(rows));
    const size_t cap = ARRAYSIZE(rows[0].cell[0]);
    int count = 0;
    for (unsigned i = 0; i < KC_PARTS; i++) {
        uint32_t part = 1u << i;
        bool have = (plan->in_file & part) != 0, can = (plan->supported & part) != 0;
        bool button = (part & KC_PART_BUTTONS) != 0;
        /* Buttons get a line when they differ. Optional settings that neither side has are left out. */
        if (button && (!have || !can || !(plan->differs & part))) continue;
        if (i >= KC_SECTIONS && !have && !can) continue;
        kc_table_row *r = &rows[count++];
        part_name(i, r->cell[0]);
        if (can || i < KC_SECTIONS) part_value(a, live, i, r->cell[1], cap);
        else wcscpy(r->cell[1], L"\u2013");
        if (have) part_value(a, imp, i, r->cell[2], cap);
        else wcscpy(r->cell[2], L"\u2013");
        if ((plan->differs & part) && !wcscmp(r->cell[1], r->cell[2])) {
            part_detail(a, live, imp, i, r->cell[1], cap);
            part_detail(a, imp, live, i, r->cell[2], cap);
        }
        wcscpy(r->cell[3], !have ? L"Not in file" : !can ? L"Not on this mouse"
                                                 : (plan->differs & part) ? L"Different" : L"Same");
        r->flags = !have || !can ? KC_ROW_MUTED : (plan->differs & part) ? KC_ROW_MARK : 0U;
        r->mask = plan->differs & part;
    }
    if (!(plan->differs & KC_PART_BUTTONS)) {
        kc_table_row *r = &rows[count++];
        bool have = (plan->in_file & KC_PART_BUTTONS) != 0, can = (plan->supported & KC_PART_BUTTONS) != 0;
        wcscpy(r->cell[0], L"Buttons and macros");
        wcscpy(r->cell[1], can ? L"8 assignments" : L"\u2013");
        wcscpy(r->cell[2], have ? L"8 assignments" : L"\u2013");
        wcscpy(r->cell[3], !have ? L"Not in file" : !can ? L"Not on this connection" : L"Same");
        r->flags = have && can ? 0U : KC_ROW_MUTED;
    }
    wchar_t source[96];
    if (imp->source_pid)
        swprintf(source, 96, L"From Profile %u, model %04X%ls  \u2192  Profile %u on this mouse",
                 imp->base.profile_current + 1u, (unsigned)imp->source_pid,
                 imp->source_pid != a->dev.paired_pid ? L" (different model)" : L"",
                 a->dev.snap.base.profile_current + 1u);
    else
        swprintf(source, 96, L"Source mouse unknown  \u2192  Profile %u on this mouse",
                 a->dev.snap.base.profile_current + 1u);
    kc_table_dialog table = {0};
    table.title = L"Compare and restore";
    table.subtitle = source;
    table.heading = L"Settings";
    table.aside = plan->differs ? L"Tick what to restore" : NULL;
    table.note = plan->differs
                     ? L"Restore backs up the mouse, writes one setting at a time and reads each one back. Add to drafts "
                       L"only takes the first six settings, so you can edit them before applying."
                     : L"Everything this mouse can restore from the file already matches.";
    table.glyph = KC_GLYPH_IMPORT;
    table.width = 780;
    table.columns = 4;
    table.column[0] = L"Setting";
    table.column[1] = L"On mouse";
    table.column[2] = L"In file";
    table.column[3] = L"Comparison";
    table.share[0] = 26;
    table.share[1] = 28;
    table.share[2] = 28;
    table.rows = rows;
    table.count = count;
    if (plan->differs) {
        table.ticked = ticked;
        table.verb = L"Restore";
        table.button[0] = L"Restore";
        table.id[0] = IMPORT_RESTORE;
        table.need[0] = plan->differs;
        table.button[1] = L"Add to drafts";
        table.id[1] = IMPORT_STAGE;
        table.need[1] = KC_ALL_SECTIONS;
        table.button[2] = L"Cancel";
        table.id[2] = IDCANCEL;
    }
    return kc_dialog_table(a, &table);
}

static void stage_settings(kc_gui_app_t *a, const settings *src, const settings *dst, unsigned mask) {
    if (mask & ANGLE_EDIT) a->sensor_draft.angle = src->sensor.angle;
    if (mask & SLEEP_EDIT) a->sleep_draft = src->sleep;
    if (mask & DEBOUNCE_EDIT) a->debounce_draft = src->debounce;
    if (mask & DPI_EDIT) a->dpi_draft = src->dpi;
    if (mask & POLL_EDIT) a->poll_draft = src->poll;
    if (mask & SENSOR_EDIT) {
        a->sensor_draft = src->sensor;
        a->sensor_draft.angle = (mask & ANGLE_EDIT) ? src->sensor.angle : dst->sensor.angle;
        a->sensor_draft.lod_level = dst->sensor.lod_level;
        a->sensor_draft.lod_count = dst->sensor.lod_count;
    }
    kc_studio_capture(a);
}

/* Compare a profile with the mouse and write what the user picks. preferred holds the parts ticked at first. */
static void open_restore(kc_gui_app_t *a, const kc_m7_profile_snapshot_t *imp, uint32_t preferred) {
    kc_studio_capture(a);
    draft *d = active(a);
    if (!d || a->busy || refresh_required) {
        kc_gui_set_status(a, L"Connect the mouse and wait for it to be read, then try again.");
        return;
    }
    static kc_m7_profile_snapshot_t live;
    live = a->dev.snap;
    kc_studio_stamp(&live, &a->dev);
    settings src = snapshot(&imp->base), dst = snapshot(&a->dev.snap.base);
    src.dpi.max_dpi = dst.dpi.max_dpi;
    src.dpi.step_dpi = dst.dpi.step_dpi;
    unsigned wm = a->dev.snap.base.active_work_mode;
    if (d->dirty && (d->pid != a->dev.paired_pid || (kc_draft_difference(&d->edit, &src, wm) & d->dirty))) {
        kc_gui_set_status(a, L"Apply or discard the pending changes on this profile before restoring.");
        return;
    }
    kc_recovery_plan plan = compare_with(a, imp);
    unsigned ticked = plan.differs & preferred;
    if (!kc_recovery_keeps_left_click(imp, &live, ticked, a->library.left_click_lock)) ticked &= ~(unsigned)KC_PART_BUTTONS;
    int answer = compare_import(a, imp, &live, &plan, &ticked);
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    ticked &= plan.differs;
    if (active(a) != d || a->busy || refresh_required || b->profile_current != live.base.profile_current || !ticked) return;
    if (answer == IMPORT_STAGE) {
        stage_settings(a, &src, &dst, ticked & KC_ALL_SECTIONS);
        remember(a);
        kc_gui_sync_all_tabs(a);
        kc_gui_switch_tab(a, KC_HOME);
        review(a);
        return;
    }
    if (answer != IMPORT_RESTORE) return;
    if (!kc_recovery_keeps_left_click(imp, &live, ticked, a->library.left_click_lock)) {
        kc_pop_message(a->hwnd,
                       a->library.left_click_lock
                           ? L"The ticked buttons would replace the protected left click. Untick the left button, or turn "
                             L"off left click protection on the Buttons page first."
                           : L"The ticked buttons would leave the mouse without a left click. Tick a button that keeps it.",
                       L"Left click has to stay", MB_OK | MB_ICONWARNING);
        return;
    }
    if ((ticked & DEBOUNCE_EDIT) && !kc_confirm_low_debounce(a->hwnd, src.debounce)) return;
    wchar_t title[64];
    swprintf(title, 64, L"Restore to Profile %u?", live.base.profile_current + 1u);
    if (!kc_pop_confirm(a->hwnd, KC_TONE_WARN, title,
                        L"The ticked settings on the mouse are replaced. A backup is saved first, and writing stops at the "
                        L"first setting the mouse does not confirm.",
                        L"Restore", L"Cancel") ||
        active(a) != d || a->busy || refresh_required || b->profile_current != live.base.profile_current) return;
    /* A global debounce write can reset the per-button values, so the file's values are checked after it. */
    if ((ticked & DEBOUNCE_EDIT) && (plan.in_file & plan.supported & KC_PART_KEY_DEBOUNCE) &&
        !(plan.differs & KC_PART_KEY_DEBOUNCE)) ticked |= KC_PART_KEY_DEBOUNCE;
    stage_settings(a, &src, &dst, ticked & KC_ALL_SECTIONS);
    if (!kc_studio_save(a)) {
        kc_gui_set_status(a, L"The restore could not be recorded on this PC, so nothing was written.");
        return;
    }
    if (imp != &restore_from) restore_from = *imp;
    restore_before = live;
    restoring = true;
    memset(journal.value, 0, sizeof(journal.value));
    for (unsigned i = 0; i < KC_PARTS; i++)
        if (ticked & (1u << i)) part_value(a, &restore_from, i, journal.value[i], PART_TEXT);
    kc_gui_sync_all_tabs(a);
    start_batch(a, ticked);
}

void kc_studio_import(kc_gui_app_t *a, const kc_m7_profile_snapshot_t *imp) {
    open_restore(a, imp, ~0u);
}
static kc_table_row activity[16];
/* Put a new line at the top of the session log. */
static kc_table_row *log_line(void) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    memmove(activity + 1, activity, sizeof(activity) - sizeof(activity[0]));
    memset(activity, 0, sizeof(activity[0]));
    swprintf(activity[0].cell[0], ARRAYSIZE(activity[0].cell[0]), L"%02u:%02u:%02u", t.wHour, t.wMinute, t.wSecond);
    return activity;
}
void kc_studio_rule_result(unsigned requested, unsigned observed) {
    if (requested >= KC_M7_MAX_PROFILES || observed > KC_M7_MAX_PROFILES) return;
    kc_table_row *line = log_line();
    swprintf(line->cell[1], ARRAYSIZE(line->cell[1]), L"Auto-Switch to Profile %u", requested + 1);
    if (!observed)
        wcscpy(line->cell[2], L"No profile reading");
    else if (observed == requested + 1)
        wcscpy(line->cell[2], L"Confirmed");
    else
        swprintf(line->cell[2], ARRAYSIZE(line->cell[2]), L"Mouse reports Profile %u", observed);
    if (observed != requested + 1) line->flags = KC_ROW_WARN;
}
void kc_studio_rule(kc_gui_app_t *a, unsigned rule, unsigned slot) {
    if (slot >= KC_M7_MAX_PROFILES || rule > KC_M7_MAX_APP_RULES) return;
    wchar_t appname[64] = L"Fallback";
    if (rule) {
        if (rule > a->library.assist.rule_count) return;
        kc_gui_utf8_to_wide(a->library.assist.rules[rule - 1].exe_name, appname, 64);
    }
    kc_table_row *line = log_line();
    swprintf(line->cell[1], ARRAYSIZE(line->cell[1]), L"Rule: %.40ls", appname);
    swprintf(line->cell[2], ARRAYSIZE(line->cell[2]), L"Requested Profile %u", slot + 1);
    wchar_t status[128];
    swprintf(status, 128, L"%.48ls requested Profile %u", appname, slot + 1);
    kc_gui_set_status(a, status);
}
static void log_operation(const kc_gui_job_result_t *r) {
    const wchar_t *kind = L"Device operation";
    switch (r->kind) {
    case KC_JOB_SET_ANGLE: kind = L"Angle"; break;
    case KC_JOB_SET_DEBOUNCE: kind = L"Debounce"; break;
    case KC_JOB_SET_PERKEY_DEB: kind = L"Button debounce"; break;
    case KC_JOB_SET_SLEEP: kind = L"Sleep timer"; break;
    case KC_JOB_SET_PAIR_KEYS: kind = L"Pairing keys"; break;
    case KC_JOB_SET_KEY: kind = L"Button assignment"; break;
    case KC_JOB_READ_MACRO: kind = L"Read macro"; break;
    case KC_JOB_RESET: kind = L"Reset"; break;
    case KC_JOB_RA_APPLY: kind = L"RawAccel"; break;
    case KC_JOB_RA_RESET: kind = L"Reset RawAccel"; break;
    case KC_JOB_SET_DYN_DPI: kind = L"Dynamic DPI"; break;
    case KC_JOB_SET_SCROLL_GUARD: kind = L"Scroll guard"; break;
    case KC_JOB_SET_WIRELESS_ENH: kind = L"Wireless mode"; break;
    case KC_JOB_SET_INDICATION: kind = L"Battery indicator"; break;
    case KC_JOB_READ_ALL:
        kind = L"Refresh";
        break;
    case KC_JOB_SET_DPI:
        kind = L"DPI";
        break;
    case KC_JOB_SET_POLLING:
        kind = L"Polling rate";
        break;
    case KC_JOB_SET_SENSOR:
        kind = L"Sensor";
        break;
    case KC_JOB_SWITCH_PROFILE:
        kind = L"Switch profile";
        break;
    case KC_JOB_WRITE_MACRO:
        kind = L"Macro write";
        break;
    default:
        break;
    }
    kc_table_row *line = log_line();
    wcscpy(line->cell[1], kind);
    if (r->status != KC_HID_OK) {
        swprintf(line->cell[2], ARRAYSIZE(line->cell[2]), L"Failed: %.60ls", kc_hid_status_text_w(r->status));
        line->flags = KC_ROW_WARN;
    } else if (r->has_state && r->state.online) {
        swprintf(line->cell[2], ARRAYSIZE(line->cell[2]), L"Done on Profile %u",
                 r->state.snap.base.profile_current + 1u);
    } else {
        wcscpy(line->cell[2], L"Done");
    }
}

static kc_trial_target trial_target(const kc_m7_full_state_t *s) {
    kc_trial_target t = {0};
    memcpy(t.serial, s->usb_serial, sizeof(t.serial));
    memcpy(t.revision, s->mouse_fw, sizeof(t.revision));
    t.vid = s->paired_vid;
    t.pid = s->paired_pid;
    t.link = s->link;
    t.protocol = s->proto;
    t.firmware = s->dev_info.version;
    t.mode = s->snap.base.active_work_mode;
    t.profile = s->snap.base.profile_current;
    return t;
}

/* Only add model, firmware and link combinations after physical recovery tests. */
static bool qualified(const kc_m7_full_state_t *s) {
    static const struct { unsigned pid, protocol; const char *revision; } tested[] = {
        {0, 0, NULL}
    };
    if (!s->online || s->link != KC_LINK_USB || !s->usb_serial[0] || s->usb_serial[127] ||
        !s->paired_connected || !s->mouse_fw[0] || s->mouse_fw[23]) return false;
    for (unsigned i = 0; tested[i].revision; ++i)
        if (s->paired_pid == tested[i].pid && (unsigned)s->proto == tested[i].protocol &&
            !strcmp(s->mouse_fw, tested[i].revision)) return true;
    return false;
}

static kc_trial_reading trial_read(const kc_gui_app_t *a) {
    kc_trial_target target = trial_target(&a->dev);
    return qualified(&a->dev) ? kc_trial_check(&trial, &target, &a->dev.snap.base.dpi)
                              : KC_TRIAL_UNCERTAIN;
}

static void trial_controls(kc_gui_app_t *a) {
    if (!preview_window) return;
    bool live = trial_phase == TRIAL_LIVE;
    bool idle = trial_phase == TRIAL_IDLE;
    SetDlgItemTextW(preview_window, 1, live ? L"Keep DPI" : L"Try for 15 seconds");
    EnableWindow(GetDlgItem(preview_window, 1), live ||
                 (idle && !trial.pending && !trial_damaged && qualified(&a->dev)));
    SetDlgItemTextW(preview_window, 2, live ? L"Revert now" : L"Close");
    EnableWindow(GetDlgItem(preview_window, 2), idle || live);
    InvalidateRect(preview_window, NULL, FALSE);
}

static void end_trial(kc_gui_app_t *a, bool resolved, const wchar_t *message) {
    KillTimer(a->hwnd, KC_TRIAL_TIMER);
    trial_phase = TRIAL_IDLE;
    if (resolved) {
        kc_trial_record empty = {0};
        empty.version = 1;
        if (kc_data_save(TRIAL_FILE, &empty, sizeof(empty))) trial = empty;
        else message = L"Verified DPI. Recovery record could not be cleared. Refresh before continuing.";
    }
    EnableWindow(a->hwnd, TRUE);
    if (preview_window) SetWindowTextW(preview_window, L"Sensitivity preview");
    trial_controls(a);
    kc_gui_set_status(a, message);
}

static void write_trial(kc_gui_app_t *a, bool revert) {
    if (trial_read(a) != (revert ? KC_TRIAL_PROPOSED : KC_TRIAL_ORIGINAL)) {
        end_trial(a, false, L"Mouse or DPI changed. Refresh to review the interrupted trial.");
        return;
    }
    kc_gui_job_t j = {0};
    j.kind = KC_JOB_SET_DPI;
    j.trial = true;
    j.dpi = revert ? trial.original : trial.proposed;
    j.bool_arg = a->dev.features.dpi_separate_support;
    j.fw_ver = a->dev.dev_info.version;
    trial_phase = revert ? TRIAL_REVERT : TRIAL_START;
    KillTimer(a->hwnd, KC_TRIAL_TIMER);
    trial_controls(a);
    if (!kc_gui_enqueue_job(a, &j, revert ? L"Restoring original DPI..." : L"Verifying trial DPI..."))
        end_trial(a, !revert, L"Trial paused. Refresh to verify the connected mouse.");
}

static void start_trial(kc_gui_app_t *a) {
    if (trial_phase != TRIAL_IDLE || trial.pending || trial_damaged || !qualified(&a->dev) ||
        !active(a) || a->busy || batch->running || refresh_required || *needs_review(a)) return;
    kc_trial_target t = trial_target(&a->dev);
    kc_trial_record next = {0};
    kc_m7_dpi_config_t proposed = a->dpi_draft;
    proposed.active_stage[t.mode] = a->selected_dpi_stage;
    proposed.stage_y[t.mode] = a->selected_dpi_stage;
    if (!kc_trial_begin(&next, &t, &a->dev.snap.base.dpi, &proposed)) {
        kc_gui_set_status(a, L"Select a different valid DPI. Stages must increase in order.");
        return;
    }
    if (!kc_studio_save(a) || !kc_data_save(TRIAL_FILE, &next, sizeof(next))) {
        kc_gui_set_status(a, L"Cannot save recovery data. No DPI change made.");
        return;
    }
    trial = next;
    EnableWindow(a->hwnd, FALSE);
    write_trial(a, false);
}

void kc_trial_tick(kc_gui_app_t *a) {
    if (trial_phase != TRIAL_LIVE) return;
    unsigned left = kc_trial_seconds(trial_deadline, GetTickCount64());
    if (!left || !preview_window) {
        write_trial(a, true);
        return;
    }
    wchar_t title[96];
    swprintf(title, 96, L"Temporary DPI  ·  Reverting in %u s", left);
    SetWindowTextW(preview_window, title);
}

bool kc_trial_can_close(kc_gui_app_t *a) {
    if (trial_phase == TRIAL_IDLE) return true;
    if (trial_phase == TRIAL_LIVE) write_trial(a, true);
    return false;
}

static void trial_result(kc_gui_app_t *a, const kc_gui_job_result_t *r) {
    trial_controls(a);
    if (trial_damaged) {
        kc_gui_set_status(a, L"Damaged dpi-trial-v1.bin. Check mouse DPI manually before removing the record.");
        return;
    }
    if (!trial.pending) return;
    kc_trial_reading reading = r->status == KC_HID_OK && r->has_state && !a->pending_hotplug_refresh
                                   ? trial_read(a) : KC_TRIAL_UNCERTAIN;
    kc_trial_action action = kc_trial_decide(trial_phase, reading);
    if (trial_phase == TRIAL_IDLE) {
        if (r->kind != KC_JOB_READ_ALL) return;
        if (action == TRIAL_FINISH) {
            end_trial(a, true, L"Interrupted trial checked. Original DPI is active.");
        } else if (action == TRIAL_ASK) {
            /* A reconnect refreshes the mouse again while this question is still open. */
            static bool asking;
            if (asking) return;
            asking = true;
            bool restore = kc_pop_confirm(
                a->hwnd, KC_TONE_WARN, L"Restore your original DPI?",
                L"A 15-second DPI trial was interrupted, so the test value is still active on this mouse and profile.",
                L"Restore DPI", L"Not now");
            asking = false;
            if (restore && !a->busy && trial_phase == TRIAL_IDLE) write_trial(a, true);
        } else kc_gui_set_status(a, L"Unresolved DPI trial. Connect the original mouse and profile, then refresh.");
        return;
    }
    if (action == TRIAL_FINISH) {
        end_trial(a, true, L"Original DPI verified.");
    } else if (action == TRIAL_PAUSE) {
        end_trial(a, false, L"Unable to verify DPI. Refresh to review recovery.");
    } else if (action == TRIAL_ACCEPT) {
        end_trial(a, true, L"Tested DPI kept and verified.");
    } else if (action == TRIAL_COUNTDOWN) {
        trial_phase = TRIAL_LIVE;
        trial_deadline = GetTickCount64() + 15000;
        trial_controls(a);
        if (!SetTimer(a->hwnd, KC_TRIAL_TIMER, 200, NULL)) write_trial(a, true);
        else kc_trial_tick(a);
    }
}

bool kc_trial_dialog_message(MSG *msg) {
    if (!preview_window || (msg->hwnd != preview_window && !IsChild(preview_window, msg->hwnd)))
        return false;
    if (msg->message == WM_KEYDOWN && msg->wParam == VK_ESCAPE) {
        SendMessageW(preview_window, WM_CLOSE, 0, 0);
        return true;
    }
    return IsDialogMessageW(preview_window, msg) != FALSE;
}

/* Sensitivity preview layout in 96-DPI units. */
enum { PV_W = 540, PV_CARD = 178, PV_NOTE = 44, PV_BTN = 34 };

static void preview_layout(kc_gui_app_t *a, HWND h, HWND center) {
    int y = KC_POP_HEADER + PV_CARD + 12 + PV_NOTE + 10;
    static const int left[] = {PV_W - KC_POP_PAD - 112 - 8 - 164, PV_W - KC_POP_PAD - 112}, width[] = {164, 112};
    kc_pop_frame_attach(h, a->dpi);
    for (int i = 0; i < 2; i++) {
        HWND button = GetDlgItem(h, i + 1);
        SendMessageW(button, WM_SETFONT, (WPARAM)kc_pop_font(a->dpi, KC_FONT_UI), TRUE);
        SetWindowPos(button, NULL, kc_scale(a, left[i]), kc_scale(a, y), kc_scale(a, width[i]), kc_scale(a, PV_BTN),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    int w = kc_scale(a, PV_W), height = kc_scale(a, y + PV_BTN + KC_POP_PAD);
    if (center)
        kc_pop_center(h, center, w, height);
    else
        SetWindowPos(h, NULL, 0, 0, w, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(h, NULL, FALSE);
}
void kc_studio_dpi_changed(kc_gui_app_t *a) {
    if (preview_window) preview_layout(a, preview_window, NULL);
}

static void preview_draw(kc_gui_app_t *a, HDC dc, void *state) {
    HWND h = preview_window;
    const kc_gui_theme_t *t = &a->theme;
    const kc_gui_card_t card = *(const kc_gui_card_t *)state;
    RECT c;
    GetClientRect(h, &c);
    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(h, &pt);
    int left = card.rc.left + kc_scale(a, 18), right = card.rc.right - kc_scale(a, 18), span = right - left;
    int x = pt.x - left;
    /* At rest the bars show the full ratio. Over the card they follow the pointer. */
    if (x > span || !PtInRect(&card.rc, pt)) x = span;
    if (x < 0) x = 0;
    unsigned dpi[2] = {
        a->dev.online ? dpi_value(&a->dev.snap.base.dpi, a->dev.snap.base.active_work_mode) : 0,
        a->selected_dpi_stage < KC_M7_MAX_DPI_STAGES ? a->dpi_draft.values[a->selected_dpi_stage] : 0};
    unsigned peak = dpi[0] > dpi[1] ? dpi[0] : dpi[1];
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ old = SelectObject(dc, kc_pop_font(a->dpi, KC_FONT_UI));
    for (int i = 0; i < 2; i++) {
        int y = card.rc.top + kc_scale(a, 50 + i * 62), bar = kc_scale(a, 10);
        RECT line = {left, y, right, y + kc_scale(a, 22)};
        wchar_t value[32] = L"Not connected";
        if (dpi[i]) swprintf(value, 32, L"%u DPI", dpi[i]);
        SelectObject(dc, kc_pop_font(a->dpi, KC_FONT_UI));
        SetTextColor(dc, t->text_secondary);
        DrawTextW(dc, i ? L"Selected draft stage" : L"On the mouse now", -1, &line, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        SelectObject(dc, kc_pop_font(a->dpi, KC_FONT_BOLD));
        SetTextColor(dc, dpi[i] ? t->text_primary : t->text_muted);
        DrawTextW(dc, value, -1, &line, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        RECT track = {left, y + kc_scale(a, 28), right, y + kc_scale(a, 28) + bar};
        kc_pop_fill_round(dc, &track, bar / 2, t->bg_card, t->bg_card_alt, t->bg_card_alt);
        track.right = left + (peak ? MulDiv(x, (int)dpi[i], (int)peak) : 0);
        COLORREF ink = i ? t->accent : kc_theme_second_accent(t);
        if (track.right - track.left >= bar) kc_pop_fill_round(dc, &track, bar / 2, t->bg_card, ink, ink);
    }
    bool warn = trial_damaged || trial.pending || trial_phase != TRIAL_IDLE;
    RECT note = {kc_scale(a, KC_POP_PAD + 4), card.rc.bottom + kc_scale(a, 12), c.right - kc_scale(a, KC_POP_PAD + 4), 0};
    note.bottom = note.top + kc_scale(a, PV_NOTE);
    SelectObject(dc, kc_pop_font(a->dpi, KC_FONT_UI));
    SetTextColor(dc, warn ? t->warning : t->text_secondary);
    DrawTextW(dc,
              trial_damaged ? L"The saved trial record is damaged. Check the DPI on your mouse before testing again." :
              trial_phase != TRIAL_IDLE ? L"The mouse is using the test DPI. Keep it, or it goes back to your original DPI." :
              trial.pending ? L"A trial was interrupted. Connect the original mouse and profile, then refresh to restore it." :
              qualified(&a->dev) ? L"Try writes your draft stages for 15 seconds, then restores the original DPI." :
              L"Trying a DPI on the mouse is only available for wired models with verified recovery.",
              -1, &note, DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, old);
}

static LRESULT CALLBACK preview_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CREATE) {
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW *)lp)->lpCreateParams);
        return 0;
    }
    kc_gui_app_t *a = (kc_gui_app_t *)GetWindowLongPtrW(h, GWLP_USERDATA);
    LRESULT out = 0;
    if (!a) return DefWindowProcW(h, msg, wp, lp);
    if (msg == WM_DESTROY) preview_window = NULL;
    if (kc_pop_is_frame(h) && kc_pop_frame_message(h, msg, wp, lp, &out)) return out;
    if (msg == WM_COMMAND && LOWORD(wp) == 1) {
        if (trial_phase == TRIAL_LIVE) {
            if (GetTickCount64() >= trial_deadline) write_trial(a, true);
            else {
                kc_gui_job_t j = {0};
                j.kind = KC_JOB_READ_ALL;
                if (kc_gui_enqueue_job(a, &j, L"Verifying DPI before keeping...")) {
                    trial_phase = TRIAL_KEEP;
                    trial_controls(a);
                }
            }
        } else start_trial(a);
        return 0;
    }
    if (msg == WM_CLOSE || (msg == WM_KEYDOWN && wp == VK_ESCAPE) ||
        (msg == WM_COMMAND && LOWORD(wp) == 2)) {
        if (kc_trial_can_close(a)) DestroyWindow(h);
        return 0;
    }
    if (msg == WM_DRAWITEM && kc_theme_draw_button(a, (const DRAWITEMSTRUCT *)lp)) return TRUE;
    if (msg == WM_DPICHANGED) return 0; /* Sized with the main window. */
    if (msg == WM_MOUSEMOVE || msg == WM_MOUSELEAVE) {
        TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, h, 0};
        if (msg == WM_MOUSEMOVE) TrackMouseEvent(&track);
        RECT bars = {0, kc_scale(a, KC_POP_HEADER), kc_scale(a, PV_W), kc_scale(a, KC_POP_HEADER + PV_CARD)};
        InvalidateRect(h, &bars, FALSE);
        return 0;
    }
    if (msg == WM_PAINT) {
        kc_gui_card_t card = kc_dialog_card(a, KC_POP_PAD, KC_POP_HEADER, PV_W - 2 * KC_POP_PAD, PV_CARD,
                                            L"Pointer travel", L"Move the pointer across this card");
        kc_dialog_paint_with(a, h, KC_GLYPH_SPEED, L"See how far the pointer travels at each DPI", &card, 1,
                             preview_draw, &card);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void show_preview(kc_gui_app_t *a) {
    if (preview_window) {
        SetForegroundWindow(preview_window);
        return;
    }
    WNDCLASSW cls = {0};
    cls.hInstance = a->hinst;
    cls.lpszClassName = L"KcSensitivityPreview";
    cls.hCursor = LoadCursorW(NULL, IDC_CROSS);
    cls.lpfnWndProc = preview_proc;
    RegisterClassW(&cls);
    HWND h = CreateWindowExW(0, cls.lpszClassName, L"Sensitivity preview",
                             WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, 0, 0, 10, 10, a->hwnd, NULL, a->hinst, a);
    if (!h) return;
    preview_window = h;
    kc_dialog_button(a, h, L"", 0, 0, 10, 10, 1, KC_BTN_PRIMARY);
    kc_dialog_button(a, h, L"", 0, 0, 10, 10, 2, KC_BTN_SECONDARY);
    trial_controls(a);
    preview_layout(a, h, a->hwnd);
    ShowWindow(h, SW_SHOW);
    SetFocus(GetDlgItem(h, IsWindowEnabled(GetDlgItem(h, 1)) ? 1 : 2));
}

static void show_activity(kc_gui_app_t *a) {
    int count = 0;
    bool failed = false;
    while (count < (int)ARRAYSIZE(activity) && activity[count].cell[0][0]) failed |= activity[count++].flags != 0;
    if (!count) {
        kc_pop_message(a->hwnd, L"Reads, writes and Auto-Switch actions are listed here while the app is open.",
                       L"No device activity yet", MB_OK | MB_ICONINFORMATION);
        return;
    }
    kc_table_dialog table = {0};
    table.title = L"Device activity";
    table.subtitle = L"The last 16 operations since the app was opened";
    table.heading = L"Recent operations";
    table.note = failed ? L"After a failed write, refresh the mouse and review pending changes before you try again." : NULL;
    table.glyph = KC_GLYPH_HISTORY;
    table.width = 600;
    table.columns = 3;
    table.column[0] = L"Time";
    table.column[1] = L"Operation";
    table.column[2] = L"Result";
    table.share[0] = 18;
    table.share[1] = 40;
    kc_table_row rows[ARRAYSIZE(activity)]; /* New entries can arrive while the list is open. */
    memcpy(rows, activity, sizeof(rows));
    table.rows = rows;
    table.count = count;
    (void)kc_dialog_table(a, &table);
}

void kc_studio_report(kc_gui_app_t *a, int which) {
    static kc_m7_profile_snapshot_t copy;
    static bool copied;
    if (which == 15) {
        show_preview(a);
    } else if (which == 16) {
        kc_aim_history_show(a);
    } else if (which == 17) {
        show_activity(a);
    } else if (which == 18) {
        kc_pop_message(a->hwnd,
                       a->sensor_draft.fps20k
                           ? L"20K FPS is on. It tracks fast flicks best but uses more battery, so switch to Standard "
                             L"mode for longer wireless sessions.\n\nIf the pointer moves while you lift the mouse, "
                             L"lower the lift-off distance."
                           : L"Standard mode is on and saves battery. If tracking feels off during fast flicks, try 20K "
                             L"FPS where your mouse supports it.\n\nIf the pointer moves while you lift the mouse, "
                             L"lower the lift-off distance.",
                       L"Sensor recommendations", MB_OK | MB_ICONINFORMATION);
    } else if (which == 19) {
        kc_gui_switch_tab(a, 3);
        SendMessageW(a->hwnd, WM_COMMAND, IDC_SEG_T4_STEPS, 0);
        kc_gui_macro_action(a, 'P');
    } else if (which == 20 && active(a)) {
        if (copied && copy.base.profile_current != a->dev.snap.base.profile_current) {
            open_restore(a, &copy, KC_ALL_SECTIONS);
            copied = false;
            return;
        }
        copy = a->dev.snap;
        kc_studio_stamp(&copy, &a->dev);
        copied = true;
        kc_gui_set_status(
            a, L"Profile copied. Select the destination and choose Duplicate profile settings again.");
    } else if (which == 21 && active(a)) {
        wchar_t path[MAX_PATH], name[64];
        swprintf(name, 64, L"before-P%u-mode%u.json", a->dev.snap.base.profile_current + 1u,
                 (unsigned)a->dev.snap.base.active_work_mode);
        if (!data_path(path, name)) return;
        FILE *f = _wfopen(path, L"rb");
        if (!f) {
            kc_gui_set_status(a, L"No backup found for this profile and connection.");
            return;
        }
        const size_t cap = 256 * 1024;
        char *buf = malloc(cap + 1);
        size_t n = buf ? fread(buf, 1, cap + 1, f) : 0;
        fclose(f);
        static kc_m7_profile_snapshot_t restore;
        bool ok = n && n <= cap && kc_m7_profile_from_json(buf, n, &restore);
        free(buf);
        if (!ok) {
            kc_gui_set_status(a, L"Could not read the backup.");
            return;
        }
        open_restore(a, &restore, ~0u);
    } else if (which == LAST_APPLY) {
        show_last_apply(a);
    } else if (which == RETRY_RESTORE) {
        if (restoring) open_restore(a, &restore_from, kc_batch_left(batch));
    } else if (which == 22) {
        memset(activity, 0, sizeof(activity));
        kc_gui_set_status(a, L"Session log cleared.");
    } else
        kc_gui_set_status(a, L"Connect the mouse to manage profiles.");
}

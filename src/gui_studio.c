#include "gui_studio.h"
#include "gui_dialogs.h"
#include "gui_sidebar.h"
#include "settings_win.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "gui_drafts.h"
#include "gui_trial.h"
#define TRIAL_FILE L"dpi-trial-v1.bin"
static HWND preview_window;
static kc_trial_record trial;
static bool trial_damaged;
static uint64_t trial_deadline;
static kc_trial_phase trial_phase;
static void trial_result(kc_gui_app_t *a, const kc_gui_job_result_t *r);
static kc_trial_reading trial_read(const kc_gui_app_t *a);
enum { TILES = 9, SPACES = 8 };
typedef struct {
    wchar_t name[32];
    unsigned char order[TILES], profile;
    unsigned hidden, size, shortcut;
} workspace;
typedef struct {
    unsigned version, count, current, startup, last, theme, accent, solid, still;
    int subtabs[7];
    workspace spaces[SPACES];
} preferences;
static preferences ui;
static const wchar_t *const names[TILES] = {L"Sensitivity",  L"Sensor",  L"Buttons",
                                            L"Macros",       L"Aim Lab", L"Auto-Switch",
                                            L"Cross-Screen", L"Tools",   L"Battery"};
static bool ready;
static void log_operation(const kc_gui_job_result_t *r);
static int hover = -1;
static LRESULT CALLBACK tile_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
static void appearance(kc_gui_app_t *a);
static workspace *current(void) { return &ui.spaces[ui.current]; }

typedef kc_studio_settings settings;
typedef struct {
    unsigned dirty, conflicts;
    uint16_t pid;
    settings original, edit;
    FILETIME modified;
} draft;
static struct {
    unsigned version;
    draft slot[KC_M7_MAX_PROFILES][3];
} book;
static unsigned batch, waiting;
static bool backup_pending, refresh_required;
static settings approved;
static bool uncertain[KC_M7_MAX_PROFILES][3], blocked, book_changed;
static int target_slot, target_mode;

static bool data_path(wchar_t path[MAX_PATH], const wchar_t *file) {
    if (!kc_batt_history_get_path_win(path, MAX_PATH, true)) return false;
    wchar_t *slash = wcsrchr(path, L'\\');
    if (!slash || (size_t)(slash - path) + wcslen(file) + 2 > MAX_PATH) return false;
    wcscpy(slash + 1, file);
    return true;
}

/* Versioned local cache. Reject truncated, incompatible or damaged records. */
static bool archive(const wchar_t *name, void *value, DWORD size, bool save) {
    wchar_t path[MAX_PATH];
    if (!data_path(path, name)) return false;
    unsigned char *buf = calloc(1, (size_t)size + 5);
    if (!buf) return false;
    bool ok = false;
    if (save)
        memcpy(buf, value, size);
    else {
        HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) {
            DWORD e = GetLastError();
            free(buf);
            return e == ERROR_FILE_NOT_FOUND;
        }
        DWORD got = 0;
        BOOL read = ReadFile(f, buf, size + 5, &got, NULL);
        CloseHandle(f);
        if (!read || got != size + 4 || memcmp(buf, value, sizeof(unsigned))) {
            free(buf);
            return false;
        }
    }
    unsigned sum = 1;
    for (DWORD i = 0; i < size; i++)
        sum = sum * 33u + buf[i];
    if (save) {
        memcpy(buf + size, &sum, 4);
        ok = kc_write_file_atomic_w(path, (const char *)buf, size + 4);
    } else if (!memcmp(buf + size, &sum, 4)) {
        memcpy(value, buf, size);
        ok = true;
    }
    free(buf);
    return ok;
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
static void copy_sections(settings *to, const settings *from, unsigned mask) {
    if (mask & 1) to->dpi = from->dpi;
    if (mask & 2) to->poll = from->poll;
    if (mask & SENSOR_EDIT) {
        int8_t angle = to->sensor.angle;
        to->sensor = from->sensor;
        to->sensor.angle = angle;
    }
    if (mask & DEBOUNCE_EDIT) to->debounce = from->debounce;
    if (mask & SLEEP_EDIT) to->sleep = from->sleep;
    if (mask & ANGLE_EDIT) to->sensor.angle = from->sensor.angle;
}

void kc_studio_capture(kc_gui_app_t *a) {
    draft *d = active(a);
    if (!d || a->suppressing_sync || (d->dirty && d->pid != a->dev.paired_pid)) return;
    settings now = snapshot(&a->dev.snap.base);
    settings edit = {a->dpi_draft, a->poll_draft, a->sensor_draft, a->debounce_draft, a->sleep_draft};
    unsigned mode = a->dev.snap.base.active_work_mode;
    unsigned dirty = kc_draft_difference(&now, &edit, mode);
    if (!dirty && !d->dirty) return;
    if (dirty == d->dirty && !(kc_draft_difference(&d->edit, &edit, mode) & dirty)) return;
    copy_sections(&d->original, &now, dirty & ~d->dirty);
    d->edit = edit;
    d->pid = a->dev.paired_pid;
    d->dirty = dirty;
    d->conflicts &= dirty;
    GetSystemTimeAsFileTime(&d->modified);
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
    if (result->status == KC_HID_OK && sent->guarded && sent->kind == result->kind) {
        unsigned bit = section(result->kind);
        settings submitted = requested_values(sent);
        if (!(kc_draft_difference(&d->edit, &submitted, a->dev.snap.base.active_work_mode) & bit))
            d->dirty &= ~bit;
        else
            copy_sections(&d->original, &fresh, bit);
    }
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
    copy_sections(&fresh, &d->edit, d->dirty);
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
    if ((trial.pending || trial_damaged) && !job->trial && (job->kind == KC_JOB_SET_DPI || job->kind == KC_JOB_APPLY_SNAPSHOT || job->kind == KC_JOB_RESET))
        return false;
    unsigned mask = section(job->kind);
    bool switching = job->kind == KC_JOB_SWITCH_PROFILE;
    if (switching && (job->u8_arg >= KC_M7_MAX_PROFILES || job->u8_arg >= a->dev.snap.base.profile_count))
        return false;
    bool extra = switching || job->kind == KC_JOB_RESET || job->kind == KC_JOB_SET_KEY || job->kind == KC_JOB_WRITE_MACRO ||
                 job->kind == KC_JOB_SET_PERKEY_DEB || job->kind == KC_JOB_SET_PAIR_KEYS ||
                 job->kind == KC_JOB_SET_SCROLL_GUARD || job->kind == KC_JOB_SET_WIRELESS_ENH ||
                 job->kind == KC_JOB_SET_INDICATION || job->kind == KC_JOB_SET_DYN_DPI;
    if (!mask && !extra && job->kind != KC_JOB_APPLY_SNAPSHOT) return true;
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
    job->backup = !switching && (job->trial ? trial_phase == TRIAL_START : (!waiting || backup_pending));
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
    if (j->kind==KC_JOB_APPLY_SNAPSHOT) {
        if (s->proto != KC_PROTO_4K && s->proto != KC_PROTO_8K_NORDIC &&
            (j->baseline.source_mapping_unavailable || s->snap.source_mapping_unavailable)) return false;
        if (!verify) {
            if (s->proto != KC_PROTO_4K && s->proto != KC_PROTO_8K_NORDIC &&
                !kc_profile_bindings_match(&j->baseline,&s->snap)) return false;
            if (j->features.debounce_support &&
                memcmp(j->expected.key_debounce_ms, s->snap.base.key_debounce_ms, 5)) return false;
            if (j->features.pair_key_support && j->snap.pair_keys.mask &&
                (s->snap.pair_keys.mask != j->baseline.pair_keys.mask ||
                 s->snap.pair_keys.hold_sec != j->baseline.pair_keys.hold_sec)) return false;
            for (unsigned i=0;i<KC_M7_BUTTON_COUNT;i++)
                if (s->snap.keys[i].fun_type==KC_M7_FUN_MACRO && !s->snap.has_macro[i]) return false;
        } else {
            if (s->proto != KC_PROTO_4K && s->proto != KC_PROTO_8K_NORDIC &&
                !kc_profile_bindings_match(&j->snap, &s->snap)) return false;
            if (j->features.debounce_support &&
                memcmp(j->snap.base.key_debounce_ms, s->snap.base.key_debounce_ms, 5)) return false;
            if (j->features.pair_key_support && j->snap.pair_keys.mask &&
                (s->snap.pair_keys.mask != j->snap.pair_keys.mask ||
                 s->snap.pair_keys.hold_sec != j->snap.pair_keys.hold_sec)) return false;
            expected=snapshot(&j->snap.base);
            uint8_t wm=s->snap.base.active_work_mode;
            kc_m7_sort_dpi_stages(&expected.dpi,wm);
            if (j->features.report_rate_separate_support) {
                kc_m7_sort_polling_stages(&expected.poll,0,true);
                kc_m7_sort_polling_stages(&expected.poll,1,true);
            } else kc_m7_sort_polling_stages(&expected.poll,wm,false);
            if (!j->features.angle_support) expected.sensor.angle=got.sensor.angle;
        }
        return !kc_draft_difference(&got,&expected,s->snap.base.active_work_mode);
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
        copy_sections(&expected, &requested, section(j->kind));
    }
    return !(kc_draft_difference(&expected, &got, j->expected.active_work_mode) & section(j->kind));
}

static void dispatch(kc_gui_app_t *a) {
    draft *d = active(a);
    if (!d || a->busy || a->pending_hotplug_refresh || a->dev.snap.base.profile_current != target_slot ||
        a->dev.snap.base.active_work_mode != target_mode) {
        batch = waiting = 0;
        kc_gui_set_status(a, L"Apply stopped. Refresh and review remaining drafts.");
        return;
    }
    if ((batch & kc_draft_difference(&d->edit, &approved, (unsigned)target_mode)) || (d->conflicts & batch)) {
        batch = waiting = 0;
        kc_gui_set_status(a, L"Pending values changed. Review before continuing.");
        return;
    }
    batch &= d->dirty;
    if (!batch) return;
    waiting = batch & (0u - batch);
    batch &= ~waiting;
    kc_gui_job_t j = {0};
    if (waiting == 1) {
        j.kind = KC_JOB_SET_DPI;
        j.dpi = d->edit.dpi;
        j.bool_arg = a->dev.features.dpi_separate_support;
        j.fw_ver = a->dev.dev_info.version;
    } else if (waiting == 2) {
        j.kind = KC_JOB_SET_POLLING;
        j.poll = d->edit.poll;
        j.bool_arg = a->dev.features.report_rate_separate_support;
    } else if (waiting == ANGLE_EDIT) {
        j.kind = KC_JOB_SET_ANGLE;
        j.i8_arg = d->edit.sensor.angle;
        j.bool_arg = j.i8_arg != 0;
        j.features = a->dev.features;
    } else if (waiting == DEBOUNCE_EDIT) {
        j.kind = KC_JOB_SET_DEBOUNCE;
        j.u8_arg = d->edit.debounce;
    } else if (waiting == SLEEP_EDIT) {
        j.kind = KC_JOB_SET_SLEEP;
        j.u8_arg = d->edit.sleep;
    } else {
        j.kind = KC_JOB_SET_SENSOR;
        j.sensor = d->edit.sensor;
    }
    if (!kc_gui_enqueue_job(a, &j, L"Applying and verifying changes...")) batch = waiting = 0;
}
void kc_studio_next(kc_gui_app_t *a, const kc_gui_job_result_t *r) {
    log_operation(r);
    trial_result(a, r);
    if (waiting) {
        waiting = 0;
        backup_pending = false;
        if (r->status != KC_HID_OK || !r->has_state) batch = 0;
        if (batch) dispatch(a);
    }
    if (book_changed && !kc_studio_save(a))
        kc_gui_set_status(a, L"Draft file unavailable. Changes are in memory only.");
}

static HWND home(kc_gui_app_t *a, int id) { return GetDlgItem(a->tab_pages[KC_HOME], id); }
static bool validate_ui(void) {
    if (!ui.count || ui.count > SPACES || ui.current >= ui.count || ui.startup > 10 || ui.last > KC_HOME)
        return false;
    for (unsigned i = 0; i < ui.count; i++) {
        workspace *s = &ui.spaces[i];
        unsigned seen = 0;
        if (s->name[31] || s->profile > 5 || s->shortcut > 10 || s->size > 2) return false;
        for (int j = 0; j < TILES; j++) {
            if (s->order[j] >= TILES || (seen & (1u << s->order[j]))) return false;
            seen |= 1u << s->order[j];
        }
    }
    return true;
}

static void reset_order(workspace *s) {
    s->hidden = s->size = s->shortcut = 0;
    const unsigned char initial[TILES] = {0, 8, 2, 1, 5, 3, 4, 6, 7};
    memcpy(s->order, initial, sizeof(initial));
}
static void defaults(void) {
    memset(&ui, 0, sizeof(ui));
    ui.version = 3;
    ui.count = 3;
    wcscpy(ui.spaces[0].name, L"Everyday");
    wcscpy(ui.spaces[1].name, L"Gaming");
    wcscpy(ui.spaces[2].name, L"Productivity");
    for (int i = 0; i < 3; i++)
        reset_order(&ui.spaces[i]);
    ui.spaces[1].hidden = (1u << 6) | (1u << 7) | (1u << 3);
    ui.spaces[2].hidden = (1u << 1) | (1u << 4) | (1u << 0);
}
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
            ui.subtabs[i] = *values[i];
        else if (ui.subtabs[i] >= 0 && ui.subtabs[i] <= max_page[i])
            *values[i] = ui.subtabs[i];
    }
}
int kc_studio_start(kc_gui_app_t *a) {
    if (ui.startup == 1) {
        subpages(a, true);
        return (int)ui.last;
    }
    if (ui.startup == 2) {
        ui.current = 0;
        refresh_spaces(a);
    }
    return ui.startup >= 3 ? (int)ui.startup - 3 : KC_HOME;
}
bool kc_studio_save(kc_gui_app_t *a) {
    if (!ready) return true;
    kc_studio_capture(a);
    if (blocked) return false;
    ui.last = (unsigned)a->active_tab;
    subpages(a, false);
    if (book_changed) {
        if (!archive(L"pending-v2.bin", &book, sizeof(book), true)) return false;
        book_changed = false;
    }
    return archive(L"workspace-v3.bin", &ui, sizeof(ui), true);
}
static void remember(kc_gui_app_t *a) {
    if (!kc_studio_save(a)) kc_gui_set_status(a, L"Local preferences or drafts could not be saved.");
}
void kc_studio_disconnect(kc_gui_app_t *a) {
    kc_studio_capture(a);
    batch = 0;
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
/* Native buttons keep the existing keyboard, automation and command paths. */
enum { DPI_TRIAL_VIEW = 4400, MAC_PREVIEW, AIM_HISTORY, OPS_HISTORY, SENSOR_GUIDE, KEY_PICK = 4410 };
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
        swprintf(detail, 64, L"%u saved", (unsigned)a->library.count);
        return 3;
    case IDC_SEG_T4_PLAY:
        wcscpy(detail, L"Mouse buttons");
        return 2;
    case MAC_PREVIEW:
        wcscpy(detail, L"Sequence");
        return 7;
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
                          a->theme.text_primary, a->theme.text_secondary};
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
                                a->theme.text_secondary};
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

void kc_studio_layout(kc_gui_app_t *a, const RECT *rc) {
    if (!ready) return;
    int p = kc_scale(a, 16), gap = kc_scale(a, 12), top = kc_scale(a, 34);
    int w = rc->right - 2 * p;
    if (w < 100 || rc->bottom < 100) return;
    int field = (w - 3 * gap) / 4;
    HWND search = home(a, KC_SEARCH);
    int border = GetSystemMetricsForDpi(SM_CYEDGE, a->dpi);
    SendMessageW(search, CB_SETITEMHEIGHT, (WPARAM)-1, top - 2 * border - 2);
    MoveWindow(search, p, p, 2 * field + gap, top * 10, TRUE);
    RECT box;
    GetWindowRect(search, &box);
    int delta = top - (box.bottom - box.top);
    if (delta) {
        int edit_h = (int)SendMessageW(search, CB_GETITEMHEIGHT, (WPARAM)-1, 0);
        if (edit_h + delta > 0)
            SendMessageW(search, CB_SETITEMHEIGHT, (WPARAM)-1, edit_h + delta);
    }
    MoveWindow(home(a, KC_CONFIG), p + 2 * (field + gap), p, field, top, TRUE);
    MoveWindow(home(a, KC_REVIEW), p + 3 * (field + gap), p, field, top, TRUE);
    int y = p + top + gap;
    workspace *s = current();
    int count = 0;
    for (int i = 0; i < TILES; i++)
        if (!(s->hidden & (1u << i))) ++count;
    int cols = s->size == 1 ? 2 : s->size == 2 ? 4 : count <= 4 ? 2 : 3;
    if (cols == 4 && w < kc_scale(a, 880)) cols = 3;
    if (cols == 2 && count > 6 && rc->bottom - y < kc_scale(a, 555)) cols = 3;
    int rows = (count + cols - 1) / cols;
    int h = (rc->bottom - y - p + gap) / (rows ? rows : 1);
    int slot = 0;
    for (int j = 0; j < TILES; j++) {
        int i = s->order[j];
        HWND tile = home(a, KC_TILE + i);
        if (s->hidden & (1u << i)) {
            ShowWindow(tile, SW_HIDE);
            continue;
        }
        int row = slot / cols, col = slot % cols;
        int n = (row == rows - 1) ? count - row * cols : cols;
        int dx = (w + gap) / n;
        MoveWindow(tile, p + col * dx, y + row * h, dx - gap, h - gap, TRUE);
        ShowWindow(tile, SW_SHOWNA);
        ++slot;
    }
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
                                          L"Restore performance backup",
                                          L"Clear operation history"};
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
                               {L"Monitor edge", 6, IDC_SEG_T7_CONN, IDC_XSCR_EDGE_CB},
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
    bool ok = archive(L"sidebar-v1.bin", state, sizeof(state), save);
    if (!ok && save) kc_gui_set_status(a, L"Could not save sidebar preference.");
    if (!save) a->sidebar_compact = ok && state[1] == 1;
    SetWindowTextW(GetDlgItem(a->hwnd, KC_SIDEBAR_FOLD),
                   a->sidebar_compact ? L"Expand sidebar" : L"Collapse sidebar");
}
/* Native dark-mode cue text is almost invisible on the search surface.
 * Keep normal edit painting, selection, IME and caret behavior during input. */
static LRESULT CALLBACK search_hint(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, search_hint, id);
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

void kc_studio_create(kc_gui_app_t *a) {
    kc_studio_sidebar_mode(a, false);
    create_sections(a);
    defaults();
    trial.version = 1;
    trial_damaged = !archive(TRIAL_FILE, &trial, sizeof(trial), false);
    book.version = 2;
    if (!archive(L"workspace-v3.bin", &ui, sizeof(ui), false) || !validate_ui()) {
        defaults();
        blocked = true;
    }
    if (ui.theme > 2) ui.theme = 0;
    if (ui.accent > 3) ui.accent = 0;
    if (!archive(L"pending-v2.bin", &book, sizeof(book), false)) blocked = true;
    for (int i = 0; i < 5; i++)
        for (int j = 0; j < 3; j++) {
            draft *d = &book.slot[i][j];
            if ((d->dirty & ~63u) || d->edit.dpi.stage_count > KC_M7_MAX_DPI_STAGES ||
                d->edit.poll.wired_count > KC_M7_MAX_POLL_STAGES ||
                d->edit.poll.wireless_count > KC_M7_MAX_POLL_STAGES ||
                d->edit.poll.stage_count > KC_M7_MAX_POLL_STAGES) {
                blocked = true;
                memset(d, 0, sizeof(*d));
            }
        }
    for (int i = 0; i < 5; i++)
        for (int j = 0; j < 3; j++)
            uncertain[i][j] = book.slot[i][j].dirty != 0;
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
    const workspace *s = current();
    wcscpy(m->name, s->name);
    memcpy(m->order, s->order, sizeof(m->order));
    m->hidden = s->hidden;
    m->profile = s->profile;
    m->size = s->size;
    m->shortcut = s->shortcut;
    m->startup = ui.startup;
    m->theme = ui.theme;
    m->accent = ui.accent;
    m->solid = ui.solid;
    m->still = ui.still;
    m->count = ui.count;
    m->limit = SPACES;
}
/* Pick a name that no other workspace uses, such as "Gaming 2". */
static void unique_name(wchar_t name[32], const wchar_t *base) {
    wchar_t stem[32];
    wcsncpy(stem, base, 31);
    stem[31] = 0;
    wcscpy(name, stem);
    for (unsigned n = 2; n < 2 + SPACES; n++) {
        bool taken = false;
        for (unsigned i = 0; i < ui.count; i++) taken |= i != ui.current && !_wcsicmp(ui.spaces[i].name, name);
        if (!taken) return;
        swprintf(name, 32, L"%.28ls %u", stem, n);
    }
}
static void save_model(kc_gui_app_t *a, kc_ws_model *m, kc_ws_action action) {
    workspace *s = current();
    bool restyle = false;
    if (action == KC_WS_EDIT) {
        wcscpy(s->name, m->name);
        memcpy(s->order, m->order, sizeof(m->order));
        s->hidden = m->hidden;
        s->profile = (unsigned char)m->profile;
        s->size = m->size;
        s->shortcut = m->shortcut;
        restyle = ui.theme != m->theme || ui.accent != m->accent || ui.solid != m->solid || ui.still != m->still;
        ui.startup = m->startup;
        ui.theme = m->theme;
        ui.accent = m->accent;
        ui.solid = m->solid;
        ui.still = m->still;
    } else if (action == KC_WS_RESET) {
        reset_order(s);
    } else if (action == KC_WS_DELETE && ui.count > 1) {
        memmove(s, s + 1, (ui.count - ui.current - 1) * sizeof(*s));
        --ui.count;
        ui.current = 0;
    } else if ((action == KC_WS_NEW || action == KC_WS_COPY) && ui.count < SPACES) {
        workspace source = *s;
        ui.current = ui.count++;
        s = current();
        *s = source;
        s->profile = 0;
        if (action == KC_WS_NEW) reset_order(s);
        unique_name(s->name, action == KC_WS_NEW ? L"New workspace" : source.name);
    }
    if (restyle) appearance(a);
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
    unsigned wm = (unsigned)target_mode;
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
    d->dirty &= ~selected;
    d->conflicts &= d->dirty;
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
    target_slot = a->dev.snap.base.profile_current;
    target_mode = a->dev.snap.base.active_work_mode;
    settings now = snapshot(&a->dev.snap.base);
    kc_review_row rows[6];
    int count = review_rows(a, d, &now, rows);
    wchar_t target[64];
    swprintf(target, 64, L"Profile %d on %ls", target_slot + 1, mode_name((unsigned)target_mode));
    const wchar_t *warning =
        *needs_review(a) ? L"These drafts come from an earlier session. Check that this is the mouse and profile you "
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
        swprintf(title, 64, L"Write to Profile %d?", target_slot + 1);
        if (!kc_pop_confirm(a->hwnd, KC_TONE_WARN, title,
                            (d->conflicts & selected)
                                ? L"The selected drafts replace the current settings, including changes made on the "
                                  L"mouse itself."
                                : L"The selected drafts replace the current settings on this mouse.",
                            L"Apply drafts", L"Cancel") ||
            d != active(a) || a->busy)
            return;
        *needs_review(a) = false;
        copy_sections(&d->original, &now, selected);
        d->conflicts &= ~selected;
    }
    if ((selected & DEBOUNCE_EDIT) && !kc_confirm_low_debounce(a->hwnd, d->edit.debounce)) return;
    if (d != active(a) || a->busy || refresh_required) return;
    approved = d->edit;
    backup_pending = true;
    batch = selected;
    dispatch(a);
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
            for (const wchar_t *p = ui.spaces[i].name; *p; ++p) {
                if (*p == L'&') name[k++] = L'&';
                name[k++] = *p;
            }
            name[k] = 0;
            if (ui.spaces[i].profile)
                swprintf(name + k, 96 - k, L"\tProfile %u", (unsigned)ui.spaces[i].profile);
            kc_menu_item(menu, i + 1, name, KC_GLYPH_NONE, KC_MENU_RADIO | (i == ui.current ? KC_MENU_CHECKED : 0U));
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
        if (n >= ui.count || n == ui.current) return true;
        ui.current = n;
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
        if (id == KC_TILE + 7 && current()->shortcut) n = (int)current()->shortcut - 1;
        kc_studio_execute(a, n);
    }
    return true;
}

void kc_studio_execute(kc_gui_app_t *a, int n) {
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
    kc_theme_refresh_tree(a);
}
void kc_studio_theme(kc_gui_app_t *a, bool toggle) {
    if (toggle) ui.theme = a->theme.dark ? 1u : 2u;
    appearance(a);
    if (toggle) remember(a);
}
static void reorder(kc_gui_app_t *a, int src, int dst) {
    workspace *s = current();
    if (src < 0 || src >= TILES || dst < 0 || dst >= TILES || src == dst) return;
    unsigned char tile = s->order[src];
    if (src < dst)
        memmove(s->order + src, s->order + src + 1, (size_t)(dst - src));
    else
        memmove(s->order + dst + 1, s->order + dst, (size_t)(src - dst));
    s->order[dst] = tile;
    apply_space(a);
    SetFocus(home(a, KC_TILE + tile));
}
static int position_of(int tile) {
    for (int j = 0; j < TILES; j++)
        if (current()->order[j] == tile) return j;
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
        return 0;
    } else if (msg == WM_KEYDOWN && (GetKeyState(VK_CONTROL) & 0x8000) && (wp == VK_LEFT || wp == VK_RIGHT)) {
        int src = position_of(n), delta = wp == VK_LEFT ? -1 : 1;
        for (int j = src + delta; j >= 0 && j < TILES; j += delta) {
            if (!(current()->hidden & (1u << current()->order[j]))) {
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
    bool ok = kc_m7_profile_to_json(&saved, buf, cap, &len) && kc_write_file_atomic_w(path, buf, len);
    free(buf);
    return ok;
}

static bool valid_rates(const uint8_t *codes, unsigned n, unsigned idx) {
    if (!n || n > KC_M7_MAX_POLL_STAGES || idx >= n) return false;
    for (unsigned i = 0; i < n; i++)
        if (!kc_m7_polling_hz_for_code(codes[i])) return false;
    return true;
}
enum { IMPORT_STAGE = 301, IMPORT_RESTORE };
/* Side-by-side table of the mouse and the file. Returns IMPORT_STAGE, IMPORT_RESTORE or IDCANCEL. */
static int compare_import(kc_gui_app_t *a, const kc_m7_profile_snapshot_t *imp, const settings *src,
                          const settings *dst, unsigned compatible, unsigned mask, bool full) {
    unsigned wm = a->dev.snap.base.active_work_mode;
    bool sep = a->dev.features.report_rate_separate_support;
    static const wchar_t *const labels[] = {L"DPI", L"Polling rate", L"Sensor", L"Debounce", L"Sleep timer",
                                            L"Sensor angle"};
    kc_table_row rows[ARRAYSIZE(labels)];
    memset(rows, 0, sizeof(rows));
    const settings *side[] = {dst, src};
    for (int i = 0; i < 2; i++) {
        const settings *v = side[i];
        const size_t cap = ARRAYSIZE(rows[0].cell[0]);
        swprintf(rows[0].cell[1 + i], cap, L"%u DPI, %u stages", dpi_value(&v->dpi, wm), (unsigned)v->dpi.stage_count);
        swprintf(rows[1].cell[1 + i], cap, L"%u Hz", (unsigned)polling(&v->poll, wm, sep));
        swprintf(rows[2].cell[1 + i], cap, L"Lift-off %ls%ls", lod_name(v->sensor.lod),
                 v->sensor.fps20k ? L", 20K FPS" : L"");
        swprintf(rows[3].cell[1 + i], cap, L"%u ms", (unsigned)v->debounce);
        swprintf(rows[4].cell[1 + i], cap, L"%u min", (unsigned)v->sleep);
        swprintf(rows[5].cell[1 + i], cap, L"%d\u00B0", (int)v->sensor.angle);
    }
    for (unsigned i = 0; i < ARRAYSIZE(labels); i++) {
        unsigned bit = 1u << i;
        wcscpy(rows[i].cell[0], labels[i]);
        bool ok = (compatible & bit) != 0;
        if (!ok) wcscpy(rows[i].cell[2], L"\u2013");
        wcscpy(rows[i].cell[3], !ok ? L"Not available" : (mask & bit) ? L"Will change" : L"Same");
        rows[i].flags = !ok ? KC_ROW_MUTED : (mask & bit) ? KC_ROW_MARK : 0U;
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
    table.title = L"Compare and import";
    table.subtitle = source;
    table.heading = L"Settings";
    table.note = full ? L"Add to drafts lets you review each change first and leaves buttons and macros alone. Full "
                        L"restore also replaces buttons and macros."
                      : L"Changes are added to your drafts so you can review them first. Buttons and macros stay as "
                        L"they are.";
    table.glyph = KC_GLYPH_IMPORT;
    table.width = 640;
    table.columns = 4;
    table.column[0] = L"Setting";
    table.column[1] = L"On mouse";
    table.column[2] = L"In file";
    table.column[3] = L"Result";
    table.share[0] = 20;
    table.share[1] = 30;
    table.share[2] = 30;
    table.rows = rows;
    table.count = (int)ARRAYSIZE(rows);
    int n = 0;
    if (mask) {
        table.button[n] = L"Add to drafts";
        table.id[n++] = IMPORT_STAGE;
    }
    if (full) {
        table.button[n] = L"Full restore...";
        table.id[n++] = IMPORT_RESTORE;
    }
    table.button[n] = mask || full ? L"Cancel" : L"Close";
    table.id[n] = IDCANCEL;
    if (!mask && !full) table.note = L"Nothing in this file differs from the mouse, so there is nothing to import.";
    return kc_dialog_table(a, &table);
}
static bool stage_import(kc_gui_app_t *a, const kc_m7_profile_snapshot_t *imp, bool allow_full) {
    kc_studio_capture(a);
    draft *d = active(a);
    if (!d || d->dirty || a->busy) {
        kc_gui_set_status(a, L"Finish pending changes on this profile before importing.");
        return true;
    }
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    unsigned wm = b->active_work_mode;
    settings src = snapshot(&imp->base), dst = snapshot(b);
    src.dpi.max_dpi = dst.dpi.max_dpi;
    src.dpi.step_dpi = dst.dpi.step_dpi;
    unsigned max_dpi = dst.dpi.max_dpi ? dst.dpi.max_dpi : 30000;
    unsigned step = dst.dpi.step_dpi ? dst.dpi.step_dpi : 50;
    bool dpi = src.dpi.stage_count && src.dpi.stage_count <= KC_M7_MAX_DPI_STAGES &&
               src.dpi.active_stage[wm] < src.dpi.stage_count;
    for (unsigned i = 0; dpi && i < src.dpi.stage_count; i++) {
        unsigned x = src.dpi.values[i], y = src.dpi.values_y[i];
        dpi = x >= 50 && x <= max_dpi && x % step == 0 &&
              (!src.dpi.xy_independent[i] ||
               (a->dev.features.dpi_separate_support && y >= 50 && y <= max_dpi && y % step == 0));
    }
    const kc_m7_polling_config_t *p = &src.poll;
    bool sep = a->dev.features.report_rate_separate_support;
    bool rate = p->has_separate == sep &&
                (sep ? valid_rates(p->wired_codes, p->wired_count, p->wired_active) &&
                           valid_rates(p->wireless_codes, p->wireless_count, p->wireless_active)
                     : valid_rates(p->stage_codes, p->stage_count, p->active_stage[wm]));
    bool sensor =
        src.sensor.lod >= 1 && src.sensor.lod <= 3 && (!src.sensor.fps20k || a->dev.features.fps20k_support);
    unsigned present = imp->imported ? imp->import_groups : 63u;
    unsigned compatible = present & ((dpi ? 1u : 0u) | (rate ? 2u : 0u) | (sensor ? 4u : 0u) |
        (src.debounce <= 20 ? 8u : 0u) | (src.sleep && src.sleep <= 240 ? 16u : 0u) |
        (a->dev.features.angle_support ? 32u : 0u));
    unsigned mask = kc_draft_difference(&dst, &src, wm) & compatible;
    bool mappings = a->dev.proto != KC_PROTO_4K && a->dev.proto != KC_PROTO_8K_NORDIC;
    bool full = allow_full && (compatible & 31u) == 31u &&
                (!a->dev.features.angle_support || (compatible & ANGLE_EDIT)) &&
                (!a->dev.features.debounce_support || imp->complete_per_key) &&
                (!a->dev.features.pair_key_support || imp->complete_pair) &&
                (!mappings || imp->complete_mapping);
    int answer = compare_import(a, imp, &src, &dst, compatible, mask, full);
    if (active(a) != d || a->busy || answer == IDCANCEL || !answer) return true;
    if (answer == IMPORT_RESTORE) {
        if (!full) return true;
        if (!kc_confirm_low_debounce(a->hwnd, imp->base.debounce_ms)) return true;
        for (int i = 0; i < 8; i++) {
            kc_m7_macro_t prepared;
            if (imp->has_macro[i] && (!kc_macro_balanced(&imp->macros[i]) ||
                                      !kc_m7_prepare_macro_for_tx(&imp->macros[i], &prepared))) {
                kc_gui_set_status(a, L"Cannot restore this profile. Check macro press and release pairs.");
                return true;
            }
            if ((imp->keys[i].fun_type == KC_M7_FUN_MACRO && !imp->has_macro[i]) ||
                (a->dev.snap.keys[i].fun_type == KC_M7_FUN_MACRO && !a->dev.snap.has_macro[i])) {
                kc_gui_set_status(
                    a, L"Cannot restore this profile. A macro is missing from the source or backup.");
                return true;
            }
        }
        bool skip = a->dev.proto == KC_PROTO_4K || a->dev.proto == KC_PROTO_8K_NORDIC;
        bool confirmed = kc_pop_confirm(
            a->hwnd, KC_TONE_WARN, L"Restore the full profile?",
            skip ? L"Performance, power and supported debounce settings are written now. Button mappings are not "
                   L"available on this connection."
                 : L"Every supported setting in the current profile is replaced, including buttons and macros. A "
                   L"backup is saved first.",
            L"Restore profile", L"Cancel");
        return !confirmed || active(a) != d || a->busy;
    }
    if (!mask) {
        kc_gui_set_status(a, L"No compatible differences found.");
        return true;
    }
    if (mask & ANGLE_EDIT) a->sensor_draft.angle = src.sensor.angle;
    if (mask & SLEEP_EDIT) a->sleep_draft = src.sleep;
    if (mask & DEBOUNCE_EDIT) a->debounce_draft = src.debounce;
    if (mask & 1) a->dpi_draft = src.dpi;
    if (mask & 2) a->poll_draft = src.poll;
    if (mask & 4) {
        a->sensor_draft = src.sensor;
        a->sensor_draft.angle = (mask & ANGLE_EDIT) ? src.sensor.angle : dst.sensor.angle;
        a->sensor_draft.lod_level = dst.sensor.lod_level;
        a->sensor_draft.lod_count = dst.sensor.lod_count;
    }
    kc_studio_capture(a);
    remember(a);
    kc_gui_sync_all_tabs(a);
    kc_gui_switch_tab(a, KC_HOME);
    review(a);
    return true;
}

typedef struct {
    SYSTEMTIME when;
    unsigned dpi, ab;
    double accuracy, time_ms, err;
} aim_result;
typedef struct {
    unsigned version, count;
    aim_result runs[32];
} aim_log;
bool kc_studio_import(kc_gui_app_t *a, const kc_m7_profile_snapshot_t *imp) {
    return stage_import(a, imp, true);
}
static bool load_runs(aim_log *log) {
    log->version = 1;
    return archive(L"aim-runs-v1.bin", log, sizeof(*log), false) && log->count <= 32;
}
void kc_studio_record_aim(kc_gui_app_t *a, bool ab) {
    aim_log log = {0};
    if (!load_runs(&log)) {
        kc_gui_set_status(a, L"Aim history could not be read.");
        return;
    }
    memmove(log.runs + 1, log.runs, 31 * sizeof(aim_result));
    if (log.count < 32) log.count++;
    aim_result *r = log.runs;
    GetLocalTime(&r->when);
    r->dpi = a->dev.online ? dpi_value(&a->dev.snap.base.dpi, a->dev.snap.base.active_work_mode) : 0;
    r->ab = ab;
    r->accuracy = ab ? a->aim.ab.cal_acc_pct : a->aim.analysis.first_shot_acc_pct;
    r->time_ms = ab ? a->aim.ab.cal_time_ms : a->aim.analysis.mean_time_ms;
    r->err = ab ? a->aim.ab.cal_err_pct : a->aim.analysis.mean_abs_err_pct;
    if (!archive(L"aim-runs-v1.bin", &log, sizeof(log), true))
        kc_gui_set_status(a, L"Unable to save Aim Lab history.");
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
    case KC_JOB_APPLY_SNAPSHOT:
        kind = L"Restore";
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
        if (archive(TRIAL_FILE, &empty, sizeof(empty), true)) trial = empty;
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
        !active(a) || a->busy || waiting || refresh_required || *needs_review(a)) return;
    kc_trial_target t = trial_target(&a->dev);
    kc_trial_record next = {0};
    kc_m7_dpi_config_t proposed = a->dpi_draft;
    proposed.active_stage[t.mode] = a->selected_dpi_stage;
    proposed.stage_y[t.mode] = a->selected_dpi_stage;
    if (!kc_trial_begin(&next, &t, &a->dev.snap.base.dpi, &proposed)) {
        kc_gui_set_status(a, L"Select a different valid DPI. Stages must increase in order.");
        return;
    }
    if (!kc_studio_save(a) || !archive(TRIAL_FILE, &next, sizeof(next), true)) {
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

static void show_aim_history(kc_gui_app_t *a) {
    aim_log log = {0};
    if (!load_runs(&log)) {
        kc_gui_set_status(a, L"Aim history could not be read.");
        return;
    }
    if (!log.count) {
        kc_pop_message(a->hwnd, L"Finish a calibration or a Blind A/B test in the Aim Lab and the result is listed here.",
                       L"No aim runs yet", MB_OK | MB_ICONINFORMATION);
        return;
    }
    kc_table_row rows[32];
    memset(rows, 0, sizeof(rows));
    const size_t cap = ARRAYSIZE(rows[0].cell[0]);
    unsigned best = 0;
    for (unsigned i = 0; i < log.count; i++) {
        const aim_result *r = &log.runs[i];
        swprintf(rows[i].cell[0], cap, L"%04u-%02u-%02u  %02u:%02u", r->when.wYear, r->when.wMonth, r->when.wDay,
                 r->when.wHour, r->when.wMinute);
        wcscpy(rows[i].cell[1], r->ab ? L"Blind A/B" : L"Calibration");
        if (r->dpi)
            swprintf(rows[i].cell[2], cap, L"%u", r->dpi);
        else
            wcscpy(rows[i].cell[2], L"\u2013");
        swprintf(rows[i].cell[3], cap, L"%.1f%%", r->accuracy);
        swprintf(rows[i].cell[4], cap, L"%.0f ms", r->time_ms);
        swprintf(rows[i].cell[5], cap, L"%.1f%%", r->err);
        if (r->accuracy > log.runs[best].accuracy) best = i;
    }
    if (log.count > 1) rows[best].flags = KC_ROW_MARK;
    wchar_t trend[180] = L"";
    const aim_result *latest = log.runs;
    for (unsigned i = 1; latest->dpi && i < log.count; ++i) {
        const aim_result *prior = log.runs + i;
        if (prior->ab != latest->ab || prior->dpi != latest->dpi) continue;
        swprintf(trend, 180, L"Latest against the previous %ls at %u DPI: accuracy %+.1f points, time %+.0f ms.",
                 latest->ab ? L"A/B test" : L"calibration", latest->dpi, latest->accuracy - prior->accuracy,
                 latest->time_ms - prior->time_ms);
        break;
    }
    kc_table_dialog table = {0};
    table.title = L"Aim Lab history";
    table.subtitle = L"The last 32 runs saved on this PC";
    table.heading = L"Recent runs";
    table.aside = log.count > 1 ? L"Best accuracy highlighted" : NULL;
    table.note = trend[0] ? trend : NULL;
    table.glyph = KC_GLYPH_HISTORY;
    table.width = 660;
    table.columns = 6;
    static const wchar_t *const heads[] = {L"Date", L"Test", L"DPI", L"Accuracy", L"Time", L"Error"};
    static const int shares[] = {27, 19, 12, 15, 14, 13};
    memcpy((void *)table.column, (const void *)heads, sizeof(heads));
    memcpy(table.share, shares, sizeof(shares));
    table.rows = rows;
    table.count = (int)log.count;
    (void)kc_dialog_table(a, &table);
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
        show_aim_history(a);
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
            (void)stage_import(a, &copy, false);
            copied = false;
            return;
        }
        copy = a->dev.snap;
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
        kc_m7_profile_snapshot_t restore;
        bool ok = n && n <= cap && kc_m7_profile_from_json(buf, n, &restore);
        free(buf);
        if (!ok) {
            kc_gui_set_status(a, L"Could not read the backup.");
            return;
        }
        (void)stage_import(a, &restore, false);
    } else if (which == 22) {
        memset(activity, 0, sizeof(activity));
        kc_gui_set_status(a, L"Session log cleared.");
    } else
        kc_gui_set_status(a, L"Connect the mouse to manage profiles.");
}

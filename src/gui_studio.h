#pragma once
#include "gui_state.h"
#include "gui_drafts.h"
#include "settings_win.h"

/* Small versioned files in the app's data folder. The first field of a record is its version. */
typedef enum { KC_DATA_MISSING, KC_DATA_OK, KC_DATA_BAD, KC_DATA_BUSY /* there, but it cannot be read now */ } kc_data_state;
kc_data_state kc_data_load(const wchar_t *name, void *value, DWORD size);
bool kc_data_save(const wchar_t *name, const void *value, DWORD size);
/** Rename a file that cannot be read, so that saving does not overwrite it. */
bool kc_data_set_aside(const wchar_t *name, const wchar_t *what);
/** Act on a settings file that did not load: keep a damaged one under another name and tell the user. */
void kc_studio_file_problem(const wchar_t *name, const wchar_t *what, kc_file_state_t state);

bool kc_prompt_profile_name(kc_gui_app_t *app, uint8_t prof_idx, wchar_t io_name[KC_M7_PROFILE_NAME_CAP]);
#define KC_HOME 8
#define KC_TILE 4300
#define KC_WORKSPACE 4320
#define KC_REVIEW 4321
#define KC_CONFIG 4322
#define KC_SEARCH 4323
#define KC_FLUSH 4330
#define KC_TRIAL_TIMER 4355
bool kc_trial_dialog_message(MSG *msg);
void kc_trial_tick(kc_gui_app_t *a);
bool kc_trial_can_close(kc_gui_app_t *a);
void kc_studio_dpi_changed(kc_gui_app_t *a);
void kc_studio_sidebar_mode(kc_gui_app_t *a, bool save);
void kc_studio_theme(kc_gui_app_t *a, bool toggle);
void kc_studio_report(kc_gui_app_t *a, int which);
unsigned kc_studio_pending(void);
void kc_studio_rule_result(unsigned requested, unsigned observed);
void kc_studio_rule(kc_gui_app_t *a, unsigned rule, unsigned slot);
/** Polling rate in use now, or 0 while the mouse is offline. */
uint32_t kc_studio_polling_hz(const kc_gui_app_t *a);
/** Save the result of a completed Aim Lab run with the setup it was measured with. */
void kc_aim_history_record(kc_gui_app_t *a, bool ab);
void kc_aim_history_show(kc_gui_app_t *a);
void kc_studio_create(kc_gui_app_t *a);
void kc_studio_page_details(const kc_gui_app_t *a, HDC dc, int page, RECT bounds);
void kc_studio_layout(kc_gui_app_t *a, const RECT *rc);
bool kc_studio_scroll(kc_gui_app_t *a, UINT msg, WPARAM wparam);
void kc_studio_sync(kc_gui_app_t *a);
void kc_studio_destroy(void);
void kc_studio_disconnect(kc_gui_app_t *a);
int kc_studio_start(kc_gui_app_t *a);
void kc_studio_execute(kc_gui_app_t *a, int command);
bool kc_studio_command(kc_gui_app_t *a, int id, int code);
bool kc_studio_draw(kc_gui_app_t *a, const DRAWITEMSTRUCT *d);
bool kc_studio_save(kc_gui_app_t *a);
void kc_studio_merge(kc_gui_app_t *a, const kc_gui_job_result_t *result);
void kc_studio_stamp(kc_m7_profile_snapshot_t *snapshot, const kc_m7_full_state_t *state);
bool kc_studio_backup(const kc_m7_full_state_t *state);
/** Compare a profile file with the mouse and restore the parts the user picks. */
void kc_studio_import(kc_gui_app_t *a, const kc_m7_profile_snapshot_t *imp);
void kc_studio_next(kc_gui_app_t *a, const kc_gui_job_result_t *r);
void kc_studio_capture(kc_gui_app_t *a);
bool kc_studio_prepare(kc_gui_app_t *a, kc_gui_job_t *job);
bool kc_studio_matches(const kc_gui_job_t *job, const kc_m7_full_state_t *s, bool verify);
bool kc_studio_card(int dpi, const COLORREF *palette, HDC dc, RECT r, const wchar_t *title,
                    const wchar_t *metric, const wchar_t *detail, COLORREF color);
void kc_studio_render_close(void);

#ifndef KEYCHRON_GUI_STORAGE_WIN_H
#define KEYCHRON_GUI_STORAGE_WIN_H

#include "m7_hid_win.h"

#include <windows.h>
#include <stdbool.h>
#include <stddef.h>

void kc_gui_utf8_to_wide(const char *utf8, wchar_t *out, size_t out_chars);
void kc_gui_wide_to_utf8(const wchar_t *wide, char *out, size_t out_bytes);

bool kc_gui_load_library(kc_m7_macro_library_t *out_lib);
bool kc_gui_save_library(const kc_m7_macro_library_t *lib);

bool kc_gui_export_profile_dialog(HWND owner, const kc_m7_profile_snapshot_t *snap);
bool kc_gui_import_profile_dialog(HWND owner, kc_m7_profile_snapshot_t *out_snap);
bool kc_gui_export_macro_pack_dialog(HWND owner, const kc_m7_macro_library_t *lib);
bool kc_gui_import_macro_pack_dialog(HWND owner, kc_m7_macro_pack_t *out_pack);
bool kc_gui_export_batt_csv_dialog(HWND owner, const kc_batt_sample_t *samples, size_t count);

bool kc_gui_format_dump_json(const kc_m7_full_state_t *st, char *out, size_t cap);

#endif /* KEYCHRON_GUI_STORAGE_WIN_H */

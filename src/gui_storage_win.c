#include "gui_storage_win.h"
#include "popup_win.h"
#include "settings_win.h"

#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KC_GUI_MAX_JSON_BYTES (256U * 1024U)

void kc_gui_utf8_to_wide(const char *utf8, wchar_t *out, size_t out_chars) {
    if (!out || out_chars == 0U) {
        return;
    }
    if (out_chars == 1U || !utf8 || utf8[0] == '\0') {
        out[0] = L'\0';
        return;
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out, (int)out_chars);
    if (n > 0) {
        out[out_chars - 1U] = L'\0';
        return;
    }
    if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        size_t slen = strlen(utf8);
        while (slen > 0U) {
            while (slen > 0U && ((unsigned char)utf8[slen] & 0xC0U) == 0x80U) {
                slen--;
            }
            if (slen == 0U) break;
            int w = MultiByteToWideChar(CP_UTF8, 0, utf8, (int)slen, out, (int)(out_chars - 1U));
            if (w > 0) {
                out[w] = L'\0';
                return;
            }
            slen--;
        }
    }
    out[0] = L'\0';
}

void kc_gui_wide_to_utf8(const wchar_t *wide, char *out, size_t out_bytes) {
    if (!out || out_bytes == 0U) {
        return;
    }
    if (out_bytes == 1U || !wide || wide[0] == L'\0') {
        out[0] = '\0';
        return;
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)out_bytes, NULL, NULL);
    if (n > 0) {
        out[out_bytes - 1U] = '\0';
        return;
    }
    if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        size_t wlen = wcslen(wide);
        while (wlen > 0U) {
            if (wide[wlen - 1U] >= 0xD800U && wide[wlen - 1U] <= 0xDBFFU) {
                wlen--;
                if (wlen == 0U) break;
            }
            int u = WideCharToMultiByte(CP_UTF8, 0, wide, (int)wlen, out, (int)(out_bytes - 1U), NULL, NULL);
            if (u > 0) {
                out[u] = '\0';
                return;
            }
            wlen--;
        }
    }
    out[0] = '\0';
}

static bool kc_gui_read_file_utf8(const wchar_t *path, char **out_buf, size_t *out_len) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > (LONGLONG)KC_GUI_MAX_JSON_BYTES) {
        CloseHandle(h);
        return false;
    }
    size_t len = (size_t)sz.QuadPart;
    char *buf = (char *)malloc(len + 1U);
    if (!buf) {
        CloseHandle(h);
        return false;
    }
    size_t total_rd = 0U;
    while (total_rd < len) {
        DWORD chunk = 0U;
        if (!ReadFile(h, buf + total_rd, (DWORD)(len - total_rd), &chunk, NULL) || chunk == 0U) {
            CloseHandle(h);
            free(buf);
            return false;
        }
        total_rd += (size_t)chunk;
    }
    CloseHandle(h);
    buf[total_rd] = '\0';
    *out_buf = buf;
    *out_len = total_rd;
    return true;
}

bool kc_gui_load_library(kc_m7_macro_library_t *out_lib) {
    return kc_m7_config_load_win(out_lib);
}

bool kc_gui_save_library(const kc_m7_macro_library_t *lib) {
    return kc_m7_config_save_win(lib);
}

bool kc_gui_export_profile_dialog(HWND owner, const kc_m7_profile_snapshot_t *snap) {
    if (!snap) {
        return false;
    }
    wchar_t file[MAX_PATH] = L"keychron-m7-8k-profile.json";
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"JSON Profile (*.json)\0*.json\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"json";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) {
        return false;
    }

    char *buf = (char *)malloc(KC_GUI_MAX_JSON_BYTES);
    if (!buf) {
        return false;
    }
    size_t len = 0U;
    bool ok = kc_m7_profile_to_json(snap, buf, KC_GUI_MAX_JSON_BYTES, &len) &&
              kc_write_file_atomic_w(file, buf, len);
    free(buf);
    if (!ok) {
        kc_pop_message(owner, L"Could not write profile JSON file.", L"Export failed", MB_OK | MB_ICONERROR);
    }
    return ok;
}

bool kc_gui_import_profile_dialog(HWND owner, kc_m7_profile_snapshot_t *out_snap) {
    if (!out_snap) {
        return false;
    }
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"JSON Profile (*.json)\0*.json\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) {
        return false;
    }

    char *buf = NULL;
    size_t len = 0U;
    if (!kc_gui_read_file_utf8(file, &buf, &len)) {
        kc_pop_message(owner, L"Could not read selected file.", L"Import failed", MB_OK | MB_ICONERROR);
        return false;
    }
    kc_m7_profile_snapshot_t *tmp = (kc_m7_profile_snapshot_t *)calloc(1U, sizeof(kc_m7_profile_snapshot_t));
    if (!tmp) {
        free(buf);
        return false;
    }
    bool ok = kc_m7_profile_from_json(buf, len, tmp);
    free(buf);
    if (!ok) {
        free(tmp);
        kc_pop_message(owner, L"Selected file is not a valid Keychron M7 8K profile JSON.",
                    L"Import failed", MB_OK | MB_ICONWARNING);
        return false;
    }
    if (tmp->meta_name[0] != '\0' || tmp->meta_author[0] != '\0' ||
        tmp->meta_desc[0] != '\0' || tmp->meta_tags[0] != '\0') {
        wchar_t nm[64] = L"", au[48] = L"", ds[160] = L"", tg[64] = L"";
        kc_gui_utf8_to_wide(tmp->meta_name, nm, 64);
        kc_gui_utf8_to_wide(tmp->meta_author, au, 48);
        kc_gui_utf8_to_wide(tmp->meta_desc, ds, 160);
        kc_gui_utf8_to_wide(tmp->meta_tags, tg, 64);
        wchar_t msg[512];
        _snwprintf(msg, 512,
                   L"%ls\nby %ls\n\nTags: %ls\nNotes: %ls\nDPI stage %u of %u, sleep after %u min\n\n"
                   L"Next you can compare it with the current settings. Nothing is written yet.",
                   nm[0] ? nm : L"Unnamed profile",
                   au[0] ? au : L"an unknown author",
                   tg[0] ? tg : L"-",
                   ds[0] ? ds : L"-",
                   (unsigned)tmp->base.dpi.active_stage[0] + 1U,
                   (unsigned)tmp->base.dpi.stage_count,
                   (unsigned)tmp->base.sleep_minutes);
        msg[511] = L'\0';
        if (!kc_pop_confirm(owner, KC_TONE_ASK, L"Import this profile?", msg, L"Continue", L"Cancel")) {
            free(tmp);
            return false;
        }
    }
    *out_snap = *tmp;
    free(tmp);
    return true;
}

bool kc_gui_export_macro_pack_dialog(HWND owner, const kc_m7_macro_library_t *lib) {
    if (!lib || lib->count == 0U) {
        kc_pop_message(owner, L"Create or import at least one macro before exporting a pack.",
                    L"No macros to export", MB_OK | MB_ICONINFORMATION);
        return false;
    }
    wchar_t file[MAX_PATH] = L"keychron-macro-pack.json";
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"Keychron Macro Pack (*.json)\0*.json\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"json";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) {
        return false;
    }

    kc_m7_macro_pack_t *pack = (kc_m7_macro_pack_t *)calloc(1U, sizeof(kc_m7_macro_pack_t));
    char *buf = (char *)malloc(KC_GUI_MAX_JSON_BYTES);
    if (!pack || !buf) {
        free(pack);
        free(buf);
        return false;
    }
    kc_m7_macro_pack_init(pack);
    snprintf(pack->name, sizeof(pack->name), "Keychron Mouse Suite Macro Pack");
    snprintf(pack->description, sizeof(pack->description), "Exported local macro collection (%u macros)",
             (unsigned)lib->count);
    pack->count = (lib->count <= KC_M7_MAX_MACROS) ? lib->count : KC_M7_MAX_MACROS;
    for (uint8_t i = 0U; i < pack->count; ++i) {
        pack->macros[i] = lib->macros[i];
    }
    size_t len = 0U;
    bool ok = kc_m7_macro_pack_to_json(pack, buf, KC_GUI_MAX_JSON_BYTES, &len) &&
              kc_write_file_atomic_w(file, buf, len);
    free(pack);
    free(buf);
    if (!ok) {
        kc_pop_message(owner, L"Could not write macro pack JSON file.", L"Export failed", MB_OK | MB_ICONERROR);
    }
    return ok;
}

bool kc_gui_import_macro_pack_dialog(HWND owner, kc_m7_macro_pack_t *out_pack) {
    if (!out_pack) {
        return false;
    }
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"Keychron Macro Pack (*.json)\0*.json\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) {
        return false;
    }

    char *buf = NULL;
    size_t len = 0U;
    if (!kc_gui_read_file_utf8(file, &buf, &len)) {
        kc_pop_message(owner, L"Could not read selected macro pack file.", L"Import failed", MB_OK | MB_ICONERROR);
        return false;
    }
    kc_m7_macro_pack_t *tmp = (kc_m7_macro_pack_t *)calloc(1U, sizeof(kc_m7_macro_pack_t));
    if (!tmp) {
        free(buf);
        return false;
    }
    bool ok = kc_m7_macro_pack_from_json(buf, len, tmp);
    free(buf);
    if (!ok || tmp->count == 0U) {
        free(tmp);
        kc_pop_message(owner, L"Selected file is not a valid Keychron Macro Pack JSON.",
                    L"Import failed", MB_OK | MB_ICONWARNING);
        return false;
    }
    wchar_t nm[64] = L"", au[48] = L"", ds[160] = L"";
    kc_gui_utf8_to_wide(tmp->name, nm, 64);
    kc_gui_utf8_to_wide(tmp->author, au, 48);
    kc_gui_utf8_to_wide(tmp->description, ds, 160);
    wchar_t msg[384];
    _snwprintf(msg, 384,
               L"Pack: %ls\nAuthor: %ls\nMacros: %u\nNotes: %ls\n\nMerge these macros into your local library?",
               nm[0] ? nm : L"Macro Pack",
               au[0] ? au : L"(unspecified)",
               (unsigned)tmp->count,
               ds[0] ? ds : L"-");
    msg[383] = L'\0';
    bool confirmed = kc_pop_confirm(owner, KC_TONE_ASK, L"Import this macro pack?", msg, L"Import macros", L"Cancel");
    if (confirmed) {
        *out_pack = *tmp;
    }
    free(tmp);
    return confirmed;
}

bool kc_gui_export_batt_csv_dialog(HWND owner, const kc_batt_sample_t *samples, size_t count) {
    if (!samples || count == 0U) {
        kc_pop_message(owner, L"No battery samples have been recorded yet.", L"Nothing to export yet",
                    MB_OK | MB_ICONINFORMATION);
        return false;
    }
    wchar_t file[MAX_PATH] = L"keychron-battery-history.csv";
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"CSV Files (*.csv)\0*.csv\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"csv";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) {
        return false;
    }

    if (count > (SIZE_MAX - 128U) / 96U) {
        return false;
    }
    size_t cap = 128U + count * 96U;
    if (cap < 4096U) {
        cap = 4096U;
    }
    char *csv = (char *)malloc(cap);
    if (!csv) {
        return false;
    }
    size_t out_len = 0U;
    bool ok = kc_batt_history_format_csv(samples, count, csv, cap, &out_len) &&
              kc_write_file_atomic_w(file, csv, out_len);
    free(csv);
    if (!ok) {
        kc_pop_message(owner, L"Could not write battery history CSV file.", L"Export failed", MB_OK | MB_ICONERROR);
    }
    return ok;
}

bool kc_gui_format_dump_json(const kc_m7_full_state_t *st, char *out, size_t cap) {
    if (!st || !out || cap < 256U) {
        return false;
    }
    char mfw[48], dfw[48];
    kc_json_escape(st->mouse_fw, mfw, sizeof(mfw));
    kc_json_escape(st->dongle_fw, dfw, sizeof(dfw));

    char *prof_json = (char *)malloc(65536U);
    if (!prof_json) {
        return false;
    }
    size_t plen = 0U;
    if (!kc_m7_profile_to_json(&st->snap, prof_json, 65536U, &plen)) {
        free(prof_json);
        return false;
    }

    int n = snprintf(
        out, cap,
        "{\"online\":%s,\"link\":\"%s\",\"protocol\":\"%s\",\"paired_pid\":\"0x%04X\",\"fw_protocol_ver\":%u,"
        "\"mouse_fw\":\"%s\",\"dongle_fw\":\"%s\",\"battery_pct\":%u,\"charging\":%s,"
        "\"features\":{\"debounce\":%s,\"fps20k\":%s,\"pair_key\":%s,\"dpi_sep\":%s,\"rate_sep\":%s},"
        "\"profile\":%s}",
        st->online ? "true" : "false",
        kc_hid_link_label_a(st->link),
        kc_proto_name(st->proto),
        (unsigned)st->paired_pid,
        (unsigned)st->dev_info.version,
        mfw, dfw,
        (unsigned)st->snap.base.battery_pct,
        st->snap.base.charging ? "true" : "false",
        st->features.debounce_support ? "true" : "false",
        st->features.fps20k_support ? "true" : "false",
        st->features.pair_key_support ? "true" : "false",
        st->features.dpi_separate_support ? "true" : "false",
        st->features.report_rate_separate_support ? "true" : "false",
        prof_json);
    free(prof_json);
    return n > 0 && (size_t)n < cap;
}

#include "settings_win.h"
#include "protocol.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define KC_CFG_MAX_JSON_BYTES     (256U * 1024U)

#define KC_SETTINGS_SUBKEY        L"Software\\KeychronMouseSuite"
#define KC_SETTINGS_LEGACY_SUBKEY L"Software\\KeychronBatteryTray"
#define KC_RUN_SUBKEY             L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define KC_RUN_VALUE              L"KeychronMouseSuite"
#define KC_RUN_LEGACY_VALUE       L"KeychronBatteryTray"

static bool kc_reg_read_dword_at(const wchar_t *subkey, const wchar_t *name, DWORD *out) {
    DWORD val = 0;
    DWORD sz = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER, subkey, name,
                     RRF_RT_REG_DWORD, NULL, &val, &sz) == ERROR_SUCCESS) {
        *out = val;
        return true;
    }
    return false;
}

static bool kc_reg_read_dword_fb(const wchar_t *primary,
                                 const wchar_t *legacy,
                                 const wchar_t *name,
                                 DWORD *out,
                                 bool *from_legacy) {
    if (kc_reg_read_dword_at(primary, name, out)) {
        return true;
    }
    if (legacy && kc_reg_read_dword_at(legacy, name, out)) {
        if (from_legacy) {
            *from_legacy = true;
        }
        return true;
    }
    return false;
}

static bool kc_reg_read_qword_at(const wchar_t *subkey, const wchar_t *name, uint64_t *out) {
    uint64_t val = 0ULL;
    DWORD sz = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER, subkey, name,
                     RRF_RT_REG_QWORD, NULL, &val, &sz) == ERROR_SUCCESS) {
        *out = val;
        return true;
    }
    return false;
}

static bool kc_reg_read_qword_fb(const wchar_t *primary,
                                 const wchar_t *legacy,
                                 const wchar_t *name,
                                 uint64_t *out,
                                 bool *from_legacy) {
    if (kc_reg_read_qword_at(primary, name, out)) {
        return true;
    }
    if (legacy && kc_reg_read_qword_at(legacy, name, out)) {
        if (from_legacy) {
            *from_legacy = true;
        }
        return true;
    }
    return false;
}

void kc_settings_load_migrating(const wchar_t *primary_subkey,
                                const wchar_t *legacy_subkey,
                                kc_tray_settings_t *out) {
    if (!primary_subkey || !out) {
        return;
    }
    out->poll_minutes = 30U;
    out->low_alert_pct = (uint8_t)KEYCHRON_LOW_BATTERY_PCT;
    out->notify_full = true;
    out->osd_enabled = true;
    out->target_pid = 0U;
    out->target_interface = -1;

    DWORD val = 0;
    bool migrated = false;
    if (kc_reg_read_dword_fb(primary_subkey, legacy_subkey, L"PollMinutes", &val, &migrated)) {
        out->poll_minutes = kc_clamp_poll_minutes(val);
    }
    if (kc_reg_read_dword_fb(primary_subkey, legacy_subkey, L"LowAlertPct", &val, &migrated)) {
        out->low_alert_pct = kc_clamp_low_alert(val);
    }
    if (kc_reg_read_dword_fb(primary_subkey, legacy_subkey, L"NotifyFull", &val, &migrated)) {
        out->notify_full = (val != 0UL);
    }
    if (kc_reg_read_dword_fb(primary_subkey, legacy_subkey, L"OsdEnabled", &val, &migrated)) {
        out->osd_enabled = (val != 0UL);
    }
    if (kc_reg_read_dword_fb(primary_subkey, legacy_subkey, L"TargetPid", &val, &migrated) && val <= 0xFFFFUL) {
        out->target_pid = (uint16_t)val;
    }
    if (kc_reg_read_dword_fb(primary_subkey, legacy_subkey, L"TargetInterface", &val, &migrated)) {
        int32_t iface = (int32_t)val;
        out->target_interface = (iface >= 0 && iface <= 255) ? iface : -1;
    }
    if (migrated) {
        kc_settings_save_at(primary_subkey, out);
    }
}

void kc_settings_load_at(const wchar_t *subkey, kc_tray_settings_t *out) {
    kc_settings_load_migrating(subkey, NULL, out);
}

void kc_settings_load(kc_tray_settings_t *out) {
    kc_settings_load_migrating(KC_SETTINGS_SUBKEY, KC_SETTINGS_LEGACY_SUBKEY, out);
}

void kc_settings_save_at(const wchar_t *subkey, const kc_tray_settings_t *s) {
    if (!subkey || !s) {
        return;
    }
    HKEY key = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey, 0, NULL, 0,
                        KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS) {
        return;
    }
    DWORD poll_m = kc_clamp_poll_minutes(s->poll_minutes);
    DWORD low_p = kc_clamp_low_alert(s->low_alert_pct);
    DWORD nfull = s->notify_full ? 1UL : 0UL;
    DWORD osd_en = s->osd_enabled ? 1UL : 0UL;
    DWORD tpid = (DWORD)s->target_pid;
    DWORD tiface = (s->target_interface >= 0 && s->target_interface <= 255)
        ? (DWORD)s->target_interface
        : 0xFFFFFFFFUL;
    RegSetValueExW(key, L"PollMinutes", 0, REG_DWORD, (const BYTE *)&poll_m, sizeof(poll_m));
    RegSetValueExW(key, L"LowAlertPct", 0, REG_DWORD, (const BYTE *)&low_p, sizeof(low_p));
    RegSetValueExW(key, L"NotifyFull", 0, REG_DWORD, (const BYTE *)&nfull, sizeof(nfull));
    RegSetValueExW(key, L"OsdEnabled", 0, REG_DWORD, (const BYTE *)&osd_en, sizeof(osd_en));
    RegSetValueExW(key, L"TargetPid", 0, REG_DWORD, (const BYTE *)&tpid, sizeof(tpid));
    RegSetValueExW(key, L"TargetInterface", 0, REG_DWORD, (const BYTE *)&tiface, sizeof(tiface));
    RegCloseKey(key);
}

void kc_settings_save(const kc_tray_settings_t *s) {
    kc_settings_save_at(KC_SETTINGS_SUBKEY, s);
}

static bool kc_run_value_present(const wchar_t *name) {
    DWORD size = 0;
    LSTATUS st = RegGetValueW(
        HKEY_CURRENT_USER,
        KC_RUN_SUBKEY,
        name,
        RRF_RT_REG_SZ,
        NULL,
        NULL,
        &size);
    if (st != ERROR_SUCCESS && st != ERROR_MORE_DATA) {
        return false;
    }
    return size > sizeof(wchar_t);
}

bool kc_autostart_is_enabled(void) {
    return kc_run_value_present(KC_RUN_VALUE) || kc_run_value_present(KC_RUN_LEGACY_VALUE);
}

bool kc_autostart_set(bool enable, uint16_t vid, uint16_t pid, int interface_num) {
    HKEY key = NULL;
    LSTATUS open_st;
    if (enable) {
        open_st = RegCreateKeyExW(HKEY_CURRENT_USER, KC_RUN_SUBKEY, 0, NULL, 0,
                                  KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &key, NULL);
    } else {
        open_st = RegOpenKeyExW(HKEY_CURRENT_USER, KC_RUN_SUBKEY, 0,
                                KEY_QUERY_VALUE | KEY_SET_VALUE, &key);
    }
    if (open_st != ERROR_SUCCESS) {
        return !enable && (open_st == ERROR_FILE_NOT_FOUND);
    }

    if (!enable) {
        RegDeleteValueW(key, KC_RUN_VALUE);
        RegDeleteValueW(key, KC_RUN_LEGACY_VALUE);
        RegCloseKey(key);
        return true;
    }

    bool ok = false;
    wchar_t exe_path[MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL, exe_path, MAX_PATH);
    if (len > 0U && len < MAX_PATH) {
        wchar_t cmd[MAX_PATH + 80];
        size_t cap = sizeof(cmd) / sizeof(cmd[0]);
        int pos = _snwprintf(cmd, cap, L"\"%ls\"", exe_path);
        if (pos > 0 && (size_t)pos < cap && vid != KEYCHRON_VID && vid != 0U) {
            int n = _snwprintf(cmd + pos, cap - (size_t)pos, L" --vid 0x%04x", vid);
            if (n > 0) pos += n;
        }
        if (pos > 0 && (size_t)pos < cap && pid != 0U) {
            int n = _snwprintf(cmd + pos, cap - (size_t)pos, L" --pid 0x%04x", pid);
            if (n > 0) pos += n;
        }
        if (pos > 0 && (size_t)pos < cap && interface_num >= 0 && interface_num <= 255) {
            _snwprintf(cmd + pos, cap - (size_t)pos, L" --interface %d", interface_num);
        }
        cmd[cap - 1U] = L'\0';
        DWORD bytes = (DWORD)((wcslen(cmd) + 1U) * sizeof(wchar_t));
        if (RegSetValueExW(key, KC_RUN_VALUE, 0, REG_SZ, (const BYTE *)cmd, bytes) == ERROR_SUCCESS) {
            RegDeleteValueW(key, KC_RUN_LEGACY_VALUE);
            ok = true;
        }
    }
    RegCloseKey(key);
    return ok;
}

void kc_autostart_migrate_legacy_if_needed(uint16_t vid, uint16_t pid, int interface_num) {
    if (!kc_run_value_present(KC_RUN_VALUE) && kc_run_value_present(KC_RUN_LEGACY_VALUE)) {
        (void)kc_autostart_set(true, vid, pid, interface_num);
    }
}

void kc_protector_load_migrating(const wchar_t *primary_subkey,
                                 const wchar_t *legacy_subkey,
                                 kc_protector_persist_t *out,
                                 uint64_t now_unix) {
    if (!primary_subkey || !out) {
        return;
    }
    kc_protector_persist_init(out, now_unix);

    DWORD val = 0;
    bool migrated = false;
    if (kc_reg_read_dword_fb(primary_subkey, legacy_subkey, L"ProtectorMode", &val, &migrated)) {
        out->mode = kc_clamp_protector_mode(val);
    }
    if (kc_reg_read_dword_fb(primary_subkey, legacy_subkey, L"ProtectorLaptopGuard", &val, &migrated)) {
        out->laptop_guard = (val != 0UL);
    }
    if (kc_reg_read_dword_fb(primary_subkey, legacy_subkey, L"ProtectorCalibrating", &val, &migrated)) {
        out->calibrating = (val != 0UL);
    }
    out->calibrating = out->calibrating && (out->mode != (uint8_t)KC_PROT_OFF);

    if (kc_reg_read_dword_fb(primary_subkey, legacy_subkey, L"ProtectorCumChargedPct", &val, &migrated)) {
        out->cum_charged_pct = (uint32_t)val;
    }
    uint64_t qv = 0ULL;
    bool has_last_cal = false;
    if (kc_reg_read_qword_fb(primary_subkey, legacy_subkey, L"ProtectorLastCalUnix", &qv, &migrated)) {
        out->last_cal_unix = qv;
        has_last_cal = (qv > 0ULL);
    }
    if (kc_reg_read_qword_fb(primary_subkey, legacy_subkey, L"ProtectorSnoozeUntil", &qv, &migrated)) {
        out->cal_snooze_until = qv;
    }
    if (migrated || (!has_last_cal && now_unix > 0ULL)) {
        kc_protector_save_at(primary_subkey, out);
    }
}

void kc_protector_load_at(const wchar_t *subkey, kc_protector_persist_t *out, uint64_t now_unix) {
    kc_protector_load_migrating(subkey, NULL, out, now_unix);
}

void kc_protector_save_at(const wchar_t *subkey, const kc_protector_persist_t *p) {
    if (!subkey || !p) {
        return;
    }
    HKEY key = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey, 0, NULL, 0,
                        KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS) {
        return;
    }
    DWORD mode = kc_clamp_protector_mode(p->mode);
    DWORD lguard = p->laptop_guard ? 1UL : 0UL;
    DWORD cal = (p->calibrating && mode != (uint32_t)KC_PROT_OFF) ? 1UL : 0UL;
    DWORD cum = (DWORD)p->cum_charged_pct;
    uint64_t last_cal = p->last_cal_unix;
    uint64_t snooze = p->cal_snooze_until;

    RegSetValueExW(key, L"ProtectorMode", 0, REG_DWORD, (const BYTE *)&mode, sizeof(mode));
    RegSetValueExW(key, L"ProtectorLaptopGuard", 0, REG_DWORD, (const BYTE *)&lguard, sizeof(lguard));
    RegSetValueExW(key, L"ProtectorCalibrating", 0, REG_DWORD, (const BYTE *)&cal, sizeof(cal));
    RegSetValueExW(key, L"ProtectorCumChargedPct", 0, REG_DWORD, (const BYTE *)&cum, sizeof(cum));
    RegSetValueExW(key, L"ProtectorLastCalUnix", 0, REG_QWORD, (const BYTE *)&last_cal, sizeof(last_cal));
    RegSetValueExW(key, L"ProtectorSnoozeUntil", 0, REG_QWORD, (const BYTE *)&snooze, sizeof(snooze));
    RegCloseKey(key);
}

void kc_protector_load(kc_protector_persist_t *out, uint64_t now_unix) {
    kc_protector_load_migrating(KC_SETTINGS_SUBKEY, KC_SETTINGS_LEGACY_SUBKEY, out, now_unix);
}

void kc_protector_save(const kc_protector_persist_t *p) {
    kc_protector_save_at(KC_SETTINGS_SUBKEY, p);
}

static bool kc_cfg_get_named_dir(const wchar_t *folder, wchar_t out_dir[MAX_PATH], bool create_dir) {
    wchar_t appdata[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n == 0U || n >= MAX_PATH - 64U) {
        return false;
    }
    _snwprintf(out_dir, MAX_PATH, L"%ls\\%ls", appdata, folder);
    out_dir[MAX_PATH - 1U] = L'\0';
    if (create_dir) {
        CreateDirectoryW(out_dir, NULL);
    }
    return true;
}

static bool kc_cfg_read_file_utf8(const wchar_t *path, char **out_buf, size_t *out_len) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > (LONGLONG)KC_CFG_MAX_JSON_BYTES) {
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

bool kc_write_file_atomic_w(const wchar_t *path, const char *data, size_t len) {
    if (!path || !path[0] || !data || len == 0U) {
        return false;
    }
    wchar_t tmp[MAX_PATH + 32];
    int tn = _snwprintf(tmp, MAX_PATH + 32, L"%ls.%lu.tmp", path, (unsigned long)GetCurrentProcessId());
    if (tn <= 0 || tn >= MAX_PATH + 32) {
        return false;
    }
    tmp[MAX_PATH + 31] = L'\0';

    HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD wr = 0U;
    BOOL ok = WriteFile(h, data, (DWORD)len, &wr, NULL);
    if (ok && wr == (DWORD)len) {
        FlushFileBuffers(h);
    }
    CloseHandle(h);
    if (!ok || wr != (DWORD)len) {
        DeleteFileW(tmp);
        return false;
    }
    if (!MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp);
        return false;
    }
    return true;
}

bool kc_m7_config_load_win(kc_m7_macro_library_t *out_lib) {
    if (!out_lib) {
        return false;
    }
    kc_m7_macro_library_init(out_lib);
    wchar_t dir[MAX_PATH];
    if (!kc_cfg_get_named_dir(L"KeychronMouseSuite", dir, false)) {
        return false;
    }
    wchar_t path[MAX_PATH];
    _snwprintf(path, MAX_PATH, L"%ls\\m7_config.json", dir);
    path[MAX_PATH - 1U] = L'\0';

    char *buf = NULL;
    size_t len = 0U;
    bool from_legacy = false;
    if (!kc_cfg_read_file_utf8(path, &buf, &len)) {
        wchar_t legacy_dir[MAX_PATH];
        if (!kc_cfg_get_named_dir(L"KeychronBatteryTray", legacy_dir, false)) {
            return false;
        }
        wchar_t legacy_path[MAX_PATH];
        _snwprintf(legacy_path, MAX_PATH, L"%ls\\m7_config.json", legacy_dir);
        legacy_path[MAX_PATH - 1U] = L'\0';
        if (!kc_cfg_read_file_utf8(legacy_path, &buf, &len)) {
            return false;
        }
        from_legacy = true;
    }
    bool ok = kc_m7_library_from_json(buf, len, out_lib);
    free(buf);
    if (!ok) {
        kc_m7_macro_library_init(out_lib);
    } else if (from_legacy) {
        (void)kc_m7_config_save_win(out_lib);
    }
    return ok;
}

bool kc_m7_config_save_win(const kc_m7_macro_library_t *lib) {
    if (!lib) {
        return false;
    }
    wchar_t dir[MAX_PATH];
    if (!kc_cfg_get_named_dir(L"KeychronMouseSuite", dir, true)) {
        return false;
    }
    wchar_t path[MAX_PATH];
    _snwprintf(path, MAX_PATH, L"%ls\\m7_config.json", dir);
    path[MAX_PATH - 1U] = L'\0';

    char *buf = (char *)malloc(KC_CFG_MAX_JSON_BYTES);
    if (!buf) {
        return false;
    }
    size_t len = 0U;
    bool ok = kc_m7_library_to_json(lib, buf, KC_CFG_MAX_JSON_BYTES, &len) &&
              kc_write_file_atomic_w(path, buf, len);
    free(buf);
    return ok;
}

static HANDLE kc_batt_history_lock(void) {
    HANDLE mtx = CreateMutexW(NULL, FALSE, L"Local\\KeychronBatteryHistoryMutex");
    if (mtx) {
        DWORD w = WaitForSingleObject(mtx, 2000U);
        if (w != WAIT_OBJECT_0 && w != WAIT_ABANDONED) {
            CloseHandle(mtx);
            return NULL;
        }
    }
    return mtx;
}

static void kc_batt_history_unlock(HANDLE mtx) {
    if (mtx) {
        ReleaseMutex(mtx);
        CloseHandle(mtx);
    }
}

bool kc_batt_history_get_path_win(wchar_t *out_path, size_t cap, bool create_dir) {
    if (!out_path || cap < 32U) {
        return false;
    }
    wchar_t dir[MAX_PATH];
    if (!kc_cfg_get_named_dir(L"KeychronMouseSuite", dir, create_dir)) {
        return false;
    }
    int n = _snwprintf(out_path, cap, L"%ls\\battery_history.csv", dir);
    if (n <= 0 || (size_t)n >= cap) {
        out_path[0] = L'\0';
        return false;
    }
    out_path[cap - 1U] = L'\0';
    return true;
}

size_t kc_batt_history_load_win(kc_batt_sample_t *out_samples, size_t cap) {
    if (!out_samples || cap == 0U) {
        return 0U;
    }
    wchar_t path[MAX_PATH];
    if (!kc_batt_history_get_path_win(path, MAX_PATH, false)) {
        return 0U;
    }
    HANDLE mtx = kc_batt_history_lock();
    char *csv = NULL;
    size_t len = 0U;
    bool got = kc_cfg_read_file_utf8(path, &csv, &len);
    kc_batt_history_unlock(mtx);
    if (!got || !csv) {
        return 0U;
    }
    size_t n = kc_batt_history_parse_csv(csv, len, out_samples, cap);
    free(csv);
    return n;
}

bool kc_batt_history_record_win(const kc_batt_sample_t *sample) {
    if (!sample) {
        return false;
    }
    wchar_t path[MAX_PATH];
    if (!kc_batt_history_get_path_win(path, MAX_PATH, true)) {
        return false;
    }
    HANDLE mtx = kc_batt_history_lock();
    kc_batt_sample_t *ring = (kc_batt_sample_t *)calloc(KC_BATT_HIST_MAX, sizeof(kc_batt_sample_t));
    size_t csv_cap = 65536U;
    char *csv_out = (char *)malloc(csv_cap);
    if (!ring || !csv_out) {
        free(ring);
        free(csv_out);
        kc_batt_history_unlock(mtx);
        return false;
    }

    size_t count = 0U;
    char *existing = NULL;
    size_t existing_len = 0U;
    if (kc_cfg_read_file_utf8(path, &existing, &existing_len) && existing) {
        count = kc_batt_history_parse_csv(existing, existing_len, ring, KC_BATT_HIST_MAX);
        free(existing);
    }

    bool wrote = false;
    const kc_batt_sample_t *last = (count > 0U) ? &ring[count - 1U] : NULL;
    if (kc_batt_history_should_record(last, sample)) {
        count = kc_batt_history_append(ring, count, KC_BATT_HIST_MAX, sample);
        size_t out_len = 0U;
        if (kc_batt_history_format_csv(ring, count, csv_out, csv_cap, &out_len)) {
            wrote = kc_write_file_atomic_w(path, csv_out, out_len);
        }
    }

    free(ring);
    free(csv_out);
    kc_batt_history_unlock(mtx);
    return wrote;
}

bool kc_batt_history_clear_win(void) {
    wchar_t path[MAX_PATH];
    if (!kc_batt_history_get_path_win(path, MAX_PATH, false)) {
        return true;
    }
    HANDLE mtx = kc_batt_history_lock();
    BOOL ok = DeleteFileW(path);
    DWORD err = GetLastError();
    kc_batt_history_unlock(mtx);
    return ok || err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND;
}

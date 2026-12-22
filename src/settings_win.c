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
#define KC_RUN_APPROVED_SUBKEY    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run"
#define KC_RUN_VALUE              L"KeychronMouseSuite"
#define KC_RUN_LEGACY_VALUE       L"KeychronBatteryTray"
#define KC_MAX_LONG_PATH_CHARS    32768U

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
    out->osd_position = 0U;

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
    if (kc_reg_read_dword_fb(primary_subkey, legacy_subkey, L"OsdPosition", &val, &migrated)) {
        out->osd_position = (val <= 3UL) ? (uint8_t)val : 0U;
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
    DWORD osd_pos = (s->osd_position <= 3U) ? (DWORD)s->osd_position : 0UL;
    RegSetValueExW(key, L"PollMinutes", 0, REG_DWORD, (const BYTE *)&poll_m, sizeof(poll_m));
    RegSetValueExW(key, L"LowAlertPct", 0, REG_DWORD, (const BYTE *)&low_p, sizeof(low_p));
    RegSetValueExW(key, L"NotifyFull", 0, REG_DWORD, (const BYTE *)&nfull, sizeof(nfull));
    RegSetValueExW(key, L"OsdEnabled", 0, REG_DWORD, (const BYTE *)&osd_en, sizeof(osd_en));
    RegSetValueExW(key, L"TargetPid", 0, REG_DWORD, (const BYTE *)&tpid, sizeof(tpid));
    RegSetValueExW(key, L"TargetInterface", 0, REG_DWORD, (const BYTE *)&tiface, sizeof(tiface));
    RegSetValueExW(key, L"OsdPosition", 0, REG_DWORD, (const BYTE *)&osd_pos, sizeof(osd_pos));
    RegCloseKey(key);
}

void kc_settings_save(const kc_tray_settings_t *s) {
    kc_settings_save_at(KC_SETTINGS_SUBKEY, s);
}

static wchar_t *kc_get_module_path_alloc(void) {
    size_t cap = (size_t)MAX_PATH;
    while (cap <= KC_MAX_LONG_PATH_CHARS) {
        wchar_t *buf = (wchar_t *)malloc(cap * sizeof(wchar_t));
        if (!buf) {
            return NULL;
        }
        DWORD len = GetModuleFileNameW(NULL, buf, (DWORD)cap);
        if (len == 0U) {
            free(buf);
            return NULL;
        }
        if ((size_t)len < cap - 1U) {
            buf[len] = L'\0';
            return buf;
        }
        free(buf);
        if (cap == KC_MAX_LONG_PATH_CHARS) {
            break;
        }
        cap = (cap * 2U > KC_MAX_LONG_PATH_CHARS) ? KC_MAX_LONG_PATH_CHARS : (cap * 2U);
    }
    return NULL;
}

static wchar_t *kc_reg_read_sz_alloc(const wchar_t *subkey, const wchar_t *name) {
    if (!subkey || !name) {
        return NULL;
    }
    DWORD bytes = 0U;
    LSTATUS st = RegGetValueW(
        HKEY_CURRENT_USER,
        subkey,
        name,
        RRF_RT_REG_SZ,
        NULL,
        NULL,
        &bytes);
    if ((st != ERROR_SUCCESS && st != ERROR_MORE_DATA) ||
        bytes <= sizeof(wchar_t) ||
        bytes > (DWORD)(KC_MAX_LONG_PATH_CHARS * sizeof(wchar_t))) {
        return NULL;
    }
    size_t alloc_bytes = (size_t)bytes + sizeof(wchar_t);
    wchar_t *buf = (wchar_t *)malloc(alloc_bytes);
    if (!buf) {
        return NULL;
    }
    DWORD read_bytes = bytes;
    st = RegGetValueW(
        HKEY_CURRENT_USER,
        subkey,
        name,
        RRF_RT_REG_SZ,
        NULL,
        buf,
        &read_bytes);
    if (st != ERROR_SUCCESS || read_bytes <= sizeof(wchar_t)) {
        free(buf);
        return NULL;
    }
    buf[read_bytes / sizeof(wchar_t)] = L'\0';
    if (buf[0] == L'\0') {
        free(buf);
        return NULL;
    }
    return buf;
}

static bool kc_startup_approved_at(const wchar_t *approved_subkey, const wchar_t *name) {
    if (!approved_subkey || !name) {
        return true;
    }
    uint8_t stack_buf[32];
    DWORD sz = sizeof(stack_buf);
    LSTATUS st = RegGetValueW(
        HKEY_CURRENT_USER,
        approved_subkey,
        name,
        RRF_RT_REG_BINARY,
        NULL,
        stack_buf,
        &sz);
    uint8_t first_byte = 0U;
    if (st == ERROR_SUCCESS) {
        if (sz < 4U) {
            return true;
        }
        first_byte = stack_buf[0];
    } else if (st == ERROR_MORE_DATA && sz > 0U && sz <= 4096U) {
        uint8_t *heap_buf = (uint8_t *)malloc((size_t)sz);
        if (!heap_buf) {
            return true;
        }
        DWORD read_sz = sz;
        st = RegGetValueW(
            HKEY_CURRENT_USER,
            approved_subkey,
            name,
            RRF_RT_REG_BINARY,
            NULL,
            heap_buf,
            &read_sz);
        bool have = (st == ERROR_SUCCESS && read_sz >= 4U);
        if (have) {
            first_byte = heap_buf[0];
        }
        free(heap_buf);
        if (!have) {
            return true;
        }
    } else {
        return true;
    }
    /* Windows stores odd leading byte (0x03/0x07...) when disabled in Task Manager / Settings. */
    return (first_byte & 0x01U) == 0U;
}

static wchar_t *kc_extract_cmd_exe_alloc(const wchar_t *cmd) {
    if (!cmd) {
        return NULL;
    }
    const wchar_t *p = cmd;
    while (*p == L' ' || *p == L'\t') {
        p++;
    }
    if (*p == L'\0') {
        return NULL;
    }

    const wchar_t *end = NULL;
    if (*p == L'"') {
        p++;
        const wchar_t *q = wcschr(p, L'"');
        if (!q || q == p) {
            return NULL;
        }
        end = q;
    } else {
        const wchar_t *s = p;
        while (*s != L'\0') {
            if (s[0] == L'.' &&
                (s[1] == L'e' || s[1] == L'E') &&
                (s[2] == L'x' || s[2] == L'X') &&
                (s[3] == L'e' || s[3] == L'E') &&
                (s[4] == L'\0' || s[4] == L' ' || s[4] == L'\t')) {
                end = s + 4;
                break;
            }
            s++;
        }
        if (!end) {
            s = p;
            while (*s != L'\0' && *s != L' ' && *s != L'\t') {
                s++;
            }
            end = s;
        }
        if (end == p) {
            return NULL;
        }
    }

    size_t len = (size_t)(end - p);
    wchar_t *out = (wchar_t *)malloc((len + 1U) * sizeof(wchar_t));
    if (!out) {
        return NULL;
    }
    memcpy(out, p, len * sizeof(wchar_t));
    out[len] = L'\0';
    return out;
}

static wchar_t *kc_normalize_path_alloc(const wchar_t *path) {
    if (!path || path[0] == L'\0') {
        return NULL;
    }
    const wchar_t *p = path;
    if (p[0] == L'\\' && p[1] == L'\\' && p[2] == L'?' && p[3] == L'\\' &&
        p[4] != L'\0' && p[5] == L':') {
        p += 4;
    }
    size_t len = wcslen(p);
    if (len == 0U) {
        return NULL;
    }
    wchar_t *out = (wchar_t *)malloc((len + 1U) * sizeof(wchar_t));
    if (!out) {
        return NULL;
    }
    for (size_t i = 0U; i < len; ++i) {
        out[i] = (p[i] == L'/') ? L'\\' : p[i];
    }
    out[len] = L'\0';
    return out;
}

static bool kc_paths_equal_w(const wchar_t *a, const wchar_t *b) {
    wchar_t *na = kc_normalize_path_alloc(a);
    wchar_t *nb = kc_normalize_path_alloc(b);
    bool eq = false;
    if (na && nb) {
        eq = (CompareStringOrdinal(na, -1, nb, -1, TRUE) == CSTR_EQUAL);
    }
    free(na);
    free(nb);
    return eq;
}

static bool kc_run_entry_matches_exe(const wchar_t *run_subkey,
                                     const wchar_t *name,
                                     const wchar_t *exe_path) {
    wchar_t *cmd = kc_reg_read_sz_alloc(run_subkey, name);
    if (!cmd) {
        return false;
    }
    wchar_t *stored = kc_extract_cmd_exe_alloc(cmd);
    free(cmd);
    if (!stored) {
        return false;
    }
    bool eq = kc_paths_equal_w(stored, exe_path);
    free(stored);
    return eq;
}

bool kc_autostart_is_enabled_at(const wchar_t *run_subkey,
                                const wchar_t *approved_subkey,
                                const wchar_t *exe_path) {
    if (!run_subkey || !exe_path || exe_path[0] == L'\0') {
        return false;
    }
    wchar_t *primary = kc_reg_read_sz_alloc(run_subkey, KC_RUN_VALUE);
    if (primary) {
        free(primary);
        return kc_startup_approved_at(approved_subkey, KC_RUN_VALUE) &&
               kc_run_entry_matches_exe(run_subkey, KC_RUN_VALUE, exe_path);
    }
    wchar_t *legacy = kc_reg_read_sz_alloc(run_subkey, KC_RUN_LEGACY_VALUE);
    if (legacy) {
        free(legacy);
        return kc_startup_approved_at(approved_subkey, KC_RUN_LEGACY_VALUE) &&
               kc_run_entry_matches_exe(run_subkey, KC_RUN_LEGACY_VALUE, exe_path);
    }
    return false;
}

bool kc_autostart_set_at(const wchar_t *run_subkey,
                         const wchar_t *approved_subkey,
                         const wchar_t *exe_path,
                         bool enable,
                         uint16_t vid,
                         uint16_t pid,
                         int interface_num) {
    if (!run_subkey) {
        return false;
    }

    if (!enable) {
        HKEY key = NULL;
        LSTATUS open_st = RegOpenKeyExW(HKEY_CURRENT_USER, run_subkey, 0,
                                        KEY_QUERY_VALUE | KEY_SET_VALUE, &key);
        bool ok = false;
        if (open_st == ERROR_SUCCESS) {
            LSTATUS d1 = RegDeleteValueW(key, KC_RUN_VALUE);
            LSTATUS d2 = RegDeleteValueW(key, KC_RUN_LEGACY_VALUE);
            RegCloseKey(key);
            ok = (d1 == ERROR_SUCCESS || d1 == ERROR_FILE_NOT_FOUND) &&
                 (d2 == ERROR_SUCCESS || d2 == ERROR_FILE_NOT_FOUND);
        } else if (open_st == ERROR_FILE_NOT_FOUND) {
            ok = true;
        }
        if (approved_subkey) {
            HKEY akey = NULL;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, approved_subkey, 0,
                              KEY_SET_VALUE, &akey) == ERROR_SUCCESS) {
                RegDeleteValueW(akey, KC_RUN_VALUE);
                RegDeleteValueW(akey, KC_RUN_LEGACY_VALUE);
                RegCloseKey(akey);
            }
        }
        return ok;
    }

    if (!exe_path || exe_path[0] == L'\0' || wcschr(exe_path, L'"') != NULL) {
        return false;
    }
    size_t exe_len = wcslen(exe_path);
    if (exe_len == 0U || exe_len >= KC_MAX_LONG_PATH_CHARS - 96U || exe_path[exe_len - 1U] == L'\\') {
        return false;
    }

    size_t cap = exe_len + 96U;
    wchar_t *cmd = (wchar_t *)malloc(cap * sizeof(wchar_t));
    if (!cmd) {
        return false;
    }
    int pos = _snwprintf(cmd, cap, L"\"%ls\"", exe_path);
    if (pos <= 0 || (size_t)pos >= cap) {
        free(cmd);
        return false;
    }
    if (vid != KEYCHRON_VID && vid != 0U) {
        int n = _snwprintf(cmd + pos, cap - (size_t)pos, L" --vid 0x%04x", vid);
        if (n <= 0 || (size_t)(pos + n) >= cap) {
            free(cmd);
            return false;
        }
        pos += n;
    }
    if (pid != 0U) {
        int n = _snwprintf(cmd + pos, cap - (size_t)pos, L" --pid 0x%04x", pid);
        if (n <= 0 || (size_t)(pos + n) >= cap) {
            free(cmd);
            return false;
        }
        pos += n;
    }
    if (interface_num >= 0 && interface_num <= 255) {
        int n = _snwprintf(cmd + pos, cap - (size_t)pos, L" --interface %d", interface_num);
        if (n <= 0 || (size_t)(pos + n) >= cap) {
            free(cmd);
            return false;
        }
    }
    cmd[cap - 1U] = L'\0';

    HKEY key = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, run_subkey, 0, NULL, 0,
                        KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS) {
        free(cmd);
        return false;
    }
    DWORD bytes = (DWORD)((wcslen(cmd) + 1U) * sizeof(wchar_t));
    bool wrote = (RegSetValueExW(key, KC_RUN_VALUE, 0, REG_SZ, (const BYTE *)cmd, bytes) == ERROR_SUCCESS);
    if (wrote) {
        RegDeleteValueW(key, KC_RUN_LEGACY_VALUE);
    }
    RegCloseKey(key);
    free(cmd);
    if (!wrote) {
        return false;
    }

    if (approved_subkey) {
        HKEY akey = NULL;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, approved_subkey, 0,
                          KEY_SET_VALUE, &akey) == ERROR_SUCCESS) {
            RegDeleteValueW(akey, KC_RUN_VALUE);
            RegDeleteValueW(akey, KC_RUN_LEGACY_VALUE);
            RegCloseKey(akey);
        }
        if (!kc_startup_approved_at(approved_subkey, KC_RUN_VALUE)) {
            return false;
        }
    }
    return true;
}

void kc_autostart_migrate_at(const wchar_t *run_subkey,
                             const wchar_t *approved_subkey,
                             const wchar_t *exe_path,
                             uint16_t vid,
                             uint16_t pid,
                             int interface_num) {
    if (!run_subkey || !exe_path || exe_path[0] == L'\0') {
        return;
    }
    wchar_t *primary = kc_reg_read_sz_alloc(run_subkey, KC_RUN_VALUE);
    if (primary) {
        if (kc_startup_approved_at(approved_subkey, KC_RUN_VALUE)) {
            wchar_t *stored = kc_extract_cmd_exe_alloc(primary);
            if (stored && !kc_paths_equal_w(stored, exe_path)) {
                DWORD attr = GetFileAttributesW(stored);
                bool exists = (attr != INVALID_FILE_ATTRIBUTES &&
                               (attr & FILE_ATTRIBUTE_DIRECTORY) == 0U);
                if (!exists) {
                    (void)kc_autostart_set_at(run_subkey, approved_subkey, exe_path,
                                              true, vid, pid, interface_num);
                }
            }
            free(stored);
        }
        free(primary);
        return;
    }
    wchar_t *legacy = kc_reg_read_sz_alloc(run_subkey, KC_RUN_LEGACY_VALUE);
    if (legacy) {
        free(legacy);
        if (kc_startup_approved_at(approved_subkey, KC_RUN_LEGACY_VALUE)) {
            (void)kc_autostart_set_at(run_subkey, approved_subkey, exe_path,
                                      true, vid, pid, interface_num);
        }
    }
}

bool kc_autostart_is_enabled(void) {
    wchar_t *exe = kc_get_module_path_alloc();
    if (!exe) {
        return false;
    }
    bool en = kc_autostart_is_enabled_at(KC_RUN_SUBKEY, KC_RUN_APPROVED_SUBKEY, exe);
    free(exe);
    return en;
}

bool kc_autostart_set(bool enable, uint16_t vid, uint16_t pid, int interface_num) {
    if (!enable) {
        return kc_autostart_set_at(KC_RUN_SUBKEY, KC_RUN_APPROVED_SUBKEY, NULL,
                                   false, vid, pid, interface_num);
    }
    wchar_t *exe = kc_get_module_path_alloc();
    if (!exe) {
        return false;
    }
    bool ok = kc_autostart_set_at(KC_RUN_SUBKEY, KC_RUN_APPROVED_SUBKEY, exe,
                                  true, vid, pid, interface_num);
    free(exe);
    return ok;
}

void kc_autostart_migrate_legacy_if_needed(uint16_t vid, uint16_t pid, int interface_num) {
    wchar_t *exe = kc_get_module_path_alloc();
    if (!exe) {
        return;
    }
    kc_autostart_migrate_at(KC_RUN_SUBKEY, KC_RUN_APPROVED_SUBKEY, exe, vid, pid, interface_num);
    free(exe);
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
    if (n < 3U || n >= MAX_PATH - 64U) {
        return false;
    }
    bool drive_ok = ((appdata[0] >= L'A' && appdata[0] <= L'Z') ||
                     (appdata[0] >= L'a' && appdata[0] <= L'z')) &&
                    appdata[1] == L':' && appdata[2] == L'\\';
    if (!drive_ok || wcsstr(appdata, L"..") != NULL) {
        return false;
    }
    int dn = _snwprintf(out_dir, MAX_PATH, L"%ls\\%ls", appdata, folder);
    if (dn <= 0 || dn >= MAX_PATH) {
        out_dir[0] = L'\0';
        return false;
    }
    out_dir[MAX_PATH - 1U] = L'\0';
    if (create_dir) {
        CreateDirectoryW(out_dir, NULL);
    }
    return true;
}

kc_file_state_t kc_read_file_w(const wchar_t *path, size_t max_bytes, char **out_buf, size_t *out_len) {
    if (!path || !out_buf || !out_len) {
        return KC_FILE_BAD;
    }
    *out_buf = NULL;
    *out_len = 0U;
    HANDLE h = INVALID_HANDLE_VALUE;
    /* Backup and antivirus programs lock a file for a moment after it changes. */
    for (int attempt = 0; attempt < 15; ++attempt) {
        h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            break;
        }
        DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
            return KC_FILE_MISSING;
        }
        if (err != ERROR_SHARING_VIOLATION && err != ERROR_ACCESS_DENIED) {
            break;
        }
        Sleep(20U);
    }
    if (h == INVALID_HANDLE_VALUE) {
        return KC_FILE_BUSY;
    }
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz)) {
        CloseHandle(h);
        return KC_FILE_BUSY;
    }
    if (sz.QuadPart <= 0 || (uint64_t)sz.QuadPart > (uint64_t)max_bytes) {
        CloseHandle(h);
        return KC_FILE_BAD;
    }
    size_t len = (size_t)sz.QuadPart;
    char *buf = (char *)malloc(len + 1U);
    size_t total_rd = 0U;
    while (buf && total_rd < len) {
        DWORD chunk = 0U;
        if (!ReadFile(h, buf + total_rd, (DWORD)(len - total_rd), &chunk, NULL) || chunk == 0U) {
            break;
        }
        total_rd += (size_t)chunk;
    }
    CloseHandle(h);
    if (!buf || total_rd < len) {
        free(buf);
        return KC_FILE_BUSY;
    }
    buf[len] = '\0';
    *out_buf = buf;
    *out_len = len;
    return KC_FILE_OK;
}

static volatile LONG g_kc_cfg_tmp_seq = 0;

bool kc_write_file_atomic_w(const wchar_t *path, const char *data, size_t len) {
    if (!path || !path[0] || !data || len == 0U || len > 0x7FFFFFFFU) {
        return false;
    }
    wchar_t tmp[MAX_PATH + 64];
    LONG seq = InterlockedIncrement(&g_kc_cfg_tmp_seq);
    int tn = _snwprintf(tmp, MAX_PATH + 64, L"%ls.%lu.%lu.%ld.tmp",
                        path,
                        (unsigned long)GetCurrentProcessId(),
                        (unsigned long)GetCurrentThreadId(),
                        (long)seq);
    if (tn <= 0 || tn >= MAX_PATH + 64) {
        return false;
    }
    tmp[MAX_PATH + 63] = L'\0';

    HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0U, NULL, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    size_t written = 0U;
    BOOL ok = TRUE;
    while (written < len) {
        size_t rem = len - written;
        DWORD want = (rem > 0x40000000U) ? 0x40000000U : (DWORD)rem;
        DWORD wr = 0U;
        if (!WriteFile(h, data + written, want, &wr, NULL) || wr == 0U) {
            ok = FALSE;
            break;
        }
        written += (size_t)wr;
    }
    if (ok && written == len) {
        FlushFileBuffers(h);
    }
    CloseHandle(h);
    if (!ok || written != len) {
        DeleteFileW(tmp);
        return false;
    }
    /* Another program may be reading the old file at this moment. */
    for (int attempt = 0; !MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH); ++attempt) {
        DWORD err = GetLastError();
        if (attempt >= 10 || (err != ERROR_ACCESS_DENIED && err != ERROR_SHARING_VIOLATION)) {
            DeleteFileW(tmp);
            return false;
        }
        Sleep(20U);
    }
    return true;
}

/* Set once the library file was read or written here, or found missing. Until then saving must not replace it. */
static volatile LONG g_kc_library_known = 0;

kc_file_state_t kc_m7_config_read_win(kc_m7_macro_library_t *out_lib) {
    if (!out_lib) {
        return KC_FILE_BAD;
    }
    kc_m7_macro_library_init(out_lib);
    wchar_t dir[MAX_PATH], path[MAX_PATH];
    if (!kc_cfg_get_named_dir(L"KeychronMouseSuite", dir, false)) {
        return KC_FILE_MISSING;
    }
    _snwprintf(path, MAX_PATH, L"%ls\\m7_config.json", dir);
    path[MAX_PATH - 1U] = L'\0';

    char *buf = NULL;
    size_t len = 0U;
    bool from_legacy = false;
    kc_file_state_t state = kc_read_file_w(path, KC_CFG_MAX_JSON_BYTES, &buf, &len);
    if (state == KC_FILE_MISSING && kc_cfg_get_named_dir(L"KeychronBatteryTray", dir, false)) {
        /* Versions before 2.0 kept the library in another folder. */
        _snwprintf(path, MAX_PATH, L"%ls\\m7_config.json", dir);
        path[MAX_PATH - 1U] = L'\0';
        from_legacy = kc_read_file_w(path, KC_CFG_MAX_JSON_BYTES, &buf, &len) == KC_FILE_OK;
    }
    if (state == KC_FILE_OK || from_legacy) {
        if (kc_m7_library_from_json(buf, len, out_lib)) {
            state = KC_FILE_OK;
        } else {
            kc_m7_macro_library_init(out_lib);
            state = from_legacy ? KC_FILE_MISSING : KC_FILE_BAD;
        }
        free(buf);
    }
    if (state == KC_FILE_OK || state == KC_FILE_MISSING) {
        InterlockedExchange(&g_kc_library_known, 1);
    }
    if (from_legacy && state == KC_FILE_OK) {
        (void)kc_m7_config_save_win(out_lib);
    }
    return state;
}

bool kc_m7_config_load_win(kc_m7_macro_library_t *out_lib) {
    return kc_m7_config_read_win(out_lib) == KC_FILE_OK;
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
    if (!g_kc_library_known && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
        return false;
    }

    char *buf = (char *)malloc(KC_CFG_MAX_JSON_BYTES);
    if (!buf) {
        return false;
    }
    size_t len = 0U;
    bool ok = kc_m7_library_to_json(lib, buf, KC_CFG_MAX_JSON_BYTES, &len) &&
              kc_write_file_atomic_w(path, buf, len);
    free(buf);
    if (ok) {
        InterlockedExchange(&g_kc_library_known, 1);
    }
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
    if (!mtx) {
        return 0U;
    }
    char *csv = NULL;
    size_t len = 0U;
    bool got = kc_read_file_w(path, KC_CFG_MAX_JSON_BYTES, &csv, &len) == KC_FILE_OK;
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
    if (!mtx) {
        return false;
    }
    char *existing = NULL;
    size_t existing_len = 0U;
    if (kc_read_file_w(path, KC_CFG_MAX_JSON_BYTES, &existing, &existing_len) == KC_FILE_BUSY) {
        kc_batt_history_unlock(mtx); /* Starting a new list now would drop the old readings. */
        return false;
    }
    kc_batt_sample_t *ring = (kc_batt_sample_t *)calloc(KC_BATT_HIST_MAX, sizeof(kc_batt_sample_t));
    enum { KC_BATT_CSV_CAP = 64U + KC_BATT_HIST_MAX * KC_BATT_HIST_ROW_MAX };
    _Static_assert(KC_BATT_CSV_CAP <= KC_CFG_MAX_JSON_BYTES, "a full battery history must stay readable");
    size_t csv_cap = KC_BATT_CSV_CAP;
    char *csv_out = (char *)malloc(csv_cap);
    if (!ring || !csv_out) {
        free(ring);
        free(csv_out);
        free(existing);
        kc_batt_history_unlock(mtx);
        return false;
    }

    size_t count = 0U;
    if (existing) {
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
    if (!mtx) {
        return false;
    }
    BOOL ok = DeleteFileW(path);
    DWORD err = GetLastError();
    kc_batt_history_unlock(mtx);
    return ok || err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND;
}

static bool kc_appearance_path(wchar_t *out, size_t cap, bool create_dir) {
    wchar_t dir[MAX_PATH];
    if (!kc_cfg_get_named_dir(L"KeychronMouseSuite", dir, create_dir)) {
        return false;
    }
    int n = _snwprintf(out, cap, L"%ls\\appearance.ini", dir);
    return n > 0 && (size_t)n < cap;
}

void kc_appearance_load_win(kc_appearance_t *out) {
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    wchar_t path[MAX_PATH];
    char *text = NULL;
    size_t len = 0U;
    if (!kc_appearance_path(path, MAX_PATH, false) ||
        kc_read_file_w(path, KC_CFG_MAX_JSON_BYTES, &text, &len) != KC_FILE_OK) {
        return;
    }
    unsigned theme = 0U, accent = 0U;
    if (sscanf(text, "theme=%u accent=%u", &theme, &accent) == 2 && theme <= 2U && accent <= 3U) {
        out->theme = theme;
        out->accent = accent;
    }
    free(text);
}

bool kc_appearance_save_win(const kc_appearance_t *look) {
    if (!look) {
        return false;
    }
    wchar_t path[MAX_PATH];
    kc_appearance_t saved;
    kc_appearance_load_win(&saved);
    if (saved.theme == look->theme && saved.accent == look->accent) {
        return true;
    }
    char text[48];
    int n = snprintf(text, sizeof(text), "theme=%u accent=%u\n", look->theme, look->accent);
    return n > 0 && kc_appearance_path(path, MAX_PATH, true) && kc_write_file_atomic_w(path, text, (size_t)n);
}

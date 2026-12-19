#include "aim_rawaccel_win.h"

#include <devpropdef.h>
#include <cfgmgr32.h>
#include <hidsdi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KC_AIM_MAX_JSON_BYTES   (128U * 1024U)
#define KC_RA_IOCTL_READ        0x88882220UL
#define KC_RA_IOCTL_GET_VERSION 0x88882228UL

static const DEVPROPKEY KC_RA_DEVPKEY_INSTANCE_ID = {
    {0x78c34fc8U, 0x104aU, 0x4acaU, {0x9e, 0xa4, 0x52, 0x4d, 0x52, 0x99, 0x6e, 0x57}}, 256U
};

static bool kc_ra_file_exists(const wchar_t *path) {
    if (!path || path[0] == L'\0') return false;
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) == 0U);
}

static bool kc_ra_find_substr_ci_a(const char *hay, const char *needle) {
    if (!hay || !needle || !needle[0]) return false;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; ++p) {
        if (_strnicmp(p, needle, nlen) == 0) return true;
    }
    return false;
}

static void kc_ra_wide_to_utf8(const wchar_t *w, char *out, size_t cap) {
    if (!out || cap == 0U) return;
    if (cap == 1U || !w || w[0] == L'\0') {
        out[0] = '\0';
        return;
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL);
    if (n > 0) {
        out[cap - 1U] = '\0';
        return;
    }
    if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        size_t wlen = wcslen(w);
        while (wlen > 0U) {
            if (w[wlen - 1U] >= 0xD800U && w[wlen - 1U] <= 0xDBFFU) {
                wlen--;
                if (wlen == 0U) break;
            }
            int u = WideCharToMultiByte(CP_UTF8, 0, w, (int)wlen, out, (int)(cap - 1U), NULL, NULL);
            if (u > 0) {
                out[u] = '\0';
                return;
            }
            wlen--;
        }
    }
    out[0] = '\0';
}

static void kc_ra_utf8_to_wide(const char *s, wchar_t *out, size_t cap) {
    if (!out || cap == 0U) return;
    if (cap == 1U || !s || s[0] == '\0') {
        out[0] = L'\0';
        return;
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, out, (int)cap);
    if (n > 0) {
        out[cap - 1U] = L'\0';
        return;
    }
    if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        size_t slen = strlen(s);
        while (slen > 0U) {
            while (slen > 0U && ((unsigned char)s[slen] & 0xC0U) == 0x80U) {
                slen--;
            }
            if (slen == 0U) break;
            int w = MultiByteToWideChar(CP_UTF8, 0, s, (int)slen, out, (int)(cap - 1U));
            if (w > 0) {
                out[w] = L'\0';
                return;
            }
            slen--;
        }
    }
    out[0] = L'\0';
}

static bool kc_ra_get_named_dir(const wchar_t *folder, wchar_t out_dir[MAX_PATH], bool create_dir) {
    wchar_t appdata[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n < 3U || n >= MAX_PATH - 64U) return false;
    bool drive_ok = ((appdata[0] >= L'A' && appdata[0] <= L'Z') ||
                     (appdata[0] >= L'a' && appdata[0] <= L'z')) &&
                    appdata[1] == L':' && appdata[2] == L'\\';
    if (!drive_ok || wcsstr(appdata, L"..") != NULL) return false;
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

static bool kc_ra_get_config_dir(wchar_t out_dir[MAX_PATH], bool create_dir) {
    return kc_ra_get_named_dir(L"KeychronMouseSuite", out_dir, create_dir);
}

static volatile LONG g_kc_ra_tmp_seq = 0;

static bool kc_ra_write_atomic(const wchar_t *path, const char *data, size_t len) {
    if (!path || !path[0] || !data || len == 0U || len > 0x7FFFFFFFU) return false;
    wchar_t tmp[MAX_PATH + 64];
    LONG seq = InterlockedIncrement(&g_kc_ra_tmp_seq);
    int tn = _snwprintf(tmp, MAX_PATH + 64, L"%ls.%lu.%lu.%ld.tmp",
                        path,
                        (unsigned long)GetCurrentProcessId(),
                        (unsigned long)GetCurrentThreadId(),
                        (long)seq);
    if (tn <= 0 || tn >= MAX_PATH + 64) return false;
    tmp[MAX_PATH + 63] = L'\0';

    HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0U, NULL, CREATE_NEW,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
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
    if (!MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp);
        return false;
    }
    return true;
}

static bool kc_ra_read_file_utf8(const wchar_t *path, char **out_buf, size_t *out_len) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > (LONGLONG)KC_AIM_MAX_JSON_BYTES) {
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

void kc_ra_probe_driver_live(kc_ra_live_info_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->state = KC_RA_DRV_NOT_INSTALLED;
    out->accel_x_mode = KC_RA_ACCEL_UNKNOWN;
    out->accel_y_mode = KC_RA_ACCEL_UNKNOWN;
    out->effective_sens_mult = 1.0;
    out->cfg.output_dpi = 1000.0;
    out->cfg.yx_ratio = 1.0;
    out->cfg.lr_ratio = 1.0;
    out->cfg.ud_ratio = 1.0;
    out->cfg.rotation_deg = 0.0;

    HANDLE drv = CreateFileW(L"\\\\.\\rawaccel", 0U, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             NULL, OPEN_EXISTING, 0U, NULL);
    if (drv == INVALID_HANDLE_VALUE) {
        return;
    }

    out->driver_installed = true;
    out->state = KC_RA_DRV_UNSUPPORTED_VER;

    int32_t ver[3] = {0, 0, 0};
    DWORD ret = 0U;
    if (!DeviceIoControl(drv, KC_RA_IOCTL_GET_VERSION, NULL, 0U,
                         ver, (DWORD)sizeof(ver), &ret, NULL) ||
        ret != sizeof(ver)) {
        CloseHandle(drv);
        return;
    }

    out->has_version = true;
    out->ver_major = ver[0];
    out->ver_minor = ver[1];
    out->ver_patch = ver[2];
    if (ver[0] != 1 || ver[1] != 7) {
        CloseHandle(drv);
        return;
    }

    uint8_t base_buf[KC_RA_V17_BASE_SIZE];
    memset(base_buf, 0, sizeof(base_buf));
    ret = 0U;
    if (!DeviceIoControl(drv, KC_RA_IOCTL_READ, NULL, 0U,
                         base_buf, KC_RA_V17_BASE_SIZE, &ret, NULL) ||
        ret != KC_RA_V17_BASE_SIZE) {
        CloseHandle(drv);
        return;
    }

    uint32_t mod_cnt = 0U;
    uint32_t dev_cnt = 0U;
    memcpy(&mod_cnt, base_buf + 32U, sizeof(mod_cnt));
    memcpy(&dev_cnt, base_buf + 36U, sizeof(dev_cnt));

    if (mod_cnt == 0U && dev_cnt == 0U) {
        (void)kc_ra_parse_driver_blob(base_buf, (size_t)ret, ver[0], ver[1], ver[2], out);
        CloseHandle(drv);
        return;
    }

    for (int attempt = 0; attempt < 2; ++attempt) {
        if (mod_cnt > KC_RA_MAX_PROFILES || dev_cnt > KC_RA_MAX_DEVICES) {
            break;
        }
        size_t need = KC_RA_V17_BASE_SIZE +
                      (size_t)mod_cnt * KC_RA_V17_MOD_SIZE +
                      (size_t)dev_cnt * KC_RA_V17_DEV_SIZE;
        if (need > KC_RA_MAX_BLOB_BYTES) {
            break;
        }
        uint8_t *full = (uint8_t *)malloc(need);
        if (!full) {
            break;
        }
        ret = 0U;
        BOOL ok = DeviceIoControl(drv, KC_RA_IOCTL_READ, NULL, 0U,
                                  full, (DWORD)need, &ret, NULL);
        if (ok && ret == (DWORD)need) {
            (void)kc_ra_parse_driver_blob(full, (size_t)ret, ver[0], ver[1], ver[2], out);
            free(full);
            break;
        }
        if (ok && ret == KC_RA_V17_BASE_SIZE && attempt == 0) {
            memcpy(&mod_cnt, full + 32U, sizeof(mod_cnt));
            memcpy(&dev_cnt, full + 36U, sizeof(dev_cnt));
            if (mod_cnt == 0U && dev_cnt == 0U) {
                (void)kc_ra_parse_driver_blob(full, (size_t)ret, ver[0], ver[1], ver[2], out);
                free(full);
                break;
            }
            free(full);
            continue;
        }
        free(full);
        break;
    }

    CloseHandle(drv);
}

void kc_ra_probe_status(const char *saved_writer_utf8, kc_ra_status_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));

    kc_ra_probe_driver_live(&out->live);
    out->driver_installed = out->live.driver_installed;

    if (saved_writer_utf8 && saved_writer_utf8[0] != '\0') {
        wchar_t sw[MAX_PATH];
        kc_ra_utf8_to_wide(saved_writer_utf8, sw, MAX_PATH);
        if (kc_ra_file_exists(sw)) {
            wcsncpy(out->writer_path, sw, MAX_PATH - 1U);
            out->writer_found = true;
            return;
        }
    }

    wchar_t cand[MAX_PATH] = L"";
    wchar_t exe_dir[MAX_PATH] = L"";
    DWORD mlen = GetModuleFileNameW(NULL, exe_dir, MAX_PATH);
    if (mlen > 0U && mlen < MAX_PATH) {
        wchar_t *sl = wcsrchr(exe_dir, L'\\');
        if (sl) {
            *sl = L'\0';
            int cn = _snwprintf(cand, MAX_PATH, L"%ls\\writer.exe", exe_dir);
            if (cn > 0 && cn < MAX_PATH && kc_ra_file_exists(cand)) {
                wcsncpy(out->writer_path, cand, MAX_PATH - 1U);
                out->writer_found = true;
                return;
            }
        }
    }

    static const wchar_t *k_fixed[] = {
        L"C:\\Program Files\\RawAccel\\writer.exe",
        L"C:\\Program Files (x86)\\RawAccel\\writer.exe",
        L"C:\\RawAccel\\writer.exe"
    };
    for (size_t i = 0U; i < sizeof(k_fixed) / sizeof(k_fixed[0]); ++i) {
        if (kc_ra_file_exists(k_fixed[i])) {
            wcsncpy(out->writer_path, k_fixed[i], MAX_PATH - 1U);
            out->writer_found = true;
            return;
        }
    }

    wchar_t env[MAX_PATH] = L"";
    DWORD elen = GetEnvironmentVariableW(L"LOCALAPPDATA", env, MAX_PATH);
    if (elen > 0U && elen < MAX_PATH) {
        int cn = _snwprintf(cand, MAX_PATH, L"%ls\\RawAccel\\writer.exe", env);
        if (cn > 0 && cn < MAX_PATH && kc_ra_file_exists(cand)) {
            wcsncpy(out->writer_path, cand, MAX_PATH - 1U);
            out->writer_found = true;
            return;
        }
    }
    elen = GetEnvironmentVariableW(L"USERPROFILE", env, MAX_PATH);
    if (elen > 0U && elen < MAX_PATH) {
        static const wchar_t *k_sub[] = {
            L"%ls\\scoop\\apps\\rawaccel\\current\\writer.exe",
            L"%ls\\RawAccel\\writer.exe"
        };
        for (size_t i = 0U; i < sizeof(k_sub) / sizeof(k_sub[0]); ++i) {
            int cn = _snwprintf(cand, MAX_PATH, k_sub[i], env);
            if (cn > 0 && cn < MAX_PATH && kc_ra_file_exists(cand)) {
                wcsncpy(out->writer_path, cand, MAX_PATH - 1U);
                out->writer_found = true;
                return;
            }
        }
    }

    wchar_t *path_env = (wchar_t *)calloc(32768U, sizeof(wchar_t));
    if (path_env) {
        DWORD plen = GetEnvironmentVariableW(L"PATH", path_env, 32768U);
        if (plen > 0U && plen < 32768U) {
            DWORD sp = SearchPathW(path_env, L"writer.exe", NULL, MAX_PATH, cand, NULL);
            if (sp > 0U && sp < MAX_PATH && kc_ra_file_exists(cand)) {
                wcsncpy(out->writer_path, cand, MAX_PATH - 1U);
                out->writer_path[MAX_PATH - 1U] = L'\0';
                out->writer_found = true;
            }
        }
        free(path_env);
    }
}

static bool kc_ra_is_keychron_mouse_hwid(const char *id_a) {
    if (!id_a || !kc_ra_find_substr_ci_a(id_a, "VID_3434")) {
        return false;
    }
    static const char *k_mouse_pids[] = {
        "PID_D028", "PID_D056", "PID_D048", "PID_D049", "PID_D025", "PID_D026", "PID_D027"
    };
    for (size_t i = 0U; i < sizeof(k_mouse_pids) / sizeof(k_mouse_pids[0]); ++i) {
        if (kc_ra_find_substr_ci_a(id_a, k_mouse_pids[i])) {
            return true;
        }
    }
    return false;
}

static void kc_ra_add_device_unique(kc_ra_device_entry_t *arr,
                                    size_t *cnt,
                                    size_t max_out,
                                    const char *name,
                                    const char *id) {
    if (!arr || !cnt || *cnt >= max_out || !id || !id[0]) return;
    for (size_t i = 0U; i < *cnt; ++i) {
        if (_stricmp(arr[i].id, id) == 0) {
            return;
        }
    }
    snprintf(arr[*cnt].name, sizeof(arr[*cnt].name), "%s",
             (name && name[0]) ? name : "Keychron M7 8K");
    snprintf(arr[*cnt].id, sizeof(arr[*cnt].id), "%s", id);
    (*cnt)++;
}

size_t kc_ra_collect_keychron_devices(kc_ra_device_entry_t *out, size_t max_out) {
    if (!out || max_out == 0U) return 0U;
    size_t cnt = 0U;

    UINT num_devs = 0U;
    RAWINPUTDEVICELIST *list = NULL;
    for (int tries = 0; tries < 2; ++tries) {
        if (GetRawInputDeviceList(NULL, &num_devs, (UINT)sizeof(RAWINPUTDEVICELIST)) != 0U || num_devs == 0U) {
            break;
        }
        list = (RAWINPUTDEVICELIST *)calloc(num_devs, sizeof(RAWINPUTDEVICELIST));
        if (!list) break;
        UINT got = GetRawInputDeviceList(list, &num_devs, (UINT)sizeof(RAWINPUTDEVICELIST));
        if (got != (UINT)-1) {
            num_devs = got;
            break;
        }
        DWORD err = GetLastError();
        free(list);
        list = NULL;
        if (err != ERROR_INSUFFICIENT_BUFFER) {
            num_devs = 0U;
            break;
        }
    }
    if (list) {
        for (UINT i = 0U; i < num_devs; ++i) {
            if (list[i].dwType != RIM_TYPEMOUSE) continue;

            UINT name_len = 0U;
            if (GetRawInputDeviceInfoW(list[i].hDevice, RIDI_DEVICENAME, NULL, &name_len) == (UINT)-1 ||
                name_len == 0U || name_len > 1024U) {
                continue;
            }
            wchar_t *iface = (wchar_t *)calloc(name_len + 1U, sizeof(wchar_t));
            if (!iface) continue;

            if (GetRawInputDeviceInfoW(list[i].hDevice, RIDI_DEVICENAME, iface, &name_len) != (UINT)-1) {
                DEVPROPTYPE ptype = 0U;
                ULONG id_bytes = 0U;
                CONFIGRET cr = CM_Get_Device_Interface_PropertyW(
                    iface, &KC_RA_DEVPKEY_INSTANCE_ID, &ptype, NULL, &id_bytes, 0U);
                wchar_t id_w[512];
                if ((cr == CR_BUFFER_SMALL || cr == CR_SUCCESS) &&
                    id_bytes > 0U && id_bytes <= sizeof(id_w) - sizeof(wchar_t)) {
                    memset(id_w, 0, sizeof(id_w));
                    ULONG buf_sz = (ULONG)sizeof(id_w);
                    cr = CM_Get_Device_Interface_PropertyW(
                        iface, &KC_RA_DEVPKEY_INSTANCE_ID, &ptype, (PBYTE)id_w, &buf_sz, 0U);
                    id_w[511] = L'\0';
                    if (cr == CR_SUCCESS && ptype == DEVPROP_TYPE_STRING) {
                        /* Match RawAccel wrapper/input.h: strip trailing \<instance> */
                        wchar_t *last_sl = wcsrchr(id_w, L'\\');
                        if (last_sl) *last_sl = L'\0';

                        char id_a[200];
                        kc_ra_wide_to_utf8(id_w, id_a, sizeof(id_a));
                        if (kc_ra_is_keychron_mouse_hwid(id_a)) {
                            char prod_a[128] = "Keychron M7 8K";
                            HANDLE hd = CreateFileW(iface, 0U, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                                    NULL, OPEN_EXISTING, 0U, NULL);
                            if (hd != INVALID_HANDLE_VALUE) {
                                wchar_t pw[128] = L"";
                                if (HidD_GetProductString(hd, pw, sizeof(pw)) && pw[0] != L'\0') {
                                    pw[127] = L'\0';
                                    kc_ra_wide_to_utf8(pw, prod_a, sizeof(prod_a));
                                }
                                CloseHandle(hd);
                            }
                            kc_ra_add_device_unique(out, &cnt, max_out, prod_a, id_a);
                        }
                    }
                }
            }
            free(iface);
        }
        free(list);
    }

    /* Always include both Keychron M7 8K wired & Ultra-Link 8K wireless IDs */
    kc_ra_add_device_unique(out, &cnt, max_out,
                            "Keychron M7 8K (Ultra-Link 8K)",
                            "HID\\VID_3434&PID_D028&MI_00");
    kc_ra_add_device_unique(out, &cnt, max_out,
                            "Keychron M7 8K (USB)",
                            "HID\\VID_3434&PID_D056&MI_00");
    return cnt;
}

bool kc_ra_save_settings_file(const wchar_t *path,
                              const kc_ra_profile_fields_t *cfg,
                              bool m7_only) {
    if (!path || !cfg) return false;
    kc_ra_device_entry_t devs[KC_AIM_MAX_RA_DEVICES];
    size_t ndevs = m7_only ? kc_ra_collect_keychron_devices(devs, KC_AIM_MAX_RA_DEVICES) : 0U;

    char *buf = (char *)malloc(KC_AIM_MAX_JSON_BYTES);
    if (!buf) return false;
    size_t len = 0U;
    bool ok = kc_aim_rawaccel_to_json(cfg, "Keychron M7 8K Calibrated", m7_only, devs, ndevs,
                                      buf, KC_AIM_MAX_JSON_BYTES, &len) &&
              kc_ra_write_atomic(path, buf, len);
    free(buf);
    return ok;
}

bool kc_ra_write_default_settings_file(const kc_ra_profile_fields_t *cfg,
                                       bool m7_only,
                                       wchar_t out_path[MAX_PATH]) {
    if (!cfg || !out_path) return false;
    wchar_t dir[MAX_PATH];
    if (!kc_ra_get_config_dir(dir, true)) return false;
    int pn = _snwprintf(out_path, MAX_PATH, L"%ls\\rawaccel_m7_settings.json", dir);
    if (pn <= 0 || pn >= MAX_PATH) {
        out_path[0] = L'\0';
        return false;
    }
    out_path[MAX_PATH - 1U] = L'\0';
    return kc_ra_save_settings_file(out_path, cfg, m7_only);
}

static bool kc_ra_is_safe_local_path(const wchar_t *p) {
    if (!p || !p[0]) return false;
    size_t len = wcslen(p);
    if (len < 4U || len >= MAX_PATH) return false;
    if (!(((p[0] >= L'A' && p[0] <= L'Z') || (p[0] >= L'a' && p[0] <= L'z')) &&
          p[1] == L':' && p[2] == L'\\')) {
        return false;
    }
    if (p[len - 1U] == L'\\') return false;
    for (size_t i = 0U; i < len; ++i) {
        if (p[i] < 0x20U || p[i] == L'"') return false;
    }
    return true;
}

bool kc_ra_apply_via_writer(const wchar_t *writer_path,
                            const wchar_t *json_path,
                            wchar_t err[192]) {
    if (!kc_ra_is_safe_local_path(writer_path) || !kc_ra_is_safe_local_path(json_path) ||
        !kc_ra_file_exists(writer_path) || !kc_ra_file_exists(json_path)) {
        if (err) {
            wcsncpy(err, L"RawAccel writer.exe or settings.json path is invalid or missing.", 191);
            err[191] = L'\0';
        }
        return false;
    }
    const wchar_t *base = wcsrchr(writer_path, L'\\');
    if (!base || _wcsicmp(base + 1, L"writer.exe") != 0) {
        if (err) {
            wcsncpy(err, L"Selected executable must be writer.exe.", 191);
            err[191] = L'\0';
        }
        return false;
    }

    wchar_t cmd[MAX_PATH * 2 + 16];
    int cn = _snwprintf(cmd, sizeof(cmd) / sizeof(cmd[0]), L"\"%ls\" \"%ls\"", writer_path, json_path);
    if (cn <= 0 || (size_t)cn >= sizeof(cmd) / sizeof(cmd[0])) {
        if (err) {
            wcsncpy(err, L"RawAccel command line overflow.", 191);
            err[191] = L'\0';
        }
        return false;
    }
    cmd[(sizeof(cmd) / sizeof(cmd[0])) - 1U] = L'\0';

    wchar_t writer_dir[MAX_PATH];
    wcsncpy(writer_dir, writer_path, MAX_PATH - 1U);
    writer_dir[MAX_PATH - 1U] = L'\0';
    wchar_t *dsl = wcsrchr(writer_dir, L'\\');
    const wchar_t *cwd_dir = NULL;
    if (dsl) {
        if (dsl == writer_dir + 2U && writer_dir[1] == L':') {
            dsl[1] = L'\0';
        } else {
            *dsl = L'\0';
        }
        cwd_dir = writer_dir;
    }

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    if (!CreateProcessW(writer_path, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, cwd_dir, &si, &pi)) {
        if (err) {
            _snwprintf(err, 192, L"Failed to launch RawAccel writer.exe (error %lu).",
                       (unsigned long)GetLastError());
            err[191] = L'\0';
        }
        return false;
    }

    DWORD wait_res = WaitForSingleObject(pi.hProcess, 8000U);
    DWORD exit_code = 1U;
    bool ok = (wait_res == WAIT_OBJECT_0) && GetExitCodeProcess(pi.hProcess, &exit_code) && (exit_code == 0U);
    if (wait_res != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 1U);
        WaitForSingleObject(pi.hProcess, 2000U);
    }
    if (!ok && err) {
        if (wait_res != WAIT_OBJECT_0) {
            wcsncpy(err, L"RawAccel writer.exe timed out (check driver installation or close blocking dialog).", 191);
        } else {
            _snwprintf(err, 192, L"RawAccel writer.exe exited with code %lu (check driver installation).",
                       (unsigned long)exit_code);
        }
        err[191] = L'\0';
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok;
}

bool kc_aim_load_persist(kc_aim_persist_t *out) {
    if (!out) return false;
    kc_aim_persist_init(out);

    wchar_t dir[MAX_PATH];
    if (!kc_ra_get_config_dir(dir, false)) return false;
    wchar_t path[MAX_PATH];
    int pn = _snwprintf(path, MAX_PATH, L"%ls\\m7_aim_calib.json", dir);
    if (pn <= 0 || pn >= MAX_PATH) return false;
    path[MAX_PATH - 1U] = L'\0';

    char *buf = NULL;
    size_t len = 0U;
    bool from_legacy = false;
    if (!kc_ra_read_file_utf8(path, &buf, &len)) {
        wchar_t legacy_dir[MAX_PATH];
        if (!kc_ra_get_named_dir(L"KeychronBatteryTray", legacy_dir, false)) return false;
        wchar_t legacy_path[MAX_PATH];
        int lpn = _snwprintf(legacy_path, MAX_PATH, L"%ls\\m7_aim_calib.json", legacy_dir);
        if (lpn <= 0 || lpn >= MAX_PATH) return false;
        legacy_path[MAX_PATH - 1U] = L'\0';
        if (!kc_ra_read_file_utf8(legacy_path, &buf, &len)) return false;
        from_legacy = true;
    }
    bool ok = kc_aim_persist_from_json(buf, len, out);
    free(buf);
    if (!ok) {
        kc_aim_persist_init(out);
    } else if (from_legacy) {
        (void)kc_aim_save_persist(out);
    }
    return ok;
}

bool kc_aim_save_persist(const kc_aim_persist_t *st) {
    if (!st) return false;
    wchar_t dir[MAX_PATH];
    if (!kc_ra_get_config_dir(dir, true)) return false;
    wchar_t path[MAX_PATH];
    int pn = _snwprintf(path, MAX_PATH, L"%ls\\m7_aim_calib.json", dir);
    if (pn <= 0 || pn >= MAX_PATH) return false;
    path[MAX_PATH - 1U] = L'\0';

    char *buf = (char *)malloc(KC_AIM_MAX_JSON_BYTES);
    if (!buf) return false;
    size_t len = 0U;
    bool ok = kc_aim_persist_to_json(st, buf, KC_AIM_MAX_JSON_BYTES, &len) &&
              kc_ra_write_atomic(path, buf, len);
    free(buf);
    return ok;
}

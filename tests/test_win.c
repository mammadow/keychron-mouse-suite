#include "aim_rawaccel_win.h"
#include "gui_storage_win.h"
#include "icon_render.h"
#include "glyph_blit.h"
#include "hid_win.h"
#include "osd_win.h"
#include "settings_win.h"
#include "updater_win.h"
#include "version.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KC_CHECK(cond)                                                          \
    do {                                                                        \
        if (!(cond)) {                                                          \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            exit(1);                                                            \
        }                                                                       \
    } while (0)

typedef enum kc_fg_expect {
    KC_FG_WHITE = 0,
    KC_FG_DARK,
    KC_FG_RED,
    KC_FG_GREEN,
    KC_FG_GRAY,
    KC_FG_YELLOW,
    KC_FG_CYAN
} kc_fg_expect_t;

static void verify_hicon_layout(HICON hicon,
                                int size,
                                kc_fg_expect_t fg,
                                int expected_min_h,
                                int expected_max_h) {
    KC_CHECK(hicon != NULL);

    ICONINFO ii;
    memset(&ii, 0, sizeof(ii));
    KC_CHECK(GetIconInfo(hicon, &ii) != FALSE);
    KC_CHECK(ii.hbmColor != NULL);

    HDC dc = GetDC(NULL);
    KC_CHECK(dc != NULL);

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = size;
    bmi.bmiHeader.biHeight = -size;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    uint32_t *pixels = (uint32_t *)calloc((size_t)size * (size_t)size, sizeof(uint32_t));
    KC_CHECK(pixels != NULL);

    int rows = GetDIBits(dc, ii.hbmColor, 0, (UINT)size, pixels, &bmi, DIB_RGB_COLORS);
    KC_CHECK(rows == size);

    int lit_pixels = 0;
    int transparent_pixels = 0;
    int min_x = size, min_y = size, max_x = -1, max_y = -1;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            uint32_t px = pixels[y * size + x];
            uint8_t a = (uint8_t)((px >> 24) & 0xFFU);
            uint8_t r = (uint8_t)((px >> 16) & 0xFFU);
            uint8_t g = (uint8_t)((px >> 8) & 0xFFU);
            if (a == 0U) {
                transparent_pixels++;
            } else {
                lit_pixels++;
                if (x < min_x) min_x = x;
                if (x > max_x) max_x = x;
                if (y < min_y) min_y = y;
                if (y > max_y) max_y = y;
                if (fg == KC_FG_DARK) {
                    KC_CHECK(r <= 24U);
                } else if (fg == KC_FG_RED) {
                    KC_CHECK(r >= g);
                } else if (fg == KC_FG_GREEN) {
                    uint8_t b = (uint8_t)(px & 0xFFU);
                    KC_CHECK(g >= r && g >= b);
                } else if (fg == KC_FG_GRAY) {
                    uint8_t b = (uint8_t)(px & 0xFFU);
                    KC_CHECK(r == g && g == b && r <= a);
                } else if (fg == KC_FG_YELLOW) {
                    uint8_t b = (uint8_t)(px & 0xFFU);
                    KC_CHECK(r >= g && g >= b);
                } else if (fg == KC_FG_CYAN) {
                    uint8_t b = (uint8_t)(px & 0xFFU);
                    KC_CHECK(b >= g && g >= r);
                } else {
                    KC_CHECK(r <= a);
                }
            }
        }
    }
    KC_CHECK(lit_pixels > 0);
    KC_CHECK(transparent_pixels > 0);

    int gh = max_y - min_y + 1;
    if (expected_min_h > 0) {
        KC_CHECK(gh >= expected_min_h && gh <= expected_max_h);
    }

    free(pixels);
    ReleaseDC(NULL, dc);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    if (ii.hbmColor) DeleteObject(ii.hbmColor);
}

static void put_file(const wchar_t *path, const char *text) {
    FILE *f = _wfopen(path, L"wb");
    KC_CHECK(f != NULL);
    KC_CHECK(fputs(text, f) >= 0);
    KC_CHECK(fclose(f) == 0);
}

static bool file_is(const wchar_t *path, const char *text) {
    char *got = NULL;
    size_t len = 0U;
    bool same = kc_read_file_w(path, 65536U, &got, &len) == KC_FILE_OK && len == strlen(text) && memcmp(got, text, len) == 0;
    free(got);
    return same;
}

/* A settings file that cannot be read must never be replaced by an empty one. Runs before anything else here
 * reads or writes the library, because one good read allows saving for the rest of the process. */
static void test_unreadable_files_are_kept(void) {
    static const char k_damaged[] = "{\"profile_names\":[\"Work\"";
    wchar_t old_appdata[MAX_PATH] = L"", root[MAX_PATH], dir[MAX_PATH], old_dir[MAX_PATH], path[MAX_PATH], old_path[MAX_PATH];
    DWORD old_len = GetEnvironmentVariableW(L"APPDATA", old_appdata, MAX_PATH);
    DWORD n = GetTempPathW(MAX_PATH, root);
    KC_CHECK(n > 0U && n < MAX_PATH - 80U);
    _snwprintf(root + n, MAX_PATH - n, L"kc_unreadable_%lu", (unsigned long)GetCurrentProcessId());
    _snwprintf(dir, MAX_PATH, L"%.180ls\\KeychronMouseSuite", root);
    _snwprintf(old_dir, MAX_PATH, L"%.180ls\\KeychronBatteryTray", root);
    KC_CHECK(CreateDirectoryW(root, NULL) && CreateDirectoryW(dir, NULL) && CreateDirectoryW(old_dir, NULL));
    KC_CHECK(SetEnvironmentVariableW(L"APPDATA", root));

    char *text = NULL;
    size_t len = 7U;
    _snwprintf(path, MAX_PATH, L"%.200ls\\states.txt", dir);
    KC_CHECK(kc_read_file_w(path, 16U, &text, &len) == KC_FILE_MISSING && text == NULL && len == 0U);
    put_file(path, "");
    KC_CHECK(kc_read_file_w(path, 16U, &text, &len) == KC_FILE_BAD && text == NULL);
    put_file(path, "0123456789abcdefg");
    KC_CHECK(kc_read_file_w(path, 16U, &text, &len) == KC_FILE_BAD && text == NULL);
    KC_CHECK(kc_read_file_w(path, 17U, &text, &len) == KC_FILE_OK && len == 17U && text[16] == 'g' && text[17] == '\0');
    free(text);
    HANDLE hold = CreateFileW(path, GENERIC_READ, 0U, NULL, OPEN_EXISTING, 0U, NULL);
    KC_CHECK(hold != INVALID_HANDLE_VALUE);
    KC_CHECK(kc_read_file_w(path, 17U, &text, &len) == KC_FILE_BUSY && text == NULL);
    KC_CHECK(!kc_write_file_atomic_w(path, "new", 3U)); /* nothing is left behind, checked by RemoveDirectory below */
    CloseHandle(hold);
    KC_CHECK(kc_write_file_atomic_w(path, "new", 3U) && file_is(path, "new"));
    DeleteFileW(path);

    /* Macros, names and app rules */
    kc_m7_macro_library_t *lib = (kc_m7_macro_library_t *)calloc(1U, sizeof(*lib));
    KC_CHECK(lib != NULL);
    _snwprintf(path, MAX_PATH, L"%.200ls\\m7_config.json", dir);
    _snwprintf(old_path, MAX_PATH, L"%.200ls\\m7_config.json", old_dir);
    put_file(path, k_damaged);
    kc_m7_macro_library_init(lib);
    snprintf(lib->profile_names[0], sizeof(lib->profile_names[0]), "Legacy");
    char *old_json = (char *)malloc(65536U);
    KC_CHECK(old_json != NULL && kc_m7_library_to_json(lib, old_json, 65536U, &len));
    put_file(old_path, old_json);
    free(old_json);
    KC_CHECK(kc_m7_config_read_win(lib) == KC_FILE_BAD);
    KC_CHECK(strcmp(lib->profile_names[0], "Legacy") != 0); /* an old copy does not replace a newer file */
    KC_CHECK(!kc_m7_config_save_win(lib) && file_is(path, k_damaged));
    hold = CreateFileW(path, GENERIC_READ, 0U, NULL, OPEN_EXISTING, 0U, NULL);
    KC_CHECK(hold != INVALID_HANDLE_VALUE);
    KC_CHECK(kc_m7_config_read_win(lib) == KC_FILE_BUSY && !kc_m7_config_save_win(lib));
    CloseHandle(hold);
    KC_CHECK(file_is(path, k_damaged));
    DeleteFileW(path);
    KC_CHECK(kc_m7_config_read_win(lib) == KC_FILE_OK && strcmp(lib->profile_names[0], "Legacy") == 0);
    KC_CHECK(GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES); /* copied to the new folder */
    KC_CHECK(kc_m7_config_save_win(lib));
    DeleteFileW(path);
    DeleteFileW(old_path);
    KC_CHECK(kc_m7_config_read_win(lib) == KC_FILE_MISSING && kc_m7_config_save_win(lib));
    DeleteFileW(path);
    free(lib);

    /* Aim Lab results */
    kc_aim_persist_t aim;
    _snwprintf(path, MAX_PATH, L"%.200ls\\m7_aim_calib.json", dir);
    put_file(path, "not json");
    KC_CHECK(kc_aim_read_persist(&aim) == KC_FILE_BAD && !kc_aim_save_persist(&aim) && file_is(path, "not json"));
    hold = CreateFileW(path, GENERIC_READ, 0U, NULL, OPEN_EXISTING, 0U, NULL);
    KC_CHECK(hold != INVALID_HANDLE_VALUE);
    KC_CHECK(kc_aim_read_persist(&aim) == KC_FILE_BUSY && !kc_aim_save_persist(&aim));
    CloseHandle(hold);
    KC_CHECK(file_is(path, "not json"));
    DeleteFileW(path);
    KC_CHECK(kc_aim_read_persist(&aim) == KC_FILE_MISSING && kc_aim_save_persist(&aim));
    DeleteFileW(path);

    /* Battery history */
    kc_batt_sample_t first = {1700000000ULL, 88U, false, 2000U, false, 1U}, second = {1700003600ULL, 85U, false, 2000U, false, 1U};
    kc_batt_sample_t got[4];
    KC_CHECK(kc_batt_history_record_win(&first));
    KC_CHECK(kc_batt_history_get_path_win(path, MAX_PATH, false));
    hold = CreateFileW(path, GENERIC_READ, FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0U, NULL);
    KC_CHECK(hold != INVALID_HANDLE_VALUE);
    KC_CHECK(!kc_batt_history_record_win(&second));
    CloseHandle(hold);
    KC_CHECK(kc_batt_history_record_win(&second));
    KC_CHECK(kc_batt_history_load_win(got, 4U) == 2U && got[0].pct == 88U && got[1].pct == 85U);
    KC_CHECK(kc_batt_history_clear_win());
    DeleteFileW(path);

    SetEnvironmentVariableW(L"APPDATA", (old_len > 0U && old_len < MAX_PATH) ? old_appdata : NULL);
    KC_CHECK(RemoveDirectoryW(dir) && RemoveDirectoryW(old_dir) && RemoveDirectoryW(root));
}

int main(void) {
    test_unreadable_files_are_kept();
    int size = kc_query_tray_icon_size(NULL);
    KC_CHECK(size >= 16);

    kc_icon_cache_t cache;
    kc_icon_cache_init(&cache);

    HICON h46 = kc_icon_cache_get(&cache, "46", 24, false, KC_TONE_NORMAL);
    verify_hicon_layout(h46, 24, KC_FG_WHITE, 11, 15);

    HICON h46_again = kc_icon_cache_get(&cache, "46", 24, false, KC_TONE_NORMAL);
    KC_CHECK(h46_again == h46);

    /* Low-battery, charging, and stale-sleep icon variants use distinct HICONs. */
    HICON h12_norm = kc_icon_cache_get(&cache, "12", 24, false, KC_TONE_NORMAL);
    HICON h12_low = kc_icon_cache_get(&cache, "12", 24, false, KC_TONE_LOW);
    HICON h12_chg = kc_icon_cache_get(&cache, "12", 24, false, KC_TONE_CHARGING);
    HICON h12_stale = kc_icon_cache_get(&cache, "12", 24, false, KC_TONE_STALE);
    KC_CHECK(h12_low != h12_norm && h12_chg != h12_norm && h12_chg != h12_low);
    KC_CHECK(h12_stale != h12_norm && h12_stale != h12_low && h12_stale != h12_chg);
    verify_hicon_layout(h12_low, 24, KC_FG_RED, 11, 15);
    verify_hicon_layout(h12_chg, 24, KC_FG_GREEN, 11, 15);
    verify_hicon_layout(h12_stale, 24, KC_FG_GRAY, 11, 15);

    HICON h100_24 = kc_icon_cache_get(&cache, "100", 24, false, KC_TONE_NORMAL);
    verify_hicon_layout(h100_24, 24, KC_FG_WHITE, 10, 14);

    HICON h100_16 = kc_icon_cache_get(&cache, "100", 16, false, KC_TONE_NORMAL);
    verify_hicon_layout(h100_16, 16, KC_FG_WHITE, 7, 9);

    HICON hdash = kc_icon_cache_get(&cache, "--", 16, false, KC_TONE_NORMAL);
    verify_hicon_layout(hdash, 16, KC_FG_WHITE, 1, 3);

    HICON herr = kc_icon_cache_get(&cache, "!", 16, false, KC_TONE_NORMAL);
    verify_hicon_layout(herr, 16, KC_FG_WHITE, 7, 9);

    HICON h46_light = kc_icon_cache_get(&cache, "46", 24, true, KC_TONE_NORMAL);
    verify_hicon_layout(h46_light, 24, KC_FG_DARK, 11, 15);
    KC_CHECK(cache.count == 1U);

    HICON h12_light_low = kc_icon_cache_get(&cache, "12", 24, true, KC_TONE_LOW);
    verify_hicon_layout(h12_light_low, 24, KC_FG_RED, 11, 15);

    HICON h46_light_chg = kc_icon_cache_get(&cache, "46", 24, true, KC_TONE_CHARGING);
    verify_hicon_layout(h46_light_chg, 24, KC_FG_GREEN, 11, 15);

    HICON h46_light_stale = kc_icon_cache_get(&cache, "46", 24, true, KC_TONE_STALE);
    verify_hicon_layout(h46_light_stale, 24, KC_FG_GRAY, 11, 15);

    HICON h25_yellow_dark = kc_icon_cache_get(&cache, "25", 24, false, KC_TONE_CHARGE_SOON);
    verify_hicon_layout(h25_yellow_dark, 24, KC_FG_YELLOW, 11, 15);
    HICON h25_yellow_light = kc_icon_cache_get(&cache, "25", 24, true, KC_TONE_CHARGE_SOON);
    verify_hicon_layout(h25_yellow_light, 24, KC_FG_YELLOW, 11, 15);

    HICON h80_cyan_light = kc_icon_cache_get(&cache, "80", 24, true, KC_TONE_CHARGE_LIMIT);
    verify_hicon_layout(h80_cyan_light, 24, KC_FG_CYAN, 11, 15);
    HICON h80_cyan_dark = kc_icon_cache_get(&cache, "80", 24, false, KC_TONE_CHARGE_LIMIT);
    verify_hicon_layout(h80_cyan_dark, 24, KC_FG_CYAN, 11, 15);
    KC_CHECK(h80_cyan_dark != h25_yellow_dark);

    /* High-DPI 32px and 48px icon rendering checks */
    HICON h85_32 = kc_icon_cache_get(&cache, "85", 32, false, KC_TONE_NORMAL);
    verify_hicon_layout(h85_32, 32, KC_FG_WHITE, 14, 22);
    HICON h85_48 = kc_icon_cache_get(&cache, "85", 48, true, KC_TONE_CHARGING);
    verify_hicon_layout(h85_48, 48, KC_FG_GREEN, 20, 34);

    /* Verify Registry persistence round-trip for Battery Protector using PID-isolated keys. */
    DWORD pid = GetCurrentProcessId();
    wchar_t test_subkey[96];
    _snwprintf(test_subkey, 96, L"Software\\KeychronMouseSuite_TestProtector_%lu", (unsigned long)pid);
    test_subkey[95] = L'\0';
    RegDeleteKeyW(HKEY_CURRENT_USER, test_subkey);
    kc_protector_persist_t saved = {
        .mode = (uint8_t)KC_PROT_BALANCED,
        .laptop_guard = false,
        .calibrating = true,
        .cum_charged_pct = 1420U,
        .last_cal_unix = 1712345678ULL,
        .cal_snooze_until = 1712950478ULL
    };
    kc_protector_save_at(test_subkey, &saved);
    kc_protector_persist_t loaded;
    kc_protector_load_at(test_subkey, &loaded, 1713000000ULL);
    RegDeleteKeyW(HKEY_CURRENT_USER, test_subkey);
    KC_CHECK(loaded.mode == KC_PROT_BALANCED);
    KC_CHECK(!loaded.laptop_guard);
    KC_CHECK(loaded.calibrating);
    KC_CHECK(loaded.cum_charged_pct == 1420U);
    KC_CHECK(loaded.last_cal_unix == 1712345678ULL);
    KC_CHECK(loaded.cal_snooze_until == 1712950478ULL);

    /* Verify partial-primary Registry migration from legacy subkey persists to primary key. */
    wchar_t mig_new[96], mig_old[96];
    _snwprintf(mig_new, 96, L"Software\\KeychronMouseSuite_TestMigNew_%lu", (unsigned long)pid);
    _snwprintf(mig_old, 96, L"Software\\KeychronMouseSuite_TestMigOld_%lu", (unsigned long)pid);
    mig_new[95] = L'\0';
    mig_old[95] = L'\0';
    RegDeleteKeyW(HKEY_CURRENT_USER, mig_new);
    RegDeleteKeyW(HKEY_CURRENT_USER, mig_old);
    kc_protector_save_at(mig_old, &saved);
    {
        HKEY hk = NULL;
        DWORD poll_v = 15UL;
        KC_CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, mig_new, 0, NULL, 0,
                                 KEY_SET_VALUE, NULL, &hk, NULL) == ERROR_SUCCESS);
        KC_CHECK(RegSetValueExW(hk, L"PollMinutes", 0, REG_DWORD,
                                (const BYTE *)&poll_v, sizeof(poll_v)) == ERROR_SUCCESS);
        RegCloseKey(hk);
    }
    kc_protector_persist_t mig_loaded;
    kc_protector_load_migrating(mig_new, mig_old, &mig_loaded, 1713000000ULL);
    KC_CHECK(mig_loaded.mode == KC_PROT_BALANCED);
    KC_CHECK(!mig_loaded.laptop_guard);
    KC_CHECK(mig_loaded.calibrating);
    KC_CHECK(mig_loaded.cum_charged_pct == 1420U);
    KC_CHECK(mig_loaded.last_cal_unix == 1712345678ULL);
    KC_CHECK(mig_loaded.cal_snooze_until == 1712950478ULL);
    RegDeleteKeyW(HKEY_CURRENT_USER, mig_old);
    kc_protector_persist_t mig_loaded2;
    kc_protector_load_at(mig_new, &mig_loaded2, 1713000000ULL);
    RegDeleteKeyW(HKEY_CURRENT_USER, mig_new);
    KC_CHECK(mig_loaded2.mode == KC_PROT_BALANCED);
    KC_CHECK(!mig_loaded2.laptop_guard);
    KC_CHECK(mig_loaded2.calibrating);
    KC_CHECK(mig_loaded2.cum_charged_pct == 1420U);
    KC_CHECK(mig_loaded2.last_cal_unix == 1712345678ULL);
    KC_CHECK(mig_loaded2.cal_snooze_until == 1712950478ULL);

    /* Switch back to light taskbar and verify compact MRU eviction keeps cache bounded to 16. */
    KC_CHECK(kc_icon_cache_get(&cache, "10", 24, true, KC_TONE_NORMAL) != NULL);
    HICON h_keep = kc_icon_cache_get(&cache, "10", 24, true, KC_TONE_NORMAL);
    for (int pct = 11; pct < 11 + (int)KC_ICON_CACHE_CAP - 1; ++pct) {
        char buf[8];
        snprintf(buf, sizeof(buf), "%d", pct);
        KC_CHECK(kc_icon_cache_get(&cache, buf, 24, true, KC_TONE_NORMAL) != NULL);
    }
    KC_CHECK(cache.count == KC_ICON_CACHE_CAP);
    /* Re-touch "10" to promote it to MRU before adding extra entries. */
    KC_CHECK(kc_icon_cache_get(&cache, "10", 24, true, KC_TONE_NORMAL) == h_keep);
    KC_CHECK(kc_icon_cache_get(&cache, "99", 24, true, KC_TONE_NORMAL) != NULL);
    KC_CHECK(cache.count == KC_ICON_CACHE_CAP);
    KC_CHECK(kc_icon_cache_get(&cache, "10", 24, true, KC_TONE_NORMAL) == h_keep);

    kc_icon_cache_destroy(&cache);
    KC_CHECK(cache.count == 0U);

    /* Verify lazy bcrypt.dll SHA-256 computation against NIST vector "abc". */
    wchar_t tmp_dir[MAX_PATH];
    wchar_t tmp_file[MAX_PATH];
    DWORD tlen = GetTempPathW(MAX_PATH, tmp_dir);
    KC_CHECK(tlen > 0U && tlen < MAX_PATH - 32U);
    _snwprintf(tmp_file, MAX_PATH, L"%ls\\kc_sha_test_%lu.bin", tmp_dir, (unsigned long)GetCurrentProcessId());
    tmp_file[MAX_PATH - 1] = L'\0';
    HANDLE hf = CreateFileW(tmp_file, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    KC_CHECK(hf != INVALID_HANDLE_VALUE);
    DWORD wr = 0U;
    KC_CHECK(WriteFile(hf, "abc", 3U, &wr, NULL) && wr == 3U);
    CloseHandle(hf);
    char sha[65];
    KC_CHECK(kc_updater_sha256_file(tmp_file, sha));
    DeleteFileW(tmp_file);
    KC_CHECK(strcmp(sha, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);

    /* Verify isolated %APPDATA% legacy fallback migration for Aim Lab config. */
    {
        wchar_t orig_appdata[MAX_PATH] = L"";
        DWORD orig_n = GetEnvironmentVariableW(L"APPDATA", orig_appdata, MAX_PATH);
        wchar_t sandbox[MAX_PATH];
        _snwprintf(sandbox, MAX_PATH, L"%ls\\kc_appdata_test_%lu",
                   tmp_dir, (unsigned long)GetCurrentProcessId());
        sandbox[MAX_PATH - 1] = L'\0';
        wchar_t leg_dir[MAX_PATH], new_dir[MAX_PATH], leg_file[MAX_PATH], new_file[MAX_PATH];
        _snwprintf(leg_dir, MAX_PATH, L"%ls\\KeychronBatteryTray", sandbox);
        _snwprintf(new_dir, MAX_PATH, L"%ls\\KeychronMouseSuite", sandbox);
        _snwprintf(leg_file, MAX_PATH, L"%ls\\m7_aim_calib.json", leg_dir);
        _snwprintf(new_file, MAX_PATH, L"%ls\\m7_aim_calib.json", new_dir);
        leg_dir[MAX_PATH - 1] = L'\0';
        new_dir[MAX_PATH - 1] = L'\0';
        leg_file[MAX_PATH - 1] = L'\0';
        new_file[MAX_PATH - 1] = L'\0';

        DeleteFileW(leg_file);
        DeleteFileW(new_file);
        RemoveDirectoryW(leg_dir);
        RemoveDirectoryW(new_dir);
        RemoveDirectoryW(sandbox);

        CreateDirectoryW(sandbox, NULL);
        CreateDirectoryW(leg_dir, NULL);

        kc_aim_persist_t ap_src;
        kc_aim_persist_init(&ap_src);
        ap_src.strength_pct = 82U;
        ap_src.rotation_only = true;
        ap_src.analysis.valid = true;
        ap_src.analysis.fitted.rotation_deg = 4.25;
        char ap_json[8192];
        size_t ap_len = 0U;
        bool wrote_leg = false;
        if (kc_aim_persist_to_json(&ap_src, ap_json, sizeof(ap_json), &ap_len)) {
            HANDLE hlf = CreateFileW(leg_file, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (hlf != INVALID_HANDLE_VALUE) {
                DWORD w_n = 0U;
                wrote_leg = WriteFile(hlf, ap_json, (DWORD)ap_len, &w_n, NULL) && w_n == (DWORD)ap_len;
                CloseHandle(hlf);
            }
        }

        SetEnvironmentVariableW(L"APPDATA", sandbox);
        kc_aim_persist_t ap_got;
        bool loaded_ok = kc_aim_load_persist(&ap_got);
        DWORD new_attr = GetFileAttributesW(new_file);

        if (orig_n > 0U && orig_n < MAX_PATH) {
            SetEnvironmentVariableW(L"APPDATA", orig_appdata);
        } else {
            SetEnvironmentVariableW(L"APPDATA", NULL);
        }

        DeleteFileW(leg_file);
        DeleteFileW(new_file);
        RemoveDirectoryW(leg_dir);
        RemoveDirectoryW(new_dir);
        RemoveDirectoryW(sandbox);

        KC_CHECK(wrote_leg);
        KC_CHECK(loaded_ok);
        KC_CHECK(ap_got.strength_pct == 82U && ap_got.rotation_only);
        KC_CHECK(ap_got.analysis.valid && fabs(ap_got.analysis.fitted.rotation_deg - 4.25) < 0.01);
        KC_CHECK(new_attr != INVALID_FILE_ATTRIBUTES && (new_attr & FILE_ATTRIBUTE_DIRECTORY) == 0U);
    }

    /* Verify tray settings_win save/load/migrating on PID-isolated registry subkeys. */
    {
        wchar_t s_new[96], s_old[96];
        _snwprintf(s_new, 96, L"Software\\KeychronMouseSuite_TestSetNew_%lu", (unsigned long)pid);
        _snwprintf(s_old, 96, L"Software\\KeychronMouseSuite_TestSetOld_%lu", (unsigned long)pid);
        s_new[95] = L'\0';
        s_old[95] = L'\0';
        RegDeleteKeyW(HKEY_CURRENT_USER, s_new);
        RegDeleteKeyW(HKEY_CURRENT_USER, s_old);

        kc_tray_settings_t ts_in = {15U, 10U, false, false, 0xD028U, 4, 2U};
        kc_settings_save_at(s_old, &ts_in);
        kc_tray_settings_t ts_mig;
        kc_settings_load_migrating(s_new, s_old, &ts_mig);
        KC_CHECK(ts_mig.poll_minutes == 15U && ts_mig.low_alert_pct == 10U &&
                 !ts_mig.notify_full && !ts_mig.osd_enabled &&
                 ts_mig.target_pid == 0xD028U && ts_mig.target_interface == 4 &&
                 ts_mig.osd_position == 2U);

        kc_tray_settings_t ts_reloaded;
        kc_settings_load_at(s_new, &ts_reloaded);
        KC_CHECK(ts_reloaded.poll_minutes == 15U && ts_reloaded.low_alert_pct == 10U &&
                 !ts_reloaded.notify_full && !ts_reloaded.osd_enabled &&
                 ts_reloaded.target_pid == 0xD028U && ts_reloaded.target_interface == 4 &&
                 ts_reloaded.osd_position == 2U);

        kc_tray_settings_t ts_bad = {30U, 15U, true, true, 0U, -1, 99U};
        kc_settings_save_at(s_new, &ts_bad);
        kc_settings_load_at(s_new, &ts_reloaded);
        KC_CHECK(ts_reloaded.osd_position == 0U);

        RegDeleteKeyW(HKEY_CURRENT_USER, s_old);
        RegDeleteKeyW(HKEY_CURRENT_USER, s_new);
    }

    /* Verify premultiplied ARGB UpdateLayeredWindow OSD renderer invariants & zero-blink updates. */
    {
        kc_osd_t osd;
        KC_CHECK(kc_osd_create(&osd, GetModuleHandleW(NULL)));
        DWORD gdi_before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);

        for (int p = 0; p < 4; ++p) {
            kc_osd_set_position(&osd, (kc_osd_pos_t)p);
            KC_CHECK(osd.position == (kc_osd_pos_t)p);
        }
        kc_osd_set_position(&osd, KC_OSD_POS_BOTTOM_CENTER);

        COLORREF blue = RGB(13, 153, 255);
        kc_osd_show_ex(&osd, L"1600 DPI", L"P1 \x00B7 2000 Hz", blue, &blue, 1U, 2U, 5U);
        KC_CHECK(osd.surf_bmp != NULL && osd.surf_px != NULL);
        KC_CHECK(osd.surf_w == osd.width_px && osd.surf_h == osd.height_px);
        KC_CHECK(osd.strip_count == 5U && osd.strip_lit_mask == (uint8_t)(1U << 2U) && !osd.strip_pill_active);
        KC_CHECK(osd.led_count == 0U);
        KC_CHECK(osd.pill_w <= MulDiv(112, (int)osd.dpi, 96));
        KC_CHECK(osd.pill_h == MulDiv(64, (int)osd.dpi, 96));

        /* Verify Liquid Glass opaque interior or smoked/frosted fallback alpha, with shadow knocked out. */
        {
            int gx = osd.pad_x + MulDiv(8, (int)osd.dpi, 96);
            int gy = osd.pad_top + MulDiv(8, (int)osd.dpi, 96);
            uint32_t glass_px = osd.surf_px[(size_t)gy * (size_t)osd.surf_w + (size_t)gx];
            uint32_t ga = (glass_px >> 24) & 0xFFU;
            if (osd.has_bg) {
                KC_CHECK(ga == 255U);
            } else {
                KC_CHECK(ga >= 160U && ga <= 225U);
            }
        }

        int w_1600 = osd.pill_w;
        bool has_shadow = false;
        bool has_blue_led = false;
        bool has_bright_text = false;
        size_t total_px = (size_t)osd.surf_w * (size_t)osd.surf_h;
        for (size_t i = 0U; i < total_px; ++i) {
            uint32_t px = osd.surf_px[i];
            uint32_t a = (px >> 24) & 0xFFU;
            uint32_t r = (px >> 16) & 0xFFU;
            uint32_t g = (px >> 8) & 0xFFU;
            uint32_t b = px & 0xFFU;
            KC_CHECK(r <= a && g <= a && b <= a);
            if (a > 0U && a < 200U && r == 0U && g == 0U && b == 0U) {
                has_shadow = true;
            }
            if (a >= 240U && b >= 240U && g >= 130U && r <= 30U) {
                has_blue_led = true;
            }
            if (a >= 240U && r >= 220U && g >= 220U && b >= 220U) {
                has_bright_text = true;
            }
        }
        KC_CHECK(has_shadow && has_blue_led);
        if (osd.dark_mode) {
            KC_CHECK(has_bright_text);
        }

        /* Deterministic fallback smoked/frosted glass & uniform per-circle diffuser bleed check. */
        KC_CHECK(kc_osd_apply_backdrop(&osd, NULL, 0, 0));
        KC_CHECK(!osd.has_bg && osd.bg_px == NULL && osd.bg_blur_px == NULL);
        {
            int gx = osd.pad_x + MulDiv(8, (int)osd.dpi, 96);
            int gy = osd.pad_top + MulDiv(8, (int)osd.dpi, 96);
            uint32_t glass_px = osd.surf_px[(size_t)gy * (size_t)osd.surf_w + (size_t)gx];
            uint32_t ga = (glass_px >> 24) & 0xFFU;
            KC_CHECK(ga >= 160U && ga <= 225U);
        }
        if (osd.dark_mode) {
            int dot_d = MulDiv(6, (int)osd.dpi, 96);
            int gap = MulDiv(5, (int)osd.dpi, 96);
            int strip_w = 5 * dot_d + 4 * gap;
            int strip_x0 = osd.pad_x + (osd.pill_w - strip_w) / 2;
            int cy = osd.pad_top + MulDiv(34, (int)osd.dpi, 96);
            int cx0 = strip_x0 + dot_d / 2;
            int cx1 = strip_x0 + (dot_d + gap) + dot_d / 2;
            uint32_t p0 = osd.surf_px[(size_t)cy * (size_t)osd.surf_w + (size_t)cx0];
            uint32_t p1 = osd.surf_px[(size_t)cy * (size_t)osd.surf_w + (size_t)cx1];
            uint32_t p1_l = osd.surf_px[(size_t)cy * (size_t)osd.surf_w + (size_t)(cx1 - 1)];
            uint32_t p1_r = osd.surf_px[(size_t)cy * (size_t)osd.surf_w + (size_t)(cx1 + 1)];
            KC_CHECK((p1 & 0xFFU) > (p0 & 0xFFU) + 10U);
            KC_CHECK(abs((int)(p1_l & 0xFFU) - (int)(p1_r & 0xFFU)) <= 5);
        }

        /* Deterministic Liquid Glass optics checks (striped, black, and white synthetic backdrops). */
        {
            int bw = osd.width_px;
            int bh = osd.height_px;
            size_t bcount = (size_t)bw * (size_t)bh;
            uint32_t *black_bg = (uint32_t *)malloc(bcount * sizeof(uint32_t));
            uint32_t *white_bg = (uint32_t *)malloc(bcount * sizeof(uint32_t));
            uint32_t *striped_bg = (uint32_t *)malloc(bcount * sizeof(uint32_t));
            KC_CHECK(black_bg != NULL && white_bg != NULL && striped_bg != NULL);
            for (int y = 0; y < bh; ++y) {
                for (int x = 0; x < bw; ++x) {
                    size_t idx = (size_t)y * (size_t)bw + (size_t)x;
                    black_bg[idx] = 0xFF0A0C10U;
                    white_bg[idx] = 0xFFF5F7FAU;
                    striped_bg[idx] = ((((x + y) / 8) & 1) == 0) ? 0xFF00E5FFU : 0xFFFF2AD4U;
                }
            }

            KC_CHECK(!kc_osd_apply_backdrop(&osd, black_bg, bw + 1, bh));
            KC_CHECK(kc_osd_apply_backdrop(&osd, striped_bg, bw, bh));
            KC_CHECK(osd.has_bg);
            {
                int gx = osd.pad_x + MulDiv(8, (int)osd.dpi, 96);
                int gy = osd.pad_top + MulDiv(8, (int)osd.dpi, 96);
                uint32_t gp = osd.surf_px[(size_t)gy * (size_t)osd.surf_w + (size_t)gx];
                KC_CHECK(((gp >> 24) & 0xFFU) == 255U);
            }
            bool lg_shadow = false;
            uint32_t max_sh_a = 0U;
            bool lg_blue = false;
            for (size_t i = 0U; i < bcount; ++i) {
                uint32_t px = osd.surf_px[i];
                uint32_t a = (px >> 24) & 0xFFU;
                uint32_t r = (px >> 16) & 0xFFU;
                uint32_t g = (px >> 8) & 0xFFU;
                uint32_t b = px & 0xFFU;
                KC_CHECK(r <= a && g <= a && b <= a);
                if (a > 0U && a < 200U && r == 0U && g == 0U && b == 0U) {
                    lg_shadow = true;
                    if (a > max_sh_a) max_sh_a = a;
                }
                if (a >= 240U && b >= 240U && g >= 130U && r <= 30U) lg_blue = true;
            }
            KC_CHECK(lg_shadow && max_sh_a <= 64U && lg_blue);

            KC_CHECK(kc_osd_apply_backdrop(&osd, black_bg, bw, bh));
            double sum_black = 0.0;
            int cnt_l = 0;
            int ix0 = osd.pad_x + MulDiv(10, (int)osd.dpi, 96);
            int ix1 = osd.pad_x + osd.pill_w - MulDiv(10, (int)osd.dpi, 96);
            int iy0 = osd.pad_top + MulDiv(3, (int)osd.dpi, 96);
            int iy1 = osd.pad_top + MulDiv(10, (int)osd.dpi, 96);
            for (int y = iy0; y < iy1; ++y) {
                for (int x = ix0; x < ix1; ++x) {
                    uint32_t p = osd.surf_px[(size_t)y * (size_t)bw + (size_t)x];
                    sum_black += 0.299 * (double)((p >> 16) & 0xFFU) +
                                 0.587 * (double)((p >> 8) & 0xFFU) +
                                 0.114 * (double)(p & 0xFFU);
                    cnt_l++;
                }
            }
            /* Opposing-diagonal iOS 27 quartic squircle (n=4) corner caustics check on black backdrop. */
            int rim_r = MulDiv(32, (int)osd.dpi, 96);
            if (rim_r > osd.pill_h / 2) rim_r = osd.pill_h / 2;
            int off = (int)((float)rim_r * (1.0f - 0.840896f) + 0.5f);
            int tl_x = osd.pad_x + off;
            int tl_y = osd.pad_top + off;
            int tr_x = osd.pad_x + osd.pill_w - 1 - off;
            int tr_y = osd.pad_top + off;
            int br_x = osd.pad_x + osd.pill_w - 1 - off;
            int br_y = osd.pad_top + osd.pill_h - 1 - off;
            int bl_x = osd.pad_x + off;
            int bl_y = osd.pad_top + osd.pill_h - 1 - off;
            uint32_t p_tl = osd.surf_px[(size_t)tl_y * (size_t)bw + (size_t)tl_x];
            uint32_t p_tr = osd.surf_px[(size_t)tr_y * (size_t)bw + (size_t)tr_x];
            uint32_t p_br = osd.surf_px[(size_t)br_y * (size_t)bw + (size_t)br_x];
            uint32_t p_bl = osd.surf_px[(size_t)bl_y * (size_t)bw + (size_t)bl_x];
            double lum_tl = 0.299 * (double)((p_tl >> 16) & 0xFFU) +
                            0.587 * (double)((p_tl >> 8) & 0xFFU) +
                            0.114 * (double)(p_tl & 0xFFU);
            double lum_tr = 0.299 * (double)((p_tr >> 16) & 0xFFU) +
                            0.587 * (double)((p_tr >> 8) & 0xFFU) +
                            0.114 * (double)(p_tr & 0xFFU);
            double lum_br = 0.299 * (double)((p_br >> 16) & 0xFFU) +
                            0.587 * (double)((p_br >> 8) & 0xFFU) +
                            0.114 * (double)(p_br & 0xFFU);
            double lum_bl = 0.299 * (double)((p_bl >> 16) & 0xFFU) +
                            0.587 * (double)((p_bl >> 8) & 0xFFU) +
                            0.114 * (double)(p_bl & 0xFFU);
            KC_CHECK(lum_tl > lum_tr + 20.0);
            KC_CHECK(lum_br > lum_bl + 15.0);

            /* Physical Cauchy chromatic dispersion check on a sharp vertical step-edge backdrop. */
            {
                uint32_t *step_bg = (uint32_t *)malloc(bcount * sizeof(uint32_t));
                KC_CHECK(step_bg != NULL);
                for (int y = 0; y < bh; ++y) {
                    for (int x = 0; x < bw; ++x) {
                        step_bg[(size_t)y * (size_t)bw + (size_t)x] =
                            (x < bw / 2) ? 0xFF050608U : 0xFFFAFCFFU;
                    }
                }
                KC_CHECK(kc_osd_apply_backdrop(&osd, step_bg, bw, bh));
                bool has_dispersion = false;
                int dy0 = osd.pad_top + 1;
                int dy1 = osd.pad_top + MulDiv(8, (int)osd.dpi, 96);
                if (dy1 >= bh) dy1 = bh - 1;
                int dx0 = bw / 2 - 10; if (dx0 < 0) dx0 = 0;
                int dx1 = bw / 2 + 10; if (dx1 >= bw) dx1 = bw - 1;
                for (int y = dy0; y <= dy1 && !has_dispersion; ++y) {
                    for (int x = dx0; x <= dx1; ++x) {
                        uint32_t p = osd.surf_px[(size_t)y * (size_t)bw + (size_t)x];
                        int r = (int)((p >> 16) & 0xFFU);
                        int b = (int)(p & 0xFFU);
                        if (abs(r - b) >= 4) {
                            has_dispersion = true;
                            break;
                        }
                    }
                }
                KC_CHECK(has_dispersion);
                free(step_bg);
            }

            KC_CHECK(kc_osd_apply_backdrop(&osd, white_bg, bw, bh));
            double sum_white = 0.0;
            for (int y = iy0; y < iy1; ++y) {
                for (int x = ix0; x < ix1; ++x) {
                    uint32_t p = osd.surf_px[(size_t)y * (size_t)bw + (size_t)x];
                    sum_white += 0.299 * (double)((p >> 16) & 0xFFU) +
                                 0.587 * (double)((p >> 8) & 0xFFU) +
                                 0.114 * (double)(p & 0xFFU);
                }
            }
            KC_CHECK(cnt_l > 0 && sum_white > sum_black);

            /* Verify recessed black oval (dark mode) and pearl-white oval (light mode). */
            {
                bool orig_dark = osd.dark_mode;
                int dot_d = MulDiv(6, (int)osd.dpi, 96);
                int gap = MulDiv(5, (int)osd.dpi, 96);
                int strip_w = 5 * dot_d + 4 * gap;
                int strip_x0 = osd.pad_x + (osd.pill_w - strip_w) / 2;
                int mid_x = strip_x0 + dot_d + gap / 2;
                int cy = osd.pad_top + MulDiv(34, (int)osd.dpi, 96);

                osd.dark_mode = true;
                KC_CHECK(kc_osd_apply_backdrop(&osd, white_bg, bw, bh));
                uint32_t dark_oval_px = osd.surf_px[(size_t)cy * (size_t)bw + (size_t)mid_x];
                KC_CHECK(((dark_oval_px >> 16) & 0xFFU) < 85U &&
                         ((dark_oval_px >> 8) & 0xFFU) < 85U &&
                         (dark_oval_px & 0xFFU) < 85U);

                osd.dark_mode = false;
                KC_CHECK(kc_osd_apply_backdrop(&osd, black_bg, bw, bh));
                uint32_t light_oval_px = osd.surf_px[(size_t)cy * (size_t)bw + (size_t)mid_x];
                KC_CHECK(((light_oval_px >> 16) & 0xFFU) > 175U &&
                         ((light_oval_px >> 8) & 0xFFU) > 175U &&
                         (light_oval_px & 0xFFU) > 175U);
                for (size_t i = 0U; i < bcount; ++i) {
                    uint32_t px = osd.surf_px[i];
                    uint32_t a = (px >> 24) & 0xFFU;
                    KC_CHECK(((px >> 16) & 0xFFU) <= a &&
                             ((px >> 8) & 0xFFU) <= a &&
                             (px & 0xFFU) <= a);
                }

                osd.dark_mode = orig_dark;
            }

            free(black_bg);
            free(white_bg);
            free(striped_bg);
        }

        /* Verify zero idle backdrop RAM and capture GDI handles after hide. */
        kc_osd_hide(&osd);
        KC_CHECK(!osd.visible && !osd.has_bg &&
                 osd.bg_px == NULL && osd.bg_blur_px == NULL &&
                 osd.cap_dc == NULL && osd.cap_bmp == NULL && osd.cap_px == NULL);
        kc_osd_show_ex(&osd, L"1600 DPI", L"P1 \x00B7 2000 Hz", blue, &blue, 1U, 2U, 5U);

        /* Verify real-time live backdrop refresh detects stale pixels & avoids self-capture. */
        if (osd.capture_excluded && osd.bg_px && osd.surf_px) {
            osd.alpha = 255U;
            size_t bsz = (size_t)osd.width_px * (size_t)osd.height_px;
            Sleep(40U);
            for (size_t i = 0U; i < bsz; ++i) {
                osd.bg_px[i] = 0xFF123456U;
            }
            KC_CHECK(kc_osd_refresh_backdrop(&osd));
            KC_CHECK(osd.has_bg);
            bool replaced_sentinel = false;
            for (size_t i = 0U; i < bsz; ++i) {
                if (osd.bg_px[i] != 0xFF123456U) {
                    replaced_sentinel = true;
                    break;
                }
            }
            KC_CHECK(replaced_sentinel);
            KC_CHECK(memcmp(osd.bg_px, osd.surf_px, bsz * sizeof(uint32_t)) != 0);
        }

        /* Simulate settled full-opacity toast: rapid switches must NOT blink or shift pill width. */
        osd.alpha = 255U;
        COLORREF white = RGB(255, 255, 255);
        kc_osd_show_ex(&osd, L"400 DPI", L"P1 \x00B7 2000 Hz", white, &white, 1U, 0U, 5U);
        KC_CHECK(osd.alpha == 255U);
        KC_CHECK(osd.pill_w == w_1600);
        COLORREF red = RGB(245, 66, 66);
        kc_osd_show_ex(&osd, L"5000 DPI", L"P1 \x00B7 2000 Hz", red, &red, 1U, 4U, 5U);
        KC_CHECK(osd.alpha == 255U);
        KC_CHECK(osd.pill_w == w_1600);
        COLORREF yellow = RGB(255, 209, 46);
        kc_osd_show_ex(&osd, L"3200 DPI", L"P1 \x00B7 2000 Hz", yellow, &yellow, 1U, 3U, 5U);
        KC_CHECK(osd.alpha == 255U);
        KC_CHECK(osd.pill_w == w_1600);

        /* Verify 3-LED physical polling rate strip (2000 Hz = W+B, 4000 Hz = W+R, 8000 Hz = W+B+R) & premultiplied invariant. */
        COLORREF poll_slots[3] = {RGB(255, 255, 255), RGB(0, 96, 255), RGB(255, 0, 0)};
        kc_osd_show_strip(&osd, L"2000 Hz", L"P1 \x00B7 1600 DPI", poll_slots, 3U, 0x03U, false);
        KC_CHECK(osd.alpha == 255U);
        KC_CHECK(osd.strip_count == 3U && osd.strip_lit_mask == 0x03U && !osd.strip_pill_active);
        KC_CHECK(osd.led_count == 0U);
        for (size_t i = 0U; i < (size_t)osd.surf_w * (size_t)osd.surf_h; ++i) {
            uint32_t px = osd.surf_px[i];
            uint32_t a = (px >> 24) & 0xFFU;
            KC_CHECK(((px >> 16) & 0xFFU) <= a && ((px >> 8) & 0xFFU) <= a && (px & 0xFFU) <= a);
        }

        kc_osd_show_strip(&osd, L"4000 Hz", L"P1 \x00B7 1600 DPI", poll_slots, 3U, 0x05U, false);
        KC_CHECK(osd.alpha == 255U);
        KC_CHECK(osd.strip_count == 3U && osd.strip_lit_mask == 0x05U && !osd.strip_pill_active);
        for (size_t i = 0U; i < (size_t)osd.surf_w * (size_t)osd.surf_h; ++i) {
            uint32_t px = osd.surf_px[i];
            uint32_t a = (px >> 24) & 0xFFU;
            KC_CHECK(((px >> 16) & 0xFFU) <= a && ((px >> 8) & 0xFFU) <= a && (px & 0xFFU) <= a);
        }

        kc_osd_show_strip(&osd, L"8000 Hz", L"P1 \x00B7 1600 DPI", poll_slots, 3U, 0x07U, false);
        KC_CHECK(osd.alpha == 255U);
        KC_CHECK(osd.strip_count == 3U && osd.strip_lit_mask == 0x07U && !osd.strip_pill_active);
        for (size_t i = 0U; i < (size_t)osd.surf_w * (size_t)osd.surf_h; ++i) {
            uint32_t px = osd.surf_px[i];
            uint32_t a = (px >> 24) & 0xFFU;
            KC_CHECK(((px >> 16) & 0xFFU) <= a && ((px >> 8) & 0xFFU) <= a && (px & 0xFFU) <= a);
        }

        for (int iter = 0; iter < 32; ++iter) {
            if ((iter % 3) == 0) {
                kc_osd_show_strip(&osd, L"2000 Hz", L"P1 \x00B7 1600 DPI",
                                  poll_slots, 3U, 0x03U, false);
            } else if ((iter % 3) == 1) {
                kc_osd_show_strip(&osd, L"8000 Hz", L"P1 \x00B7 1600 DPI",
                                  poll_slots, 3U, 0x07U, false);
            } else {
                kc_osd_show_ex(&osd, L"P2 \x00B7 Gaming", L"1600 DPI \x00B7 2000 Hz \x00B7 84%",
                               RGB(255, 107, 58), NULL, 0U, 0U, 0U);
            }
        }
        DWORD gdi_after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        kc_osd_destroy(&osd);
        KC_CHECK(osd.hwnd == NULL && osd.surf_bmp == NULL &&
                 osd.bg_px == NULL && osd.bg_blur_px == NULL &&
                 osd.cap_dc == NULL && osd.cap_bmp == NULL && osd.cap_px == NULL);
        KC_CHECK(gdi_after <= gdi_before + 10U);
    }

    /* Verify Windows autostart registration on PID-isolated Run & StartupApproved subkeys. */
    {
        wchar_t r_key[96], a_key[96];
        _snwprintf(r_key, 96, L"Software\\KeychronMouseSuite_TestRun_%lu", (unsigned long)pid);
        _snwprintf(a_key, 96, L"Software\\KeychronMouseSuite_TestApproved_%lu", (unsigned long)pid);
        r_key[95] = L'\0';
        a_key[95] = L'\0';
        RegDeleteKeyW(HKEY_CURRENT_USER, r_key);
        RegDeleteKeyW(HKEY_CURRENT_USER, a_key);

        const wchar_t *exe_main = L"C:\\Program Files\\Keychron Mouse Suite\\keychron-battery-tray.exe";
        const wchar_t *exe_alt_fmt = L"c:/program files/keychron mouse suite/KEYCHRON-BATTERY-TRAY.EXE";
        const wchar_t *exe_moved_old = L"C:\\nonexistent_kc_moved_999\\keychron-battery-tray.exe";

        /* 1. Fresh keys absent */
        KC_CHECK(!kc_autostart_is_enabled_at(r_key, a_key, exe_main));
        KC_CHECK(kc_autostart_set_at(r_key, a_key, exe_main, false, KEYCHRON_VID, 0U, -1));

        /* 2. Enable with spaces + pinned PID/interface */
        KC_CHECK(kc_autostart_set_at(r_key, a_key, exe_main, true, KEYCHRON_VID, 0xD028U, 4));
        KC_CHECK(kc_autostart_is_enabled_at(r_key, a_key, exe_main));
        KC_CHECK(kc_autostart_is_enabled_at(r_key, a_key, exe_alt_fmt));
        KC_CHECK(!kc_autostart_is_enabled_at(r_key, a_key, exe_moved_old));
        wchar_t raw_cmd[512] = L"";
        DWORD raw_sz = sizeof(raw_cmd);
        KC_CHECK(RegGetValueW(HKEY_CURRENT_USER, r_key, L"KeychronMouseSuite",
                              RRF_RT_REG_SZ, NULL, raw_cmd, &raw_sz) == ERROR_SUCCESS);
        KC_CHECK(wcscmp(raw_cmd,
                        L"\"C:\\Program Files\\Keychron Mouse Suite\\keychron-battery-tray.exe\" --pid 0xd028 --interface 4") == 0);

        /* 3. StartupApproved\Run disabled (0x03...) and re-enable clears it */
        uint8_t dis_bytes[12] = {0x03U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
        uint8_t en_bytes[12] = {0x02U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U};
        HKEY ah = NULL;
        KC_CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, a_key, 0, NULL, 0, KEY_SET_VALUE, NULL, &ah, NULL) == ERROR_SUCCESS);
        KC_CHECK(RegSetValueExW(ah, L"KeychronMouseSuite", 0, REG_BINARY, dis_bytes, sizeof(dis_bytes)) == ERROR_SUCCESS);
        RegCloseKey(ah);
        KC_CHECK(!kc_autostart_is_enabled_at(r_key, a_key, exe_main));
        kc_autostart_migrate_at(r_key, a_key, exe_main, KEYCHRON_VID, 0U, -1);
        KC_CHECK(!kc_autostart_is_enabled_at(r_key, a_key, exe_main));
        KC_CHECK(kc_autostart_set_at(r_key, a_key, exe_main, true, KEYCHRON_VID, 0U, -1));
        KC_CHECK(kc_autostart_is_enabled_at(r_key, a_key, exe_main));
        KC_CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, a_key, 0, NULL, 0, KEY_SET_VALUE, NULL, &ah, NULL) == ERROR_SUCCESS);
        KC_CHECK(RegSetValueExW(ah, L"KeychronMouseSuite", 0, REG_BINARY, en_bytes, sizeof(en_bytes)) == ERROR_SUCCESS);
        RegCloseKey(ah);
        KC_CHECK(kc_autostart_is_enabled_at(r_key, a_key, exe_main));

        /* 4. Moved dead path auto-heals; existing other install is NOT hijacked */
        KC_CHECK(kc_autostart_set_at(r_key, a_key, exe_moved_old, true, KEYCHRON_VID, 0U, -1));
        KC_CHECK(!kc_autostart_is_enabled_at(r_key, a_key, exe_main));
        kc_autostart_migrate_at(r_key, a_key, exe_main, KEYCHRON_VID, 0U, -1);
        KC_CHECK(kc_autostart_is_enabled_at(r_key, a_key, exe_main));

        wchar_t other_exe[MAX_PATH];
        _snwprintf(other_exe, MAX_PATH, L"%ls\\kc_other_tray_%lu.exe", tmp_dir, (unsigned long)pid);
        other_exe[MAX_PATH - 1U] = L'\0';
        HANDLE ho = CreateFileW(other_exe, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        KC_CHECK(ho != INVALID_HANDLE_VALUE);
        CloseHandle(ho);
        KC_CHECK(kc_autostart_set_at(r_key, a_key, other_exe, true, KEYCHRON_VID, 0U, -1));
        kc_autostart_migrate_at(r_key, a_key, exe_main, KEYCHRON_VID, 0U, -1);
        KC_CHECK(kc_autostart_is_enabled_at(r_key, a_key, other_exe));
        KC_CHECK(!kc_autostart_is_enabled_at(r_key, a_key, exe_main));
        DeleteFileW(other_exe);

        /* 5. Legacy KeychronBatteryTray migration respects StartupApproved\Run */
        KC_CHECK(kc_autostart_set_at(r_key, a_key, NULL, false, KEYCHRON_VID, 0U, -1));
        HKEY rh = NULL;
        const wchar_t *leg_cmd = L"\"C:\\old\\keychron-battery-tray.exe\"";
        KC_CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, r_key, 0, NULL, 0, KEY_SET_VALUE, NULL, &rh, NULL) == ERROR_SUCCESS);
        KC_CHECK(RegSetValueExW(rh, L"KeychronBatteryTray", 0, REG_SZ,
                                (const BYTE *)leg_cmd, (DWORD)((wcslen(leg_cmd) + 1U) * sizeof(wchar_t))) == ERROR_SUCCESS);
        RegCloseKey(rh);
        KC_CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, a_key, 0, NULL, 0, KEY_SET_VALUE, NULL, &ah, NULL) == ERROR_SUCCESS);
        KC_CHECK(RegSetValueExW(ah, L"KeychronBatteryTray", 0, REG_BINARY, dis_bytes, sizeof(dis_bytes)) == ERROR_SUCCESS);
        RegCloseKey(ah);
        kc_autostart_migrate_at(r_key, a_key, exe_main, KEYCHRON_VID, 0U, -1);
        KC_CHECK(!kc_autostart_is_enabled_at(r_key, a_key, exe_main));
        KC_CHECK(RegOpenKeyExW(HKEY_CURRENT_USER, a_key, 0, KEY_SET_VALUE, &ah) == ERROR_SUCCESS);
        RegDeleteValueW(ah, L"KeychronBatteryTray");
        RegCloseKey(ah);
        kc_autostart_migrate_at(r_key, a_key, exe_main, KEYCHRON_VID, 0U, -1);
        KC_CHECK(kc_autostart_is_enabled_at(r_key, a_key, exe_main));
        DWORD leg_sz = 0U;
        KC_CHECK(RegGetValueW(HKEY_CURRENT_USER, r_key, L"KeychronBatteryTray",
                              RRF_RT_REG_SZ, NULL, NULL, &leg_sz) == ERROR_FILE_NOT_FOUND);

        /* 6. Long path (> MAX_PATH) + quote-injection rejection + disable cleanup */
        wchar_t long_path[384];
        size_t lp_pos = (size_t)_snwprintf(long_path, 384, L"C:\\");
        while (lp_pos + 24U < 296U) {
            int n = _snwprintf(long_path + lp_pos, 384U - lp_pos, L"nested_folder_segment\\");
            KC_CHECK(n > 0);
            lp_pos += (size_t)n;
        }
        _snwprintf(long_path + lp_pos, 384U - lp_pos, L"keychron-battery-tray.exe");
        long_path[383] = L'\0';
        KC_CHECK(wcslen(long_path) > (size_t)MAX_PATH);
        KC_CHECK(kc_autostart_set_at(r_key, a_key, long_path, true, KEYCHRON_VID, 0U, -1));
        KC_CHECK(kc_autostart_is_enabled_at(r_key, a_key, long_path));
        KC_CHECK(!kc_autostart_set_at(r_key, a_key, L"C:\\bad\"path\\tray.exe", true, KEYCHRON_VID, 0U, -1));
        KC_CHECK(RegCreateKeyExW(HKEY_CURRENT_USER, a_key, 0, NULL, 0, KEY_SET_VALUE, NULL, &ah, NULL) == ERROR_SUCCESS);
        KC_CHECK(RegSetValueExW(ah, L"KeychronMouseSuite", 0, REG_BINARY, dis_bytes, sizeof(dis_bytes)) == ERROR_SUCCESS);
        RegCloseKey(ah);
        KC_CHECK(kc_autostart_set_at(r_key, a_key, NULL, false, KEYCHRON_VID, 0U, -1));
        KC_CHECK(!kc_autostart_is_enabled_at(r_key, a_key, long_path));
        DWORD ap_sz = 0U;
        KC_CHECK(RegGetValueW(HKEY_CURRENT_USER, a_key, L"KeychronMouseSuite",
                              RRF_RT_REG_BINARY, NULL, NULL, &ap_sz) == ERROR_FILE_NOT_FOUND);

        RegDeleteKeyW(HKEY_CURRENT_USER, a_key);
        RegDeleteKeyW(HKEY_CURRENT_USER, r_key);
    }

    /* Verify SHA-256 on empty file and nonexistent file, plus UTF-8/16 truncation preservation. */
    {
        wchar_t empty_f[MAX_PATH];
        _snwprintf(empty_f, MAX_PATH, L"%ls\\kc_empty_%lu.bin", tmp_dir, (unsigned long)pid);
        empty_f[MAX_PATH - 1U] = L'\0';
        HANDLE he = CreateFileW(empty_f, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        KC_CHECK(he != INVALID_HANDLE_VALUE);
        CloseHandle(he);
        char esha[65];
        KC_CHECK(kc_updater_sha256_file(empty_f, esha));
        DeleteFileW(empty_f);
        KC_CHECK(strcmp(esha, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);
        KC_CHECK(!kc_updater_sha256_file(L"C:\\nonexistent_kc_dir_999\\missing_file.bin", esha));

        wchar_t small_w[5];
        kc_gui_utf8_to_wide("HelloWorld", small_w, 5U);
        KC_CHECK(wcscmp(small_w, L"Hell") == 0);
        char small_u[5];
        kc_gui_wide_to_utf8(L"HelloWorld", small_u, 5U);
        KC_CHECK(strcmp(small_u, "Hell") == 0);

        /* cap == 1 canary (must NOT write past index 0) */
        wchar_t one_w[2] = {L'X', L'Z'};
        kc_gui_utf8_to_wide("Hello", one_w, 1U);
        KC_CHECK(one_w[0] == L'\0' && one_w[1] == L'Z');
        char one_u[2] = {'X', 'Z'};
        kc_gui_wide_to_utf8(L"Hello", one_u, 1U);
        KC_CHECK(one_u[0] == '\0' && one_u[1] == 'Z');

        /* 64-render GDI handle stability */
        kc_icon_cache_t gcache;
        kc_icon_cache_init(&gcache);
        DWORD gdi_before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        for (int iter = 0; iter < 64; ++iter) {
            char lbl[8];
            snprintf(lbl, sizeof(lbl), "%d", iter % 100);
            KC_CHECK(kc_icon_cache_get(&gcache, lbl, 24, (iter & 1) != 0,
                                       (kc_icon_tone_t)(iter % 3)) != NULL);
        }
        kc_icon_cache_destroy(&gcache);
        DWORD gdi_after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        KC_CHECK(gdi_after <= gdi_before + 2U);

        kc_m7_full_state_t st_dump;
        memset(&st_dump, 0, sizeof(st_dump));
        kc_m7_profile_snapshot_init(&st_dump.snap);
        char *jdump = (char *)malloc(65536U);
        KC_CHECK(jdump != NULL);
        KC_CHECK(kc_gui_format_dump_json(&st_dump, jdump, 65536U));
        KC_CHECK(strstr(jdump, "\"online\":false") != NULL);
        free(jdump);
    }

    /* Verify kc_m7_config_save_win / load_win round-trip inside an isolated temp APPDATA dir. */
    {
        wchar_t orig_appdata[MAX_PATH] = L"";
        DWORD orig_len = GetEnvironmentVariableW(L"APPDATA", orig_appdata, MAX_PATH);
        wchar_t fake_appdata[MAX_PATH];
        _snwprintf(fake_appdata, MAX_PATH, L"%ls\\kc_appdata_test_%lu", tmp_dir, (unsigned long)pid);
        fake_appdata[MAX_PATH - 1U] = L'\0';
        CreateDirectoryW(fake_appdata, NULL);
        KC_CHECK(SetEnvironmentVariableW(L"APPDATA", fake_appdata) != FALSE);

        kc_m7_macro_library_t *wlib = (kc_m7_macro_library_t *)calloc(1U, sizeof(kc_m7_macro_library_t));
        kc_m7_macro_library_t *rlib = (kc_m7_macro_library_t *)calloc(1U, sizeof(kc_m7_macro_library_t));
        KC_CHECK(wlib != NULL && rlib != NULL);
        kc_m7_macro_library_init(wlib);
        snprintf(wlib->profile_names[2], sizeof(wlib->profile_names[2]), "FPS Test");
        wlib->assist.enabled = true;
        wlib->assist.default_profile = 1U;
        wlib->assist.restore_default = true;
        wlib->assist.rule_count = 1U;
        snprintf(wlib->assist.rules[0].exe_name, sizeof(wlib->assist.rules[0].exe_name), "valorant.exe");
        wlib->assist.rules[0].profile_index = 2U;
        wlib->assist.rules[0].enabled = true;
        KC_CHECK(kc_m7_config_save_win(wlib));
        KC_CHECK(kc_m7_config_load_win(rlib));
        KC_CHECK(strcmp(rlib->profile_names[2], "FPS Test") == 0);
        KC_CHECK(rlib->assist.enabled && rlib->assist.rule_count == 1U);
        KC_CHECK(strcmp(rlib->assist.rules[0].exe_name, "valorant.exe") == 0);
        KC_CHECK(rlib->assist.rules[0].profile_index == 2U);
        free(wlib);
        free(rlib);

        kc_batt_sample_t s1 = {1700000000ULL, 88U, false, 2000U, false, 1U};
        kc_batt_sample_t s2 = {1700003600ULL, 85U, false, 2000U, false, 1U};
        KC_CHECK(kc_batt_history_record_win(&s1));
        KC_CHECK(kc_batt_history_record_win(&s2));
        kc_batt_sample_t hloaded[8];
        KC_CHECK(kc_batt_history_load_win(hloaded, 8U) == 2U);
        KC_CHECK(hloaded[0].pct == 88U && hloaded[1].pct == 85U && hloaded[1].polling_hz == 2000U);
        KC_CHECK(kc_batt_history_clear_win());
        KC_CHECK(kc_batt_history_load_win(hloaded, 8U) == 0U);
        /* A full history can be written, read back and extended. */
        wchar_t hist_path[MAX_PATH];
        kc_batt_sample_t *all = (kc_batt_sample_t *)calloc(KC_BATT_HIST_MAX, sizeof(kc_batt_sample_t));
        size_t text_cap = 64U + KC_BATT_HIST_MAX * KC_BATT_HIST_ROW_MAX, text_len = 0U;
        char *text = (char *)malloc(text_cap);
        KC_CHECK(all && text && kc_batt_history_get_path_win(hist_path, MAX_PATH, true));
        if (all && text) {
            for (size_t i = 0U; i < KC_BATT_HIST_MAX; ++i) {
                all[i] = s1;
                all[i].unix_sec = 200000000000ULL + i * 1800ULL;
                all[i].pct = 100U;
                all[i].polling_hz = 16000U;
                all[i].link = 255U;
            }
            KC_CHECK(kc_batt_history_format_csv(all, KC_BATT_HIST_MAX, text, text_cap, &text_len));
            HANDLE hist = CreateFileW(hist_path, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            DWORD put = 0U;
            KC_CHECK(hist != INVALID_HANDLE_VALUE && WriteFile(hist, text, (DWORD)text_len, &put, NULL) && put == text_len);
            if (hist != INVALID_HANDLE_VALUE) CloseHandle(hist);
            kc_batt_sample_t newest = all[KC_BATT_HIST_MAX - 1U];
            newest.unix_sec += 1800ULL;
            newest.pct = 99U;
            KC_CHECK(kc_batt_history_record_win(&newest));
            KC_CHECK(kc_batt_history_load_win(all, KC_BATT_HIST_MAX) == KC_BATT_HIST_MAX);
            KC_CHECK(all[0].unix_sec == 200000001800ULL && all[KC_BATT_HIST_MAX - 1U].pct == 99U);
        }
        free(all);
        free(text);
        KC_CHECK(kc_batt_history_clear_win());

        /* The GUI saves its theme here so the tray menu can match it. */
        kc_appearance_t look = {9U, 9U};
        kc_appearance_load_win(&look);
        KC_CHECK(look.theme == 0U && look.accent == 0U);
        look.theme = 2U;
        look.accent = 3U;
        KC_CHECK(kc_appearance_save_win(&look));
        kc_appearance_t look_got = {0U, 0U};
        kc_appearance_load_win(&look_got);
        KC_CHECK(look_got.theme == 2U && look_got.accent == 3U);
        wchar_t look_file[MAX_PATH];
        _snwprintf(look_file, MAX_PATH, L"%ls\\KeychronMouseSuite\\appearance.ini", fake_appdata);
        look_file[MAX_PATH - 1U] = L'\0';
        FILE *look_fp = _wfopen(look_file, L"wb");
        KC_CHECK(look_fp != NULL);
        fputs("theme=7 accent=1\n", look_fp);
        fclose(look_fp);
        kc_appearance_load_win(&look_got);
        KC_CHECK(look_got.theme == 0U && look_got.accent == 0U);
        DeleteFileW(look_file);

        wchar_t suite_dir[MAX_PATH], cfg_file[MAX_PATH], hist_file[MAX_PATH];
        _snwprintf(suite_dir, MAX_PATH, L"%ls\\KeychronMouseSuite", fake_appdata);
        suite_dir[MAX_PATH - 1U] = L'\0';
        _snwprintf(cfg_file, MAX_PATH, L"%ls\\m7_config.json", suite_dir);
        cfg_file[MAX_PATH - 1U] = L'\0';
        _snwprintf(hist_file, MAX_PATH, L"%ls\\battery_history.csv", suite_dir);
        hist_file[MAX_PATH - 1U] = L'\0';
        DeleteFileW(hist_file);
        DeleteFileW(cfg_file);
        RemoveDirectoryW(suite_dir);
        RemoveDirectoryW(fake_appdata);
        SetEnvironmentVariableW(L"APPDATA", (orig_len > 0U && orig_len < MAX_PATH) ? orig_appdata : NULL);
    }

    /* Read-only RawAccel kernel driver live probe smoke test. */
    {
        kc_ra_live_info_t live;
        kc_ra_probe_driver_live(&live);
        kc_ra_status_t st;
        kc_ra_probe_status(NULL, &st);
        KC_CHECK(st.driver_installed == st.live.driver_installed);
        KC_CHECK(st.live.state == live.state);
        if (st.live.driver_installed) {
            KC_CHECK(st.live.has_version || st.live.state == KC_RA_DRV_UNSUPPORTED_VER);
        } else {
            KC_CHECK(st.live.state == KC_RA_DRV_NOT_INSTALLED);
        }
    }

#ifdef KC_TEST_CLI_EXE
    /* Verify keychron-battery CLI flags and error handling via subprocess invocation. */
    {
        wchar_t exe_w[MAX_PATH];
        int en = MultiByteToWideChar(CP_UTF8, 0, KC_TEST_CLI_EXE, -1, exe_w, MAX_PATH);
        KC_CHECK(en > 0);

        static const struct {
            const wchar_t *args;
            DWORD expect_zero;
            const char *expect_substr;
        } k_cli_cases[14] = {
            {L"--version", 1U, KC_APP_VERSION},
            {L"--help", 1U, "--pipe-cmd"},
            {L"--help", 1U, "--set-dpi"},
            {L"--help", 1U, "--rawaccel"},
            {L"--rawaccel --json", 1U, "\"driver_installed\":"},
            {L"--rawaccel --list", 0U, NULL},
            {L"--watch -5", 0U, NULL},
            {L"--vid 0", 0U, NULL},
            {L"--raw --json", 0U, NULL},
            {L"--profile 9", 0U, NULL},
            {L"--profile 1 --list", 0U, NULL},
            {L"--set-dpi 99999", 0U, NULL},
            {L"--set-rate 777", 0U, NULL},
            {L"--pipe-cmd bad_cmd_xyz", 0U, NULL}
        };

        for (size_t ci = 0U; ci < 14U; ++ci) {
            SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
            HANDLE h_rd = NULL, h_wr = NULL;
            KC_CHECK(CreatePipe(&h_rd, &h_wr, &sa, 0U) != FALSE);
            SetHandleInformation(h_rd, HANDLE_FLAG_INHERIT, 0U);

            STARTUPINFOW si;
            PROCESS_INFORMATION pi;
            memset(&si, 0, sizeof(si));
            memset(&pi, 0, sizeof(pi));
            si.cb = sizeof(si);
            si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_HIDE;
            si.hStdOutput = h_wr;
            si.hStdError = h_wr;

            wchar_t cmd[MAX_PATH + 64];
            _snwprintf(cmd, MAX_PATH + 64, L"\"%ls\" %ls", exe_w, k_cli_cases[ci].args);
            cmd[MAX_PATH + 63] = L'\0';
            BOOL ok_p = CreateProcessW(exe_w, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
            CloseHandle(h_wr);
            KC_CHECK(ok_p != FALSE);

            char outbuf[4096];
            size_t total = 0U;
            DWORD nread = 0U;
            while (total + 1U < sizeof(outbuf) &&
                   ReadFile(h_rd, outbuf + total, (DWORD)(sizeof(outbuf) - 1U - total), &nread, NULL) &&
                   nread > 0U) {
                total += (size_t)nread;
            }
            outbuf[total] = '\0';
            CloseHandle(h_rd);

            KC_CHECK(WaitForSingleObject(pi.hProcess, 5000U) == WAIT_OBJECT_0);
            DWORD ec = 999U;
            KC_CHECK(GetExitCodeProcess(pi.hProcess, &ec) != FALSE);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);

            if (k_cli_cases[ci].expect_zero) {
                KC_CHECK(ec == 0U);
            } else {
                KC_CHECK(ec != 0U);
            }
            if (k_cli_cases[ci].expect_substr) {
                KC_CHECK(strstr(outbuf, k_cli_cases[ci].expect_substr) != NULL);
            }
        }
    }
#endif

#ifdef KC_TEST_GUI_EXE
    /* Verify keychron-mouse-gui --version and --help exit cleanly. */
    {
        wchar_t gexe_w[MAX_PATH];
        int gn = MultiByteToWideChar(CP_UTF8, 0, KC_TEST_GUI_EXE, -1, gexe_w, MAX_PATH);
        KC_CHECK(gn > 0);
        static const wchar_t *k_gui_args[2] = {L"--version", L"--help"};
        for (size_t gi = 0U; gi < 2U; ++gi) {
            STARTUPINFOW si;
            PROCESS_INFORMATION pi;
            memset(&si, 0, sizeof(si));
            memset(&pi, 0, sizeof(pi));
            si.cb = sizeof(si);
            wchar_t cmd[MAX_PATH + 32];
            _snwprintf(cmd, MAX_PATH + 32, L"\"%ls\" %ls", gexe_w, k_gui_args[gi]);
            cmd[MAX_PATH + 31] = L'\0';
            BOOL ok_g = CreateProcessW(gexe_w, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
            KC_CHECK(ok_g != FALSE);
            KC_CHECK(WaitForSingleObject(pi.hProcess, 5000U) == WAIT_OBJECT_0);
            DWORD ec = 999U;
            KC_CHECK(GetExitCodeProcess(pi.hProcess, &ec) != FALSE && ec == 0U);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
#endif

    printf("All keychron Windows GDI icon tests passed (detected tray size=%d).\n", size);
    return 0;
}

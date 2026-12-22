/* The tray program with a simulated mouse. Everything that would reach the real desktop is replaced:
   the tray icon, the banner, hooks, the registry and the mouse itself. */
#include "aim_rawaccel_win.h"
#include "hid_win.h"
#include "icon_render.h"
#include "m7_hid_win.h"
#include "osd_win.h"
#include "popup_win.h"
#include "protocol.h"
#include "settings_win.h"
#include "updater_win.h"
#include "version.h"

#include <dbt.h>
#include <hidsdi.h>
#include <shellapi.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define KC_CHECK(cond)                                                          \
    do {                                                                        \
        if (!(cond)) {                                                          \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            exit(1);                                                            \
        }                                                                       \
    } while (0)

/* ---- The simulated mouse. The worker thread of the tray and the test share it. ---- */

static CRITICAL_SECTION g_mouse_lock;
static struct {
    kc_hid_status_t reachable;   /* result of every read and write */
    kc_hid_status_t write;       /* result of a write while it is reachable */
    uint8_t profile;
    uint8_t stages;
    uint16_t dpi;
    uint32_t hz;
    unsigned profile_writes, dpi_writes, reads;
} g_mouse;

static kc_hid_status_t fake_write(wchar_t err[192]) {
    if (g_mouse.reachable != KC_HID_OK) {
        return g_mouse.reachable;
    }
    if (g_mouse.write != KC_HID_OK) {
        wcscpy(err, L"The mouse kept its old value.");
    }
    return g_mouse.write;
}

static kc_hid_status_t fake_set_profile(kc_m7_hid_t *dev, uint8_t index, uint8_t count, wchar_t err[192]) {
    (void)dev;
    (void)count;
    EnterCriticalSection(&g_mouse_lock);
    kc_hid_status_t st = fake_write(err);
    ++g_mouse.profile_writes;
    if (st == KC_HID_OK) {
        g_mouse.profile = index;
    }
    LeaveCriticalSection(&g_mouse_lock);
    return st;
}

static kc_hid_status_t fake_read_all(kc_m7_hid_t *dev, kc_m7_full_state_t *out) {
    (void)dev;
    EnterCriticalSection(&g_mouse_lock);
    kc_hid_status_t st = g_mouse.reachable;
    kc_m7_profile_snapshot_init(&out->snap);
    out->online = st == KC_HID_OK;
    out->snap.base.dpi.stage_count = g_mouse.stages;
    LeaveCriticalSection(&g_mouse_lock);
    return st;
}

static kc_hid_status_t fake_set_dpi(kc_m7_hid_t *dev, const kc_m7_dpi_config_t *dpi, bool xy, uint16_t fw, wchar_t err[192]) {
    (void)dev;
    (void)xy;
    (void)fw;
    EnterCriticalSection(&g_mouse_lock);
    kc_hid_status_t st = fake_write(err);
    ++g_mouse.dpi_writes;
    if (st == KC_HID_OK) {
        g_mouse.dpi = dpi->values[dpi->active_stage[0]];
    }
    LeaveCriticalSection(&g_mouse_lock);
    return st;
}

static kc_hid_status_t fake_set_polling(kc_m7_hid_t *dev, const kc_m7_polling_config_t *poll, bool separate, wchar_t err[192]) {
    (void)dev;
    (void)poll;
    (void)separate;
    EnterCriticalSection(&g_mouse_lock);
    kc_hid_status_t st = fake_write(err);
    LeaveCriticalSection(&g_mouse_lock);
    return st;
}

static kc_hid_status_t fake_query_battery(kc_hid_session_t *session, uint16_t vid, uint16_t pid, int iface, uint32_t retries,
                                          uint32_t timeout_ms, HANDLE cancel, bool debug, FILE *debug_stream,
                                          uint8_t *out_pct, bool *out_charging) {
    (void)vid; (void)pid; (void)iface; (void)retries; (void)timeout_ms; (void)cancel; (void)debug; (void)debug_stream;
    EnterCriticalSection(&g_mouse_lock);
    kc_hid_status_t st = g_mouse.reachable;
    ++g_mouse.reads;
    if (st == KC_HID_OK) {
        session->active_link = KC_LINK_24G;
        session->telemetry.valid = true;
        session->telemetry.profile_count = 5U;
        session->telemetry.profile_current = g_mouse.profile;
        session->telemetry.dpi_stage_count = g_mouse.stages;
        session->telemetry.dpi_value = g_mouse.dpi;
        session->telemetry.polling_hz = g_mouse.hz;
        *out_pct = 80U;
        *out_charging = false;
    }
    LeaveCriticalSection(&g_mouse_lock);
    return st;
}

/* ---- The desktop ---- */

static struct {
    wchar_t title[96], subtitle[128];
} g_banner;
static unsigned g_banners;

static void fake_osd_show_ex(kc_osd_t *osd, const wchar_t *title, const wchar_t *subtitle, COLORREF accent,
                             const COLORREF *leds, uint8_t led_count, uint8_t stage, uint8_t stages) {
    (void)osd; (void)accent; (void)leds; (void)led_count; (void)stage; (void)stages;
    ++g_banners;
    _snwprintf(g_banner.title, 95U, L"%ls", title);
    _snwprintf(g_banner.subtitle, 127U, L"%ls", subtitle);
}

static void fake_osd_show_strip(kc_osd_t *osd, const wchar_t *title, const wchar_t *subtitle, const COLORREF *colors,
                                uint8_t count, uint8_t lit, bool pill) {
    (void)colors; (void)count; (void)lit; (void)pill;
    fake_osd_show_ex(osd, title, subtitle, 0U, NULL, 0U, 0U, 0U);
}

static BOOL fake_notify_icon(DWORD msg, NOTIFYICONDATAW *data) { (void)msg; (void)data; return TRUE; }
static HWND fake_find_window(const wchar_t *cls, const wchar_t *title) { (void)cls; (void)title; return NULL; }
static HWINEVENTHOOK fake_event_hook(WINEVENTPROC proc) { (void)proc; return (HWINEVENTHOOK)(INT_PTR)1; }
static BOOL fake_unhook_event(HWINEVENTHOOK hook) { (void)hook; return TRUE; }
static HHOOK fake_hook(HOOKPROC proc) { (void)proc; return (HHOOK)(INT_PTR)1; }
static BOOL fake_unhook(HHOOK hook) { (void)hook; return TRUE; }
static BOOL fake_raw_input(void) { return TRUE; }
static void fake_save(const void *what) { (void)what; }

#define kc_m7_hid_set_profile fake_set_profile
#define kc_m7_hid_read_all fake_read_all
#define kc_m7_hid_set_dpi fake_set_dpi
#define kc_m7_hid_set_polling fake_set_polling
#define kc_hid_query_battery fake_query_battery
#define kc_osd_show_ex fake_osd_show_ex
#define kc_osd_show_strip fake_osd_show_strip
#define kc_settings_save(s) fake_save(s)
#define kc_protector_save(s) fake_save(s)
#undef Shell_NotifyIconW
#define Shell_NotifyIconW fake_notify_icon
#define FindWindowW fake_find_window
#define SetWinEventHook(a, b, c, proc, d, e, f) fake_event_hook(proc)
#define UnhookWinEvent fake_unhook_event
#define SetWindowsHookExW(a, proc, b, c) fake_hook(proc)
#define UnhookWindowsHookEx fake_unhook
#define RegisterRawInputDevices(a, b, c) fake_raw_input()
#define wWinMain kc_tray_real_main

#include "../src/tray_main.c"

/* ---- Helpers ---- */

static void pump(void) {
    MSG msg;
    while (PeekMessageW(&msg, NULL, 0U, 0U, PM_REMOVE)) {
        DispatchMessageW(&msg);
    }
}

#define WAIT_FOR(cond)                                                          \
    do {                                                                        \
        ULONGLONG until_ = GetTickCount64() + 8000ULL;                          \
        while (pump(), !(cond)) {                                               \
            if (GetTickCount64() > until_) {                                    \
                fprintf(stderr, "TIMEOUT %s:%d: %s (banner: %ls / %ls)\n",      \
                        __FILE__, __LINE__, #cond, g_banner.title, g_banner.subtitle); \
                exit(1);                                                        \
            }                                                                   \
            Sleep(5U);                                                          \
        }                                                                       \
    } while (0)

static int reported_profile(void) {
    EnterCriticalSection(&g_app.state_lock);
    int p = g_app.hid_session.telemetry.valid ? (int)g_app.hid_session.telemetry.profile_current : -1;
    LeaveCriticalSection(&g_app.state_lock);
    return p;
}

static unsigned mouse_value(const unsigned *value) {
    EnterCriticalSection(&g_mouse_lock);
    unsigned v = *value;
    LeaveCriticalSection(&g_mouse_lock);
    return v;
}

static void take_reading(void) {
    unsigned before = mouse_value(&g_mouse.reads);
    kc_request_refresh(&g_app, false);
    WAIT_FOR(mouse_value(&g_mouse.reads) > before && !g_app.refresh_in_flight);
}

/* Waits for a new reading, and for the banner that an earlier change may still have to show. */
static void refresh(void) {
    take_reading();
    take_reading();
    pump();
}

static void set_mouse(kc_hid_status_t reachable, kc_hid_status_t write, int profile) {
    EnterCriticalSection(&g_mouse_lock);
    g_mouse.reachable = reachable;
    g_mouse.write = write;
    if (profile >= 0) {
        g_mouse.profile = (uint8_t)profile;
    }
    LeaveCriticalSection(&g_mouse_lock);
}

static void bring_to_front(const wchar_t *exe) {
    _snwprintf(g_app.pending_fg_exe, KC_M7_APP_EXE_CAP - 1U, L"%ls", exe);
    SendMessageW(g_app.hwnd, WM_TIMER, TIMER_ASSIST_SWITCH, 0);
}

static void ask(const char *command) {
    char line[64], answer[512] = "";
    snprintf(line, sizeof(line), "%s", command);
    kc_ipc_handle_line(&g_app, line, answer, sizeof(answer));
    KC_CHECK(strstr(answer, "\"ok\":true") != NULL);
}

static bool banner_is(const wchar_t *title, const wchar_t *subtitle) {
    return wcscmp(g_banner.title, title) == 0 && wcscmp(g_banner.subtitle, subtitle) == 0;
}

/* ---- Tests ---- */

static const char k_damaged[] = "{\"profile_names\":[\"Every";

static void put_damaged(const wchar_t *path) {
    KC_CHECK(kc_write_file_atomic_w(path, k_damaged, sizeof(k_damaged) - 1U));
}

/* The tray shares m7_config.json with the configurator. It holds the macros, so the tray must not replace it
 * unless it has read all of it. */
static void test_settings_file(const wchar_t *path) {
    kc_m7_macro_library_t *lib = (kc_m7_macro_library_t *)calloc(1U, sizeof(*lib));
    KC_CHECK(lib != NULL);
    kc_m7_macro_library_init(lib);
    snprintf(lib->profile_names[0], sizeof(lib->profile_names[0]), "Everyday");
    snprintf(lib->macros[0].name, sizeof(lib->macros[0].name), "Greeting");
    lib->macros[0].event_count = 2U;
    lib->macros[0].events[0] = (kc_m7_macro_event_t){.kind = KC_M7_MEV_KEY, .press = true, .value = 4};
    lib->macros[0].events[1] = (kc_m7_macro_event_t){.kind = KC_M7_MEV_KEY, .press = false, .value = 4};
    lib->count = 1U;
    lib->assist.enabled = true;
    lib->assist.restore_default = true;
    lib->assist.default_profile = 0U;
    lib->assist.rule_count = 2U;
    snprintf(lib->assist.rules[0].exe_name, sizeof(lib->assist.rules[0].exe_name), "game.exe");
    snprintf(lib->assist.rules[1].exe_name, sizeof(lib->assist.rules[1].exe_name), "editor.exe");
    for (int i = 0; i < 2; ++i) {
        lib->assist.rules[i].profile_index = 2U;
        lib->assist.rules[i].enabled = true;
    }
    KC_CHECK(kc_m7_config_save_win(lib));
    SendMessageW(g_app.hwnd, WM_APP_RELOAD_CONFIG, 0, 0);
    KC_CHECK(g_app.assist.enabled && strcmp(g_app.profile_names[0], "Everyday") == 0 && !g_app.config_unread);

    /* In use by another program: keep the rules in memory, change nothing and try again later. */
    HANDLE hold = CreateFileW(path, GENERIC_READ, 0U, NULL, OPEN_EXISTING, 0U, NULL);
    KC_CHECK(hold != INVALID_HANDLE_VALUE);
    SendMessageW(g_app.hwnd, WM_APP_RELOAD_CONFIG, 0, 0);
    KC_CHECK(g_app.config_unread && g_app.assist.enabled && strcmp(g_app.profile_names[0], "Everyday") == 0);
    SendMessageW(g_app.hwnd, WM_APP_IPC_ASSIST, 0, 0);
    WAIT_FOR(banner_is(L"Auto-Switch not changed", L"The settings file could not be read or saved."));
    KC_CHECK(g_app.assist.enabled);
    CloseHandle(hold);
    refresh();
    WAIT_FOR(!g_app.config_unread);

    put_damaged(path);
    g_banner.title[0] = L'\0';
    SendMessageW(g_app.hwnd, WM_APP_IPC_ASSIST, 0, 0);
    WAIT_FOR(g_banner.title[0] != L'\0');
    KC_CHECK(wcscmp(g_banner.title, L"Auto-Switch not changed") == 0 && g_app.assist.enabled);
    char *text = NULL;
    size_t len = 0U;
    KC_CHECK(kc_read_file_w(path, 65536U, &text, &len) == KC_FILE_OK && len == sizeof(k_damaged) - 1U && memcmp(text, k_damaged, len) == 0);
    free(text);

    /* With a file that can be read, everything else in it stays. */
    KC_CHECK(kc_m7_config_save_win(lib));
    SendMessageW(g_app.hwnd, WM_APP_IPC_ASSIST, 0, 0);
    WAIT_FOR(wcscmp(g_banner.title, L"Auto-Switch off") == 0);
    KC_CHECK(kc_m7_config_read_win(lib) == KC_FILE_OK && !lib->assist.enabled && lib->assist.rule_count == 2U);
    KC_CHECK(lib->count == 1U && strcmp(lib->macros[0].name, "Greeting") == 0);
    SendMessageW(g_app.hwnd, WM_APP_IPC_ASSIST, 2, 0);
    WAIT_FOR(wcscmp(g_banner.title, L"Auto-Switch on") == 0);
    KC_CHECK(g_app.assist.enabled);
    free(lib);
}

static void test_auto_switch(void) {
    set_mouse(KC_HID_OK, KC_HID_OK, 0);
    refresh();
    WAIT_FOR(reported_profile() == 0);
    bring_to_front(L"game.exe");
    WAIT_FOR(reported_profile() == 2);

    /* Another app with the same profile needs no write. */
    unsigned writes = mouse_value(&g_mouse.profile_writes);
    bring_to_front(L"editor.exe");
    refresh();
    KC_CHECK(mouse_value(&g_mouse.profile_writes) == writes);

    /* The profile button on the mouse was pressed since then. The next app with a rule gets its profile back. */
    set_mouse(KC_HID_OK, KC_HID_OK, 4);
    refresh();
    WAIT_FOR(reported_profile() == 4);
    g_app.assist_switch_ms = 0ULL;
    bring_to_front(L"game.exe");
    WAIT_FOR(reported_profile() == 2);
    KC_CHECK(mouse_value(&g_mouse.profile_writes) == writes + 1U);

    /* A reading from before the switch does not cause a second one. */
    EnterCriticalSection(&g_app.state_lock);
    g_app.hid_session.telemetry.profile_current = 4U;
    LeaveCriticalSection(&g_app.state_lock);
    bring_to_front(L"editor.exe");
    refresh();
    KC_CHECK(mouse_value(&g_mouse.profile_writes) == writes + 1U);

    /* Any other app goes back to the default profile. */
    bring_to_front(L"notes.exe");
    WAIT_FOR(reported_profile() == 0);

    /* Auto-Switch works in the background, so a sleeping mouse is no reason for a banner. It tries again later. */
    refresh();
    unsigned shown = g_banners;
    set_mouse(KC_HID_TIMEOUT, KC_HID_OK, -1);
    bring_to_front(L"game.exe");
    WAIT_FOR(mouse_value(&g_mouse.profile_writes) == writes + 3U && g_app.assist_last_target == -1);
    refresh();
    KC_CHECK(g_banners == shown);
    set_mouse(KC_HID_OK, KC_HID_OK, -1);
    bring_to_front(L"game.exe");
    WAIT_FOR(reported_profile() == 2);
}

/* A change that the user asked for and that did not work is always explained, even with the banner turned off. */
static void test_failures_are_shown(void) {
    g_app.settings.osd_enabled = false;
    set_mouse(KC_HID_TIMEOUT, KC_HID_OK, -1);
    ask("profile 4");
    WAIT_FOR(banner_is(L"Profile not changed", L"The mouse did not answer. Move it to wake it up."));
    WAIT_FOR(g_app.assist_last_target == -1);
    set_mouse(KC_HID_NOT_FOUND, KC_HID_OK, -1);
    ask("dpi 1600");
    WAIT_FOR(banner_is(L"DPI not changed", L"No mouse is connected."));
    ask("rate 1000");
    WAIT_FOR(banner_is(L"Polling rate not changed", L"No mouse is connected."));

    set_mouse(KC_HID_OK, KC_HID_IO_ERROR, -1);
    ask("dpi 1600");
    WAIT_FOR(banner_is(L"DPI not changed", L"The mouse kept its old value."));
    ask("rate 1000");
    WAIT_FOR(banner_is(L"Polling rate not changed", L"The mouse kept its old value."));

    set_mouse(KC_HID_OK, KC_HID_OK, -1);
    unsigned writes = mouse_value(&g_mouse.dpi_writes);
    ask("dpi_stage 5");
    WAIT_FOR(banner_is(L"DPI not changed", L"This profile has 3 DPI stages."));
    KC_CHECK(mouse_value(&g_mouse.dpi_writes) == writes);

    /* A change that worked respects the setting. */
    refresh();
    unsigned shown = g_banners;
    ask("dpi 1600");
    WAIT_FOR(mouse_value(&g_mouse.dpi_writes) == writes + 1U && !g_app.refresh_in_flight);
    refresh();
    KC_CHECK(g_mouse.dpi == 1600U && g_banners == shown);
    g_app.settings.osd_enabled = true;
    ask("dpi 800");
    WAIT_FOR(g_banners > shown && wcsstr(g_banner.title, L"800") != NULL);
}

int main(void) {
    wchar_t root[MAX_PATH], dir[MAX_PATH], path[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, root);
    KC_CHECK(n > 0U && n < MAX_PATH - 80U);
    _snwprintf(root + n, MAX_PATH - n, L"kc_tray_test_%lu", (unsigned long)GetCurrentProcessId());
    _snwprintf(dir, MAX_PATH, L"%.180ls\\KeychronMouseSuite", root);
    _snwprintf(path, MAX_PATH, L"%.200ls\\m7_config.json", dir);
    KC_CHECK(CreateDirectoryW(root, NULL) && CreateDirectoryW(dir, NULL) && SetEnvironmentVariableW(L"APPDATA", root));

    InitializeCriticalSection(&g_mouse_lock);
    g_mouse.stages = 3U;
    g_mouse.dpi = 400U;
    g_mouse.hz = 1000U;

    /* The parts of the real start-up that the tests use */
    HINSTANCE inst = GetModuleHandleW(NULL);
    InitializeCriticalSection(&g_app.state_lock);
    g_app.hinst = inst;
    g_app.settings.poll_minutes = 15U;
    g_app.settings.osd_enabled = true;
    g_app.settings.target_interface = -1;
    g_app.target_vid = KEYCHRON_VID;
    g_app.target_interface = -1;
    g_app.assist_last_target = -1;
    g_app.pending_profile_switch = -1;
    g_app.pending_dpi_stage_set = -1;
    kc_protector_runtime_init(&g_app.prot_rt);
    kc_hid_session_init(&g_app.hid_session);
    kc_poll_state_init(&g_app.poll_state);
    kc_icon_cache_init(&g_app.icon_cache);
    g_app.icon_size = 16;
    g_app.wake_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_app.stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    g_app.monitor_rearm_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    KC_CHECK(g_app.wake_event && g_app.stop_event && g_app.monitor_rearm_event);
    kc_pop_init(inst, &g_app.theme);
    kc_tray_refresh_theme(&g_app);
    WNDCLASSW wc = {.lpfnWndProc = kc_wnd_proc, .hInstance = inst, .lpszClassName = L"KcTrayTest"};
    KC_CHECK(RegisterClassW(&wc));
    g_app.hwnd = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, inst, NULL);
    KC_CHECK(g_app.hwnd != NULL);
    g_app.worker_thread = CreateThread(NULL, 0, kc_worker_proc, &g_app, 0, NULL);
    KC_CHECK(g_app.worker_thread != NULL);
    WAIT_FOR(reported_profile() == 0);

    test_settings_file(path);
    test_auto_switch();
    test_failures_are_shown();

    SetEvent(g_app.stop_event);
    KC_CHECK(WaitForSingleObject(g_app.worker_thread, 5000U) == WAIT_OBJECT_0);
    CloseHandle(g_app.worker_thread);
    g_app.worker_thread = NULL;
    DestroyWindow(g_app.hwnd);
    kc_icon_cache_destroy(&g_app.icon_cache);
    DeleteFileW(path);
    _snwprintf(path, MAX_PATH, L"%.200ls\\battery_history.csv", dir);
    DeleteFileW(path);
    KC_CHECK(RemoveDirectoryW(dir) && RemoveDirectoryW(root));
    printf("tray tests passed\n");
    return 0;
}

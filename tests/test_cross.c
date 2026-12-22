/* Two PCs in one process: both run the real Cross-Screen engine and talk over 127.0.0.1.
   Everything that would reach the real desktop is replaced: input, hooks, clipboard and folders. */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <stdbool.h>
#include <stdint.h>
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

enum { PASSED_ON = 777, MAX_SEEN = 4096 };

static wchar_t g_root[MAX_PATH];
#ifdef _MSC_VER
#define KC_THREAD_LOCAL __declspec(thread)
#else
#define KC_THREAD_LOCAL __thread
#endif
static KC_THREAD_LOCAL int t_pc; /* which PC the running code belongs to */
static CRITICAL_SECTION g_seen_lock;
static INPUT g_seen[2][MAX_SEEN];
static int g_seen_count[2];
static BYTE g_down[256]; /* what Windows says is held on the PC in front of us */
static wchar_t g_clip[2][256];
static DWORD g_clip_seq[2] = {1U, 1U};
static bool g_clip_busy, g_clip_private;
static int g_posted_hotkey;
static uint64_t (*g_files_done)(void); /* how many files PC 1 has received */
static uint64_t g_last_key_files;      /* the same, when the last input arrived there */
static void (*g_on_read)(void); /* runs once, while a file is being read */

static UINT WINAPI fake_SendInput(UINT n, LPINPUT in, int size) {
    KC_CHECK(size == (int)sizeof(INPUT));
    EnterCriticalSection(&g_seen_lock);
    g_last_key_files = g_files_done ? g_files_done() : 0U;
    for (UINT i = 0U; i < n && g_seen_count[t_pc] < MAX_SEEN; ++i) {
        g_seen[t_pc][g_seen_count[t_pc]++] = in[i];
    }
    LeaveCriticalSection(&g_seen_lock);
    return n;
}

static SHORT WINAPI fake_GetAsyncKeyState(int vk) {
    return (vk >= 0 && vk < 256 && g_down[vk]) ? SHRT_MIN : 0;
}

static LRESULT WINAPI fake_CallNextHookEx(HHOOK h, int code, WPARAM w, LPARAM l) {
    (void)h; (void)code; (void)w; (void)l;
    return PASSED_ON;
}

static HHOOK WINAPI fake_SetWindowsHookExW(int id, HOOKPROC proc, HINSTANCE inst, DWORD thread) {
    (void)id; (void)proc; (void)inst; (void)thread;
    return NULL;
}

static BOOL WINAPI fake_SetCursorPos(int x, int y) {
    (void)x; (void)y;
    return TRUE;
}

static BOOL WINAPI fake_ReadFile(HANDLE f, LPVOID buf, DWORD n, LPDWORD got, LPOVERLAPPED ov) {
    void (*run)(void) = g_on_read;
    g_on_read = NULL;
    if (run) {
        run();
    }
    return ReadFile(f, buf, n, got, ov);
}

static BOOL WINAPI fake_LockWorkStation(void) { return TRUE; }

static BOOL WINAPI fake_PostMessageW(HWND h, UINT m, WPARAM w, LPARAM l) {
    (void)h; (void)l;
    if (m == WM_HOTKEY) {
        g_posted_hotkey = (int)w;
    }
    return TRUE;
}

static HRESULT WINAPI fake_SHGetFolderPathW(HWND h, int id, HANDLE token, DWORD flags, LPWSTR out) {
    (void)h; (void)id; (void)token; (void)flags;
    _snwprintf(out, MAX_PATH, L"%ls\\pc%d", g_root, t_pc);
    return S_OK;
}

/* A thread that an engine starts belongs to the same PC. */
typedef struct start {
    LPTHREAD_START_ROUTINE run;
    LPVOID arg;
    int pc;
} start_t;

static DWORD WINAPI start_as(LPVOID p) {
    start_t s = *(start_t *)p;
    free(p);
    t_pc = s.pc;
    return s.run(s.arg);
}

static HANDLE WINAPI fake_CreateThread(LPSECURITY_ATTRIBUTES sa, SIZE_T stack, LPTHREAD_START_ROUTINE run,
                                       LPVOID arg, DWORD flags, LPDWORD id) {
    start_t *s = (start_t *)malloc(sizeof(*s));
    KC_CHECK(s != NULL);
    s->run = run;
    s->arg = arg;
    s->pc = t_pc;
    return CreateThread(sa, stack, start_as, s, flags, id);
}

static BOOL WINAPI fake_OpenClipboard(HWND h) { (void)h; return !g_clip_busy; }
static BOOL WINAPI fake_CloseClipboard(void) { return TRUE; }
static BOOL WINAPI fake_EmptyClipboard(void) { return TRUE; }
static DWORD WINAPI fake_GetClipboardSequenceNumber(void) { return g_clip_seq[t_pc]; }
static BOOL WINAPI fake_IsClipboardFormatAvailable(UINT f) {
    return f == CF_UNICODETEXT ? g_clip[t_pc][0] != L'\0' : g_clip_private;
}
static HGLOBAL g_clip_mem;
static HANDLE WINAPI fake_GetClipboardData(UINT f) {
    if (f != CF_UNICODETEXT) {
        return NULL;
    }
    if (g_clip_mem) {
        GlobalFree(g_clip_mem);
    }
    g_clip_mem = GlobalAlloc(GMEM_MOVEABLE, sizeof(g_clip[0]));
    KC_CHECK(g_clip_mem != NULL);
    memcpy(GlobalLock(g_clip_mem), g_clip[t_pc], sizeof(g_clip[0]));
    GlobalUnlock(g_clip_mem);
    return g_clip_mem;
}
static HANDLE WINAPI fake_SetClipboardData(UINT f, HANDLE h) {
    KC_CHECK(f == CF_UNICODETEXT && h != NULL);
    wcsncpy(g_clip[t_pc], (const wchar_t *)GlobalLock(h), 255U);
    GlobalUnlock(h);
    GlobalFree(h);
    g_clip_seq[t_pc]++;
    return h;
}

#undef INADDR_ANY
#define INADDR_ANY INADDR_LOOPBACK /* never offer the ports to the network, or ask the firewall */
#define SendInput fake_SendInput
#define GetAsyncKeyState fake_GetAsyncKeyState
#define CallNextHookEx fake_CallNextHookEx
#define SetWindowsHookExW fake_SetWindowsHookExW
#define SetCursorPos fake_SetCursorPos
#define LockWorkStation fake_LockWorkStation
#define ReadFile fake_ReadFile
#define PostMessageW fake_PostMessageW
#define SHGetFolderPathW fake_SHGetFolderPathW
#define CreateThread fake_CreateThread
#define OpenClipboard fake_OpenClipboard
#define CloseClipboard fake_CloseClipboard
#define EmptyClipboard fake_EmptyClipboard
#define GetClipboardSequenceNumber fake_GetClipboardSequenceNumber
#define IsClipboardFormatAvailable fake_IsClipboardFormatAvailable
#define GetClipboardData fake_GetClipboardData
#define SetClipboardData fake_SetClipboardData
#include "../src/cross_win.c"

static kc_cross_engine_t *g_pc[2];

static void start_pc(int pc) {
    t_pc = pc;
    g_pc[pc] = kc_cross_engine_create(0U, WM_APP);
    KC_CHECK(g_pc[pc] != NULL);
    t_pc = 0;
}

static void stop_pc(int pc) {
    t_pc = pc;
    kc_cross_engine_destroy(g_pc[pc]);
    g_pc[pc] = NULL;
    t_pc = 0;
}

static kc_cross_ui_snapshot_t look(int pc) {
    static kc_cross_ui_snapshot_t s;
    kc_cross_engine_get_snapshot(g_pc[pc], &s);
    return s;
}

static void tick(int pc) {
    t_pc = pc;
    kc_cross_engine_poll_timer(g_pc[pc]);
    t_pc = 0;
}

#define WAIT_FOR(cond)                                                          \
    do {                                                                        \
        ULONGLONG until_ = GetTickCount64() + 8000ULL;                          \
        while (!(cond)) {                                                       \
            if (GetTickCount64() > until_) {                                    \
                fprintf(stderr, "PC 0: %s | %s\nPC 1: %s | %s\n",               \
                        look(0).last_event, look(0).last_xfer_status,           \
                        look(1).last_event, look(1).last_xfer_status);          \
            }                                                                   \
            KC_CHECK(GetTickCount64() <= until_ && #cond);                      \
            Sleep(5U);                                                          \
        }                                                                       \
    } while (0)

static bool connected(int pc) { return look(pc).state >= KC_CROSS_CONNECTED; }

/* The port is known once the engine listens. Another copy may own the usual one. */
static uint16_t port_of(int pc) {
    SOCKET s = INVALID_SOCKET;
    for (int i = 0; i < 400 && s == INVALID_SOCKET; ++i) {
        EnterCriticalSection(&g_pc[pc]->lock);
        s = g_pc[pc]->listen_sock;
        LeaveCriticalSection(&g_pc[pc]->lock);
        Sleep(5U);
    }
    KC_CHECK(s != INVALID_SOCKET);
    return look(pc).local_tcp_port;
}

static void ask(int from, int to) {
    KC_CHECK(kc_cross_engine_connect_peer(g_pc[from], "127.0.0.1", port_of(to), NULL));
}

static void pair(int from, int to) {
    ask(from, to);
    WAIT_FOR(look(to).incoming_pair && look(from).outgoing_pair);
    KC_CHECK(kc_cross_engine_respond_pair(g_pc[from], true, look(to).pairing_pin));
    WAIT_FOR(connected(from) && connected(to));
}

static void part(int pc) {
    kc_cross_engine_disconnect(g_pc[pc]);
    WAIT_FOR(!connected(0) && !connected(1));
}

static LRESULT key(unsigned vk, bool down) {
    KBDLLHOOKSTRUCT kb;
    memset(&kb, 0, sizeof(kb));
    kb.vkCode = vk;
    kb.scanCode = vk ^ 0x40U;
    LRESULT r = kc_cross_key_hook(HC_ACTION, down ? WM_KEYDOWN : WM_KEYUP, (LPARAM)&kb);
    if (r == PASSED_ON && vk < 256U) {
        g_down[vk] = down;
        if (vk == VK_LCONTROL) g_down[VK_CONTROL] = down;
        if (vk == VK_LMENU) g_down[VK_MENU] = down;
    }
    return r;
}

static LRESULT mouse(WPARAM msg, int x, int y) {
    MSLLHOOKSTRUCT ms;
    memset(&ms, 0, sizeof(ms));
    ms.pt.x = x;
    ms.pt.y = y;
    LRESULT r = kc_cross_mouse_hook(HC_ACTION, msg, (LPARAM)&ms);
    if (r == PASSED_ON && (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP)) {
        g_down[VK_LBUTTON] = msg == WM_LBUTTONDOWN;
    }
    return r;
}

/* Presses minus releases that PC 1 has been given for one key or button. */
static int held_there(WORD vk, bool button) {
    int n = 0;
    EnterCriticalSection(&g_seen_lock);
    for (int i = 0; i < g_seen_count[1]; ++i) {
        const INPUT *in = &g_seen[1][i];
        if (button && in->type == INPUT_MOUSE) {
            if (in->mi.dwFlags & MOUSEEVENTF_LEFTDOWN) n = 1;
            if (in->mi.dwFlags & MOUSEEVENTF_LEFTUP) n = 0;
        } else if (!button && in->type == INPUT_KEYBOARD && in->ki.wVk == vk) {
            n = (in->ki.dwFlags & KEYEVENTF_KEYUP) ? 0 : 1;
        }
    }
    LeaveCriticalSection(&g_seen_lock);
    return n;
}

static int times_there(WORD vk) {
    int n = 0;
    EnterCriticalSection(&g_seen_lock);
    for (int i = 0; i < g_seen_count[1]; ++i) {
        n += g_seen[1][i].type == INPUT_KEYBOARD && g_seen[1][i].ki.wVk == vk;
    }
    LeaveCriticalSection(&g_seen_lock);
    return n;
}

static void go_over(void) {
    kc_cross_engine_toggle_remote(g_pc[0], 1);
    WAIT_FOR(look(1).receiving_remote);
    KC_CHECK(look(0).active_remote);
}

static void test_pairing(void) {
    start_pc(0);
    start_pc(1);
    kc_cross_ui_snapshot_t a = look(0), b = look(1);
    KC_CHECK(kc_cross_is_device_id(a.local_peer_id) && strcmp(a.local_peer_id, b.local_peer_id) != 0);

    /* A wrong PIN is refused. */
    ask(0, 1);
    WAIT_FOR(look(1).incoming_pair && look(0).outgoing_pair);
    KC_CHECK(kc_cross_engine_respond_pair(g_pc[0], true, strcmp(look(1).pairing_pin, "000000") ? "000000" : "000001"));
    WAIT_FOR(look(0).state == KC_CROSS_IDLE && look(1).state == KC_CROSS_IDLE);
    KC_CHECK(look(0).cfg.trusted_count == 0U && look(1).cfg.trusted_count == 0U);

    pair(0, 1);
    KC_CHECK(look(0).cfg.trusted_count == 1U && look(1).cfg.trusted_count == 1U);

    /* Saving settings from the page must leave the pairing alone: its copy has masked keys. */
    for (int pc = 0; pc < 2; ++pc) {
        t_pc = pc;
        kc_cross_config_t cfg = look(pc).cfg;
        KC_CHECK(strlen(cfg.trusted[0].token_hex) < 64U);
        cfg.hold_ctrl_to_cross = true;
        cfg.device_id[0] = '\0';
        kc_cross_engine_apply_config(g_pc[pc], &cfg);
    }
    t_pc = 0;
    part(0);
    ask(0, 1);
    WAIT_FOR(connected(0) && connected(1));
    KC_CHECK(!look(1).incoming_pair && look(0).cfg.hold_ctrl_to_cross);

    /* A restart must not lose it either, from both sides. */
    part(0);
    stop_pc(0);
    stop_pc(1);
    start_pc(0);
    start_pc(1);
    KC_CHECK(strcmp(look(0).local_peer_id, a.local_peer_id) == 0 && strcmp(look(1).local_peer_id, b.local_peer_id) == 0);
    KC_CHECK(look(0).cfg.trusted_count == 1U && look(1).cfg.trusted_count == 1U);
    ask(0, 1);
    WAIT_FOR(connected(0) && connected(1));
    part(1);
    ask(1, 0);
    WAIT_FOR(connected(0) && connected(1));

    /* Removing a pairing ends its connection. The other PC is told to pair again, and can. */
    t_pc = 1;
    KC_CHECK(kc_cross_engine_remove_trusted(g_pc[1], a.local_peer_id));
    t_pc = 0;
    WAIT_FOR(!connected(0) && !connected(1));
    ask(0, 1);
    WAIT_FOR(strstr(look(0).last_event, "Connect again to pair") != NULL);
    pair(0, 1);
    KC_CHECK(look(0).cfg.trusted_count == 1U && look(1).cfg.trusted_count == 1U);
}

static void test_input(void) {
    memset(g_down, 0, sizeof(g_down));
    g_hook_eng = g_pc[0];
    go_over();

    /* A key goes to the other PC and never reaches this one. */
    KC_CHECK(key('A', true) == 1 && key('A', false) == 1);
    WAIT_FOR(times_there('A') == 2);

    /* Ctrl+Alt+Esc returns, although Windows never saw Ctrl and Alt. Nothing stays held there. */
    KC_CHECK(key(VK_LCONTROL, true) == 1 && key(VK_LMENU, true) == 1);
    WAIT_FOR(held_there(VK_LCONTROL, false) && held_there(VK_LMENU, false));
    KC_CHECK(key(VK_ESCAPE, true) == 1);
    KC_CHECK(!look(0).active_remote && look(0).state == KC_CROSS_CONNECTED);
    WAIT_FOR(!held_there(VK_LCONTROL, false) && !held_there(VK_LMENU, false) && !look(1).receiving_remote);
    KC_CHECK(times_there(VK_ESCAPE) == 0);
    /* The repeat and release of Esc do not reach this PC. The next press does. */
    KC_CHECK(key(VK_ESCAPE, true) == 1 && key(VK_ESCAPE, false) == 1);
    KC_CHECK(key(VK_ESCAPE, true) == PASSED_ON && key(VK_ESCAPE, false) == PASSED_ON);
    KC_CHECK(key(VK_LCONTROL, false) == PASSED_ON && key(VK_LMENU, false) == PASSED_ON);

    /* Ctrl held to cross is released here, and its repeats are not sent. */
    KC_CHECK(key(VK_LCONTROL, true) == PASSED_ON);
    go_over();
    int before = times_there(VK_LCONTROL);
    KC_CHECK(key(VK_LCONTROL, true) == 1 && key(VK_LCONTROL, false) == PASSED_ON);
    KC_CHECK(!g_down[VK_CONTROL]);
    KC_CHECK(key('B', true) == 1 && key('B', false) == 1);
    WAIT_FOR(times_there('B') == 2);
    KC_CHECK(times_there(VK_LCONTROL) == before);

    /* The clipboard shortcut works from there and is not typed there. */
    KC_CHECK(key(VK_LCONTROL, true) == 1 && key(VK_LMENU, true) == 1 && key('C', true) == 1);
    KC_CHECK(g_posted_hotkey == KC_CROSS_HK_CLIPBOARD && look(0).active_remote);
    KC_CHECK(key('C', false) == 1 && key(VK_LMENU, false) == 1 && key(VK_LCONTROL, false) == 1);
    WAIT_FOR(!held_there(VK_LCONTROL, false));
    KC_CHECK(times_there('C') == 0);

    /* The connection breaks with a key and a button held: the other PC lets go of both. */
    KC_CHECK(key('W', true) == 1 && mouse(WM_LBUTTONDOWN, 0, 0) == 1);
    WAIT_FOR(held_there('W', false) && held_there(0U, true));
    part(0);
    WAIT_FOR(!held_there('W', false) && !held_there(0U, true));
    KC_CHECK(key('W', true) == 1 && key('W', false) == 1 && key('W', true) == PASSED_ON && key('W', false) == PASSED_ON);
    ask(0, 1);
    WAIT_FOR(connected(0) && connected(1));
}

static void test_edges(void) {
    int l = GetSystemMetrics(SM_XVIRTUALSCREEN), t = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN), h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    int edge = l + w - 1, middle = t + h / 2;
    kc_cross_config_t cfg = look(0).cfg;
    cfg.direction = (uint8_t)KC_CROSS_DIR_RIGHT;
    cfg.hold_ctrl_to_cross = false;
    kc_cross_engine_apply_config(g_pc[0], &cfg);
    memset(g_down, 0, sizeof(g_down));
    Sleep(400U); /* just after coming back, an edge does nothing */

    /* A drag that ends at the edge stays on this PC. */
    KC_CHECK(mouse(WM_LBUTTONDOWN, edge - 50, middle) == PASSED_ON);
    KC_CHECK(mouse(WM_MOUSEMOVE, edge, middle) == PASSED_ON && !look(0).active_remote);
    KC_CHECK(mouse(WM_LBUTTONUP, edge, middle) == PASSED_ON);
    KC_CHECK(mouse(WM_MOUSEMOVE, edge, middle) == 1 && look(0).active_remote);
    WAIT_FOR(look(1).receiving_remote);

    /* A drag there does not fall back to this PC. Without the button, the pointer comes home. */
    int px = g_pc[0]->park_x, py = g_pc[0]->park_y;
    Sleep(400U);
    KC_CHECK(mouse(WM_LBUTTONDOWN, px, py) == 1);
    KC_CHECK(mouse(WM_MOUSEMOVE, px - 5000, py) == 1 && look(0).active_remote);
    KC_CHECK(mouse(WM_LBUTTONUP, px, py) == 1);
    KC_CHECK(mouse(WM_MOUSEMOVE, px - 5000, py) == 1 && !look(0).active_remote);
    WAIT_FOR(!look(1).receiving_remote && !held_there(0U, true));
}

static uint64_t file_size(const wchar_t *path) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    return GetFileAttributesExW(path, GetFileExInfoStandard, &d)
               ? ((uint64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow
               : UINT64_MAX;
}

/* Asked by the thread that also counts them. */
static uint64_t files_done(void) { return g_pc[1]->files_recv; }

static void press_k(void) {
    (void)key('K', true);
    (void)key('K', false);
}

static void test_files(void) {
    wchar_t from[MAX_PATH], to[MAX_PATH];
    const DWORD size = 4U * 1024U * 1024U;
    _snwprintf(from, MAX_PATH, L"%ls\\big \x018F.bin", g_root);
    _snwprintf(to, MAX_PATH, L"%ls\\pc1\\Downloads\\KeychronCross\\big \x018F.bin", g_root);
    HANDLE f = CreateFileW(from, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS, 0U, NULL);
    KC_CHECK(f != INVALID_HANDLE_VALUE);
    SetFilePointer(f, (LONG)size, NULL, FILE_BEGIN);
    KC_CHECK(SetEndOfFile(f));
    CloseHandle(f);

    /* Keys pressed during a transfer arrive before it ends. */
    go_over();
    int before = times_there('K');
    g_files_done = files_done;
    g_on_read = press_k;
    KC_CHECK(kc_cross_engine_send_file(g_pc[0], from));
    WAIT_FOR(look(1).files_recv == 1U && strcmp(look(0).last_xfer_status, "File delivered") == 0);
    WAIT_FOR(times_there('K') == before + 2);
    KC_CHECK(g_last_key_files == 0U);
    g_files_done = NULL;
    KC_CHECK(file_size(to) == size);
    kc_cross_engine_toggle_remote(g_pc[0], 0);

    /* A PC that does not take files says so, and the sender does not call it sent. */
    t_pc = 1;
    kc_cross_config_t cfg = look(1).cfg;
    cfg.file_transfer_enabled = false;
    kc_cross_engine_apply_config(g_pc[1], &cfg);
    t_pc = 0;
    KC_CHECK(kc_cross_engine_send_file(g_pc[0], from));
    WAIT_FOR(strstr(look(0).last_xfer_status, "did not accept") != NULL && g_pc[0]->file_tx == KC_CROSS_FILE_IDLE);
    KC_CHECK(strstr(look(0).last_xfer_status, "did not accept") != NULL && look(1).files_recv == 1U);
}

static void test_clipboard(void) {
    wcscpy(g_clip[0], L"copied \x0259");
    g_clip_seq[0]++;
    g_clip_busy = true;
    tick(0);
    g_clip_busy = false;
    KC_CHECK(!g_pc[0]->has_pending_clip_tx);
    tick(0); /* the first try found the clipboard in use */
    WAIT_FOR(look(1).clip_sync_count == 1U);
    g_clip_busy = true;
    tick(1);
    g_clip_busy = false;
    KC_CHECK(g_clip[1][0] == L'\0');
    tick(1);
    KC_CHECK(wcscmp(g_clip[1], L"copied \x0259") == 0);
    tick(1); /* what came from the other PC is not sent back */
    KC_CHECK(!g_pc[1]->has_pending_clip_tx);

    /* A password manager's text is not sent by itself. */
    wcscpy(g_clip[0], L"secret");
    g_clip_seq[0]++;
    g_clip_private = true;
    tick(0);
    KC_CHECK(!g_pc[0]->has_pending_clip_tx && look(0).clip_sync_count == 1U);
    kc_cross_engine_send_clipboard_now(g_pc[0]); /* asked for */
    WAIT_FOR(look(1).clip_sync_count == 2U);
    g_clip_private = false;
}

static void test_queue(void) {
    /* A stalled connection: moves melt together, and clicks and keys are never pushed out by them. */
    static kc_cross_engine_t q;
    InitializeCriticalSection(&q.lock);
    q.state = KC_CROSS_REMOTE_ACTIVE;
    uint8_t move[4], btn[3] = {1U, 1U, 0U};
    kc_cross_i16_le(move, 3);
    kc_cross_i16_le(move + 2U, -2);
    for (int i = 0; i < 1000; ++i) {
        kc_cross_enqueue_small(&q, KC_CROSS_MSG_MOUSE_MOVE, move, 4U);
    }
    KC_CHECK(q.tx_count == 1U && kc_cross_rd_i16_le(q.tx_q[0].data) == 3000 &&
             kc_cross_rd_i16_le(q.tx_q[0].data + 2U) == -2000);
    unsigned buttons = 0U;
    while (q.tx_count < KC_CROSS_TX_QUEUE_CAP) {
        buttons += (q.tx_count % 2U) != 0U;
        if (q.tx_count % 2U) kc_cross_enqueue_small(&q, KC_CROSS_MSG_MOUSE_BTN, btn, 3U);
        else kc_cross_enqueue_small(&q, KC_CROSS_MSG_MOUSE_MOVE, move, 4U);
    }
    for (int i = 0; i < 50; ++i) {
        kc_cross_enqueue_small(&q, KC_CROSS_MSG_MOUSE_BTN, btn, 3U);
    }
    unsigned kept = 0U;
    kc_cross_tx_item_t item;
    while (kc_cross_next_input(&q, &item)) {
        kept += item.msg_type == KC_CROSS_MSG_MOUSE_BTN;
    }
    KC_CHECK(kept == buttons + 50U);
    DeleteCriticalSection(&q.lock);
}

static void test_trusted_list(void) {
    static kc_cross_engine_t e;
    uint8_t token[32] = {0};
    char id[24], host[24];
    for (unsigned i = 0U; i < 10U; ++i) {
        snprintf(id, sizeof(id), "%016x", i + 1U);
        snprintf(host, sizeof(host), "PC-%u", i);
        kc_cross_store_trusted_locked(&e, id, host, "10.0.0.1", token);
    }
    KC_CHECK(e.cfg.trusted_count == KC_CROSS_MAX_TRUSTED);
    KC_CHECK(strcmp(e.cfg.trusted[0].name, "PC-2") == 0 && strcmp(e.cfg.trusted[7].name, "PC-9") == 0);
    /* The same PC with a new ID takes its old place. */
    kc_cross_store_trusted_locked(&e, "00000000000000aa", "PC-5", "10.0.0.1", token);
    KC_CHECK(e.cfg.trusted_count == KC_CROSS_MAX_TRUSTED && strcmp(e.cfg.trusted[3].peer_id, "00000000000000aa") == 0);
}

static void remove_tree(const wchar_t *dir) {
    wchar_t p[MAX_PATH];
    WIN32_FIND_DATAW fd;
    _snwprintf(p, MAX_PATH, L"%ls\\*", dir);
    HANDLE h = FindFirstFileW(p, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
                continue;
            }
            _snwprintf(p, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) remove_tree(p);
            else DeleteFileW(p);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir);
}

int main(void) {
    wchar_t temp[MAX_PATH], sub[MAX_PATH];
    KC_CHECK(GetTempPathW(MAX_PATH - 64U, temp) > 0U);
    _snwprintf(g_root, MAX_PATH, L"%lskc-cross-test-%lu", temp, (unsigned long)GetCurrentProcessId());
    KC_CHECK(CreateDirectoryW(g_root, NULL));
    for (int pc = 0; pc < 2; ++pc) {
        _snwprintf(sub, MAX_PATH, L"%ls\\pc%d", g_root, pc);
        KC_CHECK(CreateDirectoryW(sub, NULL));
    }
    InitializeCriticalSection(&g_seen_lock);
    test_queue();
    test_trusted_list();
    test_pairing();
    test_input();
    test_edges();
    test_files();
    test_clipboard();
    stop_pc(0);
    stop_pc(1);
    if (g_clip_mem) {
        GlobalFree(g_clip_mem);
    }
    remove_tree(g_root);
    printf("cross-screen tests passed\n");
    return 0;
}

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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cross_win.h"
#include "settings_win.h"

#define KC_CROSS_TX_QUEUE_CAP   256U
#define KC_CROSS_FILE_CHUNK_SZ  32768U
#define KC_CROSS_MAX_FILE_SIZE  (512ULL * 1024ULL * 1024ULL)
#define KC_CROSS_AUTH_FAIL_MAX  5U
#define KC_CROSS_LOCKOUT_MS     60000ULL
#define KC_CROSS_HANDSHAKE_MS   10000ULL
#define KC_CROSS_ADDRESS_MS     15000ULL

#ifndef TCP_MAXRT
#define TCP_MAXRT 5
#endif

typedef enum kc_cross_auth_phase {
    KC_CAUTH_NONE = 0,
    KC_CAUTH_HELLO_DONE = 1,
    KC_CAUTH_PAIR_WAIT_RESP = 2,
    KC_CAUTH_PAIR_SENT_RESP = 3,
    KC_CAUTH_CHAL_WAIT_RESP = 4,
    KC_CAUTH_CHAL_SENT_RESP = 5,
    KC_CAUTH_AUTHENTICATED = 6
} kc_cross_auth_phase_t;

typedef enum kc_cross_file_tx {
    KC_CROSS_FILE_IDLE = 0,
    KC_CROSS_FILE_SENDING,
    KC_CROSS_FILE_REFUSED,
    KC_CROSS_FILE_SENT /* waiting for the answer */
} kc_cross_file_tx_t;

typedef NTSTATUS (WINAPI *kc_bcrypt_gen_random_fn)(BCRYPT_ALG_HANDLE, PUCHAR, ULONG, ULONG);

static kc_bcrypt_gen_random_fn g_cross_bcrypt_rng = NULL;
static INIT_ONCE g_cross_rng_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK kc_cross_init_rng_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once;
    (void)param;
    (void)ctx;
    HMODULE mod = LoadLibraryExW(L"bcrypt.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (mod) {
        FARPROC p = GetProcAddress(mod, "BCryptGenRandom");
        if (p) {
            memcpy(&g_cross_bcrypt_rng, &p, sizeof(g_cross_bcrypt_rng));
        }
    }
    return TRUE;
}

typedef struct kc_cross_tx_item {
    uint8_t msg_type;
    uint32_t len;
    uint8_t data[256];
} kc_cross_tx_item_t;

struct kc_cross_engine {
    HWND notify_hwnd;
    uint32_t notify_msg;
    bool wsa_ready;

    CRITICAL_SECTION lock;
    CRITICAL_SECTION send_lock;
    HANDLE stop_event;
    HANDLE tx_wake;
    HANDLE udp_thread;
    HANDLE tcp_thread;
    HANDLE tx_thread;

    kc_cross_config_t cfg;
    char local_host[64];
    char local_ip[48];
    char local_peer_id[24];
    uint16_t screen_w;
    uint16_t screen_h;
    uint16_t local_tcp_port;

    kc_cross_conn_state_t state;
    bool active_remote;
    bool receiving_remote;

    SOCKET listen_sock;
    SOCKET peer_sock;
    bool peer_is_initiator;
    char conn_peer_id[24];
    char conn_peer_host[64];
    char conn_peer_ip[48];
    uint16_t conn_peer_port;
    uint16_t conn_peer_w;
    uint16_t conn_peer_h;

    /* Pairing & mutual authentication state */
    kc_cross_auth_phase_t auth_phase;
    bool incoming_pair;
    bool outgoing_pair;
    char pairing_pin[8];
    char pending_init_pin[8];
    char pairing_peer_name[64];
    char pairing_peer_ip[48];
    uint8_t pair_nonce[32];      /* Local fresh CSPRNG nonce */
    uint8_t peer_nonce[32];      /* Remote fresh CSPRNG nonce */
    uint8_t pending_token[32];   /* In-flight master/PIN-derived key */
    uint8_t tx_enc_key[32];
    uint8_t tx_mac_key[32];
    uint8_t rx_enc_key[32];
    uint8_t rx_mac_key[32];
    uint64_t tx_seq;
    uint64_t rx_seq;
    bool session_keys_ready;
    ULONGLONG handshake_deadline_ms;
    ULONGLONG pair_deadline_ms;
    uint32_t pairing_secs_left;
    uint32_t auth_fail_count;
    ULONGLONG lockout_until_ms;
    char repair_id[24]; /* the PC that refused our saved pairing; the next connection asks for a PIN */

    /* Async connect / disconnect requests processed by tcp_thread */
    bool has_pending_connect;
    char pending_conn_ip[48];
    uint16_t pending_conn_port;
    char pending_conn_pin[8];
    bool disconnect_requested;
    char disconnect_reason[64];

    /* Discovered peers */
    size_t peer_count;
    kc_cross_peer_info_t peers[KC_CROSS_MAX_PEERS];

    /* TX ring for low-latency input frames */
    kc_cross_tx_item_t tx_q[KC_CROSS_TX_QUEUE_CAP];
    size_t tx_head;
    size_t tx_tail;
    size_t tx_count;

    /* Pending clipboard / file requests */
    bool has_pending_clip_tx;
    char *pending_clip_tx;
    bool has_pending_clip_rx;
    char *pending_clip_rx;
    DWORD last_clip_seq;
    bool has_pending_file_tx;
    wchar_t pending_file_tx[MAX_PATH];
    kc_cross_file_tx_t file_tx;

    /* Active incoming file receive state (owned by tcp_thread) */
    HANDLE rx_file;
    wchar_t rx_file_path[MAX_PATH];
    uint64_t rx_file_total;
    uint64_t rx_file_done;
    kc_cross_held_t rx_held; /* pressed here for the other PC (owned by tcp_thread) */

    /* Counters & status */
    uint64_t files_sent;
    uint64_t files_recv;
    uint64_t clip_sync_count;
    char last_xfer_status[160];
    char last_event[192];

    /* GUI-thread hooks & virtual remote cursor */
    HHOOK mouse_hook;
    HHOOK key_hook;
    int remote_x;
    int remote_y;
    int park_x;
    int park_y;
    ULONGLONG last_edge_ms;
    ULONGLONG last_return_ms;
    kc_cross_held_t tx_held;   /* pressed on the other PC for us */
    uint8_t after_return[256]; /* used to come back, or held while doing so: ignored until released */
};

static kc_cross_engine_t *g_hook_eng = NULL;

static void kc_cross_notify_ui(kc_cross_engine_t *eng) {
    if (eng && eng->notify_hwnd && IsWindow(eng->notify_hwnd)) {
        PostMessageW(eng->notify_hwnd, eng->notify_msg, 0, 0);
    }
}

static void kc_cross_set_event_locked(kc_cross_engine_t *eng, const char *msg) {
    if (!eng || !msg) {
        return;
    }
    snprintf(eng->last_event, sizeof(eng->last_event), "%s", msg);
}

/* Fail-closed CSPRNG via inbox bcrypt.dll */
static bool kc_cross_fill_random(uint8_t *buf, size_t len) {
    if (!buf || len == 0U || len > (size_t)ULONG_MAX) {
        return false;
    }
    InitOnceExecuteOnce(&g_cross_rng_once, kc_cross_init_rng_cb, NULL, NULL);
    if (!g_cross_bcrypt_rng) {
        return false;
    }
    return g_cross_bcrypt_rng(NULL, buf, (ULONG)len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
}

static bool kc_cross_gen_pin6(uint32_t *out_code) {
    if (!out_code) {
        return false;
    }
    /* Rejection sampling over 24-bit integer (< 16,000,000) eliminates modulo bias */
    for (int tries = 0; tries < 64; ++tries) {
        uint8_t b[3];
        if (!kc_cross_fill_random(b, sizeof(b))) {
            return false;
        }
        uint32_t v = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16);
        if (v < 16000000U) {
            *out_code = v % 1000000U;
            kc_secure_zero(b, sizeof(b));
            return true;
        }
    }
    return false;
}

static bool kc_cross_is_safe_local_dir_w(const wchar_t *wdir) {
    if (!wdir || wcslen(wdir) < 3U) {
        return false;
    }
    /* Require local drive path X:\... and reject UNC \\ or relative paths */
    if (!(((wdir[0] >= L'A' && wdir[0] <= L'Z') || (wdir[0] >= L'a' && wdir[0] <= L'z')) &&
          wdir[1] == L':' && (wdir[2] == L'\\' || wdir[2] == L'/'))) {
        return false;
    }
    /* Reject parent directory traversal segments */
    const wchar_t *p = wdir + 3;
    while (*p != L'\0') {
        if (p[0] == L'.' && p[1] == L'.' &&
            (p[2] == L'\0' || p[2] == L'\\' || p[2] == L'/')) {
            return false;
        }
        while (*p != L'\0' && *p != L'\\' && *p != L'/') p++;
        while (*p == L'\\' || *p == L'/') p++;
    }
    return true;
}

static void kc_cross_default_receive_dir(char out[260]) {
    out[0] = '\0';
    wchar_t wprof[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_PROFILE, NULL, 0U, wprof))) {
        wchar_t wdir[MAX_PATH];
        _snwprintf(wdir, MAX_PATH, L"%ls\\Downloads\\KeychronCross", wprof);
        wdir[MAX_PATH - 1] = L'\0';
        WideCharToMultiByte(CP_UTF8, 0U, wdir, -1, out, 260, NULL, NULL);
        return;
    }
    snprintf(out, 260U, "C:\\Users\\Public\\Downloads\\KeychronCross");
}

static bool kc_cross_get_cfg_path(wchar_t *out, size_t cap, bool create_dir) {
    if (!out || cap < 32U) {
        return false;
    }
    wchar_t appdata[MAX_PATH];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0U, appdata))) {
        return false;
    }
    wchar_t dir[MAX_PATH];
    int n1 = _snwprintf(dir, MAX_PATH, L"%ls\\KeychronMouseSuite", appdata);
    if (n1 <= 0 || n1 >= MAX_PATH) {
        return false;
    }
    if (create_dir) {
        CreateDirectoryW(dir, NULL);
    }
    int n2 = _snwprintf(out, cap, L"%ls\\cross_config.json", dir);
    if (n2 <= 0 || (size_t)n2 >= cap) {
        return false;
    }
    return true;
}

bool kc_cross_config_load_win(kc_cross_config_t *out) {
    if (!out) {
        return false;
    }
    kc_cross_config_init(out);
    wchar_t path[MAX_PATH];
    if (!kc_cross_get_cfg_path(path, MAX_PATH, false)) {
        kc_cross_default_receive_dir(out->receive_dir);
        return false;
    }
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        kc_cross_default_receive_dir(out->receive_dir);
        return false;
    }
    LARGE_INTEGER sz;
    bool ok = false;
    if (GetFileSizeEx(f, &sz) && sz.QuadPart > 0 && sz.QuadPart <= (LONGLONG)(256 * 1024)) {
        size_t len = (size_t)sz.QuadPart;
        char *buf = (char *)malloc(len + 1U);
        if (buf) {
            DWORD rd = 0U;
            if (ReadFile(f, buf, (DWORD)len, &rd, NULL) && rd > 0U) {
                buf[rd] = '\0';
                ok = kc_cross_config_from_json(buf, (size_t)rd, out);
            }
            kc_secure_zero(buf, len + 1U);
            free(buf);
        }
    }
    CloseHandle(f);
    if (!ok) {
        kc_cross_config_init(out);
    }
    if (out->receive_dir[0] == '\0') {
        kc_cross_default_receive_dir(out->receive_dir);
    }
    return ok;
}

bool kc_cross_config_save_win(const kc_cross_config_t *cfg) {
    if (!cfg) {
        return false;
    }
    wchar_t path[MAX_PATH];
    if (!kc_cross_get_cfg_path(path, MAX_PATH, true)) {
        return false;
    }
    size_t cap = 16384U;
    char *json = (char *)malloc(cap);
    if (!json) {
        return false;
    }
    size_t out_len = 0U;
    bool ok = kc_cross_config_to_json(cfg, json, cap, &out_len);
    if (ok) {
        ok = kc_write_file_atomic_w(path, json, out_len);
    }
    kc_secure_zero(json, cap);
    free(json);
    return ok;
}

static bool kc_cross_ensure_dir_w(const char *dir_utf8) {
    if (!dir_utf8 || !dir_utf8[0]) {
        return false;
    }
    wchar_t wdir[MAX_PATH];
    memset(wdir, 0, sizeof(wdir));
    int n = MultiByteToWideChar(CP_UTF8, 0U, dir_utf8, -1, wdir, MAX_PATH);
    if (n <= 0 || n >= MAX_PATH || !kc_cross_is_safe_local_dir_w(wdir)) {
        return false;
    }
    for (wchar_t *p = wdir; *p != L'\0'; ++p) {
        if (*p == L'\\' || *p == L'/') {
            if (p != wdir && *(p - 1) != L':') {
                wchar_t saved = *p;
                *p = L'\0';
                DWORD attr = GetFileAttributesW(wdir);
                if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0U) {
                    *p = saved;
                    return false;
                }
                if (attr == INVALID_FILE_ATTRIBUTES) {
                    CreateDirectoryW(wdir, NULL);
                }
                *p = saved;
            }
        }
    }
    DWORD attr = GetFileAttributesW(wdir);
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0U) {
        return false;
    }
    if (attr == INVALID_FILE_ATTRIBUTES) {
        CreateDirectoryW(wdir, NULL);
        attr = GetFileAttributesW(wdir);
    }
    return (attr != INVALID_FILE_ATTRIBUTES &&
            (attr & FILE_ATTRIBUTE_DIRECTORY) != 0U &&
            (attr & FILE_ATTRIBUTE_REPARSE_POINT) == 0U);
}

static void kc_cross_u16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static uint16_t kc_cross_rd_u16_le(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static void kc_cross_i16_le(uint8_t *p, int16_t v) {
    kc_cross_u16_le(p, (uint16_t)v);
}

static int16_t kc_cross_rd_i16_le(const uint8_t *p) {
    return (int16_t)kc_cross_rd_u16_le(p);
}

static void kc_cross_u64_le(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        p[i] = (uint8_t)((v >> (i * 8)) & 0xFFU);
    }
}

static uint64_t kc_cross_rd_u64_le(const uint8_t *p) {
    uint64_t v = 0U;
    for (int i = 0; i < 8; ++i) {
        v |= ((uint64_t)p[i]) << (i * 8);
    }
    return v;
}

static bool kc_cross_send_all(SOCKET s, const uint8_t *buf, size_t len) {
    size_t sent = 0U;
    while (sent < len) {
        int chunk = (int)((len - sent) > 65536U ? 65536U : (len - sent));
        int n = send(s, (const char *)(buf + sent), chunk, 0);
        if (n <= 0) {
            return false;
        }
        sent += (size_t)n;
    }
    return true;
}

static bool kc_cross_recv_all(SOCKET s, uint8_t *buf, size_t len, ULONGLONG deadline_ms) {
    size_t got = 0U;
    while (got < len) {
        if (deadline_ms > 0ULL && GetTickCount64() >= deadline_ms) {
            return false;
        }
        int n = recv(s, (char *)(buf + got), (int)(len - got), 0);
        if (n <= 0) {
            return false;
        }
        got += (size_t)n;
    }
    return true;
}

static bool kc_cross_is_handshake_msg(uint8_t msg_type) {
    return (msg_type >= KC_CROSS_MSG_HELLO && msg_type <= KC_CROSS_MSG_AUTH_OK);
}

static void kc_cross_request_disconnect_locked(kc_cross_engine_t *eng, const char *reason);

static bool kc_cross_send_frame(kc_cross_engine_t *eng, uint8_t msg_type, const void *payload, uint32_t len) {
    if (!eng) {
        return false;
    }
    uint32_t max_plain = (msg_type == KC_CROSS_MSG_CLIPBOARD_SYNC)
        ? (uint32_t)KC_CROSS_MAX_CLIPBOARD
        : (uint32_t)KC_CROSS_MAX_FRAME_PAYLOAD;
    if (len > max_plain) {
        return false;
    }

    EnterCriticalSection(&eng->send_lock);
    EnterCriticalSection(&eng->lock);
    SOCKET s = eng->peer_sock;
    bool encrypt = (eng->session_keys_ready && !kc_cross_is_handshake_msg(msg_type));
    uint64_t seq = eng->tx_seq;
    uint8_t enc_key[32];
    uint8_t mac_key[32];
    if (encrypt) {
        memcpy(enc_key, eng->tx_enc_key, 32U);
        memcpy(mac_key, eng->tx_mac_key, 32U);
        eng->tx_seq++;
    }
    LeaveCriticalSection(&eng->lock);

    bool ok = (s != INVALID_SOCKET);
    uint8_t hdr[KC_CROSS_HEADER_SIZE];
    memset(hdr, 0, sizeof(hdr));
    uint32_t wire_len = encrypt ? (uint32_t)(len + KC_CROSS_MAC_LEN) : len;
    if (ok && kc_cross_encode_header(hdr, msg_type, wire_len) != KC_CROSS_HEADER_SIZE) {
        ok = false;
    }
    if (ok) {
        if (encrypt) {
            uint8_t *ct = (len > 0U) ? (uint8_t *)malloc((size_t)len) : NULL;
            if (len > 0U && !ct) {
                ok = false;
            } else {
                if (len > 0U && payload) {
                    memcpy(ct, payload, len);
                    kc_cross_xor_stream(enc_key, seq, msg_type, ct, (size_t)len);
                }
                uint8_t mac[KC_CROSS_MAC_LEN];
                kc_cross_frame_mac(mac_key, seq, msg_type, ct, (size_t)len, mac);
                ok = kc_cross_send_all(s, hdr, KC_CROSS_HEADER_SIZE);
                if (ok && len > 0U) {
                    ok = kc_cross_send_all(s, ct, (size_t)len);
                }
                if (ok) {
                    ok = kc_cross_send_all(s, mac, KC_CROSS_MAC_LEN);
                }
                if (ct) {
                    kc_secure_zero(ct, (size_t)len);
                    free(ct);
                }
                kc_secure_zero(mac, sizeof(mac));
            }
        } else {
            ok = kc_cross_send_all(s, hdr, KC_CROSS_HEADER_SIZE);
            if (ok && len > 0U && payload) {
                ok = kc_cross_send_all(s, (const uint8_t *)payload, (size_t)len);
            }
        }
    }
    kc_secure_zero(enc_key, sizeof(enc_key));
    kc_secure_zero(mac_key, sizeof(mac_key));
    if (!ok && s != INVALID_SOCKET) {
        /* Part of a frame may be out, so nothing sent after it could be read. */
        EnterCriticalSection(&eng->lock);
        if (eng->peer_sock == s) {
            kc_cross_request_disconnect_locked(eng, "Connection lost");
        }
        LeaveCriticalSection(&eng->lock);
    }
    LeaveCriticalSection(&eng->send_lock);
    return ok;
}

/* A pointer move that waits is extended instead of queued again. */
static bool kc_cross_merge_move_locked(kc_cross_engine_t *eng, const uint8_t *move) {
    if (eng->tx_count == 0U) {
        return false;
    }
    kc_cross_tx_item_t *last = &eng->tx_q[(eng->tx_tail + KC_CROSS_TX_QUEUE_CAP - 1U) % KC_CROSS_TX_QUEUE_CAP];
    if (last->msg_type != KC_CROSS_MSG_MOUSE_MOVE) {
        return false;
    }
    int dx = kc_cross_rd_i16_le(last->data) + kc_cross_rd_i16_le(move);
    int dy = kc_cross_rd_i16_le(last->data + 2U) + kc_cross_rd_i16_le(move + 2U);
    if (dx < INT16_MIN || dx > INT16_MAX || dy < INT16_MIN || dy > INT16_MAX) {
        return false;
    }
    kc_cross_i16_le(last->data, (int16_t)dx);
    kc_cross_i16_le(last->data + 2U, (int16_t)dy);
    return true;
}

/* Makes room by dropping the oldest move. Only without any does a click or key go. */
static void kc_cross_drop_one_locked(kc_cross_engine_t *eng) {
    size_t at = 0U;
    for (size_t i = 0U; i < eng->tx_count; ++i) {
        if (eng->tx_q[(eng->tx_head + i) % KC_CROSS_TX_QUEUE_CAP].msg_type == KC_CROSS_MSG_MOUSE_MOVE) {
            at = i;
            break;
        }
    }
    for (; at > 0U; --at) {
        eng->tx_q[(eng->tx_head + at) % KC_CROSS_TX_QUEUE_CAP] =
            eng->tx_q[(eng->tx_head + at - 1U) % KC_CROSS_TX_QUEUE_CAP];
    }
    eng->tx_head = (eng->tx_head + 1U) % KC_CROSS_TX_QUEUE_CAP;
    eng->tx_count--;
}

static void kc_cross_enqueue_small(kc_cross_engine_t *eng, uint8_t msg_type, const void *data, uint32_t len) {
    if (!eng || len > sizeof(eng->tx_q[0].data)) {
        return;
    }
    EnterCriticalSection(&eng->lock);
    bool merged = msg_type == KC_CROSS_MSG_MOUSE_MOVE && len == 4U && data &&
                  kc_cross_merge_move_locked(eng, (const uint8_t *)data);
    if (!merged && eng->state >= KC_CROSS_CONNECTED) {
        if (eng->tx_count == KC_CROSS_TX_QUEUE_CAP) {
            kc_cross_drop_one_locked(eng);
        }
        kc_cross_tx_item_t *it = &eng->tx_q[eng->tx_tail];
        it->msg_type = msg_type;
        it->len = len;
        if (len > 0U && data) {
            memcpy(it->data, data, len);
        }
        eng->tx_tail = (eng->tx_tail + 1U) % KC_CROSS_TX_QUEUE_CAP;
        eng->tx_count++;
    }
    LeaveCriticalSection(&eng->lock);
    SetEvent(eng->tx_wake);
}

/* Releases on the other PC what is still held there for us. */
static void kc_cross_release_remote_locked(kc_cross_engine_t *eng) {
    kc_cross_press_t press;
    while (kc_cross_held_pop(&eng->tx_held, &press)) {
        if (press.button != 0U) {
            uint8_t bp[3] = {press.button, 0U, 0U};
            kc_cross_enqueue_small(eng, KC_CROSS_MSG_MOUSE_BTN, bp, 3U);
        } else {
            uint8_t kp[6];
            kc_cross_u16_le(kp, press.vk);
            kc_cross_u16_le(kp + 2U, press.scan);
            kp[4] = 0U;
            kp[5] = press.ext ? 1U : 0U;
            kc_cross_enqueue_small(eng, KC_CROSS_MSG_KEY_EVENT, kp, 6U);
            /* Its repeats must not type here. Modifiers may go on working on this PC. */
            if (!kc_cross_is_modifier(press.vk)) {
                eng->after_return[press.vk] = 1U;
            }
        }
    }
}

static bool kc_cross_find_trusted_token_locked(const kc_cross_engine_t *eng,
                                               const char *peer_id,
                                               const char *host,
                                               const char *ip,
                                               uint8_t out_token[32]) {
    if (!eng) {
        return false;
    }
    for (size_t i = 0U; i < eng->cfg.trusted_count && i < KC_CROSS_MAX_TRUSTED; ++i) {
        const kc_cross_trusted_peer_t *tp = &eng->cfg.trusted[i];
        bool match = false;
        if (tp->peer_id[0] != '\0') {
            /* Match strictly by cryptographic/random peer_id */
            match = (peer_id && peer_id[0] && _stricmp(tp->peer_id, peer_id) == 0);
        } else {
            /* Legacy entry without peer_id requires BOTH host AND IP match */
            match = (host && host[0] && ip && ip[0] &&
                     _stricmp(tp->name, host) == 0 && _stricmp(tp->addr, ip) == 0);
        }
        if (match && kc_cross_hex_decode(tp->token_hex, out_token, 32U)) {
            return true;
        }
    }
    return false;
}

static void kc_cross_store_trusted_locked(kc_cross_engine_t *eng,
                                          const char *peer_id,
                                          const char *host,
                                          const char *ip,
                                          const uint8_t token[32]) {
    char hex[65];
    kc_cross_hex_encode(token, 32U, hex, sizeof(hex));
    int slot = -1;
    for (size_t i = 0U; i < eng->cfg.trusted_count && i < KC_CROSS_MAX_TRUSTED; ++i) {
        if (peer_id && peer_id[0] && eng->cfg.trusted[i].peer_id[0] &&
            _stricmp(eng->cfg.trusted[i].peer_id, peer_id) == 0) {
            slot = (int)i;
            break;
        }
    }
    /* The same PC under an older ID. Until 2.10.0 the ID changed at every start. */
    for (size_t i = 0U; slot < 0 && i < eng->cfg.trusted_count && i < KC_CROSS_MAX_TRUSTED; ++i) {
        if (host && host[0] && ip && ip[0] &&
            _stricmp(eng->cfg.trusted[i].name, host) == 0 &&
            _stricmp(eng->cfg.trusted[i].addr, ip) == 0) {
            slot = (int)i;
        }
    }
    if (slot < 0) {
        if (eng->cfg.trusted_count >= KC_CROSS_MAX_TRUSTED) {
            /* Full: the oldest pairing goes. */
            memmove(&eng->cfg.trusted[0], &eng->cfg.trusted[1],
                    (KC_CROSS_MAX_TRUSTED - 1U) * sizeof(eng->cfg.trusted[0]));
            eng->cfg.trusted_count = KC_CROSS_MAX_TRUSTED - 1U;
        }
        slot = (int)eng->cfg.trusted_count++;
    }
    snprintf(eng->cfg.trusted[slot].peer_id, sizeof(eng->cfg.trusted[slot].peer_id), "%s",
             peer_id ? peer_id : "");
    snprintf(eng->cfg.trusted[slot].name, sizeof(eng->cfg.trusted[slot].name), "%s",
             (host && host[0]) ? host : (ip ? ip : "Peer"));
    snprintf(eng->cfg.trusted[slot].addr, sizeof(eng->cfg.trusted[slot].addr), "%s",
             ip ? ip : "");
    snprintf(eng->cfg.trusted[slot].token_hex, sizeof(eng->cfg.trusted[slot].token_hex), "%s", hex);
    kc_secure_zero(hex, sizeof(hex));
    for (size_t i = 0U; i < eng->peer_count; ++i) {
        if (peer_id && peer_id[0] && _stricmp(eng->peers[i].peer_id, peer_id) == 0) {
            eng->peers[i].trusted = true;
        }
    }
}

/* Only called from tcp_thread (sole owner of rx_file & peer_sock close) */
static void kc_cross_close_peer_socket_locked(kc_cross_engine_t *eng, const char *reason) {
    if (eng->peer_sock != INVALID_SOCKET) {
        closesocket(eng->peer_sock);
        eng->peer_sock = INVALID_SOCKET;
    }
    if (eng->rx_file != INVALID_HANDLE_VALUE) {
        CloseHandle(eng->rx_file);
        eng->rx_file = INVALID_HANDLE_VALUE;
        if (eng->rx_file_path[0]) {
            DeleteFileW(eng->rx_file_path);
            eng->rx_file_path[0] = L'\0';
        }
    }
    eng->state = KC_CROSS_IDLE;
    eng->auth_phase = KC_CAUTH_NONE;
    eng->session_keys_ready = false;
    eng->tx_seq = 0ULL;
    eng->rx_seq = 0ULL;
    eng->handshake_deadline_ms = 0ULL;
    eng->active_remote = false;
    eng->receiving_remote = false;
    eng->incoming_pair = false;
    eng->outgoing_pair = false;
    eng->disconnect_requested = false;
    kc_secure_zero(eng->pairing_pin, sizeof(eng->pairing_pin));
    kc_secure_zero(eng->pending_init_pin, sizeof(eng->pending_init_pin));
    kc_secure_zero(eng->pair_nonce, sizeof(eng->pair_nonce));
    kc_secure_zero(eng->peer_nonce, sizeof(eng->peer_nonce));
    kc_secure_zero(eng->pending_token, sizeof(eng->pending_token));
    kc_secure_zero(eng->tx_enc_key, sizeof(eng->tx_enc_key));
    kc_secure_zero(eng->tx_mac_key, sizeof(eng->tx_mac_key));
    kc_secure_zero(eng->rx_enc_key, sizeof(eng->rx_enc_key));
    kc_secure_zero(eng->rx_mac_key, sizeof(eng->rx_mac_key));
    eng->pairing_secs_left = 0U;
    eng->conn_peer_id[0] = '\0';
    eng->conn_peer_host[0] = '\0';
    eng->conn_peer_ip[0] = '\0';
    eng->conn_peer_w = eng->conn_peer_h = 0U;
    eng->tx_head = 0U;
    eng->tx_tail = 0U;
    eng->tx_count = 0U;
    kc_cross_release_remote_locked(eng); /* nothing can be sent any more: this only forgets them */
    eng->file_tx = KC_CROSS_FILE_IDLE;
    for (size_t i = 0U; i < eng->peer_count; ++i) {
        eng->peers[i].connected = false;
    }
    if (reason && reason[0]) {
        kc_cross_set_event_locked(eng, reason);
    }
}

static void kc_cross_record_auth_fail_locked(kc_cross_engine_t *eng, const char *reason) {
    eng->auth_fail_count++;
    if (eng->auth_fail_count >= KC_CROSS_AUTH_FAIL_MAX) {
        eng->lockout_until_ms = GetTickCount64() + KC_CROSS_LOCKOUT_MS;
        eng->auth_fail_count = 0U;
        kc_cross_close_peer_socket_locked(eng, "Too many failed auth attempts — locked out 60s");
    } else {
        kc_cross_close_peer_socket_locked(eng, reason);
    }
}

/* The other PC ended the connection when it was shown our saved pairing: it forgot this PC. */
static const char *kc_cross_note_refused_locked(kc_cross_engine_t *eng, const char *otherwise) {
    if (!eng->peer_is_initiator || eng->auth_phase != KC_CAUTH_CHAL_SENT_RESP ||
        eng->conn_peer_id[0] == '\0' || eng->disconnect_requested) {
        return otherwise;
    }
    snprintf(eng->repair_id, sizeof(eng->repair_id), "%s", eng->conn_peer_id);
    return "The other PC no longer knows this one. Connect again to pair with a new PIN";
}

static void kc_cross_request_disconnect_locked(kc_cross_engine_t *eng, const char *reason) {
    eng->disconnect_requested = true;
    snprintf(eng->disconnect_reason, sizeof(eng->disconnect_reason), "%s", reason ? reason : "Disconnected");
    if (eng->peer_sock != INVALID_SOCKET) {
        shutdown(eng->peer_sock, SD_BOTH);
    }
}

static void kc_cross_send_hello(kc_cross_engine_t *eng, const uint8_t local_nonce[32]) {
    uint8_t pl[124];
    memset(pl, 0, sizeof(pl));
    snprintf((char *)pl, 24U, "%s", eng->local_peer_id);
    snprintf((char *)(pl + 24U), 64U, "%s", eng->local_host);
    kc_cross_u16_le(pl + 88U, eng->screen_w);
    kc_cross_u16_le(pl + 90U, eng->screen_h);
    memcpy(pl + 92U, local_nonce, 32U);
    (void)kc_cross_send_frame(eng, KC_CROSS_MSG_HELLO, pl, (uint32_t)sizeof(pl));
}

static bool kc_cross_detect_local_ip(char out_ip[48]) {
    snprintf(out_ip, 48U, "127.0.0.1");
    char hostname[128];
    if (gethostname(hostname, (int)sizeof(hostname)) != 0) {
        return false;
    }
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = NULL;
    if (getaddrinfo(hostname, NULL, &hints, &res) != 0 || !res) {
        return false;
    }
    bool found = false;
    int best_score = 0;
    for (struct addrinfo *it = res; it != NULL; it = it->ai_next) {
        if (it->ai_family == AF_INET && it->ai_addr) {
            const struct sockaddr_in *sa = (const struct sockaddr_in *)it->ai_addr;
            struct in_addr addr_copy = sa->sin_addr;
            uint32_t addr = ntohl(addr_copy.s_addr);
            uint32_t oct0 = (addr >> 24) & 0xFFU;
            uint32_t oct1 = (addr >> 16) & 0xFFU;
            if (oct0 == 127U || (oct0 == 169U && oct1 == 254U) || addr == 0U) {
                continue;
            }
            int score = 1;
            if (oct0 == 192U && oct1 == 168U) {
                score = 4;
            } else if (oct0 == 10U) {
                score = 3;
            } else if (oct0 == 172U && oct1 >= 16U && oct1 <= 31U) {
                score = 2;
            }
            if (score > best_score) {
                char tmp[48];
                if (inet_ntop(AF_INET, &addr_copy, tmp, (socklen_t)sizeof(tmp))) {
                    snprintf(out_ip, 48U, "%s", tmp);
                    best_score = score;
                    found = true;
                }
            }
        }
    }
    freeaddrinfo(res);
    return found;
}

/* ==================== Low-level GUI-Thread Input Hooks ==================== */

/* A drag or a text selection must not end on the other PC. */
static bool kc_cross_button_held(void) {
    static const int buttons[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};
    for (size_t i = 0U; i < sizeof(buttons) / sizeof(buttons[0]); ++i) {
        if ((GetAsyncKeyState(buttons[i]) & 0x8000) != 0) {
            return true;
        }
    }
    return false;
}

static LRESULT CALLBACK kc_cross_mouse_hook(int nCode, WPARAM wParam, LPARAM lParam) {
    kc_cross_engine_t *eng = g_hook_eng;
    if (nCode == HC_ACTION && eng && lParam) {
        const MSLLHOOKSTRUCT *ms = (const MSLLHOOKSTRUCT *)lParam;
        if ((ms->flags & LLMHF_INJECTED) != 0U) {
            return CallNextHookEx(eng->mouse_hook, nCode, wParam, lParam);
        }

        EnterCriticalSection(&eng->lock);
        bool connected = (eng->state >= KC_CROSS_CONNECTED && eng->cfg.kb_mouse_enabled);
        bool active = eng->active_remote;
        uint8_t dir = eng->cfg.direction;
        bool hold_ctrl = eng->cfg.hold_ctrl_to_cross;
        uint16_t peer_w = eng->conn_peer_w ? eng->conn_peer_w : 1920U;
        uint16_t peer_h = eng->conn_peer_h ? eng->conn_peer_h : 1080U;
        int park_x = eng->park_x;
        int park_y = eng->park_y;
        ULONGLONG now = GetTickCount64();

        if (!connected) {
            LeaveCriticalSection(&eng->lock);
            return CallNextHookEx(eng->mouse_hook, nCode, wParam, lParam);
        }

        if (!active) {
            if (wParam == WM_MOUSEMOVE && dir != KC_CROSS_DIR_OFF &&
                (now - eng->last_return_ms) > 350U && !kc_cross_button_held()) {
                int vs_l = GetSystemMetrics(SM_XVIRTUALSCREEN);
                int vs_t = GetSystemMetrics(SM_YVIRTUALSCREEN);
                int vs_w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
                int vs_h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
                bool ctrl_held = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                if (kc_cross_check_edge_hit((kc_cross_dir_t)dir,
                                            (int)ms->pt.x, (int)ms->pt.y,
                                            vs_l, vs_t, vs_l + vs_w, vs_t + vs_h,
                                            ctrl_held, hold_ctrl)) {
                    uint16_t norm_pos = 5000U;
                    if (dir == KC_CROSS_DIR_LEFT || dir == KC_CROSS_DIR_RIGHT) {
                        int rel_y = (int)ms->pt.y - vs_t;
                        if (rel_y < 0) rel_y = 0;
                        if (vs_h > 1 && rel_y >= vs_h) rel_y = vs_h - 1;
                        norm_pos = (uint16_t)((vs_h > 1) ? ((rel_y * 10000) / (vs_h - 1)) : 5000);
                        eng->remote_y = (int)((norm_pos * (peer_h - 1U)) / 10000U);
                        eng->remote_x = (dir == KC_CROSS_DIR_RIGHT) ? 16 : ((int)peer_w - 17);
                    } else {
                        int rel_x = (int)ms->pt.x - vs_l;
                        if (rel_x < 0) rel_x = 0;
                        if (vs_w > 1 && rel_x >= vs_w) rel_x = vs_w - 1;
                        norm_pos = (uint16_t)((vs_w > 1) ? ((rel_x * 10000) / (vs_w - 1)) : 5000);
                        eng->remote_x = (int)((norm_pos * (peer_w - 1U)) / 10000U);
                        eng->remote_y = (dir == KC_CROSS_DIR_BOTTOM) ? 16 : ((int)peer_h - 17);
                    }
                    eng->park_x = vs_l + vs_w / 2;
                    eng->park_y = vs_t + vs_h / 2;
                    eng->active_remote = true;
                    eng->state = KC_CROSS_REMOTE_ACTIVE;
                    eng->last_edge_ms = now;
                    eng->receiving_remote = false;
                    memset(eng->after_return, 0, sizeof(eng->after_return));
                    kc_cross_set_event_locked(eng, "Cursor moved to remote PC");
                    LeaveCriticalSection(&eng->lock);

                    SetCursorPos(eng->park_x, eng->park_y);
                    uint8_t enter_pl[4];
                    enter_pl[0] = (uint8_t)kc_cross_dir_opposite((kc_cross_dir_t)dir);
                    enter_pl[1] = 0U;
                    kc_cross_u16_le(enter_pl + 2U, norm_pos);
                    kc_cross_enqueue_small(eng, KC_CROSS_MSG_EDGE_ENTER, enter_pl, 4U);
                    kc_cross_notify_ui(eng);
                    return 1;
                }
            }
            LeaveCriticalSection(&eng->lock);
            return CallNextHookEx(eng->mouse_hook, nCode, wParam, lParam);
        }

        /* Active remote mode: forward deltas/clicks/wheel and swallow locally */
        if (wParam == WM_MOUSEMOVE) {
            int dx = (int)ms->pt.x - park_x;
            int dy = (int)ms->pt.y - park_y;
            if (dx == 0 && dy == 0) {
                LeaveCriticalSection(&eng->lock);
                return 1;
            }
            eng->remote_x += dx;
            eng->remote_y += dy;

            bool bounced_back = false;
            int local_ret_x = park_x;
            int local_ret_y = park_y;
            int vs_l = GetSystemMetrics(SM_XVIRTUALSCREEN);
            int vs_t = GetSystemMetrics(SM_YVIRTUALSCREEN);
            int vs_w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
            int vs_h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
            if ((now - eng->last_edge_ms) > 350U && dir != KC_CROSS_DIR_OFF && eng->tx_held.buttons == 0U) {
                if (dir == KC_CROSS_DIR_RIGHT && eng->remote_x < -8) {
                    bounced_back = true;
                    local_ret_x = vs_l + vs_w - 8;
                    local_ret_y = vs_t + (int)(((uint32_t)(eng->remote_y < 0 ? 0 : eng->remote_y) * (uint32_t)vs_h) / peer_h);
                } else if (dir == KC_CROSS_DIR_LEFT && eng->remote_x > (int)peer_w + 8) {
                    bounced_back = true;
                    local_ret_x = vs_l + 8;
                    local_ret_y = vs_t + (int)(((uint32_t)(eng->remote_y < 0 ? 0 : eng->remote_y) * (uint32_t)vs_h) / peer_h);
                } else if (dir == KC_CROSS_DIR_BOTTOM && eng->remote_y < -8) {
                    bounced_back = true;
                    local_ret_y = vs_t + vs_h - 8;
                    local_ret_x = vs_l + (int)(((uint32_t)(eng->remote_x < 0 ? 0 : eng->remote_x) * (uint32_t)vs_w) / peer_w);
                } else if (dir == KC_CROSS_DIR_TOP && eng->remote_y > (int)peer_h + 8) {
                    bounced_back = true;
                    local_ret_y = vs_t + 8;
                    local_ret_x = vs_l + (int)(((uint32_t)(eng->remote_x < 0 ? 0 : eng->remote_x) * (uint32_t)vs_w) / peer_w);
                }
            }
            if (eng->remote_x < 0) eng->remote_x = 0;
            if (eng->remote_x >= (int)peer_w) eng->remote_x = (int)peer_w - 1;
            if (eng->remote_y < 0) eng->remote_y = 0;
            if (eng->remote_y >= (int)peer_h) eng->remote_y = (int)peer_h - 1;

            if (bounced_back) {
                kc_cross_release_remote_locked(eng);
                eng->active_remote = false;
                eng->state = KC_CROSS_CONNECTED;
                eng->last_return_ms = now;
                kc_cross_set_event_locked(eng, "Cursor returned to local PC");
                LeaveCriticalSection(&eng->lock);
                SetCursorPos(local_ret_x, local_ret_y);
                kc_cross_enqueue_small(eng, KC_CROSS_MSG_EDGE_RETURN, NULL, 0U);
                kc_cross_notify_ui(eng);
                return 1;
            }
            LeaveCriticalSection(&eng->lock);
            SetCursorPos(park_x, park_y);
            uint8_t mv[4];
            kc_cross_i16_le(mv, (int16_t)dx);
            kc_cross_i16_le(mv + 2U, (int16_t)dy);
            kc_cross_enqueue_small(eng, KC_CROSS_MSG_MOUSE_MOVE, mv, 4U);
            return 1;
        }

        if (wParam == WM_LBUTTONDOWN || wParam == WM_LBUTTONUP ||
            wParam == WM_RBUTTONDOWN || wParam == WM_RBUTTONUP ||
            wParam == WM_MBUTTONDOWN || wParam == WM_MBUTTONUP ||
            wParam == WM_XBUTTONDOWN || wParam == WM_XBUTTONUP) {
            uint8_t bp[3] = {0U, 0U, 0U};
            bool down = (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN ||
                         wParam == WM_MBUTTONDOWN || wParam == WM_XBUTTONDOWN);
            if (wParam == WM_LBUTTONDOWN || wParam == WM_LBUTTONUP) bp[0] = 1U;
            else if (wParam == WM_RBUTTONDOWN || wParam == WM_RBUTTONUP) bp[0] = 2U;
            else if (wParam == WM_MBUTTONDOWN || wParam == WM_MBUTTONUP) bp[0] = 3U;
            else bp[0] = (HIWORD(ms->mouseData) == XBUTTON1) ? 4U : 5U;
            bp[1] = down ? 1U : 0U;
            bool pressed_here = !down && (eng->tx_held.buttons & (1U << (bp[0] - 1U))) == 0U;
            kc_cross_held_button(&eng->tx_held, bp[0], down);
            LeaveCriticalSection(&eng->lock);
            if (pressed_here) {
                /* The press began on this PC, so the release belongs here too. */
                return CallNextHookEx(eng->mouse_hook, nCode, wParam, lParam);
            }
            kc_cross_enqueue_small(eng, KC_CROSS_MSG_MOUSE_BTN, bp, 3U);
            return 1;
        }
        LeaveCriticalSection(&eng->lock);
        if (wParam == WM_MOUSEWHEEL || wParam == WM_MOUSEHWHEEL) {
            uint8_t wp[4];
            wp[0] = (wParam == WM_MOUSEHWHEEL) ? 1U : 0U;
            wp[1] = 0U;
            kc_cross_i16_le(wp + 2U, (int16_t)HIWORD(ms->mouseData));
            kc_cross_enqueue_small(eng, KC_CROSS_MSG_MOUSE_WHEEL, wp, 4U);
            return 1;
        }
    }
    return CallNextHookEx(eng ? eng->mouse_hook : NULL, nCode, wParam, lParam);
}

static LRESULT CALLBACK kc_cross_key_hook(int nCode, WPARAM wParam, LPARAM lParam) {
    kc_cross_engine_t *eng = g_hook_eng;
    if (nCode == HC_ACTION && eng && lParam) {
        const KBDLLHOOKSTRUCT *kb = (const KBDLLHOOKSTRUCT *)lParam;
        if ((kb->flags & LLKHF_INJECTED) != 0U) {
            return CallNextHookEx(eng->key_hook, nCode, wParam, lParam);
        }
        bool down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
        bool ext = (kb->flags & LLKHF_EXTENDED) != 0U;
        uint16_t vk = (uint16_t)kb->vkCode;
        EnterCriticalSection(&eng->lock);
        if (vk < 256U && eng->after_return[vk] != 0U) {
            if (!down) {
                eng->after_return[vk] = 0U;
            }
            LeaveCriticalSection(&eng->lock);
            return 1;
        }
        bool active = (eng->state == KC_CROSS_REMOTE_ACTIVE && eng->active_remote && eng->cfg.kb_mouse_enabled);
        if (!active) {
            LeaveCriticalSection(&eng->lock);
            return CallNextHookEx(eng->key_hook, nCode, wParam, lParam);
        }
        /* The keys that are sent on never reach Windows here, so tx_held is asked as well. */
        kc_cross_local_keys_t local = {
            (GetAsyncKeyState((int)vk) & 0x8000) != 0,
            (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0,
            (GetAsyncKeyState(VK_MENU) & 0x8000) != 0,
        };
        kc_cross_route_t route = kc_cross_route_key(&eng->tx_held, &local, vk, (uint16_t)kb->scanCode, ext, down);
        if (route >= KC_CROSS_ROUTE_RETURN && vk < 256U) {
            eng->after_return[vk] = 1U;
        }
        LeaveCriticalSection(&eng->lock);

        switch (route) {
            case KC_CROSS_ROUTE_SEND: {
                uint8_t kp[6];
                kc_cross_u16_le(kp, vk);
                kc_cross_u16_le(kp + 2U, (uint16_t)kb->scanCode);
                kp[4] = down ? 1U : 0U;
                kp[5] = ext ? 1U : 0U;
                kc_cross_enqueue_small(eng, KC_CROSS_MSG_KEY_EVENT, kp, 6U);
                return 1;
            }
            case KC_CROSS_ROUTE_RETURN:
                kc_cross_engine_toggle_remote(eng, 0);
                return 1;
            case KC_CROSS_ROUTE_CLIPBOARD:
            case KC_CROSS_ROUTE_NEXT_HOST:
            case KC_CROSS_ROUTE_PREV_HOST:
                /* These take longer than a hook may, so the window does them. */
                PostMessageW(eng->notify_hwnd, WM_HOTKEY,
                             (WPARAM)(route == KC_CROSS_ROUTE_CLIPBOARD   ? KC_CROSS_HK_CLIPBOARD
                                      : route == KC_CROSS_ROUTE_NEXT_HOST ? KC_CROSS_HK_NEXT_HOST
                                                                          : KC_CROSS_HK_PREV_HOST), 0);
                return 1;
            case KC_CROSS_ROUTE_DROP:
                return 1;
            case KC_CROSS_ROUTE_LOCAL:
            default:
                break;
        }
        return CallNextHookEx(eng->key_hook, nCode, wParam, lParam);
    }
    return CallNextHookEx(eng ? eng->key_hook : NULL, nCode, wParam, lParam);
}

static void kc_cross_update_hooks_gui(kc_cross_engine_t *eng) {
    if (!eng) {
        return;
    }
    EnterCriticalSection(&eng->lock);
    bool want = (eng->state >= KC_CROSS_CONNECTED && eng->cfg.kb_mouse_enabled);
    LeaveCriticalSection(&eng->lock);
    if (want) {
        g_hook_eng = eng;
        if (!eng->mouse_hook) {
            eng->mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, kc_cross_mouse_hook, GetModuleHandleW(NULL), 0U);
        }
        if (!eng->key_hook) {
            eng->key_hook = SetWindowsHookExW(WH_KEYBOARD_LL, kc_cross_key_hook, GetModuleHandleW(NULL), 0U);
        }
    } else if (eng->mouse_hook || eng->key_hook) {
        if (eng->mouse_hook) {
            UnhookWindowsHookEx(eng->mouse_hook);
            eng->mouse_hook = NULL;
        }
        if (eng->key_hook) {
            UnhookWindowsHookEx(eng->key_hook);
            eng->key_hook = NULL;
        }
        EnterCriticalSection(&eng->lock);
        memset(eng->after_return, 0, sizeof(eng->after_return));
        LeaveCriticalSection(&eng->lock);
    }
}

/* ==================== Incoming Protocol Dispatch ==================== */

static void kc_cross_inject_mouse_btn(uint8_t btn, bool down) {
    INPUT inp;
    memset(&inp, 0, sizeof(inp));
    inp.type = INPUT_MOUSE;
    if (btn == 1U) inp.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
    else if (btn == 2U) inp.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
    else if (btn == 3U) inp.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
    else if (btn == 4U || btn == 5U) {
        inp.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
        inp.mi.mouseData = (btn == 4U) ? XBUTTON1 : XBUTTON2;
    } else {
        return;
    }
    SendInput(1U, &inp, sizeof(INPUT));
}

static void kc_cross_inject_key(uint16_t vk, uint16_t scan, bool ext, bool down) {
    INPUT inp;
    memset(&inp, 0, sizeof(inp));
    inp.type = INPUT_KEYBOARD;
    inp.ki.wVk = (WORD)vk;
    inp.ki.wScan = (WORD)scan;
    inp.ki.dwFlags = (down ? 0U : KEYEVENTF_KEYUP) | (ext ? KEYEVENTF_EXTENDEDKEY : 0U);
    SendInput(1U, &inp, sizeof(INPUT));
}

/* Lets go of everything the other PC still holds here once it no longer controls this one:
   it went back, the connection broke, or sharing was turned off. tcp_thread only, without the lock,
   because SendInput may wait for the window's own hooks. */
static void kc_cross_release_held_here(kc_cross_engine_t *eng) {
    EnterCriticalSection(&eng->lock);
    bool controlled = eng->receiving_remote && eng->cfg.kb_mouse_enabled;
    LeaveCriticalSection(&eng->lock);
    kc_cross_press_t press;
    while (!controlled && kc_cross_held_pop(&eng->rx_held, &press)) {
        if (press.button != 0U) {
            kc_cross_inject_mouse_btn(press.button, false);
        } else {
            kc_cross_inject_key(press.vk, press.scan, press.ext, false);
        }
    }
}

static void kc_cross_write_motw(const wchar_t *wfull) {
    if (!wfull || !wfull[0]) {
        return;
    }
    wchar_t ads[MAX_PATH + 32];
    int n = _snwprintf(ads, MAX_PATH + 32, L"%ls:Zone.Identifier", wfull);
    if (n <= 0 || n >= MAX_PATH + 32) {
        return;
    }
    HANDLE h = CreateFileW(ads, GENERIC_WRITE, 0U, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        static const char k_motw[] = "[ZoneTransfer]\r\nZoneId=3\r\n";
        DWORD wr = 0U;
        WriteFile(h, k_motw, (DWORD)(sizeof(k_motw) - 1U), &wr, NULL);
        CloseHandle(h);
    }
}

static void kc_cross_refuse_file(kc_cross_engine_t *eng, const char *why) {
    uint8_t no = 0U;
    EnterCriticalSection(&eng->lock);
    snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "%s", why);
    LeaveCriticalSection(&eng->lock);
    (void)kc_cross_send_frame(eng, KC_CROSS_MSG_FILE_ACK, &no, 1U);
    kc_cross_notify_ui(eng);
}

static void kc_cross_handle_frame(kc_cross_engine_t *eng, uint8_t type, const uint8_t *pl, uint32_t len) {
    /* Strict mutual authentication state machine */
    EnterCriticalSection(&eng->lock);
    kc_cross_auth_phase_t cur_phase = eng->auth_phase;
    bool is_authed = (cur_phase == KC_CAUTH_AUTHENTICATED && eng->state >= KC_CROSS_CONNECTED);
    LeaveCriticalSection(&eng->lock);

    if (kc_cross_is_handshake_msg(type)) {
        if (is_authed) {
            /* Reject any handshake frame after session is established */
            EnterCriticalSection(&eng->lock);
            kc_cross_close_peer_socket_locked(eng, "Unexpected post-auth handshake frame");
            LeaveCriticalSection(&eng->lock);
            kc_cross_notify_ui(eng);
            return;
        }
        if (len > KC_CROSS_PREAUTH_MAX_PAYLOAD) {
            EnterCriticalSection(&eng->lock);
            kc_cross_close_peer_socket_locked(eng, "Pre-auth frame exceeded size limit");
            LeaveCriticalSection(&eng->lock);
            kc_cross_notify_ui(eng);
            return;
        }
    } else if (!is_authed) {
        EnterCriticalSection(&eng->lock);
        kc_cross_close_peer_socket_locked(eng, "Rejected unauthenticated frame");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_HELLO && len >= 124U && cur_phase == KC_CAUTH_NONE) {
        char pid[24];
        char phost[64];
        memcpy(pid, pl, 24U);
        pid[23] = '\0';
        memcpy(phost, pl + 24U, 64U);
        phost[63] = '\0';
        uint16_t pw = kc_cross_rd_u16_le(pl + 88U);
        uint16_t ph = kc_cross_rd_u16_le(pl + 90U);
        const uint8_t *rnonce = pl + 92U;

        uint8_t tok[32];
        bool has_tok = false;
        bool is_init = false;
        char local_id[24];
        uint8_t local_nonce[32];
        EnterCriticalSection(&eng->lock);
        snprintf(eng->conn_peer_id, sizeof(eng->conn_peer_id), "%s", pid);
        snprintf(eng->conn_peer_host, sizeof(eng->conn_peer_host), "%s", phost);
        eng->conn_peer_w = pw; /* 0 = not told; crossing then assumes 1920 x 1080 */
        eng->conn_peer_h = ph;
        memcpy(eng->peer_nonce, rnonce, 32U);
        memcpy(local_nonce, eng->pair_nonce, 32U);
        snprintf(local_id, sizeof(local_id), "%s", eng->local_peer_id);
        eng->auth_phase = KC_CAUTH_HELLO_DONE;
        is_init = eng->peer_is_initiator;
        has_tok = kc_cross_find_trusted_token_locked(eng, pid, phost, eng->conn_peer_ip, tok);
        LeaveCriticalSection(&eng->lock);

        if (is_init) {
            EnterCriticalSection(&eng->lock);
            if (eng->repair_id[0] != '\0' && _stricmp(eng->repair_id, pid) == 0) {
                has_tok = false; /* it refused the saved pairing, so ask for a new PIN */
            }
            eng->repair_id[0] = '\0';
            LeaveCriticalSection(&eng->lock);
            if (has_tok) {
                /* Mutual challenge: initiator proves possession of stored token over both nonces */
                uint8_t tag[32];
                kc_cross_compute_mutual_tag(tok, "KC-CROSS-C2S-V2", local_id, pid, local_nonce, rnonce, tag);
                EnterCriticalSection(&eng->lock);
                memcpy(eng->pending_token, tok, 32U);
                eng->auth_phase = KC_CAUTH_CHAL_SENT_RESP;
                LeaveCriticalSection(&eng->lock);
                (void)kc_cross_send_frame(eng, KC_CROSS_MSG_AUTH_CHALLENGE, tag, 32U);
                kc_secure_zero(tok, sizeof(tok));
                kc_secure_zero(tag, sizeof(tag));
            } else {
                uint8_t req[64];
                memset(req, 0, sizeof(req));
                snprintf((char *)req, 64U, "%s", eng->local_host);
                EnterCriticalSection(&eng->lock);
                eng->auth_phase = KC_CAUTH_PAIR_WAIT_RESP;
                LeaveCriticalSection(&eng->lock);
                (void)kc_cross_send_frame(eng, KC_CROSS_MSG_PAIR_REQ, req, 64U);
            }
        }
        kc_secure_zero(local_nonce, sizeof(local_nonce));
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_PAIR_REQ && len >= 64U && cur_phase == KC_CAUTH_HELLO_DONE) {
        char peer_name[64];
        memcpy(peer_name, pl, 64U);
        peer_name[63] = '\0';

        uint32_t code = 0U;
        uint8_t pin_salt[32];
        if (!kc_cross_gen_pin6(&code) || !kc_cross_fill_random(pin_salt, 32U)) {
            EnterCriticalSection(&eng->lock);
            kc_cross_close_peer_socket_locked(eng, "CSPRNG error — aborted pairing");
            LeaveCriticalSection(&eng->lock);
            kc_cross_notify_ui(eng);
            return;
        }

        EnterCriticalSection(&eng->lock);
        if (eng->peer_is_initiator) {
            LeaveCriticalSection(&eng->lock);
            return;
        }
        memcpy(eng->pair_nonce, pin_salt, 32U);
        snprintf(eng->pairing_pin, sizeof(eng->pairing_pin), "%06u", (unsigned)code);
        snprintf(eng->pairing_peer_name, sizeof(eng->pairing_peer_name), "%s",
                 peer_name[0] ? peer_name : eng->conn_peer_host);
        snprintf(eng->pairing_peer_ip, sizeof(eng->pairing_peer_ip), "%s", eng->conn_peer_ip);
        eng->incoming_pair = true;
        eng->outgoing_pair = false;
        eng->auth_phase = KC_CAUTH_PAIR_WAIT_RESP;
        eng->state = KC_CROSS_PAIR_PENDING;
        eng->pair_deadline_ms = GetTickCount64() + 59000ULL;
        eng->handshake_deadline_ms = eng->pair_deadline_ms;
        eng->pairing_secs_left = 59U;
        kc_cross_set_event_locked(eng, "Incoming pairing request — verify 6-digit PIN");
        LeaveCriticalSection(&eng->lock);

        uint8_t ack[33];
        ack[0] = 1U;
        memcpy(ack + 1U, pin_salt, 32U);
        (void)kc_cross_send_frame(eng, KC_CROSS_MSG_PAIR_ACK, ack, 33U);
        kc_secure_zero(pin_salt, sizeof(pin_salt));
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_PAIR_ACK && len >= 33U && cur_phase == KC_CAUTH_PAIR_WAIT_RESP) {
        if (pl[0] == 0U) {
            EnterCriticalSection(&eng->lock);
            kc_cross_close_peer_socket_locked(eng, "Pairing declined by remote host");
            LeaveCriticalSection(&eng->lock);
            kc_cross_notify_ui(eng);
            return;
        }
        char pin_copy[8] = "";
        char init_id[24], resp_id[24];
        uint8_t init_nonce[32];
        EnterCriticalSection(&eng->lock);
        if (!eng->peer_is_initiator) {
            LeaveCriticalSection(&eng->lock);
            return;
        }
        /* Store responder's fresh PIN salt in peer_nonce; keep initiator's nonce in pair_nonce */
        memcpy(eng->peer_nonce, pl + 1U, 32U);
        memcpy(init_nonce, eng->pair_nonce, 32U);
        snprintf(init_id, sizeof(init_id), "%s", eng->local_peer_id);
        snprintf(resp_id, sizeof(resp_id), "%s", eng->conn_peer_id);
        snprintf(pin_copy, sizeof(pin_copy), "%s", eng->pending_init_pin);
        if (pin_copy[0] == '\0') {
            eng->outgoing_pair = true;
            eng->incoming_pair = false;
            eng->state = KC_CROSS_PAIR_PENDING;
            eng->pair_deadline_ms = GetTickCount64() + 59000ULL;
            eng->handshake_deadline_ms = eng->pair_deadline_ms;
            eng->pairing_secs_left = 59U;
            snprintf(eng->pairing_peer_name, sizeof(eng->pairing_peer_name), "%s", eng->conn_peer_host);
            snprintf(eng->pairing_peer_ip, sizeof(eng->pairing_peer_ip), "%s", eng->conn_peer_ip);
            kc_cross_set_event_locked(eng, "Enter the 6-digit PIN shown on the remote PC");
        }
        LeaveCriticalSection(&eng->lock);

        if (strlen(pin_copy) == 6U) {
            uint8_t pkey[32], tag[32];
            kc_cross_derive_pin_key(pin_copy, pl + 1U, pkey);
            kc_cross_compute_mutual_tag(pkey, "KC-CROSS-C2S-V2", init_id, resp_id, init_nonce, pl + 1U, tag);
            EnterCriticalSection(&eng->lock);
            memcpy(eng->pending_token, pkey, 32U);
            eng->auth_phase = KC_CAUTH_PAIR_SENT_RESP;
            LeaveCriticalSection(&eng->lock);
            (void)kc_cross_send_frame(eng, KC_CROSS_MSG_AUTH_RESPONSE, tag, 32U);
            kc_secure_zero(pkey, sizeof(pkey));
            kc_secure_zero(tag, sizeof(tag));
        }
        kc_secure_zero(pin_copy, sizeof(pin_copy));
        kc_secure_zero(init_nonce, sizeof(init_nonce));
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_AUTH_CHALLENGE && len >= 32U && cur_phase == KC_CAUTH_HELLO_DONE) {
        /* Responder verifies initiator's mutual proof before signing anything */
        uint8_t tok[32], expect[32], resp_nonce[32], init_nonce[32];
        char init_id[24], resp_id[24];
        bool ok = false;
        EnterCriticalSection(&eng->lock);
        if (eng->peer_is_initiator) {
            LeaveCriticalSection(&eng->lock);
            return;
        }
        snprintf(init_id, sizeof(init_id), "%s", eng->conn_peer_id);
        snprintf(resp_id, sizeof(resp_id), "%s", eng->local_peer_id);
        memcpy(init_nonce, eng->peer_nonce, 32U);
        memcpy(resp_nonce, eng->pair_nonce, 32U);
        bool has_tok = kc_cross_find_trusted_token_locked(eng, init_id, eng->conn_peer_host, eng->conn_peer_ip, tok);
        if (has_tok) {
            kc_cross_compute_mutual_tag(tok, "KC-CROSS-C2S-V2", init_id, resp_id, init_nonce, resp_nonce, expect);
            ok = kc_ct_memeq(expect, pl, 32U);
        }
        if (ok) {
            kc_cross_derive_session_keys(tok, init_nonce, resp_nonce, false,
                                         eng->tx_enc_key, eng->tx_mac_key, eng->rx_enc_key, eng->rx_mac_key);
            eng->tx_seq = 0ULL;
            eng->rx_seq = 0ULL;
            eng->session_keys_ready = true;
            eng->auth_phase = KC_CAUTH_AUTHENTICATED;
            eng->auth_fail_count = 0U;
            eng->state = KC_CROSS_CONNECTED;
            eng->handshake_deadline_ms = 0ULL;
            kc_cross_set_event_locked(eng, "Authenticated and connected (encrypted)");
        } else if (has_tok) {
            kc_cross_record_auth_fail_locked(eng, "Authentication failed (invalid peer token)");
        }
        LeaveCriticalSection(&eng->lock);

        if (ok) {
            uint8_t s_tag[32];
            kc_cross_compute_mutual_tag(tok, "KC-CROSS-S2C-V2", init_id, resp_id, init_nonce, resp_nonce, s_tag);
            uint8_t ok_pl[33];
            ok_pl[0] = 1U;
            memcpy(ok_pl + 1U, s_tag, 32U);
            (void)kc_cross_send_frame(eng, KC_CROSS_MSG_AUTH_OK, ok_pl, (uint32_t)sizeof(ok_pl));
            kc_secure_zero(s_tag, sizeof(s_tag));
        } else if (!has_tok) {
            uint8_t rej = 0U;
            (void)kc_cross_send_frame(eng, KC_CROSS_MSG_AUTH_OK, &rej, 1U);
            EnterCriticalSection(&eng->lock);
            kc_cross_close_peer_socket_locked(eng, "Peer not trusted — re-pair with PIN");
            LeaveCriticalSection(&eng->lock);
        }
        kc_secure_zero(tok, sizeof(tok));
        kc_secure_zero(expect, sizeof(expect));
        kc_secure_zero(init_nonce, sizeof(init_nonce));
        kc_secure_zero(resp_nonce, sizeof(resp_nonce));
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_AUTH_RESPONSE && len >= 32U && cur_phase == KC_CAUTH_PAIR_WAIT_RESP) {
        uint8_t pkey[32], expect[32], new_tok[32], wrapped_tok[32], s_tag[32];
        uint8_t init_nonce[32], resp_nonce[32];
        char pid[24], phost[64], pip[48], resp_id[24];
        bool ok = false;
        kc_cross_config_t save_cfg;
        memset(&save_cfg, 0, sizeof(save_cfg));

        EnterCriticalSection(&eng->lock);
        bool valid_state = (eng->incoming_pair && !eng->peer_is_initiator &&
                            eng->pairing_pin[0] != '\0' && GetTickCount64() < eng->pair_deadline_ms);
        if (!valid_state) {
            kc_cross_record_auth_fail_locked(eng, "Unexpected or expired pairing response");
            LeaveCriticalSection(&eng->lock);
            kc_cross_notify_ui(eng);
            return;
        }
        memcpy(init_nonce, eng->peer_nonce, 32U);
        memcpy(resp_nonce, eng->pair_nonce, 32U);
        snprintf(pid, sizeof(pid), "%s", eng->conn_peer_id);
        snprintf(resp_id, sizeof(resp_id), "%s", eng->local_peer_id);
        snprintf(phost, sizeof(phost), "%s", eng->conn_peer_host);
        snprintf(pip, sizeof(pip), "%s", eng->conn_peer_ip);
        kc_cross_derive_pin_key(eng->pairing_pin, resp_nonce, pkey);
        kc_cross_compute_mutual_tag(pkey, "KC-CROSS-C2S-V2", pid, resp_id, init_nonce, resp_nonce, expect);
        ok = kc_ct_memeq(expect, pl, 32U);

        if (ok && kc_cross_fill_random(new_tok, 32U)) {
            kc_cross_compute_mutual_tag(pkey, "KC-CROSS-S2C-V2", pid, resp_id, init_nonce, resp_nonce, s_tag);
            memcpy(wrapped_tok, new_tok, 32U);
            kc_cross_xor_stream(pkey, 0ULL, KC_CROSS_MSG_AUTH_OK, wrapped_tok, 32U);
            kc_cross_derive_session_keys(new_tok, init_nonce, resp_nonce, false,
                                         eng->tx_enc_key, eng->tx_mac_key, eng->rx_enc_key, eng->rx_mac_key);
            eng->tx_seq = 0ULL;
            eng->rx_seq = 0ULL;
            eng->session_keys_ready = true;
            eng->incoming_pair = false;
            eng->outgoing_pair = false;
            kc_secure_zero(eng->pairing_pin, sizeof(eng->pairing_pin));
            eng->pairing_secs_left = 0U;
            eng->auth_fail_count = 0U;
            eng->auth_phase = KC_CAUTH_AUTHENTICATED;
            eng->handshake_deadline_ms = 0ULL;
            eng->state = KC_CROSS_CONNECTED;
            kc_cross_store_trusted_locked(eng, pid, phost, pip, new_tok);
            kc_cross_set_event_locked(eng, "Paired and connected (encrypted)");
            save_cfg = eng->cfg;
        } else {
            ok = false;
            kc_cross_record_auth_fail_locked(eng, "Authentication failed (invalid PIN)");
        }
        LeaveCriticalSection(&eng->lock);

        if (ok) {
            (void)kc_cross_config_save_win(&save_cfg);
            uint8_t ok_pl[65];
            ok_pl[0] = 1U;
            memcpy(ok_pl + 1U, s_tag, 32U);
            memcpy(ok_pl + 33U, wrapped_tok, 32U);
            (void)kc_cross_send_frame(eng, KC_CROSS_MSG_AUTH_OK, ok_pl, (uint32_t)sizeof(ok_pl));
            kc_secure_zero(ok_pl, sizeof(ok_pl));
        }
        kc_secure_zero(pkey, sizeof(pkey));
        kc_secure_zero(expect, sizeof(expect));
        kc_secure_zero(new_tok, sizeof(new_tok));
        kc_secure_zero(wrapped_tok, sizeof(wrapped_tok));
        kc_secure_zero(s_tag, sizeof(s_tag));
        kc_secure_zero(init_nonce, sizeof(init_nonce));
        kc_secure_zero(resp_nonce, sizeof(resp_nonce));
        kc_secure_zero(&save_cfg, sizeof(save_cfg));
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_AUTH_OK && len >= 1U &&
        (cur_phase == KC_CAUTH_PAIR_SENT_RESP || cur_phase == KC_CAUTH_CHAL_SENT_RESP)) {
        kc_cross_config_t save_cfg;
        memset(&save_cfg, 0, sizeof(save_cfg));
        bool should_save = false;
        EnterCriticalSection(&eng->lock);
        if (!eng->peer_is_initiator || pl[0] == 0U || len < 33U) {
            const char *why = (pl[0] == 0U) ? "Remote host rejected auth/PIN" : "Invalid server auth proof";
            kc_cross_record_auth_fail_locked(eng, kc_cross_note_refused_locked(eng, why));
        } else {
            uint8_t expect_s[32];
            kc_cross_compute_mutual_tag(eng->pending_token, "KC-CROSS-S2C-V2",
                                        eng->local_peer_id, eng->conn_peer_id,
                                        eng->pair_nonce, eng->peer_nonce, expect_s);
            if (!kc_ct_memeq(expect_s, pl + 1U, 32U)) {
                kc_secure_zero(expect_s, sizeof(expect_s));
                kc_cross_record_auth_fail_locked(eng, "Server mutual authentication failed");
            } else {
                kc_secure_zero(expect_s, sizeof(expect_s));
                uint8_t master[32];
                if (cur_phase == KC_CAUTH_PAIR_SENT_RESP && len >= 65U) {
                    memcpy(master, pl + 33U, 32U);
                    kc_cross_xor_stream(eng->pending_token, 0ULL, KC_CROSS_MSG_AUTH_OK, master, 32U);
                    kc_cross_store_trusted_locked(eng, eng->conn_peer_id, eng->conn_peer_host, eng->conn_peer_ip, master);
                    save_cfg = eng->cfg;
                    should_save = true;
                } else {
                    memcpy(master, eng->pending_token, 32U);
                }
                kc_cross_derive_session_keys(master, eng->pair_nonce, eng->peer_nonce, true,
                                             eng->tx_enc_key, eng->tx_mac_key, eng->rx_enc_key, eng->rx_mac_key);
                kc_secure_zero(master, sizeof(master));
                kc_secure_zero(eng->pending_token, sizeof(eng->pending_token));
                kc_secure_zero(eng->pairing_pin, sizeof(eng->pairing_pin));
                kc_secure_zero(eng->pending_init_pin, sizeof(eng->pending_init_pin));
                eng->tx_seq = 0ULL;
                eng->rx_seq = 0ULL;
                eng->session_keys_ready = true;
                eng->incoming_pair = false;
                eng->outgoing_pair = false;
                eng->pairing_secs_left = 0U;
                eng->auth_fail_count = 0U;
                eng->auth_phase = KC_CAUTH_AUTHENTICATED;
                eng->handshake_deadline_ms = 0ULL;
                eng->state = KC_CROSS_CONNECTED;
                kc_cross_set_event_locked(eng, "Connected to peer (encrypted)");
            }
        }
        LeaveCriticalSection(&eng->lock);
        if (should_save) {
            (void)kc_cross_config_save_win(&save_cfg);
            kc_secure_zero(&save_cfg, sizeof(save_cfg));
        }
        kc_cross_notify_ui(eng);
        return;
    }

    /* Unknown / out-of-order handshake message */
    if (kc_cross_is_handshake_msg(type)) {
        EnterCriticalSection(&eng->lock);
        kc_cross_close_peer_socket_locked(eng, "Out-of-order handshake frame");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return;
    }

    /* Read active permissions for authenticated data/input/clipboard/file frames */
    EnterCriticalSection(&eng->lock);
    bool allow_km = eng->cfg.kb_mouse_enabled;
    bool allow_clip = eng->cfg.clipboard_enabled;
    bool allow_file = eng->cfg.file_transfer_enabled;
    char rx_dir[260];
    snprintf(rx_dir, sizeof(rx_dir), "%s", eng->cfg.receive_dir);
    LeaveCriticalSection(&eng->lock);

    if (type == KC_CROSS_MSG_MOUSE_MOVE && len >= 4U && allow_km) {
        int16_t dx = kc_cross_rd_i16_le(pl);
        int16_t dy = kc_cross_rd_i16_le(pl + 2U);
        INPUT inp;
        memset(&inp, 0, sizeof(inp));
        inp.type = INPUT_MOUSE;
        inp.mi.dx = (LONG)dx;
        inp.mi.dy = (LONG)dy;
        inp.mi.dwFlags = MOUSEEVENTF_MOVE;
        SendInput(1U, &inp, sizeof(INPUT));
        return;
    }

    if (type == KC_CROSS_MSG_MOUSE_BTN && len >= 2U && allow_km) {
        kc_cross_held_button(&eng->rx_held, pl[0], pl[1] != 0U);
        kc_cross_inject_mouse_btn(pl[0], pl[1] != 0U);
        return;
    }

    if (type == KC_CROSS_MSG_MOUSE_WHEEL && len >= 4U && allow_km) {
        int16_t delta = kc_cross_rd_i16_le(pl + 2U);
        INPUT inp;
        memset(&inp, 0, sizeof(inp));
        inp.type = INPUT_MOUSE;
        inp.mi.dwFlags = (pl[0] != 0U) ? MOUSEEVENTF_HWHEEL : MOUSEEVENTF_WHEEL;
        inp.mi.mouseData = (DWORD)(int32_t)delta;
        SendInput(1U, &inp, sizeof(INPUT));
        return;
    }

    if (type == KC_CROSS_MSG_KEY_EVENT && len >= 6U && allow_km) {
        uint16_t vk = kc_cross_rd_u16_le(pl);
        uint16_t scan = kc_cross_rd_u16_le(pl + 2U);
        bool down = (pl[4] != 0U);
        bool ext = (pl[5] != 0U);
        kc_cross_held_key(&eng->rx_held, vk, scan, ext, down);
        kc_cross_inject_key(vk, scan, ext, down);
        return;
    }

    if (type == KC_CROSS_MSG_EDGE_ENTER && len >= 4U && allow_km) {
        uint8_t side = pl[0];
        uint16_t norm = kc_cross_rd_u16_le(pl + 2U);
        if (norm > 10000U) norm = 5000U;
        int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        int l = GetSystemMetrics(SM_XVIRTUALSCREEN);
        int t = GetSystemMetrics(SM_YVIRTUALSCREEN);
        int x = l + w / 2;
        int y = t + h / 2;
        if (side == KC_CROSS_DIR_LEFT) { x = l + 8; y = t + (int)(((uint32_t)norm * (uint32_t)h) / 10000U); }
        else if (side == KC_CROSS_DIR_RIGHT) { x = l + w - 9; y = t + (int)(((uint32_t)norm * (uint32_t)h) / 10000U); }
        else if (side == KC_CROSS_DIR_TOP) { y = t + 8; x = l + (int)(((uint32_t)norm * (uint32_t)w) / 10000U); }
        else if (side == KC_CROSS_DIR_BOTTOM) { y = t + h - 9; x = l + (int)(((uint32_t)norm * (uint32_t)w) / 10000U); }
        SetCursorPos(x, y);
        EnterCriticalSection(&eng->lock);
        kc_cross_release_remote_locked(eng);
        eng->receiving_remote = true;
        eng->active_remote = false;
        eng->state = KC_CROSS_CONNECTED;
        kc_cross_set_event_locked(eng, "Receiving remote input");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_EDGE_RETURN) {
        EnterCriticalSection(&eng->lock);
        if (eng->active_remote) {
            kc_cross_release_remote_locked(eng);
            eng->active_remote = false;
            eng->state = KC_CROSS_CONNECTED;
            eng->last_return_ms = GetTickCount64();
        }
        eng->receiving_remote = false;
        kc_cross_set_event_locked(eng, "Control returned to local PC");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_CLIPBOARD_SYNC && len > 0U && allow_clip) {
        char *copy = (char *)malloc((size_t)len + 1U);
        if (copy) {
            memcpy(copy, pl, len);
            copy[len] = '\0';
            EnterCriticalSection(&eng->lock);
            free(eng->pending_clip_rx);
            eng->pending_clip_rx = copy;
            eng->has_pending_clip_rx = true;
            eng->clip_sync_count++;
            kc_cross_set_event_locked(eng, "Clipboard synced from peer");
            LeaveCriticalSection(&eng->lock);
            kc_cross_notify_ui(eng);
        }
        return;
    }

    if (type == KC_CROSS_MSG_FILE_BEGIN && !allow_file) {
        kc_cross_refuse_file(eng, "A file was refused because file transfer is off");
        return;
    }

    if (type == KC_CROSS_MSG_FILE_BEGIN && len >= 10U) {
        uint64_t fsz = kc_cross_rd_u64_le(pl);
        uint16_t nlen = kc_cross_rd_u16_le(pl + 8U);
        if (fsz > KC_CROSS_MAX_FILE_SIZE || (uint32_t)(10U + nlen) > len || nlen == 0U || nlen > 240U) {
            kc_cross_refuse_file(eng, "A file was refused because of its size or name");
            return;
        }
        char raw_name[256];
        char clean_name[256];
        memcpy(raw_name, pl + 10U, nlen);
        raw_name[nlen] = '\0';
        if (!kc_cross_sanitize_filename(raw_name, clean_name, sizeof(clean_name))) {
            kc_cross_refuse_file(eng, "A file was refused because of its size or name");
            return;
        }
        if (rx_dir[0] == '\0') {
            kc_cross_default_receive_dir(rx_dir);
        }
        if (!kc_cross_ensure_dir_w(rx_dir)) {
            kc_cross_refuse_file(eng, "A file was refused because the receive folder cannot be used");
            return;
        }
        wchar_t wdir[MAX_PATH], wname[MAX_PATH], wfull[MAX_PATH];
        memset(wdir, 0, sizeof(wdir));
        memset(wname, 0, sizeof(wname));
        memset(wfull, 0, sizeof(wfull));
        int nw1 = MultiByteToWideChar(CP_UTF8, 0U, rx_dir, -1, wdir, MAX_PATH);
        int nw2 = MultiByteToWideChar(CP_UTF8, 0U, clean_name, -1, wname, MAX_PATH);
        if (nw1 <= 0 || nw1 >= MAX_PATH || nw2 <= 0 || nw2 >= MAX_PATH) {
            kc_cross_refuse_file(eng, "A file was refused because of its size or name");
            return;
        }

        if (eng->rx_file != INVALID_HANDLE_VALUE) {
            CloseHandle(eng->rx_file);
            eng->rx_file = INVALID_HANDLE_VALUE;
            if (eng->rx_file_path[0]) {
                DeleteFileW(eng->rx_file_path);
                eng->rx_file_path[0] = L'\0';
            }
        }
        wchar_t stem[MAX_PATH];
        const wchar_t *dot = wcsrchr(wname, L'.');
        const wchar_t *ext = dot ? dot : L"";
        size_t stem_len = dot ? (size_t)(dot - wname) : wcslen(wname);
        if (stem_len >= MAX_PATH) stem_len = MAX_PATH - 1U;
        wcsncpy(stem, wname, stem_len);
        stem[stem_len] = L'\0';

        bool opened = false;
        for (unsigned attempt = 0U; attempt < 999U; ++attempt) {
            int nf = (attempt == 0U)
                ? _snwprintf(wfull, MAX_PATH, L"%ls\\%ls", wdir, wname)
                : _snwprintf(wfull, MAX_PATH, L"%ls\\%ls (%u)%ls", wdir, stem, attempt, ext);
            if (nf <= 0 || nf >= MAX_PATH) {
                break;
            }
            HANDLE fh = CreateFileW(wfull, GENERIC_WRITE, 0U, NULL, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
            if (fh != INVALID_HANDLE_VALUE) {
                eng->rx_file = fh;
                wcsncpy(eng->rx_file_path, wfull, MAX_PATH - 1U);
                eng->rx_file_path[MAX_PATH - 1] = L'\0';
                eng->rx_file_total = fsz;
                eng->rx_file_done = 0U;
                opened = true;
                break;
            }
            if (GetLastError() != ERROR_FILE_EXISTS) {
                break;
            }
        }
        if (!opened) {
            kc_cross_refuse_file(eng, "A file was refused because it could not be created");
            return;
        }
        EnterCriticalSection(&eng->lock);
        snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "Receiving: %.140s", clean_name);
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_FILE_CHUNK && eng->rx_file != INVALID_HANDLE_VALUE) {
        if (eng->rx_file_done + (uint64_t)len <= eng->rx_file_total) {
            DWORD wr = 0U;
            if (WriteFile(eng->rx_file, pl, (DWORD)len, &wr, NULL) && wr == (DWORD)len) {
                eng->rx_file_done += (uint64_t)wr;
            } else {
                CloseHandle(eng->rx_file);
                eng->rx_file = INVALID_HANDLE_VALUE;
                DeleteFileW(eng->rx_file_path);
                eng->rx_file_path[0] = L'\0';
                kc_cross_refuse_file(eng, "The incoming file could not be saved. Is the disk full?");
            }
        }
        return;
    }

    if (type == KC_CROSS_MSG_FILE_END && eng->rx_file != INVALID_HANDLE_VALUE) {
        bool complete = (eng->rx_file_done == eng->rx_file_total);
        CloseHandle(eng->rx_file);
        eng->rx_file = INVALID_HANDLE_VALUE;
        if (complete && eng->rx_file_path[0]) {
            kc_cross_write_motw(eng->rx_file_path);
        } else if (!complete && eng->rx_file_path[0]) {
            DeleteFileW(eng->rx_file_path);
        }
        eng->rx_file_path[0] = L'\0';
        EnterCriticalSection(&eng->lock);
        if (complete) {
            eng->files_recv++;
            snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "Received file (%llu bytes)",
                     (unsigned long long)eng->rx_file_total);
            kc_cross_set_event_locked(eng, eng->last_xfer_status);
        } else {
            snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "Incomplete file discarded");
        }
        LeaveCriticalSection(&eng->lock);
        uint8_t ok_b = complete ? 1U : 0U;
        (void)kc_cross_send_frame(eng, KC_CROSS_MSG_FILE_ACK, &ok_b, 1U);
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_FILE_ACK && len >= 1U) {
        EnterCriticalSection(&eng->lock);
        if (eng->file_tx == KC_CROSS_FILE_IDLE) {
            LeaveCriticalSection(&eng->lock);
            return;
        }
        if (pl[0] != 0U) {
            snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "File delivered");
            eng->file_tx = KC_CROSS_FILE_IDLE;
        } else {
            snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "The other PC did not accept the file");
            eng->file_tx = (eng->file_tx == KC_CROSS_FILE_SENDING) ? KC_CROSS_FILE_REFUSED : KC_CROSS_FILE_IDLE;
        }
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_LOCK_PC) {
        LockWorkStation();
        return;
    }

    if (type == KC_CROSS_MSG_DISCONNECT) {
        EnterCriticalSection(&eng->lock);
        kc_cross_close_peer_socket_locked(eng, "Peer disconnected");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
    }
}

/* ==================== Worker Threads ==================== */

static DWORD WINAPI kc_cross_udp_proc(LPVOID param) {
    kc_cross_engine_t *eng = (kc_cross_engine_t *)param;
    SOCKET rx_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (rx_sock != INVALID_SOCKET) {
        BOOL reuse = TRUE;
        BOOL bcast = TRUE;
        setsockopt(rx_sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse));
        setsockopt(rx_sock, SOL_SOCKET, SO_BROADCAST, (const char *)&bcast, sizeof(bcast));
        struct sockaddr_in bind_addr;
        memset(&bind_addr, 0, sizeof(bind_addr));
        bind_addr.sin_family = AF_INET;
        bind_addr.sin_port = htons((u_short)KC_CROSS_UDP_PORT);
        bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(rx_sock, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) != 0) {
            /* Fall back to ephemeral port for sending only */
            bind_addr.sin_port = 0;
            (void)bind(rx_sock, (struct sockaddr *)&bind_addr, sizeof(bind_addr));
        }
    }

    ULONGLONG last_bcast = 0U;
    ULONGLONG last_address = GetTickCount64();
    while (WaitForSingleObject(eng->stop_event, 0U) != WAIT_OBJECT_0) {
        if (rx_sock == INVALID_SOCKET) {
            Sleep(500U);
            continue;
        }
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(rx_sock, &rfds);
        struct timeval tv = {0, 250000};
        int sr = select(0, &rfds, NULL, NULL, &tv);
        if (sr == SOCKET_ERROR) {
            Sleep(50U);
            continue;
        }
        ULONGLONG now = GetTickCount64();

        if (sr > 0 && FD_ISSET(rx_sock, &rfds)) {
            char buf[512];
            struct sockaddr_in from;
            memset(&from, 0, sizeof(from));
            int from_len = (int)sizeof(from);
            int n = recvfrom(rx_sock, buf, (int)sizeof(buf) - 1, 0, (struct sockaddr *)&from, &from_len);
            if (n > 0) {
                buf[n] = '\0';
                kc_cross_beacon_t bc;
                if (kc_cross_parse_beacon(buf, (size_t)n, &bc) &&
                    _stricmp(bc.peer_id, eng->local_peer_id) != 0) {
                    char ip[48] = "";
                    inet_ntop(AF_INET, &from.sin_addr, ip, (socklen_t)sizeof(ip));

                    EnterCriticalSection(&eng->lock);
                    int idx = -1;
                    for (size_t i = 0U; i < eng->peer_count; ++i) {
                        /* Match strictly by (ip, peer_id) to prevent single-field poisoning */
                        if (_stricmp(eng->peers[i].peer_id, bc.peer_id) == 0 &&
                            _stricmp(eng->peers[i].ip, ip) == 0) {
                            idx = (int)i;
                            break;
                        }
                    }
                    bool added = false;
                    if (idx < 0 && eng->peer_count < KC_CROSS_MAX_PEERS) {
                        idx = (int)eng->peer_count++;
                        memset(&eng->peers[idx], 0, sizeof(eng->peers[idx]));
                        added = true;
                    }
                    if (idx >= 0) {
                        uint8_t dummy[32];
                        snprintf(eng->peers[idx].peer_id, sizeof(eng->peers[idx].peer_id), "%s", bc.peer_id);
                        snprintf(eng->peers[idx].host, sizeof(eng->peers[idx].host), "%s", bc.host);
                        snprintf(eng->peers[idx].ip, sizeof(eng->peers[idx].ip), "%s", ip);
                        eng->peers[idx].tcp_port = bc.tcp_port;
                        eng->peers[idx].last_seen_ms = now;
                        eng->peers[idx].trusted = kc_cross_find_trusted_token_locked(eng, bc.peer_id, NULL, NULL, dummy);
                        kc_secure_zero(dummy, sizeof(dummy));
                        eng->peers[idx].connected = (eng->state >= KC_CROSS_CONNECTED &&
                                                     _stricmp(eng->conn_peer_id, bc.peer_id) == 0 &&
                                                     _stricmp(eng->conn_peer_ip, ip) == 0);
                    }
                    LeaveCriticalSection(&eng->lock);
                    if (added) {
                        kc_cross_notify_ui(eng);
                    }
                }
            }
        }

        if ((now - last_address) >= KC_CROSS_ADDRESS_MS) {
            /* The address on the page is typed in on the other PC, so follow network changes. */
            char ip[48];
            last_address = now;
            kc_cross_detect_local_ip(ip);
            EnterCriticalSection(&eng->lock);
            bool moved = strcmp(eng->local_ip, ip) != 0;
            memcpy(eng->local_ip, ip, sizeof(eng->local_ip));
            LeaveCriticalSection(&eng->lock);
            if (moved) {
                kc_cross_notify_ui(eng);
            }
        }

        if ((now - last_bcast) >= 2000ULL) {
            last_bcast = now;
            kc_cross_beacon_t mine;
            memset(&mine, 0, sizeof(mine));
            EnterCriticalSection(&eng->lock);
            snprintf(mine.host, sizeof(mine.host), "%s", eng->local_host);
            mine.tcp_port = eng->local_tcp_port ? eng->local_tcp_port : (uint16_t)KC_CROSS_TCP_PORT;
            snprintf(mine.os, sizeof(mine.os), "win32");
            snprintf(mine.peer_id, sizeof(mine.peer_id), "%s", eng->local_peer_id);
            LeaveCriticalSection(&eng->lock);
            char msg[256];
            size_t mlen = kc_cross_format_beacon(&mine, msg, sizeof(msg));
            if (mlen > 0U) {
                struct sockaddr_in dst;
                memset(&dst, 0, sizeof(dst));
                dst.sin_family = AF_INET;
                dst.sin_port = htons((u_short)KC_CROSS_UDP_PORT);
                dst.sin_addr.s_addr = htonl(INADDR_BROADCAST);
                sendto(rx_sock, msg, (int)mlen, 0, (const struct sockaddr *)&dst, (int)sizeof(dst));
            }
            /* Expire stale peers (> 14s unseen unless connected) */
            bool changed = false;
            EnterCriticalSection(&eng->lock);
            for (size_t i = 0U; i < eng->peer_count;) {
                if (!eng->peers[i].connected && (now - eng->peers[i].last_seen_ms) > 14000ULL) {
                    if (i + 1U < eng->peer_count) {
                        memmove(&eng->peers[i], &eng->peers[i + 1U],
                                (eng->peer_count - i - 1U) * sizeof(eng->peers[0]));
                    }
                    eng->peer_count--;
                    changed = true;
                } else {
                    ++i;
                }
            }
            LeaveCriticalSection(&eng->lock);
            if (changed) {
                kc_cross_notify_ui(eng);
            }
        }
    }
    if (rx_sock != INVALID_SOCKET) {
        closesocket(rx_sock);
    }
    return 0;
}

static void kc_cross_apply_sock_opts(SOCKET s) {
    BOOL nodelay = TRUE;
    BOOL keepalive = TRUE;
    DWORD rcv_to = 5000U;
    DWORD snd_to = 5000U;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&nodelay, sizeof(nodelay));
    setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, (const char *)&keepalive, sizeof(keepalive));
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&rcv_to, sizeof(rcv_to));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&snd_to, sizeof(snd_to));
    /* A PC that went to sleep or lost its network must not keep the pointer for long. */
    struct tcp_keepalive alive = {1U, 5000U, 1000U};
    DWORD got = 0U, give_up_s = 6U;
    WSAIoctl(s, SIO_KEEPALIVE_VALS, &alive, sizeof(alive), NULL, 0U, &got, NULL, NULL);
    setsockopt(s, IPPROTO_TCP, TCP_MAXRT, (const char *)&give_up_s, sizeof(give_up_s));
}

static void kc_cross_perform_connect_tcp(kc_cross_engine_t *eng,
                                         const char *ip,
                                         uint16_t port,
                                         const char *pin) {
    struct in_addr inaddr;
    if (inet_pton(AF_INET, ip, &inaddr) != 1) {
        return;
    }
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        return;
    }
    u_long nonblock = 1UL;
    (void)ioctlsocket(s, FIONBIO, &nonblock);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons((u_short)port);
    sa.sin_addr = inaddr;
    int cr = connect(s, (const struct sockaddr *)&sa, sizeof(sa));
    bool connected = (cr == 0);
    if (!connected && WSAGetLastError() == WSAEWOULDBLOCK) {
        ULONGLONG dl = GetTickCount64() + 5000ULL;
        while (WaitForSingleObject(eng->stop_event, 0U) != WAIT_OBJECT_0) {
            ULONGLONG now = GetTickCount64();
            if (now >= dl) {
                break;
            }
            fd_set wfds, efds;
            FD_ZERO(&wfds);
            FD_ZERO(&efds);
            FD_SET(s, &wfds);
            FD_SET(s, &efds);
            struct timeval tv = {0, 200000};
            int sr = select(0, NULL, &wfds, &efds, &tv);
            if (sr > 0) {
                int so_err = 0;
                int so_len = (int)sizeof(so_err);
                if (FD_ISSET(s, &wfds) && getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&so_err, &so_len) == 0 && so_err == 0) {
                    connected = true;
                }
                break;
            }
            if (sr == SOCKET_ERROR) {
                break;
            }
        }
    }
    if (!connected) {
        closesocket(s);
        EnterCriticalSection(&eng->lock);
        kc_cross_set_event_locked(eng, "Could not connect to peer TCP port");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return;
    }
    nonblock = 0UL;
    (void)ioctlsocket(s, FIONBIO, &nonblock);
    kc_cross_apply_sock_opts(s);

    uint8_t local_nonce[32];
    if (!kc_cross_fill_random(local_nonce, 32U)) {
        closesocket(s);
        EnterCriticalSection(&eng->lock);
        kc_cross_set_event_locked(eng, "CSPRNG error — connection aborted");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return;
    }

    EnterCriticalSection(&eng->lock);
    kc_cross_close_peer_socket_locked(eng, NULL);
    eng->peer_sock = s;
    eng->peer_is_initiator = true;
    eng->auth_phase = KC_CAUTH_NONE;
    memcpy(eng->pair_nonce, local_nonce, 32U);
    eng->handshake_deadline_ms = GetTickCount64() + KC_CROSS_HANDSHAKE_MS;
    snprintf(eng->conn_peer_ip, sizeof(eng->conn_peer_ip), "%s", ip);
    eng->conn_peer_port = port;
    snprintf(eng->pending_init_pin, sizeof(eng->pending_init_pin), "%s", pin ? pin : "");
    kc_cross_set_event_locked(eng, "Connected TCP socket, authenticating...");
    LeaveCriticalSection(&eng->lock);

    kc_cross_send_hello(eng, local_nonce);
    kc_secure_zero(local_nonce, sizeof(local_nonce));
    kc_cross_notify_ui(eng);
}

static DWORD WINAPI kc_cross_tcp_proc(LPVOID param) {
    kc_cross_engine_t *eng = (kc_cross_engine_t *)param;
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls != INVALID_SOCKET) {
        BOOL excl = TRUE;
        setsockopt(ls, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&excl, sizeof(excl));
        struct sockaddr_in sa;
        memset(&sa, 0, sizeof(sa));
        sa.sin_family = AF_INET;
        sa.sin_port = htons((u_short)KC_CROSS_TCP_PORT);
        sa.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(ls, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
            sa.sin_port = 0;
            if (bind(ls, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
                closesocket(ls);
                ls = INVALID_SOCKET;
            }
        }
        if (ls != INVALID_SOCKET) {
            int salen = (int)sizeof(sa);
            if (getsockname(ls, (struct sockaddr *)&sa, &salen) == 0) {
                EnterCriticalSection(&eng->lock);
                eng->local_tcp_port = ntohs(sa.sin_port);
                LeaveCriticalSection(&eng->lock);
            }
            if (listen(ls, 4) != 0) {
                closesocket(ls);
                ls = INVALID_SOCKET;
            }
        }
    }
    EnterCriticalSection(&eng->lock);
    eng->listen_sock = ls;
    LeaveCriticalSection(&eng->lock);

    while (WaitForSingleObject(eng->stop_event, 0U) != WAIT_OBJECT_0) {
        kc_cross_release_held_here(eng);
        /* Handle queued GUI connect / disconnect requests exclusively on tcp_thread */
        bool do_conn = false;
        char c_ip[48] = "";
        uint16_t c_port = 0U;
        char c_pin[8] = "";
        bool do_disc = false;
        char d_reason[64] = "";

        EnterCriticalSection(&eng->lock);
        if (eng->disconnect_requested) {
            do_disc = true;
            snprintf(d_reason, sizeof(d_reason), "%s", eng->disconnect_reason);
            eng->disconnect_requested = false;
        }
        if (eng->has_pending_connect) {
            do_conn = true;
            snprintf(c_ip, sizeof(c_ip), "%s", eng->pending_conn_ip);
            c_port = eng->pending_conn_port;
            snprintf(c_pin, sizeof(c_pin), "%s", eng->pending_conn_pin);
            kc_secure_zero(eng->pending_conn_pin, sizeof(eng->pending_conn_pin));
            eng->has_pending_connect = false;
        }
        if (eng->peer_sock != INVALID_SOCKET &&
            eng->auth_phase != KC_CAUTH_AUTHENTICATED &&
            eng->handshake_deadline_ms > 0ULL &&
            GetTickCount64() >= eng->handshake_deadline_ms) {
            kc_cross_close_peer_socket_locked(eng, "Authentication timed out");
            do_disc = false;
            LeaveCriticalSection(&eng->lock);
            kc_cross_notify_ui(eng);
            continue;
        }
        if (do_disc) {
            kc_cross_close_peer_socket_locked(eng, d_reason);
            LeaveCriticalSection(&eng->lock);
            kc_cross_notify_ui(eng);
        } else {
            LeaveCriticalSection(&eng->lock);
        }

        if (do_conn) {
            kc_cross_perform_connect_tcp(eng, c_ip, c_port, c_pin);
            kc_secure_zero(c_pin, sizeof(c_pin));
            continue;
        }

        fd_set rfds;
        FD_ZERO(&rfds);
        if (ls != INVALID_SOCKET) {
            FD_SET(ls, &rfds);
        }
        EnterCriticalSection(&eng->lock);
        SOCKET ps = eng->peer_sock;
        LeaveCriticalSection(&eng->lock);
        if (ps != INVALID_SOCKET) {
            FD_SET(ps, &rfds);
        }
        if (ls == INVALID_SOCKET && ps == INVALID_SOCKET) {
            Sleep(100U);
            continue;
        }
        struct timeval tv = {0, 120000};
        int sr = select(0, &rfds, NULL, NULL, &tv);
        if (sr == SOCKET_ERROR) {
            Sleep(50U);
            continue;
        }
        if (sr == 0) {
            continue;
        }
        if (ls != INVALID_SOCKET && FD_ISSET(ls, &rfds)) {
            struct sockaddr_in from;
            memset(&from, 0, sizeof(from));
            int flen = (int)sizeof(from);
            SOCKET acc = accept(ls, (struct sockaddr *)&from, &flen);
            if (acc != INVALID_SOCKET) {
                char ip[48] = "";
                inet_ntop(AF_INET, &from.sin_addr, ip, (socklen_t)sizeof(ip));
                uint8_t local_nonce[32];
                bool rng_ok = kc_cross_fill_random(local_nonce, 32U);
                EnterCriticalSection(&eng->lock);
                bool locked_out = (GetTickCount64() < eng->lockout_until_ms);
                bool busy = (eng->peer_sock != INVALID_SOCKET);
                if (!busy && !locked_out && rng_ok) {
                    kc_cross_apply_sock_opts(acc);
                    eng->peer_sock = acc;
                    eng->peer_is_initiator = false;
                    eng->auth_phase = KC_CAUTH_NONE;
                    memcpy(eng->pair_nonce, local_nonce, 32U);
                    eng->handshake_deadline_ms = GetTickCount64() + KC_CROSS_HANDSHAKE_MS;
                    snprintf(eng->conn_peer_ip, sizeof(eng->conn_peer_ip), "%s", ip);
                    eng->conn_peer_port = ntohs(from.sin_port);
                }
                LeaveCriticalSection(&eng->lock);
                if (busy || locked_out || !rng_ok) {
                    closesocket(acc);
                } else {
                    kc_cross_send_hello(eng, local_nonce);
                }
                kc_secure_zero(local_nonce, sizeof(local_nonce));
            }
        }
        if (ps != INVALID_SOCKET && FD_ISSET(ps, &rfds)) {
            ULONGLONG frame_dl = GetTickCount64() + 10000ULL;
            uint8_t hdr[KC_CROSS_HEADER_SIZE];
            if (!kc_cross_recv_all(ps, hdr, KC_CROSS_HEADER_SIZE, frame_dl)) {
                EnterCriticalSection(&eng->lock);
                if (eng->peer_sock == ps) {
                    char why[64];
                    snprintf(why, sizeof(why), "%s", eng->disconnect_requested ? eng->disconnect_reason : "Connection closed");
                    kc_cross_close_peer_socket_locked(eng, kc_cross_note_refused_locked(eng, why));
                }
                LeaveCriticalSection(&eng->lock);
                kc_cross_notify_ui(eng);
                continue;
            }
            uint8_t mtype = 0U;
            uint32_t plen = 0U;
            if (!kc_cross_decode_header(hdr, &mtype, &plen)) {
                EnterCriticalSection(&eng->lock);
                if (eng->peer_sock == ps) {
                    kc_cross_close_peer_socket_locked(eng, "Protocol framing error");
                }
                LeaveCriticalSection(&eng->lock);
                kc_cross_notify_ui(eng);
                continue;
            }
            EnterCriticalSection(&eng->lock);
            bool expect_mac = (eng->session_keys_ready && !kc_cross_is_handshake_msg(mtype));
            uint64_t rseq = eng->rx_seq;
            uint8_t rx_enc[32], rx_mac[32];
            if (expect_mac) {
                memcpy(rx_enc, eng->rx_enc_key, 32U);
                memcpy(rx_mac, eng->rx_mac_key, 32U);
                eng->rx_seq++;
            }
            LeaveCriticalSection(&eng->lock);

            if (!expect_mac && kc_cross_is_handshake_msg(mtype) && plen > KC_CROSS_PREAUTH_MAX_PAYLOAD) {
                EnterCriticalSection(&eng->lock);
                if (eng->peer_sock == ps) {
                    kc_cross_close_peer_socket_locked(eng, "Pre-auth frame too large");
                }
                LeaveCriticalSection(&eng->lock);
                kc_cross_notify_ui(eng);
                continue;
            }
            if (expect_mac && plen < KC_CROSS_MAC_LEN) {
                kc_secure_zero(rx_enc, sizeof(rx_enc));
                kc_secure_zero(rx_mac, sizeof(rx_mac));
                EnterCriticalSection(&eng->lock);
                if (eng->peer_sock == ps) {
                    kc_cross_close_peer_socket_locked(eng, "Missing frame authentication tag");
                }
                LeaveCriticalSection(&eng->lock);
                kc_cross_notify_ui(eng);
                continue;
            }

            uint8_t *pl = NULL;
            if (plen > 0U) {
                pl = (uint8_t *)malloc((size_t)plen + 1U);
                if (!pl || !kc_cross_recv_all(ps, pl, (size_t)plen, frame_dl)) {
                    free(pl);
                    kc_secure_zero(rx_enc, sizeof(rx_enc));
                    kc_secure_zero(rx_mac, sizeof(rx_mac));
                    EnterCriticalSection(&eng->lock);
                    if (eng->peer_sock == ps) {
                        kc_cross_close_peer_socket_locked(eng, "Connection lost mid-frame");
                    }
                    LeaveCriticalSection(&eng->lock);
                    kc_cross_notify_ui(eng);
                    continue;
                }
                pl[plen] = 0U;
            }

            uint32_t plain_len = plen;
            if (expect_mac) {
                if (!pl) {
                    kc_secure_zero(rx_enc, sizeof(rx_enc));
                    kc_secure_zero(rx_mac, sizeof(rx_mac));
                    EnterCriticalSection(&eng->lock);
                    if (eng->peer_sock == ps) {
                        kc_cross_close_peer_socket_locked(eng, "Missing frame payload");
                    }
                    LeaveCriticalSection(&eng->lock);
                    kc_cross_notify_ui(eng);
                    continue;
                }
                plain_len = plen - KC_CROSS_MAC_LEN;
                uint8_t calc_mac[KC_CROSS_MAC_LEN];
                kc_cross_frame_mac(rx_mac, rseq, mtype, pl, (size_t)plain_len, calc_mac);
                bool mac_ok = kc_ct_memeq(calc_mac, pl + plain_len, KC_CROSS_MAC_LEN);
                kc_secure_zero(calc_mac, sizeof(calc_mac));
                if (!mac_ok) {
                    kc_secure_zero(pl, (size_t)plen + 1U);
                    free(pl);
                    kc_secure_zero(rx_enc, sizeof(rx_enc));
                    kc_secure_zero(rx_mac, sizeof(rx_mac));
                    EnterCriticalSection(&eng->lock);
                    if (eng->peer_sock == ps) {
                        kc_cross_close_peer_socket_locked(eng, "Frame authentication failed");
                    }
                    LeaveCriticalSection(&eng->lock);
                    kc_cross_notify_ui(eng);
                    continue;
                }
                if (plain_len > 0U) {
                    kc_cross_xor_stream(rx_enc, rseq, mtype, pl, (size_t)plain_len);
                    pl[plain_len] = 0U;
                }
                kc_secure_zero(rx_enc, sizeof(rx_enc));
                kc_secure_zero(rx_mac, sizeof(rx_mac));
            }

            kc_cross_handle_frame(eng, mtype, pl, plain_len);
            if (pl) {
                kc_secure_zero(pl, (size_t)plen + 1U);
                free(pl);
            }
        }
    }

    EnterCriticalSection(&eng->lock);
    if (eng->listen_sock != INVALID_SOCKET) {
        closesocket(eng->listen_sock);
        eng->listen_sock = INVALID_SOCKET;
    }
    kc_cross_close_peer_socket_locked(eng, NULL);
    LeaveCriticalSection(&eng->lock);
    kc_cross_release_held_here(eng);
    return 0;
}

static bool kc_cross_next_input(kc_cross_engine_t *eng, kc_cross_tx_item_t *item) {
    EnterCriticalSection(&eng->lock);
    bool has = eng->tx_count > 0U;
    if (has) {
        *item = eng->tx_q[eng->tx_head];
        eng->tx_head = (eng->tx_head + 1U) % KC_CROSS_TX_QUEUE_CAP;
        eng->tx_count--;
    }
    LeaveCriticalSection(&eng->lock);
    return has;
}

static void kc_cross_do_send_file(kc_cross_engine_t *eng, const wchar_t *wpath) {
    HANDLE fh = CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (fh == INVALID_HANDLE_VALUE) {
        EnterCriticalSection(&eng->lock);
        snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "Cannot open source file");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return;
    }
    LARGE_INTEGER fsz;
    if (!GetFileSizeEx(fh, &fsz) || fsz.QuadPart < 0 || (uint64_t)fsz.QuadPart > KC_CROSS_MAX_FILE_SIZE) {
        CloseHandle(fh);
        EnterCriticalSection(&eng->lock);
        snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "File exceeds 512 MB limit");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return;
    }

    const wchar_t *slash = wcsrchr(wpath, L'\\');
    const wchar_t *fslash = wcsrchr(wpath, L'/');
    if (fslash && (!slash || fslash > slash)) slash = fslash;
    const wchar_t *wbase = slash ? (slash + 1) : wpath;
    char utf8_name[240];
    int nbytes = WideCharToMultiByte(CP_UTF8, 0U, wbase, -1, utf8_name, (int)sizeof(utf8_name), NULL, NULL);
    if (nbytes <= 1) {
        snprintf(utf8_name, sizeof(utf8_name), "transfer.bin");
    }
    char clean_name[240];
    if (!kc_cross_sanitize_filename(utf8_name, clean_name, sizeof(clean_name))) {
        snprintf(clean_name, sizeof(clean_name), "transfer.bin");
    }

    uint16_t nlen = (uint16_t)strlen(clean_name);
    uint8_t begin[260];
    kc_cross_u64_le(begin, (uint64_t)fsz.QuadPart);
    kc_cross_u16_le(begin + 8U, nlen);
    memcpy(begin + 10U, clean_name, nlen);
    EnterCriticalSection(&eng->lock);
    eng->file_tx = KC_CROSS_FILE_SENDING;
    snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "Sending: %.140s", clean_name);
    LeaveCriticalSection(&eng->lock);
    kc_cross_notify_ui(eng);
    if (!kc_cross_send_frame(eng, KC_CROSS_MSG_FILE_BEGIN, begin, (uint32_t)(10U + nlen))) {
        CloseHandle(fh);
        EnterCriticalSection(&eng->lock);
        eng->file_tx = KC_CROSS_FILE_IDLE;
        snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "File send interrupted");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return;
    }

    uint8_t *buf = (uint8_t *)malloc(KC_CROSS_FILE_CHUNK_SZ);
    bool ok = (buf != NULL);
    bool refused = false;
    if (ok) {
        uint64_t rem = (uint64_t)fsz.QuadPart;
        while (rem > 0U) {
            /* The pointer and keys go first, or they would freeze until the file is through. */
            kc_cross_tx_item_t input;
            while (kc_cross_next_input(eng, &input)) {
                (void)kc_cross_send_frame(eng, input.msg_type, input.data, input.len);
            }
            EnterCriticalSection(&eng->lock);
            refused = (eng->file_tx != KC_CROSS_FILE_SENDING);
            LeaveCriticalSection(&eng->lock);
            if (refused || WaitForSingleObject(eng->stop_event, 0U) == WAIT_OBJECT_0) {
                ok = false;
                break;
            }
            DWORD to_read = (rem > KC_CROSS_FILE_CHUNK_SZ) ? (DWORD)KC_CROSS_FILE_CHUNK_SZ : (DWORD)rem;
            DWORD rd = 0U;
            if (!ReadFile(fh, buf, to_read, &rd, NULL) || rd == 0U) {
                ok = false;
                break;
            }
            if (!kc_cross_send_frame(eng, KC_CROSS_MSG_FILE_CHUNK, buf, (uint32_t)rd)) {
                ok = false;
                break;
            }
            rem -= (uint64_t)rd;
        }
        free(buf);
    }
    CloseHandle(fh);

    /* The status is set first: the answer to the last frame may come at once. */
    EnterCriticalSection(&eng->lock);
    if (eng->file_tx == KC_CROSS_FILE_SENDING && ok) {
        eng->files_sent++;
        eng->file_tx = KC_CROSS_FILE_SENT;
        snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "Sent: %.140s", clean_name);
        kc_cross_set_event_locked(eng, eng->last_xfer_status);
    } else {
        if (eng->file_tx == KC_CROSS_FILE_SENDING || eng->state < KC_CROSS_CONNECTED) {
            snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "File send interrupted");
        }
        eng->file_tx = KC_CROSS_FILE_IDLE;
    }
    LeaveCriticalSection(&eng->lock);
    if (!refused) {
        /* Also after a failure, so the other PC deletes the part it has. */
        (void)kc_cross_send_frame(eng, KC_CROSS_MSG_FILE_END, NULL, 0U);
    }
    kc_cross_notify_ui(eng);
}

static DWORD WINAPI kc_cross_tx_proc(LPVOID param) {
    kc_cross_engine_t *eng = (kc_cross_engine_t *)param;
    HANDLE waits[2] = {eng->stop_event, eng->tx_wake};
    while (WaitForMultipleObjects(2U, waits, FALSE, INFINITE) == WAIT_OBJECT_0 + 1U) {
        for (;;) {
            kc_cross_tx_item_t item;
            memset(&item, 0, sizeof(item));
            char *clip = NULL;
            bool has_file = false;
            wchar_t fpath[MAX_PATH];

            if (kc_cross_next_input(eng, &item)) {
                (void)kc_cross_send_frame(eng, item.msg_type, item.data, item.len);
                continue;
            }
            EnterCriticalSection(&eng->lock);
            if (eng->has_pending_clip_tx && eng->pending_clip_tx) {
                clip = eng->pending_clip_tx;
                eng->pending_clip_tx = NULL;
                eng->has_pending_clip_tx = false;
            } else if (eng->has_pending_file_tx && eng->pending_file_tx[0]) {
                wcsncpy(fpath, eng->pending_file_tx, MAX_PATH - 1U);
                fpath[MAX_PATH - 1] = L'\0';
                eng->has_pending_file_tx = false;
                eng->pending_file_tx[0] = L'\0';
                has_file = true;
            }
            LeaveCriticalSection(&eng->lock);

            if (clip) {
                size_t clen = strlen(clip);
                if (clen > 0U && clen <= KC_CROSS_MAX_CLIPBOARD) {
                    if (kc_cross_send_frame(eng, KC_CROSS_MSG_CLIPBOARD_SYNC, clip, (uint32_t)clen)) {
                        EnterCriticalSection(&eng->lock);
                        eng->clip_sync_count++;
                        kc_cross_set_event_locked(eng, "Sent clipboard to peer");
                        LeaveCriticalSection(&eng->lock);
                        kc_cross_notify_ui(eng);
                    }
                }
                free(clip);
                continue;
            }
            if (has_file) {
                kc_cross_do_send_file(eng, fpath);
                continue;
            }
            break;
        }
    }
    return 0;
}

/* ==================== Public Engine API ==================== */

/* The settings, and the ID under which paired PCs know this one. */
static bool kc_cross_load_identity(kc_cross_engine_t *eng) {
    bool loaded = kc_cross_config_load_win(&eng->cfg);
    if (!kc_cross_is_device_id(eng->cfg.device_id)) {
        uint8_t id[8];
        wchar_t path[MAX_PATH];
        if (!kc_cross_fill_random(id, sizeof(id))) {
            return false;
        }
        kc_cross_hex_encode(id, sizeof(id), eng->cfg.device_id, sizeof(eng->cfg.device_id));
        /* Do not write over a file that is there but could not be read. */
        if (loaded || (kc_cross_get_cfg_path(path, MAX_PATH, false) &&
                       GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)) {
            (void)kc_cross_config_save_win(&eng->cfg);
        }
    }
    snprintf(eng->local_peer_id, sizeof(eng->local_peer_id), "%s", eng->cfg.device_id);
    return true;
}

kc_cross_engine_t *kc_cross_engine_create(uintptr_t notify_hwnd, uint32_t notify_msg) {
    kc_cross_engine_t *eng = (kc_cross_engine_t *)calloc(1U, sizeof(kc_cross_engine_t));
    if (!eng) {
        return NULL;
    }
    eng->notify_hwnd = (HWND)notify_hwnd;
    eng->notify_msg = notify_msg;
    eng->listen_sock = INVALID_SOCKET;
    eng->peer_sock = INVALID_SOCKET;
    eng->rx_file = INVALID_HANDLE_VALUE;
    InitializeCriticalSection(&eng->lock);
    InitializeCriticalSection(&eng->send_lock);
    eng->stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    eng->tx_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!eng->stop_event || !eng->tx_wake) {
        if (eng->stop_event) CloseHandle(eng->stop_event);
        if (eng->tx_wake) CloseHandle(eng->tx_wake);
        DeleteCriticalSection(&eng->send_lock);
        DeleteCriticalSection(&eng->lock);
        free(eng);
        return NULL;
    }

    WSADATA wsa;
    eng->wsa_ready = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    if (!eng->wsa_ready) {
        CloseHandle(eng->stop_event);
        CloseHandle(eng->tx_wake);
        DeleteCriticalSection(&eng->send_lock);
        DeleteCriticalSection(&eng->lock);
        free(eng);
        return NULL;
    }

    DWORD hsz = (DWORD)sizeof(eng->local_host);
    if (!GetComputerNameExA(ComputerNameDnsHostname, eng->local_host, &hsz) || !eng->local_host[0]) {
        snprintf(eng->local_host, sizeof(eng->local_host), "Keychron-PC");
    }
    if (!kc_cross_load_identity(eng)) {
        CloseHandle(eng->stop_event);
        CloseHandle(eng->tx_wake);
        DeleteCriticalSection(&eng->send_lock);
        DeleteCriticalSection(&eng->lock);
        WSACleanup();
        free(eng);
        return NULL;
    }
    kc_cross_detect_local_ip(eng->local_ip);
    eng->screen_w = (uint16_t)GetSystemMetrics(SM_CXSCREEN);
    eng->screen_h = (uint16_t)GetSystemMetrics(SM_CYSCREEN);
    eng->local_tcp_port = (uint16_t)KC_CROSS_TCP_PORT;
    eng->last_clip_seq = GetClipboardSequenceNumber();
    kc_cross_set_event_locked(eng, "LAN discovery listening on UDP 47470 / TCP 47471");

    eng->tx_thread = CreateThread(NULL, 0U, kc_cross_tx_proc, eng, 0U, NULL);
    eng->tcp_thread = CreateThread(NULL, 0U, kc_cross_tcp_proc, eng, 0U, NULL);
    eng->udp_thread = CreateThread(NULL, 0U, kc_cross_udp_proc, eng, 0U, NULL);
    return eng;
}

void kc_cross_engine_destroy(kc_cross_engine_t *eng) {
    if (!eng) {
        return;
    }
    if (eng->mouse_hook) {
        UnhookWindowsHookEx(eng->mouse_hook);
        eng->mouse_hook = NULL;
    }
    if (eng->key_hook) {
        UnhookWindowsHookEx(eng->key_hook);
        eng->key_hook = NULL;
    }
    if (g_hook_eng == eng) {
        g_hook_eng = NULL;
    }
    SetEvent(eng->stop_event);
    SetEvent(eng->tx_wake);

    EnterCriticalSection(&eng->lock);
    if (eng->peer_sock != INVALID_SOCKET) {
        shutdown(eng->peer_sock, SD_BOTH);
    }
    if (eng->listen_sock != INVALID_SOCKET) {
        closesocket(eng->listen_sock);
        eng->listen_sock = INVALID_SOCKET;
    }
    LeaveCriticalSection(&eng->lock);

    HANDLE ths[3] = {eng->tx_thread, eng->tcp_thread, eng->udp_thread};
    bool all_joined = true;
    for (int i = 0; i < 3; ++i) {
        if (ths[i]) {
            if (WaitForSingleObject(ths[i], 8000U) != WAIT_OBJECT_0) {
                all_joined = false;
            }
            CloseHandle(ths[i]);
        }
    }
    if (!all_joined) {
        /* Leak struct safely rather than UAF-crashing a still-running worker thread */
        return;
    }
    free(eng->pending_clip_tx);
    free(eng->pending_clip_rx);
    if (eng->rx_file != INVALID_HANDLE_VALUE) {
        CloseHandle(eng->rx_file);
    }
    if (eng->stop_event) CloseHandle(eng->stop_event);
    if (eng->tx_wake) CloseHandle(eng->tx_wake);
    DeleteCriticalSection(&eng->send_lock);
    DeleteCriticalSection(&eng->lock);
    if (eng->wsa_ready) {
        WSACleanup();
    }
    kc_secure_zero(eng, sizeof(*eng));
    free(eng);
}

void kc_cross_engine_get_snapshot(kc_cross_engine_t *eng, kc_cross_ui_snapshot_t *out) {
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (!eng) {
        return;
    }
    EnterCriticalSection(&eng->lock);
    out->running = true;
    out->state = eng->state;
    out->cfg = eng->cfg;
    /* Never expose raw HMAC secret tokens in UI snapshots; replace with non-reversible SHA-256 fingerprint */
    for (size_t i = 0U; i < out->cfg.trusted_count && i < KC_CROSS_MAX_TRUSTED; ++i) {
        char fp[16];
        kc_cross_token_fingerprint(out->cfg.trusted[i].token_hex, fp);
        kc_secure_zero(out->cfg.trusted[i].token_hex, sizeof(out->cfg.trusted[i].token_hex));
        snprintf(out->cfg.trusted[i].token_hex, sizeof(out->cfg.trusted[i].token_hex), "%s", fp);
    }
    snprintf(out->local_host, sizeof(out->local_host), "%s", eng->local_host);
    snprintf(out->local_ip, sizeof(out->local_ip), "%s", eng->local_ip);
    snprintf(out->local_peer_id, sizeof(out->local_peer_id), "%s", eng->local_peer_id);
    out->local_tcp_port = eng->local_tcp_port;
    out->peer_count = eng->peer_count;
    if (out->peer_count > KC_CROSS_MAX_PEERS) out->peer_count = KC_CROSS_MAX_PEERS;
    memcpy(out->peers, eng->peers, out->peer_count * sizeof(out->peers[0]));
    out->active_remote = eng->active_remote;
    out->receiving_remote = eng->receiving_remote;
    snprintf(out->connected_peer_name, sizeof(out->connected_peer_name), "%s", eng->conn_peer_host);
    snprintf(out->connected_peer_ip, sizeof(out->connected_peer_ip), "%s", eng->conn_peer_ip);
    snprintf(out->connected_peer_id, sizeof(out->connected_peer_id), "%s", eng->conn_peer_id);
    out->connected_peer_w = eng->conn_peer_w;
    out->connected_peer_h = eng->conn_peer_h;
    out->incoming_pair = eng->incoming_pair;
    out->outgoing_pair = eng->outgoing_pair;
    snprintf(out->pairing_pin, sizeof(out->pairing_pin), "%s", eng->pairing_pin);
    snprintf(out->pairing_peer_name, sizeof(out->pairing_peer_name), "%s", eng->pairing_peer_name);
    snprintf(out->pairing_peer_ip, sizeof(out->pairing_peer_ip), "%s", eng->pairing_peer_ip);
    out->pairing_secs_left = eng->pairing_secs_left;
    out->files_sent = eng->files_sent;
    out->files_recv = eng->files_recv;
    out->clip_sync_count = eng->clip_sync_count;
    snprintf(out->last_xfer_status, sizeof(out->last_xfer_status), "%s", eng->last_xfer_status);
    snprintf(out->last_event, sizeof(out->last_event), "%s", eng->last_event);
    LeaveCriticalSection(&eng->lock);
}

void kc_cross_engine_apply_config(kc_cross_engine_t *eng, const kc_cross_config_t *cfg) {
    if (!eng || !cfg) {
        return;
    }
    kc_cross_config_t copy = *cfg;
    if (copy.receive_dir[0] == '\0') {
        kc_cross_default_receive_dir(copy.receive_dir);
    }
    EnterCriticalSection(&eng->lock);
    /* The caller's copy comes from a snapshot, where the pairing keys are masked. */
    memcpy(copy.trusted, eng->cfg.trusted, sizeof(copy.trusted));
    copy.trusted_count = eng->cfg.trusted_count;
    memcpy(copy.device_id, eng->cfg.device_id, sizeof(copy.device_id));
    eng->cfg = copy;
    if (!eng->cfg.kb_mouse_enabled && eng->active_remote) {
        kc_cross_release_remote_locked(eng);
        eng->active_remote = false;
        eng->state = (eng->peer_sock != INVALID_SOCKET) ? KC_CROSS_CONNECTED : KC_CROSS_IDLE;
    }
    LeaveCriticalSection(&eng->lock);
    (void)kc_cross_config_save_win(&copy);
    kc_secure_zero(&copy, sizeof(copy));
    kc_cross_update_hooks_gui(eng);
    kc_cross_notify_ui(eng);
}

/* Password managers mark what they copy this way, so that clipboard tools leave it alone. */
static bool kc_cross_clipboard_is_private(void) {
    if (IsClipboardFormatAvailable(RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing")) ||
        IsClipboardFormatAvailable(RegisterClipboardFormatW(L"Clipboard Viewer Ignore"))) {
        return true;
    }
    HANDLE h = GetClipboardData(RegisterClipboardFormatW(L"CanUploadToCloudClipboard"));
    const DWORD *allowed = (h && GlobalSize(h) >= sizeof(DWORD)) ? (const DWORD *)GlobalLock(h) : NULL;
    bool is_private = allowed && *allowed == 0U;
    if (allowed) {
        GlobalUnlock(h);
    }
    return is_private;
}

/* False only while another program has the clipboard open. Without usable text *out_utf8 stays NULL. */
static bool kc_cross_read_clipboard_utf8(bool automatic, char **out_utf8) {
    *out_utf8 = NULL;
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        return true;
    }
    if (!OpenClipboard(NULL)) {
        return false;
    }
    HANDLE h = (automatic && kc_cross_clipboard_is_private()) ? NULL : GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t *ws = (const wchar_t *)GlobalLock(h);
        if (ws) {
            int bytes = WideCharToMultiByte(CP_UTF8, 0U, ws, -1, NULL, 0, NULL, NULL);
            if (bytes > 1 && (uint32_t)bytes <= KC_CROSS_MAX_CLIPBOARD) {
                char *buf = (char *)malloc((size_t)bytes);
                if (buf) {
                    WideCharToMultiByte(CP_UTF8, 0U, ws, -1, buf, bytes, NULL, NULL);
                    *out_utf8 = buf;
                }
            }
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return true;
}

/* False only while another program has the clipboard open. */
static bool kc_cross_write_clipboard_utf8(kc_cross_engine_t *eng, const char *utf8) {
    int wlen = MultiByteToWideChar(CP_UTF8, 0U, utf8, -1, NULL, 0);
    HGLOBAL hg = (wlen > 0) ? GlobalAlloc(GMEM_MOVEABLE, (size_t)wlen * sizeof(wchar_t)) : NULL;
    wchar_t *dst = hg ? (wchar_t *)GlobalLock(hg) : NULL;
    if (!dst) {
        if (hg) {
            GlobalFree(hg);
        }
        return true;
    }
    MultiByteToWideChar(CP_UTF8, 0U, utf8, -1, dst, wlen);
    GlobalUnlock(hg);
    HWND owner = (eng && eng->notify_hwnd && IsWindow(eng->notify_hwnd)) ? eng->notify_hwnd : NULL;
    if (!OpenClipboard(owner)) {
        GlobalFree(hg);
        return false;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, hg)) {
        GlobalFree(hg);
    }
    CloseClipboard();
    return true;
}

/* False only while another program has the clipboard open. */
static bool kc_cross_queue_clipboard(kc_cross_engine_t *eng, bool automatic) {
    char *utf8 = NULL;
    if (!kc_cross_read_clipboard_utf8(automatic, &utf8)) {
        return false;
    }
    if (!utf8) {
        return true;
    }
    EnterCriticalSection(&eng->lock);
    bool ok = (eng->state >= KC_CROSS_CONNECTED && eng->cfg.clipboard_enabled);
    if (ok) {
        free(eng->pending_clip_tx);
        eng->pending_clip_tx = utf8;
        eng->has_pending_clip_tx = true;
        utf8 = NULL;
    }
    LeaveCriticalSection(&eng->lock);
    free(utf8);
    if (ok) {
        SetEvent(eng->tx_wake);
    }
    return true;
}

void kc_cross_engine_poll_timer(kc_cross_engine_t *eng) {
    if (!eng) {
        return;
    }
    kc_cross_update_hooks_gui(eng);

    char *rx_clip = NULL;
    bool paired_timeout = false;
    bool need_ui = false;
    bool auto_clip = false;
    bool connected = false;

    EnterCriticalSection(&eng->lock);
    if (eng->has_pending_clip_rx && eng->pending_clip_rx) {
        rx_clip = eng->pending_clip_rx;
        eng->pending_clip_rx = NULL;
        eng->has_pending_clip_rx = false;
    }
    if (eng->state == KC_CROSS_PAIR_PENDING) {
        ULONGLONG now = GetTickCount64();
        if (now >= eng->pair_deadline_ms) {
            paired_timeout = true;
            kc_cross_request_disconnect_locked(eng, "Pairing timed out after 59s");
        } else {
            uint32_t left = (uint32_t)((eng->pair_deadline_ms - now + 999ULL) / 1000ULL);
            if (left != eng->pairing_secs_left) {
                eng->pairing_secs_left = left;
                need_ui = true;
            }
        }
    }
    connected = (eng->state >= KC_CROSS_CONNECTED);
    auto_clip = (connected && eng->cfg.clipboard_enabled && eng->cfg.clipboard_auto_sync);
    LeaveCriticalSection(&eng->lock);

    if (rx_clip) {
        if (kc_cross_write_clipboard_utf8(eng, rx_clip)) {
            eng->last_clip_seq = GetClipboardSequenceNumber();
            need_ui = true;
        } else {
            /* Another program has the clipboard open: try again unless newer text came. */
            EnterCriticalSection(&eng->lock);
            if (!eng->has_pending_clip_rx) {
                eng->pending_clip_rx = rx_clip;
                eng->has_pending_clip_rx = true;
                rx_clip = NULL;
            }
            LeaveCriticalSection(&eng->lock);
        }
        free(rx_clip);
    } else if (auto_clip) {
        DWORD seq = GetClipboardSequenceNumber();
        if (seq != eng->last_clip_seq && kc_cross_queue_clipboard(eng, true)) {
            eng->last_clip_seq = seq;
        }
    }

    if (paired_timeout || need_ui) {
        kc_cross_notify_ui(eng);
    }
}

bool kc_cross_engine_connect_peer(kc_cross_engine_t *eng, const char *ip, uint16_t tcp_port, const char *pin_or_null) {
    if (!eng || !ip || !ip[0]) {
        return false;
    }
    uint16_t port = tcp_port ? tcp_port : (uint16_t)KC_CROSS_TCP_PORT;
    struct in_addr inaddr;
    if (inet_pton(AF_INET, ip, &inaddr) != 1) {
        return false;
    }
    /* Queue non-blocking connect onto tcp_thread so the GUI never freezes */
    EnterCriticalSection(&eng->lock);
    snprintf(eng->pending_conn_ip, sizeof(eng->pending_conn_ip), "%s", ip);
    eng->pending_conn_port = port;
    snprintf(eng->pending_conn_pin, sizeof(eng->pending_conn_pin), "%s", pin_or_null ? pin_or_null : "");
    eng->has_pending_connect = true;
    kc_cross_set_event_locked(eng, "Connecting to peer...");
    LeaveCriticalSection(&eng->lock);
    kc_cross_notify_ui(eng);
    return true;
}

bool kc_cross_engine_respond_pair(kc_cross_engine_t *eng, bool accept, const char *pin) {
    if (!eng) {
        return false;
    }
    if (!accept) {
        EnterCriticalSection(&eng->lock);
        kc_cross_request_disconnect_locked(eng, "Pairing cancelled");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return true;
    }

    uint8_t resp_nonce[32];
    uint8_t init_nonce[32];
    char init_id[24], resp_id[24];
    bool is_out = false;
    EnterCriticalSection(&eng->lock);
    is_out = (eng->outgoing_pair && eng->peer_is_initiator && eng->auth_phase == KC_CAUTH_PAIR_WAIT_RESP);
    memcpy(init_nonce, eng->pair_nonce, 32U);
    memcpy(resp_nonce, eng->peer_nonce, 32U);
    snprintf(init_id, sizeof(init_id), "%s", eng->local_peer_id);
    snprintf(resp_id, sizeof(resp_id), "%s", eng->conn_peer_id);
    LeaveCriticalSection(&eng->lock);

    if (is_out && pin && strlen(pin) == 6U) {
        uint8_t pkey[32], tag[32];
        kc_cross_derive_pin_key(pin, resp_nonce, pkey);
        kc_cross_compute_mutual_tag(pkey, "KC-CROSS-C2S-V2", init_id, resp_id, init_nonce, resp_nonce, tag);
        EnterCriticalSection(&eng->lock);
        memcpy(eng->pending_token, pkey, 32U);
        eng->auth_phase = KC_CAUTH_PAIR_SENT_RESP;
        LeaveCriticalSection(&eng->lock);
        bool sent = kc_cross_send_frame(eng, KC_CROSS_MSG_AUTH_RESPONSE, tag, 32U);
        kc_secure_zero(pkey, sizeof(pkey));
        kc_secure_zero(tag, sizeof(tag));
        kc_secure_zero(init_nonce, sizeof(init_nonce));
        kc_secure_zero(resp_nonce, sizeof(resp_nonce));
        return sent;
    }
    kc_secure_zero(init_nonce, sizeof(init_nonce));
    kc_secure_zero(resp_nonce, sizeof(resp_nonce));
    return false;
}

void kc_cross_engine_disconnect(kc_cross_engine_t *eng) {
    if (!eng) {
        return;
    }
    kc_cross_enqueue_small(eng, KC_CROSS_MSG_DISCONNECT, NULL, 0U);
    EnterCriticalSection(&eng->lock);
    kc_cross_request_disconnect_locked(eng, "Disconnected");
    LeaveCriticalSection(&eng->lock);
    kc_cross_update_hooks_gui(eng);
    kc_cross_notify_ui(eng);
}

bool kc_cross_engine_remove_trusted(kc_cross_engine_t *eng, const char *name_or_addr) {
    if (!eng || !name_or_addr || !name_or_addr[0]) {
        return false;
    }
    bool removed = false;
    kc_cross_config_t save_cfg;
    EnterCriticalSection(&eng->lock);
    for (size_t i = 0U; i < eng->cfg.trusted_count && i < KC_CROSS_MAX_TRUSTED; ++i) {
        if (_stricmp(eng->cfg.trusted[i].name, name_or_addr) == 0 ||
            _stricmp(eng->cfg.trusted[i].addr, name_or_addr) == 0 ||
            (eng->cfg.trusted[i].peer_id[0] && _stricmp(eng->cfg.trusted[i].peer_id, name_or_addr) == 0)) {
            if (eng->state >= KC_CROSS_CONNECTED && _stricmp(eng->cfg.trusted[i].peer_id, eng->conn_peer_id) == 0) {
                kc_cross_request_disconnect_locked(eng, "Pairing removed");
            }
            if (i + 1U < eng->cfg.trusted_count) {
                memmove(&eng->cfg.trusted[i], &eng->cfg.trusted[i + 1U],
                        (eng->cfg.trusted_count - i - 1U) * sizeof(eng->cfg.trusted[0]));
            }
            eng->cfg.trusted_count--;
            kc_secure_zero(&eng->cfg.trusted[eng->cfg.trusted_count], sizeof(eng->cfg.trusted[0]));
            removed = true;
            break;
        }
    }
    save_cfg = eng->cfg;
    LeaveCriticalSection(&eng->lock);
    if (removed) {
        (void)kc_cross_config_save_win(&save_cfg);
        kc_cross_notify_ui(eng);
    }
    kc_secure_zero(&save_cfg, sizeof(save_cfg));
    return removed;
}

void kc_cross_engine_clear_trusted(kc_cross_engine_t *eng) {
    if (!eng) {
        return;
    }
    kc_cross_config_t save_cfg;
    EnterCriticalSection(&eng->lock);
    kc_secure_zero(eng->cfg.trusted, sizeof(eng->cfg.trusted));
    eng->cfg.trusted_count = 0U;
    for (size_t i = 0U; i < eng->peer_count; ++i) {
        eng->peers[i].trusted = false;
    }
    if (eng->state >= KC_CROSS_CONNECTED) {
        kc_cross_request_disconnect_locked(eng, "Pairing removed");
    }
    save_cfg = eng->cfg;
    LeaveCriticalSection(&eng->lock);
    (void)kc_cross_config_save_win(&save_cfg);
    kc_secure_zero(&save_cfg, sizeof(save_cfg));
    kc_cross_notify_ui(eng);
}

bool kc_cross_engine_send_file(kc_cross_engine_t *eng, const wchar_t *path) {
    if (!eng || !path || !path[0]) {
        return false;
    }
    EnterCriticalSection(&eng->lock);
    bool ok = (eng->state >= KC_CROSS_CONNECTED && eng->cfg.file_transfer_enabled && !eng->has_pending_file_tx);
    if (ok) {
        wcsncpy(eng->pending_file_tx, path, MAX_PATH - 1U);
        eng->pending_file_tx[MAX_PATH - 1] = L'\0';
        eng->has_pending_file_tx = true;
        snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "Queuing file transfer...");
    }
    LeaveCriticalSection(&eng->lock);
    if (ok) {
        SetEvent(eng->tx_wake);
        kc_cross_notify_ui(eng);
    }
    return ok;
}

void kc_cross_engine_send_clipboard_now(kc_cross_engine_t *eng) {
    if (!eng) {
        return;
    }
    (void)kc_cross_queue_clipboard(eng, false);
}

void kc_cross_engine_toggle_remote(kc_cross_engine_t *eng, int force_state) {
    if (!eng) {
        return;
    }
    int want_remote = 0;
    int px = 0, py = 0;
    uint8_t dir = KC_CROSS_DIR_RIGHT;
    EnterCriticalSection(&eng->lock);
    if (eng->state < KC_CROSS_CONNECTED || !eng->cfg.kb_mouse_enabled) {
        LeaveCriticalSection(&eng->lock);
        return;
    }
    if (force_state < 0) {
        want_remote = eng->active_remote ? 0 : 1;
    } else {
        want_remote = (force_state != 0) ? 1 : 0;
    }
    dir = eng->cfg.direction ? eng->cfg.direction : (uint8_t)KC_CROSS_DIR_RIGHT;
    if (want_remote) {
        int vs_l = GetSystemMetrics(SM_XVIRTUALSCREEN);
        int vs_t = GetSystemMetrics(SM_YVIRTUALSCREEN);
        int vs_w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        int vs_h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        eng->park_x = vs_l + vs_w / 2;
        eng->park_y = vs_t + vs_h / 2;
        px = eng->park_x;
        py = eng->park_y;
        eng->remote_x = (int)(eng->conn_peer_w ? eng->conn_peer_w / 2U : 960U);
        eng->remote_y = (int)(eng->conn_peer_h ? eng->conn_peer_h / 2U : 540U);
        if (!eng->active_remote) {
            memset(eng->after_return, 0, sizeof(eng->after_return));
        }
        eng->active_remote = true;
        eng->receiving_remote = false;
        eng->state = KC_CROSS_REMOTE_ACTIVE;
        eng->last_edge_ms = GetTickCount64();
        kc_cross_set_event_locked(eng, "Switched input to remote PC");
    } else {
        kc_cross_release_remote_locked(eng);
        eng->active_remote = false;
        eng->state = KC_CROSS_CONNECTED;
        eng->last_return_ms = GetTickCount64();
        kc_cross_set_event_locked(eng, "Returned input to local PC");
    }
    LeaveCriticalSection(&eng->lock);

    if (want_remote) {
        SetCursorPos(px, py);
        uint8_t pl[4] = {(uint8_t)kc_cross_dir_opposite((kc_cross_dir_t)dir), 0U, 0x88U, 0x13U};
        kc_cross_enqueue_small(eng, KC_CROSS_MSG_EDGE_ENTER, pl, 4U);
    } else {
        kc_cross_enqueue_small(eng, KC_CROSS_MSG_EDGE_RETURN, NULL, 0U);
    }
    kc_cross_notify_ui(eng);
}

void kc_cross_engine_handle_hotkey(kc_cross_engine_t *eng, uint32_t hotkey_id) {
    if (!eng) {
        return;
    }
    if (hotkey_id == KC_CROSS_HK_TOGGLE_SCREEN) {
        kc_cross_engine_toggle_remote(eng, -1);
    } else if (hotkey_id == KC_CROSS_HK_ESCAPE_RETURN) {
        kc_cross_engine_toggle_remote(eng, 0);
    } else if (hotkey_id == KC_CROSS_HK_CLIPBOARD) {
        kc_cross_engine_send_clipboard_now(eng);
    } else if (hotkey_id == KC_CROSS_HK_NEXT_HOST || hotkey_id == KC_CROSS_HK_PREV_HOST) {
        char target_ip[48] = "";
        uint16_t target_port = (uint16_t)KC_CROSS_TCP_PORT;
        EnterCriticalSection(&eng->lock);
        if (eng->peer_count > 0U) {
            size_t cur = 0U;
            for (size_t i = 0U; i < eng->peer_count; ++i) {
                if (_stricmp(eng->peers[i].ip, eng->conn_peer_ip) == 0) {
                    cur = (hotkey_id == KC_CROSS_HK_NEXT_HOST)
                        ? ((i + 1U) % eng->peer_count)
                        : ((i + eng->peer_count - 1U) % eng->peer_count);
                    break;
                }
            }
            snprintf(target_ip, sizeof(target_ip), "%s", eng->peers[cur].ip);
            target_port = eng->peers[cur].tcp_port;
        }
        LeaveCriticalSection(&eng->lock);
        if (target_ip[0]) {
            (void)kc_cross_engine_connect_peer(eng, target_ip, target_port, NULL);
        }
    }
}

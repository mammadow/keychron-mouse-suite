#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shlobj.h>
#include <wincrypt.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cross_win.h"
#include "settings_win.h"

#define KC_CROSS_TX_QUEUE_CAP 256U
#define KC_CROSS_FILE_CHUNK_SZ 32768U
#define KC_CROSS_MAX_FILE_SIZE (512ULL * 1024ULL * 1024ULL)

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

    /* Pairing handshake state */
    bool incoming_pair;
    bool outgoing_pair;
    char pairing_pin[8];
    char pending_init_pin[8];
    char pairing_peer_name[64];
    char pairing_peer_ip[48];
    uint8_t pair_nonce[32];
    uint8_t pending_token[32];
    ULONGLONG pair_deadline_ms;
    uint32_t pairing_secs_left;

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

    /* Active incoming file receive state (owned by tcp_thread) */
    HANDLE rx_file;
    wchar_t rx_file_path[MAX_PATH];
    uint64_t rx_file_total;
    uint64_t rx_file_done;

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

static void kc_cross_fill_random(uint8_t *buf, size_t len) {
    HCRYPTPROV prov = 0U;
    if (CryptAcquireContextW(&prov, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT | CRYPT_SILENT)) {
        BOOL ok = CryptGenRandom(prov, (DWORD)len, buf);
        CryptReleaseContext(prov, 0U);
        if (ok) {
            return;
        }
    }
    LARGE_INTEGER qpc;
    QueryPerformanceCounter(&qpc);
    uint64_t seed = (uint64_t)qpc.QuadPart ^ (uint64_t)GetTickCount64() ^ ((uint64_t)GetCurrentProcessId() << 16);
    for (size_t i = 0U; i < len; ++i) {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;
        buf[i] = (uint8_t)(seed & 0xFFU);
    }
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
    _snwprintf(dir, MAX_PATH, L"%ls\\KeychronMouseSuite", appdata);
    dir[MAX_PATH - 1] = L'\0';
    if (create_dir) {
        CreateDirectoryW(dir, NULL);
    }
    _snwprintf(out, cap, L"%ls\\cross_config.json", dir);
    out[cap - 1] = L'\0';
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
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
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
            free(buf);
        }
    }
    CloseHandle(f);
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
    free(json);
    return ok;
}

static void kc_cross_ensure_dir_w(const char *dir_utf8) {
    if (!dir_utf8 || !dir_utf8[0]) {
        return;
    }
    wchar_t wdir[MAX_PATH];
    int n = MultiByteToWideChar(CP_UTF8, 0U, dir_utf8, -1, wdir, MAX_PATH);
    if (n <= 0) {
        return;
    }
    for (wchar_t *p = wdir; *p != L'\0'; ++p) {
        if (*p == L'\\' || *p == L'/') {
            if (p != wdir && *(p - 1) != L':') {
                wchar_t saved = *p;
                *p = L'\0';
                CreateDirectoryW(wdir, NULL);
                *p = saved;
            }
        }
    }
    CreateDirectoryW(wdir, NULL);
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

static bool kc_cross_recv_all(SOCKET s, uint8_t *buf, size_t len) {
    size_t got = 0U;
    while (got < len) {
        int n = recv(s, (char *)(buf + got), (int)(len - got), 0);
        if (n <= 0) {
            return false;
        }
        got += (size_t)n;
    }
    return true;
}

static bool kc_cross_send_frame(kc_cross_engine_t *eng, uint8_t msg_type, const void *payload, uint32_t len) {
    if (!eng || len > KC_CROSS_MAX_CLIPBOARD) {
        return false;
    }
    uint8_t hdr[KC_CROSS_HEADER_SIZE];
    kc_cross_encode_header(hdr, msg_type, len);
    EnterCriticalSection(&eng->send_lock);
    SOCKET s = eng->peer_sock;
    bool ok = (s != INVALID_SOCKET);
    if (ok) {
        ok = kc_cross_send_all(s, hdr, KC_CROSS_HEADER_SIZE);
        if (ok && len > 0U && payload) {
            ok = kc_cross_send_all(s, (const uint8_t *)payload, (size_t)len);
        }
    }
    LeaveCriticalSection(&eng->send_lock);
    return ok;
}

static void kc_cross_enqueue_small(kc_cross_engine_t *eng, uint8_t msg_type, const void *data, uint32_t len) {
    if (!eng || len > sizeof(eng->tx_q[0].data)) {
        return;
    }
    EnterCriticalSection(&eng->lock);
    if (eng->state >= KC_CROSS_CONNECTED || msg_type == KC_CROSS_MSG_EDGE_RETURN) {
        if (eng->tx_count == KC_CROSS_TX_QUEUE_CAP) {
            /* Drop oldest mouse move to avoid starving clicks/keys */
            eng->tx_head = (eng->tx_head + 1U) % KC_CROSS_TX_QUEUE_CAP;
            eng->tx_count--;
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

static bool kc_cross_find_trusted_token_locked(const kc_cross_engine_t *eng,
                                               const char *host,
                                               const char *ip,
                                               uint8_t out_token[32]) {
    if (!eng) {
        return false;
    }
    for (size_t i = 0U; i < eng->cfg.trusted_count && i < KC_CROSS_MAX_TRUSTED; ++i) {
        const kc_cross_trusted_peer_t *tp = &eng->cfg.trusted[i];
        bool match = false;
        if (host && host[0] && _stricmp(tp->name, host) == 0) {
            match = true;
        } else if (ip && ip[0] && _stricmp(tp->addr, ip) == 0) {
            match = true;
        }
        if (match && kc_cross_hex_decode(tp->token_hex, out_token, 32U)) {
            return true;
        }
    }
    return false;
}

static void kc_cross_store_trusted_locked(kc_cross_engine_t *eng,
                                          const char *host,
                                          const char *ip,
                                          const uint8_t token[32]) {
    char hex[65];
    kc_cross_hex_encode(token, 32U, hex, sizeof(hex));
    int slot = -1;
    for (size_t i = 0U; i < eng->cfg.trusted_count && i < KC_CROSS_MAX_TRUSTED; ++i) {
        if ((host && host[0] && _stricmp(eng->cfg.trusted[i].name, host) == 0) ||
            (ip && ip[0] && _stricmp(eng->cfg.trusted[i].addr, ip) == 0)) {
            slot = (int)i;
            break;
        }
    }
    if (slot < 0) {
        if (eng->cfg.trusted_count < KC_CROSS_MAX_TRUSTED) {
            slot = (int)eng->cfg.trusted_count++;
        } else {
            slot = 0;
        }
    }
    snprintf(eng->cfg.trusted[slot].name, sizeof(eng->cfg.trusted[slot].name), "%s",
             (host && host[0]) ? host : (ip ? ip : "Peer"));
    snprintf(eng->cfg.trusted[slot].addr, sizeof(eng->cfg.trusted[slot].addr), "%s",
             ip ? ip : "");
    snprintf(eng->cfg.trusted[slot].token_hex, sizeof(eng->cfg.trusted[slot].token_hex), "%s", hex);
    for (size_t i = 0U; i < eng->peer_count; ++i) {
        if ((host && _stricmp(eng->peers[i].host, host) == 0) ||
            (ip && _stricmp(eng->peers[i].ip, ip) == 0)) {
            eng->peers[i].trusted = true;
        }
    }
}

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
    eng->active_remote = false;
    eng->receiving_remote = false;
    eng->incoming_pair = false;
    eng->outgoing_pair = false;
    eng->pairing_pin[0] = '\0';
    eng->pending_init_pin[0] = '\0';
    eng->pairing_secs_left = 0U;
    eng->conn_peer_id[0] = '\0';
    eng->conn_peer_host[0] = '\0';
    eng->conn_peer_ip[0] = '\0';
    eng->tx_head = 0U;
    eng->tx_tail = 0U;
    eng->tx_count = 0U;
    for (size_t i = 0U; i < eng->peer_count; ++i) {
        eng->peers[i].connected = false;
    }
    if (reason && reason[0]) {
        kc_cross_set_event_locked(eng, reason);
    }
}

static void kc_cross_send_hello(kc_cross_engine_t *eng) {
    uint8_t pl[92];
    memset(pl, 0, sizeof(pl));
    snprintf((char *)pl, 24U, "%s", eng->local_peer_id);
    snprintf((char *)(pl + 24U), 64U, "%s", eng->local_host);
    kc_cross_u16_le(pl + 88U, eng->screen_w);
    kc_cross_u16_le(pl + 90U, eng->screen_h);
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
                (now - eng->last_return_ms) > 350U) {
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
                        norm_pos = (uint16_t)((vs_h > 1) ? ((rel_y * 10000) / (vs_h - 1)) : 5000);
                        eng->remote_y = (int)((norm_pos * (peer_h - 1U)) / 10000U);
                        eng->remote_x = (dir == KC_CROSS_DIR_RIGHT) ? 16 : ((int)peer_w - 17);
                    } else {
                        int rel_x = (int)ms->pt.x - vs_l;
                        norm_pos = (uint16_t)((vs_w > 1) ? ((rel_x * 10000) / (vs_w - 1)) : 5000);
                        eng->remote_x = (int)((norm_pos * (peer_w - 1U)) / 10000U);
                        eng->remote_y = (dir == KC_CROSS_DIR_BOTTOM) ? 16 : ((int)peer_h - 17);
                    }
                    eng->park_x = vs_l + vs_w / 2;
                    eng->park_y = vs_t + vs_h / 2;
                    eng->active_remote = true;
                    eng->state = KC_CROSS_REMOTE_ACTIVE;
                    eng->last_edge_ms = now;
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
            if ((now - eng->last_edge_ms) > 350U && dir != KC_CROSS_DIR_OFF) {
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
        LeaveCriticalSection(&eng->lock);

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
            kc_cross_enqueue_small(eng, KC_CROSS_MSG_MOUSE_BTN, bp, 3U);
            return 1;
        }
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
        EnterCriticalSection(&eng->lock);
        bool active = (eng->state == KC_CROSS_REMOTE_ACTIVE && eng->active_remote && eng->cfg.kb_mouse_enabled);
        LeaveCriticalSection(&eng->lock);
        if (!active) {
            return CallNextHookEx(eng->key_hook, nCode, wParam, lParam);
        }
        bool down = (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN);
        /* Escape hatch: Pause key or Ctrl+Alt+Esc immediately returns to local PC */
        bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
        if (down && (kb->vkCode == VK_PAUSE || (kb->vkCode == VK_ESCAPE && ctrl && alt))) {
            kc_cross_engine_toggle_remote(eng, 0);
            return 1;
        }
        uint8_t kp[6];
        kc_cross_u16_le(kp, (uint16_t)kb->vkCode);
        kc_cross_u16_le(kp + 2U, (uint16_t)kb->scanCode);
        kp[4] = down ? 1U : 0U;
        kp[5] = ((kb->flags & LLKHF_EXTENDED) != 0U) ? 1U : 0U;
        kc_cross_enqueue_small(eng, KC_CROSS_MSG_KEY_EVENT, kp, 6U);
        return 1;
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
    if (want && !eng->mouse_hook) {
        g_hook_eng = eng;
        eng->mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, kc_cross_mouse_hook, GetModuleHandleW(NULL), 0U);
        eng->key_hook = SetWindowsHookExW(WH_KEYBOARD_LL, kc_cross_key_hook, GetModuleHandleW(NULL), 0U);
    } else if (!want && (eng->mouse_hook || eng->key_hook)) {
        if (eng->mouse_hook) {
            UnhookWindowsHookEx(eng->mouse_hook);
            eng->mouse_hook = NULL;
        }
        if (eng->key_hook) {
            UnhookWindowsHookEx(eng->key_hook);
            eng->key_hook = NULL;
        }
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

static void kc_cross_handle_frame(kc_cross_engine_t *eng, uint8_t type, const uint8_t *pl, uint32_t len) {
    if (type == KC_CROSS_MSG_HELLO && len >= 92U) {
        char pid[24];
        char phost[64];
        memcpy(pid, pl, 24U);
        pid[23] = '\0';
        memcpy(phost, pl + 24U, 64U);
        phost[63] = '\0';
        uint16_t pw = kc_cross_rd_u16_le(pl + 88U);
        uint16_t ph = kc_cross_rd_u16_le(pl + 90U);

        uint8_t tok[32];
        bool has_tok = false;
        bool is_init = false;
        char pip[48];
        EnterCriticalSection(&eng->lock);
        snprintf(eng->conn_peer_id, sizeof(eng->conn_peer_id), "%s", pid);
        snprintf(eng->conn_peer_host, sizeof(eng->conn_peer_host), "%s", phost);
        eng->conn_peer_w = pw ? pw : 1920U;
        eng->conn_peer_h = ph ? ph : 1080U;
        snprintf(pip, sizeof(pip), "%s", eng->conn_peer_ip);
        is_init = eng->peer_is_initiator;
        has_tok = kc_cross_find_trusted_token_locked(eng, phost, pip, tok);
        LeaveCriticalSection(&eng->lock);

        if (is_init) {
            if (has_tok) {
                uint8_t chal[32];
                kc_cross_fill_random(chal, 32U);
                EnterCriticalSection(&eng->lock);
                memcpy(eng->pair_nonce, chal, 32U);
                memcpy(eng->pending_token, tok, 32U);
                LeaveCriticalSection(&eng->lock);
                (void)kc_cross_send_frame(eng, KC_CROSS_MSG_AUTH_CHALLENGE, chal, 32U);
            } else {
                uint8_t req[64];
                memset(req, 0, sizeof(req));
                snprintf((char *)req, 64U, "%s", eng->local_host);
                (void)kc_cross_send_frame(eng, KC_CROSS_MSG_PAIR_REQ, req, 64U);
            }
        }
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_PAIR_REQ && len >= 64U) {
        char peer_name[64];
        memcpy(peer_name, pl, 64U);
        peer_name[63] = '\0';

        uint8_t nonce[32];
        uint8_t pin_rng[4];
        kc_cross_fill_random(nonce, 32U);
        kc_cross_fill_random(pin_rng, 4U);
        uint32_t code = ((uint32_t)pin_rng[0] | ((uint32_t)pin_rng[1] << 8) | ((uint32_t)pin_rng[2] << 16)) % 1000000U;

        EnterCriticalSection(&eng->lock);
        memcpy(eng->pair_nonce, nonce, 32U);
        snprintf(eng->pairing_pin, sizeof(eng->pairing_pin), "%06u", (unsigned)code);
        snprintf(eng->pairing_peer_name, sizeof(eng->pairing_peer_name), "%s",
                 peer_name[0] ? peer_name : eng->conn_peer_host);
        snprintf(eng->pairing_peer_ip, sizeof(eng->pairing_peer_ip), "%s", eng->conn_peer_ip);
        eng->incoming_pair = true;
        eng->outgoing_pair = false;
        eng->state = KC_CROSS_PAIR_PENDING;
        eng->pair_deadline_ms = GetTickCount64() + 59000ULL;
        eng->pairing_secs_left = 59U;
        kc_cross_set_event_locked(eng, "Incoming pairing request — verify 6-digit PIN");
        LeaveCriticalSection(&eng->lock);

        uint8_t ack[33];
        ack[0] = 1U;
        memcpy(ack + 1U, nonce, 32U);
        (void)kc_cross_send_frame(eng, KC_CROSS_MSG_PAIR_ACK, ack, 33U);
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_PAIR_ACK && len >= 33U) {
        if (pl[0] == 0U) {
            EnterCriticalSection(&eng->lock);
            kc_cross_close_peer_socket_locked(eng, "Pairing declined by remote host");
            LeaveCriticalSection(&eng->lock);
            kc_cross_notify_ui(eng);
            return;
        }
        char pin_copy[8] = "";
        EnterCriticalSection(&eng->lock);
        memcpy(eng->pair_nonce, pl + 1U, 32U);
        snprintf(pin_copy, sizeof(pin_copy), "%s", eng->pending_init_pin);
        if (pin_copy[0] == '\0') {
            eng->outgoing_pair = true;
            eng->incoming_pair = false;
            eng->state = KC_CROSS_PAIR_PENDING;
            eng->pair_deadline_ms = GetTickCount64() + 59000ULL;
            eng->pairing_secs_left = 59U;
            snprintf(eng->pairing_peer_name, sizeof(eng->pairing_peer_name), "%s", eng->conn_peer_host);
            snprintf(eng->pairing_peer_ip, sizeof(eng->pairing_peer_ip), "%s", eng->conn_peer_ip);
            kc_cross_set_event_locked(eng, "Enter the 6-digit PIN shown on the remote PC");
        }
        LeaveCriticalSection(&eng->lock);

        if (strlen(pin_copy) == 6U) {
            uint8_t pkey[32], tag[32];
            kc_cross_derive_pin_key(pin_copy, pl + 1U, pkey);
            kc_cross_compute_auth_tag(pkey, pl + 1U, tag);
            EnterCriticalSection(&eng->lock);
            memcpy(eng->pending_token, pkey, 32U);
            LeaveCriticalSection(&eng->lock);
            (void)kc_cross_send_frame(eng, KC_CROSS_MSG_AUTH_RESPONSE, tag, 32U);
        }
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_AUTH_CHALLENGE && len >= 32U) {
        uint8_t tok[32];
        bool ok = false;
        EnterCriticalSection(&eng->lock);
        ok = kc_cross_find_trusted_token_locked(eng, eng->conn_peer_host, eng->conn_peer_ip, tok);
        LeaveCriticalSection(&eng->lock);
        if (!ok) {
            uint8_t req[64];
            memset(req, 0, sizeof(req));
            snprintf((char *)req, 64U, "%s", eng->local_host);
            (void)kc_cross_send_frame(eng, KC_CROSS_MSG_PAIR_REQ, req, 64U);
            return;
        }
        uint8_t tag[32];
        kc_cross_compute_auth_tag(tok, pl, tag);
        EnterCriticalSection(&eng->lock);
        memcpy(eng->pending_token, tok, 32U);
        LeaveCriticalSection(&eng->lock);
        (void)kc_cross_send_frame(eng, KC_CROSS_MSG_AUTH_RESPONSE, tag, 32U);
        return;
    }

    if (type == KC_CROSS_MSG_AUTH_RESPONSE && len >= 32U) {
        uint8_t expect[32], key[32];
        bool ok = false;
        bool was_pin_pair = false;
        char phost[64], pip[48];
        EnterCriticalSection(&eng->lock);
        was_pin_pair = eng->incoming_pair;
        if (was_pin_pair) {
            kc_cross_derive_pin_key(eng->pairing_pin, eng->pair_nonce, key);
            kc_cross_compute_auth_tag(key, eng->pair_nonce, expect);
        } else {
            memcpy(key, eng->pending_token, 32U);
            kc_cross_compute_auth_tag(key, eng->pair_nonce, expect);
        }
        ok = kc_ct_memeq(expect, pl, 32U);
        snprintf(phost, sizeof(phost), "%s", eng->conn_peer_host);
        snprintf(pip, sizeof(pip), "%s", eng->conn_peer_ip);
        if (ok) {
            eng->incoming_pair = false;
            eng->outgoing_pair = false;
            eng->pairing_pin[0] = '\0';
            eng->pairing_secs_left = 0U;
            eng->state = KC_CROSS_CONNECTED;
            kc_cross_store_trusted_locked(eng, phost, pip, key);
            kc_cross_set_event_locked(eng, "Authenticated and connected");
        } else {
            kc_cross_close_peer_socket_locked(eng, "Authentication failed (invalid PIN/token)");
        }
        kc_cross_config_t save_cfg = eng->cfg;
        LeaveCriticalSection(&eng->lock);

        if (ok) {
            if (was_pin_pair) {
                (void)kc_cross_config_save_win(&save_cfg);
            }
            uint8_t ack = 1U;
            (void)kc_cross_send_frame(eng, KC_CROSS_MSG_AUTH_OK, &ack, 1U);
        }
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_AUTH_OK && len >= 1U) {
        kc_cross_config_t save_cfg;
        bool should_save = false;
        EnterCriticalSection(&eng->lock);
        if (pl[0] != 0U) {
            eng->incoming_pair = false;
            eng->outgoing_pair = false;
            eng->pairing_pin[0] = '\0';
            eng->pending_init_pin[0] = '\0';
            eng->pairing_secs_left = 0U;
            eng->state = KC_CROSS_CONNECTED;
            kc_cross_store_trusted_locked(eng, eng->conn_peer_host, eng->conn_peer_ip, eng->pending_token);
            save_cfg = eng->cfg;
            should_save = true;
            kc_cross_set_event_locked(eng, "Connected to peer");
        } else {
            kc_cross_close_peer_socket_locked(eng, "Remote host rejected PIN");
        }
        LeaveCriticalSection(&eng->lock);
        if (should_save) {
            (void)kc_cross_config_save_win(&save_cfg);
        }
        kc_cross_notify_ui(eng);
        return;
    }

    /* Require authenticated connection for all input / clipboard / file frames */
    EnterCriticalSection(&eng->lock);
    bool authed = (eng->state >= KC_CROSS_CONNECTED);
    bool allow_km = eng->cfg.kb_mouse_enabled;
    bool allow_clip = eng->cfg.clipboard_enabled;
    bool allow_file = eng->cfg.file_transfer_enabled;
    char rx_dir[260];
    snprintf(rx_dir, sizeof(rx_dir), "%s", eng->cfg.receive_dir);
    LeaveCriticalSection(&eng->lock);

    if (!authed) {
        return;
    }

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
        INPUT inp;
        memset(&inp, 0, sizeof(inp));
        inp.type = INPUT_KEYBOARD;
        inp.ki.wVk = (WORD)vk;
        inp.ki.wScan = (WORD)scan;
        inp.ki.dwFlags = (down ? 0U : KEYEVENTF_KEYUP) | (ext ? KEYEVENTF_EXTENDEDKEY : 0U);
        SendInput(1U, &inp, sizeof(INPUT));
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
        eng->receiving_remote = true;
        eng->active_remote = false;
        kc_cross_set_event_locked(eng, "Receiving remote input");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return;
    }

    if (type == KC_CROSS_MSG_EDGE_RETURN) {
        EnterCriticalSection(&eng->lock);
        if (eng->active_remote) {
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

    if (type == KC_CROSS_MSG_FILE_BEGIN && len >= 10U && allow_file) {
        uint64_t fsz = kc_cross_rd_u64_le(pl);
        uint16_t nlen = kc_cross_rd_u16_le(pl + 8U);
        if (fsz > KC_CROSS_MAX_FILE_SIZE || (uint32_t)(10U + nlen) > len || nlen == 0U || nlen > 240U) {
            return;
        }
        char raw_name[256];
        char clean_name[256];
        memcpy(raw_name, pl + 10U, nlen);
        raw_name[nlen] = '\0';
        if (!kc_cross_sanitize_filename(raw_name, clean_name, sizeof(clean_name))) {
            return;
        }
        if (rx_dir[0] == '\0') {
            kc_cross_default_receive_dir(rx_dir);
        }
        kc_cross_ensure_dir_w(rx_dir);
        wchar_t wdir[MAX_PATH], wname[MAX_PATH], wfull[MAX_PATH];
        MultiByteToWideChar(CP_UTF8, 0U, rx_dir, -1, wdir, MAX_PATH);
        MultiByteToWideChar(CP_UTF8, 0U, clean_name, -1, wname, MAX_PATH);

        if (eng->rx_file != INVALID_HANDLE_VALUE) {
            CloseHandle(eng->rx_file);
            eng->rx_file = INVALID_HANDLE_VALUE;
        }
        wchar_t stem[MAX_PATH];
        const wchar_t *dot = wcsrchr(wname, L'.');
        const wchar_t *ext = dot ? dot : L"";
        size_t stem_len = dot ? (size_t)(dot - wname) : wcslen(wname);
        if (stem_len >= MAX_PATH) stem_len = MAX_PATH - 1U;
        wcsncpy(stem, wname, stem_len);
        stem[stem_len] = L'\0';

        for (unsigned attempt = 0U; attempt < 999U; ++attempt) {
            if (attempt == 0U) {
                _snwprintf(wfull, MAX_PATH, L"%ls\\%ls", wdir, wname);
            } else {
                _snwprintf(wfull, MAX_PATH, L"%ls\\%ls (%u)%ls", wdir, stem, attempt, ext);
            }
            wfull[MAX_PATH - 1] = L'\0';
            HANDLE fh = CreateFileW(wfull, GENERIC_WRITE, 0U, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            if (fh != INVALID_HANDLE_VALUE) {
                eng->rx_file = fh;
                wcsncpy(eng->rx_file_path, wfull, MAX_PATH - 1U);
                eng->rx_file_path[MAX_PATH - 1] = L'\0';
                eng->rx_file_total = fsz;
                eng->rx_file_done = 0U;
                break;
            }
            if (GetLastError() != ERROR_FILE_EXISTS) {
                break;
            }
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
            }
        }
        return;
    }

    if (type == KC_CROSS_MSG_FILE_END && eng->rx_file != INVALID_HANDLE_VALUE) {
        bool complete = (eng->rx_file_done == eng->rx_file_total);
        CloseHandle(eng->rx_file);
        eng->rx_file = INVALID_HANDLE_VALUE;
        if (!complete && eng->rx_file_path[0]) {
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
        if (pl[0] != 0U) {
            snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "File delivered cleanly");
        } else {
            snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "Peer rejected incoming file");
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
        ULONGLONG now = GetTickCount64();

        if (sr > 0 && FD_ISSET(rx_sock, &rfds)) {
            char buf[512];
            struct sockaddr_in from;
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
                        if (_stricmp(eng->peers[i].peer_id, bc.peer_id) == 0 ||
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
                        eng->peers[idx].trusted = kc_cross_find_trusted_token_locked(eng, bc.host, ip, dummy);
                        eng->peers[idx].connected = (eng->state >= KC_CROSS_CONNECTED &&
                                                     _stricmp(eng->conn_peer_ip, ip) == 0);
                    }
                    LeaveCriticalSection(&eng->lock);
                    if (added) {
                        kc_cross_notify_ui(eng);
                    }
                }
            }
        }

        if ((now - last_bcast) >= 2000ULL) {
            last_bcast = now;
            kc_cross_beacon_t mine;
            memset(&mine, 0, sizeof(mine));
            snprintf(mine.host, sizeof(mine.host), "%s", eng->local_host);
            mine.tcp_port = eng->local_tcp_port ? eng->local_tcp_port : (uint16_t)KC_CROSS_TCP_PORT;
            snprintf(mine.os, sizeof(mine.os), "win32");
            snprintf(mine.peer_id, sizeof(mine.peer_id), "%s", eng->local_peer_id);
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

static DWORD WINAPI kc_cross_tcp_proc(LPVOID param) {
    kc_cross_engine_t *eng = (kc_cross_engine_t *)param;
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls != INVALID_SOCKET) {
        BOOL reuse = TRUE;
        setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse));
        struct sockaddr_in sa;
        memset(&sa, 0, sizeof(sa));
        sa.sin_family = AF_INET;
        sa.sin_port = htons((u_short)KC_CROSS_TCP_PORT);
        sa.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(ls, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
            sa.sin_port = 0;
            (void)bind(ls, (struct sockaddr *)&sa, sizeof(sa));
        }
        int salen = (int)sizeof(sa);
        if (getsockname(ls, (struct sockaddr *)&sa, &salen) == 0) {
            eng->local_tcp_port = ntohs(sa.sin_port);
        }
        (void)listen(ls, 4);
    }
    EnterCriticalSection(&eng->lock);
    eng->listen_sock = ls;
    LeaveCriticalSection(&eng->lock);

    while (WaitForSingleObject(eng->stop_event, 0U) != WAIT_OBJECT_0) {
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
        struct timeval tv = {0, 80000};
        int sr = select(0, &rfds, NULL, NULL, &tv);
        if (sr <= 0) {
            continue;
        }
        if (ls != INVALID_SOCKET && FD_ISSET(ls, &rfds)) {
            struct sockaddr_in from;
            int flen = (int)sizeof(from);
            SOCKET acc = accept(ls, (struct sockaddr *)&from, &flen);
            if (acc != INVALID_SOCKET) {
                char ip[48] = "";
                inet_ntop(AF_INET, &from.sin_addr, ip, (socklen_t)sizeof(ip));
                EnterCriticalSection(&eng->lock);
                bool busy = (eng->peer_sock != INVALID_SOCKET);
                if (!busy) {
                    BOOL nodelay = TRUE;
                    setsockopt(acc, IPPROTO_TCP, TCP_NODELAY, (const char *)&nodelay, sizeof(nodelay));
                    DWORD rcv_to = 5000U;
                    setsockopt(acc, SOL_SOCKET, SO_RCVTIMEO, (const char *)&rcv_to, sizeof(rcv_to));
                    eng->peer_sock = acc;
                    eng->peer_is_initiator = false;
                    snprintf(eng->conn_peer_ip, sizeof(eng->conn_peer_ip), "%s", ip);
                    eng->conn_peer_port = ntohs(from.sin_port);
                }
                LeaveCriticalSection(&eng->lock);
                if (busy) {
                    closesocket(acc);
                } else {
                    kc_cross_send_hello(eng);
                }
            }
        }
        if (ps != INVALID_SOCKET && FD_ISSET(ps, &rfds)) {
            uint8_t hdr[KC_CROSS_HEADER_SIZE];
            if (!kc_cross_recv_all(ps, hdr, KC_CROSS_HEADER_SIZE)) {
                EnterCriticalSection(&eng->lock);
                if (eng->peer_sock == ps) {
                    kc_cross_close_peer_socket_locked(eng, "Connection closed");
                }
                LeaveCriticalSection(&eng->lock);
                kc_cross_notify_ui(eng);
                continue;
            }
            uint8_t mtype = 0U;
            uint32_t plen = 0U;
            if (!kc_cross_decode_header(hdr, &mtype, &plen) || plen > KC_CROSS_MAX_CLIPBOARD) {
                EnterCriticalSection(&eng->lock);
                if (eng->peer_sock == ps) {
                    kc_cross_close_peer_socket_locked(eng, "Protocol framing error");
                }
                LeaveCriticalSection(&eng->lock);
                kc_cross_notify_ui(eng);
                continue;
            }
            uint8_t *pl = NULL;
            if (plen > 0U) {
                pl = (uint8_t *)malloc((size_t)plen + 1U);
                if (!pl || !kc_cross_recv_all(ps, pl, (size_t)plen)) {
                    free(pl);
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
            kc_cross_handle_frame(eng, mtype, pl, plen);
            free(pl);
        }
    }

    EnterCriticalSection(&eng->lock);
    if (eng->listen_sock != INVALID_SOCKET) {
        closesocket(eng->listen_sock);
        eng->listen_sock = INVALID_SOCKET;
    }
    kc_cross_close_peer_socket_locked(eng, NULL);
    LeaveCriticalSection(&eng->lock);
    return 0;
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
    if (!kc_cross_send_frame(eng, KC_CROSS_MSG_FILE_BEGIN, begin, (uint32_t)(10U + nlen))) {
        CloseHandle(fh);
        return;
    }

    uint8_t *buf = (uint8_t *)malloc(KC_CROSS_FILE_CHUNK_SZ);
    bool ok = (buf != NULL);
    if (ok) {
        uint64_t rem = (uint64_t)fsz.QuadPart;
        while (rem > 0U && WaitForSingleObject(eng->stop_event, 0U) != WAIT_OBJECT_0) {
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

    if (ok && kc_cross_send_frame(eng, KC_CROSS_MSG_FILE_END, NULL, 0U)) {
        EnterCriticalSection(&eng->lock);
        eng->files_sent++;
        snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "Sent: %.140s", clean_name);
        kc_cross_set_event_locked(eng, eng->last_xfer_status);
        LeaveCriticalSection(&eng->lock);
    } else {
        EnterCriticalSection(&eng->lock);
        snprintf(eng->last_xfer_status, sizeof(eng->last_xfer_status), "File send interrupted");
        LeaveCriticalSection(&eng->lock);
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
            bool has_item = false;
            char *clip = NULL;
            bool has_file = false;
            wchar_t fpath[MAX_PATH];

            EnterCriticalSection(&eng->lock);
            if (eng->tx_count > 0U) {
                item = eng->tx_q[eng->tx_head];
                eng->tx_head = (eng->tx_head + 1U) % KC_CROSS_TX_QUEUE_CAP;
                eng->tx_count--;
                has_item = true;
            } else if (eng->has_pending_clip_tx && eng->pending_clip_tx) {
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

            if (has_item) {
                (void)kc_cross_send_frame(eng, item.msg_type, item.data, item.len);
                continue;
            }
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

    WSADATA wsa;
    eng->wsa_ready = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);

    DWORD hsz = (DWORD)sizeof(eng->local_host);
    if (!GetComputerNameExA(ComputerNameDnsHostname, eng->local_host, &hsz) || !eng->local_host[0]) {
        snprintf(eng->local_host, sizeof(eng->local_host), "Keychron-PC");
    }
    uint8_t id_bytes[8];
    kc_cross_fill_random(id_bytes, sizeof(id_bytes));
    kc_cross_hex_encode(id_bytes, sizeof(id_bytes), eng->local_peer_id, sizeof(eng->local_peer_id));
    kc_cross_detect_local_ip(eng->local_ip);
    eng->screen_w = (uint16_t)GetSystemMetrics(SM_CXSCREEN);
    eng->screen_h = (uint16_t)GetSystemMetrics(SM_CYSCREEN);
    eng->local_tcp_port = (uint16_t)KC_CROSS_TCP_PORT;
    eng->last_clip_seq = GetClipboardSequenceNumber();

    (void)kc_cross_config_load_win(&eng->cfg);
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
        closesocket(eng->peer_sock);
        eng->peer_sock = INVALID_SOCKET;
    }
    if (eng->listen_sock != INVALID_SOCKET) {
        closesocket(eng->listen_sock);
        eng->listen_sock = INVALID_SOCKET;
    }
    LeaveCriticalSection(&eng->lock);

    HANDLE ths[3] = {eng->tx_thread, eng->tcp_thread, eng->udp_thread};
    for (int i = 0; i < 3; ++i) {
        if (ths[i]) {
            WaitForSingleObject(ths[i], 3000U);
            CloseHandle(ths[i]);
        }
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
    eng->cfg = copy;
    if (!eng->cfg.kb_mouse_enabled && eng->active_remote) {
        eng->active_remote = false;
        eng->state = (eng->peer_sock != INVALID_SOCKET) ? KC_CROSS_CONNECTED : KC_CROSS_IDLE;
    }
    LeaveCriticalSection(&eng->lock);
    (void)kc_cross_config_save_win(&copy);
    kc_cross_update_hooks_gui(eng);
    kc_cross_notify_ui(eng);
}

static bool kc_cross_read_clipboard_utf8(char **out_utf8) {
    *out_utf8 = NULL;
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(NULL)) {
        return false;
    }
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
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
    return (*out_utf8 != NULL);
}

static void kc_cross_write_clipboard_utf8(const char *utf8) {
    if (!utf8) {
        return;
    }
    int wlen = MultiByteToWideChar(CP_UTF8, 0U, utf8, -1, NULL, 0);
    if (wlen <= 0) {
        return;
    }
    if (!OpenClipboard(NULL)) {
        return;
    }
    EmptyClipboard();
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, (size_t)wlen * sizeof(wchar_t));
    if (hg) {
        wchar_t *dst = (wchar_t *)GlobalLock(hg);
        if (dst) {
            MultiByteToWideChar(CP_UTF8, 0U, utf8, -1, dst, wlen);
            GlobalUnlock(hg);
            SetClipboardData(CF_UNICODETEXT, hg);
        } else {
            GlobalFree(hg);
        }
    }
    CloseClipboard();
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
            kc_cross_close_peer_socket_locked(eng, "Pairing timed out after 59s");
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
        kc_cross_write_clipboard_utf8(rx_clip);
        free(rx_clip);
        eng->last_clip_seq = GetClipboardSequenceNumber();
        need_ui = true;
    } else if (auto_clip) {
        DWORD seq = GetClipboardSequenceNumber();
        if (seq != eng->last_clip_seq) {
            eng->last_clip_seq = seq;
            kc_cross_engine_send_clipboard_now(eng);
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
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        return false;
    }
    DWORD rcv_to = 5000U;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&rcv_to, sizeof(rcv_to));
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons((u_short)port);
    sa.sin_addr = inaddr;
    if (connect(s, (const struct sockaddr *)&sa, sizeof(sa)) != 0) {
        closesocket(s);
        EnterCriticalSection(&eng->lock);
        kc_cross_set_event_locked(eng, "Could not connect to peer TCP port");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return false;
    }
    BOOL nodelay = TRUE;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&nodelay, sizeof(nodelay));

    EnterCriticalSection(&eng->lock);
    kc_cross_close_peer_socket_locked(eng, NULL);
    eng->peer_sock = s;
    eng->peer_is_initiator = true;
    snprintf(eng->conn_peer_ip, sizeof(eng->conn_peer_ip), "%s", ip);
    eng->conn_peer_port = port;
    snprintf(eng->pending_init_pin, sizeof(eng->pending_init_pin), "%s", pin_or_null ? pin_or_null : "");
    kc_cross_set_event_locked(eng, "Connected TCP socket, authenticating...");
    LeaveCriticalSection(&eng->lock);

    kc_cross_send_hello(eng);
    kc_cross_notify_ui(eng);
    return true;
}

bool kc_cross_engine_respond_pair(kc_cross_engine_t *eng, bool accept, const char *pin) {
    if (!eng) {
        return false;
    }
    if (!accept) {
        uint8_t rej = 0U;
        (void)kc_cross_send_frame(eng, KC_CROSS_MSG_AUTH_OK, &rej, 1U);
        EnterCriticalSection(&eng->lock);
        kc_cross_close_peer_socket_locked(eng, "Pairing cancelled");
        LeaveCriticalSection(&eng->lock);
        kc_cross_notify_ui(eng);
        return true;
    }

    uint8_t nonce[32];
    bool is_out = false;
    EnterCriticalSection(&eng->lock);
    is_out = eng->outgoing_pair;
    memcpy(nonce, eng->pair_nonce, 32U);
    LeaveCriticalSection(&eng->lock);

    if (is_out && pin && strlen(pin) == 6U) {
        uint8_t pkey[32], tag[32];
        kc_cross_derive_pin_key(pin, nonce, pkey);
        kc_cross_compute_auth_tag(pkey, nonce, tag);
        EnterCriticalSection(&eng->lock);
        memcpy(eng->pending_token, pkey, 32U);
        LeaveCriticalSection(&eng->lock);
        return kc_cross_send_frame(eng, KC_CROSS_MSG_AUTH_RESPONSE, tag, 32U);
    }
    return true;
}

void kc_cross_engine_disconnect(kc_cross_engine_t *eng) {
    if (!eng) {
        return;
    }
    (void)kc_cross_send_frame(eng, KC_CROSS_MSG_DISCONNECT, NULL, 0U);
    EnterCriticalSection(&eng->lock);
    kc_cross_close_peer_socket_locked(eng, "Disconnected");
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
            _stricmp(eng->cfg.trusted[i].addr, name_or_addr) == 0) {
            if (i + 1U < eng->cfg.trusted_count) {
                memmove(&eng->cfg.trusted[i], &eng->cfg.trusted[i + 1U],
                        (eng->cfg.trusted_count - i - 1U) * sizeof(eng->cfg.trusted[0]));
            }
            eng->cfg.trusted_count--;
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
    return removed;
}

void kc_cross_engine_clear_trusted(kc_cross_engine_t *eng) {
    if (!eng) {
        return;
    }
    kc_cross_config_t save_cfg;
    EnterCriticalSection(&eng->lock);
    eng->cfg.trusted_count = 0U;
    for (size_t i = 0U; i < eng->peer_count; ++i) {
        eng->peers[i].trusted = false;
    }
    save_cfg = eng->cfg;
    LeaveCriticalSection(&eng->lock);
    (void)kc_cross_config_save_win(&save_cfg);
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
    char *utf8 = NULL;
    if (!kc_cross_read_clipboard_utf8(&utf8)) {
        return;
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
        eng->active_remote = true;
        eng->state = KC_CROSS_REMOTE_ACTIVE;
        eng->last_edge_ms = GetTickCount64();
        kc_cross_set_event_locked(eng, "Switched input to remote PC");
    } else {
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

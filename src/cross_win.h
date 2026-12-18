#ifndef KEYCHRON_CROSS_WIN_H
#define KEYCHRON_CROSS_WIN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cross_proto.h"

#define KC_CROSS_MAX_PEERS 16U

typedef enum kc_cross_conn_state {
    KC_CROSS_IDLE = 0,
    KC_CROSS_PAIR_PENDING = 1,
    KC_CROSS_CONNECTED = 2,
    KC_CROSS_REMOTE_ACTIVE = 3
} kc_cross_conn_state_t;

typedef struct kc_cross_peer_info {
    char peer_id[24];
    char host[64];
    char ip[48];
    uint16_t tcp_port;
    uint16_t screen_w;
    uint16_t screen_h;
    bool trusted;
    bool connected;
    uint64_t last_seen_ms;
} kc_cross_peer_info_t;

typedef struct kc_cross_ui_snapshot {
    bool running;
    kc_cross_conn_state_t state;
    kc_cross_config_t cfg;
    char local_host[64];
    char local_ip[48];
    char local_peer_id[24];
    uint16_t local_tcp_port;
    size_t peer_count;
    kc_cross_peer_info_t peers[KC_CROSS_MAX_PEERS];
    bool active_remote;
    bool receiving_remote;
    char connected_peer_name[64];
    char connected_peer_ip[48];
    char connected_peer_id[24];
    uint16_t connected_peer_w;
    uint16_t connected_peer_h;
    bool incoming_pair;
    bool outgoing_pair;
    char pairing_pin[8];
    char pairing_peer_name[64];
    char pairing_peer_ip[48];
    uint32_t pairing_secs_left;
    uint64_t files_sent;
    uint64_t files_recv;
    uint64_t clip_sync_count;
    char last_xfer_status[160];
    char last_event[192];
} kc_cross_ui_snapshot_t;

typedef struct kc_cross_engine kc_cross_engine_t;

enum {
    KC_CROSS_HK_TOGGLE_SCREEN = 1,
    KC_CROSS_HK_CLIPBOARD = 2,
    KC_CROSS_HK_NEXT_HOST = 3,
    KC_CROSS_HK_PREV_HOST = 4,
    KC_CROSS_HK_ESCAPE_RETURN = 5
};

bool kc_cross_config_load_win(kc_cross_config_t *out);
bool kc_cross_config_save_win(const kc_cross_config_t *cfg);

kc_cross_engine_t *kc_cross_engine_create(uintptr_t notify_hwnd, uint32_t notify_msg);
void kc_cross_engine_destroy(kc_cross_engine_t *eng);

void kc_cross_engine_get_snapshot(kc_cross_engine_t *eng, kc_cross_ui_snapshot_t *out);
void kc_cross_engine_apply_config(kc_cross_engine_t *eng, const kc_cross_config_t *cfg);
void kc_cross_engine_poll_timer(kc_cross_engine_t *eng);

bool kc_cross_engine_connect_peer(kc_cross_engine_t *eng, const char *ip, uint16_t tcp_port, const char *pin_or_null);
bool kc_cross_engine_respond_pair(kc_cross_engine_t *eng, bool accept, const char *pin);
void kc_cross_engine_disconnect(kc_cross_engine_t *eng);
bool kc_cross_engine_remove_trusted(kc_cross_engine_t *eng, const char *name_or_addr);
void kc_cross_engine_clear_trusted(kc_cross_engine_t *eng);

bool kc_cross_engine_send_file(kc_cross_engine_t *eng, const wchar_t *path);
void kc_cross_engine_send_clipboard_now(kc_cross_engine_t *eng);
void kc_cross_engine_toggle_remote(kc_cross_engine_t *eng, int force_state);
void kc_cross_engine_handle_hotkey(kc_cross_engine_t *eng, uint32_t hotkey_id);

#endif /* KEYCHRON_CROSS_WIN_H */

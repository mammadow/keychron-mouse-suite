#ifndef KEYCHRON_CROSS_PROTO_H
#define KEYCHRON_CROSS_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KC_CROSS_UDP_PORT            47470U
#define KC_CROSS_TCP_PORT            47471U
#define KC_CROSS_PROTO_VER           2U
#define KC_CROSS_HEADER_SIZE         8U
#define KC_CROSS_PREAUTH_MAX_PAYLOAD 1024U
#define KC_CROSS_MAC_LEN             16U
#define KC_CROSS_MAX_FRAME_PAYLOAD   131072U
#define KC_CROSS_MAX_CLIPBOARD       (4U * 1024U * 1024U)
#define KC_CROSS_MAX_TRUSTED         8U
#define KC_CROSS_PIN_PBKDF2_ITERS    20000U

typedef enum kc_cross_dir {
    KC_CROSS_DIR_OFF = 0,
    KC_CROSS_DIR_LEFT = 1,
    KC_CROSS_DIR_RIGHT = 2,
    KC_CROSS_DIR_TOP = 3,
    KC_CROSS_DIR_BOTTOM = 4
} kc_cross_dir_t;

typedef enum kc_cross_msg_type {
    KC_CROSS_MSG_HELLO = 1,
    KC_CROSS_MSG_PAIR_REQ = 2,
    KC_CROSS_MSG_PAIR_ACK = 3,
    KC_CROSS_MSG_AUTH_CHALLENGE = 4,
    KC_CROSS_MSG_AUTH_RESPONSE = 5,
    KC_CROSS_MSG_AUTH_OK = 6,
    KC_CROSS_MSG_MOUSE_MOVE = 10,
    KC_CROSS_MSG_MOUSE_BTN = 11,
    KC_CROSS_MSG_MOUSE_WHEEL = 12,
    KC_CROSS_MSG_KEY_EVENT = 13,
    KC_CROSS_MSG_EDGE_ENTER = 14,
    KC_CROSS_MSG_EDGE_RETURN = 15,
    KC_CROSS_MSG_CLIPBOARD_SYNC = 20,
    KC_CROSS_MSG_FILE_BEGIN = 30,
    KC_CROSS_MSG_FILE_CHUNK = 31,
    KC_CROSS_MSG_FILE_END = 32,
    KC_CROSS_MSG_FILE_ACK = 33,
    KC_CROSS_MSG_LOCK_PC = 40,
    KC_CROSS_MSG_ROLE_SWAP = 41,
    KC_CROSS_MSG_PING = 50,
    KC_CROSS_MSG_DISCONNECT = 99
} kc_cross_msg_type_t;

typedef struct kc_cross_beacon {
    char host[64];
    uint16_t tcp_port;
    char os[24];
    char peer_id[24];
} kc_cross_beacon_t;

typedef struct kc_cross_trusted_peer {
    char peer_id[24];
    char name[64];
    char addr[64];
    char token_hex[65];
} kc_cross_trusted_peer_t;

typedef struct kc_cross_config {
    bool kb_mouse_enabled;
    uint8_t direction; /* kc_cross_dir_t */
    bool hold_ctrl_to_cross;
    bool clipboard_enabled;
    bool clipboard_auto_sync;
    bool file_transfer_enabled;
    char receive_dir[260];
    char auto_connect_host[64];
    char device_id[24]; /* this PC, for the PCs it is paired with; never changes */
    uint8_t trusted_count;
    kc_cross_trusted_peer_t trusted[KC_CROSS_MAX_TRUSTED];
} kc_cross_config_t;

/* FIPS 180-4 SHA-256 & RFC 2104 HMAC-SHA256 */
void kc_secure_zero(void *ptr, size_t len);
void kc_sha256(const uint8_t *data, size_t len, uint8_t out_digest[32]);
void kc_hmac_sha256(const uint8_t *key, size_t key_len,
                    const uint8_t *msg, size_t msg_len,
                    uint8_t out_mac[32]);
bool kc_ct_memeq(const uint8_t *a, const uint8_t *b, size_t len);

void kc_cross_hex_encode(const uint8_t *src, size_t len, char *out_hex, size_t cap);
bool kc_cross_hex_decode(const char *hex, uint8_t *out_bytes, size_t expected_len);

/* PBKDF2-HMAC-SHA256 PIN derivation, mutual auth tags, and Encrypt-then-MAC session framing */
void kc_cross_derive_pin_key(const char *pin6, const uint8_t nonce[32], uint8_t out_key[32]);
void kc_cross_compute_auth_tag(const uint8_t key[32], const uint8_t challenge[32], uint8_t out_tag[32]);
void kc_cross_compute_mutual_tag(const uint8_t key[32],
                                 const char *label,
                                 const char *init_id,
                                 const char *resp_id,
                                 const uint8_t init_nonce[32],
                                 const uint8_t resp_nonce[32],
                                 uint8_t out_tag[32]);
void kc_cross_derive_session_keys(const uint8_t master_key[32],
                                  const uint8_t init_nonce[32],
                                  const uint8_t resp_nonce[32],
                                  bool is_initiator,
                                  uint8_t tx_enc[32],
                                  uint8_t tx_mac[32],
                                  uint8_t rx_enc[32],
                                  uint8_t rx_mac[32]);
void kc_cross_xor_stream(const uint8_t enc_key[32],
                         uint64_t seq,
                         uint8_t msg_type,
                         uint8_t *buf,
                         size_t len);
void kc_cross_frame_mac(const uint8_t mac_key[32],
                        uint64_t seq,
                        uint8_t msg_type,
                        const uint8_t *ciphertext,
                        size_t len,
                        uint8_t out_mac[KC_CROSS_MAC_LEN]);
void kc_cross_token_fingerprint(const char *token_hex, char out_fp[16]);

/* Wire frame header (8 bytes): 'K','C', ver(1), type(1), len_le32 */
size_t kc_cross_encode_header(uint8_t out[KC_CROSS_HEADER_SIZE], uint8_t msg_type, uint32_t payload_len);
bool kc_cross_decode_header(const uint8_t in[KC_CROSS_HEADER_SIZE], uint8_t *out_msg_type, uint32_t *out_payload_len);

/* UDP LAN beacon serialize / parse */
size_t kc_cross_format_beacon(const kc_cross_beacon_t *b, char *out, size_t cap);
bool kc_cross_parse_beacon(const char *pkt, size_t len, kc_cross_beacon_t *out);

/* Edge-crossing geometry & direction helpers */
kc_cross_dir_t kc_cross_dir_opposite(kc_cross_dir_t dir);
const char *kc_cross_dir_label(kc_cross_dir_t dir);
bool kc_cross_check_edge_hit(kc_cross_dir_t dir,
                             int x,
                             int y,
                             int left,
                             int top,
                             int right,
                             int bottom,
                             bool ctrl_held,
                             bool hold_ctrl_req);

/* Keys and mouse buttons that one PC holds down on the other */
typedef struct kc_cross_held {
    uint16_t scan[256];
    uint8_t key[256]; /* bit 0 = down, bit 1 = extended */
    uint8_t buttons;  /* bit 0 = left, then right, middle, X1, X2 */
} kc_cross_held_t;

typedef struct kc_cross_press {
    uint8_t button; /* 1 to 5, or 0 for a key */
    uint16_t vk;
    uint16_t scan;
    bool ext;
} kc_cross_press_t;

bool kc_cross_is_modifier(unsigned vk);
void kc_cross_held_key(kc_cross_held_t *h, uint16_t vk, uint16_t scan, bool ext, bool down);
void kc_cross_held_button(kc_cross_held_t *h, uint8_t button, bool down);
/* Takes one press out of the list: buttons first, modifier keys last. */
bool kc_cross_held_pop(kc_cross_held_t *h, kc_cross_press_t *out);

/* What to do with a key while this PC controls the other one */
typedef enum kc_cross_route {
    KC_CROSS_ROUTE_LOCAL = 0, /* pressed here before crossing, so it is released here */
    KC_CROSS_ROUTE_SEND,
    KC_CROSS_ROUTE_DROP,
    KC_CROSS_ROUTE_RETURN,
    KC_CROSS_ROUTE_CLIPBOARD,
    KC_CROSS_ROUTE_NEXT_HOST,
    KC_CROSS_ROUTE_PREV_HOST
} kc_cross_route_t;

/* What Windows says is down on this PC. It never sees the keys that are sent on. */
typedef struct kc_cross_local_keys {
    bool this_key;
    bool ctrl;
    bool alt;
} kc_cross_local_keys_t;

kc_cross_route_t kc_cross_route_key(kc_cross_held_t *sent, const kc_cross_local_keys_t *local,
                                    uint16_t vk, uint16_t scan, bool ext, bool down);

/* File transfer basename sanitizer (rejects paths, .., reserved chars, control bytes) */
bool kc_cross_sanitize_filename(const char *raw_name, char *out_name, size_t cap);

/* Persistent JSON config serialization/parsing */
bool kc_cross_is_device_id(const char *id);
void kc_cross_config_init(kc_cross_config_t *cfg);
bool kc_cross_config_to_json(const kc_cross_config_t *cfg, char *out, size_t cap, size_t *out_len);
bool kc_cross_config_from_json(const char *json, size_t len, kc_cross_config_t *out);

#endif /* KEYCHRON_CROSS_PROTO_H */

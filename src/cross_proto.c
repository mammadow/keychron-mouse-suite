#include "cross_proto.h"
#include "protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t kc_rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32U - n));
}

typedef struct kc_sha256_ctx {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t buf[64];
    size_t buflen;
} kc_sha256_ctx_t;

static void kc_sha256_transform(kc_sha256_ctx_t *ctx, const uint8_t block[64]) {
    static const uint32_t k[64] = {
        0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
        0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
        0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
        0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
        0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
        0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
        0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
        0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
    };
    uint32_t w[64];
    memset(w, 0, sizeof(w));
    for (size_t i = 0U; i < 16U; ++i) {
        w[i] = ((uint32_t)block[4U * i] << 24) |
               ((uint32_t)block[4U * i + 1U] << 16) |
               ((uint32_t)block[4U * i + 2U] << 8) |
               (uint32_t)block[4U * i + 3U];
    }
    for (size_t i = 16U; i < 64U; ++i) {
        uint32_t s0 = kc_rotr32(w[i - 15U], 7U) ^ kc_rotr32(w[i - 15U], 18U) ^ (w[i - 15U] >> 3U);
        uint32_t s1 = kc_rotr32(w[i - 2U], 17U) ^ kc_rotr32(w[i - 2U], 19U) ^ (w[i - 2U] >> 10U);
        w[i] = w[i - 16U] + s0 + w[i - 7U] + s1;
    }
    uint32_t a = ctx->state[0];
    uint32_t b = ctx->state[1];
    uint32_t c = ctx->state[2];
    uint32_t d = ctx->state[3];
    uint32_t e = ctx->state[4];
    uint32_t f = ctx->state[5];
    uint32_t g = ctx->state[6];
    uint32_t h = ctx->state[7];
    for (size_t i = 0U; i < 64U; ++i) {
        uint32_t S1 = kc_rotr32(e, 6U) ^ kc_rotr32(e, 11U) ^ kc_rotr32(e, 25U);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + k[i] + w[i];
        uint32_t S0 = kc_rotr32(a, 2U) ^ kc_rotr32(a, 13U) ^ kc_rotr32(a, 22U);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
    ctx->state[5] += f;
    ctx->state[6] += g;
    ctx->state[7] += h;
}

static void kc_sha256_init(kc_sha256_ctx_t *ctx) {
    ctx->state[0] = 0x6a09e667U;
    ctx->state[1] = 0xbb67ae85U;
    ctx->state[2] = 0x3c6ef372U;
    ctx->state[3] = 0xa54ff53aU;
    ctx->state[4] = 0x510e527fU;
    ctx->state[5] = 0x9b05688cU;
    ctx->state[6] = 0x1f83d9abU;
    ctx->state[7] = 0x5be0cd19U;
    ctx->bitlen = 0ULL;
    ctx->buflen = 0U;
}

static void kc_sha256_update(kc_sha256_ctx_t *ctx, const uint8_t *data, size_t len) {
    for (size_t i = 0U; i < len; ++i) {
        ctx->buf[ctx->buflen++] = data[i];
        if (ctx->buflen == 64U) {
            kc_sha256_transform(ctx, ctx->buf);
            ctx->bitlen += 512ULL;
            ctx->buflen = 0U;
        }
    }
}

static void kc_sha256_final(kc_sha256_ctx_t *ctx, uint8_t out_digest[32]) {
    size_t i = ctx->buflen;
    if (ctx->buflen < 56U) {
        ctx->buf[i++] = 0x80U;
        while (i < 56U) {
            ctx->buf[i++] = 0U;
        }
    } else {
        ctx->buf[i++] = 0x80U;
        while (i < 64U) {
            ctx->buf[i++] = 0U;
        }
        kc_sha256_transform(ctx, ctx->buf);
        memset(ctx->buf, 0, 56U);
    }
    ctx->bitlen += (uint64_t)ctx->buflen * 8ULL;
    for (size_t k = 0U; k < 8U; ++k) {
        ctx->buf[63U - k] = (uint8_t)((ctx->bitlen >> (8U * k)) & 0xFFU);
    }
    kc_sha256_transform(ctx, ctx->buf);
    for (size_t k = 0U; k < 8U; ++k) {
        out_digest[4U * k] = (uint8_t)((ctx->state[k] >> 24) & 0xFFU);
        out_digest[4U * k + 1U] = (uint8_t)((ctx->state[k] >> 16) & 0xFFU);
        out_digest[4U * k + 2U] = (uint8_t)((ctx->state[k] >> 8) & 0xFFU);
        out_digest[4U * k + 3U] = (uint8_t)(ctx->state[k] & 0xFFU);
    }
}

void kc_secure_zero(void *ptr, size_t len) {
    if (!ptr || len == 0U) {
        return;
    }
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    while (len-- > 0U) {
        *p++ = 0U;
    }
}

void kc_sha256(const uint8_t *data, size_t len, uint8_t out_digest[32]) {
    if (!out_digest) {
        return;
    }
    kc_sha256_ctx_t ctx;
    kc_sha256_init(&ctx);
    if (data && len > 0U) {
        kc_sha256_update(&ctx, data, len);
    }
    kc_sha256_final(&ctx, out_digest);
    kc_secure_zero(&ctx, sizeof(ctx));
}

void kc_hmac_sha256(const uint8_t *key, size_t key_len,
                    const uint8_t *msg, size_t msg_len,
                    uint8_t out_mac[32]) {
    if (!out_mac) {
        return;
    }
    uint8_t k0[64];
    memset(k0, 0, sizeof(k0));
    if (key && key_len > 64U) {
        kc_sha256(key, key_len, k0);
    } else if (key && key_len > 0U) {
        memcpy(k0, key, key_len);
    }
    uint8_t ipad[64];
    uint8_t opad[64];
    for (size_t i = 0U; i < 64U; ++i) {
        ipad[i] = (uint8_t)(k0[i] ^ 0x36U);
        opad[i] = (uint8_t)(k0[i] ^ 0x5CU);
    }
    uint8_t inner[32];
    kc_sha256_ctx_t ctx;
    kc_sha256_init(&ctx);
    kc_sha256_update(&ctx, ipad, 64U);
    if (msg && msg_len > 0U) {
        kc_sha256_update(&ctx, msg, msg_len);
    }
    kc_sha256_final(&ctx, inner);

    kc_sha256_init(&ctx);
    kc_sha256_update(&ctx, opad, 64U);
    kc_sha256_update(&ctx, inner, 32U);
    kc_sha256_final(&ctx, out_mac);

    kc_secure_zero(k0, sizeof(k0));
    kc_secure_zero(ipad, sizeof(ipad));
    kc_secure_zero(opad, sizeof(opad));
    kc_secure_zero(inner, sizeof(inner));
    kc_secure_zero(&ctx, sizeof(ctx));
}

bool kc_ct_memeq(const uint8_t *a, const uint8_t *b, size_t len) {
    if (!a || !b) {
        return false;
    }
    volatile uint8_t diff = 0U;
    for (size_t i = 0U; i < len; ++i) {
        diff = (uint8_t)(diff | (uint8_t)(a[i] ^ b[i]));
    }
    return diff == 0U;
}

void kc_cross_hex_encode(const uint8_t *src, size_t len, char *out_hex, size_t cap) {
    if (!out_hex || cap == 0U) {
        return;
    }
    static const char k_hex[] = "0123456789abcdef";
    size_t pos = 0U;
    for (size_t i = 0U; src && i < len && pos + 2U < cap; ++i) {
        out_hex[pos++] = k_hex[(src[i] >> 4) & 0x0FU];
        out_hex[pos++] = k_hex[src[i] & 0x0FU];
    }
    out_hex[pos] = '\0';
}

bool kc_cross_hex_decode(const char *hex, uint8_t *out_bytes, size_t expected_len) {
    if (!hex || !out_bytes || expected_len > (SIZE_MAX / 2U)) {
        return false;
    }
    if (strlen(hex) != expected_len * 2U) {
        return false;
    }
    for (size_t i = 0U; i < expected_len; ++i) {
        int vals[2];
        for (size_t j = 0U; j < 2U; ++j) {
            char ch = hex[2U * i + j];
            if (ch >= '0' && ch <= '9') vals[j] = ch - '0';
            else if (ch >= 'a' && ch <= 'f') vals[j] = 10 + (ch - 'a');
            else if (ch >= 'A' && ch <= 'F') vals[j] = 10 + (ch - 'A');
            else return false;
        }
        out_bytes[i] = (uint8_t)((vals[0] << 4) | vals[1]);
    }
    return true;
}

static void kc_be32(uint8_t out[4], uint32_t v) {
    out[0] = (uint8_t)((v >> 24) & 0xFFU);
    out[1] = (uint8_t)((v >> 16) & 0xFFU);
    out[2] = (uint8_t)((v >> 8) & 0xFFU);
    out[3] = (uint8_t)(v & 0xFFU);
}

static void kc_be64(uint8_t out[8], uint64_t v) {
    for (int i = 0; i < 8; ++i) {
        out[7 - i] = (uint8_t)((v >> (8 * i)) & 0xFFU);
    }
}

/* PBKDF2-HMAC-SHA256 (single 32-byte block) with domain separation */
void kc_cross_derive_pin_key(const char *pin6, const uint8_t nonce[32], uint8_t out_key[32]) {
    if (!out_key) {
        return;
    }
    const char *p = pin6 ? pin6 : "";
    size_t plen = strlen(p);
    static const char k_dom[] = "KC-CROSS-PIN-V2";
    uint8_t salt_blk[sizeof(k_dom) + 32U + 4U];
    size_t sp = 0U;
    memcpy(salt_blk + sp, k_dom, sizeof(k_dom) - 1U);
    sp += sizeof(k_dom) - 1U;
    if (nonce) {
        memcpy(salt_blk + sp, nonce, 32U);
    } else {
        memset(salt_blk + sp, 0, 32U);
    }
    sp += 32U;
    kc_be32(salt_blk + sp, 1U);
    sp += 4U;

    uint8_t u[32];
    uint8_t acc[32];
    kc_hmac_sha256((const uint8_t *)p, plen, salt_blk, sp, u);
    memcpy(acc, u, 32U);
    for (uint32_t it = 1U; it < KC_CROSS_PIN_PBKDF2_ITERS; ++it) {
        uint8_t next[32];
        kc_hmac_sha256((const uint8_t *)p, plen, u, 32U, next);
        memcpy(u, next, 32U);
        for (size_t j = 0U; j < 32U; ++j) {
            acc[j] = (uint8_t)(acc[j] ^ next[j]);
        }
        kc_secure_zero(next, sizeof(next));
    }
    memcpy(out_key, acc, 32U);
    kc_secure_zero(salt_blk, sizeof(salt_blk));
    kc_secure_zero(u, sizeof(u));
    kc_secure_zero(acc, sizeof(acc));
}

void kc_cross_compute_auth_tag(const uint8_t key[32], const uint8_t challenge[32], uint8_t out_tag[32]) {
    if (!out_tag) {
        return;
    }
    kc_hmac_sha256(key, key ? 32U : 0U, challenge, challenge ? 32U : 0U, out_tag);
}

void kc_cross_compute_mutual_tag(const uint8_t key[32],
                                 const char *label,
                                 const char *init_id,
                                 const char *resp_id,
                                 const uint8_t init_nonce[32],
                                 const uint8_t resp_nonce[32],
                                 uint8_t out_tag[32]) {
    if (!out_tag) {
        return;
    }
    uint8_t msg[256];
    size_t pos = 0U;
    const char *parts[3] = {label ? label : "", init_id ? init_id : "", resp_id ? resp_id : ""};
    for (int k = 0; k < 3; ++k) {
        size_t sl = strlen(parts[k]);
        if (sl > 48U) sl = 48U;
        if (pos + sl + 1U <= sizeof(msg)) {
            memcpy(msg + pos, parts[k], sl);
            pos += sl;
            msg[pos++] = 0U;
        }
    }
    if (pos + 64U <= sizeof(msg)) {
        if (init_nonce) memcpy(msg + pos, init_nonce, 32U);
        else memset(msg + pos, 0, 32U);
        pos += 32U;
        if (resp_nonce) memcpy(msg + pos, resp_nonce, 32U);
        else memset(msg + pos, 0, 32U);
        pos += 32U;
    }
    kc_hmac_sha256(key, key ? 32U : 0U, msg, pos, out_tag);
    kc_secure_zero(msg, sizeof(msg));
}

void kc_cross_derive_session_keys(const uint8_t master_key[32],
                                  const uint8_t init_nonce[32],
                                  const uint8_t resp_nonce[32],
                                  bool is_initiator,
                                  uint8_t tx_enc[32],
                                  uint8_t tx_mac[32],
                                  uint8_t rx_enc[32],
                                  uint8_t rx_mac[32]) {
    uint8_t c2s_enc[32], c2s_mac[32], s2c_enc[32], s2c_mac[32];
    kc_cross_compute_mutual_tag(master_key, "KC-ENC-C2S-V2", "", "", init_nonce, resp_nonce, c2s_enc);
    kc_cross_compute_mutual_tag(master_key, "KC-MAC-C2S-V2", "", "", init_nonce, resp_nonce, c2s_mac);
    kc_cross_compute_mutual_tag(master_key, "KC-ENC-S2C-V2", "", "", init_nonce, resp_nonce, s2c_enc);
    kc_cross_compute_mutual_tag(master_key, "KC-MAC-S2C-V2", "", "", init_nonce, resp_nonce, s2c_mac);
    if (is_initiator) {
        if (tx_enc) memcpy(tx_enc, c2s_enc, 32U);
        if (tx_mac) memcpy(tx_mac, c2s_mac, 32U);
        if (rx_enc) memcpy(rx_enc, s2c_enc, 32U);
        if (rx_mac) memcpy(rx_mac, s2c_mac, 32U);
    } else {
        if (tx_enc) memcpy(tx_enc, s2c_enc, 32U);
        if (tx_mac) memcpy(tx_mac, s2c_mac, 32U);
        if (rx_enc) memcpy(rx_enc, c2s_enc, 32U);
        if (rx_mac) memcpy(rx_mac, c2s_mac, 32U);
    }
    kc_secure_zero(c2s_enc, sizeof(c2s_enc));
    kc_secure_zero(c2s_mac, sizeof(c2s_mac));
    kc_secure_zero(s2c_enc, sizeof(s2c_enc));
    kc_secure_zero(s2c_mac, sizeof(s2c_mac));
}

void kc_cross_xor_stream(const uint8_t enc_key[32],
                         uint64_t seq,
                         uint8_t msg_type,
                         uint8_t *buf,
                         size_t len) {
    if (!enc_key || !buf || len == 0U) {
        return;
    }
    uint8_t inp[32 + 8 + 1 + 4];
    memcpy(inp, enc_key, 32U);
    kc_be64(inp + 32U, seq);
    inp[40] = msg_type;
    uint32_t ctr = 0U;
    size_t off = 0U;
    uint8_t block[32];
    while (off < len) {
        kc_be32(inp + 41U, ctr++);
        kc_sha256(inp, sizeof(inp), block);
        size_t take = (len - off < 32U) ? (len - off) : 32U;
        for (size_t i = 0U; i < take; ++i) {
            buf[off + i] = (uint8_t)(buf[off + i] ^ block[i]);
        }
        off += take;
    }
    kc_secure_zero(inp, sizeof(inp));
    kc_secure_zero(block, sizeof(block));
}

void kc_cross_frame_mac(const uint8_t mac_key[32],
                        uint64_t seq,
                        uint8_t msg_type,
                        const uint8_t *ciphertext,
                        size_t len,
                        uint8_t out_mac[KC_CROSS_MAC_LEN]) {
    if (!out_mac) {
        return;
    }
    /* Compute HMAC-SHA256(mac_key, seq_be64 || msg_type || len_be32 || ciphertext) via streaming context */
    uint8_t k0[64];
    memset(k0, 0, sizeof(k0));
    if (mac_key) {
        memcpy(k0, mac_key, 32U);
    }
    uint8_t ipad[64], opad[64];
    for (size_t i = 0U; i < 64U; ++i) {
        ipad[i] = (uint8_t)(k0[i] ^ 0x36U);
        opad[i] = (uint8_t)(k0[i] ^ 0x5CU);
    }
    uint8_t hdr[8 + 1 + 4];
    kc_be64(hdr, seq);
    hdr[8] = msg_type;
    kc_be32(hdr + 9U, (uint32_t)len);

    uint8_t inner[32], full[32];
    kc_sha256_ctx_t ctx;
    kc_sha256_init(&ctx);
    kc_sha256_update(&ctx, ipad, 64U);
    kc_sha256_update(&ctx, hdr, sizeof(hdr));
    if (ciphertext && len > 0U) {
        kc_sha256_update(&ctx, ciphertext, len);
    }
    kc_sha256_final(&ctx, inner);

    kc_sha256_init(&ctx);
    kc_sha256_update(&ctx, opad, 64U);
    kc_sha256_update(&ctx, inner, 32U);
    kc_sha256_final(&ctx, full);

    memcpy(out_mac, full, KC_CROSS_MAC_LEN);
    kc_secure_zero(k0, sizeof(k0));
    kc_secure_zero(ipad, sizeof(ipad));
    kc_secure_zero(opad, sizeof(opad));
    kc_secure_zero(inner, sizeof(inner));
    kc_secure_zero(full, sizeof(full));
    kc_secure_zero(&ctx, sizeof(ctx));
}

void kc_cross_token_fingerprint(const char *token_hex, char out_fp[16]) {
    if (!out_fp) {
        return;
    }
    out_fp[0] = '\0';
    if (!token_hex || token_hex[0] == '\0') {
        return;
    }
    uint8_t raw[32];
    uint8_t dig[32];
    if (kc_cross_hex_decode(token_hex, raw, 32U)) {
        kc_sha256(raw, 32U, dig);
        kc_cross_hex_encode(dig, 6U, out_fp, 16U);
        kc_secure_zero(raw, sizeof(raw));
        kc_secure_zero(dig, sizeof(dig));
    }
}

static uint32_t kc_cross_max_payload_for_type(uint8_t msg_type) {
    if (msg_type == KC_CROSS_MSG_CLIPBOARD_SYNC) {
        return (uint32_t)(KC_CROSS_MAX_CLIPBOARD + KC_CROSS_MAC_LEN);
    }
    return (uint32_t)(KC_CROSS_MAX_FRAME_PAYLOAD + KC_CROSS_MAC_LEN);
}

size_t kc_cross_encode_header(uint8_t out[KC_CROSS_HEADER_SIZE], uint8_t msg_type, uint32_t payload_len) {
    if (!out || payload_len > kc_cross_max_payload_for_type(msg_type)) {
        return 0U;
    }
    out[0] = (uint8_t)'K';
    out[1] = (uint8_t)'C';
    out[2] = (uint8_t)KC_CROSS_PROTO_VER;
    out[3] = msg_type;
    out[4] = (uint8_t)(payload_len & 0xFFU);
    out[5] = (uint8_t)((payload_len >> 8) & 0xFFU);
    out[6] = (uint8_t)((payload_len >> 16) & 0xFFU);
    out[7] = (uint8_t)((payload_len >> 24) & 0xFFU);
    return KC_CROSS_HEADER_SIZE;
}

bool kc_cross_decode_header(const uint8_t in[KC_CROSS_HEADER_SIZE], uint8_t *out_msg_type, uint32_t *out_payload_len) {
    if (!in || in[0] != (uint8_t)'K' || in[1] != (uint8_t)'C' || in[2] != (uint8_t)KC_CROSS_PROTO_VER) {
        return false;
    }
    uint8_t mtype = in[3];
    uint32_t plen = ((uint32_t)in[4]) |
                    ((uint32_t)in[5] << 8) |
                    ((uint32_t)in[6] << 16) |
                    ((uint32_t)in[7] << 24);
    if (plen > kc_cross_max_payload_for_type(mtype)) {
        return false;
    }
    if (out_msg_type) *out_msg_type = mtype;
    if (out_payload_len) *out_payload_len = plen;
    return true;
}

static void kc_clean_beacon_token(const char *src, char *dst, size_t cap) {
    if (!dst || cap == 0U) {
        return;
    }
    size_t pos = 0U;
    for (size_t i = 0U; src && src[i] != '\0' && pos + 1U < cap; ++i) {
        unsigned char uc = (unsigned char)src[i];
        if (uc < 0x20U || uc == '|' || uc == '=') {
            continue;
        }
        dst[pos++] = (char)uc;
    }
    dst[pos] = '\0';
}

size_t kc_cross_format_beacon(const kc_cross_beacon_t *b, char *out, size_t cap) {
    if (!b || !out || cap < 32U) {
        return 0U;
    }
    char h[64], os[24], id[24];
    kc_clean_beacon_token(b->host, h, sizeof(h));
    kc_clean_beacon_token(b->os[0] ? b->os : "Windows", os, sizeof(os));
    kc_clean_beacon_token(b->peer_id, id, sizeof(id));
    uint16_t port = b->tcp_port ? b->tcp_port : (uint16_t)KC_CROSS_TCP_PORT;
    int n = snprintf(out, cap, "KCS1|host=%s|port=%u|os=%s|id=%s", h, (unsigned)port, os, id);
    if (n <= 0 || (size_t)n >= cap) {
        return 0U;
    }
    return (size_t)n;
}

bool kc_cross_parse_beacon(const char *pkt, size_t len, kc_cross_beacon_t *out) {
    if (!pkt || !out || len < 12U || len >= 512U) {
        return false;
    }
    char buf[512];
    memcpy(buf, pkt, len);
    buf[len] = '\0';
    if (strncmp(buf, "KCS1|", 5U) != 0) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    const char *p = buf + 5;
    while (*p != '\0') {
        const char *sep = strchr(p, '|');
        size_t tlen = sep ? (size_t)(sep - p) : strlen(p);
        if (tlen > 0U) {
            if (tlen > 5U && strncmp(p, "host=", 5U) == 0) {
                char raw_tok[64];
                size_t cp = tlen - 5U;
                if (cp >= sizeof(raw_tok)) cp = sizeof(raw_tok) - 1U;
                memcpy(raw_tok, p + 5, cp);
                raw_tok[cp] = '\0';
                kc_clean_beacon_token(raw_tok, out->host, sizeof(out->host));
            } else if (tlen > 5U && strncmp(p, "port=", 5U) == 0) {
                char pbuf[16];
                size_t cp = tlen - 5U;
                if (cp >= sizeof(pbuf)) cp = sizeof(pbuf) - 1U;
                memcpy(pbuf, p + 5, cp);
                pbuf[cp] = '\0';
                long pv = strtol(pbuf, NULL, 10);
                if (pv >= 1 && pv <= 65535) {
                    out->tcp_port = (uint16_t)pv;
                }
            } else if (tlen > 3U && strncmp(p, "os=", 3U) == 0) {
                char raw_tok[24];
                size_t cp = tlen - 3U;
                if (cp >= sizeof(raw_tok)) cp = sizeof(raw_tok) - 1U;
                memcpy(raw_tok, p + 3, cp);
                raw_tok[cp] = '\0';
                kc_clean_beacon_token(raw_tok, out->os, sizeof(out->os));
            } else if (tlen > 3U && strncmp(p, "id=", 3U) == 0) {
                char raw_tok[24];
                size_t cp = tlen - 3U;
                if (cp >= sizeof(raw_tok)) cp = sizeof(raw_tok) - 1U;
                memcpy(raw_tok, p + 3, cp);
                raw_tok[cp] = '\0';
                kc_clean_beacon_token(raw_tok, out->peer_id, sizeof(out->peer_id));
            }
        }
        if (!sep) {
            break;
        }
        p = sep + 1;
    }
    return out->host[0] != '\0' && out->tcp_port > 0U && out->peer_id[0] != '\0';
}

kc_cross_dir_t kc_cross_dir_opposite(kc_cross_dir_t dir) {
    switch (dir) {
        case KC_CROSS_DIR_LEFT:   return KC_CROSS_DIR_RIGHT;
        case KC_CROSS_DIR_RIGHT:  return KC_CROSS_DIR_LEFT;
        case KC_CROSS_DIR_TOP:    return KC_CROSS_DIR_BOTTOM;
        case KC_CROSS_DIR_BOTTOM: return KC_CROSS_DIR_TOP;
        default:                  return KC_CROSS_DIR_OFF;
    }
}

const char *kc_cross_dir_label(kc_cross_dir_t dir) {
    switch (dir) {
        case KC_CROSS_DIR_LEFT:   return "Left Edge";
        case KC_CROSS_DIR_RIGHT:  return "Right Edge";
        case KC_CROSS_DIR_TOP:    return "Top Edge";
        case KC_CROSS_DIR_BOTTOM: return "Bottom Edge";
        default:                  return "Off";
    }
}

bool kc_cross_check_edge_hit(kc_cross_dir_t dir,
                             int x,
                             int y,
                             int left,
                             int top,
                             int right,
                             int bottom,
                             bool ctrl_held,
                             bool hold_ctrl_req) {
    if (dir == KC_CROSS_DIR_OFF || right <= left || bottom <= top) {
        return false;
    }
    if (hold_ctrl_req && !ctrl_held) {
        return false;
    }
    switch (dir) {
        case KC_CROSS_DIR_LEFT:   return x <= left;
        case KC_CROSS_DIR_RIGHT:  return x >= (right - 1);
        case KC_CROSS_DIR_TOP:    return y <= top;
        case KC_CROSS_DIR_BOTTOM: return y >= (bottom - 1);
        default:                  return false;
    }
}

bool kc_cross_sanitize_filename(const char *raw_name, char *out_name, size_t cap) {
    if (!raw_name || !out_name || cap < 4U) {
        return false;
    }
    if (raw_name[0] == '\0' || strcmp(raw_name, ".") == 0 || strcmp(raw_name, "..") == 0) {
        return false;
    }
    size_t pos = 0U;
    for (size_t i = 0U; raw_name[i] != '\0'; ++i) {
        unsigned char uc = (unsigned char)raw_name[i];
        /* Reject path separators, ADS colons, control chars, DEL, and Windows reserved chars outright */
        if (uc < 0x20U || uc == 0x7FU || uc == '<' || uc == '>' || uc == ':' || uc == '"' ||
            uc == '/' || uc == '\\' || uc == '|' || uc == '?' || uc == '*') {
            return false;
        }
        if (pos + 1U >= cap) {
            return false;
        }
        out_name[pos++] = (char)uc;
    }
    while (pos > 0U && (out_name[pos - 1U] == ' ' || out_name[pos - 1U] == '.')) {
        pos--;
    }
    if (pos == 0U) {
        return false;
    }
    out_name[pos] = '\0';
    if (strcmp(out_name, ".") == 0 || strcmp(out_name, "..") == 0) {
        return false;
    }
    {
        char stem[16];
        size_t slen = 0U;
        while (out_name[slen] != '\0' && out_name[slen] != '.' && slen + 1U < sizeof(stem)) {
            char ch = out_name[slen];
            stem[slen++] = (ch >= 'a' && ch <= 'z') ? (char)(ch - 'a' + 'A') : ch;
        }
        /* Strip trailing spaces before '.' (Windows treats "CON .txt" as device CON) */
        while (slen > 0U && stem[slen - 1U] == ' ') {
            slen--;
        }
        stem[slen] = '\0';
        if (strcmp(stem, "CON") == 0 || strcmp(stem, "PRN") == 0 ||
            strcmp(stem, "AUX") == 0 || strcmp(stem, "NUL") == 0 ||
            strcmp(stem, "CLOCK$") == 0 || strcmp(stem, "CONIN$") == 0 ||
            strcmp(stem, "CONOUT$") == 0 ||
            (slen == 4U && (strncmp(stem, "COM", 3U) == 0 || strncmp(stem, "LPT", 3U) == 0) &&
             stem[3] >= '0' && stem[3] <= '9') ||
            (slen == 5U && (strncmp(stem, "COM", 3U) == 0 || strncmp(stem, "LPT", 3U) == 0) &&
             (unsigned char)stem[3] == 0xC2U &&
             ((unsigned char)stem[4] == 0xB2U || (unsigned char)stem[4] == 0xB3U || (unsigned char)stem[4] == 0xB9U))) {
            return false;
        }
    }
    return true;
}

/* ---- Held keys ---- */

enum {
    KC_VK_PAUSE = 0x13, KC_VK_ESCAPE = 0x1B, KC_VK_SHIFT = 0x10, KC_VK_CONTROL = 0x11, KC_VK_MENU = 0x12,
    KC_VK_LWIN = 0x5B, KC_VK_RWIN = 0x5C, KC_VK_LSHIFT = 0xA0, KC_VK_LCONTROL = 0xA2, KC_VK_RCONTROL = 0xA3,
    KC_VK_LMENU = 0xA4, KC_VK_RMENU = 0xA5
};

bool kc_cross_is_modifier(unsigned vk) {
    return (vk >= KC_VK_SHIFT && vk <= KC_VK_MENU) || vk == KC_VK_LWIN || vk == KC_VK_RWIN ||
           (vk >= KC_VK_LSHIFT && vk <= KC_VK_RMENU);
}

void kc_cross_held_key(kc_cross_held_t *h, uint16_t vk, uint16_t scan, bool ext, bool down) {
    if (!h || vk > 255U) {
        return;
    }
    h->key[vk] = down ? (uint8_t)(ext ? 3U : 1U) : 0U;
    h->scan[vk] = scan;
}

void kc_cross_held_button(kc_cross_held_t *h, uint8_t button, bool down) {
    if (!h || button < 1U || button > 5U) {
        return;
    }
    uint8_t bit = (uint8_t)(1U << (button - 1U));
    h->buttons = down ? (uint8_t)(h->buttons | bit) : (uint8_t)(h->buttons & ~bit);
}

bool kc_cross_held_pop(kc_cross_held_t *h, kc_cross_press_t *out) {
    if (!h || !out) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    for (uint8_t b = 1U; b <= 5U; ++b) {
        if ((h->buttons & (1U << (b - 1U))) != 0U) {
            kc_cross_held_button(h, b, false);
            out->button = b;
            return true;
        }
    }
    for (int modifiers = 0; modifiers < 2; ++modifiers) {
        for (unsigned vk = 0U; vk < 256U; ++vk) {
            if (h->key[vk] != 0U && kc_cross_is_modifier(vk) == (modifiers != 0)) {
                out->vk = (uint16_t)vk;
                out->scan = h->scan[vk];
                out->ext = (h->key[vk] & 2U) != 0U;
                h->key[vk] = 0U;
                return true;
            }
        }
    }
    return false;
}

kc_cross_route_t kc_cross_route_key(kc_cross_held_t *sent, const kc_cross_local_keys_t *local,
                                    uint16_t vk, uint16_t scan, bool ext, bool down) {
    if (!sent || !local || vk > 255U) {
        return KC_CROSS_ROUTE_LOCAL;
    }
    bool was_sent = sent->key[vk] != 0U;
    if (!down) {
        kc_cross_held_key(sent, vk, scan, ext, false);
        return was_sent ? KC_CROSS_ROUTE_SEND : KC_CROSS_ROUTE_LOCAL;
    }
    if (vk == KC_VK_PAUSE) {
        return KC_CROSS_ROUTE_RETURN;
    }
    bool ctrl = local->ctrl || sent->key[KC_VK_CONTROL] || sent->key[KC_VK_LCONTROL] || sent->key[KC_VK_RCONTROL];
    bool alt = local->alt || sent->key[KC_VK_MENU] || sent->key[KC_VK_LMENU] || sent->key[KC_VK_RMENU];
    if (ctrl && alt && !was_sent) {
        /* The same shortcuts as on this PC. Sent on, they would act on the other one. */
        if (vk == KC_VK_ESCAPE || vk == 'S') return KC_CROSS_ROUTE_RETURN;
        if (vk == 'C') return KC_CROSS_ROUTE_CLIPBOARD;
        if (vk == 'R') return KC_CROSS_ROUTE_NEXT_HOST;
        if (vk == 'L') return KC_CROSS_ROUTE_PREV_HOST;
    }
    if (!was_sent && local->this_key) {
        return KC_CROSS_ROUTE_DROP; /* the repeat of a key that is held since before crossing */
    }
    kc_cross_held_key(sent, vk, scan, ext, true);
    return KC_CROSS_ROUTE_SEND;
}

/* ---- Config Serialization & Parsing ---- */

bool kc_cross_is_device_id(const char *id) {
    size_t n = 0U;
    if (!id) {
        return false;
    }
    while ((id[n] >= '0' && id[n] <= '9') || (id[n] >= 'a' && id[n] <= 'f') || (id[n] >= 'A' && id[n] <= 'F')) {
        if (++n > 16U) {
            return false;
        }
    }
    return n == 16U && id[n] == '\0';
}

void kc_cross_config_init(kc_cross_config_t *cfg) {
    if (!cfg) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->kb_mouse_enabled = true;
    cfg->direction = (uint8_t)KC_CROSS_DIR_RIGHT;
    cfg->clipboard_enabled = true;
    cfg->clipboard_auto_sync = true;
    cfg->file_transfer_enabled = true;
}

typedef struct kc_cjb {
    char *buf;
    size_t cap;
    size_t len;
    bool overflow;
} kc_cjb_t;

static void kc_cjb_raw(kc_cjb_t *jb, const char *s) {
    if (jb->overflow || !s) return;
    size_t slen = strlen(s);
    if (jb->len + slen >= jb->cap) {
        jb->overflow = true;
        return;
    }
    memcpy(jb->buf + jb->len, s, slen);
    jb->len += slen;
    jb->buf[jb->len] = '\0';
}

static void kc_cjb_str(kc_cjb_t *jb, const char *s) {
    char esc[640];
    size_t needed = kc_json_escape(s ? s : "", esc, sizeof(esc));
    if (needed >= sizeof(esc)) {
        jb->overflow = true;
        return;
    }
    kc_cjb_raw(jb, "\"");
    kc_cjb_raw(jb, esc);
    kc_cjb_raw(jb, "\"");
}

static void kc_cjb_u(kc_cjb_t *jb, const char *fmt, unsigned v) {
    char tmp[32];
    snprintf(tmp, sizeof(tmp), fmt, v);
    kc_cjb_raw(jb, tmp);
}

bool kc_cross_config_to_json(const kc_cross_config_t *cfg, char *out, size_t cap, size_t *out_len) {
    if (!cfg || !out || cap < 64U) {
        return false;
    }
    kc_cjb_t jb = {out, cap, 0U, false};
    out[0] = '\0';
    kc_cjb_raw(&jb, "{\"format\":\"keychron-cross-config\",\"version\":2");
    kc_cjb_u(&jb, ",\"kb_mouse\":%u", cfg->kb_mouse_enabled ? 1U : 0U);
    kc_cjb_u(&jb, ",\"direction\":%u", (unsigned)cfg->direction);
    kc_cjb_u(&jb, ",\"hold_ctrl\":%u", cfg->hold_ctrl_to_cross ? 1U : 0U);
    kc_cjb_u(&jb, ",\"clipboard\":%u", cfg->clipboard_enabled ? 1U : 0U);
    kc_cjb_u(&jb, ",\"clipboard_auto\":%u", cfg->clipboard_auto_sync ? 1U : 0U);
    kc_cjb_u(&jb, ",\"file_xfer\":%u", cfg->file_transfer_enabled ? 1U : 0U);
    kc_cjb_raw(&jb, ",\"receive_dir\":");
    kc_cjb_str(&jb, cfg->receive_dir);
    kc_cjb_raw(&jb, ",\"auto_connect\":");
    kc_cjb_str(&jb, cfg->auto_connect_host);
    if (kc_cross_is_device_id(cfg->device_id)) {
        kc_cjb_raw(&jb, ",\"device_id\":");
        kc_cjb_str(&jb, cfg->device_id);
    }
    kc_cjb_raw(&jb, ",\"trusted\":[");
    uint8_t n = (cfg->trusted_count <= KC_CROSS_MAX_TRUSTED) ? cfg->trusted_count : KC_CROSS_MAX_TRUSTED;
    for (uint8_t i = 0U; i < n; ++i) {
        if (i > 0U) kc_cjb_raw(&jb, ",");
        kc_cjb_raw(&jb, "{\"peer_id\":");
        kc_cjb_str(&jb, cfg->trusted[i].peer_id);
        kc_cjb_raw(&jb, ",\"name\":");
        kc_cjb_str(&jb, cfg->trusted[i].name);
        kc_cjb_raw(&jb, ",\"addr\":");
        kc_cjb_str(&jb, cfg->trusted[i].addr);
        kc_cjb_raw(&jb, ",\"token\":");
        kc_cjb_str(&jb, cfg->trusted[i].token_hex);
        kc_cjb_raw(&jb, "}");
    }
    kc_cjb_raw(&jb, "]}\n");
    if (jb.overflow) {
        return false;
    }
    if (out_len) *out_len = jb.len;
    return true;
}

typedef struct kc_cjs {
    const char *p;
    const char *end;
} kc_cjs_t;

static void kc_cjs_ws(kc_cjs_t *js) {
    while (js->p < js->end && (*js->p == ' ' || *js->p == '\t' || *js->p == '\r' || *js->p == '\n')) {
        js->p++;
    }
}

static bool kc_cjs_consume(kc_cjs_t *js, char ch) {
    kc_cjs_ws(js);
    if (js->p < js->end && *js->p == ch) {
        js->p++;
        return true;
    }
    return false;
}

static int kc_cjs_hex4(const char *s, uint32_t *out) {
    uint32_t v = 0U;
    for (int i = 0; i < 4; ++i) {
        char c = s[i];
        uint32_t d = 0U;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(10 + (c - 'a'));
        else if (c >= 'A' && c <= 'F') d = (uint32_t)(10 + (c - 'A'));
        else return 0;
        v = (v << 4) | d;
    }
    *out = v;
    return 1;
}

static void kc_cjs_append_utf8(char *out, size_t cap, size_t *pos, uint32_t cp) {
    if (!out || cap == 0U) {
        return;
    }
    if (cp <= 0x7FU) {
        if (*pos + 1U < cap) out[(*pos)++] = (char)cp;
    } else if (cp <= 0x7FFU) {
        if (*pos + 2U < cap) {
            out[(*pos)++] = (char)(0xC0U | (cp >> 6));
            out[(*pos)++] = (char)(0x80U | (cp & 0x3FU));
        }
    } else if (cp <= 0xFFFFU) {
        if (*pos + 3U < cap) {
            out[(*pos)++] = (char)(0xE0U | (cp >> 12));
            out[(*pos)++] = (char)(0x80U | ((cp >> 6) & 0x3FU));
            out[(*pos)++] = (char)(0x80U | (cp & 0x3FU));
        }
    } else if (cp <= 0x10FFFFU) {
        if (*pos + 4U < cap) {
            out[(*pos)++] = (char)(0xF0U | (cp >> 18));
            out[(*pos)++] = (char)(0x80U | ((cp >> 12) & 0x3FU));
            out[(*pos)++] = (char)(0x80U | ((cp >> 6) & 0x3FU));
            out[(*pos)++] = (char)(0x80U | (cp & 0x3FU));
        }
    }
}

static bool kc_cjs_str(kc_cjs_t *js, char *out, size_t cap) {
    if (!kc_cjs_consume(js, '"')) return false;
    size_t pos = 0U;
    while (js->p < js->end) {
        char ch = *js->p++;
        if (ch == '"') {
            if (out && cap > 0U) out[pos] = '\0';
            return true;
        }
        if (ch == '\\') {
            if (js->p >= js->end) return false;
            char esc = *js->p++;
            switch (esc) {
                case '"':  ch = '"'; break;
                case '\\': ch = '\\'; break;
                case '/':  ch = '/'; break;
                case 'b':  ch = '\b'; break;
                case 'f':  ch = '\f'; break;
                case 'n':  ch = '\n'; break;
                case 'r':  ch = '\r'; break;
                case 't':  ch = '\t'; break;
                case 'u': {
                    if ((size_t)(js->end - js->p) < 4U) return false;
                    uint32_t cp = 0U;
                    if (!kc_cjs_hex4(js->p, &cp)) return false;
                    js->p += 4;
                    if (cp >= 0xD800U && cp <= 0xDBFFU &&
                        (size_t)(js->end - js->p) >= 6U && js->p[0] == '\\' && js->p[1] == 'u') {
                        uint32_t lo = 0U;
                        if (kc_cjs_hex4(js->p + 2, &lo) && lo >= 0xDC00U && lo <= 0xDFFFU) {
                            js->p += 6;
                            cp = 0x10000U + (((cp - 0xD800U) << 10) | (lo - 0xDC00U));
                        }
                    }
                    kc_cjs_append_utf8(out, cap, &pos, cp);
                    continue;
                }
                default: ch = esc; break;
            }
        }
        if (out && pos + 1U < cap) {
            out[pos++] = ch;
        }
    }
    return false;
}

static bool kc_cjs_u32(kc_cjs_t *js, uint32_t *out) {
    kc_cjs_ws(js);
    if (js->p >= js->end || *js->p < '0' || *js->p > '9') return false;
    uint32_t v = 0U;
    while (js->p < js->end && *js->p >= '0' && *js->p <= '9') {
        uint32_t d = (uint32_t)(*js->p - '0');
        if (v > (UINT32_MAX - d) / 10U) return false;
        v = v * 10U + d;
        js->p++;
    }
    if (out) *out = v;
    return true;
}

static bool kc_cjs_skip(kc_cjs_t *js, int depth) {
    if (depth > 8) return false;
    kc_cjs_ws(js);
    if (js->p >= js->end) return false;
    char ch = *js->p;
    if (ch == '"') return kc_cjs_str(js, NULL, 0U);
    if (ch == '{') {
        js->p++;
        if (kc_cjs_consume(js, '}')) return true;
        for (;;) {
            if (!kc_cjs_str(js, NULL, 0U) || !kc_cjs_consume(js, ':') || !kc_cjs_skip(js, depth + 1)) return false;
            if (kc_cjs_consume(js, '}')) return true;
            if (!kc_cjs_consume(js, ',')) return false;
        }
    }
    if (ch == '[') {
        js->p++;
        if (kc_cjs_consume(js, ']')) return true;
        for (;;) {
            if (!kc_cjs_skip(js, depth + 1)) return false;
            if (kc_cjs_consume(js, ']')) return true;
            if (!kc_cjs_consume(js, ',')) return false;
        }
    }
    while (js->p < js->end && *js->p != ',' && *js->p != '}' && *js->p != ']' &&
           *js->p != ' ' && *js->p != '\t' && *js->p != '\r' && *js->p != '\n') {
        js->p++;
    }
    return true;
}

bool kc_cross_config_from_json(const char *json, size_t len, kc_cross_config_t *out) {
    if (!json || !out || len < 2U) {
        return false;
    }
    kc_cross_config_init(out);
    kc_cjs_t js = {json, json + len};
    if (!kc_cjs_consume(&js, '{') || kc_cjs_consume(&js, '}')) {
        return false;
    }
    bool has_format = false;
    for (;;) {
        char key[32];
        if (!kc_cjs_str(&js, key, sizeof(key)) || !kc_cjs_consume(&js, ':')) {
            return false;
        }
        if (strcmp(key, "format") == 0) {
            char fmt[48];
            if (!kc_cjs_str(&js, fmt, sizeof(fmt)) || strcmp(fmt, "keychron-cross-config") != 0) return false;
            has_format = true;
        } else if (strcmp(key, "receive_dir") == 0) {
            if (!kc_cjs_str(&js, out->receive_dir, sizeof(out->receive_dir))) return false;
        } else if (strcmp(key, "auto_connect") == 0) {
            if (!kc_cjs_str(&js, out->auto_connect_host, sizeof(out->auto_connect_host))) return false;
        } else if (strcmp(key, "device_id") == 0) {
            if (!kc_cjs_str(&js, out->device_id, sizeof(out->device_id))) return false;
            if (!kc_cross_is_device_id(out->device_id)) out->device_id[0] = '\0';
        } else if (strcmp(key, "trusted") == 0) {
            if (!kc_cjs_consume(&js, '[')) return false;
            if (!kc_cjs_consume(&js, ']')) {
                for (;;) {
                    if (!kc_cjs_consume(&js, '{')) return false;
                    kc_cross_trusted_peer_t tp;
                    memset(&tp, 0, sizeof(tp));
                    if (!kc_cjs_consume(&js, '}')) {
                        for (;;) {
                            char pk[24];
                            if (!kc_cjs_str(&js, pk, sizeof(pk)) || !kc_cjs_consume(&js, ':')) return false;
                            if (strcmp(pk, "peer_id") == 0) {
                                if (!kc_cjs_str(&js, tp.peer_id, sizeof(tp.peer_id))) return false;
                            } else if (strcmp(pk, "name") == 0) {
                                if (!kc_cjs_str(&js, tp.name, sizeof(tp.name))) return false;
                            } else if (strcmp(pk, "addr") == 0) {
                                if (!kc_cjs_str(&js, tp.addr, sizeof(tp.addr))) return false;
                            } else if (strcmp(pk, "token") == 0) {
                                if (!kc_cjs_str(&js, tp.token_hex, sizeof(tp.token_hex))) return false;
                            } else {
                                if (!kc_cjs_skip(&js, 1)) return false;
                            }
                            if (kc_cjs_consume(&js, '}')) break;
                            if (!kc_cjs_consume(&js, ',')) return false;
                        }
                    }
                    if (tp.addr[0] != '\0' && strlen(tp.token_hex) == 64U &&
                        out->trusted_count < KC_CROSS_MAX_TRUSTED) {
                        out->trusted[out->trusted_count++] = tp;
                    }
                    if (kc_cjs_consume(&js, ']')) break;
                    if (!kc_cjs_consume(&js, ',')) return false;
                }
            }
        } else {
            uint32_t v = 0U;
            if (!kc_cjs_u32(&js, &v)) {
                if (!kc_cjs_skip(&js, 1)) return false;
            } else if (strcmp(key, "kb_mouse") == 0) {
                out->kb_mouse_enabled = (v != 0U);
            } else if (strcmp(key, "direction") == 0) {
                out->direction = (v <= (uint32_t)KC_CROSS_DIR_BOTTOM) ? (uint8_t)v : 0U;
            } else if (strcmp(key, "hold_ctrl") == 0) {
                out->hold_ctrl_to_cross = (v != 0U);
            } else if (strcmp(key, "clipboard") == 0) {
                out->clipboard_enabled = (v != 0U);
            } else if (strcmp(key, "clipboard_auto") == 0) {
                out->clipboard_auto_sync = (v != 0U);
            } else if (strcmp(key, "file_xfer") == 0) {
                out->file_transfer_enabled = (v != 0U);
            }
        }
        if (kc_cjs_consume(&js, '}')) {
            kc_cjs_ws(&js);
            return has_format && (js.p == js.end);
        }
        if (!kc_cjs_consume(&js, ',')) {
            return false;
        }
    }
}

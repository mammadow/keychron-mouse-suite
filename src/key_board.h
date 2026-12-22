#pragma once
/* A picture of a keyboard: where each key sits and how to walk between them. */
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

enum { KC_BOARD_WIDE = 90, KC_BOARD_TALL = 29 }; /* in quarters of a normal key */

typedef struct {
    uint8_t hid, x, y, w, h;
    const wchar_t *cap; /* NULL when the key types a character */
} kc_board_key;

const kc_board_key *kc_board_keys(size_t *count);
/** Place of a key in the table, or -1. */
int kc_board_find(uint8_t hid);
/** The key an arrow leads to: dx and dy are -1, 0 or 1. Stays on from at the edge. */
int kc_board_next(int from, int dx, int dy);

#include "key_board.h"

#include <stdbool.h>

/* A full keyboard with F13 to F24 on top. The left Shift is short, so the extra key of European keyboards has its place. */
static const kc_board_key board[] = {
    /* F13 to F24 */
    {104, 8, 0, 4, 4, L"F13"}, {105, 12, 0, 4, 4, L"F14"}, {106, 16, 0, 4, 4, L"F15"}, {107, 20, 0, 4, 4, L"F16"},
    {108, 26, 0, 4, 4, L"F17"}, {109, 30, 0, 4, 4, L"F18"}, {110, 34, 0, 4, 4, L"F19"}, {111, 38, 0, 4, 4, L"F20"},
    {112, 44, 0, 4, 4, L"F21"}, {113, 48, 0, 4, 4, L"F22"}, {114, 52, 0, 4, 4, L"F23"}, {115, 56, 0, 4, 4, L"F24"},
    /* Esc, F1 to F12 */
    {41, 0, 4, 4, 4, L"Esc"}, {58, 8, 4, 4, 4, L"F1"}, {59, 12, 4, 4, 4, L"F2"}, {60, 16, 4, 4, 4, L"F3"},
    {61, 20, 4, 4, 4, L"F4"}, {62, 26, 4, 4, 4, L"F5"}, {63, 30, 4, 4, 4, L"F6"}, {64, 34, 4, 4, 4, L"F7"},
    {65, 38, 4, 4, 4, L"F8"}, {66, 44, 4, 4, 4, L"F9"}, {67, 48, 4, 4, 4, L"F10"}, {68, 52, 4, 4, 4, L"F11"},
    {69, 56, 4, 4, 4, L"F12"}, {70, 61, 4, 4, 4, L"PrtSc"}, {71, 65, 4, 4, 4, L"ScrLk"}, {72, 69, 4, 4, 4, L"Pause"},
    /* numbers */
    {53, 0, 9, 4, 4, NULL}, {30, 4, 9, 4, 4, NULL}, {31, 8, 9, 4, 4, NULL}, {32, 12, 9, 4, 4, NULL},
    {33, 16, 9, 4, 4, NULL}, {34, 20, 9, 4, 4, NULL}, {35, 24, 9, 4, 4, NULL}, {36, 28, 9, 4, 4, NULL},
    {37, 32, 9, 4, 4, NULL}, {38, 36, 9, 4, 4, NULL}, {39, 40, 9, 4, 4, NULL}, {45, 44, 9, 4, 4, NULL},
    {46, 48, 9, 4, 4, NULL}, {42, 52, 9, 8, 4, L"Backspace"}, {73, 61, 9, 4, 4, L"Ins"}, {74, 65, 9, 4, 4, L"Home"},
    {75, 69, 9, 4, 4, L"PgUp"}, {83, 74, 9, 4, 4, L"Num"}, {84, 78, 9, 4, 4, L"/"}, {85, 82, 9, 4, 4, L"*"},
    {86, 86, 9, 4, 4, L"-"},
    /* Q row */
    {43, 0, 13, 6, 4, L"Tab"}, {20, 6, 13, 4, 4, NULL}, {26, 10, 13, 4, 4, NULL}, {8, 14, 13, 4, 4, NULL},
    {21, 18, 13, 4, 4, NULL}, {23, 22, 13, 4, 4, NULL}, {28, 26, 13, 4, 4, NULL}, {24, 30, 13, 4, 4, NULL},
    {12, 34, 13, 4, 4, NULL}, {18, 38, 13, 4, 4, NULL}, {19, 42, 13, 4, 4, NULL}, {47, 46, 13, 4, 4, NULL},
    {48, 50, 13, 4, 4, NULL}, {49, 54, 13, 6, 4, NULL}, {76, 61, 13, 4, 4, L"Del"}, {77, 65, 13, 4, 4, L"End"},
    {78, 69, 13, 4, 4, L"PgDn"}, {95, 74, 13, 4, 4, L"7"}, {96, 78, 13, 4, 4, L"8"}, {97, 82, 13, 4, 4, L"9"},
    {87, 86, 13, 4, 8, L"+"},
    /* A row */
    {57, 0, 17, 7, 4, L"Caps Lock"}, {4, 7, 17, 4, 4, NULL}, {22, 11, 17, 4, 4, NULL}, {7, 15, 17, 4, 4, NULL},
    {9, 19, 17, 4, 4, NULL}, {10, 23, 17, 4, 4, NULL}, {11, 27, 17, 4, 4, NULL}, {13, 31, 17, 4, 4, NULL},
    {14, 35, 17, 4, 4, NULL}, {15, 39, 17, 4, 4, NULL}, {51, 43, 17, 4, 4, NULL}, {52, 47, 17, 4, 4, NULL},
    {40, 51, 17, 9, 4, L"Enter"}, {92, 74, 17, 4, 4, L"4"}, {93, 78, 17, 4, 4, L"5"}, {94, 82, 17, 4, 4, L"6"},
    /* Z row */
    {225, 0, 21, 5, 4, L"Shift"}, {100, 5, 21, 4, 4, NULL}, {29, 9, 21, 4, 4, NULL}, {27, 13, 21, 4, 4, NULL},
    {6, 17, 21, 4, 4, NULL}, {25, 21, 21, 4, 4, NULL}, {5, 25, 21, 4, 4, NULL}, {17, 29, 21, 4, 4, NULL},
    {16, 33, 21, 4, 4, NULL}, {54, 37, 21, 4, 4, NULL}, {55, 41, 21, 4, 4, NULL}, {56, 45, 21, 4, 4, NULL},
    {229, 49, 21, 11, 4, L"Shift"}, {82, 65, 21, 4, 4, L"\x2191"}, {89, 74, 21, 4, 4, L"1"}, {90, 78, 21, 4, 4, L"2"},
    {91, 82, 21, 4, 4, L"3"}, {88, 86, 21, 4, 8, L"Enter"},
    /* space bar */
    {224, 0, 25, 5, 4, L"Ctrl"}, {227, 5, 25, 5, 4, L"Win"}, {226, 10, 25, 5, 4, L"Alt"},
    {44, 15, 25, 25, 4, L"Space"}, {230, 40, 25, 5, 4, L"Alt"}, {231, 45, 25, 5, 4, L"Win"},
    {101, 50, 25, 5, 4, L"Menu"}, {228, 55, 25, 5, 4, L"Ctrl"}, {80, 61, 25, 4, 4, L"\x2190"},
    {81, 65, 25, 4, 4, L"\x2193"}, {79, 69, 25, 4, 4, L"\x2192"}, {98, 74, 25, 8, 4, L"0"}, {99, 82, 25, 4, 4, L"."},
};
enum { KEYS = (int)(sizeof(board) / sizeof(board[0])) };

const kc_board_key *kc_board_keys(size_t *count) {
    if (count) *count = KEYS;
    return board;
}

int kc_board_find(uint8_t hid) {
    for (int i = 0; i < KEYS; ++i)
        if (board[i].hid == hid) return i;
    return -1;
}

/* Space between two spans, 0 when they overlap. */
static int apart(int a, int a_size, int b, int b_size) {
    if (b >= a + a_size) return b - (a + a_size) + 1;
    if (a >= b + b_size) return a - (b + b_size) + 1;
    return 0;
}

int kc_board_next(int from, int dx, int dy) {
    if (from < 0 || from >= KEYS) return -1;
    const kc_board_key *f = &board[from];
    int best = from, least = 1 << 20;
    for (int i = 0; i < KEYS; ++i) {
        const kc_board_key *k = &board[i];
        bool ahead = dx > 0 ? k->x >= f->x + f->w : dx < 0 ? k->x + k->w <= f->x : dy > 0 ? k->y >= f->y + f->h : k->y + k->h <= f->y;
        if (!ahead) continue;
        int along = dx ? apart(f->x, f->w, k->x, k->w) : apart(f->y, f->h, k->y, k->h);
        int aside = dx ? apart(f->y, f->h, k->y, k->h) : apart(f->x, f->w, k->x, k->w);
        if (dx && aside) continue; /* left and right stay in the row */
        int off = dx ? 2 * (k->y - f->y) + k->h - f->h : 2 * (k->x - f->x) + k->w - f->w;
        int cost = 64 * (along + 3 * aside) + (off < 0 ? -off : off); /* the middle decides between equals */
        if (cost >= least) continue;
        least = cost;
        best = i;
    }
    return best;
}

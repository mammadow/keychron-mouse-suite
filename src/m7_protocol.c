#include "m7_protocol.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const kc_m7_button_desc_t k_m7_buttons[KC_M7_BUTTON_COUNT] = {
    {0U,  "left",       "Left Click",   "Left Click",      523U, 121U, 0},
    {2U,  "right",      "Right Click",  "Right Click",     639U, 132U, 1},
    {1U,  "middle",     "Middle Click", "Middle Click",    642U, 258U, 1},
    {4U,  "forward",    "Forward",      "Forward",         450U, 415U, 0},
    {3U,  "backward",   "Backward",     "Backward",        470U, 545U, 0},
    {7U,  "pageDown",   "Thumb Button", "Page Down",       381U, 289U, 0},
    {14U, "upScroll",   "Scroll Up",    "Scroll Up",       604U, 206U, 2},
    {13U, "downScroll", "Scroll Down",  "Scroll Down",     642U, 331U, 3}
};

static const uint32_t k_polling_hz_table[7] = {
    125U, 500U, 1000U, 2000U, 4000U, 8000U, 250U
};

static const kc_m7_named_u32_t k_basic_mouse_actions[] = {
    {KC_M7_MOUSE_LEFT,         "left",        "Left Click"},
    {KC_M7_MOUSE_RIGHT,        "right",       "Right Click"},
    {KC_M7_MOUSE_MIDDLE,       "middle",      "Middle Click"},
    {KC_M7_MOUSE_FORWARD,      "forward",     "Forward"},
    {KC_M7_MOUSE_BACKWARD,     "backward",    "Backward"},
    {KC_M7_MOUSE_LEFT_DOUBLE,  "leftDouble",  "Double Left Click"},
    {KC_M7_MOUSE_SCROLL_UP,    "upScroll",    "Scroll Up"},
    {KC_M7_MOUSE_SCROLL_DOWN,  "downScroll",  "Scroll Down"},
    {KC_M7_MOUSE_SCROLL_LEFT,  "leftScroll",  "Scroll Left"},
    {KC_M7_MOUSE_SCROLL_RIGHT, "rightScroll", "Scroll Right"}
};

static const kc_m7_named_u32_t k_media_actions[] = {
    {233U, "volumeUp",   "Volume Up"},
    {234U, "volumeDown", "Volume Down"},
    {226U, "mute",       "Mute"},
    {205U, "pause",      "Play / Pause"},
    {182U, "previous",   "Previous Track"},
    {181U, "next",       "Next Track"},
    {183U, "stop",       "Stop"},
    {387U, "player",     "Media Player"}
};

static const kc_m7_named_u32_t k_shortcut_actions[] = {
    {814848U, "brightnessUp",   "Brightness +"},
    {815104U, "brightnessDown", "Brightness -"},
    {459014U, "copy",           "Win: Copy (Ctrl+C)"},
    {459035U, "cut",            "Win: Cut (Ctrl+X)"},
    {459033U, "paste",          "Win: Paste (Ctrl+V)"},
    {461334U, "screenshot",     "Win: Screenshot (Win+Shift+S)"},
    {460807U, "home",           "Win: Desktop (Win+D)"},
    {459054U, "webMagnify",     "Win: Zoom In (Ctrl+=)"},
    {459053U, "webLessen",      "Win: Zoom Out (Ctrl+-)"},
    {823809U, "calculate",      "Win: Calculator"},
    {824321U, "myComputer",     "Win: File Explorer"},
    {795394U, "homePage",       "Win: Browser Home"},
    {821761U, "email",          "Win: Mail"},
    {458814U, "refresh",        "Win: Refresh (F5)"},
    {459819U, "switchApp",      "Win: Switch App (Alt+Tab)"},
    {460806U, "copyMac",        "Mac: Copy (Cmd+C)"},
    {460827U, "cutMac",         "Mac: Cut (Cmd+X)"},
    {460825U, "pasteMac",       "Mac: Paste (Cmd+V)"},
    {461345U, "screenshotMac",  "Mac: Screenshot"},
    {827394U, "launchPad",      "Mac: Launchpad"},
    {827138U, "task",           "Mac: Mission Control"},
    {460846U, "webMagnifyMac",  "Mac: Zoom In (Cmd+=)"},
    {460845U, "webLessenMac",   "Mac: Zoom Out (Cmd+-)"}
};

static const kc_m7_named_u32_t k_game_mouse_keys[] = {
    {1U,  "left",     "Left Click"},
    {2U,  "right",    "Right Click"},
    {4U,  "middle",   "Middle Click"},
    {8U,  "forward",  "Forward"},
    {16U, "backward", "Backward"}
};

static const kc_m7_hid_key_desc_t k_hid_keys[] = {
    {4U,   "KC_A",    "A"},
    {5U,   "KC_B",    "B"},
    {6U,   "KC_C",    "C"},
    {7U,   "KC_D",    "D"},
    {8U,   "KC_E",    "E"},
    {9U,   "KC_F",    "F"},
    {10U,  "KC_G",    "G"},
    {11U,  "KC_H",    "H"},
    {12U,  "KC_I",    "I"},
    {13U,  "KC_J",    "J"},
    {14U,  "KC_K",    "K"},
    {15U,  "KC_L",    "L"},
    {16U,  "KC_M",    "M"},
    {17U,  "KC_N",    "N"},
    {18U,  "KC_O",    "O"},
    {19U,  "KC_P",    "P"},
    {20U,  "KC_Q",    "Q"},
    {21U,  "KC_R",    "R"},
    {22U,  "KC_S",    "S"},
    {23U,  "KC_T",    "T"},
    {24U,  "KC_U",    "U"},
    {25U,  "KC_V",    "V"},
    {26U,  "KC_W",    "W"},
    {27U,  "KC_X",    "X"},
    {28U,  "KC_Y",    "Y"},
    {29U,  "KC_Z",    "Z"},
    {30U,  "KC_1",    "1"},
    {31U,  "KC_2",    "2"},
    {32U,  "KC_3",    "3"},
    {33U,  "KC_4",    "4"},
    {34U,  "KC_5",    "5"},
    {35U,  "KC_6",    "6"},
    {36U,  "KC_7",    "7"},
    {37U,  "KC_8",    "8"},
    {38U,  "KC_9",    "9"},
    {39U,  "KC_0",    "0"},
    {40U,  "KC_ENT",  "Enter"},
    {41U,  "KC_ESC",  "Esc"},
    {42U,  "KC_BSPC", "Backspace"},
    {43U,  "KC_TAB",  "Tab"},
    {44U,  "KC_SPC",  "Space"},
    {45U,  "KC_MINS", "- / _"},
    {46U,  "KC_EQL",  "= / +"},
    {47U,  "KC_LBRC", "[ / {"},
    {48U,  "KC_RBRC", "] / }"},
    {49U,  "KC_BSLS", "\\ / |"},
    {51U,  "KC_SCLN", "; / :"},
    {52U,  "KC_QUOT", "' / \""},
    {53U,  "KC_GRV",  "` / ~"},
    {54U,  "KC_COMM", ", / <"},
    {55U,  "KC_DOT",  ". / >"},
    {56U,  "KC_SLSH", "/ / ?"},
    {57U,  "KC_CAPS", "Caps Lock"},
    {58U,  "KC_F1",   "F1"},
    {59U,  "KC_F2",   "F2"},
    {60U,  "KC_F3",   "F3"},
    {61U,  "KC_F4",   "F4"},
    {62U,  "KC_F5",   "F5"},
    {63U,  "KC_F6",   "F6"},
    {64U,  "KC_F7",   "F7"},
    {65U,  "KC_F8",   "F8"},
    {66U,  "KC_F9",   "F9"},
    {67U,  "KC_F10",  "F10"},
    {68U,  "KC_F11",  "F11"},
    {69U,  "KC_F12",  "F12"},
    {70U,  "KC_PSCR", "Print Screen"},
    {71U,  "KC_SLCK", "Scroll Lock"},
    {72U,  "KC_PAUS", "Pause"},
    {73U,  "KC_INS",  "Insert"},
    {74U,  "KC_HOME", "Home"},
    {75U,  "KC_PGUP", "Page Up"},
    {76U,  "KC_DEL",  "Delete"},
    {77U,  "KC_END",  "End"},
    {78U,  "KC_PGDN", "Page Down"},
    {79U,  "KC_RGHT", "Right Arrow"},
    {80U,  "KC_LEFT", "Left Arrow"},
    {81U,  "KC_DOWN", "Down Arrow"},
    {82U,  "KC_UP",   "Up Arrow"},
    {83U,  "KC_NLCK", "Num Lock"},
    {84U,  "KC_PSLS", "Numpad /"},
    {85U,  "KC_PAST", "Numpad *"},
    {86U,  "KC_PMNS", "Numpad -"},
    {87U,  "KC_PPLS", "Numpad +"},
    {88U,  "KC_PENT", "Numpad Enter"},
    {89U,  "KC_P1",   "Numpad 1"},
    {90U,  "KC_P2",   "Numpad 2"},
    {91U,  "KC_P3",   "Numpad 3"},
    {92U,  "KC_P4",   "Numpad 4"},
    {93U,  "KC_P5",   "Numpad 5"},
    {94U,  "KC_P6",   "Numpad 6"},
    {95U,  "KC_P7",   "Numpad 7"},
    {96U,  "KC_P8",   "Numpad 8"},
    {97U,  "KC_P9",   "Numpad 9"},
    {98U,  "KC_P0",   "Numpad 0"},
    {99U,  "KC_PDOT", "Numpad ."},
    {100U, "KC_NUBS", "Key by Left Shift"},
    {101U, "KC_APP",  "Menu / App"},
    {104U, "KC_F13",  "F13"},
    {105U, "KC_F14",  "F14"},
    {106U, "KC_F15",  "F15"},
    {107U, "KC_F16",  "F16"},
    {108U, "KC_F17",  "F17"},
    {109U, "KC_F18",  "F18"},
    {110U, "KC_F19",  "F19"},
    {111U, "KC_F20",  "F20"},
    {112U, "KC_F21",  "F21"},
    {113U, "KC_F22",  "F22"},
    {114U, "KC_F23",  "F23"},
    {115U, "KC_F24",  "F24"},
    {224U, "KC_LCTL", "Left Ctrl"},
    {225U, "KC_LSFT", "Left Shift"},
    {226U, "KC_LALT", "Left Alt"},
    {227U, "KC_LGUI", "Left Win"},
    {228U, "KC_RCTL", "Right Ctrl"},
    {229U, "KC_RSFT", "Right Shift"},
    {230U, "KC_RALT", "Right Alt"},
    {231U, "KC_RGUI", "Right Win"}
};

static uint16_t kc_read_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t kc_read_be24(const uint8_t *p) {
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | (uint32_t)p[2];
}

static size_t kc_init_report64(uint8_t *buf, size_t cap, uint8_t report_id, uint8_t cmd) {
    if (!buf || cap < KEYCHRON_REPORT_SIZE) {
        return 0U;
    }
    memset(buf, 0, KEYCHRON_REPORT_SIZE);
    buf[0] = report_id;
    buf[1] = cmd;
    return KEYCHRON_REPORT_SIZE;
}

const kc_m7_button_desc_t *kc_m7_buttons(size_t *out_count) {
    if (out_count) {
        *out_count = KC_M7_BUTTON_COUNT;
    }
    return k_m7_buttons;
}

int kc_m7_button_slot_for_index(uint8_t hw_index) {
    for (size_t i = 0; i < KC_M7_BUTTON_COUNT; ++i) {
        if (k_m7_buttons[i].hw_index == hw_index) {
            return (int)i;
        }
    }
    return -1;
}

const kc_m7_button_desc_t *kc_m7_find_button(uint8_t hw_index) {
    int slot = kc_m7_button_slot_for_index(hw_index);
    return (slot >= 0) ? &k_m7_buttons[slot] : NULL;
}

void kc_m7_dpi_stage_led(uint8_t stage_idx, kc_m7_led_info_t *out) {
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->count = 1U;
    switch (stage_idx) {
        case 0U:
            out->rgb[0] = 0xFFFFFFU;
            out->name = "White";
            out->short_name = "White";
            break;
        case 1U:
            out->rgb[0] = 0x11C468U;
            out->name = "Green";
            out->short_name = "Green";
            break;
        case 2U:
            out->rgb[0] = 0x0D99FFU;
            out->name = "Blue";
            out->short_name = "Blue";
            break;
        case 3U:
            out->rgb[0] = 0xFFD12EU;
            out->name = "Yellow";
            out->short_name = "Yellow";
            break;
        case 4U:
            out->rgb[0] = 0xF54242U;
            out->name = "Red";
            out->short_name = "Red";
            break;
        default:
            out->rgb[0] = 0xFFA500U;
            out->name = "Orange";
            out->short_name = "Orange";
            break;
    }
}

void kc_m7_polling_led_for_hz(uint32_t hz, kc_m7_led_info_t *out) {
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    switch (hz) {
        case 125U:
            out->count = 1U;
            out->rgb[0] = 0xFFFFFFU;
            out->name = "White";
            out->short_name = "White";
            break;
        case 250U:
            out->count = 1U;
            out->rgb[0] = 0x72B4E4U;
            out->name = "Cyan";
            out->short_name = "Cyan";
            break;
        case 500U:
            out->count = 1U;
            out->rgb[0] = 0x0060FFU;
            out->name = "Blue";
            out->short_name = "Blue";
            break;
        case 1000U:
            out->count = 1U;
            out->rgb[0] = 0xFF0000U;
            out->name = "Red";
            out->short_name = "Red";
            break;
        case 2000U:
            out->count = 2U;
            out->rgb[0] = 0xFFFFFFU;
            out->rgb[1] = 0x0060FFU;
            out->name = "White + Blue";
            out->short_name = "W+B";
            break;
        case 4000U:
            out->count = 2U;
            out->rgb[0] = 0xFFFFFFU;
            out->rgb[1] = 0xFF0000U;
            out->name = "White + Red";
            out->short_name = "W+R";
            break;
        case 8000U:
            out->count = 3U;
            out->rgb[0] = 0xFFFFFFU;
            out->rgb[1] = 0x0060FFU;
            out->rgb[2] = 0xFF0000U;
            out->name = "White + Blue + Red";
            out->short_name = "W+B+R";
            break;
        default:
            out->count = 1U;
            out->rgb[0] = 0xFFFFFFU;
            out->name = "White";
            out->short_name = "White";
            break;
    }
}

uint32_t kc_m7_polling_hz_for_code(uint8_t code) {
    return (code < 7U) ? k_polling_hz_table[code] : 1000U;
}

bool kc_m7_polling_code_for_hz(uint32_t hz, uint8_t *out_code) {
    for (uint8_t i = 0U; i < 7U; ++i) {
        if (k_polling_hz_table[i] == hz) {
            if (out_code) {
                *out_code = i;
            }
            return true;
        }
    }
    return false;
}

const kc_m7_hid_key_desc_t *kc_m7_hid_keys(size_t *out_count) {
    if (out_count) {
        *out_count = sizeof(k_hid_keys) / sizeof(k_hid_keys[0]);
    }
    return k_hid_keys;
}

const char *kc_m7_hid_name(uint8_t hid_code) {
    size_t count = sizeof(k_hid_keys) / sizeof(k_hid_keys[0]);
    for (size_t i = 0; i < count; ++i) {
        if (k_hid_keys[i].hid_code == hid_code) {
            return k_hid_keys[i].label;
        }
    }
    return "Key";
}

uint8_t kc_m7_vk_to_hid(uint32_t vk, bool extended) {
    if (vk >= 'A' && vk <= 'Z') {
        return (uint8_t)(4U + (vk - 'A'));
    }
    if (vk >= '1' && vk <= '9') {
        return (uint8_t)(30U + (vk - '1'));
    }
    if (vk == '0') {
        return 39U;
    }
    if (vk >= 0x70U && vk <= 0x7BU) { /* VK_F1..VK_F12 */
        return (uint8_t)(58U + (vk - 0x70U));
    }
    if (vk >= 0x7CU && vk <= 0x87U) { /* VK_F13..VK_F24 */
        return (uint8_t)(104U + (vk - 0x7CU));
    }
    if (vk >= 0x61U && vk <= 0x69U) { /* VK_NUMPAD1..9 */
        return (uint8_t)(89U + (vk - 0x61U));
    }
    switch (vk) {
        case 0x60U: return 98U;  /* NUMPAD0 */
        case 0x6AU: return 85U;  /* MULTIPLY */
        case 0x6BU: return 87U;  /* ADD */
        case 0x6DU: return 86U;  /* SUBTRACT */
        case 0x6EU: return 99U;  /* DECIMAL */
        case 0x6FU: return 84U;  /* DIVIDE */
        case 0x0DU: return extended ? 88U : 40U; /* RETURN */
        case 0x1BU: return 41U;  /* ESCAPE */
        case 0x08U: return 42U;  /* BACK */
        case 0x09U: return 43U;  /* TAB */
        case 0x20U: return 44U;  /* SPACE */
        case 0xBDU: return 45U;  /* OEM_MINUS */
        case 0xBBU: return 46U;  /* OEM_PLUS */
        case 0xDBU: return 47U;  /* OEM_4 [ */
        case 0xDDU: return 48U;  /* OEM_6 ] */
        case 0xDCU: return 49U;  /* OEM_5 \ */
        case 0xBAU: return 51U;  /* OEM_1 ; */
        case 0xDEU: return 52U;  /* OEM_7 ' */
        case 0xC0U: return 53U;  /* OEM_3 ` */
        case 0xBCU: return 54U;  /* OEM_COMMA */
        case 0xBEU: return 55U;  /* OEM_PERIOD */
        case 0xBFU: return 56U;  /* OEM_2 / */
        case 0x14U: return 57U;  /* CAPITAL */
        case 0x2CU: return 70U;  /* SNAPSHOT */
        case 0x91U: return 71U;  /* SCROLL */
        case 0x13U: return 72U;  /* PAUSE */
        case 0x2DU: return 73U;  /* INSERT */
        case 0x24U: return 74U;  /* HOME */
        case 0x21U: return 75U;  /* PRIOR (PgUp) */
        case 0x2EU: return 76U;  /* DELETE */
        case 0x23U: return 77U;  /* END */
        case 0x22U: return 78U;  /* NEXT (PgDn) */
        case 0x27U: return 79U;  /* RIGHT */
        case 0x25U: return 80U;  /* LEFT */
        case 0x28U: return 81U;  /* DOWN */
        case 0x26U: return 82U;  /* UP */
        case 0x90U: return 83U;  /* NUMLOCK */
        case 0x5DU: return 101U; /* APPS */
        case 0x11U: return extended ? 228U : 224U; /* CONTROL */
        case 0x10U: return 225U; /* SHIFT */
        case 0x12U: return extended ? 230U : 226U; /* MENU (Alt) */
        case 0xA2U: return 224U; /* LCONTROL */
        case 0xA0U: return 225U; /* LSHIFT */
        case 0xA4U: return 226U; /* LMENU */
        case 0x5BU: return 227U; /* LWIN */
        case 0xA3U: return 228U; /* RCONTROL */
        case 0xA1U: return 229U; /* RSHIFT */
        case 0xA5U: return 230U; /* RMENU */
        case 0x5CU: return 231U; /* RWIN */
        default:    return 0U;
    }
}

const kc_m7_named_u32_t *kc_m7_basic_mouse_actions(size_t *out_count) {
    if (out_count) {
        *out_count = sizeof(k_basic_mouse_actions) / sizeof(k_basic_mouse_actions[0]);
    }
    return k_basic_mouse_actions;
}

const kc_m7_named_u32_t *kc_m7_media_actions(size_t *out_count) {
    if (out_count) {
        *out_count = sizeof(k_media_actions) / sizeof(k_media_actions[0]);
    }
    return k_media_actions;
}

const kc_m7_named_u32_t *kc_m7_shortcut_actions(size_t *out_count) {
    if (out_count) {
        *out_count = sizeof(k_shortcut_actions) / sizeof(k_shortcut_actions[0]);
    }
    return k_shortcut_actions;
}

const kc_m7_named_u32_t *kc_m7_game_mouse_keys(size_t *out_count) {
    if (out_count) {
        *out_count = sizeof(k_game_mouse_keys) / sizeof(k_game_mouse_keys[0]);
    }
    return k_game_mouse_keys;
}

static const char *kc_find_named_label(const kc_m7_named_u32_t *arr, size_t count, uint32_t val) {
    for (size_t i = 0; i < count; ++i) {
        if (arr[i].value == val) {
            return arr[i].label;
        }
    }
    return NULL;
}

void kc_m7_format_modifiers(uint8_t mod_mask, char *out, size_t cap) {
    if (!out || cap == 0U) {
        return;
    }
    out[0] = '\0';
    static const struct {
        uint8_t bit;
        const char *name;
    } mods[8] = {
        {1U,   "Ctrl"},
        {2U,   "Shift"},
        {4U,   "Alt"},
        {8U,   "Win"},
        {16U,  "RCtrl"},
        {32U,  "RShift"},
        {64U,  "RAlt"},
        {128U, "RWin"}
    };
    size_t pos = 0U;
    for (size_t i = 0; i < 8U; ++i) {
        if ((mod_mask & mods[i].bit) == 0U) {
            continue;
        }
        int n = snprintf(out + pos, cap - pos, "%s%s", (pos > 0U) ? "+" : "", mods[i].name);
        if (n > 0) {
            size_t add = (size_t)n;
            pos = (pos + add < cap) ? (pos + add) : (cap - 1U);
        }
    }
}

void kc_m7_format_binding(const kc_m7_key_binding_t *b, char *out, size_t cap) {
    if (!out || cap == 0U) {
        return;
    }
    if (!b) {
        out[0] = '\0';
        return;
    }

    const kc_m7_button_desc_t *desc = kc_m7_find_button(b->button_index);
    const char *def_lbl = desc ? desc->default_label : "Default";

    switch (b->fun_type) {
        case KC_M7_FUN_DEFAULT:
            snprintf(out, cap, "Default (%s)", def_lbl);
            break;
        case KC_M7_FUN_MOUSE: {
            if (b->mouse_code == KC_M7_MOUSE_SCROLL_LEFT_SUSTAIN) {
                snprintf(out, cap, "Scroll Left (Hold)");
            } else if (b->mouse_code == KC_M7_MOUSE_SCROLL_RIGHT_SUSTAIN) {
                snprintf(out, cap, "Scroll Right (Hold)");
            } else {
                const char *lbl = kc_find_named_label(
                    k_basic_mouse_actions,
                    sizeof(k_basic_mouse_actions) / sizeof(k_basic_mouse_actions[0]),
                    b->mouse_code);
                snprintf(out, cap, "%s", lbl ? lbl : "Mouse Button");
            }
            break;
        }
        case KC_M7_FUN_KEYBOARD: {
            char mstr[64];
            kc_m7_format_modifiers(b->modifiers, mstr, sizeof(mstr));
            const char *k1 = (b->kb_keys[0] != 0U) ? kc_m7_hid_name(b->kb_keys[0]) : NULL;
            const char *k2 = (b->kb_keys[1] != 0U) ? kc_m7_hid_name(b->kb_keys[1]) : NULL;
            if (!k1 && k2) {
                k1 = k2;
                k2 = NULL;
            }
            if (mstr[0] != '\0' && k1 && k2) {
                snprintf(out, cap, "%s+%s+%s", mstr, k1, k2);
            } else if (mstr[0] != '\0' && k1) {
                snprintf(out, cap, "%s+%s", mstr, k1);
            } else if (k1 && k2) {
                snprintf(out, cap, "%s+%s", k1, k2);
            } else if (k1) {
                snprintf(out, cap, "%s", k1);
            } else if (mstr[0] != '\0') {
                snprintf(out, cap, "%s", mstr);
            } else {
                snprintf(out, cap, "Key Unset");
            }
            break;
        }
        case KC_M7_FUN_MEDIA: {
            const char *lbl = kc_find_named_label(
                k_media_actions,
                sizeof(k_media_actions) / sizeof(k_media_actions[0]),
                b->media_code);
            snprintf(out, cap, "%s", lbl ? lbl : "Media");
            break;
        }
        case KC_M7_FUN_MACRO:
            snprintf(out, cap, "Macro (On Mouse)");
            break;
        case KC_M7_FUN_DPI:
            if (b->loop_op == KC_M7_LOOP_NEXT) {
                snprintf(out, cap, "DPI +");
            } else if (b->loop_op == KC_M7_LOOP_PREV) {
                snprintf(out, cap, "DPI -");
            } else {
                snprintf(out, cap, "DPI Cycle");
            }
            break;
        case KC_M7_FUN_POLLING_RATE:
            if (b->loop_op == KC_M7_LOOP_NEXT) {
                snprintf(out, cap, "Polling +");
            } else if (b->loop_op == KC_M7_LOOP_PREV) {
                snprintf(out, cap, "Polling -");
            } else {
                snprintf(out, cap, "Polling Cycle");
            }
            break;
        case KC_M7_FUN_GAME: {
            const char *kname = "Key";
            if (b->game_type == KC_M7_GAME_MOUSE) {
                const char *ml = kc_find_named_label(
                    k_game_mouse_keys,
                    sizeof(k_game_mouse_keys) / sizeof(k_game_mouse_keys[0]),
                    b->game_key);
                if (ml) kname = ml;
            } else {
                kname = kc_m7_hid_name(b->game_key);
            }
            if (b->game_count == 0U) {
                snprintf(out, cap, "Fire: %s (%u ms hold)", kname, (unsigned)b->game_rate_ms);
            } else {
                snprintf(out, cap, "Fire: %s x%u (%u ms)", kname,
                         (unsigned)b->game_count, (unsigned)b->game_rate_ms);
            }
            break;
        }
        case KC_M7_FUN_SHORTCUT: {
            const char *lbl = kc_find_named_label(
                k_shortcut_actions,
                sizeof(k_shortcut_actions) / sizeof(k_shortcut_actions[0]),
                b->mouse_code);
            snprintf(out, cap, "%s", lbl ? lbl : "Shortcut");
            break;
        }
        case KC_M7_FUN_DISABLE:
            snprintf(out, cap, "Disabled");
            break;
        case KC_M7_FUN_PROFILE:
            snprintf(out, cap, "Profile %u", (unsigned)b->target_profile + 1U);
            break;
        case KC_M7_FUN_FN:
            snprintf(out, cap, "Fn Layer");
            break;
        default:
            snprintf(out, cap, "Custom (%u)", (unsigned)b->fun_type);
            break;
    }
    out[cap - 1U] = '\0';
}

bool kc_m7_parse_ack(const uint8_t *buf, size_t len, uint8_t *out_status, uint8_t *out_cmd) {
    if (!buf || len < 4U) {
        return false;
    }
    if ((buf[0] != KEYCHRON_REPORT_ID_RESP && buf[0] != KEYCHRON_REPORT_ID_INFO_RESP) ||
        buf[1] != KC_M7_ACK_ID) {
        return false;
    }
    if (out_status) {
        *out_status = buf[2];
    }
    if (out_cmd) {
        *out_cmd = buf[3];
    }
    return true;
}

size_t kc_m7_build_device_info_req(uint8_t *buf, size_t cap, uint8_t work_mode) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_DEV_INFO);
    if (n > 0U) {
        buf[2] = work_mode;
    }
    return n;
}

bool kc_m7_parse_device_info_resp(const uint8_t *buf, size_t len, kc_m7_device_info_t *out) {
    if (!buf || !out || len < 18U) {
        return false;
    }
    if ((buf[0] != KEYCHRON_REPORT_ID_INFO_RESP && buf[0] != KEYCHRON_REPORT_ID_INFO) ||
        buf[1] != KC_M7_CMD_DEV_INFO) {
        return false;
    }
    const uint8_t *r = buf + 1;
    memset(out, 0, sizeof(*out));
    out->version = kc_read_le16(&r[1]);
    out->vid = kc_read_le16(&r[3]);
    out->pid = kc_read_le16(&r[5]);
    snprintf(out->fr_version, sizeof(out->fr_version), "%u.%u.%u",
             (unsigned)r[8], (unsigned)((r[7] >> 4) & 0x0FU), (unsigned)(r[7] & 0x0FU));
    out->work_mode = (uint8_t)(r[9] & 0x07U);
    out->feature_flags[0] = r[11];
    out->feature_flags[1] = r[12];
    out->feature_flags[2] = r[13];
    out->feature_flags[3] = r[15];
    out->feature_flags[4] = r[16];
    return true;
}

size_t kc_m7_build_fw_version_req(uint8_t *buf, size_t cap, uint8_t work_mode) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_CMD, KC_M7_CMD_FW_VERSION);
    if (n > 0U) {
        buf[2] = work_mode;
    }
    return n;
}

bool kc_m7_parse_fw_version_resp(const uint8_t *buf, size_t len, char *out_ver, size_t cap) {
    if (!buf || !out_ver || cap == 0U || len < 4U) {
        return false;
    }
    if (buf[0] != KEYCHRON_REPORT_ID_RESP || buf[1] != KC_M7_CMD_FW_VERSION) {
        return false;
    }
    const uint8_t *r = buf + 1;
    size_t flen = (size_t)r[1];
    if (flen == 0U || 2U + flen >= len) {
        return false;
    }
    size_t pos = 0U;
    for (size_t i = 0U; i < flen && pos + 1U < cap; ++i) {
        uint8_t ch = r[2U + i];
        if (ch == 0U) {
            break;
        }
        if (ch >= 0x20U && ch <= 0x7EU) {
            out_ver[pos++] = (char)ch;
        }
    }
    out_ver[pos] = '\0';
    return pos > 0U;
}

size_t kc_m7_build_base_config_req(uint8_t *buf, size_t cap) {
    return kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_CMD, KC_M7_CMD_BASE_CONFIG);
}

bool kc_m7_parse_base_config_resp(const uint8_t *buf, size_t len, kc_m7_base_config_t *out) {
    if (!buf || !out || len < 63U) {
        return false;
    }
    if (buf[0] != KEYCHRON_REPORT_ID_RESP || buf[1] != KC_M7_CMD_BASE_CONFIG) {
        return false;
    }
    const uint8_t *r = buf + 1;
    memset(out, 0, sizeof(*out));

    out->profile_current = (r[1] < KC_M7_MAX_PROFILES) ? r[1] : 0U;
    out->profile_count = (r[50] >= 1U && r[50] <= KC_M7_MAX_PROFILES) ? r[50] : KC_M7_MAX_PROFILES;

    for (size_t i = 0; i < KC_M7_MAX_DPI_STAGES; ++i) {
        uint16_t val = kc_read_le16(&r[5U + 2U * i]);
        if (val < 50U) {
            val = 50U;
        } else if (val > 30000U) {
            val = 30000U;
        }
        out->dpi.values[i] = val;
        out->dpi.values_y[i] = val;
        out->dpi.xy_independent[i] = false;
    }
    out->dpi.stage_count = (r[16] >= 1U && r[16] <= KC_M7_MAX_DPI_STAGES) ? r[16] : KC_M7_MAX_DPI_STAGES;
    out->polling.stage_count = (r[49] >= 1U && r[49] <= KC_M7_MAX_POLL_STAGES) ? r[49] : 6U;

    for (size_t i = 0; i < 3U; ++i) {
        uint8_t da = (uint8_t)(r[2U + i] & 0x0FU);
        uint8_t pa = (uint8_t)((r[2U + i] >> 4) & 0x0FU);
        out->dpi.active_stage[i] = (da < out->dpi.stage_count) ? da : 0U;
        out->dpi.stage_y[i] = out->dpi.active_stage[i];
        out->polling.active_stage[i] = (pa < out->polling.stage_count) ? pa : 0U;
    }
    uint16_t raw_max = kc_read_le16(&r[40]);
    out->dpi.max_dpi = (raw_max >= 400U && raw_max <= 30000U) ? raw_max : 30000U;
    out->dpi.step_dpi = (r[42] != 0U) ? (uint16_t)r[42] : 50U;

    uint8_t feat = r[15];
    out->sensor.lod = (uint8_t)(feat & 0x03U);
    if (out->sensor.lod < 1U || out->sensor.lod > 3U) {
        out->sensor.lod = KC_M7_LOD_0_7_MM;
    }
    out->sensor.ripple = ((feat >> 2) & 1U) != 0U;
    out->sensor.angle_snap = ((feat >> 3) & 1U) != 0U;
    out->sensor.motion_sync = ((feat >> 4) & 1U) != 0U;
    out->sensor.scroll_reverse = ((feat >> 6) & 1U) != 0U;
    out->sensor.fps20k = (r[52] & 1U) != 0U;
    out->sensor.angle = (r[55] >= 128U) ? (int8_t)((int)r[55] - 256) : (int8_t)r[55];
    out->sensor.lod_level = (uint8_t)(r[61] & 0x0FU);
    out->sensor.lod_count = (uint8_t)((r[61] >> 4) & 0x0FU);

    out->debounce_ms = (r[17] <= 20U) ? r[17] : 20U;
    for (size_t i = 0; i < KC_M7_MAX_DEBOUNCE_KEYS; ++i) {
        out->key_debounce_ms[i] = (r[30U + i] <= 20U) ? r[30U + i] : out->debounce_ms;
    }

    out->sleep_minutes = (r[18] >= 1U && r[18] <= 240U) ? r[18] : 10U;
    uint8_t pct = (uint8_t)(r[19] & KEYCHRON_BATTERY_LEVEL);
    out->battery_pct = (pct <= 100U) ? pct : 0U;
    out->charging = (r[19] & KEYCHRON_BATTERY_CHARGING) != 0U;

    for (size_t i = 0; i < KC_M7_MAX_POLL_STAGES; ++i) {
        out->polling.stage_codes[i] = (r[43U + i] < 7U) ? r[43U + i] : (uint8_t)i;
    }

    out->raw_feat1 = r[26];
    out->raw_feat2 = r[53];
    out->raw_feat3 = r[60];
    return true;
}

void kc_m7_resolve_features(const kc_m7_device_info_t *info,
                            const kc_m7_base_config_t *base,
                            kc_m7_features_t *out) {
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    uint8_t f1 = base ? base->raw_feat1 : 0U;
    uint8_t f2 = base ? base->raw_feat2 : 0U;
    uint8_t f3 = base ? base->raw_feat3 : 0U;
    uint8_t f4 = 0U;
    uint8_t f5 = 0U;
    if (info && info->version >= 6U) {
        f1 = info->feature_flags[0];
        f2 = info->feature_flags[1];
        f3 = info->feature_flags[2];
        f4 = info->feature_flags[3];
        f5 = info->feature_flags[4];
    }

    out->scroll_support = (f1 & 0x01U) != 0U;
    out->debounce_support = (f1 & 0x02U) != 0U;
    out->max_and_step_support = (f1 & 0x08U) != 0U;
    out->polling_gears_support = (f1 & 0x10U) != 0U;
    out->profile_support = (f1 & 0x20U) != 0U;
    out->rouse_origin_support = (f1 & 0x40U) != 0U;
    out->fps20k_support = (f1 & 0x80U) != 0U;
    out->sleep_support = true;
    out->pair_key_support = ((f2 >> 1) & 1U) != 0U;
    out->angle_support = ((f2 >> 2) & 1U) != 0U;
    out->trigger_sense_support = (f2 & 0x40U) != 0U;
    out->scroll_sustain_support = (f2 & 0x80U) != 0U;
    out->dpi_separate_support = (f3 & 0x01U) != 0U;
    out->report_rate_separate_support = ((f3 >> 1) & 1U) != 0U;
    out->report_rate_7level_support = (f3 & 0x80U) != 0U;
    out->custom_key_support = (f4 & 0x02U) != 0U;
    out->motor_support = (f4 & 0x04U) != 0U;
    out->lod_level_support = (f4 & 0x10U) != 0U;
    out->dynamic_dpi_support = (f4 & 0x20U) != 0U;
    out->scroll_guard_support = (f5 & 0x01U) != 0U;
    out->wireless_enhancement_support = (f5 & 0x20U) != 0U;
}

void kc_m7_sort_dpi_stages(kc_m7_dpi_config_t *dpi, uint8_t work_mode) {
    (void)work_mode;
    if (!dpi) {
        return;
    }
    uint8_t n = (dpi->stage_count >= 1U && dpi->stage_count <= KC_M7_MAX_DPI_STAGES)
        ? dpi->stage_count : KC_M7_MAX_DPI_STAGES;
    dpi->stage_count = n;

    typedef struct {
        uint16_t val;
        uint16_t val_y;
        bool xy;
        uint8_t orig_idx;
    } dpi_slot_tmp_t;
    dpi_slot_tmp_t slots[KC_M7_MAX_DPI_STAGES];
    for (uint8_t i = 0U; i < n; ++i) {
        slots[i].val = dpi->values[i];
        slots[i].val_y = dpi->values_y[i];
        slots[i].xy = dpi->xy_independent[i];
        slots[i].orig_idx = i;
    }
    for (uint8_t i = 0U; i + 1U < n; ++i) {
        for (uint8_t j = 0U; j + 1U < (uint8_t)(n - i); ++j) {
            if (slots[j].val > slots[j + 1U].val) {
                dpi_slot_tmp_t tmp = slots[j];
                slots[j] = slots[j + 1U];
                slots[j + 1U] = tmp;
            }
        }
    }
    uint8_t remap[KC_M7_MAX_DPI_STAGES] = {0};
    for (uint8_t i = 0U; i < n; ++i) {
        dpi->values[i] = slots[i].val;
        dpi->values_y[i] = slots[i].val_y;
        dpi->xy_independent[i] = slots[i].xy;
        remap[slots[i].orig_idx] = i;
    }
    for (size_t w = 0U; w < 3U; ++w) {
        uint8_t ax = (dpi->active_stage[w] < n) ? dpi->active_stage[w] : 0U;
        uint8_t ay = (dpi->stage_y[w] < n) ? dpi->stage_y[w] : ax;
        dpi->active_stage[w] = remap[ax];
        dpi->stage_y[w] = remap[ay];
    }
}

void kc_m7_sort_polling_stages(kc_m7_polling_config_t *poll, uint8_t work_mode, bool separate_tab) {
    if (!poll) {
        return;
    }
    uint8_t wm = (work_mode < 3U) ? work_mode : 0U;
    uint8_t *lvl_ptr = separate_tab ? ((wm == 0U) ? &poll->wired_active : &poll->wireless_active)
                                    : &poll->active_stage[wm];
    uint8_t *cnt_ptr = separate_tab ? ((wm == 0U) ? &poll->wired_count : &poll->wireless_count)
                                    : &poll->stage_count;
    uint8_t *codes = separate_tab ? ((wm == 0U) ? poll->wired_codes : poll->wireless_codes)
                                  : poll->stage_codes;

    uint8_t n = (*cnt_ptr >= 1U && *cnt_ptr <= KC_M7_MAX_POLL_STAGES)
        ? *cnt_ptr : KC_M7_MAX_POLL_STAGES;
    *cnt_ptr = n;
    uint8_t active = (*lvl_ptr < n) ? *lvl_ptr : 0U;

    typedef struct {
        uint8_t code;
        uint32_t hz;
        uint8_t orig_idx;
    } poll_slot_tmp_t;
    poll_slot_tmp_t slots[KC_M7_MAX_POLL_STAGES];
    for (uint8_t i = 0U; i < n; ++i) {
        slots[i].code = codes[i];
        slots[i].hz = kc_m7_polling_hz_for_code(codes[i]);
        slots[i].orig_idx = i;
    }
    for (uint8_t i = 0U; i + 1U < n; ++i) {
        for (uint8_t j = 0U; j + 1U < (uint8_t)(n - i); ++j) {
            if (slots[j].hz > slots[j + 1U].hz) {
                poll_slot_tmp_t tmp = slots[j];
                slots[j] = slots[j + 1U];
                slots[j + 1U] = tmp;
            }
        }
    }
    uint8_t remap[KC_M7_MAX_POLL_STAGES];
    for (uint8_t i = 0U; i < KC_M7_MAX_POLL_STAGES; ++i) {
        remap[i] = i;
    }
    for (uint8_t i = 0U; i < n; ++i) {
        codes[i] = slots[i].code;
        remap[slots[i].orig_idx] = i;
    }
    if (separate_tab) {
        *lvl_ptr = remap[active];
    } else {
        for (size_t w = 0U; w < 3U; ++w) {
            uint8_t old_idx = (poll->active_stage[w] < n) ? poll->active_stage[w] : 0U;
            poll->active_stage[w] = remap[old_idx];
        }
    }
}

size_t kc_m7_popcount_u8(uint8_t v) {
    size_t c = 0U;
    for (size_t i = 0U; i < 8U; ++i) {
        if ((v & (1U << i)) != 0U) {
            c++;
        }
    }
    return c;
}

size_t kc_m7_build_dpi_set_req(uint8_t *buf, size_t cap, const kc_m7_dpi_config_t *dpi, uint8_t work_mode) {
    if (!dpi) {
        return 0U;
    }
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_DPI_SIMPLE);
    if (n == 0U) {
        return 0U;
    }
    uint8_t *r = buf + 1;
    uint8_t wm = (work_mode < 3U) ? work_mode : 0U;
    uint8_t lvl = dpi->active_stage[wm];
    r[1] = lvl;
    r[2] = lvl;
    r[3] = lvl;
    for (size_t i = 0; i < KC_M7_MAX_DPI_STAGES; ++i) {
        r[4U + 2U * i] = (uint8_t)(dpi->values[i] & 0xFFU);
        r[5U + 2U * i] = (uint8_t)((dpi->values[i] >> 8) & 0xFFU);
    }
    r[14] = dpi->stage_count;
    return n;
}

size_t kc_m7_build_dpi_xy_get_req(uint8_t *buf, size_t cap) {
    return kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_CMD, KC_M7_CMD_DPI_XY_READ);
}

bool kc_m7_parse_dpi_xy_resp(const uint8_t *buf, size_t len, kc_m7_dpi_config_t *io_dpi, uint16_t fw_protocol_ver) {
    if (!buf || !io_dpi || len < 46U) {
        return false;
    }
    if (buf[0] != KEYCHRON_REPORT_ID_RESP || buf[1] != KC_M7_CMD_DPI_XY_READ) {
        return false;
    }
    const uint8_t *r = buf + 1;
    io_dpi->stage_count = (r[4] >= 1U && r[4] <= KC_M7_MAX_DPI_STAGES) ? r[4] : KC_M7_MAX_DPI_STAGES;
    for (size_t i = 0; i < 3U; ++i) {
        uint8_t ax = (uint8_t)(r[1U + i] & 0x0FU);
        uint8_t ay = (uint8_t)((r[1U + i] >> 4) & 0x0FU);
        io_dpi->active_stage[i] = (ax < io_dpi->stage_count) ? ax : 0U;
        io_dpi->stage_y[i] = (ay < io_dpi->stage_count) ? ay : io_dpi->active_stage[i];
    }
    for (size_t i = 0; i < KC_M7_MAX_DPI_STAGES; ++i) {
        uint16_t vx = kc_read_le16(&r[5U + 2U * i]);
        uint16_t vy = kc_read_le16(&r[21U + 2U * i]);
        if (vx < 50U) vx = 50U;
        if (vx > 30000U) vx = 30000U;
        if (vy < 50U) vy = 50U;
        if (vy > 30000U) vy = 30000U;
        io_dpi->values[i] = vx;
        io_dpi->values_y[i] = vy;
        if (fw_protocol_ver >= 6U) {
            bool linked = ((r[37] >> i) & 1U) != 0U;
            io_dpi->xy_independent[i] = !linked;
        } else {
            bool linked = r[37U + i] != 0U;
            io_dpi->xy_independent[i] = !linked;
        }
    }
    return true;
}

size_t kc_m7_build_dpi_xy_set_req(uint8_t *buf, size_t cap, const kc_m7_dpi_config_t *dpi, uint16_t fw_protocol_ver) {
    if (!dpi) {
        return 0U;
    }
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_CMD, KC_M7_CMD_DPI_XY_WRITE);
    if (n == 0U) {
        return 0U;
    }
    uint8_t *r = buf + 1;
    if (fw_protocol_ver >= 6U) {
        r[1] = dpi->active_stage[0];
        r[2] = dpi->active_stage[1];
        r[3] = dpi->active_stage[2];
    } else {
        for (size_t i = 0; i < 3U; ++i) {
            uint8_t lx = (uint8_t)(dpi->active_stage[i] & 0x0FU);
            uint8_t ly = (uint8_t)(dpi->stage_y[i] & 0x0FU);
            r[1U + i] = (uint8_t)((ly << 4) | lx);
        }
    }
    r[4] = dpi->stage_count;
    for (size_t i = 0; i < KC_M7_MAX_DPI_STAGES; ++i) {
        r[5U + 2U * i] = (uint8_t)(dpi->values[i] & 0xFFU);
        r[6U + 2U * i] = (uint8_t)((dpi->values[i] >> 8) & 0xFFU);
        r[21U + 2U * i] = (uint8_t)(dpi->values_y[i] & 0xFFU);
        r[22U + 2U * i] = (uint8_t)((dpi->values_y[i] >> 8) & 0xFFU);
    }
    if (fw_protocol_ver >= 6U) {
        uint8_t mask = 0U;
        for (size_t i = 0; i < KC_M7_MAX_DPI_STAGES; ++i) {
            if (!dpi->xy_independent[i]) {
                mask |= (uint8_t)(1U << i);
            }
        }
        r[37] = mask;
    } else {
        for (size_t i = 0; i < KC_M7_MAX_DPI_STAGES; ++i) {
            r[37U + i] = dpi->xy_independent[i] ? 0U : 1U;
        }
    }
    return n;
}

size_t kc_m7_build_polling_set_req(uint8_t *buf, size_t cap, const kc_m7_polling_config_t *poll, uint8_t work_mode) {
    if (!poll) {
        return 0U;
    }
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_POLLING_UNIFIED);
    if (n == 0U) {
        return 0U;
    }
    uint8_t *r = buf + 1;
    uint8_t wm = (work_mode < 3U) ? work_mode : 0U;
    r[1] = poll->active_stage[wm];
    r[2] = poll->active_stage[wm];
    for (size_t i = 0; i < KC_M7_MAX_POLL_STAGES; ++i) {
        r[3U + i] = poll->stage_codes[i];
    }
    r[9] = poll->stage_count;
    return n;
}

size_t kc_m7_build_polling_sep_get_req(uint8_t *buf, size_t cap) {
    return kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_POLLING_SEP_RD);
}

bool kc_m7_parse_polling_sep_resp(const uint8_t *buf, size_t len, kc_m7_polling_config_t *io_poll) {
    if (!buf || !io_poll || len < 18U) {
        return false;
    }
    if ((buf[0] != KEYCHRON_REPORT_ID_INFO_RESP && buf[0] != KEYCHRON_REPORT_ID_INFO) ||
        buf[1] != KC_M7_CMD_POLLING_SEP_RD) {
        return false;
    }
    const uint8_t *r = buf + 1;
    io_poll->has_separate = true;
    io_poll->wired_count = (r[3] >= 1U && r[3] <= KC_M7_MAX_POLL_STAGES) ? r[3] : 6U;
    io_poll->wireless_count = (r[4] >= 1U && r[4] <= KC_M7_MAX_POLL_STAGES) ? r[4] : 6U;
    io_poll->wired_active = (r[1] < io_poll->wired_count) ? r[1] : 0U;
    io_poll->wireless_active = (r[2] < io_poll->wireless_count) ? r[2] : 0U;
    for (size_t i = 0; i < KC_M7_MAX_POLL_STAGES; ++i) {
        io_poll->wired_codes[i] = (r[5U + i] < 7U) ? r[5U + i] : (uint8_t)i;
        io_poll->wireless_codes[i] = (r[11U + i] < 7U) ? r[11U + i] : (uint8_t)i;
    }
    return true;
}

size_t kc_m7_build_polling_sep_set_req(uint8_t *buf, size_t cap, const kc_m7_polling_config_t *poll) {
    if (!poll) {
        return 0U;
    }
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_POLLING_SEP_WR);
    if (n == 0U) {
        return 0U;
    }
    uint8_t *r = buf + 1;
    r[1] = poll->wired_active;
    r[2] = poll->wireless_active;
    r[3] = poll->wired_count;
    r[4] = poll->wireless_count;
    for (size_t i = 0; i < KC_M7_MAX_POLL_STAGES; ++i) {
        r[5U + i] = poll->wired_codes[i];
        r[11U + i] = poll->wireless_codes[i];
    }
    return n;
}

size_t kc_m7_build_sensor_set_req(uint8_t *buf, size_t cap, const kc_m7_sensor_config_t *sensor) {
    if (!sensor) {
        return 0U;
    }
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_SENSOR);
    if (n == 0U) {
        return 0U;
    }
    uint8_t *r = buf + 1;
    r[1] = sensor->lod;
    /* Launcher polarity: wave/line/motion use 1=ON, 2=OFF; scroll_dir and fps20k use 1=OFF, 2=ON. */
    r[2] = sensor->ripple ? 1U : 2U;
    r[3] = sensor->angle_snap ? 1U : 2U;
    r[4] = sensor->motion_sync ? 1U : 2U;
    r[6] = sensor->scroll_reverse ? 2U : 1U;
    r[8] = sensor->fps20k ? 2U : 1U;
    r[11] = sensor->lod_level;
    return n;
}

size_t kc_m7_build_angle_set_req(uint8_t *buf, size_t cap, bool enable, int8_t angle_deg, bool lod_level_support) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_SENSOR);
    if (n == 0U) {
        return 0U;
    }
    int clamped = (int)angle_deg;
    if (clamped < -90) clamped = -90;
    if (clamped > 90) clamped = 90;
    uint8_t *r = buf + 1;
    r[9] = enable ? 2U : 0U;
    r[10] = (uint8_t)(int8_t)clamped;
    if (lod_level_support) {
        r[11] = 255U;
    }
    return n;
}

size_t kc_m7_build_debounce_set_req(uint8_t *buf, size_t cap, uint8_t debounce_ms, int key_idx) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_DEBOUNCE);
    if (n == 0U) {
        return 0U;
    }
    uint8_t ms = (debounce_ms <= 20U) ? debounce_ms : 20U;
    uint8_t *r = buf + 1;
    r[1] = ms;
    if (key_idx >= 0 && key_idx < (int)KC_M7_MAX_DEBOUNCE_KEYS) {
        r[2] = 17U;
        r[3] = (uint8_t)key_idx;
        r[4] = ms;
    }
    return n;
}

size_t kc_m7_build_sleep_get_req(uint8_t *buf, size_t cap) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_SLEEP);
    if (n > 0U) {
        buf[2] = 2U;
    }
    return n;
}

bool kc_m7_parse_sleep_resp(const uint8_t *buf, size_t len, uint8_t fallback_min, uint8_t *out_min) {
    if (!buf || !out_min || len < 4U) {
        return false;
    }
    if ((buf[0] != KEYCHRON_REPORT_ID_INFO_RESP && buf[0] != KEYCHRON_REPORT_ID_INFO) ||
        buf[1] != KC_M7_CMD_SLEEP) {
        return false;
    }
    uint8_t raw = buf[3]; /* r[2] */
    if (raw >= 1U && raw <= 240U) {
        *out_min = raw;
    } else if (fallback_min >= 1U && fallback_min <= 240U) {
        *out_min = fallback_min;
    } else {
        *out_min = 10U;
    }
    return true;
}

size_t kc_m7_build_sleep_set_req(uint8_t *buf, size_t cap, uint8_t minutes) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_SLEEP);
    if (n > 0U) {
        uint8_t clamped = (minutes < 1U) ? 1U : ((minutes > 240U) ? 240U : minutes);
        buf[2] = 1U;
        buf[3] = clamped;
    }
    return n;
}

size_t kc_m7_build_pair_keys_get_req(uint8_t *buf, size_t cap) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_PAIR_KEYS);
    if (n > 0U) {
        buf[2] = 2U;
    }
    return n;
}

bool kc_m7_parse_pair_keys_resp(const uint8_t *buf, size_t len, kc_m7_pair_keys_t *out) {
    if (!buf || !out || len < 5U) {
        return false;
    }
    if ((buf[0] != KEYCHRON_REPORT_ID_INFO_RESP && buf[0] != KEYCHRON_REPORT_ID_INFO) ||
        buf[1] != KC_M7_CMD_PAIR_KEYS) {
        return false;
    }
    uint8_t mask = (uint8_t)(buf[3] & 0x1FU); /* r[2] */
    out->supported = true;
    out->mask = (mask == 0U) ? 0x09U : mask; /* Default Left+Forward (0x09 on M7 8K) */
    out->hold_sec = buf[4];                  /* r[3] */
    return true;
}

size_t kc_m7_build_pair_keys_set_req(uint8_t *buf, size_t cap, uint8_t mask, uint8_t hold_sec) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_PAIR_KEYS);
    if (n > 0U) {
        uint8_t clean = (uint8_t)(mask & 0x1FU);
        buf[2] = 1U;
        buf[3] = (clean != 0U) ? clean : 0x09U;
        buf[4] = hold_sec;
    }
    return n;
}

size_t kc_m7_build_profile_set_req(uint8_t *buf, size_t cap, uint8_t prof_idx, uint8_t prof_count) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_PROFILE);
    if (n > 0U) {
        buf[2] = (prof_idx < KC_M7_MAX_PROFILES) ? prof_idx : 0U;
        buf[3] = prof_count;
    }
    return n;
}

size_t kc_m7_build_reset_req(uint8_t *buf, size_t cap, bool factory_all, uint8_t prof_idx, uint8_t flags1, uint8_t flags2) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_RESET);
    if (n > 0U) {
        if (factory_all) {
            buf[2] = 0xFFU;
        } else {
            buf[2] = 0U;
            buf[3] = (prof_idx < KC_M7_MAX_PROFILES) ? prof_idx : 0U;
            buf[4] = flags1;
            buf[5] = flags2;
        }
    }
    return n;
}

size_t kc_m7_build_key_get_req(uint8_t *buf, size_t cap, uint8_t btn_idx) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_CMD, KC_M7_CMD_KEY_READ);
    if (n > 0U) {
        buf[2] = btn_idx;
    }
    return n;
}

bool kc_m7_parse_key_resp(const uint8_t *buf, size_t len, kc_m7_key_binding_t *out) {
    if (!buf || !out || len < 12U) {
        return false;
    }
    if (buf[0] != KEYCHRON_REPORT_ID_RESP || buf[1] != KC_M7_CMD_KEY_READ) {
        return false;
    }
    const uint8_t *r = buf + 1;
    memset(out, 0, sizeof(*out));
    out->button_index = r[1];
    out->fun_type = r[3];
    const uint8_t *p = &r[4];

    switch (out->fun_type) {
        case KC_M7_FUN_MOUSE:
        case KC_M7_FUN_SHORTCUT:
            out->mouse_code = kc_read_be24(p);
            break;
        case KC_M7_FUN_KEYBOARD:
            out->modifiers = p[0];
            out->kb_keys[0] = p[1];
            out->kb_keys[1] = p[2];
            break;
        case KC_M7_FUN_MEDIA:
            out->media_code = kc_read_le16(p);
            break;
        case KC_M7_FUN_DPI:
        case KC_M7_FUN_POLLING_RATE:
            out->loop_op = (p[0] >= 1U && p[0] <= 3U) ? p[0] : (uint8_t)KC_M7_LOOP_CYCLE;
            break;
        case KC_M7_FUN_GAME:
            out->game_type = (p[0] == KC_M7_GAME_MOUSE || p[0] == KC_M7_GAME_KEYBOARD) ? p[0] : (uint8_t)KC_M7_GAME_MOUSE;
            out->game_key = p[1];
            out->game_rate_ms = kc_read_le16(&p[2]);
            out->game_count = kc_read_le16(&p[4]);
            break;
        case KC_M7_FUN_PROFILE:
            out->target_profile = (p[0] < KC_M7_MAX_PROFILES) ? p[0] : 0U;
            break;
        default:
            break;
    }
    return true;
}

size_t kc_m7_build_key_set_req(uint8_t *buf, size_t cap, const kc_m7_key_binding_t *b) {
    if (!b) {
        return 0U;
    }
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_CMD, KC_M7_CMD_KEY_WRITE);
    if (n == 0U) {
        return 0U;
    }
    uint8_t *r = buf + 1;
    r[1] = b->button_index;
    r[2] = 0U;
    r[3] = b->fun_type;
    uint8_t *p = &r[4];

    switch (b->fun_type) {
        case KC_M7_FUN_MOUSE:
        case KC_M7_FUN_SHORTCUT:
            p[0] = (uint8_t)((b->mouse_code >> 16) & 0xFFU);
            p[1] = (uint8_t)((b->mouse_code >> 8) & 0xFFU);
            p[2] = (uint8_t)(b->mouse_code & 0xFFU);
            break;
        case KC_M7_FUN_KEYBOARD: {
            uint8_t mods = b->modifiers;
            uint8_t keys_clean[2] = {0U, 0U};
            size_t kn = 0U;
            for (size_t i = 0U; i < 2U; ++i) {
                uint8_t code = b->kb_keys[i];
                if (code == 0U) {
                    continue;
                }
                if (code >= 224U && code <= 231U) {
                    mods |= (uint8_t)(1U << (code - 224U));
                } else if (kn < 2U) {
                    keys_clean[kn++] = code;
                }
            }
            p[0] = mods;
            p[1] = keys_clean[0];
            p[2] = keys_clean[1];
            break;
        }
        case KC_M7_FUN_MEDIA:
            p[0] = (uint8_t)(b->media_code & 0xFFU);
            p[1] = (uint8_t)((b->media_code >> 8) & 0xFFU);
            break;
        case KC_M7_FUN_DPI:
        case KC_M7_FUN_POLLING_RATE:
            p[0] = (b->loop_op >= 1U && b->loop_op <= 3U) ? b->loop_op : (uint8_t)KC_M7_LOOP_CYCLE;
            break;
        case KC_M7_FUN_GAME:
            p[0] = (b->game_type == KC_M7_GAME_KEYBOARD) ? (uint8_t)KC_M7_GAME_KEYBOARD : (uint8_t)KC_M7_GAME_MOUSE;
            p[1] = b->game_key;
            p[2] = (uint8_t)(b->game_rate_ms & 0xFFU);
            p[3] = (uint8_t)((b->game_rate_ms >> 8) & 0xFFU);
            p[4] = (uint8_t)(b->game_count & 0xFFU);
            p[5] = (uint8_t)((b->game_count >> 8) & 0xFFU);
            break;
        case KC_M7_FUN_PROFILE:
            p[0] = (b->target_profile < KC_M7_MAX_PROFILES) ? b->target_profile : 0U;
            break;
        case KC_M7_FUN_DEFAULT:
        case KC_M7_FUN_DISABLE:
        default:
            break;
    }
    return n;
}

size_t kc_m7_build_macro_get_req(uint8_t *buf, size_t cap, uint8_t btn_idx) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_CMD, KC_M7_CMD_MACRO_READ);
    if (n > 0U) {
        buf[2] = btn_idx;
    }
    return n;
}

bool kc_m7_prepare_macro_for_tx(const kc_m7_macro_t *src, kc_m7_macro_t *dst) {
    if (!src || !dst) {
        return false;
    }
    kc_m7_macro_t tmp;
    memset(&tmp, 0, sizeof(tmp));
    snprintf(tmp.name, sizeof(tmp.name), "%s", src->name);
    tmp.loop_mode = src->loop_mode;
    tmp.loop_count = src->loop_count;
    tmp.fixed_delay_ms = src->fixed_delay_ms;

    uint16_t src_cnt = (src->event_count <= KC_M7_MAX_MACRO_EVENTS) ? src->event_count : KC_M7_MAX_MACRO_EVENTS;
    if (src->fixed_delay_ms > 0U) {
        for (uint16_t i = 0U; i < src_cnt; ++i) {
            if (src->events[i].kind != KC_M7_MEV_DELAY) {
                tmp.events[tmp.event_count++] = src->events[i];
            }
        }
    } else {
        for (uint16_t i = 0U; i < src_cnt; ++i) {
            tmp.events[tmp.event_count++] = src->events[i];
        }
    }
    *dst = tmp;
    return dst->event_count > 0U;
}

size_t kc_m7_encode_macro_raw(uint8_t btn_idx, const kc_m7_macro_t *macro, uint8_t *out_raw, size_t raw_cap) {
    if (!macro || !out_raw || macro->event_count == 0U || macro->event_count > KC_M7_MAX_MACRO_EVENTS) {
        return 0U;
    }
    size_t flat_len = (size_t)macro->event_count * 4U;
    size_t total_len = 11U + flat_len;
    if (raw_cap < total_len) {
        return 0U;
    }

    uint16_t count = (macro->loop_count >= 1U && macro->loop_count <= 8191U) ? macro->loop_count : 1U;
    uint16_t loop_bits = (uint16_t)(((uint16_t)(macro->loop_mode & 0x03U) << 13) | (count & 0x1FFFU));
    size_t body_len = flat_len + 6U;

    out_raw[0] = KC_M7_CMD_MACRO_WRITE;
    out_raw[1] = btn_idx;
    out_raw[2] = 0U;
    out_raw[3] = (uint8_t)(body_len & 0xFFU);
    out_raw[4] = (uint8_t)((body_len >> 8) & 0xFFU);
    out_raw[5] = 1U;
    out_raw[6] = (uint8_t)(loop_bits & 0xFFU);
    out_raw[7] = (uint8_t)((loop_bits >> 8) & 0xFFU);
    out_raw[8] = (uint8_t)(macro->fixed_delay_ms & 0xFFU);
    out_raw[9] = (uint8_t)((macro->fixed_delay_ms >> 8) & 0xFFU);
    out_raw[10] = (uint8_t)macro->event_count;

    for (uint16_t i = 0U; i < macro->event_count; ++i) {
        const kc_m7_macro_event_t *ev = &macro->events[i];
        uint8_t *dst = &out_raw[11U + (size_t)i * 4U];
        dst[0] = 0U;
        uint8_t pr = ev->press ? 1U : 0U;
        if (ev->kind == KC_M7_MEV_DELAY) {
            dst[1] = 15U;
            dst[2] = (uint8_t)(ev->value & 0xFFU);
            dst[3] = (uint8_t)((ev->value >> 8) & 0xFFU);
        } else if (ev->kind == KC_M7_MEV_KEY) {
            if (ev->value >= 224U && ev->value <= 231U) {
                dst[1] = (uint8_t)((pr << 7) | 2U);
                dst[2] = (uint8_t)(1U << (ev->value - 224U));
                dst[3] = 0U;
            } else {
                dst[1] = (uint8_t)((pr << 7) | 1U);
                dst[2] = (uint8_t)(ev->value & 0xFFU);
                dst[3] = 0U;
            }
        } else if (ev->kind == KC_M7_MEV_MOUSE_SCROLL) {
            dst[1] = (uint8_t)((1U << 7) | 5U);
            dst[2] = (ev->value != 0U) ? 1U : 0xFFU;
            dst[3] = 0U;
        } else { /* KC_M7_MEV_MOUSE_BTN */
            dst[1] = (uint8_t)((pr << 7) | 8U);
            dst[2] = (uint8_t)(ev->value & 0xFFU);
            dst[3] = 0U;
        }
    }
    return total_len;
}

size_t kc_m7_build_macro_packets(uint8_t btn_idx,
                                 const kc_m7_macro_t *macro,
                                 uint8_t out_pkts[][KEYCHRON_REPORT_SIZE],
                                 size_t max_pkts) {
    uint8_t raw[16U + (size_t)KC_M7_MAX_MACRO_EVENTS * 4U];
    size_t raw_len = kc_m7_encode_macro_raw(btn_idx, macro, raw, sizeof(raw));
    if (raw_len == 0U || !out_pkts || max_pkts == 0U) {
        return 0U;
    }

    if (raw_len <= 62U) {
        memset(out_pkts[0], 0, KEYCHRON_REPORT_SIZE);
        out_pkts[0][0] = KEYCHRON_REPORT_ID_CMD;
        memcpy(&out_pkts[0][1], raw, raw_len);
        return 1U;
    }

    size_t pkt_idx = 0U;
    size_t off = 0U;
    while (off < raw_len) {
        if (pkt_idx >= max_pkts) {
            return 0U;
        }
        size_t chunk = (raw_len - off > 59U) ? 59U : (raw_len - off);
        uint8_t more = (off + chunk < raw_len) ? 1U : 0U;
        memset(out_pkts[pkt_idx], 0, KEYCHRON_REPORT_SIZE);
        out_pkts[pkt_idx][0] = KEYCHRON_REPORT_ID_CMD;
        out_pkts[pkt_idx][1] = KC_M7_CMD_LONG_CHUNK;
        out_pkts[pkt_idx][2] = (uint8_t)(((pkt_idx & 0x3FU) << 2) | more);
        out_pkts[pkt_idx][3] = (uint8_t)chunk;
        memcpy(&out_pkts[pkt_idx][4], &raw[off], chunk);
        pkt_idx++;
        off += chunk;
    }
    return pkt_idx;
}

bool kc_m7_decode_macro_body(const uint8_t *body, size_t body_len, kc_m7_macro_t *out_macro) {
    if (!body || !out_macro || body_len < 6U) {
        return false;
    }
    memset(out_macro, 0, sizeof(*out_macro));
    uint16_t loop_bits = kc_read_le16(&body[1]);
    uint16_t fixed_delay = kc_read_le16(&body[3]);
    uint8_t count = body[5];
    if (count == 0U || count > KC_M7_MAX_MACRO_EVENTS) {
        return false;
    }
    if (body_len < 6U + (size_t)count * 4U) {
        return false;
    }

    uint8_t loop_mode = (uint8_t)((loop_bits >> 13) & 0x03U);
    uint16_t loop_count = (uint16_t)(loop_bits & 0x1FFFU);
    if (loop_count == 0U) {
        loop_count = 1U;
    }

    out_macro->loop_mode = loop_mode;
    out_macro->loop_count = loop_count;
    out_macro->fixed_delay_ms = fixed_delay;
    uint16_t decoded_n = 0U;

    for (uint8_t i = 0U; i < count; ++i) {
        const uint8_t *e = &body[6U + (size_t)i * 4U];
        kc_m7_macro_event_t ev;
        uint8_t tag = (uint8_t)(e[1] & 0x0FU);
        bool press = ((e[1] >> 7) & 1U) != 0U;
        if (tag == 15U) {
            ev.kind = KC_M7_MEV_DELAY;
            ev.press = false;
            ev.value = kc_read_le16(&e[2]);
        } else if (tag == 2U) {
            uint8_t hid = 0U;
            for (uint8_t bit = 0U; bit < 8U; ++bit) {
                if ((e[2] & (1U << bit)) != 0U) {
                    hid = (uint8_t)(224U + bit);
                    break;
                }
            }
            if (hid == 0U) {
                continue;
            }
            ev.kind = KC_M7_MEV_KEY;
            ev.press = press;
            ev.value = hid;
        } else if (tag == 5U) {
            ev.kind = KC_M7_MEV_MOUSE_SCROLL;
            ev.press = true;
            ev.value = (e[2] == 1U) ? 1U : 0U;
        } else if (tag == 8U) {
            ev.kind = KC_M7_MEV_MOUSE_BTN;
            ev.press = press;
            ev.value = e[2];
        } else {
            ev.kind = KC_M7_MEV_KEY;
            ev.press = press;
            ev.value = e[2];
        }
        out_macro->events[decoded_n++] = ev;
    }
    out_macro->event_count = decoded_n;
    return decoded_n > 0U;
}

void kc_m7_macro_library_init(kc_m7_macro_library_t *lib) {
    if (!lib) {
        return;
    }
    memset(lib, 0, sizeof(*lib));
    lib->left_click_lock = true;
    lib->assist.restore_default = true;
    lib->scroll_enhance.speed_x10 = 10U;
    lib->scroll_enhance.guard_window_ms = 500U;
    for (uint8_t i = 0U; i < KC_M7_MAX_PROFILES; ++i) {
        snprintf(lib->profile_names[i], KC_M7_PROFILE_NAME_CAP, "Profile %u", (unsigned)i + 1U);
    }
}

void kc_m7_dyn_dpi_preset(uint8_t mode, kc_m7_dyn_dpi_t *out) {
    if (!out) {
        return;
    }
    static const kc_m7_dyn_point_t k_custom[KC_M7_DYN_DPI_POINTS] = {
        {0U, 16U}, {50U, 16U}, {100U, 16U}, {150U, 16U}, {200U, 16U}
    };
    static const kc_m7_dyn_point_t k_classic[KC_M7_DYN_DPI_POINTS] = {
        {0U, 16U}, {40U, 24U}, {80U, 32U}, {140U, 44U}, {200U, 56U}
    };
    static const kc_m7_dyn_point_t k_natural[KC_M7_DYN_DPI_POINTS] = {
        {0U, 16U}, {20U, 48U}, {80U, 48U}, {120U, 48U}, {200U, 48U}
    };
    static const kc_m7_dyn_point_t k_jump[KC_M7_DYN_DPI_POINTS] = {
        {0U, 16U}, {14U, 16U}, {30U, 48U}, {95U, 48U}, {200U, 48U}
    };
    const kc_m7_dyn_point_t *src = k_custom;
    switch (mode) {
        case KC_M7_DYN_CLASSIC: src = k_classic; break;
        case KC_M7_DYN_NATURAL: src = k_natural; break;
        case KC_M7_DYN_JUMP:    src = k_jump; break;
        default:                mode = (uint8_t)KC_M7_DYN_CUSTOM; break;
    }
    out->mode = mode;
    out->point_count = (uint8_t)KC_M7_DYN_DPI_POINTS;
    memcpy(out->points, src, sizeof(out->points));
}

double kc_m7_dyn_dpi_eval(const kc_m7_dyn_dpi_t *cfg, double speed) {
    if (!cfg || cfg->point_count == 0U) {
        return 1.0;
    }
    uint8_t n = (cfg->point_count <= KC_M7_DYN_DPI_POINTS)
        ? cfg->point_count : (uint8_t)KC_M7_DYN_DPI_POINTS;
    double xs[KC_M7_DYN_DPI_POINTS];
    double ys[KC_M7_DYN_DPI_POINTS];
    for (uint8_t i = 0U; i < n; ++i) {
        xs[i] = (double)cfg->points[i].speed;
        ys[i] = (double)cfg->points[i].gain / 16.0;
    }
    if (n == 1U || speed <= xs[0]) {
        return ys[0];
    }
    if (speed >= xs[n - 1U]) {
        return ys[n - 1U];
    }

    uint8_t seg = 0U;
    for (uint8_t i = 0U; i + 1U < n; ++i) {
        if (speed >= xs[i] && speed <= xs[i + 1U]) {
            seg = i;
            break;
        }
    }
    double h = xs[seg + 1U] - xs[seg];
    if (h <= 1e-6) {
        return ys[seg];
    }
    double t = (speed - xs[seg]) / h;

    if (cfg->mode == (uint8_t)KC_M7_DYN_CUSTOM || n < 3U) {
        return ys[seg] + t * (ys[seg + 1U] - ys[seg]);
    }

    double dx[KC_M7_DYN_DPI_POINTS];
    double sec[KC_M7_DYN_DPI_POINTS];
    for (uint8_t i = 0U; i + 1U < n; ++i) {
        dx[i] = xs[i + 1U] - xs[i];
        sec[i] = (dx[i] > 1e-6) ? ((ys[i + 1U] - ys[i]) / dx[i]) : 0.0;
    }
    double tan[KC_M7_DYN_DPI_POINTS];
    for (uint8_t i = 1U; i + 1U < n; ++i) {
        double a = sec[i - 1U];
        double b = sec[i];
        if ((a > 0.0 && b < 0.0) || (a < 0.0 && b > 0.0) || fabs(a) < 1e-9 || fabs(b) < 1e-9) {
            tan[i] = 0.0;
        } else {
            double w1 = 2.0 * dx[i] + dx[i - 1U];
            double w2 = dx[i] + 2.0 * dx[i - 1U];
            tan[i] = (w1 + w2) / (w1 / a + w2 / b);
        }
    }
    tan[0] = (dx[0] + dx[1] > 1e-6)
        ? (((2.0 * dx[0] + dx[1]) * sec[0] - dx[0] * sec[1]) / (dx[0] + dx[1]))
        : sec[0];
    if ((tan[0] * sec[0]) <= 0.0) {
        tan[0] = 0.0;
    } else if (fabs(tan[0]) > 3.0 * fabs(sec[0])) {
        tan[0] = 3.0 * sec[0];
    }

    uint8_t last = n - 1U;
    tan[last] = (dx[last - 1U] + dx[last - 2U] > 1e-6)
        ? (((2.0 * dx[last - 1U] + dx[last - 2U]) * sec[last - 1U] -
            dx[last - 1U] * sec[last - 2U]) / (dx[last - 1U] + dx[last - 2U]))
        : sec[last - 1U];
    if ((tan[last] * sec[last - 1U]) <= 0.0) {
        tan[last] = 0.0;
    } else if (fabs(tan[last]) > 3.0 * fabs(sec[last - 1U])) {
        tan[last] = 3.0 * sec[last - 1U];
    }

    double t2 = t * t;
    double t3 = t2 * t;
    double h00 = 2.0 * t3 - 3.0 * t2 + 1.0;
    double h10 = t3 - 2.0 * t2 + t;
    double h01 = -2.0 * t3 + 3.0 * t2;
    double h11 = t3 - t2;
    double val = h00 * ys[seg] + h10 * h * tan[seg] + h01 * ys[seg + 1U] + h11 * h * tan[seg + 1U];
    if (!isfinite(val)) return ys[seg];
    if (val < 0.0) val = 0.0;
    if (val > 3.5) val = 3.5;
    return val;
}

size_t kc_m7_build_dyn_dpi_get_req(uint8_t *buf, size_t cap, uint8_t profile) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_CMD, KC_M7_CMD_DYN_DPI_GET);
    if (n > 0U) {
        buf[2] = (profile < KC_M7_MAX_PROFILES) ? profile : 0U;
    }
    return n;
}

bool kc_m7_parse_dyn_dpi_resp(const uint8_t *buf, size_t len, kc_m7_dyn_dpi_t *out) {
    if (!buf || !out || len < 26U) {
        return false;
    }
    if ((buf[0] != KEYCHRON_REPORT_ID_RESP && buf[0] != KEYCHRON_REPORT_ID_CMD) ||
        buf[1] != KC_M7_CMD_DYN_DPI_GET) {
        return false;
    }
    const uint8_t *r = buf + 1;
    memset(out, 0, sizeof(*out));
    out->profile = (r[1] < KC_M7_MAX_PROFILES) ? r[1] : 0U;
    out->enabled = (r[2] != 0U);
    out->mode = (r[3] <= (uint8_t)KC_M7_DYN_JUMP) ? r[3] : (uint8_t)KC_M7_DYN_CUSTOM;
    uint8_t cnt = r[5];
    if (cnt < 2U || cnt > (uint8_t)KC_M7_DYN_DPI_POINTS) {
        cnt = (uint8_t)KC_M7_DYN_DPI_POINTS;
    }
    out->point_count = cnt;
    for (uint8_t i = 0U; i < cnt && (10U + 4U * (size_t)i) <= len; ++i) {
        size_t off = 6U + 4U * (size_t)i;
        uint16_t sp = kc_read_le16(&r[off]);
        uint8_t gn = r[off + 2U];
        if (sp > 200U) sp = 200U;
        if (gn > 56U) gn = 56U;
        out->points[i].speed = sp;
        out->points[i].gain = gn;
    }
    return true;
}

size_t kc_m7_build_dyn_dpi_set_req(uint8_t *buf, size_t cap, const kc_m7_dyn_dpi_t *cfg) {
    if (!cfg) {
        return 0U;
    }
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_CMD, KC_M7_CMD_DYN_DPI_SET);
    if (n == 0U) {
        return 0U;
    }
    uint8_t *r = buf + 1;
    uint8_t cnt = (cfg->point_count >= 2U && cfg->point_count <= (uint8_t)KC_M7_DYN_DPI_POINTS)
        ? cfg->point_count : (uint8_t)KC_M7_DYN_DPI_POINTS;
    r[1] = (cfg->profile < KC_M7_MAX_PROFILES) ? cfg->profile : 0U;
    r[2] = cfg->enabled ? 1U : 0U;
    r[3] = (cfg->mode <= (uint8_t)KC_M7_DYN_JUMP) ? cfg->mode : 0U;
    r[5] = cnt;
    for (uint8_t i = 0U; i < cnt; ++i) {
        uint16_t sp = (cfg->points[i].speed <= 200U) ? cfg->points[i].speed : 200U;
        uint8_t gn = (cfg->points[i].gain <= 56U) ? cfg->points[i].gain : 56U;
        size_t off = 6U + 4U * (size_t)i;
        r[off] = (uint8_t)(sp & 0xFFU);
        r[off + 1U] = (uint8_t)((sp >> 8) & 0xFFU);
        r[off + 2U] = gn;
    }
    return n;
}

size_t kc_m7_build_dyn_speed_get_req(uint8_t *buf, size_t cap) {
    return kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_DYN_SPEED_GET);
}

bool kc_m7_parse_dyn_speed_resp(const uint8_t *buf, size_t len, uint16_t *out_speed_x10) {
    if (!buf || !out_speed_x10 || len < 5U) {
        return false;
    }
    if ((buf[0] != KEYCHRON_REPORT_ID_INFO_RESP && buf[0] != KEYCHRON_REPORT_ID_INFO) ||
        buf[1] != KC_M7_CMD_DYN_SPEED_GET) {
        return false;
    }
    *out_speed_x10 = kc_read_le16(&buf[3]);
    return true;
}

size_t kc_m7_build_scroll_guard_get_req(uint8_t *buf, size_t cap, uint8_t profile) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_SCROLL_GUARD_GET);
    if (n > 0U) {
        buf[2] = (profile < KC_M7_MAX_PROFILES) ? profile : 0U;
    }
    return n;
}

bool kc_m7_parse_scroll_guard_resp(const uint8_t *buf, size_t len, kc_m7_scroll_guard_t *out) {
    if (!buf || !out || len < 8U) {
        return false;
    }
    if ((buf[0] != KEYCHRON_REPORT_ID_INFO_RESP && buf[0] != KEYCHRON_REPORT_ID_INFO) ||
        buf[1] != KC_M7_CMD_SCROLL_GUARD_GET) {
        return false;
    }
    const uint8_t *r = buf + 1;
    out->enabled = (r[2] != 0U);
    uint16_t ms = kc_read_le16(&r[3]);
    if (ms < 50U || ms > 5000U) ms = 500U;
    out->window_ms = ms;
    return true;
}

size_t kc_m7_build_scroll_guard_set_req(uint8_t *buf, size_t cap, uint8_t profile, const kc_m7_scroll_guard_t *cfg) {
    if (!cfg) {
        return 0U;
    }
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_SCROLL_GUARD_SET);
    if (n == 0U) {
        return 0U;
    }
    uint16_t ms = (cfg->window_ms >= 50U && cfg->window_ms <= 5000U) ? cfg->window_ms : 500U;
    uint8_t *r = buf + 1;
    r[1] = (profile < KC_M7_MAX_PROFILES) ? profile : 0U;
    r[2] = cfg->enabled ? 3U : 0U;
    r[3] = (uint8_t)(ms & 0xFFU);
    r[4] = (uint8_t)((ms >> 8) & 0xFFU);
    r[5] = r[3];
    r[6] = r[4];
    return n;
}

size_t kc_m7_build_ext_get_req(uint8_t *buf, size_t cap, uint8_t ext_id) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_EXT_SINGLE);
    if (n > 0U) {
        buf[2] = 2U;
        buf[3] = ext_id;
    }
    return n;
}

size_t kc_m7_build_ext_set_req(uint8_t *buf, size_t cap, uint8_t ext_id, bool enabled) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_EXT_SINGLE);
    if (n > 0U) {
        buf[2] = 1U;
        buf[3] = ext_id;
        buf[4] = enabled ? 1U : 2U;
    }
    return n;
}

bool kc_m7_parse_ext_resp(const uint8_t *buf, size_t len, uint8_t ext_id, bool *out_enabled) {
    if (!buf || !out_enabled || len < 6U) {
        return false;
    }
    if ((buf[0] != KEYCHRON_REPORT_ID_INFO_RESP && buf[0] != KEYCHRON_REPORT_ID_INFO) ||
        buf[1] != KC_M7_CMD_EXT_SINGLE) {
        return false;
    }
    if (buf[3] != ext_id) {
        return false;
    }
    *out_enabled = (buf[4] == 1U);
    return true;
}

size_t kc_m7_build_indication_get_req(uint8_t *buf, size_t cap) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_INDICATION);
    if (n > 0U) {
        buf[2] = 0U;
    }
    return n;
}

size_t kc_m7_build_indication_set_req(uint8_t *buf, size_t cap, bool enabled) {
    size_t n = kc_init_report64(buf, cap, KEYCHRON_REPORT_ID_INFO, KC_M7_CMD_INDICATION);
    if (n > 0U) {
        buf[2] = 1U;
        buf[3] = enabled ? 1U : 0U;
    }
    return n;
}

bool kc_m7_parse_indication_resp(const uint8_t *buf, size_t len, bool *out_enabled) {
    if (!buf || !out_enabled || len < 5U) {
        return false;
    }
    if ((buf[0] != KEYCHRON_REPORT_ID_INFO_RESP && buf[0] != KEYCHRON_REPORT_ID_INFO) ||
        buf[1] != KC_M7_CMD_INDICATION) {
        return false;
    }
    *out_enabled = (buf[3] != 0U);
    return true;
}

const kc_m7_game_preset_t *kc_m7_game_presets(size_t *out_count) {
    static const kc_m7_game_preset_t k_presets[10] = {
        {"CS 2 (Low Sens)",     {400U, 800U, 1200U, 1600U, 3200U}, 0U, 4000U, KC_M7_LOD_0_7_MM, true,  2U},
        {"Valorant",            {400U, 800U, 1600U, 2400U, 3200U}, 1U, 4000U, KC_M7_LOD_0_7_MM, true,  2U},
        {"Apex Legends",        {400U, 800U, 1600U, 3200U, 5000U}, 1U, 2000U, KC_M7_LOD_1_0_MM, true,  4U},
        {"Fortnite",            {400U, 800U, 1600U, 3200U, 4000U}, 1U, 2000U, KC_M7_LOD_1_0_MM, true,  4U},
        {"Overwatch 2",         {400U, 800U, 1600U, 3200U, 4800U}, 2U, 4000U, KC_M7_LOD_1_0_MM, true,  2U},
        {"Call of Duty",        {400U, 800U, 1600U, 2400U, 3200U}, 1U, 2000U, KC_M7_LOD_1_0_MM, true,  4U},
        {"PUBG",                {400U, 800U, 1200U, 1600U, 3200U}, 1U, 2000U, KC_M7_LOD_0_7_MM, true,  4U},
        {"League of Legends",   {800U, 1200U, 1600U, 2400U, 3200U}, 2U, 1000U, KC_M7_LOD_1_0_MM, false, 4U},
        {"DOTA 2",              {800U, 1200U, 1600U, 2400U, 3200U}, 2U, 1000U, KC_M7_LOD_1_0_MM, false, 4U},
        {"Productivity / Office",{800U, 1200U, 1600U, 2400U, 3200U}, 2U,  500U, KC_M7_LOD_2_0_MM, false, 8U}
    };
    if (out_count) {
        *out_count = sizeof(k_presets) / sizeof(k_presets[0]);
    }
    return k_presets;
}

static bool kc_ascii_ieq(const char *a, const char *b) {
    if (!a || !b) {
        return false;
    }
    while (*a && *b) {
        char ca = (char)tolower((unsigned char)*a);
        char cb = (char)tolower((unsigned char)*b);
        if (ca != cb) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

void kc_m7_assist_normalize_exe(const char *src, char *dst, size_t cap) {
    if (!dst || cap == 0U) {
        return;
    }
    dst[0] = '\0';
    if (!src) {
        return;
    }
    const char *base = src;
    for (const char *p = src; *p != '\0'; ++p) {
        if (*p == '\\' || *p == '/') {
            base = p + 1;
        }
    }
    while (*base == ' ' || *base == '\t' || (*base != '\0' && (unsigned char)*base < 0x20U)) {
        base++;
    }
    size_t pos = 0U;
    for (const char *p = base; *p != '\0' && pos + 1U < cap; ++p) {
        unsigned char uc = (unsigned char)*p;
        if (uc < 0x20U) {
            continue;
        }
        if (uc >= (unsigned char)'A' && uc <= (unsigned char)'Z') {
            uc = (unsigned char)(uc + ((unsigned char)'a' - (unsigned char)'A'));
        }
        dst[pos++] = (char)uc;
    }
    while (pos > 0U && (dst[pos - 1U] == ' ' || dst[pos - 1U] == '\t')) {
        pos--;
    }
    dst[pos] = '\0';
}

bool kc_m7_assist_is_ignored_exe(const char *exe_name) {
    static const char *k_ignored[7] = {
        "keychron-mouse-gui.exe",
        "keychron-battery-tray.exe",
        "shellexperiencehost.exe",
        "startmenuexperiencehost.exe",
        "searchhost.exe",
        "searchapp.exe",
        "lockapp.exe"
    };
    char norm[KC_M7_APP_EXE_CAP];
    kc_m7_assist_normalize_exe(exe_name, norm, sizeof(norm));
    if (norm[0] == '\0') {
        return false;
    }
    for (size_t i = 0U; i < sizeof(k_ignored) / sizeof(k_ignored[0]); ++i) {
        if (kc_ascii_ieq(norm, k_ignored[i])) {
            return true;
        }
    }
    return false;
}

int kc_m7_assist_covered_by(const kc_m7_assist_config_t *cfg, int index) {
    int n = !cfg ? 0 : cfg->rule_count <= KC_M7_MAX_APP_RULES ? cfg->rule_count : (int)KC_M7_MAX_APP_RULES;
    if (index < 0 || index >= n) return -1;
    char own[KC_M7_APP_EXE_CAP], other[KC_M7_APP_EXE_CAP];
    kc_m7_assist_normalize_exe(cfg->rules[index].exe_name, own, sizeof(own));
    for (int i = 0; own[0] && i < index; ++i) {
        kc_m7_assist_normalize_exe(cfg->rules[i].exe_name, other, sizeof(other));
        if (cfg->rules[i].enabled && kc_ascii_ieq(own, other)) return i;
    }
    return -1;
}

bool kc_m7_assist_match_exe(const kc_m7_assist_config_t *cfg, const char *exe_name, uint8_t *out_profile) {
    if (!cfg || !cfg->enabled || !out_profile) {
        return false;
    }
    char norm[KC_M7_APP_EXE_CAP];
    kc_m7_assist_normalize_exe(exe_name, norm, sizeof(norm));
    if (norm[0] == '\0') {
        return false;
    }
    uint8_t n = (cfg->rule_count <= KC_M7_MAX_APP_RULES) ? cfg->rule_count : KC_M7_MAX_APP_RULES;
    for (uint8_t i = 0U; i < n; ++i) {
        if (!cfg->rules[i].enabled || cfg->rules[i].exe_name[0] == '\0') {
            continue;
        }
        char rule_norm[KC_M7_APP_EXE_CAP];
        kc_m7_assist_normalize_exe(cfg->rules[i].exe_name, rule_norm, sizeof(rule_norm));
        if (rule_norm[0] != '\0' && kc_ascii_ieq(norm, rule_norm)) {
            *out_profile = (cfg->rules[i].profile_index < KC_M7_MAX_PROFILES)
                ? cfg->rules[i].profile_index : 0U;
            return true;
        }
    }
    if (cfg->restore_default) {
        *out_profile = (cfg->default_profile < KC_M7_MAX_PROFILES)
            ? cfg->default_profile : 0U;
        return true;
    }
    return false;
}

bool kc_m7_assist_needs_switch(int last_target, int current, uint8_t target, bool settling) {
    if (current < 0 || settling) {
        return last_target != (int)target;
    }
    /* The profile button on the mouse changes the profile without a request from here. */
    return current != (int)target || (last_target >= 0 && last_target != (int)target);
}

void kc_m7_profile_snapshot_init(kc_m7_profile_snapshot_t *snap) {
    if (!snap) {
        return;
    }
    memset(snap, 0, sizeof(*snap));
    snap->base.profile_count = KC_M7_MAX_PROFILES;
    snap->base.dpi.stage_count = KC_M7_MAX_DPI_STAGES;
    snap->base.dpi.max_dpi = 30000U;
    snap->base.dpi.step_dpi = 50U;
    static const uint16_t def_dpi[5] = {400U, 800U, 1600U, 3200U, 5000U};
    for (size_t i = 0U; i < KC_M7_MAX_DPI_STAGES; ++i) {
        snap->base.dpi.values[i] = def_dpi[i];
        snap->base.dpi.values_y[i] = def_dpi[i];
    }
    snap->base.polling.stage_count = KC_M7_MAX_POLL_STAGES;
    snap->base.polling.wired_count = KC_M7_MAX_POLL_STAGES;
    snap->base.polling.wireless_count = KC_M7_MAX_POLL_STAGES;
    for (uint8_t i = 0U; i < KC_M7_MAX_POLL_STAGES; ++i) {
        snap->base.polling.stage_codes[i] = i;
        snap->base.polling.wired_codes[i] = i;
        snap->base.polling.wireless_codes[i] = i;
    }
    snap->base.sensor.lod = KC_M7_LOD_0_7_MM;
    snap->base.sensor.motion_sync = true;
    snap->base.debounce_ms = 0U;
    snap->base.sleep_minutes = 10U;
    snap->pair_keys.mask = 0x09U;
    snap->pair_keys.hold_sec = 3U;
    for (size_t i = 0U; i < KC_M7_BUTTON_COUNT; ++i) {
        snap->keys[i].button_index = k_m7_buttons[i].hw_index;
        snap->keys[i].fun_type = KC_M7_FUN_DEFAULT;
    }
}

/* ---- Bounded JSON serializer helpers ---- */

typedef struct kc_jbuf {
    char *buf;
    size_t cap;
    size_t len;
    bool overflow;
} kc_jbuf_t;

static void kc_jb_raw(kc_jbuf_t *jb, const char *s) {
    if (!jb || jb->overflow) {
        return;
    }
    size_t slen = strlen(s);
    if (jb->len + slen >= jb->cap) {
        jb->overflow = true;
        return;
    }
    memcpy(jb->buf + jb->len, s, slen);
    jb->len += slen;
    jb->buf[jb->len] = '\0';
}

static void kc_jb_fmt(kc_jbuf_t *jb, const char *fmt, unsigned val) {
    char tmp[64];
    int n = snprintf(tmp, sizeof(tmp), fmt, val);
    if (n < 0 || (size_t)n >= sizeof(tmp)) {
        jb->overflow = true;
        return;
    }
    kc_jb_raw(jb, tmp);
}

static void kc_jb_str(kc_jbuf_t *jb, const char *s) {
    if (!jb || jb->overflow) {
        return;
    }
    if (jb->len + 2U >= jb->cap) {
        jb->overflow = true;
        return;
    }
    size_t rem = jb->cap - jb->len - 2U;
    jb->buf[jb->len++] = '"';
    size_t needed = kc_json_escape(s ? s : "", jb->buf + jb->len, rem);
    if (needed >= rem) {
        jb->overflow = true;
        jb->buf[jb->len] = '\0';
        return;
    }
    jb->len += needed;
    jb->buf[jb->len++] = '"';
    jb->buf[jb->len] = '\0';
}

static void kc_jb_fmt_i(kc_jbuf_t *jb, const char *fmt, int val) {
    char tmp[64];
    int n = snprintf(tmp, sizeof(tmp), fmt, val);
    if (n < 0 || (size_t)n >= sizeof(tmp)) {
        jb->overflow = true;
        return;
    }
    kc_jb_raw(jb, tmp);
}

static void kc_jb_write_macro_obj(kc_jbuf_t *jb, const kc_m7_macro_t *m) {
    kc_jb_raw(jb, "{\"name\":");
    kc_jb_str(jb, m->name);
    kc_jb_fmt(jb, ",\"loop_mode\":%u", m->loop_mode);
    kc_jb_fmt(jb, ",\"loop_count\":%u", m->loop_count);
    kc_jb_fmt(jb, ",\"fixed_delay_ms\":%u", m->fixed_delay_ms);
    kc_jb_raw(jb, ",\"events\":[");
    uint16_t cnt = (m->event_count <= KC_M7_MAX_MACRO_EVENTS) ? m->event_count : KC_M7_MAX_MACRO_EVENTS;
    for (uint16_t i = 0U; i < cnt; ++i) {
        if (i > 0U) kc_jb_raw(jb, ",");
        kc_jb_fmt(jb, "[%u,", m->events[i].kind);
        kc_jb_fmt(jb, "%u,", m->events[i].press ? 1U : 0U);
        kc_jb_fmt(jb, "%u]", m->events[i].value);
    }
    kc_jb_raw(jb, "]}");
}

bool kc_m7_profile_to_json(const kc_m7_profile_snapshot_t *snap, char *out, size_t cap, size_t *out_len) {
    if (!snap || !out || cap < 64U) {
        return false;
    }
    kc_jbuf_t jb = {out, cap, 0U, false};
    out[0] = '\0';

    uint8_t wm = (snap->base.active_work_mode < 3U) ? snap->base.active_work_mode : 0U;

    kc_jb_raw(&jb, "{\"format\":\"keychron-m7-8k-profile\",\"version\":1");
    if (snap->meta_name[0] != '\0') {
        kc_jb_raw(&jb, ",\"name\":");
        kc_jb_str(&jb, snap->meta_name);
    }
    if (snap->meta_author[0] != '\0') {
        kc_jb_raw(&jb, ",\"author\":");
        kc_jb_str(&jb, snap->meta_author);
    }
    if (snap->meta_desc[0] != '\0') {
        kc_jb_raw(&jb, ",\"description\":");
        kc_jb_str(&jb, snap->meta_desc);
    }
    if (snap->meta_tags[0] != '\0') {
        kc_jb_raw(&jb, ",\"tags\":");
        kc_jb_str(&jb, snap->meta_tags);
    }
    if (snap->captured_utc) {
        kc_jb_fmt(&jb,",\"captured_utc\":%u",snap->captured_utc);
        kc_jb_fmt(&jb,",\"source_pid\":%u",snap->source_pid);
        kc_jb_fmt(&jb,",\"source_mode\":%u",snap->source_mode);
        kc_jb_fmt(&jb,",\"mapping_unavailable\":%u",snap->source_mapping_unavailable?1u:0u);
        kc_jb_raw(&jb,",\"capability_bytes\":[");
        for (unsigned i=0;i<3;i++) kc_jb_fmt(&jb,i?",%u":"%u",snap->capability_bytes[i]);
        kc_jb_fmt(&jb, "],\"curve_included\":%u", snap->has_curve ? 1u : 0u);
        kc_jb_raw(&jb, ",\"included\":\"dpi,polling,sensor,power,debounce,pairing\"");
        kc_jb_raw(&jb, ",\"reference\":{\"version\":1");
        if (snap->has_scroll) {
            kc_jb_fmt(&jb, ",\"scroll_guard\":%u", snap->scroll.enabled ? 1u : 0u);
            kc_jb_fmt(&jb, ",\"window_ms\":%u", (unsigned)snap->scroll.window_ms);
        }
        if (snap->has_enhance)
            kc_jb_fmt(&jb, ",\"wireless_enhance\":%u", snap->wireless_enhance ? 1u : 0u);
        if (snap->has_led) kc_jb_fmt(&jb, ",\"battery_led\":%u", snap->led ? 1u : 0u);
        if (snap->has_curve) {
            if (snap->curve.point_count > KC_M7_DYN_DPI_POINTS) return false;
            kc_jb_fmt(&jb, ",\"dynamic_dpi\":%u", snap->curve.enabled ? 1u : 0u);
            kc_jb_fmt(&jb, ",\"mode\":%u,\"points\":[", (unsigned)snap->curve.mode);
            for (unsigned i = 0; i < snap->curve.point_count; ++i) {
                kc_jb_fmt(&jb, i ? ",[%u" : "[%u", (unsigned)snap->curve.points[i].speed);
                kc_jb_fmt(&jb, ",%u]", (unsigned)snap->curve.points[i].gain);
            }
            kc_jb_raw(&jb, "]");
        }
        kc_jb_raw(&jb, "}");
        unsigned missing = 0;
        for (unsigned i=0;i<KC_M7_BUTTON_COUNT;i++)
            if (snap->keys[i].fun_type==KC_M7_FUN_MACRO && !snap->has_macro[i]) missing |= 1u<<i;
        kc_jb_fmt(&jb,",\"missing_macro_mask\":%u",missing);
    }
    kc_jb_fmt(&jb, ",\"profile_current\":%u", snap->base.profile_current);
    kc_jb_fmt(&jb, ",\"dpi_active\":%u", snap->base.dpi.active_stage[wm]);
    kc_jb_fmt(&jb, ",\"dpi_stage_count\":%u", snap->base.dpi.stage_count);
    kc_jb_raw(&jb, ",\"dpi_values\":[");
    for (size_t i = 0U; i < KC_M7_MAX_DPI_STAGES; ++i) {
        if (i > 0U) kc_jb_raw(&jb, ",");
        kc_jb_fmt(&jb, "%u", snap->base.dpi.values[i]);
    }
    kc_jb_raw(&jb, "],\"dpi_values_y\":[");
    for (size_t i = 0U; i < KC_M7_MAX_DPI_STAGES; ++i) {
        if (i > 0U) kc_jb_raw(&jb, ",");
        kc_jb_fmt(&jb, "%u", snap->base.dpi.values_y[i]);
    }
    kc_jb_raw(&jb, "],\"dpi_xy\":[");
    for (size_t i = 0U; i < KC_M7_MAX_DPI_STAGES; ++i) {
        if (i > 0U) kc_jb_raw(&jb, ",");
        kc_jb_fmt(&jb, "%u", snap->base.dpi.xy_independent[i] ? 1U : 0U);
    }

    kc_jb_fmt(&jb, "],\"poll_active\":%u", snap->base.polling.active_stage[wm]);
    kc_jb_fmt(&jb, ",\"poll_stage_count\":%u", snap->base.polling.stage_count);
    kc_jb_raw(&jb, ",\"poll_codes\":[");
    for (size_t i = 0U; i < KC_M7_MAX_POLL_STAGES; ++i) {
        if (i > 0U) kc_jb_raw(&jb, ",");
        kc_jb_fmt(&jb, "%u", snap->base.polling.stage_codes[i]);
    }
    kc_jb_raw(&jb, "]");

    if (snap->base.polling.has_separate) {
        kc_jb_fmt(&jb, ",\"poll_has_separate\":%u", 1U);
        kc_jb_fmt(&jb, ",\"poll_wired_active\":%u", snap->base.polling.wired_active);
        kc_jb_fmt(&jb, ",\"poll_wireless_active\":%u", snap->base.polling.wireless_active);
        kc_jb_fmt(&jb, ",\"poll_wired_count\":%u", snap->base.polling.wired_count);
        kc_jb_fmt(&jb, ",\"poll_wireless_count\":%u", snap->base.polling.wireless_count);
        kc_jb_raw(&jb, ",\"poll_wired_codes\":[");
        for (size_t i = 0U; i < KC_M7_MAX_POLL_STAGES; ++i) {
            if (i > 0U) kc_jb_raw(&jb, ",");
            kc_jb_fmt(&jb, "%u", snap->base.polling.wired_codes[i]);
        }
        kc_jb_raw(&jb, "],\"poll_wireless_codes\":[");
        for (size_t i = 0U; i < KC_M7_MAX_POLL_STAGES; ++i) {
            if (i > 0U) kc_jb_raw(&jb, ",");
            kc_jb_fmt(&jb, "%u", snap->base.polling.wireless_codes[i]);
        }
        kc_jb_raw(&jb, "]");
    }

    kc_jb_fmt(&jb, ",\"lod\":%u", snap->base.sensor.lod);
    kc_jb_fmt(&jb, ",\"ripple\":%u", snap->base.sensor.ripple ? 1U : 0U);
    kc_jb_fmt(&jb, ",\"angle_snap\":%u", snap->base.sensor.angle_snap ? 1U : 0U);
    kc_jb_fmt(&jb, ",\"motion_sync\":%u", snap->base.sensor.motion_sync ? 1U : 0U);
    kc_jb_fmt(&jb, ",\"scroll_reverse\":%u", snap->base.sensor.scroll_reverse ? 1U : 0U);
    kc_jb_fmt(&jb, ",\"fps20k\":%u", snap->base.sensor.fps20k ? 1U : 0U);
    kc_jb_fmt_i(&jb, ",\"sensor_angle\":%d", (int)snap->base.sensor.angle);
    kc_jb_fmt(&jb, ",\"debounce_ms\":%u", snap->base.debounce_ms);
    kc_jb_raw(&jb, ",\"key_debounce_ms\":[");
    for (size_t i = 0U; i < KC_M7_MAX_DEBOUNCE_KEYS; ++i) {
        if (i > 0U) kc_jb_raw(&jb, ",");
        kc_jb_fmt(&jb, "%u", snap->base.key_debounce_ms[i]);
    }
    kc_jb_fmt(&jb, "],\"sleep_min\":%u", snap->base.sleep_minutes);
    kc_jb_fmt(&jb, ",\"pair_mask\":%u", snap->pair_keys.mask);
    kc_jb_fmt(&jb, ",\"pair_hold\":%u", snap->pair_keys.hold_sec);

    kc_jb_raw(&jb, ",\"buttons\":[");
    for (size_t i = 0U; !snap->source_mapping_unavailable && i < KC_M7_BUTTON_COUNT; ++i) {
        const kc_m7_key_binding_t *k = &snap->keys[i];
        if (i > 0U) kc_jb_raw(&jb, ",");
        kc_jb_raw(&jb, "{");
        kc_jb_fmt(&jb, "\"idx\":%u", k->button_index);
        kc_jb_fmt(&jb, ",\"fun\":%u", k->fun_type);
        kc_jb_fmt(&jb, ",\"mouse\":%u", k->mouse_code);
        kc_jb_fmt(&jb, ",\"mod\":%u", k->modifiers);
        kc_jb_fmt(&jb, ",\"k1\":%u", k->kb_keys[0]);
        kc_jb_fmt(&jb, ",\"k2\":%u", k->kb_keys[1]);
        kc_jb_fmt(&jb, ",\"media\":%u", k->media_code);
        kc_jb_fmt(&jb, ",\"loop\":%u", k->loop_op);
        kc_jb_fmt(&jb, ",\"prof\":%u", k->target_profile);
        kc_jb_fmt(&jb, ",\"gtype\":%u", k->game_type);
        kc_jb_fmt(&jb, ",\"gkey\":%u", k->game_key);
        kc_jb_fmt(&jb, ",\"grate\":%u", k->game_rate_ms);
        kc_jb_fmt(&jb, ",\"gcnt\":%u", k->game_count);
        if (snap->has_macro[i]) {
            kc_jb_raw(&jb, ",\"macro\":");
            kc_jb_write_macro_obj(&jb, &snap->macros[i]);
        }
        kc_jb_raw(&jb, "}");
    }
    kc_jb_raw(&jb, "]}\n");

    if (jb.overflow) {
        return false;
    }
    if (out_len) {
        *out_len = jb.len;
    }
    return true;
}

bool kc_m7_library_to_json(const kc_m7_macro_library_t *lib, char *out, size_t cap, size_t *out_len) {
    if (!lib || !out || cap < 64U) {
        return false;
    }
    kc_jbuf_t jb = {out, cap, 0U, false};
    out[0] = '\0';

    kc_jb_raw(&jb, "{\"format\":\"keychron-m7-8k-library\",\"version\":1");
    kc_jb_fmt(&jb, ",\"left_click_lock\":%u", lib->left_click_lock ? 1U : 0U);
    kc_jb_raw(&jb, ",\"profile_names\":[");
    for (uint8_t i = 0U; i < KC_M7_MAX_PROFILES; ++i) {
        if (i > 0U) kc_jb_raw(&jb, ",");
        kc_jb_str(&jb, lib->profile_names[i]);
    }
    kc_jb_raw(&jb, "],\"macros\":[");
    uint8_t cnt = (lib->count <= KC_M7_MAX_MACROS) ? lib->count : KC_M7_MAX_MACROS;
    for (uint8_t i = 0U; i < cnt; ++i) {
        if (i > 0U) kc_jb_raw(&jb, ",");
        kc_jb_write_macro_obj(&jb, &lib->macros[i]);
    }
    kc_jb_raw(&jb, "],\"assist\":{\"enabled\":");
    kc_jb_fmt(&jb, "%u", lib->assist.enabled ? 1U : 0U);
    kc_jb_fmt(&jb, ",\"default_profile\":%u",
              (lib->assist.default_profile < KC_M7_MAX_PROFILES) ? lib->assist.default_profile : 0U);
    kc_jb_fmt(&jb, ",\"restore_default\":%u", lib->assist.restore_default ? 1U : 0U);
    kc_jb_raw(&jb, ",\"rules\":[");
    uint8_t rcnt = (lib->assist.rule_count <= KC_M7_MAX_APP_RULES) ? lib->assist.rule_count : KC_M7_MAX_APP_RULES;
    bool first_r = true;
    for (uint8_t i = 0U; i < rcnt; ++i) {
        char norm[KC_M7_APP_EXE_CAP];
        kc_m7_assist_normalize_exe(lib->assist.rules[i].exe_name, norm, sizeof(norm));
        if (norm[0] == '\0') continue;
        if (!first_r) kc_jb_raw(&jb, ",");
        first_r = false;
        kc_jb_raw(&jb, "{\"exe\":");
        kc_jb_str(&jb, norm);
        kc_jb_fmt(&jb, ",\"profile\":%u",
                  (lib->assist.rules[i].profile_index < KC_M7_MAX_PROFILES)
                      ? lib->assist.rules[i].profile_index : 0U);
        kc_jb_fmt(&jb, ",\"enabled\":%u}", lib->assist.rules[i].enabled ? 1U : 0U);
    }
    kc_jb_raw(&jb, "]},\"scroll_enhance\":{\"enabled\":");
    kc_jb_fmt(&jb, "%u", lib->scroll_enhance.enabled ? 1U : 0U);
    kc_jb_fmt(&jb, ",\"speed_x10\":%u",
              (lib->scroll_enhance.speed_x10 >= 10U && lib->scroll_enhance.speed_x10 <= 50U)
                  ? lib->scroll_enhance.speed_x10 : 10U);
    kc_jb_fmt(&jb, ",\"shift_hscroll\":%u", lib->scroll_enhance.shift_hscroll ? 1U : 0U);
    kc_jb_fmt(&jb, ",\"sw_scroll_guard\":%u", lib->scroll_enhance.sw_scroll_guard ? 1U : 0U);
    kc_jb_fmt(&jb, ",\"guard_window_ms\":%u}",
              (lib->scroll_enhance.guard_window_ms >= 50U && lib->scroll_enhance.guard_window_ms <= 5000U)
                  ? lib->scroll_enhance.guard_window_ms : 500U);
    kc_jb_raw(&jb, ",\"quick_launch\":[");
    uint8_t qcnt = (lib->quick_launch_count <= KC_M7_MAX_QUICK_LAUNCH)
        ? lib->quick_launch_count : KC_M7_MAX_QUICK_LAUNCH;
    bool first_q = true;
    for (uint8_t i = 0U; i < qcnt; ++i) {
        if (lib->quick_launch[i].target[0] == '\0') continue;
        if (!first_q) kc_jb_raw(&jb, ",");
        first_q = false;
        kc_jb_raw(&jb, "{\"name\":");
        kc_jb_str(&jb, lib->quick_launch[i].name);
        kc_jb_raw(&jb, ",\"target\":");
        kc_jb_str(&jb, lib->quick_launch[i].target);
        kc_jb_fmt(&jb, ",\"is_url\":%u}", lib->quick_launch[i].is_url ? 1U : 0U);
    }
    kc_jb_raw(&jb, "]}\n");

    if (jb.overflow) {
        return false;
    }
    if (out_len) {
        *out_len = jb.len;
    }
    return true;
}

/* ---- Minimal strict JSON scanner helpers ---- */

typedef struct kc_jscan {
    const char *p;
    const char *end;
} kc_jscan_t;

static void kc_js_ws(kc_jscan_t *js) {
    while (js->p < js->end &&
           (*js->p == ' ' || *js->p == '\t' || *js->p == '\r' || *js->p == '\n')) {
        js->p++;
    }
}

static bool kc_js_consume(kc_jscan_t *js, char ch) {
    kc_js_ws(js);
    if (js->p < js->end && *js->p == ch) {
        js->p++;
        return true;
    }
    return false;
}

static bool kc_js_string(kc_jscan_t *js, char *out, size_t cap) {
    if (!kc_js_consume(js, '"')) {
        return false;
    }
    size_t pos = 0U;
    while (js->p < js->end) {
        unsigned char uc = (unsigned char)*js->p++;
        char c = (char)uc;
        if (c == '"') {
            if (out && cap > 0U) {
                out[pos < cap ? pos : cap - 1U] = '\0';
            }
            return true;
        }
        if (uc < 0x20U) {
            return false;
        }
        if (c == '\\') {
            if (js->p >= js->end) {
                return false;
            }
            char esc = *js->p++;
            switch (esc) {
                case '"': c = '"'; break;
                case '\\': c = '\\'; break;
                case '/': c = '/'; break;
                case 'b': c = '\b'; break;
                case 'f': c = '\f'; break;
                case 'n': c = '\n'; break;
                case 'r': c = '\r'; break;
                case 't': c = '\t'; break;
                case 'u': {
                    if ((size_t)(js->end - js->p) < 4U) return false;
                    uint32_t code = 0U;
                    for (int k = 0; k < 4; ++k) {
                        char h = js->p[k];
                        code <<= 4;
                        if (h >= '0' && h <= '9') code |= (uint32_t)(h - '0');
                        else if (h >= 'a' && h <= 'f') code |= (uint32_t)(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') code |= (uint32_t)(h - 'A' + 10);
                        else return false;
                    }
                    js->p += 4;
                    if (code >= 0xD800U && code <= 0xDBFFU) {
                        if ((size_t)(js->end - js->p) >= 6U && js->p[0] == '\\' && js->p[1] == 'u') {
                            uint32_t low = 0U;
                            bool ok_low = true;
                            for (int k = 0; k < 4; ++k) {
                                char h = js->p[2 + k];
                                low <<= 4;
                                if (h >= '0' && h <= '9') low |= (uint32_t)(h - '0');
                                else if (h >= 'a' && h <= 'f') low |= (uint32_t)(h - 'a' + 10);
                                else if (h >= 'A' && h <= 'F') low |= (uint32_t)(h - 'A' + 10);
                                else { ok_low = false; break; }
                            }
                            if (ok_low && low >= 0xDC00U && low <= 0xDFFFU) {
                                js->p += 6;
                                code = 0x10000U + (((code - 0xD800U) << 10) | (low - 0xDC00U));
                            } else {
                                code = 0xFFFDU;
                            }
                        } else {
                            code = 0xFFFDU;
                        }
                    } else if (code >= 0xDC00U && code <= 0xDFFFU) {
                        code = 0xFFFDU;
                    }
                    if (code == 0U) return false;
                    char u8[4];
                    size_t ulen = 0U;
                    if (code < 0x80U) {
                        u8[0] = (char)code; ulen = 1U;
                    } else if (code < 0x800U) {
                        u8[0] = (char)(0xC0U | (code >> 6));
                        u8[1] = (char)(0x80U | (code & 0x3FU)); ulen = 2U;
                    } else if (code < 0x10000U) {
                        u8[0] = (char)(0xE0U | (code >> 12));
                        u8[1] = (char)(0x80U | ((code >> 6) & 0x3FU));
                        u8[2] = (char)(0x80U | (code & 0x3FU)); ulen = 3U;
                    } else {
                        u8[0] = (char)(0xF0U | (code >> 18));
                        u8[1] = (char)(0x80U | ((code >> 12) & 0x3FU));
                        u8[2] = (char)(0x80U | ((code >> 6) & 0x3FU));
                        u8[3] = (char)(0x80U | (code & 0x3FU)); ulen = 4U;
                    }
                    if (out && pos + ulen < cap) {
                        memcpy(out + pos, u8, ulen);
                        pos += ulen;
                    }
                    continue;
                }
                default: return false;
            }
        }
        if (out && pos + 1U < cap) {
            out[pos++] = c;
        }
    }
    return false;
}

static bool kc_js_u32(kc_jscan_t *js, uint32_t *out) {
    kc_js_ws(js);
    const char *save = js->p;
    if (js->p >= js->end || !isdigit((unsigned char)*js->p)) {
        return false;
    }
    uint64_t acc = 0ULL;
    while (js->p < js->end && isdigit((unsigned char)*js->p)) {
        acc = acc * 10ULL + (uint64_t)(*js->p - '0');
        if (acc > 0xFFFFFFFFULL) {
            js->p = save;
            return false;
        }
        js->p++;
    }
    if (js->p < js->end && (*js->p == '.' || *js->p == 'e' || *js->p == 'E')) {
        js->p = save;
        return false;
    }
    if (out) {
        *out = (uint32_t)acc;
    }
    return true;
}

static bool kc_js_i32(kc_jscan_t *js, int32_t *out) {
    kc_js_ws(js);
    const char *save = js->p;
    bool neg = false;
    if (js->p < js->end && *js->p == '-') {
        neg = true;
        js->p++;
    }
    if (js->p >= js->end || !isdigit((unsigned char)*js->p)) {
        js->p = save;
        return false;
    }
    uint64_t acc = 0ULL;
    uint64_t limit = neg ? 2147483648ULL : 2147483647ULL;
    while (js->p < js->end && isdigit((unsigned char)*js->p)) {
        acc = acc * 10ULL + (uint64_t)(*js->p - '0');
        if (acc > limit) {
            js->p = save;
            return false;
        }
        js->p++;
    }
    if (js->p < js->end && (*js->p == '.' || *js->p == 'e' || *js->p == 'E')) {
        js->p = save;
        return false;
    }
    if (out) {
        *out = neg ? (int32_t)(-(int64_t)acc) : (int32_t)acc;
    }
    return true;
}

static bool kc_js_skip_value(kc_jscan_t *js, int depth) {
    if (depth > 16) {
        return false;
    }
    kc_js_ws(js);
    if (js->p >= js->end) {
        return false;
    }
    char c = *js->p;
    if (c == '"') {
        return kc_js_string(js, NULL, 0U);
    }
    if (c == '{') {
        js->p++;
        if (kc_js_consume(js, '}')) return true;
        for (;;) {
            if (!kc_js_string(js, NULL, 0U) || !kc_js_consume(js, ':') ||
                !kc_js_skip_value(js, depth + 1)) {
                return false;
            }
            if (kc_js_consume(js, '}')) return true;
            if (!kc_js_consume(js, ',')) return false;
        }
    }
    if (c == '[') {
        js->p++;
        if (kc_js_consume(js, ']')) return true;
        for (;;) {
            if (!kc_js_skip_value(js, depth + 1)) {
                return false;
            }
            if (kc_js_consume(js, ']')) return true;
            if (!kc_js_consume(js, ',')) return false;
        }
    }
    if (c == '-' || isdigit((unsigned char)c)) {
        if (c == '-') js->p++;
        if (js->p >= js->end || !isdigit((unsigned char)*js->p)) return false;
        while (js->p < js->end && isdigit((unsigned char)*js->p)) js->p++;
        if (js->p < js->end && *js->p == '.') {
            js->p++;
            if (js->p >= js->end || !isdigit((unsigned char)*js->p)) return false;
            while (js->p < js->end && isdigit((unsigned char)*js->p)) js->p++;
        }
        if (js->p < js->end && (*js->p == 'e' || *js->p == 'E')) {
            js->p++;
            if (js->p < js->end && (*js->p == '+' || *js->p == '-')) js->p++;
            if (js->p >= js->end || !isdigit((unsigned char)*js->p)) return false;
            while (js->p < js->end && isdigit((unsigned char)*js->p)) js->p++;
        }
        return true;
    }
    if (js->p + 4 <= js->end && memcmp(js->p, "true", 4) == 0) {
        js->p += 4;
        return true;
    }
    if (js->p + 5 <= js->end && memcmp(js->p, "false", 5) == 0) {
        js->p += 5;
        return true;
    }
    if (js->p + 4 <= js->end && memcmp(js->p, "null", 4) == 0) {
        js->p += 4;
        return true;
    }
    return false;
}

static bool kc_js_read_u32_array(kc_jscan_t *js, uint32_t *arr, size_t max_n, size_t *out_n) {
    if (!kc_js_consume(js, '[')) {
        return false;
    }
    size_t n = 0U;
    if (kc_js_consume(js, ']')) {
        if (out_n) *out_n = 0U;
        return true;
    }
    for (;;) {
        uint32_t v = 0U;
        if (!kc_js_u32(js, &v)) {
            return false;
        }
        if (n >= max_n) return false;
        arr[n] = v;
        n++;
        if (kc_js_consume(js, ']')) {
            if (out_n) *out_n = (n < max_n) ? n : max_n;
            return true;
        }
        if (!kc_js_consume(js, ',')) {
            return false;
        }
    }
}

static bool kc_js_parse_macro_obj(kc_jscan_t *js, kc_m7_macro_t *out) {
    if (!kc_js_consume(js, '{')) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->loop_count = 1U;
    if (kc_js_consume(js, '}')) {
        return true;
    }
    for (;;) {
        char key[48];
        if (!kc_js_string(js, key, sizeof(key)) || !kc_js_consume(js, ':')) {
            return false;
        }
        if (strcmp(key, "name") == 0) {
            if (!kc_js_string(js, out->name, sizeof(out->name))) return false;
        } else if (strcmp(key, "loop_mode") == 0) {
            uint32_t v = 0U;
            if (!kc_js_u32(js, &v)) return false;
            out->loop_mode = (v <= 3U) ? (uint8_t)v : 0U;
        } else if (strcmp(key, "loop_count") == 0) {
            uint32_t v = 1U;
            if (!kc_js_u32(js, &v)) return false;
            out->loop_count = (v >= 1U && v <= 8191U) ? (uint16_t)v : 1U;
        } else if (strcmp(key, "fixed_delay_ms") == 0) {
            uint32_t v = 0U;
            if (!kc_js_u32(js, &v)) return false;
            out->fixed_delay_ms = (v <= 65535U) ? (uint16_t)v : 0U;
        } else if (strcmp(key, "events") == 0) {
            if (!kc_js_consume(js, '[')) return false;
            if (!kc_js_consume(js, ']')) {
                for (;;) {
                    uint32_t ev[3] = {0U, 0U, 0U};
                    size_t evn = 0U;
                    if (!kc_js_read_u32_array(js, ev, 3U, &evn) || evn < 3U) {
                        return false;
                    }
                    if (out->event_count < KC_M7_MAX_MACRO_EVENTS) {
                        kc_m7_macro_event_t *dst = &out->events[out->event_count++];
                        dst->kind = (ev[0] <= KC_M7_MEV_MOUSE_SCROLL) ? (uint8_t)ev[0] : KC_M7_MEV_DELAY;
                        dst->press = (ev[1] != 0U);
                        dst->value = (uint16_t)(ev[2] & 0xFFFFU);
                    }
                    if (kc_js_consume(js, ']')) break;
                    if (!kc_js_consume(js, ',')) return false;
                }
            }
        } else {
            if (!kc_js_skip_value(js, 1)) return false;
        }
        if (kc_js_consume(js, '}')) {
            return true;
        }
        if (!kc_js_consume(js, ',')) {
            return false;
        }
    }
}

static bool kc_js_parse_button_obj(kc_jscan_t *js,
                                   kc_m7_key_binding_t *k,
                                   bool *out_has_macro,
                                   kc_m7_macro_t *out_macro) {
    if (!kc_js_consume(js, '{')) {
        return false;
    }
    memset(k, 0, sizeof(*k));
    *out_has_macro = false;
    if (kc_js_consume(js, '}')) {
        return false;
    }
    bool has_idx = false;
    for (;;) {
        char key[32];
        if (!kc_js_string(js, key, sizeof(key)) || !kc_js_consume(js, ':')) {
            return false;
        }
        if (strcmp(key, "macro") == 0) {
            if (!kc_js_parse_macro_obj(js, out_macro)) return false;
            *out_has_macro = true;
        } else {
            uint32_t v = 0U;
            if (!kc_js_u32(js, &v)) {
                if (!kc_js_skip_value(js, 1)) return false;
            } else if (strcmp(key, "idx") == 0) {
                k->button_index = (uint8_t)(v & 0xFFU);
                has_idx = true;
            } else if (strcmp(key, "fun") == 0) {
                k->fun_type = (uint8_t)(v & 0xFFU);
            } else if (strcmp(key, "mouse") == 0) {
                k->mouse_code = v;
            } else if (strcmp(key, "mod") == 0) {
                k->modifiers = (uint8_t)(v & 0xFFU);
            } else if (strcmp(key, "k1") == 0) {
                k->kb_keys[0] = (uint8_t)(v & 0xFFU);
            } else if (strcmp(key, "k2") == 0) {
                k->kb_keys[1] = (uint8_t)(v & 0xFFU);
            } else if (strcmp(key, "media") == 0) {
                k->media_code = (uint16_t)(v & 0xFFFFU);
            } else if (strcmp(key, "loop") == 0) {
                k->loop_op = (uint8_t)(v & 0xFFU);
            } else if (strcmp(key, "prof") == 0) {
                k->target_profile = (v < KC_M7_MAX_PROFILES) ? (uint8_t)v : 0U;
            } else if (strcmp(key, "gtype") == 0) {
                k->game_type = (v == KC_M7_GAME_KEYBOARD) ? (uint8_t)KC_M7_GAME_KEYBOARD : (uint8_t)KC_M7_GAME_MOUSE;
            } else if (strcmp(key, "gkey") == 0) {
                k->game_key = (uint8_t)(v & 0xFFU);
            } else if (strcmp(key, "grate") == 0) {
                k->game_rate_ms = (uint16_t)(v & 0xFFFFU);
            } else if (strcmp(key, "gcnt") == 0) {
                k->game_count = (uint16_t)(v & 0xFFFFU);
            }
        }
        if (kc_js_consume(js, '}')) {
            return has_idx;
        }
        if (!kc_js_consume(js, ',')) {
            return false;
        }
    }
}

/* Optional settings live in their own object. A damaged value drops that one setting, not the whole file. */
static bool kc_js_parse_reference(kc_jscan_t *js, kc_m7_profile_snapshot_t *out) {
    bool known = false, bad_scroll = false, bad_curve = false;
    unsigned seen = 0U;
    if (!kc_js_consume(js, '{')) return false;
    if (kc_js_consume(js, '}')) return true;
    static const char *const names[] = {"version", "scroll_guard", "window_ms", "wireless_enhance",
                                        "battery_led", "dynamic_dpi", "mode", "points"};
    for (;;) {
        char key[32];
        if (!kc_js_string(js, key, sizeof(key)) || !kc_js_consume(js, ':')) return false;
        unsigned field = 0U;
        while (field < sizeof(names) / sizeof(names[0]) && strcmp(names[field], key) != 0) ++field;
        if (field < sizeof(names) / sizeof(names[0])) {
            if (seen & (1U << field)) return false;
            seen |= 1U << field;
        }
        uint32_t v = 0U;
        if (field == 7U) {
            if (!kc_js_consume(js, '[')) return false;
            if (!kc_js_consume(js, ']')) {
                for (;;) {
                    uint32_t pair[2];
                    size_t n = 0U;
                    if (!kc_js_read_u32_array(js, pair, 2U, &n) || n != 2U) return false;
                    if (out->curve.point_count >= KC_M7_DYN_DPI_POINTS || pair[0] > 200U || pair[1] > 56U) {
                        bad_curve = true;
                    } else {
                        kc_m7_dyn_point_t *p = &out->curve.points[out->curve.point_count++];
                        p->speed = (uint16_t)pair[0];
                        p->gain = (uint8_t)pair[1];
                    }
                    if (kc_js_consume(js, ']')) break;
                    if (!kc_js_consume(js, ',')) return false;
                }
            }
        } else if (field > 7U) {
            if (!kc_js_skip_value(js, 1)) return false;
        } else {
            if (!kc_js_u32(js, &v)) return false;
            switch (field) {
                case 0: known = v == 1U; break;
                case 1: out->scroll.enabled = v != 0U; bad_scroll |= v > 1U; break;
                case 2: out->scroll.window_ms = (uint16_t)v; bad_scroll |= v > 65535U; break;
                case 3: out->wireless_enhance = v != 0U; break;
                case 4: out->led = v != 0U; break;
                case 5: out->curve.enabled = v != 0U; break;
                default: out->curve.mode = (uint8_t)v; bad_curve |= v > 255U; break;
            }
        }
        if (kc_js_consume(js, '}')) break;
        if (!kc_js_consume(js, ',')) return false;
    }
    out->has_scroll = known && (seen & 6U) == 6U && !bad_scroll;
    out->has_enhance = known && (seen & 8U) != 0U;
    out->has_led = known && (seen & 16U) != 0U;
    out->has_curve = known && (seen & 0xA0U) == 0xA0U && out->curve.point_count > 0U && !bad_curve;
    return true;
}

bool kc_m7_profile_from_json(const char *json, size_t len, kc_m7_profile_snapshot_t *out) {
    if (!json || !out || len < 2U) {
        return false;
    }
    kc_m7_profile_snapshot_init(out);
    kc_jscan_t js = {json, json + len};
    if (!kc_js_consume(&js, '{')) {
        return false;
    }
    if (kc_js_consume(&js, '}')) {
        return false;
    }
    bool has_format = false;
    bool saw_sep_poll = false;
    out->imported = true;
    static const char *const fields[] = {
        "dpi_values", "dpi_stage_count", "dpi_active", "poll_codes", "poll_stage_count", "poll_active",
        "lod", "motion_sync", "ripple", "angle_snap", "scroll_reverse", "fps20k",
        "debounce_ms", "sleep_min", "sensor_angle", "pair_mask", "pair_hold",
        "poll_wired_codes", "poll_wired_active", "poll_wired_count",
        "poll_wireless_codes", "poll_wireless_active", "poll_wireless_count",
        "dpi_xy", "dpi_values_y", "key_debounce_ms", "version", "buttons", "format",
        "profile_current", "poll_has_separate", "source_pid", "source_mode", "captured_utc",
        "mapping_unavailable", "capability_bytes", "reference"
    };
    uint64_t seen = 0;
    uint32_t buttons = 0;
    size_t lengths[31] = {0};
    unsigned invalid = 0, low_x = 0, low_y = 0;
    bool invalid_pair = false;
    for (;;) {
        char key[48];
        if (!kc_js_string(&js, key, sizeof(key)) || !kc_js_consume(&js, ':')) {
            return false;
        }
        unsigned field = 0;
        while (field < sizeof(fields)/sizeof(fields[0]) && strcmp(fields[field], key)) ++field;
        if (field < sizeof(fields)/sizeof(fields[0])) {
            if (seen & (1ULL << field)) return false;
            seen |= 1ULL << field;
        }
        if (!strcmp(key,"version")) {
            uint32_t version;
            if (!kc_js_u32(&js,&version) || version != 1) return false;
        } else if (strcmp(key, "format") == 0) {
            char fmt[64];
            if (!kc_js_string(&js, fmt, sizeof(fmt))) return false;
            if (strcmp(fmt, "keychron-m7-8k-profile") != 0) return false;
            has_format = true;
        } else if (strcmp(key, "name") == 0) {
            if (!kc_js_string(&js, out->meta_name, sizeof(out->meta_name))) return false;
        } else if (strcmp(key, "author") == 0) {
            if (!kc_js_string(&js, out->meta_author, sizeof(out->meta_author))) return false;
        } else if (strcmp(key, "description") == 0) {
            if (!kc_js_string(&js, out->meta_desc, sizeof(out->meta_desc))) return false;
        } else if (strcmp(key, "tags") == 0) {
            if (!kc_js_string(&js, out->meta_tags, sizeof(out->meta_tags))) return false;
        } else if (!strcmp(key, "reference")) {
            if (!kc_js_parse_reference(&js, out)) return false;
        } else if (!strcmp(key, "capability_bytes")) {
            uint32_t values[3];
            size_t count;
            if (!kc_js_read_u32_array(&js, values, 3, &count) || count != 3) return false;
            for (unsigned i = 0; i < 3; ++i) {
                if (values[i] > 255) return false;
                out->capability_bytes[i] = (uint8_t)values[i];
            }
        } else if (strcmp(key, "dpi_values") == 0 || strcmp(key, "dpi_values_y") == 0 ||
                   strcmp(key, "dpi_xy") == 0 || strcmp(key, "poll_codes") == 0 ||
                   strcmp(key, "poll_wired_codes") == 0 || strcmp(key, "poll_wireless_codes") == 0 ||
                   strcmp(key, "key_debounce_ms") == 0) {
            uint32_t tmp[KC_M7_MAX_DEBOUNCE_KEYS] = {0};
            size_t cnt = 0U;
            if (!kc_js_read_u32_array(&js, tmp, KC_M7_MAX_DEBOUNCE_KEYS, &cnt)) return false;
            if (field >= 31) return false;
            lengths[field] = cnt;
            if ((field == 0 || field == 23 || field == 24) && cnt > KC_M7_MAX_DPI_STAGES) return false;
            if ((field == 3 || field == 17 || field == 20) && cnt > KC_M7_MAX_POLL_STAGES) return false;
            for (size_t i=0; i<cnt; ++i) {
                if ((field==0 || field==24) && tmp[i] > 30000) return false;
                if (field == 0 && tmp[i] < 50) low_x |= 1u << i;
                if (field == 24 && tmp[i] < 50) low_y |= 1u << i;
                if ((field==3 || field==17 || field==20) && tmp[i] >= 7) invalid |= 2;
                if (field==23 && tmp[i]>1) return false;
                if (field==25 && tmp[i]>20) return false;
            }
            if (strcmp(key, "dpi_values") == 0) {
                for (size_t i = 0U; i < cnt && i < KC_M7_MAX_DPI_STAGES; ++i) {
                    uint32_t dv = tmp[i];
                    if (dv < 50U) dv = 50U;
                    if (dv > 30000U) dv = 30000U;
                    out->base.dpi.values[i] = (uint16_t)dv;
                }
            } else if (strcmp(key, "dpi_values_y") == 0) {
                for (size_t i = 0U; i < cnt && i < KC_M7_MAX_DPI_STAGES; ++i) {
                    uint32_t dv = tmp[i];
                    if (dv < 50U) dv = 50U;
                    if (dv > 30000U) dv = 30000U;
                    out->base.dpi.values_y[i] = (uint16_t)dv;
                }
            } else if (strcmp(key, "dpi_xy") == 0) {
                for (size_t i = 0U; i < cnt && i < KC_M7_MAX_DPI_STAGES; ++i) {
                    out->base.dpi.xy_independent[i] = (tmp[i] != 0U);
                }
            } else if (strcmp(key, "poll_codes") == 0) {
                for (size_t i = 0U; i < cnt && i < KC_M7_MAX_POLL_STAGES; ++i) {
                    out->base.polling.stage_codes[i] = (tmp[i] < 7U) ? (uint8_t)tmp[i] : (uint8_t)i;
                }
            } else if (strcmp(key, "poll_wired_codes") == 0) {
                saw_sep_poll = true;
                for (size_t i = 0U; i < cnt && i < KC_M7_MAX_POLL_STAGES; ++i) {
                    out->base.polling.wired_codes[i] = (tmp[i] < 7U) ? (uint8_t)tmp[i] : (uint8_t)i;
                }
            } else if (strcmp(key, "poll_wireless_codes") == 0) {
                saw_sep_poll = true;
                for (size_t i = 0U; i < cnt && i < KC_M7_MAX_POLL_STAGES; ++i) {
                    out->base.polling.wireless_codes[i] = (tmp[i] < 7U) ? (uint8_t)tmp[i] : (uint8_t)i;
                }
            } else {
                for (size_t i = 0U; i < cnt && i < KC_M7_MAX_DEBOUNCE_KEYS; ++i) {
                    out->base.key_debounce_ms[i] = (tmp[i] <= 20U) ? (uint8_t)tmp[i] : 20U;
                }
            }
        } else if (strcmp(key, "buttons") == 0) {
            if (!kc_js_consume(&js, '[')) return false;
            if (!kc_js_consume(&js, ']')) {
                for (;;) {
                    kc_m7_key_binding_t kb;
                    bool hm = false;
                    kc_m7_macro_t mac;
                    memset(&mac, 0, sizeof(mac));
                    if (!kc_js_parse_button_obj(&js, &kb, &hm, &mac)) return false;
                    int slot = kc_m7_button_slot_for_index(kb.button_index);
                    if (slot < 0 || (buttons & (1u << slot))) return false;
                    buttons |= 1u << slot;
                    if (slot >= 0) {
                        out->keys[slot] = kb;
                        out->has_macro[slot] = hm && (mac.event_count > 0U);
                        if (out->has_macro[slot]) {
                            out->macros[slot] = mac;
                        }
                    }
                    if (kc_js_consume(&js, ']')) break;
                    if (!kc_js_consume(&js, ',')) return false;
                }
            }
        } else if (strcmp(key, "sensor_angle") == 0) {
            int32_t ang = 0;
            if (!kc_js_i32(&js, &ang)) {
                return false;
            } else {
                if (ang < -90 || ang > 90) invalid |= 32;
                if (ang < -90) ang = -90;
                if (ang > 90) ang = 90;
                out->base.sensor.angle = (int8_t)ang;
            }
        } else {
            uint32_t v = 0U;
            if (!kc_js_u32(&js, &v)) {
                if (field < sizeof(fields)/sizeof(fields[0]) || !kc_js_skip_value(&js, 1)) return false;
            } else if ((field==1 && (!v || v>5)) || (field==2 && v>=5) ||
                       ((field==4 || field==19 || field==22) && (!v || v>6)) ||
                       ((field==5 || field==18 || field==21) && v>=6) ||
                       (field==6 && (!v || v>3)) || (field>=7 && field<=11 && v>1) ||
                       (field==12 && v>20) || (field==13 && (!v || v>240)) || (field==30 && v>1)) {
                if (field<=2) invalid |= 1;
                else if (field<=5 || field>=17) invalid |= 2;
                else if (field<=11) invalid |= 4;
                else invalid |= field==12 ? 8u : 16u;
            } else if (!strcmp(key,"source_mode")) {
                if (v > 2) return false;
                out->source_mode = (uint8_t)v;
            } else if (!strcmp(key,"source_pid")) {
                if (v>65535) return false;
                out->source_pid=(uint16_t)v;
            } else if (!strcmp(key,"captured_utc")) {
                out->captured_utc=v;
            } else if (!strcmp(key,"mapping_unavailable")) {
                out->source_mapping_unavailable=v!=0;
            } else if (strcmp(key, "profile_current") == 0) {
                if (v >= KC_M7_MAX_PROFILES) return false;
                out->base.profile_current = (v < KC_M7_MAX_PROFILES) ? (uint8_t)v : 0U;
            } else if (strcmp(key, "dpi_active") == 0) {
                for (size_t w = 0U; w < 3U; ++w) {
                    out->base.dpi.active_stage[w] = (v < KC_M7_MAX_DPI_STAGES) ? (uint8_t)v : 0U;
                    out->base.dpi.stage_y[w] = out->base.dpi.active_stage[w];
                }
            } else if (strcmp(key, "dpi_stage_count") == 0) {
                out->base.dpi.stage_count = (v >= 1U && v <= KC_M7_MAX_DPI_STAGES) ? (uint8_t)v : 5U;
            } else if (strcmp(key, "poll_active") == 0) {
                for (size_t w = 0U; w < 3U; ++w) {
                    out->base.polling.active_stage[w] = (v < KC_M7_MAX_POLL_STAGES) ? (uint8_t)v : 0U;
                }
            } else if (strcmp(key, "poll_stage_count") == 0) {
                out->base.polling.stage_count = (v >= 1U && v <= KC_M7_MAX_POLL_STAGES) ? (uint8_t)v : 6U;
            } else if (strcmp(key, "poll_has_separate") == 0) {
                out->base.polling.has_separate = (v != 0U);
                saw_sep_poll = true;
            } else if (strcmp(key, "poll_wired_active") == 0) {
                out->base.polling.wired_active = (v < KC_M7_MAX_POLL_STAGES) ? (uint8_t)v : 0U;
                saw_sep_poll = true;
            } else if (strcmp(key, "poll_wireless_active") == 0) {
                out->base.polling.wireless_active = (v < KC_M7_MAX_POLL_STAGES) ? (uint8_t)v : 0U;
                saw_sep_poll = true;
            } else if (strcmp(key, "poll_wired_count") == 0) {
                out->base.polling.wired_count = (v >= 1U && v <= KC_M7_MAX_POLL_STAGES) ? (uint8_t)v : 6U;
                saw_sep_poll = true;
            } else if (strcmp(key, "poll_wireless_count") == 0) {
                out->base.polling.wireless_count = (v >= 1U && v <= KC_M7_MAX_POLL_STAGES) ? (uint8_t)v : 6U;
                saw_sep_poll = true;
            } else if (strcmp(key, "lod") == 0) {
                out->base.sensor.lod = (v >= 1U && v <= 3U) ? (uint8_t)v : KC_M7_LOD_0_7_MM;
            } else if (strcmp(key, "ripple") == 0) {
                out->base.sensor.ripple = (v != 0U);
            } else if (strcmp(key, "angle_snap") == 0) {
                out->base.sensor.angle_snap = (v != 0U);
            } else if (strcmp(key, "motion_sync") == 0) {
                out->base.sensor.motion_sync = (v != 0U);
            } else if (strcmp(key, "scroll_reverse") == 0) {
                out->base.sensor.scroll_reverse = (v != 0U);
            } else if (strcmp(key, "fps20k") == 0) {
                out->base.sensor.fps20k = (v != 0U);
            } else if (strcmp(key, "debounce_ms") == 0) {
                out->base.debounce_ms = (v <= 20U) ? (uint8_t)v : 20U;
            } else if (strcmp(key, "sleep_min") == 0) {
                out->base.sleep_minutes = (v >= 1U && v <= 240U) ? (uint8_t)v : 10U;
            } else if (strcmp(key, "pair_mask") == 0) {
                if (v > 31) invalid_pair = true;
                uint8_t pm = (uint8_t)(v & 0x1FU);
                out->pair_keys.mask = pm;
            } else if (strcmp(key, "pair_hold") == 0) {
                if (v > 255) invalid_pair = true;
                out->pair_keys.hold_sec = (uint8_t)(v & 0xFFU);
            }
        }
        if (kc_js_consume(&js, '}')) {
            kc_js_ws(&js);
            if (js.p != js.end) {
                return false;
            }
            const kc_m7_polling_config_t *rates = &out->base.polling;
            for (unsigned i = 0; i < out->base.dpi.stage_count; ++i) {
                if ((low_x & (1u << i)) || ((seen & (1u << 23)) && lengths[23] <= i) ||
                    (out->base.dpi.xy_independent[i] && (lengths[24] <= i || (low_y & (1u << i)))))
                    invalid |= 1;
            }
            if ((seen & 7u)==7u && lengths[0]>=out->base.dpi.stage_count &&
                out->base.dpi.active_stage[0]<out->base.dpi.stage_count) out->import_groups |= 1;
            if (rates->has_separate) {
                if (((seen>>17)&63u)==63u && lengths[17]>=rates->wired_count &&
                    lengths[20]>=rates->wireless_count && rates->wired_active<rates->wired_count &&
                    rates->wireless_active<rates->wireless_count) out->import_groups |= 2;
            } else if (((seen>>3)&7u)==7u && lengths[3]>=rates->stage_count &&
                       rates->active_stage[0]<rates->stage_count) out->import_groups |= 2;
            if (((seen>>6)&63u)==63u) out->import_groups |= 4;
            out->import_groups |= ((seen>>12)&7u)<<3;
            out->import_groups &= ~invalid;
            out->complete_mapping = buttons == ((1u<<KC_M7_BUTTON_COUNT)-1) && !out->source_mapping_unavailable;
            out->complete_per_key = lengths[25]>=5;
            out->complete_pair = !invalid_pair && ((seen>>15)&3u)==3u;
            for (size_t w = 0U; w < 3U; ++w) {
                if (out->base.dpi.active_stage[w] >= out->base.dpi.stage_count) {
                    out->base.dpi.active_stage[w] = 0U;
                }
                if (out->base.dpi.stage_y[w] >= out->base.dpi.stage_count) {
                    out->base.dpi.stage_y[w] = out->base.dpi.active_stage[w];
                }
                if (out->base.polling.active_stage[w] >= out->base.polling.stage_count) {
                    out->base.polling.active_stage[w] = 0U;
                }
            }
            if (has_format && !saw_sep_poll) {
                out->base.polling.wired_count = out->base.polling.stage_count;
                out->base.polling.wireless_count = out->base.polling.stage_count;
                out->base.polling.wired_active = out->base.polling.active_stage[0];
                out->base.polling.wireless_active = out->base.polling.active_stage[1];
                for (size_t i = 0U; i < KC_M7_MAX_POLL_STAGES; ++i) {
                    out->base.polling.wired_codes[i] = out->base.polling.stage_codes[i];
                    out->base.polling.wireless_codes[i] = out->base.polling.stage_codes[i];
                }
            } else if (has_format) {
                if (out->base.polling.wired_active >= out->base.polling.wired_count) {
                    out->base.polling.wired_active = 0U;
                }
                if (out->base.polling.wireless_active >= out->base.polling.wireless_count) {
                    out->base.polling.wireless_active = 0U;
                }
            }
            return has_format;
        }
        if (!kc_js_consume(&js, ',')) {
            return false;
        }
    }
}

/* ---- Multi-protocol adapters (kc_lite, 8k_nordic, 4k) ---- */

void kc_m7_adapt_req_for_proto(uint8_t *buf, size_t len, kc_mouse_proto_t proto) {
    if (!buf || len == 0U) {
        return;
    }
    if (proto == KC_PROTO_KC_LITE && buf[0] == KEYCHRON_REPORT_ID_INFO) {
        buf[0] = KEYCHRON_REPORT_ID_CMD;
    }
}

void kc_n4k_finalize_pkt(uint8_t pkt[64], uint8_t work_mode) {
    if (!pkt) {
        return;
    }
    if (work_mode == 1U) {
        pkt[0] |= 0x40U;
    } else {
        pkt[0] &= 0xBFU;
    }
    uint32_t sum = 0U;
    for (size_t i = 0U; i < 63U; ++i) {
        sum += pkt[i];
    }
    pkt[63] = (uint8_t)((0xA1U - (sum & 0xFFU)) & 0xFFU);
}

bool kc_n4k_verify_checksum(const uint8_t pkt[64]) {
    if (!pkt) {
        return false;
    }
    uint32_t sum = 0U;
    for (size_t i = 0U; i < 63U; ++i) {
        sum += pkt[i];
    }
    return pkt[63] == (uint8_t)((0xA1U - (sum & 0xFFU)) & 0xFFU);
}

size_t kc_n4k_build_fw_req(uint8_t pkt[64], uint8_t work_mode) {
    if (!pkt) {
        return 0U;
    }
    memset(pkt, 0, 64U);
    pkt[0] = 0U;
    pkt[2] = 0x81U;
    pkt[3] = 0U;
    kc_n4k_finalize_pkt(pkt, work_mode);
    return 64U;
}

bool kc_n4k_parse_fw_resp(const uint8_t pkt[64], char *out_ver, size_t cap) {
    if (!pkt || !out_ver || cap == 0U) {
        return false;
    }
    if (!kc_n4k_verify_checksum(pkt) || (pkt[0] & 0x3FU) != 0U || pkt[3] != 0U) {
        return false;
    }
    snprintf(out_ver, cap, "%u.%u.%u",
             (unsigned)pkt[9], (unsigned)((pkt[8] >> 4U) & 0x0FU), (unsigned)(pkt[8] & 0x0FU));
    return true;
}

size_t kc_n4k_build_save_req(uint8_t pkt[64], uint8_t work_mode) {
    if (!pkt) {
        return 0U;
    }
    memset(pkt, 0, 64U);
    pkt[0] = 10U;
    pkt[2] = 0x81U;
    pkt[3] = 1U;
    kc_n4k_finalize_pkt(pkt, work_mode);
    return 64U;
}

size_t kc_n4k_build_power_req(uint8_t pkt[64], uint8_t work_mode) {
    if (!pkt) {
        return 0U;
    }
    memset(pkt, 0, 64U);
    pkt[0] = 1U;
    pkt[2] = 0x81U;
    pkt[3] = 1U;
    kc_n4k_finalize_pkt(pkt, work_mode);
    return 64U;
}

bool kc_4k_parse_power_resp(const uint8_t pkt[64],
                            uint8_t *out_pct,
                            bool *out_chg,
                            uint8_t *out_prof,
                            uint8_t *out_rate_max) {
    if (!pkt || !kc_n4k_verify_checksum(pkt)) {
        return false;
    }
    if ((pkt[0] & 0x3FU) != 1U || pkt[3] != 1U) {
        return false;
    }
    uint8_t pct = pkt[6];
    if (pct > 100U) {
        pct = 100U;
    }
    if (out_chg) *out_chg = (pkt[5] == 1U || pkt[5] == 2U);
    if (out_pct) *out_pct = pct;
    if (out_prof) *out_prof = (pkt[7] < KC_M7_MAX_PROFILES) ? pkt[7] : 0U;
    if (out_rate_max) *out_rate_max = pkt[10];
    return true;
}

size_t kc_4k_build_recv_req(uint8_t pkt[64]) {
    if (!pkt) {
        return 0U;
    }
    memset(pkt, 0, 64U);
    pkt[0] = 64U;
    pkt[2] = 0x81U;
    pkt[3] = 0U;
    kc_n4k_finalize_pkt(pkt, 1U);
    return 64U;
}

bool kc_4k_parse_recv_resp(const uint8_t pkt[64], uint16_t *out_pid, bool *out_conn) {
    if (!pkt || !kc_n4k_verify_checksum(pkt)) {
        return false;
    }
    if (pkt[0] != 64U || pkt[3] != 0U) {
        return false;
    }
    uint16_t raw_id = (uint16_t)(((uint16_t)pkt[5] << 8U) | pkt[4]);
    uint16_t mapped = raw_id;
    switch (raw_id) {
        case 0x0624U: mapped = 0xD046U; break; /* M6 4K */
        case 0x0622U: mapped = 0xD041U; break; /* M3 mini 4K Metal */
        case 0x0623U: mapped = 0xD045U; break; /* M3 / M2 4K */
        case 0x0620U: mapped = 0xD037U; break; /* M3 mini 4K */
        case 0x0621U: mapped = 0xD040U; break; /* M4 4K */
        case 0x07A0U: mapped = 0xD03CU; break; /* M3 4K */
        default: break;
    }
    if (out_pid) *out_pid = mapped;
    if (out_conn) *out_conn = (pkt[6] == 1U);
    return true;
}

size_t kc_4k_build_base_get_req(uint8_t pkt[64], uint8_t work_mode) {
    if (!pkt) {
        return 0U;
    }
    memset(pkt, 0, 64U);
    pkt[0] = 4U;
    pkt[2] = 0x81U;
    pkt[3] = 1U;
    kc_n4k_finalize_pkt(pkt, work_mode);
    return 64U;
}

bool kc_4k_parse_base_resp(const uint8_t pkt[64], kc_m7_base_config_t *out) {
    if (!pkt || !out || !kc_n4k_verify_checksum(pkt)) {
        return false;
    }
    if ((pkt[0] & 0x3FU) != 4U || pkt[3] != 1U) {
        return false;
    }
    out->profile_count = KC_M7_MAX_PROFILES;
    out->sensor.angle_snap = (pkt[4] & 0x01U) != 0U;
    out->sensor.ripple = ((pkt[4] >> 4U) & 0x01U) != 0U;
    out->sensor.motion_sync = ((pkt[4] >> 5U) & 0x01U) != 0U;
    out->sensor.scroll_reverse = ((pkt[4] >> 7U) & 0x01U) != 0U;
    out->sensor.lod = (pkt[43] >= 1U && pkt[43] <= 3U) ? pkt[43] : KC_M7_LOD_1_0_MM;
    out->sensor.fps20k = false;
    out->sensor.angle = 0;

    uint8_t rate_lvl = (pkt[5] > 1U) ? (uint8_t)(pkt[5] - 1U) : 0U;
    if (rate_lvl >= 6U) {
        rate_lvl = 5U;
    }
    out->polling.stage_count = 5U;
    for (uint8_t i = 0U; i < 6U; ++i) {
        out->polling.stage_codes[i] = i;
        out->polling.wired_codes[i] = i;
        out->polling.wireless_codes[i] = i;
    }
    for (size_t w = 0U; w < 3U; ++w) {
        out->polling.active_stage[w] = rate_lvl;
    }
    out->polling.has_separate = false;
    out->polling.wired_count = out->polling.stage_count;
    out->polling.wireless_count = out->polling.stage_count;
    out->polling.wired_active = rate_lvl;
    out->polling.wireless_active = rate_lvl;

    size_t dpi_cnt = kc_m7_popcount_u8(pkt[6]);
    if (dpi_cnt < 1U) dpi_cnt = 1U;
    if (dpi_cnt > KC_M7_MAX_DPI_STAGES) dpi_cnt = KC_M7_MAX_DPI_STAGES;
    out->dpi.stage_count = (uint8_t)dpi_cnt;
    uint8_t dpi_act = (pkt[7] < out->dpi.stage_count) ? pkt[7] : 0U;
    for (size_t w = 0U; w < 3U; ++w) {
        out->dpi.active_stage[w] = dpi_act;
        out->dpi.stage_y[w] = dpi_act;
    }
    for (size_t i = 0U; i < KC_M7_MAX_DPI_STAGES; ++i) {
        size_t off = 8U + 4U * i;
        uint16_t vx = (uint16_t)(((uint16_t)pkt[off + 1U] << 8U) | pkt[off]);
        uint16_t vy = (uint16_t)(((uint16_t)pkt[off + 3U] << 8U) | pkt[off + 2U]);
        if (vx == 0U) vx = 800U;
        if (vy == 0U) vy = vx;
        out->dpi.values[i] = vx;
        out->dpi.values_y[i] = vy;
        out->dpi.xy_independent[i] = (vx != vy);
    }
    out->dpi.max_dpi = 26000U;
    out->dpi.step_dpi = 50U;

    uint16_t sleep_sec = (uint16_t)(((uint16_t)pkt[53] << 8U) | pkt[52]);
    uint32_t sleep_min = (sleep_sec > 0U) ? ((uint32_t)(sleep_sec + 59U) / 60U) : 10U;
    if (sleep_min > 255U) sleep_min = 255U;
    out->sleep_minutes = (uint8_t)sleep_min;
    out->debounce_ms = pkt[54];
    return true;
}

size_t kc_4k_build_base_set_req(uint8_t pkt[64], uint8_t work_mode, const kc_m7_base_config_t *cfg) {
    if (!pkt || !cfg) {
        return 0U;
    }
    memset(pkt, 0, 64U);
    uint8_t wm = (work_mode < 3U) ? work_mode : 0U;
    uint8_t feat = 0U;
    if (cfg->sensor.angle_snap) feat |= (uint8_t)(1U << 0U);
    if (cfg->sensor.ripple) feat |= (uint8_t)(1U << 4U);
    if (cfg->sensor.motion_sync) feat |= (uint8_t)(1U << 5U);
    if (cfg->sensor.scroll_reverse) feat |= (uint8_t)(1U << 7U);

    pkt[0] = 4U;
    pkt[2] = 0xB5U;
    pkt[3] = 2U;
    pkt[4] = feat;
    uint8_t r = cfg->polling.active_stage[wm];
    pkt[5] = (r > 0U) ? (uint8_t)(r + 1U) : 0U;
    uint8_t dc = (cfg->dpi.stage_count >= 1U && cfg->dpi.stage_count <= 5U) ? cfg->dpi.stage_count : 5U;
    pkt[6] = (uint8_t)((1U << dc) - 1U);
    pkt[7] = (cfg->dpi.active_stage[wm] < dc) ? cfg->dpi.active_stage[wm] : 0U;

    for (size_t i = 0U; i < KC_M7_MAX_DPI_STAGES; ++i) {
        uint16_t vx = cfg->dpi.values[i] ? cfg->dpi.values[i] : 800U;
        uint16_t vy = cfg->dpi.xy_independent[i] && cfg->dpi.values_y[i] ? cfg->dpi.values_y[i] : vx;
        size_t off = 8U + 4U * i;
        pkt[off] = (uint8_t)(vx & 0xFFU);
        pkt[off + 1U] = (uint8_t)(vx >> 8U);
        pkt[off + 2U] = (uint8_t)(vy & 0xFFU);
        pkt[off + 3U] = (uint8_t)(vy >> 8U);
    }

    pkt[43] = cfg->sensor.lod ? cfg->sensor.lod : KC_M7_LOD_1_0_MM;
    uint16_t sleep_sec = (uint16_t)((cfg->sleep_minutes ? (uint32_t)cfg->sleep_minutes : 10U) * 60U);
    pkt[50] = (uint8_t)(sleep_sec & 0xFFU);
    pkt[51] = (uint8_t)(sleep_sec >> 8U);
    pkt[52] = (uint8_t)(sleep_sec & 0xFFU);
    pkt[53] = (uint8_t)(sleep_sec >> 8U);
    pkt[54] = cfg->debounce_ms;

    kc_n4k_finalize_pkt(pkt, work_mode);
    return 64U;
}

bool kc_nordic_parse_power_resp(const uint8_t pkt[64],
                                uint16_t *out_vid,
                                uint16_t *out_pid,
                                bool *out_conn,
                                uint8_t *out_pct,
                                bool *out_chg,
                                uint8_t *out_prof,
                                uint8_t *out_dpi_idx,
                                uint16_t *out_dpi_x,
                                uint8_t *out_rate_max) {
    if (!pkt || !kc_n4k_verify_checksum(pkt)) {
        return false;
    }
    if ((pkt[0] & 0x3FU) != 1U || pkt[3] != 1U) {
        return false;
    }
    uint8_t pct = pkt[11];
    if (pct > 100U) {
        pct = 100U;
    }
    if (out_conn) *out_conn = (pkt[4] != 0U);
    if (out_rate_max) *out_rate_max = pkt[5];
    if (out_vid) *out_vid = (uint16_t)(((uint16_t)pkt[7] << 8U) | pkt[6]);
    if (out_pid) *out_pid = (uint16_t)(((uint16_t)pkt[9] << 8U) | pkt[8]);
    if (out_chg) *out_chg = (pkt[10] == 1U || pkt[10] == 2U);
    if (out_pct) *out_pct = pct;
    if (out_prof) *out_prof = (pkt[12] < KC_M7_MAX_PROFILES) ? pkt[12] : 0U;
    if (out_dpi_idx) *out_dpi_idx = pkt[13];
    if (out_dpi_x) *out_dpi_x = (uint16_t)(((uint16_t)pkt[15] << 8U) | pkt[14]);
    return true;
}

size_t kc_nordic_build_sensor_get_req(uint8_t pkt[64], uint8_t work_mode) {
    if (!pkt) {
        return 0U;
    }
    memset(pkt, 0, 64U);
    pkt[0] = 4U;
    pkt[2] = 0x81U;
    pkt[3] = 1U;
    kc_n4k_finalize_pkt(pkt, work_mode);
    return 64U;
}

bool kc_nordic_parse_sensor_resp(const uint8_t pkt[64], kc_m7_base_config_t *io_cfg) {
    if (!pkt || !io_cfg || !kc_n4k_verify_checksum(pkt)) {
        return false;
    }
    if ((pkt[0] & 0x3FU) != 4U || pkt[3] != 1U) {
        return false;
    }
    const uint8_t *ut = pkt + 4;
    io_cfg->sensor.angle_snap = ut[0] != 0U;
    io_cfg->sensor.ripple = ut[1] != 0U;
    io_cfg->sensor.motion_sync = ut[2] != 0U;
    io_cfg->sensor.fps20k = ut[4] != 0U;
    io_cfg->sensor.lod = (ut[7] == 0U) ? (uint8_t)KC_M7_LOD_0_7_MM : ut[7];
    int ang = (ut[8] >= 128U) ? ((int)ut[8] - 256) : (int)ut[8];
    if (ang < -90) ang = -90;
    if (ang > 90) ang = 90;
    io_cfg->sensor.angle = (int8_t)ang;

    size_t cnt = kc_m7_popcount_u8(ut[10]);
    if (cnt < 1U) cnt = 1U;
    if (cnt > KC_M7_MAX_DPI_STAGES) cnt = KC_M7_MAX_DPI_STAGES;
    io_cfg->dpi.stage_count = (uint8_t)cnt;
    uint8_t act = (ut[9] < io_cfg->dpi.stage_count) ? ut[9] : 0U;
    for (size_t w = 0U; w < 3U; ++w) {
        io_cfg->dpi.active_stage[w] = act;
        io_cfg->dpi.stage_y[w] = act;
    }
    for (size_t i = 0U; i < KC_M7_MAX_DPI_STAGES; ++i) {
        size_t off = 11U + 4U * i;
        uint16_t vx = (uint16_t)(((uint16_t)ut[off + 1U] << 8U) | ut[off]);
        uint16_t vy = (uint16_t)(((uint16_t)ut[off + 3U] << 8U) | ut[off + 2U]);
        if (vx == 0U) vx = 800U;
        if (vy == 0U) vy = vx;
        io_cfg->dpi.values[i] = vx;
        io_cfg->dpi.values_y[i] = vy;
        io_cfg->dpi.xy_independent[i] = (vx != vy);
    }
    io_cfg->dpi.max_dpi = 30000U;
    io_cfg->dpi.step_dpi = 50U;
    return true;
}

size_t kc_nordic_build_sensor_set_req(uint8_t pkt[64], uint8_t work_mode, const kc_m7_base_config_t *cfg) {
    if (!pkt || !cfg) {
        return 0U;
    }
    memset(pkt, 0, 64U);
    uint8_t wm = (work_mode < 3U) ? work_mode : 0U;
    uint8_t dc = (cfg->dpi.stage_count >= 1U && cfg->dpi.stage_count <= 5U) ? cfg->dpi.stage_count : 5U;
    pkt[0] = 4U;
    pkt[2] = 0xBCU;
    pkt[3] = 2U;
    pkt[4] = cfg->sensor.angle_snap ? 1U : 0U;
    pkt[5] = cfg->sensor.ripple ? 1U : 0U;
    pkt[6] = cfg->sensor.motion_sync ? 1U : 0U;
    pkt[7] = 0U;
    pkt[8] = cfg->sensor.fps20k ? 1U : 0U;
    pkt[9] = 0U;
    pkt[10] = 0U;
    pkt[11] = (cfg->sensor.lod == KC_M7_LOD_0_7_MM) ? 0U : cfg->sensor.lod;
    pkt[12] = (uint8_t)((int)cfg->sensor.angle & 0xFF);
    pkt[13] = (cfg->dpi.active_stage[wm] < dc) ? cfg->dpi.active_stage[wm] : 0U;
    pkt[14] = (uint8_t)((1U << dc) - 1U);
    for (size_t i = 0U; i < KC_M7_MAX_DPI_STAGES; ++i) {
        uint16_t vx = cfg->dpi.values[i] ? cfg->dpi.values[i] : 800U;
        uint16_t vy = cfg->dpi.xy_independent[i] && cfg->dpi.values_y[i] ? cfg->dpi.values_y[i] : vx;
        size_t off = 15U + 4U * i;
        pkt[off] = (uint8_t)(vx & 0xFFU);
        pkt[off + 1U] = (uint8_t)(vx >> 8U);
        pkt[off + 2U] = (uint8_t)(vy & 0xFFU);
        pkt[off + 3U] = (uint8_t)(vy >> 8U);
    }
    kc_n4k_finalize_pkt(pkt, work_mode);
    return 64U;
}

size_t kc_nordic_build_system_get_req(uint8_t pkt[64], uint8_t work_mode) {
    if (!pkt) {
        return 0U;
    }
    memset(pkt, 0, 64U);
    pkt[0] = 4U;
    pkt[2] = 0x83U;
    pkt[3] = 3U;
    kc_n4k_finalize_pkt(pkt, work_mode);
    return 64U;
}

bool kc_nordic_parse_system_resp(const uint8_t pkt[64], bool sep_rates, kc_m7_base_config_t *io_cfg) {
    if (!pkt || !io_cfg || !kc_n4k_verify_checksum(pkt)) {
        return false;
    }
    if ((pkt[0] & 0x3FU) != 4U || pkt[3] != 3U) {
        return false;
    }
    const uint8_t *ut = pkt + 4;
    uint16_t sleep_sec = (uint16_t)(((uint16_t)ut[1] << 8U) | ut[0]);
    uint32_t sleep_min = (sleep_sec > 0U) ? ((uint32_t)(sleep_sec + 59U) / 60U) : 10U;
    if (sleep_min > 255U) sleep_min = 255U;
    io_cfg->sleep_minutes = (uint8_t)sleep_min;
    io_cfg->debounce_ms = ut[5];
    io_cfg->sensor.scroll_reverse = (ut[10] != 0U);

    io_cfg->polling.has_separate = sep_rates;
    uint8_t w_cnt = (uint8_t)kc_m7_popcount_u8(ut[16]);
    if (w_cnt < 1U) w_cnt = 1U;
    if (w_cnt > KC_M7_MAX_POLL_STAGES) w_cnt = KC_M7_MAX_POLL_STAGES;
    io_cfg->polling.wired_count = w_cnt;
    io_cfg->polling.wired_active = (ut[4] < w_cnt) ? ut[4] : 0U;
    for (size_t i = 0U; i < 6U; ++i) {
        uint8_t v = ut[17U + i];
        io_cfg->polling.wired_codes[i] = (v > 0U) ? (uint8_t)(v - 1U) : 0U;
    }

    uint8_t wl_cnt = (uint8_t)kc_m7_popcount_u8(ut[25]);
    if (wl_cnt < 1U) wl_cnt = w_cnt;
    if (wl_cnt > KC_M7_MAX_POLL_STAGES) wl_cnt = KC_M7_MAX_POLL_STAGES;
    uint8_t wl_act = sep_rates ? ut[24] : ut[4];
    if (wl_act >= wl_cnt) wl_act = 0U;
    io_cfg->polling.wireless_count = wl_cnt;
    io_cfg->polling.wireless_active = wl_act;
    for (size_t i = 0U; i < 6U; ++i) {
        uint8_t v = sep_rates ? ut[26U + i] : ut[17U + i];
        io_cfg->polling.wireless_codes[i] = (v > 0U) ? (uint8_t)(v - 1U) : 0U;
    }

    bool use_wl = (io_cfg->active_work_mode == 1U && sep_rates);
    io_cfg->polling.stage_count = use_wl ? io_cfg->polling.wireless_count : io_cfg->polling.wired_count;
    io_cfg->polling.active_stage[0] = io_cfg->polling.wired_active;
    io_cfg->polling.active_stage[1] = io_cfg->polling.wireless_active;
    io_cfg->polling.active_stage[2] = io_cfg->polling.wired_active;
    for (size_t i = 0U; i < 6U; ++i) {
        io_cfg->polling.stage_codes[i] = use_wl ? io_cfg->polling.wireless_codes[i]
                                                : io_cfg->polling.wired_codes[i];
    }
    return true;
}

size_t kc_nordic_build_system_set_req(uint8_t pkt[64], uint8_t work_mode, bool sep_rates, const kc_m7_base_config_t *cfg) {
    if (!pkt || !cfg) {
        return 0U;
    }
    memset(pkt, 0, 64U);
    uint8_t wm = (work_mode < 3U) ? work_mode : 0U;
    uint16_t sleep_sec = (uint16_t)((cfg->sleep_minutes ? (uint32_t)cfg->sleep_minutes : 10U) * 60U);
    uint8_t w_cnt = (cfg->polling.wired_count >= 1U && cfg->polling.wired_count <= 6U)
        ? cfg->polling.wired_count : cfg->polling.stage_count;
    if (w_cnt < 1U || w_cnt > 6U) w_cnt = 6U;
    uint8_t wl_cnt = (cfg->polling.wireless_count >= 1U && cfg->polling.wireless_count <= 6U)
        ? cfg->polling.wireless_count : w_cnt;

    pkt[0] = 4U;
    pkt[2] = (uint8_t)(0x80U | (sep_rates ? 32U : 24U));
    pkt[3] = 4U;
    pkt[4] = (uint8_t)(sleep_sec & 0xFFU);
    pkt[5] = (uint8_t)(sleep_sec >> 8U);
    pkt[6] = (uint8_t)(sleep_sec & 0xFFU);
    pkt[7] = (uint8_t)(sleep_sec >> 8U);
    pkt[8] = sep_rates ? cfg->polling.wired_active : cfg->polling.active_stage[wm];
    pkt[9] = cfg->debounce_ms;
    pkt[14] = cfg->sensor.scroll_reverse ? 1U : 0U;
    pkt[20] = (uint8_t)((1U << w_cnt) - 1U);
    for (size_t i = 0U; i < 6U; ++i) {
        uint8_t c = sep_rates ? cfg->polling.wired_codes[i] : cfg->polling.stage_codes[i];
        pkt[21U + i] = (c == 0U) ? 0U : (uint8_t)(c + 1U);
    }
    if (sep_rates) {
        pkt[28] = cfg->polling.wireless_active;
        pkt[29] = (uint8_t)((1U << wl_cnt) - 1U);
        for (size_t i = 0U; i < 6U; ++i) {
            uint8_t c = cfg->polling.wireless_codes[i];
            pkt[30U + i] = (c == 0U) ? 0U : (uint8_t)(c + 1U);
        }
    }
    kc_n4k_finalize_pkt(pkt, work_mode);
    return 64U;
}

size_t kc_n4k_build_profile_set_req(uint8_t pkt[64], uint8_t work_mode, bool is_nordic, uint8_t prof_idx) {
    if (!pkt) {
        return 0U;
    }
    memset(pkt, 0, 64U);
    pkt[0] = 2U;
    pkt[2] = 0x82U;
    pkt[3] = is_nordic ? 2U : 1U;
    pkt[4] = (prof_idx < KC_M7_MAX_PROFILES) ? prof_idx : 0U;
    kc_n4k_finalize_pkt(pkt, work_mode);
    return 64U;
}

size_t kc_n4k_build_reset_req(uint8_t pkt[64], uint8_t work_mode, bool factory_all, uint8_t section_mask, uint8_t sub) {
    if (!pkt) {
        return 0U;
    }
    memset(pkt, 0, 64U);
    pkt[0] = 9U;
    pkt[2] = factory_all ? 0x81U : 0x82U;
    pkt[3] = factory_all ? 0xFFU : section_mask;
    pkt[4] = sub;
    kc_n4k_finalize_pkt(pkt, work_mode);
    return 64U;
}

void kc_m7_macro_pack_init(kc_m7_macro_pack_t *pack) {
    if (!pack) {
        return;
    }
    memset(pack, 0, sizeof(*pack));
}

bool kc_m7_macro_pack_to_json(const kc_m7_macro_pack_t *pack, char *out, size_t cap, size_t *out_len) {
    if (!pack || !out || cap < 64U) {
        return false;
    }
    kc_jbuf_t jb = {out, cap, 0U, false};
    out[0] = '\0';

    kc_jb_raw(&jb, "{\"format\":\"keychron-macro-pack\",\"version\":1");
    if (pack->name[0] != '\0') {
        kc_jb_raw(&jb, ",\"name\":");
        kc_jb_str(&jb, pack->name);
    }
    if (pack->author[0] != '\0') {
        kc_jb_raw(&jb, ",\"author\":");
        kc_jb_str(&jb, pack->author);
    }
    if (pack->description[0] != '\0') {
        kc_jb_raw(&jb, ",\"description\":");
        kc_jb_str(&jb, pack->description);
    }
    kc_jb_raw(&jb, ",\"macros\":[");
    uint8_t cnt = (pack->count <= KC_M7_MAX_MACROS) ? pack->count : KC_M7_MAX_MACROS;
    for (uint8_t i = 0U; i < cnt; ++i) {
        if (i > 0U) kc_jb_raw(&jb, ",");
        kc_jb_write_macro_obj(&jb, &pack->macros[i]);
    }
    kc_jb_raw(&jb, "]}");
    if (jb.overflow) {
        return false;
    }
    if (out_len) {
        *out_len = jb.len;
    }
    return true;
}

bool kc_m7_macro_pack_from_json(const char *json, size_t len, kc_m7_macro_pack_t *out) {
    if (!json || !out || len < 2U) {
        return false;
    }
    kc_m7_macro_pack_init(out);
    kc_jscan_t js = {json, json + len};
    if (!kc_js_consume(&js, '{')) {
        return false;
    }
    if (kc_js_consume(&js, '}')) {
        return false;
    }
    bool has_format = false;
    for (;;) {
        char key[32];
        if (!kc_js_string(&js, key, sizeof(key)) || !kc_js_consume(&js, ':')) {
            return false;
        }
        if (strcmp(key, "format") == 0) {
            char fmt[64];
            if (!kc_js_string(&js, fmt, sizeof(fmt))) return false;
            if (strcmp(fmt, "keychron-macro-pack") != 0) return false;
            has_format = true;
        } else if (strcmp(key, "name") == 0) {
            if (!kc_js_string(&js, out->name, sizeof(out->name))) return false;
        } else if (strcmp(key, "author") == 0) {
            if (!kc_js_string(&js, out->author, sizeof(out->author))) return false;
        } else if (strcmp(key, "description") == 0) {
            if (!kc_js_string(&js, out->description, sizeof(out->description))) return false;
        } else if (strcmp(key, "macros") == 0) {
            if (!kc_js_consume(&js, '[')) return false;
            if (!kc_js_consume(&js, ']')) {
                for (;;) {
                    kc_m7_macro_t tmp;
                    if (!kc_js_parse_macro_obj(&js, &tmp)) return false;
                    if (out->count < KC_M7_MAX_MACROS) {
                        out->macros[out->count++] = tmp;
                    }
                    if (kc_js_consume(&js, ']')) break;
                    if (!kc_js_consume(&js, ',')) return false;
                }
            }
        } else {
            if (!kc_js_skip_value(&js, 1)) return false;
        }
        if (kc_js_consume(&js, '}')) {
            kc_js_ws(&js);
            if (js.p != js.end) return false;
            return has_format;
        }
        if (!kc_js_consume(&js, ',')) {
            return false;
        }
    }
}

bool kc_m7_library_from_json(const char *json, size_t len, kc_m7_macro_library_t *out) {
    if (!json || !out || len < 2U) {
        return false;
    }
    kc_m7_macro_library_init(out);
    kc_jscan_t js = {json, json + len};
    if (!kc_js_consume(&js, '{')) {
        return false;
    }
    if (kc_js_consume(&js, '}')) {
        return false;
    }
    bool has_format = false;
    for (;;) {
        char key[48];
        if (!kc_js_string(&js, key, sizeof(key)) || !kc_js_consume(&js, ':')) {
            return false;
        }
        if (strcmp(key, "format") == 0) {
            char fmt[64];
            if (!kc_js_string(&js, fmt, sizeof(fmt))) return false;
            if (strcmp(fmt, "keychron-m7-8k-library") != 0) return false;
            has_format = true;
        } else if (strcmp(key, "left_click_lock") == 0) {
            uint32_t v = 0U;
            if (!kc_js_u32(&js, &v)) return false;
            out->left_click_lock = (v != 0U);
        } else if (strcmp(key, "profile_names") == 0) {
            if (!kc_js_consume(&js, '[')) return false;
            if (!kc_js_consume(&js, ']')) {
                size_t p = 0U;
                for (;;) {
                    char pname[KC_M7_PROFILE_NAME_CAP];
                    if (!kc_js_string(&js, pname, sizeof(pname))) return false;
                    if (p < KC_M7_MAX_PROFILES && pname[0] != '\0') {
                        snprintf(out->profile_names[p], KC_M7_PROFILE_NAME_CAP, "%s", pname);
                    }
                    p++;
                    if (kc_js_consume(&js, ']')) break;
                    if (!kc_js_consume(&js, ',')) return false;
                }
            }
        } else if (strcmp(key, "macros") == 0) {
            if (!kc_js_consume(&js, '[')) return false;
            if (!kc_js_consume(&js, ']')) {
                for (;;) {
                    kc_m7_macro_t m;
                    if (!kc_js_parse_macro_obj(&js, &m)) return false;
                    if (out->count < KC_M7_MAX_MACROS) {
                        out->macros[out->count++] = m;
                    }
                    if (kc_js_consume(&js, ']')) break;
                    if (!kc_js_consume(&js, ',')) return false;
                }
            }
        } else if (strcmp(key, "assist") == 0) {
            if (!kc_js_consume(&js, '{')) return false;
            if (!kc_js_consume(&js, '}')) {
                for (;;) {
                    char ak[32];
                    if (!kc_js_string(&js, ak, sizeof(ak)) || !kc_js_consume(&js, ':')) return false;
                    if (strcmp(ak, "rules") == 0) {
                        if (!kc_js_consume(&js, '[')) return false;
                        if (!kc_js_consume(&js, ']')) {
                            for (;;) {
                                if (!kc_js_consume(&js, '{')) return false;
                                kc_m7_app_rule_t rule;
                                memset(&rule, 0, sizeof(rule));
                                rule.enabled = true;
                                if (!kc_js_consume(&js, '}')) {
                                    for (;;) {
                                        char rk[24];
                                        if (!kc_js_string(&js, rk, sizeof(rk)) || !kc_js_consume(&js, ':')) {
                                            return false;
                                        }
                                        if (strcmp(rk, "exe") == 0) {
                                            char raw_exe[KC_M7_APP_EXE_CAP];
                                            if (!kc_js_string(&js, raw_exe, sizeof(raw_exe))) return false;
                                            kc_m7_assist_normalize_exe(raw_exe, rule.exe_name, sizeof(rule.exe_name));
                                        } else {
                                            uint32_t rv = 0U;
                                            if (!kc_js_u32(&js, &rv)) {
                                                if (!kc_js_skip_value(&js, 1)) return false;
                                            } else if (strcmp(rk, "profile") == 0) {
                                                rule.profile_index = (rv < KC_M7_MAX_PROFILES) ? (uint8_t)rv : 0U;
                                            } else if (strcmp(rk, "enabled") == 0) {
                                                rule.enabled = (rv != 0U);
                                            }
                                        }
                                        if (kc_js_consume(&js, '}')) break;
                                        if (!kc_js_consume(&js, ',')) return false;
                                    }
                                }
                                if (rule.exe_name[0] != '\0' &&
                                    out->assist.rule_count < KC_M7_MAX_APP_RULES) {
                                    out->assist.rules[out->assist.rule_count++] = rule;
                                }
                                if (kc_js_consume(&js, ']')) break;
                                if (!kc_js_consume(&js, ',')) return false;
                            }
                        }
                    } else {
                        uint32_t av = 0U;
                        if (!kc_js_u32(&js, &av)) {
                            if (!kc_js_skip_value(&js, 1)) return false;
                        } else if (strcmp(ak, "enabled") == 0) {
                            out->assist.enabled = (av != 0U);
                        } else if (strcmp(ak, "default_profile") == 0) {
                            out->assist.default_profile = (av < KC_M7_MAX_PROFILES) ? (uint8_t)av : 0U;
                        } else if (strcmp(ak, "restore_default") == 0) {
                            out->assist.restore_default = (av != 0U);
                        }
                    }
                    if (kc_js_consume(&js, '}')) break;
                    if (!kc_js_consume(&js, ',')) return false;
                }
            }
        } else if (strcmp(key, "scroll_enhance") == 0) {
            if (!kc_js_consume(&js, '{')) return false;
            if (!kc_js_consume(&js, '}')) {
                for (;;) {
                    char sk[32];
                    if (!kc_js_string(&js, sk, sizeof(sk)) || !kc_js_consume(&js, ':')) return false;
                    uint32_t sv = 0U;
                    if (!kc_js_u32(&js, &sv)) {
                        if (!kc_js_skip_value(&js, 1)) return false;
                    } else if (strcmp(sk, "enabled") == 0) {
                        out->scroll_enhance.enabled = (sv != 0U);
                    } else if (strcmp(sk, "speed_x10") == 0) {
                        out->scroll_enhance.speed_x10 = (sv >= 10U && sv <= 50U) ? (uint8_t)sv : 10U;
                    } else if (strcmp(sk, "shift_hscroll") == 0) {
                        out->scroll_enhance.shift_hscroll = (sv != 0U);
                    } else if (strcmp(sk, "sw_scroll_guard") == 0) {
                        out->scroll_enhance.sw_scroll_guard = (sv != 0U);
                    } else if (strcmp(sk, "guard_window_ms") == 0) {
                        out->scroll_enhance.guard_window_ms = (sv >= 50U && sv <= 5000U) ? (uint16_t)sv : 500U;
                    }
                    if (kc_js_consume(&js, '}')) break;
                    if (!kc_js_consume(&js, ',')) return false;
                }
            }
        } else if (strcmp(key, "quick_launch") == 0) {
            if (!kc_js_consume(&js, '[')) return false;
            if (!kc_js_consume(&js, ']')) {
                for (;;) {
                    if (!kc_js_consume(&js, '{')) return false;
                    kc_m7_quick_launch_t ql;
                    memset(&ql, 0, sizeof(ql));
                    if (!kc_js_consume(&js, '}')) {
                        for (;;) {
                            char qk[24];
                            if (!kc_js_string(&js, qk, sizeof(qk)) || !kc_js_consume(&js, ':')) return false;
                            if (strcmp(qk, "name") == 0) {
                                if (!kc_js_string(&js, ql.name, sizeof(ql.name))) return false;
                            } else if (strcmp(qk, "target") == 0) {
                                if (!kc_js_string(&js, ql.target, sizeof(ql.target))) return false;
                            } else if (strcmp(qk, "is_url") == 0) {
                                uint32_t qv = 0U;
                                if (!kc_js_u32(&js, &qv)) return false;
                                ql.is_url = (qv != 0U);
                            } else {
                                if (!kc_js_skip_value(&js, 1)) return false;
                            }
                            if (kc_js_consume(&js, '}')) break;
                            if (!kc_js_consume(&js, ',')) return false;
                        }
                    }
                    if (ql.target[0] != '\0' && out->quick_launch_count < KC_M7_MAX_QUICK_LAUNCH) {
                        out->quick_launch[out->quick_launch_count++] = ql;
                    }
                    if (kc_js_consume(&js, ']')) break;
                    if (!kc_js_consume(&js, ',')) return false;
                }
            }
        } else {
            if (!kc_js_skip_value(&js, 1)) return false;
        }
        if (kc_js_consume(&js, '}')) {
            kc_js_ws(&js);
            return has_format && (js.p == js.end);
        }
        if (!kc_js_consume(&js, ',')) {
            return false;
        }
    }
}

typedef struct kc_dpi_knot {
    double pos;
    double dpi;
} kc_dpi_knot_t;

static size_t kc_dpi_build_knots(uint16_t min_dpi, uint16_t max_dpi, kc_dpi_knot_t knots[5]) {
    if (max_dpi <= 4000U) {
        knots[0] = (kc_dpi_knot_t){0.0, (double)min_dpi};
        knots[1] = (kc_dpi_knot_t){(double)KC_M7_DPI_SLIDER_MAX, (double)max_dpi};
        return 2U;
    }
    if (max_dpi <= 10000U) {
        knots[0] = (kc_dpi_knot_t){0.0, (double)min_dpi};
        knots[1] = (kc_dpi_knot_t){450.0, 1600.0};
        knots[2] = (kc_dpi_knot_t){750.0, 4000.0};
        knots[3] = (kc_dpi_knot_t){(double)KC_M7_DPI_SLIDER_MAX, (double)max_dpi};
        return 4U;
    }
    knots[0] = (kc_dpi_knot_t){0.0, (double)min_dpi};
    knots[1] = (kc_dpi_knot_t){350.0, 1600.0};
    knots[2] = (kc_dpi_knot_t){650.0, 4000.0};
    knots[3] = (kc_dpi_knot_t){850.0, 10000.0};
    knots[4] = (kc_dpi_knot_t){(double)KC_M7_DPI_SLIDER_MAX, (double)max_dpi};
    return 5U;
}

uint16_t kc_m7_dpi_to_slider(uint16_t dpi, uint16_t min_dpi, uint16_t max_dpi) {
    if (min_dpi == 0U) min_dpi = 50U;
    if (min_dpi > 65485U) min_dpi = 65485U;
    if (max_dpi < (uint16_t)(min_dpi + 50U)) max_dpi = (uint16_t)(min_dpi + 50U);
    if (dpi <= min_dpi) return 0U;
    if (dpi >= max_dpi) return (uint16_t)KC_M7_DPI_SLIDER_MAX;

    kc_dpi_knot_t knots[5];
    size_t n = kc_dpi_build_knots(min_dpi, max_dpi, knots);
    double d = (double)dpi;
    for (size_t i = 0U; i + 1U < n; ++i) {
        if (d <= knots[i + 1U].dpi) {
            double span_d = knots[i + 1U].dpi - knots[i].dpi;
            double t = (span_d > 0.0) ? ((d - knots[i].dpi) / span_d) : 0.0;
            double p = knots[i].pos + t * (knots[i + 1U].pos - knots[i].pos);
            if (p < 0.0) p = 0.0;
            if (p > (double)KC_M7_DPI_SLIDER_MAX) p = (double)KC_M7_DPI_SLIDER_MAX;
            return (uint16_t)(p + 0.5);
        }
    }
    return (uint16_t)KC_M7_DPI_SLIDER_MAX;
}

uint16_t kc_m7_slider_to_dpi(uint16_t pos, uint16_t min_dpi, uint16_t max_dpi, uint16_t step_dpi) {
    if (min_dpi == 0U) min_dpi = 50U;
    if (min_dpi > 65485U) min_dpi = 65485U;
    if (max_dpi < (uint16_t)(min_dpi + 50U)) max_dpi = (uint16_t)(min_dpi + 50U);
    if (step_dpi == 0U) step_dpi = 50U;
    if (pos == 0U) return min_dpi;
    if (pos >= KC_M7_DPI_SLIDER_MAX) return max_dpi;

    kc_dpi_knot_t knots[5];
    size_t n = kc_dpi_build_knots(min_dpi, max_dpi, knots);
    double p = (double)pos;
    double raw = (double)max_dpi;
    for (size_t i = 0U; i + 1U < n; ++i) {
        if (p <= knots[i + 1U].pos) {
            double span_p = knots[i + 1U].pos - knots[i].pos;
            double t = (span_p > 0.0) ? ((p - knots[i].pos) / span_p) : 0.0;
            raw = knots[i].dpi + t * (knots[i + 1U].dpi - knots[i].dpi);
            break;
        }
    }
    uint32_t s = (uint32_t)step_dpi;
    uint32_t rounded = (uint32_t)(((raw + (double)s * 0.5) / (double)s)) * s;
    if (rounded < (uint32_t)min_dpi) rounded = (uint32_t)min_dpi;
    if (rounded > (uint32_t)max_dpi) rounded = (uint32_t)max_dpi;
    return (uint16_t)rounded;
}

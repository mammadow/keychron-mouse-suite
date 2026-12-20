#include "gui_state.h"

#include <commdlg.h>
#include <math.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif

#define KC_WAV_RATE     22050U
#define KC_WAV_SAMPLES  1100U
#define KC_WAV_BYTES    (44U + KC_WAV_SAMPLES * 2U)

static uint8_t s_switch_wavs[4][KC_WAV_BYTES];
static bool s_wavs_built = false;

static const wchar_t *const k_typing_texts[3] = {
    L"Keychron precision engineering pairs an 8000 Hz wireless polling link with ultra-low click debounce for crisp response.",
    L"Clean mouse crosshair placement and smooth controlled flicks beat panicked micro-corrections in every competitive round.",
    L"int main(void) { uint32_t crc = 0xEDB88320U; return (crc != 0U) ? 0 : 1; }"
};

static int s_typ_mode = 0;
static ULONGLONG s_typ_start_ms = 0ULL;
static int s_typ_wpm = 0;
static int s_typ_acc = 100;
static int s_typ_errs = 0;

static HWND kc_t8(kc_gui_app_t *app, int id) {
    return GetDlgItem(app->tab_pages[7], id);
}

static HWND kc_mk8(HWND parent, HINSTANCE hi, HFONT font,
                   const wchar_t *cls, const wchar_t *txt, DWORD style, int id) {
    HWND w = CreateWindowExW(0, cls, txt, WS_CHILD | WS_VISIBLE | style,
                             0, 0, 10, 10, parent, (HMENU)(INT_PTR)id, hi, NULL);
    if (w && font) {
        SendMessageW(w, WM_SETFONT, (WPARAM)font, TRUE);
    }
    return w;
}

static void kc_t8_build_wav_samples(void) {
    if (s_wavs_built) return;
    s_wavs_built = true;

    for (int sch = 0; sch < 4; ++sch) {
        uint8_t *w = s_switch_wavs[sch];
        uint32_t data_sz = KC_WAV_SAMPLES * 2U;
        uint32_t riff_sz = 36U + data_sz;
        memcpy(w, "RIFF", 4);
        memcpy(w + 4, &riff_sz, 4);
        memcpy(w + 8, "WAVEfmt ", 8);
        uint32_t fmt_sz = 16U;
        uint16_t pcm = 1U, ch = 1U, align = 2U, bps = 16U;
        uint32_t rate = KC_WAV_RATE, brate = KC_WAV_RATE * 2U;
        memcpy(w + 16, &fmt_sz, 4);
        memcpy(w + 20, &pcm, 2);
        memcpy(w + 22, &ch, 2);
        memcpy(w + 24, &rate, 4);
        memcpy(w + 28, &brate, 4);
        memcpy(w + 32, &align, 2);
        memcpy(w + 34, &bps, 2);
        memcpy(w + 36, "data", 4);
        memcpy(w + 40, &data_sz, 4);

        for (uint32_t i = 0U; i < KC_WAV_SAMPLES; ++i) {
            double t = (double)i / (double)KC_WAV_RATE;
            double v = 0.0;
            if (sch == 0) {
                v = 0.65 * sin(2.0 * 3.14159 * 2550.0 * t) * exp(-t * 170.0) +
                    0.35 * sin(2.0 * 3.14159 * 640.0 * t) * exp(-t * 85.0);
            } else if (sch == 1) {
                v = 0.55 * sin(2.0 * 3.14159 * 1180.0 * t) * exp(-t * 130.0) +
                    0.45 * sin(2.0 * 3.14159 * 390.0 * t) * exp(-t * 95.0);
            } else if (sch == 2) {
                v = 0.78 * sin(2.0 * 3.14159 * 270.0 * t) * exp(-t * 75.0) +
                    0.22 * sin(2.0 * 3.14159 * 880.0 * t) * exp(-t * 160.0);
            } else {
                v = 0.72 * sin(2.0 * 3.14159 * 3200.0 * t) * exp(-t * 190.0) +
                    0.28 * sin(2.0 * 3.14159 * 1450.0 * t) * exp(-t * 110.0);
            }
            int32_t s16 = (int32_t)(v * 24000.0);
            if (s16 > 32767) s16 = 32767;
            if (s16 < -32768) s16 = -32768;
            int16_t sv = (int16_t)s16;
            memcpy(w + 44U + i * 2U, &sv, 2);
        }
    }
}

void kc_gui_tools_stop_sound(void) {
    PlaySoundW(NULL, NULL, 0);
}

void kc_gui_tools_on_global_key(kc_gui_app_t *app, WPARAM vk) {
    (void)vk;
    if (!app || !app->tools_sound_enabled) return;
    kc_t8_build_wav_samples();
    if (app->tools_sound_scheme == 4 && app->tools_custom_wav[0]) {
        PlaySoundW(app->tools_custom_wav, NULL, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
    } else {
        int idx = (app->tools_sound_scheme >= 0 && app->tools_sound_scheme < 4) ? app->tools_sound_scheme : 0;
        PlaySoundW((LPCWSTR)(const void *)s_switch_wavs[idx], NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    }
}

static void kc_t8_recompute_typing(kc_gui_app_t *app) {
    wchar_t typed[512] = L"";
    GetWindowTextW(kc_t8(app, IDC_TLS_TYP_INPUT), typed, 512);
    const wchar_t *target = k_typing_texts[s_typ_mode];
    size_t n_typed = wcslen(typed);
    size_t n_target = wcslen(target);

    if (n_typed == 0U) {
        s_typ_start_ms = 0ULL;
        s_typ_wpm = 0;
        s_typ_acc = 100;
        s_typ_errs = 0;
    } else {
        if (s_typ_start_ms == 0ULL) {
            s_typ_start_ms = GetTickCount64();
        }
        int errs = 0;
        int ok_cnt = 0;
        size_t cmp = (n_typed < n_target) ? n_typed : n_target;
        for (size_t i = 0U; i < cmp; ++i) {
            if (typed[i] == target[i]) ok_cnt++;
            else errs++;
        }
        if (n_typed > n_target) errs += (int)(n_typed - n_target);
        s_typ_errs = errs;
        s_typ_acc = (int)((ok_cnt * 100) / (int)n_typed);
        ULONGLONG elapsed = GetTickCount64() - s_typ_start_ms;
        if (elapsed < 400ULL) elapsed = 400ULL;
        double mins = (double)elapsed / 60000.0;
        s_typ_wpm = (int)((((double)ok_cnt / 5.0) / mins) + 0.5);
    }

    wchar_t st[160];
    _snwprintf(st, 160, L"Speed: %d WPM  |  Accuracy: %d%%  |  Errors: %d  |  Progress: %u / %u",
               s_typ_wpm, s_typ_acc, s_typ_errs, (unsigned)n_typed, (unsigned)n_target);
    st[159] = L'\0';
    SetWindowTextW(kc_t8(app, IDC_TLS_TYP_STATS), st);
    InvalidateRect(kc_t8(app, IDC_TLS_TYP_PROMPT), NULL, FALSE);
}

bool kc_gui_tools_create_page(kc_gui_app_t *app) {
    HWND p7 = app->tab_pages[7];
    HINSTANCE hi = app->hinst;
    HFONT fui = app->font_ui;
    HFONT fb = app->font_bold;

    app->page_card_count[7] = 3;
    wcsncpy(app->page_cards[7][0].title, L"Sound Lab", 95);
    app->page_cards[7][0].title[95] = L'\0';
    wcsncpy(app->page_cards[7][0].subtitle, L"Acoustic Feedback", 63);
    app->page_cards[7][0].subtitle[63] = L'\0';

    wcsncpy(app->page_cards[7][1].title, L"Device Diagnostics", 95);
    app->page_cards[7][1].title[95] = L'\0';
    wcsncpy(app->page_cards[7][1].subtitle, L"Firmware & Shortcuts", 63);
    app->page_cards[7][1].subtitle[63] = L'\0';

    wcsncpy(app->page_cards[7][2].title, L"Typing Speed Test", 95);
    app->page_cards[7][2].title[95] = L'\0';
    wcsncpy(app->page_cards[7][2].subtitle, L"Live WPM & Accuracy", 63);
    app->page_cards[7][2].subtitle[63] = L'\0';

    kc_theme_attach_button(kc_mk8(p7, hi, fui, L"BUTTON", L"Diagnostics", BS_OWNERDRAW | WS_TABSTOP, IDC_SEG_T8_DIAG), app, KC_BTN_SEG);
    kc_theme_attach_button(kc_mk8(p7, hi, fui, L"BUTTON", L"Typing Test", BS_OWNERDRAW | WS_TABSTOP, IDC_SEG_T8_TYPE), app, KC_BTN_SEG);
    kc_theme_attach_button(kc_mk8(p7, hi, fui, L"BUTTON", L"Sound Lab", BS_OWNERDRAW | WS_TABSTOP, IDC_SEG_T8_SND), app, KC_BTN_SEG);

    /* Card 0: Sound Lab */
    kc_theme_attach_toggle(kc_mk8(p7, hi, fui, L"BUTTON", L"Enable Keypress Acoustic Feedback",
                                  BS_AUTOCHECKBOX | WS_TABSTOP, IDC_TLS_SND_ENABLE), app);
    kc_mk8(p7, hi, fui, L"STATIC", L"Switch Profile:", SS_LEFT, IDC_TLS_SND_SCHEME_LBL);
    HWND scb = kc_mk8(p7, hi, fui, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, IDC_TLS_SND_SCHEME);
    SendMessageW(scb, CB_ADDSTRING, 0, (LPARAM)L"Blue Clicky (2.5kHz Crisp)");
    SendMessageW(scb, CB_ADDSTRING, 0, (LPARAM)L"Brown Tactile (Medium Bump)");
    SendMessageW(scb, CB_ADDSTRING, 0, (LPARAM)L"Linear Creamy (Deep Thock)");
    SendMessageW(scb, CB_ADDSTRING, 0, (LPARAM)L"Classic Typewriter (Sharp)");
    SendMessageW(scb, CB_ADDSTRING, 0, (LPARAM)L"Custom .WAV File");
    SendMessageW(scb, CB_SETCURSEL, 0, 0);
    kc_theme_attach_combo(scb, app);

    kc_theme_attach_button(kc_mk8(p7, hi, fb, L"BUTTON", L"Test Sound", BS_OWNERDRAW | WS_TABSTOP, IDC_TLS_SND_TEST),
                           app, KC_BTN_TONAL);
    kc_theme_attach_button(kc_mk8(p7, hi, fui, L"BUTTON", L"Load Custom WAV...", BS_OWNERDRAW | WS_TABSTOP, IDC_TLS_SND_CUSTOM),
                           app, KC_BTN_SECONDARY);
    kc_mk8(p7, hi, app->font_small, L"STATIC",
           L"Synthesizes low-latency switch audio on keypress across the suite or test box.",
           SS_LEFT | SS_NOPREFIX, IDC_TLS_SND_INFO);

    /* Card 1: Device Doctor */
    kc_mk8(p7, hi, fui, L"STATIC", L"", SS_OWNERDRAW, IDC_TLS_DOC_PREVIEW);
    kc_mk8(p7, hi, fui, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, IDC_TLS_DOC_SUMMARY);
    kc_theme_attach_button(kc_mk8(p7, hi, fui, L"BUTTON", L"Live Hz && Click Tester", BS_OWNERDRAW | WS_TABSTOP, IDC_TLS_DOC_HZ),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk8(p7, hi, fui, L"BUTTON", L"Battery History Log", BS_OWNERDRAW | WS_TABSTOP, IDC_TLS_DOC_BATT),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk8(p7, hi, fui, L"BUTTON", L"Dynamic DPI Curve", BS_OWNERDRAW | WS_TABSTOP, IDC_TLS_DOC_DYNDPI),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk8(p7, hi, fui, L"BUTTON", L"Game Presets (DPI)", BS_OWNERDRAW | WS_TABSTOP, IDC_TLS_DOC_PRESETS),
                           app, KC_BTN_SUBTLE);

    /* Card 2: Typing Speed Test */
    HWND mcb = kc_mk8(p7, hi, fui, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, IDC_TLS_TYP_MODE);
    SendMessageW(mcb, CB_ADDSTRING, 0, (LPARAM)L"Hardware & Wireless");
    SendMessageW(mcb, CB_ADDSTRING, 0, (LPARAM)L"FPS Aim Discipline");
    SendMessageW(mcb, CB_ADDSTRING, 0, (LPARAM)L"C Code Snippet");
    SendMessageW(mcb, CB_SETCURSEL, 0, 0);
    kc_theme_attach_combo(mcb, app);

    kc_theme_attach_button(kc_mk8(p7, hi, fui, L"BUTTON", L"Restart Test", BS_OWNERDRAW | WS_TABSTOP, IDC_TLS_TYP_RESTART),
                           app, KC_BTN_SECONDARY);
    kc_mk8(p7, hi, fb, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, IDC_TLS_TYP_STATS);
    kc_mk8(p7, hi, fui, L"STATIC", L"", SS_OWNERDRAW, IDC_TLS_TYP_PROMPT);
    HWND inp = kc_mk8(p7, hi, fui, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, IDC_TLS_TYP_INPUT);
    SendMessageW(inp, EM_SETCUEBANNER, TRUE, (LPARAM)L"Click here and start typing the passage above...");
    kc_theme_attach_edit(inp, app);

    return true;
}

static void kc_t8_apply_subtab_vis(const kc_gui_app_t *app) {
    if (!app || !app->tab_pages[7]) return;
    int s0 = (app->subtab_tools == 0) ? SW_SHOW : SW_HIDE;
    int s1 = (app->subtab_tools == 1) ? SW_SHOW : SW_HIDE;
    int s2 = (app->subtab_tools == 2) ? SW_SHOW : SW_HIDE;
    bool has_prev = (app->device_img_px && app->device_img_w > 0 && app->device_img_h > 0);

    kc_theme_set_seg_active(kc_t8((kc_gui_app_t *)app, IDC_SEG_T8_DIAG), app->subtab_tools == 0);
    kc_theme_set_seg_active(kc_t8((kc_gui_app_t *)app, IDC_SEG_T8_TYPE), app->subtab_tools == 1);
    kc_theme_set_seg_active(kc_t8((kc_gui_app_t *)app, IDC_SEG_T8_SND), app->subtab_tools == 2);

    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_DOC_PREVIEW), (app->subtab_tools == 0 && has_prev) ? SW_SHOW : SW_HIDE);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_DOC_SUMMARY), s0);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_DOC_HZ), s0);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_DOC_BATT), s0);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_DOC_DYNDPI), s0);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_DOC_PRESETS), s0);

    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_TYP_MODE), s1);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_TYP_RESTART), s1);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_TYP_STATS), s1);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_TYP_PROMPT), s1);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_TYP_INPUT), s1);

    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_SND_ENABLE), s2);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_SND_SCHEME_LBL), s2);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_SND_SCHEME), s2);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_SND_TEST), s2);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_SND_CUSTOM), s2);
    ShowWindow(kc_t8((kc_gui_app_t *)app, IDC_TLS_SND_INFO), s2);
}

void kc_gui_tools_layout(kc_gui_app_t *app, const RECT *page_rc) {
    int pad = kc_scale(app, 18);
    int w = (page_rc->right - page_rc->left) - 2 * pad;
    if (w < kc_scale(app, 400)) w = kc_scale(app, 400);

    int seg_y = kc_scale(app, 12);
    int seg_h = kc_scale(app, 36);
    int seg_pad = kc_scale(app, 4);
    int content_y = seg_y + seg_h + kc_scale(app, 14);
    int h = (page_rc->bottom - page_rc->top) - content_y - kc_scale(app, 14);
    if (h < kc_scale(app, 280)) h = kc_scale(app, 280);

    int sbw = kc_scale(app, 120);
    int stw = sbw * 3 + seg_pad * 2 + kc_scale(app, 8);
    app->page_has_seg_track[7] = true;
    app->page_seg_in_card[7] = false;
    app->page_seg_track[7] = (RECT){pad, seg_y, pad + stw, seg_y + seg_h};
    for (int i = 0; i < 3; ++i) {
        MoveWindow(kc_t8(app, IDC_SEG_T8_DIAG + i),
                   pad + seg_pad + i * (sbw + kc_scale(app, 4)),
                   seg_y + seg_pad, sbw, seg_h - seg_pad * 2, TRUE);
    }

    int m = kc_scale(app, 20);
    app->page_card_count[7] = 1;

    if (app->subtab_tools == 0) {
        int fw = w;
        if (fw > kc_scale(app, 720)) fw = kc_scale(app, 720);
        int card_h = kc_scale(app, 268);
        SetRect(&app->page_cards[7][0].rc, pad, content_y, pad + fw, content_y + card_h);
        wcsncpy(app->page_cards[7][0].title, L"Device Diagnostics", 95);
        wcsncpy(app->page_cards[7][0].subtitle, L"Firmware & Shortcuts", 63);

        int rx = pad + m;
        int rw = fw - 2 * m;
        int ry = content_y + kc_scale(app, 54);
        int prev_w = kc_scale(app, 68);
        int prev_h = kc_scale(app, 108);
        bool has_prev = (app->device_img_px && app->device_img_w > 0 && app->device_img_h > 0);
        if (has_prev) {
            MoveWindow(kc_t8(app, IDC_TLS_DOC_PREVIEW), rx, ry, prev_w, prev_h, TRUE);
            MoveWindow(kc_t8(app, IDC_TLS_DOC_SUMMARY), rx + prev_w + kc_scale(app, 16), ry + kc_scale(app, 4),
                       rw - prev_w - kc_scale(app, 16), prev_h, TRUE);
        } else {
            MoveWindow(kc_t8(app, IDC_TLS_DOC_SUMMARY), rx, ry, rw, prev_h, TRUE);
        }
        ry += kc_scale(app, 122);
        int bw2 = (rw - kc_scale(app, 12)) / 2;
        MoveWindow(kc_t8(app, IDC_TLS_DOC_HZ), rx, ry, bw2, kc_scale(app, 32), TRUE);
        MoveWindow(kc_t8(app, IDC_TLS_DOC_BATT), rx + bw2 + kc_scale(app, 12), ry, bw2, kc_scale(app, 32), TRUE);
        ry += kc_scale(app, 40);
        MoveWindow(kc_t8(app, IDC_TLS_DOC_DYNDPI), rx, ry, bw2, kc_scale(app, 32), TRUE);
        MoveWindow(kc_t8(app, IDC_TLS_DOC_PRESETS), rx + bw2 + kc_scale(app, 12), ry, bw2, kc_scale(app, 32), TRUE);
    } else if (app->subtab_tools == 1) {
        int card_h = h;
        if (card_h > kc_scale(app, 380)) card_h = kc_scale(app, 380);
        SetRect(&app->page_cards[7][0].rc, pad, content_y, pad + w, content_y + card_h);
        wcsncpy(app->page_cards[7][0].title, L"Typing Speed Test", 95);
        wcsncpy(app->page_cards[7][0].subtitle, L"Live WPM & Accuracy", 63);

        int bx = pad + m;
        int bw = w - 2 * m;
        int by = content_y + kc_scale(app, 52);
        MoveWindow(kc_t8(app, IDC_TLS_TYP_MODE), bx, by, kc_scale(app, 184), kc_scale(app, 140), TRUE);
        MoveWindow(kc_t8(app, IDC_TLS_TYP_RESTART), bx + kc_scale(app, 194), by, kc_scale(app, 114), kc_scale(app, 28), TRUE);
        MoveWindow(kc_t8(app, IDC_TLS_TYP_STATS), bx + kc_scale(app, 320), by + kc_scale(app, 5), bw - kc_scale(app, 320), kc_scale(app, 20), TRUE);
        by += kc_scale(app, 40);
        int pr_h = card_h - kc_scale(app, 152);
        if (pr_h < kc_scale(app, 100)) pr_h = kc_scale(app, 100);
        MoveWindow(kc_t8(app, IDC_TLS_TYP_PROMPT), bx, by, bw, pr_h, TRUE);
        by += pr_h + kc_scale(app, 14);
        MoveWindow(kc_t8(app, IDC_TLS_TYP_INPUT), bx, by, bw, kc_scale(app, 32), TRUE);
    } else {
        int fw = w;
        if (fw > kc_scale(app, 640)) fw = kc_scale(app, 640);
        int card_h = kc_scale(app, 240);
        SetRect(&app->page_cards[7][0].rc, pad, content_y, pad + fw, content_y + card_h);
        wcsncpy(app->page_cards[7][0].title, L"Sound Lab", 95);
        wcsncpy(app->page_cards[7][0].subtitle, L"Acoustic Feedback", 63);

        int lx = pad + m;
        int lw = fw - 2 * m;
        int ly = content_y + kc_scale(app, 56);
        MoveWindow(kc_t8(app, IDC_TLS_SND_ENABLE), lx, ly, lw, kc_scale(app, 24), TRUE);
        ly += kc_scale(app, 36);
        MoveWindow(kc_t8(app, IDC_TLS_SND_SCHEME_LBL), lx, ly + kc_scale(app, 4), kc_scale(app, 106), kc_scale(app, 18), TRUE);
        MoveWindow(kc_t8(app, IDC_TLS_SND_SCHEME), lx + kc_scale(app, 110), ly, lw - kc_scale(app, 110), kc_scale(app, 160), TRUE);
        ly += kc_scale(app, 40);
        MoveWindow(kc_t8(app, IDC_TLS_SND_TEST), lx, ly, kc_scale(app, 134), kc_scale(app, 32), TRUE);
        MoveWindow(kc_t8(app, IDC_TLS_SND_CUSTOM), lx + kc_scale(app, 144), ly, kc_scale(app, 162), kc_scale(app, 32), TRUE);
        ly += kc_scale(app, 44);
        MoveWindow(kc_t8(app, IDC_TLS_SND_INFO), lx, ly, lw, kc_scale(app, 38), TRUE);
    }
    kc_t8_apply_subtab_vis(app);
}

void kc_gui_tools_sync(kc_gui_app_t *app) {
    if (!app || !app->tab_pages[7]) return;
    bool prev = app->suppressing_sync;
    app->suppressing_sync = true;
    SendMessageW(kc_t8(app, IDC_TLS_SND_ENABLE), BM_SETCHECK, app->tools_sound_enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t8(app, IDC_TLS_SND_SCHEME), CB_SETCURSEL, (WPARAM)app->tools_sound_scheme, 0);

    wchar_t doc[512];
    if (!app->dev.online) {
        _snwprintf(doc, 512,
                   L"Waiting for mouse connection...\r\n"
                   L"Connect Keychron M7 8K via USB or 2.4G Ultra-Link to inspect firmware and features.");
    } else {
        const kc_m7_features_t *f = &app->dev.features;
        const wchar_t *lname = (app->dev.link == KC_LINK_USB) ? L"Wired USB"
                             : ((app->dev.link == KC_LINK_24G) ? L"2.4G Wireless" : L"Bluetooth");
        wchar_t fw[24];
        kc_gui_utf8_to_wide(app->dev.mouse_fw, fw, 24U);
        wchar_t feats[160] = L"";
        if (f->fps20k_support) {
            wcsncat(feats, feats[0] ? L", 20K FPS" : L"20K FPS", 159U - wcslen(feats));
        }
        if (f->dynamic_dpi_support) {
            wcsncat(feats, feats[0] ? L", Dynamic DPI" : L"Dynamic DPI", 159U - wcslen(feats));
        }
        if (f->scroll_guard_support) {
            wcsncat(feats, feats[0] ? L", Scroll Guard" : L"Scroll Guard", 159U - wcslen(feats));
        }
        if (f->wireless_enhancement_support) {
            wcsncat(feats, feats[0] ? L", RF Boost" : L"RF Boost", 159U - wcslen(feats));
        }
        if (app->dev.has_indication) {
            wcsncat(feats, feats[0] ? L", Batt LED" : L"Batt LED", 159U - wcslen(feats));
        }
        if (feats[0] == L'\0') {
            wcsncpy(feats, L"Standard M7 8K", 159U);
        }
        _snwprintf(doc, 512,
                   L"%ls  \x00B7  Battery %u%%%ls\r\n"
                   L"Mouse FW v%ls  \x00B7  Protocol v%u\r\n"
                   L"Profile %u/%u  \x00B7  Debounce %u ms  \x00B7  Sleep %u min\r\n"
                   L"Features: %ls",
                   lname,
                   (unsigned)app->dev.snap.base.battery_pct,
                   app->dev.snap.base.charging ? L" (Charging)" : L"",
                   fw, (unsigned)app->dev.dev_info.version,
                   (unsigned)app->dev.snap.base.profile_current + 1U,
                   (unsigned)app->dev.snap.base.profile_count,
                   (unsigned)app->dev.snap.base.debounce_ms,
                   (unsigned)app->dev.snap.base.sleep_minutes,
                   feats);
    }
    doc[511] = L'\0';
    SetWindowTextW(kc_t8(app, IDC_TLS_DOC_SUMMARY), doc);
    kc_t8_recompute_typing(app);
    kc_t8_apply_subtab_vis(app);
    app->suppressing_sync = prev;
}

bool kc_gui_tools_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl) {
    (void)ctrl;
    if (!app || app->suppressing_sync) return false;
    if (id >= IDC_SEG_T8_DIAG && id <= IDC_SEG_T8_SND && code == BN_CLICKED) {
        int next = (int)(id - IDC_SEG_T8_DIAG);
        if (app->subtab_tools != next) {
            app->subtab_tools = next;
            RECT prc;
            GetClientRect(app->tab_pages[7], &prc);
            kc_gui_tools_layout(app, &prc);
            kc_gui_tools_sync(app);
            InvalidateRect(app->tab_pages[7], NULL, TRUE);
            kc_gui_recover_hidden_focus(app);
        }
        return true;
    }
    if (id == IDC_TLS_SND_ENABLE && code == BN_CLICKED) {
        app->tools_sound_enabled = SendMessageW(kc_t8(app, IDC_TLS_SND_ENABLE), BM_GETCHECK, 0, 0) == BST_CHECKED;
        return true;
    }
    if (id == IDC_TLS_SND_SCHEME && code == CBN_SELCHANGE) {
        int sel = (int)SendMessageW(kc_t8(app, IDC_TLS_SND_SCHEME), CB_GETCURSEL, 0, 0);
        if (sel >= 0 && sel <= 4) app->tools_sound_scheme = sel;
        return true;
    }
    if (id == IDC_TLS_SND_TEST && code == BN_CLICKED) {
        bool prev = app->tools_sound_enabled;
        app->tools_sound_enabled = true;
        kc_gui_tools_on_global_key(app, VK_SPACE);
        app->tools_sound_enabled = prev;
        return true;
    }
    if (id == IDC_TLS_SND_CUSTOM && code == BN_CLICKED) {
        wchar_t path[MAX_PATH] = L"";
        OPENFILENAMEW ofn;
        memset(&ofn, 0, sizeof(ofn));
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = app->hwnd;
        ofn.lpstrFilter = L"Waveform Audio (*.wav)\0*.wav\0";
        ofn.lpstrFile = path;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&ofn)) {
            wcsncpy(app->tools_custom_wav, path, MAX_PATH - 1U);
            app->tools_custom_wav[MAX_PATH - 1U] = L'\0';
            app->tools_sound_scheme = 4;
            SendMessageW(kc_t8(app, IDC_TLS_SND_SCHEME), CB_SETCURSEL, 4, 0);
            PlaySoundW(app->tools_custom_wav, NULL, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
        }
        return true;
    }
    if (id == IDC_TLS_TYP_MODE && code == CBN_SELCHANGE) {
        int sel = (int)SendMessageW(kc_t8(app, IDC_TLS_TYP_MODE), CB_GETCURSEL, 0, 0);
        if (sel >= 0 && sel < 3) {
            s_typ_mode = sel;
            SetWindowTextW(kc_t8(app, IDC_TLS_TYP_INPUT), L"");
            kc_t8_recompute_typing(app);
        }
        return true;
    }
    if (id == IDC_TLS_TYP_RESTART && code == BN_CLICKED) {
        SetWindowTextW(kc_t8(app, IDC_TLS_TYP_INPUT), L"");
        SetFocus(kc_t8(app, IDC_TLS_TYP_INPUT));
        kc_t8_recompute_typing(app);
        return true;
    }
    if (id == IDC_TLS_TYP_INPUT && code == EN_CHANGE) {
        kc_t8_recompute_typing(app);
        return true;
    }
    if (id == IDC_TLS_DOC_HZ && code == BN_CLICKED) {
        kc_gui_open_hz_tester(app);
        return true;
    }
    if (id == IDC_TLS_DOC_BATT && code == BN_CLICKED) {
        kc_gui_open_batt_history(app);
        return true;
    }
    if (id == IDC_TLS_DOC_DYNDPI && code == BN_CLICKED) {
        kc_gui_open_dyn_dpi_dialog(app);
        return true;
    }
    if (id == IDC_TLS_DOC_PRESETS && code == BN_CLICKED) {
        if (app->subtab_perf != 0 && app->tab_pages[0]) {
            app->subtab_perf = 0;
            RECT prc;
            GetClientRect(app->tab_pages[0], &prc);
            kc_gui_perf_layout(app, &prc);
            kc_gui_perf_sync(app);
        }
        kc_gui_switch_tab(app, 0);
        return true;
    }
    return false;
}

bool kc_gui_tools_handle_drawitem(kc_gui_app_t *app, const DRAWITEMSTRUCT *dis) {
    if (!dis) return false;
    if (dis->CtlID == IDC_TLS_DOC_PREVIEW) {
        const kc_gui_theme_t *th = &app->theme;
        HDC hdc = dis->hDC;
        int w = dis->rcItem.right - dis->rcItem.left;
        int h = dis->rcItem.bottom - dis->rcItem.top;
        if (w <= 4 || h <= 4) return true;
        kc_aa2x_t aa;
        if (kc_theme_aa2x_begin(&aa, hdc, w, h, th->bg_card)) {
            int rad = kc_scale(app, 8) * 2;
            HBRUSH bg = CreateSolidBrush(th->bg_card_alt);
            HPEN pen = CreatePen(PS_SOLID, 2, th->border_card);
            HGDIOBJ ob = SelectObject(aa.dc, bg);
            HGDIOBJ op = SelectObject(aa.dc, pen);
            RoundRect(aa.dc, 1, 1, aa.w * 2 - 1, aa.h * 2 - 1, rad, rad);
            SelectObject(aa.dc, ob);
            SelectObject(aa.dc, op);
            DeleteObject(bg);
            DeleteObject(pen);
            GdiFlush();
            if (app->device_img_px && app->device_img_w > 0 && app->device_img_h > 0) {
                int buf_w = aa.w * 2;
                int buf_h = aa.h * 2;
                int pad = kc_scale(app, 5) * 2;
                int av_w = buf_w - 2 * pad;
                int av_h = buf_h - 2 * pad;
                int dh = av_h;
                int dw = (dh * app->device_img_w) / app->device_img_h;
                if (dw > av_w) {
                    dw = av_w;
                    dh = (dw * app->device_img_h) / app->device_img_w;
                }
                kc_theme_blit_rgba(aa.px, buf_w, buf_h,
                                   app->device_img_px, app->device_img_w, app->device_img_h,
                                   (buf_w - dw) / 2, (buf_h - dh) / 2, dw, dh);
            }
            kc_theme_aa2x_end(&aa, hdc, dis->rcItem.left, dis->rcItem.top);
        }
        return true;
    }
    if (dis->CtlID != IDC_TLS_TYP_PROMPT) return false;

    const kc_gui_theme_t *th = &app->theme;
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return true;

    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    if (!mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return true;
    }
    HGDIOBJ obmp = SelectObject(mem, bmp);

    RECT lrc = {0, 0, w, h};
    FillRect(mem, &lrc, th->br_card);
    int rad = kc_scale(app, 8);
    wchar_t typed[512] = L"";
    GetWindowTextW(kc_t8(app, IDC_TLS_TYP_INPUT), typed, 512);
    const wchar_t *target = k_typing_texts[s_typ_mode];
    size_t n_typed = wcslen(typed);
    size_t n_target = wcslen(target);
    int prog_h = kc_scale(app, 4);
    int prog_w = (n_target > 0U)
        ? (int)(((n_typed < n_target ? n_typed : n_target) * (size_t)(w - 2)) / n_target)
        : 0;

    kc_aa2x_t aa_pr;
    if (kc_theme_aa2x_begin(&aa_pr, hdc, w, h, th->bg_card)) {
        HBRUSH bg = CreateSolidBrush(th->bg_card_alt);
        HPEN pen = CreatePen(PS_SOLID, 2, th->border_card);
        HGDIOBJ ob = SelectObject(aa_pr.dc, bg);
        HGDIOBJ op = SelectObject(aa_pr.dc, pen);
        RoundRect(aa_pr.dc, 1, 1, w * 2 - 1, h * 2 - 1, rad * 2, rad * 2);
        SelectObject(aa_pr.dc, ob);
        SelectObject(aa_pr.dc, op);
        DeleteObject(bg);
        DeleteObject(pen);
        kc_theme_aa2x_end(&aa_pr, mem, 0, 0);
    } else {
        HBRUSH bg = CreateSolidBrush(th->bg_card_alt);
        HPEN pen = CreatePen(PS_SOLID, 1, th->border_card);
        HGDIOBJ op = SelectObject(mem, pen);
        HGDIOBJ ob = SelectObject(mem, bg);
        RoundRect(mem, lrc.left, lrc.top, lrc.right, lrc.bottom, rad, rad);
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(bg);
        DeleteObject(pen);
    }
    if (prog_w > 2) {
        COLORREF pcol = (n_typed >= n_target && s_typ_errs == 0) ? th->success : th->accent;
        RECT pr_bar = {kc_scale(app, 4), h - prog_h - kc_scale(app, 2),
                       prog_w > w - kc_scale(app, 4) ? w - kc_scale(app, 4) : prog_w,
                       h - kc_scale(app, 2)};
        if (pr_bar.right > pr_bar.left) {
            HBRUSH pbr = CreateSolidBrush(pcol);
            FillRect(mem, &pr_bar, pbr);
            DeleteObject(pbr);
        }
    }

    SetBkMode(mem, TRANSPARENT);
    HGDIOBJ of = SelectObject(mem, app->font_mono ? app->font_mono : app->font_ui);
    int pad_x = kc_scale(app, 12);
    int pad_y = kc_scale(app, 10);
    int x = pad_x;
    int y = pad_y;
    TEXTMETRICW tm;
    GetTextMetricsW(mem, &tm);
    int line_h = tm.tmHeight + kc_scale(app, 6);

    for (size_t i = 0U; i < n_target; ++i) {
        wchar_t ch = target[i];
        SIZE chsz;
        GetTextExtentPoint32W(mem, &ch, 1, &chsz);
        if (ch == L' ') {
            /* Peek next word width so words don't break mid-word */
            size_t j = i + 1U;
            int word_w = chsz.cx;
            while (j < n_target && target[j] != L' ') {
                SIZE wsz;
                GetTextExtentPoint32W(mem, &target[j], 1, &wsz);
                word_w += wsz.cx;
                ++j;
            }
            if (x + word_w > w - pad_x && x > pad_x) {
                x = pad_x;
                y += line_h;
                if (y + line_h > h - pad_y) break;
                continue;
            }
        }
        if (x + chsz.cx > w - pad_x) {
            x = pad_x;
            y += line_h;
            if (y + line_h > h - pad_y) break;
        }
        if (i == n_typed) {
            HBRUSH cur = CreateSolidBrush(th->accent);
            RECT cr = {x, y + tm.tmHeight, x + chsz.cx, y + tm.tmHeight + 2};
            FillRect(mem, &cr, cur);
            DeleteObject(cur);
        }
        if (i < n_typed) {
            SetTextColor(mem, (typed[i] == ch) ? th->success : th->danger_text);
        } else {
            SetTextColor(mem, (i == n_typed) ? th->text_primary : th->text_secondary);
        }
        TextOutW(mem, x, y, &ch, 1);
        x += chsz.cx;
    }

    SelectObject(mem, of);
    BitBlt(hdc, rc.left, rc.top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, obmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    return true;
}

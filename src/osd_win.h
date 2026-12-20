#ifndef KEYCHRON_OSD_WIN_H
#define KEYCHRON_OSD_WIN_H

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

#define KC_OSD_MAX_LEDS   3U
#define KC_OSD_MAX_STAGES 8U

typedef enum kc_osd_pos {
    KC_OSD_POS_BOTTOM_CENTER = 0,
    KC_OSD_POS_TOP_CENTER    = 1,
    KC_OSD_POS_TOP_RIGHT     = 2,
    KC_OSD_POS_BOTTOM_RIGHT  = 3
} kc_osd_pos_t;

typedef struct kc_osd {
    HWND hwnd;
    HFONT font_num_1x;
    HFONT font_unit_1x;
    HFONT font_num_2x;
    HFONT font_unit_2x;
    HFONT font_title_2x;
    HFONT font_sub_2x;
    UINT dpi;
    wchar_t title[96];
    wchar_t subtitle[128];
    COLORREF accent;
    COLORREF led_colors[KC_OSD_MAX_LEDS];
    uint8_t led_count;
    uint8_t stage_idx;
    uint8_t stage_count;
    COLORREF strip_colors[KC_OSD_MAX_STAGES];
    uint8_t strip_count;
    uint8_t strip_lit_mask;
    bool strip_pill_active;
    kc_osd_pos_t position;
    bool dark_mode;
    bool visible;
    bool animating_in;
    ULONGLONG start_ms;
    BYTE alpha;
    int width_px;
    int height_px;
    int pill_w;
    int pill_h;
    int pad_x;
    int pad_top;
    int pad_bot;
    int base_x;
    int base_y;
    int glide_dir;
    HDC surf_dc;
    HBITMAP surf_bmp;
    HGDIOBJ surf_old_bmp;
    uint32_t *surf_px;
    int surf_w;
    int surf_h;
    HDC cap_dc;
    HBITMAP cap_bmp;
    HGDIOBJ cap_old_bmp;
    uint32_t *cap_px;
    int cap_w;
    int cap_h;
    uint32_t *bg_px;
    uint32_t *bg_blur_px;
    int bg_w;
    int bg_h;
    int bg_x;
    int bg_y;
    bool has_bg;
    bool capture_excluded;
} kc_osd_t;

bool kc_osd_create(kc_osd_t *osd, HINSTANCE inst);
void kc_osd_destroy(kc_osd_t *osd);
void kc_osd_set_position(kc_osd_t *osd, kc_osd_pos_t pos);
void kc_osd_show_strip(kc_osd_t *osd,
                       const wchar_t *title,
                       const wchar_t *subtitle,
                       const COLORREF *slot_colors,
                       uint8_t slot_count,
                       uint8_t lit_mask,
                       bool elongate_lit);
void kc_osd_show_ex(kc_osd_t *osd,
                    const wchar_t *title,
                    const wchar_t *subtitle,
                    COLORREF accent,
                    const COLORREF *led_colors,
                    uint8_t led_count,
                    uint8_t stage_idx,
                    uint8_t stage_count);
void kc_osd_show_leds(kc_osd_t *osd,
                      const wchar_t *title,
                      const wchar_t *subtitle,
                      COLORREF accent,
                      const COLORREF *led_colors,
                      uint8_t led_count);
void kc_osd_show(kc_osd_t *osd, const wchar_t *title, const wchar_t *subtitle, COLORREF accent);
void kc_osd_hide(kc_osd_t *osd);
bool kc_osd_apply_backdrop(kc_osd_t *osd, const uint32_t *bg_rgbx, int bg_w, int bg_h);
bool kc_osd_refresh_backdrop(kc_osd_t *osd);

#endif /* KEYCHRON_OSD_WIN_H */

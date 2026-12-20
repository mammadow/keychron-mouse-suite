#ifndef KEYCHRON_GUI_THEME_H
#define KEYCHRON_GUI_THEME_H

#include <windows.h>
#include <commctrl.h>
#include <stdbool.h>
#include <stdint.h>

struct kc_gui_app;

typedef enum kc_btn_role {
    KC_BTN_SECONDARY = 0,
    KC_BTN_PRIMARY,
    KC_BTN_DANGER,
    KC_BTN_HEADER,
    KC_BTN_SUBTLE,
    KC_BTN_NAV,
    KC_BTN_THEME_TOGGLE,
    KC_BTN_TONAL,
    KC_BTN_SEG
} kc_btn_role_t;

typedef struct kc_gui_card {
    RECT rc;
    wchar_t title[96];
    wchar_t subtitle[64];
} kc_gui_card_t;

typedef struct kc_gui_theme {
    bool dark;
    bool manual_override;

    COLORREF bg_canvas;
    COLORREF bg_header;
    COLORREF bg_nav;
    COLORREF bg_nav_active;
    COLORREF bg_card;
    COLORREF bg_card_alt;
    COLORREF bg_input;
    COLORREF bg_readonly;

    COLORREF bg_btn;
    COLORREF bg_btn_hover;
    COLORREF bg_btn_press;
    COLORREF bg_btn_disabled;

    COLORREF bg_hdr_btn;
    COLORREF bg_hdr_btn_hover;
    COLORREF bg_hdr_btn_press;

    COLORREF border_card;
    COLORREF border_ctrl;
    COLORREF border_focus;

    COLORREF accent;
    COLORREF accent_hover;
    COLORREF accent_press;
    COLORREF accent_soft;
    COLORREF accent_border;

    COLORREF danger_bg;
    COLORREF danger_hover;
    COLORREF danger_press;
    COLORREF danger_border;
    COLORREF danger_text;

    COLORREF success;
    COLORREF warning;
    COLORREF info;

    COLORREF text_primary;
    COLORREF text_secondary;
    COLORREF text_muted;
    COLORREF text_on_accent;

    COLORREF status_bg;
    COLORREF status_border;

    COLORREF bg_seg_track;
    COLORREF bg_seg_active;
    COLORREF border_seg_active;

    HBRUSH br_canvas;
    HBRUSH br_card;
    HBRUSH br_input;
    HBRUSH br_readonly;
    HBRUSH br_nav;
    HBRUSH br_status;
} kc_gui_theme_t;

/** Read Windows AppsUseLightTheme registry flag (returns true when dark mode is active). */
bool kc_theme_system_is_dark(void);

/** Populate theme colors and recreate cached GDI brushes for dark or light mode. */
void kc_theme_init(kc_gui_theme_t *th, bool dark);

/** Destroy cached GDI brushes held by a theme struct. */
void kc_theme_destroy(kc_gui_theme_t *th);

/** Apply Windows 10/11 dark titlebar, rounded window corners, and header caption tint. */
void kc_theme_apply_window_chrome(HWND hwnd, const kc_gui_theme_t *th);

/** Lazy-load uxtheme SetWindowTheme for native scrollbar and dropdown dark styling. */
void kc_theme_apply_native_scrollbars(HWND ctrl, bool dark, bool is_combo);

/** Apply current theme across main window chrome, children, ListViews, and redraw. */
void kc_theme_refresh_tree(struct kc_gui_app *app);

/** Draw a flat rounded card with accent section marker, title, optional subtitle, and divider. */
void kc_theme_draw_card(HDC hdc, const struct kc_gui_app *app, const kc_gui_card_t *card);

/** Switch button to owner-draw and install hover-tracking subclass with role styling. */
void kc_theme_attach_button(HWND btn, struct kc_gui_app *app, kc_btn_role_t role);

/** Paint an owner-drawn button registered with kc_theme_attach_button. */
bool kc_theme_draw_button(const struct kc_gui_app *app, const DRAWITEMSTRUCT *dis);

/** Mark a KC_BTN_SEG button as active or inactive and repaint if changed. */
void kc_theme_set_seg_active(HWND btn, bool active);

/** Draw a 2x AA full-pill segmented sub-tab track behind KC_BTN_SEG buttons. */
void kc_theme_draw_seg_track(HDC hdc, const struct kc_gui_app *app, const RECT *track_rc, COLORREF outer_bg);

/** Paint crisp dark/light checkbox or radio button while preserving native group/check state. */
void kc_theme_attach_toggle(HWND ctrl, struct kc_gui_app *app);

/** Paint crisp closed-face ComboBox while keeping native popup list behavior. */
void kc_theme_attach_combo(HWND cb, struct kc_gui_app *app);

/** Paint crisp 1px non-client border and margins on Edit or ListBox controls. */
void kc_theme_attach_edit(HWND ed, struct kc_gui_app *app);

/** Configure ListView dark/light colors, border, and custom header rendering. */
void kc_theme_style_listview(HWND lv, struct kc_gui_app *app);

/** Handle NM_CUSTOMDRAW for styled ListViews (subtle zebra striping and selection highlight). */
bool kc_theme_handle_listview_customdraw(const struct kc_gui_app *app,
                                         const NMLVCUSTOMDRAW *cd,
                                         LRESULT *out_res);

/** Handle NM_CUSTOMDRAW for styled Trackbars (orange progress track and round thumb). */
bool kc_theme_handle_trackbar_customdraw(const struct kc_gui_app *app,
                                         const NMCUSTOMDRAW *cd,
                                         LRESULT *out_res);

typedef struct kc_aa2x {
    HDC dc;
    HBITMAP bmp;
    HGDIOBJ old_bmp;
    uint32_t *px;
    int w;
    int h;
} kc_aa2x_t;

/** Blend two COLORREF values (pct in 0..100 toward fg). */
COLORREF kc_theme_blend(COLORREF fg, COLORREF bg, int pct);

/** Begin a 2x supersampled top-down 32-bit DIB rendering context filled with bg. */
bool kc_theme_aa2x_begin(kc_aa2x_t *aa, HDC ref_hdc, int w, int h, COLORREF bg);

/** Downsample 2x2 box-filter and blit to dst_hdc at (dst_x, dst_y), freeing all resources. */
void kc_theme_aa2x_end(kc_aa2x_t *aa, HDC dst_hdc, int dst_x, int dst_y);

/** Attach full 2x AA anti-aliased custom slider subclass to a trackbar control. */
void kc_theme_attach_slider(HWND sl, struct kc_gui_app *app);

/** Enable ergonomic piecewise DPI scale ticks and labels underneath a subclassed slider. */
void kc_theme_set_slider_dpi_scale(HWND sl, uint16_t min_dpi, uint16_t max_dpi);

/** Attach reusable hover-tracking subclass to an owner-drawn control. */
void kc_theme_attach_hover(HWND ctrl);

/** Query whether a control registered with kc_theme_attach_hover is currently hovered. */
bool kc_theme_is_hovered(HWND ctrl);

/** Decode an embedded PNG RCDATA resource via WIC into premultiplied BGRA pixels (caller frees *out_px). */
bool kc_theme_load_png_resource(HINSTANCE hinst, UINT res_id,
                                uint32_t **out_px, int *out_w, int *out_h);

/** Bilinear-scale and alpha-composite premultiplied BGRA src onto a top-down 32-bit DIB buffer. */
void kc_theme_blit_rgba(uint32_t *dst_px, int dst_w, int dst_h,
                        const uint32_t *src_px, int src_w, int src_h,
                        int dx, int dy, int dw, int dh);

/** Pick "Segoe UI Variable Text" on Windows 11 with automatic "Segoe UI" fallback. */
const wchar_t *kc_theme_ui_font_name(void);

#endif /* KEYCHRON_GUI_THEME_H */

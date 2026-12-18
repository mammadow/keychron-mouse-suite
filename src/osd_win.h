#ifndef KEYCHRON_OSD_WIN_H
#define KEYCHRON_OSD_WIN_H

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct kc_osd {
    HWND hwnd;
    HFONT font_title;
    HFONT font_sub;
    UINT dpi;
    wchar_t title[96];
    wchar_t subtitle[128];
    COLORREF accent;
    bool dark_mode;
    bool visible;
    ULONGLONG start_ms;
    BYTE alpha;
    int width_px;
    int height_px;
} kc_osd_t;

bool kc_osd_create(kc_osd_t *osd, HINSTANCE inst);
void kc_osd_destroy(kc_osd_t *osd);
void kc_osd_show(kc_osd_t *osd, const wchar_t *title, const wchar_t *subtitle, COLORREF accent);
void kc_osd_hide(kc_osd_t *osd);

#endif /* KEYCHRON_OSD_WIN_H */

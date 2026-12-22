#include "osd_win.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define KC_OSD_CLASS_NAME     L"KeychronMouseSuiteOsdClass"
#define KC_OSD_TIMER_ID       1U
#define KC_OSD_TICK_MS        16U
#define KC_OSD_HOLD_TICK_MS   33U
#define KC_OSD_FADE_IN_MS     160ULL
#define KC_OSD_HOLD_MS        1500ULL
#define KC_OSD_FADE_OUT_MS    240ULL
#define KC_OSD_TARGET_ALPHA   255U

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011U
#endif

static int kc_osd_scale(const kc_osd_t *osd, int px) {
    UINT dpi = (osd && osd->dpi >= 96U) ? osd->dpi : 96U;
    return MulDiv(px, (int)dpi, 96);
}

static float kc_osd_clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static float kc_osd_sdf_round_rect(float px, float py, float cx, float cy, float hw, float hh, float r) {
    float dx = fabsf(px - cx) - (hw - r);
    float dy = fabsf(py - cy) - (hh - r);
    float ox = (dx > 0.0f) ? dx : 0.0f;
    float oy = (dy > 0.0f) ? dy : 0.0f;
    float outside = sqrtf(ox * ox + oy * oy);
    float inside = (dx > dy) ? dx : dy;
    if (inside > 0.0f) inside = 0.0f;
    return outside + inside - r;
}

static float kc_osd_sdf_squircle(float px, float py, float cx, float cy,
                                 float hw, float hh, float r,
                                 float *out_nx, float *out_ny) {
    float rx = px - cx;
    float ry = py - cy;
    float sx = (rx >= 0.0f) ? 1.0f : -1.0f;
    float sy = (ry >= 0.0f) ? 1.0f : -1.0f;
    float dx = fabsf(rx) - (hw - r);
    float dy = fabsf(ry) - (hh - r);
    if (dx > 1e-5f && dy > 1e-5f) {
        /* Exact n=4 quartic continuous-curvature Apple squircle (G^3 smooth, scale-normalized) */
        float sc = (dx > dy) ? dx : dy;
        float ax = dx / sc;
        float ay = dy / sc;
        float ax2 = ax * ax;
        float ay2 = ay * ay;
        float lp = sc * sqrtf(sqrtf(ax2 * ax2 + ay2 * ay2));
        float inv_lp = (lp > 1e-5f) ? (1.0f / lp) : 0.0f;
        float ux = dx * inv_lp;
        float uy = dy * inv_lp;
        float gx = ux * ux * ux;
        float gy = uy * uy * uy;
        float glen = sqrtf(gx * gx + gy * gy);
        if (glen < 1e-5f) glen = 1.0f;
        if (out_nx) *out_nx = sx * (gx / glen);
        if (out_ny) *out_ny = sy * (gy / glen);
        return (lp - r) / glen;
    }
    if (dx > dy) {
        if (out_nx) *out_nx = sx;
        if (out_ny) *out_ny = 0.0f;
        return dx - r;
    }
    if (out_nx) *out_nx = 0.0f;
    if (out_ny) *out_ny = sy;
    return dy - r;
}

static float kc_osd_snell_shift(float s, float c, float eta, float glass_h) {
    float s2 = s * s;
    float k = 1.0f - eta * eta * s2;
    float c2 = (k > 0.0f) ? sqrtf(k) : 0.0f;
    float denom = eta * s2 + c * c2;
    if (denom < 1e-4f) denom = 1e-4f;
    float num = (c2 - eta * c) * s;
    if (num < 0.0f) num = 0.0f;
    return glass_h * (num / denom);
}

static void kc_osd_blend_over(uint32_t *dst, uint8_t sr, uint8_t sg, uint8_t sb, uint8_t sa) {
    if (sa == 0U) {
        return;
    }
    uint32_t d = *dst;
    uint32_t da = (d >> 24) & 0xFFU;
    uint32_t dr = (d >> 16) & 0xFFU;
    uint32_t dg = (d >> 8) & 0xFFU;
    uint32_t db = d & 0xFFU;

    uint32_t psr = ((uint32_t)sr * (uint32_t)sa + 127U) / 255U;
    uint32_t psg = ((uint32_t)sg * (uint32_t)sa + 127U) / 255U;
    uint32_t psb = ((uint32_t)sb * (uint32_t)sa + 127U) / 255U;

    uint32_t inv = 255U - (uint32_t)sa;
    uint32_t oa = (uint32_t)sa + (da * inv + 127U) / 255U;
    uint32_t or_ = psr + (dr * inv + 127U) / 255U;
    uint32_t og = psg + (dg * inv + 127U) / 255U;
    uint32_t ob = psb + (db * inv + 127U) / 255U;

    if (oa > 255U) oa = 255U;
    if (or_ > oa) or_ = oa;
    if (og > oa) og = oa;
    if (ob > oa) ob = oa;

    *dst = (oa << 24) | (or_ << 16) | (og << 8) | ob;
}

static bool kc_osd_split_numeric_title(const wchar_t *title, size_t *out_num_len, const wchar_t **out_unit) {
    if (!title || title[0] < L'0' || title[0] > L'9') {
        return false;
    }
    size_t len = wcslen(title);
    const wchar_t *unit = NULL;
    size_t suffix_len = 0U;
    if (len > 4U && wcscmp(title + len - 4U, L" DPI") == 0) {
        unit = L"DPI";
        suffix_len = 4U;
    } else if (len > 3U && wcscmp(title + len - 3U, L" Hz") == 0) {
        unit = L"Hz";
        suffix_len = 3U;
    } else {
        return false;
    }
    size_t nlen = len - suffix_len;
    if (nlen == 0U) {
        return false;
    }
    for (size_t i = 0U; i < nlen; ++i) {
        wchar_t c = title[i];
        bool ok = (c >= L'0' && c <= L'9') || c == L'.' || c == L',';
        if (!ok) {
            return false;
        }
    }
    if (out_num_len) *out_num_len = nlen;
    if (out_unit) *out_unit = unit;
    return true;
}

static bool kc_osd_has_strip(const kc_osd_t *osd) {
    return osd && osd->strip_count > 0U && osd->strip_count <= KC_OSD_MAX_STAGES;
}

static int kc_osd_measure_strip_w(const kc_osd_t *osd) {
    if (!kc_osd_has_strip(osd)) {
        return 0;
    }
    int n = (int)osd->strip_count;
    if (osd->strip_pill_active) {
        int dot_d = kc_osd_scale(osd, 5);
        int act_w = kc_osd_scale(osd, 13);
        int gap = kc_osd_scale(osd, 4);
        int w = 0;
        for (int i = 0; i < n; ++i) {
            bool lit = ((osd->strip_lit_mask & (uint8_t)(1U << (unsigned)i)) != 0U);
            w += lit ? act_w : dot_d;
            if (i + 1 < n) {
                w += gap;
            }
        }
        return w;
    }
    int dot_d = kc_osd_scale(osd, 6);
    int gap = kc_osd_scale(osd, 5);
    return n * dot_d + (n - 1) * gap;
}

static int CALLBACK kc_osd_enum_font_cb(const LOGFONTW *lf, const TEXTMETRICW *tm,
                                        DWORD type, LPARAM lparam) {
    (void)lf;
    (void)tm;
    (void)type;
    bool *found = (bool *)lparam;
    *found = true;
    return 0;
}

static const wchar_t *kc_osd_font_name(void) {
    static bool s_checked = false;
    static bool s_has_var = false;
    if (!s_checked) {
        s_checked = true;
        HDC hdc = GetDC(NULL);
        if (hdc) {
            LOGFONTW lf;
            memset(&lf, 0, sizeof(lf));
            lf.lfCharSet = DEFAULT_CHARSET;
            wcsncpy(lf.lfFaceName, L"Segoe UI Variable Text", LF_FACESIZE - 1);
            EnumFontFamiliesExW(hdc, &lf, kc_osd_enum_font_cb, (LPARAM)&s_has_var, 0);
            ReleaseDC(NULL, hdc);
        }
    }
    return s_has_var ? L"Segoe UI Variable Text" : L"Segoe UI";
}

static bool kc_osd_is_dark_theme(void) {
    DWORD val = 0;
    DWORD sz = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme",
                     RRF_RT_REG_DWORD, NULL, &val, &sz) == ERROR_SUCCESS) {
        return val == 0UL;
    }
    return true;
}

static void kc_osd_free_fonts(kc_osd_t *osd) {
    HFONT *fonts[] = {
        &osd->font_num_1x, &osd->font_unit_1x,
        &osd->font_num_2x, &osd->font_unit_2x, &osd->font_title_2x, &osd->font_sub_2x
    };
    for (size_t i = 0U; i < sizeof(fonts) / sizeof(fonts[0]); ++i) {
        if (*fonts[i]) {
            DeleteObject(*fonts[i]);
            *fonts[i] = NULL;
        }
    }
}

static void kc_osd_rebuild_fonts(kc_osd_t *osd) {
    if (!osd) {
        return;
    }
    kc_osd_free_fonts(osd);
    const wchar_t *face = kc_osd_font_name();
    int h_num = kc_osd_scale(osd, 18);
    int h_unit = kc_osd_scale(osd, 12);
    int h_title = kc_osd_scale(osd, 15);
    int h_sub = kc_osd_scale(osd, 12);

    osd->font_num_1x = CreateFontW(-h_num, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    osd->font_unit_1x = CreateFontW(-h_unit, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, face);

    osd->font_num_2x = CreateFontW(-h_num * 2, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    osd->font_unit_2x = CreateFontW(-h_unit * 2, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                    ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    osd->font_title_2x = CreateFontW(-h_title * 2, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                     DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                     ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
    osd->font_sub_2x = CreateFontW(-h_sub * 2, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
}

static void kc_osd_free_surface(kc_osd_t *osd) {
    if (osd->surf_dc) {
        if (osd->surf_old_bmp) {
            SelectObject(osd->surf_dc, osd->surf_old_bmp);
            osd->surf_old_bmp = NULL;
        }
        DeleteDC(osd->surf_dc);
        osd->surf_dc = NULL;
    }
    if (osd->surf_bmp) {
        DeleteObject(osd->surf_bmp);
        osd->surf_bmp = NULL;
    }
    osd->surf_px = NULL;
    osd->surf_w = 0;
    osd->surf_h = 0;
}

static bool kc_osd_ensure_surface(kc_osd_t *osd, int w, int h) {
    if (!osd || w <= 0 || h <= 0) {
        return false;
    }
    if (osd->surf_bmp && osd->surf_dc && osd->surf_px && osd->surf_w == w && osd->surf_h == h) {
        memset(osd->surf_px, 0, (size_t)w * (size_t)h * sizeof(uint32_t));
        return true;
    }
    kc_osd_free_surface(osd);

    HDC ref = GetDC(NULL);
    if (!ref) {
        return false;
    }
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HBITMAP bmp = CreateDIBSection(ref, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    HDC dc = bmp ? CreateCompatibleDC(ref) : NULL;
    ReleaseDC(NULL, ref);
    if (!bmp || !dc || !bits) {
        if (dc) DeleteDC(dc);
        if (bmp) DeleteObject(bmp);
        return false;
    }
    osd->surf_bmp = bmp;
    osd->surf_dc = dc;
    osd->surf_old_bmp = SelectObject(dc, bmp);
    osd->surf_px = (uint32_t *)bits;
    osd->surf_w = w;
    osd->surf_h = h;
    memset(osd->surf_px, 0, (size_t)w * (size_t)h * sizeof(uint32_t));
    return true;
}

static void kc_osd_free_capture(kc_osd_t *osd) {
    if (!osd) {
        return;
    }
    if (osd->cap_dc) {
        if (osd->cap_old_bmp) {
            SelectObject(osd->cap_dc, osd->cap_old_bmp);
            osd->cap_old_bmp = NULL;
        }
        DeleteDC(osd->cap_dc);
        osd->cap_dc = NULL;
    }
    if (osd->cap_bmp) {
        DeleteObject(osd->cap_bmp);
        osd->cap_bmp = NULL;
    }
    osd->cap_px = NULL;
    osd->cap_w = 0;
    osd->cap_h = 0;
}

static bool kc_osd_ensure_capture(kc_osd_t *osd, int w, int h) {
    if (!osd || w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        return false;
    }
    if (osd->cap_bmp && osd->cap_dc && osd->cap_px && osd->cap_w == w && osd->cap_h == h) {
        return true;
    }
    kc_osd_free_capture(osd);

    HDC ref = GetDC(NULL);
    if (!ref) {
        return false;
    }
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HBITMAP bmp = CreateDIBSection(ref, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    HDC dc = bmp ? CreateCompatibleDC(ref) : NULL;
    ReleaseDC(NULL, ref);
    if (!bmp || !dc || !bits) {
        if (dc) DeleteDC(dc);
        if (bmp) DeleteObject(bmp);
        return false;
    }
    osd->cap_bmp = bmp;
    osd->cap_dc = dc;
    osd->cap_old_bmp = SelectObject(dc, bmp);
    osd->cap_px = (uint32_t *)bits;
    osd->cap_w = w;
    osd->cap_h = h;
    return true;
}

static void kc_osd_free_backdrop(kc_osd_t *osd) {
    if (!osd) {
        return;
    }
    kc_osd_free_capture(osd);
    free(osd->bg_px);
    free(osd->bg_blur_px);
    osd->bg_px = NULL;
    osd->bg_blur_px = NULL;
    osd->bg_w = 0;
    osd->bg_h = 0;
    osd->bg_x = 0;
    osd->bg_y = 0;
    osd->has_bg = false;
}

static bool kc_osd_ensure_backdrop(kc_osd_t *osd, int w, int h) {
    if (!osd || w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        return false;
    }
    if (osd->bg_px && osd->bg_blur_px && osd->bg_w == w && osd->bg_h == h) {
        return true;
    }
    kc_osd_free_backdrop(osd);
    size_t bytes = (size_t)w * (size_t)h * sizeof(uint32_t);
    uint32_t *raw = (uint32_t *)malloc(bytes);
    uint32_t *blur = (uint32_t *)malloc(bytes);
    if (!raw || !blur) {
        free(raw);
        free(blur);
        return false;
    }
    osd->bg_px = raw;
    osd->bg_blur_px = blur;
    osd->bg_w = w;
    osd->bg_h = h;
    return true;
}

static void kc_osd_box_blur_pass(const uint32_t *src, uint32_t *tmp, uint32_t *dst,
                                 int w, int h, int rad) {
    if (rad <= 0 || w <= 0 || h <= 0) {
        if (dst != src && w > 0 && h > 0) {
            memcpy(dst, src, (size_t)w * (size_t)h * sizeof(uint32_t));
        }
        return;
    }
    uint32_t win = (uint32_t)(rad * 2 + 1);
    uint32_t half = win / 2U;

    /* Horizontal sliding-window pass: src -> tmp */
    for (int y = 0; y < h; ++y) {
        const uint32_t *srow = src + (size_t)y * (size_t)w;
        uint32_t *trow = tmp + (size_t)y * (size_t)w;
        uint32_t sr = 0U, sg = 0U, sb = 0U;
        for (int k = -rad; k <= rad; ++k) {
            int sx = (k < 0) ? 0 : ((k >= w) ? (w - 1) : k);
            uint32_t p = srow[sx];
            sr += (p >> 16) & 0xFFU;
            sg += (p >> 8) & 0xFFU;
            sb += p & 0xFFU;
        }
        for (int x = 0; x < w; ++x) {
            uint32_t rr = (sr + half) / win;
            uint32_t gg = (sg + half) / win;
            uint32_t bb = (sb + half) / win;
            trow[x] = 0xFF000000U | (rr << 16) | (gg << 8) | bb;

            int in_x = x + rad + 1;
            if (in_x >= w) in_x = w - 1;
            int out_x = x - rad;
            if (out_x < 0) out_x = 0;
            uint32_t pin = srow[in_x];
            uint32_t pout = srow[out_x];
            sr = sr + ((pin >> 16) & 0xFFU) - ((pout >> 16) & 0xFFU);
            sg = sg + ((pin >> 8) & 0xFFU) - ((pout >> 8) & 0xFFU);
            sb = sb + (pin & 0xFFU) - (pout & 0xFFU);
        }
    }

    /* Vertical sliding-window pass: tmp -> dst */
    for (int x = 0; x < w; ++x) {
        uint32_t sr = 0U, sg = 0U, sb = 0U;
        for (int k = -rad; k <= rad; ++k) {
            int sy = (k < 0) ? 0 : ((k >= h) ? (h - 1) : k);
            uint32_t p = tmp[(size_t)sy * (size_t)w + (size_t)x];
            sr += (p >> 16) & 0xFFU;
            sg += (p >> 8) & 0xFFU;
            sb += p & 0xFFU;
        }
        for (int y = 0; y < h; ++y) {
            uint32_t rr = (sr + half) / win;
            uint32_t gg = (sg + half) / win;
            uint32_t bb = (sb + half) / win;
            dst[(size_t)y * (size_t)w + (size_t)x] = 0xFF000000U | (rr << 16) | (gg << 8) | bb;

            int in_y = y + rad + 1;
            if (in_y >= h) in_y = h - 1;
            int out_y = y - rad;
            if (out_y < 0) out_y = 0;
            uint32_t pin = tmp[(size_t)in_y * (size_t)w + (size_t)x];
            uint32_t pout = tmp[(size_t)out_y * (size_t)w + (size_t)x];
            sr = sr + ((pin >> 16) & 0xFFU) - ((pout >> 16) & 0xFFU);
            sg = sg + ((pin >> 8) & 0xFFU) - ((pout >> 8) & 0xFFU);
            sb = sb + (pin & 0xFFU) - (pout & 0xFFU);
        }
    }
}

static void kc_osd_blur_backdrop(kc_osd_t *osd) {
    if (!osd || !osd->bg_px || !osd->bg_blur_px || osd->bg_w <= 0 || osd->bg_h <= 0) {
        return;
    }
    size_t bytes = (size_t)osd->bg_w * (size_t)osd->bg_h * sizeof(uint32_t);
    uint32_t *tmp = (uint32_t *)malloc(bytes);
    if (!tmp) {
        memcpy(osd->bg_blur_px, osd->bg_px, bytes);
        return;
    }
    /* Content-aware variance-adaptive diffusion (iOS 27): clear on smooth walls, softer on busy code/grids */
    int sx0 = (osd->pill_w > 0 && osd->pad_x >= 0) ? osd->pad_x : 0;
    int sy0 = (osd->pill_h > 0 && osd->pad_top >= 0) ? osd->pad_top : 0;
    int sx1 = (osd->pill_w > 0) ? (sx0 + osd->pill_w) : osd->bg_w;
    int sy1 = (osd->pill_h > 0) ? (sy0 + osd->pill_h) : osd->bg_h;
    if (sx1 > osd->bg_w) sx1 = osd->bg_w;
    if (sy1 > osd->bg_h) sy1 = osd->bg_h;
    double lsum = 0.0, lsum2 = 0.0;
    int lcnt = 0;
    for (int sy = sy0; sy < sy1; sy += 4) {
        const uint32_t *srow = osd->bg_px + (size_t)sy * (size_t)osd->bg_w;
        for (int sx = sx0; sx < sx1; sx += 4) {
            uint32_t p = srow[sx];
            double l = (0.299 * (double)((p >> 16) & 0xFFU) +
                        0.587 * (double)((p >> 8) & 0xFFU) +
                        0.114 * (double)(p & 0xFFU)) / 255.0;
            lsum += l;
            lsum2 += l * l;
            lcnt++;
        }
    }
    float busy = 0.0f;
    if (lcnt > 1) {
        double mean = lsum / (double)lcnt;
        double var = (lsum2 / (double)lcnt) - (mean * mean);
        double std_l = (var > 0.0) ? sqrt(var) : 0.0;
        busy = kc_osd_clampf(((float)std_l - 0.07f) / 0.20f, 0.0f, 1.0f);
    }
    int base_r1 = 2 + (int)(busy * 2.4f + 0.5f);
    int base_r2 = 1 + (int)(busy * 2.0f + 0.5f);
    int r1 = kc_osd_scale(osd, base_r1);
    int r2 = kc_osd_scale(osd, base_r2);
    if (r1 < 1) r1 = 1;
    if (r1 > 16) r1 = 16;
    if (r2 < 1) r2 = 1;
    if (r2 > 16) r2 = 16;
    kc_osd_box_blur_pass(osd->bg_px, tmp, osd->bg_blur_px, osd->bg_w, osd->bg_h, r1);
    kc_osd_box_blur_pass(osd->bg_blur_px, tmp, osd->bg_blur_px, osd->bg_w, osd->bg_h, r2);
    free(tmp);
}

static void kc_osd_sample_rgb(const uint32_t *px, int w, int h, float fx, float fy,
                              float *out_r, float *out_g, float *out_b) {
    float cx = kc_osd_clampf(fx - 0.5f, 0.0f, (float)(w - 1));
    float cy = kc_osd_clampf(fy - 0.5f, 0.0f, (float)(h - 1));
    int x0 = (int)floorf(cx);
    int y0 = (int)floorf(cy);
    if (x0 < 0) x0 = 0;
    if (x0 >= w) x0 = w - 1;
    if (y0 < 0) y0 = 0;
    if (y0 >= h) y0 = h - 1;
    int x1 = (x0 + 1 < w) ? (x0 + 1) : x0;
    int y1 = (y0 + 1 < h) ? (y0 + 1) : y0;
    float tx = cx - (float)x0;
    float ty = cy - (float)y0;
    float itx = 1.0f - tx;
    float ity = 1.0f - ty;

    uint32_t p00 = px[(size_t)y0 * (size_t)w + (size_t)x0];
    uint32_t p10 = px[(size_t)y0 * (size_t)w + (size_t)x1];
    uint32_t p01 = px[(size_t)y1 * (size_t)w + (size_t)x0];
    uint32_t p11 = px[(size_t)y1 * (size_t)w + (size_t)x1];

    float w00 = itx * ity;
    float w10 = tx * ity;
    float w01 = itx * ty;
    float w11 = tx * ty;

    *out_r = (float)((p00 >> 16) & 0xFFU) * w00 + (float)((p10 >> 16) & 0xFFU) * w10 +
             (float)((p01 >> 16) & 0xFFU) * w01 + (float)((p11 >> 16) & 0xFFU) * w11;
    *out_g = (float)((p00 >> 8) & 0xFFU) * w00 + (float)((p10 >> 8) & 0xFFU) * w10 +
             (float)((p01 >> 8) & 0xFFU) * w01 + (float)((p11 >> 8) & 0xFFU) * w11;
    *out_b = (float)(p00 & 0xFFU) * w00 + (float)(p10 & 0xFFU) * w10 +
             (float)(p01 & 0xFFU) * w01 + (float)(p11 & 0xFFU) * w11;
}

static bool kc_osd_capture_backdrop(kc_osd_t *osd, int dy, bool force) {
    if (!osd || osd->width_px <= 0 || osd->height_px <= 0) {
        return false;
    }
    int w = osd->width_px;
    int h = osd->height_px;
    int cap_x = osd->base_x;
    int cap_y = osd->base_y + dy;
    if (osd->visible && !osd->capture_excluded) {
        bool had_bg = osd->has_bg;
        RECT wr;
        if (!osd->hwnd || !GetWindowRect(osd->hwnd, &wr)) {
            kc_osd_free_backdrop(osd);
            return had_bg;
        }
        bool disjoint = (cap_x + w <= wr.left) || (wr.right <= cap_x) ||
                        (cap_y + h <= wr.top) || (wr.bottom <= cap_y);
        if (!disjoint) {
            kc_osd_free_backdrop(osd);
            return had_bg;
        }
    }
    if (!kc_osd_ensure_capture(osd, w, h) || !kc_osd_ensure_backdrop(osd, w, h)) {
        osd->has_bg = false;
        return false;
    }
    HDC screen_dc = GetDC(NULL);
    if (!screen_dc) {
        osd->has_bg = false;
        return false;
    }
    BOOL ok = BitBlt(osd->cap_dc, 0, 0, w, h, screen_dc, cap_x, cap_y, SRCCOPY);
    ReleaseDC(NULL, screen_dc);
    if (!ok) {
        osd->has_bg = false;
        return false;
    }
    GdiFlush();
    size_t bytes = (size_t)w * (size_t)h * sizeof(uint32_t);
    if (!force && osd->has_bg && osd->bg_w == w && osd->bg_h == h &&
        memcmp(osd->cap_px, osd->bg_px, bytes) == 0) {
        osd->bg_x = cap_x;
        osd->bg_y = cap_y;
        return false;
    }
    memcpy(osd->bg_px, osd->cap_px, bytes);
    osd->bg_x = cap_x;
    osd->bg_y = cap_y;
    kc_osd_blur_backdrop(osd);
    osd->has_bg = true;
    return true;
}

static uint32_t kc_osd_text_cov_2x(const uint32_t *src, int sw, int box_w, int box_h, int x, int y) {
    if (x < 0 || y < 0 || x >= box_w || y >= box_h) {
        return 0U;
    }
    const uint32_t *r0 = src + (size_t)(y * 2) * (size_t)sw;
    const uint32_t *r1 = r0 + sw;
    uint32_t g00 = (r0[x * 2] >> 8) & 0xFFU;
    uint32_t g01 = (r0[x * 2 + 1] >> 8) & 0xFFU;
    uint32_t g10 = (r1[x * 2] >> 8) & 0xFFU;
    uint32_t g11 = (r1[x * 2 + 1] >> 8) & 0xFFU;
    return (g00 + g01 + g10 + g11 + 2U) >> 2;
}

static void kc_osd_draw_text_2x(kc_osd_t *osd,
                                HFONT font2x,
                                const wchar_t *text,
                                int len,
                                int dst_x,
                                int dst_y,
                                int box_w,
                                int box_h,
                                COLORREF col,
                                UINT dt_flags) {
    if (!osd || !osd->surf_px || !font2x || !text || len <= 0 || box_w <= 0 || box_h <= 0) {
        return;
    }
    if (dst_x >= osd->surf_w || dst_y >= osd->surf_h || dst_x + box_w <= 0 || dst_y + box_h <= 0) {
        return;
    }
    int sw = box_w * 2;
    int sh = box_h * 2;
    if (sw > 4096 || sh > 512) { /* 380 px wide at 500% scaling, drawn at twice the size */
        return;
    }

    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = sw;
    bi.bmiHeader.biHeight = -sh;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    HBITMAP bmp = CreateDIBSection(osd->surf_dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        return;
    }
    HDC dc = CreateCompatibleDC(osd->surf_dc);
    if (!dc) {
        DeleteObject(bmp);
        return;
    }
    HGDIOBJ obmp = SelectObject(dc, bmp);
    memset(bits, 0, (size_t)sw * (size_t)sh * sizeof(uint32_t));

    HGDIOBJ ofnt = SelectObject(dc, font2x);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    RECT r2 = {0, 0, sw, sh};
    DrawTextW(dc, text, len, &r2, dt_flags | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, ofnt);
    GdiFlush();

    uint8_t sr = GetRValue(col);
    uint8_t sg = GetGValue(col);
    uint8_t sb = GetBValue(col);
    const uint32_t *src = (const uint32_t *)bits;
    /* Pre-pass: silky 5-tap Gaussian optical text halo reusing the existing 2x DIB */
    {
        uint8_t sh_r = osd->dark_mode ? 4U : 255U;
        uint8_t sh_g = osd->dark_mode ? 6U : 255U;
        uint8_t sh_b = osd->dark_mode ? 10U : 255U;
        uint32_t sh_mul = osd->dark_mode ? 108U : 84U;
        for (int y = 0; y < box_h; ++y) {
            int dy = dst_y + y;
            if (dy < 0 || dy >= osd->surf_h) continue;
            uint32_t *drow = osd->surf_px + (size_t)dy * (size_t)osd->surf_w;
            uint32_t *drow_next = (osd->dark_mode && dy + 1 < osd->surf_h)
                ? (osd->surf_px + (size_t)(dy + 1) * (size_t)osd->surf_w)
                : NULL;
            for (int x = 0; x < box_w; ++x) {
                int dx = dst_x + x;
                if (dx < 0 || dx >= osd->surf_w) continue;
                uint32_t c0 = kc_osd_text_cov_2x(src, sw, box_w, box_h, x, y);
                uint32_t cl = kc_osd_text_cov_2x(src, sw, box_w, box_h, x - 1, y);
                uint32_t cr = kc_osd_text_cov_2x(src, sw, box_w, box_h, x + 1, y);
                uint32_t cu = kc_osd_text_cov_2x(src, sw, box_w, box_h, x, y - 1);
                uint32_t cd = kc_osd_text_cov_2x(src, sw, box_w, box_h, x, y + 1);
                uint32_t halo = (c0 * 4U + (cl + cr + cu + cd) * 2U + 6U) / 12U;
                if (halo > 0U) {
                    uint8_t sa = (uint8_t)((halo * sh_mul + 127U) / 255U);
                    kc_osd_blend_over(&drow[dx], sh_r, sh_g, sh_b, sa);
                    if (drow_next) {
                        uint8_t sa2 = (uint8_t)((halo * 32U + 127U) / 255U);
                        kc_osd_blend_over(&drow_next[dx], sh_r, sh_g, sh_b, sa2);
                    }
                }
            }
        }
    }
    for (int y = 0; y < box_h; ++y) {
        int dy = dst_y + y;
        if (dy < 0 || dy >= osd->surf_h) continue;
        const uint32_t *r0 = src + (size_t)(y * 2) * (size_t)sw;
        const uint32_t *r1 = r0 + sw;
        uint32_t *drow = osd->surf_px + (size_t)dy * (size_t)osd->surf_w;
        for (int x = 0; x < box_w; ++x) {
            int dx = dst_x + x;
            if (dx < 0 || dx >= osd->surf_w) continue;
            uint32_t g00 = (r0[x * 2] >> 8) & 0xFFU;
            uint32_t g01 = (r0[x * 2 + 1] >> 8) & 0xFFU;
            uint32_t g10 = (r1[x * 2] >> 8) & 0xFFU;
            uint32_t g11 = (r1[x * 2 + 1] >> 8) & 0xFFU;
            uint32_t cov = (g00 + g01 + g10 + g11 + 2U) >> 2;
            if (cov > 0U) {
                kc_osd_blend_over(&drow[dx], sr, sg, sb, (uint8_t)cov);
            }
        }
    }

    SelectObject(dc, obmp);
    DeleteDC(dc);
    DeleteObject(bmp);
}

static void kc_osd_measure_and_place(kc_osd_t *osd) {
    if (!osd || !osd->hwnd) {
        return;
    }
    POINT cur = {0, 0};
    GetCursorPos(&cur);
    HMONITOR mon = MonitorFromPoint(cur, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &mi.rcWork, 0);
    }

    UINT new_dpi = 0U;
    {
        typedef HRESULT (WINAPI *pfn_get_dpi_mon_t)(HMONITOR, int, UINT *, UINT *);
        static bool s_shcore_loaded = false;
        static pfn_get_dpi_mon_t s_get_dpi_mon = NULL;
        if (!s_shcore_loaded) {
            s_shcore_loaded = true;
            HMODULE mod = LoadLibraryExW(L"shcore.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (mod) {
                FARPROC p = GetProcAddress(mod, "GetDpiForMonitor");
                if (p) {
                    memcpy(&s_get_dpi_mon, &p, sizeof(s_get_dpi_mon));
                }
            }
        }
        if (s_get_dpi_mon) {
            UINT dx = 0U, dy = 0U;
            if (SUCCEEDED(s_get_dpi_mon(mon, 0 /* MDT_EFFECTIVE_DPI */, &dx, &dy)) && dx >= 96U) {
                new_dpi = dx;
            }
        }
    }
    if (new_dpi < 96U) {
        new_dpi = GetDpiForWindow(osd->hwnd);
    }
    if (new_dpi < 96U) {
        new_dpi = 96U;
    }
    if (new_dpi != osd->dpi || !osd->font_num_1x || !osd->font_title_2x) {
        osd->dpi = new_dpi;
        kc_osd_rebuild_fonts(osd);
    }

    size_t num_len = 0U;
    const wchar_t *unit_str = NULL;
    bool is_num = kc_osd_split_numeric_title(osd->title, &num_len, &unit_str);
    bool has_strip = kc_osd_has_strip(osd);
    int strip_w = kc_osd_measure_strip_w(osd);
    int unit_gap = kc_osd_scale(osd, 4);

    int line1_w = kc_osd_scale(osd, 60);
    int sub_w = 0;
    HDC hdc = GetDC(NULL);
    if (hdc) {
        HGDIOBJ old_f = SelectObject(hdc, osd->font_title_2x);
        if (is_num) {
            SIZE sn = {0, 0}, su = {0, 0};
            SelectObject(hdc, osd->font_num_2x);
            GetTextExtentPoint32W(hdc, osd->title, (int)num_len, &sn);
            SelectObject(hdc, osd->font_unit_2x);
            GetTextExtentPoint32W(hdc, unit_str, (int)wcslen(unit_str), &su);
            line1_w = (sn.cx + 1) / 2 + unit_gap + (su.cx + 1) / 2;
        } else if (osd->title[0] != L'\0') {
            SIZE st = {0, 0};
            GetTextExtentPoint32W(hdc, osd->title, (int)wcslen(osd->title), &st);
            line1_w = (st.cx + 1) / 2;
        }
        if (osd->subtitle[0] != L'\0') {
            SIZE ss = {0, 0};
            SelectObject(hdc, osd->font_sub_2x);
            GetTextExtentPoint32W(hdc, osd->subtitle, (int)wcslen(osd->subtitle), &ss);
            sub_w = (ss.cx + 1) / 2;
        }
        SelectObject(hdc, old_f);
        ReleaseDC(NULL, hdc);
    }

    int pill_w = 0;
    int pill_h = 0;
    int max_w = kc_osd_scale(osd, 380);
    if (has_strip) {
        int content_w = (line1_w > strip_w) ? line1_w : strip_w;
        if (sub_w > content_w) content_w = sub_w;
        int pad_h = kc_osd_scale(osd, 15);
        int min_w = kc_osd_scale(osd, 108);
        pill_w = content_w + pad_h * 2 + kc_osd_scale(osd, 2);
        if (pill_w < min_w) pill_w = min_w;
        if (pill_w > max_w) pill_w = max_w;
        pill_h = kc_osd_scale(osd, (osd->subtitle[0] != L'\0') ? 64 : 52);
    } else {
        int text_w = (line1_w > sub_w) ? line1_w : sub_w;
        uint8_t nleds = (osd->led_count <= KC_OSD_MAX_LEDS) ? osd->led_count : (uint8_t)KC_OSD_MAX_LEDS;
        int pad_l = kc_osd_scale(osd, 14);
        int bar_w = kc_osd_scale(osd, (nleds == 0U) ? 4 : 5);
        int bar_gap = kc_osd_scale(osd, 12);
        int pad_r = kc_osd_scale(osd, 18);
        int min_w = kc_osd_scale(osd, 118);
        pill_w = pad_l + bar_w + bar_gap + text_w + pad_r + kc_osd_scale(osd, 2);
        if (pill_w < min_w) pill_w = min_w;
        if (pill_w > max_w) pill_w = max_w;
        bool has_line2 = (osd->subtitle[0] != L'\0');
        pill_h = kc_osd_scale(osd, has_line2 ? 56 : 42);
    }

    osd->pill_w = pill_w;
    osd->pill_h = pill_h;
    osd->pad_x = kc_osd_scale(osd, 18);
    osd->pad_top = kc_osd_scale(osd, 12);
    osd->pad_bot = kc_osd_scale(osd, 24);
    osd->width_px = pill_w + osd->pad_x * 2;
    osd->height_px = pill_h + osd->pad_top + osd->pad_bot;

    int margin_x = kc_osd_scale(osd, 24);
    int margin_y = kc_osd_scale(osd, 32);
    int work_w = mi.rcWork.right - mi.rcWork.left;
    int pill_x = mi.rcWork.left + (work_w - pill_w) / 2;
    int pill_y = mi.rcWork.bottom - pill_h - margin_y;
    osd->glide_dir = 1;

    switch (osd->position) {
        case KC_OSD_POS_TOP_CENTER:
            pill_x = mi.rcWork.left + (work_w - pill_w) / 2;
            pill_y = mi.rcWork.top + margin_y;
            osd->glide_dir = -1;
            break;
        case KC_OSD_POS_TOP_RIGHT:
            pill_x = mi.rcWork.right - pill_w - margin_x;
            pill_y = mi.rcWork.top + margin_y;
            osd->glide_dir = -1;
            break;
        case KC_OSD_POS_BOTTOM_RIGHT:
            pill_x = mi.rcWork.right - pill_w - margin_x;
            pill_y = mi.rcWork.bottom - pill_h - margin_y;
            osd->glide_dir = 1;
            break;
        case KC_OSD_POS_BOTTOM_CENTER:
        default:
            pill_x = mi.rcWork.left + (work_w - pill_w) / 2;
            pill_y = mi.rcWork.bottom - pill_h - margin_y;
            osd->glide_dir = 1;
            break;
    }

    if (pill_x < mi.rcWork.left + 8) pill_x = mi.rcWork.left + 8;
    if (pill_x + pill_w > mi.rcWork.right - 8) pill_x = mi.rcWork.right - pill_w - 8;
    if (pill_y < mi.rcWork.top + 8) pill_y = mi.rcWork.top + 8;
    if (pill_y + pill_h > mi.rcWork.bottom - 8) pill_y = mi.rcWork.bottom - pill_h - 8;

    osd->base_x = pill_x - osd->pad_x;
    osd->base_y = pill_y - osd->pad_top;
}

static void kc_osd_render_surface(kc_osd_t *osd) {
    if (!osd || !kc_osd_ensure_surface(osd, osd->width_px, osd->height_px)) {
        return;
    }

    int w = osd->surf_w;
    int h = osd->surf_h;
    int px0 = osd->pad_x;
    int py0 = osd->pad_top;
    int pw = osd->pill_w;
    int ph = osd->pill_h;
    float pill_cx = (float)px0 + (float)pw * 0.5f;
    float pill_cy = (float)py0 + (float)ph * 0.5f;
    float pill_hw = (float)pw * 0.5f;
    float pill_hh = (float)ph * 0.5f;
    float pill_r = (float)kc_osd_scale(osd, 32);
    if (pill_r > pill_hh) pill_r = pill_hh;

    float bevel_w = (float)kc_osd_scale(osd, 16);
    if (bevel_w > pill_r * 0.90f) bevel_w = pill_r * 0.90f;
    if (bevel_w < 2.0f) bevel_w = 2.0f;
    float glass_h = (float)kc_osd_scale(osd, 26);

    float sh_inset = (float)kc_osd_scale(osd, 2);
    float sh_hw = (pill_hw > sh_inset + 1.0f) ? (pill_hw - sh_inset) : 1.0f;
    float sh_hh = (pill_hh > sh_inset + 1.0f) ? (pill_hh - sh_inset) : 1.0f;
    float sh_rad = (pill_r < sh_hh) ? pill_r : sh_hh;
    float sh_dy = (float)kc_osd_scale(osd, 4);
    float sh_sig = (float)kc_osd_scale(osd, 6);
    if (sh_sig < 1.0f) sh_sig = 1.0f;
    float inv_2s = 1.0f / (2.0f * sh_sig * sh_sig);
    float sh_peak = osd->dark_mode ? 0.16f : 0.10f;

    bool has_liquid_bg = (osd->has_bg && osd->bg_px && osd->bg_blur_px &&
                          osd->bg_w == w && osd->bg_h == h);
    float absorb = 0.28f;
    float glaze = 0.24f;
    if (has_liquid_bg) {
        double luma_sum = 0.0;
        double luma_sum2 = 0.0;
        int luma_cnt = 0;
        int sy_end = py0 + ph;
        int sx_end = px0 + pw;
        if (sy_end > h) sy_end = h;
        if (sx_end > w) sx_end = w;
        for (int sy = (py0 > 0) ? py0 : 0; sy < sy_end; sy += 4) {
            const uint32_t *rrow = osd->bg_px + (size_t)sy * (size_t)w;
            for (int sx = (px0 > 0) ? px0 : 0; sx < sx_end; sx += 4) {
                uint32_t rp = rrow[sx];
                double l = (0.299 * (double)((rp >> 16) & 0xFFU) +
                            0.587 * (double)((rp >> 8) & 0xFFU) +
                            0.114 * (double)(rp & 0xFFU)) / 255.0;
                luma_sum += l;
                luma_sum2 += l * l;
                luma_cnt++;
            }
        }
        float avg_luma = (luma_cnt > 0) ? (float)(luma_sum / (double)luma_cnt) : 0.5f;
        avg_luma = kc_osd_clampf(avg_luma, 0.0f, 1.0f);
        float busy = 0.0f;
        if (luma_cnt > 1) {
            double var = (luma_sum2 / (double)luma_cnt) - ((double)avg_luma * (double)avg_luma);
            double std_l = (var > 0.0) ? sqrt(var) : 0.0;
            busy = kc_osd_clampf(((float)std_l - 0.07f) / 0.20f, 0.0f, 1.0f);
        }
        absorb = kc_osd_clampf(0.18f + 0.44f * avg_luma + 0.08f * busy, 0.18f, 0.70f);
        glaze = kc_osd_clampf(0.14f + 0.36f * (1.0f - avg_luma) + 0.08f * busy, 0.14f, 0.62f);
    }

    COLORREF bg_c = osd->dark_mode ? RGB(16, 17, 22) : RGB(250, 251, 254);
    uint8_t bg_a = osd->dark_mode ? 186U : 202U;
    COLORREF glow_c = (osd->led_count > 0U) ? osd->led_colors[0]
                    : ((osd->accent != 0U) ? osd->accent : RGB(255, 107, 58));

    bool has_strip = kc_osd_has_strip(osd);
    bool has_sub = (osd->subtitle[0] != L'\0');
    int strip_w = kc_osd_measure_strip_w(osd);
    uint8_t nleds = (osd->led_count <= KC_OSD_MAX_LEDS) ? osd->led_count : (uint8_t)KC_OSD_MAX_LEDS;
    int pad_l = kc_osd_scale(osd, 14);
    int bar_w = kc_osd_scale(osd, (nleds == 0U) ? 4 : 5);
    int bar_x = px0 + pad_l;
    float bar_cx = (float)bar_x + (float)bar_w * 0.5f;
    float cy_led = (float)py0 + (float)kc_osd_scale(osd, has_sub ? 34 : 37) + 0.5f;

    int dot_d = 0;
    int slot_gap = 0;
    int slot_x[KC_OSD_MAX_STAGES] = {0};
    int slot_w[KC_OSD_MAX_STAGES] = {0};

    float glow_x[KC_OSD_MAX_STAGES];
    float glow_y[KC_OSD_MAX_STAGES];
    float glow_rc[KC_OSD_MAX_STAGES];
    float glow_gc[KC_OSD_MAX_STAGES];
    float glow_bc[KC_OSD_MAX_STAGES];
    int glow_cnt = 0;
    float glow_r = 0.0f;
    float glow_peak = 0.0f;
    if (has_strip) {
        int strip_x0 = px0 + (pw - strip_w) / 2;
        dot_d = kc_osd_scale(osd, osd->strip_pill_active ? 5 : 6);
        int act_w = kc_osd_scale(osd, osd->strip_pill_active ? 13 : 6);
        slot_gap = kc_osd_scale(osd, osd->strip_pill_active ? 4 : 5);
        int dx_cur = strip_x0;
        for (uint8_t i = 0U; i < osd->strip_count && i < KC_OSD_MAX_STAGES; ++i) {
            bool lit = ((osd->strip_lit_mask & (uint8_t)(1U << i)) != 0U);
            int sw_slot = (osd->strip_pill_active && lit) ? act_w : dot_d;
            slot_x[i] = dx_cur;
            slot_w[i] = sw_slot;
            if (lit && glow_cnt < (int)KC_OSD_MAX_STAGES) {
                COLORREF sc = osd->strip_colors[i];
                glow_x[glow_cnt] = (float)dx_cur + (float)sw_slot * 0.5f;
                glow_y[glow_cnt] = cy_led;
                glow_rc[glow_cnt] = (float)GetRValue(sc);
                glow_gc[glow_cnt] = (float)GetGValue(sc);
                glow_bc[glow_cnt] = (float)GetBValue(sc);
                glow_cnt++;
            }
            dx_cur += sw_slot + slot_gap;
        }
        glow_r = (float)kc_osd_scale(osd, 30);
        glow_peak = (osd->dark_mode ? 0.22f : 0.11f) / (float)(glow_cnt > 0 ? glow_cnt : 1);
    } else {
        glow_x[0] = bar_cx;
        glow_y[0] = pill_cy;
        glow_rc[0] = (float)GetRValue(glow_c);
        glow_gc[0] = (float)GetGValue(glow_c);
        glow_bc[0] = (float)GetBValue(glow_c);
        glow_cnt = 1;
        glow_r = (float)kc_osd_scale(osd, 38);
        glow_peak = osd->dark_mode ? 0.18f : 0.10f;
    }
    float glow_r2 = glow_r * glow_r;

    float bg_r = (float)GetRValue(bg_c);
    float bg_g = (float)GetGValue(bg_c);
    float bg_b = (float)GetBValue(bg_c);
    float inv_ph = (ph > 0) ? (1.0f / (float)ph) : 0.0f;

    /* Pass 1: Feather-light inset squircle shadow + iOS 27 Liquid Glass meniscus + dual-lobe GGX specular */
    for (int y = 0; y < h; ++y) {
        float fy = (float)y + 0.5f;
        float vy = kc_osd_clampf((fy - (float)py0) * inv_ph, 0.0f, 1.0f);
        uint32_t *row = osd->surf_px + (size_t)y * (size_t)w;
        for (int x = 0; x < w; ++x) {
            float fx = (float)x + 0.5f;
            float nx = 0.0f;
            float ny = 0.0f;
            float d = kc_osd_sdf_squircle(fx, fy, pill_cx, pill_cy, pill_hw, pill_hh, pill_r, &nx, &ny);
            float cov = kc_osd_clampf(0.5f - d, 0.0f, 1.0f);

            if (cov < 1.0f) {
                float ds = kc_osd_sdf_squircle(fx, fy, pill_cx, pill_cy + sh_dy, sh_hw, sh_hh, sh_rad, NULL, NULL);
                float s = (ds >= 0.0f) ? expf(-(ds * ds) * inv_2s) : 1.0f;
                int sh_a = (int)(s * sh_peak * (1.0f - cov) * 255.0f + 0.5f);
                if (sh_a > 0) {
                    if (sh_a > 255) sh_a = 255;
                    row[x] = ((uint32_t)sh_a << 24);
                }
            }

            if (d < 1.0f && cov > 0.0f) {
                float depth = (d < 0.0f) ? (-d) : 0.0f;
                float u = kc_osd_clampf(depth / bevel_w, 0.0f, 1.0f);
                float s = 0.0f;
                float c = 1.0f;
                if (u < 0.999f) {
                    /* Exact Apple convex squircle meniscus slope (1 - (1 - u)^4)^(1/4) */
                    float u_eff = (u < 0.015f) ? 0.015f : u;
                    float w1 = 1.0f - u_eff;
                    float w1_2 = w1 * w1;
                    float w1_3 = w1_2 * w1;
                    float w1_4 = w1_2 * w1_2;
                    float base = 1.0f - w1_4;
                    if (base < 1e-4f) base = 1e-4f;
                    float m = w1_3 / powf(base, 0.75f);
                    float inv_n = 1.0f / sqrtf(1.0f + m * m);
                    s = m * inv_n;
                    c = inv_n;
                }
                float rim_t = (1.0f - u) * (1.0f - u);

                float pr;
                float pg;
                float pb;
                float px_a;
                if (has_liquid_bg) {
                    float mfx = fx - (fx - pill_cx) * 0.055f;
                    float mfy = fy - (fy - pill_cy) * 0.055f;
                    if (s > 0.002f) {
                        /* Exact 3D Snell refraction with smooth Cauchy dispersion (IOR 1.45 / 1.52 / 1.61) */
                        float sh_r = kc_osd_snell_shift(s, c, 0.6897f, glass_h);
                        float sh_g = kc_osd_snell_shift(s, c, 0.6579f, glass_h);
                        float sh_b = kc_osd_snell_shift(s, c, 0.6211f, glass_h);
                        float br, bg_v, bb;
                        float sr_r, sr_g, sr_b, unused_a, unused_b;
                        kc_osd_sample_rgb(osd->bg_blur_px, w, h, mfx - nx * sh_g, mfy - ny * sh_g,
                                          &br, &bg_v, &bb);
                        kc_osd_sample_rgb(osd->bg_px, w, h, mfx - nx * sh_r, mfy - ny * sh_r,
                                          &sr_r, &unused_a, &unused_b);
                        kc_osd_sample_rgb(osd->bg_px, w, h, mfx - nx * sh_g, mfy - ny * sh_g,
                                          &unused_a, &sr_g, &unused_b);
                        kc_osd_sample_rgb(osd->bg_px, w, h, mfx - nx * sh_b, mfy - ny * sh_b,
                                          &unused_a, &unused_b, &sr_b);
                        float sharp_w = kc_osd_clampf(rim_t * 1.15f, 0.0f, 0.86f);
                        pr = br + (sr_r - br) * sharp_w;
                        pg = bg_v + (sr_g - bg_v) * sharp_w;
                        pb = bb + (sr_b - bb) * sharp_w;
                    } else {
                        kc_osd_sample_rgb(osd->bg_blur_px, w, h, mfx, mfy, &pr, &pg, &pb);
                    }

                    /* Vivid vibrancy boost + colored rim light-piping */
                    float luma = 0.299f * pr + 0.587f * pg + 0.114f * pb;
                    float vib = osd->dark_mode ? 1.32f : 1.28f;
                    float pipe_gain = 1.0f + 0.24f * rim_t * (1.0f - u);
                    pr = kc_osd_clampf((luma + (pr - luma) * vib) * pipe_gain, 0.0f, 255.0f);
                    pg = kc_osd_clampf((luma + (pg - luma) * vib) * pipe_gain, 0.0f, 255.0f);
                    pb = kc_osd_clampf((luma + (pb - luma) * vib) * pipe_gain, 0.0f, 255.0f);

                    /* Non-milky Beer-Lambert crystal absorption (dark) / icy glaze (light) */
                    if (osd->dark_mode) {
                        float local_abs = absorb * (1.0f - 0.62f * rim_t);
                        if (local_abs < 0.04f) local_abs = 0.04f;
                        pr = pr * (1.0f - local_abs) + 10.0f * local_abs;
                        pg = pg * (1.0f - local_abs) + 13.0f * local_abs;
                        pb = pb * (1.0f - local_abs) + 20.0f * local_abs;
                    } else {
                        float local_gl = glaze * (1.0f - 0.72f * rim_t);
                        if (local_gl < 0.03f) local_gl = 0.03f;
                        pr = pr * (1.0f - local_gl) + 252.0f * local_gl;
                        pg = pg * (1.0f - local_gl) + 254.0f * local_gl;
                        pb = pb * (1.0f - local_gl) + 255.0f * local_gl;
                    }
                    px_a = 255.0f;
                } else {
                    pr = bg_r;
                    pg = bg_g;
                    pb = bg_b;
                    px_a = (float)bg_a;
                    if (osd->dark_mode) {
                        float lift = (1.0f - vy) * 11.0f;
                        pr += lift;
                        pg += lift;
                        pb += lift * 1.15f;
                    } else {
                        float lift = (1.0f - vy) * 4.0f;
                        pr += lift;
                        pg += lift;
                        pb += lift;
                    }
                }

                /* Subtle curved overhead dome crown sheen */
                {
                    float hx = (pill_hw > 1.0f) ? ((fx - pill_cx) / pill_hw) : 0.0f;
                    float dome_y = kc_osd_clampf(1.0f - vy * 2.4f, 0.0f, 1.0f);
                    float dome = dome_y * dome_y * (1.0f - 0.35f * hx * hx);
                    float k_dome = dome * (osd->dark_mode ? 0.07f : 0.11f);
                    pr += (255.0f - pr) * k_dome;
                    pg += (255.0f - pg) * k_dome;
                    pb += (255.0f - pb) * k_dome;
                }

                /* Schlick Fresnel grazing rim luminosity */
                {
                    float omc = 1.0f - c;
                    float fresnel = omc * omc * omc;
                    float fk = fresnel * (osd->dark_mode ? 0.16f : 0.22f);
                    pr += (255.0f - pr) * fk;
                    pg += (255.0f - pg) * fk;
                    pb += (255.0f - pb) * fk;
                }

                if (glow_cnt > 0) {
                    float ga_sum = 0.0f;
                    float gr_sum = 0.0f;
                    float gg_sum = 0.0f;
                    float gb_sum = 0.0f;
                    for (int g = 0; g < glow_cnt; ++g) {
                        float gdx = fx - glow_x[g];
                        float gdy = fy - glow_y[g];
                        float gdist2 = gdx * gdx + gdy * gdy;
                        if (gdist2 < glow_r2) {
                            float gt = 1.0f - sqrtf(gdist2) / glow_r;
                            float ga = gt * gt * glow_peak;
                            gr_sum += glow_rc[g] * ga;
                            gg_sum += glow_gc[g] * ga;
                            gb_sum += glow_bc[g] * ga;
                            ga_sum += ga;
                        }
                    }
                    if (ga_sum > 0.0f) {
                        float inv_ga = 1.0f / ga_sum;
                        float k = (ga_sum > 0.28f) ? 0.28f : ga_sum;
                        pr = pr * (1.0f - k) + (gr_sum * inv_ga) * k;
                        pg = pg * (1.0f - k) + (gg_sum * inv_ga) * k;
                        pb = pb * (1.0f - k) + (gb_sum * inv_ga) * k;
                        if (!has_liquid_bg) {
                            px_a += k * (osd->dark_mode ? 28.0f : 18.0f);
                        }
                    }
                }

                /* iOS 27 darkened outer glass edge + blazing dual-lobe GGX specular meniscus */
                if (d >= -7.5f) {
                    float d1 = kc_osd_clampf(nx * (-0.62f) + ny * (-0.785f), 0.0f, 1.0f);
                    float d2 = kc_osd_clampf(nx * 0.62f + ny * 0.785f, 0.0f, 1.0f);
                    float s1_w = d1 * d1;
                    float s1_s = s1_w * s1_w * s1_w;
                    float s2_w = d2 * d2;
                    float s2_s = s2_w * s2_w * s2_w;

                    /* Soft internal bezel caustic wall */
                    if (d >= -7.5f && d <= -1.0f) {
                        float iw = kc_osd_clampf(1.0f - fabsf(d + 3.0f) / 3.8f, 0.0f, 1.0f);
                        float ik = iw * iw * (s1_w * (osd->dark_mode ? 0.22f : 0.26f) +
                                              s2_w * (osd->dark_mode ? 0.14f : 0.18f));
                        pr += (248.0f - pr) * ik;
                        pg += (251.0f - pg) * ik;
                        pb += (255.0f - pb) * ik;
                    }

                    /* Signature iOS 27 darkened outer rim anchor */
                    if (d >= -0.45f && d <= 0.45f) {
                        float rd_w = kc_osd_clampf(1.0f - fabsf(d - 0.02f) / 0.48f, 0.0f, 1.0f);
                        float spec_mask = kc_osd_clampf(s1_w + s2_w * 0.75f, 0.0f, 1.0f);
                        float rd_k = osd->dark_mode
                            ? (rd_w * (0.34f - 0.16f * spec_mask))
                            : (rd_w * (0.24f - 0.14f * spec_mask));
                        pr *= (1.0f - rd_k);
                        pg *= (1.0f - rd_k);
                        pb *= (1.0f - rd_k);
                    }

                    /* Blazing dual-lobe inner specular meniscus lip */
                    if (d >= -2.2f && d <= -0.15f) {
                        float top_g = kc_osd_clampf(-ny, 0.0f, 1.0f);
                        float top_spec = top_g * top_g * 0.12f;
                        float ei = kc_osd_clampf(1.0f - fabsf(d + 0.95f) / 1.05f, 0.0f, 1.0f);
                        if (osd->dark_mode) {
                            float glint = ei * (0.08f + 0.36f * s1_w + 0.62f * s1_s +
                                                0.22f * s2_w + 0.48f * s2_s + top_spec);
                            if (glint > 0.96f) glint = 0.96f;
                            pr += (252.0f - pr) * glint;
                            pg += (254.0f - pg) * glint;
                            pb += (255.0f - pb) * glint;
                            if (!has_liquid_bg) {
                                px_a = px_a * (1.0f - glint) + 242.0f * glint;
                            }
                        } else {
                            float glint = ei * (0.24f + 0.40f * s1_w + 0.68f * s1_s +
                                                0.26f * s2_w + 0.52f * s2_s + top_spec);
                            if (glint > 0.98f) glint = 0.98f;
                            pr += (255.0f - pr) * glint;
                            pg += (255.0f - pg) * glint;
                            pb += (255.0f - pb) * glint;
                            if (!has_liquid_bg) {
                                px_a = px_a * (1.0f - glint) + 246.0f * glint;
                            }
                        }
                    }
                }

                int ir = (int)(pr + 0.5f); if (ir < 0) ir = 0; if (ir > 255) ir = 255;
                int ig = (int)(pg + 0.5f); if (ig < 0) ig = 0; if (ig > 255) ig = 255;
                int ib = (int)(pb + 0.5f); if (ib < 0) ib = 0; if (ib > 255) ib = 255;
                if (px_a < 0.0f) px_a = 0.0f;
                if (px_a > 255.0f) px_a = 255.0f;
                uint8_t sa = (uint8_t)(px_a * cov + 0.5f);
                kc_osd_blend_over(&row[x], (uint8_t)ir, (uint8_t)ig, (uint8_t)ib, sa);
            }
        }
    }

    /* Pass 2: Slim left SDF accent bar (only for Profile / Assist / generic notices) */
    if (!has_strip) {
        uint8_t draw_cnt = (nleds == 0U) ? 1U : nleds;
        int total_h = (draw_cnt == 1U) ? kc_osd_scale(osd, 26)
                    : ((draw_cnt == 2U) ? kc_osd_scale(osd, 27) : kc_osd_scale(osd, 28));
        int seg_gap = (draw_cnt > 1U) ? kc_osd_scale(osd, (draw_cnt == 2U) ? 3 : 2) : 0;
        int top_y = py0 + (ph - total_h) / 2;
        int seg_h = (total_h - (int)(draw_cnt - 1U) * seg_gap) / (int)draw_cnt;
        float r_cap = (float)bar_w * 0.5f;

        for (uint8_t k = 0U; k < draw_cnt; ++k) {
            COLORREF scol = (nleds == 0U) ? glow_c : osd->led_colors[k];
            uint8_t lr = GetRValue(scol);
            uint8_t lg = GetGValue(scol);
            uint8_t lb = GetBValue(scol);
            bool need_ring = (!osd->dark_mode && lr > 235U && lg > 235U && lb > 235U);
            int sy = top_y + (int)k * (seg_h + seg_gap);
            int sy_end = (k + 1U == draw_cnt) ? (top_y + total_h) : (sy + seg_h);
            float sh = (float)(sy_end - sy);
            float cy_seg = (float)sy + sh * 0.5f;
            float hh_seg = sh * 0.5f;
            float hw_seg = (float)bar_w * 0.5f;
            float cr = (r_cap < hh_seg) ? r_cap : hh_seg;

            int y0 = sy - 2; if (y0 < 0) y0 = 0;
            int y1 = sy_end + 2; if (y1 > h) y1 = h;
            int x0 = bar_x - 2; if (x0 < 0) x0 = 0;
            int x1 = bar_x + bar_w + 2; if (x1 > w) x1 = w;
            for (int y = y0; y < y1; ++y) {
                float fy = (float)y + 0.5f;
                uint32_t *row = osd->surf_px + (size_t)y * (size_t)w;
                for (int x = x0; x < x1; ++x) {
                    float fx = (float)x + 0.5f;
                    float d = kc_osd_sdf_round_rect(fx, fy, bar_cx, cy_seg, hw_seg, hh_seg, cr);
                    if (need_ring && d >= -0.7f && d <= 0.9f) {
                        float ra = kc_osd_clampf(1.0f - fabsf(d - 0.1f) / 0.8f, 0.0f, 1.0f);
                        if (ra > 0.0f) {
                            kc_osd_blend_over(&row[x], 176U, 176U, 186U, (uint8_t)(ra * 255.0f + 0.5f));
                        }
                    }
                    if (d < 0.7f) {
                        float ca = kc_osd_clampf(0.5f - d, 0.0f, 1.0f);
                        if (ca > 0.0f) {
                            kc_osd_blend_over(&row[x], lr, lg, lb, (uint8_t)(ca * 255.0f + 0.5f));
                        }
                    }
                }
            }
        }
    }

    /* Pass 3: Centered hardware-faithful LED strip with uniform per-circle diffuser bleed */
    if (has_strip) {
        float pitch = (float)(dot_d + slot_gap);
        if (pitch < 1.0f) pitch = 1.0f;
        float adj_w = 0.28f;
        float far_w = 0.03f;
        float bleed_cap = 0.36f;
        COLORREF c_ina = osd->dark_mode ? RGB(52, 56, 68) : RGB(108, 114, 130);
        float una = osd->dark_mode ? 216.0f : 212.0f;
        float ina_r = (float)GetRValue(c_ina);
        float ina_g = (float)GetGValue(c_ina);
        float ina_b = (float)GetBValue(c_ina);
        float hh_d = (float)dot_d * 0.5f;

        /* Sub-pass 3_0: Recessed hardware oval (obsidian black in dark mode, pearl white in light mode) */
        {
            float pad_ox = (float)kc_osd_scale(osd, 5);
            float pad_oy = (float)kc_osd_scale(osd, 25) * 0.1f;
            float cx_tray = (float)slot_x[0] + (float)strip_w * 0.5f;
            float hw_tray = (float)strip_w * 0.5f + pad_ox;
            float hh_tray = hh_d + pad_oy;
            float inv_hh = (hh_tray > 1.0f) ? (1.0f / hh_tray) : 1.0f;
            int ty0 = (int)(cy_led - hh_tray) - 2; if (ty0 < 0) ty0 = 0;
            int ty1 = (int)(cy_led + hh_tray) + 3; if (ty1 > h) ty1 = h;
            int tx0 = (int)(cx_tray - hw_tray) - 2; if (tx0 < 0) tx0 = 0;
            int tx1 = (int)(cx_tray + hw_tray) + 3; if (tx1 > w) tx1 = w;
            float tray_a = osd->dark_mode ? 206.0f : 216.0f;
            for (int y = ty0; y < ty1; ++y) {
                float fy = (float)y + 0.5f;
                uint32_t *row = osd->surf_px + (size_t)y * (size_t)w;
                for (int x = tx0; x < tx1; ++x) {
                    float fx = (float)x + 0.5f;
                    float d = kc_osd_sdf_round_rect(fx, fy, cx_tray, cy_led, hw_tray, hh_tray, hh_tray);
                    if (d < 0.7f) {
                        float ca = kc_osd_clampf(0.5f - d, 0.0f, 1.0f);
                        uint8_t tr, tg, tb;
                        float base_a = tray_a;
                        if (osd->dark_mode) {
                            tr = 8U; tg = 10U; tb = 14U;
                            if (fy < cy_led && d > -1.8f) {
                                tr = 3U; tg = 4U; tb = 6U;
                                base_a = tray_a + 18.0f;
                                if (base_a > 255.0f) base_a = 255.0f;
                            }
                        } else {
                            tr = 246U; tg = 248U; tb = 252U;
                            if (fy < cy_led && d > -1.6f) {
                                tr = 224U; tg = 229U; tb = 240U;
                                base_a = 228.0f;
                            }
                        }
                        uint8_t sa = (uint8_t)(ca * base_a + 0.5f);
                        if (sa > 0U) {
                            kc_osd_blend_over(&row[x], tr, tg, tb, sa);
                        }
                    }
                    if (!osd->dark_mode && d >= -0.55f && d <= 0.45f) {
                        float edge_h = kc_osd_clampf(1.0f - fabsf(d + 0.05f) / 0.50f, 0.0f, 1.0f);
                        uint8_t ha = (uint8_t)(edge_h * 78.0f + 0.5f);
                        if (ha > 0U) {
                            kc_osd_blend_over(&row[x], 160U, 170U, 190U, ha);
                        }
                    }
                    if (d >= -0.35f && d <= 1.05f && fy > cy_led) {
                        float lip = kc_osd_clampf(1.0f - fabsf(d - 0.30f) / 0.70f, 0.0f, 1.0f);
                        float vy_l = kc_osd_clampf((fy - cy_led) * inv_hh, 0.0f, 1.0f);
                        float hx_l = (hw_tray > 1.0f) ? ((fx - cx_tray) / hw_tray) : 0.0f;
                        float align = kc_osd_clampf(0.62f * hx_l + 0.785f * vy_l, 0.25f, 1.0f);
                        uint8_t la = (uint8_t)(lip * align * (osd->dark_mode ? 78.0f : 186.0f) + 0.5f);
                        if (la > 0U) {
                            kc_osd_blend_over(&row[x], 255U, 255U, 255U, la);
                        }
                    }
                    if (d >= -0.8f && d <= 0.3f && fy <= cy_led) {
                        float top_edge = kc_osd_clampf(1.0f - fabsf(d + 0.25f) / 0.55f, 0.0f, 1.0f);
                        if (osd->dark_mode) {
                            uint8_t ta = (uint8_t)(top_edge * 42.0f + 0.5f);
                            if (ta > 0U) {
                                kc_osd_blend_over(&row[x], 0U, 0U, 0U, ta);
                            }
                        } else {
                            uint8_t ta = (uint8_t)(top_edge * 88.0f + 0.5f);
                            if (ta > 0U) {
                                kc_osd_blend_over(&row[x], 130U, 140U, 160U, ta);
                            }
                        }
                    }
                }
            }
        }

        /* Sub-pass 3a: Unlit circles with one uniform light-pipe bleed color per circle */
        for (uint8_t i = 0U; i < osd->strip_count && i < KC_OSD_MAX_STAGES; ++i) {
            bool lit = ((osd->strip_lit_mask & (uint8_t)(1U << i)) != 0U);
            if (lit) {
                continue;
            }
            int dx_cur = slot_x[i];
            int dw = slot_w[i];
            float cx_d = (float)dx_cur + (float)dw * 0.5f;
            float hw_d = (float)dw * 0.5f;

            float pr = ina_r;
            float pg = ina_g;
            float pb = ina_b;
            float br_sum = 0.0f;
            float bg_sum = 0.0f;
            float bb_sum = 0.0f;
            float bw_sum = 0.0f;
            for (int g = 0; g < glow_cnt; ++g) {
                float sd = fabsf(cx_d - glow_x[g]) / pitch;
                float wb = 0.0f;
                if (sd < 1.5f) {
                    wb = adj_w;
                } else if (sd < 2.5f) {
                    wb = far_w;
                }
                if (wb > 0.0f) {
                    br_sum += glow_rc[g] * wb;
                    bg_sum += glow_gc[g] * wb;
                    bb_sum += glow_bc[g] * wb;
                    bw_sum += wb;
                }
            }
            if (bw_sum > 0.0f) {
                float bk = (bw_sum > bleed_cap) ? bleed_cap : bw_sum;
                float inv_bw = 1.0f / bw_sum;
                pr = pr * (1.0f - bk) + (br_sum * inv_bw) * bk;
                pg = pg * (1.0f - bk) + (bg_sum * inv_bw) * bk;
                pb = pb * (1.0f - bk) + (bb_sum * inv_bw) * bk;
            }
            int ir = (int)(pr + 0.5f); if (ir > 255) ir = 255;
            int ig = (int)(pg + 0.5f); if (ig > 255) ig = 255;
            int ib = (int)(pb + 0.5f); if (ib > 255) ib = 255;
            uint8_t ur = (uint8_t)ir;
            uint8_t ug = (uint8_t)ig;
            uint8_t ub = (uint8_t)ib;

            int y0 = (int)(cy_led - hh_d) - 2; if (y0 < 0) y0 = 0;
            int y1 = (int)(cy_led + hh_d) + 3; if (y1 > h) y1 = h;
            int x0 = dx_cur - 2; if (x0 < 0) x0 = 0;
            int x1 = dx_cur + dw + 2; if (x1 > w) x1 = w;
            for (int y = y0; y < y1; ++y) {
                float fy = (float)y + 0.5f;
                uint32_t *row = osd->surf_px + (size_t)y * (size_t)w;
                for (int x = x0; x < x1; ++x) {
                    float fx = (float)x + 0.5f;
                    float d = kc_osd_sdf_round_rect(fx, fy, cx_d, cy_led, hw_d, hh_d, hh_d);
                    if (d < 0.7f) {
                        float ca = kc_osd_clampf(0.5f - d, 0.0f, 1.0f);
                        if (ca > 0.0f) {
                            kc_osd_blend_over(&row[x], ur, ug, ub, (uint8_t)(ca * una + 0.5f));
                        }
                    }
                }
            }
        }

        /* Sub-pass 3b: Clean uniform lit LED lenses with soft outer bloom inside recessed housing */
        float bloom_peak = osd->dark_mode ? 0.34f : 0.30f;
        float bloom_r = (float)kc_osd_scale(osd, 4) + 0.2f;
        int margin = (int)ceilf(bloom_r) + 2;
        for (uint8_t i = 0U; i < osd->strip_count && i < KC_OSD_MAX_STAGES; ++i) {
            bool lit = ((osd->strip_lit_mask & (uint8_t)(1U << i)) != 0U);
            if (!lit) {
                continue;
            }
            int dx_cur = slot_x[i];
            int dw = slot_w[i];
            COLORREF dc = osd->strip_colors[i];
            uint8_t lr = GetRValue(dc);
            uint8_t lg = GetGValue(dc);
            uint8_t lb = GetBValue(dc);
            bool light_white_led = (!osd->dark_mode && lr > 235U && lg > 235U && lb > 235U);
            uint8_t blr = light_white_led ? 190U : lr;
            uint8_t blg = light_white_led ? 214U : lg;
            uint8_t blb = light_white_led ? 250U : lb;
            float bp = light_white_led ? 0.28f : bloom_peak;
            float cx_d = (float)dx_cur + (float)dw * 0.5f;
            float hw_d = (float)dw * 0.5f;
            int y0 = (int)(cy_led - hh_d) - margin; if (y0 < 0) y0 = 0;
            int y1 = (int)(cy_led + hh_d) + margin + 1; if (y1 > h) y1 = h;
            int x0 = dx_cur - margin; if (x0 < 0) x0 = 0;
            int x1 = dx_cur + dw + margin; if (x1 > w) x1 = w;
            for (int y = y0; y < y1; ++y) {
                float fy = (float)y + 0.5f;
                uint32_t *row = osd->surf_px + (size_t)y * (size_t)w;
                for (int x = x0; x < x1; ++x) {
                    float fx = (float)x + 0.5f;
                    float d = kc_osd_sdf_round_rect(fx, fy, cx_d, cy_led, hw_d, hh_d, hh_d);
                    if (d >= 0.0f && d < bloom_r) {
                        float bt = 1.0f - (d / bloom_r);
                        float ba = bt * bt * bp;
                        if (ba > 0.0f) {
                            kc_osd_blend_over(&row[x], blr, blg, blb, (uint8_t)(ba * 255.0f + 0.5f));
                        }
                    }
                    if (light_white_led && d >= -0.45f && d <= 0.85f) {
                        float ra = kc_osd_clampf(1.0f - fabsf(d - 0.20f) / 0.65f, 0.0f, 1.0f);
                        if (ra > 0.0f) {
                            kc_osd_blend_over(&row[x], 152U, 164U, 188U, (uint8_t)(ra * 185.0f + 0.5f));
                        }
                    }
                    if (d < 0.7f) {
                        float ca = kc_osd_clampf(0.5f - d, 0.0f, 1.0f);
                        if (ca > 0.0f) {
                            kc_osd_blend_over(&row[x], lr, lg, lb, (uint8_t)(ca * 255.0f + 0.5f));
                        }
                    }
                }
            }
        }
    }

    /* Pass 4: 2x supersampled grayscale anti-aliased text (zero ClearType fringes) */
    COLORREF fg_title = osd->dark_mode ? RGB(255, 255, 255) : RGB(14, 16, 22);
    COLORREF fg_unit = osd->dark_mode ? RGB(194, 198, 212) : RGB(84, 88, 104);
    COLORREF fg_sub = osd->dark_mode ? RGB(214, 218, 230) : RGB(70, 74, 90);

    size_t num_len = 0U;
    const wchar_t *unit_str = NULL;
    if (has_strip) {
        int line1_y = py0 + kc_osd_scale(osd, has_sub ? 4 : 6);
        int line1_h = kc_osd_scale(osd, 22);
        int line2_y = py0 + kc_osd_scale(osd, 43);
        int line2_h = kc_osd_scale(osd, 16);
        int pad_text = kc_osd_scale(osd, 8);
        int box_x = px0 + pad_text;
        int box_w = pw - pad_text * 2;
        if (box_w < 20) box_w = 20;

        if (kc_osd_split_numeric_title(osd->title, &num_len, &unit_str)) {
            SIZE sn2 = {0, 0}, su2 = {0, 0};
            TEXTMETRICW tmn, tmu;
            memset(&tmn, 0, sizeof(tmn));
            memset(&tmu, 0, sizeof(tmu));
            HGDIOBJ of = SelectObject(osd->surf_dc, osd->font_num_2x);
            GetTextExtentPoint32W(osd->surf_dc, osd->title, (int)num_len, &sn2);
            SelectObject(osd->surf_dc, osd->font_unit_2x);
            GetTextExtentPoint32W(osd->surf_dc, unit_str, (int)wcslen(unit_str), &su2);
            SelectObject(osd->surf_dc, osd->font_num_1x);
            GetTextMetricsW(osd->surf_dc, &tmn);
            SelectObject(osd->surf_dc, osd->font_unit_1x);
            GetTextMetricsW(osd->surf_dc, &tmu);
            SelectObject(osd->surf_dc, of);

            int unit_gap = kc_osd_scale(osd, 4);
            int num_w = (sn2.cx + 1) / 2;
            int unit_w = (su2.cx + 1) / 2;
            int total_w = num_w + unit_gap + unit_w;
            int row1_x = px0 + (pw - total_w) / 2;
            int min_x = px0 + kc_osd_scale(osd, 8);
            if (row1_x < min_x) row1_x = min_x;

            int num_box_w = num_w + kc_osd_scale(osd, 4);
            int num_avail = (px0 + pw - kc_osd_scale(osd, 8)) - row1_x;
            if (num_box_w > num_avail) num_box_w = num_avail;
            kc_osd_draw_text_2x(osd, osd->font_num_2x, osd->title, (int)num_len,
                                row1_x, line1_y, num_box_w, line1_h, fg_title, DT_LEFT | DT_TOP);

            int unit_x = row1_x + num_w + unit_gap;
            int unit_avail = (px0 + pw - kc_osd_scale(osd, 8)) - unit_x;
            if (unit_avail > 8) {
                int unit_y = line1_y + (tmn.tmAscent - tmu.tmAscent);
                kc_osd_draw_text_2x(osd, osd->font_unit_2x, unit_str, (int)wcslen(unit_str),
                                    unit_x, unit_y, unit_w + kc_osd_scale(osd, 4),
                                    line1_h, fg_unit, DT_LEFT | DT_TOP);
            }
        } else if (osd->title[0] != L'\0') {
            kc_osd_draw_text_2x(osd, osd->font_title_2x, osd->title, (int)wcslen(osd->title),
                                box_x, line1_y, box_w, line1_h,
                                fg_title, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
        }

        if (has_sub) {
            kc_osd_draw_text_2x(osd, osd->font_sub_2x, osd->subtitle, (int)wcslen(osd->subtitle),
                                box_x, line2_y, box_w, line2_h,
                                fg_sub, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
        }
    } else {
        int tx = bar_x + bar_w + kc_osd_scale(osd, 12);
        int tw = (px0 + pw - kc_osd_scale(osd, 18)) - tx;
        if (tw < 20) tw = 20;

        int line1_y = has_sub ? (py0 + kc_osd_scale(osd, 8)) : (py0 + (ph - kc_osd_scale(osd, 24)) / 2);
        int line1_h = kc_osd_scale(osd, 24);
        int line2_y = py0 + kc_osd_scale(osd, 31);
        int line2_h = kc_osd_scale(osd, 18);

        if (kc_osd_split_numeric_title(osd->title, &num_len, &unit_str)) {
            SIZE sn = {0, 0}, su = {0, 0};
            TEXTMETRICW tmn, tmu;
            memset(&tmn, 0, sizeof(tmn));
            memset(&tmu, 0, sizeof(tmu));
            HGDIOBJ of = SelectObject(osd->surf_dc, osd->font_num_1x);
            GetTextExtentPoint32W(osd->surf_dc, osd->title, (int)num_len, &sn);
            GetTextMetricsW(osd->surf_dc, &tmn);
            SelectObject(osd->surf_dc, osd->font_unit_1x);
            GetTextExtentPoint32W(osd->surf_dc, unit_str, (int)wcslen(unit_str), &su);
            GetTextMetricsW(osd->surf_dc, &tmu);
            SelectObject(osd->surf_dc, of);

            int unit_gap = kc_osd_scale(osd, 4);
            int num_box_w = sn.cx + kc_osd_scale(osd, 4);
            if (num_box_w > tw) num_box_w = tw;
            kc_osd_draw_text_2x(osd, osd->font_num_2x, osd->title, (int)num_len,
                                tx, line1_y, num_box_w, line1_h, fg_title, DT_LEFT | DT_TOP);

            int unit_x = tx + sn.cx + unit_gap;
            int unit_avail = (px0 + pw - kc_osd_scale(osd, 10)) - unit_x;
            if (unit_avail > 8) {
                int unit_y = line1_y + (tmn.tmAscent - tmu.tmAscent);
                kc_osd_draw_text_2x(osd, osd->font_unit_2x, unit_str, (int)wcslen(unit_str),
                                    unit_x, unit_y, su.cx + kc_osd_scale(osd, 4),
                                    line1_h, fg_unit, DT_LEFT | DT_TOP);
            }
        } else if (osd->title[0] != L'\0') {
            kc_osd_draw_text_2x(osd, osd->font_title_2x, osd->title, (int)wcslen(osd->title),
                                tx, line1_y, tw + kc_osd_scale(osd, 6), line1_h,
                                fg_title, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        }

        if (has_sub) {
            int sw = (px0 + pw - kc_osd_scale(osd, 10)) - tx;
            if (sw > 8) {
                kc_osd_draw_text_2x(osd, osd->font_sub_2x, osd->subtitle, (int)wcslen(osd->subtitle),
                                    tx, line2_y, sw, line2_h,
                                    fg_sub, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
            }
        }
    }
}

static void kc_osd_present(kc_osd_t *osd, BYTE cur_alpha, int dy) {
    if (!osd || !osd->hwnd || !osd->surf_dc || osd->surf_w <= 0 || osd->surf_h <= 0) {
        return;
    }
    HDC screen_dc = GetDC(NULL);
    if (!screen_dc) {
        return;
    }
    POINT dst_pt = {osd->base_x, osd->base_y + dy};
    POINT src_pt = {0, 0};
    SIZE wnd_sz = {osd->surf_w, osd->surf_h};
    BLENDFUNCTION bf;
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = cur_alpha;
    bf.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(osd->hwnd, screen_dc, &dst_pt, &wnd_sz, osd->surf_dc, &src_pt, 0, &bf, ULW_ALPHA);
    ReleaseDC(NULL, screen_dc);
}

static LRESULT CALLBACK kc_osd_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    kc_osd_t *osd = (kc_osd_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CREATE: {
            const CREATESTRUCTW *cs = (const CREATESTRUCTW *)lparam;
            osd = (kc_osd_t *)(cs ? cs->lpCreateParams : NULL);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)osd);
            return 0;
        }
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return 1;
        case WM_TIMER:
            if (osd && wparam == KC_OSD_TIMER_ID && osd->visible) {
                ULONGLONG elapsed = GetTickCount64() - osd->start_ms;
                if (elapsed < KC_OSD_FADE_IN_MS) {
                    float t = (float)elapsed / (float)KC_OSD_FADE_IN_MS;
                    float inv = 1.0f - t;
                    float ease = 1.0f - inv * inv * inv;
                    int ai = (int)(ease * (float)KC_OSD_TARGET_ALPHA + 0.5f);
                    if (ai < 1) ai = 1;
                    if (ai > 255) ai = 255;
                    int glide_px = kc_osd_scale(osd, 6);
                    int dy = (int)((float)(osd->glide_dir * glide_px) * (1.0f - ease) + (osd->glide_dir > 0 ? 0.5f : -0.5f));
                    if (osd->capture_excluded && kc_osd_capture_backdrop(osd, dy, false)) {
                        kc_osd_render_surface(osd);
                    }
                    osd->alpha = (BYTE)ai;
                    kc_osd_present(osd, osd->alpha, dy);
                } else if (elapsed < KC_OSD_FADE_IN_MS + KC_OSD_HOLD_MS) {
                    bool need_present = (osd->alpha != KC_OSD_TARGET_ALPHA || osd->animating_in);
                    ULONGLONG hold_rem = (KC_OSD_FADE_IN_MS + KC_OSD_HOLD_MS) - elapsed;
                    if (osd->capture_excluded) {
                        if (kc_osd_capture_backdrop(osd, 0, false)) {
                            kc_osd_render_surface(osd);
                            need_present = true;
                        }
                        UINT next_ms = (hold_rem < (ULONGLONG)KC_OSD_HOLD_TICK_MS)
                            ? (UINT)hold_rem
                            : KC_OSD_HOLD_TICK_MS;
                        if (next_ms < 1U) next_ms = 1U;
                        SetTimer(hwnd, KC_OSD_TIMER_ID, next_ms, NULL);
                    } else if (hold_rem > 0ULL) {
                        SetTimer(hwnd, KC_OSD_TIMER_ID, (UINT)hold_rem, NULL);
                    }
                    if (need_present) {
                        osd->alpha = (BYTE)KC_OSD_TARGET_ALPHA;
                        osd->animating_in = false;
                        kc_osd_present(osd, osd->alpha, 0);
                    }
                } else if (elapsed < KC_OSD_FADE_IN_MS + KC_OSD_HOLD_MS + KC_OSD_FADE_OUT_MS) {
                    SetTimer(hwnd, KC_OSD_TIMER_ID, KC_OSD_TICK_MS, NULL);
                    ULONGLONG f = elapsed - (KC_OSD_FADE_IN_MS + KC_OSD_HOLD_MS);
                    float t = (float)f / (float)KC_OSD_FADE_OUT_MS;
                    float ease = t * t;
                    int ai = (int)((1.0f - ease) * (float)KC_OSD_TARGET_ALPHA + 0.5f);
                    if (ai < 0) ai = 0;
                    if (ai > 255) ai = 255;
                    int exit_px = kc_osd_scale(osd, 3);
                    int dy = (int)((float)(osd->glide_dir * exit_px) * ease + (osd->glide_dir > 0 ? 0.5f : -0.5f));
                    if (osd->capture_excluded && kc_osd_capture_backdrop(osd, dy, false)) {
                        kc_osd_render_surface(osd);
                    }
                    osd->alpha = (BYTE)ai;
                    kc_osd_present(osd, osd->alpha, dy);
                } else {
                    kc_osd_hide(osd);
                }
            }
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

bool kc_osd_create(kc_osd_t *osd, HINSTANCE inst) {
    if (!osd) {
        return false;
    }
    memset(osd, 0, sizeof(*osd));
    osd->dpi = 96U;
    osd->accent = RGB(255, 107, 58);
    osd->position = KC_OSD_POS_BOTTOM_CENTER;
    osd->glide_dir = 1;

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = kc_osd_wnd_proc;
    wc.hInstance = inst;
    wc.lpszClassName = KC_OSD_CLASS_NAME;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    RegisterClassExW(&wc);

    osd->hwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        KC_OSD_CLASS_NAME,
        L"",
        WS_POPUP,
        0, 0, 200, 80,
        NULL, NULL, inst, osd);
    if (osd->hwnd) {
        osd->capture_excluded = (SetWindowDisplayAffinity(osd->hwnd, WDA_EXCLUDEFROMCAPTURE) != FALSE);
    }
    return osd->hwnd != NULL;
}

void kc_osd_destroy(kc_osd_t *osd) {
    if (!osd) {
        return;
    }
    kc_osd_hide(osd);
    kc_osd_free_backdrop(osd);
    kc_osd_free_surface(osd);
    if (osd->hwnd) {
        DestroyWindow(osd->hwnd);
        osd->hwnd = NULL;
    }
    kc_osd_free_fonts(osd);
}

void kc_osd_set_position(kc_osd_t *osd, kc_osd_pos_t pos) {
    if (!osd) {
        return;
    }
    osd->position = ((unsigned)pos <= (unsigned)KC_OSD_POS_BOTTOM_RIGHT)
        ? pos
        : KC_OSD_POS_BOTTOM_CENTER;
}

static void kc_osd_commit_show(kc_osd_t *osd, bool keep_solid) {
    osd->dark_mode = kc_osd_is_dark_theme();
    kc_osd_measure_and_place(osd);
    int init_dy = keep_solid ? 0 : (osd->glide_dir * kc_osd_scale(osd, 6));
    (void)kc_osd_capture_backdrop(osd, init_dy, true);
    kc_osd_render_surface(osd);

    if (keep_solid) {
        osd->alpha = (BYTE)KC_OSD_TARGET_ALPHA;
        osd->animating_in = false;
        osd->start_ms = GetTickCount64() - KC_OSD_FADE_IN_MS;
        kc_osd_present(osd, osd->alpha, 0);
        ShowWindow(osd->hwnd, SW_SHOWNOACTIVATE);
        SetTimer(osd->hwnd, KC_OSD_TIMER_ID,
                 osd->capture_excluded ? KC_OSD_HOLD_TICK_MS : (UINT)KC_OSD_HOLD_MS, NULL);
    } else {
        osd->start_ms = GetTickCount64();
        osd->alpha = 1U;
        osd->visible = true;
        osd->animating_in = true;
        kc_osd_present(osd, osd->alpha, init_dy);
        ShowWindow(osd->hwnd, SW_SHOWNOACTIVATE);
        SetTimer(osd->hwnd, KC_OSD_TIMER_ID, KC_OSD_TICK_MS, NULL);
    }
}

void kc_osd_show_strip(kc_osd_t *osd,
                       const wchar_t *title,
                       const wchar_t *subtitle,
                       const COLORREF *slot_colors,
                       uint8_t slot_count,
                       uint8_t lit_mask,
                       bool elongate_lit) {
    if (!osd || !osd->hwnd || !title || title[0] == L'\0') {
        return;
    }
    uint8_t n = (slot_colors && slot_count > 0U)
        ? ((slot_count <= KC_OSD_MAX_STAGES) ? slot_count : (uint8_t)KC_OSD_MAX_STAGES)
        : 0U;
    if (n == 0U) {
        kc_osd_show_ex(osd, title, subtitle, RGB(255, 107, 58), NULL, 0U, 0U, 0U);
        return;
    }
    bool keep_solid = (osd->visible && osd->alpha >= 200U);

    wcsncpy(osd->title, title, 95U);
    osd->title[95U] = L'\0';
    if (subtitle && subtitle[0] != L'\0') {
        wcsncpy(osd->subtitle, subtitle, 127U);
        osd->subtitle[127U] = L'\0';
    } else {
        osd->subtitle[0] = L'\0';
    }
    osd->led_count = 0U;
    memset(osd->led_colors, 0, sizeof(osd->led_colors));
    osd->stage_idx = 0U;
    osd->stage_count = 0U;
    osd->strip_count = n;
    osd->strip_lit_mask = (uint8_t)(lit_mask & ((1U << (unsigned)n) - 1U));
    osd->strip_pill_active = elongate_lit;
    memset(osd->strip_colors, 0, sizeof(osd->strip_colors));
    COLORREF first_lit = RGB(255, 107, 58);
    bool found_lit = false;
    for (uint8_t i = 0U; i < n; ++i) {
        osd->strip_colors[i] = slot_colors[i];
        if (!found_lit && ((osd->strip_lit_mask & (uint8_t)(1U << (unsigned)i)) != 0U)) {
            first_lit = slot_colors[i];
            found_lit = true;
        }
    }
    osd->accent = first_lit;
    kc_osd_commit_show(osd, keep_solid);
}

void kc_osd_show_ex(kc_osd_t *osd,
                    const wchar_t *title,
                    const wchar_t *subtitle,
                    COLORREF accent,
                    const COLORREF *led_colors,
                    uint8_t led_count,
                    uint8_t stage_idx,
                    uint8_t stage_count) {
    if (!osd || !osd->hwnd || !title || title[0] == L'\0') {
        return;
    }
    if (stage_count >= 1U && stage_count <= KC_OSD_MAX_STAGES && stage_idx < stage_count) {
        COLORREF cols[KC_OSD_MAX_STAGES];
        memset(cols, 0, sizeof(cols));
        cols[stage_idx] = (led_colors && led_count > 0U) ? led_colors[0] : accent;
        kc_osd_show_strip(osd, title, subtitle, cols, stage_count,
                          (uint8_t)(1U << (unsigned)stage_idx), false);
        return;
    }
    bool keep_solid = (osd->visible && osd->alpha >= 200U);

    wcsncpy(osd->title, title, 95U);
    osd->title[95U] = L'\0';
    if (subtitle && subtitle[0] != L'\0') {
        wcsncpy(osd->subtitle, subtitle, 127U);
        osd->subtitle[127U] = L'\0';
    } else {
        osd->subtitle[0] = L'\0';
    }
    osd->accent = accent;
    uint8_t n = (led_colors && led_count > 0U)
        ? ((led_count <= KC_OSD_MAX_LEDS) ? led_count : (uint8_t)KC_OSD_MAX_LEDS)
        : 0U;
    osd->led_count = n;
    memset(osd->led_colors, 0, sizeof(osd->led_colors));
    for (uint8_t i = 0U; i < n; ++i) {
        osd->led_colors[i] = led_colors[i];
    }
    osd->stage_idx = 0U;
    osd->stage_count = 0U;
    osd->strip_count = 0U;
    osd->strip_lit_mask = 0U;
    osd->strip_pill_active = false;
    memset(osd->strip_colors, 0, sizeof(osd->strip_colors));
    kc_osd_commit_show(osd, keep_solid);
}

void kc_osd_show_leds(kc_osd_t *osd,
                      const wchar_t *title,
                      const wchar_t *subtitle,
                      COLORREF accent,
                      const COLORREF *led_colors,
                      uint8_t led_count) {
    kc_osd_show_ex(osd, title, subtitle, accent, led_colors, led_count, 0U, 0U);
}

void kc_osd_show(kc_osd_t *osd, const wchar_t *title, const wchar_t *subtitle, COLORREF accent) {
    kc_osd_show_ex(osd, title, subtitle, accent, NULL, 0U, 0U, 0U);
}

void kc_osd_hide(kc_osd_t *osd) {
    if (!osd) {
        return;
    }
    if (osd->hwnd) {
        KillTimer(osd->hwnd, KC_OSD_TIMER_ID);
        ShowWindow(osd->hwnd, SW_HIDE);
    }
    osd->visible = false;
    osd->animating_in = false;
    osd->alpha = 0U;
    kc_osd_free_backdrop(osd);
}

bool kc_osd_apply_backdrop(kc_osd_t *osd, const uint32_t *bg_rgbx, int bg_w, int bg_h) {
    if (!osd || osd->width_px <= 0 || osd->height_px <= 0) {
        return false;
    }
    if (!bg_rgbx) {
        kc_osd_free_backdrop(osd);
        kc_osd_render_surface(osd);
        return true;
    }
    if (bg_w != osd->width_px || bg_h != osd->height_px) {
        return false;
    }
    if (!kc_osd_ensure_backdrop(osd, bg_w, bg_h)) {
        return false;
    }
    memcpy(osd->bg_px, bg_rgbx, (size_t)bg_w * (size_t)bg_h * sizeof(uint32_t));
    osd->bg_x = osd->base_x;
    osd->bg_y = osd->base_y;
    kc_osd_blur_backdrop(osd);
    osd->has_bg = true;
    kc_osd_render_surface(osd);
    return true;
}

bool kc_osd_refresh_backdrop(kc_osd_t *osd) {
    if (!osd || !osd->visible || !osd->capture_excluded) {
        return false;
    }
    if (!kc_osd_capture_backdrop(osd, 0, false)) {
        return false;
    }
    kc_osd_render_surface(osd);
    kc_osd_present(osd, osd->alpha, 0);
    return true;
}

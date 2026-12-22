#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

static ID2D1Factory *factory;
static IDWriteFactory *write_factory;
static ID2D1DCRenderTarget *target;
static IDWriteTextFormat *fonts[3];
static int scale;

static D2D1_COLOR_F ink(COLORREF c) {
    D2D1_COLOR_F v = {GetRValue(c) / 255.f, GetGValue(c) / 255.f, GetBValue(c) / 255.f, 1.f};
    return v;
}

static void release_formats(void) {
    for (int i = 0; i < 3; ++i) {
        if (fonts[i]) fonts[i]->Release();
        fonts[i] = NULL;
    }
}
extern "C" void kc_studio_render_close(void) {
    release_formats();
    if (target) target->Release();
    if (write_factory) write_factory->Release();
    if (factory) factory->Release();
    target = NULL;
    write_factory = NULL;
    factory = NULL;
}

static bool prepare(int dpi) {
    if (!factory && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), NULL,
                                             (void **)&factory)))
        return false;
    if (!write_factory && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                                     (IUnknown **)&write_factory)))
        return false;
    if (!target) {
        D2D1_RENDER_TARGET_PROPERTIES p = {};
        // These small, event-driven cards render into CPU-backed GDI buffers.
        p.type = D2D1_RENDER_TARGET_TYPE_SOFTWARE;
        p.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
        p.pixelFormat.alphaMode = D2D1_ALPHA_MODE_IGNORE;
        p.dpiX = p.dpiY = 96.f;
        if (FAILED(factory->CreateDCRenderTarget(&p, &target))) return false;
    }
    if (dpi != scale) {
        release_formats();
        scale = dpi;
    }
    const int sizes[] = {13, 24, 13};
    for (int i = 0; i < 3; ++i) {
        if (fonts[i]) continue;
        if (FAILED(write_factory->CreateTextFormat(
                L"Segoe UI", NULL, i == 2 ? DWRITE_FONT_WEIGHT_NORMAL : DWRITE_FONT_WEIGHT_SEMI_BOLD,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, (float)MulDiv(sizes[i], dpi, 96), L"",
                &fonts[i])))
            return false;
        fonts[i]->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        fonts[i]->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    return true;
}

extern "C" bool kc_studio_card(int dpi, const COLORREF *palette, HDC dc, RECT r, const wchar_t *title,
                               const wchar_t *metric, const wchar_t *detail, COLORREF color) {
    if (!prepare(dpi) || FAILED(target->BindDC(dc, &r))) return false;
    ID2D1SolidColorBrush *brush = NULL;
    D2D1_COLOR_F bg = ink(palette[0]), fg = ink(color);
    if (FAILED(target->CreateSolidColorBrush(&fg, NULL, &brush))) return false;
    target->BeginDraw();
    target->Clear(&bg);
    float w = (float)(r.right - r.left), h = (float)(r.bottom - r.top), pad = (float)MulDiv(18, dpi, 96);
    D2D1_ROUNDED_RECT box = {{0, 0, w, h}, pad * .7f, pad * .7f};
    target->FillRoundedRectangle(&box, (ID2D1Brush *)brush);
    if (palette[4] != color) { /* outline */
        float line = (float)MulDiv(1, dpi, 96);
        D2D1_ROUNDED_RECT edge = {{line, line, w - line, h - line}, box.radiusX - line / 2, box.radiusY - line / 2};
        fg = ink(palette[4]);
        brush->SetColor(&fg);
        target->DrawRoundedRectangle(&edge, (ID2D1Brush *)brush, line);
    }
    const wchar_t *lines[] = {title, metric, detail};
    const COLORREF colors[] = {palette[1], palette[2], palette[3]};
    float edges[] = {h * .06f, h * .34f, h * .67f, h * .94f};
    for (int i = 0; i < 3; ++i) {
        D2D1_RECT_F bounds = {pad, edges[i], w - pad, edges[i + 1]};
        fg = ink(colors[i]);
        brush->SetColor(&fg);
        target->DrawText(lines[i], (UINT32)wcslen(lines[i]), fonts[i], &bounds, (ID2D1Brush *)brush,
                         D2D1_DRAW_TEXT_OPTIONS_CLIP, DWRITE_MEASURING_MODE_NATURAL);
    }
    brush->Release();
    if (FAILED(target->EndDraw(NULL, NULL))) {
        kc_studio_render_close();
        return false;
    }
    return true;
}

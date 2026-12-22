#include "gui_dialogs.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define IDC_DD_ENABLE 100
#define IDC_DD_MODE   101
#define IDC_DD_CANVAS 102
#define IDC_DD_INFO   103
#define IDC_DD_RESET  104
#define IDC_DD_APPLY  105
#define IDC_DD_POINT  107
#define IDC_DD_SPEED  108
#define IDC_DD_GAIN   109
#define IDC_DD_UPDATE 110

typedef struct kc_dyn_dpi_dlg_state {
    kc_gui_app_t *app;
    HWND dlg;
    HWND canvas;
    kc_m7_dyn_dpi_t draft;
    int drag_idx;
    int hover_idx;
    bool filling, modified;
    int selected;
    uint16_t pid;
    uint8_t slot, mode;
} kc_dyn_dpi_dlg_state_t;

static void kc_curve_select(kc_dyn_dpi_dlg_state_t *st, int index) {
    if (index < 0 || index >= (int)KC_M7_DYN_DPI_POINTS) return;
    st->selected = index;
    st->filling = true;
    SendDlgItemMessageW(st->dlg, IDC_DD_POINT, CB_SETCURSEL, (WPARAM)index, 0);
    SetDlgItemInt(st->dlg, IDC_DD_SPEED, st->draft.points[index].speed, FALSE);
    EnableWindow(GetDlgItem(st->dlg, IDC_DD_SPEED), index != 0);
    SetDlgItemInt(st->dlg, IDC_DD_GAIN, st->draft.points[index].gain, FALSE);
    st->filling = st->modified = false;
}

static bool kc_curve_commit(kc_dyn_dpi_dlg_state_t *st) {
    if (!st->modified) return true;
    BOOL ok_speed, ok_gain;
    UINT speed = GetDlgItemInt(st->dlg, IDC_DD_SPEED, &ok_speed, FALSE);
    UINT gain = GetDlgItemInt(st->dlg, IDC_DD_GAIN, &ok_gain, FALSE);
    int i = st->selected;
    unsigned lo = i ? st->draft.points[i-1].speed + 2U : 0;
    unsigned hi = !i ? 0 : i+1 == (int)KC_M7_DYN_DPI_POINTS ? 200U :
        st->draft.points[i+1].speed >= 2 ? st->draft.points[i+1].speed - 2U : 0;
    if (!ok_speed || speed < lo || speed > hi || !ok_gain || gain < 4 || gain > 56) {
        wchar_t msg[128];
        swprintf(msg, 128, L"Point %d accepts a speed of %u to %u IPS and a gain of 4 to 56 (16 is 1\u00D7).", i+1, lo, hi);
        SetDlgItemTextW(st->dlg, IDC_DD_INFO, msg);
        SendDlgItemMessageW(st->dlg, IDC_DD_POINT, CB_SETCURSEL, (WPARAM)i, 0);
        return false;
    }
    st->draft.points[i].speed = (uint16_t)speed;
    st->draft.points[i].gain = (uint8_t)gain;
    st->draft.mode = KC_M7_DYN_CUSTOM;
    st->modified = false;
    st->hover_idx = -1;
    SendDlgItemMessageW(st->dlg, IDC_DD_MODE, CB_SETCURSEL, 0, 0);
    InvalidateRect(st->canvas, NULL, FALSE);
    return true;
}

static bool kc_dd_supported(const kc_gui_app_t *app) {
    return app->dev.online && app->dev.features.dynamic_dpi_support;
}

static void kc_dd_update_info(kc_dyn_dpi_dlg_state_t *st) {
    int idx = (st->hover_idx >= 0) ? st->hover_idx : ((st->drag_idx >= 0) ? st->drag_idx : st->selected);
    if (idx < 0 || idx >= (int)KC_M7_DYN_DPI_POINTS) idx = 0;
    wchar_t buf[192];
    swprintf(buf, ARRAYSIZE(buf), L"Point %d: %u IPS, %.2f\u00D7 gain. %ls", idx + 1,
             (unsigned)st->draft.points[idx].speed, (double)st->draft.points[idx].gain / 16.0,
             kc_dd_supported(st->app) ? L"Drag a point to shape the curve."
                                      : L"Preview only, this mouse has no Dynamic DPI.");
    SetWindowTextW(GetDlgItem(st->dlg, IDC_DD_INFO), buf);
}

static void kc_dd_plot_rect(const RECT *rc, const kc_gui_app_t *app, RECT *out) {
    out->left = rc->left + kc_scale(app, 48);
    out->top = rc->top + kc_scale(app, 16);
    out->right = rc->right - kc_scale(app, 22);
    out->bottom = rc->bottom - kc_scale(app, 44);
}

static void kc_dd_pt_to_px(const RECT *plot, uint16_t speed, double gain_mult, int *ox, int *oy) {
    double nx = (double)speed / 200.0;
    double ny = gain_mult / 3.5;
    if (nx < 0.0) nx = 0.0;
    if (nx > 1.0) nx = 1.0;
    if (ny < 0.0) ny = 0.0;
    if (ny > 1.0) ny = 1.0;
    *ox = plot->left + (int)(nx * (double)(plot->right - plot->left) + 0.5);
    *oy = plot->bottom - (int)(ny * (double)(plot->bottom - plot->top) + 0.5);
}

static LRESULT CALLBACK kc_dd_canvas_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    kc_dyn_dpi_dlg_state_t *st = (kc_dyn_dpi_dlg_state_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!st) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_LBUTTONDOWN: {
            RECT rc, plot;
            GetClientRect(hwnd, &rc);
            kc_dd_plot_rect(&rc, st->app, &plot);
            int mx = (int)(short)LOWORD(lParam);
            int my = (int)(short)HIWORD(lParam);
            int best = -1;
            int best_d2 = kc_scale(st->app, 16) * kc_scale(st->app, 16);
            for (int i = 0; i < (int)KC_M7_DYN_DPI_POINTS; ++i) {
                int px = 0, py = 0;
                kc_dd_pt_to_px(&plot, st->draft.points[i].speed,
                               (double)st->draft.points[i].gain / 16.0, &px, &py);
                int dx = mx - px;
                int dy = my - py;
                int d2 = dx * dx + dy * dy;
                if (d2 <= best_d2) {
                    best_d2 = d2;
                    best = i;
                }
            }
            if (best >= 0) {
                if (!kc_curve_commit(st)) return 0;
                kc_curve_select(st, best);
                SetCapture(hwnd);
            }
            st->drag_idx = best;
            st->hover_idx = best;
            kc_dd_update_info(st);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }

        case WM_MOUSEMOVE: {
            RECT rc, plot;
            GetClientRect(hwnd, &rc);
            kc_dd_plot_rect(&rc, st->app, &plot);
            int mx = (int)(short)LOWORD(lParam);
            int my = (int)(short)HIWORD(lParam);
            int pw = plot.right - plot.left;
            int ph = plot.bottom - plot.top;
            if (pw < 10) pw = 10;
            if (ph < 10) ph = 10;

            if (st->drag_idx >= 0 && st->drag_idx < (int)KC_M7_DYN_DPI_POINTS) {
                int i = st->drag_idx;
                double nx = (double)(mx - plot.left) / (double)pw;
                double ny = (double)(plot.bottom - my) / (double)ph;
                if (nx < 0.0) nx = 0.0;
                if (nx > 1.0) nx = 1.0;
                if (ny < 0.0) ny = 0.0;
                if (ny > 1.0) ny = 1.0;

                uint16_t sp = (uint16_t)(nx * 200.0 + 0.5);
                if (i == 0) {
                    sp = 0U;
                } else {
                    uint16_t min_sp = (uint16_t)(st->draft.points[i - 1].speed + 2U);
                    uint16_t max_sp = (i + 1 < (int)KC_M7_DYN_DPI_POINTS)
                        ? (uint16_t)(st->draft.points[i + 1].speed > 2U ? st->draft.points[i + 1].speed - 2U : 200U)
                        : 200U;
                    if (sp < min_sp) sp = min_sp;
                    if (sp > max_sp) sp = max_sp;
                }
                int g = (int)(ny * 56.0 + 0.5);
                if (g < 4) g = 4;
                if (g > 56) g = 56;
                st->draft.points[i].speed = sp;
                st->draft.points[i].gain = (uint8_t)g;
                kc_curve_select(st, i);
                st->draft.mode = KC_M7_DYN_CUSTOM;
                SendMessageW(GetDlgItem(st->dlg, IDC_DD_MODE), CB_SETCURSEL, 0, 0);
                kc_dd_update_info(st);
                InvalidateRect(hwnd, NULL, FALSE);
            } else {
                int best = -1;
                int best_d2 = kc_scale(st->app, 14) * kc_scale(st->app, 14);
                for (int i = 0; i < (int)KC_M7_DYN_DPI_POINTS; ++i) {
                    int px = 0, py = 0;
                    kc_dd_pt_to_px(&plot, st->draft.points[i].speed,
                                   (double)st->draft.points[i].gain / 16.0, &px, &py);
                    int dx = mx - px;
                    int dy = my - py;
                    if (dx * dx + dy * dy <= best_d2) {
                        best_d2 = dx * dx + dy * dy;
                        best = i;
                    }
                }
                if (best != st->hover_idx) {
                    st->hover_idx = best;
                    kc_dd_update_info(st);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            return 0;
        }

        case WM_LBUTTONUP:
            if (st->drag_idx >= 0) {
                if (GetCapture() == hwnd) {
                    ReleaseCapture();
                }
                st->drag_idx = -1;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;

        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
            if (st->drag_idx >= 0) {
                st->drag_idx = -1;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;

        case WM_SETCURSOR:
            SetCursor(LoadCursorW(NULL, st->drag_idx >= 0 || st->hover_idx >= 0 ? IDC_HAND : IDC_ARROW));
            return TRUE;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
            if (!mem || !bmp) {
                if (bmp) DeleteObject(bmp);
                if (mem) DeleteDC(mem);
                EndPaint(hwnd, &ps);
                return 0;
            }
            HGDIOBJ obmp = SelectObject(mem, bmp);

            const kc_gui_theme_t *th = &st->app->theme;
            HBRUSH bg = CreateSolidBrush(th->bg_card);
            FillRect(mem, &rc, bg);
            DeleteObject(bg);

            RECT plot;
            kc_dd_plot_rect(&rc, st->app, &plot);
            int samples = 120;
            COLORREF accent_col = st->draft.enabled ? th->accent : th->text_muted;
            COLORREF fill_col = kc_theme_blend(accent_col, th->bg_card, st->draft.enabled ? 18 : 10);

            kc_aa2x_t aa;
            if (kc_theme_aa2x_begin(&aa, hdc, w, h, th->bg_card)) {
                int s = 2;
                /* Gridlines */
                HPEN gpen = CreatePen(PS_SOLID, 1, kc_theme_blend(th->border_ctrl, th->bg_card, 65));
                HGDIOBJ open = SelectObject(aa.dc, gpen);
                for (int row = 0; row <= 7; ++row) {
                    double gm = (double)row * 0.5;
                    int x0 = 0, gy = 0;
                    kc_dd_pt_to_px(&plot, 0U, gm, &x0, &gy);
                    MoveToEx(aa.dc, plot.left * s, gy * s, NULL);
                    LineTo(aa.dc, plot.right * s, gy * s);
                }
                for (int sp = 0; sp <= 200; sp += 50) {
                    int gx = 0, y0 = 0;
                    kc_dd_pt_to_px(&plot, (uint16_t)sp, 0.0, &gx, &y0);
                    MoveToEx(aa.dc, gx * s, plot.top * s, NULL);
                    LineTo(aa.dc, gx * s, plot.bottom * s);
                }

                /* 1.0x reference line */
                {
                    int dummy_x = 0, ref_y = 0;
                    kc_dd_pt_to_px(&plot, 0U, 1.0, &dummy_x, &ref_y);
                    HPEN rpen = CreatePen(PS_DOT, 1, th->text_muted);
                    SelectObject(aa.dc, rpen);
                    MoveToEx(aa.dc, plot.left * s, ref_y * s, NULL);
                    LineTo(aa.dc, plot.right * s, ref_y * s);
                    SelectObject(aa.dc, gpen);
                    DeleteObject(rpen);
                }

                /* Translucent shaded area under spline */
                POINT poly[123];
                int pw_s = (plot.right - plot.left) * s;
                int ph_s = (plot.bottom - plot.top) * s;
                for (int k = 0; k <= samples; ++k) {
                    double spd = (200.0 * (double)k) / (double)samples;
                    double mult = kc_m7_dyn_dpi_eval(&st->draft, spd);
                    double nx = spd / 200.0;
                    double ny = mult / 3.5;
                    if (ny < 0.0) ny = 0.0;
                    if (ny > 1.0) ny = 1.0;
                    poly[k].x = plot.left * s + (LONG)(nx * (double)pw_s + 0.5);
                    poly[k].y = plot.bottom * s - (LONG)(ny * (double)ph_s + 0.5);
                }
                poly[samples + 1].x = plot.right * s;
                poly[samples + 1].y = plot.bottom * s;
                poly[samples + 2].x = plot.left * s;
                poly[samples + 2].y = plot.bottom * s;

                HBRUSH fbr = CreateSolidBrush(fill_col);
                HPEN npen = CreatePen(PS_NULL, 0, fill_col);
                HGDIOBJ ob = SelectObject(aa.dc, fbr);
                HGDIOBJ onp = SelectObject(aa.dc, npen);
                Polygon(aa.dc, poly, samples + 3);
                SelectObject(aa.dc, ob);
                SelectObject(aa.dc, onp);
                DeleteObject(fbr);
                DeleteObject(npen);

                /* Smooth 2x AA cubic spline stroke */
                int cpen_w = kc_scale(st->app, 3) * s;
                if (cpen_w < 4) cpen_w = 4;
                HPEN cpen = CreatePen(PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, cpen_w, accent_col);
                HGDIOBJ ocp = SelectObject(aa.dc, cpen);
                Polyline(aa.dc, poly, samples + 1);
                SelectObject(aa.dc, ocp);
                DeleteObject(cpen);

                /* Control point halos & crisp rings */
                int rad_pt = kc_scale(st->app, 6) * s;
                for (int i = 0; i < (int)KC_M7_DYN_DPI_POINTS; ++i) {
                    int px = 0, py = 0;
                    kc_dd_pt_to_px(&plot, st->draft.points[i].speed,
                                   (double)st->draft.points[i].gain / 16.0, &px, &py);
                    bool hi = (i == st->drag_idx || i == st->hover_idx);
                    int r = hi ? (rad_pt + 4) : rad_pt;
                    COLORREF dcol = hi ? th->text_primary : accent_col;
                    if (hi) {
                        COLORREF halo = kc_theme_blend(dcol, th->bg_card, 32);
                        HBRUSH hbr = CreateSolidBrush(halo);
                        HPEN hpen = CreatePen(PS_SOLID, 1, halo);
                        ob = SelectObject(aa.dc, hbr);
                        HGDIOBJ ohp = SelectObject(aa.dc, hpen);
                        Ellipse(aa.dc, px * s - r - 6, py * s - r - 6, px * s + r + 6, py * s + r + 6);
                        SelectObject(aa.dc, ob);
                        SelectObject(aa.dc, ohp);
                        DeleteObject(hbr);
                        DeleteObject(hpen);
                    }
                    HBRUSH dbr = CreateSolidBrush(dcol);
                    HPEN ppen = CreatePen(PS_SOLID, 4, th->bg_card);
                    ob = SelectObject(aa.dc, dbr);
                    HGDIOBJ opp = SelectObject(aa.dc, ppen);
                    Ellipse(aa.dc, px * s - r, py * s - r, px * s + r, py * s + r);
                    SelectObject(aa.dc, ob);
                    SelectObject(aa.dc, opp);
                    DeleteObject(dbr);
                    DeleteObject(ppen);
                }

                SelectObject(aa.dc, open);
                DeleteObject(gpen);
                kc_theme_aa2x_end(&aa, mem, 0, 0);
            }

            /* Crisp 1x ClearType axis labels & titles */
            SetBkMode(mem, TRANSPARENT);
            SetTextColor(mem, th->text_muted);
            HGDIOBJ ofnt = SelectObject(mem, kc_pop_font(st->app->dpi, KC_FONT_SMALL));
            for (int row = 0; row <= 7; ++row) {
                double gm = (double)row * 0.5;
                int x0 = 0, gy = 0;
                kc_dd_pt_to_px(&plot, 0U, gm, &x0, &gy);
                wchar_t yl[16];
                _snwprintf(yl, 16, L"%.1fx", gm);
                RECT yr = {rc.left, gy - kc_scale(st->app, 8), plot.left - kc_scale(st->app, 6), gy + kc_scale(st->app, 8)};
                DrawTextW(mem, yl, -1, &yr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
            for (int sp = 0; sp <= 200; sp += 50) {
                int gx = 0, y0 = 0;
                kc_dd_pt_to_px(&plot, (uint16_t)sp, 0.0, &gx, &y0);
                wchar_t xl[16];
                _snwprintf(xl, 16, L"%d", sp);
                RECT xr = {gx - 22, plot.bottom + kc_scale(st->app, 4), gx + 22, plot.bottom + kc_scale(st->app, 20)};
                DrawTextW(mem, xl, -1, &xr, DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
            RECT xt_rc = {plot.left, rc.bottom - kc_scale(st->app, 20), plot.right, rc.bottom - kc_scale(st->app, 4)};
            DrawTextW(mem, L"Mouse speed (inches per second)", -1, &xt_rc, DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(mem, ofnt);

            BitBlt(hdc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
            SelectObject(mem, obmp);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* Layout in 96-DPI units. */
enum {
    DD_W = 720,
    DD_IN = DD_W - 2 * KC_POP_PAD,
    DD_CARD_H = 398,
    DD_ROW1 = KC_POP_HEADER + 42,
    DD_CANVAS = DD_ROW1 + 36,
    DD_CANVAS_H = 250,
    DD_ROW2 = DD_CANVAS + DD_CANVAS_H + 8,
    DD_INFO = DD_ROW2 + 34,
    DD_BTN_Y = KC_POP_HEADER + DD_CARD_H + 12,
    DD_H = DD_BTN_Y + 32 + 16
};

static void kc_dd_load_preset(kc_dyn_dpi_dlg_state_t *st, uint8_t mode) {
    bool enabled = st->draft.enabled;
    uint8_t profile = st->draft.profile;
    kc_m7_dyn_dpi_preset(mode, &st->draft);
    st->draft.enabled = enabled;
    st->draft.profile = profile;
    kc_curve_select(st, st->selected);
    SendDlgItemMessageW(st->dlg, IDC_DD_MODE, CB_SETCURSEL, mode, 0);
    kc_dd_update_info(st);
    InvalidateRect(st->canvas, NULL, FALSE);
}

static void kc_dd_build(kc_dyn_dpi_dlg_state_t *st) {
    static const wchar_t *const modes[] = {L"Custom", L"Classic linear", L"Natural S-curve", L"Jump boost"};
    static const wchar_t *const labels[] = {L"Point", L"Speed (IPS)", L"Gain (16 is 1\u00D7)"};
    static const int label_w[] = {44, 82, 104};
    kc_gui_app_t *app = st->app;
    HWND dlg = st->dlg;
    int left = KC_POP_PAD + 18, inner = DD_IN - 36;

    HWND enable = kc_dialog_add(app, dlg, L"BUTTON", L"Use this curve", WS_TABSTOP | BS_AUTOCHECKBOX, left, DD_ROW1, 200,
                                26, IDC_DD_ENABLE, true);
    SendMessageW(enable, BM_SETCHECK, st->draft.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    kc_dialog_add(app, dlg, L"STATIC", L"Shape", SS_RIGHT | SS_CENTERIMAGE, left + inner - 250, DD_ROW1, 60, 26, 0, true);
    HWND mode = kc_dialog_add(app, dlg, L"COMBOBOX", L"", WS_TABSTOP | KC_COMBO_STYLE, left + inner - 180, DD_ROW1, 180, 26,
                              IDC_DD_MODE, true);
    for (size_t i = 0U; i < ARRAYSIZE(modes); i++) SendMessageW(mode, CB_ADDSTRING, 0, (LPARAM)modes[i]);
    SendMessageW(mode, CB_SETCURSEL, (WPARAM)(st->draft.mode < ARRAYSIZE(modes) ? st->draft.mode : 0U), 0);

    st->canvas = kc_dialog_add(app, dlg, L"KeychronDynDpiCanvas", L"Dynamic DPI curve", 0, KC_POP_PAD + 10, DD_CANVAS,
                               DD_IN - 20, DD_CANVAS_H, IDC_DD_CANVAS, true);
    SetWindowLongPtrW(st->canvas, GWLP_USERDATA, (LONG_PTR)st);

    int x = left;
    for (int i = 0; i < 3; ++i) {
        kc_dialog_add(app, dlg, L"STATIC", labels[i], SS_LEFT | SS_CENTERIMAGE, x, DD_ROW2, label_w[i], 26, 0, true);
        x += label_w[i];
        HWND field = kc_dialog_add(app, dlg, i ? L"EDIT" : L"COMBOBOX", L"",
                                   WS_TABSTOP | (i ? ES_NUMBER | ES_CENTER | WS_BORDER : KC_COMBO_STYLE), x, DD_ROW2, 64,
                                   26, IDC_DD_POINT + i, true);
        x += 64 + 18;
        if (i) {
            SendMessageW(field, EM_SETLIMITTEXT, 3, 0);
            continue;
        }
        for (unsigned j = 1; j <= KC_M7_DYN_DPI_POINTS; j++) {
            wchar_t number[12];
            swprintf(number, 12, L"%u", j);
            SendMessageW(field, CB_ADDSTRING, 0, (LPARAM)number);
        }
    }
    HWND set = kc_dialog_button(app, dlg, L"Set point", left + inner - 110, DD_ROW2 - 1, 110, 28, IDC_DD_UPDATE,
                                KC_BTN_TONAL);
    kc_theme_place_on_card(set);
    kc_dialog_add(app, dlg, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, left, DD_INFO, inner, 20, IDC_DD_INFO,
                  true);

    kc_dialog_button(app, dlg, L"Reset curve", KC_POP_PAD, DD_BTN_Y, 118, 32, IDC_DD_RESET, KC_BTN_SECONDARY);
    HWND apply = kc_dialog_button(app, dlg, L"Apply to mouse", DD_W - KC_POP_PAD - 100 - 8 - 144, DD_BTN_Y, 144, 32,
                                  IDC_DD_APPLY, KC_BTN_PRIMARY);
    HWND close = kc_dialog_button(app, dlg, L"Close", DD_W - KC_POP_PAD - 100, DD_BTN_Y, 100, 32, IDCANCEL,
                                  KC_BTN_SECONDARY);
    EnableWindow(apply, kc_dd_supported(app));
    kc_curve_select(st, 0);
    kc_dd_update_info(st);
    kc_dialog_place(app, dlg, DD_W, DD_H);
    SetFocus(IsWindowEnabled(apply) ? enable : close);
}

static void kc_dd_apply(kc_dyn_dpi_dlg_state_t *st) {
    const kc_m7_full_state_t *dev = &st->app->dev;
    if (!kc_curve_commit(st)) return;
    if (!dev->online || st->pid != dev->paired_pid || st->slot != dev->snap.base.profile_current ||
        st->mode != dev->snap.base.active_work_mode) {
        SetDlgItemTextW(st->dlg, IDC_DD_INFO, L"The mouse or profile changed. Close this window and open it again.");
        return;
    }
    if (!kc_dd_supported(st->app)) return;
    kc_gui_job_t job;
    memset(&job, 0, sizeof(job));
    job.kind = KC_JOB_SET_DYN_DPI;
    job.dyn_dpi = st->draft;
    job.dyn_dpi.profile = dev->snap.base.profile_current;
    if (kc_gui_enqueue_job(st->app, &job, L"Saving Dynamic DPI curve to mouse..."))
        EndDialog(st->dlg, 1);
    else
        SetDlgItemTextW(st->dlg, IDC_DD_INFO, L"The mouse is busy. Try again in a moment.");
}

static INT_PTR CALLBACK kc_dd_proc(HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam) {
    kc_dyn_dpi_dlg_state_t *st = (kc_dyn_dpi_dlg_state_t *)GetWindowLongPtrW(dlg, DWLP_USER);
    INT_PTR ret = 0;
    if (msg == WM_INITDIALOG) {
        st = (kc_dyn_dpi_dlg_state_t *)lparam;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)st);
        st->dlg = dlg;
        kc_dd_build(st);
        return FALSE;
    }
    if (!st) return FALSE;
    if (kc_dialog_base(st->app, dlg, msg, wparam, lparam, &ret)) return ret;
    if (msg == WM_PAINT) {
        wchar_t aside[48];
        swprintf(aside, 48, L"Profile %u", st->slot + 1U);
        kc_gui_card_t card = kc_dialog_card(st->app, KC_POP_PAD, KC_POP_HEADER, DD_IN, DD_CARD_H, L"Acceleration curve",
                                            st->app->dev.online ? aside : NULL);
        kc_dialog_paint(st->app, dlg, KC_GLYPH_CURVE, L"Raise the DPI as the mouse moves faster", &card, 1);
        return TRUE;
    }
    if (msg == WM_CLOSE) {
        EndDialog(dlg, 0);
        return TRUE;
    }
    if (msg != WM_COMMAND) return FALSE;
    WORD id = LOWORD(wparam), code = HIWORD(wparam);
    if ((id == IDC_DD_SPEED || id == IDC_DD_GAIN) && code == EN_CHANGE) {
        if (!st->filling) st->modified = true;
        return TRUE;
    }
    if (id == IDC_DD_POINT && code == CBN_SELCHANGE) {
        int point = (int)SendMessageW((HWND)lparam, CB_GETCURSEL, 0, 0);
        if (!kc_curve_commit(st)) return TRUE;
        st->hover_idx = -1;
        kc_curve_select(st, point);
        kc_dd_update_info(st);
        InvalidateRect(st->canvas, NULL, FALSE);
        return TRUE;
    }
    if (id == IDC_DD_MODE && code == CBN_SELCHANGE) {
        int mode = (int)SendMessageW((HWND)lparam, CB_GETCURSEL, 0, 0);
        if (mode >= KC_M7_DYN_CLASSIC && mode <= KC_M7_DYN_JUMP)
            kc_dd_load_preset(st, (uint8_t)mode);
        else
            st->draft.mode = KC_M7_DYN_CUSTOM;
        return TRUE;
    }
    if (code != BN_CLICKED) return FALSE;
    switch (id) {
        case IDOK: /* Enter in a number field sets that point. */
        case IDC_DD_UPDATE:
            if (kc_curve_commit(st)) kc_dd_update_info(st);
            return TRUE;
        case IDC_DD_ENABLE:
            st->draft.enabled = IsDlgButtonChecked(dlg, IDC_DD_ENABLE) == BST_CHECKED;
            InvalidateRect(st->canvas, NULL, FALSE);
            return TRUE;
        case IDC_DD_RESET:
            kc_dd_load_preset(st, KC_M7_DYN_NATURAL);
            return TRUE;
        case IDC_DD_APPLY:
            kc_dd_apply(st);
            return TRUE;
        case IDCANCEL:
            EndDialog(dlg, 0);
            return TRUE;
        default:
            return FALSE;
    }
}

bool kc_gui_open_dyn_dpi_dialog(kc_gui_app_t *app) {
    if (!app || !app->hwnd || app->modal_depth > 0) return false;
    WNDCLASSW cls = {0};
    cls.lpfnWndProc = kc_dd_canvas_proc;
    cls.hInstance = app->hinst;
    cls.hCursor = LoadCursorW(NULL, IDC_ARROW);
    cls.lpszClassName = L"KeychronDynDpiCanvas";
    RegisterClassW(&cls);

    kc_dyn_dpi_dlg_state_t st;
    memset(&st, 0, sizeof(st));
    st.app = app;
    st.draft = app->dev.dyn_dpi;
    st.pid = app->dev.paired_pid;
    st.slot = app->dev.snap.base.profile_current;
    st.mode = app->dev.snap.base.active_work_mode;
    st.drag_idx = st.hover_idx = -1;
    if (st.draft.point_count != KC_M7_DYN_DPI_POINTS) kc_m7_dyn_dpi_preset(KC_M7_DYN_NATURAL, &st.draft);
    kc_dialog_run(app, L"Dynamic DPI", kc_dd_proc, &st);
    return true;
}

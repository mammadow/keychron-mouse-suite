#include "gui_state.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define IDC_DD_ENABLE 100
#define IDC_DD_MODE   101
#define IDC_DD_CANVAS 102
#define IDC_DD_INFO   103
#define IDC_DD_RESET  104
#define IDC_DD_APPLY  105
#define IDC_DD_CLOSE  106

typedef struct kc_dyn_dpi_dlg_state {
    kc_gui_app_t *app;
    HWND dlg;
    HWND canvas;
    kc_m7_dyn_dpi_t draft;
    int drag_idx;
    int hover_idx;
    bool done;
} kc_dyn_dpi_dlg_state_t;

static void kc_dd_update_info(kc_dyn_dpi_dlg_state_t *st) {
    int idx = (st->hover_idx >= 0) ? st->hover_idx : ((st->drag_idx >= 0) ? st->drag_idx : 0);
    if (idx < 0 || idx >= (int)KC_M7_DYN_DPI_POINTS) idx = 0;
    double gain_x = (double)st->draft.points[idx].gain / 16.0;
    wchar_t buf[192];
    if (st->app->dev.online && st->app->dev.features.dynamic_dpi_support) {
        _snwprintf(buf, 192, L"Point %d: Speed %u IPS  |  Gain %.2fx   (Drag any dot to shape acceleration curve)",
                   idx + 1, (unsigned)st->draft.points[idx].speed, gain_x);
    } else {
        _snwprintf(buf, 192, L"Preview Point %d: Speed %u IPS  |  Gain %.2fx   (Current mouse FW lacks HW Dynamic DPI)",
                   idx + 1, (unsigned)st->draft.points[idx].speed, gain_x);
    }
    buf[191] = L'\0';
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
                int rad = kc_scale(st->app, 8) * s;
                HPEN border_pen = CreatePen(PS_SOLID, 2, th->border_card);
                HGDIOBJ open_b = SelectObject(aa.dc, border_pen);
                HGDIOBJ ob_null = SelectObject(aa.dc, GetStockObject(NULL_BRUSH));
                RoundRect(aa.dc, 1, 1, w * s - 1, h * s - 1, rad, rad);
                SelectObject(aa.dc, ob_null);
                SelectObject(aa.dc, open_b);
                DeleteObject(border_pen);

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
                    COLORREF dcol = hi ? RGB(255, 214, 10) : accent_col;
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
            HGDIOBJ ofnt = SelectObject(mem, st->app->font_small);
            for (int row = 0; row <= 7; ++row) {
                double gm = (double)row * 0.5;
                int x0 = 0, gy = 0;
                kc_dd_pt_to_px(&plot, 0U, gm, &x0, &gy);
                wchar_t yl[16];
                _snwprintf(yl, 16, L"%.1fx", gm);
                RECT yr = {rc.left + 4, gy - 8, plot.left - 6, gy + 8};
                DrawTextW(mem, yl, -1, &yr, DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX);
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
            DrawTextW(mem, L"Mouse Speed (IPS)", -1, &xt_rc, DT_CENTER | DT_SINGLELINE | DT_NOPREFIX);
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

static LRESULT CALLBACK kc_dd_dlg_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    kc_dyn_dpi_dlg_state_t *st = (kc_dyn_dpi_dlg_state_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            const CREATESTRUCTW *cs = (const CREATESTRUCTW *)lParam;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return TRUE;
        }
        case WM_ERASEBKGND:
            if (st) {
                RECT rc;
                GetClientRect(hwnd, &rc);
                FillRect((HDC)wParam, &rc, st->app->theme.br_canvas);
                return 1;
            }
            break;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            if (st) {
                HDC dc = (HDC)wParam;
                SetBkMode(dc, OPAQUE);
                SetBkColor(dc, st->app->theme.bg_canvas);
                SetTextColor(dc, st->app->theme.text_primary);
                return (LRESULT)st->app->theme.br_canvas;
            }
            break;
        case WM_DRAWITEM:
            if (st) {
                const DRAWITEMSTRUCT *dis = (const DRAWITEMSTRUCT *)lParam;
                if (kc_theme_draw_button(st->app, dis)) {
                    return TRUE;
                }
            }
            break;
        case WM_COMMAND:
            if (st) {
                WORD id = LOWORD(wParam);
                WORD code = HIWORD(wParam);
                if (id == IDC_DD_ENABLE && code == BN_CLICKED) {
                    st->draft.enabled = SendMessageW((HWND)lParam, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    InvalidateRect(st->canvas, NULL, FALSE);
                    return 0;
                }
                if (id == IDC_DD_MODE && code == CBN_SELCHANGE) {
                    int sel = (int)SendMessageW((HWND)lParam, CB_GETCURSEL, 0, 0);
                    if (sel >= 1 && sel <= 3) {
                        bool keep_en = st->draft.enabled;
                        uint8_t keep_prof = st->draft.profile;
                        kc_m7_dyn_dpi_preset((uint8_t)sel, &st->draft);
                        st->draft.enabled = keep_en;
                        st->draft.profile = keep_prof;
                        kc_dd_update_info(st);
                        InvalidateRect(st->canvas, NULL, FALSE);
                    }
                    return 0;
                }
                if (id == IDC_DD_RESET && code == BN_CLICKED) {
                    bool keep_en = st->draft.enabled;
                    uint8_t keep_prof = st->draft.profile;
                    kc_m7_dyn_dpi_preset(KC_M7_DYN_NATURAL, &st->draft);
                    st->draft.enabled = keep_en;
                    st->draft.profile = keep_prof;
                    SendMessageW(GetDlgItem(hwnd, IDC_DD_MODE), CB_SETCURSEL, KC_M7_DYN_NATURAL, 0);
                    kc_dd_update_info(st);
                    InvalidateRect(st->canvas, NULL, FALSE);
                    return 0;
                }
                if (id == IDC_DD_APPLY && code == BN_CLICKED) {
                    if (st->app->dev.online && st->app->dev.features.dynamic_dpi_support) {
                        kc_gui_job_t job;
                        memset(&job, 0, sizeof(job));
                        job.kind = KC_JOB_SET_DYN_DPI;
                        job.dyn_dpi = st->draft;
                        job.dyn_dpi.profile = st->app->dev.snap.base.profile_current;
                        kc_gui_enqueue_job(st->app, &job, L"Saving Dynamic DPI curve to mouse...");
                    }
                    st->done = true;
                    return 0;
                }
                if (id == IDC_DD_CLOSE || id == IDCANCEL) {
                    st->done = true;
                    return 0;
                }
            }
            break;
        case WM_CLOSE:
            if (st) {
                st->done = true;
                return 0;
            }
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool kc_gui_open_dyn_dpi_dialog(kc_gui_app_t *app) {
    if (!app || !app->hwnd || app->modal_depth > 0) return false;

    static bool reg = false;
    if (!reg) {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = kc_dd_dlg_proc;
        wc.hInstance = app->hinst;
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = NULL;
        wc.lpszClassName = L"KeychronDynDpiDlg";
        RegisterClassExW(&wc);

        WNDCLASSEXW cc;
        memset(&cc, 0, sizeof(cc));
        cc.cbSize = sizeof(cc);
        cc.lpfnWndProc = kc_dd_canvas_proc;
        cc.hInstance = app->hinst;
        cc.hCursor = LoadCursorW(NULL, IDC_CROSS);
        cc.lpszClassName = L"KeychronDynDpiCanvas";
        RegisterClassExW(&cc);
        reg = true;
    }

    kc_dyn_dpi_dlg_state_t st;
    memset(&st, 0, sizeof(st));
    st.app = app;
    st.draft = app->dev.dyn_dpi;
    if (st.draft.point_count != KC_M7_DYN_DPI_POINTS) {
        kc_m7_dyn_dpi_preset(KC_M7_DYN_NATURAL, &st.draft);
    }
    st.drag_idx = -1;
    st.hover_idx = -1;

    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    DWORD ex_style = WS_EX_DLGMODALFRAME;
    RECT wr = {0, 0, kc_scale(app, 700), kc_scale(app, 456)};
    UINT dpi = app->dpi >= 96U ? app->dpi : 96U;
    AdjustWindowRectExForDpi(&wr, style, FALSE, ex_style, dpi);
    int dw = wr.right - wr.left;
    int dh = wr.bottom - wr.top;
    RECT pr;
    GetWindowRect(app->hwnd, &pr);
    int dx = pr.left + ((pr.right - pr.left) - dw) / 2;
    int dy = pr.top + ((pr.bottom - pr.top) - dh) / 2;
    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    HMONITOR hmon = MonitorFromWindow(app->hwnd, MONITOR_DEFAULTTONEAREST);
    if (GetMonitorInfoW(hmon, &mi)) {
        if (dx + dw > mi.rcWork.right) dx = mi.rcWork.right - dw;
        if (dy + dh > mi.rcWork.bottom) dy = mi.rcWork.bottom - dh;
        if (dx < mi.rcWork.left) dx = mi.rcWork.left;
        if (dy < mi.rcWork.top) dy = mi.rcWork.top;
    }

    HWND dlg = CreateWindowExW(
        ex_style, L"KeychronDynDpiDlg", L"Dynamic DPI Acceleration Curve",
        style,
        dx, dy, dw, dh, app->hwnd, NULL, app->hinst, &st);
    if (!dlg) return false;
    st.dlg = dlg;
    kc_theme_apply_window_chrome(dlg, &app->theme);

    RECT cr;
    GetClientRect(dlg, &cr);
    int m = kc_scale(app, 18);
    int cw = (cr.right - cr.left) - 2 * m;

    HWND chk = CreateWindowExW(0, L"BUTTON", L"Enable Dynamic DPI Curve",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                               m, kc_scale(app, 14), kc_scale(app, 220), kc_scale(app, 24),
                               dlg, (HMENU)(INT_PTR)IDC_DD_ENABLE, app->hinst, NULL);
    SendMessageW(chk, WM_SETFONT, (WPARAM)app->font_ui, TRUE);
    SendMessageW(chk, BM_SETCHECK, st.draft.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    kc_theme_attach_toggle(chk, app);

    HWND cb = CreateWindowExW(0, L"COMBOBOX", L"",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                              m + kc_scale(app, 240), kc_scale(app, 12), kc_scale(app, 170), kc_scale(app, 140),
                              dlg, (HMENU)(INT_PTR)IDC_DD_MODE, app->hinst, NULL);
    SendMessageW(cb, WM_SETFONT, (WPARAM)app->font_ui, TRUE);
    SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"Custom Curve");
    SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"Classic Linear");
    SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"Natural S-Curve");
    SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)L"Jump Boost");
    SendMessageW(cb, CB_SETCURSEL, (WPARAM)(st.draft.mode <= 3U ? st.draft.mode : 0U), 0);
    kc_theme_attach_combo(cb, app);

    st.canvas = CreateWindowExW(0, L"KeychronDynDpiCanvas", L"",
                                WS_CHILD | WS_VISIBLE,
                                m, kc_scale(app, 48), cw, (cr.bottom - cr.top) - kc_scale(app, 134),
                                dlg, (HMENU)(INT_PTR)IDC_DD_CANVAS, app->hinst, NULL);
    SetWindowLongPtrW(st.canvas, GWLP_USERDATA, (LONG_PTR)&st);

    int info_y = cr.bottom - kc_scale(app, 78);
    HWND info = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                                m, info_y, cw, kc_scale(app, 20),
                                dlg, (HMENU)(INT_PTR)IDC_DD_INFO, app->hinst, NULL);
    SendMessageW(info, WM_SETFONT, (WPARAM)app->font_small, TRUE);

    int by = cr.bottom - kc_scale(app, 46);
    HWND b_rst = CreateWindowExW(0, L"BUTTON", L"Reset Natural",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                 m, by, kc_scale(app, 130), kc_scale(app, 30),
                                 dlg, (HMENU)(INT_PTR)IDC_DD_RESET, app->hinst, NULL);
    SendMessageW(b_rst, WM_SETFONT, (WPARAM)app->font_ui, TRUE);
    kc_theme_attach_button(b_rst, app, KC_BTN_SECONDARY);

    HWND b_app = CreateWindowExW(0, L"BUTTON", L"Apply to Mouse",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                 cr.right - m - kc_scale(app, 240), by, kc_scale(app, 134), kc_scale(app, 30),
                                 dlg, (HMENU)(INT_PTR)IDC_DD_APPLY, app->hinst, NULL);
    SendMessageW(b_app, WM_SETFONT, (WPARAM)app->font_bold, TRUE);
    kc_theme_attach_button(b_app, app, KC_BTN_PRIMARY);

    HWND b_cls = CreateWindowExW(0, L"BUTTON", L"Close",
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                 cr.right - m - kc_scale(app, 98), by, kc_scale(app, 98), kc_scale(app, 30),
                                 dlg, (HMENU)(INT_PTR)IDC_DD_CLOSE, app->hinst, NULL);
    SendMessageW(b_cls, WM_SETFONT, (WPARAM)app->font_ui, TRUE);
    kc_theme_attach_button(b_cls, app, KC_BTN_SECONDARY);

    EnableWindow(b_app, app->dev.online && app->dev.features.dynamic_dpi_support);
    kc_dd_update_info(&st);

    app->modal_depth++;
    EnableWindow(app->hwnd, FALSE);
    MSG mloop;
    while (!st.done) {
        BOOL gm = GetMessageW(&mloop, NULL, 0, 0);
        if (gm == 0) {
            PostQuitMessage((int)mloop.wParam);
            break;
        }
        if (gm < 0) {
            break;
        }
        if (!IsDialogMessageW(dlg, &mloop)) {
            TranslateMessage(&mloop);
            DispatchMessageW(&mloop);
        }
    }
    EnableWindow(app->hwnd, TRUE);
    SetForegroundWindow(app->hwnd);
    if (IsWindow(dlg)) {
        DestroyWindow(dlg);
    }
    app->modal_depth--;
    return true;
}

#include "gui_state.h"

#include <commdlg.h>
#include <math.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HWND kc_t5(const kc_gui_app_t *app, int id) {
    return GetDlgItem(app->tab_pages[4], id);
}

static HWND kc_mk5(HWND p, HINSTANCE hi, HFONT f, const wchar_t *cls, const wchar_t *txt,
                   DWORD style, DWORD ex, int id) {
    HWND h = CreateWindowExW(ex, cls, txt, WS_CHILD | WS_VISIBLE | style,
                             0, 0, 10, 10, p, (HMENU)(UINT_PTR)id, hi, NULL);
    if (h && f) SendMessageW(h, WM_SETFONT, (WPARAM)f, TRUE);
    return h;
}

static void kc_t5_active_cfg(const kc_gui_app_t *app, kc_ra_profile_fields_t *out) {
    kc_aim_params_to_rawaccel(&app->aim.analysis.fitted,
                              app->aim.strength_pct,
                              app->aim.rotation_only,
                              out);
}

static uint16_t kc_t5_active_mouse_dpi(const kc_gui_app_t *app) {
    if (app && app->dev.online) {
        uint8_t wm = (app->dev.snap.base.active_work_mode < 3U) ? app->dev.snap.base.active_work_mode : 0U;
        uint8_t st = app->dev.snap.base.dpi.active_stage[wm];
        if (st < KC_M7_MAX_DPI_STAGES && app->dev.snap.base.dpi.values[st] >= 50U) {
            return app->dev.snap.base.dpi.values[st];
        }
        if (app->dev.snap.base.dpi.values[0] >= 50U) {
            return app->dev.snap.base.dpi.values[0];
        }
    }
    return 1600U;
}

/* ============================================================================
 * Dedicated High-Frequency WM_INPUT Calibration & Blind A/B Arena
 * ========================================================================== */

#define KC_ARENA_WND_CLASS   L"KeychronAimArenaWnd"
#define KC_ARENA_TIMER_ID    41U
#define KC_ARENA_SWIPE_GOAL  8U

typedef enum kc_arena_mode {
    KC_ARENA_MODE_CALIB = 0,
    KC_ARENA_MODE_AB    = 1
} kc_arena_mode_t;

typedef enum kc_arena_stage {
    KC_ASTAGE_SWIPE = 0,
    KC_ASTAGE_WAIT_CENTER,
    KC_ASTAGE_ACTIVE_TARGET,
    KC_ASTAGE_DONE
} kc_arena_stage_t;

typedef struct kc_arena_state {
    kc_gui_app_t *app;
    HWND hwnd;
    kc_arena_mode_t mode;
    kc_arena_stage_t stage;

    uint16_t mouse_dpi;
    double px_per_count;
    LARGE_INTEGER qpf;
    LARGE_INTEGER qpc_origin;

    int width;
    int height;
    int center_x;
    int center_y;
    double cur_x;
    double cur_y;
    bool cursor_captured;
    bool raw_registered;
    bool raw_failed;
    bool cancelled;
    bool completed;
    ULONGLONG just_activated_until_ms;

    /* Phase 1: Wrist-arc tilt swipes (8000 Hz safe tracker) */
    kc_aim_swipe_tracker_t swipe_tr;
    double swipe_min_counts;
    kc_aim_swipe_t swipes[KC_AIM_MAX_SWIPES];
    uint32_t swipe_count;

    /* Phase 2 / Blind A/B flick state (8000 Hz safe EMA tracker) */
    double calib_angles[KC_AIM_CALIB_TRIALS];
    kc_aim_ab_trial_spec_t ab_sched[KC_AIM_AB_TRIALS];
    kc_aim_flick_t flicks[KC_AIM_CALIB_TRIALS];
    uint32_t trial_idx;
    uint32_t trial_total;

    double target_x;
    double target_y;
    double target_angle_deg;
    double target_dist_px;
    double target_radius_px;
    uint32_t trial_clicks;

    kc_aim_flick_tracker_t flick_tr;
    double spawn_ms;

    /* A/B calibrated transform */
    kc_aim_transform_t tf;
    bool trial_use_cal;

    /* Cached offscreen backbuffer */
    HDC mem_dc;
    HBITMAP mem_bmp;
    HGDIOBJ old_bmp;
    int bmp_w;
    int bmp_h;
    HFONT font_big;
    HFONT font_med;
    HFONT font_small;
    ULONGLONG flash_until_ms;
    bool flash_hit;
} kc_arena_state_t;

static double kc_qpc_ms(LARGE_INTEGER t0, LARGE_INTEGER t1, LARGE_INTEGER freq) {
    if (freq.QuadPart <= 0 || t1.QuadPart <= t0.QuadPart) {
        return 0.0;
    }
    return 1000.0 * (double)(t1.QuadPart - t0.QuadPart) / (double)freq.QuadPart;
}

static double kc_arena_now_ms(const kc_arena_state_t *st) {
    if (!st || st->qpf.QuadPart <= 0) {
        return 0.0;
    }
    LARGE_INTEGER now_qpc;
    QueryPerformanceCounter(&now_qpc);
    return kc_qpc_ms(st->qpc_origin, now_qpc, st->qpf);
}

static void kc_arena_capture_cursor(kc_arena_state_t *st) {
    if (!st || !st->hwnd || st->cursor_captured) return;
    RECT rc;
    GetWindowRect(st->hwnd, &rc);
    ClipCursor(&rc);
    while (ShowCursor(FALSE) >= 0) {
    }
    st->cursor_captured = true;
}

static void kc_arena_release_cursor(kc_arena_state_t *st) {
    if (!st) return;
    if (st->cursor_captured) {
        ClipCursor(NULL);
        while (ShowCursor(TRUE) < 0) {
        }
        st->cursor_captured = false;
    }
}

static void kc_arena_push_swipe(kc_arena_state_t *st, const kc_aim_swipe_t *sw) {
    if (!st || !sw) return;
    if (st->swipe_count < KC_AIM_MAX_SWIPES) {
        st->swipes[st->swipe_count++] = *sw;
    }
    if (st->swipe_count >= KC_ARENA_SWIPE_GOAL) {
        st->trial_use_cal = false;
        st->stage = KC_ASTAGE_WAIT_CENTER;
        st->cur_x = (double)st->center_x;
        st->cur_y = (double)st->center_y;
    }
}

static void kc_arena_begin_trial(kc_arena_state_t *st) {
    if (st->trial_idx >= st->trial_total) {
        st->completed = true;
        st->stage = KC_ASTAGE_DONE;
        PostMessageW(st->hwnd, WM_CLOSE, 0, 0);
        return;
    }
    if (st->mode == KC_ARENA_MODE_CALIB) {
        st->target_angle_deg = st->calib_angles[st->trial_idx];
        st->trial_use_cal = false;
    } else {
        st->target_angle_deg = st->ab_sched[st->trial_idx].angle_deg;
        st->trial_use_cal = st->ab_sched[st->trial_idx].use_calibrated;
    }

    kc_aim_transform_reset_carry(&st->tf);
    int mindim = (st->width < st->height) ? st->width : st->height;
    st->target_dist_px = 0.33 * (double)mindim;
    int min_r_px = kc_scale(st->app, 140);
    if (st->target_dist_px < (double)min_r_px) st->target_dist_px = (double)min_r_px;
    st->target_radius_px = (double)kc_scale(st->app, 22);

    double rad = st->target_angle_deg * KC_AIM_PI / 180.0;
    st->target_x = (double)st->center_x + st->target_dist_px * cos(rad);
    st->target_y = (double)st->center_y + st->target_dist_px * sin(rad);

    st->cur_x = (double)st->center_x;
    st->cur_y = (double)st->center_y;
    st->trial_clicks = 0U;
    st->spawn_ms = kc_arena_now_ms(st);
    kc_aim_flick_tracker_reset(&st->flick_tr, st->spawn_ms);
    st->stage = KC_ASTAGE_ACTIVE_TARGET;
}

static void kc_arena_handle_click(kc_arena_state_t *st) {
    if (GetTickCount64() < st->just_activated_until_ms) {
        return;
    }
    if (st->stage == KC_ASTAGE_WAIT_CENTER) {
        double dx = st->cur_x - (double)st->center_x;
        double dy = st->cur_y - (double)st->center_y;
        double center_r = (double)kc_scale(st->app, 24);
        if (hypot(dx, dy) <= center_r) {
            kc_arena_begin_trial(st);
        }
        return;
    }
    if (st->stage != KC_ASTAGE_ACTIVE_TARGET) {
        return;
    }

    st->trial_clicks++;
    double dx = st->cur_x - st->target_x;
    double dy = st->cur_y - st->target_y;
    if (hypot(dx, dy) <= st->target_radius_px) {
        double total_ms = kc_arena_now_ms(st) - st->spawn_ms;
        if (total_ms < 0.0) total_ms = 0.0;

        double ux = cos(st->target_angle_deg * KC_AIM_PI / 180.0);
        double uy = sin(st->target_angle_deg * KC_AIM_PI / 180.0);

        double end_x = st->flick_tr.primary_locked ? st->flick_tr.primary_px_x : st->cur_x;
        double end_y = st->flick_tr.primary_locked ? st->flick_tr.primary_px_y : st->cur_y;
        double rx = end_x - (double)st->center_x;
        double ry = end_y - (double)st->center_y;
        double proj = st->flick_tr.primary_locked ? st->flick_tr.primary_proj_px : (rx * ux + ry * uy);
        double prim_ms = st->flick_tr.primary_locked ? st->flick_tr.primary_time_ms : total_ms;
        if (prim_ms > total_ms) prim_ms = total_ms;

        kc_aim_flick_t *fl = &st->flicks[st->trial_idx];
        fl->target_angle_deg = st->target_angle_deg;
        fl->target_dist_px = st->target_dist_px;
        fl->primary_ratio = (st->target_dist_px > 1.0) ? (proj / st->target_dist_px) : 1.0;
        fl->lateral_err_deg = (hypot(rx, ry) >= 12.0)
            ? (atan2(ux * ry - uy * rx, ux * rx + uy * ry) * 180.0 / KC_AIM_PI) : 0.0;
        fl->total_time_ms = total_ms;
        fl->correction_time_ms = (total_ms > prim_ms) ? (total_ms - prim_ms) : 0.0;
        fl->clicks_needed = st->trial_clicks;
        fl->peak_speed_cps = st->flick_tr.peak_cps;

        st->flash_hit = (st->trial_clicks == 1U);
        st->flash_until_ms = GetTickCount64() + 120ULL;
        st->trial_idx++;

        if (st->trial_idx >= st->trial_total) {
            st->completed = true;
            st->stage = KC_ASTAGE_DONE;
            PostMessageW(st->hwnd, WM_CLOSE, 0, 0);
        } else {
            st->trial_use_cal = false;
            st->stage = KC_ASTAGE_WAIT_CENTER;
        }
    }
}

static void kc_arena_handle_raw_mouse(kc_arena_state_t *st, const RAWMOUSE *rm) {
    if (!st || !rm || st->stage == KC_ASTAGE_DONE || !st->cursor_captured) return;
    if ((rm->usFlags & MOUSE_MOVE_ABSOLUTE) != 0U) return;

    double raw_dx = (double)rm->lLastX;
    double raw_dy = (double)rm->lLastY;
    double now_ms = kc_arena_now_ms(st);

    if (raw_dx != 0.0 || raw_dy != 0.0) {
        if (st->stage == KC_ASTAGE_SWIPE) {
            kc_aim_swipe_t sw;
            if (kc_aim_swipe_tracker_feed(&st->swipe_tr, raw_dx, raw_dy, now_ms, st->swipe_min_counts, &sw)) {
                kc_arena_push_swipe(st, &sw);
            }
        } else {
            double eff_dx = raw_dx;
            double eff_dy = raw_dy;
            if (st->trial_use_cal) {
                kc_aim_transform_apply(&st->tf, raw_dx, raw_dy, &eff_dx, &eff_dy);
            }
            st->cur_x += eff_dx * st->px_per_count;
            st->cur_y += eff_dy * st->px_per_count;

            if (st->cur_x < 6.0) st->cur_x = 6.0;
            if (st->cur_y < 6.0) st->cur_y = 6.0;
            if (st->cur_x > (double)(st->width - 6)) st->cur_x = (double)(st->width - 6);
            if (st->cur_y > (double)(st->height - 6)) st->cur_y = (double)(st->height - 6);

            if (st->stage == KC_ASTAGE_ACTIVE_TARGET) {
                kc_aim_flick_tracker_feed(&st->flick_tr, raw_dx, raw_dy,
                                          st->cur_x, st->cur_y,
                                          (double)st->center_x, (double)st->center_y,
                                          st->target_angle_deg, st->target_dist_px,
                                          now_ms, st->spawn_ms);
            }
        }
    }

    if ((rm->usButtonFlags & RI_MOUSE_LEFT_BUTTON_DOWN) != 0U) {
        kc_arena_handle_click(st);
    }
}

static void kc_arena_paint(kc_arena_state_t *st, HDC hdc) {
    if (!st || st->width <= 0 || st->height <= 0) return;

    if (!st->mem_dc || st->bmp_w != st->width || st->bmp_h != st->height) {
        if (st->mem_dc && st->old_bmp) {
            SelectObject(st->mem_dc, st->old_bmp);
            st->old_bmp = NULL;
        }
        if (st->mem_bmp) {
            DeleteObject(st->mem_bmp);
            st->mem_bmp = NULL;
        }
        if (st->mem_dc) {
            DeleteDC(st->mem_dc);
            st->mem_dc = NULL;
        }
        st->mem_dc = CreateCompatibleDC(hdc);
        st->mem_bmp = st->mem_dc ? CreateCompatibleBitmap(hdc, st->width, st->height) : NULL;
        st->bmp_w = st->width;
        st->bmp_h = st->height;
        if (st->mem_dc && st->mem_bmp) {
            st->old_bmp = SelectObject(st->mem_dc, st->mem_bmp);
        } else {
            if (st->mem_bmp) {
                DeleteObject(st->mem_bmp);
                st->mem_bmp = NULL;
            }
            if (st->mem_dc) {
                DeleteDC(st->mem_dc);
                st->mem_dc = NULL;
            }
        }
    }
    HDC dc = (st->mem_dc && st->mem_bmp) ? st->mem_dc : hdc;

    RECT bg_rc = {0, 0, st->width, st->height};
    HBRUSH br_bg = CreateSolidBrush(RGB(20, 20, 23));
    FillRect(dc, &bg_rc, br_bg);
    DeleteObject(br_bg);

    /* Top header banner */
    SetBkMode(dc, TRANSPARENT);
    HFONT old_f = (HFONT)SelectObject(dc, st->font_big);
    SetTextColor(dc, RGB(240, 244, 248));
    wchar_t hdr[192];
    if (st->mode == KC_ARENA_MODE_CALIB) {
        if (st->stage == KC_ASTAGE_SWIPE) {
            _snwprintf(hdr, 192, L"Calibration Step 1/2: Natural Horizontal Swipes (%u / %u)",
                       (unsigned)st->swipe_count, (unsigned)KC_ARENA_SWIPE_GOAL);
        } else {
            _snwprintf(hdr, 192, L"Calibration Step 2/2: 360\u00B0 Center-Out Flicks (%u / %u)",
                       (unsigned)st->trial_idx, (unsigned)st->trial_total);
        }
    } else {
        _snwprintf(hdr, 192, L"Blind A/B Test: Condition Hidden (%u / %u)",
                   (unsigned)st->trial_idx, (unsigned)st->trial_total);
    }
    hdr[191] = L'\0';
    int sx24 = kc_scale(st->app, 24);
    RECT hrc = {sx24, kc_scale(st->app, 14), st->width - sx24, kc_scale(st->app, 52)};
    DrawTextW(dc, hdr, -1, &hrc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(dc, st->font_med);
    SetTextColor(dc, RGB(161, 161, 170));
    const wchar_t *sub = L"";
    if (st->stage == KC_ASTAGE_SWIPE) {
        sub = L"Hold mouse normally and swipe left/right briskly. Cursor is hidden so you don't compensate.  [Space = Skip | Esc = Cancel]";
    } else if (st->stage == KC_ASTAGE_WAIT_CENTER) {
        sub = (st->mode == KC_ARENA_MODE_AB)
            ? L"Click the orange center anchor to spawn the next target (Baseline vs Calibrated is randomized).  [Esc = Cancel]"
            : L"Click the orange center anchor, then flick cleanly to the ring target.  [Esc = Cancel]";
    } else if (st->stage == KC_ASTAGE_ACTIVE_TARGET) {
        sub = L"Flick and click the target!  [Esc = Cancel]";
    }
    RECT src_rc = {sx24, kc_scale(st->app, 54), st->width - sx24, kc_scale(st->app, 84)};
    DrawTextW(dc, sub, -1, &src_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    if (st->stage == KC_ASTAGE_SWIPE) {
        int bar_w = kc_scale(st->app, 420);
        int bar_h = kc_scale(st->app, 14);
        int bx = st->center_x - bar_w / 2;
        int by = st->center_y;
        RECT outer = {bx, by, bx + bar_w, by + bar_h};
        HBRUSH b0 = CreateSolidBrush(RGB(42, 42, 48));
        FillRect(dc, &outer, b0);
        DeleteObject(b0);
        int fw = (int)((bar_w * (int)st->swipe_count) / (int)KC_ARENA_SWIPE_GOAL);
        RECT fill_r = {bx, by, bx + fw, by + bar_h};
        HBRUSH b1 = CreateSolidBrush(RGB(255, 107, 58));
        FillRect(dc, &fill_r, b1);
        DeleteObject(b1);

        /* Subtle desk horizontal line reference only near edges */
        int half_ref = kc_scale(st->app, 240);
        int dy_ref = kc_scale(st->app, 60);
        HPEN hp = CreatePen(PS_DOT, 1, RGB(56, 56, 64));
        HGDIOBJ op = SelectObject(dc, hp);
        MoveToEx(dc, st->center_x - half_ref, st->center_y - dy_ref, NULL);
        LineTo(dc, st->center_x + half_ref, st->center_y - dy_ref);
        SelectObject(dc, op);
        DeleteObject(hp);
    } else {
        /* Subtle outer ring guide */
        int rr = (int)(((st->width < st->height) ? st->width : st->height) * 0.33);
        int min_rr = kc_scale(st->app, 140);
        if (rr < min_rr) rr = min_rr;
        HPEN rpen = CreatePen(PS_DOT, 1, RGB(40, 40, 46));
        HGDIOBJ op = SelectObject(dc, rpen);
        HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Ellipse(dc, st->center_x - rr, st->center_y - rr, st->center_x + rr, st->center_y + rr);
        SelectObject(dc, op);
        SelectObject(dc, ob);
        DeleteObject(rpen);

        if (st->stage == KC_ASTAGE_WAIT_CENTER) {
            double center_r = (double)kc_scale(st->app, 24);
            int cr = kc_scale(st->app, 16);
            bool hov = hypot(st->cur_x - (double)st->center_x, st->cur_y - (double)st->center_y) <= center_r;
            COLORREF ccol = hov ? RGB(255, 138, 88) : RGB(255, 107, 58);
            HBRUSH cbr = CreateSolidBrush(ccol);
            HPEN cpen = CreatePen(PS_SOLID, 2, RGB(255, 225, 210));
            op = SelectObject(dc, cpen);
            ob = SelectObject(dc, cbr);
            Ellipse(dc, st->center_x - cr, st->center_y - cr, st->center_x + cr, st->center_y + cr);
            SelectObject(dc, op);
            SelectObject(dc, ob);
            DeleteObject(cbr);
            DeleteObject(cpen);
        } else if (st->stage == KC_ASTAGE_ACTIVE_TARGET) {
            int tx = (int)st->target_x;
            int ty = (int)st->target_y;
            int tr = (int)st->target_radius_px;
            int pip = kc_scale(st->app, 4);
            if (pip < 3) pip = 3;
            bool hov = hypot(st->cur_x - st->target_x, st->cur_y - st->target_y) <= st->target_radius_px;
            HBRUSH tbr = CreateSolidBrush(hov ? RGB(42, 232, 165) : RGB(24, 184, 224));
            HPEN tpen = CreatePen(PS_SOLID, 2, RGB(230, 250, 255));
            op = SelectObject(dc, tpen);
            ob = SelectObject(dc, tbr);
            Ellipse(dc, tx - tr, ty - tr, tx + tr, ty + tr);
            SelectObject(dc, op);
            SelectObject(dc, ob);
            DeleteObject(tbr);
            DeleteObject(tpen);

            /* Center bullseye pip */
            HBRUSH pbr = CreateSolidBrush(RGB(255, 255, 255));
            ob = SelectObject(dc, pbr);
            Ellipse(dc, tx - pip, ty - pip, tx + pip, ty + pip);
            SelectObject(dc, ob);
            DeleteObject(pbr);
        }

        if (GetTickCount64() < st->flash_until_ms) {
            int fw2 = kc_scale(st->app, 90);
            SelectObject(dc, st->font_small);
            SetTextColor(dc, st->flash_hit ? RGB(66, 224, 138) : RGB(255, 184, 72));
            RECT frc = {st->center_x - fw2, st->center_y + kc_scale(st->app, 24),
                        st->center_x + fw2, st->center_y + kc_scale(st->app, 48)};
            DrawTextW(dc, st->flash_hit ? L"First-shot Hit!" : L"Hit", -1, &frc,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }

        /* Crisp crosshair cursor rendered in Raw-Input coordinates */
        int cx = (int)st->cur_x;
        int cy = (int)st->cur_y;
        int xr = kc_scale(st->app, 9);
        HPEN xpen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
        op = SelectObject(dc, xpen);
        MoveToEx(dc, cx - xr, cy, NULL); LineTo(dc, cx + xr + 1, cy);
        MoveToEx(dc, cx, cy - xr, NULL); LineTo(dc, cx, cy + xr + 1);
        SelectObject(dc, op);
        DeleteObject(xpen);
    }

    SelectObject(dc, st->font_small);
    SetTextColor(dc, RGB(118, 118, 128));
    wchar_t foot[128];
    _snwprintf(foot, 128, L"Active Mouse DPI: %u   |   Raw Input (WM_INPUT)", (unsigned)st->mouse_dpi);
    foot[127] = L'\0';
    RECT bot_rc = {sx24, st->height - kc_scale(st->app, 36), st->width - sx24, st->height - kc_scale(st->app, 10)};
    DrawTextW(dc, foot, -1, &bot_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(dc, old_f);

    if (dc != hdc) {
        BitBlt(hdc, 0, 0, st->width, st->height, dc, 0, 0, SRCCOPY);
    }
}

static LRESULT CALLBACK kc_arena_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    kc_arena_state_t *st = (kc_arena_state_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            const CREATESTRUCTW *cs = (const CREATESTRUCTW *)lparam;
            st = cs ? (kc_arena_state_t *)cs->lpCreateParams : NULL;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)st);
            if (st) {
                st->hwnd = hwnd;
                RAWINPUTDEVICE rid;
                rid.usUsagePage = 0x01U;
                rid.usUsage = 0x02U;
                rid.dwFlags = 0U;
                rid.hwndTarget = hwnd;
                if (!RegisterRawInputDevices(&rid, 1U, (UINT)sizeof(rid))) {
                    st->raw_failed = true;
                    st->cancelled = true;
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
                    return 0;
                }
                st->raw_registered = true;
                SetTimer(hwnd, KC_ARENA_TIMER_ID, 10U, NULL);
            }
            return 0;
        }
        case WM_SIZE:
            if (st) {
                st->width = LOWORD(lparam);
                st->height = HIWORD(lparam);
                st->center_x = st->width / 2;
                st->center_y = (st->height + kc_scale(st->app, 40)) / 2;
                if (!st->cursor_captured && st->stage != KC_ASTAGE_DONE) {
                    st->cur_x = (double)st->center_x;
                    st->cur_y = (double)st->center_y;
                }
            }
            return 0;

        case WM_INPUT:
            if (st) {
                UINT sz = 0U;
                GetRawInputData((HRAWINPUT)lparam, RID_INPUT, NULL, &sz, (UINT)sizeof(RAWINPUTHEADER));
                if (sz > 0U && sz <= 256U) {
                    union {
                        RAWINPUT ri;
                        BYTE bytes[256];
                    } rawbuf;
                    if (GetRawInputData((HRAWINPUT)lparam, RID_INPUT, rawbuf.bytes, &sz,
                                        (UINT)sizeof(RAWINPUTHEADER)) == sz) {
                        if (rawbuf.ri.header.dwType == RIM_TYPEMOUSE) {
                            kc_arena_handle_raw_mouse(st, &rawbuf.ri.data.mouse);
                        }
                    }
                }
            }
            return DefWindowProcW(hwnd, msg, wparam, lparam);

        case WM_TIMER:
            if (st && wparam == KC_ARENA_TIMER_ID) {
                if (st->stage == KC_ASTAGE_SWIPE && st->swipe_tr.has_last &&
                    fabs(st->swipe_tr.dx) >= st->swipe_min_counts) {
                    double now_ms = kc_arena_now_ms(st);
                    if (now_ms - st->swipe_tr.last_ms > 160.0) {
                        kc_aim_swipe_t sw;
                        if (kc_aim_swipe_tracker_flush(&st->swipe_tr, st->swipe_min_counts, &sw)) {
                            kc_arena_push_swipe(st, &sw);
                        }
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            kc_arena_paint(st, hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_LBUTTONDOWN:
            if (st && !st->cursor_captured && st->stage != KC_ASTAGE_DONE) {
                kc_arena_capture_cursor(st);
            }
            return 0;

        case WM_ACTIVATE:
            if (st) {
                if (LOWORD(wparam) == WA_INACTIVE) {
                    kc_arena_release_cursor(st);
                } else if (st->stage != KC_ASTAGE_DONE) {
                    if (!st->cursor_captured) {
                        st->just_activated_until_ms = GetTickCount64() + 120ULL;
                    }
                    kc_arena_capture_cursor(st);
                }
            }
            return 0;

        case WM_KEYDOWN:
            if (st) {
                if (wparam == VK_ESCAPE) {
                    st->cancelled = true;
                    DestroyWindow(hwnd);
                    return 0;
                }
                if (wparam == VK_SPACE && st->stage == KC_ASTAGE_SWIPE) {
                    st->trial_use_cal = false;
                    st->stage = KC_ASTAGE_WAIT_CENTER;
                    st->cur_x = (double)st->center_x;
                    st->cur_y = (double)st->center_y;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            break;

        case WM_CLOSE:
            if (st && !st->completed) {
                st->cancelled = true;
            }
            kc_arena_release_cursor(st);
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            if (st) {
                KillTimer(hwnd, KC_ARENA_TIMER_ID);
                if (st->raw_registered) {
                    RAWINPUTDEVICE rid;
                    rid.usUsagePage = 0x01U;
                    rid.usUsage = 0x02U;
                    rid.dwFlags = RIDEV_REMOVE;
                    rid.hwndTarget = NULL;
                    RegisterRawInputDevices(&rid, 1U, (UINT)sizeof(rid));
                    st->raw_registered = false;
                }
                kc_arena_release_cursor(st);
                st->hwnd = NULL;
            }
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static bool kc_aim_arena_run(kc_gui_app_t *app, kc_arena_mode_t mode) {
    if (!app || !app->hwnd || app->modal_depth > 0) return false;
    kc_gui_hide_toast(app);
    static const wchar_t *k_cls = L"KeychronAimArenaWnd";
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    if (!GetClassInfoExW(app->hinst, k_cls, &wc)) {
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = kc_arena_wnd_proc;
        wc.hInstance = app->hinst;
        wc.hCursor = LoadCursorW(NULL, IDC_CROSS);
        wc.lpszClassName = k_cls;
        if (!RegisterClassExW(&wc)) return false;
    }

    MONITORINFO mi;
    memset(&mi, 0, sizeof(mi));
    mi.cbSize = sizeof(mi);
    HMONITOR mon = MonitorFromWindow(app->hwnd, MONITOR_DEFAULTTONEAREST);
    if (!GetMonitorInfoW(mon, &mi)) {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &mi.rcWork, 0);
    }
    int mw = mi.rcWork.right - mi.rcWork.left;
    int mh = mi.rcWork.bottom - mi.rcWork.top;
    int aw = (mw * 88) / 100;
    int ah = (mh * 88) / 100;
    int ax = mi.rcWork.left + (mw - aw) / 2;
    int ay = mi.rcWork.top + (mh - ah) / 2;

    kc_arena_state_t *st = (kc_arena_state_t *)calloc(1U, sizeof(kc_arena_state_t));
    if (!st) return false;

    st->app = app;
    st->mode = mode;
    st->mouse_dpi = kc_t5_active_mouse_dpi(app);
    UINT mon_dpi = (app->dpi > 0U) ? app->dpi : 96U;
    st->px_per_count = (800.0 / (double)st->mouse_dpi) * ((double)mon_dpi / 96.0);
    if (st->px_per_count < 0.08) st->px_per_count = 0.08;
    if (st->px_per_count > 4.0) st->px_per_count = 4.0;
    st->swipe_min_counts = (double)st->mouse_dpi / 3.0;
    if (st->swipe_min_counts < 140.0) st->swipe_min_counts = 140.0;
    kc_aim_swipe_tracker_reset(&st->swipe_tr);
    QueryPerformanceFrequency(&st->qpf);
    QueryPerformanceCounter(&st->qpc_origin);

    uint32_t seed = (uint32_t)(GetTickCount64() & 0xFFFFFFFFULL);
    if (mode == KC_ARENA_MODE_CALIB) {
        st->stage = KC_ASTAGE_SWIPE;
        st->trial_total = KC_AIM_CALIB_TRIALS;
        kc_aim_generate_calib_angles(seed, st->calib_angles);
    } else {
        st->stage = KC_ASTAGE_WAIT_CENTER;
        st->trial_total = KC_AIM_AB_TRIALS;
        kc_aim_generate_ab_schedule(seed, st->ab_sched);
        kc_ra_profile_fields_t cfg;
        kc_t5_active_cfg(app, &cfg);
        kc_aim_transform_init(&st->tf, &cfg);
    }

    const wchar_t *ui_font = kc_theme_ui_font_name();
    st->font_big = CreateFontW(-kc_scale(app, 22), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, ui_font);
    st->font_med = CreateFontW(-kc_scale(app, 15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, ui_font);
    st->font_small = CreateFontW(-kc_scale(app, 13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, ui_font);

    HWND w = CreateWindowExW(
        WS_EX_TOPMOST, k_cls,
        (mode == KC_ARENA_MODE_CALIB) ? L"Aim Calibration Arena" : L"Blind A/B Arena",
        WS_POPUP | WS_VISIBLE | WS_BORDER,
        ax, ay, aw, ah, app->hwnd, NULL, app->hinst, st);
    if (!w) {
        if (st->font_big) DeleteObject(st->font_big);
        if (st->font_med) DeleteObject(st->font_med);
        if (st->font_small) DeleteObject(st->font_small);
        free(st);
        return false;
    }

    app->modal_depth++;
    EnableWindow(app->hwnd, FALSE);
    SetForegroundWindow(w);
    SetFocus(w);
    kc_arena_capture_cursor(st);

    MSG msg;
    while (st->hwnd && IsWindow(st->hwnd)) {
        BOOL gm = GetMessageW(&msg, NULL, 0, 0);
        if (gm == 0) {
            PostQuitMessage((int)msg.wParam);
            break;
        }
        if (gm < 0) {
            break;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    HWND leftover = st->hwnd;
    kc_arena_release_cursor(st);
    EnableWindow(app->hwnd, TRUE);
    SetForegroundWindow(app->hwnd);
    if (leftover && IsWindow(leftover)) {
        DestroyWindow(leftover);
    }
    app->modal_depth--;

    if (st->raw_failed) {
        MessageBoxW(app->hwnd,
                    L"Could not register Raw Input (WM_INPUT) for high-frequency calibration.",
                    L"Raw Input Error", MB_OK | MB_ICONERROR);
    }

    bool ok = false;
    if (st->completed && !st->cancelled) {
        if (mode == KC_ARENA_MODE_CALIB) {
            kc_aim_analysis_t next_a;
            if (kc_aim_analyze(st->swipes, st->swipe_count, st->flicks, st->trial_idx, &next_a)) {
                app->aim.analysis = next_a;
                memset(&app->aim.ab, 0, sizeof(app->aim.ab));
                kc_aim_save_persist(&app->aim);
                ok = true;
            }
        } else {
            kc_aim_ab_summary_t next_ab;
            if (kc_aim_ab_summarize(st->ab_sched, st->flicks, st->trial_idx, &next_ab)) {
                app->aim.ab = next_ab;
                kc_aim_save_persist(&app->aim);
                ok = true;
            }
        }
    }

    if (st->mem_dc && st->old_bmp) {
        SelectObject(st->mem_dc, st->old_bmp);
        st->old_bmp = NULL;
    }
    if (st->mem_bmp) DeleteObject(st->mem_bmp);
    if (st->mem_dc) DeleteDC(st->mem_dc);
    if (st->font_big) DeleteObject(st->font_big);
    if (st->font_med) DeleteObject(st->font_med);
    if (st->font_small) DeleteObject(st->font_small);
    free(st);
    return ok;
}

/* ============================================================================
 * Tab 5 (Aim Lab) Page & Radar Chart
 * ========================================================================== */

bool kc_gui_aim_create_page(kc_gui_app_t *app) {
    HWND p4 = app->tab_pages[4];
    HINSTANCE hi = app->hinst;
    HFONT fui = app->font_ui;
    HFONT fb = app->font_bold;
    HFONT fm = app->font_mono;

    /* Segmented Pill Sub-Tabs */
    kc_theme_attach_button(kc_mk5(p4, hi, fui, L"BUTTON", L"Calibrate & Curve", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T5_CALIB), app, KC_BTN_SEG);
    kc_theme_attach_button(kc_mk5(p4, hi, fui, L"BUTTON", L"Driver & Export", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_SEG_T5_DRV), app, KC_BTN_SEG);

    /* Left Card: Polar Radar Chart + Diagnostics */
    kc_mk5(p4, hi, fui, L"BUTTON", L"360 Degree Polar Bias and Tilt Radar", BS_OWNERDRAW, 0, IDC_AIM_POLAR_CHART);
    kc_mk5(p4, hi, fui, L"STATIC", L"", 0, 0, IDC_AIM_STATS_LBL);

    /* Right Card 1: Drills & Blind A/B */
    kc_theme_attach_button(kc_mk5(p4, hi, fb, L"BUTTON", L"Start Calibration", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AIM_START_CALIB),
                           app, KC_BTN_PRIMARY);
    kc_theme_attach_button(kc_mk5(p4, hi, fb, L"BUTTON", L"Blind A/B Test (24)", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AIM_START_AB),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk5(p4, hi, fui, L"BUTTON", L"Clear", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AIM_CLEAR),
                           app, KC_BTN_DANGER);
    HWND ed_ab = kc_mk5(p4, hi, fm, L"EDIT", L"", ES_MULTILINE | ES_READONLY | WS_BORDER | WS_TABSTOP, 0, IDC_AIM_AB_LBL);
    kc_theme_attach_edit(ed_ab, app);

    /* Right Card 2: Fitted Curve Controls */
    kc_mk5(p4, hi, fui, L"STATIC", L"Strength:", 0, 0, 973);
    HWND sl = kc_mk5(p4, hi, fui, TRACKBAR_CLASSW, L"", TBS_NOTICKS | WS_TABSTOP, 0, IDC_AIM_STRENGTH_SL);
    SendMessageW(sl, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
    kc_theme_attach_slider(sl, app);
    kc_mk5(p4, hi, fb, L"STATIC", L"60%", SS_RIGHT, 0, IDC_AIM_STRENGTH_VAL);
    kc_theme_attach_toggle(kc_mk5(p4, hi, fui, L"BUTTON", L"Rotation only (disable L/R, U/D, Y/X)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_AIM_ROT_ONLY), app);
    kc_theme_attach_toggle(kc_mk5(p4, hi, fui, L"BUTTON", L"Target Keychron M7 8K only (keep touchpad raw)", BS_AUTOCHECKBOX | WS_TABSTOP, 0, IDC_AIM_M7_ONLY), app);
    HWND ed_par = kc_mk5(p4, hi, fm, L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 0, IDC_AIM_PARAMS_ED);
    kc_theme_attach_edit(ed_par, app);

    /* Right Card 3: Official RawAccel Driver Integration */
    kc_mk5(p4, hi, fui, L"BUTTON", L"RawAccel Driver Status", BS_OWNERDRAW, 0, IDC_AIM_RA_STATUS);
    kc_theme_attach_button(kc_mk5(p4, hi, fb, L"BUTTON", L"Apply to RawAccel", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AIM_RA_APPLY),
                           app, KC_BTN_TONAL);
    kc_theme_attach_button(kc_mk5(p4, hi, fui, L"BUTTON", L"Export settings.json...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AIM_RA_EXPORT),
                           app, KC_BTN_SECONDARY);
    kc_theme_attach_button(kc_mk5(p4, hi, fui, L"BUTTON", L"Reset 1:1", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AIM_RA_RESET),
                           app, KC_BTN_DANGER);
    kc_theme_attach_button(kc_mk5(p4, hi, fui, L"BUTTON", L"Locate writer.exe...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AIM_RA_BROWSE),
                           app, KC_BTN_SUBTLE);
    kc_theme_attach_button(kc_mk5(p4, hi, fui, L"BUTTON", L"Get RawAccel...", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AIM_RA_GET),
                           app, KC_BTN_SUBTLE);
    kc_theme_attach_button(kc_mk5(p4, hi, fui, L"BUTTON", L"Verify Live", BS_OWNERDRAW | WS_TABSTOP, 0, IDC_AIM_RA_VERIFY),
                           app, KC_BTN_SUBTLE);

    return true;
}

static void kc_t5_apply_subtab_vis(const kc_gui_app_t *app) {
    if (!app || !app->tab_pages[4]) return;
    int s0 = (app->subtab_aim == 0) ? SW_SHOW : SW_HIDE;
    int s1 = (app->subtab_aim == 1) ? SW_SHOW : SW_HIDE;
    kc_theme_set_seg_active(kc_t5(app, IDC_SEG_T5_CALIB), app->subtab_aim == 0);
    kc_theme_set_seg_active(kc_t5(app, IDC_SEG_T5_DRV), app->subtab_aim == 1);

    ShowWindow(kc_t5(app, IDC_AIM_POLAR_CHART), s0);
    ShowWindow(kc_t5(app, IDC_AIM_STATS_LBL), s0);
    ShowWindow(kc_t5(app, IDC_AIM_START_CALIB), s0);
    ShowWindow(kc_t5(app, IDC_AIM_START_AB), s0);
    ShowWindow(kc_t5(app, IDC_AIM_CLEAR), s0);
    ShowWindow(kc_t5(app, IDC_AIM_AB_LBL), s0);
    ShowWindow(kc_t5(app, 973), s0);
    ShowWindow(kc_t5(app, IDC_AIM_STRENGTH_SL), s0);
    ShowWindow(kc_t5(app, IDC_AIM_STRENGTH_VAL), s0);
    ShowWindow(kc_t5(app, IDC_AIM_ROT_ONLY), s0);
    ShowWindow(kc_t5(app, IDC_AIM_M7_ONLY), s0);

    ShowWindow(kc_t5(app, IDC_AIM_PARAMS_ED), s1);
    ShowWindow(kc_t5(app, IDC_AIM_RA_BROWSE), s1);
    ShowWindow(kc_t5(app, IDC_AIM_RA_GET), s1);
    ShowWindow(kc_t5(app, IDC_AIM_RA_VERIFY), s1);
    ShowWindow(kc_t5(app, IDC_AIM_RA_EXPORT), s1);

    /* Shared across both sub-tabs */
    ShowWindow(kc_t5(app, IDC_AIM_RA_STATUS), SW_SHOW);
    ShowWindow(kc_t5(app, IDC_AIM_RA_APPLY), SW_SHOW);
    ShowWindow(kc_t5(app, IDC_AIM_RA_RESET), SW_SHOW);
}

void kc_gui_aim_layout(kc_gui_app_t *app, const RECT *rc) {
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    int m = kc_scale(app, 18);
    int cgap = kc_scale(app, 14);
    int inner_w = w - 2 * m;

    int seg_y = kc_scale(app, 12);
    int seg_h = kc_scale(app, 36);
    int seg_pad = kc_scale(app, 4);
    int content_y = seg_y + seg_h + kc_scale(app, 14);
    int box_h = h - content_y - kc_scale(app, 14);
    if (box_h < kc_scale(app, 360)) box_h = kc_scale(app, 360);

    int sbw = kc_scale(app, 152);
    int stw = sbw * 2 + seg_pad * 2 + kc_scale(app, 4);
    app->page_has_seg_track[4] = true;
    app->page_seg_in_card[4] = false;
    app->page_seg_track[4] = (RECT){m, seg_y, m + stw, seg_y + seg_h};
    MoveWindow(kc_t5(app, IDC_SEG_T5_CALIB), m + seg_pad, seg_y + seg_pad, sbw, seg_h - seg_pad * 2, TRUE);
    MoveWindow(kc_t5(app, IDC_SEG_T5_DRV), m + seg_pad + sbw + kc_scale(app, 4), seg_y + seg_pad, sbw, seg_h - seg_pad * 2, TRUE);

    if (app->subtab_aim == 0) {
        int left_w = (inner_w * 43) / 100;
        if (left_w < kc_scale(app, 340)) left_w = kc_scale(app, 340);
        if (left_w > kc_scale(app, 460)) left_w = kc_scale(app, 460);
        int right_x = m + left_w + cgap;
        int right_w = inner_w - left_w - cgap;
        if (right_w < kc_scale(app, 320)) right_w = kc_scale(app, 320);

        int gap = kc_scale(app, 14);
        int h1 = (box_h - gap) * 38 / 100;
        if (h1 < kc_scale(app, 156)) h1 = kc_scale(app, 156);
        int h2 = box_h - h1 - gap;
        int top1 = content_y;
        int top2 = top1 + h1 + gap;

        app->page_card_count[4] = 3;
        app->page_cards[4][0].rc = (RECT){m, content_y, m + left_w, content_y + box_h};
        wcsncpy(app->page_cards[4][0].title, L"360\u00B0 Polar Bias & Tilt Radar", 95);
        wcsncpy(app->page_cards[4][0].subtitle, L"Raw Input", 63);
        app->page_cards[4][1].rc = (RECT){right_x, top1, right_x + right_w, top1 + h1};
        wcsncpy(app->page_cards[4][1].title, L"1. Calibrate & Verify", 95);
        app->page_cards[4][1].subtitle[0] = L'\0';
        app->page_cards[4][2].rc = (RECT){right_x, top2, right_x + right_w, top2 + h2};
        wcsncpy(app->page_cards[4][2].title, L"2. Curve & Apply", 95);
        wcsncpy(app->page_cards[4][2].subtitle, L"Linear \x00B7 No-Accel", 63);

        int lx = m + kc_scale(app, 16);
        int lw = left_w - kc_scale(app, 32);
        int stats_h = kc_scale(app, 78);
        int chart_y = content_y + kc_scale(app, 50);
        int chart_h = box_h - kc_scale(app, 70) - stats_h;
        if (chart_h < kc_scale(app, 180)) chart_h = kc_scale(app, 180);
        MoveWindow(kc_t5(app, IDC_AIM_POLAR_CHART), lx, chart_y, lw, chart_h, TRUE);
        MoveWindow(kc_t5(app, IDC_AIM_STATS_LBL), lx, chart_y + chart_h + kc_scale(app, 10), lw, stats_h, TRUE);

        int rx = right_x + kc_scale(app, 18);
        int rw = right_w - kc_scale(app, 36);
        int bgap = kc_scale(app, 8);
        int bavail = rw - bgap * 2;
        int cw1 = (bavail * 35) / 100;
        int cw2 = (bavail * 38) / 100;
        int cw3 = bavail - cw1 - cw2;

        int row1 = top1 + kc_scale(app, 50);
        MoveWindow(kc_t5(app, IDC_AIM_START_CALIB), rx, row1, cw1, kc_scale(app, 30), TRUE);
        MoveWindow(kc_t5(app, IDC_AIM_START_AB), rx + cw1 + bgap, row1, cw2, kc_scale(app, 30), TRUE);
        MoveWindow(kc_t5(app, IDC_AIM_CLEAR), rx + cw1 + cw2 + bgap * 2, row1, cw3, kc_scale(app, 30), TRUE);
        MoveWindow(kc_t5(app, IDC_AIM_AB_LBL), rx, row1 + kc_scale(app, 40), rw,
                   (top1 + h1) - (row1 + kc_scale(app, 40)) - kc_scale(app, 14), TRUE);

        int r2 = top2 + kc_scale(app, 50);
        MoveWindow(kc_t5(app, 973), rx, r2 + kc_scale(app, 4), kc_scale(app, 68), kc_scale(app, 20), TRUE);
        int val_w = kc_scale(app, 46);
        int sl_w = rw - kc_scale(app, 78) - val_w;
        if (sl_w < kc_scale(app, 100)) sl_w = kc_scale(app, 100);
        MoveWindow(kc_t5(app, IDC_AIM_STRENGTH_SL), rx + kc_scale(app, 72), r2, sl_w, kc_scale(app, 28), TRUE);
        MoveWindow(kc_t5(app, IDC_AIM_STRENGTH_VAL), rx + rw - val_w, r2 + kc_scale(app, 4), val_w, kc_scale(app, 20), TRUE);
        r2 += kc_scale(app, 36);
        MoveWindow(kc_t5(app, IDC_AIM_ROT_ONLY), rx, r2, rw, kc_scale(app, 24), TRUE);
        r2 += kc_scale(app, 28);
        MoveWindow(kc_t5(app, IDC_AIM_M7_ONLY), rx, r2, rw, kc_scale(app, 24), TRUE);
        r2 += kc_scale(app, 34);
        int aby = top2 + h2 - kc_scale(app, 44);
        int banner_h = aby - r2 - kc_scale(app, 10);
        if (banner_h > kc_scale(app, 56)) banner_h = kc_scale(app, 56);
        if (banner_h < kc_scale(app, 42)) banner_h = kc_scale(app, 42);
        MoveWindow(kc_t5(app, IDC_AIM_RA_STATUS), rx, r2, rw, banner_h, TRUE);
        int ap_w = (rw - bgap) * 62 / 100;
        int rs_w = rw - bgap - ap_w;
        MoveWindow(kc_t5(app, IDC_AIM_RA_APPLY), rx, aby, ap_w, kc_scale(app, 32), TRUE);
        MoveWindow(kc_t5(app, IDC_AIM_RA_RESET), rx + ap_w + bgap, aby, rs_w, kc_scale(app, 32), TRUE);
    } else {
        /* Driver & Export sub-tab: single calm focused card */
        int fw = inner_w;
        if (fw > kc_scale(app, 740)) fw = kc_scale(app, 740);
        int card_h = kc_scale(app, 310);
        app->page_card_count[4] = 1;
        app->page_cards[4][0].rc = (RECT){m, content_y, m + fw, content_y + card_h};
        wcsncpy(app->page_cards[4][0].title, L"RawAccel Driver & Export", 95);
        wcsncpy(app->page_cards[4][0].subtitle, L"Live Kernel Check", 63);

        int bx = m + kc_scale(app, 20);
        int bw = fw - kc_scale(app, 40);
        int by = content_y + kc_scale(app, 52);
        int bgap = kc_scale(app, 8);
        int banner_h = kc_scale(app, 54);
        MoveWindow(kc_t5(app, IDC_AIM_RA_STATUS), bx, by, bw, banner_h, TRUE);
        by += banner_h + kc_scale(app, 14);
        int c3w = (bw - 2 * bgap) / 3;
        MoveWindow(kc_t5(app, IDC_AIM_RA_VERIFY), bx, by, c3w, kc_scale(app, 32), TRUE);
        MoveWindow(kc_t5(app, IDC_AIM_RA_APPLY), bx + c3w + bgap, by, c3w, kc_scale(app, 32), TRUE);
        MoveWindow(kc_t5(app, IDC_AIM_RA_RESET), bx + 2 * (c3w + bgap), by, bw - 2 * (c3w + bgap), kc_scale(app, 32), TRUE);
        by += kc_scale(app, 42);
        MoveWindow(kc_t5(app, IDC_AIM_RA_BROWSE), bx, by, c3w, kc_scale(app, 30), TRUE);
        MoveWindow(kc_t5(app, IDC_AIM_RA_GET), bx + c3w + bgap, by, c3w, kc_scale(app, 30), TRUE);
        MoveWindow(kc_t5(app, IDC_AIM_RA_EXPORT), bx + 2 * (c3w + bgap), by, bw - 2 * (c3w + bgap), kc_scale(app, 30), TRUE);
        by += kc_scale(app, 44);
        MoveWindow(kc_t5(app, IDC_AIM_PARAMS_ED), bx, by, bw, (content_y + card_h - kc_scale(app, 18)) - by, TRUE);
    }
    kc_t5_apply_subtab_vis(app);
}

static const wchar_t *kc_t5_accel_label_w(kc_ra_accel_mode_t mode) {
    switch (mode) {
        case KC_RA_ACCEL_CLASSIC:     return L"Classic";
        case KC_RA_ACCEL_JUMP:        return L"Jump";
        case KC_RA_ACCEL_NATURAL:     return L"Natural";
        case KC_RA_ACCEL_SYNCHRONOUS: return L"Sync";
        case KC_RA_ACCEL_POWER:       return L"Power";
        case KC_RA_ACCEL_LOOKUP:      return L"LUT";
        case KC_RA_ACCEL_NOACCEL:     return L"NoAccel";
        default:                      return L"Custom";
    }
}

static void kc_t5_format_ra_banner(const kc_gui_app_t *app,
                                   wchar_t title[96],
                                   wchar_t meta[96],
                                   wchar_t detail[224],
                                   COLORREF *out_tone) {
    const kc_ra_live_info_t *lv = &app->ra_status.live;
    const kc_gui_theme_t *th = &app->theme;
    kc_ra_profile_fields_t target;
    kc_t5_active_cfg(app, &target);

    if (!lv->driver_installed) {
        wcsncpy(meta, L"Driver missing", 95);
    } else if (lv->has_version) {
        _snwprintf(meta, 96, L"v%d.%d.%d  \x00B7  writer.exe %ls",
                   (int)lv->ver_major, (int)lv->ver_minor, (int)lv->ver_patch,
                   app->ra_status.writer_found ? L"OK" : L"missing");
    } else {
        _snwprintf(meta, 96, L"Driver found  \x00B7  writer.exe %ls",
                   app->ra_status.writer_found ? L"OK" : L"missing");
    }
    meta[95] = L'\0';

    if (!lv->driver_installed) {
        wcsncpy(title, L"DRIVER NOT INSTALLED", 95);
        wcsncpy(detail, L"Install official signed RawAccel to apply globally (Aim Lab & Blind A/B work offline).", 223);
        *out_tone = th->text_muted;
    } else if (lv->state == KC_RA_DRV_UNSUPPORTED_VER) {
        wcsncpy(title, L"INSTALLED \x00B7 LIVE CHECK UNSUPPORTED", 95);
        if (lv->has_version) {
            _snwprintf(detail, 224,
                       L"Detected RawAccel v%d.%d.%d; live kernel readback requires v1.7.x.%ls",
                       (int)lv->ver_major, (int)lv->ver_minor, (int)lv->ver_patch,
                       app->ra_status.writer_found ? L"" : L" Locate writer.exe to apply.");
        } else {
            _snwprintf(detail, 224,
                       L"Driver handle opened, but version query failed (live readback requires v1.7.x).%ls",
                       app->ra_status.writer_found ? L"" : L" Locate writer.exe.");
        }
        *out_tone = th->warning;
    } else if (lv->state == KC_RA_DRV_EMPTY) {
        wcsncpy(title, L"NOT APPLIED \x00B7 DRIVER EMPTY (1:1 RAW)", 95);
        wcsncpy(detail, L"Kernel driver has no active profile loaded (resets on reboot). Click Apply to load.", 223);
        *out_tone = th->text_muted;
    } else if (lv->state == KC_RA_DRV_BYPASSED_M7) {
        wcsncpy(title, L"BYPASSED FOR M7 \x00B7 1:1 RAW", 95);
        wcsncpy(detail, L"RawAccel has a profile loaded, but Keychron M7 is disabled in device settings.", 223);
        *out_tone = th->warning;
    } else if (lv->state == KC_RA_DRV_IDENTITY_1TO1) {
        wcsncpy(title, L"1:1 RAW \x00B7 IDENTITY PROFILE", 95);
        wcsncpy(detail, L"Driver active with 1:1 identity settings (NoAccel, Rot +0.00\u00B0, DPI 1000, Ratios 1.000).", 223);
        *out_tone = th->text_muted;
    } else {
        bool matches = app->aim.analysis.valid &&
                       kc_ra_live_matches_aim(lv, &target, app->aim.m7_only);
        if (matches) {
            wcsncpy(title, L"APPLIED \x00B7 MATCHES AIM LAB", 95);
            *out_tone = th->success;
        } else if (app->aim.analysis.valid) {
            wcsncpy(title, L"ACTIVE \x00B7 DIFFERS FROM AIM LAB", 95);
            *out_tone = th->warning;
        } else {
            wcsncpy(title, L"ACTIVE \x00B7 CUSTOM RAWACCEL PROFILE", 95);
            *out_tone = th->info;
        }
        const wchar_t *scope_w = lv->m7_only_scope ? L"M7 only"
                               : (lv->default_disabled ? L"Custom devices" : L"Global");
        const wchar_t *mode_base = kc_t5_accel_label_w(lv->accel_x_mode);
        wchar_t mode_w[32];
        if (!lv->whole_accel) {
            _snwprintf(mode_w, 32, L"%ls By-Comp", mode_base);
        } else {
            wcsncpy(mode_w, mode_base, 31);
        }
        mode_w[31] = L'\0';
        if (lv->input_dpi > 0) {
            _snwprintf(detail, 224,
                       L"Live: %ls \x00B7 %ls \x00B7 Rot %+.2f\u00B0 \x00B7 Sens %.3fx \x00B7 Y/X %.3f \x00B7 L/R %.3f \x00B7 U/D %.3f",
                       scope_w, mode_w, lv->cfg.rotation_deg, lv->effective_sens_mult,
                       lv->cfg.yx_ratio, lv->cfg.lr_ratio, lv->cfg.ud_ratio);
        } else {
            _snwprintf(detail, 224,
                       L"Live: %ls \x00B7 %ls \x00B7 Rot %+.2f\u00B0 \x00B7 DPI %.0f \x00B7 Y/X %.3f \x00B7 L/R %.3f \x00B7 U/D %.3f",
                       scope_w, mode_w, lv->cfg.rotation_deg, lv->cfg.output_dpi,
                       lv->cfg.yx_ratio, lv->cfg.lr_ratio, lv->cfg.ud_ratio);
        }
    }
    title[95] = L'\0';
    detail[223] = L'\0';
}

static void kc_t5_draw_ra_banner(const kc_gui_app_t *app, const DRAWITEMSTRUCT *dis) {
    const kc_gui_theme_t *th = &app->theme;
    const RECT *rc = &dis->rcItem;
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    if (w <= 8 || h <= 8) return;

    HDC mem = CreateCompatibleDC(dis->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
    if (!mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return;
    }
    HGDIOBJ obmp = SelectObject(mem, bmp);

    RECT full = {0, 0, w, h};
    FillRect(mem, &full, th->br_card);

    wchar_t title[96], meta[96], detail[224];
    COLORREF tone = th->text_muted;
    kc_t5_format_ra_banner(app, title, meta, detail, &tone);

    bool muted = (tone == th->text_muted);
    COLORREF fill_c = muted ? th->bg_readonly : kc_theme_blend(tone, th->bg_readonly, th->dark ? 10 : 7);
    COLORREF bord_c = muted ? th->border_ctrl : kc_theme_blend(tone, th->border_ctrl, 45);
    COLORREF dot_c = muted ? th->text_muted : tone;
    COLORREF title_c = muted ? th->text_primary : tone;

    int pad_x = kc_scale(app, 12);
    int dot_d = kc_scale(app, 8);
    int line1_y = kc_scale(app, 6);
    int line1_h = kc_scale(app, 20);
    int dot_y = line1_y + (line1_h - dot_d) / 2;

    kc_aa2x_t aa;
    if (kc_theme_aa2x_begin(&aa, dis->hDC, w, h, th->bg_card)) {
        int s = 2;
        int rad = kc_scale(app, 6) * s;
        HBRUSH br = CreateSolidBrush(fill_c);
        HPEN pen = CreatePen(PS_SOLID, s, bord_c);
        HGDIOBJ ob = SelectObject(aa.dc, br);
        HGDIOBJ op = SelectObject(aa.dc, pen);
        RoundRect(aa.dc, 1, 1, w * s - 1, h * s - 1, rad, rad);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(br);
        DeleteObject(pen);

        HBRUSH dbr = CreateSolidBrush(dot_c);
        HPEN dpen = CreatePen(PS_SOLID, 1, dot_c);
        ob = SelectObject(aa.dc, dbr);
        op = SelectObject(aa.dc, dpen);
        Ellipse(aa.dc, pad_x * s, dot_y * s, (pad_x + dot_d) * s, (dot_y + dot_d) * s);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(dbr);
        DeleteObject(dpen);

        kc_theme_aa2x_end(&aa, mem, 0, 0);
    } else {
        HBRUSH br = CreateSolidBrush(fill_c);
        HPEN pen = CreatePen(PS_SOLID, 1, bord_c);
        HGDIOBJ ob = SelectObject(mem, br);
        HGDIOBJ op = SelectObject(mem, pen);
        RoundRect(mem, 0, 0, w, h, kc_scale(app, 6), kc_scale(app, 6));
        SelectObject(mem, ob);
        SelectObject(mem, op);
        DeleteObject(br);
        DeleteObject(pen);
    }

    SetBkMode(mem, TRANSPARENT);
    HFONT of = (HFONT)SelectObject(mem, app->font_small);
    SIZE msz = {0, 0};
    GetTextExtentPoint32W(mem, meta, (int)wcslen(meta), &msz);
    int meta_left = w - pad_x - msz.cx - kc_scale(app, 4);
    if (meta_left < w / 2) meta_left = w / 2;
    RECT meta_rc = {meta_left, line1_y, w - pad_x, line1_y + line1_h};
    SetTextColor(mem, th->text_secondary);
    DrawTextW(mem, meta, -1, &meta_rc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    SelectObject(mem, app->font_bold);
    SetTextColor(mem, title_c);
    RECT title_rc = {pad_x + dot_d + kc_scale(app, 8), line1_y, meta_rc.left - kc_scale(app, 8), line1_y + line1_h};
    if (title_rc.right < title_rc.left) title_rc.right = title_rc.left;
    DrawTextW(mem, title, -1, &title_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    SelectObject(mem, app->font_small);
    SetTextColor(mem, th->text_secondary);
    RECT det_rc = {pad_x, kc_scale(app, 26), w - pad_x, h - kc_scale(app, 5)};
    DrawTextW(mem, detail, -1, &det_rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    SelectObject(mem, of);
    BitBlt(dis->hDC, rc->left, rc->top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, obmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void kc_gui_aim_sync(kc_gui_app_t *app) {
    bool prev = app->suppressing_sync;
    app->suppressing_sync = true;

    const kc_aim_analysis_t *a = &app->aim.analysis;
    SendMessageW(kc_t5(app, IDC_AIM_STRENGTH_SL), TBM_SETPOS, TRUE, (LPARAM)app->aim.strength_pct);
    wchar_t pct_w[16];
    _snwprintf(pct_w, 16, L"%u%%", (unsigned)app->aim.strength_pct);
    SetWindowTextW(kc_t5(app, IDC_AIM_STRENGTH_VAL), pct_w);

    SendMessageW(kc_t5(app, IDC_AIM_ROT_ONLY), BM_SETCHECK,
                 app->aim.rotation_only ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(kc_t5(app, IDC_AIM_M7_ONLY), BM_SETCHECK,
                 app->aim.m7_only ? BST_CHECKED : BST_UNCHECKED, 0);

    EnableWindow(kc_t5(app, IDC_AIM_START_AB), a->valid);
    EnableWindow(kc_t5(app, IDC_AIM_CLEAR), a->valid || app->aim.ab.valid);

    wchar_t stats_w[320];
    if (a->valid) {
        _snwprintf(stats_w, 320,
                   L"Swipes: %u (Natural tilt: %+.2f\u00B0)   |   Flicks: %u\n"
                   L"Mean Time: %.0f ms   |   Micro-Correction: %.0f ms\n"
                   L"Mean Primary Error: %.1f%%   |   1st-Shot Accuracy: %.1f%%",
                   (unsigned)a->swipe_count, a->swipe_tilt_deg, (unsigned)a->flick_count,
                   a->mean_time_ms, a->mean_corr_ms,
                   a->mean_abs_err_pct, a->first_shot_acc_pct);
    } else {
        _snwprintf(stats_w, 320,
                   L"No calibration recorded yet.\n"
                   L"Click 'Start Calibration' on the right to measure wrist tilt and\n"
                   L"360\u00B0 overshoot/undershoot bias using Raw Input (WM_INPUT).");
    }
    stats_w[319] = L'\0';
    SetWindowTextW(kc_t5(app, IDC_AIM_STATS_LBL), stats_w);

    /* Blind A/B Summary Box */
    wchar_t ab_w[384];
    const kc_aim_ab_summary_t *ab = &app->aim.ab;
    if (ab->valid) {
        const wchar_t *vrd = (ab->verdict > 0) ? L"VERDICT: CALIBRATED FASTER / CLEANER"
                           : ((ab->verdict < 0) ? L"VERDICT: BASELINE PERFORMED BETTER"
                                                : L"VERDICT: TIE / INCONCLUSIVE");
        _snwprintf(ab_w, 384,
                   L"Baseline  (%2u): %.0f ms | Corr %.0f ms | Err %4.1f%% | Acc %.0f%%\r\n"
                   L"Calibrated(%2u): %.0f ms | Corr %.0f ms | Err %4.1f%% | Acc %.0f%%\r\n"
                   L"Delta: %+.1f ms (%+.1f%%), Err %+.1f%%  ->  %ls",
                   (unsigned)ab->baseline_count, ab->base_time_ms, ab->base_corr_ms, ab->base_err_pct, ab->base_acc_pct,
                   (unsigned)ab->calib_count, ab->cal_time_ms, ab->cal_corr_ms, ab->cal_err_pct, ab->cal_acc_pct,
                   ab->time_delta_ms, ab->time_delta_pct, ab->err_delta_pct, vrd);
    } else if (a->valid) {
        _snwprintf(ab_w, 384,
                   L"Calibration ready! Adjust Strength below, then run Blind A/B Test (24)\r\n"
                   L"to compare Baseline (1:1) vs Calibrated before applying to RawAccel.");
    } else {
        _snwprintf(ab_w, 384,
                   L"Complete Calibration first to unlock the 24-trial Blind A/B test.\r\n"
                   L"Each target angle tests Baseline vs Calibrated in random order.");
    }
    ab_w[383] = L'\0';
    SetWindowTextW(kc_t5(app, IDC_AIM_AB_LBL), ab_w);

    /* Fitted RawAccel parameters box */
    kc_ra_profile_fields_t cfg;
    kc_t5_active_cfg(app, &cfg);
    wchar_t par_w[256];
    _snwprintf(par_w, 256,
               L"Rotation: %+.2f deg   |   Output DPI: %.1f (NoAccel 1:1)\r\n"
               L"Y/X ratio: %.4f   |   L/R ratio: %.4f   |   U/D ratio: %.4f",
               cfg.rotation_deg, cfg.output_dpi,
               cfg.yx_ratio, cfg.lr_ratio, cfg.ud_ratio);
    par_w[255] = L'\0';
    SetWindowTextW(kc_t5(app, IDC_AIM_PARAMS_ED), par_w);

    /* RawAccel Driver Live Verification Banner */
    wchar_t ra_title[96], ra_meta[96], ra_detail[224], ra_acc[320];
    COLORREF ra_tone = app->theme.text_muted;
    kc_t5_format_ra_banner(app, ra_title, ra_meta, ra_detail, &ra_tone);
    _snwprintf(ra_acc, 320, L"%ls (%ls) — %ls", ra_title, ra_meta, ra_detail);
    ra_acc[319] = L'\0';
    SetWindowTextW(kc_t5(app, IDC_AIM_RA_STATUS), ra_acc);
    InvalidateRect(kc_t5(app, IDC_AIM_RA_STATUS), NULL, FALSE);

    bool is_busy = false;
    EnterCriticalSection(&app->q_lock);
    is_busy = app->busy;
    LeaveCriticalSection(&app->q_lock);
    bool ra_ready = app->ra_status.driver_installed && app->ra_status.writer_found && !is_busy;
    EnableWindow(kc_t5(app, IDC_AIM_RA_APPLY), a->valid && ra_ready);
    EnableWindow(kc_t5(app, IDC_AIM_RA_RESET), ra_ready);

    InvalidateRect(kc_t5(app, IDC_AIM_POLAR_CHART), NULL, FALSE);
    kc_t5_apply_subtab_vis(app);
    app->suppressing_sync = prev;
}

bool kc_gui_aim_handle_drawitem(kc_gui_app_t *app, const DRAWITEMSTRUCT *dis) {
    if (!app || !dis || dis->CtlType != ODT_BUTTON) {
        return false;
    }
    if (dis->CtlID == IDC_AIM_RA_STATUS) {
        kc_t5_draw_ra_banner(app, dis);
        return true;
    }
    if (dis->CtlID != IDC_AIM_POLAR_CHART) {
        return false;
    }

    const kc_gui_theme_t *th = &app->theme;
    const RECT *rc = &dis->rcItem;
    int w = rc->right - rc->left;
    int h = rc->bottom - rc->top;
    if (w <= 8 || h <= 8) return true;

    HDC mem = CreateCompatibleDC(dis->hDC);
    HBITMAP bmp = CreateCompatibleBitmap(dis->hDC, w, h);
    if (!mem || !bmp) {
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        return true;
    }
    HGDIOBJ obmp = SelectObject(mem, bmp);

    COLORREF radar_bg = th->dark ? RGB(24, 26, 32) : RGB(30, 33, 41);
    int cx = w / 2;
    int cy = (h - kc_scale(app, 14)) / 2;
    int max_r = ((w < h - kc_scale(app, 14) ? w : h - kc_scale(app, 14)) / 2) - kc_scale(app, 28);
    if (max_r < 40) max_r = 40;
    double ref_r = (double)max_r * 0.72; /* ratio 1.00 ring */

    const kc_aim_analysis_t *a = &app->aim.analysis;
    RECT lrc = {0, 0, w, h};
    FillRect(mem, &lrc, th->br_card);

    kc_aa2x_t aa;
    if (kc_theme_aa2x_begin(&aa, dis->hDC, w, h, th->bg_card)) {
        int s = 2;
        int rad = kc_scale(app, 8) * s;
        HBRUSH br_bg = CreateSolidBrush(radar_bg);
        HPEN br_frm = CreatePen(PS_SOLID, 2, th->border_card);
        HGDIOBJ ob = SelectObject(aa.dc, br_bg);
        HGDIOBJ op = SelectObject(aa.dc, br_frm);
        RoundRect(aa.dc, 1, 1, w * s - 1, h * s - 1, rad, rad);
        SelectObject(aa.dc, ob);
        SelectObject(aa.dc, op);
        DeleteObject(br_bg);
        DeleteObject(br_frm);

        int cxs = cx * s;
        int cys = cy * s;
        /* Concentric ratio rings: 0.75, 1.00 (bright), 1.25 */
        for (int k = 0; k < 3; ++k) {
            static const double k_ring_vals[3] = {0.75, 1.00, 1.25};
            int rr = (int)(ref_r * k_ring_vals[k] * (double)s);
            HPEN rp = CreatePen((k == 1) ? PS_SOLID : PS_DOT, (k == 1) ? 2 : 1,
                                (k == 1) ? RGB(96, 96, 108) : RGB(48, 48, 56));
            op = SelectObject(aa.dc, rp);
            ob = SelectObject(aa.dc, GetStockObject(NULL_BRUSH));
            Ellipse(aa.dc, cxs - rr, cys - rr, cxs + rr, cys + rr);
            SelectObject(aa.dc, op);
            SelectObject(aa.dc, ob);
            DeleteObject(rp);
        }

        HPEN dp = CreatePen(PS_DOT, 1, RGB(38, 38, 44));
        op = SelectObject(aa.dc, dp);
        int diag = (int)((double)max_r * 0.7071 * (double)s);
        MoveToEx(aa.dc, cxs - diag, cys - diag, NULL); LineTo(aa.dc, cxs + diag, cys + diag);
        MoveToEx(aa.dc, cxs - diag, cys + diag, NULL); LineTo(aa.dc, cxs + diag, cys - diag);
        SelectObject(aa.dc, op);
        DeleteObject(dp);

        HPEN ap = CreatePen(PS_SOLID, 2, RGB(54, 54, 62));
        op = SelectObject(aa.dc, ap);
        MoveToEx(aa.dc, cxs - max_r * s, cys, NULL); LineTo(aa.dc, cxs + max_r * s, cys);
        MoveToEx(aa.dc, cxs, cys - max_r * s, NULL); LineTo(aa.dc, cxs, cys + max_r * s);
        SelectObject(aa.dc, op);
        DeleteObject(ap);

        if (a->valid && a->flick_count > 0U) {
            POINT poly[KC_AIM_SECTORS];
            for (size_t i = 0U; i < KC_AIM_SECTORS; ++i) {
                double ang = (double)i * 22.5 * KC_AIM_PI / 180.0;
                double ratio = (a->sector_count[i] > 0U) ? a->sector_ratio[i] : 1.0;
                if (ratio < 0.55) ratio = 0.55;
                if (ratio > 1.38) ratio = 1.38;
                double rr = ref_r * ratio * (double)s;
                poly[i].x = cxs + (LONG)(rr * cos(ang));
                poly[i].y = cys + (LONG)(rr * sin(ang));
            }

            COLORREF poly_fill = kc_theme_blend(RGB(56, 189, 248), radar_bg, 20);
            HBRUSH pfbr = CreateSolidBrush(poly_fill);
            HPEN ppen = CreatePen(PS_SOLID | PS_JOIN_ROUND, 4, RGB(56, 189, 248));
            ob = SelectObject(aa.dc, pfbr);
            op = SelectObject(aa.dc, ppen);
            Polygon(aa.dc, poly, (int)KC_AIM_SECTORS);
            SelectObject(aa.dc, op);
            SelectObject(aa.dc, ob);
            DeleteObject(pfbr);
            DeleteObject(ppen);

            if (a->swipe_count > 0U) {
                double trad = a->swipe_tilt_deg * KC_AIM_PI / 180.0;
                int tx = (int)(ref_r * (double)s * cos(trad));
                int ty = (int)(ref_r * (double)s * sin(trad));
                HPEN tpen = CreatePen(PS_DASH, 2, RGB(250, 204, 21));
                op = SelectObject(aa.dc, tpen);
                MoveToEx(aa.dc, cxs - tx, cys - ty, NULL);
                LineTo(aa.dc, cxs + tx, cys + ty);
                SelectObject(aa.dc, op);
                DeleteObject(tpen);
            }

            for (size_t i = 0U; i < KC_AIM_SECTORS; ++i) {
                double r = (a->sector_count[i] > 0U) ? a->sector_ratio[i] : 1.0;
                COLORREF dcol = (a->sector_count[i] == 0U) ? RGB(100, 116, 139)
                              : (r > 1.04) ? RGB(255, 107, 58)
                              : (r < 0.96) ? RGB(34, 211, 238)
                                           : RGB(52, 211, 153);
                HBRUSH dbr = CreateSolidBrush(dcol);
                HPEN dpen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
                ob = SelectObject(aa.dc, dbr);
                op = SelectObject(aa.dc, dpen);
                Ellipse(aa.dc, poly[i].x - 8, poly[i].y - 8, poly[i].x + 8, poly[i].y + 8);
                SelectObject(aa.dc, ob);
                SelectObject(aa.dc, op);
                DeleteObject(dbr);
                DeleteObject(dpen);
            }
        } else if (a->valid && a->swipe_count > 0U) {
            double trad = a->swipe_tilt_deg * KC_AIM_PI / 180.0;
            int tx = (int)(ref_r * (double)s * cos(trad));
            int ty = (int)(ref_r * (double)s * sin(trad));
            HPEN tpen = CreatePen(PS_DASH, 2, RGB(250, 204, 21));
            op = SelectObject(aa.dc, tpen);
            MoveToEx(aa.dc, cxs - tx, cys - ty, NULL);
            LineTo(aa.dc, cxs + tx, cys + ty);
            SelectObject(aa.dc, op);
            DeleteObject(tpen);
        }
        kc_theme_aa2x_end(&aa, mem, 0, 0);
    }

    SetBkMode(mem, TRANSPARENT);
    HFONT of = (HFONT)SelectObject(mem, app->font_bold);
    SetTextColor(mem, RGB(162, 162, 172));
    int lpad = kc_scale(app, 10);
    int lspan = kc_scale(app, 24);
    RECT tr_r = {cx + max_r - kc_scale(app, 2), cy - lpad, cx + max_r + kc_scale(app, 22), cy + lpad};
    RECT tr_l = {cx - max_r - kc_scale(app, 22), cy - lpad, cx - max_r + kc_scale(app, 2), cy + lpad};
    RECT tr_u = {cx - lspan, cy - max_r - kc_scale(app, 20), cx + lspan, cy - max_r};
    RECT tr_d = {cx - lspan, cy + max_r, cx + lspan, cy + max_r + kc_scale(app, 20)};
    DrawTextW(mem, L"R", -1, &tr_r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DrawTextW(mem, L"L", -1, &tr_l, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DrawTextW(mem, L"U", -1, &tr_u, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DrawTextW(mem, L"D", -1, &tr_d, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    if (a->valid && a->flick_count > 0U) {
        SelectObject(mem, app->font_small);
        SetTextColor(mem, RGB(186, 186, 196));
        RECT leg_rc = {kc_scale(app, 6), h - kc_scale(app, 24), w - kc_scale(app, 6), h - kc_scale(app, 4)};
        DrawTextW(mem, L"1.0x ring  \x00B7  Orange: Over  \x00B7  Cyan: Under  \x00B7  Yellow: Tilt", -1,
                  &leg_rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    } else if (a->valid && a->swipe_count > 0U) {
        SelectObject(mem, app->font_ui);
        SetTextColor(mem, RGB(206, 206, 214));
        wchar_t sw_msg[128];
        _snwprintf(sw_msg, 128,
                   L"Tilt measured from %u swipes (%+.2f\u00B0)\nComplete 360\u00B0 flicks to plot radial bias",
                   (unsigned)a->swipe_count, a->swipe_tilt_deg);
        sw_msg[127] = L'\0';
        RECT msg_rc = {cx - max_r + 12, cy - max_r, cx + max_r - 12, cy + max_r};
        RECT calc_rc = msg_rc;
        DrawTextW(mem, sw_msg, -1, &calc_rc, DT_CENTER | DT_NOPREFIX | DT_CALCRECT);
        int text_h = calc_rc.bottom - calc_rc.top;
        msg_rc.top = cy - text_h / 2;
        msg_rc.bottom = msg_rc.top + text_h;
        DrawTextW(mem, sw_msg, -1, &msg_rc, DT_CENTER | DT_NOPREFIX);
    } else {
        SelectObject(mem, app->font_ui);
        SetTextColor(mem, RGB(152, 152, 162));
        const wchar_t *empty_msg = L"Run Calibration to plot\n360\u00B0 overshoot / undershoot\n& natural wrist tilt";
        RECT msg_rc = {cx - max_r + 12, cy - max_r, cx + max_r - 12, cy + max_r};
        RECT calc_rc = msg_rc;
        DrawTextW(mem, empty_msg, -1, &calc_rc, DT_CENTER | DT_NOPREFIX | DT_CALCRECT);
        int text_h = calc_rc.bottom - calc_rc.top;
        msg_rc.top = cy - text_h / 2;
        msg_rc.bottom = msg_rc.top + text_h;
        DrawTextW(mem, empty_msg, -1, &msg_rc, DT_CENTER | DT_NOPREFIX);
    }

    SelectObject(mem, of);
    BitBlt(dis->hDC, rc->left, rc->top, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, obmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    return true;
}

bool kc_gui_aim_handle_scroll(kc_gui_app_t *app, HWND bar, WORD sb_code) {
    if (!app || app->suppressing_sync) return false;
    if (GetDlgCtrlID(bar) == IDC_AIM_STRENGTH_SL) {
        int pos = (int)SendMessageW(bar, TBM_GETPOS, 0, 0);
        if (pos < 0) pos = 0;
        if (pos > 100) pos = 100;
        app->aim.strength_pct = (uint8_t)pos;
        if (sb_code == TB_THUMBTRACK) {
            wchar_t pct_w[16];
            _snwprintf(pct_w, 16, L"%u%%", (unsigned)app->aim.strength_pct);
            SetWindowTextW(kc_t5(app, IDC_AIM_STRENGTH_VAL), pct_w);
            kc_ra_profile_fields_t cfg;
            kc_t5_active_cfg(app, &cfg);
            wchar_t par_w[256];
            _snwprintf(par_w, 256,
                       L"Rotation: %+.2f deg   |   Output DPI: %.1f (NoAccel 1:1)\r\n"
                       L"Y/X ratio: %.4f   |   L/R ratio: %.4f   |   U/D ratio: %.4f",
                       cfg.rotation_deg, cfg.output_dpi,
                       cfg.yx_ratio, cfg.lr_ratio, cfg.ud_ratio);
            par_w[255] = L'\0';
            SetWindowTextW(kc_t5(app, IDC_AIM_PARAMS_ED), par_w);
            InvalidateRect(kc_t5(app, IDC_AIM_RA_STATUS), NULL, FALSE);
        } else {
            kc_gui_aim_sync(app);
            if (sb_code == TB_ENDTRACK) {
                kc_aim_save_persist(&app->aim);
            }
        }
        return true;
    }
    return false;
}

static bool kc_t5_export_dialog(HWND owner, const kc_ra_profile_fields_t *cfg, bool m7_only) {
    wchar_t file[MAX_PATH] = L"settings.json";
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"RawAccel Settings (*.json)\0*.json\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"json";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) return false;

    if (!kc_ra_save_settings_file(file, cfg, m7_only)) {
        MessageBoxW(owner, L"Could not write RawAccel settings.json file.",
                    L"Export Failed", MB_OK | MB_ICONERROR);
        return false;
    }
    return true;
}

static bool kc_t5_browse_writer(HWND owner, wchar_t io_path[MAX_PATH]) {
    wchar_t file[MAX_PATH] = L"writer.exe";
    if (io_path && io_path[0] != L'\0') {
        wcsncpy(file, io_path, MAX_PATH - 1U);
    }
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"RawAccel Writer (writer.exe)\0writer.exe\0Executables (*.exe)\0*.exe\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return false;
    wcsncpy(io_path, file, MAX_PATH - 1U);
    io_path[MAX_PATH - 1U] = L'\0';
    return true;
}

bool kc_gui_aim_handle_command(kc_gui_app_t *app, WORD id, WORD code, HWND ctrl) {
    (void)ctrl;
    if (!app || app->suppressing_sync) return false;

    if ((id == IDC_SEG_T5_CALIB || id == IDC_SEG_T5_DRV) && code == BN_CLICKED) {
        int next = (id == IDC_SEG_T5_DRV) ? 1 : 0;
        if (app->subtab_aim != next) {
            app->subtab_aim = next;
            RECT prc;
            GetClientRect(app->tab_pages[4], &prc);
            kc_gui_aim_layout(app, &prc);
            kc_gui_aim_sync(app);
            InvalidateRect(app->tab_pages[4], NULL, TRUE);
            kc_gui_recover_hidden_focus(app);
        }
        return true;
    }

    if (id == IDC_AIM_START_CALIB && code == BN_CLICKED) {
        if (kc_aim_arena_run(app, KC_ARENA_MODE_CALIB)) {
            kc_gui_aim_sync(app);
            kc_gui_set_status(app, L"Calibration analysis complete. Try the Blind A/B Test or apply to RawAccel.");
        } else {
            kc_gui_set_status(app, L"Calibration cancelled before enough swipes/flicks were collected.");
        }
        return true;
    }

    if (id == IDC_AIM_START_AB && code == BN_CLICKED) {
        if (!app->aim.analysis.valid) {
            MessageBoxW(app->hwnd, L"Run Calibration first before starting the Blind A/B test.",
                        L"Calibration Needed", MB_OK | MB_ICONINFORMATION);
            return true;
        }
        if (kc_aim_arena_run(app, KC_ARENA_MODE_AB)) {
            kc_gui_aim_sync(app);
            const kc_aim_ab_summary_t *ab = &app->aim.ab;
            const wchar_t *vrd = (ab->verdict > 0) ? L"Calibrated outperformed Baseline!"
                               : ((ab->verdict < 0) ? L"Baseline performed better (try lower Strength or Rotation-Only)."
                                                    : L"Too close to call (differences within noise).");
            wchar_t msg[384];
            _snwprintf(msg, 384,
                       L"Blind A/B Results (%u Baseline vs %u Calibrated):\n\n"
                       L"Baseline   - Time: %.0f ms | Corr: %.0f ms | Error: %.1f%% | 1st-Shot: %.0f%%\n"
                       L"Calibrated - Time: %.0f ms | Corr: %.0f ms | Error: %.1f%% | 1st-Shot: %.0f%%\n\n"
                       L"Delta: %+.1f ms (%+.1f%%), Primary Error: %+.1f%%\n%ls",
                       (unsigned)ab->baseline_count, (unsigned)ab->calib_count,
                       ab->base_time_ms, ab->base_corr_ms, ab->base_err_pct, ab->base_acc_pct,
                       ab->cal_time_ms, ab->cal_corr_ms, ab->cal_err_pct, ab->cal_acc_pct,
                       ab->time_delta_ms, ab->time_delta_pct, ab->err_delta_pct, vrd);
            msg[383] = L'\0';
            kc_gui_set_status(app, L"Blind A/B test finished.");
            MessageBoxW(app->hwnd, msg, L"Blind A/B Result Revealed", MB_OK | MB_ICONINFORMATION);
        } else {
            kc_gui_set_status(app, L"Blind A/B test cancelled.");
        }
        return true;
    }

    if (id == IDC_AIM_CLEAR && code == BN_CLICKED) {
        char saved_wp[sizeof(app->aim.writer_path)];
        snprintf(saved_wp, sizeof(saved_wp), "%s", app->aim.writer_path);
        uint8_t sp = app->aim.strength_pct;
        bool ro = app->aim.rotation_only;
        bool mo = app->aim.m7_only;
        kc_aim_persist_init(&app->aim);
        app->aim.strength_pct = sp;
        app->aim.rotation_only = ro;
        app->aim.m7_only = mo;
        snprintf(app->aim.writer_path, sizeof(app->aim.writer_path), "%s", saved_wp);
        kc_aim_save_persist(&app->aim);
        kc_gui_aim_sync(app);
        kc_gui_set_status(app, L"Cleared aim calibration history.");
        return true;
    }

    if (id == IDC_AIM_ROT_ONLY && code == BN_CLICKED) {
        app->aim.rotation_only = SendMessageW(kc_t5(app, IDC_AIM_ROT_ONLY), BM_GETCHECK, 0, 0) == BST_CHECKED;
        kc_aim_save_persist(&app->aim);
        kc_gui_aim_sync(app);
        return true;
    }

    if (id == IDC_AIM_M7_ONLY && code == BN_CLICKED) {
        app->aim.m7_only = SendMessageW(kc_t5(app, IDC_AIM_M7_ONLY), BM_GETCHECK, 0, 0) == BST_CHECKED;
        kc_aim_save_persist(&app->aim);
        kc_gui_aim_sync(app);
        return true;
    }

    if (id == IDC_AIM_RA_EXPORT && code == BN_CLICKED) {
        kc_ra_profile_fields_t cfg;
        kc_t5_active_cfg(app, &cfg);
        if (kc_t5_export_dialog(app->hwnd, &cfg, app->aim.m7_only)) {
            kc_gui_set_status(app, L"Exported RawAccel settings.json.");
        }
        return true;
    }

    if (id == IDC_AIM_RA_APPLY && code == BN_CLICKED) {
        if (!app->aim.analysis.valid || !app->ra_status.driver_installed || !app->ra_status.writer_found) {
            return true;
        }
        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_RA_APPLY;
        kc_t5_active_cfg(app, &job.ra_cfg);
        job.ra_m7_only = app->aim.m7_only;
        wcsncpy(job.ra_writer, app->ra_status.writer_path, MAX_PATH - 1U);
        job.ra_writer[MAX_PATH - 1U] = L'\0';
        if (kc_gui_enqueue_job(app, &job, L"Applying calibrated curve via RawAccel writer.exe...")) {
            kc_gui_aim_sync(app);
        }
        return true;
    }

    if (id == IDC_AIM_RA_RESET && code == BN_CLICKED) {
        if (!app->ra_status.driver_installed || !app->ra_status.writer_found) {
            return true;
        }
        kc_gui_job_t job;
        memset(&job, 0, sizeof(job));
        job.kind = KC_JOB_RA_RESET;
        job.ra_cfg = (kc_ra_profile_fields_t){1000.0, 1.0, 1.0, 1.0, 0.0};
        job.ra_m7_only = false;
        wcsncpy(job.ra_writer, app->ra_status.writer_path, MAX_PATH - 1U);
        job.ra_writer[MAX_PATH - 1U] = L'\0';
        if (kc_gui_enqueue_job(app, &job, L"Resetting RawAccel driver back to 1:1 raw linear...")) {
            kc_gui_aim_sync(app);
        }
        return true;
    }

    if (id == IDC_AIM_RA_BROWSE && code == BN_CLICKED) {
        wchar_t wp[MAX_PATH] = L"";
        wcsncpy(wp, app->ra_status.writer_path, MAX_PATH - 1U);
        if (kc_t5_browse_writer(app->hwnd, wp)) {
            kc_gui_wide_to_utf8(wp, app->aim.writer_path, sizeof(app->aim.writer_path));
            kc_ra_probe_status(app->aim.writer_path, &app->ra_status);
            kc_aim_save_persist(&app->aim);
            kc_gui_aim_sync(app);
            kc_gui_set_status(app, L"Updated RawAccel writer.exe location.");
        }
        return true;
    }

    if (id == IDC_AIM_RA_GET && code == BN_CLICKED) {
        ShellExecuteW(app->hwnd, L"open",
                      L"https://github.com/RawAccelOfficial/rawaccel/releases/latest",
                      NULL, NULL, SW_SHOWNORMAL);
        kc_gui_set_status(app, L"Opened official RawAccel releases page.");
        return true;
    }

    if (id == IDC_AIM_RA_VERIFY && code == BN_CLICKED) {
        kc_ra_probe_status(app->aim.writer_path, &app->ra_status);
        kc_gui_aim_sync(app);
        wchar_t vt[96], vm[96], vd[224], vmsg[256];
        COLORREF vtone = app->theme.text_muted;
        kc_t5_format_ra_banner(app, vt, vm, vd, &vtone);
        _snwprintf(vmsg, 256, L"RawAccel live check: %ls \x2014 %ls", vt, vd);
        vmsg[255] = L'\0';
        kc_gui_set_status(app, vmsg);
        return true;
    }

    return false;
}

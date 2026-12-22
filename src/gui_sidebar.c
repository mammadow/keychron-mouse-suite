#include "gui_sidebar.h"
#include "gui_studio.h"
#include <stdio.h>

enum { DEVICE = 4450, FOLD = KC_SIDEBAR_FOLD, PROFILES };
static const wchar_t *const titles[KC_GUI_TAB_COUNT] = {L"DPI & Polling", L"Sensor & Power", L"Buttons",
                                                        L"Macros",        L"Aim Lab",        L"Auto-Switch",
                                                        L"Cross-Screen",  L"Tools",          L"Overview"};
static HWND button(kc_gui_app_t *a, int id, const wchar_t *title) {
    HWND b = CreateWindowExW(0, L"BUTTON", title, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0,
                             0, a->hwnd, (HMENU)(INT_PTR)id, a->hinst, NULL);
    kc_theme_attach_hover(b);
    TOOLINFOW tool = {0};
    tool.cbSize = sizeof(tool);
    tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    tool.hwnd = a->hwnd;
    tool.uId = (UINT_PTR)b;
    tool.lpszText = LPSTR_TEXTCALLBACKW;
    SendMessageW(a->sidebar_tips, TTM_ADDTOOLW, 0, (LPARAM)&tool);
    return b;
}

void kc_sidebar_create(kc_gui_app_t *a) {
    a->sidebar_tips = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL,
                                      WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
                                      CW_USEDEFAULT, CW_USEDEFAULT, a->hwnd, NULL, a->hinst, NULL);
    SendMessageW(a->sidebar_tips, TTM_SETDELAYTIME, TTDT_INITIAL, 350);
    SendMessageW(a->sidebar_tips, TTM_SETMAXTIPWIDTH, 0, kc_scale(a, 340));
    kc_pop_style_tooltip(a->sidebar_tips, a->dpi);
    button(a, KC_WORKSPACE, L"Switch workspace");
    button(a, FOLD, L"Collapse sidebar");
    button(a, DEVICE, L"Battery history");
    button(a, PROFILES, L"Switch profile");
    a->btn_rename = button(a, IDC_HDR_RENAME, L"Rename profile");
    for (int i = 0; i < (int)KC_M7_MAX_PROFILES; i++) {
        wchar_t label[24];
        swprintf(label, 24, L"Profile %d", i + 1);
        a->prof_btns[i] = button(a, IDC_HDR_PROF_BASE + i, label);
    }
    for (int k = 0; k < KC_GUI_TAB_COUNT; k++) {
        int i = k ? k - 1 : KC_HOME;
        /* Win32 treats a single ampersand as a mnemonic in accessible names. */
        const wchar_t *name = i == 0 ? L"DPI and Polling" : i == 1 ? L"Sensor and Power" : titles[i];
        a->nav_tabs[i] = button(a, IDC_NAV_TAB_0 + i, name);
    }
    a->btn_refresh = button(a, IDC_HDR_REFRESH, L"Refresh device");
    a->btn_theme = button(a, IDC_HDR_THEME, L"Toggle theme");
    a->btn_import = button(a, IDC_HDR_IMPORT, L"Import profile");
    a->btn_export = button(a, IDC_HDR_EXPORT, L"Export profile");
}

static void profile_name(const kc_gui_app_t *a, unsigned index, wchar_t *name) {
    if (index >= KC_M7_MAX_PROFILES) index = 0;
    kc_gui_utf8_to_wide(a->library.profile_names[index], name, KC_M7_PROFILE_NAME_CAP);
    if (!name[0]) swprintf(name, KC_M7_PROFILE_NAME_CAP, L"Profile %u", index + 1);
}
static void device_name(const kc_gui_app_t *a, wchar_t *name) {
    const char *model = kc_model_name_for_pid(a->dev.paired_pid ? a->dev.paired_pid : KC_M7_PID);
    kc_gui_utf8_to_wide(model ? model : "Keychron mouse", name, 64);
}
static const wchar_t *connection(const kc_gui_app_t *a) {
    const wchar_t *link = kc_hid_link_label_w(a->dev.link);
    return !a->dev.online ? L"Offline" : link && *link ? link : L"USB";
}
void kc_sidebar_sync(kc_gui_app_t *a) {
    HWND profile = GetDlgItem(a->hwnd, PROFILES), device = GetDlgItem(a->hwnd, DEVICE);
    if (!profile || !device) return;
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    wchar_t name[KC_M7_PROFILE_NAME_CAP], text[192], model[64], fw[32], receiver[32];
    device_name(a, model);
    kc_gui_utf8_to_wide(a->dev.mouse_fw, fw, 32);
    kc_gui_utf8_to_wide(a->dev.dongle_fw, receiver, 32);
    if (a->dev.online)
        swprintf(text, 192, L"%ls · %ls · %u%%%ls\nFirmware %ls%ls%ls\nOpen battery history", model,
                 connection(a), (unsigned)b->battery_pct, b->charging ? L" charging" : L"",
                 *fw ? fw : L"unknown", *receiver ? L" · Receiver " : L"", receiver);
    else
        swprintf(text, 192, L"Offline · Open battery history");
    SetWindowTextW(device, text);
    InvalidateRect(device, NULL, FALSE);
    for (unsigned i = 0; i < KC_M7_MAX_PROFILES; i++) {
        profile_name(a, i, name);
        swprintf(text, 192, L"P%u · %ls", i + 1, name);
        SetWindowTextW(a->prof_btns[i], text);
        EnableWindow(a->prof_btns[i], a->dev.online && i < b->profile_count);
        InvalidateRect(a->prof_btns[i], NULL, FALSE);
    }
    profile_name(a, b->profile_current, name);
    swprintf(text, 192, L"%ls · Switch or rename profile", name);
    SetWindowTextW(profile, text);
    EnableWindow(profile, a->dev.online);
    InvalidateRect(profile, NULL, FALSE);
    InvalidateRect(a->hwnd, NULL, FALSE);
}
bool kc_sidebar_tip(kc_gui_app_t *a, NMHDR *nm) {
    if (nm->hwndFrom != a->sidebar_tips || nm->code != TTN_GETDISPINFOW) return false;
    NMTTDISPINFOW *tip = (NMTTDISPINFOW *)nm;
    HWND control = (HWND)nm->idFrom;
    int id = GetDlgCtrlID(control);
    wchar_t *text = a->sidebar_tip_text;
    if (id >= IDC_NAV_TAB_0 && id < IDC_NAV_TAB_0 + KC_GUI_TAB_COUNT)
        swprintf(text, 256, L"%ls   Ctrl+%d", titles[id - IDC_NAV_TAB_0], id - IDC_NAV_TAB_0 + 1);
    else if (id == KC_WORKSPACE) {
        wchar_t name[64];
        GetWindowTextW(control, name, 64);
        swprintf(text, 256, L"Switch workspace · %ls", name);
    } else if (id == FOLD)
        swprintf(text, 256, L"%ls sidebar   Ctrl+B", a->sidebar_compact ? L"Expand" : L"Collapse");
    else if (id == IDC_HDR_THEME)
        wcscpy(text, a->theme.dark ? L"Switch to light mode" : L"Switch to dark mode");
    else
        GetWindowTextW(control, text, 256);
    tip->lpszText = text;
    return true;
}

int kc_sidebar_width(const kc_gui_app_t *a) { return kc_scale(a, a->sidebar_compact ? 78 : 232); }

static void place(HWND b, int x, int y, int w, int h, bool show) {
    SetWindowPos(b, NULL, x, y, w, h,
                 SWP_NOZORDER | SWP_NOACTIVATE | (show ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
}

typedef struct {
    int width, bottom, margin, nav, step, label, group[3], footer, util_h, device_y, device_h, profile_y;
    bool condensed;
} rail;
static rail measure(const kc_gui_app_t *a, int height) {
    bool small = a->sidebar_compact;
    rail r = {0};
    r.width = kc_sidebar_width(a);
    r.bottom = height - kc_scale(a, 28);
    r.condensed = r.bottom < kc_scale(a, 600);
    r.margin = kc_scale(a, small ? 7 : 12);
    r.util_h = kc_scale(a, r.condensed ? 26 : 31);
    r.footer = r.bottom - 2 * r.util_h - kc_scale(a, 16);
    r.device_y = kc_scale(a, small ? 86 : 58);
    r.device_h = kc_scale(a, small ? 48 : r.condensed ? 60 : 78);
    r.profile_y = r.device_y + r.device_h + kc_scale(a, 6);
    r.nav = r.profile_y + kc_scale(a, small ? 42 : r.condensed ? 61 : 74);
    r.label = kc_scale(a, small ? 7 : r.condensed ? 18 : 24);
    r.step = (r.footer - r.nav - 3 * r.label - kc_scale(a, 8)) / KC_GUI_TAB_COUNT;
    if (r.step > kc_scale(a, 44)) r.step = kc_scale(a, 44);
    if (r.step < kc_scale(a, 24)) {
        r.label = 0;
        r.step = (r.footer - r.nav - kc_scale(a, 4)) / KC_GUI_TAB_COUNT;
    }
    if (r.step < 1) r.step = 1;
    r.group[0] = r.nav + r.step;
    r.group[1] = r.group[0] + r.label + 4 * r.step;
    r.group[2] = r.group[1] + r.label + 3 * r.step;
    return r;
}

void kc_sidebar_layout(kc_gui_app_t *a, int height) {
    if (!a->nav_tabs[0]) return;
    rail r = measure(a, height);
    bool small = a->sidebar_compact;
    int x = r.margin, width = r.width - 2 * x, gap = kc_scale(a, 5), fold = kc_scale(a, 34);
    place(GetDlgItem(a->hwnd, FOLD), small ? x : x + width - fold, kc_scale(a, 10), small ? width : fold,
          fold, true);
    place(GetDlgItem(a->hwnd, KC_WORKSPACE), x, kc_scale(a, small ? 48 : 8),
          small ? width : width - fold - gap, kc_scale(a, small ? 32 : 40), true);
    place(GetDlgItem(a->hwnd, DEVICE), x, r.device_y, width, r.device_h, true);
    place(GetDlgItem(a->hwnd, PROFILES), x, r.profile_y, width, kc_scale(a, 34), small);
    place(a->btn_rename, x + width - kc_scale(a, 70), r.profile_y, kc_scale(a, 70), kc_scale(a, 24), !small);
    for (int i = 0; i < 5; i++) {
        int left = i * (width + gap) / 5, right = (i + 1) * (width + gap) / 5 - gap;
        place(a->prof_btns[i], x + left, r.profile_y + kc_scale(a, 28), right - left,
              kc_scale(a, r.condensed ? 25 : 30), !small);
    }
    int y = r.nav;
    for (int k = 0; k < 9; k++) {
        int i = k ? k - 1 : KC_HOME;
        if (i == 0 || i == 4 || i == 7) y += r.label;
        place(a->nav_tabs[i], x, y, width, r.step - kc_scale(a, 2), true);
        y += r.step;
    }
    HWND tools[] = {a->btn_refresh, a->btn_theme, a->btn_import, a->btn_export};
    int col = (width - gap) / 2;
    for (int i = 0; i < 4; i++)
        place(tools[i], x + (i % 2) * (col + gap), r.footer + (i / 2) * (r.util_h + gap),
              i % 2 ? width - col - gap : col, r.util_h, true);
}

static void text_line(HDC dc, HFONT font, COLORREF color, RECT r, const wchar_t *text, UINT align) {
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX | align);
    SelectObject(dc, old);
}

void kc_sidebar_paint(const kc_gui_app_t *a, HDC dc, int height) {
    rail r = measure(a, height);
    const kc_gui_theme_t *t = &a->theme;
    RECT bg = {0, 0, r.width, r.bottom};
    HBRUSH br = CreateSolidBrush(t->bg_header);
    FillRect(dc, &bg, br);
    DeleteObject(br);
    int saved = SaveDC(dc);
    SetBkMode(dc, TRANSPARENT);
    HBRUSH rule = (HBRUSH)GetStockObject(DC_BRUSH);
    SetDCBrushColor(dc, t->border_card);
    RECT line = {r.width - 1, 0, r.width, r.bottom};
    FillRect(dc, &line, rule);
    if (!a->sidebar_compact) {
        wchar_t name[KC_M7_PROFILE_NAME_CAP];
        profile_name(a, a->dev.snap.base.profile_current, name);
        RECT label = {r.margin + kc_scale(a, 4), r.profile_y, r.width - r.margin - kc_scale(a, 74),
                      r.profile_y + kc_scale(a, 24)};
        text_line(dc, a->font_bold, t->text_primary, label, a->dev.online ? name : L"Profiles", DT_LEFT);
    }
    const wchar_t *groups[] = {L"DEVICE", L"WORKFLOWS", L"UTILITIES"};
    for (int g = 0; g < 3 && r.label; g++) {
        RECT title = {r.margin + kc_scale(a, 9), r.group[g], r.width - r.margin - kc_scale(a, 9),
                      r.group[g] + r.label};
        if (!a->sidebar_compact) {
            text_line(dc, a->font_small, t->text_secondary, title, groups[g], DT_LEFT);
            SIZE size = {0};
            HGDIOBJ previous = SelectObject(dc, a->font_small);
            GetTextExtentPoint32W(dc, groups[g], (int)wcslen(groups[g]), &size);
            SelectObject(dc, previous);
            title.left += size.cx + kc_scale(a, 10);
        }
        title.top += r.label / 2;
        title.bottom = title.top + 1;
        FillRect(dc, &title, rule);
    }
    RestoreDC(dc, saved);
}
void kc_sidebar_toggle(kc_gui_app_t *a) {
    a->sidebar_compact = !a->sidebar_compact;
    SetFocus(GetDlgItem(a->hwnd, FOLD));
    SendMessageW(a->sidebar_tips, TTM_POP, 0, 0);
    kc_studio_sidebar_mode(a, true);
}

bool kc_sidebar_command(kc_gui_app_t *a, int id) {
    if (id == DEVICE) {
        kc_gui_open_batt_history(a);
        return true;
    }
    if (id != PROFILES) return false;
    if (!a->dev.online) return true;
    HMENU menu = CreatePopupMenu();
    if (!menu) return true;
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    kc_menu_section(menu, L"PROFILES");
    for (unsigned i = 0; i < KC_M7_MAX_PROFILES && i < b->profile_count; i++) {
        wchar_t name[KC_M7_PROFILE_NAME_CAP], label[2 * KC_M7_PROFILE_NAME_CAP + 16];
        profile_name(a, i, name);
        int k = 0;
        for (int j = 0; name[j]; j++) {
            if (name[j] == L'&') label[k++] = L'&';
            label[k++] = name[j];
        }
        swprintf(label + k, 16, L"\tP%u", i + 1);
        kc_menu_item(menu, IDC_HDR_PROF_BASE + i, label, KC_GLYPH_NONE,
                     KC_MENU_RADIO | (i == b->profile_current ? KC_MENU_CHECKED : 0U));
    }
    kc_menu_line(menu);
    kc_menu_item(menu, IDC_HDR_RENAME, L"&Rename current profile...", KC_GLYPH_EDIT, 0);
    RECT r;
    GetWindowRect(GetDlgItem(a->hwnd, PROFILES), &r);
    int choice = (int)kc_menu_run(a->hwnd, menu, TPM_LEFTALIGN | TPM_TOPALIGN, r.right + kc_scale(a, 4), r.top, &r);
    if (choice && a->dev.online && IsWindowEnabled(GetDlgItem(a->hwnd, choice)))
        SendMessageW(a->hwnd, WM_COMMAND, (WPARAM)choice, 0);
    return true;
}

static void rounded(HDC dc, int w, int h, int radius, COLORREF outer, COLORREF fill, COLORREF edge) {
    kc_aa2x_t aa;
    bool smooth = kc_theme_aa2x_begin(&aa, dc, w, h, outer);
    int s = smooth ? 2 : 1;
    HDC out = smooth ? aa.dc : dc;
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, s, edge);
    HGDIOBJ old_br = SelectObject(out, br), old_pen = SelectObject(out, pen);
    RoundRect(out, s / 2, s / 2, w * s - s / 2, h * s - s / 2, radius * s, radius * s);
    SelectObject(out, old_pen);
    SelectObject(out, old_br);
    DeleteObject(pen);
    DeleteObject(br);
    if (smooth) kc_theme_aa2x_end(&aa, dc, 0, 0);
}

static void device_card(const kc_gui_app_t *a, HDC dc, int w, int h, COLORREF fill) {
    const kc_gui_theme_t *t = &a->theme;
    bool small = a->sidebar_compact, online = a->dev.online;
    const kc_m7_base_config_t *b = &a->dev.snap.base;
    int pad = kc_scale(a, small ? 8 : 12), left = pad;
    if (!small && a->device_img_px && a->device_img_w > 0 && a->device_img_h > 0) {
        int iw = kc_scale(a, 42), ih = h - kc_scale(a, 14);
        kc_aa2x_t aa;
        if (kc_theme_aa2x_begin(&aa, dc, iw, ih, fill)) {
            int dw = 2 * iw, dh = MulDiv(dw, a->device_img_h, a->device_img_w);
            if (dh > 2 * ih) {
                dh = 2 * ih;
                dw = MulDiv(dh, a->device_img_w, a->device_img_h);
            }
            GdiFlush();
            kc_theme_blit_rgba(aa.px, iw * 2, ih * 2, a->device_img_px, a->device_img_w, a->device_img_h,
                               iw - dw / 2, ih - dh / 2, dw, dh);
            kc_theme_aa2x_end(&aa, dc, kc_scale(a, 8), (h - ih) / 2);
            left = kc_scale(a, 57);
        }
    }
    wchar_t label[64], level[20];
    int bottom = h - kc_scale(a, small ? 12 : 14);
    unsigned pct = b->battery_pct;
    bool known = online && pct <= 100;
    if (known)
        swprintf(level, 20, L"%ls%u%%", b->charging ? L"+" : L"", pct);
    else
        wcscpy(level, small ? L"Off" : L"—");
    COLORREF tone = !known ? t->text_muted : (pct <= 20 && !b->charging ? t->warning : t->success);
    if (small) {
        text_line(dc, a->font_bold, t->text_primary, (RECT){1, 1, w - 1, bottom}, level, DT_CENTER);
    } else {
        device_name(a, label);
        int mid = (bottom + kc_scale(a, 4)) / 2;
        text_line(dc, a->font_bold, t->text_primary, (RECT){left, kc_scale(a, 4), w - pad, mid}, label,
                  DT_LEFT);
        RECT detail = {left, mid, w - pad - kc_scale(a, 45), bottom};
        text_line(dc, a->font_small, t->text_secondary, detail,
                  online && b->charging ? L"Charging" : connection(a), DT_LEFT);
        text_line(dc, a->font_bold, t->text_primary, (RECT){left, mid, w - pad, bottom}, level, DT_RIGHT);
    }
    RECT bar = {left, bottom, w - pad, bottom + kc_scale(a, 4)};
    HBRUSH brush = (HBRUSH)GetStockObject(DC_BRUSH);
    SetDCBrushColor(dc, t->border_ctrl);
    FillRect(dc, &bar, brush);
    if (known) {
        bar.right = left + MulDiv(bar.right - left, (int)pct, 100);
        SetDCBrushColor(dc, tone);
        FillRect(dc, &bar, brush);
    }
}

static void symbol(const kc_gui_app_t *a, HDC dc, int id, int x, int y, int size, COLORREF fill,
                   COLORREF ink) {
    if (id == IDC_HDR_THEME) {
        RECT r = {x, y, x + size, y + size};
        kc_draw_theme_icon(a, dc, &r, a->theme.dark, fill, ink);
        return;
    }
    kc_aa2x_t aa;
    if (!kc_theme_aa2x_begin(&aa, dc, size, size, fill)) return;
    HDC out = aa.dc;
    int u = size * 2, c = size, lo = u / 6, hi = u - lo;
    HPEN pen = CreatePen(PS_SOLID | PS_JOIN_ROUND | PS_ENDCAP_ROUND, kc_scale(a, 3), ink);
    HGDIOBJ oldp = SelectObject(out, pen), oldb = SelectObject(out, GetStockObject(NULL_BRUSH));
    if (id == FOLD) {
        RoundRect(out, lo - 1, lo, hi + 1, hi, 5, 5);
        MoveToEx(out, u * 2 / 5, lo, NULL);
        LineTo(out, u * 2 / 5, hi);
        int dir = a->sidebar_compact ? 1 : -1, center = 2 * u / 3;
        POINT arrow[] = {{center - dir * u / 14, c - u / 8},
                         {center + dir * u / 14, c},
                         {center - dir * u / 14, c + u / 8}};
        Polyline(out, arrow, 3);
    } else if (id == KC_WORKSPACE) {
        POINT diamond[] = {{lo, u / 3}, {c, u / 8}, {hi, u / 3}, {c, u / 2}};
        Polygon(out, diamond, 4);
        for (int k = 1; k <= 2; k++) {
            POINT pts[] = {{lo, u / 3 + k * u / 6}, {c, c + k * u / 6}, {hi, u / 3 + k * u / 6}};
            Polyline(out, pts, 3);
        }
    } else if (id == IDC_HDR_REFRESH) {
        Arc(out, lo, lo, hi, hi, hi, lo, hi, c + u / 10);
        POINT pts[] = {{hi, lo - u / 16}, {hi, u / 3}, {hi - u / 4, u / 3}};
        Polyline(out, pts, 3);
    } else if (id == IDC_HDR_RENAME) {
        POINT pencil[] = {{lo, hi},
                          {lo + u / 18, hi - u / 5},
                          {hi - u / 6, lo},
                          {hi, lo + u / 6},
                          {lo + u / 5, hi - u / 18}};
        Polygon(out, pencil, 5);
    } else {
        int tip = id == IDC_HDR_IMPORT ? hi - u / 5 : lo;
        int tail = id == IDC_HDR_IMPORT ? lo : hi - u / 5;
        MoveToEx(out, c, tail, NULL);
        LineTo(out, c, tip);
        int dy = id == IDC_HDR_IMPORT ? -u / 5 : u / 5;
        POINT arrow[] = {{c - u / 5, tip + dy}, {c, tip}, {c + u / 5, tip + dy}};
        Polyline(out, arrow, 3);
        POINT tray[] = {{lo, hi - u / 6}, {lo, hi}, {hi, hi}, {hi, hi - u / 6}};
        Polyline(out, tray, 4);
    }
    SelectObject(out, oldb);
    SelectObject(out, oldp);
    DeleteObject(pen);
    kc_theme_aa2x_end(&aa, dc, x, y);
}
bool kc_sidebar_draw(const kc_gui_app_t *a, const DRAWITEMSTRUCT *d) {
    if (d->CtlType != ODT_BUTTON || GetParent(d->hwndItem) != a->hwnd) return false;
    int id = (int)d->CtlID;
    bool nav = id >= IDC_NAV_TAB_0 && id < IDC_NAV_TAB_0 + KC_GUI_TAB_COUNT;
    bool profile = id >= IDC_HDR_PROF_BASE && id < IDC_HDR_RENAME;
    if (!nav && !profile && id != KC_WORKSPACE && id != FOLD && id != DEVICE && id != PROFILES &&
        (id < IDC_HDR_RENAME || id > IDC_HDR_THEME))
        return false;
    const kc_gui_theme_t *t = &a->theme;
    bool small = a->sidebar_compact;
    bool disabled = (d->itemState & ODS_DISABLED) != 0;
    bool hover = !disabled && kc_theme_is_hovered(d->hwndItem);
    bool focus = (d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT);
    bool active =
        nav ? a->active_tab == id - IDC_NAV_TAB_0
            : profile && a->dev.online && id - IDC_HDR_PROF_BASE == a->dev.snap.base.profile_current;
    int w = d->rcItem.right, h = d->rcItem.bottom;
    if (w <= 2 || h <= 2) return true;
    HDC dc = CreateCompatibleDC(d->hDC);
    HBITMAP bm = CreateCompatibleBitmap(d->hDC, w, h);
    if (!dc || !bm) {
        if (dc) DeleteDC(dc);
        if (bm) DeleteObject(bm);
        return true;
    }
    HGDIOBJ old = SelectObject(dc, bm);
    RECT r = {0, 0, w, h};
    SetBkMode(dc, TRANSPARENT);
    COLORREF accent = (t->dark || t->high_contrast) ? t->accent : kc_theme_blend(t->accent, 0, 78);
    COLORREF fill = nav || id == FOLD || id == IDC_HDR_RENAME ? t->bg_header : t->bg_card;
    if (hover) fill = t->bg_card_alt;
    if (active) fill = profile ? t->accent : t->accent_soft;
    if (d->itemState & ODS_SELECTED) fill = t->bg_btn_press;
    COLORREF edge = focus ? t->border_focus : active ? t->accent : hover ? t->border_ctrl : fill;
    bool outline = t->high_contrast && !nav; /* all surfaces are one color, so buttons need an edge */
    if (outline && !focus && !active) edge = disabled ? t->text_disabled : t->border_card;
    COLORREF ink = disabled ? t->text_disabled : active || hover ? t->text_primary : t->text_secondary;
    SetDCBrushColor(dc, t->bg_header);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
    if (fill != t->bg_header || focus || active || hover || outline)
        rounded(dc, w, h, kc_scale(a, id == DEVICE ? 26 : profile ? 16 : 20), t->bg_header, fill, edge);
    if (nav) {
        if (active) {
            int mid = h / 2;
            RECT marker = {kc_scale(a, 3), mid - kc_scale(a, 7), kc_scale(a, 6), mid + kc_scale(a, 7)};
            SetDCBrushColor(dc, t->accent);
            FillRect(dc, &marker, (HBRUSH)GetStockObject(DC_BRUSH));
        }
        int index = id - IDC_NAV_TAB_0, sz = kc_scale(a, 20);
        int x = small ? (w - sz) / 2 : kc_scale(a, 12);
        kc_draw_nav_icon(a, dc, x, (h - sz) / 2, sz, index, fill, active ? accent : ink);
        if (!small) {
            RECT label = {x + sz + kc_scale(a, 10), 0, w - kc_scale(a, 49), h};
            text_line(dc, active ? a->font_bold : a->font_ui, ink, label, titles[index], DT_LEFT);
            wchar_t shortcut[12];
            swprintf(shortcut, 12, L"Ctrl+%d", index + 1);
            RECT hint = {w - kc_scale(a, 55), 0, w - kc_scale(a, 10), h};
            text_line(dc, a->font_small, active ? accent : t->text_muted, hint, shortcut, DT_RIGHT);
        }
    } else if (profile || id == PROFILES) {
        wchar_t slot[12];
        if (id == PROFILES && !a->dev.online)
            wcscpy(slot, L"—");
        else
            swprintf(slot, 12, L"P%d%ls",
                     profile ? id - IDC_HDR_PROF_BASE + 1 : a->dev.snap.base.profile_current + 1,
                     profile ? L"" : L"  ▾");
        text_line(dc, a->font_bold, active && !(d->itemState & ODS_SELECTED) ? t->text_on_accent : ink, r,
                  slot, DT_CENTER);
    } else if (id == DEVICE)
        device_card(a, dc, w, h, fill);
    else if (id == KC_WORKSPACE) {
        int sz = kc_scale(a, 20);
        symbol(a, dc, id, small ? (w - sz) / 2 : kc_scale(a, 10), (h - sz) / 2, sz, fill, accent);
        if (!small) {
            wchar_t name[64];
            GetWindowTextW(d->hwndItem, name, 64);
            text_line(dc, a->font_bold, t->text_primary, (RECT){kc_scale(a, 38), 0, w - kc_scale(a, 23), h},
                      name, DT_LEFT);
            text_line(dc, a->font_ui, t->text_secondary, (RECT){w - kc_scale(a, 24), 0, w, h}, L"▾",
                      DT_CENTER);
        }
    } else {
        int sz = kc_scale(a, id == FOLD ? 22 : id == IDC_HDR_RENAME ? 14 : 17);
        bool icon_only = small || id == FOLD;
        int x = icon_only ? (w - sz) / 2 : kc_scale(a, id == IDC_HDR_RENAME ? 2 : 10);
        symbol(a, dc, id, x, (h - sz) / 2, sz, fill, ink);
        if (!icon_only) {
            const wchar_t *label = id == IDC_HDR_RENAME    ? L"Rename"
                                   : id == IDC_HDR_REFRESH ? L"Refresh"
                                   : id == IDC_HDR_THEME   ? (t->dark ? L"Light" : L"Dark")
                                   : id == IDC_HDR_IMPORT  ? L"Import"
                                                           : L"Export";
            text_line(dc, a->font_small, ink, (RECT){x + sz + kc_scale(a, 6), 0, w - 1, h}, label, DT_LEFT);
        }
    }
    if (focus) {
        InflateRect(&r, -kc_scale(a, 4), -kc_scale(a, 4));
        DrawFocusRect(dc, &r);
    }
    BitBlt(d->hDC, 0, 0, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bm);
    DeleteDC(dc);
    return true;
}

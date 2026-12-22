#define COBJMACROS
#include "gui_dialogs.h"

#include <objbase.h>
#include <oleacc.h>
#include <stdio.h>
#include <string.h>

/* ============================================================================
 * Shared parts
 * ========================================================================== */

kc_gui_card_t kc_dialog_card(const kc_gui_app_t *app, int x, int y, int w, int h, const wchar_t *title,
                             const wchar_t *subtitle) {
    kc_gui_card_t card;
    memset(&card, 0, sizeof(card));
    SetRect(&card.rc, kc_scale(app, x), kc_scale(app, y), kc_scale(app, x + w), kc_scale(app, y + h));
    if (title) wcsncpy(card.title, title, ARRAYSIZE(card.title) - 1);
    if (subtitle) wcsncpy(card.subtitle, subtitle, ARRAYSIZE(card.subtitle) - 1);
    return card;
}

/* oleacc.h leaves these to a library that MinGW does not have. */
static const GUID name_service = {0xb5f8350b, 0x0548, 0x48b1, {0xa6, 0xee, 0x88, 0xbd, 0x00, 0xb4, 0xa5, 0xe7}};
static const GUID name_interface = {0x6e26e776, 0x04f0, 0x495d, {0x80, 0xe4, 0x33, 0x30, 0x35, 0x2e, 0x31, 0x69}};
static const GUID name_property = {0x608d3df8, 0x8128, 0x4aa7, {0xa4, 0x28, 0xf5, 0x5e, 0x49, 0x26, 0x72, 0x91}};

static IAccPropServices *names(void) {
    static IAccPropServices *service;
    if (!service) {
        void *made = NULL;
        if (SUCCEEDED(CoCreateInstance(&name_service, NULL, CLSCTX_INPROC_SERVER, &name_interface, &made))) service = made;
    }
    return service;
}

static LRESULT CALLBACK named_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    (void)data;
    if (msg == WM_DESTROY && names())
        IAccPropServices_ClearHwndProps(names(), h, (DWORD)OBJID_CLIENT, CHILDID_SELF, &name_property, 1);
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, named_proc, id);
    return DefSubclassProc(h, msg, wp, lp);
}

void kc_name_control(HWND ctrl, const wchar_t *name) {
    if (ctrl && names() && SUCCEEDED(IAccPropServices_SetHwndPropStr(names(), ctrl, (DWORD)OBJID_CLIENT, CHILDID_SELF,
                                                                     name_property, name)))
        SetWindowSubclass(ctrl, named_proc, 0x4E41, 0);
}

HWND kc_dialog_add(kc_gui_app_t *app, HWND dlg, const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y,
                   int w, int h, int id, bool on_card) {
    HWND ctrl = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, kc_scale(app, x), kc_scale(app, y),
                                kc_scale(app, w), kc_scale(app, h), dlg, (HMENU)(INT_PTR)id, app->hinst, NULL);
    if (!ctrl) return NULL;
    if (on_card) kc_theme_place_on_card(ctrl);
    SendMessageW(ctrl, WM_SETFONT, (WPARAM)kc_pop_font(app->dpi, KC_FONT_UI), FALSE);
    if (!_wcsicmp(cls, L"COMBOBOX")) {
        kc_theme_attach_combo(ctrl, app);
    } else if (!_wcsicmp(cls, L"EDIT")) {
        kc_theme_attach_edit(ctrl, app);
    } else if (!_wcsicmp(cls, WC_LISTVIEWW)) {
        kc_theme_style_listview(ctrl, app);
        kc_name_control(ctrl, text);
    } else if (!_wcsicmp(cls, L"BUTTON")) {
        DWORD type = style & BS_TYPEMASK;
        if (type == BS_AUTOCHECKBOX || type == BS_AUTORADIOBUTTON) kc_theme_attach_toggle(ctrl, app);
    }
    return ctrl;
}

HWND kc_dialog_button(kc_gui_app_t *app, HWND dlg, const wchar_t *text, int x, int y, int w, int h, int id,
                      kc_btn_role_t role) {
    HWND ctrl = kc_dialog_add(app, dlg, L"BUTTON", text, WS_TABSTOP | BS_OWNERDRAW, x, y, w, h, id, false);
    kc_theme_attach_button(ctrl, app, role);
    return ctrl;
}

void kc_dialog_text(const kc_gui_app_t *app, HDC dc, int x, int y, int w, int h, const wchar_t *text,
                    kc_pop_font_t font, COLORREF color, UINT align) {
    RECT r = {kc_scale(app, x), kc_scale(app, y), kc_scale(app, x + w), kc_scale(app, y + h)};
    HGDIOBJ old = SelectObject(dc, kc_pop_font(app->dpi, font));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &r, align | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old);
}

void kc_dialog_metric(const kc_gui_app_t *app, HDC dc, int x, int y, int w, int h, const wchar_t *label,
                      const wchar_t *value, const wchar_t *detail, COLORREF color) {
    const kc_gui_theme_t *t = &app->theme;
    RECT r = {kc_scale(app, x), kc_scale(app, y), kc_scale(app, x + w), kc_scale(app, y + h)};
    kc_pop_fill_round(dc, &r, kc_scale(app, 13), t->bg_canvas, t->bg_card, t->high_contrast ? t->border_card : t->bg_card);
    kc_dialog_text(app, dc, x + 16, y + 9, w - 28, 18, label, KC_FONT_SMALL, t->text_muted, DT_LEFT);
    kc_dialog_text(app, dc, x + 16, y + 26, w - 28, 28, value, KC_FONT_METRIC, color, DT_LEFT);
    kc_dialog_text(app, dc, x + 16, y + h - 24, w - 28, 18, detail, KC_FONT_SMALL, t->text_secondary, DT_LEFT);
}

void kc_dialog_paint(kc_gui_app_t *app, HWND dlg, kc_glyph_t glyph, const wchar_t *subtitle,
                     const kc_gui_card_t *cards, int count) {
    kc_dialog_paint_with(app, dlg, glyph, subtitle, cards, count, NULL, NULL);
}
void kc_dialog_paint_with(kc_gui_app_t *app, HWND dlg, kc_glyph_t glyph, const wchar_t *subtitle,
                          const kc_gui_card_t *cards, int count, kc_dialog_painter painter, void *state) {
    PAINTSTRUCT ps;
    HDC target = BeginPaint(dlg, &ps);
    RECT c;
    GetClientRect(dlg, &c);
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, c.right, c.bottom);
    if (dc && bitmap) {
        HGDIOBJ old = SelectObject(dc, bitmap);
        kc_pop_frame_paint(dlg, dc, glyph, subtitle);
        for (int i = 0; i < count; i++) kc_theme_draw_card(dc, app, &cards[i]);
        if (painter) painter(app, dc, state);
        BitBlt(target, 0, 0, c.right, c.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
    }
    if (bitmap) DeleteObject(bitmap);
    if (dc) DeleteDC(dc);
    EndPaint(dlg, &ps);
}

bool kc_dialog_base(kc_gui_app_t *app, HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam, INT_PTR *ret) {
    if (kc_pop_dialog_frame(dlg, msg, wparam, lparam, ret)) return true;
    const kc_gui_theme_t *t = &app->theme;
    switch (msg) {
        case WM_DPICHANGED:
            /* Fonts belong to the main window, so the dialog keeps the size it opened with. */
            *ret = TRUE;
            return true;
        case WM_DRAWITEM:
            *ret = kc_theme_draw_button(app, (const DRAWITEMSTRUCT *)lparam);
            return *ret != 0;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            bool card = kc_theme_is_on_card((HWND)lparam);
            SetBkColor((HDC)wparam, card ? t->bg_card : t->bg_canvas);
            SetTextColor((HDC)wparam, t->text_secondary);
            *ret = (INT_PTR)(card ? t->br_card : t->br_canvas);
            return true;
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            SetBkColor((HDC)wparam, t->bg_input);
            SetTextColor((HDC)wparam, t->text_primary);
            *ret = (INT_PTR)t->br_input;
            return true;
        case WM_NOTIFY: {
            const NMHDR *n = (const NMHDR *)lparam;
            LRESULT out = 0;
            if (n->code == NM_CUSTOMDRAW &&
                kc_theme_handle_listview_customdraw(app, (const NMLVCUSTOMDRAW *)lparam, &out)) {
                SetWindowLongPtrW(dlg, DWLP_MSGRESULT, out);
                *ret = TRUE;
                return true;
            }
            return false;
        }
        default:
            return false;
    }
}

void kc_dialog_place(kc_gui_app_t *app, HWND dlg, int w, int h) {
    kc_pop_frame_attach(dlg, app->dpi);
    kc_pop_center(dlg, app->hwnd, kc_scale(app, w), kc_scale(app, h));
}

void kc_dialog_run(kc_gui_app_t *app, const wchar_t *title, DLGPROC proc, void *state) {
    kc_gui_hide_toast(app);
    app->modal_depth++;
    (void)kc_pop_dialog(app->hwnd, title, proc, (LPARAM)state);
    app->modal_depth--;
}

/* ============================================================================
 * One-line prompt
 * ========================================================================== */

typedef struct {
    kc_gui_app_t *app;
    const wchar_t *subtitle, *accept, *fallback;
    kc_glyph_t glyph;
    wchar_t *text;
    size_t cap;
    bool ok;
} prompt_state;

static void trim(wchar_t *text) {
    wchar_t *start = text;
    while (*start == L' ' || *start == L'\t') start++;
    size_t n = wcslen(start);
    while (n && (start[n - 1] == L' ' || start[n - 1] == L'\t')) n--;
    memmove(text, start, n * sizeof(wchar_t));
    text[n] = 0;
}

static INT_PTR CALLBACK prompt_proc(HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam) {
    prompt_state *s = (prompt_state *)GetWindowLongPtrW(dlg, DWLP_USER);
    INT_PTR ret = 0;
    if (msg == WM_INITDIALOG) {
        s = (prompt_state *)lparam;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)s);
        kc_dialog_place(s->app, dlg, 420, 166);
        HWND edit = kc_dialog_add(s->app, dlg, L"EDIT", s->text, WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, KC_POP_PAD,
                                  KC_POP_HEADER + 6, 380, 28, 100, false);
        SendMessageW(edit, EM_SETLIMITTEXT, (WPARAM)(s->cap - 1), 0);
        SendMessageW(edit, EM_SETSEL, 0, -1);
        if (s->fallback) SendMessageW(edit, EM_SETCUEBANNER, TRUE, (LPARAM)s->fallback);
        kc_dialog_button(s->app, dlg, s->accept, 196, 114, 104, 32, IDOK, KC_BTN_PRIMARY);
        kc_dialog_button(s->app, dlg, L"Cancel", 308, 114, 92, 32, IDCANCEL, KC_BTN_SECONDARY);
        SetFocus(edit);
        return FALSE;
    }
    if (!s) return FALSE;
    if (kc_dialog_base(s->app, dlg, msg, wparam, lparam, &ret)) return ret;
    if (msg == WM_PAINT) {
        kc_dialog_paint(s->app, dlg, s->glyph, s->subtitle, NULL, 0);
        return TRUE;
    }
    if (msg == WM_CLOSE || (msg == WM_COMMAND && LOWORD(wparam) == IDCANCEL)) {
        EndDialog(dlg, 0);
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wparam) == IDOK) {
        GetDlgItemTextW(dlg, 100, s->text, (int)s->cap);
        trim(s->text);
        if (!s->text[0] && !s->fallback) {
            MessageBeep(MB_ICONWARNING);
            SetFocus(GetDlgItem(dlg, 100));
            return TRUE;
        }
        s->ok = true;
        EndDialog(dlg, 1);
        return TRUE;
    }
    return FALSE;
}

bool kc_dialog_prompt(kc_gui_app_t *app, const wchar_t *title, const wchar_t *subtitle, kc_glyph_t glyph,
                      const wchar_t *accept, const wchar_t *fallback, wchar_t *text, size_t cap) {
    if (!app || !app->hwnd || app->modal_depth > 0 || !text || cap < 2) return false;
    prompt_state s = {app, subtitle, accept, fallback, glyph, text, cap, false};
    kc_dialog_run(app, title, prompt_proc, &s);
    return s.ok;
}

/* ============================================================================
 * Table
 * ========================================================================== */

typedef struct {
    kc_gui_app_t *app;
    const kc_table_dialog *spec;
    kc_gui_card_t card;
    HIMAGELIST rows, boxes;
    int chosen;
    bool ready;
} table_state;

/* Check boxes in the app's colors: empty and ticked. */
static HIMAGELIST table_boxes(const kc_gui_app_t *app, int row) {
    const kc_gui_theme_t *t = &app->theme;
    const COLORREF key = RGB(1, 2, 3);
    int w = kc_scale(app, 24), size = kc_scale(app, 16);
    HIMAGELIST list = ImageList_Create(w, row, ILC_COLOR32 | ILC_MASK, 2, 1);
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    for (int i = 0; list && dc && i < 2; i++) {
        HBITMAP bitmap = CreateCompatibleBitmap(screen, w, row);
        if (!bitmap) break;
        HGDIOBJ old = SelectObject(dc, bitmap);
        RECT all = {0, 0, w, row}, box = {(w - size) / 2, (row - size) / 2, 0, 0};
        box.right = box.left + size;
        box.bottom = box.top + size;
        HBRUSH back = CreateSolidBrush(key), fill = CreateSolidBrush(i ? t->accent : t->bg_input);
        HPEN edge = CreatePen(PS_SOLID, 1, i ? t->accent : t->text_muted);
        FillRect(dc, &all, back);
        HGDIOBJ brush = SelectObject(dc, fill), pen = SelectObject(dc, edge);
        RoundRect(dc, box.left, box.top, box.right, box.bottom, size / 3, size / 3);
        if (i) {
            HPEN tick = CreatePen(PS_SOLID, size / 8 > 1 ? size / 8 : 2,
                                  t->high_contrast ? t->bg_input : t->dark ? RGB(10, 14, 21) : RGB(255, 255, 255));
            SelectObject(dc, tick);
            POINT mark[] = {{box.left + size * 4 / 16, box.top + size * 8 / 16},
                            {box.left + size * 7 / 16, box.top + size * 11 / 16},
                            {box.left + size * 12 / 16, box.top + size * 5 / 16}};
            Polyline(dc, mark, 3);
            SelectObject(dc, edge);
            DeleteObject(tick);
        }
        SelectObject(dc, brush);
        SelectObject(dc, pen);
        SelectObject(dc, old);
        DeleteObject(back);
        DeleteObject(fill);
        DeleteObject(edge);
        ImageList_AddMasked(list, bitmap, key);
        DeleteObject(bitmap);
    }
    if (dc) DeleteDC(dc);
    ReleaseDC(NULL, screen);
    return list;
}
static void table_sync(HWND dlg, const table_state *s) {
    const kc_table_dialog *t = s->spec;
    if (!t->ticked) return;
    int rows = 0;
    for (int i = 0; i < t->count; i++) rows += (*t->ticked & t->rows[i].mask) != 0;
    if (t->verb && t->button[0]) {
        wchar_t text[64];
        swprintf(text, 64, rows == 1 ? L"%ls %d section" : L"%ls %d sections", t->verb, rows);
        SetDlgItemTextW(dlg, t->id[0], text);
    }
    for (int i = 0; i < 3 && t->button[i]; i++)
        EnableWindow(GetDlgItem(dlg, t->id[i]), !t->need[i] || (*t->ticked & t->need[i]));
}

static void table_build(HWND dlg, table_state *s) {
    kc_gui_app_t *app = s->app;
    const kc_table_dialog *t = s->spec;
    enum { ROW = 28, LIST_TOP = 40, CARD_PAD = 14 };
    int shown = t->count > 11 ? 11 : t->count < 1 ? 1 : t->count;
    int card_w = t->width - 2 * KC_POP_PAD, list_h = 27 + shown * ROW + 3;
    int card_h = LIST_TOP + list_h + CARD_PAD, y = KC_POP_HEADER + card_h + 12;
    s->card = kc_dialog_card(app, KC_POP_PAD, KC_POP_HEADER, card_w, card_h, t->heading, t->aside);

    HWND list = kc_dialog_add(app, dlg, WC_LISTVIEWW, t->heading,
                              WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
                              KC_POP_PAD + CARD_PAD, KC_POP_HEADER + LIST_TOP, card_w - 2 * CARD_PAD, list_h, 100, true);
    s->rows = ImageList_Create(1, kc_scale(app, ROW), ILC_COLOR32, 1, 1);
    if (s->rows) ListView_SetImageList(list, s->rows, LVSIL_SMALL);
    if (t->ticked) {
        ListView_SetExtendedListViewStyleEx(list, LVS_EX_CHECKBOXES, LVS_EX_CHECKBOXES);
        s->boxes = table_boxes(app, kc_scale(app, ROW));
        if (s->boxes) {
            HIMAGELIST stock = ListView_SetImageList(list, s->boxes, LVSIL_STATE);
            if (stock) ImageList_Destroy(stock);
        }
    }
    RECT area;
    GetClientRect(list, &area);
    int room = area.right - (t->count > shown ? GetSystemMetricsForDpi(SM_CXVSCROLL, app->dpi) : 0), used = 0;
    for (int i = 0; i < t->columns; i++) {
        LVCOLUMNW col = {0};
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        col.pszText = (wchar_t *)(uintptr_t)t->column[i];
        col.iSubItem = i;
        col.cx = i == t->columns - 1 ? room - used : MulDiv(room, t->share[i], 100);
        used += col.cx;
        ListView_InsertColumn(list, i, &col);
    }
    for (int i = 0; i < t->count; i++) {
        LVITEMW row = {0};
        row.mask = LVIF_TEXT | LVIF_PARAM;
        row.iItem = i;
        row.lParam = (LPARAM)t->rows[i].flags;
        row.pszText = (wchar_t *)(uintptr_t)t->rows[i].cell[0];
        ListView_InsertItem(list, &row);
        for (int k = 1; k < t->columns; k++)
            ListView_SetItemText(list, i, k, (wchar_t *)(uintptr_t)t->rows[i].cell[k]);
        if (t->ticked) {
            UINT box = !t->rows[i].mask ? 0U : (*t->ticked & t->rows[i].mask) ? 2U : 1U;
            ListView_SetItemState(list, i, INDEXTOSTATEIMAGEMASK(box), LVIS_STATEIMAGEMASK);
        }
    }
    s->ready = true;
    if (t->note && t->note[0]) {
        int w = kc_scale(app, card_w - 8);
        RECT r = {0, 0, w, 0};
        HDC dc = GetDC(dlg);
        if (dc) {
            HGDIOBJ old = SelectObject(dc, kc_pop_font(app->dpi, KC_FONT_UI));
            DrawTextW(dc, t->note, -1, &r, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
            SelectObject(dc, old);
            ReleaseDC(dlg, dc);
        }
        int lines = MulDiv(r.bottom, 96, (int)app->dpi) + 4;
        kc_dialog_add(app, dlg, L"STATIC", t->note, SS_LEFT | SS_NOPREFIX | SS_EDITCONTROL, KC_POP_PAD + 4, y,
                      card_w - 8, lines, 101, false);
        y += lines + 12;
    }
    int x = t->width - KC_POP_PAD;
    int n = 0;
    while (n < 3 && t->button[n]) n++;
    const wchar_t *close = L"Close";
    for (int i = n ? n - 1 : 0; i >= 0; i--) {
        const wchar_t *text = n ? t->button[i] : close;
        int w = i == 0 && t->ticked && t->verb ? 176 : (int)wcslen(text) * 8 + 36;
        if (w < 96) w = 96;
        x -= w;
        kc_dialog_button(app, dlg, text, x, y, w, 34, n ? t->id[i] : IDCANCEL, i ? KC_BTN_SECONDARY : KC_BTN_PRIMARY);
        x -= 8;
    }
    table_sync(dlg, s);
    kc_dialog_place(app, dlg, t->width, y + 34 + KC_POP_PAD);
    HWND first = GetDlgItem(dlg, n ? t->id[0] : IDCANCEL);
    SetFocus(IsWindowEnabled(first) ? first : list);
}

static INT_PTR CALLBACK table_proc(HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam) {
    table_state *s = (table_state *)GetWindowLongPtrW(dlg, DWLP_USER);
    INT_PTR ret = 0;
    if (msg == WM_INITDIALOG) {
        s = (table_state *)lparam;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)s);
        table_build(dlg, s);
        return FALSE;
    }
    if (!s) return FALSE;
    if (msg == WM_NOTIFY && s->ready && s->spec->ticked &&
        (((const NMHDR *)lparam)->code == LVN_ITEMCHANGING || ((const NMHDR *)lparam)->code == LVN_ITEMCHANGED)) {
        const NMLISTVIEW *n = (const NMLISTVIEW *)lparam;
        UINT was = n->uOldState & LVIS_STATEIMAGEMASK, now = n->uNewState & LVIS_STATEIMAGEMASK;
        if (!(n->uChanged & LVIF_STATE) || was == now || !now || n->iItem < 0 || n->iItem >= s->spec->count) return FALSE;
        unsigned mask = s->spec->rows[n->iItem].mask;
        if (n->hdr.code == LVN_ITEMCHANGING) {
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, mask == 0);
            return TRUE;
        }
        if (now == INDEXTOSTATEIMAGEMASK(2)) *s->spec->ticked |= mask;
        else *s->spec->ticked &= ~mask;
        table_sync(dlg, s);
        return TRUE;
    }
    if (msg == WM_NOTIFY && ((const NMHDR *)lparam)->code == NM_CUSTOMDRAW) {
        NMLVCUSTOMDRAW *cd = (NMLVCUSTOMDRAW *)lparam;
        LRESULT out = 0;
        if (kc_theme_handle_listview_customdraw(s->app, cd, &out)) {
            const kc_gui_theme_t *t = &s->app->theme;
            if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                unsigned flags = (unsigned)cd->nmcd.lItemlParam;
                if (flags & KC_ROW_MUTED) cd->clrText = t->text_muted;
                if (flags & KC_ROW_WARN) cd->clrText = t->warning;
                if (flags & KC_ROW_MARK) cd->clrText = t->accent;
            }
            SetWindowLongPtrW(dlg, DWLP_MSGRESULT, out);
            return TRUE;
        }
    }
    if (kc_dialog_base(s->app, dlg, msg, wparam, lparam, &ret)) return ret;
    if (msg == WM_PAINT) {
        kc_dialog_paint(s->app, dlg, s->spec->glyph, s->spec->subtitle, &s->card, 1);
        return TRUE;
    }
    if (msg == WM_CLOSE) {
        s->chosen = IDCANCEL;
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    }
    if (msg == WM_COMMAND && HIWORD(wparam) == BN_CLICKED) {
        s->chosen = LOWORD(wparam);
        EndDialog(dlg, s->chosen);
        return TRUE;
    }
    if (msg == WM_DESTROY && s->rows) {
        ListView_SetImageList(GetDlgItem(dlg, 100), NULL, LVSIL_SMALL);
        ImageList_Destroy(s->rows);
        s->rows = NULL;
    }
    if (msg == WM_DESTROY && s->boxes) {
        ListView_SetImageList(GetDlgItem(dlg, 100), NULL, LVSIL_STATE);
        ImageList_Destroy(s->boxes);
        s->boxes = NULL;
    }
    return FALSE;
}

int kc_dialog_table(kc_gui_app_t *app, const kc_table_dialog *spec) {
    if (!app || !spec || app->modal_depth > 0) return IDCANCEL;
    table_state s;
    memset(&s, 0, sizeof(s));
    s.app = app;
    s.spec = spec;
    s.chosen = IDCANCEL;
    kc_dialog_run(app, spec->title, table_proc, &s);
    return s.chosen;
}

/* ============================================================================
 * Review changes
 * ========================================================================== */

enum { REVIEW_W = 640, REVIEW_ROW = 100, REVIEW_APPLY = 200, REVIEW_DISCARD = 201, REVIEW_WARNING = 202 };
typedef struct {
    kc_gui_app_t *app;
    const wchar_t *target, *warning;
    const kc_review_row *rows;
    int count;
    unsigned *selected;
    kc_gui_card_t card;
    kc_review_action action;
} review_state;

static void review_sync(HWND dlg, const review_state *s) {
    int ticked = 0;
    for (int i = 0; i < s->count; i++)
        if (*s->selected & s->rows[i].bit) ticked++;
    wchar_t text[48];
    if (ticked == s->count)
        swprintf(text, 48, s->count == 1 ? L"Apply change" : L"Apply all %d", s->count);
    else
        swprintf(text, 48, L"Apply %d of %d", ticked, s->count);
    SetDlgItemTextW(dlg, REVIEW_APPLY, text);
    EnableWindow(GetDlgItem(dlg, REVIEW_APPLY), ticked > 0);
    EnableWindow(GetDlgItem(dlg, REVIEW_DISCARD), ticked > 0);
}

static INT_PTR CALLBACK review_proc(HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam) {
    review_state *s = (review_state *)GetWindowLongPtrW(dlg, DWLP_USER);
    INT_PTR ret = 0;
    if (msg == WM_INITDIALOG) {
        s = (review_state *)lparam;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)s);
        kc_gui_app_t *app = s->app;
        int y = KC_POP_HEADER + 44, inner = REVIEW_W - 2 * KC_POP_PAD;
        for (int i = 0; i < s->count; i++) {
            const kc_review_row *r = &s->rows[i];
            HWND box = kc_dialog_add(app, dlg, L"BUTTON", r->name, WS_TABSTOP | BS_AUTOCHECKBOX, KC_POP_PAD + 18, y, 150,
                                     26, REVIEW_ROW + i, true);
            SendMessageW(box, BM_SETCHECK, (*s->selected & r->bit) ? BST_CHECKED : BST_UNCHECKED, 0);
            kc_dialog_add(app, dlg, L"STATIC", r->change, SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE | SS_ENDELLIPSIS,
                          KC_POP_PAD + 176, y, inner - 194, 26, 300 + i, true);
            y += 30;
            if (r->note[0]) {
                HWND note = kc_dialog_add(app, dlg, L"STATIC", r->note, SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS,
                                          KC_POP_PAD + 176, y - 4, inner - 194, 18, 400 + i, true);
                SendMessageW(note, WM_SETFONT, (WPARAM)kc_pop_font(app->dpi, KC_FONT_SMALL), FALSE);
                y += 18;
            }
            y += 6;
        }
        y += 8;
        s->card = kc_dialog_card(app, KC_POP_PAD, KC_POP_HEADER, inner, y - KC_POP_HEADER, L"Pending changes",
                                 L"On mouse  \u2192  draft");
        y += 14;
        if (s->warning) {
            kc_dialog_add(app, dlg, L"STATIC", s->warning, SS_LEFT | SS_NOPREFIX, KC_POP_PAD + 4, y, inner - 8, 38,
                          REVIEW_WARNING, false);
            y += 48;
        }
        kc_dialog_button(app, dlg, L"Discard...", KC_POP_PAD, y, 112, 34, REVIEW_DISCARD, KC_BTN_DANGER);
        kc_dialog_button(app, dlg, L"Apply", REVIEW_W - KC_POP_PAD - 100 - 8 - 140, y, 140, 34, REVIEW_APPLY,
                         KC_BTN_PRIMARY);
        kc_dialog_button(app, dlg, L"Cancel", REVIEW_W - KC_POP_PAD - 100, y, 100, 34, IDCANCEL, KC_BTN_SECONDARY);
        review_sync(dlg, s);
        kc_dialog_place(app, dlg, REVIEW_W, y + 34 + KC_POP_PAD);
        SetFocus(GetDlgItem(dlg, REVIEW_APPLY));
        return FALSE;
    }
    if (!s) return FALSE;
    if (msg == WM_CTLCOLORSTATIC) {
        int id = GetDlgCtrlID((HWND)lparam);
        if (id == REVIEW_WARNING || (id >= 300 && id < 500)) {
            const kc_gui_theme_t *t = &s->app->theme;
            bool card = id != REVIEW_WARNING;
            SetBkColor((HDC)wparam, card ? t->bg_card : t->bg_canvas);
            SetTextColor((HDC)wparam, id >= 300 && id < 400 ? t->text_primary : t->warning);
            return (INT_PTR)(card ? t->br_card : t->br_canvas);
        }
    }
    if (kc_dialog_base(s->app, dlg, msg, wparam, lparam, &ret)) return ret;
    if (msg == WM_PAINT) {
        kc_dialog_paint(s->app, dlg, KC_GLYPH_REVIEW, s->target, &s->card, 1);
        return TRUE;
    }
    if (msg == WM_CLOSE) {
        EndDialog(dlg, 0);
        return TRUE;
    }
    if (msg == WM_COMMAND && HIWORD(wparam) == BN_CLICKED) {
        int id = LOWORD(wparam);
        if (id >= REVIEW_ROW && id < REVIEW_ROW + s->count) {
            unsigned bit = s->rows[id - REVIEW_ROW].bit;
            if (SendDlgItemMessageW(dlg, id, BM_GETCHECK, 0, 0) == BST_CHECKED)
                *s->selected |= bit;
            else
                *s->selected &= ~bit;
            review_sync(dlg, s);
            return TRUE;
        }
        if (id == REVIEW_APPLY || id == IDOK) {
            if (!IsWindowEnabled(GetDlgItem(dlg, REVIEW_APPLY))) return TRUE;
            s->action = KC_REVIEW_APPLY;
        } else if (id == REVIEW_DISCARD) {
            if (!kc_pop_confirm(dlg, KC_TONE_DANGER, L"Discard the selected changes?",
                                L"The ticked drafts are removed. Settings on the mouse stay as they are.", L"Discard",
                                L"Keep editing"))
                return TRUE;
            s->action = KC_REVIEW_DISCARD;
        } else if (id != IDCANCEL) {
            return FALSE;
        }
        EndDialog(dlg, 0);
        return TRUE;
    }
    return FALSE;
}

kc_review_action kc_dialog_review(kc_gui_app_t *app, const wchar_t *target, const wchar_t *warning,
                                  const kc_review_row *rows, int count, unsigned *selected) {
    if (!app || !rows || count < 1 || !selected || app->modal_depth > 0) return KC_REVIEW_CLOSE;
    review_state s;
    memset(&s, 0, sizeof(s));
    s.app = app;
    s.target = target;
    s.warning = warning;
    s.rows = rows;
    s.count = count;
    s.selected = selected;
    kc_dialog_run(app, L"Review changes", review_proc, &s);
    return s.action;
}

/* ============================================================================
 * Workspace settings
 * ========================================================================== */

enum {
    WS_NAME = 100,
    WS_PROFILE,
    WS_SHORTCUT,
    WS_STARTUP,
    WS_THEME = 110,
    WS_ACCENT = 120,
    WS_STILL = 130,
    WS_SOLID,
    WS_SIZE = 140,
    WS_NEW = 150,
    WS_COPY,
    WS_DELETE,
    WS_RESET,
    WS_CARD = 200,
    WS_UP = 220,
    WS_DOWN = 240,
    WS_W = 768
};
typedef struct {
    kc_gui_app_t *app;
    kc_ws_model *m;
    kc_gui_card_t card[3];
    bool syncing;
} ws_state;

static const wchar_t *const accents[] = {L"Tangerine", L"Ocean", L"Mint", L"Iris"};

static void ws_sync(HWND dlg, ws_state *s) {
    kc_ws_model *m = s->m;
    s->syncing = true;
    SetDlgItemTextW(dlg, WS_NAME, m->name);
    SendDlgItemMessageW(dlg, WS_PROFILE, CB_SETCURSEL, m->profile, 0);
    SendDlgItemMessageW(dlg, WS_SHORTCUT, CB_SETCURSEL, m->shortcut, 0);
    SendDlgItemMessageW(dlg, WS_STARTUP, CB_SETCURSEL, m->startup, 0);
    for (unsigned i = 0; i < 3; i++) {
        SendDlgItemMessageW(dlg, WS_THEME + (int)i, BM_SETCHECK, m->theme == i, 0);
        SendDlgItemMessageW(dlg, WS_SIZE + (int)i, BM_SETCHECK, m->size == i, 0);
    }
    for (unsigned i = 0; i < 4; i++) {
        wchar_t name[48];
        swprintf(name, 48, m->accent == i ? L"%ls accent, selected" : L"%ls accent", accents[i]);
        SetDlgItemTextW(dlg, WS_ACCENT + (int)i, name);
        InvalidateRect(GetDlgItem(dlg, WS_ACCENT + (int)i), NULL, FALSE);
    }
    SendDlgItemMessageW(dlg, WS_STILL, BM_SETCHECK, m->still != 0, 0);
    SendDlgItemMessageW(dlg, WS_SOLID, BM_SETCHECK, m->solid != 0, 0);
    for (int i = 0; i < KC_WS_CARDS; i++) {
        unsigned card = m->order[i];
        wchar_t name[64];
        SetDlgItemTextW(dlg, WS_CARD + i, m->cards[card]);
        SendDlgItemMessageW(dlg, WS_CARD + i, BM_SETCHECK, !(m->hidden & (1u << card)), 0);
        swprintf(name, 64, L"Move %ls up", m->cards[card]);
        SetDlgItemTextW(dlg, WS_UP + i, name);
        swprintf(name, 64, L"Move %ls down", m->cards[card]);
        SetDlgItemTextW(dlg, WS_DOWN + i, name);
    }
    EnableWindow(GetDlgItem(dlg, WS_NEW), m->count < m->limit);
    EnableWindow(GetDlgItem(dlg, WS_COPY), m->count < m->limit);
    EnableWindow(GetDlgItem(dlg, WS_DELETE), m->count > 1);
    s->syncing = false;
}

/* Alt+Up and Alt+Down reorder the focused card without leaving the keyboard. */
static LRESULT CALLBACK ws_card_keys(HWND h, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data) {
    if (msg == WM_SYSKEYDOWN && (wparam == VK_UP || wparam == VK_DOWN)) {
        SendMessageW(GetParent(h), WM_COMMAND, (WPARAM)((wparam == VK_UP ? WS_UP : WS_DOWN) + (int)data), 0);
        return 0;
    }
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, ws_card_keys, id);
    return DefSubclassProc(h, msg, wparam, lparam);
}

static void ws_build(HWND dlg, ws_state *s) {
    kc_gui_app_t *a = s->app;
    kc_ws_model *m = s->m;
    enum { L = KC_POP_PAD, LW = 368, R = KC_POP_PAD + LW + 14, RW = WS_W - KC_POP_PAD - R, T = KC_POP_HEADER };
    enum { H1 = 172, H2 = 254, HR = H1 + 14 + H2, FIELD = L + 128, FIELD_W = LW - 128 - 18 };
    s->card[0] = kc_dialog_card(a, L, T, LW, H1, L"Workspace", NULL);
    s->card[1] = kc_dialog_card(a, L, T + H1 + 14, LW, H2, L"App", L"Shared by all workspaces");
    s->card[2] = kc_dialog_card(a, R, T, RW, HR, L"Overview cards", L"Alt+Up or Down moves a card");

    static const wchar_t *const labels[] = {L"Name", L"Mouse profile", L"Tools card", L"Start on"};
    int y = T + 44;
    for (int i = 0; i < 4; i++) {
        if (i == 3) y = T + H1 + 14 + 44;
        kc_dialog_add(a, dlg, L"STATIC", labels[i], SS_LEFT | SS_CENTERIMAGE, L + 18, y, 106, 26, 500 + i, true);
        if (!i) {
            HWND name = kc_dialog_add(a, dlg, L"EDIT", m->name, WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, FIELD, y,
                                      FIELD_W, 26, WS_NAME, true);
            SendMessageW(name, EM_SETLIMITTEXT, ARRAYSIZE(m->name) - 1, 0);
        } else {
            HWND box = kc_dialog_add(a, dlg, L"COMBOBOX", labels[i], WS_TABSTOP | WS_VSCROLL | KC_COMBO_STYLE, FIELD, y,
                                     FIELD_W, 300, WS_NAME + i, true);
            if (i == 1) {
                SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)L"Keep the current profile");
                for (int p = 1; p <= 5; p++) {
                    wchar_t text[40];
                    swprintf(text, 40, L"Switch to Profile %d", p);
                    SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)text);
                }
            } else {
                const wchar_t *first[] = {L"Overview", L"Last page used", L"Overview, first workspace"};
                if (i == 2)
                    SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)L"Opens Tools");
                else
                    for (int k = 0; k < 3; k++) SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)first[k]);
                for (int k = 0; k < (i == 2 ? 10 : 8); k++) SendMessageW(box, CB_ADDSTRING, 0, (LPARAM)m->commands[k]);
            }
        }
        y += 40;
    }

    static const wchar_t *const themes[] = {L"Windows", L"Light", L"Dark"};
    for (int i = 0; i < 3; i++)
        kc_dialog_add(a, dlg, L"BUTTON", themes[i], BS_AUTORADIOBUTTON | (i ? 0U : WS_GROUP | WS_TABSTOP),
                      L + 18 + i * 112, y, 108, 26, WS_THEME + i, true);
    y += 38;
    for (int i = 0; i < 4; i++) {
        HWND b = kc_dialog_add(a, dlg, L"BUTTON", accents[i], WS_TABSTOP | BS_OWNERDRAW | (i ? 0U : WS_GROUP),
                               L + 16 + i * 85, y, 80, 58, WS_ACCENT + i, true);
        kc_theme_attach_hover(b);
    }
    y += 68;
    kc_dialog_add(a, dlg, L"BUTTON", L"Reduce motion", WS_TABSTOP | WS_GROUP | BS_AUTOCHECKBOX, L + 18, y, LW - 36, 26,
                  WS_STILL, true);
    kc_dialog_add(a, dlg, L"BUTTON", L"Solid window surfaces", WS_TABSTOP | BS_AUTOCHECKBOX, L + 18, y + 30, LW - 36,
                  26, WS_SOLID, true);

    y = T + 42;
    for (int i = 0; i < KC_WS_CARDS; i++) {
        HWND box = kc_dialog_add(a, dlg, L"BUTTON", L"", WS_TABSTOP | BS_AUTOCHECKBOX, R + 18, y, RW - 36 - 72, 28,
                                 WS_CARD + i, true);
        SetWindowSubclass(box, ws_card_keys, 1, (DWORD_PTR)i);
        HWND up = kc_dialog_add(a, dlg, L"BUTTON", L"", BS_OWNERDRAW, R + RW - 18 - 64, y, 30, 28, WS_UP + i, true);
        HWND down = kc_dialog_add(a, dlg, L"BUTTON", L"", BS_OWNERDRAW, R + RW - 18 - 30, y, 30, 28, WS_DOWN + i, true);
        kc_theme_attach_hover(up);
        kc_theme_attach_hover(down);
        y += 32;
    }
    y += 6;
    kc_dialog_add(a, dlg, L"STATIC", L"Card size", SS_LEFT, R + 18, y, 90, 20, 510, true);
    y += 22;
    static const wchar_t *const sizes[] = {L"Responsive", L"Large", L"Compact"};
    static const int widths[] = {112, 84, 100};
    for (int i = 0, x = R + 18; i < 3; x += widths[i++])
        kc_dialog_add(a, dlg, L"BUTTON", sizes[i], BS_AUTORADIOBUTTON | (i ? 0U : WS_GROUP | WS_TABSTOP), x, y, widths[i],
                      26, WS_SIZE + i, true);
    HWND reset = kc_dialog_add(a, dlg, L"BUTTON", L"Reset card layout", WS_TABSTOP | WS_GROUP | BS_OWNERDRAW, R + 18,
                               T + HR - 42, 140, 28, WS_RESET, true);
    kc_theme_attach_button(reset, a, KC_BTN_SUBTLE);

    y = T + HR + 16;
    kc_dialog_button(a, dlg, L"New", L, y, 76, 34, WS_NEW, KC_BTN_SECONDARY);
    kc_dialog_button(a, dlg, L"Duplicate", L + 84, y, 100, 34, WS_COPY, KC_BTN_SECONDARY);
    kc_dialog_button(a, dlg, L"Delete...", L + 192, y, 92, 34, WS_DELETE, KC_BTN_DANGER);
    kc_dialog_button(a, dlg, L"Done", WS_W - KC_POP_PAD - 110, y, 110, 34, IDOK, KC_BTN_PRIMARY);
    ws_sync(dlg, s);
    kc_dialog_place(a, dlg, WS_W, y + 34 + KC_POP_PAD);
}

static void ws_save(HWND dlg, ws_state *s, kc_ws_action action) {
    s->m->apply(s->app, s->m, action);
    ws_sync(dlg, s);
}
static void ws_take_name(HWND dlg, ws_state *s) {
    wchar_t name[ARRAYSIZE(s->m->name)];
    GetDlgItemTextW(dlg, WS_NAME, name, ARRAYSIZE(name));
    trim(name);
    if (!name[0] || !wcscmp(name, s->m->name)) return;
    wcscpy(s->m->name, name);
    s->m->apply(s->app, s->m, KC_WS_EDIT);
}
static void ws_move(HWND dlg, ws_state *s, int from, int delta) {
    int to = from + delta;
    if (to < 0 || to >= KC_WS_CARDS) return;
    bool follow = GetFocus() == GetDlgItem(dlg, WS_CARD + from);
    unsigned char held = s->m->order[from];
    s->m->order[from] = s->m->order[to];
    s->m->order[to] = held;
    ws_save(dlg, s, KC_WS_EDIT);
    if (follow) SetFocus(GetDlgItem(dlg, WS_CARD + to));
}

static bool ws_draw(const ws_state *s, const DRAWITEMSTRUCT *d) {
    const kc_gui_theme_t *t = &s->app->theme;
    int id = (int)d->CtlID;
    bool swatch = id >= WS_ACCENT && id < WS_ACCENT + 4;
    bool up = id >= WS_UP && id < WS_UP + KC_WS_CARDS, down = id >= WS_DOWN && id < WS_DOWN + KC_WS_CARDS;
    if (!swatch && !up && !down) return false;
    RECT r = d->rcItem;
    HDC dc = CreateCompatibleDC(d->hDC);
    HBITMAP bitmap = CreateCompatibleBitmap(d->hDC, r.right, r.bottom);
    if (dc && bitmap) {
        HGDIOBJ old = SelectObject(dc, bitmap);
        FillRect(dc, &r, t->br_card);
        bool hover = kc_theme_is_hovered(d->hwndItem), focus = (d->itemState & ODS_FOCUS) != 0;
        if (swatch) {
            unsigned index = (unsigned)(id - WS_ACCENT);
            bool chosen = s->m->accent == index;
            COLORREF fill = chosen ? t->accent_soft : hover ? t->bg_card_alt : t->bg_card;
            COLORREF edge = focus ? t->border_focus : chosen ? t->accent : t->border_card;
            kc_pop_fill_round(dc, &r, kc_scale(s->app, 10), t->bg_card, fill, edge);
            int size = kc_scale(s->app, 18), x = (r.right - size) / 2, y = kc_scale(s->app, 9);
            RECT dot = {x, y, x + size, y + size};
            COLORREF color = kc_theme_accent_color(t->dark, index);
            kc_pop_fill_round(dc, &dot, size / 2, fill, color, color);
            if (chosen)
                kc_pop_draw_glyph(dc, &dot, KC_GLYPH_CHECK, kc_pop_font(s->app->dpi, KC_FONT_GLYPH),
                                  t->dark ? RGB(10, 14, 21) : RGB(255, 255, 255));
            RECT text = {0, y + size, r.right, r.bottom - kc_scale(s->app, 4)};
            HGDIOBJ font = SelectObject(dc, kc_pop_font(s->app->dpi, KC_FONT_SMALL));
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, chosen ? t->text_primary : t->text_secondary);
            DrawTextW(dc, accents[index], -1, &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(dc, font);
        } else {
            bool dead = id == WS_UP || id == WS_DOWN + KC_WS_CARDS - 1;
            COLORREF fill = hover && !dead ? t->bg_card_alt : t->bg_card;
            kc_pop_fill_round(dc, &r, kc_scale(s->app, 7), t->bg_card, fill, focus ? t->border_focus : fill);
            kc_pop_draw_glyph(dc, &r, up ? KC_GLYPH_CHEVRON_UP : KC_GLYPH_CHEVRON_DOWN,
                              kc_pop_font(s->app->dpi, KC_FONT_GLYPH),
                              dead ? kc_theme_blend(t->text_muted, t->bg_card, 40)
                                   : hover ? t->accent : t->text_secondary);
        }
        BitBlt(d->hDC, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
    }
    if (bitmap) DeleteObject(bitmap);
    if (dc) DeleteDC(dc);
    return true;
}

static INT_PTR CALLBACK ws_proc(HWND dlg, UINT msg, WPARAM wparam, LPARAM lparam) {
    ws_state *s = (ws_state *)GetWindowLongPtrW(dlg, DWLP_USER);
    INT_PTR ret = 0;
    if (msg == WM_INITDIALOG) {
        s = (ws_state *)lparam;
        SetWindowLongPtrW(dlg, DWLP_USER, (LONG_PTR)s);
        ws_build(dlg, s);
        SetFocus(GetDlgItem(dlg, IDOK));
        return FALSE;
    }
    if (!s) return FALSE;
    if (msg == WM_DRAWITEM && ws_draw(s, (const DRAWITEMSTRUCT *)lparam)) return TRUE;
    if (kc_dialog_base(s->app, dlg, msg, wparam, lparam, &ret)) return ret;
    if (msg == WM_PAINT) {
        kc_dialog_paint(s->app, dlg, KC_GLYPH_TILES, L"Changes are saved as you make them.", s->card, 3);
        return TRUE;
    }
    if (msg == WM_CLOSE) {
        ws_take_name(dlg, s);
        EndDialog(dlg, 0);
        return TRUE;
    }
    if (msg != WM_COMMAND || s->syncing) return FALSE;
    int id = LOWORD(wparam), code = HIWORD(wparam);
    kc_ws_model *m = s->m;
    if (id == WS_NAME) {
        if (code == EN_KILLFOCUS) ws_take_name(dlg, s);
        return TRUE;
    }
    if (id >= WS_PROFILE && id <= WS_STARTUP) {
        if (code != CBN_SELCHANGE) return TRUE;
        LRESULT pick = SendDlgItemMessageW(dlg, id, CB_GETCURSEL, 0, 0);
        if (pick < 0) return TRUE;
        *(id == WS_PROFILE ? &m->profile : id == WS_SHORTCUT ? &m->shortcut : &m->startup) = (unsigned)pick;
        ws_save(dlg, s, KC_WS_EDIT);
        return TRUE;
    }
    if (code != BN_CLICKED) return FALSE;
    if (id == IDOK || id == IDCANCEL) {
        ws_take_name(dlg, s);
        EndDialog(dlg, 0);
    } else if (id >= WS_THEME && id < WS_THEME + 3) {
        m->theme = (unsigned)(id - WS_THEME);
        ws_save(dlg, s, KC_WS_EDIT);
    } else if (id >= WS_ACCENT && id < WS_ACCENT + 4) {
        m->accent = (unsigned)(id - WS_ACCENT);
        ws_save(dlg, s, KC_WS_EDIT);
    } else if (id >= WS_SIZE && id < WS_SIZE + 3) {
        m->size = (unsigned)(id - WS_SIZE);
        ws_save(dlg, s, KC_WS_EDIT);
    } else if (id == WS_STILL || id == WS_SOLID) {
        unsigned on = SendDlgItemMessageW(dlg, id, BM_GETCHECK, 0, 0) == BST_CHECKED;
        *(id == WS_STILL ? &m->still : &m->solid) = on;
        ws_save(dlg, s, KC_WS_EDIT);
    } else if (id >= WS_CARD && id < WS_CARD + KC_WS_CARDS) {
        unsigned hidden = m->hidden ^ (1u << m->order[id - WS_CARD]);
        if (hidden == (1u << KC_WS_CARDS) - 1u) {
            MessageBeep(MB_ICONWARNING);
            ws_sync(dlg, s);
        } else {
            m->hidden = hidden;
            ws_save(dlg, s, KC_WS_EDIT);
        }
    } else if (id >= WS_UP && id < WS_UP + KC_WS_CARDS) {
        ws_move(dlg, s, id - WS_UP, -1);
    } else if (id >= WS_DOWN && id < WS_DOWN + KC_WS_CARDS) {
        ws_move(dlg, s, id - WS_DOWN, 1);
    } else if (id == WS_NEW || id == WS_COPY) {
        ws_take_name(dlg, s);
        ws_save(dlg, s, id == WS_NEW ? KC_WS_NEW : KC_WS_COPY);
        SetFocus(GetDlgItem(dlg, WS_NAME));
        SendDlgItemMessageW(dlg, WS_NAME, EM_SETSEL, 0, -1);
    } else if (id == WS_DELETE) {
        wchar_t title[80];
        swprintf(title, 80, L"Delete \u201C%ls\u201D?", m->name);
        if (kc_pop_confirm(dlg, KC_TONE_DANGER, title,
                           L"Its card layout is removed. Mouse profiles are not affected.",
                           L"Delete workspace", L"Keep it"))
            ws_save(dlg, s, KC_WS_DELETE);
    } else if (id == WS_RESET) {
        ws_save(dlg, s, KC_WS_RESET);
    } else {
        return FALSE;
    }
    return TRUE;
}

void kc_dialog_workspace(kc_gui_app_t *app, kc_ws_model *model) {
    if (!app || !model || !model->apply || app->modal_depth > 0) return;
    ws_state s;
    memset(&s, 0, sizeof(s));
    s.app = app;
    s.m = model;
    kc_dialog_run(app, L"Workspace settings", ws_proc, &s);
}

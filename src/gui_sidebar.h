#pragma once
#include "gui_state.h"
#define KC_SIDEBAR_FOLD 4451
void kc_sidebar_create(kc_gui_app_t *a);
int kc_sidebar_width(const kc_gui_app_t *a);
void kc_sidebar_layout(kc_gui_app_t *a, int height);
void kc_sidebar_paint(const kc_gui_app_t *a, HDC dc, int height);
void kc_sidebar_sync(kc_gui_app_t *a);
void kc_sidebar_toggle(kc_gui_app_t *a);
bool kc_sidebar_command(kc_gui_app_t *a, int id);
bool kc_sidebar_tip(kc_gui_app_t *a, NMHDR *nm);
bool kc_sidebar_draw(const kc_gui_app_t *a, const DRAWITEMSTRUCT *d);

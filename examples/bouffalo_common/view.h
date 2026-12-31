// SPDX-License-Identifier: Apache-2.0
#ifndef LIVE_BOUFFALO_VIEW_H
#define LIVE_BOUFFALO_VIEW_H

#include "lvgl.h"

typedef struct {
  lv_obj_t *status;
  lv_obj_t *input;
  lv_obj_t *output;
  lv_obj_t *button;
  lv_obj_t *button_text;
} live_view_t;

typedef struct {
  uint32_t background;
  uint32_t surface;
  uint32_t text;
  uint32_t accent;
  uint32_t stop;
} live_view_colors_t;

typedef void (*live_view_layout_t)(live_view_t *view, lv_display_t *display);

int live_view_start(live_view_layout_t layout, const live_view_colors_t *colors);
lv_obj_t *live_view_label(lv_obj_t *parent, const char *text,
                          const lv_font_t *font, uint32_t color);
lv_obj_t *live_view_transcript(lv_obj_t *screen, const char *name,
                               int x, int y, int w, int h,
                               const lv_font_t *font);
void live_view_add_control(live_view_t *view, lv_obj_t *screen, int x, int y,
                           int w, int h);

#endif

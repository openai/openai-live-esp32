// SPDX-License-Identifier: Apache-2.0
#include "gt911.h"
#include "live_bouffalo.h"
#include "view.h"

static const live_view_colors_t colors = {
    .background = 0x101920,
    .surface = 0x1b2933,
    .text = 0xe9f1f2,
    .accent = 0x8ce1bd,
    .stop = 0xffbc92,
};

static void create_layout(live_view_t *view, lv_display_t *display) {
  lv_display_set_rotation(display, LV_DISPLAY_ROTATION_180);
  lv_obj_t *screen = lv_screen_active();
  lv_obj_t *title = live_view_label(screen, "OpenAI Live",
                                   &lv_font_montserrat_24, colors.text);
  lv_obj_set_pos(title, 16, 19);
  view->status =
      live_view_label(screen, "", &lv_font_montserrat_16, colors.accent);
  lv_obj_set_pos(view->status, 17, 56);
  view->input = live_view_transcript(screen, "You", 16, 96, 288, 140,
                                     &lv_font_montserrat_16);
  view->output = live_view_transcript(screen, "Assistant", 16, 248, 288, 169,
                                      &lv_font_montserrat_16);
  if (live_gt911_init(display)) {
    live_view_add_control(view, screen, 16, 426, 288, 44);
  } else {
    lv_obj_t *hint = live_view_label(screen, "UART: live_start / live_stop",
                                    &lv_font_montserrat_16, 0xadc0c7);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -24);
  }
}

int main(void) {
  int result = live_bouffalo_init();
  if (result != 0)
    return result;
  return live_view_start(create_layout, &colors);
}

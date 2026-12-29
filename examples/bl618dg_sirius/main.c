// SPDX-License-Identifier: Apache-2.0
#include "board_gpio_overlay.h"
#include "gt911.h"
#include "live_bouffalo.h"
#include "view.h"

static const live_view_colors_t colors = {
    .background = 0xf7faf9,
    .surface = 0xe5eeeb,
    .text = 0x172a31,
    .accent = 0x096755,
    .stop = 0x963d29,
};

static void create_layout(live_view_t *view, lv_display_t *display) {
  lv_obj_t *screen = lv_screen_active();
  lv_obj_t *title = live_view_label(screen, "OpenAI Live",
                                   &lv_font_montserrat_24, colors.text);
  lv_obj_set_pos(title, 40, 32);
  view->status =
      live_view_label(screen, "", &lv_font_montserrat_16, colors.accent);
  lv_obj_set_pos(view->status, 42, 88);
  view->input = live_view_transcript(screen, "You", 40, 141, 460, 344,
                                     &lv_font_montserrat_24);
  view->output = live_view_transcript(screen, "Assistant", 524, 141, 460, 344,
                                      &lv_font_montserrat_24);
  board_touch_int_gpio_init();
  if (live_gt911_init(display)) {
    live_view_add_control(view, screen, 396, 514, 232, 57);
  } else {
    lv_obj_t *hint = live_view_label(screen, "UART: live_start / live_stop",
                                    &lv_font_montserrat_16, 0x4c626a);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -31);
  }
}

int main(void) {
  int result = live_bouffalo_init();
  if (result != 0)
    return result;
  return live_view_start(create_layout, &colors);
}

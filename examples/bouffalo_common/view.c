// SPDX-License-Identifier: Apache-2.0
#include "view.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "bflb_mtimer.h"
#include "live_bouffalo.h"
#include "lv_port_disp_default.h"
#include "mm.h"
#include "shell.h"
#include "task.h"

static const live_view_colors_t *palette;
static TaskHandle_t display_task;
static live_view_layout_t create_layout;

lv_obj_t *live_view_label(lv_obj_t *parent, const char *text,
                          const lv_font_t *font, uint32_t color) {
  lv_obj_t *label = lv_label_create(parent);
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
  lv_label_set_text(label, text);
  return label;
}

lv_obj_t *live_view_transcript(lv_obj_t *screen, const char *name,
                               int x, int y, int w, int h,
                               const lv_font_t *font) {
  lv_obj_t *card = lv_obj_create(screen);
  lv_obj_set_pos(card, x, y);
  lv_obj_set_size(card, w, h);
  lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_pad_all(card, 0, 0);
  lv_obj_set_style_border_width(card, 0, 0);
  lv_obj_set_style_radius(card, 14, 0);
  lv_obj_set_style_bg_color(card, lv_color_hex(palette->surface), 0);
  lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);

  lv_obj_t *title =
      live_view_label(card, name, &lv_font_montserrat_16, palette->accent);
  lv_obj_set_pos(title, 14, 11);
  lv_obj_t *body = lv_obj_create(card);
  lv_obj_remove_style_all(body);
  lv_obj_set_pos(body, 14, 38);
  lv_obj_set_size(body, w - 28, h - 49);
  lv_obj_set_scroll_dir(body, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_OFF);

  lv_obj_t *text = live_view_label(body, "", font, palette->text);
  lv_obj_set_width(text, lv_pct(100));
  lv_label_set_long_mode(text, LV_LABEL_LONG_MODE_WRAP);
  return text;
}

static void control_clicked(lv_event_t *event) {
  (void)event;
  live_bouffalo_status_t snapshot;
  live_bouffalo_status(&snapshot);
  if (snapshot.busy)
    live_bouffalo_stop();
  else if (snapshot.network_ready)
    live_bouffalo_start();
}

void live_view_add_control(live_view_t *view, lv_obj_t *screen, int x, int y,
                           int w, int h) {
  view->button = lv_button_create(screen);
  lv_obj_set_pos(view->button, x, y);
  lv_obj_set_size(view->button, w, h);
  lv_obj_set_style_radius(view->button, 12, 0);
  lv_obj_set_style_bg_opa(view->button, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_opa(view->button, LV_OPA_60, LV_STATE_DISABLED);
  lv_obj_set_style_bg_opa(view->button, LV_OPA_80, LV_STATE_PRESSED);
  lv_obj_add_event_cb(view->button, control_clicked, LV_EVENT_CLICKED, NULL);
  view->button_text =
      live_view_label(view->button, "Start", &lv_font_montserrat_16,
                      palette->background);
  lv_obj_center(view->button_text);
}

static const char *status_text(const live_bouffalo_status_t *snapshot) {
  if (!snapshot->network_ready)
    return "Waiting for Wi-Fi";
  switch (snapshot->phase) {
  case LIVE_BOUFFALO_CONNECTING:
    return "Connecting...";
  case LIVE_BOUFFALO_ACTIVE:
    return "Session active";
  case LIVE_BOUFFALO_CLOSING:
    return "Ending session...";
  case LIVE_BOUFFALO_FAILED:
    return "Session failed. Try again.";
  case LIVE_BOUFFALO_IDLE:
    return "Ready";
  }
  return "";
}

static bool update_label(lv_obj_t *label, const char *text) {
  if (strcmp(lv_label_get_text(label), text) == 0)
    return false;
  lv_label_set_text(label, text);
  return true;
}

static void update_transcript(lv_obj_t *label, const char *text) {
  if (!update_label(label, text))
    return;
  lv_obj_update_layout(label);
  lv_obj_t *body = lv_obj_get_parent(label);
  // A new session can shorten the text while the body is still scrolled.
  int32_t end = lv_obj_get_scroll_y(body) + lv_obj_get_scroll_bottom(body);
  lv_obj_scroll_to_y(body, end > 0 ? end : 0, LV_ANIM_OFF);
}

static void update_view(live_view_t *view, uint32_t *revision) {
  live_bouffalo_status_t snapshot;
  live_bouffalo_status(&snapshot);
  update_label(view->status, status_text(&snapshot));

  if (*revision != snapshot.revision) {
    *revision = snapshot.revision;
    update_transcript(view->input, snapshot.input);
    update_transcript(view->output, snapshot.output);
  }
  if (!view->button)
    return;

  update_label(view->button_text, snapshot.busy ? "Stop" : "Start");
  bool disabled = (!snapshot.network_ready && !snapshot.busy) ||
                  snapshot.phase == LIVE_BOUFFALO_CLOSING;
  lv_obj_set_state(view->button, LV_STATE_DISABLED, disabled);

  lv_color_t color = lv_color_hex(snapshot.busy ? palette->stop : palette->accent);
  if (!lv_color_eq(lv_obj_get_style_bg_color(view->button, 0), color))
    lv_obj_set_style_bg_color(view->button, color, 0);
}

static uint32_t tick_ms(void) {
  return (uint32_t)bflb_mtimer_get_time_ms();
}

static void refresh_complete(lv_event_t *event) {
  unsigned *refreshes = lv_event_get_user_data(event);
  ++*refreshes;
}

static void run_display(void *arg) {
  (void)arg;
  lv_init();
  lv_tick_set_cb(tick_ms);
  lv_display_t *display = lv_port_disp_init();
  if (!display) {
    printf("Live display initialization failed\r\n");
    vTaskSuspend(NULL);
    return;
  }
  lv_obj_t *screen = lv_screen_active();
  lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(screen, lv_color_hex(palette->background), 0);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
  live_view_t view = {0};
  create_layout(&view, display);
  unsigned refreshes = 0;
  lv_display_add_event_cb(display, refresh_complete, LV_EVENT_RENDER_READY,
                          &refreshes);
  printf("Live display ready: %ldx%ld\r\n",
         (long)lv_display_get_horizontal_resolution(display),
         (long)lv_display_get_vertical_resolution(display));

  uint32_t last_update = tick_ms() - 100;
  uint32_t test_start = 0, test_ms = 0;
  unsigned first_refresh = 0;
  uint32_t revision = 0;
  for (;;) {
    uint32_t now = tick_ms();
    if (now - last_update >= 100) {
      last_update = now;
      update_view(&view, &revision);
      if (test_ms)
        lv_obj_invalidate(screen);
    }
    if (test_ms && now - test_start >= test_ms) {
      printf("Live display stress: elapsed_ms=%lu refreshes=%u heap_free=%lu "
             "psram_free=%lu\r\n", (unsigned long)(now - test_start),
             refreshes - first_refresh, (unsigned long)kfree_size(0),
             (unsigned long)kfree_size(MM_HEAP_PSRAM_0));
      test_ms = 0;
    }
    lv_timer_handler();
    uint32_t seconds;
    if (xTaskNotifyWait(0, 0, &seconds, pdMS_TO_TICKS(5)) == pdTRUE &&
        !test_ms) {
      test_start = tick_ms();
      test_ms = seconds * 1000;
      first_refresh = refreshes;
      printf("Live display stress started: seconds=%lu\r\n",
             (unsigned long)seconds);
    }
  }
}

int live_view_start(live_view_layout_t layout, const live_view_colors_t *colors) {
  create_layout = layout;
  palette = colors;
  if (xTaskCreate(run_display, "live_ui", 3072, NULL, 3, &display_task) != pdPASS) {
    printf("Live: could not create display task\r\n");
    return -1;
  }
  return 0;
}

static void stress_command(int argc, char **argv) {
  char *end;
  unsigned long seconds = argc == 2 ? strtoul(argv[1], &end, 10) : 0;
  if (!seconds || seconds > 600 || *end) {
    printf("Usage: live_display_check <seconds 1-600>\r\n");
    return;
  }
  if (display_task)
    xTaskNotify(display_task, seconds, eSetValueWithOverwrite);
}
SHELL_CMD_EXPORT_ALIAS(stress_command, live_display_check, Stress display refresh);

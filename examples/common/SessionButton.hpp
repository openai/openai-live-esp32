#pragma once

#include "SessionInput.hpp"
#include "lvgl.h"

namespace live_input {
inline void bind_button(lv_obj_t *button, lv_event_cb_t callback,
                        void *context = nullptr) {
  lv_obj_add_event_cb(button, callback, LV_EVENT_PRESSED, context);
  lv_obj_add_event_cb(button, callback, LV_EVENT_PRESS_LOST, context);
  lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, context);
}

// LVGL sends RELEASED before CLICKED. Only a completed click can act.
inline Action handle_button(TouchControl &control, lv_event_t *event,
                            Action current) {
  switch (lv_event_get_code(event)) {
  case LV_EVENT_PRESSED:
    control.press(current);
    break;
  case LV_EVENT_PRESS_LOST:
    control.cancel();
    break;
  case LV_EVENT_CLICKED:
    return control.click(current);
  default:
    break;
  }
  return Action::None;
}
} // namespace live_input

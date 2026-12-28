#include "Touch.hpp"
#include "sdkconfig.h"

#if CONFIG_ESP_BOARD_DEV_LCD_TOUCH_SUPPORT &&                                  \
    CONFIG_ESP_LCD_TOUCH_MAX_POINTS >= 2
#include "Controls.hpp"
#include "Tap.hpp"
#include "dev_lcd_touch.h"
#include "esp_board_manager.h"
#include "esp_board_manager_defs.h"
#include "esp_lcd_touch.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <atomic>
#include <cstring>

namespace board {
namespace {
constexpr char TAG[] = "BmgrTouch";
constexpr auto name = ESP_BOARD_DEVICE_NAME_LCD_TOUCH;
std::atomic<bool> enabled{false};
QueueHandle_t pending = nullptr;
std::atomic<unsigned> contacts{0}, multi{0}, faults{0};

uint32_t millis() { return uint32_t(esp_timer_get_time() / 1000); }

void poll(void *arg) {
  auto touch = static_cast<esp_lcd_touch_handle_t>(arg);
  Tap tap;
  unsigned errors = 0;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(12) ? pdMS_TO_TICKS(12) : 1);
    esp_lcd_touch_point_data_t points[2]{};
    uint8_t count = 0;
    auto err = esp_lcd_touch_read_data(touch);
    if (err == ESP_OK)
      err = esp_lcd_touch_get_data(touch, points, &count, 2);
    const auto now = millis();
    if (err != ESP_OK && err != ESP_ERR_NOT_FINISHED) {
      ++faults;
      tap.reset();
      xQueueReset(pending);
      if (++errors < 5)
        continue;
      enabled = false;
      ESP_LOGW(TAG, "Touch disabled after repeated errors: %s",
               esp_err_to_name(err));
      esp_board_manager_deinit_device_by_name(name);
      vTaskDelete(nullptr);
      return;
    }
    errors = 0;
    if (count)
      ++contacts;
    if (count > 1)
      ++multi;
    const auto &p = points[0];
    if (err == ESP_OK ? tap.sample(now, count, p.x, p.y) : tap.settle(now)) {
      InputTime event{tap.started_at(), now};
      xQueueOverwrite(pending, &event);
    }
  }
}
} // namespace

void touch_init() {
  void *cursor = nullptr;
  const char *device = nullptr;
  while (esp_board_device_iterate_name_by_type(ESP_BOARD_DEVICE_TYPE_LCD_TOUCH,
                                               &cursor, &device) == ESP_OK) {
    const auto *desc = static_cast<const esp_board_device_desc_t *>(cursor);
    if (desc->init_skip || std::strcmp(device, name))
      continue;
    if (esp_board_manager_init_device_by_name(name) != ESP_OK)
      return;
    void *raw = nullptr;
    const auto err = esp_board_manager_get_device_handle(name, &raw);
    const auto *dev = static_cast<const dev_lcd_touch_handles_t *>(raw);
    pending = xQueueCreate(1, sizeof(InputTime));
    if (err == ESP_OK && dev && dev->touch_handle && pending &&
        xTaskCreate(poll, "live_touch", 3584, dev->touch_handle, 1, nullptr) ==
            pdPASS) {
      enabled = true;
      ESP_LOGI(TAG, "Tap anywhere to toggle voice");
      return;
    }
    ESP_LOGW(TAG, "Touch unavailable");
    if (pending)
      vQueueDelete(pending);
    pending = nullptr;
    esp_board_manager_deinit_device_by_name(name);
    return;
  }
}

bool has_touch() { return enabled; }

void log_touch() {
  ESP_LOGI(TAG, "contact_frames=%u multi=%u errors=%u", contacts.load(),
           multi.load(), faults.load());
}

bool take_tap(uint64_t resumed) {
  InputTime event;
  return pending && xQueueReceive(pending, &event, 0) == pdTRUE &&
         event.fresh(esp_timer_get_time() / 1000, resumed);
}
} // namespace board
#else
namespace board {
void touch_init() {}
void log_touch() {}
bool has_touch() { return false; }
bool take_tap(uint64_t) { return false; }
} // namespace board
#endif

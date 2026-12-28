#include "Display.hpp"
#include "sdkconfig.h"
#include <atomic>
#include <cstdlib>

#if CONFIG_ESP_BOARD_DEV_DISPLAY_LCD_SUPPORT
#include "Audio.hpp"
#include "StandaloneWifi.hpp"
#include "StatusView.hpp"
#include "dev_display_lcd.h"
#include "esp_board_manager.h"
#include "esp_board_manager_defs.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace board {
namespace {
using namespace view;
constexpr char TAG[] = "BmgrDisplay";
constexpr int rows = 4;
QueueHandle_t updates = nullptr;
std::atomic<bool> capturing{false};
std::atomic<uint8_t *> pending{nullptr};
SemaphoreHandle_t done = nullptr;
uint16_t *pixels = nullptr;
esp_lcd_panel_handle_t panel = nullptr;
const dev_display_lcd_config_t *lcd = nullptr;

bool enabled(const char *type, const char *device) {
  void *cursor = nullptr;
  const char *name = nullptr;
  while (esp_board_device_iterate_name_by_type(type, &cursor, &name) == ESP_OK)
    if (!std::strcmp(device, name))
      return !static_cast<const esp_board_device_desc_t *>(cursor)->init_skip;
  return false;
}

// RGB and DPI may copy synchronously. DMA completion runs in an ISR.
bool IRAM_ATTR complete() {
  if (!xPortInIsrContext()) {
    xSemaphoreGive(done);
    return false;
  }
  BaseType_t wake = pdFALSE;
  xSemaphoreGiveFromISR(done, &wake);
  return wake == pdTRUE;
}

#if CONFIG_ESP_BOARD_DEV_DISPLAY_LCD_SUB_SPI_SUPPORT
bool IRAM_ATTR spi_done(esp_lcd_panel_io_handle_t,
                        esp_lcd_panel_io_event_data_t *, void *) {
  return complete();
}
#endif
#if CONFIG_ESP_BOARD_DEV_DISPLAY_LCD_SUB_DSI_SUPPORT
bool IRAM_ATTR dpi_done(esp_lcd_panel_handle_t,
                        esp_lcd_dpi_panel_event_data_t *, void *) {
  return complete();
}
#endif
#if CONFIG_ESP_BOARD_DEV_DISPLAY_LCD_SUB_RGB_SUPPORT
bool IRAM_ATTR rgb_done(esp_lcd_panel_handle_t,
                        const esp_lcd_rgb_panel_event_data_t *, void *) {
  return complete();
}
#endif

esp_err_t subscribe(const dev_display_lcd_handles_t &dev) {
#if CONFIG_ESP_BOARD_DEV_DISPLAY_LCD_SUB_SPI_SUPPORT
  if (!std::strcmp(lcd->sub_type, ESP_BOARD_DEVICE_LCD_SUB_TYPE_SPI) &&
      dev.io_handle) {
    esp_lcd_panel_io_callbacks_t cb{};
    cb.on_color_trans_done = spi_done;
    return esp_lcd_panel_io_register_event_callbacks(dev.io_handle, &cb,
                                                     nullptr);
  }
#endif
#if CONFIG_ESP_BOARD_DEV_DISPLAY_LCD_SUB_DSI_SUPPORT
  if (!std::strcmp(lcd->sub_type, ESP_BOARD_DEVICE_LCD_SUB_TYPE_DSI)) {
    esp_lcd_dpi_panel_event_callbacks_t cb{};
    cb.on_color_trans_done = dpi_done;
    return esp_lcd_dpi_panel_register_event_callbacks(dev.panel_handle, &cb,
                                                      nullptr);
  }
#endif
#if CONFIG_ESP_BOARD_DEV_DISPLAY_LCD_SUB_RGB_SUPPORT
  if (!std::strcmp(lcd->sub_type, ESP_BOARD_DEVICE_LCD_SUB_TYPE_RGB)) {
    esp_lcd_rgb_panel_event_callbacks_t cb{};
    cb.on_color_trans_done = rgb_done;
    return esp_lcd_rgb_panel_register_event_callbacks(dev.panel_handle, &cb,
                                                      nullptr);
  }
#endif
  return ESP_ERR_NOT_SUPPORTED;
}

void draw(void *) {
  const int w = lcd->lcd_width, h = lcd->lcd_height;
  State base{}, last{};
  uint8_t *preview = nullptr;
  int64_t expires = 0;
  bool first = true;
  for (;;) {
    const bool update =
        xQueueReceive(updates, &base, pdMS_TO_TICKS(50)) == pdTRUE;
    if (first && !update)
      continue;
    State next = base;
    if (capturing)
      next.mode = Mode::Camera;
    const auto now = esp_timer_get_time();
    auto *photo = pending.exchange(nullptr);
    const bool changed = photo || (preview && now >= expires);
    if (changed) {
      free(preview);
      preview = photo;
      expires = now + 3000000;
    }
    if (!update && !changed && next.mode == last.mode)
      continue;
    // A volume-only change needs just the bottom part of the screen.
    const int bottom = h / 2 + std::min(w, h) / 4;
    const int start =
        first || changed || last.mode != next.mode ? 0 : bottom / rows * rows;
    for (int y = start; y < h; y += rows) {
      Strip{pixels, w, h, y, rows}.paint(g_esp_board_info.name, next, preview);
      if (lcd->frame_format == DEV_DISPLAY_LCD_FRAME_FORMAT_RGB565_BE)
        for (int i = 0; i < w * rows; ++i)
          pixels[i] = __builtin_bswap16(pixels[i]);
      if (esp_lcd_panel_draw_bitmap(panel, 0, y, w, y + rows, pixels) !=
              ESP_OK ||
          xSemaphoreTake(done, pdMS_TO_TICKS(500)) != pdTRUE) {
        // A late DMA completion can still reference the buffer and semaphore.
        ESP_LOGW(TAG, "Refresh failed at row %d. Display paused", y);
        free(preview);
        vTaskDelete(nullptr);
        return;
      }
    }
    ESP_LOGI(TAG, "%s volume=%d", title(next.mode), next.volume);
    last = next;
    first = false;
  }
}
} // namespace

void display_camera(bool active) { capturing = active; }
void display_photo(uint8_t *rgb) {
  free(updates ? pending.exchange(rgb) : rgb);
}

bool display_init() {
  constexpr auto name = ESP_BOARD_DEVICE_NAME_DISPLAY_LCD;
  void *raw = nullptr;
  if (!enabled(ESP_BOARD_DEVICE_TYPE_DISPLAY_LCD, name) ||
      esp_board_manager_get_device_config(name, &raw) != ESP_OK || !raw)
    return false;
  lcd = static_cast<const dev_display_lcd_config_t *>(raw);
  const int w = lcd->lcd_width, h = lcd->lcd_height;
  if (!lcd->sub_type || w < 160 || h < 160 || h % rows ||
      (lcd->area_align_x && w % lcd->area_align_x) ||
      (lcd->area_align_y && rows % lcd->area_align_y) ||
      (lcd->frame_format != DEV_DISPLAY_LCD_FRAME_FORMAT_RGB565_LE &&
       lcd->frame_format != DEV_DISPLAY_LCD_FRAME_FORMAT_RGB565_BE)) {
    ESP_LOGW(TAG, "Unsupported panel geometry or pixel format");
    return false;
  }
  if (esp_board_manager_init_device_by_name(name) != ESP_OK) {
    ESP_LOGW(TAG, "LCD unavailable");
    return false;
  }
  raw = nullptr;
  if (esp_board_manager_get_device_handle(name, &raw) == ESP_OK && raw) {
    const auto &dev = *static_cast<dev_display_lcd_handles_t *>(raw);
    panel = dev.panel_handle;
    pixels = static_cast<uint16_t *>(heap_caps_aligned_alloc(
        64, w * rows * sizeof(uint16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    done = xSemaphoreCreateBinary();
    updates = xQueueCreate(1, sizeof(State));
    if (pixels && done && updates && panel && subscribe(dev) == ESP_OK &&
        xTaskCreate(draw, "live_screen", 4096, nullptr, 2, nullptr) == pdPASS) {
      constexpr auto light = ESP_BOARD_DEVICE_NAME_LCD_BRIGHTNESS;
      if (enabled(ESP_BOARD_DEVICE_TYPE_LEDC_CTRL, light) &&
          esp_board_manager_init_device_by_name(light) != ESP_OK)
        ESP_LOGW(TAG, "Backlight unavailable");
      ESP_LOGI(TAG, "%s %dx%d", lcd->sub_type, w, h);
      return true;
    }
  }
  esp_board_manager_deinit_device_by_name(name);
  if (updates)
    vQueueDelete(updates);
  updates = nullptr;
  if (done)
    vSemaphoreDelete(done);
  heap_caps_free(pixels);
  ESP_LOGW(TAG, "No display worker. Continuing with serial controls");
  return false;
}

void display_update(bool configured, const live_esp32_status_t &s) {
  static int64_t check = 0;
  static State last{Mode::Offline, -1};
  const auto now = esp_timer_get_time();
  if (!updates || now < check)
    return;
  check = now + 100000;
  Mode mode = Mode::Offline;
  if (s.busy && !s.network_required)
    mode = Mode::Test;
  else if (s.busy && !std::strcmp(s.status, "Ending session"))
    mode = Mode::Ending;
  else if (s.active)
    mode = s.muted ? Mode::Muted : Mode::Live;
  else if (s.busy)
    mode = Mode::Connecting;
  else if (configured)
    mode = wifi_ready() ? Mode::Ready : Mode::Wifi;
  const auto inputs = call_inputs();
  State next{mode, volume(), inputs.tap_enabled(),
             inputs.key_enabled() ? inputs.key : nullptr};
  if (next.mode != last.mode || next.volume != last.volume ||
      next.tap != last.tap || next.key != last.key) {
    xQueueOverwrite(updates, &next);
    last = next;
  }
}
} // namespace board
#else
namespace board {
bool display_init() { return false; }
void display_camera(bool) {}
void display_photo(uint8_t *rgb) { free(rgb); }
void display_update(bool, const live_esp32_status_t &) {}
} // namespace board
#endif

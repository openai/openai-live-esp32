#include "Display.hpp"
#include "CaptionFont.hpp"
#include "CaptionText.hpp"
#include "TranscriptPage.hpp"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_attr.h"
#include "esp_lcd_io_spi.h"
#include "esp_lcd_jd9855.h"
#include "esp_lcd_panel_ops.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "src/misc/lv_text_private.h"
#include <cstring>

namespace mz33 {
namespace {
// Keep the entire caption rectangle inside the circular glass.
constexpr int side = 360, width = 266, height = 196, gap = 2;
constexpr gpio_num_t backlight = GPIO_NUM_11;
const auto *font = &live_caption_view::transcript_font<live_font_22>();
lv_obj_t *status_label, *labels[LIVE_TRANSCRIPT_BLOCKS];
live_caption_view::Page page;
live_transcript_t snapshot{};

// One small internal strip avoids allocating SPI bounce buffers during a call.
DMA_ATTR uint16_t strip[side * 10];
esp_lcd_panel_handle_t panel;
SemaphoreHandle_t transferred;

bool complete(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *,
              void *) {
  BaseType_t wake = pdFALSE;
  xSemaphoreGiveFromISR(transferred, &wake);
  return wake == pdTRUE;
}

void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels) {
  lv_draw_rgb565_swap(pixels, lv_area_get_size(area));
  ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(
      panel, area->x1, area->y1, area->x2 + 1, area->y2 + 1, pixels));
  // The driver queues the transfer. LVGL must not reuse the strip until done.
  ESP_ERROR_CHECK(xSemaphoreTake(transferred, pdMS_TO_TICKS(1000)) == pdTRUE
                      ? ESP_OK
                      : ESP_ERR_TIMEOUT);
  lv_display_flush_ready(display);
}

void init_panel() {
  ESP_ERROR_CHECK(gpio_set_direction(backlight, GPIO_MODE_OUTPUT));
  ESP_ERROR_CHECK(gpio_set_level(backlight, 0));
  spi_bus_config_t bus{};
  bus.sclk_io_num = 4;
  bus.data0_io_num = 6;
  bus.data1_io_num = 5;
  bus.data2_io_num = 2;
  bus.data3_io_num = 3;
  bus.max_transfer_sz = sizeof(strip);
  ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO));

  transferred = xSemaphoreCreateBinary();
  ESP_ERROR_CHECK(transferred ? ESP_OK : ESP_ERR_NO_MEM);
  esp_lcd_panel_io_spi_config_t spi{};
  spi.cs_gpio_num = 7;
  spi.dc_gpio_num = GPIO_NUM_NC;
  spi.pclk_hz = 80000000;
  spi.trans_queue_depth = 2;
  spi.on_color_trans_done = complete;
  spi.lcd_cmd_bits = 32;
  spi.lcd_param_bits = 8;
  spi.flags.quad_mode = true;
  esp_lcd_panel_io_handle_t io;
  ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI3_HOST, &spi, &io));

  jd9855_vendor_config_t vendor{};
  vendor.flags.use_qspi_interface = true;
  esp_lcd_panel_dev_config_t lcd{};
  lcd.reset_gpio_num = 1;
  lcd.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
  lcd.bits_per_pixel = 16;
  lcd.vendor_config = &vendor;
  ESP_ERROR_CHECK(esp_lcd_new_panel_jd9855(io, &lcd, &panel));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
  ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
}

void captions(const live_transcript_t &source) {
  snapshot = source;
  live_caption_view::simplify(snapshot, [](uint32_t c) {
    return live_caption_view::has_glyph(font, c);
  });
  page.update(snapshot, height, font->line_height, 0, gap, [](const char *s) {
    lv_text_attributes_t attr{};
    attr.max_width = width;
    return lv_text_get_next_line(s, LV_TEXT_LEN_MAX, font, nullptr, &attr);
  });
  for (unsigned i = 0; i < LIVE_TRANSCRIPT_BLOCKS; ++i) {
    auto *label = labels[i];
    if (i >= page.count) {
      lv_obj_set_hidden(label, true);
      continue;
    }
    const auto &block = page.blocks[i];
    const bool user = block.speaker == LIVE_SPEAKER_USER;
    lv_obj_set_style_text_color(label, lv_color_hex(user ? 0x83D9E5 : 0xE5C78F),
                                0);
    if (strcmp(lv_label_get_text(label), block.text))
      lv_label_set_text(label, block.text);
    lv_obj_set_hidden(label, false);
  }
}
} // namespace

void init_display() {
  init_panel();
  lv_init();
  lv_tick_set_cb([]() { return uint32_t(esp_timer_get_time() / 1000); });
  auto *display = lv_display_create(side, side);
  ESP_ERROR_CHECK(display ? ESP_OK : ESP_ERR_NO_MEM);
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(display, strip, nullptr, sizeof(strip),
                         LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(display, flush);

  auto *screen = lv_screen_active();
  lv_obj_set_style_bg_color(screen, lv_color_hex(0x0A1116), 0);
  status_label = lv_label_create(screen);
  lv_obj_set_style_text_font(status_label, &live_font_18, 0);
  lv_obj_set_style_text_color(status_label, lv_color_white(), 0);
  lv_obj_set_style_text_align(status_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(status_label, 220);
  lv_label_set_long_mode(status_label, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
  lv_label_set_text(status_label, "OpenAI Live");
  lv_obj_align(status_label, LV_ALIGN_TOP_MID, 0, 48);

  auto *content = lv_obj_create(screen);
  lv_obj_remove_style_all(content);
  lv_obj_set_size(content, width, height);
  lv_obj_center(content);
  lv_obj_set_scrollable(content, false);
  lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(content, gap, 0);
  for (auto &label : labels) {
    label = lv_label_create(content);
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_line_space(label, 0, 0);
    lv_obj_set_hidden(label, true);
  }
  lv_refr_now(display);
  ESP_ERROR_CHECK(gpio_set_level(backlight, 1));
}

void update_display(const char *status, const live_transcript_t &transcript) {
  if (strcmp(lv_label_get_text(status_label), status))
    lv_label_set_text(status_label, status);
  if (snapshot.generation != transcript.generation ||
      snapshot.revision != transcript.revision)
    captions(transcript);
  lv_timer_handler();
}
} // namespace mz33

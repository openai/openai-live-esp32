#pragma once

#include "application.h"
#include "assets/lang_config.h"
#include "core/lv_obj_event.h"
#include "core/lv_obj_pos.h"
#include "gif/lvgl_gif.h"
#include "lvgl_theme.h"
#include "misc/lv_area.h"
#include "misc/lv_event.h"
#include "settings.h"

#include <algorithm>
#include <cstring>
#include <esp_err.h>
#include <esp_log.h>
#include <esp_lvgl_port.h>
#include <esp_psram.h>
#include <esp_system.h>
#include <font_awesome.h>
#include <vector>
#include "esp_lv_decoder.h"

#include "cl_ui.h"
#include "board.h"

extern "C" {
  #include "vb_adapter.h"
// #include "zw_sdcard.h"
#include "mz_mmap_assets.h"
}

#define TAG "MzDzDisplay"

class MzDzDisplay : public LcdDisplay {
public:
  MzDzDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel,
              int width, int height, int offset_x, int offset_y, bool mirror_x,
              bool mirror_y, bool swap_xy, const char* name, bool config_mode=false)
      : LcdDisplay(panel_io, panel, width, height) {
    // clear to black
    std::vector<uint16_t> buffer(width_, 0x0000);
    for (int y = 0; y < height_; y++) {
      esp_lcd_panel_draw_bitmap(panel_, 0, y, width_, y + 1, buffer.data());
    }

    // Set the display to on
    ESP_LOGI(TAG, "Turning display on");
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_, true));

    ESP_LOGI(TAG, "Initialize LVGL library");
    lv_init();

#if CONFIG_SPIRAM
    // lv image cache, currently only PNG is supported
    size_t psram_size_mb = esp_psram_get_size() / 1024 / 1024;
    if (psram_size_mb >= 8) {
      lv_image_cache_resize(2 * 1024 * 1024, true);
      ESP_LOGI(TAG, "Use 2MB of PSRAM for image cache");
    } else if (psram_size_mb >= 2) {
      lv_image_cache_resize(512 * 1024, true);
      ESP_LOGI(TAG, "Use 512KB of PSRAM for image cache");
    }
#endif

    ESP_LOGI(TAG, "Initialize LVGL port");
    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_priority = 1;
#if CONFIG_SOC_CPU_CORES_NUM > 1
    port_cfg.task_affinity = 1;
#endif
    lvgl_port_init(&port_cfg);

    ESP_LOGI(TAG, "Adding LCD display");
    static lvgl_port_display_cfg_t display_cfg = {
        .io_handle = panel_io_,
        .panel_handle = panel_,
        .control_handle = nullptr,
        .buffer_size = static_cast<uint32_t>(width_ * 32),
        .double_buffer = true,
        .trans_size = 0,
        .hres = static_cast<uint32_t>(width_),
        .vres = static_cast<uint32_t>(height_),
        .monochrome = false,
        .rotation =
            {
                .swap_xy = swap_xy,
                .mirror_x = mirror_x,
                .mirror_y = mirror_y,
            },
        .color_format = LV_COLOR_FORMAT_RGB565,
        .flags =
            {
                .buff_dma = 1,
                .buff_spiram = 1,
                .sw_rotate = 0,
                .swap_bytes = 1,
                .full_refresh = 0,
                .direct_mode = 0,
            },
    };

    if (config_mode == false)
    {
      display_cfg.buffer_size = static_cast<uint32_t>(width_ * height_);
    }


    display_ = lvgl_port_add_disp(&display_cfg);
    if (display_ == nullptr) {
      ESP_LOGE(TAG, "Failed to add display");
      return;
    }

    if (offset_x != 0 || offset_y != 0) {
      lv_display_set_offset(display_, offset_x, offset_y);
    }
    esp_lv_decoder_handle_t decoder_handle = NULL;
    esp_lv_decoder_init(&decoder_handle); //Initialize this after lvgl starts

    if (mz_mmap_assets_init() != ESP_OK) {
      ESP_LOGE(TAG, "Failed to initialize MZ33 mmap assets");
      return;
    }
    SetupUI(name);
  }

  void SetupUI(const char *page) {
    DisplayLockGuard lock(this);
    LvglTheme *lvgl_theme = static_cast<LvglTheme *>(current_theme_);
    auto text_font = lvgl_theme->text_font()->font();
    auto icon_font = lvgl_theme->icon_font()->font();
    auto large_icon_font = lvgl_theme->large_icon_font()->font();
    cl_ui_set_font(text_font);
    cl_ui_set_icon_font(icon_font);
    cl_ui_set_large_icon_font(large_icon_font);
    if (vb_alarm_ring_get() == 1)
    {
      ui_init("alarm_ring");
    }else{
      ui_init(page);
    }

  }

  void SetEmotion(const char* emotion) {
    DisplayLockGuard lock(this);
    if (listening_status_active_ && emotion != nullptr &&
        std::strcmp(emotion, "neutral") == 0) {
      ESP_LOGI(TAG, "Ignore neutral emotion while listening");
      return;
    }
    cl_set_emoji(emotion);
  }

  void SetChatMessage(const char* role, const char* content) {
    DisplayLockGuard lock(this);
    cl_set_chat_message(content);
  }

  void SetStatus(const char* status) {
    DisplayLockGuard lock(this);
    listening_status_active_ =
        (status != nullptr && std::strcmp(status, Lang::Strings::LISTENING) == 0);
    cl_set_status(status);
    ESP_LOGW(TAG, "SetStatus: %s", status);
  }

  void ShowNotification(const char* message, int duration_ms) override  {
    DisplayLockGuard lock(this);
    cl_show_notify(message, duration_ms);
  }

  void SetTheme(Theme* theme) {
  }

private:
  bool listening_status_active_ = false;
};

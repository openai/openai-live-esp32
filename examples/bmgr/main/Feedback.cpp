#include "Feedback.hpp"
#include "esp_board_manager.h"
#include "esp_board_manager_defs.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include <cstring>
#include <mutex>

#if CONFIG_ESP_BOARD_DEV_LED_STRIP_SUPPORT
#include "dev_led_strip.h"
#endif
#if CONFIG_ESP_BOARD_DEV_GPIO_CTRL_SUPPORT
#include "dev_gpio_ctrl.h"
#endif

namespace board {
namespace {
constexpr char TAG[] = "BmgrFeedback";

// Only present devices get a worker. A blocking strip refresh must not delay
// the motor cutoff, other esp_timer callbacks, or the console.
struct Output {
  const char *name;
  std::mutex mutex;
  TaskHandle_t worker = nullptr;
  esp_err_t (*off)() = nullptr;
  int64_t due = 0;

  explicit Output(const char *device) : name(device) {}

  bool ready() {
    std::lock_guard lock(mutex);
    return worker != nullptr;
  }

  void *config(const char *type) {
    void *cursor = nullptr, *cfg = nullptr;
    const char *item = nullptr;
    while (esp_board_device_iterate_name_by_type(type, &cursor, &item) ==
           ESP_OK) {
      if (!strcmp(item, name) &&
          esp_board_manager_get_device_config(name, &cfg) == ESP_OK)
        return cfg;
    }
    return nullptr;
  }

  template <class Bind> void open(Bind bind) {
    if (esp_board_manager_init_device_by_name(name) != ESP_OK)
      return;
    void *raw = nullptr;
    if (esp_board_manager_get_device_handle(name, &raw) == ESP_OK && raw &&
        bind(raw) && off() == ESP_OK &&
        xTaskCreate(run, name, 3072, this, 12, &worker) == pdPASS)
      return;
    worker = nullptr;
    esp_board_manager_deinit_device_by_name(name);
    ESP_LOGW(TAG, "%s unavailable", name);
  }

  void arm(int ms) {
    due = esp_timer_get_time() + ms * 1000;
    xTaskNotifyGive(worker);
  }

  void stop(const char *reason) {
    esp_err_t err;
    {
      std::lock_guard lock(mutex);
      if (!due || (!reason && esp_timer_get_time() < due))
        return;
      err = off();
      due = 0;
      if (err != ESP_OK)
        arm(50); // Retry an unsuccessful reset even after cancellation.
    }
    if (err == ESP_OK)
      ESP_LOGI(TAG, "%s off (%s)", name, reason ? reason : "timeout");
    else
      ESP_LOGE(TAG, "%s off failed: %s", name, esp_err_to_name(err));
  }

  static void run(void *arg) {
    auto &out = *static_cast<Output *>(arg);
    for (;;) {
      TickType_t wait = portMAX_DELAY;
      {
        std::lock_guard lock(out.mutex);
        if (out.due) {
          const auto us = out.due - esp_timer_get_time();
          wait = us <= 0 ? 0 : (us * configTICK_RATE_HZ + 999999) / 1000000;
        }
      }
      if (!ulTaskNotifyTake(pdTRUE, wait))
        out.stop(nullptr); // Recheck the deadline in case of a new pulse.
    }
  }
};

Output led(ESP_BOARD_DEVICE_NAME_LED_STRIP), motor("vibration_motor");
#if CONFIG_ESP_BOARD_DEV_LED_STRIP_SUPPORT
led_strip_handle_t strip = nullptr;
#endif
#if CONFIG_ESP_BOARD_DEV_GPIO_CTRL_SUPPORT
gpio_num_t pin;
int active;
#endif
} // namespace

void feedback_init() {
#if CONFIG_ESP_BOARD_DEV_LED_STRIP_SUPPORT
  {
    std::lock_guard lock(led.mutex);
    if (!led.worker && led.config(ESP_BOARD_DEVICE_TYPE_LED_STRIP))
      led.open([](void *raw) {
        strip = static_cast<dev_led_strip_handles_t *>(raw)->strip_handle;
        led.off = [] { return led_strip_clear(strip); };
        return strip != nullptr;
      });
  }
#endif
#if CONFIG_ESP_BOARD_DEV_GPIO_CTRL_SUPPORT
  std::lock_guard lock(motor.mutex);
  auto *cfg = static_cast<const dev_gpio_ctrl_config_t *>(
      motor.config(ESP_BOARD_DEVICE_TYPE_GPIO_CTRL));
  void *raw = nullptr;
  // gpio_ctrl writes init_level after the peripheral writes its own default.
  if (motor.worker || !cfg || !cfg->gpio_name ||
      cfg->init_level != cfg->default_level ||
      cfg->active_level == cfg->default_level ||
      esp_board_manager_get_periph_config(cfg->gpio_name, &raw) != ESP_OK ||
      !raw)
    return;
  const auto &gpio = *static_cast<const periph_gpio_config_t *>(raw);
  if (gpio.default_level != cfg->default_level ||
      !gpio.gpio_config.pin_bit_mask ||
      gpio.gpio_config.mode != GPIO_MODE_OUTPUT)
    return;
  active = cfg->active_level;
  motor.open([](void *handle) {
    pin = static_cast<periph_gpio_handle_t *>(handle)->gpio_num;
    motor.off = [] { return gpio_set_level(pin, !active); };
    return GPIO_IS_VALID_OUTPUT_GPIO(pin);
  });
#endif
}

bool has_light() { return led.ready(); }
bool has_motor() { return motor.ready(); }

esp_err_t light(int red, int green, int blue, int duration_ms) {
  if (unsigned(red) > 255 || unsigned(green) > 255 || unsigned(blue) > 255 ||
      duration_ms < 100 || duration_ms > 5000)
    return ESP_ERR_INVALID_ARG;
#if CONFIG_ESP_BOARD_DEV_LED_STRIP_SUPPORT
  // Limit each channel to 32/255 while preserving dim nonzero colors.
  auto scale = [](int channel) { return (channel + 7) / 8; };
  {
    std::lock_guard lock(led.mutex);
    if (!led.worker)
      return ESP_ERR_NOT_SUPPORTED;
    auto err =
        led_strip_set_pixel(strip, 0, scale(red), scale(green), scale(blue));
    if (err == ESP_OK)
      err = led_strip_refresh(strip);
    led.arm(err == ESP_OK ? duration_ms : 0);
    if (err != ESP_OK)
      return err;
  }
  ESP_LOGI(TAG, "%s rgb=%d,%d,%d ms=%d", led.name, scale(red), scale(green),
           scale(blue), duration_ms);
  return ESP_OK;
#else
  return ESP_ERR_NOT_SUPPORTED;
#endif
}

esp_err_t vibrate(int duration_ms) {
  if (duration_ms < 10 || duration_ms > 500)
    return ESP_ERR_INVALID_ARG;
#if CONFIG_ESP_BOARD_DEV_GPIO_CTRL_SUPPORT
  {
    std::lock_guard lock(motor.mutex);
    if (!motor.worker)
      return ESP_ERR_NOT_SUPPORTED;
    if (motor.due)
      return ESP_ERR_INVALID_STATE; // Never extend a running pulse.
    auto err = gpio_set_level(pin, active);
    motor.arm(err == ESP_OK ? duration_ms : 0);
    if (err != ESP_OK)
      return err;
  }
  ESP_LOGI(TAG, "%s on ms=%d", motor.name, duration_ms);
  return ESP_OK;
#else
  return ESP_ERR_NOT_SUPPORTED;
#endif
}

void feedback_stop() {
  motor.stop("cancel");
  led.stop("cancel");
}
} // namespace board

#include "Controls.hpp"
#include "sdkconfig.h"

#if CONFIG_ESP_BOARD_DEV_BUTTON_SUPPORT
#include "dev_button.h"
#include "esp_board_manager.h"
#include "esp_board_manager_defs.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include <cstring>

namespace board {
namespace {
constexpr char TAG[] = "BmgrControls";
struct Key {
  const char *label;
  Action action;
  button_handle_t handle = nullptr;
  esp_err_t result = ESP_ERR_NOT_FOUND;
  unsigned count = 0;
};
Key keys[] = {
    {"AI", Action::Toggle},        {"SET", Action::Toggle},
    {"VOLUME_UP", Action::Louder}, {"VOLUME_DOWN", Action::Quieter},
    {"MUTE", Action::Mute},
};
char names[sizeof("AI,SET,VOLUME_UP,VOLUME_DOWN,MUTE")]{};
QueueHandle_t presses = nullptr;
struct Press {
  Key *key;
  InputTime time;
};

void pressed(void *, void *data) {
  const auto now = uint32_t(esp_timer_get_time() / 1000);
  Press press{static_cast<Key *>(data), {now, now}};
  xQueueSend(presses, &press, 0);
}

// Register on the same timer task that scans the buttons, so the driver
// cannot dispatch an event while its callback table is being changed.
void register_keys(void *done) {
  for (auto &key : keys) {
    if (key.handle)
      key.result = iot_button_register_cb(key.handle, BUTTON_PRESS_DOWN,
                                          nullptr, pressed, &key);
  }
  xSemaphoreGive(static_cast<SemaphoreHandle_t>(done));
}

esp_err_t bind_keys() {
  auto done = xSemaphoreCreateBinary();
  if (!done)
    return ESP_ERR_NO_MEM;
  esp_timer_create_args_t args{};
  args.callback = register_keys;
  args.arg = done;
  args.name = "live_keys";
  esp_timer_handle_t timer = nullptr;
  auto err = esp_timer_create(&args, &timer);
  if (err == ESP_OK) {
    err = esp_timer_start_once(timer, 1);
    if (err == ESP_OK)
      xSemaphoreTake(done, portMAX_DELAY);
    esp_timer_delete(timer);
  }
  vSemaphoreDelete(done);
  return err;
}

bool discover(const char *name, bool ai) {
  void *raw = nullptr;
  auto err = esp_board_manager_get_device_config(name, &raw);
  const auto *cfg = static_cast<const dev_button_config_t *>(raw);
  if (err != ESP_OK || !cfg || !cfg->sub_type ||
      strcmp(cfg->sub_type, ai ? "gpio" : "adc_multi"))
    return false;

  err = esp_board_manager_init_device_by_name(name);
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "Cannot initialize %s: %s", name, esp_err_to_name(err));
    return false;
  }
  raw = nullptr;
  err = esp_board_manager_get_device_handle(name, &raw);
  const auto *buttons = static_cast<const dev_button_handles_t *>(raw);
  bool found = false;
  if (err == ESP_OK && buttons &&
      buttons->num_buttons <= CONFIG_ADC_BUTTON_MAX_BUTTON_PER_CHANNEL &&
      buttons->num_buttons == (ai ? 1 : cfg->sub_cfg.adc.multi.button_num)) {
    for (unsigned i = 0; i < buttons->num_buttons; ++i) {
      const char *label = ai ? "AI" : cfg->sub_cfg.adc.multi.button_labels[i];
      if (!label || !buttons->button_handles[i])
        continue;
      for (auto &key : keys) {
        if (!strcmp(label, key.label) && !key.handle) {
          key.handle = buttons->button_handles[i];
          found = true;
        }
      }
    }
  }
  if (!found) {
    ESP_LOGW(TAG, "No usable keys on %s", name);
    esp_board_manager_deinit_device_by_name(name);
  }
  return found;
}
} // namespace

void controls_init() {
  if (presses)
    return;
  void *cursor = nullptr;
  const char *name = nullptr;
  bool found = false;
  while (esp_board_device_iterate_name_by_type(ESP_BOARD_DEVICE_TYPE_BUTTON,
                                               &cursor, &name) == ESP_OK) {
    const auto *desc = static_cast<const esp_board_device_desc_t *>(cursor);
    const bool ai = !strcmp(name, "ai_button");
    if (!desc->init_skip &&
        (ai || !strcmp(name, ESP_BOARD_DEVICE_NAME_ADC_BUTTON_GROUP)))
      found |= discover(name, ai);
  }
  if (!found)
    return;
  presses = xQueueCreate(8, sizeof(Press));
  const auto err = presses ? bind_keys() : ESP_ERR_NO_MEM;
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "Cannot bind keys: %s", esp_err_to_name(err));
    return;
  }
  for (const auto &key : keys) {
    if (!key.handle)
      continue;
    if (key.result != ESP_OK) {
      ESP_LOGW(TAG, "Cannot bind %s: %s", key.label,
               esp_err_to_name(key.result));
      continue;
    }
    if (names[0])
      strlcat(names, ",", sizeof(names));
    strlcat(names, key.label, sizeof(names));
  }
  ESP_LOGI(TAG, "Keys: %s", names);
}

Action next_action(uint64_t resumed) {
  Press press;
  while (presses && xQueueReceive(presses, &press, 0) == pdTRUE) {
    if (!press.time.fresh(esp_timer_get_time() / 1000, resumed))
      continue;
    ++press.key->count;
    ESP_LOGI(TAG, "Pressed %s", press.key->label);
    return press.key->action;
  }
  return Action::None;
}

const char *control_names() { return names; }

void log_controls() {
  for (const auto &key : keys)
    if (key.result == ESP_OK)
      ESP_LOGI(TAG, "key=%s presses=%u", key.label, key.count);
}
} // namespace board
#else
namespace board {
void controls_init() {}
Action next_action(uint64_t) { return Action::None; }
const char *control_names() { return ""; }
void log_controls() {}
} // namespace board
#endif

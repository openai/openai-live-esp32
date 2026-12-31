#include "Storage.hpp"
#include "Controls.hpp"
#include "Touch.hpp"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <atomic>

namespace board {
namespace {
constexpr char TAG[] = "BmgrSettings";
constexpr char ns[] = "live_bmgr";
constexpr char account[] = "account_v1";
std::atomic<Input> preference{Input::Auto};

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
constexpr auto write_mode = NVS_READWRITE_PURGE;
#else
constexpr auto write_mode = NVS_READWRITE;
#endif

template <typename F> esp_err_t write(F update) {
  nvs_handle_t h;
  auto err = nvs_open(ns, write_mode, &h);
  if (err != ESP_OK)
    return err;
  err = update(h);
  if (err == ESP_OK)
    err = nvs_commit(h);
  nvs_close(h);
  return err;
}
} // namespace

CallInputs call_inputs() {
  const char *keys = control_names();
  const char *key = std::strstr(keys, "AI")    ? "AI"
                    : std::strstr(keys, "SET") ? "SET"
                                               : nullptr;
  return {preference.load(), has_touch(), key};
}

esp_err_t select_input(Input requested) {
  auto inputs = call_inputs();
  inputs.preference = requested;
  if (!inputs.available())
    return ESP_ERR_NOT_SUPPORTED;
  auto err = write([&](nvs_handle_t h) {
    return nvs_set_u8(h, "input", static_cast<uint8_t>(requested));
  });
  if (err == ESP_OK)
    preference = requested;
  return err;
}

esp_err_t save_credentials(const Credentials &data) {
  if (!data.valid())
    return ESP_ERR_INVALID_ARG;
  return write([&](nvs_handle_t h) {
    return nvs_set_blob(h, account, &data, sizeof(data));
  });
}

esp_err_t forget_credentials() {
  return write([](nvs_handle_t h) {
    auto err = nvs_erase_key(h, account);
    return err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
  });
}

esp_err_t load_settings(Credentials &out) {
  // Never erase the shared NVS partition to recover an initialization error.
  auto err = nvs_flash_init();
  if (err != ESP_OK)
    return err;
  nvs_handle_t h;
  err = nvs_open(ns, NVS_READONLY, &h);
  if (err != ESP_OK)
    return err;
  uint8_t value = 0;
  if (nvs_get_u8(h, "input", &value) == ESP_OK &&
      value <= static_cast<uint8_t>(Input::Button))
    preference = static_cast<Input>(value);
  size_t size = sizeof(out);
  err = nvs_get_blob(h, account, &out, &size);
  nvs_close(h);
  if (err == ESP_OK && (size != sizeof(out) || !out.valid())) {
    ESP_LOGW(TAG, "Invalid saved profile. Use live setup save");
    return ESP_ERR_INVALID_SIZE;
  }
  return err;
}
} // namespace board

#include "Audio.hpp"
#include "Display.hpp"
#include "PowerButton.hpp"
#include "StandaloneWifi.hpp"
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "live_voice_secrets.h"
#include "nvs_flash.h"
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sys/time.h>

namespace {
constexpr char TAG[] = "MZ33Live";
constexpr gpio_num_t power_key = GPIO_NUM_0;

// The 7014 can restore an old RTC value asynchronously. Before signaling,
// apply the build-time lower bound used by the other standalone examples.
void seed_time() {
  const auto *description = esp_app_get_description();
  char timestamp[64];
  snprintf(timestamp, sizeof(timestamp), "%s %s", description->date,
           description->time);
  struct tm built{};
  if (strptime(timestamp, "%b %d %Y %H:%M:%S", &built)) {
    const time_t lower_bound = mktime(&built);
    if (time(nullptr) < lower_bound) {
      timeval now{lower_bound, 0};
      settimeofday(&now, nullptr);
    }
  }
}

void command(const char *line) {
  esp_err_t result = ESP_OK;
  if (!strcmp(line, "live start")) {
    seed_time();
    result = board::wifi_ready() ? live_esp32_start() : ESP_ERR_INVALID_STATE;
  } else if (!strcmp(line, "live stop"))
    live_esp32_stop();
  else if (!strcmp(line, "live mute"))
    live_esp32_mute(true);
  else if (!strcmp(line, "live unmute"))
    live_esp32_mute(false);
  else if (!strcmp(line, "live audio-test"))
    result = live_esp32_audio_test();
  else if (!strcmp(line, "live status")) {
    live_esp32_status_t state{};
    live_esp32_status(&state);
    ESP_LOGI(TAG, "busy=%d active=%d muted=%d tx=%lu rx=%lu mic=%lu played=%lu",
             state.busy, state.active, state.muted,
             (unsigned long)state.sent_packets,
             (unsigned long)state.received_packets,
             (unsigned long)state.mic_peak,
             (unsigned long)state.played_samples);
    board::wifi_status();
  } else {
    ESP_LOGW(TAG, "Unknown command");
    return;
  }
  if (result != ESP_OK)
    ESP_LOGW(TAG, "Command failed: %s", esp_err_to_name(result));
}

const char *label(const live_esp32_status_t &state, bool online) {
  if (!state.busy)
    return online ? "Press power to start" : "Connecting to Wi-Fi";
  if (state.muted)
    return "Muted";
  if (state.active)
    return state.standby ? "Standby - speak" : "Live - power to stop";
  return state.status;
}
} // namespace

extern "C" void app_main() {
  ESP_ERROR_CHECK(nvs_flash_init());
  setenv("TZ", "UTC0", 1);
  tzset();
  gpio_config_t key{};
  key.pin_bit_mask = 1ULL << power_key;
  key.mode = GPIO_MODE_INPUT;
  key.pull_up_en = GPIO_PULLUP_ENABLE;
  ESP_ERROR_CHECK(gpio_config(&key));

  mz33::init_audio();
  mz33::init_display();
  static live_esp32_config_t config{};
  config.api_key = LIVE_API_KEY;
  config.model = LIVE_MODEL;
  config.responses_model = LIVE_RESPONSES_MODEL;
  config.instructions = "Reply briefly in the user's language. Delegate "
                        "questions when needed.";
  config.wake_on_speech = true;
  config.idle_timeout_s = 30;
  mz33::configure_audio(config);
  ESP_ERROR_CHECK(live_esp32_init(&config));
  board::wifi_init();

  usb_serial_jtag_driver_config_t usb = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb));
  ESP_LOGI(TAG, "Ready. Use the power key or USB live start/stop/status.");
  live_input::CommandLine<96> line;
  mz33::PowerButton button;
  static live_transcript_t transcript{};
  for (;;) {
    char input[64];
    int n = usb_serial_jtag_read_bytes(input, sizeof(input), pdMS_TO_TICKS(10));
    for (int i = 0; i < n; ++i) {
      if (const char *complete = line.feed(input[i]))
        command(complete);
    }
    live_esp32_status_t state{};
    live_esp32_status(&state);
    const bool online = board::wifi_ready();
    const auto action = button.update(live_input::action(state.busy, online),
                                      !gpio_get_level(power_key),
                                      uint32_t(esp_timer_get_time() / 1000));
    if (action == live_input::Action::Start)
      command("live start");
    else if (action == live_input::Action::Stop)
      command("live stop");
    if (transcript.revision != state.transcript_revision)
      live_esp32_transcripts(&transcript);
    mz33::update_display(label(state, online), transcript);
  }
}

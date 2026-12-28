#include "Audio.hpp"
#include "dev_audio_codec.h"
#include "driver/i2s_common.h"
#include "esp_board_manager.h"
#include "esp_board_manager_defs.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "periph_i2s.h"
#include <algorithm>
#include <cstring>
#include <mutex>

namespace board {
namespace {
constexpr char TAG[] = "BmgrAudio";
constexpr int RATE = 24000;
constexpr size_t CHUNK = RATE / 100; // 10 ms

// BMGR owns the devices and I2S channels for the firmware lifetime. Live
// starts its two workers after open and joins both before calling close.
dev_audio_codec_handles_t *dac = nullptr, *adc = nullptr;
i2s_chan_handle_t tx = nullptr, rx = nullptr;
bool dac_open = false, adc_open = false;
std::mutex codec_lock;
int volume_percent = 60;

// Preserve changes made while idle. The next open applies them to the codec.
esp_err_t apply_volume(int percent) {
  if (percent < 0 || percent > 100)
    return ESP_ERR_INVALID_ARG;
  if (dac_open &&
      esp_codec_dev_set_out_vol(dac->codec_dev, percent) != ESP_CODEC_DEV_OK)
    return ESP_FAIL;
  volume_percent = percent;
  ESP_LOGI(TAG, "volume=%d applied=%d", percent, dac_open);
  return ESP_OK;
}

const char *rx_name = nullptr;
float gain = 1;

// The two directions may share an APLL. Starting it at 16 kHz and then
// requesting 24 kHz on just one direction can leave the clock too slow.
// Set the initial bus rate before BMGR acquires either device.
esp_err_t prepare_bus(const char *name, const char *&peripheral) {
  void *raw = nullptr;
  auto err = esp_board_manager_get_device_config(name, &raw);
  if (err != ESP_OK)
    return err;
  const auto *codec = static_cast<const dev_audio_codec_config_t *>(raw);
  if (!codec || codec->data_if_type != DEV_AUDIO_CODEC_DATA_IF_TYPE_I2S ||
      !codec->i2s_cfg.name)
    return ESP_ERR_NOT_SUPPORTED;
  peripheral = codec->i2s_cfg.name;
  err = esp_board_manager_get_periph_config(peripheral, &raw);
  if (err != ESP_OK || !raw)
    return ESP_ERR_INVALID_STATE;
  auto bus = *static_cast<const periph_i2s_config_t *>(raw);
  if (bus.mode == I2S_COMM_MODE_STD) {
    bus.i2s_cfg.std.clk_cfg.sample_rate_hz = RATE;
  }
#if CONFIG_SOC_I2S_SUPPORTS_TDM
  else if (bus.mode == I2S_COMM_MODE_TDM) {
    bus.i2s_cfg.tdm.clk_cfg.sample_rate_hz = RATE;
  }
#endif
  else {
    ESP_LOGE(TAG, "%s requires STD or TDM I2S", name);
    return ESP_ERR_NOT_SUPPORTED;
  }
  return esp_board_periph_override_config(peripheral, &bus, sizeof(bus));
}

bool microphone_selected() {
  char label[64]{};
  if (esp_codec_dev_get_data_layout_label(adc->codec_dev, label,
                                          sizeof(label)) ||
      !label[0] || strchr(label, ',') || !strcmp(label, "RE") ||
      !strcmp(label, "NA")) {
    ESP_LOGE(TAG, "Expected a single microphone, got '%s'. Check ADC labels.",
             label);
    return false;
  }
  ESP_LOGI(TAG, "Microphone: %s", label);
  return true;
}

esp_err_t acquire(const char *name, const char *peripheral,
                  dev_audio_codec_handles_t *&device,
                  i2s_chan_handle_t &channel) {
  esp_err_t err = esp_board_manager_init_device_by_name(name);
  if (err != ESP_OK)
    return err;
  void *handle = nullptr;
  err = esp_board_manager_get_device_handle(name, &handle);
  if (err == ESP_OK) {
    device = static_cast<dev_audio_codec_handles_t *>(handle);
    if (!device || !device->codec_dev || !device->data_if)
      err = ESP_ERR_INVALID_STATE;
  }
  if (err == ESP_OK) {
    err = esp_board_manager_get_periph_handle(peripheral, &handle);
    if (err == ESP_OK && !handle)
      err = ESP_ERR_INVALID_STATE;
  }
  if (err != ESP_OK) {
    esp_board_manager_deinit_device_by_name(name);
    device = nullptr;
    return err;
  }
  channel = static_cast<i2s_chan_handle_t>(handle);
  return ESP_OK;
}

bool check_bus(const audio_codec_data_if_t *data, esp_codec_dev_type_t dir,
               esp_codec_dev_i2s_mode_t mode, unsigned slots, uint16_t mask) {
  esp_codec_dev_bus_info_t bus{};
  if (!data->get_bus_info ||
      data->get_bus_info(data, dir, &bus) != ESP_CODEC_DEV_OK)
    return false;
  ESP_LOGI(TAG, "%s %s %lu Hz, %u slots, %u bit, mask %#x",
           dir == ESP_CODEC_DEV_TYPE_IN ? "RX" : "TX",
           bus.mode == ESP_CODEC_DEV_I2S_MODE_STD_PHILIPS ? "STD" : "TDM",
           static_cast<unsigned long>(bus.sample_rate), bus.total_slot,
           bus.data_bit, bus.slot_mask);
  return bus.mode == mode && bus.sample_rate == RATE &&
         bus.total_slot == slots && bus.slot_bit == 16 && bus.data_bit == 16 &&
         bus.slot_mask == mask;
}
void close_codecs() {
  if (dac_open) {
    dac_open = esp_codec_dev_close(dac->codec_dev) != ESP_CODEC_DEV_OK;
    if (dac_open)
      ESP_LOGE(TAG, "DAC close failed");
  }
  if (adc_open) {
    adc_open = esp_codec_dev_close(adc->codec_dev) != ESP_CODEC_DEV_OK;
    if (adc_open)
      ESP_LOGE(TAG, "ADC close failed");
  }
}

} // namespace

int volume() {
  std::lock_guard lock(codec_lock);
  return volume_percent;
}

esp_err_t set_volume(int percent) {
  std::lock_guard lock(codec_lock);
  return apply_volume(percent);
}

esp_err_t step_volume(int delta) {
  std::lock_guard lock(codec_lock);
  return apply_volume(std::clamp(volume_percent + delta, 0, 100));
}

esp_err_t audio_init() {
  if (dac && adc)
    return ESP_OK;
  const char *tx_name = nullptr;
  esp_err_t err = prepare_bus(ESP_BOARD_DEVICE_NAME_AUDIO_DAC, tx_name);
  if (err == ESP_OK)
    err = prepare_bus(ESP_BOARD_DEVICE_NAME_AUDIO_ADC, rx_name);
  if (err != ESP_OK)
    return err;
  err = acquire(ESP_BOARD_DEVICE_NAME_AUDIO_DAC, tx_name, dac, tx);
  if (err != ESP_OK)
    return err;
  err = acquire(ESP_BOARD_DEVICE_NAME_AUDIO_ADC, rx_name, adc, rx);
  if (err != ESP_OK) {
    esp_board_manager_deinit_device_by_name(ESP_BOARD_DEVICE_NAME_AUDIO_DAC);
    dac = nullptr;
    tx = nullptr;
  }
  return err;
}

esp_err_t audio_open(void *) {
  std::lock_guard lock(codec_lock);
  if (!dac || !adc || dac_open || adc_open)
    return ESP_ERR_INVALID_STATE;

  // Use the original RX geometry on every open. The codec driver can change
  // the live I2S configuration when opening or closing the other direction.
  void *config = nullptr;
  esp_err_t err = esp_board_manager_get_periph_config(rx_name, &config);
  if (err != ESP_OK)
    return err;
  const auto *bus = static_cast<const periph_i2s_config_t *>(config);
  if (!bus || bus->direction != I2S_DIR_RX)
    return ESP_ERR_INVALID_STATE;
  esp_codec_dev_i2s_mode_t mode;
  unsigned slots = 2;
  if (bus->mode == I2S_COMM_MODE_STD) {
    mode = ESP_CODEC_DEV_I2S_MODE_STD_PHILIPS;
  }
#if CONFIG_SOC_I2S_SUPPORTS_TDM
  else if (bus->mode == I2S_COMM_MODE_TDM) {
    mode = ESP_CODEC_DEV_I2S_MODE_TDM_PHILIPS;
    slots = bus->i2s_cfg.tdm.slot_cfg.total_slot;
    if (slots != 2 && slots != 4)
      return ESP_ERR_NOT_SUPPORTED;
  }
#endif
  else {
    return ESP_ERR_NOT_SUPPORTED;
  }

  // Select only the first mic (FC or FL on the tested boards). Verify its
  // effective label after opening, keeping the reference out of Live input.
  esp_codec_dev_sample_info_t input{};
  input.sample_rate = RATE;
  input.bits_per_sample = 16;
  input.channel = slots;
  input.channel_mask = 0x01;
  input.mclk_multiple = 256;
  esp_codec_dev_sample_info_t output = input;
  output.channel = 2;
  output.channel_mask = 0x03; // L/R occupy the first slot of each WS half.
  const uint16_t tx_mask = slots == 4 ? 0x05 : 0x03;

  gain = 16.f;
  adc_open = esp_codec_dev_open(adc->codec_dev, &input) == ESP_CODEC_DEV_OK;
  if (!adc_open)
    return ESP_FAIL;
  dac_open = esp_codec_dev_open(dac->codec_dev, &output) == ESP_CODEC_DEV_OK;
  if (!dac_open || !microphone_selected() ||
      !check_bus(adc->data_if, ESP_CODEC_DEV_TYPE_IN, mode, slots, 0x01) ||
      !check_bus(dac->data_if, ESP_CODEC_DEV_TYPE_OUT, mode, slots, tx_mask) ||
      esp_codec_dev_set_in_gain(adc->codec_dev, 24) != ESP_CODEC_DEV_OK ||
      apply_volume(volume_percent) != ESP_OK) {
    close_codecs();
    return ESP_FAIL;
  }
  return ESP_OK;
}

void audio_close(void *) {
  std::lock_guard lock(codec_lock);
  close_codecs();
}

// Live requires a bounded return even during stop. The codec wrapper's
// default single I2S wait is already one second, so use BMGR's native
// channels for PCM, with short DMA waits and a deadline per callback.
esp_err_t audio_read(void *, int16_t *pcm, size_t samples) {
  if (!adc_open)
    return ESP_ERR_INVALID_STATE;
  const int64_t deadline = esp_timer_get_time() + 500000;
  int16_t *frame = pcm;
  const auto length = samples;
  while (samples) {
    if (esp_timer_get_time() >= deadline)
      return ESP_ERR_TIMEOUT;
    const size_t count = std::min(samples, CHUNK);
    const size_t bytes = count * sizeof(*pcm);
    size_t received = 0;
    esp_err_t err = i2s_channel_read(rx, pcm, bytes, &received, 100);
    if (err != ESP_OK || received != bytes)
      return err == ESP_OK ? ESP_FAIL : err;
    pcm += count;
    samples -= count;
  }

  // Bound the gain of quiet, distant speech. Reduce it immediately on loud
  // input, recover gradually across frames, and never amplify past 16x.
  int peak = 1;
  for (size_t i = 0; i < length; ++i)
    peak = std::max(peak, std::abs(int(frame[i])));
  const float limit = std::min(16.f, 24000.f / peak);
  gain = std::min(limit, gain + 0.25f);
  for (size_t i = 0; i < length; ++i)
    frame[i] = int16_t(frame[i] * gain);
  return ESP_OK;
}

esp_err_t audio_write(void *, const int16_t *pcm, size_t samples) {
  if (!dac_open)
    return ESP_ERR_INVALID_STATE;
  const int64_t deadline = esp_timer_get_time() + 500000;
  int16_t stereo[CHUNK * 2];
  while (samples) {
    if (esp_timer_get_time() >= deadline)
      return ESP_ERR_TIMEOUT;
    const size_t count = std::min(samples, CHUNK);
    for (size_t i = 0; i < count; ++i)
      stereo[2 * i] = stereo[2 * i + 1] = pcm[i];
    const size_t bytes = count * 2 * sizeof(*pcm);
    size_t written = 0;
    esp_err_t err = i2s_channel_write(tx, stereo, bytes, &written, 100);
    if (err != ESP_OK || written != bytes)
      return err == ESP_OK ? ESP_FAIL : err;
    pcm += count;
    samples -= count;
  }
  return ESP_OK;
}
} // namespace board

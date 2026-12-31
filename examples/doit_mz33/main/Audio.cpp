#include "Audio.hpp"
#include "AudioFormat.hpp"
#include "decoder/impl/esp_opus_dec.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "vb_adapter.h"
#include <algorithm>
#include <atomic>

namespace mz33 {
namespace {
constexpr size_t RATE = 24000;
constexpr size_t SPEAKER_CHUNK = RATE / 100; // 10 ms at the SDK rate.
struct Packet {
  unsigned capture;
  uint16_t size;
  uint8_t data[CONFIG_VB_AUDIO_INPUT_FRAME_LEN];
};
struct SpeakerFrame {
  unsigned session;
  uint16_t count;
  int16_t pcm[SPEAKER_CHUNK * 2 / 3];
};

QueueHandle_t mic, speaker;
// Odd while active. Muting the microphone must not invalidate speaker data.
std::atomic<unsigned> session{0}, capture{0};
void *decoder;
int16_t decoded[RATE * 120 / 1000];
size_t offset, available;
TickType_t next_capture;
SpeakerPcm filter;

void receive(void *) {
  // The 7014 streams continuously. Its driver has no RX flush operation,
  // so drain it locally and never forward a packet spanning a call boundary.
  Packet packet;
  for (;;) {
    packet.capture = capture.load();
    packet.size = vb_audio_read(packet.data, sizeof(packet.data));
    if (packet.size && (packet.capture & 1) && packet.capture == capture.load())
      xQueueSend(mic, &packet, 0);
  }
}

void transmit(void *) {
  // Only this worker can block in the vendor's unbounded TX enqueue. Pace it
  // at the PCM rate: the vendor UART task itself sends 10 ms every 8 ms.
  SpeakerFrame frame;
  TickType_t last = xTaskGetTickCount();
  unsigned remainder = 0;
  for (;;) {
    xQueueReceive(speaker, &frame, portMAX_DELAY);
    if (frame.session != session.load())
      continue;
    vb_audio_write(reinterpret_cast<uint8_t *>(frame.pcm),
                   frame.count * sizeof(int16_t));
    // A 2.5 ms frame needs alternating 2/3 tick delays at 1 kHz.
    remainder += frame.count * configTICK_RATE_HZ;
    const TickType_t period = remainder / 16000;
    remainder %= 16000;
    if (xTaskGetTickCount() - last > period)
      last = xTaskGetTickCount();
    vTaskDelayUntil(&last, period);
  }
}

esp_err_t open(void *) {
  esp_opus_dec_cfg_t cfg = ESP_OPUS_DEC_CONFIG_DEFAULT();
  cfg.sample_rate = RATE;
  cfg.channel = ESP_AUDIO_MONO;
  if (esp_opus_dec_open(&cfg, sizeof(cfg), &decoder) != ESP_AUDIO_ERR_OK)
    return ESP_FAIL;
  vb_api_mic_mode(VB_MIC_MODE_AEC, 16);
  vb_audio_set_volume(25);
  vb_audio_enable_output(true);
  next_capture = 0;
  filter = {};
  ++session;
  return ESP_OK;
}

void stop_capture() {
  if (capture.load() & 1) {
    ++capture;
    xQueueReset(mic);
    available = 0;
    esp_opus_dec_reset(decoder);
  }
}

void close(void *) {
  if (!(session.load() & 1))
    return;
  ++session;
  vb_audio_enable_output(false);
  stop_capture();
  xQueueReset(speaker);
  esp_opus_dec_close(decoder);
  decoder = nullptr;
}

esp_err_t read(void *, int16_t *pcm, size_t samples) {
  const TickType_t period = pdMS_TO_TICKS(samples * 1000 / RATE);
  const auto now = xTaskGetTickCount();
  if (!next_capture || now - next_capture > period)
    next_capture = now;
  vTaskDelayUntil(&next_capture, period);

  // The SDK silences the outgoing frame, but unread Opus packets and a
  // decoded tail from the muted interval must not survive until unmute.
  live_esp32_status_t state{};
  live_esp32_status(&state);
  if (state.muted) {
    stop_capture();
    std::fill_n(pcm, samples, 0);
    return ESP_OK;
  }
  if (!(capture.load() & 1))
    ++capture;
  while (samples) {
    if (!available) {
      Packet packet;
      if (!xQueueReceive(mic, &packet, 0) || packet.capture != capture.load()) {
        std::fill_n(pcm, samples, 0);
        break;
      }
      esp_audio_dec_in_raw_t in{};
      in.buffer = packet.data;
      in.len = packet.size;
      in.frame_recover = ESP_AUDIO_DEC_RECOVERY_NONE;
      esp_audio_dec_out_frame_t out{};
      out.buffer = reinterpret_cast<uint8_t *>(decoded);
      out.len = sizeof(decoded);
      esp_audio_dec_info_t info{};
      if (esp_opus_dec_decode(decoder, &in, &out, &info) != ESP_AUDIO_ERR_OK ||
          !out.decoded_size || out.decoded_size > sizeof(decoded) ||
          out.decoded_size % sizeof(int16_t))
        return ESP_FAIL;
      available = out.decoded_size / sizeof(int16_t);
      offset = 0;
    }
    // Keep the tail when the 7014 packet spans multiple Live callbacks.
    const size_t take = std::min(available, samples);
    std::copy_n(decoded + offset, take, pcm);
    offset += take;
    available -= take;
    pcm += take;
    samples -= take;
  }
  return ESP_OK;
}

esp_err_t write(void *, const int16_t *pcm, size_t samples) {
  if (samples % 3)
    return ESP_ERR_INVALID_SIZE;
  // A single priming write can include a full 300 ms reserve plus a 120 ms
  // packet. Bound total backpressure, including when the UART stalls.
  TimeOut_t timeout;
  vTaskSetTimeOutState(&timeout);
  TickType_t remaining = pdMS_TO_TICKS(600);
  SpeakerFrame frame{};
  frame.session = session.load();
  while (samples) {
    const size_t take = std::min(samples, SPEAKER_CHUNK);
    filter.convert(pcm, take, frame.pcm);
    frame.count = take * 2 / 3;
    if (xTaskCheckForTimeOut(&timeout, &remaining) ||
        !xQueueSend(speaker, &frame, remaining))
      return ESP_ERR_TIMEOUT;
    pcm += take;
    samples -= take;
  }
  return ESP_OK;
}
} // namespace

void init_audio() {
  mic = xQueueCreate(4, sizeof(Packet));
  speaker = xQueueCreate(12, sizeof(SpeakerFrame));
  ESP_ERROR_CHECK(mic && speaker ? ESP_OK : ESP_ERR_NO_MEM);
  // Pin numbers from the 7014's perspective are reversed at the ESP32.
  vb_adapter_init(GPIO_NUM_18, GPIO_NUM_17, nullptr, nullptr);
  vb_audio_enable_input(true);
  ESP_ERROR_CHECK(xTaskCreate(receive, "mz33_rx", 3072, nullptr, 8, nullptr) ==
                          pdPASS
                      ? ESP_OK
                      : ESP_ERR_NO_MEM);
  ESP_ERROR_CHECK(xTaskCreate(transmit, "mz33_tx", 3072, nullptr, 8, nullptr) ==
                          pdPASS
                      ? ESP_OK
                      : ESP_ERR_NO_MEM);
}

void configure_audio(live_esp32_config_t &config) {
  config.audio_open = open;
  config.audio_close = close;
  config.read = read;
  config.write = write;
}
} // namespace mz33

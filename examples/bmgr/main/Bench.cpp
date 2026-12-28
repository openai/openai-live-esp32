#include "Bench.hpp"
#include "Audio.hpp"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <algorithm>
#include <cmath>

namespace board {
namespace {
constexpr int frames = 250, count = 480;
constexpr float phase(float freq) { return 6.283185307f * freq / 24000; }
struct Output {
  TaskHandle_t waiter;
  int sent;
  esp_err_t err;
};

void play(void *data) {
  auto &out = *static_cast<Output *>(data);
  int16_t pcm[count];
  for (int f = 0; f < frames; ++f) {
    for (int i = 0; i < count; ++i) {
      const int n = (f - 25) * count + i;
      float ramp = std::min(1.f, std::min(n, 23999 - n) / 240.f);
      pcm[i] =
          n >= 0 && n < 24000 ? int16_t(4000 * ramp * sinf(phase(997) * n)) : 0;
    }
    out.err = audio_write(nullptr, pcm, count);
    if (out.err != ESP_OK)
      break;
    ++out.sent;
  }
  xTaskNotifyGive(out.waiter);
  vTaskDelete(nullptr);
}
} // namespace

// Two concurrent Live-size streams. A separate loudspeaker can inject
// 1531 Hz during the last 3 seconds. Only spectral levels leave the board.
esp_err_t duplex_test() {
  auto err = audio_open(nullptr);
  if (err != ESP_OK)
    return err;
  Output output{xTaskGetCurrentTaskHandle(), 0, ESP_OK};
  int16_t pcm[count];
  float cosine[count], sine[count];
  for (int k = 0; k < count; ++k) {
    cosine[k] = cosf(phase(1531) * k);
    sine[k] = sinf(phase(1531) * k);
  }
  ESP_LOGI("Duplex", "begin");
  int64_t start = esp_timer_get_time();
  if (xTaskCreate(play, "bench_tx", 6144, &output, 5, nullptr) != pdPASS) {
    audio_close(nullptr);
    return ESP_ERR_NO_MEM;
  }
  int received = 0;
  float baseline = 0, blocks[30]{};
  for (int f = 0; f < frames; ++f) {
    err = audio_read(nullptr, pcm, count);
    if (err != ESP_OK)
      break;
    ++received;
    float x = 0, y = 0;
    for (int k = 0; k < count; ++k) {
      x += pcm[k] * cosine[k];
      y += pcm[k] * sine[k];
    }
    float energy = 2 * (x * x + y * y) / (count * count);
    if (f >= 5 && f < 20)
      baseline += energy / 15;
    if (f >= 100)
      blocks[(f - 100) / 5] += energy / 5;
  }
  ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
  const int ms = int((esp_timer_get_time() - start) / 1000);
  audio_close(nullptr);
  int hits = 0;
  float peak = 0;
  for (float energy : blocks) {
    peak = std::max(peak, energy);
    if (energy > std::max(16.f * baseline, 100.f))
      ++hits;
  }
  ESP_LOGI("Duplex", "tx=%d rx=%d ms=%d 1531Hz quiet=%.2f peak=%.2f blocks=%d",
           output.sent, received, ms, sqrtf(baseline), sqrtf(peak), hits);
  return err != ESP_OK ? err : output.err;
}
} // namespace board

#pragma once

#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

namespace board {
// Initialize BMGR once. Live opens/closes streams on each session and test.
esp_err_t audio_init();
int volume();
esp_err_t set_volume(int percent);
esp_err_t step_volume(int delta);
esp_err_t audio_open(void *);
void audio_close(void *);
esp_err_t audio_read(void *, int16_t *pcm, size_t samples);
esp_err_t audio_write(void *, const int16_t *pcm, size_t samples);
} // namespace board

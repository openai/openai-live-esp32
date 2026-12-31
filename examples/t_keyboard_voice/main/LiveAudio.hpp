#pragma once

#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

namespace t_keyboard_live {
esp_err_t audio_open(void *context);
void audio_close(void *context);
esp_err_t audio_read(void *context, int16_t *pcm, size_t samples);
esp_err_t audio_write(void *context, const int16_t *pcm, size_t samples);
uint32_t audio_starvations(void *context);
void set_microphone_gain(uint8_t percent);
void set_speaker_volume(uint8_t percent);
uint8_t microphone_gain();
uint8_t speaker_volume();
}

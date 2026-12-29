// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LIVE_BOUFFALO_OPUS_MAX 1275
#define LIVE_BOUFFALO_SAMPLE_RATE 16000
#define LIVE_BOUFFALO_FRAME_SAMPLES (LIVE_BOUFFALO_SAMPLE_RATE / 50)

int live_audio_open(void);
int live_audio_close(void);
void live_audio_discard_capture(void);
void live_audio_receive(const uint8_t *data, size_t size, uint32_t ssrc,
                        uint32_t timestamp);
int live_audio_encode(uint8_t packet[LIVE_BOUFFALO_OPUS_MAX]);
void live_audio_play(void);
int live_audio_clear(void);
void live_audio_report(void);
void live_audio_test(void);

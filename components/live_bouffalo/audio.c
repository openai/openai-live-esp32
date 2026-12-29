// SPDX-License-Identifier: Apache-2.0
#include "audio.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "audio_pcm.h"
#include "opus/opus.h"
#include "queue.h"
#include "speex/speex_echo.h"
#include "task.h"

enum {
  RX_PACKETS = 48,
  RX_LIMIT_MS = 960,
  PLAY_RESERVE_MS = 320,
  PCM_TARGET_PERIODS = 6,
  OPUS_RTP_CLOCK = 48000,
  MAX_CONCEAL_MS = 120,
};
#define DECODE_SAMPLES (LIVE_BOUFFALO_SAMPLE_RATE * 120 / 1000)
#define PLAY_RESERVE_SAMPLES                                                   \
  (LIVE_BOUFFALO_SAMPLE_RATE * PLAY_RESERVE_MS / 1000)
#define RX_LIMIT_SAMPLES (LIVE_BOUFFALO_SAMPLE_RATE * RX_LIMIT_MS / 1000)
#define RTP_TICKS_PER_SAMPLE (OPUS_RTP_CLOCK / LIVE_BOUFFALO_SAMPLE_RATE)

typedef struct {
  int16_t mic[LIVE_BOUFFALO_FRAME_SAMPLES];
  int16_t ref[LIVE_BOUFFALO_FRAME_SAMPLES];
  uint32_t sequence;
  bool discontinuity;
} capture_frame_t;

typedef struct {
  uint32_t timestamp;
  uint16_t size, samples;
  uint8_t data[LIVE_BOUFFALO_OPUS_MAX];
} packet_t;

static QueueHandle_t capture_queue;
static packet_t *receive_packets;
static audio_pcm_handle_t capture, playback;
static OpusEncoder *encoder;
static OpusDecoder *decoder;
static SpeexEchoState *echo;
static uint32_t last_sequence;
static bool have_sequence, playing;
static uint32_t stream_ssrc, next_timestamp;
static bool have_stream, have_timestamp;
static int16_t decoded[DECODE_SAMPLES];
static size_t decoded_bytes, written;
static unsigned queued_samples, dropped_packets, played_packets, starvations;
static unsigned late_packets, concealed_samples;
static TickType_t first_packet_tick, last_packet_tick, max_packet_gap;

static bool timestamp_before(uint32_t a, uint32_t b) {
  return b - a != 0 && b - a <= INT32_MAX;
}

static void on_capture(const int16_t *pcm, const audio_pcm_frame_info_t *info,
                       void *context) {
  (void)context;
  if (info->samples_per_channel != LIVE_BOUFFALO_FRAME_SAMPLES ||
      !info->channels || info->channels > 32 || !info->layout.ref_mask) {
    return;
  }
  capture_frame_t frame;
  frame.sequence = info->sequence;
  frame.discontinuity = (info->flags & AUDIO_PCM_FRAME_DISCONTINUITY) != 0;
  const uint32_t mic_mask = info->layout.mic_mask & ~info->muted_mic_mask;
  const uint32_t ref_mask = info->layout.ref_mask;
  const int mic_count = __builtin_popcount(mic_mask);
  const int ref_count = __builtin_popcount(ref_mask);
  for (size_t i = 0; i < LIVE_BOUFFALO_FRAME_SAMPLES;
       ++i, pcm += info->channels) {
    int32_t mic = 0, ref = 0;
    for (unsigned ch = 0; ch < info->channels; ++ch) {
      const uint32_t bit = UINT32_C(1) << ch;
      if (mic_mask & bit)
        mic += pcm[ch];
      if (ref_mask & bit)
        ref += pcm[ch];
    }
    frame.mic[i] = mic_count ? mic / mic_count : 0;
    frame.ref[i] = ref / ref_count;
  }
  xQueueSend(capture_queue, &frame, 0);
}

static int close_stream(audio_pcm_handle_t *stream) {
  if (!*stream) {
    return 0;
  }
  int result = audio_pcm_close(*stream, 1000);
  if (!result) {
    *stream = NULL;
  }
  return result;
}

int live_audio_close(void) {
  int cap_result = close_stream(&capture);
  int play_result = close_stream(&playback);
  if (cap_result || play_result) {
    // A timed-out close leaves the stream and its callback context live.
    return cap_result ? cap_result : play_result;
  }
  if (capture_queue)
    vQueueDelete(capture_queue);
  free(receive_packets);
  if (encoder)
    opus_encoder_destroy(encoder);
  if (decoder)
    opus_decoder_destroy(decoder);
  if (echo)
    speex_echo_state_destroy(echo);
  capture_queue = NULL;
  receive_packets = NULL;
  encoder = NULL;
  decoder = NULL;
  echo = NULL;
  have_sequence = playing = false;
  have_stream = have_timestamp = false;
  decoded_bytes = written = 0;
  queued_samples = 0;
  return 0;
}

int live_audio_open(void) {
  int result = live_audio_close();
  if (result) {
    return result;
  }
  const audio_pcm_hw_cfg_t hardware = {
      .i2s_dev_name = "i2s0",
      .i2c_dev_name = "i2c0",
      .playback_backend = WAVE_PLAYER_BACKEND_I2S_CODEC,
      .capture_backend = WAVE_PLAYER_BACKEND_I2S_CODEC,
      .required_ext_codec_type = LIVE_AUDIO_CODEC,
      .playback_task_priority = 8,
      .capture_task_priority = 8,
      .capture_layout = {.mic_mask = CONFIG_BOARD_AUDIO_CAPTURE_MIC_MASK,
                         .ref_mask = CONFIG_BOARD_AUDIO_CAPTURE_REF_MASK},
  };
  result = audio_pcm_init(&hardware);
  if (result && result != -EALREADY) {
    return result;
  }
  audio_pcm_caps_t caps;
  result = audio_pcm_get_caps(&caps);
  if (result) {
    return result;
  }
  if (!caps.capture_supported || !caps.playback_supported ||
      !caps.capture_channels || caps.capture_channels > 32 ||
      !caps.capture_layout.mic_mask || !caps.capture_layout.ref_mask ||
      caps.capture_layout.mic_mask != hardware.capture_layout.mic_mask ||
      caps.capture_layout.ref_mask != hardware.capture_layout.ref_mask) {
    return -ENOTSUP;
  }

  int sample_rate = LIVE_BOUFFALO_SAMPLE_RATE;
  capture_queue = xQueueCreate(3, sizeof(capture_frame_t));
  receive_packets = calloc(RX_PACKETS, sizeof(packet_t));
  encoder = opus_encoder_create(sample_rate, 1, OPUS_APPLICATION_VOIP, NULL);
  decoder = opus_decoder_create(sample_rate, 1, NULL);
  echo = speex_echo_state_init(LIVE_BOUFFALO_FRAME_SAMPLES, sample_rate / 10);
  if (!capture_queue || !receive_packets || !encoder || !decoder || !echo) {
    result = -ENOMEM;
    goto failure;
  }
  opus_encoder_ctl(encoder, OPUS_SET_BITRATE(24000));
  opus_encoder_ctl(encoder, OPUS_SET_COMPLEXITY(2));
  speex_echo_ctl(echo, SPEEX_ECHO_SET_SAMPLING_RATE, &sample_rate);
  dropped_packets = played_packets = starvations = 0;
  late_packets = concealed_samples = 0;
  last_packet_tick = max_packet_gap = 0;

  audio_pcm_config_t format = {
      .sample_rate_hz = LIVE_BOUFFALO_SAMPLE_RATE,
      .period_samples = LIVE_BOUFFALO_FRAME_SAMPLES,
      .channels = 1,
      .bits_per_sample = 16,
  };
  result = audio_pcm_set_speaker_volume(LIVE_SPEAKER_VOLUME);
  if (!result)
    result = audio_pcm_open(AUDIO_PCM_PLAYBACK, &format, &playback);
  format.channels = caps.capture_channels;
  if (!result)
    result = audio_pcm_open(AUDIO_PCM_CAPTURE, &format, &capture);
  if (!result)
    result = audio_pcm_set_capture_callback(capture, on_capture, NULL);
  if (!result) {
    printf("Live audio ready: %u Hz, slots=%u, MIC=0x%02lx, REF=0x%02lx\r\n",
           LIVE_BOUFFALO_SAMPLE_RATE, caps.capture_channels,
           (unsigned long)caps.capture_layout.mic_mask,
           (unsigned long)caps.capture_layout.ref_mask);
    return 0;
  }
failure:
  live_audio_close();
  return result;
}

void live_audio_discard_capture(void) {
  xQueueReset(capture_queue);
}

void live_audio_receive(const uint8_t *data, size_t size, uint32_t ssrc,
                        uint32_t timestamp) {
  if (!data || !size || size > LIVE_BOUFFALO_OPUS_MAX) {
    ++dropped_packets;
    return;
  }
  int samples =
      opus_packet_get_nb_samples(data, size, LIVE_BOUFFALO_SAMPLE_RATE);
  if (samples <= 0 || samples > DECODE_SAMPLES) {
    ++dropped_packets;
    return;
  }
  if (have_stream && stream_ssrc != ssrc && live_audio_clear() != 0) {
    ++dropped_packets;
    return;
  }
  have_stream = true;
  stream_ssrc = ssrc;

  TickType_t now = xTaskGetTickCount();
  TickType_t gap = now - last_packet_tick;
  if (last_packet_tick && gap > max_packet_gap)
    max_packet_gap = gap;
  last_packet_tick = now;

  if (have_timestamp && timestamp_before(timestamp, next_timestamp)) {
    ++late_packets;
    return;
  }
  packet_t *slot = NULL;
  for (size_t i = 0; i < RX_PACKETS; ++i) {
    packet_t *packet = &receive_packets[i];
    if (!packet->size && !slot)
      slot = packet;
    if (packet->size && packet->timestamp == timestamp)
      return;
  }
  if (!slot || queued_samples + samples > RX_LIMIT_SAMPLES) {
    ++dropped_packets;
    return;
  }
  if (!queued_samples)
    first_packet_tick = now;
  slot->timestamp = timestamp;
  slot->size = size;
  slot->samples = samples;
  memcpy(slot->data, data, size);
  queued_samples += samples;
}

int live_audio_encode(uint8_t packet[LIVE_BOUFFALO_OPUS_MAX]) {
  capture_frame_t frame;
  if (xQueueReceive(capture_queue, &frame, 0) != pdPASS) {
    return 0;
  }
  if (frame.discontinuity ||
      (have_sequence && frame.sequence != last_sequence + 1)) {
    speex_echo_state_reset(echo);
  }
  have_sequence = true;
  last_sequence = frame.sequence;
  int16_t clean[LIVE_BOUFFALO_FRAME_SAMPLES];
  speex_echo_cancellation(echo, frame.mic, frame.ref, clean);
  return opus_encode(encoder, clean, LIVE_BOUFFALO_FRAME_SAMPLES, packet,
                     LIVE_BOUFFALO_OPUS_MAX);
}

static int decode_next_packet(void) {
  packet_t *next = NULL;
  for (size_t i = 0; i < RX_PACKETS; ++i) {
    packet_t *packet = &receive_packets[i];
    if (packet->size &&
        (!next || timestamp_before(packet->timestamp, next->timestamp)))
      next = packet;
  }
  if (!next)
    return 0;
  if (have_timestamp && timestamp_before(next->timestamp, next_timestamp)) {
    queued_samples -= next->samples;
    next->size = 0;
    ++late_packets;
    return 0;
  }

  if (have_timestamp && next->timestamp != next_timestamp) {
    uint32_t gap = next->timestamp - next_timestamp;
    // Opus PLC requires frame lengths in multiples of 2.5 ms.
    if (gap <= OPUS_RTP_CLOCK * MAX_CONCEAL_MS / 1000 &&
        gap % (OPUS_RTP_CLOCK / 400) == 0) {
      int samples = gap / RTP_TICKS_PER_SAMPLE;
      if (samples > LIVE_BOUFFALO_FRAME_SAMPLES)
        samples = LIVE_BOUFFALO_FRAME_SAMPLES;
      int count = opus_decode(decoder, NULL, 0, decoded, samples, 0);
      if (count > 0) {
        next_timestamp += count * RTP_TICKS_PER_SAMPLE;
        concealed_samples += count;
        return count;
      }
    }
    opus_decoder_ctl(decoder, OPUS_RESET_STATE);
  }
  int count =
      opus_decode(decoder, next->data, next->size, decoded, DECODE_SAMPLES, 0);
  queued_samples -= next->samples;
  next->size = 0;
  if (count <= 0) {
    ++dropped_packets;
    return 0;
  }
  next_timestamp = next->timestamp + count * RTP_TICKS_PER_SAMPLE;
  have_timestamp = true;
  ++played_packets;
  return count;
}

void live_audio_play(void) {
  if (written == decoded_bytes) {
    size_t buffered = audio_pcm_buffered_bytes(playback);
    if (!queued_samples) {
      if (playing && !buffered) {
        playing = false;
        ++starvations;
      }
      return;
    }
    // Start short replies after the deadline even if the queue is below target.
    if (!playing && queued_samples < PLAY_RESERVE_SAMPLES &&
        xTaskGetTickCount() - first_packet_tick <
            pdMS_TO_TICKS(PLAY_RESERVE_MS)) {
      return;
    }
    if (buffered >=
        LIVE_BOUFFALO_FRAME_SAMPLES * sizeof(int16_t) * PCM_TARGET_PERIODS)
      return;
    int count = decode_next_packet();
    if (!count)
      return;
    playing = true;
    written = 0;
    decoded_bytes = count * sizeof(int16_t);
  }
  int count = audio_pcm_write(playback, (const uint8_t *)decoded + written,
                              decoded_bytes - written);
  if (count > 0) {
    written += count;
  } else if (count < 0 && count != -EAGAIN) {
    ++dropped_packets;
    written = decoded_bytes;
  }
}

int live_audio_clear(void) {
  int result = audio_pcm_flush(playback);
  if (result)
    return result;
  for (size_t i = 0; i < RX_PACKETS; ++i)
    receive_packets[i].size = 0;
  queued_samples = 0;
  last_packet_tick = 0;
  opus_decoder_ctl(decoder, OPUS_RESET_STATE);
  playing = false;
  have_stream = have_timestamp = false;
  written = decoded_bytes = 0;
  return 0;
}

void live_audio_report(void) {
  printf("Live playout: played=%u dropped=%u late=%u concealed_ms=%u "
         "starvations=%u max_rx_gap_ms=%lu\r\n",
         played_packets, dropped_packets, late_packets,
         concealed_samples / (LIVE_BOUFFALO_SAMPLE_RATE / 1000), starvations,
         (unsigned long)max_packet_gap * portTICK_PERIOD_MS);
}

void live_audio_test(void) {
  int result = live_audio_open();
  if (result) {
    printf("Live audio open failed: %d\r\n", result);
    return;
  }
  unsigned captured = 0;
  TickType_t start = xTaskGetTickCount();
  while (xTaskGetTickCount() - start < pdMS_TO_TICKS(3000)) {
    uint8_t packet[LIVE_BOUFFALO_OPUS_MAX];
    int count = live_audio_encode(packet);
    if (count > 0) {
      live_audio_receive(packet, count, 0, captured * (OPUS_RTP_CLOCK / 50));
      ++captured;
    }
    live_audio_play();
    vTaskDelay(1);
  }
  TickType_t tail = xTaskGetTickCount();
  while ((queued_samples || written != decoded_bytes) &&
         xTaskGetTickCount() - tail < pdMS_TO_TICKS(1000)) {
    live_audio_play();
    vTaskDelay(1);
  }
  int drained = audio_pcm_drain(playback, 1000);
  if (captured >= 140 && played_packets == captured && !queued_samples &&
      written == decoded_bytes && dropped_packets == 0 && !drained) {
    printf("Live audio test PASS: captured=%u played=%u dropped=%u\r\n",
           captured, played_packets, dropped_packets);
  } else {
    printf(
        "Live audio test FAIL: captured=%u played=%u dropped=%u drain=%d\r\n",
        captured, played_packets, dropped_packets, drained);
  }
  result = live_audio_close();
  if (result) {
    printf("Live audio close failed: %d\r\n", result);
  }
}

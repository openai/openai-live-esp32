// SPDX-License-Identifier: Apache-2.0
#ifndef LIVE_BOUFFALO_H
#define LIVE_BOUFFALO_H

#include <stdbool.h>
#include <stdint.h>

#define LIVE_BOUFFALO_TRANSCRIPT_BYTES 512

typedef enum {
  LIVE_BOUFFALO_IDLE,
  LIVE_BOUFFALO_CONNECTING,
  LIVE_BOUFFALO_ACTIVE,
  LIVE_BOUFFALO_CLOSING,
  LIVE_BOUFFALO_FAILED,
} live_bouffalo_phase_t;

typedef struct {
  live_bouffalo_phase_t phase;
  bool network_ready;
  bool busy;
  uint32_t revision;
  char input[LIVE_BOUFFALO_TRANSCRIPT_BYTES];
  char output[LIVE_BOUFFALO_TRANSCRIPT_BYTES];
} live_bouffalo_status_t;

int live_bouffalo_init(void);
bool live_bouffalo_start(void);
void live_bouffalo_stop(void);
void live_bouffalo_status(live_bouffalo_status_t *status);

/* Optional board peripheral access on the same bus as the SDK audio codec.
 * Access from a UI task is nonblocking while PCM control owns the bus. */
bool live_bouffalo_try_lock_codec_bus(void);
void live_bouffalo_unlock_codec_bus(void);

#endif

// SPDX-License-Identifier: Apache-2.0
#include "live_bouffalo.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "FreeRTOS.h"
#include "async_event.h"
#include "bflb_core.h"
#include "event_groups.h"
#include "mm.h"
#include "queue.h"
#include "semphr.h"
#include "shell.h"
#include "task.h"
#include "wifi_mgmr_ext.h"

#include "audio.h"
#include "cJSON.h"
#include "live.h"
#include "peer.h"
#include "private.h"
#include "signaling.h"

enum {
  NETWORK_READY = 1U << 0,
  STOP_REQUESTED = 1U << 1,
  START_REQUESTED = 1U << 2,
  TEST_REQUESTED = 1U << 3,
  BUSY = 1U << 4,
};
#define CHANNEL "oai-events"

static EventGroupHandle_t state;
static SemaphoreHandle_t command_lock, codec_bus;
static QueueHandle_t status_queue;
// Only the Live worker updates this after initialization.
static live_bouffalo_status_t status;

static void publish_status(void) {
  ++status.revision;
  xQueueOverwrite(status_queue, &status);
}

static void publish_phase(live_bouffalo_phase_t phase) {
  status.phase = phase;
  publish_status();
}

static void append_transcript(char *text, const char *delta) {
  const size_t capacity = LIVE_BOUFFALO_TRANSCRIPT_BYTES - 1;
  size_t added = strlen(delta);
  if (added > capacity) {
    delta += added - capacity;
    while ((*delta & 0xc0) == 0x80)
      ++delta;
    added = strlen(delta);
  }
  size_t used = strlen(text);
  if (used + added > capacity) {
    size_t skip = used + added - capacity;
    while ((text[skip] & 0xc0) == 0x80)
      ++skip;
    used -= skip;
    memmove(text, text + skip, used);
  }
  memcpy(text + used, delta, added + 1);
}

void live_bouffalo_status(live_bouffalo_status_t *snapshot) {
  xQueuePeek(status_queue, snapshot, 0);
  EventBits_t bits = xEventGroupGetBits(state);
  snapshot->network_ready = (bits & NETWORK_READY) != 0;
  snapshot->busy = (bits & BUSY) != 0;
}

bool live_bouffalo_try_lock_codec_bus(void) {
  return xSemaphoreTake(codec_bus, 0) == pdTRUE;
}

void live_bouffalo_unlock_codec_bus(void) {
  xSemaphoreGive(codec_bus);
}

typedef struct {
  PeerConnection *peer;
  live_session_t *session;
  uint16_t sid;
  bool channel_open;
  bool failed;
  bool audio_ready;
  unsigned tx, rx, tx_submit_errors;
} connection_t;

static bool cancelled(void) {
  EventBits_t bits = xEventGroupGetBits(state);
  return (bits & STOP_REQUESTED) || !(bits & NETWORK_READY);
}

static int send_event(void *context, const char *json, size_t length) {
  connection_t *call = context;
  if (!call->channel_open)
    return -1;
  int sent = peer_connection_datachannel_send_sid_typed(
      call->peer, json, length, call->sid, DATA_CHANNEL_STRING);
  return sent == (int)length ? 0 : -1;
}

static void handle_event(void *context, const char *type, const char *json,
                         size_t length) {
  connection_t *call = context;
  bool input_transcript = strcmp(type, "session.input_transcript.delta") == 0;
  if (input_transcript || !strcmp(type, "session.output_transcript.delta")) {
    cJSON *object = cJSON_ParseWithLength(json, length);
    const char *delta =
        cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(object, "delta"));
    if (delta) {
      append_transcript(input_transcript ? status.input : status.output, delta);
      publish_status();
      printf("Live %s: %.512s\r\n", type, delta);
    }
    cJSON_Delete(object);
    return;
  }
  if (!strcmp(type, "session.started")) {
    // Drop samples captured before the session started.
    if (call->audio_ready && status.phase == LIVE_BOUFFALO_CONNECTING)
      live_audio_discard_capture();
    publish_phase(LIVE_BOUFFALO_ACTIVE);
  } else if (!strcmp(type, "session.output_audio_buffer.cleared")) {
    // Flush playback before libpeer dispatches the next RTP packet.
    if (call->audio_ready && live_audio_clear() != 0) {
      printf("Live: could not clear playback\r\n");
      call->failed = true;
    }
  } else if (!strcmp(type, "error")) {
    call->failed = true;
  }
  printf("Live event: %.100s\r\n", type);
}

static void association_open(void *context) {
  connection_t *call = context;
  uint16_t sid = peer_connection_get_local_datachannel_sid(call->peer);
  if (peer_connection_create_datachannel_sid(call->peer, DATA_CHANNEL_RELIABLE,
                                             0, 0, CHANNEL, "", sid) < 0) {
    printf("Live: could not open data channel\r\n");
    call->failed = true;
  }
}

static void association_closed(void *context) {
  connection_t *call = context;
  call->channel_open = false;
  call->failed = true;
}

static void channel_open(uint16_t sid, const char *label, void *context) {
  connection_t *call = context;
  if (!call->channel_open && label && !strcmp(label, CHANNEL) &&
      sid == peer_connection_get_local_datachannel_sid(call->peer)) {
    call->channel_open = true;
    call->sid = sid;
    printf("Live data channel open\r\n");
  }
}

static void receive_event(char *message, size_t length, void *context,
                          uint16_t sid) {
  connection_t *call = context;
  if (!length)
    return;
  // A peer can send its first event before its DCEP ACK reaches us.
  channel_open(sid, peer_connection_lookup_sid_label(call->peer, sid), call);
  if (call->channel_open && sid == call->sid &&
      live_session_receive(call->session, message, length) != LIVE_OK) {
    printf("Live: invalid event\r\n");
    call->failed = true;
  }
}

static void receive_audio(uint8_t *packet, size_t size, void *context) {
  connection_t *call = context;
  if (call->audio_ready && live_session_state(call->session) == LIVE_ACTIVE &&
      !call->failed && !cancelled()) {
    PeerRtpPacketInfo info;
    if (peer_connection_get_audio_packet_info(call->peer, &info) == 0) {
      live_audio_receive(packet, size, info.ssrc, info.timestamp);
      ++call->rx;
    }
  }
}

static void peer_state(PeerConnectionState status, void *context) {
  connection_t *call = context;
  printf("Live WebRTC: %s\r\n", peer_connection_state_to_string(status));
  if (status == PEER_CONNECTION_FAILED ||
      status == PEER_CONNECTION_DISCONNECTED) {
    call->failed = true;
  }
}

static PeerConnection *create_peer(connection_t *call) {
  PeerConfiguration config = {
      .audio_codec = CODEC_OPUS,
      .datachannel = DATA_CHANNEL_STRING,
      .onaudiotrack = receive_audio,
      .user_data = call,
  };
  PeerConnection *peer = peer_connection_create(&config);
  if (peer) {
    // Send USE-CANDIDATE on one validated ICE pair, even with several relays.
    if (peer_connection_set_ice_direct_preference(peer, 0) != 0) {
      peer_connection_destroy(peer);
      return NULL;
    }
    peer_connection_oniceconnectionstatechange(peer, peer_state);
    peer_connection_ondatachannel(peer, receive_event, association_open,
                                  association_closed);
    peer_connection_ondatachannel_open(peer, channel_open);
  }
  return peer;
}

static int negotiate(connection_t *call) {
  char *offer = malloc(LIVE_MAX_JSON_BYTES + 1);
  char *answer = malloc(LIVE_MAX_JSON_BYTES + 1);
  char *sdp_answer = malloc(LIVE_MAX_SDP_BYTES + 1);
  int result = -1;
  const char *sdp_offer = peer_connection_create_offer(call->peer);
  if (!offer || !answer || !sdp_answer || !sdp_offer || cancelled())
    goto done;
  if (live_session_offer(call->session, sdp_offer, offer,
                         LIVE_MAX_JSON_BYTES + 1) != LIVE_OK) {
    printf("Live: could not serialize the SDP offer\r\n");
    goto done;
  }

  size_t length = 0;
  int status = live_https_signal(LIVE_BOUFFALO_API_KEY, offer, answer,
                                 LIVE_MAX_JSON_BYTES + 1, &length, cancelled);
  printf("Live signaling status: %d\r\n", status);
  if (!cancelled() &&
      live_session_answer(call->session, status, answer, length, sdp_answer,
                          LIVE_MAX_SDP_BYTES + 1) == LIVE_OK) {
    result = peer_connection_set_remote_description_checked(
        call->peer, sdp_answer, SDP_TYPE_ANSWER);
  }
done:
  free(sdp_answer);
  free(answer);
  free(offer);
  return result;
}

// Report whether the user stopped while waiting for session.started.
static bool stream(connection_t *call) {
  TickType_t start = xTaskGetTickCount();
  TickType_t closing = 0;
  TickType_t last_close_attempt = 0;
  bool close_pending = false;
  while (!call->failed && (xEventGroupGetBits(state) & NETWORK_READY)) {
    live_state_t phase = live_session_state(call->session);
    if (phase == LIVE_CLOSED)
      break;
    if (xEventGroupGetBits(state) & STOP_REQUESTED) {
      TickType_t now = xTaskGetTickCount();
      if (!close_pending) {
        if (phase != LIVE_ACTIVE)
          return phase == LIVE_WAITING;
        publish_phase(LIVE_BOUFFALO_CLOSING);
        if (live_audio_clear() != 0) {
          printf("Live: could not clear playback\r\n");
          break;
        }
        closing = now;
        last_close_attempt = now - pdMS_TO_TICKS(20);
        close_pending = true;
      }
      if (now - closing >= pdMS_TO_TICKS(3000)) {
        printf("Live: timed out closing the session\r\n");
        break;
      }
      if (phase == LIVE_ACTIVE &&
          now - last_close_attempt >= pdMS_TO_TICKS(20)) {
        last_close_attempt = now;
        live_result_t result = live_session_close(call->session);
        if (result != LIVE_OK && result != LIVE_SEND_ERROR)
          break;
      }
    } else if (phase == LIVE_WAITING &&
               xTaskGetTickCount() - start >= pdMS_TO_TICKS(30000)) {
      printf("Live: timed out waiting for session.started\r\n");
      break;
    }
    if (peer_connection_loop(call->peer) < 0 || call->failed)
      break;
    if (!cancelled() && live_session_state(call->session) == LIVE_ACTIVE) {
      live_audio_play();
      uint8_t packet[LIVE_BOUFFALO_OPUS_MAX];
      int length = live_audio_encode(packet);
      if (length > 0) {
        if (peer_connection_send_audio(call->peer, packet, length) >= 0) {
          ++call->tx;
        } else {
          ++call->tx_submit_errors;
        }
      }
    }
    vTaskDelay(1);
  }
  return false;
}

static bool run_session(void) {
  EventBits_t bits = xEventGroupGetBits(state);
  if ((bits & (NETWORK_READY | STOP_REQUESTED)) ==
      (NETWORK_READY | STOP_REQUESTED))
    return true;
  if (!LIVE_BOUFFALO_API_KEY[0]) {
    printf("Live: set LIVE_BOUFFALO_API_KEY_FILE when building\r\n");
    return false;
  }
  if (!(bits & NETWORK_READY)) {
    printf("Live: connect Wi-Fi first\r\n");
    return false;
  }
  struct timeval now;
  if (gettimeofday(&now, NULL) != 0 || now.tv_sec < 1735689600) {
    printf("Live: set the UTC clock with live_time <unix_seconds>\r\n");
    return false;
  }
  if (peer_init() != 0)
    return false;
  connection_t call = {0};
  bool stopped_while_waiting = false;
  int audio_close_result = 0;
  live_config_t config = {
      .voice = "marin",
      .instructions =
          "You are a voice assistant on a small device. Keep answers brief.",
      .send = send_event,
      .on_event = handle_event,
      .context = &call,
  };
  if (live_session_create(&config, &call.session) != LIVE_OK)
    goto done;
  call.peer = create_peer(&call);
  if (!call.peer || negotiate(&call) != 0 || cancelled())
    goto done;
  xSemaphoreTake(codec_bus, portMAX_DELAY);
  int result = live_audio_open();
  live_bouffalo_unlock_codec_bus();
  if (result) {
    printf("Live audio open failed: %d\r\n", result);
    goto done;
  }
  call.audio_ready = true;
  stopped_while_waiting = stream(&call);

done:
  if (call.audio_ready) {
    live_audio_report();
    xSemaphoreTake(codec_bus, portMAX_DELAY);
    audio_close_result = live_audio_close();
    live_bouffalo_unlock_codec_bus();
    if (audio_close_result)
      printf("Live audio close failed: %d\r\n", audio_close_result);
  }
  if (call.peer)
    peer_connection_destroy(call.peer);
  bool finalized = call.session && live_session_finalized(call.session);
  if (call.session) {
    printf("Live stopped: finalized=%u tx=%u rx=%u tx_submit_errors=%u\r\n",
           finalized, call.tx, call.rx,
           call.tx_submit_errors);
    live_session_transport_closed(call.session);
    live_session_destroy(call.session);
  }
  peer_deinit();
  if (audio_close_result)
    return false;
  return finalized ||
         (!call.failed && (!call.audio_ready || stopped_while_waiting) &&
          (xEventGroupGetBits(state) & (NETWORK_READY | STOP_REQUESTED)) ==
              (NETWORK_READY | STOP_REQUESTED));
}

static void run_test(void) {
  xSemaphoreTake(codec_bus, portMAX_DELAY);
  live_audio_test();
  live_bouffalo_unlock_codec_bus();
  if (!(xEventGroupGetBits(state) & NETWORK_READY)) {
    printf("Live offer test needs a Wi-Fi address\r\n");
    return;
  }
  if (peer_init() != 0)
    return;
  connection_t call = {0};
  call.peer = create_peer(&call);
  if (call.peer) {
    const char *offer = peer_connection_create_offer(call.peer);
    bool valid = offer && strstr(offer, "a=candidate:") &&
                 strstr(offer, "m=audio ") && strstr(offer, "m=application ") &&
                 strstr(offer, "a=fingerprint:sha-256 ");
    printf("Live offer test %s\r\n", valid ? "PASS" : "FAIL");
    peer_connection_destroy(call.peer);
  }
  peer_deinit();
}

static void worker(void *context) {
  (void)context;
  for (;;) {
    EventBits_t bits =
        xEventGroupWaitBits(state, START_REQUESTED | TEST_REQUESTED, pdTRUE,
                            pdFALSE, portMAX_DELAY);
    if (bits & START_REQUESTED) {
      status.input[0] = status.output[0] = '\0';
      publish_phase(LIVE_BOUFFALO_CONNECTING);
      publish_phase(run_session() ? LIVE_BOUFFALO_IDLE : LIVE_BOUFFALO_FAILED);
    }
    if (bits & TEST_REQUESTED)
      run_test();
    xSemaphoreTake(command_lock, portMAX_DELAY);
    xEventGroupClearBits(state, BUSY);
    xSemaphoreGive(command_lock);
  }
}

static bool request(EventBits_t command) {
  xSemaphoreTake(command_lock, portMAX_DELAY);
  bool accepted = !(xEventGroupGetBits(state) & BUSY);
  if (accepted) {
    xEventGroupClearBits(state, STOP_REQUESTED);
    xEventGroupSetBits(state, BUSY | command);
  }
  xSemaphoreGive(command_lock);
  return accepted;
}

bool live_bouffalo_start(void) {
  return request(START_REQUESTED);
}

void live_bouffalo_stop(void) {
  xSemaphoreTake(command_lock, portMAX_DELAY);
  if (xEventGroupGetBits(state) & BUSY)
    xEventGroupSetBits(state, STOP_REQUESTED);
  xSemaphoreGive(command_lock);
}

static void start_command(int argc, char **argv) {
  (void)argc;
  (void)argv;
  if (!live_bouffalo_start())
    printf("Live: operation already running\r\n");
}
SHELL_CMD_EXPORT_ALIAS(start_command, live_start, Start a Live session);

static void stop_command(int argc, char **argv) {
  (void)argc;
  (void)argv;
  live_bouffalo_stop();
}
SHELL_CMD_EXPORT_ALIAS(stop_command, live_stop, Close the current Live session);

static void test_command(int argc, char **argv) {
  (void)argc;
  (void)argv;
  if (!request(TEST_REQUESTED))
    printf("Live: operation already running\r\n");
}
SHELL_CMD_EXPORT_ALIAS(test_command, live_check,
                       Test codec loopback and local SDP);

static void time_command(int argc, char **argv) {
  char *end = NULL;
  errno = 0;
  unsigned long seconds = argc == 2 && argv[1][0] >= '0' && argv[1][0] <= '9'
                              ? strtoul(argv[1], &end, 10)
                              : 0;
  if (errno || !end || *end || seconds < 1735689600UL ||
      seconds > 2147483647UL) {
    printf("Usage: live_time <unix_seconds>\r\n");
  } else if (xEventGroupGetBits(state) & BUSY) {
    printf("Live: set the clock while idle\r\n");
  } else {
    struct timeval stamp = {.tv_sec = seconds};
    printf("Live UTC clock %s\r\n",
           settimeofday(&stamp, NULL) == 0 ? "set" : "failed");
  }
}
SHELL_CMD_EXPORT_ALIAS(time_command, live_time,
                       Set UTC from a trusted host clock);

static void network_event(async_input_event_t event, void *context) {
  (void)context;
  if (event->code == CODE_WIFI_ON_GOT_IP) {
    xEventGroupSetBits(state, NETWORK_READY);
    printf("Live Wi-Fi ready\r\n");
  } else if (event->code == CODE_WIFI_ON_DISCONNECT) {
    xEventGroupClearBits(state, NETWORK_READY);
    xEventGroupSetBits(state, STOP_REQUESTED);
  }
}

int live_bouffalo_init(void) {
  const uint32_t heap_order[] = {MM_HEAP_PSRAM_0, MM_HEAP_OCRAM_0,
                                 MM_HEAP_WRAM_0};
  mm_heap_set_any_alloc_order(heap_order,
                              sizeof(heap_order) / sizeof(heap_order[0]));
  state = xEventGroupCreate();
  command_lock = xSemaphoreCreateMutex();
  codec_bus = xSemaphoreCreateMutex();
  status_queue = xQueueCreate(1, sizeof(status));
  if (!state || !command_lock || !codec_bus || !status_queue ||
      async_register_event_filter(EV_WIFI, network_event, NULL) != 0 ||
      xTaskCreate(worker, "live", 12288, NULL, 6, NULL) != pdPASS) {
    printf("Live startup failed\r\n");
    return -1;
  }
  publish_status();
  shell_init_with_task(bflb_device_get_by_name("uart0"));
  printf("OpenAI Live for %s\r\n", LIVE_BOARD_NAME);
  return 0;
}

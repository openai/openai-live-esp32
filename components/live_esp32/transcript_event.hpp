#pragma once
#include "cJSON.h"
#include "esp_log.h"
#include "live_transcript.h"
#include <cstring>

namespace live_captions {
// Pass the original text to captions in either build. Only the console output
// depends on CONFIG_LIVE_ESP32_LOG_TRANSCRIPTS.
template <typename Publish>
void receive_delta(const char *tag, const char *type, const char *json,
                   size_t length, Publish publish) {
  cJSON *root = cJSON_ParseWithLength(json, length);
  const cJSON *delta = cJSON_GetObjectItemCaseSensitive(root, "delta");
  if (cJSON_IsString(delta)) {
    auto time_ms = [root](const char *name) -> uint32_t {
      const auto *value = cJSON_GetObjectItemCaseSensitive(root, name);
      return cJSON_IsNumber(value) && value->valuedouble >= 0 &&
                     value->valuedouble <= UINT32_MAX
                 ? static_cast<uint32_t>(value->valuedouble)
                 : 0;
    };
    const auto speaker = !strcmp(type, "session.input_transcript.delta")
                             ? LIVE_SPEAKER_USER
                             : LIVE_SPEAKER_ASSISTANT;
    publish(speaker, delta->valuestring, time_ms("start_ms"),
            time_ms("end_ms"));
#if CONFIG_LIVE_ESP32_LOG_TRANSCRIPTS
    ESP_LOGI(tag, "%s: %s", type, delta->valuestring);
#else
    ESP_LOGI(tag, "%s: %u bytes", type, unsigned(strlen(delta->valuestring)));
#endif
  }
  cJSON_Delete(root);
}
} // namespace live_captions

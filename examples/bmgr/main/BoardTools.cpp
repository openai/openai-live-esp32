#include "BoardTools.hpp"
#include "Audio.hpp"
#include "Camera.hpp"
#include "Controls.hpp"
#include "Feedback.hpp"
#include "Settings.hpp"
#include "ToolPolicy.hpp"
#include "esp_board_manager.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cstdio>

namespace board {
namespace {
Capabilities available() { return {has_light(), has_motor()}; }

esp_err_t info(char *out, size_t capacity) {
  cJSON *obj = cJSON_CreateObject();
  if (!obj)
    return ESP_ERR_NO_MEM;
  const auto controls = call_inputs();
  const bool ok =
      cJSON_AddStringToObject(obj, "board", g_esp_board_info.name) &&
      cJSON_AddStringToObject(obj, "chip", g_esp_board_info.chip) &&
      cJSON_AddStringToObject(obj, "buttons", control_names()) &&
      cJSON_AddBoolToObject(obj, "touch", controls.touch) &&
      cJSON_AddBoolToObject(obj, "camera_configured", camera_configured()) &&
      cJSON_AddStringToObject(obj, "call_input",
                              input_name(controls.preference)) &&
      cJSON_AddNumberToObject(obj, "volume_percent", volume()) &&
      cJSON_AddBoolToObject(obj, "rgb_led", has_light()) &&
      cJSON_AddBoolToObject(obj, "vibration", has_motor()) &&
      cJSON_PrintPreallocated(obj, out, capacity, false);
  cJSON_Delete(obj);
  return ok ? ESP_OK : ESP_ERR_NO_MEM;
}
} // namespace

const char *tools_json() {
  static const auto schema = tool_schema(available());
  return schema.c_str();
}

esp_err_t execute_tool(void *, const char *name, const char *arguments,
                       char *result, size_t capacity, bool (*cancelled)(void *),
                       void *context) {
  if (!result || capacity < 64 || !cancelled)
    return ESP_ERR_INVALID_ARG;
  const auto req = parse_request(available(), name, arguments);
  esp_err_t err = ESP_ERR_INVALID_ARG;
  if (cancelled(context))
    err = ESP_ERR_INVALID_STATE;
  else {
    switch (req.tool) {
    case Tool::Info:
      err = info(result, capacity);
      if (err == ESP_OK)
        return ESP_OK;
      break;
    case Tool::Volume:
      err = set_volume(req.percent);
      break;
    case Tool::Light:
      err = light(req.red, req.green, req.blue, req.duration_ms);
      break;
    case Tool::Vibrate: {
      err = vibrate(req.duration_ms);
      // A separate worker always cuts power, even if this call is cancelled.
      const auto end = esp_timer_get_time() + req.duration_ms * 1000;
      while (err == ESP_OK && esp_timer_get_time() < end && !cancelled(context))
        vTaskDelay(pdMS_TO_TICKS(10));
      break;
    }
    case Tool::Invalid:
      break;
    }
    if (err == ESP_OK && cancelled(context)) {
      if (req.tool == Tool::Vibrate || req.tool == Tool::Light)
        feedback_stop();
      err = ESP_ERR_INVALID_STATE;
    }
  }
  if (err == ESP_OK)
    snprintf(result, capacity, "{\"ok\":true}");
  else
    snprintf(result, capacity, "Device command failed: %s",
             esp_err_to_name(err));
  return err;
}
} // namespace board

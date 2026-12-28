#pragma once

#include "esp_err.h"

namespace board {
void feedback_init();
bool has_light();
bool has_motor();
esp_err_t light(int red, int green, int blue, int duration_ms);
esp_err_t vibrate(int duration_ms);
void feedback_stop();
} // namespace board

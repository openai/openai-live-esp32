#pragma once
#include "live_esp32.h"

namespace board {
bool display_init();
void display_camera(bool active);
void display_photo(uint8_t *rgb); // Takes ownership of 320x240 RGB888.
void display_update(bool configured, const live_esp32_status_t &status);
} // namespace board

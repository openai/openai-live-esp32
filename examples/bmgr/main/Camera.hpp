#pragma once
#include "esp_err.h"
#include <cstddef>
#include <cstdint>

namespace board {
// The definition may describe an optional, unplugged camera module.
bool camera_configured();
esp_err_t capture_photo(void *, uint8_t *jpeg, size_t capacity, size_t *length);
esp_err_t photo_test();
} // namespace board

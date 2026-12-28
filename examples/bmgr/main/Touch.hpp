#pragma once
#include <cstdint>

namespace board {
// Initialize once at startup. Only the console task consumes taps.
void touch_init();
void log_touch();
bool has_touch();
bool take_tap(uint64_t resumed);
} // namespace board

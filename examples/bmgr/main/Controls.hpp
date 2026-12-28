#pragma once
#include <cstdint>

namespace board {
enum class Action { None, Toggle, Mute, Louder, Quieter };

// A tap may start during a diagnostic and settle after normal polling resumes.
// Compute event ages on the wrapping millisecond clock, but keep the full
// uptime for the last resume so an old cutoff never repeats on wraparound.
struct InputTime {
  uint32_t started, completed;
  bool fresh(uint64_t now, uint64_t resumed) const {
    return uint32_t(now - completed) <= 350 && now > resumed &&
           uint32_t(now - started) < now - resumed;
  }
};

// Initialize once at startup. Poll from the application task.
void controls_init();
Action next_action(uint64_t resumed);
const char *control_names();
void log_controls();
} // namespace board

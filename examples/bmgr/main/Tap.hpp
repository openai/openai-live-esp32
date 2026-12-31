#pragma once
#include <cstdint>

namespace board {
class Tap {
  enum class State { Boot, Blocked, Ready, Pressed };
  State state = State::Boot;
  uint32_t start = 0, released = 0, last = 0;
  uint16_t x0 = 0, y0 = 0;
  bool up = false;

public:
  uint32_t started_at() const { return start; }

  // A rejected gesture or read error needs a clean release to re-arm.
  void reset() {
    state = State::Blocked;
    up = false;
  }

  bool sample(uint32_t ms, unsigned count, uint16_t x = 0, uint16_t y = 0) {
    if (state == State::Pressed && ms - last > 150)
      reset();
    last = ms;
    if (!count) {
      if (!up) {
        released = ms;
        up = true;
      }
      return settle(ms);
    }
    up = false;
    if (count != 1 || state == State::Blocked || state == State::Boot) {
      reset();
    } else if (state == State::Ready) {
      state = State::Pressed;
      start = ms;
      x0 = x;
      y0 = y;
    } else {
      const int dx = int(x) - x0, dy = int(y) - y0;
      if (ms - start > 550 || int64_t(dx) * dx + int64_t(dy) * dy > 32 * 32)
        reset();
    }
    return false;
  }

  // Some panels acknowledge polls without a snapshot until first contact.
  // Silence can arm an untouched panel, but cannot release a held finger.
  bool settle(uint32_t ms) {
    if (state == State::Boot && !up) {
      released = ms;
      up = true;
    }
    if (!up || ms - released < 100)
      return false;
    // A short press may generate just one contact report followed by a zero.
    const bool tap =
        state == State::Pressed && released - start <= 550 && ms - last <= 150;
    state = State::Ready;
    return tap;
  }
};
} // namespace board

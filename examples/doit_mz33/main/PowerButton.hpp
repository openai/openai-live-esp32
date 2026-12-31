#pragma once
#include "SessionInput.hpp"
#include <cstdint>

namespace mz33 {
// GPIO0 is both the boot strap and the power key. Require a released baseline
// and discard a press if the action changes, even briefly, before release.
class PowerButton {
public:
  /** Return a session action only after a complete short click. */
  live_input::Action update(live_input::Action current, bool down,
                            uint32_t ms) {
    using live_input::Action;
    if (current != action_) {
      action_ = current;
      armed_ = false;
      changed_ = ms;
    }
    if (down != down_) {
      down_ = down;
      if (down) {
        started_ = ms;
        pressed_ = false;
      }
      changed_ = ms;
    }
    if (ms - changed_ < 40)
      return Action::None;
    if (down) {
      if (ms - started_ >= 2000)
        armed_ = false;
      pressed_ = armed_;
      return Action::None;
    }
    const bool click = armed_ && pressed_ && changed_ - started_ < 2000;
    pressed_ = false;
    armed_ = true;
    return click ? current : Action::None;
  }

private:
  live_input::Action action_ = live_input::Action::None;
  bool armed_ = false, pressed_ = false, down_ = false;
  uint32_t changed_ = 0, started_ = 0;
};
} // namespace mz33

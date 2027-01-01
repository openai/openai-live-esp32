// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "SessionInput.hpp"
#include <cstdint>

namespace stackchan {
bool power_init();
live_input::Action power_action(live_input::Action current);

class PowerKey {
  using Action = live_input::Action;
  int64_t next_us_ = 0;
  Action previous_ = Action::None;
  live_input::PressIntent intent_;

public:
  // AXP2101 IRQ status 1 (0x49). The active-low PWRON falling edge
  // identifies the press before the PMIC classifies a short click.
  static constexpr uint8_t SHORT = 0x08, LONG = 0x04, DOWN = 0x02;
  static constexpr uint8_t ENABLE = SHORT | DOWN, MASK = ENABLE | LONG;

  void invalidate() {
    previous_ = Action::None;
    intent_.cancel();
  }

  template <class Clear>
  Action consume(uint8_t status, int64_t now, Action current, Clear clear) {
    const uint8_t keys = status & MASK;
    // Acknowledge only our key bits. Drop ambiguous events after I2C errors.
    if (keys && !clear(keys)) {
      invalidate();
      return Action::None;
    }
    // Both flags can arrive in one poll. Require agreement with the sample
    // preceding the press, even for a short tap entirely between polls.
    const bool stable = current == previous_;
    previous_ = current;
    if (!stable || (keys & LONG) || now < next_us_) {
      intent_.cancel();
      return Action::None;
    }
    if (keys & DOWN)
      intent_.press(current);
    if (!(keys & SHORT))
      return Action::None;
    next_us_ = now + 300000;
    return intent_.click(current);
  }
};
} // namespace stackchan

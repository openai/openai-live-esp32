#pragma once
#include "../../common/ToolArguments.hpp"
#include <cstdint>

namespace mosaico {
using live_example::tool_args::integer;
using live_example::tool_args::keys;
using live_example::tool_args::parse_arguments;

class ButtonEdge {
  bool initialized_ = false, candidate_ = false, stable_ = false,
       armed_ = false;
  int64_t changed_ = 0;

public:
  bool update(bool down, int64_t now) {
    if (!initialized_ || down != candidate_) {
      initialized_ = true;
      candidate_ = down;
      changed_ = now;
      return false;
    }
    if (now - changed_ < 60000)
      return false;
    if (!down)
      armed_ = true;
    if (down == stable_)
      return false;
    stable_ = down;
    const bool pressed = down && armed_;
    if (down)
      armed_ = false;
    return pressed;
  }
};

// USB diagnostics may set lights while idle. Session effects must still be
// cancelled when their session stops, and must not revive on reconnect.
class LightOverride {
  int64_t expires_ = 0;
  bool session_scoped_ = false;

public:
  void start(int64_t expires, bool session_busy) {
    expires_ = expires;
    session_scoped_ = session_busy;
  }
  bool active(int64_t now, bool session_busy) {
    if (now >= expires_ || (session_scoped_ && !session_busy))
      expires_ = 0;
    return now < expires_;
  }
};
} // namespace mosaico

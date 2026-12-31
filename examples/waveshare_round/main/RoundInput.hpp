#pragma once

#include <cstddef>

namespace board {
// A click arrives on release. A session can end while the finger is down
// or before the next UI refresh. Never turn an old Stop into a new Start.
enum class Action { None, Start, Stop };
inline Action action(bool busy, bool online) {
  return busy ? Action::Stop : online ? Action::Start : Action::None;
}

class TouchControl {
public:
  void display(Action visible) {
    if (visible != visible_)
      cancel();
    visible_ = visible;
  }
  void press(Action current) {
    pending_ = visible_ == current ? current : Action::None;
  }
  void cancel() { pending_ = Action::None; }
  Action click(Action current) {
    const auto result = pending_ == current ? current : Action::None;
    cancel();
    return result;
  }

private:
  Action visible_ = Action::None;
  Action pending_ = Action::None;
};

// Accept LF and CRLF. Discard a malformed or oversize line in full, including
// bytes following an embedded NUL that would truncate a C string comparison.
class CommandLine {
public:
  const char *feed(char c) {
    if (c == '\n') {
      const bool valid = used_ && !discard_;
      line_[used_] = 0;
      used_ = 0;
      discard_ = cr_ = false;
      return valid ? line_ : nullptr;
    }
    if (cr_ || (used_ == sizeof(line_) - 1 && c != '\r'))
      discard_ = true;
    else if (c == '\r')
      cr_ = true;
    else if (c < ' ' || c > '~')
      discard_ = true;
    else if (!discard_)
      line_[used_++] = c;
    return nullptr;
  }

private:
  char line_[96]{};
  size_t used_ = 0;
  bool cr_ = false, discard_ = false;
};
} // namespace board

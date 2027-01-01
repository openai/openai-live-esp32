#pragma once

#include <cstddef>

namespace live_input {
enum class Action { None, Start, Stop };
inline Action action(bool busy, bool online) {
  return busy ? Action::Stop : online ? Action::Start : Action::None;
}

// A delayed click must never turn a Stop into a Start after a disconnect.
class PressIntent {
public:
  void press(Action current) { pending_ = current; }
  void cancel() { pending_ = Action::None; }
  Action click(Action current) {
    const auto result = pending_ == current ? current : Action::None;
    cancel();
    return result;
  }

private:
  Action pending_ = Action::None;
};

// A label can lag behind the controller. Also require the visible action to
// match at press time and cancel if the UI changes or hides the button.
class TouchControl {
public:
  void display(Action visible) {
    if (visible != visible_)
      cancel();
    visible_ = visible;
  }
  void press(Action current) {
    intent_.press(visible_ == current ? current : Action::None);
  }
  void cancel() { intent_.cancel(); }
  Action click(Action current) { return intent_.click(current); }

private:
  Action visible_ = Action::None;
  PressIntent intent_;
};

// Accept LF and CRLF. Discard a malformed or oversize line in full, including
// bytes following an embedded NUL that would truncate a C string comparison.
// Preserve UTF-8 and tabs for Cinema cues and JSON diagnostic arguments.
template <size_t Capacity> class CommandLine {
public:
  const char *feed(char c) {
    if (c == '\n') {
      const bool valid = used_ && !discard_;
      line_[used_] = 0;
      used_ = 0;
      discard_ = cr_ = false;
      return valid ? line_ : nullptr;
    }
    if (cr_)
      discard_ = true;
    else if (c == '\r')
      cr_ = true;
    else if (used_ == Capacity - 1 || c == '\x7f' ||
             (static_cast<unsigned char>(c) < ' ' && c != '\t'))
      discard_ = true;
    else if (!discard_)
      line_[used_++] = c;
    return nullptr;
  }

private:
  char line_[Capacity]{};
  size_t used_ = 0;
  bool cr_ = false, discard_ = false;
};
} // namespace live_input

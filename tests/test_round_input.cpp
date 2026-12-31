#include "RoundInput.hpp"
#include <cassert>
#include <string>
#include <vector>

using namespace board;

static void touch() {
  TouchControl input;
  assert(action(false, false) == Action::None);
  assert(action(false, true) == Action::Start);
  assert(action(true, false) == Action::Stop);
  assert(action(true, true) == Action::Stop);

  // Exercise every visible action, controller state at press and release
  // state, including a stale label before the next GUI refresh.
  constexpr Action actions[] = {Action::None, Action::Start, Action::Stop};
  for (auto shown : actions)
    for (auto down : actions)
      for (auto up : actions) {
        TouchControl button;
        button.display(shown);
        button.press(down);
        assert(button.click(up) ==
               (shown == down && down == up ? shown : Action::None));
      }

  input.press(Action::Start);
  input.display(Action::Start);
  assert(input.click(Action::Start) == Action::None); // Held before ready.
  input.press(Action::Start);
  input.display(Action::Start); // Normal refresh while the finger is down.
  assert(input.click(Action::Start) == Action::Start);
  assert(input.click(Action::Start) == Action::None); // Duplicate release.
  input.press(Action::Start);
  input.cancel();
  assert(input.click(Action::Start) == Action::None);
  input.press(Action::Start);
  input.display(Action::None);
  input.display(Action::Start);
  assert(input.click(Action::Start) == Action::None);

  input.display(Action::Stop);
  input.press(Action::Stop);
  assert(input.click(Action::Start) == Action::None); // Remote close.
  input.press(Action::Start); // Stop still shown on stale display.
  assert(input.click(Action::Start) == Action::None);
  input.press(Action::Stop);
  input.display(Action::Start);
  assert(input.click(Action::Start) == Action::None);
  input.press(Action::Start);
  assert(input.click(Action::Stop) == Action::None);
  input.display(Action::Stop);
  input.press(Action::Stop);
  assert(input.click(Action::Stop) == Action::Stop);
}

static void usb() {
  CommandLine line;
  std::vector<std::string> commands;
  auto feed = [&](const std::string &s) {
    for (char c : s)
      if (auto *text = line.feed(c))
        commands.emplace_back(text);
  };
  feed("live start" + std::string(1, '\0') + "bad\n");
  feed("live st\rart\nlive start\r\r\n");
  feed(std::string(96, 'a') + "live start\n\r\n");
  feed("live st");
  assert(commands.empty());
  feed("art\r");
  feed("\nlive stop\n");
  assert(commands.size() == 2 && commands[0] == "live start" &&
         commands[1] == "live stop");
}

int main() {
  touch();
  usb();
}

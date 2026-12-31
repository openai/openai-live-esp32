#include "SessionInput.hpp"
#include <cassert>
#include <string>
#include <vector>

using namespace live_input;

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

static void physical() {
  PressIntent button;
  assert(button.click(Action::Start) == Action::None);
  button.press(Action::Stop);
  assert(button.click(Action::Start) == Action::None);
  button.press(Action::None);
  assert(button.click(Action::Start) == Action::None);
  button.press(Action::Start);
  assert(button.click(Action::Start) == Action::Start);
  assert(button.click(Action::Start) == Action::None);
  button.press(Action::Stop);
  assert(button.click(Action::Stop) == Action::Stop);
}

template <size_t Capacity> static void usb() {
  CommandLine<Capacity> line;
  std::vector<std::string> commands;
  auto feed = [&](const std::string &s) {
    for (char c : s)
      if (auto *text = line.feed(c))
        commands.emplace_back(text);
  };
  feed("live start" + std::string(1, '\0') + "bad\n");
  feed("live st\rart\nlive start\r\r\n");
  feed(std::string(Capacity, 'a') + "live start\n\r\n");
  feed("live start\rjunk\nlive start\x7f\nlive start\x01\n");
  feed("live toggle" + std::string(1, '\0') + "bad\n");
  feed("live st");
  assert(commands.empty());
  feed("art\r");
  feed("\nlive stop\n");
  assert(commands.size() == 2 && commands[0] == "live start" &&
         commands[1] == "live stop");

  const std::string full(Capacity - 1, 'z');
  const std::string cue = "cinema cue 海辺";
  const std::string tool = "live tool set {\t\"x\":\"雪\"}";
  commands.clear();
  feed(full + "\r\n" + full + "x\n" + cue + "\n" + tool + "\r\n");
  assert((commands == std::vector<std::string>{full, cue, tool}));
}

int main() {
  touch();
  physical();
  usb<40>();  // Waveshare launcher
  usb<96>();  // M5Stack, StackChan, Sonatino and round Waveshare
  usb<288>(); // Cinema
  usb<640>(); // Mosaico
}

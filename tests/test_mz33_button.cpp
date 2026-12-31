#include "PowerButton.hpp"
#include <cassert>
#include <initializer_list>

using live_input::Action;

int main() {
  constexpr auto start = Action::Start, stop = Action::Stop,
                 none = Action::None;
  mz33::PowerButton key;
  // A boot strap held at startup, a glitch, or a power hold cannot start Live.
  assert(key.update(start, true, 0) == none);
  assert(key.update(start, true, 50) == none);
  assert(key.update(start, false, 100) == none);
  assert(key.update(start, false, 140) == none);
  assert(key.update(start, true, 150) == none);
  assert(key.update(start, false, 160) == none);
  assert(key.update(start, false, 200) == none);
  assert(key.update(start, true, 300) == none);
  assert(key.update(start, true, 350) == none);
  assert(key.update(start, false, 2300) == none);
  assert(key.update(start, false, 2340) == none);

  for (auto down : {start, stop, none})
    for (auto up : {start, stop, none}) {
      mz33::PowerButton button;
      assert(button.update(down, false, 0) == none);
      assert(button.update(down, false, 40) == none);
      assert(button.update(down, true, 60) == none);
      assert(button.update(down, true, 100) == none);
      assert(button.update(up, false, 140) == none);
      assert(button.update(up, false, 180) == (down == up ? down : none));
      assert(button.update(up, false, 220) == none);
    }

  // A Wi-Fi outage cancels a pending click even if it recovers before release.
  assert(key.update(start, true, 2500) == none);
  assert(key.update(start, true, 2550) == none);
  assert(key.update(none, true, 2570) == none);
  assert(key.update(start, false, 2650) == none);
  assert(key.update(start, false, 2700) == none);
}

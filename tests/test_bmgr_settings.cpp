#include "Settings.hpp"
#include <cassert>
#include <initializer_list>

int main() {
  using namespace board;
  for (bool touch : {false, true}) {
    for (bool key : {false, true}) {
      for (Input mode : {Input::Auto, Input::Touch, Input::Button}) {
        CallInputs in{mode, touch, key ? "SET" : nullptr};
        assert(in.available() ==
               (mode == Input::Auto || (mode == Input::Touch ? touch : key)));
        ToggleGate taps, buttons;
        assert(taps.accept(0, in, true, false) ==
               (touch && mode != Input::Button));
        assert(buttons.accept(0, in, false, true) ==
               (key && mode != Input::Touch));
      }
    }
  }
  CallInputs both{Input::Auto, true, "AI"};
  ToggleGate gate;
  assert(gate.accept(1000, both, false, true));
  assert(!gate.accept(400000, both, true, false));
  assert(!gate.accept(700999, both, true, true));
  assert(gate.accept(701000, both, true, true));
  assert(!gate.accept(801000, both, false, true));

  Credentials profile{};
  assert(!profile.valid());
  std::strcpy(profile.wifi.ssid, "sample");
  assert(!profile.valid());
  std::strcpy(profile.key, "sample");
  assert(profile.valid()); // An open network has no password.
  std::memset(profile.wifi.password, 'a', sizeof(profile.wifi.password));
  assert(!profile.valid());
  profile.wifi.password[64] = 0;
  assert(profile.valid());
  std::memset(profile.wifi.ssid, 'a', sizeof(profile.wifi.ssid));
  assert(!profile.valid());
  profile.wifi.ssid[32] = 0;
  std::memset(profile.key, 'a', sizeof(profile.key));
  assert(!profile.valid());
  profile.key[511] = 0;
  assert(profile.valid());
}

#pragma once
#include "RuntimeProfiles.hpp"
#include <cstdint>
#include <cstring>

namespace board {
enum class Input : uint8_t { Auto, Touch, Button };

inline const char *input_name(Input input) {
  switch (input) {
  case Input::Touch:
    return "touch";
  case Input::Button:
    return "button";
  default:
    return "auto";
  }
}

struct CallInputs {
  Input preference;
  bool touch;
  const char *key; // AI, SET or nullptr.

  bool tap_enabled() const { return touch && preference != Input::Button; }
  bool key_enabled() const { return key && preference != Input::Touch; }
  bool available() const {
    return preference == Input::Auto || tap_enabled() || key_enabled();
  }
};

// Both local sources feed the same toggle. Coalesce a tap and key press
// that arrive together, including when release follows the key down event.
struct ToggleGate {
  int64_t next = 0;
  bool accept(int64_t now, CallInputs inputs, bool tap, bool button) {
    if (now < next ||
        !((tap && inputs.tap_enabled()) || (button && inputs.key_enabled())))
      return false;
    next = now + 700000;
    return true;
  }
};

// Stored as one versioned NVS blob so the Wi-Fi profile and API key cannot
// come from two different setup commands after an interrupted write.
struct Credentials {
  LiveWifiProfile wifi;
  char key[512];
  bool valid() const {
    return *wifi.ssid && *key && std::memchr(wifi.ssid, 0, sizeof(wifi.ssid)) &&
           std::memchr(wifi.password, 0, sizeof(wifi.password)) &&
           std::memchr(key, 0, sizeof(key));
  }
};
static_assert(sizeof(Credentials) == 33 + 65 + 512);

CallInputs call_inputs();
} // namespace board

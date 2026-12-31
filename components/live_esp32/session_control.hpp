#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace live_voice {
// Start and mute can come from different tasks while the controller is still
// preparing a connection. Publish busy and the initial mute in one operation.
class SessionControl {
  static constexpr uint32_t Busy = 1u, Muted = 2u;
  std::atomic<uint32_t> flags{0};

public:
  bool try_start() {
    uint32_t previous = flags.load();
    while (!(previous & Busy)) {
      if (flags.compare_exchange_weak(previous, Busy))
        return true;
    }
    return false;
  }

  // Diagnostics share the start gate but never reset a voice mute.
  bool try_diagnostic() { return !(flags.fetch_or(Busy) & Busy); }
  void finish() { flags.fetch_and(~Busy); }

  void set_muted(bool value) {
    if (value)
      flags.fetch_or(Muted);
    else
      flags.fetch_and(~Muted);
  }

  bool muted() const { return (flags.load() & Muted) != 0; }
  bool busy() const { return (flags.load() & Busy) != 0; }

  void snapshot(bool &busy, bool &muted) const {
    const uint32_t current = flags.load();
    busy = (current & Busy) != 0;
    muted = (current & Muted) != 0;
  }

  template <std::size_t N> void silence_if_muted(int16_t (&pcm)[N]) const {
    if (muted())
      std::memset(pcm, 0, sizeof(pcm));
  }
};
} // namespace live_voice

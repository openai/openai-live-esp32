#include "AudioFormat.hpp"
#include <array>
#include <cassert>
#include <cmath>

int main() {
  std::array<int16_t, 480> in{};
  std::array<int16_t, 322> out{};
  for (int level : {-32768, 0, 32767}) {
    mz33::SpeakerPcm filter;
    in.fill(level);
    out.fill(42);
    filter.convert(in.data(), in.size(), out.data() + 1);
    assert(out.front() == 42 && out.back() == 42);
    for (size_t i = 12; i <= 320; ++i)
      assert(out[i] == level);
  }

  // 2.5 ms packets must sound identical to a single 20 ms packet. Check
  // the two sample phases at 1 kHz and rejection above the new Nyquist rate.
  constexpr double tau = 6.283185307179586;
  for (int hz : {1000, 10000}) {
    for (size_t i = 0; i < in.size(); ++i)
      in[i] = 20000 * std::sin(tau * hz * i / 24000);
    mz33::SpeakerPcm whole, split;
    whole.convert(in.data(), in.size(), out.data());
    std::array<int16_t, 320> frames{};
    for (size_t i = 0; i < 8; ++i)
      split.convert(in.data() + 60 * i, 60, frames.data() + 40 * i);
    for (size_t i = 0; i < frames.size(); ++i) {
      assert(frames[i] == out[i]);
      if (i < 12)
        continue;
      const double expected =
          hz == 1000 ? 20000 * std::sin(tau * (i * 1.5 - 6.25) / 24) : 0;
      assert(std::abs(frames[i] - expected) < 250);
    }
  }
}

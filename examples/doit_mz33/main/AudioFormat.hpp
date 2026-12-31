#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace mz33 {
// A 24 kHz Opus frame contains a multiple of 60 samples, including 2.5 ms
// frames. Each group of three produces two 16 kHz speaker samples.
class SpeakerPcm {
public:
  /** Convert complete triples. The caller reserves 2 * count / 3 samples. */
  void convert(const int16_t *in, size_t count, int16_t *out) {
    // Two mirrored 16-tap Hamming-windowed sinc phases, cutoff 7 kHz,
    // centered at 8.25 and 6.75 samples of delay. Each sums to 32768.
    static constexpr int16_t taps[] = {57,    116,  -355,  -158,  1473, -812,
                                       -3596, 6352, 18684, 12725, -307, -2160,
                                       629,   344,  -199,  -25};
    for (size_t i = 0; i + 2 < count; i += 3) {
      std::memmove(history, history + 3, 13 * sizeof(int16_t));
      std::memcpy(history + 13, in + i, 3 * sizeof(int16_t));
      int32_t a = 0, b = 0;
      for (size_t j = 0; j < 16; ++j) {
        a += taps[j] * history[15 - j];
        b += taps[j] * history[j];
      }
      // The absolute tap sum (47992) keeps both accumulators within int32.
      *out++ = std::clamp<int32_t>(a / 32768, -32768, 32767);
      *out++ = std::clamp<int32_t>(b / 32768, -32768, 32767);
    }
  }

private:
  int16_t history[16]{};
};
} // namespace mz33

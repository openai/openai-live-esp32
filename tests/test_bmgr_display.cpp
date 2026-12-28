#include "StatusView.hpp"
#include <cassert>
#include <vector>

using namespace board::view;

static void check(const char *name, int w, int h) {
  std::vector<uint16_t> full(w * h), strips(w * h + 2, 0xdead);
  const auto size = std::min(w, h);
  const auto bottom = h / 2 + size / 4;
  for (Mode mode :
       {Mode::Offline, Mode::Wifi, Mode::Ready, Mode::Connecting, Mode::Live,
        Mode::Muted, Mode::Ending, Mode::Test, Mode::Camera}) {
    for (int volume : {0, 5, 60, 100}) {
      State state{mode, volume, true, "SET"};
      Strip{full.data(), w, h, 0, h}.paint(name, state);
      // A volume change redraws only the bottom strips.
      for (int y = volume ? bottom / 4 * 4 : 0; y < h; y += 4)
        Strip{strips.data() + 1 + w * y, w, h, y, 4}.paint(name, state);
      assert(strips.front() == 0xdead && strips.back() == 0xdead);
      assert(std::equal(full.begin(), full.end(), strips.begin() + 1));
      for (int y = 0; y < h; ++y) {
        assert(full[y * w] == full[0]);
        assert(full[y * w + w - 1] == full[0]);
      }
      const int scale = size / 120;
      const int offset = w * (h / 2 + size * 29 / 100) + w / 2 - 19 * scale;
      const auto unfilled = std::count(
          full.begin() + offset, full.begin() + offset + 38 * scale, 0x21ca);
      assert(unfilled == 38 * scale - 38 * scale * volume / 100);
    }
  }
}

static void check_thumbnail() {
  std::vector<uint8_t> red(320 * 240 * 3);
  for (size_t i = 0; i < red.size(); i += 3)
    red[i] = 255;
  constexpr int w = 320, h = 240;
  std::vector<uint16_t> image(w * h + 2, 0xdead), full(w * h);
  State state{Mode::Live, 60, true, nullptr};
  Strip{full.data(), w, h, 0, h}.paint("test", state, red.data());
  for (int y = 0; y < h; y += 4)
    Strip{image.data() + 1 + y * w, w, h, y, 4}.paint("test", state,
                                                      red.data());
  assert(std::equal(full.begin(), full.end(), image.begin() + 1));
  assert(image.front() == 0xdead && image.back() == 0xdead);
  assert(std::count(full.begin(), full.end(), 0xf800) == 96 * 72);
}

int main() {
  check_thumbnail();
  check("esp32_s3_korvo_2_3", 320, 240);
  check("esp32_s31_korvo_1", 800, 480);
  check("esp_mosaico", 480, 480);
  check("esp32_p4x_function_ev_board", 1024, 600);
  check("test", 240, 320);
}

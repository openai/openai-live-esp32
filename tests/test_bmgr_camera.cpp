#include "CameraPixels.hpp"
#include <cassert>
#include <climits>
#include <vector>

using board::camera::Format;
using board::camera::scale;

constexpr size_t output = 320 * 240 * 3;

static void yuv422(Format format) {
  // Cropping a column on each side starts at the second luma of the first pair.
  constexpr unsigned width = 322, stride = width * 2 + 7;
  std::vector<uint8_t> src(239 * stride + width * 2, 0xa5);
  std::vector<uint8_t> dst(output + 2, 0xa5);
  const unsigned y0 = format == Format::UYVY;
  for (unsigned y = 0; y < 240; ++y) {
    for (unsigned x = 0; x < width; x += 2) {
      auto *pair = src.data() + y * stride + x * 2;
      const bool color = x % 4 == 0;
      pair[y0] = 16;
      pair[2 + y0] = color ? 81 : 235;
      pair[1 - y0] = color ? 90 : 128;
      pair[3 - y0] = color ? 240 : 128;
    }
  }
  assert(scale(format, src.data(), src.size(), width, 240, stride,
               dst.data() + 1, output));
  const uint8_t expected[]{255, 0, 0, 0, 0, 0, 255, 255, 255, 179, 0, 0};
  for (size_t i = 0; i < output; ++i)
    assert(dst[i + 1] == expected[i % sizeof(expected)]);
  assert(dst.front() == 0xa5 && dst.back() == 0xa5);
  assert(!scale(format, src.data(), src.size() - 1, width, 240, stride,
                dst.data(), output));
}

static void rgb565(Format format, unsigned width, unsigned height, double left,
                   double top, double step) {
  std::vector<uint8_t> src(width * height * 2);
  std::vector<uint8_t> dst(output);
  // Place colors only at the centers of the expected source regions.
  const uint16_t colors[]{0xf800, 0x07e0, 0x001f, 0x8410};
  for (unsigned y = 0; y < 240; ++y) {
    for (unsigned x = 0; x < 320; ++x) {
      const unsigned sx = unsigned(left + (x + 0.5) * step);
      const unsigned sy = unsigned(top + (y + 0.5) * step);
      auto *p = src.data() + (sy * width + sx) * 2;
      const auto color = colors[x % 4];
      p[0] = uint8_t(color);
      p[1] = uint8_t(color >> 8);
      if (format == Format::RGB565BE)
        std::swap(p[0], p[1]);
    }
  }
  assert(scale(format, src.data(), src.size(), width, height, 0, dst.data(),
               output));
  const uint8_t expected[]{255, 0, 0, 0, 255, 0, 0, 0, 255, 132, 130, 132};
  for (size_t i = 0; i < output; ++i)
    assert(dst[i] == expected[i % sizeof(expected)]);
}

static void invalid_frames() {
  constexpr auto fmt = Format::YUYV;
  constexpr size_t bytes = 320 * 240 * 2;
  std::vector<uint8_t> src(bytes + 480), dst(output, 0xa5);
  auto *s = src.data(), *d = dst.data();
  assert(!scale(fmt, nullptr, bytes, 320, 240, 640, d, output));
  assert(!scale(fmt, s, bytes, 320, 240, 640, nullptr, output));
  assert(!scale(fmt, s, bytes, 320, 240, 640, d, output - 1));
  assert(!scale(Format(99), s, bytes, 320, 240, 640, d, output));
  assert(!scale(fmt, s, bytes, 318, 240, 640, d, output));
  assert(!scale(fmt, s, bytes, 320, 239, 640, d, output));
  assert(!scale(fmt, s, src.size(), 321, 240, 642, d, output));
  assert(!scale(fmt, s, bytes, 320, 240, 639, d, output));
  assert(!scale(fmt, s, bytes + 1, 320, 240, 0, d, output));
  assert(!scale(fmt, s, bytes - 1, 320, 240, 0, d, output));
  assert(!scale(fmt, s, SIZE_MAX, 320, 240, SIZE_MAX, d, output));
  assert(!scale(fmt, s, SIZE_MAX, UINT_MAX - 1, UINT_MAX, 0, d, output));
  for (uint8_t value : dst)
    assert(value == 0xa5);
}

int main() {
  invalid_frames();
  yuv422(Format::YUYV);
  yuv422(Format::UYVY);
  rgb565(Format::RGB565LE, 1280, 720, 160, 0, 3);
  rgb565(Format::RGB565BE, 640, 600, 0, 60, 2);
  rgb565(Format::RGB565LE, 481, 360, 0.5, 0, 1.5);
}

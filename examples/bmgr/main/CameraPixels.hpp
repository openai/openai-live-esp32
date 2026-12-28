#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace board::camera {
enum class Format { YUYV, UYVY, RGB565LE, RGB565BE };

// Write a centered 4:3 crop to a separate, tightly packed RGB888 buffer.
inline bool scale(Format format, const uint8_t *src, size_t bytes,
                  unsigned width, unsigned height, size_t stride, uint8_t *rgb,
                  size_t capacity) {
  constexpr unsigned w = 320, h = 240;
  const bool yuv = format == Format::YUYV || format == Format::UYVY;
  if (!src || !rgb || capacity < w * h * 3 || width < w || height < h ||
      (yuv && (width & 1)) ||
      (!yuv && format != Format::RGB565LE && format != Format::RGB565BE))
    return false;

  // A common denominator for both axes keeps the sample centers exact.
  // Bound the largest scaled coordinate before doing 32-bit arithmetic.
  constexpr unsigned unit = 960; // lcm(320, 240)
  if (std::max(width, height) > UINT32_MAX / (2 * unit))
    return false;
  const size_t row = size_t(width) * 2;
  // Some DVP drivers omit bytesperline. Only infer unambiguous tight packing.
  if (!stride && bytes / height == row && bytes % height == 0)
    stride = row;
  // Check the last row without multiplying stride or requiring final padding.
  if (stride < row || bytes < row || stride > (bytes - row) / (height - 1))
    return false;

  const unsigned step = std::min(width * (unit / w), height * (unit / h));
  const unsigned x0 = width * unit - (w - 1) * step;
  const unsigned y0 = height * unit - (h - 1) * step;
  const unsigned luma = format == Format::UYVY;
  const unsigned hi = format == Format::RGB565LE;
  for (unsigned y = 0; y < h; ++y) {
    const unsigned sy = (y0 + 2 * y * step) / (2 * unit);
    const uint8_t *line = src + sy * stride;
    for (unsigned x = 0; x < w; ++x) {
      const unsigned sx = (x0 + 2 * x * step) / (2 * unit);
      if (yuv) {
        // Both pixels share chroma, even when the crop starts on an odd pixel.
        const uint8_t *pair = line + (sx & ~1U) * 2;
        const int c = 298 * std::max(0, pair[2 * (sx & 1) + luma] - 16) + 128;
        const int u = pair[1 - luma] - 128, v = pair[3 - luma] - 128;
        // BT.601 limited range.
        const auto clip = [](int n) {
          return uint8_t(std::clamp(n, 0, 255 << 8) >> 8);
        };
        *rgb++ = clip(c + 409 * v);
        *rgb++ = clip(c - 100 * u - 208 * v);
        *rgb++ = clip(c + 516 * u);
      } else {
        const uint8_t *p = line + sx * 2;
        const unsigned pixel = (p[hi] << 8) | p[1 - hi];
        const unsigned r = pixel >> 11, g = (pixel >> 5) & 63, b = pixel & 31;
        *rgb++ = uint8_t((r << 3) | (r >> 2));
        *rgb++ = uint8_t((g << 2) | (g >> 4));
        *rgb++ = uint8_t((b << 3) | (b >> 2));
      }
    }
  }
  return true;
}
} // namespace board::camera

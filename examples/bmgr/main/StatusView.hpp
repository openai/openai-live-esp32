#pragma once

#include "Settings.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>

// The same layout is rendered in horizontal strips on every RGB565 panel.
// Coordinates stay in screen space so clipping never changes glyph positions.
namespace board::view {
enum class Mode {
  Offline,
  Wifi,
  Ready,
  Connecting,
  Live,
  Muted,
  Ending,
  Test,
  Camera
};
struct State {
  Mode mode;
  int volume;
  bool tap = false;
  const char *key = nullptr;
};

inline const char *title(Mode mode) {
  switch (mode) {
  case Mode::Wifi:
    return "WI-FI...";
  case Mode::Ready:
    return "READY";
  case Mode::Connecting:
    return "CONNECTING";
  case Mode::Live:
    return "MIC ON";
  case Mode::Muted:
    return "MUTED";
  case Mode::Ending:
    return "ENDING";
  case Mode::Camera:
    return "CAPTURING";
  case Mode::Test:
    return "AUDIO TEST";
  default:
    return "OFFLINE";
  }
}

// Small block letters drawn for this status screen. Each row uses five
// bits, with bit 4 at the left. The last entry is a blank for unknown text.
inline const uint8_t *glyph(char ch) {
  constexpr static uint8_t font[][7] = {{14, 17, 19, 21, 25, 17, 14}, // 0
                                        {4, 12, 20, 4, 4, 4, 31},     // 1
                                        {30, 1, 1, 14, 16, 16, 31},   // 2
                                        {30, 1, 1, 14, 1, 1, 30},     // 3
                                        {2, 6, 10, 18, 31, 2, 2},     // 4
                                        {31, 16, 16, 30, 1, 1, 30},   // 5
                                        {7, 8, 16, 30, 17, 17, 14},   // 6
                                        {31, 1, 2, 4, 4, 8, 8},       // 7
                                        {14, 17, 17, 14, 17, 17, 14}, // 8
                                        {14, 17, 17, 15, 1, 2, 28},   // 9
                                        {4, 10, 17, 17, 31, 17, 17},  // A
                                        {30, 17, 17, 30, 17, 17, 30}, // B
                                        {15, 16, 16, 16, 16, 16, 15}, // C
                                        {28, 18, 17, 17, 17, 18, 28}, // D
                                        {31, 16, 16, 30, 16, 16, 31}, // E
                                        {31, 16, 16, 30, 16, 16, 16}, // F
                                        {15, 16, 16, 23, 17, 17, 15}, // G
                                        {17, 17, 17, 31, 17, 17, 17}, // H
                                        {14, 4, 4, 4, 4, 4, 14},      // I
                                        {7, 2, 2, 2, 2, 18, 12},      // J
                                        {17, 18, 20, 24, 20, 18, 17}, // K
                                        {16, 16, 16, 16, 16, 16, 31}, // L
                                        {17, 27, 21, 21, 17, 17, 17}, // M
                                        {17, 25, 25, 21, 19, 19, 17}, // N
                                        {14, 17, 17, 17, 17, 17, 14}, // O
                                        {30, 17, 17, 30, 16, 16, 16}, // P
                                        {14, 17, 17, 17, 21, 18, 13}, // Q
                                        {30, 17, 17, 30, 20, 18, 17}, // R
                                        {15, 16, 16, 14, 1, 1, 30},   // S
                                        {31, 4, 4, 4, 4, 4, 4},       // T
                                        {17, 17, 17, 17, 17, 17, 14}, // U
                                        {17, 17, 17, 17, 10, 10, 4},  // V
                                        {17, 17, 17, 21, 21, 27, 17}, // W
                                        {17, 17, 10, 4, 10, 17, 17},  // X
                                        {17, 17, 10, 4, 4, 4, 4},     // Y
                                        {31, 1, 2, 4, 8, 16, 31},     // Z
                                        {0, 0, 0, 14, 0, 0, 0},       // -
                                        {0, 0, 0, 0, 0, 6, 6},        // .
                                        {24, 24, 2, 4, 8, 3, 3},      // %
                                        {0, 0, 0, 0, 0, 0, 31},       // _
                                        {}};
  if (ch >= 'a' && ch <= 'z')
    ch -= 'a' - 'A';
  constexpr static char alphabet[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-.%_";
  static_assert(sizeof(font) / sizeof(font[0]) == sizeof(alphabet));
  const char *p = std::strchr(alphabet, ch);
  return font[p ? p - alphabet : sizeof(alphabet) - 1];
}

struct Strip {
  uint16_t *pixels;
  int width, height, top, rows;
  void box(int x, int y, int w, int h, uint16_t color) {
    const int left = std::max(0, x), right = std::min(width, x + w);
    if (left >= right)
      return;
    for (int j = std::max(y, top); j < std::min(y + h, top + rows); ++j)
      std::fill_n(pixels + (j - top) * width + left, right - left, color);
  }

  void text(const char *s, int cx, int cy, int scale, uint16_t color) {
    int x = cx - (int(std::strlen(s)) * 6 - 1) * scale / 2;
    int y = cy - 7 * scale / 2;
    if (y >= top + rows || y + 7 * scale <= top)
      return;
    for (; *s; ++s, x += 6 * scale) {
      const auto *bits = glyph(*s);
      for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 7; ++j)
          if (bits[j] & (16 >> i))
            box(x + i * scale, y + j * scale, scale, scale, color);
    }
  }

  // Render a RAM-only thumbnail in place of the headset, keeping the call
  // state and controls visible. Never allocate a full LCD framebuffer.
  void thumbnail(const uint8_t *rgb) {
    const int size = std::min(width, height);
    const int h = size * 3 / 10, w = 4 * h / 3;
    const int left = (width - w) / 2, y0 = height / 2 - size * 2 / 15 - h / 2;
    for (int y = std::max(top, y0); y < std::min(top + rows, y0 + h); ++y) {
      const auto *line = rgb + ((y - y0) * 240 / h) * 320 * 3;
      for (int x = 0; x < w; ++x) {
        const auto *p = line + (x * 320 / w) * 3;
        pixels[(y - top) * width + left + x] =
            ((p[0] & 0xf8) << 8) | ((p[1] & 0xfc) << 3) | (p[2] >> 3);
      }
    }
  }

  void paint(const char *board, State state, const uint8_t *rgb = nullptr) {
    constexpr uint16_t bg = 0x0863, white = 0xefff, dim = 0x9578;
    const bool muted = state.mode == Mode::Muted;
    const uint16_t ink = muted                      ? 0xfbcd
                         : state.mode == Mode::Live ? 0x4ff4
                                                    : 0x4ebf;
    std::fill_n(pixels, width * rows, bg);
    const int cx = width / 2, size = std::min(width, height);
    const int small = std::max(1, size / 120);
    const int cy = height / 2 - size / 10, u = std::max(1, size / 64);
    const int fit =
        (width * 3 / 4) / (6 * std::max(1, int(std::strlen(board))));
    text(board, cx, height / 2 - size / 3, std::clamp(fit, 1, small), dim);

    if (rgb) {
      thumbnail(rgb);
    } else {
      // Headphones, face and level marks. Muting closes the eyes.
      auto tile = [&](int x, int y, int w, int h, uint16_t c) {
        box(cx + x * u, cy + y * u, w * u, h * u, c);
      };
      tile(-7, -10, 14, 2, ink);
      tile(-11, -4, 22, 9, white);
      tile(-9, -6, 18, 13, white);
      tile(-9, -3, 18, 7, bg);
      tile(-8, -4, 16, 9, bg);
      for (int side : {-1, 1}) {
        tile(side * 8 - 2, -9, 4, 2, ink);
        tile(side * 11 - 1, -7, 2, 6, ink);
        tile(side * 13 - 2, -2, 4, 7, ink);
        tile(side * 4 - 1, muted ? 1 : -2, 2, muted ? 1 : 5, ink);
        for (int i = 0; i < 3; ++i) {
          int h = muted ? 1 : (i == 1 ? 8 : 4);
          tile(side * (18 + 3 * i) - 1, 1 - h / 2, 2, h, i == 1 ? ink : 0x33b0);
        }
      }
    }
    const char *label = title(state.mode);
    const int limit = (width * 9 / 10) / (6 * int(std::strlen(label)) - 1);
    text(label, cx, height / 2 + size / 9, std::min(size / 48, limit), white);

    const int y = height / 2 + size * 29 / 100;
    char percent[8];
    std::snprintf(percent, sizeof(percent), "%d%%", state.volume);
    text("VOL", cx - 32 * small, y, small, dim);
    text(percent, cx + 32 * small, y, small, white);
    box(cx - 19 * small, y - small, 38 * small, 2 * small, 0x21ca);
    box(cx - 19 * small, y - small, 38 * small * state.volume / 100, 2 * small,
        ink);

    const int bottom = height / 2 + size * 41 / 100;
    if (top + rows < bottom - 4 * small || top > bottom + 4 * small)
      return;
    char hint[32]{};
    if (state.mode == Mode::Offline)
      std::strcpy(hint, "USB LIVE SETUP");
    else if (state.mode == Mode::Ready || state.mode == Mode::Live ||
             state.mode == Mode::Muted || state.mode == Mode::Connecting)
      std::snprintf(hint, sizeof(hint), "%s%s%s TO %s", state.tap ? "TAP" : "",
                    state.tap && state.key ? " OR " : "",
                    state.key   ? state.key
                    : state.tap ? ""
                                : "USB",
                    state.mode == Mode::Ready ? "START" : "STOP");
    if (*hint) {
      const int fit_hint = (width * 9 / 10) / (6 * int(std::strlen(hint)));
      text(hint, cx, bottom, std::min(small, fit_hint), ink);
    }
  }
};
} // namespace board::view

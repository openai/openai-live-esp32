#pragma once

#include <stdint.h>

// Dense slots in the pinned Droid Sans Fallback cmap, shared by the host
// rasterizer and firmware. Gaps must still take the ordinary ASCII fallback.
typedef struct {
  uint16_t first, last;
} CjkRange;

static const CjkRange cjk_ranges[] = {
    {0x3000, 0x3003}, {0x3005, 0x3019}, {0x301C, 0x301F}, {0x3021, 0x3029},
    {0x3041, 0x3094}, {0x3099, 0x309E}, {0x30A0, 0x30F6}, {0x30FB, 0x30FE},
    {0x4E00, 0x9FA5}, {0xFF01, 0xFF5E}, {0xFF61, 0xFF9F}, {0xFFE0, 0xFFE6},
};

static inline int cjk_index(uint32_t c) {
  int offset = 0;
  for (unsigned i = 0; i < sizeof(cjk_ranges) / sizeof(cjk_ranges[0]); ++i) {
    const CjkRange r = cjk_ranges[i];
    if (c < r.first)
      break;
    if (c <= r.last)
      return offset + (int)(c - r.first);
    offset += r.last - r.first + 1;
  }
  return -1;
}

#if defined(LIVE_CJK_SIZE)
enum {
  CJK_SIDE = LIVE_CJK_SIZE,
  CJK_BITS = LIVE_CJK_BITS,
  // Pack across row boundaries. A 28-pixel 1-bit row saves four bits.
  CJK_BYTES = (CJK_SIDE * CJK_SIDE * CJK_BITS + 7) / 8,
};
#endif

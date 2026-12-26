#pragma once
#include "LiveFonts.h"
#ifdef LIVE_CJK_SIZE
#include "CjkLayout.h"
static_assert(CJK_BITS == 1 || CJK_BITS == 2, "Unsupported caption bit depth");
#endif

namespace live_caption_view {
#ifdef LIVE_CJK_SIZE
extern "C" const uint8_t _binary_live_cjk_bin_start[];

inline bool cjk_metrics(const lv_font_t *font, lv_font_glyph_dsc_t *d,
                        uint32_t c, uint32_t) {
  const int index = cjk_index(c);
  if (index < 0)
    return false;
  d->gid.src = _binary_live_cjk_bin_start + index * CJK_BYTES;
  d->adv_w = c >= 0xFF61 && c <= 0xFF9F ? CJK_SIDE / 2 : CJK_SIDE;
  d->box_w = d->box_h = CJK_SIDE;
  d->ofs_x = 0;
  d->ofs_y = (font->line_height - CJK_SIDE) / 2 - font->base_line;
  d->stride = 0; // LVGL convention for a continuous bitstream.
  d->format = CJK_BITS == 1 ? LV_FONT_GLYPH_FORMAT_A1 : LV_FONT_GLYPH_FORMAT_A2;
  d->is_placeholder = false;
  return true;
}

inline const void *cjk_bitmap(lv_font_glyph_dsc_t *d, lv_draw_buf_t *buf) {
  const auto *src = static_cast<const uint8_t *>(d->gid.src);
  if (d->req_raw_bitmap)
    return src;
  // LVGL supplies scratch space for just the current glyph.
  constexpr unsigned mask = (1u << CJK_BITS) - 1;
  for (int row = 0; row < CJK_SIDE; ++row) {
    auto *dest = buf->data + row * buf->header.stride;
    for (int col = 0; col < CJK_SIDE; ++col) {
      const int bit = (row * CJK_SIDE + col) * CJK_BITS;
      const auto level = src[bit / 8] >> (8 - CJK_BITS - bit % 8);
      dest[col] = (level & mask) * (255 / mask);
    }
  }
  return buf;
}
#endif

// Leave Roboto unchanged for controls and other labels.
template <const lv_font_t &Base> const lv_font_t &transcript_font() {
#ifdef LIVE_CJK_SIZE
  static const lv_font_t fallback = [] {
    lv_font_t f{};
    f.line_height = Base.line_height;
    f.base_line = Base.base_line;
    f.get_glyph_dsc = cjk_metrics;
    f.get_glyph_bitmap = cjk_bitmap;
    f.static_bitmap = 1;
    return f;
  }();
  static const lv_font_t captions = [] {
    lv_font_t f = Base;
    f.fallback = &fallback;
    return f;
  }();
  return captions;
#else
  return Base;
#endif
}

// Probe the same fallback chain LVGL uses for line breaking and drawing.
inline bool has_glyph(const lv_font_t *font, uint32_t c) {
  lv_font_glyph_dsc_t dsc{};
  return lv_font_get_glyph_dsc(font, &dsc, c, 0) && !dsc.is_placeholder;
}
} // namespace live_caption_view

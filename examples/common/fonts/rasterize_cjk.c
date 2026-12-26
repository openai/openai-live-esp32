// Host only. CMake verifies the exact Apache-2.0 input before invoking stb.
// The generated bitmaps are a modified subset of Droid Sans Fallback (NOTICE).
#include "CjkLayout.h"
#include <stdio.h>
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype_htcw.h"

static unsigned char ttf[4529044];

static int write_glyph(const stbtt_fontinfo *font, int c, FILE *out) {
  const int glyph = stbtt_FindGlyphIndex(font, c);
  const float scale = stbtt_ScaleForMappingEmToPixels(font, CJK_SIDE - 1);
  int x, y, right, bottom;
  stbtt_GetGlyphBitmapBox(font, glyph, scale, scale, &x, &y, &right, &bottom);
  const int w = right - x, h = bottom - y;
  if (!glyph || w > CJK_SIDE || h > CJK_SIDE)
    return 0;

  // Preserve bearings (especially for punctuation) and shift outliers just
  // enough to keep their descenders in the fixed cell.
  uint8_t alpha[CJK_SIDE * CJK_SIDE] = {0};
  uint8_t packed[CJK_BYTES] = {0};
  int top = y + (CJK_SIDE * 7 / 8);
  if (top + h > CJK_SIDE)
    top = CJK_SIDE - h;
  if (top < 0)
    top = 0;
  if (x + w > CJK_SIDE)
    x = CJK_SIDE - w;
  if (x < 0)
    x = 0;
  if (w && h)
    stbtt_MakeGlyphBitmap(font, alpha + top * CJK_SIDE + x, w, h, CJK_SIDE,
                          scale, scale, glyph);

  int ink = 0;
  for (int pixel = 0; pixel < CJK_SIDE * CJK_SIDE; ++pixel) {
    const int a = alpha[pixel];
    // Keep fine strokes at single-bit depth. Otherwise round to 4 levels.
    const int level = CJK_BITS == 1 ? a >= 105 : (a + 42) / 85;
    const int bit = pixel * CJK_BITS;
    packed[bit / 8] |= level << (8 - CJK_BITS - bit % 8);
    ink |= level;
  }
  return (ink || c == 0x3000) && fwrite(packed, 1, CJK_BYTES, out) == CJK_BYTES;
}

int main(int argc, char **argv) {
  if (argc != 3)
    return 1;
  FILE *in = fopen(argv[1], "rb");
  stbtt_fontinfo font = {0};
  if (!in || fread(ttf, 1, sizeof(ttf), in) != sizeof(ttf) ||
      fgetc(in) != EOF || !stbtt_InitFont(&font, ttf, 0))
    return 1;
  fclose(in);
  FILE *out = fopen(argv[2], "wb");
  if (!out)
    return 1;
  int count = 0;
  for (int c = 0x3000; c <= 0xFFFF; ++c) {
    const int index = cjk_index(c);
    if (index < 0)
      continue;
    if (index != count || !write_glyph(&font, c, out)) {
      fprintf(stderr, "Cannot rasterize U+%04X\n", c);
      return 1;
    }
    ++count;
  }
  printf("CJK captions: %d glyphs, %d bytes\n", count, count * CJK_BYTES);
  return fclose(out) != 0;
}

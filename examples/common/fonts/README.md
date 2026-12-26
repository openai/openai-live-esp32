# Shared UI and caption fonts

The caption examples use **Roboto Medium 2.138**, licensed
under [Apache-2.0](LICENSE). These are generated, uncompressed 4-bpp LVGL bitmap
subsets. Waveshare uses 18, 22, 28, and 36 px; M5Stack uses 16, 18, and 22 px. The SDK and
screenless Sonatino app do not depend on these fonts. See [NOTICE](NOTICE) for
copyright and modification attribution.

The subsets include ASCII, Latin-1 Supplement, Latin Extended-A, common
punctuation (including smart quotes, ellipsis, and dashes), euro/trademark,
up/down arrows, and mathematical minus. Narrow no-break space uses the
thin-space bitmap; nonbreaking hyphen uses the hyphen bitmap. Both retain their
original Unicode codepoints. Line heights at 16/18/22/28/36 px are 21/23/27/36/46 px,
including accent and descender bounds. Captions use 36 px on Waveshare and
22 px on M5Stack. Caption line spacing remains zero; turn spacing is 4 px on Waveshare and 2 px on M5Stack.

Before pagination, a display-only transcript copy goes through `CaptionText.hpp`:

1. Keep printable ASCII and Unicode glyphs present in the selected font.
2. Simplify known unsupported punctuation, spaces, and Latin letters to ASCII.
   Roboto 2 lacks left/right arrows, so those display as `<-` / `->`. Drop
   unsupported combining accents, joiners, and variation selectors.
3. Replace other unsupported scalars or malformed bytes with `?`.

The SDK's original UTF-8 transcript is unchanged. Replacements never expand the
byte buffer. No TrueType parser runs on the device.

## Chinese and Japanese captions

Roboto remains the primary font. The default caption fallback covers 20,902
Han characters (U+4E00–U+9FA5), including simplified and traditional Chinese
and Japanese kanji, plus common hiragana, katakana and punctuation. See
[`CjkLayout.h`](CjkLayout.h) for the exact ranges. The font uses one glyph
per code point. It does not provide regional glyph variants, every rare
ideograph, Korean Hangul or emoji. Use precomposed kana for voiced sounds.

On the first build, [CMake](Cjk.cmake) fetches
[DroidSansFallbackFull.ttf](https://android.googlesource.com/platform/frameworks/base/+/android-4.4_r1/data/fonts/DroidSansFallbackFull.ttf)
from the AOSP GitHub mirror (Android 4.4 r1, font version 1.00c,
[Apache-2.0](LICENSE)). It verifies SHA-256
`97320619b0f1ce4a7cda74cf064a0ce44ef3091287bc42755597e177cccf94c2`.
For an offline build, pass `-DLIVE_CJK_TTF=/absolute/path/DroidSansFallbackFull.ttf`
to `idf.py`. The same hash is required.

A native C compiler (`cc`, GCC or Clang) runs the [rasterizer](rasterize_cjk.c)
using the pinned LVGL component's stb_truetype header. The firmware reads
fixed-size cells from flash. LVGL needs at most 784 bytes of pixel data to
expand one cell to 8-bit opacity. The original line heights are unchanged.

| Caption example | Cell | Bits per pixel | Bitmap bytes in flash |
| --- | ---: | ---: | ---: |
| CoreS3 and StackChan | 24 px | 2 | 3,065,040 |
| Round Waveshare and Mosaico | 28 px | 2 | 4,171,860 |
| Waveshare launcher | 28 px | 1 | 2,085,930 |

For a smaller build without the extra download or native compiler, run
`idf.py -DLIVE_CJK=OFF build` in the prepared project. Restore it with
`idf.py -DLIVE_CJK=ON build`. The core SDK, Sonatino and StackChan Cinema
skip this step. On the Waveshare launcher, `live glyphs-test` displays
mixed-language samples without a Live session.

## Roboto source and regeneration

Use the **unhinted v2.138 release of Roboto 2**, not Roboto 3 or a moving branch.
The archive includes the Apache-2.0 license; its font metadata also names that
license, version 2.138, copyright 2011 Google Inc., and designer Christian
Robertson. The generator verifies both source hashes, the license hash, and
`lv_font_conv` 1.5.3 before writing any font files.

| Input | Source / SHA-256 |
| --- | --- |
| `roboto-unhinted.zip` | [Roboto 2 v2.138 release asset](https://github.com/googlefonts/roboto-2/releases/download/v2.138/roboto-unhinted.zip) |
| Archive hash | `70f64c718510a601fbcf752aafe644314dacaeb85474dc689c89787c4a72a728` |
| `Roboto-Medium.ttf` | `b398bb9c791ddb08f1063d9c874f98e8aadb99132043b2d272a9276cf90c465a` |
| Archive `LICENSE` (copied verbatim here) | `c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4` |

From the repository root, keep the downloaded source and converter outside the
checkout:

```sh
mkdir -p "$HOME/.cache/live-font-tools"
curl -fL https://github.com/googlefonts/roboto-2/releases/download/v2.138/roboto-unhinted.zip \
  -o "$HOME/.cache/live-font-tools/roboto-unhinted-v2.138.zip"
npm install --prefix "$HOME/.cache/live-font-tools" --ignore-scripts \
  --no-audit --no-fund --save-exact lv_font_conv@1.5.3
python tools/generate_caption_font.py \
  --archive "$HOME/.cache/live-font-tools/roboto-unhinted-v2.138.zip" \
  --converter "$HOME/.cache/live-font-tools/node_modules/.bin/lv_font_conv"
python -m unittest discover -s tests -p 'test_caption_font.py'
```

The Roboto C files are checked in and contain no local paths. Normal builds
use them directly. Tests inspect the character maps and bitmap bounds at every
size and cover the horizontal arrow fallback.

These notices apply to the Live Voice app fonts. The separately downloaded
launcher/LVGL may still contain OFL-licensed Montserrat and other fonts/assets;
they retain their own licenses. This does not make the complete vendor firmware
OFL-free.

# Shared UI fonts

The Waveshare UI uses Apache-2.0 Roboto and Droid Sans Fallback from
[`examples/common/fonts`](../../common/fonts/README.md). That directory contains
the generated C files, license, provenance, coverage, and regeneration steps.

`live glyphs-test` cycles through local samples for 30 seconds. It covers
smart quotes, accents, punctuation, unsupported characters and, with the
default build, Chinese and Japanese captions. It checks the selected font's real glyph descriptors for missing
glyphs and clipping, and does not send sample text to the API.

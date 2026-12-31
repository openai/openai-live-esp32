# Round Waveshare 1.75C Live Voice

> **Experimental project. Not officially supported by OpenAI.**

This example builds the [round Waveshare app](../waveshare_round) for the
**Waveshare ESP32-S3-Touch-AMOLED-1.75C**, the enclosure version with a fitted
speaker and battery. The application sources, `sdkconfig.defaults` and
partition layout are the ones in `examples/waveshare_round`; this directory
only selects the 1.75C board support package.

The two boards share the CO5300 panel, CST9217 touch controller, ES7210
microphones and ES8311 speaker codec, but not their pins. Their firmware
images are not interchangeable.

| Signal | 1.75 | 1.75C |
| --- | --- | --- |
| Panel reset | GPIO39 | GPIO1 |
| Touch reset | GPIO40 | GPIO2 |
| I²S MCLK | GPIO42 | GPIO16 |

The codecs and microphones take their 3.3 V supply from AXP2101 ALDO1. The
board support package does not configure the PMIC, so this build selects
3.3 V and enables ALDO1 when it finds the rail off.

The 1.75C carries 32 MB of flash. This build keeps the 16 MB configuration of
the round example and uses only the first 16 MB.

## Build and flash

Follow the [round Waveshare guide](../waveshare_round/README.md) for the
toolchain, credential files, backup and USB commands, with these names:

```sh
python tools/prepare_waveshare_round_c.py \
  --key-file "$HOME/.config/openai-live-esp32/api-key" \
  --wifi-file "$HOME/.config/openai-live-esp32/wifi.json"
export LIVE_VOICE_PRIVATE_DIR="$HOME/.cache/openai-live-waveshare-round/private"
export LIVE_PEER_DEPS_DIR="$HOME/.cache/openai-live-waveshare-round/vendor/peer"
idf.py -C examples/waveshare_round_c build
```

A full backup of this board is 32 MB: use `read_flash 0 0x2000000`.

## Validation

The following hardware checks used one physical 1.75C (ESP32-S3 rev v0.2,
8 MB PSRAM, 32 MB flash) running an ESP-IDF 5.5.6 build on 2026-12-25. That
build predates the Chinese and Japanese caption fallback and the ALDO1 setup;
the current sources have been built but not yet run on the board. ALDO1 was
already on in the test unit, left by earlier firmware and kept by the
battery-backed PMIC, so start-up with the rail off is untested.

A user confirmed the display and the touch Start button. Wi-Fi joined a saved
profile and the HTTPS preconnection was ready in about 1.2 seconds. A user
heard the diagnostic tone from the fitted speaker. The local jitter test
submitted 300 packets / 144,000 samples with no queue drops, DMA starvation
events, or rebuffering. The burst test completed with no drops, one rebuffer
and 20 DMA starvation events. Five transport create/destroy cycles returned to
14 tasks with stable free heap. A user confirmed a real Live conversation
started from the touch button: transcript events arrived for both sides and
the reply was audible. That build's Latin-only caption font drew the user's
Mandarin as `?`. Three reconnects after Stop took 1.04–1.07 seconds each and
delivered final usage events; each returned to 14 tasks with 86.7–92.3 KB of
free internal heap. These short tests do not establish long-duration leak
freedom.

One session started without a known touch or USB command. It did not recur in
several hours of further testing and its cause is unknown.

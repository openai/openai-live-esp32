# OpenAI Live on Bouffalo boards

| Example | SDK board | Display and controls | Codec | Capture slots | Speaker volume |
| --- | --- | --- | --- | --- | --- |
| [BL618DG Sirius](../bl618dg_sirius) | `bl618dg_sirius` (AP) | 1024×600, side-by-side transcripts, GT911 touch and UART | JY6316 | MIC 2/3 mixed, REF 0 | 72% |
| [BL616CL AVE V10](../bl616cl_ave) | `bl616cl_ave_v10` | 320×480 DBI, stacked transcripts, GT911 touch and UART | ES8388 | MIC 1, REF 0 | 80% |

The BSP configures the codec and PCM slots. The apps share the LVGL widgets
in this directory and the [Bouffalo Live component](../../components/live_bouffalo).
It uses 16 kHz Opus audio and the hardware playback reference for Speex echo
cancellation. The bundled fonts cover Latin text.

## Build and flash

The apps require the board BSPs, PCM session API, and libpeer's checked SDP,
regular ICE nomination, and data-channel open APIs. The builds were tested
with Bouffalo SDK revision `6d0841ec1271601d22387ed4b9f061127decebbd` and the
`riscv64-unknown-elf` GCC 14.3 toolchain.

For a cloud build, save a Live-enabled API key on one line in a private file
outside the checkout. The firmware embeds the key. Keep the file, build
output, and flash backups private. `live_check` can run without a key.

```sh
# From the repository root.
export BL_SDK_BASE=/path/to/bouffalo_sdk
export LIVE_BOUFFALO_API_KEY_FILE=/path/to/private/api-key
umask 077
make -C examples/bl618dg_sirius -j8
make -C examples/bl616cl_ave -j8
```

The default build directories are `build-bl618dg_sirius` for Sirius and
`build-bl616cl_ave_v10` for AVE. With a compatible bootloader and
partition table, flash the application image from `build_out/` at the `FW`
address in `flash_prog_cfg.ini`. To flash the SDK bootloader and partition
table as well, run `make flash COMX=/dev/serial/by-id/<board-port>` from the
app directory.

To use an HTTPS signaling proxy, build with `LIVE_BOUFFALO_SIGNAL_HOST`,
`LIVE_BOUFFALO_SIGNAL_PORT`, and `LIVE_BOUFFALO_CA_FILE` if the proxy needs
a custom PEM trust store. Use a separate build directory such as
`BUILD_DIR=build-proxy`. The proxy must accept the Live JSON SDP offer
at `POST /v1/live/sessions` and return the SDP answer.

## Run

Open the console at **2,000,000 baud** and connect with
`wifi_sta_connect "SSID" "PASSWORD"`. Use 2.4 GHz Wi-Fi for AVE.
Wait for `Live Wi-Fi ready`. For playback tests, run `wifi_sta_ps_off`
to reduce receive latency.

After a cold boot, set the board clock with `live_time` before connecting
to the service. HTTPS verifies the certificate chain, hostname, and dates.
Get Unix seconds from a trusted host clock with `date -u +%s` on Linux.

```text
live_time <unix_seconds>
live_start
```

Wait for `Live event: session.started` before speaking. Run `live_stop`
to close the session. On either board, panels with GT911 touch offer
**Start** and **Stop**.

## Test on the board

Run `live_check` for a three-second microphone-to-speaker loopback through
AEC and Opus. The check drains playback before reporting its result. When
Wi-Fi has an IP address, it also checks the local audio and data SDP offer.

During a call, run `live_display_check 60` to request full-screen redraws
at up to 10 Hz for 60 seconds. The command reports the rendered frame count
and free heap. Run `live_stop` to collect session and audio counters.

- `finalized=1` means the server confirmed `session.closed`.
- `tx` and `tx_submit_errors` count audio submissions accepted and rejected
  by libpeer. The `rx` counter counts RTP packets passed to playout.
- `Live playout` reports decoded packets, application drops, late packets,
  milliseconds of Opus loss concealment, and playback starvations.

Sirius completed OpenAI Live calls over 5 GHz Wi-Fi.

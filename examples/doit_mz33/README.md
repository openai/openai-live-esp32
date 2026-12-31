# DOIT MZ33 Live Voice

> **Experimental project. Not officially supported by OpenAI.**
> Build-tested with synthetic credentials. Physical validation is pending.

This standalone example targets the **DOIT MZ33-JJYX-S3-7014** (Bumblebee)
with an ESP32-S3, 16 MB flash, octal PSRAM, a 7014 audio front end and a
360 × 360 round JD9855 display. It uses the shared Live WebRTC client, Wi-Fi
manager and caption renderer. It requires the 7014 to already have compatible
firmware. Flashing the ESP32-S3 does not update the 7014.

## Build

Activate ESP-IDF 5.5.6 with ESP32-S3 tools. A native C compiler is required for
the default Chinese and Japanese captions. Keep two private files outside the
checkout under `$HOME/.config/openai-live-esp32/` with permissions `600`:

- `api-key` contains your API key on a single line.
- `wifi.json` contains `{"ssid":"YOUR_SSID","password":"YOUR_PASSWORD"}`.

Run from the repository root:

```sh
python -m pip install 'idf-component-manager==2.5.2'
cache="$HOME/.cache/openai-live-doit-mz33"
python tools/prepare_doit_mz33.py --cache "$cache" \
  --key-file "$HOME/.config/openai-live-esp32/api-key" \
  --wifi-file "$HOME/.config/openai-live-esp32/wifi.json"
export LIVE_VOICE_PRIVATE_DIR="$cache/private"
export LIVE_PEER_DEPS_DIR="$cache/vendor/peer"
idf.py -C examples/doit_mz33 build
```

Preparation verifies the pinned DOIT archive and extracts the UART and panel
drivers into `$cache/vendor/doit`. See the [dependency lock](dependencies.lock)
and [third-party notices](../../THIRD_PARTY_NOTICES.md#doit-mz33-integration).
Rerun preparation and rebuild after changing credentials or model settings.

## Back up and flash

**Flashing replaces the partition table and existing application.** The
standalone factory partition overlaps the vendor firmware layout. Save the
entire 16 MB flash privately before switching. Replace `YOUR_PORT` with the
board's USB serial port and use a new backup filename for each device.

```sh
umask 077
python -m esptool --port YOUR_PORT read_flash 0 0x1000000 \
  "$LIVE_VOICE_PRIVATE_DIR/factory-backup.bin"
```

Check that the backup completed before continuing.

```sh
idf.py -C examples/doit_mz33 -p YOUR_PORT flash monitor
```

The firmware embeds your API key and Wi-Fi credentials. Keep firmware, flash
backups, build directories and logs private. See [SECURITY.md](../../SECURITY.md).

## Controls and privacy

After Wi-Fi connects, briefly press and release the power key to start.
Repeat to stop. Avoid holding the key during reset because GPIO0 selects the
boot mode. The app ignores holds of two seconds or longer. It never drives
the power latch. Touch, local wake words, music and camera controls are outside
this example.

The 7014 can stream microphone packets locally whenever powered. The ESP32
discards idle packets and starts a Live session only on request. After 30
seconds of inactivity, standby keeps the session open and speech can wake it.
Use mute to silence outgoing audio or stop to close the session. A new
session starts unmuted.

Use a USB Serial/JTAG terminal with LF or CRLF line endings.

| Command | Action |
| --- | --- |
| `live start`, `live stop` | Start or close a session |
| `live mute`, `live unmute` | Silence or resume microphone transmission |
| `live status` | Report Wi-Fi, session, packet, microphone and playback counters |
| `live audio-test` | Run a three-second local audio test while idle |

## Hardware integration

| Function | ESP32-S3 GPIO |
| --- | --- |
| 7014 UART1, 2 Mbaud | TX 18, RX 17 |
| JD9855 QSPI on SPI3 | Clock 4, CS 7, D0–D3 6/5/2/3 |
| Panel reset and backlight | 1 and 11 |
| Active-low power key | 0, input with pull-up |

The adapter decodes the 7014 microphone's Opus packets to 24 kHz mono PCM
for the SDK. It requests the front end's AEC mode and sets output volume to
25%. A two-phase filter converts replies to 16 kHz mono PCM for paced UART
playback. Caption pages show the user in cyan and the assistant in amber.

## Hardware validation checklist

Record the PCB and 7014 firmware revisions, ESP-IDF version and Git commit.
Keep credentials, session identifiers and conversation text out of reports.

1. Confirm the panel orientation, colors, idle prompt and Wi-Fi connection.
2. Run `live audio-test` and check for the tone and a microphone response.
3. Start a call with a short press. Verify both voices, caption pagination,
   Chinese glyphs, and increasing transmit and receive counters.
4. Test mute and unmute, standby and wake, then stop and reconnect. Check
   that no audio from the previous session plays on reconnect.

# DOIT MZ33 Bumblebee speaker

> **Experimental project. Not officially supported by OpenAI.**
> Build-tested with synthetic credentials. Physical validation is pending.

This example builds the **MZ33-JJYX-S3-7014** speaker application for the
ESP32-S3 with 16 MB flash, octal PSRAM, a round 360 × 360 JD9855 panel,
CST816D touch and a 7014 audio front end. It uses the original product UI,
board drivers, controls, animations and resource image from a
[pinned DOIT commit](https://github.com/doit-open-org/dahuangfeng-xiaozhi/tree/a8a633860465ba8a91ffaad9b4a031c93c5e6487).

WebRTC uses the Live protocol, ESP-IDF adapter and peer transport in this
checkout. The product routes microphone and playback through the 7014 and
sends transcript updates to the home screen. DOIT also supplies an optional
WebSocket transport. Live mode skips Xiaozhi cloud activation, startup OTA
checks and remote MCP registration. The 7014 needs compatible factory firmware.

## Prepare and build

Activate ESP-IDF 5.5.6 with ESP32-S3 tools on Linux. Keep an API key on a
single line in a private file outside the repository. From the SDK root:

```sh
umask 077
python -m pip install 'idf-component-manager==2.5.2'
cache="$HOME/.cache/openai-live-doit-mz33-product"
python tools/prepare_doit_mz33.py --cache "$cache" \
  --key-file "$HOME/.config/openai-live-esp32/api-key"
cd "$cache/firmware"
idf.py @firmware/doit/MZ33-JJYX-S3-7014/live.cfg build
```

With no saved network, follow the speaker's Wi-Fi setup prompt. To seed an
empty network list, add `--wifi-file "$HOME/.config/openai-live-esp32/wifi.json"`
to the preparation command. The file accepts
`{"ssid":"YOUR_SSID","password":"YOUR_PASSWORD"}`. Saved profiles and
explicit pairing from the settings page take precedence.

Run the preparation command again after changing credentials or updating the
checkout. The generated project is in `$cache/firmware`. Keep the SDK checkout
in place because the project links directly to its components. The product's
GMF dependencies supply the audio codec. The preparation script leaves the
SDK's own component manifest unchanged.

Use the same argument file for every IDF command. To change settings, run:

```sh
idf.py @firmware/doit/MZ33-JJYX-S3-7014/live.cfg menuconfig
```

Under **Xiaozhi Assistant**, select **Default Language** (Chinese or English),
**OpenAI Live Transport** (WebRTC or WebSocket) and **OpenAI Base URL**.
Only configure a trusted HTTPS endpoint because it receives the API key.
Settings persist in `sdkconfig.live`. The WebRTC build accepts `LIVE_MODEL`
and `LIVE_RESPONSES_MODEL` during preparation. WebSocket uses the vendor's
session configuration.

## Back up and flash

**Switching from the earlier standalone demo requires a full flash.**
The product uses an OTA data partition at `0xd000`, an application at
`0x20000` and a 10 MiB `doit_assets` partition at `0x510000`. The NVS partition
also changes size and the application may reset stored settings. Keep a
private, full backup before switching. Do not use `app-flash` for this migration.

Close the serial monitor and replace `YOUR_PORT` with the speaker's port.
Choose a fresh backup filename for each device.

```sh
port=YOUR_PORT
backup="$cache/private/mz33-$(date +%Y%m%d-%H%M%S).bin"
python -m esptool --chip esp32s3 --port "$port" read_flash 0 0x1000000 "$backup"
wc -c "$backup"
```

After verifying that the backup succeeded and contains 16,777,216 bytes,
run this command from `$cache/firmware`:

```sh
idf.py @firmware/doit/MZ33-JJYX-S3-7014/live.cfg -p "$port" build flash monitor
```

The firmware embeds credentials. Keep the cache, firmware, logs and backups
private. Review [credential handling](../../SECURITY.md) and [third-party
notices](../../THIRD_PARTY_NOTICES.md#doit-mz33-integration) before distribution.

## Use the speaker

Swipe up on the home screen for the radial menu. Open music, alarms,
countdown or settings. Settings include AI mode, scheduled shutdown, network
setup and device information. The product uses its own touch and key actions.
The earlier demo's USB `live` commands are unavailable.

| Control | Home | Music |
| --- | --- | --- |
| Power key | Close the volume overlay or start/stop Live | Play/pause |
| Mode key | Open music | Pause and return home |
| Double-click Mode | — | Switch Bluetooth / TF card |
| Volume + / − | Adjust volume | Adjust volume |
| Hold Volume + / − | — | Previous / next track |

The 7014 wake word can also start a call when AI mode is enabled. An active
call transmits microphone audio and can incur API charges. End it with the
power key. Home captions follow the latest user or assistant transcript.

## Hardware validation checklist

Record the PCB and 7014 revisions, SDK commit and IDF version. Remove keys,
Wi-Fi information, session identifiers and conversation text from reports.

1. Check boot animation, touch orientation, menu navigation and both languages.
2. Test first-time pairing, restart, saved Wi-Fi and manual network setup.
3. Start by key and wake word. Check speech, captions, stop and a fresh call.
   Exercise WebRTC for several minutes and check for ICE consent timeouts.
4. Test volume, Bluetooth and TF playback, track selection, spectrum display
   and returning from a voice session to music.
5. Check alarms, countdown, battery indication, lights and scheduled shutdown.

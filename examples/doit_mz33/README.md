# DOIT MZ33 Bumblebee speaker

> **Experimental project. Not officially supported by OpenAI.**

This directory is the ESP-IDF project for the **DOIT MZ33-JJYX-S3-7014**.
It targets an ESP32-S3 with 16 MB flash, octal PSRAM, a round 360 × 360
JD9855 panel, CST816D touch and a 7014 audio front end. Keep the compatible
factory firmware on the 7014. This project programs the ESP32-S3.

**[Watch the DOIT MZ33 Bumblebee speaker demo on YouTube Shorts](https://www.youtube.com/shorts/N0BItqUNIO8)**

[![DOIT MZ33 Bumblebee speaker demo](https://i.ytimg.com/vi/N0BItqUNIO8/hqdefault.jpg)](https://www.youtube.com/shorts/N0BItqUNIO8)

## Explore the application

| To change | Start here |
| --- | --- |
| Boot and session state | [`app_main`](main/main.cc) → [`Application::Start` and `MainEventLoop`](main/application.cc) |
| WebRTC, microphone and captions | [Live adapter](main/protocols/openai_live.cc), [Opus input](main/protocols/live_mic.h), [shared SDK](../../components/live_esp32/) |
| WebSocket | [WSS transport](main/protocols/live_websocket.cc), [session and events](main/protocols/live_ws_events.h) |
| Home screen and controls | [Home view](ui/page/home/vw_home.c), [all 16 LVGL pages](ui/page/), [page manager](ui/page_manager/) |
| Screen text | [English](main/assets/locales/en-US/language.json), [Chinese](main/assets/locales/zh-CN/language.json) |
| Keys, power, display and touch | [Board initialization](firmware/doit/MZ33-JJYX-S3-7014/mz33_s3_701.cc), [pin assignments](firmware/doit/MZ33-JJYX-S3-7014/config.h) |
| Audio and device events | [7014 adapter](components/vb_adapter/), [audio service](main/audio/audio_service.cc) |
| Expressions and animations | [Product assets](firmware/doit/MZ33-JJYX-S3-7014/assets/SYS/), [image builder](firmware/doit/MZ33-JJYX-S3-7014/tools/build_mmap_assets.py) |

The speaker uses the Live SDK in this checkout for WebRTC. Both transports
send transcript updates to the home screen. Live mode skips Xiaozhi cloud
activation, startup OTA checks and remote MCP registration.

## Prepare and build

Activate ESP-IDF 5.5.6 with ESP32-S3 tools on Linux. Store your API key on
one line in a private file outside the repository. From the SDK root run

```sh
umask 077
python -m pip install 'idf-component-manager==2.5.2'
cache="$HOME/.cache/openai-live-doit-mz33-product"
python tools/prepare_doit_mz33.py --cache "$cache" \
  --key-file "$HOME/.config/openai-live-esp32/api-key"
export LIVE_VOICE_PRIVATE_DIR="$cache/private"
export LIVE_PEER_DEPS_DIR="$cache/vendor/peer"
cd examples/doit_mz33
idf.py build
```

Preparation writes the private credential header and fetches the SDK's pinned
peer dependencies. All product sources and assets are in this checkout.
ESP-IDF resolves registry components on the first build. In a new shell,
activate ESP-IDF and repeat the cache variable and exports. Run preparation
again after changing credentials or updating peer dependencies.

With no saved network, follow the speaker's Wi-Fi setup prompt. To seed an
empty network list, add `--wifi-file "$HOME/.config/openai-live-esp32/wifi.json"`
to the preparation command. The file accepts
`{"ssid":"YOUR_SSID","password":"YOUR_PASSWORD"}`. Saved profiles and
explicit pairing from the settings page take precedence.

## Configure and debug

Run `idf.py menuconfig` in this directory. Under **DOIT MZ33** select
**Default Language** (Chinese or English), **OpenAI Live Transport** (WebRTC
or WebSocket) and **OpenAI Base URL**. Only configure a trusted HTTPS endpoint
because it receives the API key. WebRTC accepts `LIVE_MODEL` and
`LIVE_RESPONSES_MODEL` during preparation. WebSocket uses
[its own session configuration](main/protocols/live_ws_events.h).

The build creates `sdkconfig.live`, `build/assets/lang_config.h`,
`build/xiaozhi.elf` and `build/doit_assets.bin`. Edit source files in this
directory and run `idf.py build` again. For debugging, set breakpoints in
`Application::Start` and `OpenAiLive::Poll`. Use `idf.py -p YOUR_PORT monitor`
for serial output. Treat logs and build artifacts as private.

If you used the earlier external project, copy your own `sdkconfig.live`
from `$cache/firmware/` here before the first build to retain your language
and transport selections. Review any local source edits there separately.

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
run the following from `examples/doit_mz33`.

```sh
idf.py -p "$port" build flash monitor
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

When AI mode is enabled, the 7014 wake word starts a call from idle.
Say the wake word again during a reply to stop playback and ask a new
question in the same session. The power key ends the call. An active call
can incur API charges.

### Microphone and playback

Both transports discard microphone recordings during assistant speech.
The device supplies locally generated silence every 20 ms to keep the
[Live input stream](https://developers.openai.com/api/docs/guides/live-conversations)
running. Packet counters continue to increase. The 7014 must still report
wake words during playback.

[Playback detection](main/protocols/live_playback.h) uses decoded PCM levels,
queued audio duration and a 400 ms quiet interval. On a wake event the
speaker clears its playback buffers, resumes microphone input and drops
trailing assistant audio until a quiet interval. This is a local interruption.
It does not confirm that server generation or delegated work stopped.
A long pause within a reply can be mistaken for the end of speech.

## Hardware validation checklist

The product owner reported a successful device test of the earlier full
application. Repeat the following checks for a new build. Record the PCB and 7014 revisions, SDK commit and IDF version. Remove keys,
Wi-Fi information, session identifiers and conversation text from reports.

1. Check boot animation, touch orientation, menu navigation and both languages.
2. Test first-time pairing, restart, saved Wi-Fi and manual network setup.
3. Start by key and wake word. Check speech, captions, stop and a fresh call.
   During a long reply, check that nearby speech is ignored, then say the
   wake word and ask a new question. Verify that playback stops, the session
   stays open and the new reply plays. Repeat on both transports. Exercise
   WebRTC for several minutes and check for ICE consent timeouts.
4. Test volume, Bluetooth and TF playback, track selection, spectrum display
   and returning from a voice session to music.
5. Check alarms, countdown, battery indication, lights and scheduled shutdown.

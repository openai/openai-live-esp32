# LILYGO T-Keyboard Voice + OpenAI Live

> **Experimental project. Not officially supported by OpenAI.**

This example integrates the LILYGO T-Keyboard Voice board with this repository's
ESP-IDF `live_esp32` adapter. It targets an ESP32-S3-WROOM-1 N16R8-class board
with 16 MB flash, 8 MB octal PSRAM, five 128 × 128 GC9107 displays, five
hardware keys, an ES7210 microphone codec, an ES8389 speaker codec, and an
AXP2101 power manager.

The board support code is included in this example under `board/`. Only the
third-party board libraries remain external. Set `TKEYBOARD_DEPS_DIR` to the
cache containing `SensorLib`, `ButtonSense`, and `LovyanGFX`.

## Required versions

Use ESP-IDF **5.5.6**. This SDK's peer component and the T-Keyboard repository's
Arduino component are pinned for the ESP-IDF 5.5.x line. The ESP-IDF 6.x
installation is not the supported build environment for this example.

The board driver source is included in this repository under `board/`. Set
`TKEYBOARD_DEPS_DIR` to the external third-party dependency cache; the cache
contains `SensorLib`, `ButtonSense`, and `LovyanGFX`.

The example keeps the board's validated 48 kHz stereo audio configuration and
converts to the Live adapter's 24 kHz signed 16-bit mono PCM interface in
`main/LiveAudio.cpp`.

## Prepare dependencies

From this repository root, prepare the pinned WebRTC dependencies outside the
checkout:

```sh
export TKEYBOARD_DEPS_DIR="/path/to/t-keyboard-deps"
export LIVE_PEER_DEPS_DIR="$HOME/.cache/openai-live-t-keyboard/vendor/peer"
export LIVE_VOICE_PRIVATE_DIR="$HOME/.cache/openai-live-t-keyboard/private"
python tools/prepare_peer.py "$LIVE_PEER_DEPS_DIR"
```

On Windows PowerShell:

```powershell
$env:TKEYBOARD_DEPS_DIR = "C:\path\to\t-keyboard-deps"
$env:LIVE_PEER_DEPS_DIR = "$HOME\.cache\openai-live-t-keyboard\vendor\peer"
$env:LIVE_VOICE_PRIVATE_DIR = "$HOME\.cache\openai-live-t-keyboard\private"
python tools\prepare_peer.py $env:LIVE_PEER_DEPS_DIR
```

The preparation step creates the pinned `usrsctp`, `libsrtp`, and Mbed TLS
sources used by `live_peer`.

## Official OpenAI configuration

This example uses the official OpenAI Live API directly:

```text
POST https://api.openai.com/v1/live/sessions
POST https://api.openai.com/v1/live/connections
```

The API key and Wi-Fi credentials are supplied through a private
`live_voice_secrets.h` file outside the repository. Create it with your local
provisioning workflow and place it under `LIVE_VOICE_PRIVATE_DIR`. It must
provide `LIVE_API_KEY`, `LIVE_WIFI_SSID`, `LIVE_WIFI_PASSWORD`, and `LIVE_MODEL`.

The build reads the generated header through `LIVE_VOICE_PRIVATE_DIR`. The
private cache can be located anywhere outside this repository.

The Wi-Fi credentials are read from the same private header:

```cpp
LIVE_WIFI_SSID
LIVE_WIFI_PASSWORD
```

## Build

On Windows, the included script uses ESP-IDF 5.5.6, prepares the peer cache if
needed, and builds the example:

```powershell
powershell -ExecutionPolicy Bypass -File examples\t_keyboard_voice\build.ps1
```

To build, flash, and monitor in one command:

```powershell
powershell -ExecutionPolicy Bypass -File examples\t_keyboard_voice\build.ps1 -Port COM5
```

The script uses the paths in `TKEYBOARD_DEPS_DIR`, `LIVE_PEER_DEPS_DIR`, and
`LIVE_VOICE_PRIVATE_DIR`. The board dependency and private caches can be located
anywhere outside this repository.

Manual build commands are:

```sh
idf.py -C examples/t_keyboard_voice set-target esp32s3
idf.py -C examples/t_keyboard_voice build
```

Flash and monitor:

```sh
idf.py -C examples/t_keyboard_voice -p YOUR_PORT flash monitor
```

PowerShell example:

```powershell
idf.py -C examples/t_keyboard_voice -p COM5 flash monitor
```

## UI and five-panel layout

The panels are assigned as follows:

```text
KEY1: session/status panel
KEY2: AI response panel
KEY3: black-background 3D point-cloud Orb
KEY4: user input panel
KEY5: Astra-style launcher and application UI
```

KEY2 and KEY4 use dark Material-style chat bubbles. Text is measured with the
actual LovyanGFX font, wrapped by pixel width, clipped to the bubble bounds, and
limited to three lines per bubble. A new bubble grows from the bottom while the
existing bubbles move upward once. Incremental transcript updates replace the
current message group instead of creating duplicate bubbles.

KEY3 uses a procedural point-cloud Orb adapted from MooncakeUI's
`l1_thinking_orb` example. It renders into a PSRAM RGB565 buffer on a black
background. KEY3 clicks select the Orb modes in a deterministic order and do
not run the local audio test.

The Astra launcher uses the Glass AstraPort icon resources, animated tile
selection, app entry/exit transitions, smooth list scrolling, and a status bar
with time, Wi-Fi, battery, and charging state. Its applications are:

```text
VOICES → NETWORK → DEVICE → SETTINGS
```

The `VOICES` application provides a visible voice list. The `NETWORK` page
shows SSID, IP, RSSI, Wi-Fi state, and the asynchronous OpenAI HTTP ping status
code. The `DEVICE` page shows AXP2101 battery telemetry. `SETTINGS` provides
language, microphone gain, speaker volume, screen brightness, Orb speed, idle
timeout, Wi-Fi reconnect, reset, firmware information, and power-off actions.

The obsolete robot GIF assets and GIF decoder are intentionally not part of this
example. KEY3 is procedural, so no embedded GIF files, runtime GIF decoder, or
LVGL GIF configuration is required.

## Controls

| Key | Short press | Long press |
|---|---|---|
| KEY1 | Back from an app; start/stop Live on launcher home | Return to launcher home |
| KEY2 | Mute/unmute Live; decrease a setting value | — |
| KEY3 | Select the next Orb mode; increase a setting value | — |
| KEY4 | Board power-key function | — |
| KEY5 | Select the next launcher/app-list/detail item | Enter or confirm the selected item |

The five displays show the latest status or transcript block. Serial output uses
115200 baud.

## Source and dependency organization

```text
board/                    Vendored LILYGO T-Keyboard board drivers
board/components/         Thin wrappers for external board libraries
main/main.cpp              Application, keys, Live setup, telemetry
main/LiveAudio.cpp         48 kHz board audio ↔ 24 kHz Live PCM conversion
main/AstraUi.cpp/.hpp     KEY5 launcher and Astra-style application UI
main/AstraPortIcons.*     Launcher icon bitmaps
main/FaceAnimation.cpp    KEY3 Orb animation and state mapping
main/MooncakeOrbGeometry.* Point-cloud Orb geometry adapted from MooncakeUI
main/MooncakePanels.*     KEY2/KEY4 chat bubbles and transcript layout
```

The generated API-key header, firmware image, build directory, serial logs, and
screen captures may contain credentials or private conversations. Keep them
outside the repository and never publish them.

`MooncakeOrbGeometry.cpp` retains the MIT attribution from the MooncakeUI
`l1_thinking_orb`/thinking-orbs implementation. The launcher icon resources are
adapted from the supplied AstraPort resources and are kept in
`main/AstraPortIcons.cpp`.

## Chinese UI and voice selection

The display uses the LovyanGFX `efontCN_16` font already bundled by the
T-Keyboard driver dependency. UI text is bilingual rather than replacing one
language with the other: status messages show Chinese and English on separate
lines, transcript labels show `你 / USER` and `助手 / ASSISTANT`, and mixed text
is wrapped using separate CJK and Latin widths.

The Live voice is selected in `main/main.cpp`:

```cpp
constexpr const char *LIVE_VOICE = "marin";
```

It is copied into the Live session configuration and applies to the next
session. Change it, rebuild, and flash to switch voices. Common Live voice names
include `marin`, `cedar`, `alloy`, `ash`, `ballad`, `coral`, `echo`, `sage`,
`shimmer`, and `verse`; availability depends on the selected Live model and
OpenAI account. The voice cannot be changed safely in the middle of an active
session, so stop and start after changing it.

- The API key is embedded in the application image. Keep the generated header,
  firmware, and build directory private.
- `components/live_esp32` is initialized once. Start/stop operations are
  asynchronous and can be repeated after a session closes.
- The board codec remains at 48 kHz because that configuration has already been
  validated by the device repository. Live audio is 24 kHz mono.
- The board's Arduino-based drivers are reused from the external device
  checkout; they are not copied into this SDK repository.
- This integration uses the official Live WebRTC API directly. It does not use
  a Responses-only relay.
- Responses delegation, custom hardware tools, and speech standby are not
  enabled in this basic official-API build.

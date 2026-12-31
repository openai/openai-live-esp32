# Live Voice with ESP Board Manager

Run one Live Voice application on different audio boards. [ESP Board Manager](https://github.com/espressif/esp-board-manager) (BMGR) supplies the codec, power controls, I2S configuration and pin assignments. The example uses the same [audio callbacks](main/Audio.cpp) on every board and discovers its optional display, touch panel, buttons, feedback devices and camera definition at startup.

For example, ask a Korvo board with an RGB LED to "turn the light blue for three seconds". On ESP-Mosaico, ask it to "vibrate for 300 milliseconds". With a camera module installed, ask "What do you see in front of you?" You can also try the commands locally without a network connection or an API key.

## Build

Activate the ESP-IDF environment for your chip. Install [esp-bmgr-assist](https://docs.espressif.com/projects/esp-board-manager/en/latest/tools/esp-bmgr-assist.html) once in that Python environment.

```sh
python -m pip install esp-bmgr-assist
```

From the Live repository root, select a board and build the firmware.

```sh
cd examples/bmgr
idf.py bmgr -b esp32_s3_korvo_2_3
idf.py build
```

Run `idf.py bmgr -l` to browse the board package. Check the [audio requirements](#board-requirements) before choosing another board. For a custom board at `/path/to/boards/my_board/board_info.yaml`, use `idf.py bmgr -b my_board -c /path/to/boards`.

The first build needs network access. Assist loads the BMGR extension from the project dependencies. BMGR generates the board configuration in `components/gen_bmgr_codes`. CMake runs the existing Live peer preparation tool in `build/live-peer` or uses the prepared directory specified by `LIVE_PEER_DEPS_DIR`.

For subsequent builds, run `idf.py build`. To switch boards, save any local `sdkconfig` changes, activate the matching ESP-IDF environment and repeat the selection and build commands with the new ID. Use separate project copies for parallel builds because the generated board files and `sdkconfig` are shared within a project.

Back up the existing firmware before flashing. Verify the target serial port and use the flash command printed by the build.

## Start a voice session

1. Open a private 115200 baud serial terminal with LF or CRLF line endings. Disable local echo and logging. Check the board ID with `live status`.
2. Enter `live setup save` for a personal development board or `live setup` for this boot only. Wait for `setup ready`, then send the Wi-Fi SSID, Wi-Fi password and OpenAI API key as three separate lines in that order, within 10 seconds per line.
3. Saving restarts the board. Wait for **READY**. A saved profile reconnects on subsequent boots. The board waits for you to start each call.
4. Tap the screen once or press AI or SET. Wait for **MIC ON**, then ask "What board am I using?" or "Set the volume to forty percent." Tap or press again to end the session and wait for **READY**.

Starting a call streams microphone audio to OpenAI and can incur charges. On camera-equipped boards, visual requests can also send a photo to OpenAI. The console equivalents are `live start` and `live stop`. Use the MUTE key or `live mute` and `live unmute` to control the microphone. You can use `live timing` and `live diagnostics` to investigate connection problems. A line such as `tool=set_volume ok=1` confirms execution on the board.

### Saved settings

**Use saved profiles only on trusted development hardware.** Setup sends credentials as plaintext over serial. This example does not enable NVS encryption. Anyone who can read flash can obtain the saved password and API key. Keep device backups private. Console output may include transcripts. See [ESP-IDF NVS security and data purging](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/storage/nvs_flash.html#security-tampering-and-robustness).

* `live setup save` writes one profile to the `live_bmgr` NVS namespace. Run it again while idle to replace the profile, even if Wi-Fi cannot connect. Credentials are supplied after flashing and stay out of the firmware image.
* `live forget` removes the saved profile and restarts offline. It keeps the input preference. This is a logical deletion. Older ESP-IDF versions can leave deleted data in flash. Revoke a key before handing a board to someone else.
* `live setup` uses RAM only. Start from an unconfigured boot. If you already ran an offline SDK test, restart first.

### Choose the call controls

The default `auto` setting accepts both a tap and a call button when available. For example, on Mosaico you can tap to start and press AI to hang up. On P4X tap once to start and once to stop. Use a single short tap anywhere on the screen and lift your finger. A touch and key press within 700 ms count as one toggle. Long touches, swipes and multiple contacts are filtered. Inputs that start during setup or a local diagnostic are discarded so they cannot start a call afterwards.

| Serial command | Effect |
| --- | --- |
| `live input` | Show the current preference, available hardware, tap count and whether a profile was loaded |
| `live input auto` | Accept all available local call controls |
| `live input touch` | Use taps only for local call toggling |
| `live input button` | Use AI or SET only for local call toggling |

Change the setting while idle. It survives a reboot. Selecting an unavailable input returns an error and preserves the previous choice. The serial commands, volume keys and MUTE key work independently. If the selected device later becomes unavailable, use the serial console to switch back to `auto`.

## Tested boards

All four boards have touch panels and support `get_board_info` and `set_volume`. The table shows the buttons and additional tools discovered on hardware.

| Board ID | ESP-IDF | I2S input | Buttons | Feedback tool | Camera tested |
| --- | --- | --- | --- | --- | --- |
| `esp32_s3_korvo_2_3` | 5.5.4 | TDM, 4 slots, FL | SET, volume +/−, MUTE | None | OV3660 (DVP) |
| `esp32_s31_korvo_1` | 6.2 preview | TDM, 4 slots, FL | SET, volume +/− | `set_lights` | SC101IOT (DVP) |
| `esp_mosaico` | 6.2 preview | STD, 2 slots, FC | AI | `vibrate` | SC101IOT (DVP) |
| `esp32_p4x_function_ev_board` | 6.2 preview | TDM, 2 slots, FC | No call button | None | SC2336 (CSI) |

The hardware tests used the registry packages `esp_board_manager` 1.0.0-beta2, `esp_boards` 1.0.0-beta1 and `esp_codec_dev` 2.0.0-rc2. The ESP-IDF revisions were `735507283d5b` for S3 and `7b9cc1ac79f8` for S31 and P4.

## Status screen

A supported `display_lcd` shows the board name, current session state and speaker volume. Without a profile it reads **OFFLINE**. With credentials it changes to **WI-FI...** and then **READY**. A prompt at the bottom shows the available actions. Starting a session shows **CONNECTING**, followed by **MIC ON** with a green headset. Muting the microphone changes the headset to coral and shows **MUTED**. A volume change updates just the bottom of the display. The screen contains no transcripts or credentials.

[Display.cpp](main/Display.cpp) uses the BMGR panel handle and pixel format. It supports RGB565 over SPI, RGB and MIPI DSI and initializes the optional `lcd_brightness` device. The tested panels are 320×240 on the S3 Korvo, 800×480 on the S31 Korvo, 480×480 on Mosaico and 1024×600 on P4X. [StatusView.hpp](main/StatusView.hpp) draws four rows at a time without LVGL or an additional full-screen buffer. When a display is unavailable, the voice and serial controls remain usable.

## Take a photo

Fit a supported camera to the connector specified by the board package before powering on. For ESP-Mosaico use the left slot. In an idle serial console, run:

```text
live camera
live photo-test
```

`camera_configured=1` means the selected board declares a camera. It does not confirm an attached sensor. The local test opens the camera, captures a frame and compresses it to JPEG. It logs the source format, compressed size and elapsed time. No Wi-Fi or API key is needed. The image stays on the board and is not printed to the terminal. A supported LCD shows **CAPTURING** and a three-second preview, then restores the normal display. A missing module can cause a capture error while voice and other controls remain available.

On the ESP32-S3 Korvo with an OV3660, sensor detection or the first frame can fail at cold start. Test locally before starting a call. If the first frame times out, let the camera close and try `live photo-test` again. A successful short test does not establish reliable cold starts.

During a call, ask "Take a picture and tell me what you see." The SDK registers its built-in `capture_photo` tool when the board declares a camera. An online tool request sends a fresh image to OpenAI. The prompt requests one photo per visual question. The model decides when to call the tool. Muting the microphone does not disable the camera. End the call to stop the session. The example does not stream video. `live camera` reports the SDK photo counters. Local tests do not increment them.

[Camera.cpp](main/Camera.cpp) explicitly acquires the BMGR `camera` device only for a capture, including modules marked `init_skip`. It reads the device path from the handle and uses esp_video with a bounded dequeue timeout. [CameraPixels.hpp](main/CameraPixels.hpp) center-crops YUYV, UYVY or RGB565 frames of at least 320 × 240 to a 4:3 field of view. The camera stream closes before `esp_new_jpeg` compresses the 320 × 240 image to fit the SDK's 10 KiB limit. Temporary image buffers use PSRAM. For CSI, the capture task runs on the main task's configured core to share DMA interrupts with the display. The callback waits up to 2.9 seconds for capture and encoding. If a driver is still busy, the task retains its buffers and rejects new captures until cleanup finishes.

## Try the controls locally

Use a trusted 115200 baud terminal with LF or CRLF line endings. Run these commands one at a time. The last one shows the updated volume, the board ID, chip, available buttons and feedback devices.

```text
live status
live buttons
live tool set_volume {"percent":40}
live tool get_board_info {}
```

Volume ranges from 0 to 100 and defaults to 60 on boot. Volume buttons adjust it by five points. A change applies immediately during playback or on the next audio open when idle. On ESP-Mosaico, try a higher volume if the speaker is hard to hear.

Use the first command on the S31 Korvo and the second on ESP-Mosaico. Each calls the same device handler as a Live tool request.

```text
live tool set_lights {"red":0,"green":0,"blue":255,"duration_ms":3000}
live tool vibrate {"duration_ms":300}
```

The light tool sets pixel 0 for 100–5000 ms. It accepts RGB values from 0 to 255 and limits each output channel to 32. The vibration tool accepts 10–500 ms and rejects overlapping pulses. Both effects turn off automatically. `live stop` also cancels them. The board rejects unavailable tools, unexpected fields and out-of-range values.

## Board requirements

The board must provide both `audio_adc` and `audio_dac` on I2S. The BMGR listing includes boards without these devices.

* The tested boards have PSRAM and 16 MiB flash. The partition table reserves an 8 MiB app beginning at 0x10000.
* Both codecs must support 24 kHz, 16-bit audio on a matching Philips STD or 2/4-slot TDM bus. The adapter sets the initial sample rate in both BMGR peripheral configurations before either direction reserves a clock. This avoids holding the shared APLL at a 16 kHz setting on Mosaico.
* Input slot 0 must be a labelled microphone. The adapter rejects an empty label, a reference (`RE`), an unused slot (`NA`) or multiple labels after selection. It duplicates mono output on left and right. A board with a different layout needs a compatible definition or additional adapter support.
* For ESP32-P4, use a Wi-Fi coprocessor with matching ESP-Hosted firmware. With the pinned board package, BMGR loads project files named `board_manager.defaults.<board_name>`. The `esp32_p4_function_ev_board` and `esp32_p4x_function_ev_board` definitions select ESP32-C6. The `esp32_p4x_c5_function_ev` definition selects ESP32-C5. The board package supplies the SDIO pins. Use a fresh configuration when migrating an existing build that already selected a different coprocessor.

[Controls.cpp](main/Controls.cpp) binds a GPIO `ai_button` or recognized labels on the ADC button group. It skips buttons marked `init_skip`, including BOOT on P4X. [Feedback.cpp](main/Feedback.cpp) looks for a `led_strip` and a GPIO-controlled `vibration_motor` with a safe inactive default. [BoardTools.cpp](main/BoardTools.cpp) builds the tool list from the devices that initialized successfully. [Touch.cpp](main/Touch.cpp) reads a BMGR `lcd_touch` handle on a separate task when the display is available. It requires a touch driver configured for at least two contact points. Additional sensor tools are outside this example.

## Audio and transport checks

Local tests play audible tones. Wait for the completion log and `busy=0` before issuing the next command. The peer, audio and jitter tests initialize the SDK in offline mode on an unconfigured boot. The duplex test and local tool commands can run before `live setup` without a reboot.

| Command | What to check |
| --- | --- |
| `live peer-test` | Local WebRTC peer creation, offer and teardown |
| `live audio-test` | Local Opus playback and microphone levels |
| `live jitter-test` | 300 receive frames, 144000 samples, zero drops |
| `live duplex-test` | 250 frames each way, 997 Hz speaker burst, 1531 Hz microphone level if an external speaker injects that tone in the last three seconds |

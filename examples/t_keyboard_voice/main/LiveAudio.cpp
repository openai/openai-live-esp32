#include "LiveAudio.hpp"

#include "Arduino.h"
#include "VoiceAudio.h"
#include "VoicePower.h"
#include "pin_config.h"

#include "esp_log.h"
#include <cstddef>
#include <cstdint>
#include <algorithm>

namespace t_keyboard_live {
namespace {
constexpr const char *TAG = "TKeyboardAudio";
constexpr size_t LIVE_RATE = 24000;
constexpr size_t HARDWARE_RATE = 48000;
constexpr size_t MAX_LIVE_SAMPLES = LIVE_RATE / 50;        // 20 ms
constexpr size_t MAX_HARDWARE_FRAMES = HARDWARE_RATE / 50; // 20 ms
bool opened = false;
uint8_t mic_gain_percent = 100;
uint8_t speaker_volume_percent = 100;

bool read_hardware(int16_t *stereo, size_t frames) {
    const size_t bytes = frames * 2 * sizeof(int16_t);
    const size_t received = KeyboardVoice::audio.readBytes(
        reinterpret_cast<char *>(stereo), bytes);
    return received == bytes;
}
} // namespace

esp_err_t audio_open(void *) {
    using namespace KeyboardVoice;
    if (opened)
        return ESP_OK;

    digitalWrite(Pins::PA_ENABLE, LOW);
    pinMode(Pins::PA_ENABLE, OUTPUT);
    pinMode(Pins::I2S_DOUT, OUTPUT);
    digitalWrite(Pins::I2S_DOUT, LOW);

    // The board codec has a validated 48 kHz configuration. Live exchanges
    // 24 kHz mono PCM, so the callbacks below perform the 2:1 conversion.
    if (!initializeAXP2101(PowerRail::Audio)) {
        ESP_LOGE(TAG, "AXP2101 audio rail failed");
        return ESP_FAIL;
    }

    audio.setPins(Pins::I2S_BCLK, Pins::I2S_WS, Pins::I2S_DOUT,
                  Pins::I2S_DIN, Pins::I2S_MCLK);
    if (!audio.begin(I2S_MODE_STD, HARDWARE_RATE, I2S_DATA_BIT_WIDTH_16BIT,
                     I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) {
        ESP_LOGE(TAG, "48 kHz I2S initialization failed");
        return ESP_FAIL;
    }
    audio.setTimeout(500);

    if (!initializeES8389() || !initializeES7210(true, false)) {
        ESP_LOGE(TAG, "ES8389/ES7210 initialization failed");
        audio.end();
        return ESP_FAIL;
    }

    int16_t discard[MAX_HARDWARE_FRAMES * 2];
    for (unsigned i = 0; i < 8; ++i) {
        if (!read_hardware(discard, MAX_HARDWARE_FRAMES)) {
            ESP_LOGE(TAG, "audio startup discard timed out");
            audio.end();
            return ESP_ERR_TIMEOUT;
        }
    }

    audioReady = true;
    audioCaptureMode = true;
    audioPackedFourChannelMode = false;
    digitalWrite(Pins::PA_ENABLE, HIGH);
    opened = true;
    ESP_LOGI(TAG, "full duplex audio ready: hardware=48 kHz, Live=24 kHz");
    return ESP_OK;
}

void audio_close(void *) {
    using namespace KeyboardVoice;
    if (!opened && !audioReady)
        return;

    digitalWrite(Pins::PA_ENABLE, LOW);
    // This also puts both codecs into standby and releases the I2S object.
    suspendAudio();
    opened = false;
    ESP_LOGI(TAG, "audio closed");
}

esp_err_t audio_read(void *, int16_t *pcm, size_t samples) {
    using namespace KeyboardVoice;
    if (!opened || !pcm || samples == 0 || samples > MAX_LIVE_SAMPLES)
        return ESP_ERR_INVALID_ARG;

    int16_t stereo[MAX_HARDWARE_FRAMES * 2];
    if (!read_hardware(stereo, samples * 2))
        return ESP_ERR_TIMEOUT;

    // 48 kHz stereo -> 24 kHz mono. Average two adjacent hardware frames and
    // both microphone slots to avoid selecting only one physical microphone.
    for (size_t i = 0; i < samples; ++i) {
        const size_t first = i * 2;
        const int32_t a = stereo[first * 2];
        const int32_t b = stereo[first * 2 + 1];
        const int32_t c = stereo[(first + 1) * 2];
        const int32_t d = stereo[(first + 1) * 2 + 1];
        const int32_t averaged = (a + b + c + d) / 4;
        const int32_t scaled = (averaged * static_cast<int32_t>(mic_gain_percent)) / 100;
        pcm[i] = static_cast<int16_t>(std::max<int32_t>(-32768,
            std::min<int32_t>(32767, scaled)));
    }
    return ESP_OK;
}

esp_err_t audio_write(void *, const int16_t *pcm, size_t samples) {
    using namespace KeyboardVoice;
    if (!opened || !pcm || samples == 0)
        return ESP_ERR_INVALID_ARG;

    // The decoder may produce up to 120 ms (2880 samples) in one callback.
    // Write it in 20 ms hardware-sized chunks instead of putting a large
    // temporary buffer on the task stack.
    int16_t stereo[MAX_HARDWARE_FRAMES * 2];
    while (samples) {
        const size_t count = samples < MAX_LIVE_SAMPLES ? samples : MAX_LIVE_SAMPLES;
        // 24 kHz mono -> 48 kHz stereo. Holding each sample for two hardware
        // frames preserves the Live packet duration on the validated codec.
        for (size_t i = 0; i < count; ++i) {
            const int16_t value = static_cast<int16_t>(std::max<int32_t>(
                -32768, std::min<int32_t>(32767, (static_cast<int32_t>(pcm[i]) *
                                           static_cast<int32_t>(speaker_volume_percent)) /
                                          100)));
            const size_t frame = i * 2;
            stereo[frame * 2] = value;
            stereo[frame * 2 + 1] = value;
            stereo[(frame + 1) * 2] = value;
            stereo[(frame + 1) * 2 + 1] = value;
        }

        const size_t bytes = count * 4 * sizeof(int16_t);
        if (audio.write(reinterpret_cast<const uint8_t *>(stereo), bytes) != bytes)
            return ESP_ERR_TIMEOUT;
        pcm += count;
        samples -= count;
    }
    return ESP_OK;
}

uint32_t audio_starvations(void *) {
    // Arduino I2S does not expose a nonblocking DMA empty counter. The adapter
    // falls back to detecting gaps between speaker writes.
    return 0;
}

void set_microphone_gain(uint8_t percent) {
    mic_gain_percent = static_cast<uint8_t>(std::max(0, std::min(200, static_cast<int>(percent))));
}
void set_speaker_volume(uint8_t percent) {
    speaker_volume_percent = static_cast<uint8_t>(std::max(0, std::min(100, static_cast<int>(percent))));
}
uint8_t microphone_gain() { return mic_gain_percent; }
uint8_t speaker_volume() { return speaker_volume_percent; }
} // namespace t_keyboard_live

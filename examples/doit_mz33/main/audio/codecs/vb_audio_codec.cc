#include "vb_audio_codec.h"

#include "settings.h"
#include "vb_adapter.h"
#include "vb_audio.h"
#include "vb_cmd.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char *TAG = "vbAudioCodec";

vbAudioCodec::vbAudioCodec(gpio_num_t tx, gpio_num_t rx)
{
    input_sample_rate_  = 16 * 1000;
    output_sample_rate_ = 16 * 1000;

    // 初始化适配层（内部含协议/传输），音频回调不需要额外上报
    vb_adapter_init(tx, rx, nullptr, nullptr);
    // vb_audio_init();
    vb_event_register(VB_EVT_VOL_CHANGE,
        [](uint32_t event_id, void *data, uint16_t len, void *user_arg){
            auto codec = static_cast<vbAudioCodec *>(user_arg);
            uint8_t vol = *(uint8_t *)data;
            if (codec->output_volume_ != vol) {
                codec->output_volume_ = vol;
                Settings("audio", true).SetInt("output_volume", vol);
            }
    }, this);
}


void vbAudioCodec::Start() {
    // 默认启用输入输出
    EnableInput(true);
    EnableOutput(true);
    // 开机从 NVS 恢复上次音量并下发 701
    output_volume_ = Settings("audio", false).GetInt("output_volume", output_volume_);
    if (output_volume_ <= 0) {
        output_volume_ = 10;
    }
    SetOutputVolume(output_volume_);
}

void vbAudioCodec::SetOutputVolume(int volume){
    vb_audio_set_volume((uint8_t)volume);
    AudioCodec::SetOutputVolume(volume);
}

#ifdef CONFIG_USE_AUDIO_CODEC_ENCODE_OPUS
bool vbAudioCodec::InputData(std::vector<uint8_t>& opus) {
    opus.resize(CONFIG_VB_AUDIO_INPUT_FRAME_LEN);
    int samples = Read((uint8_t *)opus.data(), opus.size());
    if (samples > 0) {
#ifdef CONFIG_OPENAI_LIVE
        // Opus 需要真实包长，多余的零字节会改变解码结果。
        opus.resize(samples);
#endif
        return true;
    }
    return false;
}
#endif

void vbAudioCodec::EnableInput(bool enable) {
    if (enable == input_enabled_) {
        return;
    }
    vb_audio_enable_input(enable);
    input_enabled_ = enable;
    ESP_LOGI(TAG, "Set input enable to %s", enable ? "true" : "false");
}

void vbAudioCodec::FlushOutput() {
    vb_audio_flush_output();
}

void vbAudioCodec::EnableOutput(bool enable) {
    if (enable == output_enabled_) {
        return;
    }
    vb_audio_enable_output(enable);
    output_enabled_ = enable;
    ESP_LOGI(TAG, "Set output enable to %s", enable ? "true" : "false");
}

int vbAudioCodec::Read(int16_t* dest, int samples) {
    if (input_enabled_) {
        int read_len = vb_audio_read((uint8_t *)dest, 2 * samples);
        if (read_len > 0) {
            return read_len / 2;
        }
    }
    return 0;
}

#ifdef CONFIG_USE_AUDIO_CODEC_ENCODE_OPUS
int vbAudioCodec::Read(uint8_t* dest, int samples) {
    if (input_enabled_) {
        int read_len = vb_audio_read(dest, samples);
        if (read_len > 0) {
            return read_len;
        }
    }
    return 0;
}
#endif

int vbAudioCodec::Write(const int16_t* data, int samples) {
    if (output_enabled_) {
        vb_audio_write((uint8_t *)data, 2 * samples);
        return samples;
    }
    return 0;
}

#ifdef CONFIG_USE_AUDIO_CODEC_DECODE_OPUS
int vbAudioCodec::Write(uint8_t* opus, int samples) {
    if (output_enabled_) {
        vb_audio_write(opus, samples);
        return samples;
    }
    return 0;
}
#endif

#include "openai_live.h"

#include "live_mic.h"
#include "live_playback.h"
#include "live_url.h"
#include "live_voice_secrets.h"
#include <atomic>
#include <cstring>
#include <mutex>
#include <esp_log.h>
#include <esp_timer.h>
#ifdef CONFIG_OPENAI_LIVE_WEBSOCKET
#include "live_websocket.h"
#else
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <live_esp32.h>
#endif
#include "application.h"
#include "board.h"
#include "assets/lang_config.h"
#include "display.h"

namespace {
// 异步关闭时网络任务可能晚于 Protocol 对象退出，音频资源需覆盖整个任务生命周期。
std::atomic<bool> opened{false};
std::mutex playback_mutex;
LiveMic microphone;
LivePlayback playback;
#ifdef CONFIG_OPENAI_LIVE_WEBSOCKET
LiveWebSocket websocket;
#else
constexpr int kRate = 24000;  // Live SDK 的单声道 PCM 采样率。
TickType_t next_read = 0;

esp_err_t OpenAudio(void*) {
    next_read = 0;
    return microphone.Open() ? ESP_OK : ESP_ERR_NO_MEM;
}

void CloseAudio(void*) {
    microphone.Close();
}

esp_err_t ReadAudio(void*, int16_t* pcm, size_t samples) {
    // SDK 的采集任务依赖驱动提供时钟。7014 的 Opus 包时长与 20 ms 回调不一定一致。
    const auto period = pdMS_TO_TICKS(samples * 1000 / kRate);
    const auto now = xTaskGetTickCount();
    if (!next_read || now - next_read > period) {
        next_read = now;
    }
    vTaskDelayUntil(&next_read, period);
    if (!opened) {
        std::fill_n(pcm, samples, 0);
        return ESP_OK;
    }
    return microphone.Read(pcm, samples) ? ESP_OK : ESP_FAIL;
}

#endif
esp_err_t WriteAudio(void*, const int16_t* pcm, size_t samples) {
    // 与关闭时清空播放队列互斥，避免最后一帧在退出对话后入队。
    std::lock_guard lock(playback_mutex);
    if (!opened) return ESP_OK;
    const auto now = esp_timer_get_time();
    if (!playback.Accept(pcm, samples, now)) return ESP_OK;
    if (playback.Speaking(now)) microphone.SetMuted(true);
    return Application::GetInstance().GetAudioService().PushLivePcm(pcm, samples) ? ESP_OK : ESP_FAIL;
}

#ifndef CONFIG_OPENAI_LIVE_WEBSOCKET
esp_err_t ExchangeSdp(void*, bool prepare, const char* offer, char* answer,
                      size_t capacity, size_t* length, int* status) {
    const auto url = LiveEndpoint(CONFIG_OPENAI_BASE_URL, prepare);
    esp_http_client_config_t config{};
    config.url = url.c_str();
    config.method = HTTP_METHOD_POST;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.timeout_ms = prepare ? 6000 : 30000;
    // 禁止将 Bearer 密钥转发给重定向目标。
    config.disable_auto_redirect = true;
    auto client = esp_http_client_init(&config);
    if (!client) return ESP_FAIL;

    const auto auth = std::string("Bearer ") + LIVE_API_KEY;
    auto result = esp_http_client_set_header(client, "Authorization", auth.c_str());
    if (result == ESP_OK) result = esp_http_client_set_header(client, "Content-Type", "application/json");
    int remaining = strlen(offer);
    if (result == ESP_OK) result = esp_http_client_open(client, remaining);
    while (result == ESP_OK && remaining > 0) {
        int sent = esp_http_client_write(client, offer, remaining);
        if (sent <= 0) {
            result = ESP_FAIL;
            break;
        }
        offer += sent;
        remaining -= sent;
    }
    if (result == ESP_OK && esp_http_client_fetch_headers(client) < 0) result = ESP_FAIL;
    *status = esp_http_client_get_status_code(client);
    *length = 0;
    if (result == ESP_OK && *status == 201) {
        // SDK 用回复中的证书指纹校验 WebRTC 对端，不能接受截断的 SDP。
        int n = esp_http_client_read_response(client, answer, capacity);
        if (n > 0 && esp_http_client_is_complete_data_received(client)) {
            *length = n;
        } else {
            result = ESP_FAIL;
        }
    }
    if (result != ESP_OK || *status != 201) {
        ESP_LOGE("Live", "Signaling failed: HTTP %d, %s", *status, esp_err_to_name(result));
    }
    esp_http_client_cleanup(client);
    return result;
}
#endif
}  // namespace

bool OpenAiLive::Start() {
    if (!*LIVE_API_KEY || strpbrk(LIVE_API_KEY, " \t\r\n")) {
        ESP_LOGE("Live", "Run tools/prepare_doit_mz33.py with an API key");
        return false;
    }
    const auto url = LiveEndpoint(CONFIG_OPENAI_BASE_URL, false);
    if (url.empty()) {
        ESP_LOGE("Live", "Invalid OpenAI Base URL in menuconfig");
        return false;
    }
#ifdef CONFIG_OPENAI_LIVE_WEBSOCKET
    initialized_ = true;
#else
    live_esp32_config_t cfg{};
    if (url == "https://api.openai.com/v1/live/sessions") {
        cfg.api_key = LIVE_API_KEY;
    } else {
        cfg.exchange_sdp = ExchangeSdp;
    }
    cfg.model = LIVE_MODEL;
    cfg.responses_model = LIVE_RESPONSES_MODEL;
    cfg.instructions = "You are a voice assistant. Reply briefly in the user's language. Delegate questions when needed.";
    cfg.audio_open = OpenAudio;
    cfg.audio_close = CloseAudio;
    cfg.read = ReadAudio;
    cfg.write = WriteAudio;
    initialized_ = live_esp32_init(&cfg) == ESP_OK;
#endif
    return initialized_;
}

bool OpenAiLive::OpenAudioChannel() {
    if (opened) return true;
    if (!initialized_) {
        SetError(Lang::Strings::LIVE_UNAVAILABLE);
        return false;
    }
#ifdef CONFIG_OPENAI_LIVE_WEBSOCKET
    if (!websocket.Start(microphone, WriteAudio)) {
        SetError(Lang::Strings::LIVE_WS_UNAVAILABLE);
        return false;
    }
    opened = true;
#else
    live_esp32_status_t state{};
    live_esp32_status(&state);
    if (state.busy) {
        SetError(Lang::Strings::LIVE_BUSY);
        return false;
    }
    // 启动调用会唤醒另一核的信令任务，需先允许回调。
    opened = true;
    if (live_esp32_start() != ESP_OK) {
        opened = false;
        SetError(Lang::Strings::LIVE_BUSY);
        return false;
    }
#endif
    transcript_.revision = 0;
    on_audio_channel_opened_();
    return true;
}

bool OpenAiLive::IsAudioChannelOpened() const {
    return opened;
}

void OpenAiLive::CloseAudioChannel() {
    if (!opened.exchange(false)) return;
#ifdef CONFIG_OPENAI_LIVE_WEBSOCKET
    websocket.Stop();
#else
    live_esp32_stop();
#endif
    connected_ = false;
    {
        std::lock_guard lock(playback_mutex);
        playback = {};
        Application::GetInstance().GetAudioService().ResetDecoder();
    }
    on_audio_channel_closed_();
}

bool OpenAiLive::SendAudio(std::unique_ptr<AudioStreamPacket> packet) {
    if (opened && connected_ && packet && !packet->payload.empty()) {
        microphone.Push(std::move(packet->payload));
    }
    return true;
}

void OpenAiLive::SendStartListening(ListeningMode) {
    if (!connected_) {
        Board::GetInstance().GetDisplay()->SetStatus(Lang::Strings::CONNECTING);
    }
}

void OpenAiLive::SendAbortSpeaking(AbortReason) {
    auto& app = Application::GetInstance();
    {
        std::lock_guard lock(playback_mutex);
        if (!opened || !playback.Interrupt(esp_timer_get_time())) return;
        app.GetAudioService().ResetDecoder();
        app.GetAudioService().DiscardMicPackets();
        microphone.SetMuted(false);
    }
    ESP_LOGI("Live", "Playback interrupted, listening in the same session");
    app.SetDeviceState(kDeviceStateListening);
}

void OpenAiLive::Poll() {
    if (!opened) return;
#ifdef CONFIG_OPENAI_LIVE_WEBSOCKET
    const bool busy = websocket.Busy();
    const bool active = websocket.Active();
    const char* status = Lang::Strings::LIVE_WS_DISCONNECTED;
#else
    live_esp32_status_t state{};
    live_esp32_status(&state);
    const bool busy = state.busy;
    const bool active = state.active;
    const char* status = state.status;
#endif
    if (!busy) {
        CloseAudioChannel();
        SetError(status);
    } else if (active && !connected_) {
        connected_ = true;
        auto display = Board::GetInstance().GetDisplay();
        display->SetStatus(Lang::Strings::LISTENING);
        display->ShowNotification("Live");
    }
    if (!active || !busy) return;

    auto& app = Application::GetInstance();
    bool speaking, discarding;
    {
        std::lock_guard lock(playback_mutex);
        const auto now = esp_timer_get_time();
        speaking = playback.Speaking(now);
        discarding = playback.Discarding(now);
        if (!speaking && microphone.SetMuted(false)) {
            // 不能让主循环尚未取走的 7014 帧在静音结束后补发。
            app.GetAudioService().DiscardMicPackets();
        }
    }
    app.SetDeviceState(speaking ? kDeviceStateSpeaking : kDeviceStateListening);
#ifdef CONFIG_OPENAI_LIVE_WEBSOCKET
    if (!websocket.ReadTranscript(transcript_)) return;
#else
    if (!state.transcript_has_text || state.transcript_revision == transcript_.revision) return;
    live_esp32_transcripts(&transcript_);
#endif
    if (discarding && transcript_.last_speaker == LIVE_SPEAKER_ASSISTANT) return;
    // 双方同时说话时，最后更新的字幕可能属于较早创建的文本块。
    for (unsigned i = transcript_.count; i > 0; --i) {
        const auto& block = transcript_.blocks[i - 1];
        if (block.speaker != transcript_.last_speaker) continue;
        const char* role = block.speaker == LIVE_SPEAKER_USER ? "user" : "assistant";
        Board::GetInstance().GetDisplay()->SetChatMessage(role, block.text);
        break;
    }
}

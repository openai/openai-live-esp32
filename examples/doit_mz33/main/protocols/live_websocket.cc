#include "live_websocket.h"
#include "live_url.h"
#include "live_voice_secrets.h"
#include "live_ws_events.h"

#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_transport_ssl.h>
#include <esp_transport_ws.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <http_parser.h>

namespace {
constexpr int kIoTimeout = 3000;  // 单次网络读写超时，单位为毫秒。
constexpr size_t kMessageLimit = 128 * 1024;  // 限制分片重组时单条消息的内存占用。
constexpr int64_t kFrameUs = 20000;  // 维持 24 kHz PCM16 上行时钟。

bool Connect(esp_transport_handle_t ws) {
    // 与 HTTPS 共用已经校验的 Base URL，路径和端口不变，底层固定为 TLS。
    auto url = LiveEndpoint(CONFIG_OPENAI_BASE_URL, false);
    http_parser_url parts{};
    if (http_parser_parse_url(url.data(), url.size(), 0, &parts) ||
        !parts.field_data[UF_HOST].len || !parts.field_data[UF_PATH].len) return false;
    auto host = url.substr(parts.field_data[UF_HOST].off, parts.field_data[UF_HOST].len);
    esp_transport_ws_config_t config{};
    config.ws_path = url.c_str() + parts.field_data[UF_PATH].off;
    const auto auth = std::string("Bearer ") + LIVE_API_KEY;
    config.auth = auth.c_str();
    if (esp_transport_ws_set_config(ws, &config) != ESP_OK) return false;

    // IDF 5.5.4 握手写失败时会记录完整请求，临时关闭该标签以保护密钥。
    auto level = esp_log_level_get("transport_ws");
    esp_log_level_set("transport_ws", ESP_LOG_NONE);
    int result = esp_transport_connect(ws, host.c_str(), parts.port ? parts.port : 443, 10000);
    esp_log_level_set("transport_ws", level);
    int status = esp_transport_ws_get_upgrade_request_status(ws);
    if (result != 0 || status != 101) {
        ESP_LOGE("LiveWS", "Upgrade failed: HTTP %d", status);
        return false;
    }
    return true;
}

bool Send(esp_transport_handle_t ws, std::string message) {
    // IDF 会在原缓冲区执行客户端掩码，不能直接发送只读字符串。
    constexpr auto text = static_cast<ws_transport_opcodes_t>(WS_TRANSPORT_OPCODES_TEXT | WS_TRANSPORT_OPCODES_FIN);
    return !message.empty() && esp_transport_ws_send_raw(ws, text, message.data(), message.size(), kIoTimeout)
        == static_cast<int>(message.size());
}

// TLS 分段和 WebSocket continuation 是两层边界，只有末帧收齐后才解析 JSON。
struct Receiver {
    std::string message;
    size_t remaining = 0;
    bool continued = false;

    bool Read(esp_transport_handle_t ws, LiveWsEvents& events, LiveWsEvents::Result& result) {
        char buffer[4096];
        int n = esp_transport_read(ws, buffer, sizeof(buffer), kIoTimeout);
        auto opcode = esp_transport_ws_get_read_opcode(ws);
        if (n < 0) return false;
        if (opcode == WS_TRANSPORT_OPCODES_NONE) return n == 0;
        if (!remaining) {
            if (opcode != (continued ? WS_TRANSPORT_OPCODES_CONT : WS_TRANSPORT_OPCODES_TEXT)) return false;
            remaining = esp_transport_ws_get_read_payload_len(ws);
            if (remaining > kMessageLimit - message.size()) return false;
        }
        if ((!n && remaining) || static_cast<size_t>(n) > remaining) return false;
        message.append(buffer, n);
        remaining -= n;
        if (remaining) return true;
        continued = !esp_transport_ws_get_fin_flag(ws);
        if (!continued) {
            result = events.Parse(message);
            message.clear();
        }
        return true;
    }
};
}  // namespace

bool LiveWebSocket::Start(LiveMic& microphone, esp_err_t (*write)(void*, const int16_t*, size_t)) {
    if (busy_.exchange(true)) return false;
    mic_ = &microphone;
    write_ = write;
    stop_ = false;
    transcript_ = {};
    // Opus 解码与 TLS 握手都会占用较多栈空间，避免挤占主循环和内部 RAM。
    if (xTaskCreateWithCaps([](void* arg) {
            auto self = static_cast<LiveWebSocket*>(arg);
            self->Run();
            self->active_ = false;
            self->mic_->Close();
            self->busy_ = false;
            vTaskDeleteWithCaps(nullptr);
        }, "live_ws", 48 * 1024, this, 5, nullptr, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        busy_ = false;
        return false;
    }
    return true;
}

void LiveWebSocket::Run() {
    using Transport = std::unique_ptr<esp_transport_item_t, decltype(&esp_transport_destroy)>;
    Transport tls(esp_transport_ssl_init(), esp_transport_destroy);
    if (!tls) return;
    esp_transport_ssl_crt_bundle_attach(tls.get(), esp_crt_bundle_attach);
    Transport socket(esp_transport_ws_init(tls.get()), esp_transport_destroy);
    auto ws = socket.get();
    if (!ws || stop_ || !Connect(ws) || stop_ || !mic_->Open() || !Send(ws, kLiveStart)) return;

    using Result = LiveWsEvents::Result;
    Receiver receiver;
    LiveWsEvents events;
    int64_t deadline = esp_timer_get_time() + 15000000;
    int64_t next_send = 0;
    bool closing = false;
    while (true) {
        auto now = esp_timer_get_time();
        if (stop_ && !closing) {
            // 关闭后不再上传音频，最多等 15 秒接收最终用量事件。
            if (!active_ || !Send(ws, R"({"type":"session.close"})")) return;
            closing = true;
            deadline = now + 15000000;
        }
        if ((!active_ || closing) && now >= deadline) {
            ESP_LOGW("LiveWS", "Session %s timed out", closing ? "close" : "start");
            return;
        }
        if (active_ && !closing && now >= next_send) {
            int16_t pcm[kLiveSamples];
            if (!mic_->Read(pcm, kLiveSamples)) return;
            if (stop_) continue;
            if (!Send(ws, LiveAudioAppend(pcm))) return;
            // 短暂卡顿后不集中补发静音帧。
            next_send += kFrameUs;
            if (next_send <= now) next_send = now + kFrameUs;
        }
        int wait_ms = active_ && !closing ? std::clamp<int64_t>((next_send - esp_timer_get_time() + 999) / 1000, 0, 20) : 50;
        int ready = esp_transport_poll_read(ws, wait_ms);
        if (ready < 0) return;
        if (!ready) continue;
        auto result = Result::Ignore;
        if (!receiver.Read(ws, events, result)) return;
        if (result == Result::Closed) return;
        if (result == Result::Error) {
            ESP_LOGE("LiveWS", "Live session error or invalid message");
            return;
        }
        if (closing || stop_) continue;
        if (result == Result::Started) {
            active_ = true;
            next_send = esp_timer_get_time();
        } else if (result == Result::Transcript) {
            std::lock_guard lock(mutex_);
            transcript_ = events.transcript;
        } else if (result == Result::Audio) {
            if (!active_) return;
            for (size_t i = 0; i < events.Samples() && !stop_; i += kLiveSamples) {
                if (write_(nullptr, events.pcm.data() + i, std::min(kLiveSamples, events.Samples() - i)) != ESP_OK) return;
            }
            events.Consume();
        }
    }
}

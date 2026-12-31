#pragma once

#include <cJSON.h>
#include <transcript.hpp>
#include <mbedtls/base64.h>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include <cstdint>

// 首条消息声明双向音频格式，保持与 WebRTC 的模型和音色一致。
inline constexpr char kLiveStart[] = R"({"type":"session.start","session":{"model":"gpt-live-1.2",)"
    R"("instructions":"You are a voice assistant. Reply briefly in the user's language. Delegate questions when needed.",)"
    R"("audio":{"format":{"type":"audio/pcm","rate":24000},"output":{"voice":"marin"}},)"
    R"("delegation":{"type":"responses","responses":{"model":"gpt-6-luna"}}}})";
inline constexpr size_t kLiveSamples = 480;  // 24 kHz 单声道每 20 ms 的采样数。

/** 将一帧小端 PCM16 编码为 Live 的 JSON 文本消息。 */
inline std::string LiveAudioAppend(const int16_t (&pcm)[kLiveSamples]) {
    unsigned char encoded[sizeof(pcm) / 3 * 4 + 1];
    size_t bytes = 0;
    if (mbedtls_base64_encode(encoded, sizeof(encoded), &bytes,
            reinterpret_cast<const unsigned char*>(pcm), sizeof(pcm)) != 0) return {};
    std::string message = R"({"type":"session.input_audio.append","audio":")";
    message.append(reinterpret_cast<const char*>(encoded), bytes);
    return message + "\"}";
}

class LiveWsEvents {
public:
    enum class Result { Ignore, Started, Audio, Transcript, Closed, Error };

    /** WebSocket 分块与音频帧边界无关，保留不足 2.5 ms 的尾部供下一次重采样。 */
    Result Parse(const std::string& text) {
        std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(
            cJSON_ParseWithLength(text.data(), text.size()), cJSON_Delete);
        auto type = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root.get(), "type"));
        if (!type || !strcmp(type, "error") || !strcmp(type, "session.error")) return Result::Error;
        if (!strcmp(type, "session.closed")) return Result::Closed;
        if (!strcmp(type, "session.started")) {
            auto session = cJSON_GetObjectItemCaseSensitive(root.get(), "session");
            auto id = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(session, "id"));
            return id && *id ? Result::Started : Result::Error;
        }
        auto delta = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root.get(), "delta"));
        const bool input = !strcmp(type, "session.input_transcript.delta");
        if (input || !strcmp(type, "session.output_transcript.delta")) {
            if (!delta || !*delta) return Result::Ignore;
            auto time_ms = [&](const char* key) -> uint32_t {
                double t = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(root.get(), key));
                return t >= 0 && t <= UINT32_MAX ? static_cast<uint32_t>(t) : 0;
            };
            live_captions::append(transcript, input ? LIVE_SPEAKER_USER : LIVE_SPEAKER_ASSISTANT,
                                  delta, time_ms("start_ms"), time_ms("end_ms"));
            return Result::Transcript;
        }
        if (strcmp(type, "session.output_audio.delta")) return Result::Ignore;
        if (!delta || !*delta) return Result::Error;
        const size_t len = strlen(delta);
        pcm.resize(tail_ + len / 2);
        size_t bytes = 0;
        if (mbedtls_base64_decode(reinterpret_cast<unsigned char*>(pcm.data() + tail_), len / 2 * 2,
                &bytes, reinterpret_cast<const unsigned char*>(delta), len) != 0 || !bytes || bytes % 2) {
            return Result::Error;
        }
        pcm.resize(tail_ + bytes / 2);
        tail_ = pcm.size() % 60;
        return Result::Audio;
    }

    /** 将本轮已播放部分移出，避免重复播放。 */
    void Consume() {
        pcm.erase(pcm.begin(), pcm.end() - tail_);
    }

    /** 返回适合送入现有重采样器的完整采样数。 */
    size_t Samples() const { return pcm.size() - tail_; }

    live_transcript_t transcript{};
    std::vector<int16_t> pcm;

private:
    size_t tail_ = 0;
};

#include "live_ws_events.h"
#include <cassert>
#include <algorithm>

int main() {
    using Result = LiveWsEvents::Result;
    LiveWsEvents events;
    auto start = cJSON_Parse(kLiveStart);
    assert(start && !strcmp(cJSON_GetStringValue(cJSON_GetObjectItem(start, "type")), "session.start"));
    auto session = cJSON_GetObjectItem(start, "session");
    auto format = cJSON_GetObjectItem(cJSON_GetObjectItem(session, "audio"), "format");
    assert(!strcmp(cJSON_GetStringValue(cJSON_GetObjectItem(format, "type")), "audio/pcm"));
    assert(cJSON_GetNumberValue(cJSON_GetObjectItem(format, "rate")) == 24000);
    cJSON_Delete(start);

    assert(events.Parse(R"({"type":"session.started","session":{"id":"test"}})") == Result::Started);
    assert(events.Parse(R"({"type":"session.started"})") == Result::Error);
    assert(events.Parse(R"({"type":"session.usage.updated"})") == Result::Ignore);
    assert(events.Parse(R"({"type":"session.closed"})") == Result::Closed);
    assert(events.Parse(R"({"type":"error"})") == Result::Error);
    assert(events.Parse("not json") == Result::Error);
    assert(events.Parse(R"({"type":"session.output_audio.delta","delta":"???"})") == Result::Error);
    assert(events.Parse(R"({"type":"session.output_audio.delta","delta":"AA=="})") == Result::Error);

    assert(events.Parse(R"({"type":"session.input_transcript.delta","delta":"Who are","end_ms":100})") == Result::Transcript);
    assert(events.Parse(R"({"type":"session.input_transcript.delta","delta":" you","start_ms":110})") == Result::Transcript);
    const auto& captions = events.transcript;
    assert(captions.count == 1 && captions.last_speaker == LIVE_SPEAKER_USER);
    assert(!strcmp(captions.blocks[0].text, "Who are you"));
    assert(events.Parse(R"({"type":"session.output_transcript.delta","delta":"你"})") == Result::Transcript);
    assert(events.Parse(R"({"type":"session.output_transcript.delta","delta":"好"})") == Result::Transcript);
    assert(captions.count == 2 && captions.last_speaker == LIVE_SPEAKER_ASSISTANT);
    assert(!strcmp(captions.blocks[1].text, "你好"));
    // 双方交叠时，最新分片可能要追加到前一个块。
    assert(events.Parse(R"({"type":"session.input_transcript.delta","delta":"?"})") == Result::Transcript);
    assert(captions.last_speaker == LIVE_SPEAKER_USER && !strcmp(captions.blocks[0].text, "Who are you?"));
    assert(events.Parse(R"({"type":"session.input_transcript.delta","delta":"下一句","start_ms":3000})") == Result::Transcript);
    assert(captions.count == 3 && !strcmp(captions.blocks[2].text, "下一句"));
    assert(events.Parse(R"({"type":"session.output_transcript.delta","delta":null})") == Result::Ignore);
    assert(events.Parse(R"({"type":"response.event","delta":"hidden"})") == Result::Ignore);
    assert(captions.revision == 6);

    int16_t pcm[kLiveSamples];
    for (int i = 0; i < static_cast<int>(kLiveSamples); ++i) pcm[i] = i - 240;
    auto append = cJSON_Parse(LiveAudioAppend(pcm).c_str());
    assert(append && !strcmp(cJSON_GetStringValue(cJSON_GetObjectItem(append, "type")), "session.input_audio.append"));
    std::string audio = cJSON_GetStringValue(cJSON_GetObjectItem(append, "audio"));
    cJSON_Delete(append);
    // 先给 63 个采样，再补齐这一帧，检查跨消息的 3 个采样不会丢失或重复。
    auto delta = [](std::string data) {
        return R"({"type":"session.output_audio.delta","delta":")" + data + "\"}";
    };
    assert(events.Parse(delta(audio.substr(0, 168))) == Result::Audio);
    assert(events.Samples() == 60 && std::equal(pcm, pcm + 60, events.pcm.begin()));
    events.Consume();
    assert(events.Parse(delta(audio.substr(168))) == Result::Audio);
    assert(events.Samples() == 420 && std::equal(pcm + 60, pcm + kLiveSamples, events.pcm.begin()));
    events.Consume();
    assert(events.pcm.empty());
}

#include "live_mic.h"
#include <array>
#include <cassert>
#include <cmath>

int main() {
    LiveMic mic;
    assert(mic.Open());
    auto encoder = opus_encoder_create(16000, 1, OPUS_APPLICATION_VOIP, nullptr);
    auto reference = opus_decoder_create(24000, 1, nullptr);
    assert(encoder && reference);

    // 将长帧拆开、短帧拼接后的音频应与连续解码逐样本一致。
    std::vector<int16_t> expected;
    std::vector<uint8_t> last;
    for (int ms : {60, 10, 10, 20}) {
        std::vector<int16_t> input(16 * ms);
        for (size_t i = 0; i < input.size(); ++i) input[i] = 3000 * std::sin(i * 0.1);
        std::vector<uint8_t> packet(1024);
        int bytes = opus_encode(encoder, input.data(), input.size(), packet.data(), packet.size());
        assert(bytes > 0);
        packet.resize(bytes);
        last = packet;
        std::array<int16_t, 1440> decoded;
        int n = opus_decode(reference, packet.data(), bytes, decoded.data(), decoded.size(), 0);
        assert(n == 24 * ms);
        expected.insert(expected.end(), decoded.begin(), decoded.begin() + n);
        mic.Push(std::move(packet));
    }
    std::array<int16_t, 480> frame;
    for (size_t i = 0; i < expected.size(); i += frame.size()) {
        assert(mic.Read(frame.data(), frame.size()));
        assert(std::equal(frame.begin(), frame.end(), expected.begin() + i));
    }
    // 打断时不能重放已经解码的半帧，也不能在恢复上传后补发静音期间的录音。
    std::vector<int16_t> input(960, 3000);
    std::vector<uint8_t> packet(1024);
    int bytes = opus_encode(encoder, input.data(), input.size(), packet.data(), packet.size());
    assert(bytes > 0);
    packet.resize(bytes);
    mic.Push(std::vector<uint8_t>(packet));
    assert(mic.Read(frame.data(), frame.size()));
    mic.Push(std::vector<uint8_t>(packet));
    assert(mic.SetMuted(true));
    assert(!mic.SetMuted(true));
    mic.Push(std::vector<uint8_t>(packet));
    assert(mic.Read(frame.data(), frame.size()));
    assert(std::all_of(frame.begin(), frame.end(), [](int16_t x) { return x == 0; }));
    assert(mic.SetMuted(false));
    assert(!mic.SetMuted(false));
    assert(mic.Read(frame.data(), frame.size()));
    assert(std::all_of(frame.begin(), frame.end(), [](int16_t x) { return x == 0; }));
    mic.Push(std::move(packet));
    assert(mic.Read(frame.data(), frame.size()));
    assert(std::any_of(frame.begin(), frame.end(), [](int16_t x) { return x != 0; }));
    mic.Push(std::move(last));
    mic.Close();
    assert(mic.Open());
    assert(mic.Read(frame.data(), frame.size()));
    assert(std::all_of(frame.begin(), frame.end(), [](int16_t x) { return x == 0; }));
    mic.Close();
    opus_decoder_destroy(reference);
    opus_encoder_destroy(encoder);
}

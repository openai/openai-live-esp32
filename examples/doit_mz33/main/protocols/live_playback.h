#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

// Live 没有逐句播放结束事件，字幕和连续静音包都不能作为扬声器状态。
class LivePlayback {
public:
    /** 按实际 PCM 时长计入预缓冲和突发数据，打断后丢弃旧回复直到出现停顿。 */
    bool Accept(const int16_t* pcm, size_t samples, int64_t now) {
        const bool voiced = std::any_of(pcm, pcm + samples, [](int16_t s) {
            return s >= kVoicePeak || s <= -kVoicePeak;
        });
        if (now < discard_until_) {
            if (voiced) discard_until_ = now + kQuietUs;
            return false;
        }
        // 24 kHz 单声道，每毫秒 24 个采样。静音占用播放时间，但不能延长说话状态。
        queued_until_ = std::max(now, queued_until_) + samples * 1000 / 24;
        if (voiced) speaking_until_ = queued_until_ + kQuietUs;
        return true;
    }

    /** 保留短暂停顿和扬声器尾音，避免一句话中途打开麦克风。 */
    bool Speaking(int64_t now) const { return now < speaking_until_; }

    /** 返回是否打断了正在播放的回复，重复唤醒不会延长丢弃窗口。 */
    bool Interrupt(int64_t now) {
        if (!Speaking(now)) return false;
        speaking_until_ = queued_until_ = 0;
        discard_until_ = now + kQuietUs;
        return true;
    }

    /** 打断后的残余字幕与对应音频一起忽略。 */
    bool Discarding(int64_t now) const { return now < discard_until_; }

private:
    static constexpr int kVoicePeak = 128;         // 忽略 Opus 静音解码产生的低幅噪声。
    static constexpr int64_t kQuietUs = 400000;    // 包含 7014 发送缓存和句内停顿。
    int64_t queued_until_ = 0;
    int64_t speaking_until_ = 0;
    int64_t discard_until_ = 0;
};

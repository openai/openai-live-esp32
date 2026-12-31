#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <mutex>
#include <vector>
#include <opus.h>

// 7014 按 Opus 包推送，Live 按 20 ms 拉取。静音切换与解码互斥，避免旧帧跨过唤醒边界。
class LiveMic {
public:
    /** 在本轮采集开始前创建解码器。 */
    bool Open() {
        std::lock_guard lock(mutex_);
        muted_ = false;
        decoder_ = opus_decoder_create(24000, 1, nullptr);
        return decoder_ != nullptr;
    }

    /** SDK 停止采集后释放解码状态，避免把残余语音带入下一轮。 */
    void Close() {
        std::lock_guard lock(mutex_);
        queue_.clear();
        available_ = 0;
        if (decoder_) opus_decoder_destroy(decoder_);
        decoder_ = nullptr;
    }

    /** 静音时清除待发录音和解码器历史，返回状态是否发生变化。 */
    bool SetMuted(bool muted) {
        std::lock_guard lock(mutex_);
        if (muted_ == muted) return false;
        muted_ = muted;
        if (muted) {
            queue_.clear();
            available_ = 0;
            if (decoder_) opus_decoder_ctl(decoder_, OPUS_RESET_STATE);
        }
        return true;
    }

    /** 保留最近的帧，避免延迟持续累积。 */
    void Push(std::vector<uint8_t>&& packet) {
        std::lock_guard lock(mutex_);
        if (!decoder_ || muted_) return;
        if (queue_.size() == kQueueDepth) queue_.pop_front();
        queue_.push_back(std::move(packet));
    }

    /** 只消费实际解码的采样，欠载时用静音补齐。 */
    bool Read(int16_t* pcm, size_t samples) {
        std::lock_guard lock(mutex_);
        while (samples) {
            if (!available_) {
                if (muted_ || queue_.empty()) {
                    std::fill_n(pcm, samples, 0);
                    return true;
                }
                auto packet = std::move(queue_.front());
                queue_.pop_front();
                int n = opus_decode(decoder_, packet.data(), packet.size(), decoded_, kMaxSamples, 0);
                if (n <= 0) return false;
                offset_ = 0;
                available_ = n;
            }
            size_t count = std::min(samples, available_);
            std::copy_n(decoded_ + offset_, count, pcm);
            offset_ += count;
            available_ -= count;
            pcm += count;
            samples -= count;
        }
        return true;
    }

private:
    static constexpr size_t kQueueDepth = 4;  // 限制采集任务积压的 Opus 包数。
    static constexpr int kMaxSamples = 24000 * 120 / 1000;  // Opus 单包最长 120 ms。
    std::mutex mutex_;
    bool muted_ = false;
    std::deque<std::vector<uint8_t>> queue_;
    OpusDecoder* decoder_ = nullptr;
    int16_t decoded_[kMaxSamples];
    size_t offset_ = 0, available_ = 0;
};

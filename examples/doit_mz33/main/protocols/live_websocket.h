#pragma once

#include <atomic>
#include <mutex>
#include <live_transcript.h>
#include <esp_err.h>
#include "live_mic.h"

// 与 WebRTC 共用麦克风队列和播放回调。单个任务持有连接直到会话结束。
class LiveWebSocket {
public:
    /** 异步握手，上一轮尚未释放时拒绝重入。 */
    bool Start(LiveMic& microphone, esp_err_t (*write)(void*, const int16_t*, size_t));
    /** 停止推流，等待服务端确认关闭。 */
    void Stop() { stop_ = true; }
    /** 包括握手和等待关闭确认的时间。 */
    bool Busy() const { return busy_; }
    /** 只有收到 session.started 后才允许发送麦克风数据。 */
    bool Active() const { return active_; }
    /** 仅在字幕变化时复制，避免持锁操作屏幕。 */
    bool ReadTranscript(live_transcript_t& out) {
        std::lock_guard lock(mutex_);
        if (transcript_.revision == out.revision) return false;
        out = transcript_;
        return true;
    }

private:
    /** 在独立任务中串行处理 TLS、WebSocket 和音频时钟。 */
    void Run();

    std::atomic<bool> busy_{false}, active_{false}, stop_{false};
    std::mutex mutex_;
    live_transcript_t transcript_{};
    LiveMic* mic_ = nullptr;
    esp_err_t (*write_)(void*, const int16_t*, size_t) = nullptr;
};

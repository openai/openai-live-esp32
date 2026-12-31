#pragma once

#include <memory>
#include <live_transcript.h>
#include "protocol.h"

class OpenAiLive final : public Protocol {
public:
    /** 初始化所选 Live 协议，暂不连接服务器。 */
    bool Start() override;
    /** 异步建立 Live 会话。 */
    bool OpenAudioChannel() override;
    /** 立即停止采集和播放，通知 SDK 释放连接。 */
    void CloseAudioChannel() override;
    /** 连接期间也允许用户主动结束会话。 */
    bool IsAudioChannelOpened() const override;
    /** 将 7014 的 Opus 帧交给音频发送任务。 */
    bool SendAudio(std::unique_ptr<AudioStreamPacket> packet) override;
    /** 唤醒时停止本地播音，保留已建立的 Live 会话。 */
    void SendAbortSpeaking(AbortReason reason) override;
    /** Live 不接受小智控制消息。 */
    bool SendText(const std::string&) override { return false; }
    /** 握手未完成时提示正在连接，避免用户误以为已开始上传语音。 */
    void SendStartListening(ListeningMode) override;
    /** 结束手动聆听时同时关闭持续采集的 Live 通道。 */
    void SendStopListening() override { CloseAudioChannel(); }
    /** 在主循环处理异步连接、字幕和断线，避免网络任务直接切换界面。 */
    void Poll();

private:
    live_transcript_t transcript_{};  // 快照较大，避免占用主循环任务栈。
    bool initialized_ = false;
    bool connected_ = false;
};

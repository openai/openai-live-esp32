#ifndef WIFI_BOARD_H
#define WIFI_BOARD_H

#include "board.h"

class WifiBoard : public Board {
protected:
    bool wifi_config_mode_ = false;
    virtual void EnterWifiConfigMode();
    virtual std::string GetBoardJson() override;
    // 已配网但连接WiFi超时失败时的钩子。返回true表示板级已自行接管(本函数可不返回),
    // 返回false(默认)则维持原逻辑进入配网模式。板级可重写为弹出"重启/关闭AI"卡片。
    virtual bool OnWifiConnectFailed() { return false; }

public:
    WifiBoard();
    virtual std::string GetBoardType() override;
    virtual void StartNetwork() override;
    virtual NetworkInterface* GetNetwork() override;
    virtual const char* GetNetworkStateIcon() override;
    virtual void SetPowerSaveMode(bool enabled) override;
    virtual void ResetWifiConfiguration();
    virtual AudioCodec* GetAudioCodec() override { return nullptr; }
    virtual std::string GetDeviceStatusJson() override;
};

#endif // WIFI_BOARD_H

#pragma once

// 这里只保留类声明所需的最小头文件，其他实现相关的 heavy include 已移到 .cc
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "wifi_board.h"           // 基类 WifiBoard
#include "button.h"               // Button 类型（成员变量以值方式存在）
#include "audio/codecs/vb_audio_codec.h" // vbAudioCodec（成员变量以值方式存在）
#include <button_adc.h>
#include <esp_timer.h>
#include <esp_lcd_panel_vendor.h>
#include <driver/i2c_master.h> // i2c_master_bus_handle_t 类型
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>

// 前向声明以避免在头文件中包含大量实现细节
class LcdDisplay;
class PowerManager;
class PowerSaveTimer;
class MZ33Light;
typedef struct _lv_indev_t lv_indev_t;

// 音乐信息结构
struct MusicInfo {
    uint32_t index;      // 音乐索引
    std::string name;    // 音乐名称
};


/* ADC Buttons */
typedef enum {
    BSP_ADC_BUTTON_UP,
    BSP_ADC_BUTTON_DOWN,
    BSP_ADC_BUTTON_MODE,
    BSP_ADC_BUTTON_NUM
} bsp_adc_button_t;

class CustomBoard : public WifiBoard
{
private:
    Button boot_button_;
    Button *adc_button_[BSP_ADC_BUTTON_NUM];
    uint32_t power_save_mode_xz;
    uint32_t power_save_mode_ui;
    lv_indev_t *touch;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
    adc_oneshot_unit_handle_t bsp_adc_handle;
#endif
    LcdDisplay *display_;
    esp_lcd_panel_io_handle_t lcd_panel_io_;
    PowerManager *power_manager_ = nullptr;
    PowerSaveTimer *power_save_timer_;
    i2c_master_bus_handle_t touch_i2c_bus_;
    vbAudioCodec audio_codec_;
    MZ33Light *led_strip_;
    int battery_level_ = 100;
    bool charging_ = false;
    bool resume_music_after_wakeup_ = false;
    mutable std::vector<MusicInfo> music_list_view_;

    void InitializePowerSaveTimer();
    void InitializePowerManager();
    void ChangeVol(int val);
    void InitializeButtons();
    void InitializeI2c();
    void InitializeSpi();
    void Initializejd9855Display();
    void InitializeTouch();
    void InitializeMcp();
    void InitStrip();
    void RegisterVBEvent();
    void InitializeAlarmWatchdog();

public:
    CustomBoard();

    void setShutdownTime(int time);
    virtual AudioCodec *GetAudioCodec() override;
    virtual Led *GetLed() override;
    virtual Display *GetDisplay() override;
    virtual Backlight *GetBacklight() override;
    virtual bool GetBatteryLevel(int &level, bool& charging, bool& discharging) override;
    virtual void StartNetwork() override;
    virtual bool IsAiEnabled() override;
    virtual bool OnWifiConnectFailed() override;
    bool ReadBatteryLevel(int &battery_percent);
    bool EnsureMusicListSynced();

    lv_indev_t *getTouchIndev();
    void wakeUpPowerSaveTimer();
    void SetPowerSaveModeUi(bool enabled);
    virtual void SetPowerSaveMode(bool enabled) override;
    virtual void OnStateChanged() override;

    // 音乐列表相关方法
    // 获取音乐列表（会自动分页获取所有音乐）
    bool FetchMusicList();
    // 获取已存储的音乐列表
    const std::vector<MusicInfo>& GetMusicList() const;
    // 获取音乐总数
    uint32_t GetMusicTotalCount() const;
    // 检查音乐列表是否有效
    bool IsMusicListValid() const;
    bool IsMusicListComplete() const;
    bool IsMusicCacheFull() const;
    uint32_t GetMusicCachedCount() const;
};

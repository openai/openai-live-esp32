#pragma once

#include <cstdint>
#include <vector>
#include <mutex>

// #include "led/led.h"
#include "driver/gpio.h"   // gpio_num_t
#include "led_strip.h"     // led_strip_handle_t
#include "esp_timer.h"     // esp_timer_handle_t
#include "led/led.h"
// 简单 RGB 颜色结构
struct StripColor {
    uint8_t red = 0, green = 0, blue = 0; // RGB
};

class MZ33Led : public Led {
public:
    // io: GPIO 引脚；led_count: 灯珠数量
    explicit MZ33Led(gpio_num_t io, size_t led_count);
    ~MZ33Led();

    void OnStateChanged() override;

    // 立即整条同色（并刷新），动画置为 STATIC
    void setAllColor(const StripColor& color);

    // 开/关灯（关灯输出全黑但保留动画状态）
    void setOnOff(bool on);

    // HSV -> RGB（h:0..360, s:0..1, v:0..1）
    static StripColor HSV(float h, float s, float v);

    // 单色呼吸：duration_ms 为完整一次呼吸周期
    void singleBreath(const StripColor& color, uint32_t duration_ms);

    // 七彩呼吸：亮度按呼吸，色相连续变化
    void rainbowBreath(uint32_t duration_ms);
    void rainbow(uint32_t duration_ms);
    // 色相转一圈所需时间（默认 1000ms）
    void setRainbowSpeed(uint32_t hue_period_ms);

    // 单色闪烁：duration_ms 为一明一灭完整周期
    void Blink(const StripColor& color, uint32_t duration_ms);

    // 单色跑马（带尾巴）：num_tail 为尾巴长度（含头部）
    void scroll(const StripColor& color, size_t num_tail, uint32_t step_ms);

    // 全局亮度（0..1）
    void setGlobalBrightness(float b);

    // 帧间隔（ms），默认 16ms ≈ 60FPS
    void setFrameIntervalMs(uint32_t ms);

private:
    // 定时器回调 -> 推进动画 -> 刷新
    void onTimer_();

    // 刷到 led_strip
    void render_();

    // 呼吸波（0..1..0）
    static float breath_(uint32_t t_ms, uint32_t period_ms);
    static StripColor scale_(const StripColor& c, float k);
    void fillScaled_(const StripColor& c, float k);
    static uint8_t gamma8_(float v);
    uint8_t applyBrightness_(uint8_t v) const;

private:
    enum class Mode { STATIC, SINGLE_BREATH, RAINBOW_BREATH, RAINBOW, BLINK, SCROLL };

    // 配置
    gpio_num_t io_;
    size_t     n_{0};
    led_strip_handle_t strip_{nullptr};

    // 定时器
    esp_timer_handle_t timer_{nullptr};
    uint64_t last_us_{0};
    uint32_t frame_interval_us_{16000}; // 16ms

    // 状态
    std::mutex mutex_;
    std::vector<StripColor> pixels_;
    bool power_on_{true};
    Mode mode_{Mode::STATIC};

    // 动画参数
    StripColor base_{255,255,255};
    uint32_t t_ms_{0};
    uint32_t period_ms_{1000};
    uint32_t hue_period_ms_{1000};
    float    hue0_{0.f};
    size_t   tail_{8};
    size_t   head_{0};
    uint32_t scroll_step_ms_{60};
    float    global_brightness_{1.0f};
};

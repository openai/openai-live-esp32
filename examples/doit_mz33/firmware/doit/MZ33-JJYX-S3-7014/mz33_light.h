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
struct RgbColor {
    uint8_t red = 0, green = 0, blue = 0; // RGB
};
enum class Mode { INDICATE, CUSTOM};

class MZ33Light : public Led {
public:
    // io: GPIO 引脚；led_count: 灯珠数量
    explicit MZ33Light(gpio_num_t led_io, gpio_num_t strip_io, size_t led_count);
    ~MZ33Light();

    void OnStateChanged() override;

    // 立即整条同色（并刷新），动画置为 STATIC
    void setAllColor(const RgbColor& color);

    // 开/关灯（关灯输出全黑但保留动画状态）
    void setOnOff(bool on);

    void LedSetColor(const RgbColor& color);

    void LedBreath(const RgbColor& color, uint32_t duration_ms);

    void LedBlink(const RgbColor& color, uint32_t duration_ms);

    // 单灯多彩渐变：duration_ms 为完整一轮渐变周期
    void LedMultiGradient(uint32_t duration_ms);

    // HSV -> RGB（h:0..360, s:0..1, v:0..1）
    static RgbColor HSV(float h, float s, float v);

    void StripSetMode(Mode mode);

    void StripSetColor(uint16_t index, const RgbColor& color);

    void StripSetAllColor(const RgbColor& color);

    // 单色呼吸：duration_ms 为完整一次呼吸周期
    void StripSingleBreath(const RgbColor& color, uint32_t duration_ms);

    // 七彩呼吸：亮度按呼吸，色相连续变化
    void StripRainbowBreath(uint32_t duration_ms);
    void StripRainbow(uint32_t duration_ms);
    // 色相转一圈所需时间（默认 1000ms）
    void StripSetRainbowSpeed(uint32_t hue_period_ms);

    // 单色闪烁：duration_ms 为一明一灭完整周期
    void StripBlink(const RgbColor& color, uint32_t duration_ms);

    // 单色跑马（带尾巴）：num_tail 为尾巴长度（含头部）
    void StripScroll(const RgbColor& color, size_t num_tail, uint32_t step_ms);

    // 全局亮度（0..1）
    void setGlobalBrightness(uint8_t b);

    // 帧间隔（ms）
    void setFrameIntervalMs(uint32_t ms);

private:
    // 定时器回调 -> 推进动画 -> 刷新
    void onTimer_();

    // 刷到 led_strip
    void render_();

    // 呼吸波（0..1..0）
    static float breath_(uint32_t t_ms, uint32_t period_ms);
    static RgbColor scale_(const RgbColor& c, float k);
    static RgbColor hsvLinear_(float h, float s, float v);
    static RgbColor gradientColor_(uint32_t t_ms, uint32_t period_ms, float hue0);
    void fillScaled_(const RgbColor& c, float k);
    static uint8_t gamma8_(float v);
    uint8_t applyBrightness_(uint8_t v) const;
    uint8_t applyGradientBrightness_(uint8_t v, uint8_t local_brightness) const;

private:
    enum class LedMode { STATIC, BLINK, BREATH, MULTI_GRADIENT, FOLLOW_STRIP};
    enum class StripMode { STATIC, SINGLE_BREATH, RAINBOW_BREATH, RAINBOW, BLINK, SCROLL };

    struct LedCtx {
        bool on = true;
        uint8_t brightness = 100;
        Mode mode = Mode::INDICATE;
        LedMode led_mode = LedMode::STATIC;
        led_strip_handle_t strip = nullptr;
        RgbColor pixel;

        RgbColor base{255,255,255};
        uint32_t t_ms{0};
        uint32_t period_ms{1000};
        uint32_t hue_period_ms{1000};
        float    hue0{0.f};
    };

    struct StripCtx {
        bool on = true;
        uint8_t brightness = 100;
        Mode mode = Mode::INDICATE;
        StripMode strip_mode = StripMode::STATIC;
        led_strip_handle_t strip = nullptr;
        std::vector<RgbColor> pixels;
        size_t strip_count = 0;

        // 动画参数
        RgbColor base{255,255,255};
        uint32_t t_ms{0};
        uint32_t period_ms{1000};
        uint32_t hue_period_ms{1000};
        float    hue0{0.f};
        size_t   tail{8};
        size_t   head{0};
        uint32_t scroll_step_ms{60};
    };

    // 定时器
    esp_timer_handle_t timer_{nullptr};
    uint64_t last_us_{0};
    uint32_t frame_interval_us_{10000}; // 10ms

    // 状态
    std::mutex mutex_;

    bool on_{true};
    uint8_t brightness_{100};
    LedCtx led_;
    StripCtx strip_;
};

#include "mz33_light.h"

#include <algorithm>
#include <cmath>
#include "esp_log.h"
#include "application.h"

static const char* MZ33_TAG = "MZ33Light";

// ---------- 公有接口 ----------

MZ33Light::MZ33Light(gpio_num_t led_io, gpio_num_t strip_io, size_t strip_count){

    led_strip_rmt_config_t rmt_cfg = {};
    rmt_cfg.resolution_hz = 10 * 1000 * 1000; // 10 MHz

    strip_.strip_count = strip_count;
    strip_.pixels = std::vector<RgbColor>(strip_count, {0, 0, 0});

    // led_strip 驱动初始化（RMT 10MHz，WS2812，GRB）
    led_strip_config_t strip_cfg = {};
    strip_cfg.strip_gpio_num = strip_io;
    strip_cfg.max_leds = static_cast<int>(strip_.strip_count);
    strip_cfg.color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB;
    strip_cfg.led_model = LED_MODEL_WS2812;

    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &strip_.strip));
    ESP_ERROR_CHECK(led_strip_clear(strip_.strip));
    ESP_ERROR_CHECK(led_strip_refresh(strip_.strip));

    led_.pixel = RgbColor({0, 0, 0});

    // led_strip 驱动初始化（RMT 10MHz，WS2812，GRB）
    led_strip_config_t led_strip_cfg = {};
    led_strip_cfg.strip_gpio_num = led_io;
    led_strip_cfg.max_leds = static_cast<int>(1);
    led_strip_cfg.color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB;
    led_strip_cfg.led_model = LED_MODEL_WS2812;

    ESP_ERROR_CHECK(led_strip_new_rmt_device(&led_strip_cfg, &rmt_cfg, &led_.strip));
    ESP_ERROR_CHECK(led_strip_clear(led_.strip));
    led_strip_set_pixel(led_.strip, 0, 64, 64, 0);
    ESP_ERROR_CHECK(led_strip_refresh(led_.strip));

    // 定时器（在系统 timer 任务里跑）
    esp_timer_create_args_t args = {
        .callback = [](void* arg) {
            auto self = static_cast<MZ33Light*>(arg);
            std::lock_guard<std::mutex> lk(self->mutex_);
            self->onTimer_();
        },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "mz33_light",
        .skip_unhandled_events = false,
    };
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer_));
    last_us_ = esp_timer_get_time();
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer_, frame_interval_us_));
}

MZ33Light::~MZ33Light() {
    if (timer_) {
        esp_timer_stop(timer_);
        esp_timer_delete(timer_);
        timer_ = nullptr;
    }
    if (strip_.strip) {
        led_strip_clear(strip_.strip);
        led_strip_refresh(strip_.strip);
        led_strip_del(strip_.strip);
        strip_.strip = nullptr;
    }
}

void MZ33Light::setAllColor(const RgbColor& color) {
    std::lock_guard<std::mutex> lk(mutex_);

    led_.pixel = color;
    led_.led_mode = LedMode::STATIC;

    StripSetAllColor(color);
}

void MZ33Light::setOnOff(bool on) {
    std::lock_guard<std::mutex> lk(mutex_);
    on_ = on;
    render_();
}

void MZ33Light::LedSetColor(const RgbColor& color) {
    std::lock_guard<std::mutex> lk(mutex_);

    led_.base = color;
    led_.pixel = color;
    led_.led_mode = LedMode::STATIC;

    // render_();
}

void MZ33Light::LedBreath(const RgbColor& color, uint32_t duration_ms) {
    std::lock_guard<std::mutex> lk(mutex_);

    led_.base = color;
    led_.period_ms = std::max<uint32_t>(duration_ms, 50);
    led_.t_ms = 0;
    led_.led_mode = LedMode::BREATH;

    // render_();
}


void MZ33Light::LedBlink(const RgbColor& color, uint32_t duration_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    led_.base = color;
    led_.period_ms = std::max<uint32_t>(duration_ms, 50);
    led_.t_ms = 0;
    led_.led_mode = LedMode::BLINK;
}

void MZ33Light::LedMultiGradient(uint32_t duration_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    led_.period_ms = std::max<uint32_t>(duration_ms, 200);
    led_.t_ms = 0;
    led_.led_mode = LedMode::MULTI_GRADIENT;
}


RgbColor MZ33Light::HSV(float h, float s, float v) {
    h = fmodf(h, 360.f); if (h < 0) h += 360.f;
    s = std::clamp(s, 0.f, 1.f);
    v = std::clamp(v, 0.f, 1.f);
    float c = v * s;
    float x = c * (1 - fabsf(fmodf(h / 60.f, 2.f) - 1));
    float m = v - c;
    float r=0,g=0,b=0;
    if      (h < 60)  { r=c; g=x; b=0; }
    else if (h < 120) { r=x; g=c; b=0; }
    else if (h < 180) { r=0; g=c; b=x; }
    else if (h < 240) { r=0; g=x; b=c; }
    else if (h < 300) { r=x; g=0; b=c; }
    else              { r=c; g=0; b=x; }
    RgbColor out;
    out.red   = gamma8_((r + m) * 255.f);
    out.green = gamma8_((g + m) * 255.f);
    out.blue  = gamma8_((b + m) * 255.f);
    return out;
}

void MZ33Light::StripSetMode(Mode mode) {
    std::lock_guard<std::mutex> lk(mutex_);

    strip_.mode = mode;
}

void MZ33Light::StripSetAllColor(const RgbColor& color) {
    std::lock_guard<std::mutex> lk(mutex_);

    strip_.base = color;
    std::fill(strip_.pixels.begin(), strip_.pixels.end(), strip_.base);
    strip_.strip_mode = StripMode::STATIC;

    // render_();
}

void MZ33Light::StripSetColor(uint16_t index, const RgbColor& color) {
    // std::lock_guard<std::mutex> lk(mutex_);

    if(index >= strip_.strip_count){
        return;
    }

    if(index == 0){
        strip_.base = color;
    }
    strip_.pixels[index] = color;
    strip_.strip_mode = StripMode::STATIC;
}


void MZ33Light::StripSingleBreath(const RgbColor& color, uint32_t duration_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    strip_.base = color;
    strip_.period_ms = std::max<uint32_t>(duration_ms, 50);
    strip_.t_ms = 0;
    strip_.strip_mode = StripMode::SINGLE_BREATH;
}

void MZ33Light::StripRainbowBreath(uint32_t duration_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    strip_.period_ms = std::max<uint32_t>(duration_ms, 50);
    strip_.t_ms = 0;
    strip_.strip_mode = StripMode::RAINBOW_BREATH;
}

void MZ33Light::StripRainbow(uint32_t duration_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    strip_.hue_period_ms = std::max<uint32_t>(duration_ms, 50);
    strip_.t_ms = 0;
    strip_.strip_mode = StripMode::RAINBOW;
}

void MZ33Light::StripSetRainbowSpeed(uint32_t hue_period_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    strip_.hue_period_ms = std::max<uint32_t>(hue_period_ms, 10);
}

void MZ33Light::StripBlink(const RgbColor& color, uint32_t duration_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    strip_.base = color;
    strip_.period_ms = std::max<uint32_t>(duration_ms, 50);
    strip_.t_ms = 0;
    strip_.strip_mode = StripMode::BLINK;
}

void MZ33Light::StripScroll(const RgbColor& color, size_t num_tail, uint32_t step_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    strip_.base = color;
    strip_.scroll_step_ms = std::max<uint32_t>(step_ms, 5);
    strip_.tail = std::max<size_t>(1, num_tail);
    strip_.head = 0;
    strip_.t_ms = 0;
    strip_.strip_mode = StripMode::SCROLL;
}


void MZ33Light::setGlobalBrightness(uint8_t b) {
    std::lock_guard<std::mutex> lk(mutex_);
    brightness_ = b;
    render_();
}

void MZ33Light::setFrameIntervalMs(uint32_t ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    frame_interval_us_ = std::max<uint32_t>(ms, 5) * 1000U;
    // 重启定时器使设置生效
    if (timer_) {
        esp_timer_stop(timer_);
        esp_timer_start_periodic(timer_, frame_interval_us_);
    }
}

// ---------- 私有实现 ----------

void MZ33Light::onTimer_() {
    uint64_t now = esp_timer_get_time();
    uint32_t delta_ms = (uint32_t)((now - last_us_) / 1000ULL);
    if (delta_ms == 0) return;
    last_us_ = now;

    strip_.t_ms += delta_ms;
    led_.t_ms += delta_ms;

    switch (strip_.strip_mode) {
        case StripMode::STATIC:
            break;
        case StripMode::SINGLE_BREATH: {
            float f = breath_(strip_.t_ms, strip_.period_ms);
            fillScaled_(strip_.base, f);
            break;
        }
        case StripMode::RAINBOW_BREATH: {
            float f = breath_(strip_.t_ms, strip_.period_ms);
            float hue = fmodf(strip_.hue0 + (360.f * (float)strip_.t_ms / (float)strip_.hue_period_ms), 360.f);
            RgbColor c = HSV(hue, 1.0f, f);
            std::fill(strip_.pixels.begin(), strip_.pixels.end(), c);
            break;
        }
        case StripMode::RAINBOW: {
            float f = 1.0f;
            float hue = fmodf(strip_.hue0 + (360.f * (float)strip_.t_ms / (float)strip_.hue_period_ms), 360.f);
            RgbColor c = HSV(hue, 1.0f, f);
            strip_.base = c;
            std::fill(strip_.pixels.begin(), strip_.pixels.end(), strip_.base);
            break;
        }
        case StripMode::BLINK: {
            bool on = (strip_.t_ms % strip_.period_ms) < (strip_.period_ms / 2);
            if (on) std::fill(strip_.pixels.begin(), strip_.pixels.end(), strip_.base);
            else    std::fill(strip_.pixels.begin(), strip_.pixels.end(), RgbColor{0,0,0});
            break;
        }
        case StripMode::SCROLL: {
            if (strip_.t_ms >= strip_.scroll_step_ms) {
                strip_.t_ms = 0;
                strip_.head = (strip_.head + 1) % strip_.strip_count;
            }
            std::fill(strip_.pixels.begin(), strip_.pixels.end(), RgbColor{0,0,0});
            for (size_t i = 0; i < strip_.tail; ++i) {
                size_t idx = (strip_.head + strip_.strip_count - i) % strip_.strip_count;
                float k = 1.0f - (float)i / (float)std::max<size_t>(1, strip_.tail - 1);
                strip_.pixels[idx] = scale_(strip_.base, k);
            }
            break;
        }
    }

    switch (led_.led_mode) {
        case LedMode::STATIC:
            break;
        case LedMode::BLINK: {
            bool on = (led_.t_ms % led_.period_ms) < (led_.period_ms / 2);
            if (on) led_.pixel = led_.base;
            else    led_.pixel = RgbColor{0,0,0};
            break;
        }
        case LedMode::BREATH: {
            float f = breath_(led_.t_ms, led_.period_ms);
            led_.pixel = scale_(led_.base, f);
            break;
        }
        case LedMode::MULTI_GRADIENT: {
            led_.pixel = gradientColor_(led_.t_ms, led_.period_ms, led_.hue0);
            break;
        }
        case LedMode::FOLLOW_STRIP: {
            led_.base = strip_.base;
            led_.pixel = led_.base;
            break;
        }
    }


    render_();
}

void MZ33Light::render_() {
    if (!on_) {
        led_strip_clear(led_.strip);
        led_strip_refresh(led_.strip);
        led_strip_clear(strip_.strip);
        led_strip_refresh(strip_.strip);
    }

    if (!led_.on) {
        led_strip_clear(led_.strip);
        led_strip_refresh(led_.strip);
    }else{
        uint8_t r = 0;
        uint8_t g = 0;
        uint8_t b = 0;
        if (led_.led_mode == LedMode::MULTI_GRADIENT) {
            r = applyGradientBrightness_(led_.pixel.red, led_.brightness);
            g = applyGradientBrightness_(led_.pixel.green, led_.brightness);
            b = applyGradientBrightness_(led_.pixel.blue, led_.brightness);
        } else {
            r = applyBrightness_(led_.pixel.red);
            g = applyBrightness_(led_.pixel.green);
            b = applyBrightness_(led_.pixel.blue);
            r = gamma8_((float)r * (led_.brightness / 100.0f));
            g = gamma8_((float)g * (led_.brightness / 100.0f));
            b = gamma8_((float)b * (led_.brightness / 100.0f));
        }
        // API 传 RGB；底层会按 GRB 顺序重排
        led_strip_set_pixel(led_.strip, 0, r, g, b);
        led_strip_refresh(led_.strip);
    }

    if (!strip_.on) {
        led_strip_clear(strip_.strip);
        led_strip_refresh(strip_.strip);
    }else{
        for (size_t i = 0; i < strip_.strip_count; ++i) {
            uint8_t r = applyBrightness_(strip_.pixels[i].red);
            uint8_t g = applyBrightness_(strip_.pixels[i].green);
            uint8_t b = applyBrightness_(strip_.pixels[i].blue);
            r = gamma8_((float)r * (strip_.brightness/100.0));
            g = gamma8_((float)g * (strip_.brightness/100.0));
            b = gamma8_((float)b * (strip_.brightness/100.0));
            // API 传 RGB；底层会按 GRB 顺序重排
            led_strip_set_pixel(strip_.strip, i, r, g, b);
        }
        led_strip_refresh(strip_.strip);
    }
}

// 工具

float MZ33Light::breath_(uint32_t t_ms, uint32_t period_ms) {
    if (period_ms == 0) return 1.0f;
    float x = (float)(t_ms % period_ms) / (float)period_ms;
    return 0.5f * (1.f - cosf(2.f * (float)M_PI * x));
}

RgbColor MZ33Light::scale_(const RgbColor& c, float k) {
    k = std::clamp(k, 0.f, 1.f);
    RgbColor o;
    o.red   = gamma8_((float)c.red   * k);
    o.green = gamma8_((float)c.green * k);
    o.blue  = gamma8_((float)c.blue  * k);
    return o;
}

RgbColor MZ33Light::hsvLinear_(float h, float s, float v) {
    h = fmodf(h, 360.f); if (h < 0) h += 360.f;
    s = std::clamp(s, 0.f, 1.f);
    v = std::clamp(v, 0.f, 1.f);
    float c = v * s;
    float x = c * (1 - fabsf(fmodf(h / 60.f, 2.f) - 1));
    float m = v - c;
    float r = 0.f, g = 0.f, b = 0.f;
    if      (h < 60.f)  { r = c; g = x; b = 0.f; }
    else if (h < 120.f) { r = x; g = c; b = 0.f; }
    else if (h < 180.f) { r = 0.f; g = c; b = x; }
    else if (h < 240.f) { r = 0.f; g = x; b = c; }
    else if (h < 300.f) { r = x; g = 0.f; b = c; }
    else                { r = c; g = 0.f; b = x; }

    RgbColor out;
    out.red = static_cast<uint8_t>(std::clamp<int>(int((r + m) * 255.f + 0.5f), 0, 255));
    out.green = static_cast<uint8_t>(std::clamp<int>(int((g + m) * 255.f + 0.5f), 0, 255));
    out.blue = static_cast<uint8_t>(std::clamp<int>(int((b + m) * 255.f + 0.5f), 0, 255));
    return out;
}

RgbColor MZ33Light::gradientColor_(uint32_t t_ms, uint32_t period_ms, float hue0) {
    const float phase = period_ms == 0 ? 0.f : static_cast<float>(t_ms % period_ms) / static_cast<float>(period_ms);
    const float hue = fmodf(hue0 + phase * 360.f, 360.f);

    constexpr float kSaturation = 0.93f;
    constexpr float kWhiteFloor = 0.12f;
    constexpr float kTargetLuma = 0.50f;
    constexpr float kCompStrength = 0.72f;

    RgbColor raw = hsvLinear_(hue, kSaturation, 1.0f);
    float r = raw.red / 255.0f;
    float g = raw.green / 255.0f;
    float b = raw.blue / 255.0f;

    // 给低亮度色相一点白色底，减少纯蓝/纯红段的主观亮度塌陷。
    r = r * (1.0f - kWhiteFloor) + kWhiteFloor;
    g = g * (1.0f - kWhiteFloor) + kWhiteFloor;
    b = b * (1.0f - kWhiteFloor) + kWhiteFloor;

    const float luma = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    float gain = powf(kTargetLuma / std::max(luma, 0.001f), kCompStrength);
    const float peak = std::max({r, g, b});
    gain = std::min(gain, 1.0f / std::max(peak, 0.001f));

    r *= gain;
    g *= gain;
    b *= gain;

    RgbColor out;
    out.red = static_cast<uint8_t>(std::clamp<int>(int(r * 255.f + 0.5f), 0, 255));
    out.green = static_cast<uint8_t>(std::clamp<int>(int(g * 255.f + 0.5f), 0, 255));
    out.blue = static_cast<uint8_t>(std::clamp<int>(int(b * 255.f + 0.5f), 0, 255));
    return out;
}

void MZ33Light::fillScaled_(const RgbColor& c, float k) {
    RgbColor s = scale_(c, k);
    std::fill(strip_.pixels.begin(), strip_.pixels.end(), s);
}

uint8_t MZ33Light::gamma8_(float v) {
    v = std::clamp(v, 0.f, 255.f);
    float x = v / 255.f;
    x = powf(x, 2.2f);
    return (uint8_t)std::clamp<int>(int(x * 255.f + 0.5f), 0, 255);
}

uint8_t MZ33Light::applyBrightness_(uint8_t v) const {
    return gamma8_((float)v * (brightness_/100.0));
}

uint8_t MZ33Light::applyGradientBrightness_(uint8_t v, uint8_t local_brightness) const {
    const float level = (v / 255.0f) * (brightness_ / 100.0f) * (local_brightness / 100.0f);
    return gamma8_(level * 255.0f);
}

void MZ33Light::OnStateChanged() {
    auto& app = Application::GetInstance();
    auto device_state = app.GetDeviceState();
    switch (device_state) {
        case kDeviceStateStarting: {
            if(strip_.mode == Mode::INDICATE){
                StripScroll({255,255,0}, 5, 20);
            }
            if(led_.mode == Mode::INDICATE){
                LedBreath({255,255,0}, 1000);
            }
            break;
        }
        case kDeviceStateWifiConfiguring: {
            if(strip_.mode == Mode::INDICATE){
                StripScroll({255,255,0}, 5, 20);
            }
            if(led_.mode == Mode::INDICATE){
                LedBlink({255,255,0}, 1000);
            }
            break;
        }
        case kDeviceStateIdle:{
            if(strip_.mode == Mode::INDICATE){
                StripSetAllColor({0,0,0});
            }
            if(led_.mode == Mode::INDICATE){
                // LedSetColor({0,0,0});
                LedMultiGradient(5000);
            }
            break;
        }
        case kDeviceStateConnecting: {
            // RgbColor color = { low_brightness_, low_brightness_, default_brightness_ };
            // SetAllColor(color);
            break;
        }
        case kDeviceStateListening: {
            if(strip_.mode == Mode::INDICATE){
                StripSetAllColor({0,255,0});
            }
            if(led_.mode == Mode::INDICATE){
                LedSetColor({0,255,0});
            }
            break;
        }
        case kDeviceStateSpeaking: {
            RgbColor color = { 0, 0, 255 };
            if(strip_.mode == Mode::INDICATE){
                StripSetAllColor(color);
            }
            if(led_.mode == Mode::INDICATE){
                LedSetColor(color);
            }
            break;
        }
        case kDeviceStateUpgrading: {
            if(strip_.mode == Mode::INDICATE){
                StripScroll({0,0,255}, 5, 20);
            }
            if(led_.mode == Mode::INDICATE){
                LedBlink({255,255,0}, 500);
            }
            break;
        }
        case kDeviceStateActivating: {
            // RgbColor color = { low_brightness_, default_brightness_, low_brightness_ };
            // StripBlink(color, 500);
            break;
        }
        // case kDeviceStateMusicPlaying: {
        //     RgbColor color = { low_brightness_, low_brightness_, default_brightness_ };
        //     SetAllColor(color);
        //     break;
        // }
        default:
            ESP_LOGW("MZ33Light", "Unknown led strip event: %d", device_state);
            return;
    }
}

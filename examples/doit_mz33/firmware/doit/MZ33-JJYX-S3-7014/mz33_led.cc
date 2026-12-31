#include "mz33_led.h"

#include <algorithm>
#include <cmath>
#include "esp_log.h"
#include "application.h"

static const char* MZ33_TAG = "MZ33Led";

// ---------- 公有接口 ----------

MZ33Led::MZ33Led(gpio_num_t io, size_t led_count)
    : io_(io), n_(led_count), pixels_(led_count) {

    // led_strip 驱动初始化（RMT 10MHz，WS2812，GRB）
    led_strip_config_t strip_cfg = {};
    strip_cfg.strip_gpio_num = io_;
    strip_cfg.max_leds = static_cast<int>(n_);
    strip_cfg.color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB;
    strip_cfg.led_model = LED_MODEL_WS2812;

    led_strip_rmt_config_t rmt_cfg = {};
    rmt_cfg.resolution_hz = 10 * 1000 * 1000; // 10 MHz

    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &strip_));
    ESP_ERROR_CHECK(led_strip_clear(strip_));
    ESP_ERROR_CHECK(led_strip_refresh(strip_));

    // 定时器（在系统 timer 任务里跑）
    esp_timer_create_args_t args = {
        .callback = [](void* arg) {
            auto self = static_cast<MZ33Led*>(arg);
            std::lock_guard<std::mutex> lk(self->mutex_);
            self->onTimer_();
        },
        .arg = this,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "mz33_strip",
        .skip_unhandled_events = false,
    };
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer_));
    last_us_ = esp_timer_get_time();
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer_, frame_interval_us_));
}

MZ33Led::~MZ33Led() {
    if (timer_) {
        esp_timer_stop(timer_);
        esp_timer_delete(timer_);
        timer_ = nullptr;
    }
    if (strip_) {
        led_strip_clear(strip_);
        led_strip_refresh(strip_);
        led_strip_del(strip_);
        strip_ = nullptr;
    }
}

void MZ33Led::setAllColor(const StripColor& color) {
    std::lock_guard<std::mutex> lk(mutex_);
    std::fill(pixels_.begin(), pixels_.end(), color);
    mode_ = Mode::STATIC;
    render_();
}

void MZ33Led::setOnOff(bool on) {
    std::lock_guard<std::mutex> lk(mutex_);
    power_on_ = on;
    render_();
}

StripColor MZ33Led::HSV(float h, float s, float v) {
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
    StripColor out;
    out.red   = gamma8_((r + m) * 255.f);
    out.green = gamma8_((g + m) * 255.f);
    out.blue  = gamma8_((b + m) * 255.f);
    return out;
}

void MZ33Led::singleBreath(const StripColor& color, uint32_t duration_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    base_ = color;
    period_ms_ = std::max<uint32_t>(duration_ms, 50);
    t_ms_ = 0;
    mode_ = Mode::SINGLE_BREATH;
}

void MZ33Led::rainbowBreath(uint32_t duration_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    period_ms_ = std::max<uint32_t>(duration_ms, 50);
    t_ms_ = 0;
    mode_ = Mode::RAINBOW_BREATH;
}

void MZ33Led::rainbow(uint32_t duration_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    hue_period_ms_ = std::max<uint32_t>(duration_ms, 50);
    t_ms_ = 0;
    mode_ = Mode::RAINBOW;
}

void MZ33Led::setRainbowSpeed(uint32_t hue_period_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    hue_period_ms_ = std::max<uint32_t>(hue_period_ms, 10);
}

void MZ33Led::Blink(const StripColor& color, uint32_t duration_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    base_ = color;
    period_ms_ = std::max<uint32_t>(duration_ms, 50);
    t_ms_ = 0;
    mode_ = Mode::BLINK;
}

void MZ33Led::scroll(const StripColor& color, size_t num_tail, uint32_t step_ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    base_ = color;
    scroll_step_ms_ = std::max<uint32_t>(step_ms, 5);
    tail_ = std::max<size_t>(1, num_tail);
    head_ = 0;
    t_ms_ = 0;
    mode_ = Mode::SCROLL;
}


void MZ33Led::setGlobalBrightness(float b) {
    std::lock_guard<std::mutex> lk(mutex_);
    global_brightness_ = std::clamp(b, 0.f, 1.f);
    render_();
}

void MZ33Led::setFrameIntervalMs(uint32_t ms) {
    std::lock_guard<std::mutex> lk(mutex_);
    frame_interval_us_ = std::max<uint32_t>(ms, 5) * 1000U;
    // 重启定时器使设置生效
    if (timer_) {
        esp_timer_stop(timer_);
        esp_timer_start_periodic(timer_, frame_interval_us_);
    }
}

// ---------- 私有实现 ----------

void MZ33Led::onTimer_() {
    uint64_t now = esp_timer_get_time();
    uint32_t delta_ms = (uint32_t)((now - last_us_) / 1000ULL);
    if (delta_ms == 0) return;
    last_us_ = now;

    t_ms_ += delta_ms;

    switch (mode_) {
        case Mode::STATIC:
            break;
        case Mode::SINGLE_BREATH: {
            float f = breath_(t_ms_, period_ms_);
            fillScaled_(base_, f);
            break;
        }
        case Mode::RAINBOW_BREATH: {
            float f = breath_(t_ms_, period_ms_);
            float hue = fmodf(hue0_ + (360.f * (float)t_ms_ / (float)hue_period_ms_), 360.f);
            StripColor c = HSV(hue, 1.0f, f);
            std::fill(pixels_.begin(), pixels_.end(), c);
            break;
        }
        case Mode::RAINBOW: {
            float f = 1.0f;
            float hue = fmodf(hue0_ + (360.f * (float)t_ms_ / (float)hue_period_ms_), 360.f);
            StripColor c = HSV(hue, 1.0f, f);
            std::fill(pixels_.begin(), pixels_.end(), c);
            break;
        }
        case Mode::BLINK: {
            bool on = (t_ms_ % period_ms_) < (period_ms_ / 2);
            if (on) std::fill(pixels_.begin(), pixels_.end(), base_);
            else    std::fill(pixels_.begin(), pixels_.end(), StripColor{0,0,0});
            break;
        }
        case Mode::SCROLL: {
            if (t_ms_ >= scroll_step_ms_) {
                t_ms_ = 0;
                head_ = (head_ + 1) % n_;
            }
            std::fill(pixels_.begin(), pixels_.end(), StripColor{0,0,0});
            for (size_t i = 0; i < tail_; ++i) {
                size_t idx = (head_ + n_ - i) % n_;
                float k = 1.0f - (float)i / (float)std::max<size_t>(1, tail_ - 1);
                pixels_[idx] = scale_(base_, k);
            }
            break;
        }
    }

    render_();
}

void MZ33Led::render_() {
    if (!strip_) return;

    if (!power_on_) {
        (void)led_strip_clear(strip_);
        (void)led_strip_refresh(strip_);
        return;
    }

    for (size_t i = 0; i < n_; ++i) {
        uint8_t r = applyBrightness_(pixels_[i].red);
        uint8_t g = applyBrightness_(pixels_[i].green);
        uint8_t b = applyBrightness_(pixels_[i].blue);
        // API 传 RGB；底层会按 GRB 顺序重排
        (void)led_strip_set_pixel(strip_, i, r, g, b);
    }
    (void)led_strip_refresh(strip_);
}

// 工具

float MZ33Led::breath_(uint32_t t_ms, uint32_t period_ms) {
    if (period_ms == 0) return 1.0f;
    float x = (float)(t_ms % period_ms) / (float)period_ms;
    return 0.5f * (1.f - cosf(2.f * (float)M_PI * x));
}

StripColor MZ33Led::scale_(const StripColor& c, float k) {
    k = std::clamp(k, 0.f, 1.f);
    StripColor o;
    o.red   = gamma8_((float)c.red   * k);
    o.green = gamma8_((float)c.green * k);
    o.blue  = gamma8_((float)c.blue  * k);
    return o;
}

void MZ33Led::fillScaled_(const StripColor& c, float k) {
    StripColor s = scale_(c, k);
    std::fill(pixels_.begin(), pixels_.end(), s);
}

uint8_t MZ33Led::gamma8_(float v) {
    v = std::clamp(v, 0.f, 255.f);
    float x = v / 255.f;
    x = powf(x, 2.2f);
    return (uint8_t)std::clamp<int>(int(x * 255.f + 0.5f), 0, 255);
}

uint8_t MZ33Led::applyBrightness_(uint8_t v) const {
    return gamma8_((float)v * global_brightness_);
}

void MZ33Led::OnStateChanged() {
    auto& app = Application::GetInstance();
    auto device_state = app.GetDeviceState();
    switch (device_state) {
        case kDeviceStateStarting: {
            scroll({255,255,0}, 5, 20);
            break;
        }
        case kDeviceStateWifiConfiguring: {
            scroll({255,255,0}, 5, 20);
            break;
        }
        case kDeviceStateIdle:{
            setAllColor({0,0,0});
            break;
        }
        case kDeviceStateConnecting: {
            // StripColor color = { low_brightness_, low_brightness_, default_brightness_ };
            // SetAllColor(color);
            break;
        }
        case kDeviceStateListening: {
            setAllColor({0,255,0});
            break;
        }
        case kDeviceStateSpeaking: {
            StripColor color = { 0, 0, 255 };
            setAllColor(color);
            break;
        }
        case kDeviceStateUpgrading: {
            scroll({0,0,255}, 5, 20);
            break;
        }
        case kDeviceStateActivating: {
            // StripColor color = { low_brightness_, default_brightness_, low_brightness_ };
            // Blink(color, 500);
            break;
        }
        // case kDeviceStateMusicPlaying: {
        //     StripColor color = { low_brightness_, low_brightness_, default_brightness_ };
        //     SetAllColor(color);
        //     break;
        // }
        default:
            ESP_LOGW("mz33led", "Unknown led strip event: %d", device_state);
            return;
    }
}

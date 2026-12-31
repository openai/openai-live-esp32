#include "FaceAnimation.hpp"

#include "MooncakeOrbGeometry.hpp"
#include "VoiceDisplay.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace t_keyboard_face {
namespace {

constexpr int kSize = 128;
constexpr int64_t kFrameUs = 33333;

State state = State::Idle;
uint8_t cycle_speed_level = 3;
uint16_t *pixels = nullptr;
int64_t next_frame_us = 0;
uint32_t cycle_index = 0;

struct Palette {
    uint8_t background;
    float lightness;
    float fade;
};

mooncake_orb::State orb_state(State value, float seconds) {
    if (value == State::Idle) {
        static constexpr mooncake_orb::State kIdleModes[] = {
            mooncake_orb::State::kWorking, mooncake_orb::State::kSearching,
            mooncake_orb::State::kSolving, mooncake_orb::State::kListening,
            mooncake_orb::State::kConnecting, mooncake_orb::State::kWeaving,
            mooncake_orb::State::kComposing, mooncake_orb::State::kBreathing,
            mooncake_orb::State::kShaping,
        };
        const auto index = static_cast<std::size_t>(seconds / 3.8f) %
                           (sizeof(kIdleModes) / sizeof(kIdleModes[0]));
        return kIdleModes[index];
    }
    switch (value) {
        case State::Waiting:
            return mooncake_orb::State::kListening;
        case State::Curious:
            return mooncake_orb::State::kSearching;
        case State::Blocked:
            return mooncake_orb::State::kConnecting;
        case State::Working:
            return mooncake_orb::State::kWorking;
        case State::Thinking:
            return mooncake_orb::State::kSolving;
        case State::Focused:
            return mooncake_orb::State::kWeaving;
        case State::Happy:
        case State::Done:
            return mooncake_orb::State::kComposing;
        case State::Shy:
            return mooncake_orb::State::kShaping;
        case State::Sleep:
        case State::Drowsy:
            return mooncake_orb::State::kBreathing;
        default:
            return mooncake_orb::State::kWeaving;
    }
}

uint16_t gray565(uint8_t gray) {
    return static_cast<uint16_t>(((gray >> 3) << 11) |
                                 ((gray >> 2) << 5) | (gray >> 3));
}

float lerp(float a, float b, float amount) {
    return a + (b - a) * amount;
}

float shade(const Palette &palette, float brightness) {
    const float ink = 255.0f * lerp(brightness, 1.0f - brightness,
                                        palette.lightness);
    return lerp(static_cast<float>(palette.background), ink, palette.fade);
}

void blend(uint16_t &pixel, float ink, float coverage) {
    const float alpha = std::clamp(coverage, 0.0f, 1.0f);
    if (alpha <= 0.0f) return;
    const float old_gray = static_cast<float>((pixel >> 5) & 63) * (255.0f / 63.0f);
    pixel = gray565(static_cast<uint8_t>(std::clamp(
        lerp(old_gray, ink, alpha), 0.0f, 255.0f)));
}

void draw_dot(const mooncake_orb::Dot &dot, const Palette &palette) {
    const float ink = shade(palette, dot.brightness);
    const float extent = dot.radius + 0.5f;
    const int first_x = std::max(0, static_cast<int>(std::floor(dot.center.x - extent)));
    const int last_x = std::min(kSize, static_cast<int>(std::ceil(dot.center.x + extent)));
    const int first_y = std::max(0, static_cast<int>(std::floor(dot.center.y - extent)));
    const int last_y = std::min(kSize, static_cast<int>(std::ceil(dot.center.y + extent)));
    for (int y = first_y; y < last_y; ++y) {
        uint16_t *row = pixels + y * kSize;
        const float dy = y + 0.5f - dot.center.y;
        for (int x = first_x; x < last_x; ++x) {
            const float dx = x + 0.5f - dot.center.x;
            const float coverage = std::clamp(extent - std::sqrt(dx * dx + dy * dy),
                                              0.0f, 1.0f) * dot.opacity;
            blend(row[x], ink, coverage);
        }
    }
}

void draw_stroke(const mooncake_orb::Vec2 &a, const mooncake_orb::Vec2 &b,
                 float opacity, const Palette &palette) {
    auto first = a;
    auto second = b;
    if (first.y > second.y) std::swap(first, second);
    constexpr float extent = 0.95f;
    const float ink = shade(palette, 0.70f);
    const float sx = second.x - first.x;
    const float sy = second.y - first.y;
    const float inverse_length_sq = 1.0f / std::max(1.0e-6f, sx * sx + sy * sy);
    const int first_y = std::max(0, static_cast<int>(std::floor(first.y - extent)));
    const int last_y = std::min(kSize, static_cast<int>(std::ceil(second.y + extent)));
    for (int y = first_y; y < last_y; ++y) {
        uint16_t *row = pixels + y * kSize;
        const float dy = y + 0.5f - first.y;
        const float row_start = sy > 0.001f ? std::clamp((dy - extent) / sy, 0.0f, 1.0f) : 0.0f;
        const float row_end = sy > 0.001f ? std::clamp((dy + extent) / sy, 0.0f, 1.0f) : 1.0f;
        const float left = first.x + std::min(row_start * sx, row_end * sx);
        const float right = first.x + std::max(row_start * sx, row_end * sx);
        const int first_x = std::max(0, static_cast<int>(std::floor(left - extent)));
        const int last_x = std::min(kSize, static_cast<int>(std::ceil(right + extent)));
        for (int x = first_x; x < last_x; ++x) {
            const float dx = x + 0.5f - first.x;
            const float t = std::clamp((dx * sx + dy * sy) * inverse_length_sq, 0.0f, 1.0f);
            const float ex = dx - sx * t;
            const float ey = dy - sy * t;
            const float coverage = std::max(0.0f, extent - std::sqrt(ex * ex + ey * ey));
            blend(row[x], ink, coverage * opacity);
        }
    }
}

void render_orb() {
    if (!pixels) return;
    const int64_t now = esp_timer_get_time();
    const float seconds = static_cast<float>(now) / 1000000.0f *
                          (0.75f + static_cast<float>(cycle_speed_level) * 0.18f);
    const float lightness = 0.0f;
    const Palette palette{0x00, lightness, 1.0f};
    std::fill_n(pixels, kSize * kSize, gray565(palette.background));

    static mooncake_orb::OrbFrame frame;
    frame.Generate(orb_state(state, seconds), seconds, kSize);
    for (std::size_t i = 0; i < frame.edge_count; ++i) {
        const auto edge = frame.edges[i];
        draw_stroke(frame.nodes[edge.first], frame.nodes[edge.second],
                    edge.opacity / 255.0f, palette);
    }
    for (std::size_t i = 0; i < frame.dot_count; ++i)
        draw_dot(frame.dots[i], palette);

    auto &lcd = KeyboardVoice::display3;
    lcd.setSwapBytes(true);
    lcd.pushImage(0, 0, kSize, kSize, pixels);
    next_frame_us = now + kFrameUs;
}

} // namespace

void init() {
    state = State::Idle;
    cycle_index = 8;
    if (!pixels) {
        pixels = static_cast<uint16_t *>(heap_caps_malloc(
            kSize * kSize * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
    if (pixels) std::fill_n(pixels, kSize * kSize, 0);
    next_frame_us = 0;
}

void set(State next) {
    state = next;
}

void cycle() {
    static constexpr State states[] = {
        State::Working, State::Curious, State::Thinking,
        State::Waiting, State::Blocked, State::Focused,
        State::Happy, State::Sleep, State::Shy,
    };
    cycle_index = (cycle_index + 1) % (sizeof(states) / sizeof(states[0]));
    set(states[cycle_index]);
}

void set_cycle_speed(uint8_t level) {
    cycle_speed_level = std::clamp<uint8_t>(level, 1, 5);
}

uint8_t cycle_speed() { return cycle_speed_level; }

void update() {
    if (!KeyboardVoice::displaysReady || !KeyboardVoice::display3.isInitialized()) return;
    const int64_t now = esp_timer_get_time();
    if (now >= next_frame_us) render_orb();
}

} // namespace t_keyboard_face

#include "MooncakePanels.hpp"

#include "VoiceDisplay.h"
#include "esp_timer.h"
#include <LovyanGFX.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace mooncake_panels {
namespace {

constexpr int kW = 128;
constexpr int kH = 128;
constexpr uint16_t q565(uint32_t hex) {
    const uint8_t r0 = static_cast<uint8_t>(hex >> 16);
    const uint8_t g0 = static_cast<uint8_t>(hex >> 8);
    const uint8_t b0 = static_cast<uint8_t>(hex);
    const uint8_t r = static_cast<uint8_t>((r0 * 31 + 127) / 255);
    const uint8_t g = static_cast<uint8_t>((g0 * 63 + 127) / 255);
    const uint8_t b = static_cast<uint8_t>((b0 * 31 + 127) / 255);
    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

constexpr uint16_t kIceBg = q565(0x000000);
constexpr uint16_t kMe = q565(0x03c5ff);
constexpr uint16_t kMeInk = q565(0x00347c);
constexpr uint16_t kAisha = q565(0xb4dcff);
constexpr uint16_t kAishaInk = q565(0x1a4e78);
constexpr uint16_t kMeShadow = q565(0x004b68);
constexpr uint16_t kAishaShadow = q565(0x41687d);
constexpr uint16_t kMeHighlight = q565(0x7ee8ff);
constexpr uint16_t kAishaHighlight = q565(0xe7f8ff);
constexpr int64_t kEntryUs = 300000;

struct Bubble {
    char text[72]{};
    int start_y = 0;
    int target_y = 0;
    int height = 0;
    int line_count = 1;
    uint32_t group = 0;
};

struct Panel {
    lgfx::LGFX_Sprite sprite;
    Bubble bubbles[4]{};
    char last_message[192]{};
    uint32_t next_group = 0;
    uint32_t last_group = 0;
    int bubble_count = 0;
    int64_t changed_us = 0;
    bool dirty = true;
    bool initialized = false;
    bool outgoing = false;
};

Panel key2_ai_panel{lgfx::LGFX_Sprite(&KeyboardVoice::display2)};
Panel key4_user_panel{lgfx::LGFX_Sprite(&KeyboardVoice::display4)};

float lerp(float a, float b, float amount) { return a + (b - a) * amount; }

int utf8_bytes(unsigned char first) {
    if ((first & 0x80) == 0) return 1;
    if ((first & 0xe0) == 0xc0) return 2;
    if ((first & 0xf0) == 0xe0) return 3;
    if ((first & 0xf8) == 0xf0) return 4;
    return 1;
}

int text_width(const char *text) {
    if (!text || !*text) return 0;
    return KeyboardVoice::display2.textWidth(text, &fonts::efontCN_16);
}

// Split by measured pixels, not by an approximate UTF-8 character count. The
// final clip in draw_bubble is still kept as a hard safety boundary.
const char *take_chunk(const char *cursor, char *out, size_t capacity, int &line_count) {
    constexpr int kMaxTextWidth = 58;
    if (!cursor || !*cursor) {
        strlcpy(out, "...", capacity);
        line_count = 1;
        return cursor;
    }
    int written = 0;
    line_count = 0;
    while (*cursor && line_count < 3 && written + 1 < static_cast<int>(capacity)) {
        char line[72]{};
        int line_bytes = 0;
        bool wrote_line = false;
        while (*cursor && *cursor != '\n') {
            const int bytes = utf8_bytes(static_cast<unsigned char>(*cursor));
            if (line_bytes + bytes >= static_cast<int>(sizeof(line))) break;
            std::memcpy(line + line_bytes, cursor, bytes);
            line[line_bytes + bytes] = 0;
            const int measured = text_width(line);
            if (measured > kMaxTextWidth && wrote_line) break;
            for (int i = 0; i < bytes && written + 1 < static_cast<int>(capacity); ++i)
                out[written++] = cursor[i];
            line_bytes += bytes;
            cursor += bytes;
            wrote_line = true;
            if (measured > kMaxTextWidth) break;
        }
        ++line_count;
        if (*cursor == '\n') {
            ++cursor;
            if (line_count < 3 && written + 1 < static_cast<int>(capacity))
                out[written++] = '\n';
        } else if (*cursor && line_count < 3) {
            if (written + 1 < static_cast<int>(capacity)) out[written++] = '\n';
        } else {
            break;
        }
    }
    out[written] = 0;
    return cursor;
}

void layout_bubbles(Panel &panel, bool newly_added) {
    int y = kH - 5;
    for (int i = panel.bubble_count - 1; i >= 0; --i) {
        Bubble &bubble = panel.bubbles[i];
        bubble.height = 24 + bubble.line_count * 15;
        bubble.target_y = y - bubble.height;
        if (!newly_added) {
            bubble.start_y = bubble.target_y;
        } else if (i == panel.bubble_count - 1) {
            bubble.start_y = bubble.target_y + 10;
        }
        y = bubble.target_y - 4;
    }
}

void append_text(Panel &panel, const char *text) {
    if (!text || !text[0]) text = "...";
    if (!std::strcmp(text, "等待 AI 回复...")) text = "等待 AI\n回复...";
    if (!std::strcmp(text, "等待语音输入...")) text = "等待语音\n输入...";
    if (!std::strcmp(text, "Waiting for voice...")) text = "Waiting\nfor\nvoice..";
    if (!std::strcmp(text, "Waiting for reply...")) text = "Waiting\nfor\nreply..";
    if (std::strncmp(panel.last_message, text, sizeof(panel.last_message)) == 0)
        return;

    const std::size_t old_length = std::strlen(panel.last_message);
    const std::size_t new_length = std::strlen(text);
    const bool is_revision = panel.last_message[0] &&
        ((old_length <= new_length &&
          std::strncmp(text, panel.last_message, old_length) == 0) ||
         (new_length <= old_length &&
          std::strncmp(panel.last_message, text, new_length) == 0) ||
         std::strncmp(panel.last_message, "等待", 6) == 0);
    const uint32_t group = is_revision && panel.last_group != 0
        ? panel.last_group : ++panel.next_group;

    if (is_revision) {
        int kept = 0;
        for (int i = 0; i < panel.bubble_count; ++i) {
            if (panel.bubbles[i].group != panel.last_group)
                panel.bubbles[kept++] = panel.bubbles[i];
        }
        panel.bubble_count = kept;
    }
    strlcpy(panel.last_message, text, sizeof(panel.last_message));
    panel.last_group = group;
    for (int i = 0; i < panel.bubble_count; ++i)
        panel.bubbles[i].start_y = panel.bubbles[i].target_y;

    const char *cursor = text;
    do {
        if (panel.bubble_count == 4) {
            for (int i = 1; i < 4; ++i) panel.bubbles[i - 1] = panel.bubbles[i];
            --panel.bubble_count;
        }
        Bubble &bubble = panel.bubbles[panel.bubble_count++];
        bubble = {};
        bubble.group = group;
        cursor = take_chunk(cursor, bubble.text, sizeof(bubble.text), bubble.line_count);
        bubble.start_y = kH + 10;
    } while (cursor && *cursor);

    layout_bubbles(panel, !is_revision);
    panel.changed_us = esp_timer_get_time();
    panel.dirty = true;
}

// Rasterized from the Aisha portrait equations in MooncakeUI l1_m3_chat.
uint16_t portrait_pixel(int px, int py) {
    constexpr float factor = 100.0f / 29.0f;
    const float x = (px + 0.5f) * factor;
    const float y = (py + 0.5f) * factor;
    const auto oval = [=](float cx, float cy, float rx, float ry) {
        const float dx = (x - cx) / rx;
        const float dy = (y - cy) / ry;
        return dx * dx + dy * dy <= 1.0f;
    };
    if (!oval(50, 50, 50, 50)) return kIceBg;
    uint32_t color = 0xc76be2;
    if (oval(50, 49, 32, 34)) color = 0x311554;
    if (oval(52, 100, 40, 28)) color = 0x6a2999;
    if (oval(52, 95, 19, 17)) color = 0xf2b7f4;
    if (oval(51, 72, 10, 15)) color = 0xc974b8;
    if (oval(51, 47, 19, 23)) color = 0xeea1d5;
    if ((oval(45, 28, 26, 17) || oval(31, 44, 12, 20)) &&
        !oval(55, 50, 18, 20)) color = 0x311554;
    if (oval(46, 47, 2.4f, 2.7f) || oval(59.5f, 46.5f, 2.4f, 2.7f))
        color = 0x311554;
    if (oval(53.5f, 57, 4.6f, 1.7f)) color = 0x9b2c78;
    return q565(color);
}

void draw_avatar(lgfx::LGFX_Sprite &lcd, int y) {
    static uint16_t avatar[29 * 29];
    for (int py = 0; py < 29; ++py)
        for (int px = 0; px < 29; ++px)
            avatar[py * 29 + px] = portrait_pixel(px, py);
    lcd.pushImage(8, y, 29, 29, avatar);
}

void draw_bubble(lgfx::LGFX_Sprite &lcd, const Bubble &bubble, bool outgoing,
                 int y, bool draw_portrait) {
    // This follows MooncakeUI's DrawLiveBubble geometry: the body is one
    // rounded rectangle, the sender-side corners morph independently, and the
    // tail is a small rounded lip rather than a second outlined rectangle.
    const int width = outgoing ? 76 : 79;
    const int x = outgoing ? 44 : 32;
    const int radius = 19;
    const int tail = 5;
    const uint16_t fill = outgoing ? kMe : kAisha;
    const uint16_t ink = outgoing ? kMeInk : kAishaInk;
    const uint16_t shadow = outgoing ? kMeShadow : kAishaShadow;
    const uint16_t highlight = outgoing ? kMeHighlight : kAishaHighlight;
    const int right_x = x + width - radius;
    const int bottom_y = y + bubble.height - radius;

    // A single shadowed body is painted first. The tail belongs to the same
    // body and is never outlined as a second rectangle.
    lcd.fillRoundRect(x, y + 2, width, bubble.height, radius, shadow);
    const int shadow_tail_x = outgoing ? x + width - tail : x - tail;
    lcd.fillRoundRect(shadow_tail_x, y + bubble.height - 9, tail * 2, 11, 3, shadow);
    lcd.fillRoundRect(x, y, width, bubble.height, radius, fill);
    const int side_x = outgoing ? right_x : x;
    const int top = radius;
    const int bottom = 0;
    lcd.setClipRect(side_x, y, radius, radius);
    lcd.fillRoundRect(x, y, width, bubble.height, top, fill);
    lcd.clearClipRect();
    lcd.setClipRect(side_x, bottom_y, radius, radius);
    lcd.fillRoundRect(x, y, width, bubble.height, bottom, fill);
    lcd.clearClipRect();

    const int lip = tail;
    const int tail_x = outgoing ? x + width - lip : x - lip;
    lcd.fillRoundRect(tail_x, y + bubble.height - 11, lip * 2, 11, 3, fill);

    // Restrained specular and lower shade give the flat RGB565 bubble a soft
    // material depth without breaking MooncakeUI's silhouette.
    lcd.drawFastHLine(x + radius, y + 2, width - radius * 2, highlight);
    lcd.drawFastHLine(x + radius, y + bubble.height - 2,
                      width - radius * 2, shadow);

    lcd.setTextColor(ink, fill);
    lcd.setFont(&fonts::efontCN_16);
    lcd.setClipRect(x + 7, y + 4, width - 14, bubble.height - 8);
    const char *line = bubble.text;
    for (int i = 0; i < bubble.line_count; ++i) {
        char one_line[40]{};
        int length = 0;
        while (line[length] && line[length] != '\n' &&
               length + 1 < static_cast<int>(sizeof(one_line))) {
            one_line[length] = line[length];
            ++length;
        }
        one_line[length] = 0;
        lcd.drawString(one_line, x + 9, y + 7 + i * 15, &fonts::efontCN_16);
        line += length;
        if (*line == '\n') ++line;
    }
    lcd.clearClipRect();
    if (draw_portrait && !outgoing)
        draw_avatar(lcd, y + bubble.height - 29);
}

void draw_panel(Panel &panel, int64_t now) {
    if (!panel.initialized) return;
    const float t = std::clamp(static_cast<float>(now - panel.changed_us) /
                               static_cast<float>(kEntryUs), 0.0f, 1.0f);
    // Quintic smoothstep has zero velocity and acceleration at both ends,
    // preventing the old bubbles from appearing to shake when they settle.
    const float eased = t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
    auto &lcd = panel.sprite;
    lcd.fillScreen(kIceBg);
    for (int i = 0; i < panel.bubble_count; ++i) {
        const Bubble &bubble = panel.bubbles[i];
        const int y = static_cast<int>(std::lround(
            lerp(static_cast<float>(bubble.start_y), static_cast<float>(bubble.target_y), eased)));
        if (y + bubble.height < 0 || y >= kH) continue;
        draw_bubble(lcd, bubble, panel.outgoing, y,
                    !panel.outgoing && i == panel.bubble_count - 1);
    }
    lcd.pushSprite(0, 0);
    panel.dirty = false;
}

void initialize_panel(Panel &panel, bool outgoing) {
    panel.outgoing = outgoing;
    if (panel.initialized) return;
    panel.sprite.setPsram(true);
    panel.sprite.setSwapBytes(false);
    panel.initialized = panel.sprite.createSprite(kW, kH) != nullptr;
    panel.changed_us = esp_timer_get_time();
}

} // namespace

void init() {
    if (!KeyboardVoice::displaysReady) return;
    // KEY2 is the assistant panel; KEY4 is the user panel.
    initialize_panel(key2_ai_panel, false);
    initialize_panel(key4_user_panel, true);
    key2_ai_panel.bubble_count = 0;
    key4_user_panel.bubble_count = 0;
    key2_ai_panel.last_message[0] = 0;
    key4_user_panel.last_message[0] = 0;
    update();
}

void setKey2AiText(const char *text) { append_text(key2_ai_panel, text); }
void setKey4UserText(const char *text) { append_text(key4_user_panel, text); }

void update() {
    if (!KeyboardVoice::displaysReady) return;
    const int64_t now = esp_timer_get_time();
    if (key2_ai_panel.dirty || now - key2_ai_panel.changed_us < kEntryUs)
        draw_panel(key2_ai_panel, now);
    if (key4_user_panel.dirty || now - key4_user_panel.changed_us < kEntryUs)
        draw_panel(key4_user_panel, now);
}

} // namespace mooncake_panels

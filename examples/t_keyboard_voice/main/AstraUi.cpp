#include "AstraUi.hpp"
#include "VoiceDisplay.h"
#include "VoiceConfig.h"
#include "VoicePower.h"
#include "AstraPortIcons.hpp"
#include "esp_timer.h"
#include <LovyanGFX.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <ctime>
#include <vector>

namespace t_keyboard_astra {
namespace {
constexpr int kScreenW = 128;
constexpr int kScreenH = 128;
constexpr int kStatusH = 12;
constexpr int kContentTop = kStatusH;
constexpr int kContentH = kScreenH - kContentTop;
constexpr int kLauncherAppCount = 4;
constexpr float kListTop = 28.0f;
constexpr float kListLineHeight = 18.0f;
constexpr uint16_t kBlack = 0x0000;
constexpr uint16_t kWhite = 0xFFFF;
constexpr uint16_t kGray = 0x8410;
// Keep the page transition long enough for the coordinated Astra elements to
// be visible. The element response below is deliberately eased as well.
constexpr int64_t kTransitionUs = 160000;
// 140 is intentionally above the original Astra range. It is converted to a
// bounded response below, so it increases responsiveness without a snap.
constexpr float kTileSpeed = 140.0f;
constexpr float kListSpeed = 140.0f;
constexpr float kSelectorXSpeed = 140.0f;
constexpr float kSelectorYSpeed = 140.0f;
constexpr float kSelectorSizeSpeed = 140.0f;

lgfx::LGFX_Sprite canvas(&KeyboardVoice::display5);
bool canvas_ready = false;
float tile_x[5] = {};
float tile_target_x[5] = {};
float tile_selector_x = 46.0f;
float tile_selector_target_x = 46.0f;
float tile_bar_width = 25.6f;
float tile_bar_target_width = 25.6f;
float list_y[5] = {};
float list_target_y[5] = {};
float list_bar_height = 0.0f;
float list_bar_target_height = 0.0f;
float list_selector_y = 0.0f;
float list_selector_target_y = 0.0f;
float list_selector_width = 0.0f;
float list_selector_target_width = 0.0f;
float list_bar_x = 128.0f;
float list_bar_target_x = 123.0f;
float settings_camera_y = 0.0f;
float settings_camera_target_y = 0.0f;
float settings_item_y[10] = {};
float settings_item_target_y[10] = {};

// Astra foreground elements enter from outside the viewport. Keeping their
// coordinates animated independently is important when returning from an app.
float tile_bar_y = -2.0f;
float tile_bar_target_y = 0.0f;
float tile_dotted_y = static_cast<float>(kScreenH);
float tile_dotted_target_y = static_cast<float>(kScreenH - 18);
float tile_arrow_y = static_cast<float>(kScreenH);
float tile_arrow_target_y = static_cast<float>(kScreenH - 8);
int settings_index_value = 0;
int app_selection_value = 0;
int openai_status_code_value = -1;
bool astra_english = false;

void astra_move(float &position, float target, float speed) {
    const float distance = target - position;
    if (std::fabs(distance) <= 0.5f) {
        position = target;
        return;
    }

    // The original Astra implementation divides by (100 - speed). At 99
    // that becomes a one-frame jump, which is unsuitable for this faster
    // display loop. Keep the same speed control, but turn it into a bounded
    // easing factor so every coordinated element remains visibly animated.
    // Allow values above 100 while keeping a bounded, visible easing step.
    // 140 is the fastest requested profile, but the response remains bounded
    // so coordinated elements still render over multiple frames.
    const float normalized = std::max(0.0f, std::min(1.0f, (speed - 70.0f) / 70.0f));
    const float response = 0.12f + normalized * 0.18f;
    position += distance * response;
}

void set_tile_targets(uint8_t selected) {
    for (int i = 0; i < kLauncherAppCount; ++i)
        tile_target_x[i] = 49.0f + static_cast<float>(i - selected) * 38.0f;
    tile_selector_target_x = 46.0f;
    tile_bar_target_width = static_cast<float>(selected + 1) * kScreenW /
                            static_cast<float>(kLauncherAppCount);
}

void begin_tile_unfold() {
    tile_bar_y = -2.0f;
    tile_bar_target_y = 0.0f;
    tile_dotted_y = static_cast<float>(kScreenH);
    tile_dotted_target_y = static_cast<float>(kScreenH - 24);
    tile_arrow_y = static_cast<float>(kScreenH);
    tile_arrow_target_y = static_cast<float>(kScreenH - 8);
}

void begin_list_unfold() {
    for (int i = 0; i < 5; ++i) {
        list_target_y[i] = kListTop + i * kListLineHeight;
        list_y[i] = list_target_y[i] - kListLineHeight;
    }
    list_bar_height = 0.0f;
    list_bar_target_height = kListLineHeight;
    list_selector_y = list_target_y[0] - kListLineHeight;
    list_selector_target_y = list_target_y[0];
    list_selector_width = 0.0f;
    list_selector_target_width = 0.0f;
    list_bar_x = 128.0f;
    list_bar_target_x = 123.0f;
    settings_camera_y = 0.0f;
    settings_camera_target_y = 0.0f;
    for (int i = 0; i < 10; ++i) {
        settings_item_target_y[i] = kListTop + i * kListLineHeight;
        settings_item_y[i] = kListTop - kListLineHeight;
    }
}

void set_list_selector_row(int row) {
    row = std::max(0, std::min(4, row));
    list_selector_target_y = list_target_y[row];
}

const char *title(uint8_t page) {
    static const char *const english[] = {"VOICES", "NETWORK", "DEVICE", "SETTINGS"};
    static const char *const chinese[] = {"音色", "网络", "设备", "设置"};
    return (astra_english ? english : chinese)[page % kLauncherAppCount];
}

const char *label(bool english, const char *cn, const char *en) {
    return english ? en : cn;
}

void draw_status_bar(lgfx::LGFX_Sprite &lcd, bool wifi, bool charging, float battery) {
    // Glass AstraPort uses a compact 8 px status font; the 16 px content font
    // made the clock sit lower than the 10 px Wi-Fi/battery glyphs.
    lcd.setFont(&fonts::Font0);
    lcd.fillRect(0, 0, kScreenW, kStatusH, kBlack);
    static constexpr uint16_t kWifi[] = {
        0x000, 0x078, 0x1FE, 0x303, 0x078,
        0x0EC, 0x000, 0x030, 0x000, 0x000,
    };
    static constexpr uint16_t kNoWifi[] = {
        0x000, 0x0C0, 0x0FC, 0x3FF, 0x3FF,
        0x1FE, 0x078, 0x07C, 0x030, 0x000,
    };
    const uint16_t *mask = wifi ? kWifi : kNoWifi;
    for (int row = 0; row < 10; ++row)
        for (int col = 0; col < 10; ++col)
            if (mask[row] & (1U << col))
                lcd.drawPixel(8 + col, 1 + row, wifi ? kWhite : kGray);

    char clockText[6] = "--:--";
    const time_t now = time(nullptr);
    struct tm local{};
    if (now > 0 && localtime_r(&now, &local))
        std::snprintf(clockText, sizeof(clockText), "%02d:%02d",
                      local.tm_hour, local.tm_min);
    lcd.drawCenterString(clockText, kScreenW / 2, 0);

    constexpr int kBatteryX = 98;
    lcd.drawRect(kBatteryX, 2, 12, 7, kWhite);
    lcd.drawFastVLine(kBatteryX + 12, 4, 3, kWhite);
    const int fill = std::max(0, std::min(10,
        static_cast<int>(battery * 10.0f / 100.0f)));
    if (fill) lcd.fillRect(kBatteryX + 1, 3, fill, 5, kWhite);
    if (charging) {
        static constexpr uint16_t kCharging[] = {
            0x010, 0x030, 0x070, 0x078, 0x078,
            0x038, 0x030, 0x020, 0x000, 0x000,
        };
        for (int row = 0; row < 10; ++row)
            for (int col = 0; col < 10; ++col)
                if (kCharging[row] & (1U << col))
                    lcd.drawPixel(85 + col, 1 + row, kWhite);
    }
}

void draw_icon(lgfx::LGFX_Sprite &lcd, int x, int y, uint8_t page) {
    // Reuse the 30x30 XBM icons from the smooth Glass AstraPort instead of
    // drawing unrelated placeholder glyphs on the Keyboard launcher.
    const std::vector<unsigned char> *bitmap = nullptr;
    switch (page) {
        case 0: bitmap = &astra_port_icons::audio(); break;
        case 1: bitmap = &astra_port_icons::network(); break;
        case 2: bitmap = &astra_port_icons::device(); break;
        default: bitmap = &astra_port_icons::game(); break;
    }
    if (!bitmap || bitmap->size() < 30U * 4U)
        return;
    for (int row = 0; row < 30; ++row) {
        for (int col = 0; col < 30; ++col) {
            if ((*bitmap)[static_cast<std::size_t>(row) * 4U +
                          static_cast<std::size_t>(col) / 8U] &
                (1U << (col & 7)))
                lcd.drawPixel(x + col, y + row, kWhite);
        }
    }
}

void draw_corner_selector(lgfx::LGFX_Sprite &lcd, int x, int y, int w, int h) {
    constexpr int n = 5;
    lcd.drawFastHLine(x, y, n, kWhite);
    lcd.drawFastVLine(x, y, n, kWhite);
    lcd.drawFastHLine(x, y + h - 1, n, kWhite);
    lcd.drawFastVLine(x, y + h - n, n, kWhite);
    lcd.drawFastHLine(x + w - n, y, n, kWhite);
    lcd.drawFastVLine(x + w - 1, y, n, kWhite);
    lcd.drawFastHLine(x + w - n, y + h - 1, n, kWhite);
    lcd.drawFastVLine(x + w - 1, y + h - n, n, kWhite);
}

void draw_tile_page(lgfx::LGFX_Sprite &lcd, int offset, uint8_t page) {
    lcd.fillRect(offset, kContentTop, kScreenW, kContentH, kBlack);
    for (int i = 0; i < 5; ++i)
        astra_move(tile_x[i], tile_target_x[i], kTileSpeed);
    astra_move(tile_selector_x, tile_selector_target_x, kSelectorXSpeed);
    astra_move(tile_bar_width, tile_bar_target_width, kTileSpeed);
    astra_move(tile_bar_y, tile_bar_target_y, kTileSpeed);
    astra_move(tile_dotted_y, tile_dotted_target_y, kTileSpeed);
    astra_move(tile_arrow_y, tile_arrow_target_y, kTileSpeed);

    // Launcher tiles and their tracking frame move together. The launcher
    // artwork is intentionally 20 px lower than the status-bar baseline.
    const int tile_top = kContentTop + 28;
    lcd.fillRect(offset, static_cast<int>(std::lround(kContentTop + tile_bar_y)),
                 static_cast<int>(std::lround(tile_bar_width)), 2, kWhite);
    for (int i = 0; i < kLauncherAppCount; ++i) {
        const int x = offset + static_cast<int>(std::lround(tile_x[i]));
        if (x > offset - 35 && x < offset + kScreenW)
            draw_icon(lcd, x, tile_top, static_cast<uint8_t>(i));
    }
    draw_corner_selector(lcd, offset + static_cast<int>(std::lround(tile_selector_x)),
                         tile_top - 3, 36, 36);
    lcd.setFont(&fonts::efontCN_16);
    lcd.drawCenterString(title(page), offset + kScreenW / 2, kScreenH - 16);

    const int dotted_y = static_cast<int>(std::lround(tile_dotted_y));
    for (int x = 0; x < kScreenW; x += 4)
        lcd.drawFastHLine(offset + x, dotted_y, 2, kGray);
    const int arrow_y = static_cast<int>(std::lround(tile_arrow_y));
    lcd.drawFastHLine(offset + 4, arrow_y, 6, kWhite);
    lcd.drawPixel(offset + 6, arrow_y - 1, kWhite);
    lcd.drawPixel(offset + 7, arrow_y - 2, kWhite);
    lcd.drawFastHLine(offset + kScreenW - 10, arrow_y, 6, kWhite);
    lcd.drawPixel(offset + kScreenW - 7, arrow_y - 1, kWhite);
    lcd.drawPixel(offset + kScreenW - 8, arrow_y - 2, kWhite);
    lcd.drawFastHLine(offset + 16, arrow_y + 2, 9, kWhite);
    lcd.fillRect(offset + 18, arrow_y - 2, 5, 4, kWhite);
    lcd.drawFastHLine(offset + kScreenW - 25, arrow_y + 2, 9, kWhite);
    lcd.fillRect(offset + kScreenW - 23, arrow_y - 2, 5, 4, kWhite);
}

void draw_settings_page(lgfx::LGFX_Sprite &lcd, int offset,
                        const char *settingsLabel, const char *settingsValue,
                        const char *settingsHint) {
    static const char *const namesEn[] = {
        "LANGUAGE", "MIC GAIN", "SPEAKER VOLUME", "SCREEN BRIGHTNESS",
        "FACE SPEED", "IDLE TIMEOUT", "WIFI RECONNECT", "RESET DEFAULTS",
        "FIRMWARE INFO", "POWER OFF"
    };
    static const char *const namesCn[] = {
        "语言", "麦克风增益", "扬声器音量", "屏幕亮度", "表情速度",
        "空闲超时", "Wi-Fi 重连", "恢复默认", "固件信息", "关机"
    };

    lcd.fillRect(offset, kContentTop, kScreenW, kContentH, kBlack);
    lcd.setFont(&fonts::efontCN_16);

    const char *const *names = astra_english ? namesEn : namesCn;
    const int selected = std::max(0, std::min(9, settings_index_value));
    const int start = std::max(0, std::min(5, selected - 2));
    settings_camera_target_y = -start * kListLineHeight;

    for (int i = 0; i < 10; ++i)
        astra_move(settings_item_y[i], settings_item_target_y[i], kListSpeed);
    astra_move(settings_camera_y, settings_camera_target_y, kListSpeed);
    astra_move(list_bar_x, list_bar_target_x, kListSpeed);
    list_bar_target_height = (selected + 1) * (kContentH / 10.0f);
    astra_move(list_bar_height, list_bar_target_height, kListSpeed);

    char selectedText[64]{};
    std::snprintf(selectedText, sizeof(selectedText), "%s %s",
                  settingsLabel ? settingsLabel : "SETTINGS",
                  settingsValue ? settingsValue : "READY");
    const int selectedWidth = lcd.textWidth(selectedText);
    list_selector_target_y = kListTop + selected * kListLineHeight + settings_camera_target_y;
    list_selector_target_width = static_cast<float>(std::max(16, std::min(122, selectedWidth + 10)));
    astra_move(list_selector_y, list_selector_target_y, kSelectorYSpeed);
    astra_move(list_selector_width, list_selector_target_width, kSelectorSizeSpeed);

    for (int i = 0; i < 10; ++i) {
        const float y = settings_item_y[i] + settings_camera_y;
        if (y < kContentTop - kListLineHeight || y > kScreenH)
            continue;
        const char *text = i == selected ? selectedText : names[i];
        lcd.drawString(text, offset + 5, static_cast<int>(std::lround(y)));
    }

    const int selectorY = static_cast<int>(std::lround(list_selector_y));
    lcd.drawRoundRect(offset + 1, selectorY,
                      static_cast<int>(std::lround(list_selector_width)),
                      static_cast<int>(std::lround(kListLineHeight)) - 1, 2, kWhite);

    const int barX = offset + static_cast<int>(std::lround(list_bar_x));
    lcd.drawFastVLine(offset + 123, kContentTop, kContentH, kWhite);
    lcd.fillRect(barX, kContentTop, 5,
                 static_cast<int>(std::lround(list_bar_height)), kWhite);
    (void)settingsHint;
}

void draw_list_page(lgfx::LGFX_Sprite &lcd, int offset, uint8_t page, bool wifi,
                    bool active, bool busy, bool muted, const char *currentVoice,
                    const char *previewVoice, const char *settingsLabel,
                    const char *settingsValue, const char *settingsHint,
                    const char *ssid, const char *ip, int rssi) {
    if (page == 3) {
        draw_settings_page(lcd, offset, settingsLabel, settingsValue, settingsHint);
        return;
    }

    lcd.fillRect(offset, kContentTop, kScreenW, kContentH, kBlack);
    lcd.setFont(&fonts::efontCN_16);
    for (int i = 0; i < 5; ++i)
        astra_move(list_y[i], list_target_y[i], kListSpeed);
    astra_move(list_bar_height, list_bar_target_height, kListSpeed);
    astra_move(list_bar_x, list_bar_target_x, kListSpeed);
    astra_move(list_selector_y, list_selector_target_y, kSelectorYSpeed);
    astra_move(list_selector_width, list_selector_target_width, kSelectorSizeSpeed);

    const char *lines[5] = {};
    char rssiText[24]{};
    char openaiText[32]{};
    char selectedSettings[64]{};
    int selectedRow = 0;
    if (page == 0) {
        selectedRow = app_selection_value % 5;
        lines[0] = label(astra_english, "当前音色", "CURRENT VOICE");
        lines[1] = currentVoice;
        lines[2] = label(astra_english, "预览音色", "PREVIEW VOICE");
        lines[3] = previewVoice;
        lines[4] = label(astra_english, "长按 KEY5 保存", "HOLD KEY5 SAVE");
    } else if (page == 1) {
        selectedRow = app_selection_value % 5;
        lines[0] = wifi ? label(astra_english, "Wi-Fi 已连接", "WIFI CONNECTED") :
                         label(astra_english, "Wi-Fi 未连接", "WIFI OFFLINE");
        lines[1] = ssid;
        lines[2] = ip;
        std::snprintf(rssiText, sizeof(rssiText), "RSSI %d dBm", rssi);
        lines[3] = rssiText;
        if (openai_status_code_value > 0)
            std::snprintf(openaiText, sizeof(openaiText),
                          astra_english ? "OpenAI ping: HTTP %d" : "OpenAI Ping：HTTP %d",
                          openai_status_code_value);
        else if (openai_status_code_value == 0)
            std::snprintf(openaiText, sizeof(openaiText),
                          astra_english ? "OpenAI ping: ERROR" : "OpenAI Ping：错误");
        else
            std::snprintf(openaiText, sizeof(openaiText),
                          astra_english ? "OpenAI ping: PENDING" : "OpenAI Ping：等待");
        lines[4] = openaiText;
    } else if (page == 2) {
        selectedRow = app_selection_value % 5;
        lines[0] = label(astra_english, "电源管理", "AXP2101 POWER");
        lines[1] = label(astra_english, "麦克风", "ES7210 MICROPHONE");
        lines[2] = label(astra_english, "扬声器 / ES8389", "ES8389 SPEAKER");
        lines[3] = active ? label(astra_english, "会话活动", "LIVE ACTIVE") :
                            (busy ? "BUSY" : "READY");
        lines[4] = muted ? label(astra_english, "麦克风静音", "MIC MUTED") :
                           label(astra_english, "麦克风开启", "MIC OPEN");
    } else {
        static const char *const namesEn[] = {
            "LANGUAGE", "MIC GAIN", "SPEAKER VOLUME", "SCREEN BRIGHTNESS",
            "FACE SPEED", "IDLE TIMEOUT", "WIFI RECONNECT", "RESET DEFAULTS",
            "FIRMWARE INFO", "POWER OFF"
        };
        static const char *const namesCn[] = {
            "语言", "麦克风增益", "扬声器音量", "屏幕亮度", "表情速度",
            "空闲超时", "Wi-Fi 重连", "恢复默认", "固件信息", "关机"
        };
        const char *const *names = astra_english ? namesEn : namesCn;
        const int start = std::max(0, std::min(5, settings_index_value - 2));
        selectedRow = settings_index_value - start;
        for (int i = 0; i < 5; ++i) lines[i] = names[start + i];
        std::snprintf(selectedSettings, sizeof(selectedSettings), "%s %s",
                      settingsLabel, settingsValue);
        if (selectedRow >= 0 && selectedRow < 5) lines[selectedRow] = selectedSettings;
    }

    selectedRow = std::max(0, std::min(4, selectedRow));
    set_list_selector_row(selectedRow);
    // Match the frame to the actual row text. A fixed 112 px frame caused
    // the old selector and text to drift apart.
    const int textWidth = lines[selectedRow] ? lcd.textWidth(lines[selectedRow]) : 0;
    list_selector_target_width = static_cast<float>(std::max(16, std::min(122, textWidth + 10)));
    list_bar_target_height = (selectedRow + 1) * kListLineHeight;

    for (int i = 0; i < 5; ++i) {
        if (lines[i])
            lcd.drawString(lines[i], offset + 5,
                           static_cast<int>(std::lround(list_y[i])));
    }

    // list_y is the row origin; the 16 px Astra font fills the compact
    // reference row without clipping the last row at the bottom edge.
    const int selectorX = offset + 1;
    const int selectorY = static_cast<int>(std::lround(list_selector_y));
    lcd.drawRoundRect(selectorX, selectorY,
                      static_cast<int>(std::lround(list_selector_width)),
                      static_cast<int>(std::lround(kListLineHeight)) - 1, 2, kWhite);

    const int barX = offset + static_cast<int>(std::lround(list_bar_x));
    lcd.drawFastVLine(offset + 123, kContentTop, kContentH, kWhite);
    lcd.fillRect(barX, static_cast<int>(kListTop), 5,
                 static_cast<int>(std::lround(list_bar_height)), kWhite);
    (void)settingsHint;
}

void draw_detail_page(lgfx::LGFX_Sprite &lcd, int offset,
                      const char *detailTitle, const char *detailValue,
                      const char *detailHint,
                      const char *const *options, uint8_t optionCount,
                      uint8_t selectedOption) {
    lcd.fillRect(offset, kContentTop, kScreenW, kContentH, kBlack);
    lcd.setFont(&fonts::efontCN_16);

    // Detail pages are centered in the panel instead of starting at the top.
    lcd.drawCenterString(detailTitle ? detailTitle : "DETAIL",
                         offset + kScreenW / 2, 26);
    lcd.drawFastHLine(offset + 12, 48, kScreenW - 24, kGray);

    if (options && optionCount > 0) {
        // Reuse the same Astra List geometry as App pages: left-aligned rows,
        // animated-style selector frame and the right-side progress rail.
        const int count = std::min<int>(optionCount, 5);
        const int selected = std::min<int>(selectedOption, optionCount - 1);
        const int start = std::max(0, std::min(static_cast<int>(optionCount) - count,
                                               selected - count / 2));
        constexpr int rowY = 40;
        constexpr int rowH = 16;
        for (int i = 0; i < count; ++i) {
            const int optionIndex = start + i;
            const int y = rowY + i * rowH;
            lcd.drawString(options[optionIndex], offset + 5, y);
        }
        const int selectedRow = selected - start;
        const int selectedY = rowY + selectedRow * rowH;
        const int textWidth = lcd.textWidth(options[selected]);
        lcd.drawRoundRect(offset + 1, selectedY,
                          std::max(16, std::min(122, textWidth + 10)),
                          rowH - 1, 2, kWhite);
        lcd.drawFastVLine(offset + 123, kContentTop, kContentH, kWhite);
        lcd.fillRect(offset + 123, rowY, 5,
                     std::min(kContentH, (selected + 1) * rowH), kWhite);
        lcd.drawCenterString(detailHint ? detailHint : "KEY5 CHANGE   HOLD SELECT",
                             offset + kScreenW / 2, 112);
    } else {
        constexpr int boxX = 13;
        constexpr int boxY = 54;
        constexpr int boxW = 102;
        constexpr int boxH = 32;
        draw_corner_selector(lcd, offset + boxX, boxY, boxW, boxH);
        lcd.drawCenterString(detailValue ? detailValue : "READY",
                             offset + kScreenW / 2, 63);
        lcd.drawCenterString(detailHint ? detailHint : "KEY5 CHANGE   HOLD SELECT",
                             offset + kScreenW / 2, 98);
    }

    lcd.drawFastHLine(offset + 8, 122, 10, kWhite);
    lcd.drawPixel(offset + 10, 121, kWhite);
    lcd.drawPixel(offset + 11, 120, kWhite);
    lcd.drawFastHLine(offset + kScreenW - 18, 122, 10, kWhite);
    lcd.drawPixel(offset + kScreenW - 11, 121, kWhite);
    lcd.drawPixel(offset + kScreenW - 12, 120, kWhite);
}
}

void Ui::init() {
    english_ = false;
    astra_english = false;
    canvas.setColorDepth(16);
    // Keep the 32 KiB UI sprite in PSRAM. Internal SRAM must remain available
    // for TLS/AES allocations used by the Live voice connection.
    canvas.setPsram(true);
    canvas_ready = canvas.createSprite(kScreenW, kScreenH) != nullptr;
    for (int i = 0; i < 5; ++i)
        tile_x[i] = tile_target_x[i] = 49.0f + i * 38.0f;
    tile_selector_x = tile_selector_target_x = 46.0f;
    tile_bar_width = tile_bar_target_width = kScreenW /
                                         static_cast<float>(kLauncherAppCount);
    begin_tile_unfold();
    begin_list_unfold();
    previous_page_ = 0;
    in_app_ = false;
    in_detail_ = false;
    home_from_detail_ = false;
    transition_ = Transition::None;
    transition_start_us_ = 0;
    last_page_ = 0xff;
    last_flags_ = 0xff;
    current_voice_ = "marin";
    preview_voice_ = "marin";
    settings_label_ = "SETTINGS";
    settings_value_ = "SYSTEM UI READY";
    settings_hint_ = "K5 SELECT";
    detail_title_ = "DETAIL";
    detail_value_ = "READY";
    detail_hint_ = "KEY5 CHANGE  HOLD SELECT";
    detail_options_ = nullptr;
    detail_option_count_ = 0;
    detail_option_selected_ = 0;
    detail_selection_ = 0;
    network_ssid_ = "NOT CONNECTED";
    network_ip_ = "0.0.0.0";
    network_rssi_ = 0;
    openai_status_code_value = -1;
}

void Ui::beginTransition(Transition transition) {
    transition_ = transition;
    transition_start_us_ = esp_timer_get_time();
    last_page_ = 0xff;
}

void Ui::setVoicePreview(const char *voice) {
    if (voice && *voice) {
        preview_voice_ = voice;
        last_page_ = 0xff;
    }
}

void Ui::setSettingsInfo(const char *label, const char *value, const char *hint) {
    settings_label_ = label ? label : "SETTINGS";
    settings_value_ = value ? value : "READY";
    settings_hint_ = hint ? hint : "K5 SELECT";
    last_page_ = 0xff;
}

void Ui::setDetailInfo(const char *title, const char *value, const char *hint) {
    detail_title_ = title ? title : "DETAIL";
    detail_value_ = value ? value : "READY";
    detail_hint_ = hint ? hint : "KEY5 CHANGE  HOLD SELECT";
    detail_options_ = nullptr;
    detail_option_count_ = 0;
    detail_option_selected_ = 0;
    last_page_ = 0xff;
}

void Ui::setDetailOptions(const char *title, const char *const *options,
                          uint8_t count, uint8_t selected, const char *hint) {
    detail_title_ = title ? title : "DETAIL";
    detail_value_ = (options && count) ? options[selected < count ? selected : 0] : "READY";
    detail_hint_ = hint ? hint : "KEY5 CHANGE  HOLD SELECT";
    detail_options_ = options;
    detail_option_count_ = count;
    detail_option_selected_ = count ? std::min<uint8_t>(selected, count - 1) : 0;
    last_page_ = 0xff;
}

void Ui::setDetailSelection(uint8_t index) {
    detail_selection_ = index;
    last_page_ = 0xff;
}

void Ui::setSettingsSelection(uint8_t index) {
    settings_index_ = index < 10 ? index : 9;
    settings_index_value = settings_index_;
    if (in_app_ && page_ == 4) {
        const int start = std::max(0, std::min(5, settings_index_value - 2));
        set_list_selector_row(settings_index_value - start);
    }
    last_page_ = 0xff;
}

void Ui::setNetworkInfo(const char *ssid, const char *ip, int rssi) {
    network_ssid_ = ssid ? ssid : "NOT CONNECTED";
    network_ip_ = ip ? ip : "0.0.0.0";
    network_rssi_ = rssi;
    last_page_ = 0xff;
}

void Ui::setOpenAiStatus(int status_code) {
    openai_status_code_value = status_code;
    last_page_ = 0xff;
}

void Ui::invalidate() { last_page_ = 0xff; }

void Ui::setLanguage(bool english) {
    english_ = english;
    astra_english = english;
    last_page_ = 0xff;
}

void Ui::nextItem() {
    if (in_app_ || transition_ != Transition::None) return;
    previous_page_ = page_;
    page_ = static_cast<uint8_t>((page_ + 1) % kLauncherAppCount);
    // Astra moves the camera target behind a fixed selector.
    set_tile_targets(page_);
    last_page_ = 0xff;
}

void Ui::nextAppItem() {
    if (!in_app_ || page_ == 3 || transition_ != Transition::None) return;
    app_selection_ = static_cast<uint8_t>((app_selection_ + 1) % 5);
    app_selection_value = app_selection_;
    set_list_selector_row(app_selection_);
    last_page_ = 0xff;
}

void Ui::setAppSelection(uint8_t index) {
    app_selection_ = index % 5;
    app_selection_value = app_selection_;
    set_list_selector_row(app_selection_);
    last_page_ = 0xff;
}

void Ui::enter() {
    if (in_app_ || transition_ != Transition::None) return;
    previous_page_ = page_;
    in_app_ = true;
    begin_list_unfold();
    beginTransition(Transition::Enter);
}

void Ui::enterDetail() {
    if (!in_app_ || in_detail_ || transition_ != Transition::None) return;
    in_detail_ = true;
    beginTransition(Transition::DetailEnter);
}

void Ui::back() {
    if (transition_ != Transition::None) return;
    if (in_detail_) {
        beginTransition(Transition::DetailBack);
        in_detail_ = false;
        return;
    }
    if (!in_app_) return;
    previous_page_ = page_;
    begin_tile_unfold();
    beginTransition(Transition::Back);
    in_app_ = false;
}

void Ui::home() {
    if (transition_ != Transition::None) return;
    if (!in_app_ && page_ == 0) return;
    previous_page_ = page_;
    page_ = 0;
    set_tile_targets(0);
    if (in_app_) {
        home_from_detail_ = in_detail_;
        begin_tile_unfold();
        beginTransition(Transition::Home);
        in_app_ = false;
        in_detail_ = false;
    } else {
        last_page_ = 0xff;
    }
}

void Ui::update(bool wifi_ready, bool active, bool busy, bool muted,
                const char *current_voice, const char *preview_voice) {
    if (!KeyboardVoice::displaysReady || !KeyboardVoice::display5.isInitialized() || !canvas_ready)
        return;
    current_voice_ = current_voice && *current_voice ? current_voice : "marin";
    preview_voice_ = preview_voice && *preview_voice ? preview_voice : current_voice_;
    const uint8_t flags = static_cast<uint8_t>((wifi_ready ? 1 : 0) | (active ? 2 : 0) |
                                               (busy ? 4 : 0) | (muted ? 8 : 0));
    const int64_t now = esp_timer_get_time();
    if (transition_ != Transition::None && now - transition_start_us_ >= kTransitionUs)
        transition_ = Transition::None;
    render(wifi_ready, active, busy, muted, current_voice_, preview_voice_);
    last_page_ = page_;
    last_flags_ = flags;
}

void Ui::renderMenuAt(int offset, uint8_t page, bool, bool, bool, bool) {
    draw_tile_page(canvas, offset, page);
}

void Ui::renderAppAt(int offset, uint8_t page, bool wifi_ready, bool active, bool busy,
                     bool muted, const char *current_voice, const char *preview_voice) {
    draw_list_page(canvas, offset, page, wifi_ready, active, busy, muted,
                   current_voice, preview_voice, settings_label_, settings_value_,
                   settings_hint_, network_ssid_, network_ip_, network_rssi_);
}

void Ui::renderDetailAt(int offset, bool, bool, bool, bool) {
    draw_detail_page(canvas, offset, detail_title_, detail_value_, detail_hint_,
                     detail_options_, detail_option_count_, detail_option_selected_);
}

void Ui::render(bool wifi_ready, bool active, bool busy, bool muted,
                const char *current_voice, const char *preview_voice) {
    canvas.fillScreen(kBlack);
    const float raw = transition_ == Transition::None ? 1.0f :
        std::max(0.0f, std::min(1.0f,
          static_cast<float>(esp_timer_get_time() - transition_start_us_) /
          static_cast<float>(kTransitionUs)));
    // Astra's camera has a soft start and soft landing instead of a robotic
    // constant-speed page jump.
    const float p = raw * raw * (3.0f - 2.0f * raw);
    const int slide = static_cast<int>(p * kScreenW);
    const float battery = KeyboardVoice::batteryTelemetry.capacityValid
                              ? KeyboardVoice::batteryTelemetry.capacityPercent : 0.0f;
    draw_status_bar(canvas, wifi_ready, KeyboardVoice::batteryTelemetry.charging, battery);

    switch (transition_) {
        case Transition::Enter:
            renderMenuAt(-slide, previous_page_, wifi_ready, active, busy, muted);
            renderAppAt(kScreenW - slide, page_, wifi_ready, active, busy, muted,
                        current_voice, preview_voice);
            break;
        case Transition::Back:
            renderAppAt(-slide, page_, wifi_ready, active, busy, muted,
                        current_voice, preview_voice);
            renderMenuAt(kScreenW - slide, page_, wifi_ready, active, busy, muted);
            break;
        case Transition::Home:
            if (home_from_detail_)
                renderDetailAt(-slide, wifi_ready, active, busy, muted);
            else
                renderAppAt(-slide, previous_page_, wifi_ready, active, busy, muted,
                            current_voice, preview_voice);
            renderMenuAt(kScreenW - slide, 0, wifi_ready, active, busy, muted);
            break;
        case Transition::DetailEnter:
            renderAppAt(-slide, page_, wifi_ready, active, busy, muted,
                        current_voice, preview_voice);
            renderDetailAt(kScreenW - slide, wifi_ready, active, busy, muted);
            break;
        case Transition::DetailBack:
            renderDetailAt(slide, wifi_ready, active, busy, muted);
            renderAppAt(-kScreenW + slide, page_, wifi_ready, active, busy, muted,
                        current_voice, preview_voice);
            break;
        case Transition::Next:
            renderMenuAt(0, page_, wifi_ready, active, busy, muted);
            break;
        case Transition::None:
        default:
            if (in_detail_)
                renderDetailAt(0, wifi_ready, active, busy, muted);
            else if (in_app_)
                renderAppAt(0, page_, wifi_ready, active, busy, muted,
                            current_voice, preview_voice);
            else
                renderMenuAt(0, page_, wifi_ready, active, busy, muted);
            break;
    }
    canvas.pushSprite(&KeyboardVoice::display5, 0, 0);
}
} // namespace t_keyboard_astra

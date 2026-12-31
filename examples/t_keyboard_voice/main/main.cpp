#include "Arduino.h"
#include "AstraUi.hpp"
#include "FaceAnimation.hpp"
#include "MooncakePanels.hpp"
#include "LiveAudio.hpp"
#include "VoiceDisplay.h"
#include "VoiceInput.h"
#include "VoicePower.h"
#include "live_esp32.h"
#include "live_voice_secrets.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <atomic>
#include <algorithm>
#include <ctime>
#include <cstring>
#include <string>
#include <sys/time.h>

using namespace KeyboardVoice;

namespace {
constexpr const char *TAG = "TKeyboardLive";
char live_voice[16] = "marin";
char preview_voice[16] = "marin";
constexpr const char *VOICE_CHOICES[] = {
    "marin", "cedar", "alloy", "ash", "ballad",
    "coral", "echo", "sage", "shimmer", "verse"
};
std::size_t preview_voice_index = 0;
enum class SettingItem : uint8_t {
    Language, MicGain, SpeakerVolume, Brightness, FaceSpeed,
    IdleTimeout, WifiReconnect, ResetDefaults, FirmwareInfo, PowerOff, Count
};
SettingItem setting_item = SettingItem::Language;
bool ui_english = false;
uint8_t mic_gain_setting = 100;
uint8_t speaker_volume_setting = 100;
uint8_t brightness_setting = 255;
uint8_t face_speed_setting = 3;
uint32_t idle_timeout_setting = 0;
char settings_label[32] = "LANGUAGE";
char settings_value[48] = "Chinese";
char settings_hint[48] = "K2 -  K3 +  HOLD OK";
char network_ssid[33] = "NOT CONNECTED";
char network_ip[20] = "0.0.0.0";
int network_rssi = 0;
volatile bool wifi_ready = false;
std::atomic<bool> network_event_pending{false};
std::atomic<bool> network_available{false};
std::atomic<bool> openai_ping_running{false};
std::atomic<int> openai_ping_result{-1};
static live_esp32_config_t config{};
t_keyboard_astra::Ui astra_ui;
uint32_t last_transcript_revision = 0;
bool last_busy = false;
bool last_active = false;
bool last_muted = false;
std::string last_status_text;
int64_t next_battery_sample_us = 0;
int64_t next_network_refresh_us = 0;

void show_status(const char *text);

bool valid_voice(const char *voice) {
    if (!voice) return false;
    for (const char *candidate : VOICE_CHOICES)
        if (!strcmp(candidate, voice)) return true;
    return false;
}

void load_voice() {
    nvs_handle_t handle{};
    if (nvs_open("tkeyboard", NVS_READONLY, &handle) == ESP_OK) {
        char stored[sizeof(live_voice)]{};
        size_t length = sizeof(stored);
        if (nvs_get_str(handle, "live_voice", stored, &length) == ESP_OK &&
            valid_voice(stored)) {
            strlcpy(live_voice, stored, sizeof(live_voice));
        }
        nvs_close(handle);
    }
    strlcpy(preview_voice, live_voice, sizeof(preview_voice));
    for (std::size_t i = 0; i < sizeof(VOICE_CHOICES) / sizeof(VOICE_CHOICES[0]); ++i) {
        if (!strcmp(VOICE_CHOICES[i], live_voice)) {
            preview_voice_index = i;
            break;
        }
    }
}

void save_voice() {
    nvs_handle_t handle{};
    if (nvs_open("tkeyboard", NVS_READWRITE, &handle) != ESP_OK) return;
    nvs_set_str(handle, "live_voice", live_voice);
    nvs_commit(handle);
    nvs_close(handle);
}

void load_settings() {
    nvs_handle_t handle{};
    if (nvs_open("tkeyboard", NVS_READONLY, &handle) != ESP_OK) return;
    uint8_t value8 = 0;
    uint32_t value32 = 0;
    if (nvs_get_u8(handle, "english", &value8) == ESP_OK) ui_english = value8 != 0;
    if (nvs_get_u8(handle, "mic_gain", &value8) == ESP_OK) mic_gain_setting = value8;
    if (nvs_get_u8(handle, "spk_volume", &value8) == ESP_OK) speaker_volume_setting = value8;
    if (nvs_get_u8(handle, "brightness", &value8) == ESP_OK) brightness_setting = value8;
    if (nvs_get_u8(handle, "face_speed", &value8) == ESP_OK) face_speed_setting = value8;
    if (nvs_get_u32(handle, "idle_timeout", &value32) == ESP_OK) idle_timeout_setting = value32;
    nvs_close(handle);
}

void save_settings() {
    nvs_handle_t handle{};
    if (nvs_open("tkeyboard", NVS_READWRITE, &handle) != ESP_OK) return;
    nvs_set_u8(handle, "english", ui_english ? 1 : 0);
    nvs_set_u8(handle, "mic_gain", mic_gain_setting);
    nvs_set_u8(handle, "spk_volume", speaker_volume_setting);
    nvs_set_u8(handle, "brightness", brightness_setting);
    nvs_set_u8(handle, "face_speed", face_speed_setting);
    nvs_set_u32(handle, "idle_timeout", idle_timeout_setting);
    nvs_commit(handle);
    nvs_close(handle);
}

void apply_loaded_settings() {
    t_keyboard_live::set_microphone_gain(mic_gain_setting);
    t_keyboard_live::set_speaker_volume(speaker_volume_setting);
    t_keyboard_face::set_cycle_speed(face_speed_setting);
}

const char *language_text(const char *cn, const char *en) {
    return ui_english ? en : cn;
}

const char *assistant_instructions() {
    return ui_english
        ? "You are a concise English voice assistant on a T-Keyboard device. "
          "Reply only in English unless the user explicitly asks for another language. "
          "Keep spoken answers brief, natural, and useful."
        : "You are a concise Chinese voice assistant on a T-Keyboard device. "
          "Reply in Chinese unless the user explicitly asks for another language. "
          "Keep spoken answers brief and useful.";
}

const char *setting_name(SettingItem item) {
    switch (item) {
        case SettingItem::Language: return ui_english ? "LANGUAGE" : "语言";
        case SettingItem::MicGain: return ui_english ? "MIC GAIN" : "麦克风增益";
        case SettingItem::SpeakerVolume: return ui_english ? "SPEAKER VOLUME" : "扬声器音量";
        case SettingItem::Brightness: return ui_english ? "SCREEN BRIGHTNESS" : "屏幕亮度";
        case SettingItem::FaceSpeed: return ui_english ? "FACE SPEED" : "表情速度";
        case SettingItem::IdleTimeout: return ui_english ? "IDLE TIMEOUT" : "空闲超时";
        case SettingItem::WifiReconnect: return ui_english ? "WIFI RECONNECT" : "Wi-Fi 重连";
        case SettingItem::ResetDefaults: return ui_english ? "RESET DEFAULTS" : "恢复默认";
        case SettingItem::FirmwareInfo: return ui_english ? "FIRMWARE INFO" : "固件信息";
        case SettingItem::PowerOff: return ui_english ? "POWER OFF" : "关机";
        case SettingItem::Count: break;
    }
    return ui_english ? "SETTINGS" : "设置";
}

void refresh_settings_ui() {
    strlcpy(settings_label, setting_name(setting_item), sizeof(settings_label));
    switch (setting_item) {
        case SettingItem::Language:
            snprintf(settings_value, sizeof(settings_value), "%s",
                     ui_english ? "English" : "中文");
            strlcpy(settings_hint, language_text("KEY3 切换  长按保存", "K3 TOGGLE  HOLD SAVE"), sizeof(settings_hint));
            break;
        case SettingItem::MicGain:
            snprintf(settings_value, sizeof(settings_value), "%u%%", mic_gain_setting);
            strlcpy(settings_hint, language_text("软件麦克风增益", "SOFTWARE MIC SCALE"), sizeof(settings_hint));
            break;
        case SettingItem::SpeakerVolume:
            snprintf(settings_value, sizeof(settings_value), "%u%%", speaker_volume_setting);
            strlcpy(settings_hint, language_text("软件扬声器音量", "SOFTWARE SPEAKER SCALE"), sizeof(settings_hint));
            break;
        case SettingItem::Brightness:
            snprintf(settings_value, sizeof(settings_value), "%u%%",
                     static_cast<unsigned>(brightness_setting * 100 / 255));
            strlcpy(settings_hint, language_text("背光亮度", "BACKLIGHT LEVEL"), sizeof(settings_hint));
            break;
        case SettingItem::FaceSpeed:
            snprintf(settings_value, sizeof(settings_value), "%u / 5", face_speed_setting);
            strlcpy(settings_hint, language_text("Orb 自动切换速度", "ORB AUTO-CYCLE SPEED"), sizeof(settings_hint));
            break;
        case SettingItem::IdleTimeout:
            snprintf(settings_value, sizeof(settings_value), "%us",
                     static_cast<unsigned>(idle_timeout_setting));
            strlcpy(settings_hint, language_text("0 = 关闭", "0 = DISABLED"), sizeof(settings_hint));
            break;
        case SettingItem::WifiReconnect:
            strlcpy(settings_value, language_text("执行操作", "RUN ACTION"), sizeof(settings_value));
            strlcpy(settings_hint, language_text("长按确认重连", "HOLD OK TO RECONNECT"), sizeof(settings_hint));
            break;
        case SettingItem::ResetDefaults:
            strlcpy(settings_value, language_text("执行操作", "RUN ACTION"), sizeof(settings_value));
            strlcpy(settings_hint, language_text("长按确认恢复", "HOLD OK TO RESTORE"), sizeof(settings_hint));
            break;
        case SettingItem::FirmwareInfo: {
            const esp_app_desc_t *desc = esp_app_get_description();
            snprintf(settings_value, sizeof(settings_value), "%.18s",
                     desc ? desc->version : "unknown");
            strlcpy(settings_hint, language_text("构建信息", "BUILD INFORMATION"), sizeof(settings_hint));
            break;
        }
        case SettingItem::PowerOff:
            strlcpy(settings_value, language_text("执行操作", "RUN ACTION"), sizeof(settings_value));
            strlcpy(settings_hint, language_text("长按确认关机", "HOLD OK TO SHUT DOWN"), sizeof(settings_hint));
            break;
        case SettingItem::Count: break;
    }
    astra_ui.setSettingsInfo(settings_label, settings_value, settings_hint);
    astra_ui.setSettingsSelection(static_cast<uint8_t>(setting_item));
}

void next_voice_preview() {
    preview_voice_index = (preview_voice_index + 1) %
        (sizeof(VOICE_CHOICES) / sizeof(VOICE_CHOICES[0]));
    strlcpy(preview_voice, VOICE_CHOICES[preview_voice_index], sizeof(preview_voice));
    astra_ui.setVoicePreview(preview_voice);
}

void apply_voice_preview() {
    live_esp32_status_t state{};
    live_esp32_status(&state);
    if (state.active || state.busy) {
        show_status("请先结束会话\nStop session first");
        strlcpy(preview_voice, live_voice, sizeof(preview_voice));
        astra_ui.setVoicePreview(preview_voice);
        return;
    }
    strlcpy(live_voice, preview_voice, sizeof(live_voice));
    save_voice();
    config.voice = live_voice;
    astra_ui.setVoicePreview(live_voice);
    char message[64];
    snprintf(message, sizeof(message), "音色已切换: %s\nVoice: %s", live_voice, live_voice);
    show_status(message);
}

void adjust_setting(int direction) {
    switch (setting_item) {
        case SettingItem::Language:
            ui_english = !ui_english;
            config.instructions = assistant_instructions();
            astra_ui.setLanguage(ui_english);
            break;
        case SettingItem::MicGain:
            mic_gain_setting = static_cast<uint8_t>(std::max(20, std::min(200,
                static_cast<int>(mic_gain_setting) + direction * 10)));
            t_keyboard_live::set_microphone_gain(mic_gain_setting);
            break;
        case SettingItem::SpeakerVolume:
            speaker_volume_setting = static_cast<uint8_t>(std::max(0, std::min(100,
                static_cast<int>(speaker_volume_setting) + direction * 10)));
            t_keyboard_live::set_speaker_volume(speaker_volume_setting);
            break;
        case SettingItem::Brightness:
            brightness_setting = static_cast<uint8_t>(std::max(25, std::min(255,
                static_cast<int>(brightness_setting) + direction * 25)));
            KeyboardVoice::setBacklightBrightness(brightness_setting);
            break;
        case SettingItem::FaceSpeed:
            face_speed_setting = static_cast<uint8_t>(std::max(1, std::min(5,
                static_cast<int>(face_speed_setting) + direction)));
            t_keyboard_face::set_cycle_speed(face_speed_setting);
            break;
        case SettingItem::IdleTimeout: {
            static constexpr uint32_t values[] = {0, 15, 30, 60, 120};
            int index = 0;
            while (index < 4 && values[index] != idle_timeout_setting) ++index;
            index = std::max(0, std::min(4, index + direction));
            idle_timeout_setting = values[index];
            config.idle_timeout_s = idle_timeout_setting;
            break;
        }
        case SettingItem::WifiReconnect:
        case SettingItem::ResetDefaults:
        case SettingItem::FirmwareInfo:
        case SettingItem::PowerOff:
        case SettingItem::Count:
            break;
    }
    save_settings();
    refresh_settings_ui();
}

void next_setting() {
    const auto next = (static_cast<unsigned>(setting_item) + 1) %
                      static_cast<unsigned>(SettingItem::Count);
    setting_item = static_cast<SettingItem>(next);
    refresh_settings_ui();
}

void execute_setting_action() {
    switch (setting_item) {
        case SettingItem::WifiReconnect:
            esp_wifi_disconnect();
            esp_wifi_connect();
            show_status("正在重连Wi-Fi\nReconnecting Wi-Fi");
            break;
        case SettingItem::ResetDefaults:
            ui_english = false;
            config.instructions = assistant_instructions();
            astra_ui.setLanguage(false);
            mic_gain_setting = 100;
            speaker_volume_setting = 100;
            brightness_setting = 255;
            face_speed_setting = 3;
            idle_timeout_setting = 0;
            config.idle_timeout_s = 0;
            strlcpy(live_voice, "marin", sizeof(live_voice));
            strlcpy(preview_voice, live_voice, sizeof(preview_voice));
            preview_voice_index = 0;
            t_keyboard_live::set_microphone_gain(mic_gain_setting);
            t_keyboard_live::set_speaker_volume(speaker_volume_setting);
            t_keyboard_face::set_cycle_speed(face_speed_setting);
            KeyboardVoice::setBacklightBrightness(brightness_setting);
            save_voice();
            save_settings();
            astra_ui.setVoicePreview(live_voice);
            show_status("已恢复默认设置\nDefaults restored");
            break;
        case SettingItem::PowerOff:
            live_esp32_stop();
            show_status("正在关机\nPowering off");
            delay(250);
            KeyboardVoice::enterPowerKeyDeepSleep();
            break;
        case SettingItem::Language:
        case SettingItem::MicGain:
        case SettingItem::SpeakerVolume:
        case SettingItem::Brightness:
        case SettingItem::FaceSpeed:
        case SettingItem::IdleTimeout:
            save_settings();
            show_status("设置已保存\nSettings saved");
            break;
        case SettingItem::FirmwareInfo:
            show_status(settings_value);
            break;
        case SettingItem::Count:
            break;
    }
    refresh_settings_ui();
}

void wrap_display_text(const char *input, char *output, size_t capacity,
                       size_t max_units = 14) {
    if (!input || !output || capacity == 0)
        return;

    size_t out = 0;
    size_t line_units = 0;
    while (*input && out + 1 < capacity) {
        const unsigned char first = static_cast<unsigned char>(*input);
        size_t bytes = 1;
        if ((first & 0x80) == 0)
            bytes = 1;
        else if ((first & 0xE0) == 0xC0)
            bytes = 2;
        else if ((first & 0xF0) == 0xE0)
            bytes = 3;
        else if ((first & 0xF8) == 0xF0)
            bytes = 4;
        if (first == '\n') {
            output[out++] = *input++;
            line_units = 0;
            continue;
        }
        const size_t units = bytes >= 2 ? 2 : 1;
        if (line_units + units > max_units && out + 1 < capacity) {
            output[out++] = '\n';
            line_units = 0;
        }
        for (size_t i = 0; i < bytes && input[i] && out + 1 < capacity; ++i)
            output[out++] = input[i];
        input += bytes;
        line_units += units;
    }
    output[out] = 0;
}

void draw_frame(VoiceDisplay &display, const char *title, const char *tag,
                uint16_t accent) {
    // Keep all three auxiliary panels visually consistent: a quiet header,
    // one content card, and a compact footer. The old full-width header and
    // oversized border made KEY1/2/4 look like unrelated debug screens.
    display.fillScreen(0x0000);
    display.fillRect(0, 0, Pins::LCD_WIDTH, 22, 0x0841);
    display.fillRect(8, 7, 4, 9, accent);
    display.setTextColor(0xFFFF, 0x0841);
    display.drawString(title, 18, 3, &fonts::efontCN_16);
    display.setTextColor(accent, 0x0841);
    display.drawRightString(tag, 120, 4);
    display.drawFastHLine(8, 22, 112, accent);

    display.fillRoundRect(6, 28, 116, 72, 8, 0x1082);
    display.drawRoundRect(6, 28, 116, 72, 8, 0x39C7);
    display.drawFastHLine(16, 34, 28, accent);
}

void draw_lines(VoiceDisplay &display, const char *text, int y,
                uint16_t color, size_t max_lines = 4) {
    char wrapped[LIVE_TRANSCRIPT_BYTES + 80];
    wrap_display_text(text ? text : "", wrapped, sizeof(wrapped));
    char *cursor = wrapped;
    for (size_t line = 0; line < max_lines && cursor && *cursor; ++line) {
        char *end = strchr(cursor, '\n');
        if (end)
            *end = 0;
        display.setTextColor(color, 0x1082);
        display.drawString(cursor, 12, y + static_cast<int>(line) * 15,
                           &fonts::efontCN_16);
        if (!end)
            break;
        cursor = end + 1;
    }
}

void draw_panel_footer(VoiceDisplay &display, const char *text, uint16_t accent) {
    display.setTextColor(accent, 0x0000);
    display.drawString(text, 10, 108, &fonts::efontCN_16);
    display.drawFastHLine(10, 124, 108, 0x39C7);
}

void show_status_panel(const char *text) {
    if (!displaysReady || !text || !display1.isInitialized())
        return;
    draw_frame(display1, ui_english ? "SESSION STATUS" : "会话状态", "KEY1", 0x07FF);
    draw_lines(display1, text, 40, 0xFFFF, 3);
    draw_panel_footer(display1,
                      ui_english ? "CLICK START / STOP" : "单击开始 / 停止",
                      0x07FF);
}

void show_transcript_panel(size_t index, const char *title, const char *tag,
                          const char *text, uint16_t accent, const char *empty) {
    if (index == 1) {
        mooncake_panels::setKey4UserText((text && text[0]) ? text : empty);
        return;
    }
    if (index == 3) {
        mooncake_panels::setKey2AiText((text && text[0]) ? text : empty);
        return;
    }
    if (!displaysReady || index >= Pins::LCD_COUNT || !displays[index].isInitialized())
        return;
    auto &display = displays[index];
    draw_frame(display, title, tag, accent);
    const char *body = (text && text[0]) ? text : empty;
    draw_lines(display, body, 40, 0xFFFF, 4);
    draw_panel_footer(display,
                      index == 1
                          ? (ui_english ? "VOICE INPUT" : "语音输入")
                          : (ui_english ? "LIVE RESPONSE" : "AI 回复"),
                      accent);
}

void show_status(const char *text) {
    ESP_LOGI(TAG, "%s", text ? text : "");
    show_status_panel(text ? text : "");
    last_status_text = text ? text : "";
    if (!text)
        return;
    if (strstr(text, "失败") || strstr(text, "error") || strstr(text, "Error"))
        t_keyboard_face::set(t_keyboard_face::State::Blocked);
    else if (strstr(text, "连接") || strstr(text, "Starting") ||
             strstr(text, "Preparing"))
        t_keyboard_face::set(t_keyboard_face::State::Working);
    else if (strstr(text, "结束") || strstr(text, "Ready"))
        t_keyboard_face::set(t_keyboard_face::State::Idle);
}

void show_transcript(const live_transcript_block_t &block) {
    char text[LIVE_TRANSCRIPT_BYTES + 1];
    strlcpy(text, block.text, sizeof(text));
    ESP_LOGI(TAG, "%s: %s",
             block.speaker == LIVE_SPEAKER_USER ? "USER" : "ASSISTANT", text);
    if (block.speaker == LIVE_SPEAKER_USER) {
        show_transcript_panel(1, ui_english ? "USER INPUT" : "用户输入", "KEY2", text,
                              0x07FF, ui_english ? "Waiting for voice..." : "等待语音输入...");
        t_keyboard_face::set(t_keyboard_face::State::Waiting);
    } else {
        show_transcript_panel(3, ui_english ? "AI REPLY" : "AI 回复", "KEY4", text,
                              0xFFE0, ui_english ? "Waiting for reply..." : "等待 AI 回复...");
        t_keyboard_face::set(t_keyboard_face::State::Happy);
    }
}

void seed_clock_from_build() {
    setenv("TZ", "UTC0", 1);
    tzset();
    const esp_app_desc_t *description = esp_app_get_description();
    if (!description)
        return;
    struct tm built{};
    char timestamp[64];
    snprintf(timestamp, sizeof(timestamp), "%s %s", description->date,
             description->time);
    if (strptime(timestamp, "%b %d %Y %H:%M:%S", &built)) {
        const time_t lower_bound = mktime(&built);
        if (time(nullptr) < lower_bound) {
            timeval now{lower_bound, 0};
            settimeofday(&now, nullptr);
        }
    }
}

void wifi_event(void *, esp_event_base_t base, int32_t id, void *) {
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        wifi_ready = true;
        network_available = true;
        network_event_pending = true;
        ESP_LOGI(TAG, "Wi-Fi obtained IP; Live network is ready");
    } else if ((base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) ||
               (base == WIFI_EVENT && id == WIFI_EVENT_STA_STOP) ||
               (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP)) {
        wifi_ready = false;
        network_available = false;
        network_event_pending = true;
        ESP_LOGW(TAG, "Wi-Fi network lost");
    }
}

bool initialize_wifi() {
    esp_err_t result = esp_netif_init();
    if (result != ESP_OK && result != ESP_ERR_INVALID_STATE)
        return false;

    result = esp_event_loop_create_default();
    if (result != ESP_OK && result != ESP_ERR_INVALID_STATE)
        return false;

    if (!esp_netif_create_default_wifi_sta())
        return false;

    wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();
    result = esp_wifi_init(&init_config);
    if (result != ESP_OK && result != ESP_ERR_INVALID_STATE)
        return false;

    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                               wifi_event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID,
                                               wifi_event, nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    wifi_config_t wifi{};
    strlcpy(reinterpret_cast<char *>(wifi.sta.ssid), LIVE_WIFI_SSID,
            sizeof(wifi.sta.ssid));
    strlcpy(reinterpret_cast<char *>(wifi.sta.password), LIVE_WIFI_PASSWORD,
            sizeof(wifi.sta.password));
    wifi.sta.pmf_cfg.capable = true;
    wifi.sta.threshold.authmode = strlen(LIVE_WIFI_PASSWORD)
                                      ? WIFI_AUTH_WPA2_PSK
                                      : WIFI_AUTH_OPEN;

    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi));
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_ERROR_CHECK(esp_wifi_start());

    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    result = esp_netif_sntp_init(&sntp);
    if (result != ESP_OK && result != ESP_ERR_INVALID_STATE)
        ESP_LOGW(TAG, "SNTP initialization failed: %s", esp_err_to_name(result));

    ESP_ERROR_CHECK(esp_wifi_connect());
    return true;
}

int ping_openai() {
    ESP_LOGI(TAG, "Pinging OpenAI API...");

    esp_http_client_config_t http{};
    http.url = "https://api.openai.com/v1/models";
    http.crt_bundle_attach = esp_crt_bundle_attach;
    http.timeout_ms = 10000;
    http.buffer_size = 1024;
    http.disable_auto_redirect = true;

    esp_http_client_handle_t client = esp_http_client_init(&http);
    if (!client) {
        ESP_LOGE(TAG, "OpenAI ping: HTTP client allocation failed");
        return 0;
    }

    const std::string bearer = std::string("Bearer ") + LIVE_API_KEY;
    esp_http_client_set_method(client, HTTP_METHOD_GET);
    esp_http_client_set_header(client, "Authorization", bearer.c_str());
    esp_err_t result = esp_http_client_perform(client);
    int status_code = 0;
    if (result == ESP_OK) {
        status_code = esp_http_client_get_status_code(client);
        ESP_LOGI(TAG, "OpenAI ping: HTTP %d, content_length=%ld",
                 status_code,
                 static_cast<long>(esp_http_client_get_content_length(client)));
    } else {
        ESP_LOGE(TAG, "OpenAI ping failed: %s", esp_err_to_name(result));
    }
    esp_http_client_cleanup(client);
    return status_code;
}

void openai_ping_task(void *) {
    // Let the Wi-Fi driver settle after GOT_IP, then run the diagnostic away
    // from the Arduino/UI loop. The task is low priority and self-deletes.
    vTaskDelay(pdMS_TO_TICKS(3000));
    openai_ping_result.store(ping_openai());
    openai_ping_running.store(false);
    vTaskDelete(nullptr);
}

void schedule_openai_ping() {
    if (openai_ping_running.exchange(true))
        return;
    TaskHandle_t task = nullptr;
    const BaseType_t result = xTaskCreatePinnedToCoreWithCaps(
        openai_ping_task, "openai_ping", 8192, nullptr, 2, &task, 0,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (result != pdPASS) {
        openai_ping_running.store(false);
        ESP_LOGW(TAG, "Could not start asynchronous OpenAI ping task");
    }
}

void service_network_events() {
    if (!network_event_pending.exchange(false))
        return;

    const bool available = network_available.load();
    live_esp32_network_changed(available);
    if (available)
        schedule_openai_ping();
    if (!available) {
        live_esp32_status_t state{};
        live_esp32_status(&state);
        if (state.network_required)
            live_esp32_stop();
    }
}

void toggle_live_session() {
    live_esp32_status_t state{};
    live_esp32_status(&state);
    if (state.busy || state.active) {
        live_esp32_stop();
        show_status("正在停止\nStopping");
    } else if (!wifi_ready) {
        show_status("Wi-Fi未连接\nWi-Fi not ready");
    } else {
        const esp_err_t result = live_esp32_start();
        if (result != ESP_OK)
            ESP_LOGW(TAG, "start failed: %s", esp_err_to_name(result));
        else
            show_status("正在连接\nStarting");
    }
}

void refresh_detail_ui() {
    if (!astra_ui.isInDetail())
        return;

    if (astra_ui.isVoiceApp()) {
        switch (astra_ui.selectedAppItem()) {
            case 0:
                astra_ui.setDetailInfo(ui_english ? "CURRENT VOICE" : "当前音色", live_voice,
                                       ui_english ? "READ ONLY   HOLD SELECT" : "只读项目   长按确认");
                break;
            case 1:
                astra_ui.setDetailOptions(ui_english ? "PREVIEW VOICE" : "预览音色", VOICE_CHOICES,
                                         static_cast<uint8_t>(sizeof(VOICE_CHOICES) /
                                                              sizeof(VOICE_CHOICES[0])),
                                         static_cast<uint8_t>(preview_voice_index),
                                         ui_english ? "KEY5 CHANGE   HOLD SELECT" : "单击切换   长按确认");
                break;
            case 2:
                astra_ui.setDetailInfo(ui_english ? "SAVE PREVIEW" : "保存预览音色", preview_voice,
                                       ui_english ? "HOLD SELECT TO SAVE" : "长按保存");
                break;
            case 3:
                astra_ui.setDetailInfo(ui_english ? "VOICE MODE" : "语音模式", "LIVE",
                                       ui_english ? "KEY5 CHANGE   HOLD SELECT" : "单击切换   长按确认");
                break;
            default:
                astra_ui.setDetailInfo(ui_english ? "SESSION STATUS" : "会话状态", "READY",
                                       ui_english ? "STATUS INFORMATION   HOLD SELECT" : "状态信息   长按确认");
                break;
        }
        return;
    }
    if (astra_ui.isSettingsApp()) {
        const char *value = settings_value;
        static char language_value[32];
        if (setting_item == SettingItem::Language) {
            snprintf(language_value, sizeof(language_value), "%s / %s",
                     ui_english ? "English" : "中文",
                     ui_english ? "中文" : "English");
            value = language_value;
        }
        astra_ui.setDetailInfo(settings_label, value,
                               "KEY5 CHANGE   HOLD SELECT");
        return;
    }
    if (astra_ui.selectedPage() == 1) {
        astra_ui.setDetailInfo("NETWORK / 网络",
                               wifi_ready ? network_ssid : "NOT CONNECTED",
                               "STATUS INFORMATION   HOLD SELECT");
    } else {
        astra_ui.setDetailInfo("DEVICE / 设备", "READY",
                               "DEVICE INFORMATION   HOLD SELECT");
    }
}

void next_detail_option() {
    if (astra_ui.isVoiceApp()) {
        // Only the preview row has a cyclic option list. Other voice rows are
        // informational or action rows and keep the same universal gesture.
        if (astra_ui.selectedAppItem() == 1) {
            next_voice_preview();
            refresh_detail_ui();
        }
    } else if (astra_ui.isSettingsApp()) {
        // KEY5 is the universal option switch on a detail page.  Settings
        // keep their existing value constraints inside adjust_setting().
        adjust_setting(1);
        refresh_detail_ui();
    }
}

void confirm_detail() {
    if (astra_ui.isVoiceApp()) {
        if (astra_ui.selectedAppItem() == 1 || astra_ui.selectedAppItem() == 2)
            apply_voice_preview();
        else
            show_status("当前项目为只读信息\nRead-only item");
    } else if (astra_ui.isSettingsApp()) {
        execute_setting_action();
    } else {
        show_status("已选择当前项目\nItem selected");
    }
    astra_ui.back();
}

void handle_keys() {
    keyManager.update();

    if (keys[0].wasHold()) {
        // KEY1 hold always returns to the launcher from either app level.
        if (astra_ui.isInApp() && astra_ui.isVoiceApp())
            strlcpy(preview_voice, live_voice, sizeof(preview_voice));
        astra_ui.home();
    } else if (keys[0].wasClicked()) {
        if (astra_ui.isInApp()) {
            // KEY1 click backs out one level: detail -> app -> launcher.
            if (astra_ui.isVoiceApp() && astra_ui.isInDetail())
                strlcpy(preview_voice, live_voice, sizeof(preview_voice));
            astra_ui.back();
        } else {
            // Keep the original live start/stop action on the launcher.
            toggle_live_session();
        }
    }

    if (keys[1].wasClicked()) {
        if (astra_ui.isSettingsApp() && astra_ui.isInDetail()) {
            adjust_setting(-1);
            refresh_detail_ui();
        } else {
            live_esp32_status_t state{};
            live_esp32_status(&state);
            if (state.active || state.busy) {
                live_esp32_mute(!state.muted);
                show_status(state.muted ? "取消静音\nUnmuting" : "已静音\nMuted");
            }
        }
    }

    if (keys[2].wasClicked()) {
        if (astra_ui.isSettingsApp() && astra_ui.isInDetail()) {
            adjust_setting(1);
            refresh_detail_ui();
        } else {
            t_keyboard_face::cycle();
        }
    }

    if (keys[4].wasClicked()) {
        if (!astra_ui.isInApp()) {
            // Launcher: one click changes the selected app.
            astra_ui.nextItem();
        } else if (astra_ui.isInDetail()) {
            // Detail: one click changes the current option.
            next_detail_option();
        } else {
            // App list: one click changes the selected item.
            if (astra_ui.isSettingsApp())
                next_setting();
            else
                astra_ui.nextAppItem();
        }
    }
    if (keys[4].wasHold()) {
        if (!astra_ui.isInApp()) {
            // Launcher: hold enters the selected application. The obsolete
            // standalone VOICE launcher item has been removed.
            astra_ui.setVoicePreview(live_voice);
            astra_ui.enter();
        } else if (!astra_ui.isInDetail()) {
            // App list: hold enters the selected item's detail page.
            astra_ui.enterDetail();
            refresh_detail_ui();
        } else {
            // Detail: hold confirms the option and returns to the app list.
            confirm_detail();
        }
    }
}

void refresh_network_info() {
    if (!wifi_ready) {
        strlcpy(network_ssid, "NOT CONNECTED", sizeof(network_ssid));
        strlcpy(network_ip, "0.0.0.0", sizeof(network_ip));
        network_rssi = 0;
        astra_ui.setNetworkInfo(network_ssid, network_ip, network_rssi);
        return;
    }
    wifi_ap_record_t ap{};
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        strlcpy(network_ssid, reinterpret_cast<const char *>(ap.ssid), sizeof(network_ssid));
        network_rssi = ap.rssi;
    }
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip{};
    if (netif && esp_netif_get_ip_info(netif, &ip) == ESP_OK) {
        snprintf(network_ip, sizeof(network_ip), IPSTR, IP2STR(&ip.ip));
    }
    astra_ui.setNetworkInfo(network_ssid, network_ip, network_rssi);
}

void service_device_telemetry() {
    const int64_t now = esp_timer_get_time();
    if (now < next_battery_sample_us)
        return;
    next_battery_sample_us = now + 3000000;
    // The Astra status bar is visible on the launcher too, so battery data
    // must not be limited to the Settings page.
    KeyboardVoice::sampleBatteryTelemetry();
    astra_ui.invalidate();
}

const char *localized_status(const char *status) {
    if (!status) return "";
    if (ui_english) {
        if (!strcmp(status, "Ready - tap Start")) return "Ready - press KEY1";
        if (!strcmp(status, "Preparing voice")) return "Preparing voice";
        if (!strcmp(status, "Creating Live session")) return "Creating Live session";
        if (!strcmp(status, "Connecting WebRTC")) return "Connecting WebRTC";
        if (!strcmp(status, "Ending session")) return "Ending session";
        if (!strcmp(status, "Session ended")) return "Session ended";
        if (!strcmp(status, "Audio check - playing test tone")) return "Audio test";
        if (!strcmp(status, "Opus/I2S complete")) return "Audio test complete";
        if (!strcmp(status, "Audio is busy or unavailable")) return "Audio unavailable";
        if (!strcmp(status, "Live request failed")) return "Live request failed";
    } else {
        if (!strcmp(status, "Ready - tap Start")) return "准备好了";
        if (!strcmp(status, "Preparing voice")) return "正在准备语音";
        if (!strcmp(status, "Creating Live session")) return "正在创建会话";
        if (!strcmp(status, "Connecting WebRTC")) return "正在连接语音服务";
        if (!strcmp(status, "Ending session")) return "正在结束会话";
        if (!strcmp(status, "Session ended")) return "会话已结束";
        if (!strcmp(status, "Audio check - playing test tone")) return "正在测试音频";
        if (!strcmp(status, "Opus/I2S complete")) return "音频测试完成";
        if (!strcmp(status, "Audio is busy or unavailable")) return "音频设备忙或不可用";
        if (!strcmp(status, "Live request failed")) return "Live请求失败";
    }
    return status;
}

void update_ui() {
    live_esp32_status_t state{};
    live_esp32_status(&state);
    const int64_t now = esp_timer_get_time();
    if (now >= next_network_refresh_us) {
        next_network_refresh_us = now + 2000000;
        refresh_network_info();
    }
    static int last_ping_result = -2;
    const int ping_result = openai_ping_result.load();
    if (ping_result != last_ping_result) {
        last_ping_result = ping_result;
        astra_ui.setOpenAiStatus(ping_result);
    }

    // Render the KEY5-facing display before the auxiliary panels. During a
    // Live conversation the transcript/status panels may each perform a full
    // SPI transfer; they must never delay the launcher response by one frame.
    astra_ui.update(wifi_ready, state.active, state.busy, state.muted,
                    live_voice, preview_voice);

    // Face state transitions are cheap and can be scheduled immediately after
    // the main UI has presented its frame.
    if (state.busy && !last_busy)
        t_keyboard_face::set(t_keyboard_face::State::Thinking);
    if (state.active && !last_active)
        t_keyboard_face::set(t_keyboard_face::State::Focused);
    if (!state.active && last_active)
        t_keyboard_face::set(t_keyboard_face::State::Done);

    if (state.transcript_revision != last_transcript_revision) {
        live_transcript_t transcript{};
        live_esp32_transcripts(&transcript);
        last_transcript_revision = state.transcript_revision;
        if (transcript.count)
            show_transcript(transcript.blocks[transcript.count - 1]);
    }

    const char *display_status = localized_status(state.status);
    const bool status_changed = state.status[0] &&
        last_status_text != display_status;
    if (state.status[0] &&
        (status_changed || state.busy != last_busy || state.active != last_active ||
         state.muted != last_muted)) {
        show_status(display_status);
    }

    last_busy = state.busy;
    last_active = state.active;
    last_muted = state.muted;
    // Mooncake panels are deliberately refreshed after the KEY5-facing Astra
    // frame and after state changes, so their SPI transfer cannot delay input.
    mooncake_panels::update();
}
} // namespace

void setup() {
    seed_clock_from_build();

    esp_err_t nvs_result = nvs_flash_init();
    if (nvs_result == ESP_ERR_NVS_NO_FREE_PAGES ||
        nvs_result == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        nvs_result = nvs_flash_init();
    }
    ESP_ERROR_CHECK(nvs_result);
    load_voice();
    load_settings();
    apply_loaded_settings();

    if (!beginBoard(PowerRail::Audio | PowerRail::KeyboardDisplay)) {
        show_status("设备初始化失败\nBoard init error");
        return;
    }
    initializeKeys();
    for (auto &key : keys) {
        // The device main loop is deliberately fast; 35 ms debounce made a
        // quick press/release disappear between two samples.
        key.setDebounceThresh(8);
        key.setHoldThresh(450);
    }
    initializeDisplays();
    KeyboardVoice::setBacklightBrightness(brightness_setting);
    t_keyboard_face::init();
    astra_ui.init();
    mooncake_panels::init();
    astra_ui.setLanguage(ui_english);
    refresh_settings_ui();
    show_transcript_panel(1, ui_english ? "USER INPUT" : "用户输入", "KEY2", nullptr,
                          0x07FF, ui_english ? "Waiting for voice..." : "等待语音输入...");
    show_transcript_panel(3, ui_english ? "AI REPLY" : "AI 回复", "KEY4", nullptr,
                          0xFFE0, ui_english ? "Waiting for reply..." : "等待 AI 回复...");
    astra_ui.update(false, false, false, false, live_voice, preview_voice);

    if (!LIVE_WIFI_SSID[0]) {
        ESP_LOGE(TAG, "Wi-Fi SSID is empty");
        show_status("请配置Wi-Fi\nSet Wi-Fi");
        return;
    }

    config.api_key = LIVE_API_KEY;
    config.model = LIVE_MODEL;
    config.voice = live_voice;
    config.responses_model = nullptr;
    config.responses_web_search = false;
    config.instructions = assistant_instructions();
    config.audio_open = t_keyboard_live::audio_open;
    config.audio_close = t_keyboard_live::audio_close;
    config.read = t_keyboard_live::audio_read;
    config.write = t_keyboard_live::audio_write;
    // The Arduino I2S wrapper does not expose a hardware DMA starvation
    // counter; leaving this NULL enables the adapter's write-gap fallback.
    config.output_starvations = nullptr;
    // The Live adapter rejects a nonzero idle timeout unless standby mode is
    // enabled. Older NVS settings may contain an idle timeout while this
    // device was still forcing wake-on-speech off, so keep the pair valid.
    config.wake_on_speech = idle_timeout_setting != 0;
    config.idle_timeout_s = config.wake_on_speech ? idle_timeout_setting : 0;
    config.playout_buffer_ms = 120;

    const esp_err_t live_init_result = live_esp32_init(&config);
    if (live_init_result != ESP_OK) {
        ESP_LOGE(TAG, "live_esp32_init failed: %s (0x%x)",
                 esp_err_to_name(live_init_result),
                 static_cast<unsigned>(live_init_result));
        show_status("Live初始化失败\nLive init failed");
        return;
    }
    if (!initialize_wifi()) {
        show_status("Wi-Fi初始化失败\nWi-Fi init error");
        return;
    }

    // Keep the TLS preconnect: it establishes the handshake before the
    // WebRTC peer consumes internal heap. The ping task uses PSRAM and starts
    // later, so it cannot race the preconnect or starve the Live handshake.
    live_esp32_preconnect(true);
    show_status("正在连接Wi-Fi\nConnecting Wi-Fi");
    ESP_LOGI(TAG, "KEY1 start/stop, KEY2 mute, KEY3 audio test, KEY5 diagnostics");
}

void loop() {
    // KEY5 and the main Astra frame are serviced before telemetry/I2C work.
    handle_keys();
    service_network_events();
    update_ui();
    t_keyboard_face::update();
    service_device_telemetry();
    delay(1);
}

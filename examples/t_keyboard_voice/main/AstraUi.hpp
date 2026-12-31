#pragma once

#include <cstdint>

namespace t_keyboard_astra {

class Ui {
public:
    void init();
    void update(bool wifi_ready, bool active, bool busy, bool muted,
                const char *current_voice, const char *preview_voice);
    void setLanguage(bool english);
    void nextItem();
    void nextAppItem();
    void setAppSelection(std::uint8_t index);
    void enter();
    void enterDetail();
    void back();
    void home();
    void setDetailInfo(const char *title, const char *value, const char *hint);
    void setDetailOptions(const char *title, const char *const *options,
                          std::uint8_t count, std::uint8_t selected,
                          const char *hint);
    void setDetailSelection(std::uint8_t index);
    bool isInDetail() const { return in_detail_; }
    void setVoicePreview(const char *voice);
    void setSettingsInfo(const char *label, const char *value, const char *hint);
    void setSettingsSelection(std::uint8_t index);
    void setNetworkInfo(const char *ssid, const char *ip, int rssi);
    void setOpenAiStatus(int status_code);
    void invalidate();
    bool isInApp() const { return in_app_; }
    bool isVoiceApp() const { return in_app_ && page_ == 0; }
    bool isSettingsApp() const { return in_app_ && page_ == 3; }
    std::uint8_t selectedPage() const { return page_; }
    std::uint8_t selectedAppItem() const { return app_selection_; }

private:
    enum class Transition : std::uint8_t {
        None, Next, Enter, Back, Home, DetailEnter, DetailBack
    };
    void render(bool wifi_ready, bool active, bool busy, bool muted,
                const char *current_voice, const char *preview_voice);
    void renderMenuAt(int offset, std::uint8_t page, bool wifi_ready,
                      bool active, bool busy, bool muted);
    void renderAppAt(int offset, std::uint8_t page, bool wifi_ready,
                     bool active, bool busy, bool muted,
                     const char *current_voice, const char *preview_voice);
    void renderDetailAt(int offset, bool wifi_ready, bool active, bool busy, bool muted);
    void beginTransition(Transition transition);

    std::uint8_t page_ = 0;
    std::uint8_t previous_page_ = 0;
    bool in_app_ = false;
    bool in_detail_ = false;
    bool home_from_detail_ = false;
    Transition transition_ = Transition::None;
    std::int64_t transition_start_us_ = 0;
    std::uint8_t last_page_ = 0xff;
    std::uint8_t last_flags_ = 0xff;
    const char *current_voice_ = "marin";
    const char *preview_voice_ = "marin";
    const char *settings_label_ = "SETTINGS";
    const char *settings_value_ = "SYSTEM UI READY";
    const char *settings_hint_ = "K5 SELECT";
    const char *detail_title_ = "DETAIL";
    const char *detail_value_ = "READY";
    const char *detail_hint_ = "K5 CHANGE  HOLD SELECT";
    const char *const *detail_options_ = nullptr;
    std::uint8_t detail_option_count_ = 0;
    std::uint8_t detail_option_selected_ = 0;
    std::uint8_t detail_selection_ = 0;
    std::uint8_t settings_index_ = 0;
    std::uint8_t app_selection_ = 0;
    bool english_ = false;
    const char *network_ssid_ = "NOT CONNECTED";
    const char *network_ip_ = "0.0.0.0";
    int network_rssi_ = 0;
    int openai_status_code_ = -1;
};

} // namespace t_keyboard_astra

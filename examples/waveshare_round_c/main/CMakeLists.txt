set(ROUND "../../waveshare_round/main")
idf_component_register(SRCS "${ROUND}/main.cpp" "${ROUND}/Audio.cpp"
    "../../common/StandaloneWifi.cpp" "${ROUND}/View.cpp"
    "../../common/fonts/live_font_16.c" "../../common/fonts/live_font_18.c"
    "../../common/fonts/live_font_22.c" "../../common/fonts/live_font_28.c"
    INCLUDE_DIRS "${ROUND}" "../../common" "../../common/fonts"
    PRIV_INCLUDE_DIRS "$ENV{LIVE_VOICE_PRIVATE_DIR}"
    REQUIRES live_esp32 esp32_s3_touch_amoled_1_75c esp_wifi esp_event esp_netif
        nvs_flash esp_driver_usb_serial_jtag esp_app_format)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Wno-missing-field-initializers)

set(cjk_size 28)
set(cjk_bits 2)
include("../../common/fonts/Cjk.cmake")

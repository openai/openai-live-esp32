get_filename_component(panel_dir "$ENV{LIVE_PEER_DEPS_DIR}/../doit/firmware/doit/MZ33-JJYX-S3-7014" ABSOLUTE)
idf_component_register(SRCS "main.cpp" "Audio.cpp" "Display.cpp"
    "../../common/StandaloneWifi.cpp" "${panel_dir}/esp_lcd_jd9855.c"
    "../../common/fonts/live_font_18.c" "../../common/fonts/live_font_22.c"
    INCLUDE_DIRS "." "../../common" "../../common/fonts"
    PRIV_INCLUDE_DIRS "$ENV{LIVE_VOICE_PRIVATE_DIR}" "${panel_dir}"
    REQUIRES live_esp32 vb_adapter lvgl esp_lcd esp_driver_spi esp_driver_gpio
        esp_wifi esp_event esp_netif nvs_flash esp_driver_usb_serial_jtag esp_app_format)
# The vendor panel driver uses these identifiers in its startup log.
set_source_files_properties("${panel_dir}/esp_lcd_jd9855.c" PROPERTIES COMPILE_DEFINITIONS
    "ESP_LCD_ST77916_VER_MAJOR=1;ESP_LCD_ST77916_VER_MINOR=0;ESP_LCD_ST77916_VER_PATCH=1")
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set(cjk_size 24)
set(cjk_bits 2)
include("../../common/fonts/Cjk.cmake")

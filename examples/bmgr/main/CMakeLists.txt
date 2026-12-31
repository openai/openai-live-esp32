# StandaloneWifi expects the same profile header as the upstream examples.
# Supply RAM-backed profiles rather than compiling credentials into flash.
configure_file("${CMAKE_CURRENT_LIST_DIR}/RuntimeProfiles.hpp" "${CMAKE_CURRENT_BINARY_DIR}/live_voice_secrets.h" COPYONLY)
idf_component_register(SRCS "main.cpp" "Audio.cpp" "Bench.cpp" "Controls.cpp"
    "Camera.cpp" "Storage.cpp" "Touch.cpp" "Display.cpp" "Feedback.cpp" "BoardTools.cpp" "../../common/StandaloneWifi.cpp"
    PRIV_INCLUDE_DIRS "." "../../common" "${CMAKE_CURRENT_BINARY_DIR}"
    REQUIRES live_esp32 esp_timer esp_netif esp_event esp_wifi nvs_flash
        esp_driver_i2s esp_driver_gpio esp_app_format esp_lcd esp_board_manager esp_new_jpeg)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra)

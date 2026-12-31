set(TKEYBOARD_SRC "${CMAKE_CURRENT_LIST_DIR}/../board")

idf_component_register(
    SRCS
        "main.cpp"
        "AstraUi.cpp"
        "AstraPortIcons.cpp"
        "LiveAudio.cpp"
        "FaceAnimation.cpp"
        "MooncakeOrbGeometry.cpp"
        "MooncakePanels.cpp"
        "${TKEYBOARD_SRC}/VoicePower.cpp"
        "${TKEYBOARD_SRC}/VoiceAudio.cpp"
        "${TKEYBOARD_SRC}/VoiceTestAudio.cpp"
        "${TKEYBOARD_SRC}/VoiceInput.cpp"
        "${TKEYBOARD_SRC}/VoiceDisplay.cpp"
    INCLUDE_DIRS
        "."
        "${TKEYBOARD_SRC}"
    PRIV_INCLUDE_DIRS
        "$ENV{LIVE_VOICE_PRIVATE_DIR}"
    REQUIRES
        live_esp32
        espressif__arduino-esp32
        voice_sensorlib
        voice_buttonsense
        voice_lovyangfx
        esp_http_client
        esp_wifi
        esp_event
        esp_netif
        nvs_flash
        esp_driver_usb_serial_jtag
        esp_app_format
)

target_compile_definitions(${COMPONENT_LIB} PRIVATE
    ARDUINO_USB_MODE=1
    ARDUINO_USB_CDC_ON_BOOT=1
    BOARD_HAS_PSRAM
    SENSORLIB_EXCLUDE_ALL=1
    SENSORLIB_EXCLUDE_PMIC=0
    SENSORLIB_EXCLUDE_PMIC_AXP2101=0
)

target_compile_options(${COMPONENT_LIB} PRIVATE
    -Wall
    -Wextra
    -Wno-missing-field-initializers
)

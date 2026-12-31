cmake_minimum_required(VERSION 3.20)

set(EXTRA_COMPONENT_DIRS
    "../../components/live"
    "../../components/live_esp32"
    "../../components/live_peer"
    "$ENV{LIVE_PEER_DEPS_DIR}/mbedtls"
    "board/components/voice_sensorlib"
    "board/components/voice_buttonsense"
    "board/components/voice_lovyangfx")

add_compile_definitions(
    ARDUINO_USB_MODE=1
    ARDUINO_USB_CDC_ON_BOOT=1
    BOARD_HAS_PSRAM)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(t_keyboard_voice_live)

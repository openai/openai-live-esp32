# Define source files
set(SOURCES "audio/audio_codec.cc"
            "audio/audio_service.cc"
            "audio/codecs/dummy_audio_codec.cc"
            "audio/codecs/vb_audio_codec.cc"
            "audio/processors/audio_debugger.cc"
            "led/single_led.cc"
            "led/circular_strip.cc"
            "led/gpio_led.cc"
            "display/display.cc"
            "display/lcd_display.cc"
            "display/oled_display.cc"
            "display/lvgl_display/lvgl_display.cc"
            "display/emote_display.cc"
            "display/lvgl_display/emoji_collection.cc"
            "display/lvgl_display/lvgl_theme.cc"
            "display/lvgl_display/lvgl_font.cc"
            "display/lvgl_display/lvgl_image.cc"
            "display/lvgl_display/gif/lvgl_gif.cc"
            "display/lvgl_display/gif/gifdec.c"
            "display/lvgl_display/jpg/image_to_jpeg.cpp"
            "display/lvgl_display/jpg/jpeg_encoder.cpp"
            "protocols/protocol.cc"
            "mcp_server.cc"
            "system_info.cc"
            "application.cc"
            "ota.cc"
            "custom_ota.cc"
            "settings.cc"
            "device_state_event.cc"
            "assets.cc"
            "main.cc"
            )

list(APPEND SOURCES "protocols/openai_live.cc")
if(CONFIG_OPENAI_LIVE_WEBSOCKET)
    list(APPEND SOURCES "protocols/live_websocket.cc")
endif()

set(INCLUDE_DIRS "." "display" "display/lvgl_display" "display/lvgl_display/jpg" "audio" "protocols")

# Add board common files
file(GLOB BOARD_COMMON_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/boards/common/*.cc)
list(APPEND SOURCES ${BOARD_COMMON_SOURCES})
list(APPEND INCLUDE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/boards/common)

file(GLOB_RECURSE  CL_UI_SRCS
    ../ui/*.c
    ../ui/*.cc
)
list(APPEND SOURCES ${CL_UI_SRCS})
list(APPEND INCLUDE_DIRS
    ../ui
    ../ui/page_manager/inc
)

set(BOARD_TYPE "MZ33-JJYX-S3-7014")
set(BOARD_DIR "${PROJECT_DIR}/firmware/doit/${BOARD_TYPE}")
file(GLOB BOARD_SOURCES "${BOARD_DIR}/*.cc" "${BOARD_DIR}/*.c")
list(APPEND SOURCES ${BOARD_SOURCES})
list(APPEND INCLUDE_DIRS "${BOARD_DIR}")
set(BUILTIN_TEXT_FONT font_puhui_20_4)
set(BUILTIN_ICON_FONT font_awesome_14_1)

# Select audio processor according to Kconfig
if(CONFIG_USE_AUDIO_PROCESSOR)
    list(APPEND SOURCES "audio/processors/afe_audio_processor.cc")
else()
    list(APPEND SOURCES "audio/processors/no_audio_processor.cc")
endif()
if(CONFIG_IDF_TARGET_ESP32S3 OR CONFIG_IDF_TARGET_ESP32P4)
    list(APPEND SOURCES "audio/wake_words/afe_wake_word.cc")
    list(APPEND SOURCES "audio/wake_words/custom_wake_word.cc")
else()
    list(APPEND SOURCES "audio/wake_words/esp_wake_word.cc")
endif()

if(CONFIG_LANGUAGE_EN_US)
    set(LANG_DIR "en-US")
else()
    set(LANG_DIR "zh-CN")
endif()

set(LANG_JSON "${CMAKE_CURRENT_SOURCE_DIR}/assets/locales/${LANG_DIR}/language.json")
set(LANG_FALLBACK "${CMAKE_CURRENT_SOURCE_DIR}/assets/locales/en-US/language.json")
set(LANG_HEADER "${CMAKE_BINARY_DIR}/assets/lang_config.h")
set(FIX_DIR "${PROJECT_DIR}/firmware/_common/assets_fix")
set(FIX_LANG_JSON "${FIX_DIR}/${LANG_DIR}/language.json")

# 同名提示音只嵌入一次，整机专用提示音优先。
foreach(folder IN ITEMS "locales/${LANG_DIR}" common)
    get_filename_component(name "${folder}" NAME)
    file(GLOB sounds "${CMAKE_CURRENT_SOURCE_DIR}/assets/${folder}/*.ogg")
    file(GLOB overrides "${FIX_DIR}/${name}/*.ogg")
    foreach(sound IN LISTS overrides)
        get_filename_component(filename "${sound}" NAME)
        list(REMOVE_ITEM sounds "${CMAKE_CURRENT_SOURCE_DIR}/assets/${folder}/${filename}")
    endforeach()
    list(APPEND prompts ${sounds} ${overrides})
endforeach()

idf_component_register(SRCS ${SOURCES}
                    EMBED_FILES ${prompts}
                    INCLUDE_DIRS ${INCLUDE_DIRS}
                    PRIV_INCLUDE_DIRS "$ENV{LIVE_VOICE_PRIVATE_DIR}" "${CMAKE_BINARY_DIR}"
                    LDFRAGMENTS "link.lf"
                    WHOLE_ARCHIVE
                    )

if(CONFIG_OPENAI_LIVE_WEBSOCKET)
    # 复用 SDK 的字幕分段规则，保持两种传输方式的显示一致。
    target_include_directories(${COMPONENT_LIB} PRIVATE "${PROJECT_DIR}/../../components/live_esp32")
endif()

target_compile_definitions(${COMPONENT_LIB}
                    PRIVATE BOARD_TYPE=\"${BOARD_TYPE}\" BOARD_NAME=\"${BOARD_TYPE}\"
                    PRIVATE BUILTIN_TEXT_FONT=${BUILTIN_TEXT_FONT} BUILTIN_ICON_FONT=${BUILTIN_ICON_FONT}
                    )

add_custom_command(
    OUTPUT ${LANG_HEADER}
    COMMAND python ${PROJECT_DIR}/scripts/gen_lang_fix.py
            --input "${LANG_JSON}"
            --input_fix "${FIX_LANG_JSON}"
            --output "${LANG_HEADER}"
    DEPENDS
        ${LANG_JSON} ${LANG_FALLBACK} ${FIX_LANG_JSON} ${SDKCONFIG}
        ${PROJECT_DIR}/scripts/gen_lang.py
        ${PROJECT_DIR}/scripts/gen_lang_fix.py
    COMMENT "Generating ${LANG_DIR} language config"
)
# Force build generation dependencies
add_custom_target(lang_header ALL
    DEPENDS ${LANG_HEADER}
)
add_dependencies(${COMPONENT_LIB} lang_header)

partition_table_get_partition_info(doit_assets_size "--partition-name doit_assets" "size")
set(MZ33_MMAP_ASSETS_DIR "${BOARD_DIR}/assets")
set(MZ33_MMAP_ASSETS_SCRIPT "${BOARD_DIR}/tools/build_mmap_assets.py")
set(MZ33_MMAP_ASSETS_BIN "${CMAKE_BINARY_DIR}/doit_assets.bin")
if(NOT EXISTS "${MZ33_MMAP_ASSETS_DIR}")
    message(FATAL_ERROR "MZ33 mmap assets directory not found: ${MZ33_MMAP_ASSETS_DIR}")
endif()
if(NOT EXISTS "${MZ33_MMAP_ASSETS_SCRIPT}")
    message(FATAL_ERROR "MZ33 mmap assets build script not found: ${MZ33_MMAP_ASSETS_SCRIPT}")
endif()

file(GLOB_RECURSE MZ33_MMAP_ASSET_INPUTS CONFIGURE_DEPENDS "${MZ33_MMAP_ASSETS_DIR}/*")
add_custom_command(
    OUTPUT "${MZ33_MMAP_ASSETS_BIN}"
    COMMAND python "${MZ33_MMAP_ASSETS_SCRIPT}"
            --input "${MZ33_MMAP_ASSETS_DIR}"
            --output "${MZ33_MMAP_ASSETS_BIN}"
            --partition-size "${doit_assets_size}"
    DEPENDS
        "${MZ33_MMAP_ASSETS_SCRIPT}"
        ${MZ33_MMAP_ASSET_INPUTS}
    COMMENT "Building MZ33 mmap assets image"
    VERBATIM
)
add_custom_target(mz33_mmap_assets ALL DEPENDS "${MZ33_MMAP_ASSETS_BIN}")
esptool_py_flash_to_partition(flash "doit_assets" "${MZ33_MMAP_ASSETS_BIN}")

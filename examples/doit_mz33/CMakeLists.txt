cmake_minimum_required(VERSION 3.20)

set(IDF_TARGET esp32s3)
set(PROJECT_VER "2.0.4")
set(board "firmware/doit/MZ33-JJYX-S3-7014")
set(SDKCONFIG "${CMAKE_CURRENT_SOURCE_DIR}/sdkconfig.live" CACHE FILEPATH "MZ33 configuration")
set(SDKCONFIG_DEFAULTS "sdkconfig.defaults;${board}/sdkconfig.defaults.board;${board}/sdkconfig.defaults.live")
add_compile_options(-Wno-missing-field-initializers)

if(NOT EXISTS "$ENV{LIVE_VOICE_PRIVATE_DIR}/live_voice_secrets.h" OR
   NOT EXISTS "$ENV{LIVE_PEER_DEPS_DIR}/mbedtls/CMakeLists.txt")
    message(FATAL_ERROR "Run tools/prepare_doit_mz33.py and export LIVE_VOICE_PRIVATE_DIR and LIVE_PEER_DEPS_DIR. See examples/doit_mz33/README.md.")
endif()
set(EXTRA_COMPONENT_DIRS "../../components/live" "../../components/live_peer"
    "$ENV{LIVE_PEER_DEPS_DIR}/mbedtls")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# 组件管理器 2.5.2 使用绝对路径，在构建目录中展开本地依赖，避免修改仓库的锁文件。
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/dependencies.lock" lock)
string(REPLACE "path: components/" "path: ${CMAKE_CURRENT_SOURCE_DIR}/components/" lock "${lock}")
file(WRITE "${CMAKE_BINARY_DIR}/dependencies.lock" "${lock}")
idf_build_set_property(DEPENDENCIES_LOCK "${CMAKE_BINARY_DIR}/dependencies.lock")
project(xiaozhi)
if(NOT CONFIG_OPENAI_LIVE)
    message(FATAL_ERROR "MZ33 Live requires DTLS-SRTP and the 7014 Opus encoder. Restore the board defaults.")
endif()

# 两个 Opus 版本的私有函数同名但参数不同，Live 必须使用 esp_audio_codec 自带的实现。
idf_component_get_property(opus 78__esp-opus COMPONENT_LIB)
get_target_property(opus_sources ${opus} SOURCES)
list(FILTER opus_sources INCLUDE REGEX "silk/resampler.*[.]c$")
set_property(TARGET ${opus} PROPERTY SOURCES "${opus_sources}")

# 本地重采样器的状态结构来自 78 的头文件，隔离其符号以免与 SDK 内部的 SILK 混用。
idf_component_get_property(wrapper 78__esp-opus-encoder COMPONENT_LIB)
foreach(symbol IN ITEMS
        silk_resampler silk_resampler_init silk_resampler_down2 silk_resampler_down2_3
        silk_resampler_frac_FIR_12 silk_resampler_private_AR2 silk_resampler_private_IIR_FIR
        silk_resampler_private_down_FIR silk_resampler_private_up2_HQ silk_resampler_private_up2_HQ_wrapper
        silk_Resampler_1_2_COEFS silk_Resampler_1_3_COEFS silk_Resampler_1_4_COEFS
        silk_Resampler_1_6_COEFS silk_Resampler_2_3_COEFS silk_Resampler_2_3_COEFS_LQ
        silk_Resampler_3_4_COEFS)
    target_compile_definitions(${opus} PRIVATE "${symbol}=mz33_${symbol}")
    target_compile_definitions(${wrapper} PRIVATE "${symbol}=mz33_${symbol}")
endforeach()

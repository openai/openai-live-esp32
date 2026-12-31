cmake_minimum_required(VERSION 3.20)
get_filename_component(DOIT_DIR "$ENV{LIVE_PEER_DEPS_DIR}/../doit" ABSOLUTE)
if(NOT EXISTS "${DOIT_DIR}/components/vb_adapter/CMakeLists.txt" OR
   NOT EXISTS "$ENV{LIVE_VOICE_PRIVATE_DIR}/live_voice_secrets.h")
    message(FATAL_ERROR "Run tools/prepare_doit_mz33.py and export LIVE_PEER_DEPS_DIR and LIVE_VOICE_PRIVATE_DIR")
endif()
set(EXTRA_COMPONENT_DIRS
    "../../components/live" "../../components/live_esp32" "../../components/live_peer"
    "$ENV{LIVE_PEER_DEPS_DIR}/mbedtls" "${DOIT_DIR}/components/vb_adapter")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(live_doit_mz33)

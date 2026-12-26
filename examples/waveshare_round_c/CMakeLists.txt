cmake_minimum_required(VERSION 3.20)
# Same application and configuration as the round 1.75 example; only the BSP
# dependency in main/idf_component.yml differs.
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/../waveshare_round/sdkconfig.defaults")
set(EXTRA_COMPONENT_DIRS
    "../../components/live" "../../components/live_esp32" "../../components/live_peer"
    "$ENV{LIVE_PEER_DEPS_DIR}/mbedtls")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(live_waveshare_round_c)

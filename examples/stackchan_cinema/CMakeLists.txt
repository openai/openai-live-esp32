cmake_minimum_required(VERSION 3.20)
include("${CMAKE_CURRENT_LIST_DIR}/../../components/live_peer/deps.cmake")
set(EXTRA_COMPONENT_DIRS
    "../../components/live" "../../components/live_esp32" "../../components/live_peer"
    "${LIVE_PEER_DEPS}/mbedtls")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(live_stackchan_cinema)

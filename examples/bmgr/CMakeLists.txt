cmake_minimum_required(VERSION 3.20)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# live_peer needs the pinned sources before IDF scans component dependencies.
# Leave explicitly supplied caches alone. Otherwise keep them in this build.
if(NOT "$ENV{LIVE_PEER_DEPS_DIR}" STREQUAL "")
    file(TO_CMAKE_PATH "$ENV{LIVE_PEER_DEPS_DIR}" peer)
else()
    set(peer "${CMAKE_BINARY_DIR}/live-peer")
    set(tools "${CMAKE_CURRENT_LIST_DIR}/../../tools")
    set(crypto_args "")
    if(IDF_VERSION_MAJOR GREATER_EQUAL 6)
        list(APPEND crypto_args --native-crypto)
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${tools}/prepare_peer.py" "${tools}/prepare_mbedtls.py")
    execute_process(COMMAND "${PYTHON}" "${tools}/prepare_peer.py" "${peer}" ${crypto_args}
        COMMAND_ERROR_IS_FATAL ANY)
endif()
set(ENV{LIVE_PEER_DEPS_DIR} "${peer}")
set(EXTRA_COMPONENT_DIRS
    "../../components/live" "../../components/live_esp32" "../../components/live_peer"
    "${peer}/mbedtls")
project(live_bmgr)

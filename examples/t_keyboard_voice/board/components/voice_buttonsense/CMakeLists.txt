if(NOT DEFINED ENV{TKEYBOARD_DEPS_DIR} OR
   "$ENV{TKEYBOARD_DEPS_DIR}" STREQUAL "")
    message(FATAL_ERROR "TKEYBOARD_DEPS_DIR is not set")
endif()
file(TO_CMAKE_PATH "$ENV{TKEYBOARD_DEPS_DIR}" VOICE_DEPS_DIR)
set(lib "${VOICE_DEPS_DIR}/ButtonSense/src")
idf_component_register(SRCS "${lib}/ButtonSense.cpp" "${lib}/ButtonManager.cpp"
                       INCLUDE_DIRS "${lib}" REQUIRES espressif__arduino-esp32)

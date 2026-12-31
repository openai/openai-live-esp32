if(NOT DEFINED ENV{TKEYBOARD_DEPS_DIR} OR
   "$ENV{TKEYBOARD_DEPS_DIR}" STREQUAL "")
    message(FATAL_ERROR "TKEYBOARD_DEPS_DIR is not set")
endif()
file(TO_CMAKE_PATH "$ENV{TKEYBOARD_DEPS_DIR}" VOICE_DEPS_DIR)
set(lib "${VOICE_DEPS_DIR}/SensorLib")
file(GLOB axp_sources "${lib}/src/pmic/xpowers/axp2101/*.cpp")
idf_component_register(SRCS ${axp_sources} "${lib}/src/SensorLibExceptionFix.cpp" "${lib}/src/platform/SensorCommStatic.cpp"
                       INCLUDE_DIRS "${lib}/src" REQUIRES espressif__arduino-esp32)

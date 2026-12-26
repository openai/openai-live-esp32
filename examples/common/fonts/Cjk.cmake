# Include only in examples that display transcripts.
option(LIVE_CJK "Include Chinese and Japanese captions" ON)
if(NOT LIVE_CJK)
    return()
endif()

find_program(live_host_cc NAMES cc gcc clang NO_CMAKE_FIND_ROOT_PATH)
if(NOT live_host_cc)
    message(FATAL_ERROR "Install a native C compiler for caption fonts or pass -DLIVE_CJK=OFF")
endif()
idf_component_get_property(live_lvgl lvgl__lvgl COMPONENT_DIR)
set(tiny_ttf "${live_lvgl}/src/libs/tiny_ttf")
set(font_dir "${CMAKE_CURRENT_LIST_DIR}")
set(font_build "${CMAKE_CURRENT_BINARY_DIR}")
set(ttf_hash "97320619b0f1ce4a7cda74cf064a0ce44ef3091287bc42755597e177cccf94c2")
if(LIVE_CJK_TTF)
    get_filename_component(ttf "${LIVE_CJK_TTF}" ABSOLUTE)
    file(SHA256 "${ttf}" actual_hash)
    if(NOT actual_hash STREQUAL ttf_hash)
        message(FATAL_ERROR "LIVE_CJK_TTF does not match the pinned Droid Sans Fallback")
    endif()
else()
    set(ttf "${font_build}/DroidSansFallbackFull.ttf")
    file(DOWNLOAD
        "https://raw.githubusercontent.com/aosp-mirror/platform_frameworks_base/android-4.4_r1/data/fonts/DroidSansFallbackFull.ttf"
        "${ttf}" EXPECTED_HASH "SHA256=${ttf_hash}" TLS_VERIFY ON TIMEOUT 120)
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ttf}")

set(rasterizer "${font_build}/rasterize_cjk")
set(bitmap "${font_build}/live_cjk.bin")
add_custom_command(OUTPUT "${bitmap}"
    COMMAND "${live_host_cc}" -std=c99 -O2 "-I${tiny_ttf}"
        -DLIVE_CJK_SIZE=${cjk_size} -DLIVE_CJK_BITS=${cjk_bits}
        "${font_dir}/rasterize_cjk.c" -lm -o "${rasterizer}"
    COMMAND "${rasterizer}" "${ttf}" "${bitmap}.tmp"
    COMMAND "${CMAKE_COMMAND}" -E rename "${bitmap}.tmp" "${bitmap}"
    DEPENDS "${ttf}" "${tiny_ttf}/stb_truetype_htcw.h"
        "${font_dir}/rasterize_cjk.c" "${font_dir}/CjkLayout.h"
    VERBATIM)
target_add_binary_data(${COMPONENT_LIB} "${bitmap}" BINARY)
target_compile_definitions(${COMPONENT_LIB} PRIVATE
    LIVE_CJK_SIZE=${cjk_size} LIVE_CJK_BITS=${cjk_bits})

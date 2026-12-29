set(CONFIG_AUDIO_BUFFER_SIZE 0)
find_package(bouffalo_sdk REQUIRED HINTS $ENV{BL_SDK_BASE})

if(BOARD STREQUAL "bl618dg_sirius" AND CHIP STREQUAL "bl618dg" AND CPU_ID STREQUAL "ap")
    set(live_board_name "BL618DG Sirius")
    set(live_audio_codec AUDIO_CODEC_TYPE_JY6316)
    set(live_speaker_volume 72)
elseif(BOARD STREQUAL "bl616cl_ave_v10" AND CHIP STREQUAL "bl616cl")
    set(live_board_name "BL616CL AVE V10")
    set(live_audio_codec AUDIO_CODEC_TYPE_ES8388)
    set(live_speaker_volume 80)
else()
    message(FATAL_ERROR "Select BOARD=bl618dg_sirius (AP) or BOARD=bl616cl_ave_v10")
endif()
target_compile_definitions(app PRIVATE LIVE_AUDIO_CODEC=${live_audio_codec}
    LIVE_SPEAKER_VOLUME=${live_speaker_volume})

set(live_bouffalo_dir "${CMAKE_CURRENT_LIST_DIR}")
set(live_root "${live_bouffalo_dir}/../..")
foreach(setting IN ITEMS API_KEY_FILE CA_FILE SIGNAL_HOST SIGNAL_PORT)
    set(LIVE_BOUFFALO_${setting} "$ENV{LIVE_BOUFFALO_${setting}}")
endforeach()
if(LIVE_BOUFFALO_CA_FILE STREQUAL "")
    set(LIVE_BOUFFALO_CA_FILE "${BL_SDK_BASE}/components/crypto/mbedtls/bl_crt_bundle/cacrt_all.pem")
endif()
if(LIVE_BOUFFALO_SIGNAL_HOST STREQUAL "")
    set(LIVE_BOUFFALO_SIGNAL_HOST "api.openai.com")
endif()
if(LIVE_BOUFFALO_SIGNAL_PORT STREQUAL "")
    set(LIVE_BOUFFALO_SIGNAL_PORT "443")
endif()
if(NOT LIVE_BOUFFALO_SIGNAL_HOST MATCHES "^[A-Za-z0-9][A-Za-z0-9.-]*$"
   OR NOT LIVE_BOUFFALO_SIGNAL_PORT MATCHES "^[0-9]+$"
   OR LIVE_BOUFFALO_SIGNAL_PORT LESS 1 OR LIVE_BOUFFALO_SIGNAL_PORT GREATER 65535)
    message(FATAL_ERROR "Set a DNS name or IPv4 address and a valid HTTPS port")
endif()
set(LIVE_BOUFFALO_API_KEY "")
if(NOT LIVE_BOUFFALO_API_KEY_FILE STREQUAL "")
    file(SIZE "${LIVE_BOUFFALO_API_KEY_FILE}" key_file_size)
    if(key_file_size GREATER 1024)
        message(FATAL_ERROR "The API key file must be at most 1024 bytes")
    endif()
    file(READ "${LIVE_BOUFFALO_API_KEY_FILE}" LIVE_BOUFFALO_API_KEY)
    string(STRIP "${LIVE_BOUFFALO_API_KEY}" LIVE_BOUFFALO_API_KEY)
    if(NOT LIVE_BOUFFALO_API_KEY MATCHES "^[A-Za-z0-9_-]+$")
        message(FATAL_ERROR "Expected a single API key in LIVE_BOUFFALO_API_KEY_FILE")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${LIVE_BOUFFALO_API_KEY_FILE}")
endif()
configure_file("${live_bouffalo_dir}/private.h.in" "${CMAKE_CURRENT_BINARY_DIR}/private.h" @ONLY)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
# Selecting a different PEM must change the build output even if that PEM is older.
get_filename_component(LIVE_BOUFFALO_CA_FILE "${LIVE_BOUFFALO_CA_FILE}" ABSOLUTE)
string(SHA256 ca_path_hash "${LIVE_BOUFFALO_CA_FILE}")
set(ca_bundle "${CMAKE_CURRENT_BINARY_DIR}/live_ca-${ca_path_hash}.der")
add_custom_command(OUTPUT "${ca_bundle}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/pack_ca.py"
        "${LIVE_BOUFFALO_CA_FILE}" "${ca_bundle}"
    DEPENDS "${CMAKE_CURRENT_LIST_DIR}/pack_ca.py" "${LIVE_BOUFFALO_CA_FILE}"
    VERBATIM)
configure_file("${live_bouffalo_dir}/trust_store.S.in" "${CMAKE_CURRENT_BINARY_DIR}/trust_store.S" @ONLY)
set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/trust_store.S"
    PROPERTIES OBJECT_DEPENDS "${ca_bundle}")

# Allow up to 4 KiB for fragmented DTLS ClientHello messages.
sdk_add_compile_definitions(-DCONFIG_DTLS_USE_ECDSA=1
    -DCONFIG_DTLS_CLIENT_HELLO_REASSEMBLY_SIZE=4096 -DCONFIG_PEER_NONBLOCKING_RX=1)
sdk_add_compile_definitions(-DCONFIG_LIBPEER_RTP_PACKET_INFO=1)
# lwip_heap.c places the heap in PSRAM. Wi-Fi TX buffers stay in WRAM.
sdk_add_compile_definitions(-DLWIP_HEAP_SIZE=262144 -DFHOST_BUFFER_COPY=1)
sdk_add_include_directories("${live_bouffalo_dir}" "${live_root}/components/live/include")
sdk_add_include_directories("${CMAKE_CURRENT_BINARY_DIR}")
target_sources(app PRIVATE
    "${live_bouffalo_dir}/live_bouffalo.c"
    "${live_bouffalo_dir}/audio.c"
    "${live_bouffalo_dir}/signaling.c"
    "${live_bouffalo_dir}/lwip_heap.c"
    "${live_root}/components/live/live.c"
    "${CMAKE_CURRENT_BINARY_DIR}/trust_store.S"
    "${ca_bundle}")

# GMF 已提供 esp_audio_codec 2.5.0，直接编译共享适配器，避免引入其他 S3 示例固定的 2.4.1。
set(adapter "${CMAKE_CURRENT_LIST_DIR}/../../../../components/live_esp32")
idf_component_register(SRCS "${adapter}/live_esp32.cpp" "${adapter}/https_transport.cpp"
    INCLUDE_DIRS "${adapter}/include"
    REQUIRES live live_peer esp_audio_codec esp_http_client mbedtls esp_timer tcp_transport)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Wno-missing-field-initializers)

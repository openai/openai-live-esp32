#pragma once
// Capture the same format string and arguments the firmware passes to ESP-IDF.
void capture_log(const char *tag, const char *format, ...);
#define ESP_LOGI(tag, ...) capture_log(tag, __VA_ARGS__)

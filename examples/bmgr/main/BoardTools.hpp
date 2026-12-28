#pragma once

#include "esp_err.h"
#include <cstddef>

namespace board {
// Called once after discovering the board and before Live starts.
const char *tools_json();
esp_err_t execute_tool(void *, const char *name, const char *arguments,
                       char *result, size_t capacity, bool (*cancelled)(void *),
                       void *context);
} // namespace board

#pragma once
#include "Settings.hpp"
#include "esp_err.h"

namespace board {
esp_err_t load_settings(Credentials &out);
esp_err_t save_credentials(const Credentials &data);
esp_err_t forget_credentials();
esp_err_t select_input(Input requested);
} // namespace board

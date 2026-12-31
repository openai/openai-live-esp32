#pragma once
#include "live_esp32.h"

namespace mz33 {
/** Initialize the 7014 UART and its process-lifetime audio queues once. */
void init_audio();
/** Attach the board's duplex PCM callbacks without taking over config.context.
 */
void configure_audio(live_esp32_config_t &config);
} // namespace mz33

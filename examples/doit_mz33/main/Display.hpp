#pragma once
#include "live_transcript.h"

namespace mz33 {
/** Initialize the JD9855 and LVGL on the application task. */
void init_display();

/** Call regularly on the same task, including while idle or reconnecting. */
void update_display(const char *status, const live_transcript_t &transcript);
} // namespace mz33

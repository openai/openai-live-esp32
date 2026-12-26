#pragma once
// The round example builds for two Waveshare boards with the same panel,
// touch controller and codecs but different pin assignments. Each project
// resolves exactly one BSP through its idf_component.yml; pick its header.
#if __has_include("bsp/esp32_s3_touch_amoled_1_75c.h")
#include "bsp/esp32_s3_touch_amoled_1_75c.h"
#define ROUND_BOARD_NAME "Waveshare AMOLED 1.75C"
// The codecs and microphones take A3V3 from AXP2101 ALDO1 on this board.
#define ROUND_CODEC_RAIL_ALDO1 1
#else
#include "bsp/esp32_s3_touch_amoled_1_75.h"
#define ROUND_BOARD_NAME "Waveshare AMOLED 1.75"
#endif

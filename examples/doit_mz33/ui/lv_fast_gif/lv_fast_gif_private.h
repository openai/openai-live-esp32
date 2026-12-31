/**
 * @file lv_fast_gif_private.h
 */

#ifndef LV_FAST_GIF_PRIVATE_H
#define LV_FAST_GIF_PRIVATE_H

#ifdef __cplusplus
extern "C" {
#endif

#ifdef SIMULATOR
#include "src/widgets/image/lv_image_private.h"
#else
#include "widgets/image/lv_image_private.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#endif

#include "lv_fast_gif.h"
#include "lv_fast_gifdec.h"

struct lv_fast_gif_t {
    lv_image_t img;
    lfg_GIF * gif;
    const void * src;
    lv_timer_t * timer;
    lv_image_dsc_t imgdsc;
    uint32_t last_call;
#ifndef SIMULATOR
    uint8_t *decoded_frames[2];
    uint8_t *retained_frame;
    uint32_t retained_frame_size;
    uint8_t *source_data;
    uint32_t source_size;
    uint32_t decoded_size;
    uint16_t current_delay_ms;
    uint16_t pending_delay_ms;
    volatile int display_idx;
    volatile int pending_idx;
    volatile uint8_t frame_ready;
    volatile uint8_t stop_decode;
    volatile uint8_t playback_finished;
    TaskHandle_t decode_task;
    SemaphoreHandle_t frame_lock;
    SemaphoreHandle_t pending_consumed_sem;
    SemaphoreHandle_t decode_exit_sem;
#endif
};

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /* LV_FAST_GIF_PRIVATE_H */

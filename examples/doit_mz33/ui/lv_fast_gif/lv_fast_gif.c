#ifndef SIMULATOR
#include "misc/lv_timer_private.h"
#include "misc/cache/lv_cache.h"
#include "core/lv_obj_class_private.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#else
#include "src/misc/lv_timer_private.h"
#include "src/misc/cache/lv_cache.h"
#include "src/core/lv_obj_class_private.h"
#endif

#include "lv_fast_gif_private.h"
#include <string.h>

#define MY_CLASS (&lv_fast_gif_class)

#ifndef SIMULATOR
static const char *TAG = "lv_fast_gif";
#endif

static void lv_fast_gif_constructor(const lv_obj_class_t * class_p, lv_obj_t * obj);
static void lv_fast_gif_destructor(const lv_obj_class_t * class_p, lv_obj_t * obj);
static void next_frame_task_cb(lv_timer_t * t);
static bool lv_fast_gif_can_consume(lv_obj_t * obj);
static lfg_GIF * lv_fast_gif_open_src(lv_fast_gif_t * gifobj, const void * src);
static void lv_fast_gif_close_core(lv_fast_gif_t * gifobj);

#ifndef SIMULATOR
static uint8_t * lv_fast_gif_load_file(const char * path, uint32_t * size_out);
static uint16_t lv_fast_gif_frame_delay_ms(const lfg_GIF * gif);
static bool lv_fast_gif_allocate_buffers(lv_fast_gif_t * gifobj);
static void lv_fast_gif_free_buffers(lv_fast_gif_t * gifobj);
static void lv_fast_gif_release_retained_frame(lv_fast_gif_t * gifobj);
static bool lv_fast_gif_capture_display_frame(lv_fast_gif_t * gifobj);
static bool lv_fast_gif_start_decode_task(lv_fast_gif_t * gifobj);
static bool lv_fast_gif_stop_decode_task(lv_fast_gif_t * gifobj);
static void lv_fast_gif_decode_task(void * arg);
#endif

const lv_obj_class_t lv_fast_gif_class = {
    .constructor_cb = lv_fast_gif_constructor,
    .destructor_cb = lv_fast_gif_destructor,
    .instance_size = sizeof(lv_fast_gif_t),
    .base_class = &lv_image_class,
};

lv_obj_t * lv_fast_gif_create(lv_obj_t * parent)
{
    lv_obj_t * obj = lv_obj_class_create_obj(MY_CLASS, parent);
    lv_obj_class_init_obj(obj);
    return obj;
}

void lv_fast_gif_set_src(lv_obj_t * obj, const void * src)
{
    lv_fast_gif_t * gifobj = (lv_fast_gif_t *) obj;
    lv_timer_pause(gifobj->timer);

#ifndef SIMULATOR
    if(src == NULL) {
        lv_fast_gif_release_retained_frame(gifobj);
    }
    else if(gifobj->gif != NULL) {
        /* Keep any existing retained frame alive until the new source is ready.
         * Releasing it first can make imgdsc.data dangle and corrupt the heap
         * when capture_display_frame memcpy() reads from it. */
        if(gifobj->retained_frame == NULL) {
            lv_fast_gif_capture_display_frame(gifobj);
        }
    }
#endif

    if(gifobj->gif != NULL) {
        lv_image_cache_drop(lv_image_get_src(obj));
        lv_fast_gif_close_core(gifobj);
        gifobj->imgdsc.data = NULL;
    }

    gifobj->src = src;

    if(src == NULL) {
        lv_image_set_src(obj, NULL);
        return;
    }

    gifobj->gif = lv_fast_gif_open_src(gifobj, src);

    if(gifobj->gif == NULL) {
        LV_LOG_WARN("Couldn't load the source");
        return;
    }

#ifndef SIMULATOR
    gifobj->decoded_size = (uint32_t)gifobj->gif->width * (uint32_t)gifobj->gif->height * 2U;
    bool alloc_ok = gifobj->decoded_size != 0 && lv_fast_gif_allocate_buffers(gifobj);
    bool task_ok = alloc_ok && lv_fast_gif_start_decode_task(gifobj);

    if(!alloc_ok || !task_ok) {
        lv_fast_gif_close_core(gifobj);
        LV_LOG_WARN("Couldn't initialize async gif decoding");
        return;
    }

    gifobj->imgdsc.data = gifobj->retained_frame ? gifobj->retained_frame : gifobj->decoded_frames[0];
#else
    gifobj->imgdsc.data = gifobj->gif->canvas;
#endif
    gifobj->imgdsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    gifobj->imgdsc.header.flags = LV_IMAGE_FLAGS_MODIFIABLE;
    gifobj->imgdsc.header.cf = LV_COLOR_FORMAT_RGB565;
    gifobj->imgdsc.header.h = gifobj->gif->height;
    gifobj->imgdsc.header.w = gifobj->gif->width;
    gifobj->imgdsc.header.stride = gifobj->gif->width * 2;
    gifobj->imgdsc.data_size = gifobj->decoded_size;

    gifobj->last_call = lv_tick_get();
    lv_image_set_src(obj, &gifobj->imgdsc);
    lv_timer_resume(gifobj->timer);
    lv_timer_reset(gifobj->timer);
    next_frame_task_cb(gifobj->timer);
}

void lv_fast_gif_restart(lv_obj_t * obj)
{
    lv_fast_gif_t * gifobj = (lv_fast_gif_t *) obj;
    if(gifobj->src == NULL) {
        LV_LOG_WARN("Gif resource not loaded correctly");
        return;
    }

    lv_fast_gif_set_src(obj, gifobj->src);
}

void lv_fast_gif_pause(lv_obj_t * obj)
{
    lv_fast_gif_t * gifobj = (lv_fast_gif_t *) obj;
    lv_timer_pause(gifobj->timer);
}

void lv_fast_gif_resume(lv_obj_t * obj)
{
    lv_fast_gif_t * gifobj = (lv_fast_gif_t *) obj;
    if(gifobj->gif == NULL) {
        LV_LOG_WARN("Gif resource not loaded correctly");
        return;
    }

    lv_timer_resume(gifobj->timer);
}

bool lv_fast_gif_is_loaded(lv_obj_t * obj)
{
    lv_fast_gif_t * gifobj = (lv_fast_gif_t *) obj;
    return gifobj->gif != NULL;
}

int32_t lv_fast_gif_get_loop_count(lv_obj_t * obj)
{
    lv_fast_gif_t * gifobj = (lv_fast_gif_t *) obj;
    if(gifobj->gif == NULL) {
        return -1;
    }
    return gifobj->gif->loop_count;
}

void lv_fast_gif_set_loop_count(lv_obj_t * obj, int32_t count)
{
    lv_fast_gif_t * gifobj = (lv_fast_gif_t *) obj;
    if(gifobj->gif == NULL) {
        LV_LOG_WARN("Gif resource not loaded correctly");
        return;
    }
    gifobj->gif->loop_count = count;
}

static void lv_fast_gif_constructor(const lv_obj_class_t * class_p, lv_obj_t * obj)
{
    LV_UNUSED(class_p);
    lv_fast_gif_t * gifobj = (lv_fast_gif_t *) obj;
    gifobj->gif = NULL;
    gifobj->src = NULL;
    gifobj->timer = lv_timer_create(next_frame_task_cb, 10, obj);
    lv_timer_pause(gifobj->timer);
#ifndef SIMULATOR
    gifobj->decoded_frames[0] = NULL;
    gifobj->decoded_frames[1] = NULL;
    gifobj->retained_frame = NULL;
    gifobj->retained_frame_size = 0;
    gifobj->source_data = NULL;
    gifobj->source_size = 0;
    gifobj->decoded_size = 0;
    gifobj->current_delay_ms = 10;
    gifobj->pending_delay_ms = 10;
    gifobj->display_idx = -1;
    gifobj->pending_idx = -1;
    gifobj->frame_ready = 0;
    gifobj->stop_decode = 0;
    gifobj->playback_finished = 0;
    gifobj->decode_task = NULL;
    gifobj->frame_lock = NULL;
    gifobj->pending_consumed_sem = NULL;
    gifobj->decode_exit_sem = NULL;
#endif
}

static void lv_fast_gif_destructor(const lv_obj_class_t * class_p, lv_obj_t * obj)
{
    LV_UNUSED(class_p);
    lv_fast_gif_t * gifobj = (lv_fast_gif_t *) obj;
    lv_image_cache_drop(lv_image_get_src(obj));
    lv_fast_gif_close_core(gifobj);
#ifndef SIMULATOR
    lv_fast_gif_release_retained_frame(gifobj);
#endif
    lv_timer_delete(gifobj->timer);
}

static bool lv_fast_gif_can_consume(lv_obj_t * obj)
{
    if(obj == NULL || !lv_obj_is_valid(obj)) {
        return false;
    }

    lv_obj_t * screen = lv_obj_get_screen(obj);
    if(screen == NULL || screen != lv_screen_active()) {
        return false;
    }

    for(lv_obj_t * cur = obj; cur != NULL; cur = lv_obj_get_parent(cur)) {
        if(lv_obj_has_flag(cur, LV_OBJ_FLAG_HIDDEN)) {
            return false;
        }
    }

    return true;
}

static void next_frame_task_cb(lv_timer_t * t)
{
    lv_obj_t * obj = t->user_data;
    lv_fast_gif_t * gifobj = (lv_fast_gif_t *) obj;
    uint32_t elaps;
    SemaphoreHandle_t frame_lock;
#ifdef SIMULATOR
    int has_next;
#endif

    if(gifobj->gif == NULL) {
        lv_timer_pause(t);
        return;
    }

#ifndef SIMULATOR
    elaps = lv_tick_elaps(gifobj->last_call);
    bool notify_ready = false;
    if(gifobj->display_idx >= 0 && elaps < gifobj->current_delay_ms) {
        return;
    }

    if(!lv_fast_gif_can_consume(obj)) {
        return;
    }

    frame_lock = gifobj->frame_lock;
    if(frame_lock && xSemaphoreTake(frame_lock, 0) == pdTRUE) {
        if(gifobj->frame_ready && gifobj->pending_idx >= 0) {
            int old_display_idx = gifobj->display_idx;
            gifobj->last_call = lv_tick_get();
            gifobj->display_idx = gifobj->pending_idx;
            gifobj->pending_idx = -1;
            gifobj->frame_ready = 0;
            gifobj->current_delay_ms = gifobj->pending_delay_ms ? gifobj->pending_delay_ms : 10;
            gifobj->imgdsc.data = gifobj->decoded_frames[gifobj->display_idx];
            gifobj->imgdsc.data_size = gifobj->decoded_size;
            lv_fast_gif_release_retained_frame(gifobj);
            ESP_LOGD(TAG, "buffer switch %d -> %d, delay=%u ms",
                     old_display_idx,
                     gifobj->display_idx,
                     (unsigned)gifobj->current_delay_ms);

            if(gifobj->pending_consumed_sem) {
                xSemaphoreGive(gifobj->pending_consumed_sem);
            }
            lv_obj_invalidate(obj);
        }
        else if(gifobj->playback_finished) {
            notify_ready = true;
        }
        xSemaphoreGive(frame_lock);
    }
    if(notify_ready) {
        lv_timer_pause(t);
        lv_result_t res = lv_obj_send_event(obj, LV_EVENT_READY, NULL);
        if(res != LV_RESULT_OK) {
            return;
        }
    }
    return;
#else
    elaps = lv_tick_elaps(gifobj->last_call);
    if(elaps < gifobj->gif->gce.delay * 10U) {
        return;
    }

    gifobj->last_call = lv_tick_get();
    has_next = lfg_get_frame(gifobj->gif);
    if(has_next == 0) {
        lv_result_t res = lv_obj_send_event(obj, LV_EVENT_READY, NULL);
        lv_timer_pause(t);
        if(res != LV_RESULT_OK) {
            return;
        }
    }

    lfg_render_frame(gifobj->gif, (uint8_t *)gifobj->imgdsc.data);
    lv_obj_invalidate(obj);
#endif
}

static lfg_GIF * lv_fast_gif_open_src(lv_fast_gif_t * gifobj, const void * src)
{
    lfg_GIF * gif = NULL;

    if(src == NULL) {
        return NULL;
    }

    if(lv_image_src_get_type(src) == LV_IMAGE_SRC_VARIABLE) {
        const lv_image_dsc_t * img_dsc = src;
        gif = lfg_open_gif_data_len(img_dsc->data, img_dsc->data_size);
        return gif;
    }
    if(lv_image_src_get_type(src) == LV_IMAGE_SRC_FILE) {
        uint32_t source_size = 0;
        uint8_t * source_data = lv_fast_gif_load_file(src, &source_size);
        if(source_data == NULL) {
            return NULL;
        }

        gifobj->source_data = source_data;
        gifobj->source_size = source_size;
        gif = lfg_open_gif_data_len(source_data, source_size);
        return gif;
    }

    return NULL;
}

static void lv_fast_gif_close_core(lv_fast_gif_t * gifobj)
{
    if(gifobj == NULL) {
        return;
    }

#ifndef SIMULATOR
    bool task_stopped = lv_fast_gif_stop_decode_task(gifobj);
    if(!task_stopped) {
        ESP_LOGW(TAG, "decode task did not exit cooperatively, skip releasing gif core");
        return;
    }
    if(gifobj->decode_exit_sem) {
        vSemaphoreDelete(gifobj->decode_exit_sem);
        gifobj->decode_exit_sem = NULL;
    }
    if(gifobj->pending_consumed_sem) {
        vSemaphoreDelete(gifobj->pending_consumed_sem);
        gifobj->pending_consumed_sem = NULL;
    }
    if(gifobj->frame_lock) {
        vSemaphoreDelete(gifobj->frame_lock);
        gifobj->frame_lock = NULL;
    }
    lv_fast_gif_free_buffers(gifobj);
    gifobj->decoded_size = 0;
    gifobj->current_delay_ms = 10;
    gifobj->pending_delay_ms = 10;
    gifobj->display_idx = -1;
    gifobj->pending_idx = -1;
    gifobj->frame_ready = 0;
    gifobj->stop_decode = 0;
    gifobj->playback_finished = 0;
#endif

    if(gifobj->gif) {
        lfg_close_gif(gifobj->gif);
        gifobj->gif = NULL;
    }
    if(gifobj->source_data) {
        heap_caps_free(gifobj->source_data);
        gifobj->source_data = NULL;
    }
    gifobj->source_size = 0;
    gifobj->imgdsc.data = NULL;
}

#ifndef SIMULATOR
static uint8_t * lv_fast_gif_load_file(const char * path, uint32_t * size_out)
{
    lv_fs_file_t file;
    uint8_t * data = NULL;
    uint32_t size = 0;
    uint32_t bytes_read = 0;

    if(size_out) {
        *size_out = 0;
    }

    if(path == NULL) {
        return NULL;
    }

    if(lv_fs_open(&file, path, LV_FS_MODE_RD) != LV_FS_RES_OK) {
        ESP_LOGW(TAG, "open gif file failed: %s", path);
        return NULL;
    }

    if(lv_fs_seek(&file, 0, LV_FS_SEEK_END) != LV_FS_RES_OK ||
       lv_fs_tell(&file, &size) != LV_FS_RES_OK ||
       lv_fs_seek(&file, 0, LV_FS_SEEK_SET) != LV_FS_RES_OK) {
        ESP_LOGW(TAG, "seek gif file failed: %s", path);
        lv_fs_close(&file);
        return NULL;
    }

    if(size == 0) {
        lv_fs_close(&file);
        return NULL;
    }

    data = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if(data == NULL) {
        data = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if(data == NULL) {
        ESP_LOGW(TAG, "alloc gif source buffer failed: %u", (unsigned)size);
        lv_fs_close(&file);
        return NULL;
    }

    if(lv_fs_read(&file, data, size, &bytes_read) != LV_FS_RES_OK || bytes_read != size) {
        ESP_LOGW(TAG, "read gif file failed: %s, size=%u, read=%u", path, (unsigned)size, (unsigned)bytes_read);
        heap_caps_free(data);
        lv_fs_close(&file);
        return NULL;
    }

    lv_fs_close(&file);
    if(size_out) {
        *size_out = size;
    }
    return data;
}

static uint16_t lv_fast_gif_frame_delay_ms(const lfg_GIF * gif)
{
    uint16_t delay_ms = gif ? (uint16_t)(gif->gce.delay * 10U) : 0;
    return delay_ms ? delay_ms : 10;
}

static bool lv_fast_gif_allocate_buffers(lv_fast_gif_t * gifobj)
{
    gifobj->decoded_frames[0] = heap_caps_malloc(gifobj->decoded_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    gifobj->decoded_frames[1] = heap_caps_malloc(gifobj->decoded_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    if(!gifobj->decoded_frames[0] || !gifobj->decoded_frames[1]) {
        lv_fast_gif_free_buffers(gifobj);
        return false;
    }

    memset(gifobj->decoded_frames[0], 0, gifobj->decoded_size);
    memset(gifobj->decoded_frames[1], 0, gifobj->decoded_size);

    return true;
}

static void lv_fast_gif_free_buffers(lv_fast_gif_t * gifobj)
{
    if(gifobj->decoded_frames[0]) {
        heap_caps_free(gifobj->decoded_frames[0]);
        gifobj->decoded_frames[0] = NULL;
    }
    if(gifobj->decoded_frames[1]) {
        heap_caps_free(gifobj->decoded_frames[1]);
        gifobj->decoded_frames[1] = NULL;
    }
}

static void lv_fast_gif_release_retained_frame(lv_fast_gif_t * gifobj)
{
    if(gifobj == NULL || gifobj->retained_frame == NULL) {
        return;
    }

    heap_caps_free(gifobj->retained_frame);
    gifobj->retained_frame = NULL;
    gifobj->retained_frame_size = 0;
}

static bool lv_fast_gif_capture_display_frame(lv_fast_gif_t * gifobj)
{
    uint8_t * frame = NULL;
    uint32_t frame_size = 0;

    if(gifobj == NULL || gifobj->imgdsc.data == NULL || gifobj->decoded_size == 0) {
        return false;
    }

    frame_size = gifobj->decoded_size;
    frame = heap_caps_malloc(frame_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(frame == NULL) {
        frame = heap_caps_malloc(frame_size, MALLOC_CAP_8BIT);
    }
    if(frame == NULL) {
        return false;
    }

    memcpy(frame, gifobj->imgdsc.data, frame_size);
    gifobj->retained_frame = frame;
    gifobj->retained_frame_size = frame_size;

    return true;
}

static bool lv_fast_gif_start_decode_task(lv_fast_gif_t * gifobj)
{
    gifobj->stop_decode = 0;
    gifobj->display_idx = -1;
    gifobj->pending_idx = -1;
    gifobj->frame_ready = 0;
    gifobj->playback_finished = 0;
    gifobj->current_delay_ms = 10;
    gifobj->pending_delay_ms = 10;
    gifobj->frame_lock = xSemaphoreCreateMutex();
    if(gifobj->frame_lock == NULL) {
        return false;
    }

    gifobj->pending_consumed_sem = xSemaphoreCreateCounting(1, 0);
    if(gifobj->pending_consumed_sem == NULL) {
        vSemaphoreDelete(gifobj->frame_lock);
        gifobj->frame_lock = NULL;
        return false;
    }

    gifobj->decode_exit_sem = xSemaphoreCreateBinary();
    if(gifobj->decode_exit_sem == NULL) {
        vSemaphoreDelete(gifobj->pending_consumed_sem);
        vSemaphoreDelete(gifobj->frame_lock);
        gifobj->pending_consumed_sem = NULL;
        gifobj->frame_lock = NULL;
        return false;
    }

    if(xTaskCreatePinnedToCore(lv_fast_gif_decode_task, "gif_dec", 8192, gifobj, 4, &gifobj->decode_task, 0) != pdPASS) {
        vSemaphoreDelete(gifobj->decode_exit_sem);
        vSemaphoreDelete(gifobj->pending_consumed_sem);
        vSemaphoreDelete(gifobj->frame_lock);
        gifobj->decode_exit_sem = NULL;
        gifobj->pending_consumed_sem = NULL;
        gifobj->frame_lock = NULL;
        gifobj->decode_task = NULL;
        return false;
    }

    xSemaphoreGive(gifobj->pending_consumed_sem);
    return true;
}

static bool lv_fast_gif_stop_decode_task(lv_fast_gif_t * gifobj)
{
    if(gifobj == NULL || gifobj->decode_task == NULL) {
        return true;
    }

    gifobj->stop_decode = 1;
    if(gifobj->pending_consumed_sem) {
        xSemaphoreGive(gifobj->pending_consumed_sem);
    }
    if(gifobj->decode_exit_sem) {
        if(xSemaphoreTake(gifobj->decode_exit_sem, pdMS_TO_TICKS(5000)) == pdTRUE) {
            gifobj->decode_task = NULL;
            return true;
        }
    }

    /* The decode task did not exit in time.  Force-deleting it with
     * vTaskDelete() is unsafe — if it is inside a heap operation the
     * heap metadata will be corrupted.  Accept the resource leak
     * instead; it is the lesser evil compared to a crash. */
    ESP_LOGE(TAG, "decode task exit timeout, resources leaked to avoid crash");
    gifobj->decode_task = NULL;
    return false;
}

#define GIF_LOCK_TIMEOUT_MS 500

static inline bool gif_take_frame_lock(lv_fast_gif_t * gifobj)
{
    SemaphoreHandle_t lock = gifobj->frame_lock;
    if(lock == NULL) return false;
    while(xSemaphoreTake(lock, pdMS_TO_TICKS(GIF_LOCK_TIMEOUT_MS)) != pdTRUE) {
        if(gifobj->stop_decode) return false;
    }
    return true;
}

static void lv_fast_gif_decode_task(void * arg)
{
    lv_fast_gif_t * gifobj = (lv_fast_gif_t *)arg;
    /* Cache the exit semaphore handle before entering the loop.
     * After signaling it, the main thread may immediately free gifobj,
     * so we must not access gifobj after the signal. */
    SemaphoreHandle_t exit_sem = gifobj->decode_exit_sem;

    while(1) {
        SemaphoreHandle_t pending_sem = gifobj->pending_consumed_sem;
        if(pending_sem == NULL || xSemaphoreTake(pending_sem, portMAX_DELAY) != pdTRUE) {
            break;
        }
        if(gifobj->stop_decode) {
            break;
        }

        int decode_slot = -1;
        if(!gif_take_frame_lock(gifobj)) {
            break;
        }
        int display_idx = gifobj->display_idx;
        int pending_idx = gifobj->pending_idx;
        for(int i = 0; i < 2; i++) {
            if(i != display_idx && i != pending_idx) {
                decode_slot = i;
                break;
            }
        }
        xSemaphoreGive(gifobj->frame_lock);

        if(decode_slot < 0) {
            if(gifobj->pending_consumed_sem) {
                xSemaphoreGive(gifobj->pending_consumed_sem);
            }
            vTaskDelay(pdMS_TO_TICKS(1));
            continue;
        }

        const uint8_t * prev_canvas = NULL;
        if(!gif_take_frame_lock(gifobj)) {
            break;
        }
        if(gifobj->display_idx >= 0) {
            prev_canvas = gifobj->decoded_frames[gifobj->display_idx];
        }
        xSemaphoreGive(gifobj->frame_lock);

        int ret = lfg_get_frame_into(gifobj->gif, prev_canvas, gifobj->decoded_frames[decode_slot]);
        if(gifobj->stop_decode || gifobj->frame_lock == NULL) {
            break;
        }
        if(ret == 1) {
            if(!gif_take_frame_lock(gifobj)) {
                break;
            }
            gifobj->pending_idx = decode_slot;
            gifobj->pending_delay_ms = lv_fast_gif_frame_delay_ms(gifobj->gif);
            gifobj->frame_ready = 1;
            gifobj->playback_finished = 0;
            xSemaphoreGive(gifobj->frame_lock);
        }
        else {
            if(!gif_take_frame_lock(gifobj)) {
                break;
            }
            gifobj->playback_finished = 1;
            xSemaphoreGive(gifobj->frame_lock);
            if(ret < 0) {
                ESP_LOGW(TAG, "gif decode failed");
            }
        }
    }

    /* Signal exit LAST. Do NOT access gifobj after this point —
     * the main thread may free all resources as soon as it sees the signal. */
    if(exit_sem) {
        xSemaphoreGive(exit_sem);
    }
    vTaskDelete(NULL);
}
#endif

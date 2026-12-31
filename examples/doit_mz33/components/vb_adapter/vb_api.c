#include "vb_api.h"
#include "vb_cmd.h"
#include "vb_protocol.h"
#include "vb_adapter.h"
#include "vb_event.h"
#include "esp_log.h"
#include "vb_adapter.h"
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "time.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define TAG "vb_api"

#define VB_MUSIC_CACHE_MAX_BYTES     (1024 * 1024)
#define VB_MUSIC_CACHE_CHUNK_SIZE    4096
#define VB_MUSIC_CACHE_BATCH_SIZE    100
#define VB_MUSIC_CACHE_RETRY_LIMIT   3
#define VB_MUSIC_CACHE_QUEUE_LEN     8
#define VB_MUSIC_CACHE_FETCH_TIMEOUT_MS 1000
#define VB_MUSIC_CACHE_TASK_STACK    6144

typedef struct vb_music_cache_chunk {
    char *data;
    uint32_t capacity;
    uint32_t used;
    struct vb_music_cache_chunk *next;
} vb_music_cache_chunk_t;

typedef struct {
    const char *name_ptr;
    uint16_t name_len;
    uint8_t present;
} vb_music_cache_entry_t;

typedef enum {
    VB_MUSIC_JOB_REFRESH = 0,
    VB_MUSIC_JOB_QUERY,
    VB_MUSIC_JOB_SD_IN,
    VB_MUSIC_JOB_SD_OUT,
} vb_music_job_type_t;

typedef struct {
    vb_music_job_type_t type;
    uint32_t index;
    uint32_t count;
    vb_music_list_cb_t cb;
    SemaphoreHandle_t done_sem;
    int *result_out;
} vb_music_job_t;

typedef struct {
    SemaphoreHandle_t lock;
    QueueHandle_t queue;
    TaskHandle_t task;
    vb_music_cache_entry_t *entries;
    uint8_t *retry_counts;
    vb_music_cache_chunk_t *chunk_head;
    vb_music_cache_chunk_t *chunk_tail;
    uint32_t total;
    uint32_t cached_count;
    uint32_t bytes_used;
    uint32_t capacity_used;
    uint8_t valid;
    uint8_t complete;
    uint8_t full;
    uint8_t sd_inserted;
} vb_music_cache_state_t;

static vb_music_cache_state_t s_music_cache = {
    .sd_inserted = 0,
};
static volatile vb_music_mode_t s_music_mode_cache = VB_MUSIC_MODE_BT;

static void vb_music_cache_task(void *arg);
static void vb_music_cache_reset_locked(void);
static bool vb_music_cache_ensure_metadata_locked(uint32_t total);
static bool vb_music_cache_ensure_chunk_capacity_locked(uint32_t required_bytes);
static bool vb_music_cache_store_entry_locked(uint32_t index, const vb_music_name_t *name);
static void vb_music_cache_recompute_complete_locked(void);
static void vb_music_cache_reset_retries_locked(uint32_t start, uint32_t count);
static bool vb_music_cache_find_missing_locked(uint32_t start, uint32_t count, uint32_t *missing_start, uint32_t *missing_count);
static bool vb_music_cache_range_ready_locked(uint32_t start, uint32_t count);
static uint32_t vb_music_cache_build_contiguous_locked(uint32_t start, uint32_t count, vb_music_name_t *names, uint32_t max_names);
static int vb_music_cache_fetch_batch(uint32_t index, uint32_t count);
static void vb_music_cache_sync_sd_inserted(void);
static int vb_music_cache_ensure_range(uint32_t start, uint32_t count, bool full_scan);
static void vb_music_cache_deliver(uint32_t index, uint32_t count, vb_music_list_cb_t cb);
static void vb_music_cache_notify_job(vb_music_job_t *job, int result);
static bool vb_music_cache_snapshot_contiguous_locked(uint32_t start, uint32_t count, vb_music_name_t *names, char **storage_out, uint32_t *actual_out, uint32_t *total_out);
static uint32_t vb_music_cache_snapshot_page_locked(uint32_t offset, uint32_t limit, uint32_t *indices, vb_music_name_t *names, char **storage_out);

static bool _check_is_wake_word(char *word){
    char *wake_word = vb_adapter_get_wake_word();
    if (word == NULL || wake_word == NULL)
    {
        return false;
    }
    return true;

}

static void vb_music_cache_notify_job(vb_music_job_t *job, int result)
{
    if (job == NULL) {
        return;
    }
    if (job->result_out != NULL) {
        *job->result_out = result;
    }
    if (job->done_sem != NULL) {
        xSemaphoreGive(job->done_sem);
    }
}

static void vb_music_cache_reset_locked(void)
{
    vb_music_cache_chunk_t *chunk = s_music_cache.chunk_head;
    while (chunk != NULL) {
        vb_music_cache_chunk_t *next = chunk->next;
        if (chunk->data != NULL) {
            free(chunk->data);
        }
        free(chunk);
        chunk = next;
    }

    free(s_music_cache.entries);
    free(s_music_cache.retry_counts);

    s_music_cache.entries = NULL;
    s_music_cache.retry_counts = NULL;
    s_music_cache.chunk_head = NULL;
    s_music_cache.chunk_tail = NULL;
    s_music_cache.total = 0;
    s_music_cache.cached_count = 0;
    s_music_cache.bytes_used = 0;
    s_music_cache.capacity_used = 0;
    s_music_cache.valid = 0;
    s_music_cache.complete = 0;
    s_music_cache.full = 0;
}

static bool vb_music_cache_ensure_metadata_locked(uint32_t total)
{
    if (s_music_cache.entries != NULL && s_music_cache.total != total) {
        vb_music_cache_reset_locked();
    }

    if (s_music_cache.entries == NULL) {
        s_music_cache.entries = calloc(total > 0 ? total : 1, sizeof(vb_music_cache_entry_t));
        s_music_cache.retry_counts = calloc(total > 0 ? total : 1, sizeof(uint8_t));
        if (s_music_cache.entries == NULL || s_music_cache.retry_counts == NULL) {
            free(s_music_cache.entries);
            free(s_music_cache.retry_counts);
            s_music_cache.entries = NULL;
            s_music_cache.retry_counts = NULL;
            ESP_LOGE(TAG, "Failed to allocate music cache metadata");
            return false;
        }
        s_music_cache.total = total;
        if (total == 0) {
            s_music_cache.valid = 1;
            s_music_cache.complete = 1;
        }
    }

    return true;
}

static bool vb_music_cache_ensure_chunk_capacity_locked(uint32_t required_bytes)
{
    if (required_bytes == 0) {
        return true;
    }

    if (s_music_cache.chunk_tail != NULL &&
        s_music_cache.chunk_tail->used + required_bytes <= s_music_cache.chunk_tail->capacity) {
        return true;
    }

    if (s_music_cache.capacity_used >= VB_MUSIC_CACHE_MAX_BYTES) {
        s_music_cache.full = 1;
        return false;
    }

    uint32_t remaining = VB_MUSIC_CACHE_MAX_BYTES - s_music_cache.capacity_used;
    if (remaining < required_bytes) {
        s_music_cache.full = 1;
        return false;
    }

    uint32_t alloc_size = VB_MUSIC_CACHE_CHUNK_SIZE;
    if (alloc_size < required_bytes) {
        alloc_size = ((required_bytes + VB_MUSIC_CACHE_CHUNK_SIZE - 1U) / VB_MUSIC_CACHE_CHUNK_SIZE) * VB_MUSIC_CACHE_CHUNK_SIZE;
    }
    if (alloc_size > remaining) {
        alloc_size = remaining;
    }

    vb_music_cache_chunk_t *chunk = calloc(1, sizeof(vb_music_cache_chunk_t));
    if (chunk == NULL) {
        s_music_cache.full = 1;
        return false;
    }
    chunk->data = heap_caps_malloc(alloc_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (chunk->data == NULL) {
        free(chunk);
        s_music_cache.full = 1;
        ESP_LOGE(TAG, "Failed to allocate %lu bytes in PSRAM", alloc_size);
        return false;
    }
    chunk->capacity = alloc_size;

    if (s_music_cache.chunk_tail != NULL) {
        s_music_cache.chunk_tail->next = chunk;
    } else {
        s_music_cache.chunk_head = chunk;
    }
    s_music_cache.chunk_tail = chunk;
    s_music_cache.capacity_used += alloc_size;
    return true;
}

static bool vb_music_cache_store_entry_locked(uint32_t index, const vb_music_name_t *name)
{
    if (index >= s_music_cache.total || name == NULL) {
        return false;
    }

    vb_music_cache_entry_t *entry = &s_music_cache.entries[index];
    if (entry->present) {
        return true;
    }

    if (name->len > 0) {
        if (!vb_music_cache_ensure_chunk_capacity_locked(name->len)) {
            return false;
        }
        memcpy(s_music_cache.chunk_tail->data + s_music_cache.chunk_tail->used, name->data, name->len);
        entry->name_ptr = s_music_cache.chunk_tail->data + s_music_cache.chunk_tail->used;
        entry->name_len = name->len;
        s_music_cache.chunk_tail->used += name->len;
        s_music_cache.bytes_used += name->len;
    } else {
        entry->name_ptr = "";
        entry->name_len = 0;
    }

    entry->present = 1;
    s_music_cache.cached_count++;
    s_music_cache.valid = 1;
    return true;
}

static void vb_music_cache_recompute_complete_locked(void)
{
    if (s_music_cache.entries == NULL) {
        s_music_cache.complete = s_music_cache.valid;
        return;
    }

    s_music_cache.complete = 1;
    for (uint32_t i = 0; i < s_music_cache.total; ++i) {
        if (!s_music_cache.entries[i].present) {
            s_music_cache.complete = 0;
            return;
        }
    }
}

static void vb_music_cache_reset_retries_locked(uint32_t start, uint32_t count)
{
    if (s_music_cache.retry_counts == NULL) {
        return;
    }

    uint32_t end = start + count;
    if (end > s_music_cache.total) {
        end = s_music_cache.total;
    }

    for (uint32_t i = start; i < end; ++i) {
        if (!s_music_cache.entries[i].present) {
            s_music_cache.retry_counts[i] = 0;
        }
    }
}

static bool vb_music_cache_find_missing_locked(uint32_t start, uint32_t count, uint32_t *missing_start, uint32_t *missing_count)
{
    if (s_music_cache.entries == NULL || missing_start == NULL || missing_count == NULL) {
        return false;
    }

    uint32_t end = s_music_cache.total;
    if (count > 0 && start + count < end) {
        end = start + count;
    }

    for (uint32_t i = start; i < end; ++i) {
        if (!s_music_cache.entries[i].present && s_music_cache.retry_counts[i] < VB_MUSIC_CACHE_RETRY_LIMIT) {
            uint32_t req_end = i;
            while (req_end < end &&
                   !s_music_cache.entries[req_end].present &&
                   s_music_cache.retry_counts[req_end] < VB_MUSIC_CACHE_RETRY_LIMIT &&
                   (req_end - i) < VB_MUSIC_CACHE_BATCH_SIZE) {
                ++req_end;
            }
            *missing_start = i;
            *missing_count = req_end - i;
            return *missing_count > 0;
        }
    }

    return false;
}

static bool vb_music_cache_range_ready_locked(uint32_t start, uint32_t count)
{
    if (s_music_cache.entries == NULL) {
        return false;
    }

    if (start >= s_music_cache.total) {
        return true;
    }

    uint32_t end = start + count;
    if (end > s_music_cache.total) {
        end = s_music_cache.total;
    }

    for (uint32_t i = start; i < end; ++i) {
        if (!s_music_cache.entries[i].present) {
            return false;
        }
    }
    return true;
}

static uint32_t vb_music_cache_build_contiguous_locked(uint32_t start, uint32_t count, vb_music_name_t *names, uint32_t max_names)
{
    if (s_music_cache.entries == NULL || names == NULL || max_names == 0 || start >= s_music_cache.total) {
        return 0;
    }

    uint32_t end = start + count;
    if (end > s_music_cache.total) {
        end = s_music_cache.total;
    }

    uint32_t out = 0;
    for (uint32_t i = start; i < end && out < max_names; ++i) {
        if (!s_music_cache.entries[i].present) {
            break;
        }
        names[out].data = s_music_cache.entries[i].name_ptr;
        names[out].len = s_music_cache.entries[i].name_len;
        out++;
    }
    return out;
}

static bool vb_music_cache_snapshot_contiguous_locked(uint32_t start, uint32_t count, vb_music_name_t *names, char **storage_out, uint32_t *actual_out, uint32_t *total_out)
{
    if (storage_out == NULL || actual_out == NULL || total_out == NULL) {
        return false;
    }

    *storage_out = NULL;
    *actual_out = 0;
    *total_out = s_music_cache.total;

    if (count == 0) {
        return true;
    }

    uint32_t actual = vb_music_cache_build_contiguous_locked(start, count, names, count);
    *actual_out = actual;
    if (actual == 0) {
        return true;
    }

    size_t total_bytes = 0;
    for (uint32_t i = 0; i < actual; ++i) {
        total_bytes += names[i].len;
    }

    char *storage = malloc(total_bytes > 0 ? total_bytes : 1);
    if (storage == NULL) {
        return false;
    }

    char *cursor = storage;
    for (uint32_t i = 0; i < actual; ++i) {
        if (names[i].len > 0) {
            memcpy(cursor, names[i].data, names[i].len);
        }
        names[i].data = cursor;
        cursor += names[i].len;
    }

    *storage_out = storage;
    return true;
}

static uint32_t vb_music_cache_snapshot_page_locked(uint32_t offset, uint32_t limit, uint32_t *indices, vb_music_name_t *names, char **storage_out)
{
    if (indices == NULL || names == NULL || storage_out == NULL || limit == 0) {
        return 0;
    }

    *storage_out = NULL;

    uint32_t produced = 0;
    uint32_t skipped = 0;
    size_t total_bytes = 0;
    for (uint32_t i = 0; i < s_music_cache.total && produced < limit; ++i) {
        if (!s_music_cache.entries[i].present) {
            continue;
        }
        if (skipped < offset) {
            skipped++;
            continue;
        }

        indices[produced] = i;
        names[produced].data = s_music_cache.entries[i].name_ptr;
        names[produced].len = s_music_cache.entries[i].name_len;
        total_bytes += names[produced].len;
        produced++;
    }

    if (produced == 0) {
        return 0;
    }

    char *storage = malloc(total_bytes > 0 ? total_bytes : 1);
    if (storage == NULL) {
        return 0;
    }

    char *cursor = storage;
    for (uint32_t i = 0; i < produced; ++i) {
        if (names[i].len > 0) {
            memcpy(cursor, names[i].data, names[i].len);
        }
        names[i].data = cursor;
        cursor += names[i].len;
    }

    *storage_out = storage;
    return produced;
}

static int vb_music_cache_fetch_batch(uint32_t index, uint32_t count)
{
    uint32_t pack[2] = {index, count};
    uint8_t *recv_buf = NULL;
    uint16_t recv_len = 0;
    int ret = vb_protocol_send_block(VB_CMD_GET_MUSIC_LIST, (uint8_t*)pack, sizeof(pack), &recv_buf, &recv_len, VB_MUSIC_CACHE_FETCH_TIMEOUT_MS);
    if (ret < 0 || recv_buf == NULL || recv_len < 12) {
        if (recv_buf != NULL) {
            free(recv_buf);
        }
        return -1;
    }

    uint32_t total = *((uint32_t*)recv_buf);
    uint32_t resp_index = *((uint32_t*)(recv_buf + 4));
    uint32_t resp_count = *((uint32_t*)(recv_buf + 8));
    uint8_t *p = recv_buf + 12;
    uint32_t parsed_count = 0;

    xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
    if (!vb_music_cache_ensure_metadata_locked(total)) {
        xSemaphoreGive(s_music_cache.lock);
        free(recv_buf);
        return -1;
    }
    xSemaphoreGive(s_music_cache.lock);

    if (resp_count > VB_MUSIC_CACHE_BATCH_SIZE) {
        resp_count = VB_MUSIC_CACHE_BATCH_SIZE;
    }

    for (uint32_t i = 0; i < resp_count; ++i) {

        if (p >= recv_buf + recv_len) {
            break;
        }
        uint8_t name_len = p[0];
        if ((size_t)(recv_buf + recv_len - p) < (size_t)name_len + 1U) {
            break;
        }

        vb_music_name_t name = {
            .data = (const char*)&p[1],
            .len = name_len,
        };

        xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
        if (!vb_music_cache_store_entry_locked(resp_index + i, &name) && s_music_cache.full) {
            xSemaphoreGive(s_music_cache.lock);
            parsed_count++;
            break;
        }
        if (resp_index + i < s_music_cache.total) {
            s_music_cache.retry_counts[resp_index + i] = 0;
        }
        vb_music_cache_recompute_complete_locked();
        xSemaphoreGive(s_music_cache.lock);

        p += name_len + 1U;
        parsed_count++;
    }

    free(recv_buf);
    return parsed_count > 0 ? 0 : -1;
}

/*
 * 主动向下位机(701)查询SD卡实际在位状态, 在需要时纠正 sd_inserted。
 *
 * 背景: sd_inserted 仅由SD热插拔"插入"事件(_on_sd_hotplug / VB_MUSIC_JOB_SD_IN)置位。
 * 当只有ESP32复位、而701未复位且SD卡一直在位时, 701不会再次上报插卡事件,
 * 导致 sd_inserted 一直为0, 音乐缓存无法建立, 音乐列表页拿不到数据。
 * 这里在我们认为"无卡"时主动查询一次实际状态进行纠正。
 *
 * 注意:
 *  - 必须在未持有 s_music_cache.lock 时调用(内部会发起阻塞协议请求)。
 *  - 只在 sd_inserted==0 时查询, 避免对正常工作的缓存造成额外协议开销;
 *    拔卡仍由热插拔"拔出"事件处理。
 */
static void vb_music_cache_sync_sd_inserted(void)
{
    bool need_query;
    xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
    need_query = !s_music_cache.sd_inserted;
    xSemaphoreGive(s_music_cache.lock);
    if (!need_query) {
        return;
    }

    int status = vb_api_get_sd_status();
    if (status != VB_SD_HOTPLUG_IN) {
        /* 卡不在位或查询失败(701未就绪), 保持 sd_inserted=0, 下次进入时再试 */
        return;
    }

    xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
    if (!s_music_cache.sd_inserted) {
        s_music_cache.sd_inserted = 1;
        ESP_LOGI(TAG, "SD card detected via status query, enable music cache");
    }
    xSemaphoreGive(s_music_cache.lock);
}

static int vb_music_cache_ensure_range(uint32_t start, uint32_t count, bool full_scan)
{
    int bootstrap_retries = 0;

    /* 进入前主动纠正一次SD在位状态, 兼容"仅ESP32复位、701未复位"丢失插卡事件的情况 */
    vb_music_cache_sync_sd_inserted();

    while (1) {
        uint32_t req_start = 0;
        uint32_t req_count = 0;
        bool should_fetch = false;
        bool need_bootstrap = false;

        xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
        if (!s_music_cache.sd_inserted) {
            xSemaphoreGive(s_music_cache.lock);
            return -1;
        }
        if (s_music_cache.complete || s_music_cache.full) {
            xSemaphoreGive(s_music_cache.lock);
            return s_music_cache.valid ? 0 : -1;
        }

        if (s_music_cache.entries == NULL) {
            req_start = 0;
            req_count = VB_MUSIC_CACHE_BATCH_SIZE;
            should_fetch = true;
            need_bootstrap = true;
        } else if (full_scan) {
            should_fetch = vb_music_cache_find_missing_locked(0, 0, &req_start, &req_count);
        } else {
            should_fetch = vb_music_cache_find_missing_locked(start, count, &req_start, &req_count);
        }

        if (!should_fetch) {
            bool ready = full_scan ? s_music_cache.complete : vb_music_cache_range_ready_locked(start, count);
            xSemaphoreGive(s_music_cache.lock);
            return ready || s_music_cache.full || s_music_cache.valid ? 0 : -1;
        }
        xSemaphoreGive(s_music_cache.lock);

        if (vb_music_cache_fetch_batch(req_start, req_count) == 0) {
            bootstrap_retries = 0;
            continue;
        }

        if (need_bootstrap) {
            bootstrap_retries++;
            if (bootstrap_retries >= VB_MUSIC_CACHE_RETRY_LIMIT) {
                return -1;
            }
            continue;
        }

        xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
        if (s_music_cache.retry_counts != NULL) {
            uint32_t end = req_start + req_count;
            if (end > s_music_cache.total) {
                end = s_music_cache.total;
            }
            for (uint32_t i = req_start; i < end; ++i) {
                if (!s_music_cache.entries[i].present && s_music_cache.retry_counts[i] < VB_MUSIC_CACHE_RETRY_LIMIT) {
                    s_music_cache.retry_counts[i]++;
                }
            }
        }
        xSemaphoreGive(s_music_cache.lock);
    }
}

static void vb_music_cache_deliver(uint32_t index, uint32_t count, vb_music_list_cb_t cb)
{
    if (cb == NULL) {
        return;
    }

    vb_music_name_t *names = calloc(count > 0 ? count : 1, sizeof(vb_music_name_t));
    if (names == NULL) {
        cb(vb_api_music_cache_get_total(), index, 0, NULL);
        return;
    }

    char *storage = NULL;
    uint32_t actual = 0;
    uint32_t total = 0;
    xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
    bool ok = vb_music_cache_snapshot_contiguous_locked(index, count, names, &storage, &actual, &total);
    xSemaphoreGive(s_music_cache.lock);

    if (!ok) {
        free(names);
        cb(total, index, 0, NULL);
        return;
    }

    cb(total, index, actual, names);
    free(storage);
    free(names);
}

static void vb_music_cache_task(void *arg)
{
    (void)arg;

    vb_music_job_t job = {0};
    while (1) {
        if (xQueueReceive(s_music_cache.queue, &job, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        int result = 0;
        switch (job.type) {
        case VB_MUSIC_JOB_REFRESH:
            xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
            vb_music_cache_reset_retries_locked(0, s_music_cache.total);
            xSemaphoreGive(s_music_cache.lock);
            result = vb_music_cache_ensure_range(0, 0, true);
            break;
        case VB_MUSIC_JOB_SD_IN:
            xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
            vb_music_cache_reset_locked();
            s_music_cache.sd_inserted = 1;
            xSemaphoreGive(s_music_cache.lock);
            result = vb_music_cache_ensure_range(0, 0, true);
            break;
        case VB_MUSIC_JOB_QUERY:
            result = vb_music_cache_ensure_range(job.index, job.count, false);
            vb_music_cache_deliver(job.index, job.count, job.cb);
            break;
        case VB_MUSIC_JOB_SD_OUT:
            xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
            vb_music_cache_reset_locked();
            s_music_cache.sd_inserted = 0;
            xSemaphoreGive(s_music_cache.lock);
            result = 0;
            break;
        default:
            result = -1;
            break;
        }

        vb_music_cache_notify_job(&job, result);
    }
}

//来电
static int _on_phone_call(uint8_t *data, uint16_t len, void *arg){
    vb_event_emit(VB_EVT_PHONE_CALL, data, len);
    return 0;
}
VB_REGIST_CMD_EVT(VB_CMD_SYS_PHONE_NUMBER, _on_phone_call);

static int _on_phone_call_hangup(uint8_t *data, uint16_t len, void *arg){
    vb_event_emit(VB_EVT_PHONE_CALL_HANGUP, data, len);
    return 0;
}
VB_REGIST_CMD_EVT(VB_CMD_SYS_PHONE_CALL_HANGUP, _on_phone_call_hangup);

void vb_api_phone_call_answer(bool answer){
    uint8_t action = answer ? 1 : 0;
    vb_protocol_send(VB_CMD_SYS_PHONE_CALL_ANSWER, &action, 1);
}

static int _get_fft_handle(uint8_t *data, uint16_t len, void *arg){
    int16_t *fft_data = (int16_t *)data;
    // ESP_LOGI(TAG, "fft data: %d", len/sizeof(int16_t));
    vb_event_emit(VB_EVT_FFT, fft_data, len/sizeof(int16_t));
    return 0;
}
VB_REGIST_CMD_EVT(VB_CMD_GET_FFT, _get_fft_handle);


static int _on_mode_change(uint8_t *data, uint16_t len, void *arg){
    if (data != NULL && len > 0 && data[0] < VB_MUSIC_MODE_MAX) {
        s_music_mode_cache = (vb_music_mode_t)data[0];
    }
    ESP_LOGI(TAG, "Music mode changed: %d", data != NULL && len > 0 ? data[0] : -1);
    vb_event_emit(VB_EVT_MODE_CHANGE, data, len);
    return 0;
}
VB_REGIST_CMD_EVT(VB_CMD_SYS_MODE_CHANGE, _on_mode_change);

static int _on_status_change(uint8_t *data, uint16_t len, void *arg){
    vb_event_emit(VB_EVT_STATUS_CHANGE, data, len);
    return 0;
}
VB_REGIST_CMD_EVT(VB_CMD_SYS_PLAY_STATUS_CHANGE, _on_status_change);

static int _on_index_change(uint8_t *data, uint16_t len, void *arg){
    vb_event_emit(VB_EVT_PLAY_INDEX, data, len);
    return 0;
}
VB_REGIST_CMD_EVT(VB_CMD_SYS_PLAY_INDEX, _on_index_change);

static int _on_music_title(uint8_t *data, uint16_t len, void *arg){
    vb_event_emit(VB_EVT_MUSIC_TITLE, data, len);
    return 0;
}
VB_REGIST_CMD_EVT(VB_CMD_SYS_TITLE, _on_music_title);

static int _on_music_lyrc(uint8_t *data, uint16_t len, void *arg){
    vb_event_emit(VB_EVT_MUSIC_LYRC, data, len);
    return 0;
}
VB_REGIST_CMD_EVT(VB_CMD_SYS_LYRIC, _on_music_lyrc);


static int _on_music_time(uint8_t *data, uint16_t len, void *arg){
    vb_event_emit(VB_EVT_MUSIC_TIME, data, len);
    return 0;
}
VB_REGIST_CMD_EVT(VB_CMD_SYS_TIME, _on_music_time);


/* 标记为 used，避免因未被直接调用而在链接阶段被丢弃 */
static int _on_wake_word(uint8_t *data, uint16_t len, void *arg){
    ESP_LOGI(TAG, "[%s]: %s", __func__, data);
    if ( _check_is_wake_word((char *)data))
    {
        vb_event_emit(VB_EVT_WAKE_WORD, (void*)data, len);
    }
    return 0;
}
VB_REGIST_CMD_EVT(VB_CMD_RECV_CTL, _on_wake_word);

static int _on_battery_level(uint8_t *data, uint16_t len, void *arg){
    int level = *((int*)data);
    vb_event_emit(VB_EVT_BATTERY_LEVEL, &level, sizeof(level));
    return 0;
}
VB_REGIST_CMD_EVT(VB_CMD_SYS_BATTERY_LEVEL, _on_battery_level);

static int _on_charge_state(uint8_t *data, uint16_t len, void *arg){
    int level = (int)(*data);
    vb_event_emit(VB_EVT_CHARGE_STATUS, &level, sizeof(level));
    return 0;
}
VB_REGIST_CMD_EVT(VB_CMD_SYS_CHARGE_STATUS, _on_battery_level);

static int _on_sd_hotplug(uint8_t *data, uint16_t len, void *arg){
    uint8_t state = (len > 0 && data != NULL) ? data[0] : VB_SD_HOTPLUG_OUT;
    vb_event_emit(VB_EVT_SD_HOTPLUG, &state, sizeof(state));

    if (s_music_cache.lock != NULL) {
        xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
        if (state == VB_SD_HOTPLUG_OUT) {
            vb_music_cache_reset_locked();
        }
        s_music_cache.sd_inserted = (state == VB_SD_HOTPLUG_IN) ? 1 : 0;
        xSemaphoreGive(s_music_cache.lock);
    }

    if (s_music_cache.queue != NULL) {
        vb_music_job_t job = {
            .type = (state == VB_SD_HOTPLUG_IN) ? VB_MUSIC_JOB_SD_IN : VB_MUSIC_JOB_SD_OUT,
        };
        xQueueSend(s_music_cache.queue, &job, 0);
    }
    return 0;
}
VB_REGIST_CMD_EVT(VB_CMD_SYS_SD_HOTPLUG, _on_sd_hotplug);

void vb_api_set_music_next_prev(uint8_t next){
    uint8_t action = next ? 1 : 0;
    vb_protocol_send(VB_CMD_SET_NEXT_PREV, &action, 1);
}

void vb_api_set_music_play(uint8_t play){
    uint8_t action = play ? 1 : 0;
    vb_protocol_send(VB_CMD_SET_PLAY_STATUS, &action, 1);
}

void vb_api_set_music_mode(vb_music_mode_t mode){
    uint8_t m = (uint8_t)mode;
    vb_protocol_send(VB_CMD_SET_MODE, &m, 1);
}

vb_music_mode_t vb_api_get_music_mode(void){
    uint8_t *recv_buf = NULL;
    uint16_t recv_len = 0;
    vb_music_mode_t mode = s_music_mode_cache;
    // send_block 成功返回收到的字节数(>0), 失败返回负数; 之前误判为 ret==0 导致查询结果被丢弃,
    // 永远返回缓存默认值(BT)。仅ESP32复位、701未复位时收不到MODE_CHANGE事件, 缓存停在BT,
    // 表现为"模式切不过去/要先点蓝牙"。改为 ret > 0 采用真实查询结果。
    int ret = vb_protocol_send_block(VB_CMD_GET_MODE, NULL, 0, &recv_buf, &recv_len, 7500);
    if (ret > 0 && recv_len > 0 && recv_buf != NULL && recv_buf[0] < VB_MUSIC_MODE_MAX)
    {
        mode = (vb_music_mode_t)recv_buf[0];
        s_music_mode_cache = mode;
        ESP_LOGI(TAG, "Queried music mode: %d", mode);
    }else{
        ESP_LOGW(TAG, "Failed to query music mode, ret=%d, recv_len=%d", ret, recv_len);
    }
    if (recv_buf)
    {
        free(recv_buf);
    }
    return mode;
}

void vb_set_sys_time(){
    // 获取ESP32系统时间，并通过vb_time_t结构体打印/设置
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);

    vb_time_t t;
    t.year = timeinfo.tm_year + 1900;
    t.month = timeinfo.tm_mon + 1;
    t.day = timeinfo.tm_mday;
    t.hour = timeinfo.tm_hour;
    t.min = timeinfo.tm_min;
    t.sec = timeinfo.tm_sec;

    // 这里只是打印出来，如果需要设置，可以通过vb_protocol_send发送
    ESP_LOGI(TAG, "ESP32 System Time: %04lu-%02lu-%02lu %02lu:%02lu:%02lu\n",
        t.year, t.month, t.day, t.hour, t.min, t.sec);
    vb_protocol_send(VB_CMD_SET_TIME, (uint8_t*)&t, sizeof(vb_time_t));
}

int vb_api_get_time(vb_time_t *t){
    uint8_t *recv_buf = NULL;
    uint16_t recv_len = 0;
    if (t == NULL)
    {
        return -1;
    }

    vb_protocol_send_block(VB_CMD_GET_TIME, NULL, 0, &recv_buf, &recv_len, 100);
    if (recv_len == sizeof(vb_time_t))
    {
        memcpy(t, recv_buf, sizeof(vb_time_t));
    }
    if (recv_buf)
    {
        free(recv_buf);
    }
    return recv_len == sizeof(vb_time_t)?0:-2;
}

uint8_t vb_api_get_play_status(void){
    uint8_t *recv_buf = NULL;
    uint16_t recv_len = 0;
    uint8_t status = 0;
    vb_protocol_send_block(VB_CMD_GET_PLAY_STATUS, NULL, 0, (uint8_t**)&recv_buf, &recv_len, 100);
    if (recv_len != 0)
    {
        status = recv_buf[0];
    }
    if (recv_buf)
    {
        free(recv_buf);
    }
    return status;
}

void vb_api_music_play_by_index(uint32_t index){
    uint32_t i = index;
    vb_protocol_send(VB_CMD_SET_MUSIC_BY_INDEX, (uint8_t*)&i, sizeof(i));
}

uint32_t vb_api_get_play_index(void){
    uint32_t *recv_buf = NULL;
    uint16_t recv_len = 0;
    uint32_t index = 0;
    vb_protocol_send_block(VB_CMD_GET_PLAY_INDEX, NULL, 0, (uint8_t**)&recv_buf, &recv_len, 100);
    if (recv_len != 0)
    {
        index = *((uint32_t*)recv_buf);
        if (index == 0xffffffff)
        {
            index = 1;
        }

    }
    if (recv_buf)
    {
        free(recv_buf);
    }
    return index;
}

int vb_api_music_list_req(uint32_t index, uint32_t count, vb_music_list_cb_t cb){
    if (cb == NULL) {
        return -1;
    }
    if (s_music_cache.lock == NULL) {
        return -1;
    }

    xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
    bool ready = vb_music_cache_range_ready_locked(index, count);
    bool valid = s_music_cache.valid;
    bool full = s_music_cache.full;
    xSemaphoreGive(s_music_cache.lock);

    if (ready || (full && valid)) {
        vb_music_cache_deliver(index, count, cb);
        return 0;
    }

    if (s_music_cache.queue == NULL) {
        return -1;
    }

    vb_music_job_t job = {
        .type = VB_MUSIC_JOB_QUERY,
        .index = index,
        .count = count,
        .cb = cb,
    };

    return xQueueSend(s_music_cache.queue, &job, 0) == pdTRUE ? 0 : -1;
}

bool vb_api_music_cache_is_valid(void)
{
    bool valid = false;
    if (s_music_cache.lock == NULL) {
        return false;
    }
    xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
    valid = s_music_cache.valid;
    xSemaphoreGive(s_music_cache.lock);
    return valid;
}

bool vb_api_music_cache_is_complete(void)
{
    bool complete = false;
    if (s_music_cache.lock == NULL) {
        return false;
    }
    xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
    complete = s_music_cache.complete;
    xSemaphoreGive(s_music_cache.lock);
    return complete;
}

bool vb_api_music_cache_is_full(void)
{
    bool full = false;
    if (s_music_cache.lock == NULL) {
        return false;
    }
    xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
    full = s_music_cache.full;
    xSemaphoreGive(s_music_cache.lock);
    return full;
}

uint32_t vb_api_music_cache_get_total(void)
{
    uint32_t total = 0;
    if (s_music_cache.lock == NULL) {
        return 0;
    }
    xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
    total = s_music_cache.total;
    xSemaphoreGive(s_music_cache.lock);
    return total;
}

uint32_t vb_api_music_cache_get_cached_count(void)
{
    uint32_t cached = 0;
    if (s_music_cache.lock == NULL) {
        return 0;
    }
    xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
    cached = s_music_cache.cached_count;
    xSemaphoreGive(s_music_cache.lock);
    return cached;
}

int vb_api_music_cache_get_remote_total(uint32_t *total_out)
{
    if (total_out == NULL) {
        return -1;
    }

    uint32_t pack[2] = {0, 0};
    uint8_t *recv_buf = NULL;
    uint16_t recv_len = 0;
    int ret = vb_protocol_send_block(VB_CMD_GET_MUSIC_LIST, (uint8_t *)pack, sizeof(pack), &recv_buf, &recv_len, VB_MUSIC_CACHE_FETCH_TIMEOUT_MS);
    if (ret < 0 || recv_buf == NULL || recv_len < 4) {
        if (recv_buf != NULL) {
            free(recv_buf);
        }
        return -1;
    }

    *total_out = *((uint32_t *)recv_buf);
    free(recv_buf);
    return 0;
}

int vb_api_music_cache_refresh(uint32_t timeout_ms)
{
    if (s_music_cache.queue == NULL) {
        return -1;
    }

    SemaphoreHandle_t done_sem = xSemaphoreCreateBinary();
    if (done_sem == NULL) {
        return -1;
    }

    int result = -1;
    vb_music_job_t job = {
        .type = VB_MUSIC_JOB_REFRESH,
        .done_sem = done_sem,
        .result_out = &result,
    };

    if (xQueueSend(s_music_cache.queue, &job, 0) != pdTRUE) {
        vSemaphoreDelete(done_sem);
        return -1;
    }

    TickType_t ticks = timeout_ms == 0 ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    if (xSemaphoreTake(done_sem, ticks) != pdTRUE) {
        vSemaphoreDelete(done_sem);
        return -2;
    }

    vSemaphoreDelete(done_sem);
    return result;
}

uint32_t vb_api_music_cache_foreach(uint32_t offset, uint32_t limit, vb_music_cache_page_cb_t cb, void *user_arg)
{
    if (cb == NULL || limit == 0) {
        return 0;
    }
    if (s_music_cache.lock == NULL) {
        return 0;
    }

    uint32_t *indices = calloc(limit, sizeof(uint32_t));
    vb_music_name_t *names = calloc(limit, sizeof(vb_music_name_t));
    if (indices == NULL || names == NULL) {
        free(indices);
        free(names);
        return 0;
    }

    uint32_t produced = 0;
    char *storage = NULL;
    xSemaphoreTake(s_music_cache.lock, portMAX_DELAY);
    if (!s_music_cache.valid || s_music_cache.entries == NULL) {
        xSemaphoreGive(s_music_cache.lock);
        free(indices);
        free(names);
        return 0;
    }
    produced = vb_music_cache_snapshot_page_locked(offset, limit, indices, names, &storage);
    xSemaphoreGive(s_music_cache.lock);

    for (uint32_t i = 0; i < produced; ++i) {
        cb(indices[i], &names[i], user_arg);
    }

    free(storage);
    free(indices);
    free(names);
    return produced;
}

int vb_api_get_battery_level(void){
    uint8_t *recv_buf = NULL;
    uint16_t recv_len = 0;
    int level = -1;
    vb_protocol_send_block(VB_CMD_SYS_BATTERY_LEVEL, NULL, 0, &recv_buf, &recv_len, 100);
    if (recv_len != 0)
    {
        level = *((int*)recv_buf);
    }
    if (recv_buf)
    {
        free(recv_buf);
    }
    return level;
}

int vb_api_get_charge_state(void){
    uint8_t *recv_buf = NULL;
    uint16_t recv_len = 0;
    int status = -1;
    vb_protocol_send_block(VB_CMD_SYS_CHARGE_STATUS, NULL, 0, &recv_buf, &recv_len, 100);
    if (recv_len != 0)
    {
        status = (int)(*recv_buf);
    }
    if (recv_buf)
    {
        free(recv_buf);
    }
    return status;
}

void vb_api_set_tone_index(vb_tone_index_t index){
    uint32_t i = (uint32_t)index;
    vb_protocol_send(VB_CMD_SET_TONE_INDEX, (uint8_t*)&i, sizeof(index));
}

void vb_api_power_off(){
    uint8_t *recv_buf = NULL;
    uint16_t recv_len = 0;
    int retry = 5;
    while (retry-- > 0 && vb_protocol_send_block(VB_CMD_SYS_POWER_OFF, NULL, 0, &recv_buf, &recv_len, 100)<0){
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    if(recv_buf){
        free(recv_buf);
    }
    return;
}

void vb_api_mic_mode(vb_mic_mode_t mode, int gain){
    int send_pgt[2] = {(int)mode, gain};
    vb_protocol_send(VB_CMD_SET_ANS, (uint8_t*)send_pgt, sizeof(send_pgt));
}

int vb_api_set_bt_name(const char *name, uint16_t len){
    if (name == NULL || len == 0) {
        return -1;
    }
    uint8_t *recv_buf = NULL;
    uint16_t recv_len = 0;
    int ret = vb_protocol_send_block(VB_CMD_SET_BT_NAME, (uint8_t*)name, len, &recv_buf, &recv_len, 500);
    uint8_t result = 1;
    if (ret > 0 && recv_buf != NULL && recv_len > 0) {
        result = recv_buf[0];
    }
    if (recv_buf) {
        free(recv_buf);
    }
    return result == 0 ? 0 : -1;
}

int vb_api_get_bt_name(char *name, uint16_t max_len){
    if (name == NULL || max_len == 0) {
        return -1;
    }
    uint8_t *recv_buf = NULL;
    uint16_t recv_len = 0;
    int ret = vb_protocol_send_block(VB_CMD_GET_BT_NAME, NULL, 0, &recv_buf, &recv_len, 500);
    if (ret < 0 || recv_buf == NULL || recv_len == 0) {
        if (recv_buf) {
            free(recv_buf);
        }
        return -1;
    }
    uint16_t copy_len = recv_len < max_len ? recv_len : max_len - 1;
    memcpy(name, recv_buf, copy_len);
    name[copy_len] = '\0';
    free(recv_buf);
    return copy_len;
}


int vb_api_get_sd_status(void){
    uint8_t *recv_buf = NULL;
    uint16_t recv_len = 0;
    int status = -1;
    vb_protocol_send_block(VB_CMD_GET_SD_STATUS, NULL, 0, &recv_buf, &recv_len, 100);
    if (recv_buf != NULL && recv_len > 0)
    {
        status = (int)recv_buf[0];
    }
    if (recv_buf)
    {
        free(recv_buf);
    }
    return status;
}

void vb_api_init(){
    if (s_music_cache.lock == NULL) {
        s_music_cache.lock = xSemaphoreCreateMutex();
        configASSERT(s_music_cache.lock != NULL);
    }
    if (s_music_cache.queue == NULL) {
        s_music_cache.queue = xQueueCreate(VB_MUSIC_CACHE_QUEUE_LEN, sizeof(vb_music_job_t));
        configASSERT(s_music_cache.queue != NULL);
    }
    if (s_music_cache.task == NULL) {
        xTaskCreate(vb_music_cache_task, "vb_music_cache", VB_MUSIC_CACHE_TASK_STACK, NULL, 5, &s_music_cache.task);
    }

    vb_music_job_t job = {
        .type = VB_MUSIC_JOB_REFRESH,
    };
    xQueueSend(s_music_cache.queue, &job, 0);
}

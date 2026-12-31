#ifndef __VB_API_H__
#define __VB_API_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>

typedef enum{
    VB_MUSIC_MODE_BT = 0,
    VB_MUSIC_MODE_TF,
    VB_MUSIC_MODE_MAX,
} vb_music_mode_t;

typedef enum{
    VB_TONE_STOP = 0x00,
    VB_TONE_POWER_ON = 0x01,
    VB_TONE_POWER_OFF = 0x02,
    VB_TONE_COUNTDOWN = 0x03
}vb_tone_index_t;

typedef struct{
    uint32_t year;
    uint32_t month;
    uint32_t day;
    uint32_t hour;
    uint32_t min;
    uint32_t sec;
}vb_time_t;

// 闹钟数据传输结构 (6字节) - 通用格式，对方主机不需要知道内部结构体
typedef struct {
    uint8_t index;      // 闹钟索引
    uint8_t sw;         // 开关状态 (0:关, 1:开)
    uint8_t mode;       // 重复模式 (见alarm.h中的E_ALARM_MODE_xxx)
    uint8_t hour;       // 时 (0-23)
    uint8_t min;        // 分 (0-59)
    uint8_t sec;        // 秒 (0-59)
} __attribute__((packed)) alarm_transfer_t;

enum {
    ALARM_MODE_ONCE            = 0x00,
    ALARM_MODE_EVERY_DAY       = 0x01,
    ALARM_MODE_EVERY_MONDAY    = 0x02,
    ALARM_MODE_EVERY_TUESDAY   = 0x04,
    ALARM_MODE_EVERY_WEDNESDAY = 0x08,
    ALARM_MODE_EVERY_THURSDAY  = 0x10,
    ALARM_MODE_EVERY_FRIDAY    = 0x20,
    ALARM_MODE_EVERY_SATURDAY  = 0x40,
    ALARM_MODE_EVERY_SUNDAY    = 0x80,
};

typedef enum{
    VB_MIC_MODE_AEC,
    VB_MIC_MODE_ANS,
    VB_MIC_MODE_MAX,
}vb_mic_mode_t;

typedef struct vb_music_name_t {
    const char *data;
    uint16_t len;
} vb_music_name_t;

typedef void (*vb_music_list_cb_t)(uint32_t total, uint32_t index, uint32_t count, const vb_music_name_t *names);
typedef void (*vb_music_cache_page_cb_t)(uint32_t index, const vb_music_name_t *name, void *user_arg);

void vb_api_init();

int vb_api_music_list_req(uint32_t index, uint32_t count, vb_music_list_cb_t cb);
bool vb_api_music_cache_is_valid(void);
bool vb_api_music_cache_is_complete(void);
bool vb_api_music_cache_is_full(void);
uint32_t vb_api_music_cache_get_total(void);
uint32_t vb_api_music_cache_get_cached_count(void);
int vb_api_music_cache_get_remote_total(uint32_t *total_out);
int vb_api_music_cache_refresh(uint32_t timeout_ms);
uint32_t vb_api_music_cache_foreach(uint32_t offset, uint32_t limit, vb_music_cache_page_cb_t cb, void *user_arg);

void vb_api_music_play_by_index(uint32_t index);

uint32_t vb_api_get_play_index(void);

uint8_t vb_api_get_play_status(void);

vb_music_mode_t vb_api_get_music_mode(void);

void vb_api_set_music_mode(vb_music_mode_t mode);

void vb_api_set_music_play(uint8_t play);

void vb_api_set_music_next_prev(uint8_t next);

void vb_api_power_off();

void vb_api_set_tone_index(vb_tone_index_t index);

void vb_api_phone_call_answer(bool answer);

int vb_api_get_battery_level(void);

int vb_api_get_charge_state(void);

int vb_api_get_time(vb_time_t *t);

void vb_set_sys_time();

int vb_alarm_set(alarm_transfer_t *alarm);
int vb_alarm_add(alarm_transfer_t *alarm);
int vb_alarm_del(uint8_t index);
int vb_alarm_get_info(alarm_transfer_t **pAlarm);
int vb_alarm_stop();
int vb_alarm_ring_get();

void vb_api_mic_mode(vb_mic_mode_t mode, int gain);

int vb_api_set_bt_name(const char *name, uint16_t len);
int vb_api_get_bt_name(char *name, uint16_t max_len);

int vb_api_get_sd_status(void);
#ifdef __cplusplus
}
#endif

#endif

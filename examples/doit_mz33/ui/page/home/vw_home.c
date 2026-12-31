#include "lvgl.h"
#include "cl_ui.h"
#include "assets/lang_config.h"
#include "vw_home.h"
#include <stdlib.h>
#include <string.h>
#include "ctype.h"
#include "lv_arc_menu/lv_arc_menu.h"
#include "../../lv_toast/lv_toast.h"
#include "../../lv_vpg/lv_vpg.h"
#include "../../lv_fast_gif/lv_fast_gif.h"
#ifndef SIMULATOR
#include "mz_mmap_assets.h"
#endif
static home_view_t vw = {0};
static const char *s_current_emoji = NULL;
static bool s_rand_seeded = false;
static bool s_neutral_first_play = true;
static bool s_neutral_force_idle_next = false;

#define TAG "vw_home"

#ifndef SIMULATOR
#define ASSERT_PREXI "SYS/"
#else
#define ASSERT_PREXI "P:/SYS1/"
#endif

LV_IMG_DECLARE(icon_mic);
LV_IMG_DECLARE(icon_speaker_zzz);
LV_IMG_DECLARE(icon_WiFi_failed);
LV_IMG_DECLARE(icon_wifi);


LV_IMG_DECLARE(icon_alarm_28)
LV_IMG_DECLARE(icon_setting_28)
LV_IMG_DECLARE(icon_music_28)
LV_IMG_DECLARE(icon_video_28)
LV_IMG_DECLARE(icon_image_28)
LV_IMG_DECLARE(icon_countdown_32)

typedef struct
{
    const char *emoji;
    const char **sources;
    size_t source_count;
    const void *cached_sources[2];
    bool loop;
}emoji_map_t;

#define EMOJI_ENTRY(_emoji, _loop, ...) \
    { \
        .emoji = (_emoji), \
        .sources = (const char *[]){__VA_ARGS__}, \
        .source_count = sizeof((const char *[]){__VA_ARGS__}) / sizeof(const char *), \
        .loop = (_loop), \
    }

// static void cl_arc_menu_show(bool show);
/*
[
    {"emote": "happy",       "src": "Happy.eaf",     "loop": true,  "fps": 20},
    {"emote": "laughing",    "src": "Happy.eaf",     "loop": true,  "fps": 20},
    {"emote": "funny",       "src": "Happy.eaf",     "loop": true,  "fps": 20},
    {"emote": "loving",      "src": "Happy.eaf",     "loop": true,  "fps": 20},
    {"emote": "embarrassed", "src": "Happy.eaf",     "loop": true,  "fps": 20},
    {"emote": "confident",   "src": "Happy.eaf",     "loop": true,  "fps": 20},
    {"emote": "delicious",   "src": "Happy.eaf",     "loop": true,  "fps": 20},
    {"emote": "sad",         "src": "Sad.eaf",       "loop": true,  "fps": 20},
    {"emote": "crying",      "src": "cry.eaf",       "loop": true,  "fps": 20},
    {"emote": "sleepy",      "src": "sleep.eaf",     "loop": true,  "fps": 20},
    {"emote": "silly",       "src": "Happy.eaf",     "loop": true,  "fps": 20},
    {"emote": "angry",       "src": "angry.eaf",     "loop": true,  "fps": 20},
    {"emote": "surprised",   "src": "Happy.eaf",     "loop": true,  "fps": 20},
    {"emote": "shocked",     "src": "shocked.eaf",   "loop": true,  "fps": 20},
    {"emote": "thinking",    "src": "confused.eaf",  "loop": true,  "fps": 20},
    {"emote": "winking",     "src": "neutral.eaf",   "loop": true,  "fps": 20},
    {"emote": "relaxed",     "src": "Happy.eaf",     "loop": true,  "fps": 20},
    {"emote": "confused",    "src": "confused.eaf",  "loop": true,  "fps": 20},
    {"emote": "neutral",     "src": "winking.eaf",   "loop": false, "fps": 20},
    {"emote": "idle",        "src": "neutral.eaf",   "loop": false, "fps": 20}
]
*/
static emoji_map_t emoji_map[] = {
    EMOJI_ENTRY("happy", true, ASSERT_PREXI"happy.gif"),
    EMOJI_ENTRY("laughing", true, ASSERT_PREXI"laugth.gif"),
    EMOJI_ENTRY("funny", true, ASSERT_PREXI"laugth.gif"),
    EMOJI_ENTRY("loving", true, ASSERT_PREXI"loving.gif"),
    EMOJI_ENTRY("embarrassed", true, ASSERT_PREXI"embar.gif"),
    EMOJI_ENTRY("confident", true, ASSERT_PREXI"confid.gif", ASSERT_PREXI"confid1.gif"),
    EMOJI_ENTRY("delicious", true, ASSERT_PREXI"delici.gif"),
    EMOJI_ENTRY("sad", true, ASSERT_PREXI"sad.gif"),
    EMOJI_ENTRY("crying", true, ASSERT_PREXI"cry.gif"),
    EMOJI_ENTRY("sleepy", true, ASSERT_PREXI"sleep.gif", ASSERT_PREXI"sleep2.gif"),
    EMOJI_ENTRY("silly", true, ASSERT_PREXI"silly.gif"),
    EMOJI_ENTRY("angry", true, ASSERT_PREXI"angry.gif"),
    EMOJI_ENTRY("surprised", true, ASSERT_PREXI"surpr.gif"),
    EMOJI_ENTRY("shocked", true, ASSERT_PREXI"shocked.gif"),
    EMOJI_ENTRY("thinking", true, ASSERT_PREXI"think.gif"),
    EMOJI_ENTRY("winking", true, ASSERT_PREXI"winking.gif"),
    EMOJI_ENTRY("relaxed", true, ASSERT_PREXI"relaxed.gif"),
    EMOJI_ENTRY("confused", true, ASSERT_PREXI"confused.gif"),
    EMOJI_ENTRY("neutral", true, ASSERT_PREXI"idle.gif"),
    EMOJI_ENTRY("idle", true, ASSERT_PREXI"idle.gif"),
    EMOJI_ENTRY("listen", true, ASSERT_PREXI"listen_e.gif"),
};

static const char * const s_neutral_playlist[] = {
    ASSERT_PREXI"idle.gif",
    ASSERT_PREXI"silly.gif",
    ASSERT_PREXI"relaxed.gif",
    ASSERT_PREXI"listenm.gif",
};
static const void *s_neutral_playlist_cache[sizeof(s_neutral_playlist) / sizeof(s_neutral_playlist[0])] = {0};
static const void *s_sleep_gif_cache = NULL;
static const void *s_sleep2_gif_cache = NULL;
static const void *s_listen_vpg_cache = NULL;

#define NEUTRAL_SLEEP_TIMEOUT_MS (15 * 60 * 1000)
static uint32_t s_neutral_start_tick = 0;

#ifndef SIMULATOR
static const void *_get_asset_src(const char *name)
{
    if(name == NULL) {
        return NULL;
    }

    return mz_mmap_assets_get_image(name);
}

static void _set_vpg_asset_or_img(lv_obj_t *obj, const char *name, const void *fallback_img)
{
    const void *src = NULL;

    if (name != NULL && strcmp(name, ASSERT_PREXI"listen.vpg") == 0) {
        src = s_listen_vpg_cache;
    }

    if (src == NULL) {
        src = _get_asset_src(name);
    }

    if(src != NULL) {
        lv_vpg_set_src(obj, src);
        return;
    }

    if(fallback_img != NULL) {
        lv_vpg_set_img(obj, fallback_img);
    }
}
#else
static const void *_get_asset_src(const char *name)
{
    return name;
}

static void _set_vpg_asset_or_img(lv_obj_t *obj, const char *name, const void *fallback_img)
{
    LV_UNUSED(fallback_img);
    lv_vpg_set_src(obj, name);
}
#endif

#ifndef SIMULATOR
static void _warmup_home_asset_cache(void)
{
    for (size_t i = 0; i < sizeof(emoji_map) / sizeof(emoji_map[0]); ++i) {
        for (size_t j = 0; j < emoji_map[i].source_count && j < sizeof(emoji_map[i].cached_sources) / sizeof(emoji_map[i].cached_sources[0]); ++j) {
            emoji_map[i].cached_sources[j] = _get_asset_src(emoji_map[i].sources[j]);
        }
    }

    for (size_t i = 0; i < sizeof(s_neutral_playlist) / sizeof(s_neutral_playlist[0]); ++i) {
        s_neutral_playlist_cache[i] = _get_asset_src(s_neutral_playlist[i]);
    }

    s_sleep_gif_cache = _get_asset_src(ASSERT_PREXI"sleep.gif");
    s_sleep2_gif_cache = _get_asset_src(ASSERT_PREXI"sleep2.gif");
    s_listen_vpg_cache = _get_asset_src(ASSERT_PREXI"listen.vpg");
}
#endif

static const void *_pick_emoji_src(const emoji_map_t *map)
{
    size_t index = 0;

    if (map == NULL || map->sources == NULL || map->source_count == 0) {
        return NULL;
    }

    if (map->source_count > 1) {
        if (!s_rand_seeded) {
            srand((unsigned int)lv_tick_get());
            s_rand_seeded = true;
        }
        index = (size_t)(rand() % map->source_count);
    }

    if (index < sizeof(map->cached_sources) / sizeof(map->cached_sources[0]) &&
        map->cached_sources[index] != NULL) {
        return map->cached_sources[index];
    }

    return _get_asset_src(map->sources[index]);
}

static void _ensure_random_seeded(void)
{
    if (!s_rand_seeded) {
        srand((unsigned int)lv_tick_get());
        s_rand_seeded = true;
    }
}

static void _play_next_neutral_gif(void)
{
    size_t source_count = sizeof(s_neutral_playlist) / sizeof(s_neutral_playlist[0]);
    size_t source_index = 0;
    int32_t loop_count;
    const void *src;
    bool use_idle = false;

    if (vw.emoji == NULL) {
        return;
    }

    _ensure_random_seeded();
    if (s_neutral_first_play) {
        source_index = 0;
        s_neutral_first_play = false;
    } else if (s_neutral_force_idle_next) {
        source_index = 0;
        s_neutral_force_idle_next = false;
    } else {
        if (source_count == 0) {
            return;
        }
        source_index = (size_t)(rand() % source_count);
    }

    use_idle = (source_index == 0);
    if (use_idle) {
        loop_count = (int32_t)((rand() % 6) + 5);
        s_neutral_force_idle_next = false;
    } else {
        loop_count = (int32_t)((rand() % 2) + 1);
        s_neutral_force_idle_next = true;
    }

    src = s_neutral_playlist_cache[source_index];
    if (src == NULL) {
        src = _get_asset_src(s_neutral_playlist[source_index]);
    }
    if (src == NULL) {
        return;
    }

    lv_fast_gif_set_src(vw.emoji, src);
    lv_fast_gif_set_loop_count(vw.emoji, loop_count);
    vw.loop = false;
}


static void _on_btn_cb(lv_event_t *e)
{
    if (!vw.is_act) return;

    cl_button_t *btn = (cl_button_t*)lv_event_get_param(e);
    if (!btn) return;

    home_view_reset_sleep_timer();

    switch (btn->id)
    {
        case CL_UI_KEY_POWER:
            if (btn->event == CL_BTN_CLICK)
            {
                if (cl_ui_vol_bar_is_show())
                {
                    cl_ui_vol_bar_hide();
                    return;
                }
                #ifndef SIMULATOR
                extern void toggleChatState();
                toggleChatState();
                #endif
            }
            break;
        case CL_UI_KEY_MODE:
            if (btn->event == CL_BTN_CLICK)
            {
                page_change("music_fft");
            }
            break;
        default:
            break;
    }
}

void cl_set_emoji(const char *emoji)
{
    if (vw.emoji == NULL) return;
    if (emoji == NULL) {
        s_current_emoji = NULL;
        s_neutral_first_play = true;
        s_neutral_force_idle_next = false;
        lv_fast_gif_set_src(vw.emoji, NULL);
        // lv_vpg_set_src(vw.emoji, NULL);
        return;
    }

    if (strcmp(emoji, "neutral") == 0) {
        s_current_emoji = "neutral";
        home_view_reset_sleep_timer();
        return;
    }

    if (s_current_emoji != NULL && strcmp(s_current_emoji, emoji) == 0) {
        return;
    }

    for (size_t i = 0; i < sizeof(emoji_map) / sizeof(emoji_map[0]); i++)
    {
        if (strcmp(emoji_map[i].emoji, emoji) == 0)
        {
            lv_fast_gif_set_src(vw.emoji, _pick_emoji_src(&emoji_map[i]));
            // lv_vpg_set_src(vw.emoji, _pick_emoji_src(&emoji_map[i]));
            vw.loop = emoji_map[i].loop;
            s_current_emoji = emoji_map[i].emoji;
            break;
        }
    }
}

void cl_show_notify(const char *message, uint32_t time)
{
    if (message == NULL) return;
    if (!vw.is_act) return;

    lv_toast_show(message, time);
}

void cl_set_chat_message(const char *message)
{
    if (vw.chat_message == NULL)
    {
        return;
    }

    if (message == NULL){
        lv_label_set_text(vw.chat_message, "");
        return;
    }
    lv_label_set_text(vw.chat_message, message);
}

void cl_set_status(const char *status)
{
    if (strcmp(status, UI_STANDBY) == 0)
    {
        vw.standby = true;
    }

    if (vw.status == NULL)
    {
        return;
    }
    ESP_LOGW(TAG, "status:%s", status);
    if (strcmp(status, UI_LISTENING) == 0)
    {
        lv_label_set_text(vw.status, "");
        if (lv_obj_has_flag(vw.listen, LV_OBJ_FLAG_HIDDEN))
        {
            lv_obj_clear_flag(vw.listen, LV_OBJ_FLAG_HIDDEN);
        }
        lv_vpg_set_img(vw.listen, &icon_mic);
        cl_set_emoji("listen");
        lv_label_set_text(vw.chat_message, "");
    }else if (strcmp(status, UI_STANDBY) == 0)
    {
        lv_obj_add_flag(vw.listen, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(vw.status, "");
    }else if (strcmp(status, UI_SPEAKING) == 0)
    {
        ESP_LOGW(TAG, "speaking:%s", status);
        lv_label_set_text(vw.status, "");
        if (lv_obj_has_flag(vw.listen, LV_OBJ_FLAG_HIDDEN))
        {
            lv_obj_clear_flag(vw.listen, LV_OBJ_FLAG_HIDDEN);
        }
        lv_vpg_set_img(vw.listen, &icon_speaker_zzz);
    }else if (strcmp(status, UI_ERROR) == 0) {
        lv_label_set_text(vw.status, "");
        if (lv_obj_has_flag(vw.listen, LV_OBJ_FLAG_HIDDEN))
        {
            lv_obj_clear_flag(vw.listen, LV_OBJ_FLAG_HIDDEN);
        }
        lv_vpg_set_img(vw.listen, &icon_WiFi_failed);
    }else if (strcmp(status, UI_CONNECTING) == 0)
    {
        lv_label_set_text(vw.status, "");
        if (lv_obj_has_flag(vw.listen, LV_OBJ_FLAG_HIDDEN))
        {
            lv_obj_clear_flag(vw.listen, LV_OBJ_FLAG_HIDDEN);
        }
        _set_vpg_asset_or_img(vw.listen, ASSERT_PREXI"listen.vpg", &icon_mic);
    }else if (strcmp(status, UI_WIFI_CONFIG_MODE) == 0){
        // 配网时沿用对话开始聆听时的表情。
        cl_set_emoji("neutral");
    }

    else{
        lv_label_set_text(vw.status, "");
        lv_obj_add_flag(vw.listen, LV_OBJ_FLAG_HIDDEN);
        lv_toast_show(status, 1000);
    }
}

static void _on_emoji_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);

    if (code != LV_EVENT_READY) {
        return;
    }

    if (s_current_emoji != NULL && strcmp(s_current_emoji, "neutral") == 0) {
        if ((lv_tick_get() - s_neutral_start_tick) >= NEUTRAL_SLEEP_TIMEOUT_MS) {
            const void *sleep_sources[] = {
                s_sleep_gif_cache,
                s_sleep2_gif_cache,
            };
            size_t sleep_index = 0;
            const void *src = NULL;

            _ensure_random_seeded();
            sleep_index = (size_t)(rand() % (sizeof(sleep_sources) / sizeof(sleep_sources[0])));
            src = sleep_sources[sleep_index];
            if (src == NULL) {
                src = _get_asset_src(sleep_index == 0 ? ASSERT_PREXI"sleep.gif" : ASSERT_PREXI"sleep2.gif");
            }
            if (src) {
                lv_fast_gif_set_src(vw.emoji, src);
                lv_fast_gif_set_loop_count(vw.emoji, 1);
            }
        } else {
            _play_next_neutral_gif();
        }
    }
}



// static void _arc_menu_show(bool show){
//     int32_t y = lv_obj_get_y(vw.cont_menu);
//     lv_anim_t anim;
//     lv_anim_init(&anim);
//     lv_anim_set_var(&anim, vw.cont_menu);
//     lv_anim_set_time(&anim, 300); // 动画时长300ms，可根据需求调整
//     lv_anim_set_exec_cb(&anim, (lv_anim_exec_xcb_t)lv_obj_set_y);
//     if (show && y > 0)
//     {
//         lv_anim_set_values(&anim, y, 0);
//         lv_anim_start(&anim);
//     }else if (!show && y < LV_HOR_RES)
//     {
//         lv_anim_set_values(&anim, y, LV_HOR_RES);
//         lv_anim_start(&anim);
//     }
// }


static void _root_ges_cb(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);

    if (code == LV_EVENT_GESTURE)
    {
        lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
        if (dir == LV_DIR_TOP)
        {
            lv_indev_wait_release(lv_indev_active());
            cl_arc_menu_show(1);
        }
    }
}

void _create_chat_cont(lv_obj_t *root){
    vw.emoji = lv_fast_gif_create(root);
    // vw.emoji = lv_vpg_create(root);
    lv_obj_align(vw.emoji, LV_ALIGN_CENTER, 0, -20);
    cl_set_emoji("neutral");
    lv_obj_add_event_cb(vw.emoji, _on_emoji_event, LV_EVENT_READY, NULL);

    vw.chat_message = lv_label_create(root);
    lv_obj_set_style_text_font(vw.chat_message, cl_ui_get_font(), 0);
    lv_label_set_text(vw.chat_message, "");
    lv_obj_set_width(vw.chat_message, 220);
    lv_label_set_long_mode(vw.chat_message, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_color(vw.chat_message, lv_color_hex(0x636363), 0);
    lv_obj_align(vw.chat_message, LV_ALIGN_BOTTOM_MID, 0, -40);
    //文字居中对齐
    lv_obj_set_style_text_align(vw.chat_message, LV_TEXT_ALIGN_CENTER, 0);


    vw.status = lv_label_create(root);
    lv_obj_align(vw.status, LV_ALIGN_TOP_MID, 0, 20);
    lv_label_set_text(vw.status, " ");
    lv_obj_set_style_text_font(vw.status, cl_ui_get_font(), 0);
    lv_obj_set_style_text_color(vw.status, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_text_align(vw.status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(vw.status, 120);
    lv_label_set_long_mode(vw.status, LV_LABEL_LONG_SCROLL);

    vw.listen = lv_vpg_create(root);
    lv_obj_align(vw.listen, LV_ALIGN_TOP_MID, 0, 10);
    _set_vpg_asset_or_img(vw.listen, ASSERT_PREXI"listen.vpg", &icon_mic);
    if (vw.standby)
    {
        lv_obj_add_flag(vw.listen, LV_OBJ_FLAG_HIDDEN);
    }
}


static void _create_menu_cont(lv_obj_t *root){
    lv_obj_t *cont_menu = lv_obj_create(root);
    vw.cont_menu = cont_menu;
    lv_obj_set_style_border_width(cont_menu, 0, 0);
    lv_obj_set_size(cont_menu, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_bg_opa(cont_menu, LV_OPA_40, 0);
    lv_obj_set_style_bg_color(cont_menu, lv_color_black(), 0);
    lv_obj_set_pos(cont_menu, 0, LV_VER_RES);

    lv_obj_t *arc_menu = lv_arc_menu_create(cont_menu);
    lv_obj_set_size(arc_menu, 240, 240);
    lv_obj_center(arc_menu);
    // lv_arc_menu_add_btn(arc_menu, &icon_alarm_28, _alarm_click);
    lv_arc_menu_add_btn(arc_menu, &icon_setting_28, NULL);
    // lv_arc_menu_add_btn(arc_menu, &icon_music_28, _music_click);
    // lv_arc_menu_add_btn(arc_menu, &icon_video_28, _video_click);
    // lv_arc_menu_add_btn(arc_menu, &icon_image_28, _img_click);
    lv_arc_menu_add_btn(arc_menu, &icon_countdown_32, NULL);

    // lv_obj_add_event_cb(cont_menu, _menu_event_cb, LV_EVENT_CLICKED, NULL);
}

home_view_t* home_view_create(lv_obj_t *root)
{
    s_current_emoji = NULL;
#ifndef SIMULATOR
    _warmup_home_asset_cache();
#endif
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_bg_color(root, lv_color_black(),0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(root, LV_SCROLLBAR_MODE_OFF);
    lv_obj_center(root);


    _create_chat_cont(root);
    // _create_menu_cont(root);

    lv_obj_add_event_cb(root, _on_btn_cb, CL_UI_EVENT_BUTTON, NULL);
    lv_obj_add_event_cb(root, _root_ges_cb, LV_EVENT_GESTURE, NULL);
    lv_obj_add_event_cb(root, _root_ges_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_GESTURE_BUBBLE);

#ifdef SIMULATOR
    lv_label_set_text(vw.chat_message, UI_HELLO_MY_FRIEND);
#endif

    return &vw;
}

void home_view_delete(void)
{
    s_current_emoji = NULL;
}

void home_view_reset_sleep_timer(void)
{
    s_neutral_start_tick = lv_tick_get();
    if (s_current_emoji != NULL && strcmp(s_current_emoji, "neutral") == 0) {
        s_neutral_first_play = true;
        s_neutral_force_idle_next = false;
        _play_next_neutral_gif();
    }
}

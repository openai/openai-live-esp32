#include "lvgl.h"
#include "cl_ui.h"
#include "assets/lang_config.h"
#include "vw_setting.h"
#include "lv_toast/lv_toast.h"
#include <esp_app_desc.h>

static setting_view_t vw;

#define TAG "vw_setting"

LV_IMG_DECLARE(icon_confirm_24)

LV_IMG_DECLARE(icon_power_64)
LV_IMG_DECLARE(icon_play_64)
LV_IMG_DECLARE(icon_pair_64)
LV_IMG_DECLARE(icon_about_64)
LV_IMG_DECLARE(icon_ai_64)

static void _on_btn_cb(lv_event_t *e)
{
    if (!vw.is_act) return;

    cl_button_t *btn = (cl_button_t*)lv_event_get_param(e);
    if (!btn) return;

    if (btn->id == CL_UI_KEY_POWER && btn->event == CL_BTN_CLICK)
    {
        if (!lv_obj_has_flag(vw.cont_autoplay, LV_OBJ_FLAG_HIDDEN))
        {
            lv_obj_add_flag(vw.cont_autoplay, LV_OBJ_FLAG_HIDDEN);
        }else if (!lv_obj_has_flag(vw.cont_pair, LV_OBJ_FLAG_HIDDEN))
        {
            lv_obj_add_flag(vw.cont_pair, LV_OBJ_FLAG_HIDDEN);
        }else if (!lv_obj_has_flag(vw.cont_about, LV_OBJ_FLAG_HIDDEN))
        {
            lv_obj_add_flag(vw.cont_about, LV_OBJ_FLAG_HIDDEN);
        } else {
            page_change("home");
        }
    }

}


static void _on_ges_btn(lv_event_t *e){
    lv_event_code_t code = lv_event_get_code(e);
    if (lv_indev_get_gesture_dir(lv_indev_active()) == LV_DIR_RIGHT)
    {
        lv_indev_wait_release(lv_indev_active());
        if (!lv_obj_has_flag(vw.cont_autoplay, LV_OBJ_FLAG_HIDDEN))
        {
            lv_obj_add_flag(vw.cont_autoplay, LV_OBJ_FLAG_HIDDEN);
        }else if (!lv_obj_has_flag(vw.cont_pair, LV_OBJ_FLAG_HIDDEN))
        {
            lv_obj_add_flag(vw.cont_pair, LV_OBJ_FLAG_HIDDEN);
        }else if (!lv_obj_has_flag(vw.cont_about, LV_OBJ_FLAG_HIDDEN))
        {
            lv_obj_add_flag(vw.cont_about, LV_OBJ_FLAG_HIDDEN);
        } else {
            page_change("home");
        }
    }
}


static lv_obj_t* creat_setting_item(lv_obj_t * parent, void *icon_src, const char *title, void (*on_click)(lv_event_t* e))
{

    lv_obj_t *priv = NULL;
    int count = lv_obj_get_child_count(parent);
    if (count != 0)
    {
        priv = lv_obj_get_child(parent, count-1);
    }


    // 创建容器，布局水平排列，宽度和父容器一样
    lv_obj_t *cont = lv_button_create(parent);
    lv_obj_set_size(cont, 300, 80);
    lv_obj_set_style_pad_all(cont, 5, 0);
    lv_obj_set_style_border_width(cont, 0, 0);
    lv_obj_set_style_bg_opa(cont, 200, 0);
    lv_obj_set_style_bg_color(cont, lv_color_hex(0x383838), 0);
    lv_obj_set_style_radius(cont, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_shadow_width(cont, 0, 0);
    lv_obj_set_style_shadow_opa(cont, LV_OPA_TRANSP, 0);
    lv_obj_set_style_shadow_ofs_x(cont, 0, 0);
    lv_obj_set_style_shadow_ofs_y(cont, 0, 0);


    lv_obj_t *icon = lv_img_create(cont);
    lv_img_set_src(icon, icon_src);
    lv_obj_align(icon, LV_ALIGN_LEFT_MID, 2, 0);

    lv_obj_t *label = lv_label_create(cont);
    lv_obj_set_style_text_font(label, cl_ui_get_font(), 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_label_set_text(label, title);
    lv_obj_align_to(label, icon, LV_ALIGN_OUT_RIGHT_MID, 10, 0);

    if (on_click != NULL)
    {
        lv_obj_add_event_cb(cont, on_click, LV_EVENT_CLICKED, cont);
    }
    return cont;
    // 点击事件
    // lv_obj_add_event_cb(cont, alarm_long_press_cb, LV_EVENT_LONG_PRESSED, alarm);
}

static void _on_switch_ai_change(lv_event_t *e){
    lv_obj_t *sw = lv_event_get_current_target(e);
    int val = lv_obj_has_state(sw, LV_STATE_CHECKED) ? 1 : 0;
    xz_setting_set_int("ai_enable", val);
    lv_toast_show(UI_RESTART_REQUIRED, 1500);
}

// 带开关的设置行(图标+标题+右侧switch), 与 creat_setting_item 风格一致但不整行可点
static lv_obj_t* creat_setting_switch(lv_obj_t *parent, void *icon_src, const char *title, bool checked, lv_event_cb_t on_change)
{
    lv_obj_t *cont = lv_obj_create(parent);
    lv_obj_set_size(cont, 300, 80);
    lv_obj_set_style_pad_all(cont, 5, 0);
    lv_obj_set_style_border_width(cont, 0, 0);
    lv_obj_set_style_bg_opa(cont, 200, 0);
    lv_obj_set_style_bg_color(cont, lv_color_hex(0x383838), 0);
    lv_obj_set_style_radius(cont, LV_RADIUS_CIRCLE, 0);
    lv_obj_clear_flag(cont, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *icon = lv_img_create(cont);
    lv_img_set_src(icon, icon_src);
    lv_obj_align(icon, LV_ALIGN_LEFT_MID, 2, 0);

    lv_obj_t *label = lv_label_create(cont);
    lv_obj_set_style_text_font(label, cl_ui_get_font(), 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_label_set_text(label, title);
    lv_obj_align_to(label, icon, LV_ALIGN_OUT_RIGHT_MID, 10, 0);

    lv_obj_t *sw = lv_switch_create(cont);
    lv_obj_set_size(sw, 70, 36);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -6, 0);
    lv_obj_set_style_bg_color(sw, lv_color_hex(0x5a5a5a), LV_PART_MAIN | LV_STATE_DEFAULT);
    if (checked) {
        lv_obj_add_state(sw, LV_STATE_CHECKED);
    }
    if (on_change != NULL) {
        lv_obj_add_event_cb(sw, on_change, LV_EVENT_VALUE_CHANGED, NULL);
    }
    return cont;
}

static void _on_sleep_menu(lv_event_t *e){
    page_change("setting_sleep");
}

static void _on_dev_menu(lv_event_t *e){
    page_change("setting_dev");
}

static void _on_play_menu(lv_event_t *e){

    if (lv_obj_has_flag(vw.cont_autoplay, LV_OBJ_FLAG_HIDDEN))
    {
        lv_obj_scroll_to_y(vw.cont_autoplay, 0, LV_ANIM_OFF);
        lv_obj_clear_flag(vw.cont_autoplay, LV_OBJ_FLAG_HIDDEN);
    }
}

static void _on_pair_menu(lv_event_t *e){

    if (lv_obj_has_flag(vw.cont_pair, LV_OBJ_FLAG_HIDDEN))
    {
        lv_obj_clear_flag(vw.cont_pair, LV_OBJ_FLAG_HIDDEN);
    }
}
static void _on_about_menu(lv_event_t *e){

    if (lv_obj_has_flag(vw.cont_about, LV_OBJ_FLAG_HIDDEN))
    {
        lv_obj_clear_flag(vw.cont_about, LV_OBJ_FLAG_HIDDEN);
    }
}

static void _on_slider_img_auto_set_value_change(lv_event_t *e){
    lv_obj_t *slider = lv_event_get_current_target(e);
    lv_obj_t *label = lv_event_get_user_data(e);
    int val = (int)lv_slider_get_value(slider);
    vw.auto_play_time = val;
    lv_label_set_text_fmt(label, "%d", (int)lv_slider_get_value(slider));
}


static void _on_img_play_click(lv_event_t *e){
    lv_obj_t *switch_obj = lv_event_get_current_target(e);
    lv_obj_t *cont = lv_event_get_user_data(e);
    if (cont == NULL)
    {
        return;
    }
    lv_obj_t *roller = lv_obj_get_child(cont, 1);
    lv_roller_set_selected(roller, vw.auto_play_time, LV_ANIM_OFF);
    lv_obj_clear_flag(cont, LV_OBJ_FLAG_HIDDEN);
}

static void _on_time_cont_ges(lv_event_t *e){
    lv_obj_t *cont = lv_event_get_target(e);
    // lv_obj_t *roller = lv_obj_get_child(cont, 1);
    lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
    if (dir  == LV_DIR_RIGHT)
    {
        lv_indev_wait_release(lv_indev_active());
        lv_obj_add_flag(cont, LV_OBJ_FLAG_HIDDEN);
    }
}

static void _on_time_set_accept(lv_event_t *e){
    lv_obj_t *btn = lv_event_get_target(e);
    lv_obj_t *cont = lv_obj_get_parent(btn);
    lv_obj_t *roller = lv_obj_get_child(cont, 1);
    vw.auto_play_time = lv_roller_get_selected(roller);
    lv_obj_add_flag(cont, LV_OBJ_FLAG_HIDDEN);
    if (vw.auto_play_time == 0)
    {
        lv_label_set_text(vw.label_auto_play_time, UI_NEVER);
    }else{
        lv_label_set_text_fmt(vw.label_auto_play_time, UI_SECONDS_FMT, vw.auto_play_time);
    }


}

static void _on_switch_anim_auto_change(lv_event_t *e){
    lv_obj_t *switch_obj = lv_event_get_current_target(e);
    if (lv_obj_has_state(switch_obj, LV_STATE_CHECKED)) {
        vw.auto_play_anim_time = 1;
    } else {
        vw.auto_play_anim_time = 0;
    }
}

static void create_fade_overlay(lv_obj_t *parent)
{

    // 创建顶部渐变覆盖层（从黑色到透明）
    lv_obj_t *top_fade = lv_obj_create(parent);
    lv_obj_set_size(top_fade, 280, 100);
    lv_obj_align(top_fade, LV_ALIGN_TOP_MID, 0, 38);
    lv_obj_set_style_bg_color(top_fade, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_grad_color(top_fade, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_grad_dir(top_fade, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_stop(top_fade, 20, 0);
    lv_obj_set_style_bg_grad_stop(top_fade, 255, 0);
    lv_obj_set_style_bg_main_opa(top_fade, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_grad_opa(top_fade, LV_OPA_0, 0);
    lv_obj_set_style_border_width(top_fade, 0, 0);
    lv_obj_clear_flag(top_fade, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(top_fade, LV_OBJ_FLAG_CLICKABLE);

    // 创建底部渐变覆盖层（从透明到黑色）
    lv_obj_t *bottom_fade = lv_obj_create(parent);
    lv_obj_set_size(bottom_fade, 300, 40);
    lv_obj_align(bottom_fade, LV_ALIGN_BOTTOM_MID, 0, -30);
    lv_obj_set_style_bg_color(bottom_fade, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_grad_color(bottom_fade, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_grad_dir(bottom_fade, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_stop(bottom_fade, 20, 0);
    lv_obj_set_style_bg_grad_stop(bottom_fade, 255, 0);
    lv_obj_set_style_bg_main_opa(bottom_fade, LV_OPA_60, 0);
    lv_obj_set_style_bg_grad_opa(bottom_fade, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(bottom_fade, 0, 0);
    lv_obj_clear_flag(bottom_fade, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(bottom_fade, LV_OBJ_FLAG_CLICKABLE);
}

static lv_obj_t *_create_autoplay_setting_cont(lv_obj_t *parent){
    lv_obj_t* main_cont = lv_obj_create(parent);
    lv_obj_center(main_cont);
    lv_obj_set_size(main_cont, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_border_width(main_cont, 0, 0);
    lv_obj_set_style_bg_color(main_cont, lv_color_hex(0x000000), 0);
    lv_obj_set_style_radius(main_cont, 0, 0);
    lv_obj_set_style_pad_left(main_cont, 0, 0);
    lv_obj_set_scroll_dir(main_cont, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(main_cont, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(main_cont, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(main_cont, 40,0);
    lv_obj_set_flex_align(main_cont, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *title = lv_label_create(main_cont);
    lv_obj_set_size(title, 280, 30);
    lv_obj_set_style_border_width(title, 0, 0);
    lv_obj_set_style_text_font(title, cl_ui_get_font(), 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0xffffff), 0);
    lv_label_set_text(title, UI_AUTOPLAY);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);

    // 图片自动播放
    lv_obj_t *cont_img_auto = lv_obj_create(main_cont);
    lv_obj_set_size(cont_img_auto, 280, 80);
    lv_obj_set_style_border_width(cont_img_auto, 0, 0);
    lv_obj_clear_flag(cont_img_auto, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(cont_img_auto, lv_color_hex(0x222222), 0);
    lv_obj_set_style_radius(cont_img_auto, LV_RADIUS_CIRCLE, 0);
    lv_obj_add_flag(cont_img_auto, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *label_img_auto = lv_label_create(cont_img_auto);
    lv_obj_align(label_img_auto, LV_ALIGN_TOP_LEFT, 10, -3);
    lv_obj_set_style_text_font(label_img_auto, cl_ui_get_font(), 0);
    lv_obj_set_style_text_color(label_img_auto, lv_color_hex(0xffffff), 0);
    lv_label_set_text(label_img_auto, UI_IMAGES);

    lv_obj_t *label_img_auto_time = lv_label_create(cont_img_auto);
    lv_obj_align(label_img_auto_time, LV_ALIGN_BOTTOM_LEFT, 15, 5);
    lv_obj_set_style_text_font(label_img_auto_time, cl_ui_get_font(), 0);
    lv_obj_set_style_text_color(label_img_auto_time, lv_color_hex(0xaaaaaa), 0);
    lv_label_set_text(label_img_auto_time, UI_NEVER);
    vw.label_auto_play_time = label_img_auto_time;

    // 时间设置容器
    lv_obj_t *cont_time_set = lv_obj_create(parent);
    lv_obj_add_flag(cont_time_set, LV_OBJ_FLAG_HIDDEN);
    lv_obj_center(cont_time_set);
    lv_obj_set_size(cont_time_set, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_border_width(cont_time_set, 0, 0);
    lv_obj_set_style_bg_color(cont_time_set, lv_color_hex(0x000000), 0);
    lv_obj_t *title1 = lv_label_create(cont_time_set);
    lv_obj_set_size(title1, 280, 30);
    lv_obj_set_style_border_width(title1, 0, 0);
    lv_obj_set_style_text_font(title1, cl_ui_get_font(), 0);
    lv_obj_set_style_text_color(title1, lv_color_hex(0xffffff), 0);
    lv_label_set_text(title1, UI_INTERVAL_SECONDS);
    lv_obj_set_style_text_align(title1, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(title1, LV_ALIGN_TOP_MID, 0, 10);

    // 创建一个roller，数字1-60
    lv_obj_t *roller = lv_roller_create(cont_time_set);
    lv_obj_set_size(roller, 140, 160);
    lv_obj_set_style_bg_color(roller, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_color(roller, lv_color_hex(0x000000), LV_PART_SELECTED);
    lv_obj_set_style_bg_opa(roller, LV_OPA_COVER, LV_PART_SELECTED);
    lv_obj_set_style_border_width(roller, 0, 0);
    lv_obj_set_style_text_line_space(roller, 32, LV_PART_MAIN);
    lv_obj_set_style_radius(roller, LV_RADIUS_CIRCLE, 0);
    lv_obj_align(roller, LV_ALIGN_CENTER, 0, 0);

    // 第一个选项对应存储值 0，后面的选项与秒数一致。
    static const char *roller_options =
        UI_NEVER "\n"
        "01\n02\n03\n04\n05\n06\n07\n08\n09\n10\n"
        "11\n12\n13\n14\n15\n16\n17\n18\n19\n20\n"
        "21\n22\n23\n24\n25\n26\n27\n28\n29\n30\n"
        "31\n32\n33\n34\n35\n36\n37\n38\n39\n40\n"
        "41\n42\n43\n44\n45\n46\n47\n48\n49\n50\n"
        "51\n52\n53\n54\n55\n56\n57\n58\n59\n60";

    lv_roller_set_options(roller, roller_options, LV_ROLLER_MODE_NORMAL);
    // 首项是本地化文字，数字专用字体无法显示。
    lv_obj_set_style_text_font(roller, cl_ui_get_font(), 0);
    lv_obj_set_style_text_font(roller, cl_ui_get_font(), LV_PART_SELECTED);
    lv_roller_set_visible_row_count(roller, 3);
    lv_obj_set_style_text_color(roller, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_color(roller, lv_color_hex(0xFFFFFF), LV_PART_SELECTED);
    create_fade_overlay(cont_time_set);

    lv_obj_t *btn_confirm = lv_btn_create(cont_time_set);
    lv_obj_set_size(btn_confirm, 70, 70);
    lv_obj_align(btn_confirm, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_set_style_shadow_width(btn_confirm, 0, 0);
    lv_obj_set_style_bg_color(btn_confirm, lv_color_hex(0x0080FF), 0);
    lv_obj_set_style_bg_opa(btn_confirm, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(btn_confirm, LV_RADIUS_CIRCLE, 0);

    lv_obj_t *icon_confirm = lv_img_create(btn_confirm);
    lv_obj_center(icon_confirm);
    lv_img_set_src(icon_confirm, &icon_confirm_24);

    lv_obj_add_event_cb(btn_confirm, _on_time_set_accept, LV_EVENT_SHORT_CLICKED, NULL);


    lv_obj_add_event_cb(cont_time_set, _on_time_cont_ges, LV_EVENT_GESTURE, NULL);
    lv_obj_clear_flag(cont_time_set, LV_OBJ_FLAG_GESTURE_BUBBLE);


    // 动画自动播放
    lv_obj_t *cont_anim_auto = lv_obj_create(main_cont);
    lv_obj_align_to(cont_anim_auto, cont_img_auto, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 20);
    lv_obj_set_size(cont_anim_auto, 280, 80);
    lv_obj_set_style_border_width(cont_anim_auto, 0, 0);
    lv_obj_set_style_bg_color(cont_anim_auto, lv_color_hex(0x222222), 0);
    lv_obj_set_style_radius(cont_anim_auto, LV_RADIUS_CIRCLE, 0);

    lv_obj_t *label_anim_auto = lv_label_create(cont_anim_auto);
    lv_obj_align(label_anim_auto, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_text_font(label_anim_auto, cl_ui_get_font(), 0);
    lv_obj_set_style_text_color(label_anim_auto, lv_color_hex(0xffffff), 0);
    lv_label_set_text(label_anim_auto, UI_ANIMATION);

    lv_obj_t *switch_anim_auto = lv_switch_create(cont_anim_auto);
    lv_obj_set_size(switch_anim_auto, 80, 40);
    lv_obj_align(switch_anim_auto, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_set_style_bg_color(switch_anim_auto, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_radius(switch_anim_auto, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(switch_anim_auto, 0, 0);
    lv_obj_set_style_border_color(switch_anim_auto, lv_color_hex(0xffffff), 0);
    /* 关闭状态下使用灰底 + 白色圆点，保持开启时默认配色 */
    lv_obj_set_style_bg_color(switch_anim_auto, lv_color_hex(0x5a5a5a), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(switch_anim_auto, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(switch_anim_auto, lv_color_hex(0xffffff), LV_PART_KNOB | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(switch_anim_auto, LV_OPA_COVER, LV_PART_KNOB | LV_STATE_DEFAULT);


    lv_obj_t *blank = lv_obj_create(main_cont);
    lv_obj_set_size(blank, LV_HOR_RES, 100);
    lv_obj_set_style_bg_color(blank, lv_color_hex(0x000000), 0);
    lv_obj_set_style_border_width(blank, 0, 0);
    lv_obj_set_style_radius(blank, 0, 0);
    lv_obj_align(blank, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_align_to(blank, cont_anim_auto, LV_ALIGN_OUT_BOTTOM_MID, 0, 20);

    vw.auto_play_time = xz_setting_get_int("img_play", 0);
    vw.auto_play_anim_time = xz_setting_get_int("anim_play", 0);
    if (vw.auto_play_time > 0)
    {
        lv_label_set_text_fmt(label_img_auto_time, UI_SECONDS_FMT, vw.auto_play_time);
    }

    if (vw.auto_play_anim_time > 0)
    {
        lv_obj_add_state(switch_anim_auto, LV_STATE_CHECKED);
    }

    lv_obj_add_event_cb(switch_anim_auto, _on_switch_anim_auto_change, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(cont_img_auto, _on_img_play_click, LV_EVENT_SHORT_CLICKED, cont_time_set);
    lv_obj_add_flag(main_cont, LV_OBJ_FLAG_HIDDEN);
    return main_cont;
}

static void _on_btn_debug(lv_event_t *e){
    int id = (intptr_t)lv_event_get_user_data(e);
    static int count1 = 0, count2 = 0;
    static int32_t last_tick = 0;
    int32_t tick = lv_tick_get();
    // ESP_LOGI(TAG, "button id: %d, count1: %d, count2: %d", id, count1, count2);

    if (id == 1) {
        if (tick - last_tick > 1000) {
            count1 = 1;
        } else {
            count1++;
        }
        last_tick = tick;
        count2 = 0; // 每次点ID=1都清空ID=2计数
        if (count1 == 3) {
            // 三连击 1 成功后，可开始点 2
            // 可以插入 id=1 三连击达成的视觉/逻辑反馈
        }
    } else if (id == 2) {
        // 只有在1刚好点满三次后，2才可计数

    // ESP_LOGW(TAG, "button id: %d, count1: %d, count2: %d", id, count1, count2);
        if (count1 >= 3) {
            if (tick - last_tick > 1000) {
                count1 = 0;
                count2 = 0;
            } else {
                count2++;
            }
            last_tick = tick;
            if (count2 == 3) {
                lv_toast_show(UI_DEBUG_MODE, 1000);
                xz_setting_set_int("debug", 1);
            }else if (count2 >= 10)
            {
                count1 = 0;
                count2 = 0;
                last_tick = 0;
                lv_toast_show(UI_DEBUG_MODE_1, 1000);
                xz_setting_set_int("debug", 3);
            }
        } else {
            // 如果1没到三下，点2就清空状态
            count1 = 0;
            count2 = 0;
            last_tick = 0;
        }
    }
}

static void _on_dialog_accept(lv_event_t *e)
{
    // 可根据需求在这里处理“确定”事件
    reset_wifi_configuation();
    lv_obj_add_flag(vw.cont_pair, LV_OBJ_FLAG_HIDDEN);
}

static void _on_dialog_cancel(lv_event_t *e)
{
    // 可根据需求在这里处理“确定”事件
    lv_obj_add_flag(vw.cont_pair, LV_OBJ_FLAG_HIDDEN);
}


static void _create_dialog(lv_obj_t *parent){
    lv_obj_t *cont = lv_obj_create(parent);
    vw.cont_pair = cont;
    lv_obj_set_style_bg_color(cont, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(cont, LV_OPA_40, 0);
    lv_obj_set_size(cont, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_pad_bottom(cont, 0, 0);
    lv_obj_set_style_border_width(cont, 0, 0);
    lv_obj_add_flag(cont, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *dialog = lv_obj_create(cont);
    lv_obj_set_width(dialog, 250);
    lv_obj_set_style_pad_all(dialog, 0, 0);
    lv_obj_set_style_pad_top(dialog, 15, 0);
    lv_obj_set_style_bg_color(dialog, lv_color_hex(0x333333), 0);
    lv_obj_set_style_bg_opa(dialog, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(dialog, 20, 0);
    lv_obj_set_style_pad_bottom(dialog, 10, 0);
    lv_obj_set_style_border_width(dialog, 0, 0);
    lv_obj_center(dialog);

    lv_obj_t *label = lv_label_create(dialog);
    lv_obj_set_style_text_color(label, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_text_font(label, cl_ui_get_font(), 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP); // 自动换行
    lv_obj_set_width(label, LV_PCT(90));
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(label, UI_ENTER_WIFI_SETUP);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 0);

    lv_obj_set_style_min_height(dialog, 100, 0);
    lv_obj_set_style_max_height(dialog, 200, 0);
    lv_obj_set_height(dialog, LV_SIZE_CONTENT);
    // // 创建一个容器用于放置两个按钮，并设置为水平居中
    lv_obj_t *btn_row = lv_obj_create(dialog);
    lv_obj_remove_style_all(btn_row);
    lv_obj_set_style_pad_all(btn_row, 0, 0);
    lv_obj_set_width(btn_row, LV_PCT(100));
    lv_obj_set_height(btn_row, 40);
    lv_obj_align_to(btn_row, label, LV_ALIGN_OUT_BOTTOM_MID, 0, 10);
    lv_obj_set_style_pad_row(btn_row, 10, 0);
    lv_obj_set_flex_flow(btn_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btn_row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_bg_opa(btn_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(btn_row, 0, 0);
    lv_obj_set_style_border_width(btn_row, 0, 0);

    // 左按钮
    lv_obj_t *btn_left = lv_btn_create(btn_row);
    lv_obj_align_to(btn_left, label, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 80);
    lv_obj_set_width(btn_left, 96);
    lv_obj_set_height(btn_left, 40);
    lv_obj_center(btn_left);
    lv_obj_t *lbl_left = lv_label_create(btn_left);
    lv_obj_set_style_text_font(lbl_left, cl_ui_get_font(), 0);
    lv_label_set_text(lbl_left, UI_CANCEL);
    lv_obj_center(lbl_left);

    // 右按钮
    lv_obj_t *btn_right = lv_btn_create(btn_row);
    lv_obj_set_width(btn_right, 96);
    lv_obj_set_height(btn_right, 40);
    lv_obj_center(btn_right);
    lv_obj_t *lbl_right = lv_label_create(btn_right);
    lv_obj_set_style_text_font(lbl_right, cl_ui_get_font(), 0);
    lv_label_set_text(lbl_right, UI_CONFIRM);
    lv_obj_center(lbl_right);

    // 按钮回调（如需实现，可在此处添加事件）
    lv_obj_add_event_cb(btn_right, _on_dialog_accept, LV_EVENT_SHORT_CLICKED, NULL);
    lv_obj_add_event_cb(btn_left, _on_dialog_cancel, LV_EVENT_SHORT_CLICKED, NULL);

}

// 解析 __DATE__ 宏并转换为 yyyy-mm-dd 格式
static const char* get_build_date_iso(void) {
    static char date_str[11];
    const char* month_names[] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };

    // __DATE__ 格式: "Mmm dd yyyy"
    int month = 1;
    for (int i = 0; i < 12; i++) {
        if (__DATE__[0] == month_names[i][0] &&
            __DATE__[1] == month_names[i][1] &&
            __DATE__[2] == month_names[i][2]) {
            month = i + 1;
            break;
        }
    }

    snprintf(date_str, sizeof(date_str), "%c%c%c%c-%02d-%c%c",
             __DATE__[7], __DATE__[8], __DATE__[9], __DATE__[10],
             month,
             __DATE__[4] == ' ' ? '0' : __DATE__[4],
             __DATE__[5]);

    return date_str;
}

// 创建信息项
static lv_obj_t* create_info_item(lv_obj_t * parent, const char* label_text, const char* value_text)
{
    lv_obj_t *priv = lv_obj_get_child(parent, -1);

    lv_obj_t * cont = lv_obj_create(parent);
    lv_obj_set_size(cont, 260, 80);
    lv_obj_clear_flag(cont, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(cont, 0, 0);
    lv_obj_set_style_border_width(cont, 0, 0);
    lv_obj_set_style_bg_color(cont, lv_color_hex(0x000000), 0);
    lv_obj_set_style_radius(cont, 0, 0);

    // 标签
    lv_obj_t * label = lv_label_create(cont);
    lv_label_set_text(label, label_text);
    lv_obj_align(label, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(label, cl_ui_get_font(), 0);

    // 值
    lv_obj_t * value = lv_label_create(cont);
    lv_obj_set_style_max_width(value, 260, 0);
    lv_label_set_text(value, value_text);
    lv_obj_set_style_text_color(value, lv_color_hex(0xacacac), 0);
    lv_obj_set_style_text_font(value, cl_ui_get_font(), 0);
    lv_obj_align_to(value, label, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 4);
    lv_label_set_long_mode(value, LV_LABEL_LONG_SCROLL_CIRCULAR);

    if (priv != NULL)
    {
        lv_obj_align_to(cont, priv, LV_ALIGN_OUT_BOTTOM_MID, 0, 40);
    } else {
        lv_obj_align(cont, LV_ALIGN_TOP_MID, 0, 0);
    }

    return cont;

}

static lv_obj_t *_create_info_cont(lv_obj_t *parent){
    // 主内容区
    lv_obj_t* main_cont = lv_obj_create(parent);
    lv_obj_center(main_cont);
    lv_obj_set_size(main_cont, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_border_width(main_cont, 0, 0);
    lv_obj_set_style_bg_color(main_cont, lv_color_hex(0x000000), 0);
    lv_obj_set_style_radius(main_cont, 0, 0);
    lv_obj_set_style_pad_left(main_cont, 0, 0);
    lv_obj_set_scroll_dir(main_cont, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(main_cont, LV_SCROLLBAR_MODE_OFF);

    // title
    lv_obj_t *title = lv_label_create(main_cont);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 20);
    lv_obj_set_style_border_width(title, 0, 0);
    lv_obj_set_style_text_font(title, cl_ui_get_font(), 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0xffffff), 0);
    lv_label_set_text(title, UI_ABOUT);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);

    create_info_item(main_cont, UI_MODEL, "MZ33");

    // 创建系统信息项
    const esp_app_desc_t *app_desc = esp_app_get_description();
    lv_obj_t *ver_label = create_info_item(main_cont, UI_SOFTWARE_VERSION, app_desc->version);
    create_info_item(main_cont, UI_BUILD_DATE, get_build_date_iso());
    lv_obj_t *info_id =  create_info_item(main_cont, "MAC", xz_sys_get_mac());

#ifndef SIMULATOR
    lv_obj_t *click_btn = lv_btn_create(info_id);
    lv_obj_set_style_bg_opa(click_btn, 0, 0);
    lv_obj_set_style_shadow_width(click_btn, 0, 0);
    lv_obj_set_size(click_btn, 200, 30);
    lv_obj_center(click_btn);
    lv_obj_add_event_cb(click_btn, _on_btn_debug, LV_EVENT_CLICKED, (void*)1);

    click_btn = lv_btn_create(ver_label);
    lv_obj_set_style_bg_opa(click_btn, 0, 0);
    lv_obj_set_style_shadow_width(click_btn, 0, 0);
    lv_obj_set_size(click_btn, 200, 30);
    lv_obj_center(click_btn);
    lv_obj_add_event_cb(click_btn, _on_btn_debug, LV_EVENT_CLICKED, (void*)2);

#endif

    lv_obj_t *blank = lv_obj_create(main_cont);
    lv_obj_set_size(blank, LV_HOR_RES, 100);
    lv_obj_set_style_bg_color(blank, lv_color_hex(0x000000), 0);
    lv_obj_set_style_border_width(blank, 0, 0);
    lv_obj_set_style_radius(blank, 0, 0);
    lv_obj_align(blank, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_align_to(blank, info_id, LV_ALIGN_OUT_BOTTOM_MID, 0, 30);
    lv_obj_add_flag(main_cont, LV_OBJ_FLAG_HIDDEN);
    return main_cont;
}

// static void _on_dev_mode_sw(lv_event_t *e)
// {
//     lv_obj_t *sw = lv_event_get_current_target(e);
//     if (lv_obj_has_state(sw, LV_STATE_CHECKED)) {
//         vw.usb_mode = 1;
//         lv_obj_add_state(sw, LV_STATE_DISABLED);
// #ifndef SIMULATOR
//         extern void zw_sdcard_usb_msc_enable();
//         zw_sdcard_usb_msc_enable();
// #endif

//     }
// }

// static lv_obj_t *_creat_usb_cont(lv_obj_t *parent){
//     lv_obj_t *cont_dev_mode = lv_obj_create(parent);
//     lv_obj_align(cont_dev_mode, LV_ALIGN_TOP_MID, 0, 80);
//     lv_obj_set_size(cont_dev_mode, 300, 80);
//     lv_obj_set_style_border_width(cont_dev_mode, 0, 0);
//     lv_obj_set_style_bg_color(cont_dev_mode, lv_color_hex(0x222222), 0);
//     lv_obj_set_style_radius(cont_dev_mode, LV_RADIUS_CIRCLE, 0);

//     lv_obj_t *label_dev_mode = lv_label_create(cont_dev_mode);
//     lv_obj_align(label_dev_mode, LV_ALIGN_LEFT_MID, 65, 0);
//     lv_obj_set_style_text_font(label_dev_mode, &font_noto_28_4, 0);
//     lv_obj_set_style_text_color(label_dev_mode, lv_color_hex(0xffffff), 0);
//     lv_label_set_text(label_dev_mode, "U盘");

//     lv_obj_t *switch_dev_mode = lv_switch_create(cont_dev_mode);
//     lv_obj_set_size(switch_dev_mode, 80, 40);
//     lv_obj_align(switch_dev_mode, LV_ALIGN_RIGHT_MID, 0, 0);
//     lv_obj_set_style_bg_color(switch_dev_mode, lv_color_hex(0xffffff), 0);
//     lv_obj_set_style_radius(switch_dev_mode, LV_RADIUS_CIRCLE, 0);
//     lv_obj_set_style_border_width(switch_dev_mode, 0, 0);
//     lv_obj_set_style_border_color(switch_dev_mode, lv_color_hex(0xffffff), 0);
//     /* 关闭状态下使用灰底 + 白色圆点，保持开启时默认配色 */
//     lv_obj_set_style_bg_color(switch_dev_mode, lv_color_hex(0x5a5a5a), LV_PART_MAIN | LV_STATE_DEFAULT);
//     lv_obj_set_style_bg_opa(switch_dev_mode, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
//     lv_obj_set_style_bg_color(switch_dev_mode, lv_color_hex(0xffffff), LV_PART_KNOB | LV_STATE_DEFAULT);
//     lv_obj_set_style_bg_opa(switch_dev_mode, LV_OPA_COVER, LV_PART_KNOB | LV_STATE_DEFAULT);
//     lv_obj_add_event_cb(switch_dev_mode, _on_dev_mode_sw, LV_EVENT_VALUE_CHANGED, NULL);

//     if (vw.usb_mode == 1)
//     {
//         lv_obj_add_state(switch_dev_mode, LV_STATE_CHECKED);
//         lv_obj_add_state(switch_dev_mode, LV_STATE_DISABLED);
//     }

//     return cont_dev_mode;
// }

setting_view_t* setting_view_create(lv_obj_t *root)
{
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_bg_color(root, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);

    // 新建一个cont，使用flex纵向布局
    lv_obj_t *cont = lv_obj_create(root);
    lv_obj_set_size(cont, LV_PCT(100), LV_PCT(100));  // 填满父容器
    lv_obj_set_style_border_width(cont, 0, 0);
    lv_obj_set_style_bg_opa(cont, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_top(cont, 30, 0);
    lv_obj_set_scrollbar_mode(cont, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(cont, LV_FLEX_FLOW_COLUMN); // 纵向flex布局
    lv_obj_set_flex_align(cont, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *label = lv_label_create(cont);
    lv_obj_set_height(label, 40);
    lv_obj_set_style_text_font(label, cl_ui_get_font(), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(0xFFFFFF), 0);
    lv_label_set_text(label, UI_SETTINGS);

    creat_setting_switch(cont, &icon_ai_64, UI_AI_MODE, xz_setting_get_int("ai_enable", 1) != 0, _on_switch_ai_change);
    creat_setting_item(cont, &icon_power_64, UI_AUTO_OFF, _on_sleep_menu);
    // creat_setting_item(cont, &icon_play_64, "自动播放", _on_play_menu);
    creat_setting_item(cont, &icon_pair_64, UI_WIFI_SETUP, _on_pair_menu);
    creat_setting_item(cont, &icon_about_64, UI_ABOUT, _on_about_menu);

    _create_dialog(root);
    // _creat_usb_cont(cont);

    vw.cont_autoplay = _create_autoplay_setting_cont(root);
    vw.cont_about = _create_info_cont(root);
    lv_obj_add_event_cb(root, _on_btn_cb, CL_UI_EVENT_BUTTON, NULL);
    lv_obj_add_event_cb(root, _on_ges_btn, LV_EVENT_GESTURE, NULL);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_GESTURE_BUBBLE);

    return &vw;
}

void setting_view_delete(void)
{
    xz_setting_set_int("img_play", vw.auto_play_time);
    xz_setting_set_int("anim_play", vw.auto_play_anim_time);
}

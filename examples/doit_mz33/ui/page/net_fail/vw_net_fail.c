#include "lvgl.h"
#include "cl_ui.h"
#include "assets/lang_config.h"
#include "vw_net_fail.h"
#ifndef SIMULATOR
#include "vb_adapter.h"
#endif

static net_fail_view_t vw;

#define TAG "vw_net_fail"

static void _disable_ai_click(lv_event_t *e)
{
    if (!vw.is_act) return;
    // 持久关闭AI, 回传选择2; 主任务结束联网后进纯离线idle(不联网/不响应唤醒)
    xz_setting_set_int("ai_enable", 0);
    page_change("home");
    net_fail_set_choice(2);
}

static void _cancel_click(lv_event_t *e)
{
    if (!vw.is_act) return;
    // 取消: 回传选择1, 主任务回退到原来的配网流程
    page_change("home");
    net_fail_set_choice(1);
}

net_fail_view_t* net_fail_view_create(lv_obj_t *root)
{
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_bg_color(root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = lv_label_create(root);
    lv_obj_set_style_text_font(title, cl_ui_get_font(), 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0xffffff), 0);
    lv_label_set_text(title, UI_NETWORK_FAILED);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 60);

    // 关闭AI
    lv_obj_t *btn_disable = lv_btn_create(root);
    lv_obj_set_style_radius(btn_disable, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_size(btn_disable, 180, 60);
    lv_obj_set_style_shadow_width(btn_disable, 0, 0);
    lv_obj_align(btn_disable, LV_ALIGN_CENTER, 0, 0);
    lv_obj_t *lbl_disable = lv_label_create(btn_disable);
    lv_obj_set_style_text_font(lbl_disable, cl_ui_get_font(), 0);
    lv_obj_set_style_text_color(lbl_disable, lv_color_white(), 0);
    lv_label_set_text(lbl_disable, UI_DISABLE_AI);
    lv_obj_center(lbl_disable);
    lv_obj_add_event_cb(btn_disable, _disable_ai_click, LV_EVENT_SHORT_CLICKED, NULL);

    // 取消(走原配网流程)
    lv_obj_t *btn_cancel = lv_btn_create(root);
    lv_obj_set_style_radius(btn_cancel, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_size(btn_cancel, 180, 60);
    lv_obj_set_style_shadow_width(btn_cancel, 0, 0);
    lv_obj_set_style_bg_color(btn_cancel, lv_color_hex(0x5a5a5a), 0);
    lv_obj_align(btn_cancel, LV_ALIGN_CENTER, 0, 80);
    lv_obj_t *lbl_cancel = lv_label_create(btn_cancel);
    lv_obj_set_style_text_font(lbl_cancel, cl_ui_get_font(), 0);
    lv_obj_set_style_text_color(lbl_cancel, lv_color_white(), 0);
    lv_label_set_text(lbl_cancel, UI_CANCEL);
    lv_obj_center(lbl_cancel);
    lv_obj_add_event_cb(btn_cancel, _cancel_click, LV_EVENT_SHORT_CLICKED, NULL);

    return &vw;
}

void net_fail_view_delete(void)
{
}

#include "lvgl.h"
#include "cl_ui.h"
#include "vw_power_off.h"
#include "lv_vpg/lv_vpg.h"
#ifndef SIMULATOR
#include "mz_mmap_assets.h"
#endif
#ifndef SIMULATOR
#include <driver/gpio.h>
#endif



static power_off_view_t vw;

#define TAG "vw_power_off"

static void _on_vpg_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *vpg = lv_event_get_target(e);
    if (code == LV_EVENT_CANCEL)
    {
#ifndef SIMULATOR
        gpio_set_direction(GPIO_NUM_0, GPIO_MODE_OUTPUT);
        gpio_set_level(GPIO_NUM_0, 0);
#endif
    }else{
        uint32_t *is_progress = (uint32_t *)lv_event_get_param(e);
        lv_vpg_set_src(vpg, NULL);
        *is_progress = 1;
#ifndef SIMULATOR
        gpio_set_direction(GPIO_NUM_0, GPIO_MODE_OUTPUT);
        gpio_set_level(GPIO_NUM_0, 0);
#endif
    }

}

static void _on_btn_cb(lv_event_t *e) {
    if (!vw.is_act) return;
    cl_button_t *btn = (cl_button_t*)lv_event_get_param(e);
    if (!btn) return;
    btn->stop_propagate = 1;
}

power_off_view_t* power_off_view_create(lv_obj_t *root)
{
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_bg_color(root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *vpg = lv_vpg_create(root);
    lv_obj_add_event_cb(vpg, _on_vpg_event_cb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(vpg, _on_vpg_event_cb, LV_EVENT_CANCEL, NULL);
#ifndef SIMULATOR
    {
        const lv_image_dsc_t *src = mz_mmap_assets_get_image("SYS/pwr_off.vpg");
        if (src != NULL) {
            lv_vpg_set_src(vpg, src);
        } else {
            gpio_set_direction(GPIO_NUM_0, GPIO_MODE_OUTPUT);
            gpio_set_level(GPIO_NUM_0, 0);
        }
    }
#else
    lv_vpg_set_src(vpg, "P:/SYS/poweroff.vpg");
#endif
    lv_obj_center(vpg);

    lv_obj_add_event_cb(root, _on_btn_cb, CL_UI_EVENT_BUTTON, NULL);
    return &vw;
}

void power_off_view_delete(void)
{
    /* 如需释放资源在此处理 */
}

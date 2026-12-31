#include "lvgl.h"
#include "cl_ui.h"
#include "pg_startup.h"
#include "vw_startup.h"
#ifndef SIMULATOR
#include "vb_adapter.h"
#endif

static startup_pg_t pg;

// void onTimer(lv_timer_t* timer)
// {
//     page_base_t* page_base = (page_base_t *)lv_timer_get_user_data(timer);
//     page_manager_t *manager = page_base->manager;

//     page_change("home");
// }


static void on_custom_attr_config(page_base_t *self)
{
    page_set_custom_cache_enable(self, false);
    page_set_custom_load_anim_type(self, LOAD_ANIM_NONE, 100, lv_anim_path_ease_out);
}

/* Page load */
static void on_view_load(page_base_t *self)
{
    // startup_model_init(); // 如有模型初始化可放开
    pg.view = startup_view_create(self->root);

    // lv_timer_t* timer = lv_timer_create(onTimer, 6000, self);
    // lv_timer_set_repeat_count(timer, 1);
}

/* Page load complete */
static void on_view_did_load(page_base_t *self)
{
#ifndef SIMULATOR
    vb_api_set_tone_index(VB_TONE_POWER_ON);
#endif
}

/* Page will be displayed soon  */
static void on_view_will_appear(page_base_t *self)
{
}

/* The page is displayed  */
static void on_view_did_appear(page_base_t *self)
{
    pg.view->is_act = 1;
}

/* Page is about to disappear */
static void on_view_will_disappear(page_base_t *self)
{
    pg.view->is_act = 0;
}

/* Page disappeared complete  */
static void on_view_did_disappear(page_base_t *self)
{
}

/* Page uninstall complete  */
static void on_view_did_unload(page_base_t *self)
{
    startup_view_delete();
}

static page_vtable_t page_param = {
    .on_custom_attr_config = on_custom_attr_config,
    .on_view_load          = on_view_load,
    .on_view_did_load      = on_view_did_load,
    .on_view_will_appear   = on_view_will_appear,
    .on_view_did_appear    = on_view_did_appear,
    .on_view_will_disappear= on_view_will_disappear,
    .on_view_did_disappear = on_view_did_disappear,
    .on_view_did_unload    = on_view_did_unload,
};

page_vtable_t* startup_create(const char *name)
{
    pg.page_param = &page_param;
    pg.name = name;
    return pg.page_param;
}

REGIST_PAGE(startup)

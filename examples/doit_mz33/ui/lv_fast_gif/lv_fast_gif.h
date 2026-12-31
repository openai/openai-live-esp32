/**
 * @file lv_fast_gif.h
 */

#ifndef LV_FAST_GIF_H
#define LV_FAST_GIF_H

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"

typedef struct lv_fast_gif_t lv_fast_gif_t;
LV_ATTRIBUTE_EXTERN_DATA extern const lv_obj_class_t lv_fast_gif_class;

lv_obj_t * lv_fast_gif_create(lv_obj_t * parent);
void lv_fast_gif_set_src(lv_obj_t * obj, const void * src);
void lv_fast_gif_restart(lv_obj_t * obj);
void lv_fast_gif_pause(lv_obj_t * obj);
void lv_fast_gif_resume(lv_obj_t * obj);
bool lv_fast_gif_is_loaded(lv_obj_t * obj);
int32_t lv_fast_gif_get_loop_count(lv_obj_t * obj);
void lv_fast_gif_set_loop_count(lv_obj_t * obj, int32_t count);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* LV_FAST_GIF_H */

#ifndef __NET_FAIL_VIEW_H__
#define __NET_FAIL_VIEW_H__

#include "lvgl.h"

typedef struct
{
    uint8_t is_act;
} net_fail_view_t;

net_fail_view_t* net_fail_view_create(lv_obj_t *root);
void net_fail_view_delete(void);

#endif /* __NET_FAIL_VIEW_H__ */

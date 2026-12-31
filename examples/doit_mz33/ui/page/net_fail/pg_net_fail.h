#ifndef __PG_NET_FAIL_H__
#define __PG_NET_FAIL_H__

#include "page_manager.h"
#include "vw_net_fail.h"

typedef struct
{
    const char* name;
    page_vtable_t* page_param;
    net_fail_view_t* view;
} net_fail_pg_t;

page_vtable_t* net_fail_create(const char* name);

#endif /* __PG_NET_FAIL_H__ */

// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <errno.h>
// Load Picolibc's declaration before the SDK installs its errno alias.
#undef errno
// The SDK peer's address and multicast helpers require IPv6 and IGMP types.
#define CFG_IPV6 1
#include "lwipopts.h"
#undef LWIP_IGMP
#define LWIP_IGMP 1
#undef LWIP_PROVIDE_ERRNO
#define LWIP_ERRNO_STDINCLUDE 1
#define LWIP_SOCKET_SET_ERRNO 1

extern unsigned char live_lwip_heap[];
#define LWIP_RAM_HEAP_POINTER live_lwip_heap

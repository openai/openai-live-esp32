// SPDX-License-Identifier: Apache-2.0
#include "compiler/compiler_ld.h"
#include "lwip/opt.h"

// lwIP's internal allocator needs space for two block headers and alignment.
ATTR_NOINIT_PSRAM_SECTION
unsigned char
    live_lwip_heap[LWIP_MEM_ALIGN_BUFFER(LWIP_MEM_ALIGN_SIZE(MEM_SIZE) + 32U)];

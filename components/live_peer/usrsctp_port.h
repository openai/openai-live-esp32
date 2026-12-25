#pragma once
#include <errno.h>
#include <stdint.h>
#include <sys/socket.h>
/* usrsctp still uses sizeof(struct ip) for conservative overhead accounting
 * in its AF_CONN-only build. No IP header is parsed or emitted by this port. */
struct ip {
  uint8_t header[20];
};
#ifndef IPPORT_RESERVED
#define IPPORT_RESERVED 1024
#endif
#ifndef UIO_MAXIOV
#define UIO_MAXIOV 16
#endif
#ifndef ERESTART
#define ERESTART EINTR
#endif
#ifndef CMSG_ALIGN
#define CMSG_ALIGN(n) (((n) + sizeof(size_t) - 1) & ~(sizeof(size_t) - 1))
#endif

#ifdef LIVE_PEER_PREFER_PSRAM_TAGS
/* Only sctp_pcb.c. TIME_WAIT verification-tag blocks can outlive multiple
 * associations. Keep their lifetime and ordinary free() intact, preferring
 * external RAM for these cold blocks and leaving packet allocations alone. */
#include "esp_heap_caps.h"
#include <netinet/sctp_os.h>
struct sctp_tagblock;
#undef SCTP_MALLOC
#define SCTP_MALLOC(var, type, size, name)                                     \
  do {                                                                         \
    if (_Generic((type)0, struct sctp_tagblock *: 1, default: 0)) {            \
      (var) = (type)heap_caps_malloc_prefer(                                   \
          (size), 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_8BIT);    \
    } else {                                                                   \
      MALLOC(var, type, size, name, M_NOWAIT);                                 \
    }                                                                          \
  } while (0)
#endif

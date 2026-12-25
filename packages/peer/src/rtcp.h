#ifndef LIVE_PEER_RTCP_H
#define LIVE_PEER_RTCP_H
#include "peer_connection.h"
#include <stddef.h>
#include <stdint.h>
int rtcp_probe(uint8_t *, size_t);
int rtcp_validate(const uint8_t *, size_t);
typedef struct {
  PeerReceiverReport audio, video;
  int pli;
} RtcpFeedback;
int rtcp_parse_feedback(const uint8_t *, size_t, uint32_t audio, uint32_t video,
                        RtcpFeedback *);
#endif

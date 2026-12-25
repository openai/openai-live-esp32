#include "rtcp.h"
#include "wire.h"
int rtcp_probe(uint8_t *p, size_t n) {
  return p && n >= 4 && (p[0] >> 6) == 2 && p[1] >= 192 && p[1] <= 223;
}
static void read_report(PeerReceiverReport *r, const uint8_t *b) {
  /* At most one observation per stream per authenticated datagram. */
  if (r->reports)
    return;
  uint32_t loss = wire_u32(b + 4);
  r->reports = 1;
  r->fraction_lost = b[4];
  r->cumulative_lost =
      (int32_t)(loss & 0xffffff) - ((loss & 0x800000) ? 0x1000000 : 0);
  r->highest_sequence = wire_u32(b + 8);
  r->jitter = wire_u32(b + 12);
}

int rtcp_parse_feedback(const uint8_t *p, size_t n, uint32_t audio,
                        uint32_t video, RtcpFeedback *out) {
  RtcpFeedback feedback = {0};
  if (!p || n < 4)
    return -1;
  for (size_t pos = 0; pos < n;) {
    if (n - pos < 4 || (p[pos] >> 6) != 2 || p[pos + 1] < 192 ||
        p[pos + 1] > 223)
      return -1;
    size_t size = 4 * ((size_t)wire_u16(p + pos + 2) + 1), used = size;
    if (size > n - pos)
      return -1;
    if (p[pos] & 32) {
      if (pos + size != n || !p[n - 1] || (p[n - 1] & 3) || p[n - 1] > size - 4)
        return -1;
      used -= p[n - 1];
    }
    size_t count = p[pos] & 31;
    switch (p[pos + 1]) {
    case 200:
    case 201: {
      size_t offset = p[pos + 1] == 200 ? 28 : 8;
      if (used < offset + 24 * count)
        return -1;
      for (size_t i = 0; i < count; ++i) {
        const uint8_t *b = p + pos + offset + 24 * i;
        uint32_t target = wire_u32(b);
        if (audio && target == audio)
          read_report(&feedback.audio, b);
        if (video && target == video)
          read_report(&feedback.video, b);
      }
      break;
    }
    case 203:
      if (used < 4 + 4 * count)
        return -1;
      break;
    case 204:
    case 205:
    case 206:
      if (used < 12)
        return -1;
      if (p[pos + 1] == 206 && count == 1 && used == 12 && video &&
          wire_u32(p + pos + 8) == video)
        feedback.pli = 1;
      break;
    case 207:
      if (used < 8)
        return -1;
      break;
    default:
      break; /* Unimplemented report types have no side effects. */
    }
    pos += size;
  }
  if (out)
    *out = feedback;
  return 0;
}

int rtcp_validate(const uint8_t *p, size_t n) {
  return rtcp_parse_feedback(p, n, 0, 0, NULL);
}

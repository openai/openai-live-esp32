#include "instant_connect.hpp"
#include "preconnect.hpp"
#include <cassert>
#include <initializer_list>

struct FakeTls {
  bool allocated = false, alive = true, allocate_ok = true;
  int progress = 0, begins = 0, closes = 0;
  bool begin() {
    assert(!allocated);
    ++begins;
    return allocated = allocate_ok;
  }
  int poll() {
    assert(allocated);
    return progress;
  }
  bool healthy() { return alive; }
  void close() {
    if (allocated)
      ++closes;
    allocated = false;
  }
  int release() {
    assert(allocated);
    allocated = false;
    return 1;
  }
};
using Cache = live_https::Preconnect<FakeTls>;
using State = Cache::State;

// Poll an idle device like the controller does, with a 500 ms handshake.
static int warmups(Cache &cache, int64_t from, int64_t to) {
  const int before = cache.transport.begins;
  for (int64_t now = from; now < to;) {
    cache.transport.progress =
        cache.state == State::Connecting && now - cache.started_at >= 500;
    cache.idle(now, 1, true);
    now += cache.state == State::Connecting ? 20 : 250;
  }
  return cache.transport.begins - before;
}

static void idle_deadline() {
  constexpr int64_t limit = Cache::IDLE_LIMIT_MS;
  constexpr int64_t minute = 60000;
  for (int minutes : {4, 6, 30}) {
    Cache cache;
    const int64_t now = minutes * minute;
    warmups(cache, 0, now);
    cache.validate(now, 1, true);
    // No cached transport means Start can use its normal HTTPS path.
    assert(cache.take() == (minutes == 4 ? 1 : 0));
    assert(!cache.transport.allocated);
    cache.touch(now); // Session completion or explicit re-enable.
    cache.idle(now, 1, true);
    assert(cache.transport.allocated);
  }

  for (int progress : {0, 1}) {
    Cache cache;
    cache.transport.progress = 1;
    cache.idle(0, 1, true);
    cache.transport.progress = progress;
    cache.idle(limit - 1, 1, true);
    assert(cache.state == (progress ? State::Ready : State::Connecting));
    cache.idle(limit, 1, true);
    assert(cache.state == State::Empty && !cache.transport.allocated);
    assert(cache.transport.closes == 2 && cache.transport.begins == 2);
    cache.idle(limit + Cache::TIMEOUT_MS, 1, true);
    assert(cache.transport.begins == 2);
    cache.idle(limit + Cache::TIMEOUT_MS + 1, 3, true); // New network.
    assert(cache.transport.begins == 3 && cache.transport.allocated);
  }

  // Start joined the pending handshake before the deadline. Completing it
  // must not open a second connection or throw away the usable transport.
  Cache joining;
  joining.transport.progress = 1;
  joining.idle(0, 1, true);
  joining.transport.progress = 0;
  joining.idle(limit - 1, 1, true);
  joining.validate(limit - 1, 1, true);
  joining.transport.progress = 1;
  joining.advance(limit + 1);
  joining.validate(limit + 1, 1, true);
  assert(joining.take() == 1 && joining.transport.begins == 2);

  // Failed attempts and their backoff must not prolong the idle window.
  Cache failing;
  failing.transport.allocate_ok = false;
  failing.idle(0, 1, true);
  failing.idle(limit - 1, 1, true);
  failing.idle(limit + Cache::RETRY_MS, 1, true);
  assert(failing.transport.begins == 2);
}

int main() {
  idle_deadline();
  // An unattended device keeps a socket warm, then stops opening new ones.
  constexpr int64_t hour = 60 * 60 * 1000;
  Cache unattended;
  const int first = warmups(unattended, 0, Cache::IDLE_LIMIT_MS);
  assert(first > 1);
  assert(warmups(unattended, Cache::IDLE_LIMIT_MS + 20, hour) == 0);
  assert(unattended.state == State::Empty);
  unattended.touch(hour); // A session ended, or the application re-enabled it.
  assert(warmups(unattended, hour, 2 * hour) == first);

  live_https::Ticket ticket;
  assert(!ticket.usable(1, 123, 0));
  ticket.set(1, 4000, 100);
  assert(ticket.usable(1, 123, 101));
  assert(!ticket.usable(1, 3970, 102));
  assert(!ticket.usable(2, 123, 103));
  assert(!ticket.usable(3, 123, 104));
  assert(!ticket.usable(1, 123, 3600000100LL));
  // Hardware regression: a 14-second-old idle TLS connection passed the
  // health probe, then closed during POST. A healthy probe alone must not
  // allow reuse that close to the observed upstream idle timeout.
  Cache aged;
  aged.transport.progress = 1;
  aged.idle(0, 1, true);
  aged.validate(14000, 1, true);
  assert(aged.take() == 0 && aged.transport.closes == 1);

  Cache c;
  c.idle(0, 1, false);
  c.idle(0, 2, true); // No IP: never open a socket.
  assert(c.transport.begins == 0);
  c.idle(10, 3, true);
  assert(c.state == State::Connecting);
  assert(c.take() == 0); // Start must not consume unfinished TLS.
  c.advance(20);
  assert(c.transport.begins == 1); // Early Start joins the same attempt.
  c.transport.progress = 1;
  c.advance(30);
  assert(c.state == State::Ready);
  c.validate(40, 3, true);
  assert(c.take() == 1);
  assert(c.take() == 0); // Ownership transfers exactly once.
  assert(!c.transport.allocated && c.transport.closes == 0);

  c.idle(50, 3, true);
  c.validate(60, 7, true); // Missed loss/reacquisition, same availability bit.
  assert(c.state == State::Empty && c.transport.closes == 1);
  c.transport.progress = 0;
  c.idle(70, 7, true);
  c.validate(80, 8, true); // Loss during handshake.
  assert(c.state == State::Empty && c.transport.closes == 2);
  c.idle(90, 9, true);
  c.validate(100, 9, false); // App closes mid-handshake.
  assert(c.state == State::Empty && c.transport.closes == 3);

  c.transport.progress = 1;
  c.idle(110, 9, true);
  c.validate(110 + Cache::MAX_AGE_MS - 1, 9, true);
  assert(c.state == State::Ready);
  c.validate(110 + Cache::MAX_AGE_MS, 9, true);
  assert(c.state == State::Empty && c.transport.closes == 4);
  c.idle(50000, 9, true);
  c.transport.alive = false; // Peer closes an idle connection early.
  c.validate(50001, 9, true);
  assert(c.take() == 0 && c.transport.closes == 5);

  c.transport.alive = true;
  c.transport.progress = -1;
  c.idle(60000, 9, true);
  const int failed_begins = c.transport.begins;
  c.idle(60001, 9, true);
  assert(c.state == State::Empty && c.transport.begins == failed_begins);
  c.transport.progress = 0;
  c.idle(60000 + Cache::RETRY_MS, 9, true);
  assert(c.state == State::Connecting);
  c.advance(60000 + Cache::RETRY_MS + Cache::TIMEOUT_MS);
  assert(c.state == State::Empty && !c.transport.allocated);
  c.idle(95001, 9, true);
  assert(c.transport.begins == failed_begins + 1); // Timeout also backs off.
  c.idle(95002, 11, true); // New network bypasses previous network's backoff.
  assert(c.transport.begins == failed_begins + 2);
  c.clear();
  c.transport.allocate_ok = false;
  c.idle(100000, 11, true);
  assert(c.state == State::Empty && !c.transport.allocated);
  const int allocation_begins = c.transport.begins;
  c.idle(100001, 11, true);
  assert(c.transport.begins == allocation_begins);
}

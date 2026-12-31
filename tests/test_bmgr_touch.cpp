#include "Controls.hpp"
#include "Tap.hpp"
#include <cassert>

using board::Tap;

static Tap ready(uint32_t t = 0) {
  Tap tap;
  assert(!tap.sample(t, 0));
  assert(!tap.sample(t + 100, 0));
  return tap;
}

static bool release(Tap &tap, uint32_t ms) {
  assert(!tap.sample(ms, 0));
  assert(!tap.sample(ms + 99, 0));
  return tap.sample(ms + 100, 0);
}

static void check_input_age() {
  using board::InputTime;
  const InputTime key{5000, 5000};
  assert(key.fresh(5350, 4999));
  assert(!key.fresh(5351, 4999));
  assert(!key.fresh(5001, 5000)); // Last millisecond of a diagnostic.
  assert(!key.fresh(5002, 5001));

  // A tap spanning the end of the diagnostic must not start a call either.
  auto tap = ready();
  assert(!tap.sample(4999, 1));
  assert(release(tap, 5010));
  const InputTime gesture{tap.started_at(), 5110};
  assert(!gesture.fresh(5111, 5000));
  assert(gesture.fresh(5111, 4998));

  constexpr uint64_t wrap = uint64_t{1} << 32;
  const InputTime before{UINT32_MAX, UINT32_MAX}, after{0, 0};
  assert(before.fresh(wrap + 349, wrap - 2));
  assert(!before.fresh(wrap + 350, wrap - 2));
  assert(!before.fresh(wrap + 1, wrap));
  assert(after.fresh(wrap + 1, wrap - 1));
  assert(!after.fresh(wrap + 1, wrap));
  assert(after.fresh(wrap + 1, 0)); // A cutoff from boot must not repeat.
}

int main() {
  check_input_age();
  Tap tap;
  // Ignore a contact already present at boot but accept a single report after
  // release.
  assert(!tap.sample(0, 1));
  assert(!tap.sample(25, 1));
  assert(!release(tap, 50));
  assert(!tap.sample(175, 1));
  assert(release(tap, 200));

  // A missed frame during a press must not toggle. A real release fires once.
  assert(!tap.sample(325, 1, 1024, 600));
  assert(!tap.sample(350, 1, 1006, 600));
  assert(!tap.sample(375, 0));
  assert(!tap.sample(450, 1, 1024, 600));
  assert(release(tap, 475));
  assert(!tap.sample(600, 0));
  assert(!tap.sample(625, 1));
  assert(!tap.sample(650, 1));
  assert(release(tap, 675));

  for (unsigned duration = 550; duration <= 551; ++duration) {
    tap = ready();
    for (unsigned t = 125; t < 675; t += 25)
      assert(!tap.sample(t, 1));
    assert(release(tap, 125 + duration) == (duration == 550));
  }

  // A rejected gesture stays rejected even if one finger returns to its origin.
  for (int reason = 0; reason < 5; ++reason) {
    tap = ready();
    assert(!tap.sample(125, 1));
    assert(!tap.sample(150, 1));
    switch (reason) {
    case 0:
      assert(!tap.sample(175, 2));
      break;
    case 1:
      assert(!tap.sample(175, 1, 23, 23));
      break;
    case 2:
      assert(!tap.sample(175, 1, 33, 0));
      break;
    case 3:
      assert(!tap.sample(175, 1, 65535, 65535));
      break;
    case 4:
      tap.reset();
      break; // I/O error
    }
    assert(!tap.sample(200, 1));
    assert(!tap.sample(225, 1));
    assert(!release(tap, 250));
  }

  // No fresh report is not a release. A confirmed zero needs no further IRQ.
  tap = ready();
  assert(!tap.sample(125, 1));
  assert(!tap.sample(150, 1));
  assert(!tap.settle(250));
  assert(!tap.sample(275, 0));
  assert(tap.settle(375));
  assert(!tap.settle(400));
  assert(!tap.sample(425, 1));
  assert(!tap.sample(450, 1));
  assert(!release(tap, 601)); // stalled reader

  // ACK-only idle can precede the first touch. ACKs cannot end a hold.
  tap = Tap{};
  assert(!tap.settle(0));
  assert(!tap.settle(100));
  assert(!tap.sample(120, 1));
  assert(!tap.settle(232));
  assert(!tap.sample(240, 0));
  assert(tap.settle(340));
  assert(!tap.settle(350));
  tap = Tap{};
  assert(!tap.settle(0));
  assert(!tap.sample(20, 1));
  assert(!tap.settle(200));
  assert(!tap.sample(250, 1));
  assert(!release(tap, 260));

  // The 32-bit millisecond clock wraps during the gesture.
  tap = ready(UINT32_MAX - 150);
  assert(!tap.sample(UINT32_MAX - 15, 1));
  assert(!tap.sample(4, 1));
  assert(release(tap, 29));
}

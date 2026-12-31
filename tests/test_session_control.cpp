#include "session_control.hpp"
#include <atomic>
#include <cassert>
#include <thread>

using live_voice::SessionControl;

// Like the Mosaico button, toggle from the status visible to the GUI.
static void toggle(SessionControl &controls) {
  bool busy, muted;
  controls.snapshot(busy, muted);
  assert(busy);
  controls.set_muted(!muted);
}

static void check_frame(const SessionControl &controls, bool silent) {
  int16_t pcm[] = {-32768, 7, 32767};
  controls.silence_if_muted(pcm);
  assert(pcm[0] == (silent ? 0 : -32768));
  assert(pcm[1] == (silent ? 0 : 7));
  assert(pcm[2] == (silent ? 0 : 32767));
}

// Race a GUI task against Start. Each round starts with the previous mute
// still set. The first busy snapshot must see it cleared, and the new press
// must survive the return from try_start().
static void toggle_at_start() {
  SessionControl controls;
  controls.set_muted(true);
  constexpr unsigned rounds = 1000;
  std::atomic<unsigned> pressed{0}, finished{0};
  std::thread button([&] {
    for (unsigned i = 1; i <= rounds; ++i) {
      bool busy, muted;
      do {
        controls.snapshot(busy, muted);
        if (!busy)
          std::this_thread::yield();
      } while (!busy);
      assert(!muted);
      controls.set_muted(!muted);
      pressed = i;
      while (finished < i)
        std::this_thread::yield();
    }
  });
  for (unsigned i = 1; i <= rounds; ++i) {
    assert(controls.try_start());
    while (pressed < i)
      std::this_thread::yield();
    assert(controls.muted());
    controls.finish();
    finished = i;
  }
  button.join();
}

int main() {
  toggle_at_start();

  SessionControl controls;
  assert(!controls.busy());
  controls.set_muted(true); // An idle request does not mute the next session.
  assert(controls.try_start());
  assert(!controls.muted());

  // Press as soon as Start is visible, before the controller has run.
  toggle(controls);
  assert(controls.muted());
  assert(!controls.try_start());
  assert(!controls.try_diagnostic());

  // Delayed controller startup clears its status, but the first captured
  // frame must already be silent, even before session.started.
  bool busy = false, muted = false;
  controls.snapshot(busy, muted);
  assert(busy && muted);
  check_frame(controls, true);
  controls.finish();

  // A reconnect starts unmuted. Two presses during connection must cancel
  // even if neither command has been sent to the server.
  assert(controls.try_start());
  check_frame(controls, false);
  toggle(controls);
  assert(controls.muted());
  toggle(controls);
  assert(!controls.muted());
  check_frame(controls, false);

  // A stale controller snapshot cannot override a more recent unmute.
  muted = true;
  controls.snapshot(busy, muted);
  assert(busy && !muted);
  controls.finish();

  assert(controls.try_diagnostic());
  assert(!controls.try_start());
  controls.finish();
  assert(controls.try_start());
  assert(!controls.muted());
}

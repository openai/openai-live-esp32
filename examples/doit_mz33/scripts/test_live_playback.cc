#include "live_playback.h"
#include <array>
#include <cassert>

int main() {
    LivePlayback player;
    std::array<int16_t, 480> quiet{}, speech{};
    quiet.fill(4);
    speech[83] = -900;
    for (int i = 0; i < 50; ++i) {
        assert(player.Accept(quiet.data(), quiet.size(), i * 20000));
    }
    assert(!player.Speaking(1000000));
    assert(!player.Interrupt(1000000));

    // 首次预缓冲 120 ms，紧跟一个 20 ms 包，不能只按最后收包时间估算。
    std::array<int16_t, 2880> initial{};
    initial.back() = 1024;
    assert(player.Accept(initial.data(), initial.size(), 1000000));
    assert(player.Accept(speech.data(), speech.size(), 1000000));
    assert(player.Speaking(1500000));
    assert(player.Accept(quiet.data(), quiet.size(), 1510000));
    assert(!player.Speaking(1540000));

    assert(player.Accept(speech.data(), speech.size(), 2000000));
    assert(player.Interrupt(2000001));
    assert(!player.Speaking(2000001));
    assert(!player.Interrupt(2000002));
    assert(!player.Accept(speech.data(), speech.size(), 2300000));
    assert(!player.Accept(quiet.data(), quiet.size(), 2500000));
    assert(player.Discarding(2600000));
    assert(!player.Speaking(2600000));
    assert(player.Accept(speech.data(), speech.size(), 2800000));
    assert(player.Speaking(2800000));
    player = {};
    assert(!player.Speaking(2800001));
    assert(!player.Discarding(2800001));
}

#pragma once

#include <cstdint>

namespace t_keyboard_face {
enum class State {
    Idle, Working, Waiting, Blocked, Thinking, Done, Happy, Laugh, Shy,
    Surprised, Confused, Angry, Sad, Drowsy, Sleep, Curious, Smug, Focused,
    Blink, Wink, Nod, Shake, Spin, Bounce
};
void init();
void set(State state);
void cycle();
void set_cycle_speed(uint8_t level);
uint8_t cycle_speed();
void update();
}

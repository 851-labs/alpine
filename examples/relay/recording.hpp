#pragma once
#include "session.hpp"

namespace orbit {
// Fixed controller commands shared by the regression and the window. The
// recording never consults live targets, timings or feature state.
struct Leg { int duration, steering_ticks; bool cash; };
inline constexpr Leg recording[] = {
    {100, 20, false}, {96,-57, false}, {92,-55, false}, {88, 55, true},
    { 84, 60, false}, {80,-24, true},  {76, -3, true},  {72,  1, false},
    { 68,-50, true},  {64, 57, false}, {60,-34, false}, {60, 59, true},
    { 60,-57, false}, {60,-59, false}, {60,-58, false}, {60,-30, true},
    { 60,-53, false}, {60, 58, false}, {60, 58, false}, {60,-59, true}
};

inline Session::input_type recorded(std::uint64_t tick) {
    for (auto leg : recording) {
        if (tick < static_cast<std::uint64_t>(leg.duration)) {
            int elapsed = static_cast<int>(tick);
            int turn = elapsed < leg.steering_ticks ? 1 : elapsed < -leg.steering_ticks ? -1 : 0;
            return {turn, leg.cash};
        }
        tick -= leg.duration;
    }
    throw std::runtime_error("recording ended before the last pulse");
}
}

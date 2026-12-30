#pragma once
#include <alpine/world.hpp>
#include "orbit_rt.h"
#include <stdexcept>

namespace orbit {
inline int checked(int value) {
    if (orbit_rt_last_trap_code()) throw std::runtime_error(orbit_rt_last_trap_msg());
    return value;
}

struct Input { int turn = 0; };

struct Pilot {
    int angle = 0;
    template<class View>
    Pilot next(const View&, Input input) const {
        return {checked(orbit_move(angle, input.turn))};
    }
};

struct Pulse {
    int wave = 0, age = 0;
    int period() const { return checked(orbit_period(wave)); }
    int target() const { return checked(orbit_target(wave)); }
    bool arrives() const { return age + 1 == period(); }

    template<class View>
    Pulse next(const View&, Input) const {
        return arrives() ? Pulse{wave + 1, 0} : Pulse{wave, age + 1};
    }
};

struct Score {
    int points = 0, combo = 0, result = 0, hits = 0;
    template<class View>
    Score next(const View& view, Input) const {
        auto& pulse = view.template get<Pulse>();
        if (!pulse.arrives()) return *this;
        int hit = checked(orbit_hit(view.template get<Pilot>().angle, pulse.target()));
        return {checked(orbit_score(points, combo, hit)), hit == 1 ? combo + 1 : 0,
                hit, hits + (hit == 1)};
    }
};

using Game = alpine::World<Input, Pilot, Pulse, Score>;
inline bool finished(const Game& game) { return game.get<Pulse>().wave >= 20; }
}

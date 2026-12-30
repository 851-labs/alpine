#pragma once
#include "game.hpp"
#include "relay.hpp"
#include <algorithm>

namespace orbit {
namespace features = alpine::features::relay;

// Adapt the existing game to a stable feature contract. Only the input
// adapter and totals know about the host. No individual feature is named.
struct Session {
    struct input_type { int turn; bool cash; };
    Game game;
    features::World rules;
    std::uint64_t tick() const { return game.tick(); }

    features::Input step(input_type command) {
        const auto& pulse = game.get<Pulse>();
        features::Input input{};
        if (pulse.arrives()) {
            int angle = game.get<Pilot>().angle;
            int delta = (angle + 120 - pulse.target()) % 120;
            input.offset = std::min(delta, 120 - delta);
            input.contact = checked(orbit_hit(angle, pulse.target()));
            input.cash = command.cash;
        }
        Game next = game;
        next.step({command.turn});
        rules.step(input);
        game = next;
        return input;
    }
};
}

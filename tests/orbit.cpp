#include "game.hpp"
#include <cassert>
#include <cstdio>

int main() {
    using namespace orbit;
    Game game;
    while (!finished(game)) {
        auto& pulse = game.get<Pulse>();
        int diff = (pulse.target() - game.get<Pilot>().angle + 120) % 120;
        game.step({diff == 0 ? 0 : diff <= 60 ? 1 : -1});
    }
    auto score = game.get<Score>();
    std::printf("%llu ticks  %d/20 hits  %d points\n",
                (unsigned long long)game.tick(), score.hits, score.points);
    assert(game.tick() == 1420 && score.hits == 20 && score.points == 580);
}

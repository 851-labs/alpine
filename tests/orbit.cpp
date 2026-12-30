#ifdef NDEBUG
#undef NDEBUG
#endif
#include "game.hpp"
#include "axis_rt.h"
#include <alpine/history.hpp>
#include <cassert>
#include <cstdio>

int main() {
    using namespace orbit;
    alpine::History<Game> predicted(100);
    for (int i=0; i<100; ++i) {
        int turn = alpine_axis_turn(i<13 ? 32000 : 0, 4000);
        assert(!axis_rt_last_trap_code());
        predicted.step({turn});
    }
    assert(predicted.current().get<Score>().hits == 0);
    assert(predicted.correct(98, {1}));
    assert(predicted.current().get<Score>().points == 10);
    assert(predicted.current().tick() == 100);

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

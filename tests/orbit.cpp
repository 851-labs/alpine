#ifdef NDEBUG
#undef NDEBUG
#endif
#include "game.hpp"
#include "axis_rt.h"
#include <alpine/history.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>

// Test-only observation of the existing native host for Blood migration.
static void trace(const char* phase, const orbit::Game& g) {
    auto pulse = g.get<orbit::Pulse>();
    auto score = g.get<orbit::Score>();
    std::printf("%s %llu %d %d %d %d %d %d %d\n", phase,
                static_cast<unsigned long long>(g.tick()), g.get<orbit::Pilot>().angle,
                pulse.wave, pulse.age, score.points, score.combo, score.result, score.hits);
}

int main(int argc, char** argv) {
    const bool tracing = argc == 2 && std::strcmp(argv[1], "--trace") == 0;
    using namespace orbit;
    alpine::History<Game> predicted(100);
    for (int i=0; i<100; ++i) {
        int turn = alpine_axis_turn(i<13 ? 32000 : 0, 4000);
        assert(!axis_rt_last_trap_code());
        predicted.step({turn});
        if (tracing) trace("predict", predicted.current());
    }
    assert(predicted.current().get<Score>().hits == 0);
    assert(predicted.correct(98, {1}));
    assert(predicted.current().get<Score>().points == 10);
    assert(predicted.current().tick() == 100);
    if (tracing) trace("correct", predicted.current());

    Game game;
    alpine::Clock<> clock;
    if (tracing) {
        for (long long ns : {1LL, 16666665LL, 1LL, 4000000LL, 33333333LL, 2312345678LL, -2LL, 0LL, 7681234LL}) {
            auto steps = clock.advance(std::chrono::nanoseconds(ns));
            std::printf("clock %lld %u %u\n", ns, steps, static_cast<unsigned>(clock.fraction()*1e9 + 0.5));
        }
    }
    while (!finished(game)) {
        auto& pulse = game.get<Pulse>();
        int diff = (pulse.target() - game.get<Pilot>().angle + 120) % 120;
        game.step({diff == 0 ? 0 : diff <= 60 ? 1 : -1});
        if (tracing) trace("game", game);
    }
    auto score = game.get<Score>();
    if (!tracing) std::printf("%llu ticks  %d/20 hits  %d points\n",
                (unsigned long long)game.tick(), score.hits, score.points);
    assert(game.tick() == 1420 && score.hits == 20 && score.points == 580);
}

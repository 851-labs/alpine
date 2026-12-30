#ifdef NDEBUG
#undef NDEBUG
#endif
#include <alpine/world.hpp>
#include <alpine/history.hpp>
#include <cassert>
#include <stdexcept>

struct Position {
    int x = 0;
    template<class W>
    Position next(const W&, int step) const { return {x + step}; }
};
struct Trail {
    int x = 0;
    template<class W>
    Trail next(const W& world, int step) const {
        if (!step) throw std::logic_error("cancel");
        return {world.template get<Position>().x};
    }
};

int main() {
    using namespace std::chrono_literals;
    alpine::Clock<> clock;
    unsigned ticks = 0;
    for (int i = 0; i < 1000; ++i) ticks += clock.advance(1ms);
    assert(ticks == 60 && clock.fraction() == 0);
    assert(clock.advance(2s) == 8 && clock.advance(-1ms) == 0);

    alpine::World<int, Position, Trail> a;
    alpine::World<int, Trail, Position> b;
    for (int step : {2, 3}) { a.step(step); b.step(step); }
    assert(a.get<Trail>().x == 2 && b.get<Trail>().x == 2);
    try { a.step(0); assert(false); } catch (const std::logic_error&) {}
    assert(a.tick() == 2 && a.get<Position>().x == 5);
    auto checkpoint = a;
    a.step(8);
    a = checkpoint;
    a.step(4);
    assert(a.get<Position>().x == 9);

    alpine::History<decltype(a)> history(2, a);
    for (int step : {1,2,3}) history.step(step);
    assert(history.oldest() == 4);
    assert(!history.correct(3, 5) && !history.correct(6, 5));
    try { history.correct(4, 0); assert(false); } catch (const std::logic_error&) {}
    assert(history.current().get<Position>().x == 15);
    assert(history.correct(4, 7));
    assert(history.current().get<Trail>().x == 17);
    assert(history.correct(5, 1));
    assert(history.current().get<Position>().x == 18);
    alpine::History<decltype(a)> live(0);
    live.step(1);
    assert(live.oldest() == 1 && !live.correct(0, 2));
}

#include <alpine/world.hpp>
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
}

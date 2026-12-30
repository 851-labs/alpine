#pragma once
#include <alpine/world.hpp>
#include <deque>

namespace alpine {
// A command labeled t advances snapshot t to snapshot t+1.
// Retain a bounded window of pre-step snapshots for late input correction.
template<class Simulation>
class History {
    using Input = typename Simulation::input_type;
    struct Frame { Simulation before; Input input; };
    std::deque<Frame> frames_;
    Simulation now_;
    std::size_t capacity_;
    static_assert(std::is_nothrow_move_assignable_v<Simulation>);
public:
    explicit History(std::size_t capacity, Simulation initial = {})
        : now_(std::move(initial)), capacity_(capacity) {}

    const Simulation& current() const noexcept { return now_; }
    std::uint64_t oldest() const noexcept { return now_.tick() - frames_.size(); }

    void step(const Input& command) {
        if (!capacity_) return now_.step(command);
        Simulation next = now_;
        next.step(command);
        frames_.push_back({now_, command});
        now_ = std::move(next);
        if (frames_.size() > capacity_) frames_.pop_front();
    }

    bool correct(std::uint64_t tick, const Input& replacement) {
        if (tick < oldest() || tick >= now_.tick()) return false;
        // Stage the replay separately. A rejected rule cannot partially
        // rewrite either the current world or its retained inputs.
        auto revised = frames_;
        auto index = static_cast<std::size_t>(tick - oldest());
        revised[index].input = replacement;
        Simulation next = revised[index].before;
        for (; index < revised.size(); ++index) {
            auto& frame = revised[index];
            frame.before = next;
            next.step(frame.input);
        }
        frames_.swap(revised);
        now_ = std::move(next);
        return true;
    }
};
}

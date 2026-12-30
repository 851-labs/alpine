#pragma once
#include <chrono>
#include <cstdint>
#include <tuple>
#include <type_traits>
#include <utility>

namespace alpine {
namespace detail {
template<class...> inline constexpr bool unique = true;
template<class T, class... Rest>
inline constexpr bool unique<T, Rest...> =
    (!std::is_same_v<T, Rest> && ...) && unique<Rest...>;
}

// A system owns one value. All readers see the same completed tick.
template<class Input, class... Systems>
class World {
    static_assert(detail::unique<Systems...>, "duplicate system owner");
    static_assert((std::is_nothrow_move_assignable_v<Systems> && ...));
    std::tuple<Systems...> state_{};
    std::uint64_t tick_ = 0;
public:
    using input_type = Input;
    std::uint64_t tick() const noexcept { return tick_; }

    template<class System>
    const System& get() const noexcept { return std::get<System>(state_); }

    void step(const Input& input) {
        const World& before = *this;
        std::tuple<Systems...> after{before.get<Systems>().next(before, input)...};
        state_ = std::move(after);
        ++tick_;
    }
};

// Preserve fractional ticks without rounding a 60 Hz period to milliseconds.
// Discard excess whole ticks after a stall so presentation can catch up.
template<unsigned Hz = 60, unsigned MaxSteps = 8>
class Clock {
    static_assert(Hz && MaxSteps);
    std::uint64_t phase_ = 0;
    static constexpr std::uint64_t second = 1000000000;
public:
    unsigned advance(std::chrono::nanoseconds elapsed) noexcept {
        if (elapsed.count() <= 0) return 0;
        auto ns = static_cast<std::uint64_t>(elapsed.count());
        phase_ += (ns % second) * Hz;
        auto count = phase_ / second;
        phase_ %= second;
        auto seconds = ns / second;
        if (seconds > MaxSteps / Hz) return MaxSteps;
        count += seconds * Hz;
        return count > MaxSteps ? MaxSteps : static_cast<unsigned>(count);
    }

    double fraction() const noexcept { return double(phase_) / second; }
};
}

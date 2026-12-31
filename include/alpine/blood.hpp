#pragma once

#include <cstdint>
#include <type_traits>

namespace alpine {

// A clean call can still return zero or reject an operation. Interpret the
// value and any output buffers only when the runtime reports no trap.
template<class T>
struct BloodResult {
    T value;
    std::int32_t trap;
    explicit operator bool() const noexcept { return trap == 0; }
};

template<>
struct BloodResult<void> {
    std::int32_t trap;
    explicit operator bool() const noexcept { return trap == 0; }
};

namespace detail {
template<class T> struct BloodArgument { using type = T; };
}

// Deduce the signature from the raw C function alone. Conversions to the
// generated parameter types happen before entry, as with a direct C call.
// LastTrap must come from the same runtime as the function.
template<std::int32_t (*LastTrap)(), class R, class... Args>
[[nodiscard]] BloodResult<R> try_blood(
        R (*fn)(Args...), typename detail::BloodArgument<Args>::type... args) noexcept {
    static_assert(LastTrap != nullptr, "Supply the generated last_trap_code function");
    if constexpr (std::is_void_v<R>) {
        fn(args...);
        return {LastTrap()};
    } else {
        static_assert(std::is_trivially_copyable_v<R>, "Expected a C ABI result");
        const R value = fn(args...);
        return {value, LastTrap()};
    }
}

// Bind once immediately after including the generated header. A later macro
// replacing the export name cannot redirect a call through this object.
template<std::int32_t (*LastTrap)(), class R, class... Args>
[[nodiscard]] constexpr auto bind_blood(R (*raw)(Args...)) noexcept {
    return [raw](Args... args) noexcept {
        return try_blood<LastTrap>(raw, args...);
    };
}

} // namespace alpine

#include <alpine/blood.hpp>
#include <dispatch_rt.h>

#include <cassert>
#include <cstdio>
#include <deque>
#include <type_traits>

using Ledger = dispatch_Ledger;
using Tick = std::uint64_t;

// Place these lines in the host header before any export-renaming macros.
inline constexpr auto award =
    alpine::bind_blood<dispatch_rt_last_trap_code>(&alpine_dispatch_award);
inline constexpr auto record =
    alpine::bind_blood<dispatch_rt_last_trap_code>(&alpine_dispatch_record);

// Simulate an existing host that installs a throwing policy. The tag keeps
// ordinary calls source compatible but changes the function pointer type.
#if defined(__cpp_exceptions)
struct Checked {};
static std::int32_t checked_award(Ledger* state, Tick tick, std::uint32_t amount,
                                  Checked = {}) {
    const auto result = award(state, tick, amount);
    if (!result) throw result.trap;
    return result.value;
}
#define alpine_dispatch_award checked_award
static_assert(!std::is_invocable_v<decltype(&alpine_dispatch_award),
                                   Ledger*, Tick, std::uint32_t>);
#ifdef DISPATCH_WRONG_BINDING
// Compile-failure control. A default argument is not part of a pointer call.
static auto wrong = alpine::try_blood<dispatch_rt_last_trap_code>(
    &alpine_dispatch_award, nullptr, 10, 5);
#endif
#endif

struct Event {
    Tick id, tick;
    std::uint32_t amount;
};
enum class Fault { none, award_entry, record_entry };
enum class Status { drained, retry, rejected };
struct Outcome {
    Status status;
    std::int32_t trap = 0;
};

// One ordered queue per authority. Own the full input until the commit.
struct Authority {
    Ledger state{};
    std::deque<Event> pending;

    Outcome drain(Fault inject = Fault::none) {
        while (!pending.empty()) {
            const auto event = pending.front();
            auto staged = state; // value-only snapshot, no pointers into live state
            const auto first = award(inject == Fault::award_entry ? nullptr : &staged,
                                     event.tick, event.amount);
            if (!first) return {Status::retry, first.trap};
            if (first.value < 0) return {Status::rejected};

            // A zero here means a cooldown, still a successfully processed event.
            const auto last = record(inject == Fault::record_entry ? nullptr : &staged,
                                     event.id);
            if (!last) return {Status::retry, last.trap};
            if (!last.value) return {Status::rejected};

            state = staged;
            pending.pop_front();
        }
        return {Status::drained};
    }
};

static void require_same(const Authority& a, const Authority& b) {
    assert(a.pending.empty() && b.pending.empty());
    assert(a.state.points == b.state.points && a.state.last == b.state.last);
    assert(a.state.ready == b.state.ready);
}

static void check_recovery(Fault fault) {
    Authority clean, delayed;
    const Event first{1, 10, 5};
    clean.pending.push_back(first);
    delayed.pending.push_back(first);
    assert(clean.drain().status == Status::drained);
    const auto failed = delayed.drain(fault);
    assert(failed.status == Status::retry && failed.trap != 0);
    assert(delayed.state.points == 0 && delayed.state.ready == 0 && delayed.state.last == 0);
    assert(delayed.pending.size() == 1 && delayed.pending.front().tick == 10);

    // A later event arrives while the first one is pending. It must wait.
    const Event second{2, 11, 7};
    clean.pending.push_back(second);
    delayed.pending.push_back(second);
    assert(clean.drain().status == Status::drained);
    assert(delayed.drain().status == Status::drained);
    require_same(clean, delayed);
    assert(delayed.state.points == 5 && delayed.state.last == 2 && delayed.state.ready == 12);

    // Stamping the retry at tick 11 would suppress this valid event.
    const Event third{3, 12, 9};
    clean.pending.push_back(third);
    delayed.pending.push_back(third);
    assert(clean.drain().status == Status::drained);
    assert(delayed.drain().status == Status::drained);
    assert(delayed.drain().status == Status::drained);
    require_same(clean, delayed);
    assert(delayed.state.points == 14 && delayed.state.last == 3);
}

int main() {
#if defined(__cpp_exceptions)
    bool caught = false;
    try { alpine_dispatch_award(nullptr, 10, 5); }
    catch (std::int32_t code) { caught = code != 0; }
    assert(caught);
#endif
    check_recovery(Fault::award_entry);
    check_recovery(Fault::record_entry);
    Authority invalid;
    invalid.pending.push_back({2, 10, 5}); // unexpected sequence after a valid award
    const auto result = invalid.drain();
    assert(result.status == Status::rejected && result.trap == 0);
    assert(invalid.pending.size() == 1 && invalid.state.points == 0 && invalid.state.ready == 0);
    std::puts("PASS independent traps, staged commit, ordered retry, original tick and rejection");
}

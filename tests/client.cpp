// Foreign host fixture for the generated C ABI. All handle logic is in Blood.
#include <alpine_client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <thread>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <functional>
#include <vector>

using Word = uint64_t;
using State = std::array<Word, 5>; // charge, cells, pulses, cooldown, player marker
using Input = std::array<Word, 2>; // held, contact
using Info = std::array<Word, 4>;
using Handle = std::vector<Word>;
#define SLICE(v) (v).data(), (v).size()

// The native test owns the rule and computes contact again during replay.
static State apply_input(State s, Input in) {
    if (s[3]) --s[3];
    if (in[0] && in[1] && !s[3]) {
        ++s[0];
    } else {
        if (!in[0] && in[1] && s[0] >= 3 && s[1]) {
            --s[1];
            ++s[2];
            s[3] = 5;
        }
        s[0] = 0;
    }
    return s;
}

static State read(const Handle& h, Word session, Word staged = 0) {
    State s{};
    assert(alpine_client_read(SLICE(h), session, staged, SLICE(s)) == 1);
    return s;
}

static Info inspect(const Handle& h, Word session) {
    Info f{};
    assert(alpine_client_info(SLICE(h), session, SLICE(f)) == 1);
    return f;
}

static void same(State actual, State expected, Word player, Word command) {
    if (actual != expected) {
        std::fprintf(stderr, "state mismatch for player %llu at command %llu\n",
                     (unsigned long long)player, (unsigned long long)command);
        assert(false);
    }
}

static void correct(Handle& h, Word player, bool on_track) {
    const Word session = 100 + player;
    const State authority{0, 3, 0, 0, player};
    const auto before = read(h, session);
    assert((inspect(h, session) == Info{6, 14, 0, 14}));
    assert(!alpine_client_rebase(SLICE(h), session, 5, SLICE(authority)));
    assert(!alpine_client_rebase(SLICE(h), session, 15, SLICE(authority)));
    assert(alpine_client_rebase(SLICE(h), session, 9, SLICE(authority)) == 1);
    assert(!alpine_client_commit(SLICE(h), session));
    assert(!alpine_client_rebase(SLICE(h), session, 9, SLICE(authority)));
    Input saved{};
    auto expected = authority;
    for (Word command = 10; command <= 14; ++command) {
        assert((inspect(h, session) == Info{6, 14, 1, command-1}));
        assert(alpine_client_next(SLICE(h), session, SLICE(saved)) == 1);
        assert(saved[0] == (command < 14) && saved[1] == !on_track);
        assert(!alpine_client_step(SLICE(h), session, 0, 15, SLICE(saved), SLICE(before)));
        const auto staged = read(h, session, 1);
        same(staged, expected, player, command-1);
        // Re-run the movement query using the corrected state each step.
        Input revised{saved[0], on_track && staged[3] == 0};
        const auto after = apply_input(staged, revised);
        expected = apply_input(expected, Input{command < 14, on_track});
        assert(alpine_client_step(SLICE(h), session, 1, command, SLICE(revised), SLICE(after)) == 1);
        same(read(h, session, 1), expected, player, command);
        same(read(h, session), before, player, command);
    }
    assert(alpine_client_next(SLICE(h), session, SLICE(saved)) == 2);
    assert(alpine_client_commit(SLICE(h), session) == 1);
    assert(!alpine_client_commit(SLICE(h), session));
    same(read(h, session), expected, player, 14);
    assert(expected[0] == 0 && expected[1] == (on_track ? 2 : 3));
    assert(expected[2] == on_track && expected[3] == (on_track ? 5 : 0));
    assert((inspect(h, session) == Info{9, 14, 0, 14}));

    // A subsequent correction must see the revised input, even after a cancel.
    for (int attempt = 0; attempt < 2; ++attempt) {
        assert(alpine_client_rebase(SLICE(h), session, 9, SLICE(authority)) == 1);
        assert(alpine_client_next(SLICE(h), session, SLICE(saved)) == 1 && saved[1] == on_track);
        assert(alpine_client_step(SLICE(h), session, 1, 10, SLICE(saved), SLICE(authority)) == 1);
        assert(alpine_client_cancel(SLICE(h), session) == 1);
        same(read(h, session), expected, player, 14);
    }
}

// Separate owners may even use the same local session number. No global lookup.
static void independent(Word marker, std::atomic<int>& ready) {
    alpine_client_thread_enter();
    Handle h(alpine_client_words(4, 5, 2));
    const State initial{0, 3, 0, 0, marker};
    assert(alpine_client_create(SLICE(h), 1, 4, 2, 0, SLICE(initial)) == 1);
    ++ready;
    while (ready.load() < 2) std::this_thread::yield();
    for (Word i = 1; i <= 512; ++i) {
        Input in{i%5 != 0, marker%2};
        State s = apply_input(read(h, 1), in);
        assert(s[4] == marker);
        assert(alpine_client_step(SLICE(h), 1, 0, i, SLICE(in), SLICE(s)) == 1);
    }
    assert(read(h, 1)[2] == (marker%2 ? 3 : 0));
    assert(alpine_client_destroy(SLICE(h), 1) == 1);
    assert(alpine_client_last_trap_code() == 0);
    alpine_client_thread_leave();
}

int main() {
    constexpr Word count = 12;
    const auto size = alpine_client_words(8, 5, 2);
    assert(size && !alpine_client_words(0, 5, 2));
    assert(!alpine_client_words(std::numeric_limits<Word>::max(), 1, 1));
    std::array<Handle, count> clients;
    for (Word i = 0; i < count; ++i) {
        auto& h = clients[i];
        h.resize(size);
        const State s{0, 3, 0, 0, i};
        assert(!alpine_client_create(h.data(), size-1, 100+i, 8, 2, 0, SLICE(s)));
        assert(alpine_client_create(SLICE(h), 100+i, 8, 2, 0, SLICE(s)) == 1);
        assert(!alpine_client_create(SLICE(h), 100+i, 8, 2, 0, SLICE(s)));
    }
    for (Word n = 1; n <= 14; ++n) {
        for (Word i = 0; i < count; ++i) {
            auto& h = clients[i];
            const Input in{n >= 10 && n < 14, i % 2};
            auto s = apply_input(read(h, 100+i), in);
            assert(!alpine_client_step(SLICE(h), 100+i, 0, n+1, SLICE(in), SLICE(s)));
            assert(alpine_client_step(SLICE(h), 100+i, 0, n, SLICE(in), SLICE(s)) == 1);
            assert(!alpine_client_step(SLICE(h), 100+i, 0, n, SLICE(in), SLICE(s)));
        }
    }
    for (Word i = 0; i < count; ++i) {
        assert(read(clients[i], 100+i)[2] == i%2);
        correct(clients[i], i, i%2 == 0);
    }
    for (Word i = 0; i < count; ++i) {
        auto& h = clients[i];
        auto final = read(h, 100+i);
        assert(final[4] == i && final[2] == (i%2 == 0));
        assert(alpine_client_rebase(SLICE(h), 100+i, 14, SLICE(final)) == 1);
        assert(alpine_client_commit(SLICE(h), 100+i) == 1);
        assert((inspect(h, 100+i) == Info{14, 14, 0, 14}));
        assert(alpine_client_rebase(SLICE(h), 100+i, 14, SLICE(final)) == 1);
        const State fresh{0, 9, 0, 0, i+40};
        assert(!alpine_client_reset(SLICE(h), 100+i, 100+i, 0, SLICE(fresh)));
        assert(alpine_client_reset(SLICE(h), 100+i, 200+i, 0, SLICE(fresh)) == 1);
        assert(!alpine_client_commit(SLICE(h), 100+i));
        assert((inspect(h, 200+i) == Info{0, 0, 0, 0}));
        same(read(h, 200+i), fresh, i, 0);
        assert(alpine_client_destroy(SLICE(h), 200+i) == 1);
        assert(std::all_of(h.begin(), h.end(), [](Word w){ return w == 0; }));
        assert(!alpine_client_read(SLICE(h), 200+i, 0, SLICE(final)));
        const State rejoined{0, 4, 0, 0, i+80};
        assert(alpine_client_create(SLICE(h), 300+i, 8, 2, 70, SLICE(rejoined)) == 1);
        assert(!alpine_client_destroy(SLICE(h), 200+i));
        Input tap{1, 1};
        auto after = apply_input(rejoined, tap);
        assert(!alpine_client_step(SLICE(h), 200+i, 0, 71, SLICE(tap), SLICE(after)));
        assert(alpine_client_step(SLICE(h), 300+i, 0, 71, SLICE(tap), SLICE(after)) == 1);
        same(read(h, 300+i), after, i, 71);
        assert(alpine_client_destroy(SLICE(h), 300+i) == 1);
    }
    assert(alpine_client_last_trap_code() == 0);
    std::atomic<int> ready{0};
    std::thread a(independent, 41, std::ref(ready));
    std::thread b(independent, 42, std::ref(ready));
    a.join();
    b.join();
    std::printf("{\"parallel_owners\":2,\"clients\":12,\"corrected_commands\":60,\"restored_releases\":6,"
                "\"removed_releases\":6,\"round_resets\":12,\"rejoins\":12,\"handle_bytes\":%zu}\n",
                size*sizeof(Word));
}

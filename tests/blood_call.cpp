#include <alpine_collision.h>
#include <alpine/blood.hpp>

#include <cstdio>
#include <thread>
#include <vector>

int main() {
    const double box[16] = {7, 0,0,0, 1,1,1, 1,0,0, 0,1,0, 0,0,1};
    std::vector<double> world(alpine_collision_words(1));

    auto r = alpine::try_blood<alpine_collision_last_trap_code>(
        alpine_collision_build, box, 16, world.data(), world.size());
    if (!r || r.trap != 0 || r.value != 1) {
        std::fputs("Valid box failed to build\n", stderr);
        return 1;
    }

    // A short record reaches the function and is rejected normally.
    const auto rejected = alpine::try_blood<alpine_collision_last_trap_code>(
        alpine_collision_build, box, 15, world.data(), world.size());
    if (!rejected || rejected.trap != 0 || rejected.value != 0) {
        std::fputs("Explicit build failure confused with a trap\n", stderr);
        return 1;
    }

    // The generated entry wrapper refuses a nonempty null slice.
    const auto trapped = alpine::try_blood<alpine_collision_last_trap_code>(
        alpine_collision_build, nullptr, 16, world.data(), world.size());
    const auto code = alpine_collision_last_trap_code();
    if (trapped || !code || trapped.trap != code || trapped.value != 0) {
        std::fputs("Missing entry trap or incorrect zero sentinel\n", stderr);
        return 1;
    }

    // Keep the main thread's trap live across a successful foreign call.
    // Only the worker writes worker_ok, and join publishes it to main.
    bool worker_ok = false;
    std::thread worker([&worker_ok] {
        if (alpine_collision_last_trap_code() != 0) return;
        const auto hit = alpine::try_blood<alpine_collision_last_trap_code>(
            alpine_collision_floor, 1.5, -2.0, 0.5, 0.0, 0.0);
        worker_ok = hit && hit.trap == 0 && hit.value == 0.5 &&
                    alpine_collision_last_trap_code() == 0;
    });
    worker.join();
    if (!worker_ok || alpine_collision_last_trap_code() != code) {
        std::fputs("Trap state crossed thread boundaries\n", stderr);
        return 1;
    }

    // Flush contact moving down hits at t=0 and clears the live trap.
    const auto flush = alpine::try_blood<alpine_collision_last_trap_code>(
        alpine_collision_floor, 0.5, -1.0, 0.5, 0.0, 0.0);
    if (!flush || flush.trap != 0 || flush.value != 0.0 || alpine_collision_last_trap_code() != 0) {
        std::fputs("Valid zero-time contact did not clear the trap\n", stderr);
        return 1;
    }
    if (trapped || trapped.trap != code || trapped.value != 0) {
        std::fputs("Saved trap changed after a successful call\n", stderr);
        return 1;
    }

    std::puts("PASS Blood results, trap snapshot and thread isolation");
    return 0;
}
